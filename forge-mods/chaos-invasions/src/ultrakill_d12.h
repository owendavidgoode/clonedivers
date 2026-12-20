/* Level 12 — CLONE WARS / STORMTROOPER Theater Engine Extensions (Chaos Invasions 0.5.5 / v2.3)
 * Target: Helldivers 2 Steam build 25480438, HellForge 0.5.0-beta, Mod SDK 20.
 *
 * Responsibilities:
 *   1. Boot-time Havok kPhysicsPools right-sizing (bounded combat pools, larger static city capacity):
 *      ragdolls -> 2,048 (0x800), ragdoll_actors -> 65,536 (0x10000), motions -> 131,072 (0x20000),
 *      bodies and static actors -> 524,288 (0x80000), dynamic_actors -> 131,072 (0x20000), keyframed_actors -> 32,768 (0x8000).
 *   2. Wwise 512-voice uncap via AK::SoundEngine::SetMaxNumVoicesLimit(512) (vanilla Init.bnk = 140).
 *   3. Genuine 12th Difficulty Slot ("CLONE WARS" / "STORMTROOPER") with no mixed partner mission,
 *      one secondary and five optional draws. D11 retains its partner policy and eight optional draws.
 *      A base mission can still have multiple main instances (city ICBM has three silos) and prerequisite steps.
 *   4. Full-scale 0.940f (~962.6 m, >= 0.900f D12 floor) playable battlefield radius factor so multi-stamp
 *      wilderness missions (e.g. type 43 Orbital Cannons) pass SpreadLocations with 0 restarts while 65-185 m
 *      outer swarms and > 260 m straggler recycling keep combat concentrated around the squad.
 *   5. Hard < 1,024 GwNav::Bot Governor & Hybrid Clone Wars Theater:
 *      - 1-syscall bulk EntityManager descriptor snapshot tracking BOTH live_slots and walking_ai_slots.
 *      - Tight <= 620 walking-AI cap & <= 580 active Director patrol/reinforce valve so total GwNav::Bots
 *        NEVER approach helldivers2.exe+0x801b03's 1,024 pool ceiling even under D12 3x outposts + Pelicans.
 *      - High real active density in BOTH solo (610) and co-op (600), outer cohesive 18-32 unit swarms
 *        at 95-185 m marching inward, > 260 m straggler recycling, and 140-380 m virtual laser exchanges.
 */
#ifndef CHAOS_ULTRAKILL_D12_H
#define CHAOS_ULTRAKILL_D12_H

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <windows.h>
#include "hellforge_mod.h"
#include "hellforge_content.h"
#include "policy.h"
#include "clonedivers_em_layout.h"

#define UK_PHYSICS_SETUP_RVA        0x3326380u
#define UK_ENGINE_API_RVA           0x3326308u
#define UK_ENGINE_API_TABLE_OFF     0x10u
#define UK_ENGINE_TEXT_SLOT_OFF     1000u
#define UK_CONTEXT_RVA              0x3326340u
#define UK_CONTEXT_LG_OFF           0xAE288u
#define UK_LG_MODE_OFF              0x1E4u
#define UK_LG_PLAYABLE_RADIUS_OFF   0x2D70u
#define UK_LG_BORDER_RADIUS_OFF     0x2D74u
#define UK_DIFF_REINFORCE_CAP_OFF   0x2DCu
#define UK_DIR_REINFORCE_BUDGET_OFF 0x518B0u
#define UK_INVALID_ENTITY_RVA       0x348456Cu

#define UK_EM_DESCRIPTORS_OFF       0xF32F18u
#define UK_EM_DESCRIPTOR_CAP        2048u
#define UK_EM_MAX_DESCRIPTOR_CAP    4096u
#define UK_EM_DESCRIPTOR_STRIDE     24u
/* EntityManager free-slot floor (256 free slots on both 2,048 and 4,096 EM tables) is kept strictly
 * separate from true walking-AI counting (<= 560 walking AI, Director valve 480/430, emergency shed >= 660)
 * so 700-850 static map entities in EntityManager never starve spawns while GwNav::Bot stays well below 1,024. */
#define UK_EM_RESERVE_SLOTS              256u
#define UK_MAX_WALKING_AI_CAP            560u
#define UK_DIRECTOR_VALVE_STOP_WALKING   480u
#define UK_DIRECTOR_VALVE_RESUME_WALKING 430u
#define UK_EMERGENCY_SHED_WALKING_AI     660u
#define UK_EMERGENCY_SHED_MIN_DIST_M     260.0f
#define UK_EMERGENCY_SHED_MAX_PER_TICK   32
#define UK_FOREIGN_HEADROOM_SLOTS        72
#define UK_DROPSHIP_WALKING_RESERVE      14u    /* Keep background ground surges <= 546 so ChaosDue dropship waves pass < 560 */
#define UK_DEFAULT_MAP_RADIUS_FACTOR    2.000f /* Preserve HellForge Level 11 2.0x (~780 m playable / 1,022 m border) on D12 */
#define UK_MIN_D12_MAP_RADIUS_FACTOR    1.900f /* Minimum D12 2.0x map scale floor */
#define UK_D12_MAJOR_OBJECTIVES         1u
#define UK_D12_OPTIONAL_OBJECTIVES      5u
#define UK_D12_ENCOUNTER_POINTS         2800.0f
#define UK_D12_GUARDFORCE_POINTS        1600.0f
#define UK_D12_SPAWNER_COOLDOWN_S       1.5f
#define UK_D12_PATROL_INTERVAL_S        24.0f
#define UK_D12_PATROL_CAP               60u
#define UK_D12_REINFORCE_CAP            160u

#define UK_SPAWN_QUEUE_CAP          256u
#define UK_MAX_SPAWNS_PER_FRAME     2u
#define UK_MAX_VIRTUAL_BATTALIONS   225u
#define UK_WWISE_VOICES             512u

typedef struct UkPhysicsPoolPatch {
    uint32_t rva;
    uint8_t length;
    uint8_t value_off;
    uint8_t prefix[6];
    uint32_t vanilla_val;
    uint32_t hf0147_val;
    uint32_t hf0158_val;
    uint32_t legacy_uk_val;
    uint32_t ultrakill_val;
} UkPhysicsPoolPatch;

/* Large cities exhaust 262,144 bodies during loading. Expand bodies and static
 * actors together; keep combat/ragdoll allocations at HellForge's bounded sizes. */
static const UkPhysicsPoolPatch kUkPhysicsPools[] = {
    /* config +0x2C ragdoll_actors: 8,192 -> 65,536 (0x10000) */
    {0x4EE32Bu, 7u,  3u, {0xC7, 0x45, 0x9C, 0, 0, 0},       0x00002000u, 0x00008000u, 0x00010000u, 0x00040000u, 0x00010000u},
    /* config +0x3C ragdolls: 512 -> 2,048 (0x800) */
    {0x4EE35Cu, 7u,  3u, {0xC7, 0x45, 0xAC, 0, 0, 0},       0x00000200u, 0x00000400u, 0x00000800u, 0x00002000u, 0x00000800u},
    /* Havok world motions: 36,864 -> 131,072 (0x20000) */
    {0xAB19F8u, 10u, 6u, {0xC7, 0x85, 0x20, 0x05, 0x00, 0x00}, 0x00009000u, 0x00020000u, 0x00020000u, 0x00040000u, 0x00020000u},
    /* Havok world bodies stay below the 2^21 body-ID flag boundary. */
    {0xAB19EEu, 10u, 6u, {0xC7, 0x85, 0x1C, 0x05, 0x00, 0x00}, 0x00020000u, 0x00040000u, 0x00040000u, 0x00080000u, 0x00080000u},
    /* config +0x24 dynamic_actors: 32,768 -> 131,072 (0x20000) */
    {0x4EE31Du, 7u,  3u, {0xC7, 0x45, 0x94, 0, 0, 0},       0x00008000u, 0x00020000u, 0x00020000u, 0x00040000u, 0x00020000u},
    /* config +0x20 keyframed_actors: 8,192 -> 32,768 (0x8000) */
    {0x4EE332u, 7u,  3u, {0xC7, 0x45, 0x90, 0, 0, 0},       0x00002000u, 0x00008000u, 0x00008000u, 0x00010000u, 0x00008000u},
    /* config +0x28 static actors: one coherent capacity with city bodies. */
    {0x4EE324u, 7u,  3u, {0xC7, 0x45, 0x98, 0, 0, 0},       0x00020000u, 0x00040000u, 0x00040000u, 0x00080000u, 0x00080000u},
};
#define UK_PHYSICS_POOL_COUNT (sizeof kUkPhysicsPools / sizeof kUkPhysicsPools[0])

typedef int (*UkReadFn)(uintptr_t address, void* buffer, size_t size);
typedef int (*UkWriteFn)(uintptr_t address, const void* data, size_t size);
#include "city_scratch.h"
typedef const char* (*UkEngineTextFn)(uint32_t id, void* a, void* b, void* c);

/* Returns 1 on success, 0 after setup, -1 on refusal/exact rollback, -2 if rollback fails. */
static inline int UltrakillPatchPoolsWithOps(uintptr_t gbase, size_t gsize, UkReadFn read_fn, UkWriteFn write_fn)
{
    if (!gbase || gsize < UK_PHYSICS_SETUP_RVA + 8u || !read_fn || !write_fn) return -1;
    uint64_t setup_ptr = 1ULL;
    if (read_fn(gbase + UK_PHYSICS_SETUP_RVA, &setup_ptr, sizeof setup_ptr) != 0) return -1;
    if (setup_ptr != 0ULL) return 0;

    uint32_t original[UK_PHYSICS_POOL_COUNT];
    for (unsigned i = 0; i < UK_PHYSICS_POOL_COUNT; ++i) {
        const UkPhysicsPoolPatch* p = &kUkPhysicsPools[i];
        uint8_t insn[10];
        uint32_t cur_val = 0u;
        if ((size_t)p->rva + p->length > gsize) return -1;
        if (read_fn(gbase + p->rva, insn, p->length) != 0) return -1;
        if (memcmp(insn, p->prefix, p->value_off) != 0) return -1;
        memcpy(&cur_val, insn + p->value_off, 4u);
        original[i] = cur_val;
        if (cur_val != p->vanilla_val && cur_val != p->hf0147_val &&
            cur_val != p->hf0158_val && cur_val != p->legacy_uk_val &&
            cur_val != p->ultrakill_val) {
            return -1;
        }
    }

    if (read_fn(gbase + UK_PHYSICS_SETUP_RVA, &setup_ptr, sizeof setup_ptr) != 0) return -1;
    if (setup_ptr != 0ULL) return 0;
    for (unsigned i = 0; i < UK_PHYSICS_POOL_COUNT; ++i) {
        const UkPhysicsPoolPatch* p = &kUkPhysicsPools[i];
        uint32_t observed = 0;
        if (write_fn(gbase + p->rva + p->value_off, &p->ultrakill_val, 4u) != 0 ||
            read_fn(gbase + p->rva + p->value_off, &observed, 4u) != 0 || observed != p->ultrakill_val) {
            int result = -1;
            /* Include the failed write: a writer may fail after changing bytes. */
            for (unsigned j = 0; j <= i; ++j) {
                const UkPhysicsPoolPatch* prior = &kUkPhysicsPools[j];
                uintptr_t at = gbase + prior->rva + prior->value_off;
                if (write_fn(at, &original[j], 4u) != 0 || read_fn(at, &observed, 4u) != 0 ||
                    observed != original[j]) result = -2;
            }
            return result;
        }
    }
    return 1;
}

typedef struct ChaosEmSnapshot {
    uintptr_t em_root;
    uintptr_t desc_base;
    uintptr_t desc_end;
    uint32_t em_cap;
    uint32_t gwnav_reserve;
    uint32_t invalid_entity;
    uint32_t live_slots;
    uint32_t em_walking_ai_slots;
    /* Same immutable descriptor snapshot and validity as raw[]. */
    int alias_slots[3];
    /* Only the descriptor contribution. Roster changes invalidate it. */
    int walking_family[3];
    unsigned walking_species[3][12];
    int walking_family_valid;
    uint32_t perc_ai_slots;
    uint32_t walking_ai_slots;
    uint32_t free_slots;
    int valid;
    double captured_age;
    uint8_t raw[UK_EM_MAX_DESCRIPTOR_CAP * UK_EM_DESCRIPTOR_STRIDE];
} ChaosEmSnapshot;

enum {
    CHAOS_DELIVERY_RAW_GROUND        = 0u,
    CHAOS_DELIVERY_TRANSPORT         = 1u,
    CHAOS_DELIVERY_BREACH            = 2u,
    CHAOS_DELIVERY_DROPZONE_ESCORT   = 3u,
    CHAOS_DELIVERY_OUTPOST           = 4u,
    CHAOS_DELIVERY_OCCLUDED_DEFILADE = 5u
};

#define CHAOS_MAX_DROP_ZONES 4u

typedef struct ChaosActiveDropZone {
    uint32_t id;
    uint32_t ship_eid;
    uint8_t faction;
    uint8_t ship_bound;
    uint8_t smoke_triggered;
    uint8_t touchdown_verified;
    uint8_t cancelled;
    uint8_t expected_passengers;
    uint8_t unloaded_passengers;
    uint8_t reserved_active;
    uint8_t expired_peer_slot; /* 1-based hard hold already absent from planning at booking */
    uint32_t original_escort_after;
    uint32_t original_escort_through;
    uint32_t seat_entities[6]; /* full EIDs, one receipt per seat */
    float lz_pos[3];
    float target_pos[3];
    double opened_age;
    double touchdown_age;
    double expires_age;
    double next_escort_age, last_ship_age;
    float last_ship_z;
} ChaosActiveDropZone;

typedef struct ChaosDeliveryTelemetry {
    uint32_t via_transport;
    uint32_t via_breach;
    uint32_t via_dropzone_escort;
    uint32_t via_outpost;
    uint32_t via_occluded_defilade;
    uint32_t blocked_no_source;
    uint32_t visible_bare_ground;
    uint32_t carrier_matches, carrier_unlocated, carrier_ambiguous, carrier_rejected;
    uint32_t seats_cancelled, peer_deferrals;
    uint32_t owner_rejected, queue_cancelled, direct_issued, direct_requested;
} ChaosDeliveryTelemetry;

typedef struct ChaosSpawnJob {
    uint8_t faction;
    uint8_t row_slot;
    uint8_t is_wave_overflow;
    uint8_t native_variety;
    uint8_t delivery_kind;
    uint8_t paced_door;
    uint8_t combat_floor; /* local job, no network layout change */
    uint32_t flags;
    float pos[3];
    float target[3];
    float delay_s;
    uint32_t breach_id;
    uint32_t drop_zone_id;
    uint32_t outpost_eid;
    uint32_t owner_epoch; /* host authority generation at reservation */
    uint32_t passenger_id; /* unique within the owner epoch */
    double not_before;
} ChaosSpawnJob;

typedef struct ChaosSpawnQueue {
    ChaosSpawnJob jobs[UK_SPAWN_QUEUE_CAP];
    uint32_t head;
    uint32_t tail;
    uint32_t count;
} ChaosSpawnQueue;

static inline void ChaosSpawnQueueReset(ChaosSpawnQueue* q)
{
    if (!q) return;
    q->head = 0u;
    q->tail = 0u;
    q->count = 0u;
}

static inline int ChaosSpawnQueuePush(ChaosSpawnQueue* q, const ChaosSpawnJob* job)
{
    if (!q || !job || q->count >= UK_SPAWN_QUEUE_CAP) return 0;
    q->jobs[q->tail] = *job;
    q->tail = (q->tail + 1u) % UK_SPAWN_QUEUE_CAP;
    ++q->count;
    return 1;
}

static inline int ChaosSpawnQueuePop(ChaosSpawnQueue* q, ChaosSpawnJob* out)
{
    if (!q || !out || q->count == 0u) return 0;
    *out = q->jobs[q->head];
    q->head = (q->head + 1u) % UK_SPAWN_QUEUE_CAP;
    --q->count;
    return 1;
}

/* Pops the next eligible job: when allow_background != 0, pops head in O(1); when allow_background == 0
 * (walking_ai >= 546 reserve), leaves background jobs queued and extracts only wave-overflow jobs (is_wave_overflow != 0). */
static inline int ChaosSpawnQueuePopEligible(ChaosSpawnQueue* q, int allow_background, double now_age, ChaosSpawnJob* out)
{
    if (!q || !out || q->count == 0u) return 0;
    for (uint32_t k = 0u; k < q->count; ++k) {
        uint32_t idx = (q->head + k) % UK_SPAWN_QUEUE_CAP;
        if ((q->jobs[idx].breach_id || q->jobs[idx].drop_zone_id || q->jobs[idx].outpost_eid) &&
            now_age < q->jobs[idx].not_before) continue;
        if (allow_background || q->jobs[idx].is_wave_overflow != 0u) {
            *out = q->jobs[idx];
            for (uint32_t m = k; m > 0u; --m) {
                uint32_t dst = (q->head + m) % UK_SPAWN_QUEUE_CAP;
                uint32_t src = (q->head + m - 1u) % UK_SPAWN_QUEUE_CAP;
                q->jobs[dst] = q->jobs[src];
            }
            q->head = (q->head + 1u) % UK_SPAWN_QUEUE_CAP;
            --q->count;
            return 1;
        }
    }
    return 0;
}

typedef struct ChaosOutpostDoorTable {
    uint32_t eids[32];
    double next_age[32];
    uint32_t cursor;
} ChaosOutpostDoorTable;

static inline void ChaosOutpostDoorReset(ChaosOutpostDoorTable* t)
{
    if (t) memset(t, 0, sizeof *t);
}

static inline double ChaosOutpostDoorNextAge(const ChaosOutpostDoorTable* t, uint32_t outpost_eid)
{
    if (!t || outpost_eid == 0u) return 0.0;
    for (uint32_t i = 0u; i < 32u; ++i) {
        if (t->eids[i] == outpost_eid) return t->next_age[i];
    }
    return 0.0;
}

static inline void ChaosAdvanceOutpostDoorSpacing(ChaosSpawnQueue* q, uint32_t outpost_eid, double release_age)
{
    if (!q || outpost_eid == 0u) return;
    const double min_next = release_age + 1.5;
    for (uint32_t r = 0u; r < q->count; ++r) {
        ChaosSpawnJob* rem = &q->jobs[(q->head + r) % UK_SPAWN_QUEUE_CAP];
        if (rem->paced_door && rem->outpost_eid == outpost_eid) {
            if (rem->not_before < min_next) rem->not_before = min_next;
        }
    }
}

static inline void ChaosRecordOutpostDoorRelease(ChaosOutpostDoorTable* t, ChaosSpawnQueue* q,
                                                 uint32_t outpost_eid, double release_age)
{
    if (t && outpost_eid != 0u) {
        const double min_next = release_age + 1.5;
        int found = 0;
        for (uint32_t i = 0u; i < 32u; ++i) {
            if (t->eids[i] == outpost_eid) {
                if (t->next_age[i] < min_next) t->next_age[i] = min_next;
                found = 1;
                break;
            }
        }
        if (!found) {
            uint32_t slot = t->cursor++ & 31u;
            t->eids[slot] = outpost_eid;
            t->next_age[slot] = min_next;
        }
    }
    ChaosAdvanceOutpostDoorSpacing(q, outpost_eid, release_age);
}

/* Outer-ring Virtual Battalion (0 EntityManager slots, 0 Havok ragdolls).
 * faction 0..2 = enemy (Bots/CIS, Squids, Bugs); faction 3 = friendly Republic Clone Battalion. */
#define UK_VIRTUAL_FACTION_CLONES 3u

typedef struct ChaosVirtualBattalion {
    uint8_t active;
    uint8_t faction;
    uint8_t unit_count;
    uint8_t engaged;
    float pos[3];
    float vel[2];
    float fire_cooldown;
    float ttl;
} ChaosVirtualBattalion;

typedef struct ChaosUltrakillState {
    int pools_status;          /* 0 = pending, 1 = enlarged, -1 = skipped */
    int voices_raised;
    int d11_snapshot_valid;
    int d12_applied;
    int director_valve_closed;
    uint32_t d11_name_text_id;
    uint32_t d11_num_text_id;
    uint8_t d11_baseline[sizeof(HfDifficultySettings)];
    volatile LONG text_hook_state; /* 0 = none, 1 = installing, 2 = active, -1 = failed */
    UkEngineTextFn orig_text;
    float live_radius_factor;
    float surge_accum_s;
    float telemetry_accum_s;
    float budget_refresh_s;
    float salvo_budget_tokens;
    uint32_t virtual_units_total;
    uint32_t virtual_regiments_active;
    uint32_t salvos_fired_total;
    uint32_t promotions_total;
    uint32_t multi_ring_spawns_total;
    uint32_t stragglers_recycled_total;
    uint32_t friendly_air_runs_total;
    uint32_t enemy_air_runs_total;
    uint32_t enemy_gunships_spawned_total;
    uint32_t friendly_orbitals_total;
    uint32_t enemy_orbitals_total;
    uint32_t atte_salvos_total;
    ChaosVirtualBattalion battalions[UK_MAX_VIRTUAL_BATTALIONS];
} ChaosUltrakillState;

static inline float UltrakillResolveRadiusFactor(const CdHostOptions* ho)
{
    if (!ho || ho->map_radius_permille <= 0 ||
        ho->map_radius_permille == 920 || ho->map_radius_permille == 940) {
        return UK_DEFAULT_MAP_RADIUS_FACTOR;
    }
    float radius_factor = (float)ho->map_radius_permille / 1000.0f;
    /* Preserve HellForge 0.5.0-beta Level 11 2.0x map scale (~780 m playable / 1,022 m border, larger-map
     * SEAF artillery & towns); clamp explicit overrides to [1.900f, 2.000f]. */
    if (radius_factor < UK_MIN_D12_MAP_RADIUS_FACTOR) {
        radius_factor = UK_MIN_D12_MAP_RADIUS_FACTOR;
    }
    if (radius_factor > 2.000f) {
        radius_factor = 2.000f;
    }
    return radius_factor;
}

static inline void UltrakillApplyDifficultyRow12(HfDifficultySettings* row, const uint8_t baseline[sizeof(HfDifficultySettings)],
                                                 const CdHostOptions* ho)
{
    if (!row || !baseline) return;
    memcpy(row, baseline, sizeof(HfDifficultySettings));
    if (!ho || !cd_host_options_is_ultrakill(ho)) return;

    float radius_factor = UltrakillResolveRadiusFactor(ho);
    int is_default_or_legacy = (ho->map_radius_permille <= 0 ||
                                ho->map_radius_permille == 920 ||
                                ho->map_radius_permille == 940);

    /* SDK major_objectives means secondary draws, not main objectives. The base mission's main instances and
     * prerequisite steps remain; actual HUD/map marker counts require current-mission qualification. */
    row->optional_objectives = UK_D12_OPTIONAL_OBJECTIVES;
    row->major_objectives = UK_D12_MAJOR_OBJECTIVES;
    row->encounter_points = UK_D12_ENCOUNTER_POINTS;
    row->guardforce_points = UK_D12_GUARDFORCE_POINTS;
    row->spawner_cooldown = UK_D12_SPAWNER_COOLDOWN_S;
    for (int i = 0; i < 4; ++i) {
        if (is_default_or_legacy && row->map_radius[i] >= UK_MIN_D12_MAP_RADIUS_FACTOR) {
            continue; /* Preserve HellForge Level 11's native >= 1.90x map_radius untouched */
        }
        if (row->map_radius[i] > 0.50f) {
            row->map_radius[i] = radius_factor;
        }
    }
    for (int f = 0; f < 3; ++f) {
        row->patrol_interval[f] = UK_D12_PATROL_INTERVAL_S;
        row->patrol_cap[f] = UK_D12_PATROL_CAP;
    }
    uint32_t reinf_cap = UK_D12_REINFORCE_CAP;
    memcpy((uint8_t*)row + UK_DIFF_REINFORCE_CAP_OFF, &reinf_cap, sizeof reinf_cap);
}

static inline int UltrakillTargetRealAiCap(const CdHostOptions* ho, int has_remote_peers)
{
    int def_cap = has_remote_peers ? 550 : 560;
    int want = (ho && ho->target_active_units > 0) ? ho->target_active_units : def_cap;
    if (want > (int)UK_MAX_WALKING_AI_CAP) want = (int)UK_MAX_WALKING_AI_CAP;
    if (want < 200) want = 200;
    return want;
}

static inline int UltrakillTargetVirtualUnitsForDiff(const CdHostOptions* ho, int live_diff)
{
    if (!cd_host_options_active_for_difficulty(ho, live_diff)) return 0;
    if (ho && ho->virtual_theater_budget > 0) {
        int want = ho->virtual_theater_budget;
        if (ho->target_active_units > (int)UK_MAX_WALKING_AI_CAP) {
            want += (ho->target_active_units - (int)UK_MAX_WALKING_AI_CAP);
        }
        return want > 2150 ? 2150 : want;
    }
    return (cd_effective_chaos_for_difficulty(ho, live_diff) == CD_CHAOS_CLONE_WARS) ? 2050 : 1650;
}

static inline int UltrakillTargetVirtualUnits(const CdHostOptions* ho)
{
    return UltrakillTargetVirtualUnitsForDiff(ho, 12);
}

#endif /* CHAOS_ULTRAKILL_D12_H */

/* Chaos Invasions 0.5.50 — Native Stratagem Ball & Sky-Beam Telegraph (Zero Fake Pillars, Zero Duplicate Payloads).
 *
 * Spawns Arrowhead's real 3D physical stratagem ball + volumetric sky-beam entity (0x10631A43E2E7F735ull,
 * Stingray unit 0xB04D927AFB137B9B, Wwise loop 0x627C2811) via RequestEntitySpawn (0xFD9710) using always-valid
 * Super Destroyer (delivery != 0, non-Eagle) vanilla StratagemTypes:
 *   - Friendly Republic / Imperial air & Venator orbital strikes -> Blue Support beam (row[0xD4] == 2)
 *   - Enemy CIS Vulture air & Lucrehulk/Providence orbital strikes -> Red Offensive beam (row[0xD4] == 1)
 *
 * Installs a high-priority detour on ActivateStratagemBeacon (game.dll+0x6ABDB0 via hf_hook_ActivateStratagemBeacon)
 * guarded by an SRWLOCK-protected 32-slot tracking table:
 *   - Chaos-spawned beacons return 0 (NO-OP) when countdown expires so StratagemBeaconManager::Tick (0x6ABCD8 ->
 *     0xFDC310) destroys the ball, extinguishes the sky beam, and stops Wwise audio cleanly with ZERO duplicate
 *     vanilla shells/pods, ZERO player kill-credit pollution, ZERO Traitor flags, and ZERO Eagle slot=-1 crashes.
 *   - Player-thrown stratagems tail-call orig_activate completely untouched.
 *   - Fails closed (logs CHAOS_BEACON_PIN_REFUSED and spawns zero beacons) if the hook is not active. */
#ifndef CHAOS_NATIVE_BEACON_H
#define CHAOS_NATIVE_BEACON_H

#include <math.h>
#include <stdint.h>
#include <string.h>
#include <windows.h>
#include "hellforge_mod.h"
#include "hellforge_functions.h"
#include "hellforge_content.h"

#define CHAOS_ENTITY_STRATAGEM_BEACON  0x10631A43E2E7F735ull
#define CHAOS_NO_ENTITY_RVA            0x3483C20u
#define CHAOS_STRATAGEM_INFO_TABLE_RVA 0x37CB600u
#define CHAOS_STRATAGEM_INFO_LOOKUP_RVA 0x6AB408u
#define CHAOS_MAX_NATIVE_BEACONS       32
#define CHAOS_NATIVE_BEACON_MAX_AGE_S  14.0
#define CHAOS_NATIVE_BEACON_DROP_Z_M   3.4f

typedef struct ChaosNativeBeaconSlot {
    uint8_t active;
    uint8_t intercepted;
    uint8_t is_friendly;
    uint32_t entity;
    uint32_t strat_type;
    uint32_t no_thrower_id;
    float pos[3];
    double spawned_age;
} ChaosNativeBeaconSlot;

typedef struct ChaosNativeBeaconState {
    SRWLOCK lock;
    int lock_ready;
    int hook_queued;
    int hook_installed;
    int live_logged;
    int pin_refused_logged;
    uint32_t spawned_total;
    uint32_t intercepted_total;
    uint32_t passthrough_total;
    uint32_t pin_refused_total;
    ChaosNativeBeaconSlot slots[CHAOS_MAX_NATIVE_BEACONS];
} ChaosNativeBeaconState;

static ChaosNativeBeaconState g_chaos_beacons = {SRWLOCK_INIT};

/* Persistent 8-byte aligned original pointer passed to hf_hook_ActivateStratagemBeacon.
 * Per hellforge-src/native/mod-loader/functions.c & hooks.c, HellForge populates *original
 * asynchronously when game.dll finishes decoding ("waiting for the game's code") and rewrites
 * *original via InterlockedExchangePointer whenever another hook joins behind us in the chain. */
#if defined(__GNUC__) || defined(__clang__)
static HfFn_ActivateStratagemBeacon g_chaos_orig_activate __attribute__((aligned(8))) = NULL;
static uint8_t s_beacon_spawn_ctx[0x8A0] __attribute__((aligned(16)));
static uint8_t s_beacon_spawn_creation[0x58] __attribute__((aligned(8)));
#else
static __declspec(align(8)) HfFn_ActivateStratagemBeacon g_chaos_orig_activate = NULL;
static __declspec(align(16)) uint8_t s_beacon_spawn_ctx[0x8A0];
static __declspec(align(8)) uint8_t s_beacon_spawn_creation[0x58];
#endif

static inline HfFn_ActivateStratagemBeacon ChaosLoadOrigActivate(void)
{
    return (HfFn_ActivateStratagemBeacon)InterlockedCompareExchangePointer(
        (PVOID volatile*)&g_chaos_orig_activate, NULL, NULL);
}

static inline void ChaosBeaconEnsureLock(void)
{
    if (!g_chaos_beacons.lock_ready) {
        InitializeSRWLock(&g_chaos_beacons.lock);
        g_chaos_beacons.lock_ready = 1;
    }
}

static inline int ChaosBeaconHookReady(void)
{
    if (!g_chaos_beacons.hook_queued) return 0;
    if (ChaosLoadOrigActivate() == NULL) return 0;
    if (!g_chaos_beacons.hook_installed) {
        ChaosBeaconEnsureLock();
        int should_log = 0;
        AcquireSRWLockExclusive(&g_chaos_beacons.lock);
        g_chaos_beacons.hook_installed = 1;
        if (!g_chaos_beacons.live_logged) {
            g_chaos_beacons.live_logged = 1;
            should_log = 1;
        }
        ReleaseSRWLockExclusive(&g_chaos_beacons.lock);
        if (should_log && hf && hf->log && self) {
            hf->log(self, "CHAOS_BEACON_HOOK: live=1 priority=1000");
        }
    }
    return 1;
}

static inline int ChaosIsNeverInterceptedStratagemType(uint32_t type)
{
    return type == HF_STRATAGEM_REINFORCEMENT_BEACON ||
           type == HF_STRATAGEM_TUTORIAL_REINFORCEMENT_BEACON ||
           type == HF_STRATAGEM_SOSBEACON ||
           type == HF_STRATAGEM_RESUPPLY ||
           type == HF_STRATAGEM_DROPOFF_SEAFSQUAD ||
           type >= 150u;
}

/* Resolves the beacon entity ID for StratagemBeaconManager slot `element` (game.dll+0x6AB4D4..0x6AB4DC:
 * count at manager+0x38, descriptor pointer array at manager+0x60, entity u32 at desc+0x08). */
static uint32_t ChaosResolveBeaconManagerEntity(void* manager, int32_t element)
{
    if (!manager || element < 0 || element >= 1024) return 0u;
    uintptr_t mgr = (uintptr_t)manager;
    uint32_t count = 0u;
    uintptr_t descs = 0u, desc = 0u;
    uint32_t eid = 0u;
    if (!ReadMem(mgr + 0x38u, &count, sizeof count)) return 0u;
    if ((uint32_t)element >= count || count > 4096u) return 0u;
    if (!ReadPtr(mgr + 0x60u, &descs)) return 0u;
    if (!ReadPtr(descs + (uintptr_t)(uint32_t)element * 8u, &desc)) return 0u;
    if (!ReadMem(desc + 8u, &eid, sizeof eid)) return 0u;
    return (eid != 0u && eid != UINT32_MAX) ? eid : 0u;
}

static uint64_t ChaosHookActivateStratagemBeacon(void* manager, int32_t element, uint32_t thrower,
                                                 const float* position, void* record, uint32_t type,
                                                 uint64_t s7, uint64_t s8, uint64_t s9, uint64_t s10)
{
    ChaosBeaconEnsureLock();

    int matched = 0;
    uint32_t matched_eid = 0u;
    uint8_t matched_friendly = 0u;
    uint32_t total_intercepts = 0u;
    float px = 0.0f, py = 0.0f, pz = 0.0f;

    /* Physical Chaos beacons spawned via RequestEntitySpawn ALWAYS activate through StratagemBeaconManager
     * (element >= 0) using our whitelisted non-Reinforce/non-SEAF StratagemTypes. Synthetic calls (element < 0,
     * e.g. Heavy SEAF LAAT call-ins) and Reinforce / SOS / Resupply / SEAF Squad / custom mod stratagems
     * NEVER enter Chaos beacon matching and ALWAYS forward all 10 args straight through to orig. */
    if (element >= 0 && !ChaosIsNeverInterceptedStratagemType(type)) {
        uint32_t mgr_eid = ChaosResolveBeaconManagerEntity(manager, element);
        int have_pos = 0;
        if (position && PtrValid((uintptr_t)position)) {
            float tmp[3];
            if (ReadMem((uintptr_t)position, tmp, sizeof tmp) &&
                isfinite(tmp[0]) && isfinite(tmp[1]) && isfinite(tmp[2])) {
                px = tmp[0];
                py = tmp[1];
                pz = tmp[2];
                have_pos = 1;
            }
        }

        AcquireSRWLockExclusive(&g_chaos_beacons.lock);
        g_chaos_beacons.hook_installed = 1;
        if (mgr_eid != 0u) {
            /* Authoritative entity-ID match only: if mgr_eid != sl->entity, this is definitively a distinct
             * beacon entity (e.g. a player-thrown stratagem) and MUST NOT fall back to proximity matching. */
            for (int i = 0; i < CHAOS_MAX_NATIVE_BEACONS; ++i) {
                ChaosNativeBeaconSlot* sl = &g_chaos_beacons.slots[i];
                if (!sl->active || sl->intercepted) continue;
                if (sl->entity == mgr_eid) {
                    sl->intercepted = 1u;
                    matched = 1;
                    matched_eid = sl->entity;
                    matched_friendly = sl->is_friendly;
                    total_intercepts = ++g_chaos_beacons.intercepted_total;
                    break;
                }
            }
        } else if (have_pos) {
            /* Fallback only when manager descriptor could not be read (mgr_eid == 0u): strictly gated on
             * system no-thrower ID, exact StratagemType, and <= 4 m landing radius. */
            for (int i = 0; i < CHAOS_MAX_NATIVE_BEACONS; ++i) {
                ChaosNativeBeaconSlot* sl = &g_chaos_beacons.slots[i];
                if (!sl->active || sl->intercepted) continue;
                int system_thrower = (thrower == 0u || thrower == UINT32_MAX || thrower == sl->no_thrower_id);
                if (!system_thrower || sl->strat_type != type) continue;
                float dx = px - sl->pos[0];
                float dy = py - sl->pos[1];
                if (dx * dx + dy * dy <= 16.0f) {
                    sl->intercepted = 1u;
                    matched = 1;
                    matched_eid = sl->entity;
                    matched_friendly = sl->is_friendly;
                    total_intercepts = ++g_chaos_beacons.intercepted_total;
                    break;
                }
            }
        }
        if (!matched) {
            ++g_chaos_beacons.passthrough_total;
        }
        ReleaseSRWLockExclusive(&g_chaos_beacons.lock);
    } else {
        AcquireSRWLockExclusive(&g_chaos_beacons.lock);
        g_chaos_beacons.hook_installed = 1;
        ++g_chaos_beacons.passthrough_total;
        ReleaseSRWLockExclusive(&g_chaos_beacons.lock);
    }

    if (matched) {
        if (hf && hf->log && self) {
            hf->log(self,
                    "CHAOS_BEACON_INTERCEPT: entity=%u element=%d side=%s type=%u pos=(%.1f,%.1f,%.1f) total=%u",
                    matched_eid, (int)element, matched_friendly ? "friendly" : "enemy", type,
                    (double)px, (double)py, (double)pz, total_intercepts);
        }
        return 0ULL;
    }

    HfFn_ActivateStratagemBeacon orig = ChaosLoadOrigActivate();
    if (!orig && self) {
        orig = hf_fn_ActivateStratagemBeacon(self);
    }
    return orig ? orig(manager, element, thrower, position, record, type, s7, s8, s9, s10) : 0ULL;
}

static int ChaosInitNativeBeaconHook(const HfApi* api, HfMod* mod)
{
    ChaosBeaconEnsureLock();
    AcquireSRWLockExclusive(&g_chaos_beacons.lock);
    memset(g_chaos_beacons.slots, 0, sizeof g_chaos_beacons.slots);
    g_chaos_beacons.hook_queued = 0;
    g_chaos_beacons.hook_installed = 0;
    g_chaos_beacons.live_logged = 0;
    g_chaos_beacons.pin_refused_logged = 0;
    g_chaos_beacons.spawned_total = 0u;
    g_chaos_beacons.intercepted_total = 0u;
    g_chaos_beacons.passthrough_total = 0u;
    g_chaos_beacons.pin_refused_total = 0u;
    InterlockedExchangePointer((PVOID volatile*)&g_chaos_orig_activate, NULL);
    ReleaseSRWLockExclusive(&g_chaos_beacons.lock);

    if (!api || !mod ||
        api->size < offsetof(HfApi, hook_function) + sizeof(api->hook_function) ||
        !api->hook_function) {
        return 0;
    }
    int rc = hf_hook_ActivateStratagemBeacon(mod, ChaosHookActivateStratagemBeacon, &g_chaos_orig_activate, 1000);
    if (rc == 0) {
        AcquireSRWLockExclusive(&g_chaos_beacons.lock);
        g_chaos_beacons.hook_queued = 1;
        if (ChaosLoadOrigActivate() != NULL) {
            g_chaos_beacons.hook_installed = 1;
        }
        ReleaseSRWLockExclusive(&g_chaos_beacons.lock);
        return 1;
    }
    return 0;
}

/* Resolves live StratagemInfo** table (game.dll+0x6AB40F RIP displacement or fallback 0x37CB600) and picks an
 * always-valid Super Destroyer (delivery != 0, non-Eagle) vanilla StratagemType with matching beam color:
 *   - is_friendly == 1 -> row[0xD4] == 2 (Blue Support sky beam)
 *   - is_friendly == 0 -> row[0xD4] == 1 (Red Offensive sky beam) */
static uint32_t ChaosSelectBeaconStratagemType(uintptr_t gbase, int is_friendly)
{
    static const uint32_t kBlueCandidates[] = {
        HF_STRATAGEM_FX12_SHIELD_GENERATOR_RELAY,
        HF_STRATAGEM_EAT17_EXPENDABLE_ANTITANK,
        HF_STRATAGEM_MG43_MACHINE_GUN
    };
    static const uint32_t kRedCandidates[] = {
        HF_STRATAGEM_ORBITAL_PRECISION_STRIKE,
        HF_STRATAGEM_ORBITAL_GATLING_BARRAGE,
        HF_STRATAGEM_ORBITAL_AIRBURST_STRIKE,
        HF_STRATAGEM_ORBITAL_120MM_BARRAGE
    };
    const uint32_t* cands = is_friendly ? kBlueCandidates : kRedCandidates;
    size_t n_cands = is_friendly
                     ? (sizeof kBlueCandidates / sizeof kBlueCandidates[0])
                     : (sizeof kRedCandidates / sizeof kRedCandidates[0]);
    uint32_t want_beam = is_friendly ? 2u : 1u;

    if (gbase) {
        uintptr_t table_addr = gbase + CHAOS_STRATAGEM_INFO_TABLE_RVA;
        uint8_t insn[7];
        if (hf && hf->read_code &&
            hf->read_code(gbase + CHAOS_STRATAGEM_INFO_LOOKUP_RVA + 7u, insn, sizeof insn) == 0 &&
            insn[0] == 0x48u && insn[1] == 0x8Bu && insn[2] == 0x05u) {
            int32_t disp = 0;
            memcpy(&disp, insn + 3u, 4u);
            uintptr_t resolved = (uintptr_t)((intptr_t)(gbase + CHAOS_STRATAGEM_INFO_LOOKUP_RVA + 14u) + disp);
            if (PtrValid(resolved)) table_addr = resolved;
        }
        for (size_t i = 0; i < n_cands; ++i) {
            uint32_t st = cands[i];
            uintptr_t row = 0u;
            uint32_t delivery = 0u, beam = 0u;
            if (ReadPtr(table_addr + (uintptr_t)st * 8u, &row) &&
                ReadMem(row + 0x74u, &delivery, sizeof delivery) &&
                ReadMem(row + 0xD4u, &beam, sizeof beam) &&
                delivery != 0u && beam == want_beam) {
                return st;
            }
        }
    }
    return cands[0];
}

/* Optional nearby infantry spotter search (friendly SEAF or hostile Droid/Squid/Bug within 8..42 m of target_pos)
 * so the physical stratagem ball drops along a believable toss vector toward target_pos, with clean vertical drop
 * fallback when no spotter unit is nearby. */
static const char* ChaosPickBeaconDropPose(uintptr_t gbase, int is_friendly, const float target_pos[3],
                                           float out_spawn_pos[3])
{
    out_spawn_pos[0] = target_pos[0];
    out_spawn_pos[1] = target_pos[1];
    out_spawn_pos[2] = target_pos[2] + CHAOS_NATIVE_BEACON_DROP_Z_M;

    if (!gbase || !g_em_snap.valid) return "orbital_drop";
    uint32_t cap = g_em_snap.em_cap;
    if (cap > 512u) cap = 512u;
    for (uint32_t s = 0u; s < cap; ++s) {
        const uint8_t* p = g_em_snap.raw + (size_t)s * UK_EM_DESCRIPTOR_STRIDE;
        uint64_t res = 0ULL;
        uint32_t eid = 0u;
        memcpy(&res, p + 0u, 8u);
        memcpy(&eid, p + 8u, 4u);
        if (!res || !eid || eid == UINT32_MAX || eid == g_em_snap.invalid_entity) continue;
        if (res == CHAOS_ENTITY_AVATAR || ChaosIsProvenNonWalkingResource(res)) continue;
        int fam = ChaosEnemyFamilyEx(res);
        if (is_friendly ? (fam >= 0) : (fam < 0)) continue;
        float upos[3];
        if (!EntityPosition(gbase, eid, upos)) continue;
        float dx = target_pos[0] - upos[0];
        float dy = target_pos[1] - upos[1];
        float d2 = dx * dx + dy * dy;
        if (d2 >= 64.0f && d2 <= 1764.0f) {
            float d = sqrtf(d2);
            /* Step 0.65 m back toward the spotter so the ball settles right onto target_pos */
            out_spawn_pos[0] = target_pos[0] - (dx / d) * 0.65f;
            out_spawn_pos[1] = target_pos[1] - (dy / d) * 0.65f;
            out_spawn_pos[2] = target_pos[2] + CHAOS_NATIVE_BEACON_DROP_Z_M;
            return is_friendly ? "seaf_toss" : "enemy_spotter_toss";
        }
    }
    return "grounded_drop";
}

static void ChaosLogBeaconRefusedOnce(const char* reason)
{
    ChaosBeaconEnsureLock();
    int should_log = 0;
    uint32_t total_refused = 0u;
    AcquireSRWLockExclusive(&g_chaos_beacons.lock);
    total_refused = ++g_chaos_beacons.pin_refused_total;
    if (!g_chaos_beacons.pin_refused_logged) {
        g_chaos_beacons.pin_refused_logged = 1;
        should_log = 1;
    }
    ReleaseSRWLockExclusive(&g_chaos_beacons.lock);
    if (should_log && hf && hf->log && self) {
        hf->log(self, "CHAOS_BEACON_PIN_REFUSED: reason=%s hook_installed=%d pins_ok=%d total=%u",
                reason ? reason : "unknown", g_chaos_beacons.hook_installed, g_pins_ok, total_refused);
    }
}

static int ChaosSpawnNativeBeacon(uintptr_t gbase, int is_friendly, const float target_pos[3], double now_age)
{
    if (!Host() || !target_pos ||
        !isfinite(target_pos[0]) || !isfinite(target_pos[1]) || !isfinite(target_pos[2])) {
        return 0;
    }
    ChaosBeaconEnsureLock();
    if (!gbase || !g_pins_ok) {
        ChaosLogBeaconRefusedOnce("code_pins_unverified");
        return 0;
    }
    if (!ChaosBeaconHookReady()) {
        ChaosLogBeaconRefusedOnce("activate_hook_not_installed");
        return 0;
    }
    uint32_t reserve_floor = g_em_snap.gwnav_reserve ? g_em_snap.gwnav_reserve : UK_EM_RESERVE_SLOTS;
    if (!g_em_snap.valid || !g_em_snap.em_root || g_em_snap.free_slots < reserve_floor + 10u) {
        return 0;
    }
#ifndef CHAOS_UNIT_TEST
    {
        uint16_t ctor_ready = 0u;
        if (!ReadMem(g_em_snap.em_root + 0xF3F828u, &ctor_ready, sizeof ctor_ready) || ctor_ready != 1u) {
            return 0;
        }
    }
#endif

    uint32_t strat_type = ChaosSelectBeaconStratagemType(gbase, is_friendly ? 1 : 0);
    uint32_t no_thrower = ReadU32(gbase + CHAOS_NO_ENTITY_RVA, 0xFFFFFFFFu);
    int32_t elem_zero = 0;
    float spawn_pos[3];
    const char* source_tag = ChaosPickBeaconDropPose(gbase, is_friendly ? 1 : 0, target_pos, spawn_pos);

    AcquireSRWLockExclusive(&g_chaos_beacons.lock);
    int slot_idx = -1;
    int oldest_idx = 0;
    double oldest_age = 1e30;
    for (int i = 0; i < CHAOS_MAX_NATIVE_BEACONS; ++i) {
        if (!g_chaos_beacons.slots[i].active) {
            slot_idx = i;
            break;
        }
        if (g_chaos_beacons.slots[i].spawned_age < oldest_age) {
            oldest_age = g_chaos_beacons.slots[i].spawned_age;
            oldest_idx = i;
        }
    }
    if (slot_idx < 0) slot_idx = oldest_idx;

    memset(s_beacon_spawn_ctx, 0, sizeof s_beacon_spawn_ctx);
    memset(s_beacon_spawn_creation, 0, sizeof s_beacon_spawn_creation);
    s_beacon_spawn_creation[0] = 1u;
    {
        uint32_t unit_sentinel = 0x7FFFu;
        memcpy(s_beacon_spawn_creation + 4u, &unit_sentinel, 4u);
    }
    memcpy(s_beacon_spawn_ctx + 0x398u, &strat_type, sizeof strat_type);
    memcpy(s_beacon_spawn_ctx + 0x39Cu, &elem_zero, sizeof elem_zero);
    memcpy(s_beacon_spawn_ctx + 0x3A0u, &no_thrower, sizeof no_thrower);
    memcpy(s_beacon_spawn_ctx + 0x3C8u, target_pos, 12u);

    float transform[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        spawn_pos[0], spawn_pos[1], spawn_pos[2], 1.0f
    };
    memcpy(s_beacon_spawn_creation + 8u, transform, sizeof transform);
    void* ctx_ptr = s_beacon_spawn_ctx;
    memcpy(s_beacon_spawn_creation + 0x48u, &ctx_ptr, sizeof ctx_ptr);

    uint32_t spawned_eid = 0u;
    CallRequestEntitySpawn(gbase, &spawned_eid, CHAOS_ENTITY_STRATAGEM_BEACON, s_beacon_spawn_creation);
    if (spawned_eid == 0u || spawned_eid == UINT32_MAX) {
        ReleaseSRWLockExclusive(&g_chaos_beacons.lock);
        return 0;
    }

    ChaosNativeBeaconSlot* sl = &g_chaos_beacons.slots[slot_idx];
    sl->active = 1u;
    sl->intercepted = 0u;
    sl->is_friendly = is_friendly ? 1u : 0u;
    sl->entity = spawned_eid;
    sl->strat_type = strat_type;
    sl->no_thrower_id = no_thrower;
    memcpy(sl->pos, target_pos, 12u);
    sl->spawned_age = isfinite(now_age) ? now_age : 0.0;
    uint32_t total_spawned = ++g_chaos_beacons.spawned_total;
    ReleaseSRWLockExclusive(&g_chaos_beacons.lock);

    if (hf && hf->log && self) {
        hf->log(self,
                "CHAOS_BEACON_SPAWN: entity=%u side=%s beam=%s type=%u source=%s pos=(%.1f,%.1f,%.1f) total=%u",
                spawned_eid,
                is_friendly ? "friendly" : "enemy",
                is_friendly ? "blue" : "red",
                strat_type,
                source_tag,
                (double)target_pos[0], (double)target_pos[1], (double)target_pos[2],
                total_spawned);
    }
    return 1;
}

/* Prunes dead or expired entries from g_chaos_beacons.slots[]. Note: StratagemBeaconManager::Tick
 * (game.dll+0x6ABCD8 -> 0xFDC310) owns physical beacon entity teardown after ChaosHookActivateStratagemBeacon
 * returns 0, so we never call RemoveEntity behind StratagemBeaconManager's back during live ticks. */
static void ChaosServiceNativeBeacons(uintptr_t gbase, double now_age, int force_clear)
{
    (void)gbase;
    (void)ChaosBeaconHookReady();
    ChaosBeaconEnsureLock();
    AcquireSRWLockExclusive(&g_chaos_beacons.lock);
    for (int i = 0; i < CHAOS_MAX_NATIVE_BEACONS; ++i) {
        ChaosNativeBeaconSlot* sl = &g_chaos_beacons.slots[i];
        if (!sl->active) continue;
        if (force_clear || !EntityAlive(sl->entity, NULL) ||
            (isfinite(now_age) && (now_age - sl->spawned_age) >= CHAOS_NATIVE_BEACON_MAX_AGE_S)) {
            memset(sl, 0, sizeof *sl);
        }
    }
    if (force_clear) {
        g_chaos_beacons.pin_refused_logged = 0;
    }
    ReleaseSRWLockExclusive(&g_chaos_beacons.lock);
}

#endif

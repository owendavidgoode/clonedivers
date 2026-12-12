/* Native StratagemBall beam/HUD telegraph, Build 25480438 (Carbon A.1 Option A).
 * Spawn 16F397CA5F51F271, stick through +6A2A30, and suppress ONLY the
 * exact child beacon via beacon_entity / parent_ball. Never use proximity matching.
 * Tactical air runs use red/blue beams; surprise skybox orbitals stay beacon-free.
 * Both owned entities are removed at completion, expiry, or mission teardown. */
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
#define CHAOS_NATIVE_BEACON_MIN_VIS_S  5.5
#define CHAOS_NATIVE_BEACON_MAX_AGE_S  14.0


typedef struct ChaosNativeBeaconSlot {
    uint8_t active;
    uint8_t intercepted;
    uint8_t is_friendly;
    uint8_t stuck, cancelled;
    uint32_t mission, serial, system_thrower;
    uint32_t ball_entity, beacon_entity;
    uint32_t strat_type;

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
    volatile LONG passthrough_total;
    volatile LONG protected_total;
    uint32_t serial;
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
#else
static __declspec(align(8)) HfFn_ActivateStratagemBeacon g_chaos_orig_activate = NULL;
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

/* Resolves authoritative parent StratagemBall entity ID copied from beacon_ctx+0x3B4 into
 * beacon_state[element]+0x3F4 (game.dll+0x6A1C43..0x6A1C46, +0x6A8F79..0x6A8F86; record == state+0x40). */
static uint32_t ChaosResolveBeaconParentBall(void* manager, int32_t element, void* record)
{
    uintptr_t states = 0u;
    uint32_t count = 0u, ball = 0u;
    if (manager && element >= 0 && element < 1024 &&
        ReadMem((uintptr_t)manager + 0x38u, &count, sizeof count) &&
        (uint32_t)element < count && count <= 4096u &&
        ReadPtr((uintptr_t)manager + 0x68u, &states) &&
        ReadMem(states + (uintptr_t)(uint32_t)element * 0x8E8u + 0x3F4u, &ball, sizeof ball) &&
        ball != 0u && ball != UINT32_MAX) {
        return ball;
    }
#ifndef CHAOS_UNIT_TEST
    if (record && PtrValid((uintptr_t)record) &&
        ReadMem((uintptr_t)record + 0x3B4u, &ball, sizeof ball) &&
        ball != 0u && ball != UINT32_MAX) {
        return ball;
    }
#else
    (void)record;
#endif
    return 0u;
}

static uint64_t ChaosHookActivateStratagemBeacon(void* manager, int32_t element, uint32_t thrower,
                                                 const float* position, void* record, uint32_t type,
                                                 uint64_t s7, uint64_t s8, uint64_t s9, uint64_t s10)
{
    /* The engine owns validation, teammate selection and tickets. A legal
     * or denied player call goes through the native chain exactly once,
     * even while a synthetic slot is held on another thread. */
    if (element < 0 || ChaosIsNeverInterceptedStratagemType(type)) {
        InterlockedIncrement(&g_chaos_beacons.protected_total);
        InterlockedIncrement(&g_chaos_beacons.passthrough_total);
        HfFn_ActivateStratagemBeacon original=ChaosLoadOrigActivate();
        if (!original && self) original=hf_fn_ActivateStratagemBeacon(self);
        return original ? original(manager,element,thrower,position,record,type,s7,s8,s9,s10) : 0ULL;
    }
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
    {
        uint32_t mgr_eid = ChaosResolveBeaconManagerEntity(manager, element);
        uint32_t parent_ball = ChaosResolveBeaconParentBall(manager, element, record);
        AcquireSRWLockExclusive(&g_chaos_beacons.lock);
        g_chaos_beacons.hook_installed = 1;
        if (mgr_eid != 0u || parent_ball != 0u) {
            /* Authoritative entity-ID / parent-ball match only: if neither beacon_entity nor parent_ball matches,
             * this is definitively a distinct beacon entity (e.g. a player-thrown stratagem) and MUST NOT fall back
             * to proximity matching. */
            for (int i = 0; i < CHAOS_MAX_NATIVE_BEACONS; ++i) {
                ChaosNativeBeaconSlot* sl = &g_chaos_beacons.slots[i];
                if (!sl->active || sl->strat_type != type ||
                    (thrower && thrower != UINT32_MAX && thrower != sl->system_thrower)) continue;
                if ((mgr_eid != 0u && sl->beacon_entity != 0u && sl->beacon_entity == mgr_eid) ||
                    (parent_ball != 0u && sl->ball_entity != 0u && sl->ball_entity == parent_ball)) {
                    int first_hit = !sl->intercepted;
                    if (mgr_eid != 0u) sl->beacon_entity = mgr_eid;
                    sl->intercepted = 1u;
                    matched = 1;
                    matched_eid = sl->beacon_entity ? sl->beacon_entity : sl->ball_entity;
                    matched_friendly = sl->is_friendly;
                    px = sl->pos[0]; py = sl->pos[1]; pz = sl->pos[2];
                    if (first_hit) {
                        total_intercepts = ++g_chaos_beacons.intercepted_total;
                    } else {
                        total_intercepts = 0u; /* already logged once; keep suppressing during 5.5s sky-beam linger */
                    }
                    break;
                }
            }
        }
        if (!matched) {
            InterlockedIncrement(&g_chaos_beacons.passthrough_total);
        }
        ReleaseSRWLockExclusive(&g_chaos_beacons.lock);
    }

    if (matched) {
        if (total_intercepts > 0u && hf && hf->log && self) {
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

    uintptr_t mgr=0;
    if (!ReadPtr(gbase+CHAOS_BALL_MANAGER_RVA,&mgr)) {
        ChaosLogBeaconRefusedOnce("ball_mgr_null");
        return 0;
    }
#ifndef CHAOS_UNIT_TEST
    if (!ChaosCarbonPin(gbase,0x6A2A30,kCarbonStickPin,16)) {
        ChaosLogBeaconRefusedOnce("stick_pin_mismatch");
        return 0;
    }
#else
    if (!g_test_ball_stick) return 0;
#endif
    uint32_t strat_type=ChaosSelectBeaconStratagemType(gbase,is_friendly);
    int index=-1;
    AcquireSRWLockExclusive(&g_chaos_beacons.lock);
    for (int i=0;i<CHAOS_MAX_NATIVE_BEACONS;++i) if (!g_chaos_beacons.slots[i].active) { index=i; break; }
    if (index<0) { ReleaseSRWLockExclusive(&g_chaos_beacons.lock); return 0; }
    ChaosNativeBeaconSlot* sl=&g_chaos_beacons.slots[index];
    memset(sl,0,sizeof *sl); sl->active=1;
    if (!++g_chaos_beacons.serial) ++g_chaos_beacons.serial;
    sl->mission=g_mission_epoch;
    sl->serial=g_chaos_beacons.serial;
    ReleaseSRWLockExclusive(&g_chaos_beacons.lock);
    uint8_t ball_ctx[0x980]={0};
    ball_ctx[0]=1;
    uint32_t sentinel=0x7FFFu,loadout=UINT32_MAX,no_ent=ReadU32(gbase+CHAOS_NO_ENTITY_RVA,UINT32_MAX);
    uintptr_t ctx=(uintptr_t)(ball_ctx+0x80u);
    float tf[16]={1,0,0,0,0,1,0,0,0,0,1,0,target_pos[0],target_pos[1],target_pos[2],1};
    memcpy(ball_ctx+4,&sentinel,4); memcpy(ball_ctx+8,tf,64); memcpy(ball_ctx+0x48,&ctx,8);
    memcpy((void*)(ctx+0x398),&strat_type,4); memcpy((void*)(ctx+0x39C),&loadout,4);
    memcpy((void*)(ctx+0x3A0),&no_ent,4); memcpy((void*)(ctx+0x3A4),&no_ent,4);
    memcpy((void*)(ctx+0x3A8),target_pos,12);
    uint32_t ball=0,slot=0,child=0;
    int stuck=0;
    int found_in_mgr=0;
    uint32_t total_cnt=0u;
    uint8_t flags[2]={0};
    CallRequestEntitySpawn(gbase,&ball,CHAOS_ENTITY_STRATAGEM_BALL,ball_ctx);
    if (!ball || ball==UINT32_MAX || (no_ent && ball==no_ent)) {
        AcquireSRWLockExclusive(&g_chaos_beacons.lock);
        memset(sl,0,sizeof *sl);
        ReleaseSRWLockExclusive(&g_chaos_beacons.lock);
        return 0;
    }
    /* Stick can synchronously activate the marker. Publish the attempt
     * first, without holding the lock during any engine call. */
    AcquireSRWLockExclusive(&g_chaos_beacons.lock);
    sl->ball_entity=ball;
    sl->system_thrower=no_ent;
    sl->is_friendly=(uint8_t)!!is_friendly;
    sl->strat_type=strat_type;
    sl->spawned_age=now_age;
    memcpy(sl->pos,target_pos,12);
    ReleaseSRWLockExclusive(&g_chaos_beacons.lock);
    /* RequestEntitySpawn may populate StratagemBallManager synchronously (unit tests) or on the
     * next component flush tick (live engine). Call StickToGround once now (no-op if not in mgr+0x30
     * yet); if materialized in mgr+0x30, verify latches immediately, else defer stick to next tick. */
#ifdef CHAOS_UNIT_TEST
    g_test_ball_stick((void*)mgr,ball,target_pos);
#else
    ((StratagemBallStickFn)(gbase+0x6A2A30))((void*)mgr,ball,target_pos);
#endif
    uintptr_t state=0,net=0;
    total_cnt=ReadU32(mgr+0x18,0);
    found_in_mgr=(HashFindU32(mgr+0x30,ball,&slot) && slot<total_cnt);
    if (found_in_mgr && ReadPtr(mgr+0x50,&state) && ReadPtr(mgr+0x60,&net)) {
        child=ReadU32(state+slot*0x4Cu+0x3Cu,0);
        if (child==UINT32_MAX || (no_ent && child==no_ent)) child=0u;
        /* The native stick call owns replication; verify its two latches at the exact 40-byte stride. */
        stuck=ReadMem(net+slot*CHAOS_BALL_NET_STRIDE,flags,2) && flags[0] && flags[1];
    }
    AcquireSRWLockExclusive(&g_chaos_beacons.lock);
    if (child) sl->beacon_entity=child;
    sl->is_friendly=(uint8_t)!!is_friendly; sl->stuck=(uint8_t)!!stuck;
    sl->strat_type=strat_type;
    sl->spawned_age=now_age; memcpy(sl->pos,target_pos,12);
    if (found_in_mgr && !stuck) {
        uintptr_t em=0;
        ReleaseSRWLockExclusive(&g_chaos_beacons.lock);
        if (hf && hf->log && self && g_chaos_beacons.pin_refused_total < 6u) {
            hf->log(self, "CHAOS_BEACON_FAIL: ball=%u no_ent=%u slot=%u total=%u child=%u f0=%u f1=%u strat=%u",
                    ball, no_ent, slot, total_cnt, child, (unsigned)flags[0], (unsigned)flags[1], strat_type);
            ++g_chaos_beacons.pin_refused_total;
        }
        if (ReadPtr(gbase+CHAOS_ENTITIES_RVA,&em)) {
            if (child && child!=UINT32_MAX) CallRemoveEntity(gbase,(void*)em,child);
            if (ball && ball!=UINT32_MAX) CallRemoveEntity(gbase,(void*)em,ball);
        }
        AcquireSRWLockExclusive(&g_chaos_beacons.lock);
        memset(sl,0,sizeof *sl);
        ReleaseSRWLockExclusive(&g_chaos_beacons.lock); return 0;
    }
    ++g_chaos_beacons.spawned_total;
    ReleaseSRWLockExclusive(&g_chaos_beacons.lock);
    hf->log(self,"CHAOS_BEACON_SPAWN: ball=%u entity=%u stuck=%d side=%s type=%u",
            ball,child,stuck,is_friendly?"friendly":"enemy",strat_type);
    return 1;
}
/* Retain exact child ownership until both native entities have been removed.
 * Also completes deferred StratagemBall_StickToGround on the frame the entity materializes. */
static void ChaosServiceNativeBeacons(uintptr_t gbase,double now_age,int force_clear)
{
    (void)ChaosBeaconHookReady();
    ChaosBeaconEnsureLock();
    uintptr_t mgr=0;
    int mgr_ok=(gbase && ReadPtr(gbase+CHAOS_BALL_MANAGER_RVA,&mgr));
    uint32_t no_ent=gbase ? ReadU32(gbase+CHAOS_NO_ENTITY_RVA,UINT32_MAX) : UINT32_MAX;
    for (int i=0;i<CHAOS_MAX_NATIVE_BEACONS;++i) {
        AcquireSRWLockExclusive(&g_chaos_beacons.lock);
        ChaosNativeBeaconSlot copy=g_chaos_beacons.slots[i];
        int need_stick=(copy.active && !copy.stuck && !force_clear && !copy.intercepted &&
                        copy.ball_entity && copy.ball_entity!=UINT32_MAX);
        int stick_timed_out=(need_stick && isfinite(now_age) && now_age-copy.spawned_age>=2.0);
        int visible_done=(!isfinite(now_age) || now_age-copy.spawned_age>=CHAOS_NATIVE_BEACON_MIN_VIS_S);
        int expire=copy.active && (force_clear || copy.cancelled || copy.mission!=g_mission_epoch ||
            !isfinite(now_age) || now_age<copy.spawned_age || (copy.intercepted && visible_done) || stick_timed_out ||
            (isfinite(now_age) && now_age-copy.spawned_age>=CHAOS_NATIVE_BEACON_MAX_AGE_S));
        ReleaseSRWLockExclusive(&g_chaos_beacons.lock);
        if (need_stick && !expire && mgr_ok) {
            uint32_t slot=0,total_cnt=ReadU32(mgr+0x18,0);
            if (HashFindU32(mgr+0x30,copy.ball_entity,&slot) && slot<total_cnt) {
#ifdef CHAOS_UNIT_TEST
                if (g_test_ball_stick) g_test_ball_stick((void*)mgr,copy.ball_entity,copy.pos);
#else
                if (ChaosCarbonPin(gbase,0x6A2A30,kCarbonStickPin,16)) {
                    ((StratagemBallStickFn)(gbase+0x6A2A30))((void*)mgr,copy.ball_entity,copy.pos);
                }
#endif
                uintptr_t state=0,net=0;
                uint32_t child=0;
                uint8_t flags[2]={0};
                int stuck=0;
                total_cnt=ReadU32(mgr+0x18,0);
                if (HashFindU32(mgr+0x30,copy.ball_entity,&slot) && slot<total_cnt &&
                    ReadPtr(mgr+0x50,&state) && ReadPtr(mgr+0x60,&net)) {
                    child=ReadU32(state+slot*0x4Cu+0x3Cu,0);
                    if (child==UINT32_MAX || (no_ent && child==no_ent)) child=0u;
                    stuck=ReadMem(net+slot*CHAOS_BALL_NET_STRIDE,flags,2) && flags[0] && flags[1];
                }
                if (stuck) {
                    AcquireSRWLockExclusive(&g_chaos_beacons.lock);
                    if (g_chaos_beacons.slots[i].active && g_chaos_beacons.slots[i].ball_entity==copy.ball_entity) {
                        g_chaos_beacons.slots[i].stuck=1;
                        if (child) g_chaos_beacons.slots[i].beacon_entity=child;
                    }
                    ReleaseSRWLockExclusive(&g_chaos_beacons.lock);
                    if (hf && hf->log && self) {
                        hf->log(self,"CHAOS_BEACON_STICK: ball=%u slot=%u child=%u side=%s type=%u",
                                copy.ball_entity,slot,child,copy.is_friendly?"friendly":"enemy",copy.strat_type);
                    }
                    continue;
                } else {
                    if (hf && hf->log && self && g_chaos_beacons.pin_refused_total < 6u) {
                        hf->log(self,"CHAOS_BEACON_STICK_FAIL: ball=%u slot=%u total=%u f0=%u f1=%u",
                                copy.ball_entity,slot,total_cnt,(unsigned)flags[0],(unsigned)flags[1]);
                        ++g_chaos_beacons.pin_refused_total;
                    }
                    expire=1;
                }
            }
        }
        if (!expire) continue;
        uintptr_t em=0;
        if (!gbase || !ReadPtr(gbase+CHAOS_ENTITIES_RVA,&em)) {
            if (force_clear) {
                AcquireSRWLockExclusive(&g_chaos_beacons.lock);
                if (g_chaos_beacons.slots[i].serial==copy.serial) memset(&g_chaos_beacons.slots[i],0,sizeof copy);
                ReleaseSRWLockExclusive(&g_chaos_beacons.lock);
            }
            continue;
        }
        if (copy.beacon_entity && copy.beacon_entity!=UINT32_MAX) CallRemoveEntity(gbase,(void*)em,copy.beacon_entity);
        if (copy.ball_entity && copy.ball_entity!=UINT32_MAX) CallRemoveEntity(gbase,(void*)em,copy.ball_entity);
        AcquireSRWLockExclusive(&g_chaos_beacons.lock);
        if (g_chaos_beacons.slots[i].serial==copy.serial) memset(&g_chaos_beacons.slots[i],0,sizeof copy);
        ReleaseSRWLockExclusive(&g_chaos_beacons.lock);
    }
    if (force_clear) g_chaos_beacons.pin_refused_logged=0;
}
#endif

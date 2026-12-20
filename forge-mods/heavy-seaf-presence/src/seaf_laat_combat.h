/* Host-authoritative non-extraction SEAF LAAT approach fire, landing safety,
 * and multi-stage ballistic crash sequence for Heavy SEAF Presence (build 25480438, SDK 20).
 *
 * SAFETY INVARIANTS:
 *   1. Strictly gated to non-extraction SEAF reinforcement shuttles ONLY:
 *        - 0x3EC790806D0B0540ULL (Stratagem 116 SEAF reinforcement shuttle)
 *        - 0xA56F9F7E8CD25D04ULL (Native modifier-1401 SEAF dropship)
 *   2. Explicitly excludes and NEVER modifies, damages, moves, or removes:
 *        - Extraction Pelican-1 (0xEF3A4136B21592CBULL / behaviour 202)
 *        - Vehicle Cargo LAAT/c (0x75BE82ED8592A6B3ULL)
 *        - Pelican Chin Turret (0x8365609B35EF6672ULL)
 *        - Extraction stratagem beacons (7, 98, 111, 148)
 *   3. Kills/removes confirmed still-seated PassengerComponent (0x3326CC0) SEAF troopers BEFORE
 *      calling RemoveEntity (0xFDC310) on the crashed shuttle hull (deferring hull removal on
 *      transient read failure), preserves unloaded ground troopers (including uphill), and never
 *      spawns hidden Cyborg wreck units.
 */
#ifndef HEAVY_SEAF_LAAT_COMBAT_H
#define HEAVY_SEAF_LAAT_COMBAT_H

#include <xmmintrin.h>

#define HEAVY_LAAT_RES_STRAT116        0x3EC790806D0B0540ULL
#define HEAVY_LAAT_RES_MOD1401         0xA56F9F7E8CD25D04ULL
#define HEAVY_RES_EXTRACTION_PELICAN   0xEF3A4136B21592CBULL
#define HEAVY_RES_VEHICLE_TRANSPORT    0x75BE82ED8592A6B3ULL
#define HEAVY_RES_PELICAN_TURRET       0x8365609B35EF6672ULL
#define HEAVY_EXTRACTION_BEHAVIOUR_ID  202

#define HEAVY_LAAT_HEALTH_STRIDE       22096u
#define HEAVY_LAAT_COMBAT_MAX_HP       1800
#define HEAVY_LAAT_RAMP_PROTECT_MIN_HP 420
#define HEAVY_LAAT_CRASH_THRESHOLD_HP  360
#define HEAVY_LAAT_UNTARGETED_BIT      (1ULL << 35)

#define HEAVY_LAAT_PKG_THRUSTER_EXP    0xFB0EBE9BDEE158D6ULL

#define HEAVY_SET_VELOCITY_RVA         0x04A7550u
#define HEAVY_BEHAVIOUR_FACE_RVA       0x04C1530u
#define HEAVY_MOVE_OBJECT_RVA          0x059FED0u
#define HEAVY_MARK_REPLICATED_RVA      0x08449B0u

#define HEAVY_MAX_TRACKED_LAATS        HEAVY_MAX_INFLIGHT_SHUTTLES

struct HeavyBehaviourCtx {
    void* entity;
    uint8_t* p;
};

typedef void (*HeavySetVelocityFn)(void* unused, uint32_t entity, const float* velocity);
typedef void (*HeavyMarkReplicatedFn)(void* unused, uint32_t entity, uint32_t mask);
typedef void (*HeavyMoveObjectFn)(void* motion, uint32_t index, float dt, uint64_t r9, uint64_t s5, uint64_t s6);
typedef void (*HeavyBehaviourFaceFn)(HeavyBehaviourCtx* ctx, const float* direction);

#ifdef HEAVY_SEAF_UNIT_TEST
static HeavySetVelocityFn g_test_set_velocity_override;
static HeavyMarkReplicatedFn g_test_mark_replicated_override;
static HeavyMoveObjectFn g_test_move_object_override;
static HeavyBehaviourFaceFn g_test_behaviour_face_override;
#endif

static inline int HeavyIsExcludedExtractionStratagem(uint32_t strat_type)
{
    return (strat_type == 7u || strat_type == 98u || strat_type == 111u || strat_type == 148u) ? 1 : 0;
}

static inline int HeavyIsExcludedPelicanResource(uint64_t res)
{
    return (res == HEAVY_RES_EXTRACTION_PELICAN ||
            res == HEAVY_RES_VEHICLE_TRANSPORT ||
            res == HEAVY_RES_PELICAN_TURRET) ? 1 : 0;
}

static inline int HeavyIsShootableSeafLaatResource(uint64_t res)
{
    if (res == 0ULL || HeavyIsExcludedPelicanResource(res)) return 0;
    return (res == HEAVY_LAAT_RES_STRAT116 || res == HEAVY_LAAT_RES_MOD1401) ? 1 : 0;
}

/* Tri-state open-addressed map lookup:
 *   1  = key found (*out_index valid)
 *   0  = key cleanly absent (all reads succeeded)
 *  -1  = invalid table metadata or memory read error */
static inline int HeavyMapLookupChecked(uintptr_t table, uint32_t buckets, uint32_t empty,
                                        uint32_t mult, uint32_t key, uint32_t* out_index)
{
    if (out_index) *out_index = 0xFFFFFFFFu;
    if (table < 0x10000u || buckets == 0u || buckets > 65536u || (buckets & (buckets - 1u)) != 0u) {
        return -1;
    }
    if (key == empty) return 0;
    for (uint32_t n = 0u; n < buckets; ++n) {
        uint32_t pair[2] = {0};
        if (!ApiRd(table + (uintptr_t)((key * mult + n) & (buckets - 1u)) * 8u, pair, 8u)) {
            return -1;
        }
        if (pair[0] == key) {
            if (pair[1] == 0xFFFFFFFFu) return 0;
            if (out_index) *out_index = pair[1];
            return 1;
        }
        if (pair[0] == empty) return 0;
    }
    return 0;
}

struct HeavyLaatTemplateBackup {
    uint64_t resource;
    uintptr_t record;
    int held;
    int32_t orig_health;
    uint32_t orig_main_armor;
    float orig_explosive_pct;
    uint32_t orig_zone_armor[4];
    float orig_zone_main_share[4];
};

static HeavyLaatTemplateBackup g_laat_tpl_backups[2] = {
    { HEAVY_LAAT_RES_STRAT116, 0u, 0, 0, 0u, 0.0f, {0}, {0} },
    { HEAVY_LAAT_RES_MOD1401,  0u, 0, 0, 0u, 0.0f, {0}, {0} }
};

enum HeavyLaatTrackState {
    HEAVY_LAAT_SLOT_FREE      = 0,
    HEAVY_LAAT_SLOT_AIRBORNE  = 1,
    HEAVY_LAAT_SLOT_CRASHING  = 2,
    HEAVY_LAAT_SLOT_DEPARTING = 3
};

struct HeavyTrackedLaat {
    int state;
    uint32_t entity;
    uint64_t resource;
    int32_t combat_hp;
    int32_t last_hm_hp;
    int have_hm_hp;
    int crash_is_takeoff;
    int untargeted_cleared;
    int ever_released_cargo;
    uint8_t launch_fx_spawned;
    uint8_t launch_fx_attempts;
    uint8_t impact_fx_stage;
    uint8_t impact_fx_retries;
    int manifest_resolved;
    unsigned manifest_cleared;
    int from_spawn_event;
    int in_admitted_scope;
    int reservation_bound;
    int ambiguous_origin;
    ULONGLONG spawn_ms;
    uint64_t orig_bhv_flags;
    float age_s;
    float next_fire_s;
    unsigned bolts;
    float heading[2];
    float next_check_s;
    unsigned diversion_attempt;
    bool holding;
    float resume_height;
    float depart_age_s;
    float ground_z;
    int have_anchor;
    float anchor_pos[3];
    float crash_origin[3];
    float crash_pos[3];
    float base_vx;
    float base_vy;
    float initial_vz;
    float crash_gravity;
    float crash_elapsed_s;
    float crash_duration_s;
    float next_trail_exp_s;
    float initial_yaw_rad;
    float spin_yaw_rad;
    unsigned trail_step;
};

struct HeavyPendingLaatSpawn {
    uint32_t entity;
    uint64_t resource;
    ULONGLONG spawn_ms;
    int in_admitted_scope;
    int ambiguous_origin;
};

struct HeavyPendingFlagRestore {
    int active;
    uint32_t entity;
    uint64_t resource;
    uint64_t orig_bit;
};

struct HeavyLaatCrashPubSlot {
    uint32_t entity;
    uint64_t resource;
    float pos[3];
    float elapsed_s;
    float duration_s;
    float spin_yaw_rad;
    int active;
};

struct HeavyLaatCrashPubTable {
    HeavyLaatCrashPubSlot slots[HEAVY_MAX_TRACKED_LAATS];
    unsigned count;
    int host_mission_authorized;
};

// A transient read can retire a slot before the next EM sweep rediscovers its 1 HP hull.
struct HeavyLaatLaunchFxEntry { uint32_t entity; uint64_t resource; };
static HeavyLaatLaunchFxEntry g_laat_launch_fx_ring[16];
static uint32_t g_laat_launch_fx_cursor;

static bool HeavyLaatHasLaunchedFx(uint32_t eid, uint64_t res)
{
    for (const auto& entry : g_laat_launch_fx_ring)
        if (entry.entity == eid && entry.resource == res) return true;
    return false;
}

static void HeavyLaatRecordLaunchedFx(uint32_t eid, uint64_t res)
{
    g_laat_launch_fx_ring[g_laat_launch_fx_cursor] = {eid, res};
    g_laat_launch_fx_cursor = (g_laat_launch_fx_cursor + 1u) % 16u;
}

static void HeavyLaatClearLaunchFx()
{
    memset(g_laat_launch_fx_ring, 0, sizeof g_laat_launch_fx_ring);
    g_laat_launch_fx_cursor = 0;
}

static HeavyTrackedLaat g_tracked_laats[HEAVY_MAX_TRACKED_LAATS];
static HeavyPendingFlagRestore g_laat_flag_restores[64u];
static SRWLOCK g_laat_crash_srw = SRWLOCK_INIT;
static HeavyLaatCrashPubTable g_laat_crash_pub_table;
static volatile LONG g_laat_crash_pub_active;
// Every publication or withdrawal invalidates previously captured motion commits.
alignas(8) static volatile LONG64 g_laat_crash_revision;

static LONG64 HeavyLaatCrashRevision()
{
    return InterlockedCompareExchange64(&g_laat_crash_revision, 0, 0);
}

static bool HeavyLaatCrashActive()
{
    return !WorkerStopped() && InterlockedCompareExchange(&g_laat_crash_pub_active, 0, 0) != 0;
}

// HF_EVENT_SESSION_END may hold the loader lock after an SRW reader has died.
static void HeavyLaatNotifySessionEnd()
{
    InterlockedExchange(&g_worker_stop, 1);
    InterlockedExchange(&g_laat_crash_pub_active, 0);
    InterlockedIncrement64(&g_laat_crash_revision);
}

static HeavyPendingLaatSpawn g_pending_laat_spawns[16];
static unsigned g_pending_laat_count;

static HeavyMoveObjectFn g_orig_move_object;
static int g_move_object_hooked;
static int g_set_velocity_pin_state;
static int g_mark_replicated_pin_state;
static int g_bhv_face_pin_state;
static int g_laat_pkgs_warmed;
static float g_laat_scan_accum_s;
static uint32_t g_laat_rng = 0xA341316Cu;
static unsigned g_total_laat_shootdowns;

static inline uint32_t HeavyLaatNextRng(void)
{
    uint32_t x = g_laat_rng ? g_laat_rng : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_laat_rng = x ? x : 0x6D2B79F5u;
    return g_laat_rng;
}

static bool HeavyFlightAuthority(uint64_t epoch)
{
    return epoch == g_wave_epoch && !WorkerStopped() && HeavyIsHostOrSolo() && g_api->game_state &&
        g_api->game_state(g_mod) == HF_STATE_MISSION && epoch == g_wave_epoch && !WorkerStopped();
}

// A motion callback can see the extraction transition before the next combat tick.
static void HeavyLaatWithdrawCrash(uint32_t entity, uint64_t epoch)
{
    if (WorkerStopped() || epoch != g_wave_epoch) return;
    AcquireSRWLockExclusive(&g_laat_crash_srw);
    if (WorkerStopped() || epoch != g_wave_epoch) {
        ReleaseSRWLockExclusive(&g_laat_crash_srw);
        return;
    }
    // The retiring entity may exist only in a frame still being assembled.
    InterlockedIncrement64(&g_laat_crash_revision);
    auto& table = g_laat_crash_pub_table;
    for (unsigned i = 0; i < table.count; ++i) {
        if (table.slots[i].entity != entity) continue;
        --table.count;
        table.slots[i] = table.slots[table.count];
        memset(&table.slots[table.count], 0, sizeof table.slots[0]);
        if (!table.count) {
            table.host_mission_authorized = 0;
            InterlockedExchange(&g_laat_crash_pub_active, 0);
        }
        break;
    }
    ReleaseSRWLockExclusive(&g_laat_crash_srw);
}

static void HeavyLaatRetire(HeavyTrackedLaat& slot, uint64_t epoch)
{
    if (epoch != g_wave_epoch) return;
    HeavyLaatWithdrawCrash(slot.entity, epoch);
    memset(&slot, 0, sizeof slot);
}

/* Fail-closed live BehaviorManager (0x3326740) validator:
 * Returns 1 ONLY when `eid` resolves in BehaviorManager (with matching owner descriptor if
 * `bm + 0x58` is populated) AND has readable `bhv_id > 0` with `bhv_id != 202` (Extraction). */
static inline int HeavyVerifyLaatBehaviour(uintptr_t game, uint32_t eid,
                                           int32_t* out_stage, uint32_t* out_bhv_flags,
                                           uintptr_t* out_bhv_rec, uintptr_t* out_bhv_info,
                                           bool* extracted = nullptr)
{
    const uint64_t epoch = g_wave_epoch;
    if (out_stage) *out_stage = 0;
    if (out_bhv_flags) *out_bhv_flags = 0u;
    if (out_bhv_rec) *out_bhv_rec = 0u;
    if (out_bhv_info) *out_bhv_info = 0u;

    uintptr_t bm = 0u, btable = 0u, brecs = 0u, binfos = 0u;
    uint32_t bmap[3] = {0}, bidx = 0u;
    if (game == 0u || !ApiRd(game + 0x3326740u, &bm, 8u) || bm < 0x10000u ||
        !ApiRd(bm + 0x40u, &btable, 8u) || !ApiRd(bm + 0x48u, bmap, 12u) ||
        HeavyMapLookupChecked(btable, bmap[0], bmap[1], bmap[2], eid, &bidx) != 1 ||
        bidx >= 65536u || !ApiRd(bm + 0x60u, &brecs, 8u) || brecs < 0x10000u) {
        return 0;
    }

    if (!ApiRd(bm + 0x58u, &binfos, 8u) || (binfos && binfos < 0x10000u)) return 0;
    if (binfos) {
        uintptr_t info_ptr = 0u;
        uint32_t owner_eid = 0u;
        if (!ApiRd(binfos + (size_t)bidx * 8u, &info_ptr, 8u) || info_ptr < 0x10000u ||
            !ApiRd(info_ptr + 8u, &owner_eid, 4u) || owner_eid != eid) {
            return 0;
        }
        if (out_bhv_info) *out_bhv_info = info_ptr;
    }

    uintptr_t rec = brecs + (size_t)bidx * 0x1F8u;
    int32_t bhv_id = 0, stage = 0;
    uint32_t pflags = 0u;
    if (!ApiRd(rec + 0x00u, &bhv_id, 4u) || bhv_id <= 0) return 0;
    if (bhv_id == HEAVY_EXTRACTION_BEHAVIOUR_ID) {
        HeavyLaatWithdrawCrash(eid, epoch);
        if (extracted) *extracted = true;
        return 0;
    }
    if (!ApiRd(rec + 0x08u, &stage, 4u) || !ApiRd(rec + 0x1E8u, &pflags, 4u)) {
        return 0;
    }
    if (out_stage) *out_stage = stage;
    if (out_bhv_flags) *out_bhv_flags = pflags;
    if (out_bhv_rec) *out_bhv_rec = rec;
    return 1;
}

static inline int HeavyVerifyLiveShootableLaat(uintptr_t game, uint32_t eid,
                                               uintptr_t* out_factory, uint64_t* out_res,
                                               int32_t* out_stage, uint32_t* out_bhv_flags,
                                               uintptr_t* out_bhv_rec, uintptr_t* out_bhv_info,
                                               uint32_t* out_net_id = NULL, bool* extracted = nullptr)
{
    if (extracted) *extracted = false;
    if (out_factory) *out_factory = 0u;
    if (out_res) *out_res = 0ULL;
    if (out_stage) *out_stage = 0;
    if (out_bhv_flags) *out_bhv_flags = 0u;
    if (out_bhv_rec) *out_bhv_rec = 0u;
    if (out_bhv_info) *out_bhv_info = 0u;
    if (out_net_id) *out_net_id = 0x7FFFu;

    if (game == 0u || !g_api || eid == 0u || eid == 0xFFFFFFFFu) return 0;
    uintptr_t factory = 0u;
    uint32_t invalid = 0xFFFFFFFFu;
    if (!ApiRd(game + 0x346BF98u, &factory, 8u) || factory < 0x10000u) return 0;
    if (!ApiRd(game + 0x348456Cu, &invalid, 4u)) return 0;
    if (eid == invalid) return 0;

    CdEmLayout layout = cd_em_resolve_hf(game, g_api->read);
    uintptr_t desc_base = cd_em_records_base(factory, layout.records_offset);
    if (!desc_base) return 0;

    uint8_t desc[24];
    uintptr_t matched_daddr = 0u;
    int found_desc = 0;
    uintptr_t map_table = 0u;
    uint32_t map_meta[3] = {0};
    uint32_t desc_idx = 0u;
    if (ApiRd(factory + 0xF1AEB0u, &map_table, 8u) && map_table >= 0x10000u &&
        ApiRd(factory + 0xF1AEB8u, map_meta, 12u) &&
        HeavyMapLookupChecked(map_table, map_meta[0], map_meta[1], map_meta[2], eid, &desc_idx) == 1 &&
        desc_idx < layout.capacity) {
        uintptr_t daddr = cd_em_record_at(factory, layout.records_offset, desc_idx);
        if (daddr && ApiRd(daddr, desc, 24u)) {
            uint32_t got_eid = 0u;
            memcpy(&got_eid, desc + 8u, 4u);
            if (got_eid == eid) {
                matched_daddr = daddr;
                found_desc = 1;
            }
        }
    }
    if (!found_desc) {
        static uint8_t s_verify_em_buf[CD_EM_MAX_CAPACITY * CD_EM_RECORD_STRIDE];
        if (!ApiRd(desc_base, s_verify_em_buf, (size_t)layout.bounded_capacity * CD_EM_RECORD_STRIDE)) return 0;
        for (uint32_t i = 0u; i < layout.bounded_capacity; ++i) {
            uint32_t got_eid = 0u;
            memcpy(&got_eid, s_verify_em_buf + (size_t)i * CD_EM_RECORD_STRIDE + 8u, 4u);
            if (got_eid == eid) {
                memcpy(desc, s_verify_em_buf + (size_t)i * CD_EM_RECORD_STRIDE, 24u);
                matched_daddr = desc_base + (size_t)i * CD_EM_RECORD_STRIDE;
                found_desc = 1;
                break;
            }
        }
    }
    if (!found_desc) return 0;

    uint64_t res = 0ULL;
    uint32_t net_id = 0x7FFFu;
    memcpy(&res, desc + 0u, 8u);
    memcpy(&net_id, desc + 16u, 4u);
    uint8_t auth_flags = desc[20u];
    if ((auth_flags & 1u) == 0u) return 0;
    if (!HeavyIsShootableSeafLaatResource(res)) return 0;

    /* Fail-closed BehaviorManager check: missing/unreadable behaviour or behaviour 202 is rejected! */
    uintptr_t resolved_info = 0u;
    if (!HeavyVerifyLaatBehaviour(game, eid, out_stage, out_bhv_flags, out_bhv_rec, &resolved_info, extracted)) {
        return 0;
    }
    if (out_bhv_info) *out_bhv_info = (resolved_info >= 0x10000u) ? resolved_info : matched_daddr;
    if (out_factory) *out_factory = factory;
    if (out_res) *out_res = res;
    if (out_net_id) *out_net_id = net_id;
    return 1;
}

static inline void HeavyLaatUnpublishCrashTable(uint64_t epoch = g_wave_epoch.load())
{
    if (WorkerStopped() || epoch != g_wave_epoch) return;
    AcquireSRWLockExclusive(&g_laat_crash_srw);
    if (!WorkerStopped() && epoch == g_wave_epoch) {
        InterlockedIncrement64(&g_laat_crash_revision);
        InterlockedExchange(&g_laat_crash_pub_active, 0);
        memset(&g_laat_crash_pub_table, 0, sizeof g_laat_crash_pub_table);
    }
    ReleaseSRWLockExclusive(&g_laat_crash_srw);
}

static inline void HeavyLaatPublishCrashTable(uintptr_t game, int authorized, uint64_t epoch = g_wave_epoch.load())
{
    if (WorkerStopped() || epoch != g_wave_epoch) return;
    LONG64 revision = HeavyLaatCrashRevision();
    HeavyLaatCrashPubTable next_tbl{};
    if (authorized && game) {
        for (const auto& t : g_tracked_laats) {
            if (t.state != HEAVY_LAAT_SLOT_CRASHING || !t.entity ||
                !HeavyIsShootableSeafLaatResource(t.resource) || !Finite3(t.crash_pos)) continue;
            uint64_t verified_res;
            bool extracted;
            if (!HeavyVerifyLiveShootableLaat(game, t.entity, nullptr, &verified_res, nullptr, nullptr,
                                              nullptr, nullptr, nullptr, &extracted) || verified_res != t.resource) {
                // Account only for our own withdrawal. An independent withdrawal
                // must still veto the frame, even if its entity was never published.
                if (extracted) ++revision;
                continue;
            }
            auto& s = next_tbl.slots[next_tbl.count++];
            s.entity = t.entity;
            s.resource = verified_res;
            memcpy(s.pos, t.crash_pos, sizeof s.pos);
            s.elapsed_s = t.crash_elapsed_s;
            s.duration_s = t.crash_duration_s;
            s.spin_yaw_rad = t.spin_yaw_rad;
            s.active = 1;
        }
    }
    if (!next_tbl.count || !HeavyFlightAuthority(epoch)) {
        HeavyLaatUnpublishCrashTable(epoch);
        return;
    }
    next_tbl.host_mission_authorized = 1;
    if (WorkerStopped() || epoch != g_wave_epoch) return;
    AcquireSRWLockExclusive(&g_laat_crash_srw);
    if (!WorkerStopped() && epoch == g_wave_epoch && revision == HeavyLaatCrashRevision()) {
        InterlockedIncrement64(&g_laat_crash_revision);
        g_laat_crash_pub_table = next_tbl;
        InterlockedExchange(&g_laat_crash_pub_active, 1);
        // Session end does not take this lock and may have raced activation.
        if (WorkerStopped()) InterlockedExchange(&g_laat_crash_pub_active, 0);
    }
    ReleaseSRWLockExclusive(&g_laat_crash_srw);
}

// Camera and motion callbacks may run off the game thread. Copy one complete
// published frame under the lock and never follow a live game pointer here.
static bool HeavyLaatPublishedCrash(uint32_t entity, HeavyLaatCrashPubSlot& result)
{
    if (!HeavyLaatCrashActive()) return false;
    bool found = false;
    AcquireSRWLockShared(&g_laat_crash_srw);
    if (HeavyLaatCrashActive() && g_laat_crash_pub_table.host_mission_authorized) {
        for (unsigned i = 0; i < g_laat_crash_pub_table.count; ++i) {
            const auto& s = g_laat_crash_pub_table.slots[i];
            if (s.active && s.entity == entity) {
                result = s;
                found = true;
                break;
            }
        }
    }
    ReleaseSRWLockShared(&g_laat_crash_srw);
    return found && !WorkerStopped();
}

extern "C" HF_MOD_EXPORT int hellforge_hsp_query_crashing_shuttle(
    uint32_t entity, float* out_elapsed_s, float* out_duration_s, float* out_spin_rad)
{
    if (!HeavyLaatCrashActive()) return 0;
    HeavyLaatCrashPubSlot s;
    if (!HeavyLaatPublishedCrash(entity, s)) return 0;
    if (out_elapsed_s) *out_elapsed_s = s.elapsed_s;
    if (out_duration_s) *out_duration_s = s.duration_s;
    if (out_spin_rad) *out_spin_rad = s.spin_yaw_rad;
    return 1;
}

struct HeavyLaatMotionTarget {
    uint32_t cap;
    uintptr_t descriptors, desc, records, positions, sources;
    HeavyActor actor;

    bool Read(uintptr_t motion, uint32_t index) {
        // Leave room for the largest possible indexed row before any address arithmetic.
        auto valid = [](uintptr_t p) { return p >= 0x10000 && p <= UINTPTR_MAX - 65536u * 0xA4u; };
        return valid(motion) && ApiRd(motion + offsetof(HfMotionManager, count), &cap, 4) &&
            index < cap && cap <= 65536u &&
            ApiRd(motion + offsetof(HfMotionManager, descriptors), &descriptors, 8) && valid(descriptors) &&
            ApiRd(descriptors + index * 8u, &desc, 8) && valid(desc) &&
            ApiRd(desc, &actor, sizeof actor) && actor.id && (actor.flags & 1u) &&
            HeavyIsShootableSeafLaatResource(actor.type) &&
            ApiRd(motion + offsetof(HfMotionManager, records), &records, 8) && valid(records) &&
            ApiRd(motion + offsetof(HfMotionManager, positions), &positions, 8) && valid(positions) &&
            ApiRd(motion + offsetof(HfMotionManager, sources), &sources, 8) && valid(sources);
    }
};

static void HeavyLaatPinCrash(uintptr_t motion, uint32_t index)
{
    if (!HeavyLaatCrashActive()) return;
    const uint64_t epoch = g_wave_epoch;
    auto authorized = [epoch]() {
        if (HeavyFlightAuthority(epoch)) return true;
        if (!WorkerStopped() && epoch == g_wave_epoch) HeavyLaatUnpublishCrashTable(epoch);
        return false;
    };
    HeavyLaatMotionTarget original;
    if (!authorized() || !g_api->read || !g_api->write || !g_api->module_base || !original.Read(motion, index)) return;

    const LONG64 pub_rev = HeavyLaatCrashRevision();
    HeavyLaatCrashPubSlot slot;
    if (!HeavyLaatPublishedCrash(original.actor.id, slot) ||
        slot.resource != original.actor.type || !Finite3(slot.pos)) return;

    const uintptr_t game = g_api->module_base("game.dll", nullptr);
    const uintptr_t position = original.positions + index * 0xA4u;
    const uintptr_t source = original.sources + index * 0x2Cu;
    const uintptr_t parent_at = original.records + index * 0x84u + 0x3Cu;
    uint32_t parent;
    float probe[3];
    if (!ApiRd(parent_at, &parent, 4) || parent != UINT32_MAX ||
        !ApiRd(position, probe, 12) || !ApiRd(source, probe, 12)) return;

    // Never refresh the pose between writes. Revalidate the motion row and
    // unattached parent after each behaviour check, including the second one.
    auto current = [&]() {
        if (epoch != g_wave_epoch || !HeavyLaatCrashActive() ||
            !HeavyVerifyLaatBehaviour(game, slot.entity, nullptr, nullptr, nullptr, nullptr) || !authorized()) return false;
        HeavyLaatMotionTarget live;
        uint32_t live_parent = 0;
        return live.Read(motion, index) && live.cap == original.cap &&
            live.descriptors == original.descriptors && live.desc == original.desc &&
            live.records == original.records && live.positions == original.positions && live.sources == original.sources &&
            live.actor.id == slot.entity && live.actor.type == slot.resource &&
            ApiRd(parent_at, &live_parent, 4) && live_parent == parent &&
            epoch == g_wave_epoch && HeavyLaatCrashActive() && HeavyLaatCrashRevision() == pub_rev;
    };
    if (!current() || !ApiWr(position, slot.pos, 12) || !current()) return;
    (void)ApiWr(source, slot.pos, 12);
}

static void HeavyLaatMoveObjectDetour(void* motion, uint32_t index, float dt, uint64_t r9, uint64_t s5, uint64_t s6)
{
    if (g_orig_move_object) g_orig_move_object(motion, index, dt, r9, s5, s6);
    DWORD saved_err = GetLastError();
    unsigned int saved_mxcsr = _mm_getcsr();
    HeavyLaatPinCrash((uintptr_t)motion, index);
    _mm_setcsr(saved_mxcsr);
    SetLastError(saved_err);
}

static inline int HeavyCodePinMatches(uintptr_t game, uint32_t rva, const char* pat_str,
                                      const unsigned char* raw_bytes, size_t raw_len)
{
    if (game == 0u || !g_api) return 0;
    if (g_api->size >= offsetof(HfApi, code_matches) + sizeof(g_api->code_matches) &&
        g_api->code_matches != NULL && pat_str != NULL) {
        if (g_api->code_matches(game + rva, pat_str)) return 1;
    }
    int (*rd_code)(uintptr_t, void*, size_t) =
        (g_api->size >= offsetof(HfApi, read_code) + sizeof(g_api->read_code) && g_api->read_code != NULL)
        ? g_api->read_code : g_api->read;
    unsigned char got[64];
    if (rd_code != NULL && raw_bytes != NULL && raw_len <= sizeof got &&
        rd_code(game + rva, got, raw_len) == 0 && memcmp(got, raw_bytes, raw_len) == 0) {
        return 1;
    }
    return 0;
}

static inline void HeavyLaatCallSetVelocity(uintptr_t game, uint32_t eid, const float vel[3])
{
    if (game == 0u || !g_api || !g_mod) return;
#ifdef HEAVY_SEAF_UNIT_TEST
    if (g_test_set_velocity_override) {
        g_test_set_velocity_override(NULL, eid, vel);
    }
    return;
#else
    HeavySetVelocityFn fn = NULL;
    if (g_api->size >= offsetof(HfApi, function) + sizeof(g_api->function) && g_api->function != NULL) {
        fn = (HeavySetVelocityFn)g_api->function(g_mod, "SetVelocity");
    }
    if (fn == NULL) {
        static const unsigned char kPin[28] = {
            0x48, 0x89, 0x5C, 0x24, 0x18, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x3B, 0x15, 0xC0, 0xC6,
            0xFD, 0x02, 0x48, 0x8B, 0x1D, 0xF1, 0xEF, 0xE7, 0x02, 0x48, 0x89, 0x6C, 0x24, 0x30
        };
        static const char kPat[] = "48 89 5C 24 18 57 48 83 EC 20 3B 15 C0 C6 FD 02 48 8B 1D F1 EF E7 02 48 89 6C 24 30";
        if (g_set_velocity_pin_state == 0) {
            g_set_velocity_pin_state = HeavyCodePinMatches(game, HEAVY_SET_VELOCITY_RVA, kPat, kPin, sizeof kPin) ? 1 : -1;
        }
        if (g_set_velocity_pin_state == 1) fn = (HeavySetVelocityFn)(game + HEAVY_SET_VELOCITY_RVA);
    }
    if (fn != NULL) fn(NULL, eid, vel);
#endif
}

static inline void HeavyLaatCallMarkReplicated(uintptr_t game, uint32_t eid, uint32_t mask)
{
    if (game == 0u || !g_api || !g_mod) return;
#ifdef HEAVY_SEAF_UNIT_TEST
    if (g_test_mark_replicated_override) {
        g_test_mark_replicated_override(NULL, eid, mask);
    }
    return;
#else
    HeavyMarkReplicatedFn fn = NULL;
    if (g_api->size >= offsetof(HfApi, function) + sizeof(g_api->function) && g_api->function != NULL) {
        fn = (HeavyMarkReplicatedFn)g_api->function(g_mod, "MarkReplicated");
    }
    if (fn == NULL) {
        static const unsigned char kPin[32] = {
            0x41, 0x56, 0x3B, 0x15, 0x68, 0xF2, 0xC3, 0x02, 0x45, 0x8B, 0xF0, 0x4C, 0x8B, 0x0D, 0x7E, 0x1D,
            0xAE, 0x02, 0x0F, 0x84, 0xD3, 0x00, 0x00, 0x00, 0x45, 0x8B, 0x51, 0x48, 0x45, 0x33, 0xC0, 0x48
        };
        static const char kPat[] = "41 56 3B 15 68 F2 C3 02 45 8B F0 4C 8B 0D 7E 1D AE 02 0F 84 D3 00 00 00 45 8B 51 48 45 33 C0 48";
        if (g_mark_replicated_pin_state == 0) {
            g_mark_replicated_pin_state = HeavyCodePinMatches(game, HEAVY_MARK_REPLICATED_RVA, kPat, kPin, sizeof kPin) ? 1 : -1;
        }
        if (g_mark_replicated_pin_state == 1) fn = (HeavyMarkReplicatedFn)(game + HEAVY_MARK_REPLICATED_RVA);
    }
    if (fn != NULL) fn(NULL, eid, mask);
#endif
}

static inline void HeavyLaatCallBehaviourFace(uintptr_t game, void* entity_desc, uint8_t* bhv_p, const float dir[3])
{
    if (game == 0u || entity_desc == NULL || bhv_p == NULL || !g_api || !g_mod) return;
    HeavyBehaviourCtx ctx = { entity_desc, bhv_p };
#ifdef HEAVY_SEAF_UNIT_TEST
    if (g_test_behaviour_face_override) {
        g_test_behaviour_face_override(&ctx, dir);
    }
    return;
#else
    HeavyBehaviourFaceFn fn = NULL;
    if (g_api->size >= offsetof(HfApi, function) + sizeof(g_api->function) && g_api->function != NULL) {
        fn = (HeavyBehaviourFaceFn)g_api->function(g_mod, "BehaviourFace");
    }
    if (fn == NULL) {
        static const unsigned char kPin[32] = {
            0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57,
            0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x4C, 0x8B, 0x21, 0x45
        };
        static const char kPat[] = "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 41 54 41 55 41 56 41 57 48 83 EC 30 4C 8B 21 45";
        if (g_bhv_face_pin_state == 0) {
            g_bhv_face_pin_state = HeavyCodePinMatches(game, HEAVY_BEHAVIOUR_FACE_RVA, kPat, kPin, sizeof kPin) ? 1 : -1;
        }
        if (g_bhv_face_pin_state == 1) fn = (HeavyBehaviourFaceFn)(game + HEAVY_BEHAVIOUR_FACE_RVA);
    }
    if (fn != NULL) {
        fn(&ctx, dir);
    }
#endif
}

static inline void HeavyLaatInstallHooks(HfMod* mod, uintptr_t game)
{
    if (g_move_object_hooked || game == 0u || !g_api || !mod) return;
    static const unsigned char kMovePin[32] = {
        0x40, 0x55, 0x53, 0x57, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8D, 0xAC, 0x24, 0x58, 0xFF,
        0xFF, 0xFF, 0x48, 0x81, 0xEC, 0xA8, 0x01, 0x00, 0x00, 0x44, 0x0F, 0x29, 0x9C, 0x24, 0x40, 0x01
    };
    static const char kMovePat[] = "40 55 53 57 41 54 41 56 41 57 48 8D AC 24 58 FF FF FF 48 81 EC A8 01 00 00 44 0F 29 9C 24 40 01";
    int rc = 1;
    if (g_api->size >= offsetof(HfApi, hook_function) + sizeof(g_api->hook_function) && g_api->hook_function != NULL) {
        rc = g_api->hook_function(mod, "MoveObject", (void*)HeavyLaatMoveObjectDetour, (void**)&g_orig_move_object, 0);
    }
    if (rc != 0 && HeavyCodePinMatches(game, HEAVY_MOVE_OBJECT_RVA, kMovePat, kMovePin, sizeof kMovePin)) {
        if (g_api->size >= offsetof(HfApi, hook_ex) + sizeof(g_api->hook_ex) && g_api->hook_ex != NULL) {
            rc = g_api->hook_ex(mod, game + HEAVY_MOVE_OBJECT_RVA, (void*)HeavyLaatMoveObjectDetour, (void**)&g_orig_move_object, 0);
        } else if (g_api->hook != NULL) {
            rc = g_api->hook(mod, game + HEAVY_MOVE_OBJECT_RVA, (void*)HeavyLaatMoveObjectDetour, (void**)&g_orig_move_object);
        }
    }
    if (rc == 0) {
        g_move_object_hooked = 1;
        Log("SEAF LAAT crash dive MoveObject hook (0x%x): installed", HEAVY_MOVE_OBJECT_RVA);
    }
}

static inline int HeavyLaatAnyTemplateHeld(void)
{
    return (g_laat_tpl_backups[0].held || g_laat_tpl_backups[1].held) ? 1 : 0;
}

static inline void HeavyLaatSyncHealthTemplates(int want_vulnerable)
{
    if (!g_api || !g_api->component_record) return;
    uint32_t st_ext = 0u, st_veh = 0u, st_tur = 0u;
    uintptr_t rec_ext = g_api->component_record("HealthComponentData", HEAVY_RES_EXTRACTION_PELICAN, &st_ext);
    uintptr_t rec_veh = g_api->component_record("HealthComponentData", HEAVY_RES_VEHICLE_TRANSPORT, &st_veh);
    uintptr_t rec_tur = g_api->component_record("HealthComponentData", HEAVY_RES_PELICAN_TURRET, &st_tur);

    for (unsigned i = 0u; i < 2u; ++i) {
        HeavyLaatTemplateBackup& b = g_laat_tpl_backups[i];
        if (!HeavyIsShootableSeafLaatResource(b.resource)) continue;
        uint32_t stride = 0u;
        uintptr_t rec = g_api->component_record("HealthComponentData", b.resource, &stride);
        if (want_vulnerable) {
            if (rec == 0u || stride != HEAVY_LAAT_HEALTH_STRIDE) continue;
            /* Hard safety check: never touch a record shared with Extraction Pelican, Vehicle Transport, or Turret */
            if ((rec_ext != 0u && rec == rec_ext) ||
                (rec_veh != 0u && rec == rec_veh) ||
                (rec_tur != 0u && rec == rec_tur)) {
                continue;
            }
            if (rec != b.record) {
                b.record = rec;
                b.held = 0;
            }
            if (!b.held) {
                if (!ApiRd(rec + 0x00u, &b.orig_health, 4u) ||
                    !ApiRd(rec + 0x118u, &b.orig_main_armor, 4u) ||
                    !ApiRd(rec + 0x184u, &b.orig_explosive_pct, 4u)) {
                    continue;
                }
                int zok = 1;
                for (unsigned z = 0u; z < 4u; ++z) {
                    uintptr_t zbase = rec + 0x2CCu + (uintptr_t)z * 0x228u;
                    if (!ApiRd(zbase + 0x14u, &b.orig_zone_armor[z], 4u) ||
                        !ApiRd(zbase + 0x34u, &b.orig_zone_main_share[z], 4u)) {
                        zok = 0;
                        break;
                    }
                }
                if (!zok) continue;
                int32_t new_hp = (b.orig_health > 0 && b.orig_health <= HEAVY_LAAT_COMBAT_MAX_HP)
                                 ? b.orig_health : HEAVY_LAAT_COMBAT_MAX_HP;
                uint32_t new_armor = (b.orig_main_armor <= 2u) ? b.orig_main_armor : 2u;
                float new_exp = (b.orig_explosive_pct >= 1.0f) ? b.orig_explosive_pct : 1.0f;
                int wok = ApiWr(rec + 0x00u, &new_hp, 4u) &&
                          ApiWr(rec + 0x118u, &new_armor, 4u) &&
                          ApiWr(rec + 0x184u, &new_exp, 4u);
                for (unsigned z = 0u; z < 4u && wok; ++z) {
                    uintptr_t zbase = rec + 0x2CCu + (uintptr_t)z * 0x228u;
                    uint32_t zarmor = (b.orig_zone_armor[z] <= 2u) ? b.orig_zone_armor[z] : 2u;
                    float zshare = (b.orig_zone_main_share[z] >= 1.0f) ? b.orig_zone_main_share[z] : 1.0f;
                    if (!ApiWr(zbase + 0x14u, &zarmor, 4u) ||
                        !ApiWr(zbase + 0x34u, &zshare, 4u)) {
                        wok = 0;
                    }
                }
                b.held = 1; /* Mark held as soon as any write was attempted so restore always runs */
                (void)wok;
            }
        } else if (b.held) {
            if (rec == 0u || stride != HEAVY_LAAT_HEALTH_STRIDE) {
                /* Transient component resolver miss: retain b.held = 1 so next tick retries restore! */
                continue;
            }
            if ((rec_ext != 0u && rec == rec_ext) ||
                (rec_veh != 0u && rec == rec_veh) ||
                (rec_tur != 0u && rec == rec_tur)) {
                continue;
            }
            if (b.record != 0u && rec != b.record) {
                /* Engine rebuilt/relocated component table to a fresh address with native authored bytes */
                b.record = rec;
                b.held = 0;
                continue;
            }
            int rok = ApiWr(rec + 0x00u, &b.orig_health, 4u) &&
                      ApiWr(rec + 0x118u, &b.orig_main_armor, 4u) &&
                      ApiWr(rec + 0x184u, &b.orig_explosive_pct, 4u);
            for (unsigned z = 0u; z < 4u && rok; ++z) {
                uintptr_t zbase = rec + 0x2CCu + (uintptr_t)z * 0x228u;
                if (!ApiWr(zbase + 0x14u, &b.orig_zone_armor[z], 4u) ||
                    !ApiWr(zbase + 0x34u, &b.orig_zone_main_share[z], 4u)) {
                    rok = 0;
                }
            }
            if (rok) {
                int32_t chk_hp = 0;
                uint32_t chk_armor = 0u;
                float chk_exp = 0.0f;
                rok = ApiRd(rec + 0x00u, &chk_hp, 4u) &&
                      ApiRd(rec + 0x118u, &chk_armor, 4u) &&
                      ApiRd(rec + 0x184u, &chk_exp, 4u) &&
                      chk_hp == b.orig_health &&
                      chk_armor == b.orig_main_armor &&
                      memcmp(&chk_exp, &b.orig_explosive_pct, 4u) == 0;
                for (unsigned z = 0u; z < 4u && rok; ++z) {
                    uintptr_t zbase = rec + 0x2CCu + (uintptr_t)z * 0x228u;
                    uint32_t cz_a = 0u;
                    float cz_s = 0.0f;
                    if (!ApiRd(zbase + 0x14u, &cz_a, 4u) ||
                        !ApiRd(zbase + 0x34u, &cz_s, 4u) ||
                        cz_a != b.orig_zone_armor[z] ||
                        memcmp(&cz_s, &b.orig_zone_main_share[z], 4u) != 0) {
                        rok = 0;
                    }
                }
            }
            if (rok) {
                b.held = 0;
            }
        }
    }
}

// Share the manager header within a single read pass. A D12 mission can
// have hundreds of moving enemies. Never retain this view over a native call.
struct HeavyMotionView {
    uintptr_t manager, table, positions, records;
    uint32_t meta[3];

    bool Open(uintptr_t game, bool extra) {
        records = 0;
        if (!ApiRd(game + 0x3326558u, &manager, 8) || manager < 0x10000 ||
            !ApiRd(manager + 0x48A0, &table, 8) || !ApiRd(manager + 0x48A8, meta, 12) ||
            !ApiRd(manager + offsetof(HfMotionManager, positions), &positions, 8) || positions < 0x10000)
            return false;
        if (extra && !ApiRd(manager + offsetof(HfMotionManager, records), &records, 8)) records = 0;
        return true;
    }

    bool Read(uint32_t eid, float* p, float* v, uint32_t* index = nullptr, int32_t* parent = nullptr) const {
        uint32_t i;
        float pos[3];
        if (HeavyMapLookupChecked(table, meta[0], meta[1], meta[2], eid, &i) != 1 ||
            i >= 65536 || !ApiRd(positions + i*0xA4u, pos, 12) || !Finite3(pos)) return false;
        if (parent && (records < 0x10000 || !ApiRd(records + i*0x84u + 0x3C, parent, 4))) return false;
        if (v && (records < 0x10000 || !ApiRd(records + i*0x84u, v, 12) || !Finite3(v)))
            v[0] = v[1] = v[2] = 0;
        if (p) memcpy(p, pos, 12);
        if (index) *index = i;
        return true;
    }
};

static inline int HeavyLaatReadMotion(uintptr_t game, uint32_t eid, float out_pos[3], float out_vel[3],
                                      uint32_t* out_index, uintptr_t* out_motion, int32_t* out_parent = nullptr)
{
    HeavyMotionView view;
    if (out_parent) *out_parent = -1;
    if (!view.Open(game, out_vel || out_parent) ||
        !view.Read(eid, out_pos, out_vel, out_index, out_parent)) return 0;
    if (out_motion) *out_motion = view.manager;
    return 1;
}

static inline bool HeavyLaatWriteMotionPos(uintptr_t motion, uint32_t midx, uint32_t eid,
                                          uint64_t resource, const float pos[3])
{
    if (!Finite3(pos) || WorkerStopped()) return false;
    const uint64_t epoch = g_wave_epoch;
    const float commit_pos[3] = {pos[0], pos[1], pos[2]};
    HeavyLaatMotionTarget original, live;
    if (!original.Read(motion, midx) || original.actor.id != eid || original.actor.type != resource) return false;
    const uintptr_t parent_at = original.records + midx * 0x84u + 0x3Cu;
    int32_t parent;
    if (!ApiRd(parent_at, &parent, 4) || parent != -1 || epoch != g_wave_epoch || WorkerStopped() ||
        !ApiWr(original.positions + midx * 0xA4u, commit_pos, 12)) return false;

    // The position write can reattach the hull or recycle the motion row.
    if (epoch != g_wave_epoch || WorkerStopped() || !live.Read(motion, midx) ||
        live.cap != original.cap || live.descriptors != original.descriptors || live.desc != original.desc ||
        live.actor.id != eid || live.actor.type != resource || live.records != original.records ||
        live.positions != original.positions || live.sources != original.sources ||
        !ApiRd(parent_at, &parent, 4) || parent != -1 || epoch != g_wave_epoch || WorkerStopped() ||
        !ApiWr(original.sources + midx * 0x2Cu, commit_pos, 12)) return false;
#ifdef HEAVY_SEAF_UNIT_TEST
    if (g_test_move_object_override) {
        g_test_move_object_override((void*)motion, midx, 0.016f, 0ULL, 0ULL, 0ULL);
    }
#endif
    return epoch == g_wave_epoch && !WorkerStopped();
}

static inline int HeavyLaatReadAnchor(uintptr_t game, uint32_t eid, float out_anchor[3], uintptr_t* address = nullptr)
{
    uintptr_t anchors = 0u, atable = 0u, arecs = 0u;
    uint32_t amap[3] = {0}, aidx = 0u;
    if (ApiRd(game + 0x3326658u, &anchors, 8u) && anchors >= 0x10000u &&
        ApiRd(anchors + 0x30u, &atable, 8u) && ApiRd(anchors + 0x38u, amap, 12u) &&
        HeavyMapLookupChecked(atable, amap[0], amap[1], amap[2], eid, &aidx) == 1 && aidx < 65536u &&
        ApiRd(anchors + 0x60u, &arecs, 8u) && arecs >= 0x10000u) {
        float anc[3] = {0};
        if (ApiRd(arecs + (size_t)aidx * 0x20u, anc, 12u) && Finite3(anc)) {
            if (address) *address = arecs + (size_t)aidx * 0x20u;
            memcpy(out_anchor, anc, 12u);
            return 1;
        }
    }
    return 0;
}

static inline int HeavyLaatAccessHealthRecord(uintptr_t game, uint32_t eid, uintptr_t* out_hrec, int32_t* out_hp)
{
    if (out_hrec) *out_hrec = 0u;
    if (out_hp) *out_hp = 0;
    uintptr_t hm = 0u, htable = 0u, hrows = 0u, hdescs = 0u;
    uint32_t hmap[3] = {0}, hidx = 0u, hcap = 0u;
    if (!ApiRd(game + 0x3326688u, &hm, 8u) || hm < 0x10000u ||
        !ApiRd(hm + 0x1020u, &hcap, 4u) || hcap == 0u || hcap > 65536u ||
        !ApiRd(hm + 0x1030u, &htable, 8u) || !ApiRd(hm + 0x1038u, hmap, 12u) ||
        HeavyMapLookupChecked(htable, hmap[0], hmap[1], hmap[2], eid, &hidx) != 1 || hidx >= hcap ||
        !ApiRd(hm + 0x1058u, &hrows, 8u) || hrows < 0x10000u) {
        return 0;
    }
    if (ApiRd(hm + 0x1048u, &hdescs, 8u) && hdescs >= 0x10000u) {
        uintptr_t dptr = 0u;
        uint32_t deid = 0u;
        if (!ApiRd(hdescs + (size_t)hidx * 8u, &dptr, 8u) || dptr < 0x10000u ||
            !ApiRd(dptr + 8u, &deid, 4u) || deid != eid) {
            return 0;
        }
    }
    uintptr_t hrec = hrows + (size_t)hidx * 0x1B8u;
    int32_t hp = 0;
    if (!ApiRd(hrec + 0x14u, &hp, 4u)) return 0;
    if (out_hrec) *out_hrec = hrec;
    if (out_hp) *out_hp = hp;
    return 1;
}

#include "seaf_squads/protection.h"

static bool HeavyClearOfFlights(const float* p, uint32_t self)
{
    for (const auto& other : g_tracked_laats) {
        if (other.state != HEAVY_LAAT_SLOT_AIRBORNE || !other.have_anchor || other.entity == self) continue;
        const float x = p[0] - other.anchor_pos[0], y = p[1] - other.anchor_pos[1];
        if (x*x + y*y < 400) return false;
    }
    return true;
}

// Never substitute unchecked XY coordinates. Try one terrain probe per
// service and rotate through the flanks before expanding the radius.
static bool HeavyAlternateSite(uintptr_t game, uint64_t epoch, uint32_t self,
                               const float origin[3], unsigned attempt, float out[3])
{
    uint32_t character, invalid;
    HeavyTerrain terrain;
    if (HeavySiteSearchBusy || !HeavyFlightAuthority(epoch) ||
        !ResolveLivingHostMissionGround(game, nullptr, &character, nullptr) ||
        !ApiRd(game + 0x3483c34u, &invalid, 4) || !terrain.Open(game)) return false;
    const float angle = (float)((self + 3*attempt) & 7) * 0.78539816f;
    const float radius = (attempt & 8) ? 66.f : 46.f;
    float probe[3] = {origin[0]+radius*cosf(angle), origin[1]+radius*sinf(angle), origin[2]};
    if (!Finite3(probe)) return false;
    float approach[3];
    HeavySiteSearchBusy = true;
    const bool found = terrain.Search(game, invalid, character, probe, approach);
    HeavySiteSearchBusy = false;
    if (!found || !Finite3(approach) || !HeavyFlightAuthority(epoch)) return false;
    memcpy(out, terrain.controller + 0x650, 12);
    uint32_t now;
    HeavyProtection fresh;
    return Finite3(out) && HeavyClearOfFlights(out, self) &&
        ResolveLivingHostMissionGround(game, nullptr, &now, nullptr) && now == character &&
        HeavyCollectProtection(game, fresh) && fresh.Clear(out) && HeavyFlightAuthority(epoch);
}

extern "C" int heavy_seaf_safe_site(uintptr_t game, float* position, unsigned attempt)
{
    const uint64_t epoch = g_wave_epoch;
    if (!position || !Finite3(position) || !HeavyFlightAuthority(epoch)) return -1;
    HeavyProtection scene;
    if (!HeavyCollectProtection(game, scene)) return 0;
    if (scene.Clear(position) && HeavyClearOfFlights(position, 0)) return 1;
    float safe[3];
    if (!HeavyAlternateSite(game, epoch, 0, position, attempt, safe)) return 0;
    memcpy(position, safe, sizeof safe);
    return 1;
}

static void HeavyFaceFlight(uintptr_t game, HeavyTrackedLaat& slot, uintptr_t record, uintptr_t info,
                            float x, float y, float dt)
{
    if (!seaf::flight_heading(slot.heading, x, y, dt)) return;
    const float face[3] = {slot.heading[0], slot.heading[1], 0.f};
    HeavyLaatCallBehaviourFace(game, (void*)info, (uint8_t*)(record + 8u), face);
}

// The local mover, the destination read by the next native stage and the
// replicated target must agree. Never edit the mover's position or force a
// stage change. Resolve the descriptor and both rows AFTER native search.
static void HeavyRedirectFlight(uintptr_t game, uint64_t epoch, HeavyTrackedLaat& slot,
                                const float* pos, const float* ground, bool hold)
{
    const uint32_t id = slot.entity;
    if (!pos || !ground || !Finite3(pos) || !Finite3(ground) ||
        !g_api || g_api->size < offsetof(HfApi, function) + sizeof g_api->function || !g_api->function) return;
    const auto move = hf_fn_BehaviourMoveTo(g_mod);
    const auto mark = hf_fn_MarkReplicated(g_mod);
    uintptr_t record, info, anchor;
    uint32_t flags, net;
    int32_t stage;
    uint64_t type;
    float current[3], old_target[3];
    const auto refresh = [&] {
        return HeavyFlightAuthority(epoch) && slot.entity == id && slot.state == HEAVY_LAAT_SLOT_AIRBORNE &&
            !slot.ever_released_cargo &&
            HeavyVerifyLiveShootableLaat(game, id, nullptr, &type, &stage, &flags, &record, &info, &net) &&
            type == slot.resource && stage >= 1 && stage < 7 && !(flags & 1) && epoch == g_wave_epoch;
    };
    if (!move || !mark || !refresh() || !HeavyLaatReadAnchor(game, id, current, &anchor) ||
        memcmp(current, slot.anchor_pos, 12) || !ApiRd(record + 0x1C4, old_target, 12) ||
        !Finite3(old_target) || epoch != g_wave_epoch) return;

    const float dz = slot.holding ? slot.resume_height : old_target[2] - current[2];
    float target[3] = {ground[0], ground[1], ground[2] + fminf(120.f, fmaxf(0.f, dz))};
    if (hold) {
        target[0] = pos[0]; target[1] = pos[1];
        target[2] = fmaxf(pos[2], current[2] + 24.f);
    }
    if (!Finite3(target)) return;
    const bool relocate = !hold && memcmp(current, ground, 12);
    float check[3];
    if (relocate && !ApiWr(anchor, ground, 12)) return;
    if ((relocate && (!ApiRd(anchor, check, 12) || memcmp(check, ground, 12))) ||
        !ApiWr(record + 0x1C4, target, 12) ||
        !ApiRd(record + 0x1C4, check, 12) || memcmp(check, target, 12)) {
        if (epoch == g_wave_epoch) {
            if (relocate) ApiWr(anchor, current, 12);
            ApiWr(record + 0x1C4, old_target, 12);
        }
        return;
    }
    const bool entering_hold = hold && !slot.holding;
    if (!slot.holding) slot.resume_height = dz;
    slot.holding = hold;
    if (relocate) {
        memcpy(slot.anchor_pos, ground, 12);
        slot.ground_z = ground[2];
        slot.diversion_attempt = 0;
    }
    HeavyBehaviourCtx ctx = {(void*)info, (uint8_t*)(record + 8)};
    move(&ctx, target);
    // Native calls can compact the table, change ownership or start unloading.
    if (!refresh()) return;
    const float dx = target[0] - pos[0], dy = target[1] - pos[1];
    if (!hold && dx*dx + dy*dy > 36.f) {
        HeavyFaceFlight(game, slot, record, info, dx, dy, 0.f);
        if (!refresh()) return;
    }
    if (net != 0x7FFFu) {
        mark(nullptr, id, 0xE00u);
        if (!HeavyFlightAuthority(epoch)) return;
    }
    if (entering_hold && epoch == g_wave_epoch)
        Log("SEAF_LAAT_HOLD: shuttle=%u altitude=%.1f attempt=%u", id, pos[2]-current[2], slot.diversion_attempt);
    if (relocate && epoch == g_wave_epoch)
        Log("SEAF_LAAT_DIVERT: shuttle=%u from=%.1f,%.1f to=%.1f,%.1f stage=%d",
            id, current[0], current[1], ground[0], ground[1], stage);
}

static inline int HeavyLaatResolveBhvFlagsSlot(uintptr_t game, uint32_t eid, uintptr_t* out_addr)
{
    if (out_addr) *out_addr = 0u;
    uintptr_t tags = 0u, ttable = 0u, tdescs = 0u, tvals = 0u;
    uint32_t tmap[3] = {0}, tidx = 0u;
    if (game == 0u || !ApiRd(game + 0x3326430u, &tags, 8u) || tags < 0x10000u ||
        !ApiRd(tags + 0x18u, &ttable, 8u) || !ApiRd(tags + 0x20u, tmap, 12u) ||
        HeavyMapLookupChecked(ttable, tmap[0], tmap[1], tmap[2], eid, &tidx) != 1 || tidx >= 65536u ||
        !ApiRd(tags + 0x38u, &tvals, 8u) || tvals < 0x10000u) {
        return 0;
    }
    if (ApiRd(tags + 0x30u, &tdescs, 8u) && tdescs >= 0x10000u) {
        uintptr_t dptr = 0u;
        uint32_t owner_eid = 0u;
        if (!ApiRd(tdescs + (size_t)tidx * 8u, &dptr, 8u) || dptr < 0x10000u ||
            !ApiRd(dptr + 8u, &owner_eid, 4u) || owner_eid != eid) {
            return 0;
        }
    }
    if (out_addr) *out_addr = tvals + (size_t)tidx * 8u;
    return 1;
}

/* Tri-state EntityManager presence check for confirmed destruction vs transient read failure:
 *   1  = entity present in EM with matching `expected_res`
 *   0  = EM read succeeded cleanly and entity is gone or slot reused (confirmed destroyed)
 *  -1  = transient read error (indeterminate — caller must retain pending restore/cleanup state) */
static inline int HeavyCheckEntityEmPresence(uintptr_t game, uint32_t eid, uint64_t expected_res)
{
    if (eid == 0u || eid == 0xFFFFFFFFu || expected_res == 0ULL) return 0;
    if (game == 0u || !g_api) return -1;
    uintptr_t factory = 0u;
    uint32_t invalid = 0xFFFFFFFFu;
    if (!ApiRd(game + 0x346BF98u, &factory, 8u) || factory < 0x10000u) return -1;
    if (!ApiRd(game + 0x348456Cu, &invalid, 4u)) return -1;
    if (eid == invalid) return 0;

    CdEmLayout layout = cd_em_resolve_hf(game, g_api->read);
    uintptr_t desc_base = cd_em_records_base(factory, layout.records_offset);
    if (!desc_base) return -1;

    static uint8_t s_pres_em_buf[CD_EM_MAX_CAPACITY * CD_EM_RECORD_STRIDE];
    if (!ApiRd(desc_base, s_pres_em_buf, (size_t)layout.bounded_capacity * CD_EM_RECORD_STRIDE)) {
        return -1;
    }
    for (uint32_t i = 0u; i < layout.bounded_capacity; ++i) {
        uint32_t got_eid = 0u;
        memcpy(&got_eid, s_pres_em_buf + (size_t)i * CD_EM_RECORD_STRIDE + 8u, 4u);
        if (got_eid == eid) {
            uint64_t got_res = 0ULL;
            memcpy(&got_res, s_pres_em_buf + (size_t)i * CD_EM_RECORD_STRIDE + 0u, 8u);
            return (got_res == expected_res) ? 1 : 0;
        }
    }
    return 0;
}

static inline int HeavyLaatAnyFlagRestorePending(void)
{
    for (unsigned i = 0u; i < sizeof(g_laat_flag_restores) / sizeof(g_laat_flag_restores[0]); ++i) {
        if (g_laat_flag_restores[i].active) return 1;
    }
    return 0;
}

static inline int HeavyRecordPendingFlagRestore(uint32_t eid, uint64_t res, uint64_t orig_bit)
{
    if (!eid || !res || !(orig_bit & HEAVY_LAAT_UNTARGETED_BIT)) return 0;
    int free_idx = -1;
    for (unsigned i = 0u; i < sizeof(g_laat_flag_restores) / sizeof(g_laat_flag_restores[0]); ++i) {
        if (g_laat_flag_restores[i].active && g_laat_flag_restores[i].entity == eid) {
            g_laat_flag_restores[i].resource = res;
            g_laat_flag_restores[i].orig_bit = orig_bit & HEAVY_LAAT_UNTARGETED_BIT;
            return 1;
        }
        if (!g_laat_flag_restores[i].active && free_idx < 0) free_idx = (int)i;
    }
    if (free_idx < 0) return 0;
    g_laat_flag_restores[free_idx].active = 1;
    g_laat_flag_restores[free_idx].entity = eid;
    g_laat_flag_restores[free_idx].resource = res;
    g_laat_flag_restores[free_idx].orig_bit = orig_bit & HEAVY_LAAT_UNTARGETED_BIT;
    return 1;
}

static inline void HeavyDropPendingFlagRestore(uint32_t eid)
{
    for (unsigned i = 0u; i < sizeof(g_laat_flag_restores) / sizeof(g_laat_flag_restores[0]); ++i) {
        if (g_laat_flag_restores[i].active && g_laat_flag_restores[i].entity == eid) {
            memset(&g_laat_flag_restores[i], 0, sizeof g_laat_flag_restores[i]);
        }
    }
}

static inline int HeavyTryRestoreFlagEntry(uintptr_t game, HeavyPendingFlagRestore& entry)
{
    if (!entry.active) return 1;
    int em_st = HeavyCheckEntityEmPresence(game, entry.entity, entry.resource);
    if (em_st == 0) {
        /* Entity confirmed destroyed / slot reused -> nothing left to restore */
        memset(&entry, 0, sizeof entry);
        return 1;
    }
    if (em_st < 0) {
        /* Transient EM read failure -> retain entry for retry */
        return 0;
    }
    /* Confirm live shootable LAAT (rejects behaviour 202; retains entry on transient behaviour read failure) */
    uint64_t live_res = 0ULL;
    if (!HeavyVerifyLiveShootableLaat(game, entry.entity, NULL, &live_res, NULL, NULL, NULL, NULL) ||
        live_res != entry.resource) {
        return 0;
    }
    uintptr_t at = 0u;
    if (!HeavyLaatResolveBhvFlagsSlot(game, entry.entity, &at) || at < 0x10000u) {
        return 0;
    }
    uint64_t cur = 0ULL;
    if (!ApiRd(at, &cur, 8u)) return 0;
    uint64_t want = cur | (entry.orig_bit & HEAVY_LAAT_UNTARGETED_BIT);
    uint64_t verify = 0ULL;
    if ((cur & HEAVY_LAAT_UNTARGETED_BIT) != 0ULL ||
        (ApiWr(at, &want, 8u) && ApiRd(at, &verify, 8u) && (verify & HEAVY_LAAT_UNTARGETED_BIT) != 0ULL)) {
        memset(&entry, 0, sizeof entry);
        return 1;
    }
    return 0;
}

static inline void HeavyServiceDetachedFlagRestores(uintptr_t game, int restore_all)
{
    for (unsigned i = 0u; i < sizeof(g_laat_flag_restores) / sizeof(g_laat_flag_restores[0]); ++i) {
        HeavyPendingFlagRestore& r = g_laat_flag_restores[i];
        if (!r.active) continue;
        if (!restore_all) {
            int actively_airborne_or_crashing = 0;
            for (unsigned s = 0u; s < HEAVY_MAX_TRACKED_LAATS; ++s) {
                if ((g_tracked_laats[s].state == HEAVY_LAAT_SLOT_AIRBORNE ||
                     g_tracked_laats[s].state == HEAVY_LAAT_SLOT_CRASHING) &&
                    g_tracked_laats[s].entity == r.entity) {
                    actively_airborne_or_crashing = 1;
                    break;
                }
            }
            if (actively_airborne_or_crashing) continue;
        }
        if (HeavyTryRestoreFlagEntry(game, r)) {
            for (unsigned s = 0u; s < HEAVY_MAX_TRACKED_LAATS; ++s) {
                if (g_tracked_laats[s].state != HEAVY_LAAT_SLOT_FREE &&
                    g_tracked_laats[s].entity == r.entity) {
                    g_tracked_laats[s].untargeted_cleared = 0;
                }
            }
        }
    }
}

static inline void HeavyLaatClearUntargetedFlag(uintptr_t game, HeavyTrackedLaat& slot)
{
    if (slot.untargeted_cleared) return;
    uintptr_t at = 0u;
    if (HeavyLaatResolveBhvFlagsSlot(game, slot.entity, &at) && at >= 0x10000u) {
        uint64_t val = 0ULL;
        if (ApiRd(at, &val, 8u) && (val & HEAVY_LAAT_UNTARGETED_BIT) != 0ULL) {
            /* Refuse clearing bit 35 if the restore ledger cannot record ownership! */
            if (!HeavyRecordPendingFlagRestore(slot.entity, slot.resource, val)) {
                return;
            }
            uint64_t cleared = val & ~HEAVY_LAAT_UNTARGETED_BIT;
            if (ApiWr(at, &cleared, 8u)) {
                slot.untargeted_cleared = 1;
                slot.orig_bhv_flags = val;
            } else {
                uint64_t chk = val;
                if (ApiRd(at, &chk, 8u) && (chk & HEAVY_LAAT_UNTARGETED_BIT) != 0ULL) {
                    HeavyDropPendingFlagRestore(slot.entity);
                } else {
                    slot.untargeted_cleared = 1;
                    slot.orig_bhv_flags = val;
                }
            }
        }
    }
}

static inline int HeavyLaatRestoreUntargetedFlag(uintptr_t game, HeavyTrackedLaat& slot)
{
    if (!slot.untargeted_cleared) return 1;
    uint64_t restore_bit = (slot.orig_bhv_flags & HEAVY_LAAT_UNTARGETED_BIT)
                           ? slot.orig_bhv_flags : HEAVY_LAAT_UNTARGETED_BIT;
    if (HeavyRecordPendingFlagRestore(slot.entity, slot.resource, restore_bit)) {
        for (unsigned i = 0u; i < sizeof(g_laat_flag_restores) / sizeof(g_laat_flag_restores[0]); ++i) {
            if (g_laat_flag_restores[i].active && g_laat_flag_restores[i].entity == slot.entity) {
                if (HeavyTryRestoreFlagEntry(game, g_laat_flag_restores[i])) {
                    slot.untargeted_cleared = 0;
                    return 1;
                }
                return 0;
            }
        }
    }
    /* Fallback when ledger is full: attempt direct verified restore; never clear untargeted_cleared unless verified! */
    HeavyPendingFlagRestore direct = { 1, slot.entity, slot.resource, restore_bit & HEAVY_LAAT_UNTARGETED_BIT };
    if (HeavyTryRestoreFlagEntry(game, direct)) {
        slot.untargeted_cleared = 0;
        return 1;
    }
    return 0;
}


/* Independent, zero-credit actor ownership for ship guns and real crash effects. */
#include "autonomous_emitters.h"
static CaSourceCache g_heavy_auto_sources[2];
static unsigned g_heavy_auto_refused,g_heavy_auto_accepted;
static int HeavyAutoAlive(uint32_t entity,void* user)
{
    uintptr_t record=0;int32_t hp=0;
    return HeavyLaatAccessHealthRecord((uintptr_t)user,entity,&record,&hp) && hp>0;
}
static int HeavyAutoAllowed(uint32_t entity,uint64_t resource,int friendly,void* user)
{
    (void)entity;(void)user;
    return friendly && HeavyIsShootableSeafLaatResource(resource);
}
static uint64_t HeavyPayloadEpoch(void) { return g_wave_epoch; }
static CaPackageScope g_laat_packages = {HeavyPayloadEpoch, 0, NULL, NULL, 0};
static int HeavyAutoPayload(int explosion,uint32_t entity,uint64_t resource,
                            uint32_t type,const float* pos,const float* direction,const char* consumer,
                            CaLineCheck clear = nullptr,void* shot = nullptr)
{
    if(!g_api || !g_mod || !g_api->module_base || !entity || entity==UINT32_MAX || !resource)return 0;
    uintptr_t game=g_api->module_base("game.dll",NULL);
    CaDiagnostic diagnostic;CaDiagnosticInit(&diagnostic);
    CaContext base={g_api,g_mod,HeavyAutoAlive,(void*)game,0,&diagnostic,&g_laat_packages,g_wave_epoch},selected={0};uint32_t chosen=0;int rc=0;
    if(game){
        int found=CaChooseSource(&base,&g_heavy_auto_sources[0],HeavyAutoAllowed,
                                 1,entity,resource,&selected,&chosen);
        if(!found && CaCurrent(&base)){
            CaDiagnosticInit(&diagnostic);
            found=CaChooseSource(&base,&g_heavy_auto_sources[1],
                                 [](uint32_t, uint64_t res, int ally, void*) { return int(ally && CaSeafResource(res)); },
                                 1,0u,0ULL,&selected,&chosen);
        }
        if(found)
            rc=explosion?CaExplosion(&selected,chosen,1,type,pos):CaCheckedProjectile(&selected,chosen,1,type,pos,direction,clear,shot);
    }
    CaReport(&base,consumer,chosen?chosen:entity,selected.resource?selected.resource:resource,1,rc,&g_heavy_auto_refused,&g_heavy_auto_accepted);
    return rc;
}
static inline int HeavyLaatSpawnExplosion(uint32_t entity,uint64_t resource,uint32_t exp_type,const float pos[3])
{return HeavyAutoPayload(1,entity,resource,exp_type,pos,NULL,"laat-hull-effect");}

/* A live combat transport alone is insufficient. A recycled ID can also
 * refer to a different transport, or switch to extraction during cleanup. */
static inline bool HeavyLaatOwnsManifest(uintptr_t game, uintptr_t factory, uint32_t entity, uint64_t resource,
                                         int cargo_released)
{
    uintptr_t current_factory = 0;
    uint64_t current_resource = 0;
    int32_t stage = 0, mparent = -1;
    uint32_t flags = 0;
    /* A newly released load changes both proximity fallback and reservation
     * ownership. Defer until the caller refreshes both on its next tick. */
    return g_api && g_mod && g_api->game_state && g_api->game_state(g_mod) == HF_STATE_MISSION &&
           HeavyIsHostOrSolo() &&
           HeavyVerifyLiveShootableLaat(game, entity, &current_factory, &current_resource, &stage, &flags, NULL, NULL) &&
           current_factory == factory && current_resource == resource &&
           HeavyLaatReadMotion(game, entity, nullptr, nullptr, nullptr, nullptr, &mparent) && mparent == -1 &&
           (cargo_released || (!(flags & 1u) && stage < 7)) && HeavyVerifyRemoveEntityPin(game);
}

/* Keep only the initial descriptor identities across synchronous removals.
 * No seat, ride or actor pointer can outlive a callback. */
struct HeavyLaatManifest {
    uint8_t identity[16][20]; /* resource, entity, unit reference, network ID */
};

static inline int HeavyLaatCommitPassenger(uintptr_t game, uintptr_t factory, uint32_t shuttle_eid,
                                          uint64_t resource, const float shuttle_pos[3], int cargo_released,
                                          HeavyLaatManifest& initial, bool first, unsigned& seated)
{
    seated = 0;
    if (game == 0u || factory < 0x10000u || !HeavyVerifyRemoveEntityPin(game)) return 0;

    uintptr_t pm = 0u, ptable = 0u, pdescs = 0u, pseats = 0u;
    uint32_t pmap[3] = {0}, pidx = 0u;
    if (!ApiRd(game + 0x3326CC0u, &pm, 8u) || pm < 0x10000u ||
        !ApiRd(pm + 0x20u, &ptable, 8u) || !ApiRd(pm + 0x28u, pmap, 12u) ||
        !ApiRd(pm + 0x48u, &pseats, 8u) || pseats < 0x10000u) {
        return 0;
    }

    int plookup = HeavyMapLookupChecked(ptable, pmap[0], pmap[1], pmap[2], shuttle_eid, &pidx);
    if (plookup < 0) return 0;
    if (plookup == 0) {
        /* Shuttle genuinely has no PassengerComponent seat row */
        return 1;
    }
    if (pidx >= 65536u) return 0;

    /* A null descriptor array is optional. A failed read or malformed
     * non-null pointer cannot establish that ownership checks are absent. */
    if (!ApiRd(pm + 0x38u, &pdescs, 8u) || (pdescs && pdescs < 0x10000u)) return 0;
    if (pdescs) {
        uintptr_t dptr = 0u;
        uint32_t deid = 0u;
        if (!ApiRd(pdescs + (size_t)pidx * 8u, &dptr, 8u) || dptr < 0x10000u ||
            !ApiRd(dptr + 8u, &deid, 4u) || deid != shuttle_eid) {
            return 0;
        }
    }

    uint32_t invalid = 0xFFFFFFFFu;
    if (!ApiRd(game + 0x348456Cu, &invalid, 4u)) return 0;
    CdEmLayout layout = cd_em_resolve_hf(game, g_api->read);
    uintptr_t desc_base = cd_em_records_base(factory, layout.records_offset);
    if (!desc_base) return 0;

    static uint8_t s_pass_em_buf[CD_EM_MAX_CAPACITY * CD_EM_RECORD_STRIDE];
    if (!ApiRd(desc_base, s_pass_em_buf, (size_t)layout.bounded_capacity * CD_EM_RECORD_STRIDE)) {
        return 0;
    }

    uintptr_t rm = 0u, rtable = 0u, rdescs = 0u, rrows = 0u;
    uint32_t rmap[3] = {0};
    if (!ApiRd(game + 0x3326A88u, &rm, 8u) || rm < 0x10000u ||
        !ApiRd(rm + 0x18u, &rtable, 8u) || !ApiRd(rm + 0x20u, rmap, 12u) ||
        !ApiRd(rm + 0x38u, &rrows, 8u) || rrows < 0x10000u) {
        return 0;
    }
    if (!ApiRd(rm + 0x30u, &rdescs, 8u) || (rdescs && rdescs < 0x10000u)) return 0;

    uintptr_t seat_row = pseats + (size_t)pidx * 0x3D8u;
    uint32_t seen[16] = {0};
    /* Snapshot the complete manifest first. An unreadable late seat must
     * defer this entire impact, without partially resolving earlier rows. */
    uint32_t selected = 0u;
    uint32_t clear_mask = 0;

    HeavyEnsureSeafSoldierHashes();
    for (unsigned k = 0u; k < 16u; ++k) {
        uint32_t peid = 0u;
        if (!ApiRd(seat_row + 0x280u + (size_t)k * 4u, &peid, 4u)) {
            return 0;
        }
        if (peid == 0u || peid == 0xFFFFFFFFu || peid == invalid) continue;
        int dup = 0;
        for (unsigned j = 0u; j < k; ++j) {
            if (seen[j] != peid) continue;
            /* One decision per actor, applied to every matching seat. */
            if (clear_mask & (1u << j)) clear_mask |= (1u << k);
            dup = 1;
            break;
        }
        if (dup) continue;
        seen[k] = peid;

        uint64_t pres = 0ULL;
        const uint8_t* passenger = NULL;
        for (uint32_t si = 0u; si < layout.bounded_capacity; ++si) {
            uint32_t se = 0u;
            memcpy(&se, s_pass_em_buf + (size_t)si * CD_EM_RECORD_STRIDE + 8u, 4u);
            if (se == peid) {
                memcpy(&pres, s_pass_em_buf + (size_t)si * CD_EM_RECORD_STRIDE + 0u, 8u);
                passenger = s_pass_em_buf + (size_t)si * CD_EM_RECORD_STRIDE;
                break;
            }
        }
        if (!passenger) {
            clear_mask |= (1u << k);
            continue;
        }
        if (!HeavyIsSeafSoldierResource(pres)) continue;

        /* Authoritative seat check via RideManager (0x3326A88):
         *   - ride_val == 0x7FFF -> authoritatively UNSEATED (NEVER kill unloaded uphill ground troops!)
         *   - ride_val != 0x7FFF -> authoritatively SEATED
         *   - absent from RideManager -> require !cargo_released AND positive attachment/proximity to shuttle */
        uint32_t ridx = 0u;
        int rlookup = HeavyMapLookupChecked(rtable, rmap[0], rmap[1], rmap[2], peid, &ridx);
        if (rlookup < 0) return 0;

        int still_seated = 0;
        if (rlookup == 1) {
            if (ridx >= 65536u) return 0;
            if (rdescs) {
                uintptr_t rdptr = 0u;
                uint32_t rdeid = 0u;
                if (!ApiRd(rdescs + (size_t)ridx * 8u, &rdptr, 8u) || rdptr < 0x10000u ||
                    !ApiRd(rdptr + 8u, &rdeid, 4u) || rdeid != peid) {
                    return 0;
                }
            }
            uint32_t ride_val = 0x7FFFu;
            if (!ApiRd(rrows + (size_t)ridx * 8u, &ride_val, 4u)) return 0;
            still_seated = (ride_val != 0x7FFFu) ? 1 : 0;
        } else if (!cargo_released) {
            if (shuttle_pos == NULL || !Finite3(shuttle_pos)) return 0;
            float tpos[3] = {0};
            int32_t tparent = -1;
            if (!HeavyLaatReadMotion(game, peid, tpos, NULL, NULL, NULL, &tparent)) {
                /* Indeterminate attachment/motion on live passenger -> defer hull RemoveEntity to retry next frame! */
                return 0;
            }
            float dx = tpos[0] - shuttle_pos[0];
            float dy = tpos[1] - shuttle_pos[1];
            float dz = tpos[2] - shuttle_pos[2];
            if (tparent >= 0 || (dx * dx + dy * dy + dz * dz) <= 6.0f * 6.0f) {
                still_seated = 1;
            }
        }
        if (!still_seated) continue;
        if (first) memcpy(initial.identity[k], passenger, sizeof initial.identity[k]);
        else if (memcmp(initial.identity[k], passenger, sizeof initial.identity[k])) return 0;
        /* Validate everyone before changing anyone. Leave the other actors
         * and all their aliases intact until the next fresh pass. */
        if (!seated) {
            selected = peid;
            memset(initial.identity[k], 0, sizeof initial.identity[k]);
            clear_mask |= (1u << k);
        }
        ++seated;
    }
    /* Recheck combat ownership and exclude extraction again at commit. */
    if (!HeavyLaatOwnsManifest(game, factory, shuttle_eid, resource, cargo_released)) return 0;
    for (unsigned k = 0u; k < 16u; ++k) {
        if (!(clear_mask & (1u << k))) continue;
        uint32_t clear_seat = 0xFFFFFFFFu;
        if (!ApiWr(seat_row + 0x280u + (size_t)k * 4u, &clear_seat, 4u)) return 0;
    }
    if (selected) {
        uint32_t peid = selected;
        uintptr_t phrec = 0u;
        int32_t php = 0;
        if (HeavyLaatAccessHealthRecord(game, peid, &phrec, &php) && phrec >= 0x10000u) {
            int32_t zero_hp = 0;
            uint32_t dead_life = 2u;
            (void)ApiWr(phrec + 0x14u, &zero_hp, 4u);
            (void)ApiWr(phrec + 0x19Cu, &dead_life, 4u);
        }
        HeavyCallRemoveEntity(game, (void*)factory, peid);
    }
    return 1;
}

/* Each call can change the remaining seats, even without a mission exit.
 * Preserve the ordinary same-tick cleanup and the original 16-seat bound. */
static inline int HeavyKillSeatedLaatPassengers(uintptr_t game, uintptr_t factory, uint32_t shuttle_eid,
                                                uint64_t resource, const float shuttle_pos[3], int cargo_released,
                                                unsigned* out_removed)
{
    if (out_removed) *out_removed = 0u;
    const uint64_t epoch = g_wave_epoch;
    HeavyLaatManifest initial{};
    for (unsigned pass = 0; pass < 16; ++pass) {
        if (!HeavyLaatOwnsManifest(game, factory, shuttle_eid, resource, cargo_released)) return 0;
        unsigned seated = 0;
        if (!HeavyLaatCommitPassenger(game, factory, shuttle_eid, resource, shuttle_pos,
                                      cargo_released, initial, pass == 0, seated)) return 0;
        if (epoch != g_wave_epoch) {
            if (out_removed) *out_removed = 0u;
            return 0;
        }
        if (seated && out_removed) ++*out_removed;
        if (seated <= 1) return 1;
    }
    return 0;
}

/* Counts SEAF troopers still authoritatively seated in RideManager (0x3326A88, ride_val != 0x7FFF)
 * on `shuttle_eid` via PassengerComponent (0x3326CC0). Returns 1 on clean inspection, 0 on read failure. */
static inline int HeavyLaatCountSeatedPassengers(uintptr_t game, uintptr_t factory, uint32_t shuttle_eid,
                                                 unsigned* out_seated)
{
    if (out_seated) *out_seated = 0u;
    if (game == 0u || factory < 0x10000u) return 0;

    uintptr_t pm = 0u, ptable = 0u, pdescs = 0u, pseats = 0u;
    uint32_t pmap[3] = {0}, pidx = 0u;
    if (!ApiRd(game + 0x3326CC0u, &pm, 8u) || pm < 0x10000u ||
        !ApiRd(pm + 0x20u, &ptable, 8u) || !ApiRd(pm + 0x28u, pmap, 12u) ||
        !ApiRd(pm + 0x48u, &pseats, 8u) || pseats < 0x10000u) {
        return 0;
    }

    int plookup = HeavyMapLookupChecked(ptable, pmap[0], pmap[1], pmap[2], shuttle_eid, &pidx);
    if (plookup < 0) return 0;
    if (plookup == 0) return 1;
    if (pidx >= 65536u) return 0;

    if (!ApiRd(pm + 0x38u, &pdescs, 8u) || (pdescs && pdescs < 0x10000u)) return 0;
    if (pdescs) {
        uintptr_t dptr = 0u;
        uint32_t deid = 0u;
        if (!ApiRd(pdescs + (size_t)pidx * 8u, &dptr, 8u) || dptr < 0x10000u ||
            !ApiRd(dptr + 8u, &deid, 4u) || deid != shuttle_eid) {
            return 0;
        }
    }

    uint32_t invalid = 0xFFFFFFFFu;
    if (!ApiRd(game + 0x348456Cu, &invalid, 4u)) return 0;

    uintptr_t rm = 0u, rtable = 0u, rdescs = 0u, rrows = 0u;
    uint32_t rmap[3] = {0};
    if (!ApiRd(game + 0x3326A88u, &rm, 8u) || rm < 0x10000u ||
        !ApiRd(rm + 0x18u, &rtable, 8u) || !ApiRd(rm + 0x20u, rmap, 12u) ||
        !ApiRd(rm + 0x38u, &rrows, 8u) || rrows < 0x10000u) {
        return 0;
    }
    if (!ApiRd(rm + 0x30u, &rdescs, 8u) || (rdescs && rdescs < 0x10000u)) return 0;

    uintptr_t seat_row = pseats + (size_t)pidx * 0x3D8u;
    uint32_t seen[16] = {0};
    unsigned seen_n = 0u;
    unsigned seated = 0u;

    for (unsigned k = 0u; k < 16u; ++k) {
        uint32_t peid = 0u;
        if (!ApiRd(seat_row + 0x280u + (size_t)k * 4u, &peid, 4u)) return 0;
        if (peid == 0u || peid == 0xFFFFFFFFu || peid == invalid) continue;
        int dup = 0;
        for (unsigned j = 0u; j < seen_n; ++j) {
            if (seen[j] == peid) { dup = 1; break; }
        }
        if (dup) continue;
        seen[seen_n++] = peid;

        uint32_t ridx = 0u;
        int rlookup = HeavyMapLookupChecked(rtable, rmap[0], rmap[1], rmap[2], peid, &ridx);
        if (rlookup < 0) return 0;
        if (rlookup == 1) {
            if (ridx >= 65536u) return 0;
            if (rdescs) {
                uintptr_t rdptr = 0u;
                uint32_t rdeid = 0u;
                if (!ApiRd(rdescs + (size_t)ridx * 8u, &rdptr, 8u) || rdptr < 0x10000u ||
                    !ApiRd(rdptr + 8u, &rdeid, 4u) || rdeid != peid) {
                    return 0;
                }
            }
            uint32_t ride_val = 0x7FFFu;
            if (!ApiRd(rrows + (size_t)ridx * 8u, &ride_val, 4u)) return 0;
            if (ride_val != 0x7FFFu) ++seated;
        }
    }

    if (out_seated) *out_seated = seated;
    return 1;
}

// Integrate the rotating lateral velocity exactly. Terrain probes and the
// last partial frame must use the same horizontal path at every frame rate.
static constexpr float HeavyCrashSpinRate = 5.4f, HeavyCrashDrift = 4.8f;
static float HeavyLaatCrashHeight(const HeavyTrackedLaat& slot, float t)
{
    return slot.crash_origin[2] + (slot.initial_vz - .5f * slot.crash_gravity * t) * t;
}

static void HeavyLaatCrashPosition(const HeavyTrackedLaat& slot, float t, float* out)
{
    const float yaw = slot.initial_yaw_rad + HeavyCrashSpinRate * t;
    const float radius = HeavyCrashDrift / HeavyCrashSpinRate;
    out[0] = slot.crash_origin[0] + slot.base_vx * t + radius * (sinf(yaw) - sinf(slot.initial_yaw_rad));
    out[1] = slot.crash_origin[1] + slot.base_vy * t + radius * (cosf(slot.initial_yaw_rad) - cosf(yaw));
    out[2] = HeavyLaatCrashHeight(slot, t);
}

// Scan the full flight at launch, then check just the next frame during descent.
// Keep the upper (contact) side of the bracket even at a discontinuous cliff.
static bool HeavyLaatTraceCrash(uintptr_t game, uint64_t epoch, HeavyTrackedLaat& slot, float end, int intervals)
{
    const uint32_t eid = slot.entity;
    HeavyTerrain terrain;
    const HeavyRay ray = game && terrain.Open(game) ? HeavyTerrainRay(game) : nullptr;
    if (WorkerStopped() || epoch != g_wave_epoch || slot.entity != eid || slot.state != HEAVY_LAAT_SLOT_CRASHING)
        return false;
    if (!ray) return true;

    // A ray miss keeps the pad/host fallback. A retired mission must stop the tick.
    auto sample = [&](float t, float& ground, float& gap) {
        float point[3];
        HeavyLaatCrashPosition(slot, t, point);
        const float hull = point[2];
        const float upper = fmaxf(hull, slot.ground_z);
        const float low = fminf(hull, slot.ground_z);
        const float top = fmaxf(slot.crash_origin[2], upper);
        point[2] = top;
        // Start above late cliffs. Overlap the 160 m rays even on a deep dive.
        for (unsigned segment = 0; ; ++segment) {
            const bool hit = HeavySurface(ray, point, ground);
            if (!HeavyFlightAuthority(epoch) || slot.entity != eid || slot.state != HEAVY_LAAT_SLOT_CRASHING) return -1;
            if (hit) break;
            // At planned contact the old pad can be a mesa above the actual floor.
            const bool check_below_pad = !intervals && t >= slot.crash_duration_s && point[2] > upper;
            if (!check_below_pad && low >= point[2] - 90.f) return 0;
            // Three rays cover a 250 m dive. The 12 s fall limit is 2448 m (17 steps of up to 150 m).
            if (segment == 17 || (segment >= 2 && point[2] <= upper)) return 0;
            point[2] = fmaxf(point[2] - 150.f, fminf(point[2] - 90.f, upper));
        }
        gap = hull - (ground + .8f);
        return 1;
    };

    float lo = slot.crash_elapsed_s, above = 0;
    for (int i = 0; i <= intervals; ++i) {
        float hi = i == intervals ? end : .05f + (end - .05f) * i / intervals;
        float ground, gap;
        const int result = sample(hi, ground, gap);
        // On high launches the reference floor can still be below the last ray.
        if (result == 0 && intervals && HeavyLaatCrashHeight(slot, hi) > slot.ground_z + 96.f) {
            lo = hi;
            above = 0;
            continue;
        }
        if (result <= 0) return result == 0;
        if (gap > 0) {
            if (!intervals && hi >= slot.crash_duration_s && ground < slot.ground_z) {
                // Only extend the parabola if the planned contact point is still in open air.
                slot.ground_z = ground;
                const float drop = fmaxf(0.f, slot.crash_origin[2] - (ground + .8f));
                const float vz = slot.initial_vz, gravity = slot.crash_gravity;
                const float fall = (vz + sqrtf(fmaxf(0.f, vz*vz + 2.f*gravity*drop))) / gravity;
                slot.crash_duration_s = fminf(12.f, fmaxf(slot.crash_duration_s, fmaxf(hi + .05f, fall)));
            }
            lo = hi;
            above = gap;
            continue;
        }
        if (!intervals && hi == slot.crash_duration_s && ground == slot.ground_z) return true;
        for (int step = 0; step < 6; ++step) {
            const float mid = (lo + hi) * .5f;
            float z, delta;
            const int hit = sample(mid, z, delta);
            if (hit < 0) return false;
            if (!hit) break;
            if (delta > 0) {
                lo = mid;
                above = delta;
            } else {
                hi = mid;
                ground = z;
                gap = delta;
            }
        }
        // A final interpolated probe preserves sub-millimetre accuracy on
        // smooth slopes. Never interpolate across an unverified height jump.
        if (above > 0 && gap < 0) {
            const float t = lo + (hi - lo) * above / (above - gap);
            float z, delta;
            const int hit = sample(t, z, delta);
            if (hit < 0) return false;
            if (hit && fabsf(delta) < .0005f) {
                hi = t;
                ground = z;
            }
        }
        slot.ground_z = ground;
        slot.crash_duration_s = fmaxf(.05f, hi);
        break;
    }
    return true;
}

static inline void HeavyLaatBeginCrash(uintptr_t game, HeavyTrackedLaat& slot, const float pos[3], const float vel[3],
                                       int is_takeoff = 0)
{
    const uint64_t epoch = g_wave_epoch;
    const uint32_t eid = slot.entity;
    const HeavyTrackedLaat backup = slot;
    uint8_t launched = slot.launch_fx_spawned || HeavyLaatHasLaunchedFx(eid, slot.resource);
    uint8_t attempts = slot.launch_fx_attempts;
    bool extracted = false, attached = false;
    const auto rollback = [&] {
        if (epoch != g_wave_epoch || slot.entity != eid || slot.state == HEAVY_LAAT_SLOT_FREE) return;
        if (extracted || attached) {
            HeavyDropPendingFlagRestore(eid);
            HeavyLaatRetire(slot, epoch);
        } else {
            slot = backup;
            slot.launch_fx_spawned = launched;
            slot.launch_fx_attempts = attempts;
        }
    };
    slot.state = HEAVY_LAAT_SLOT_CRASHING;
    slot.crash_is_takeoff = is_takeoff ? 1 : 0;
    memcpy(slot.crash_origin, pos, 12u);
    memcpy(slot.crash_pos, pos, 12u);
    slot.crash_elapsed_s = 0.0f;
    slot.impact_fx_stage = 0;
    slot.impact_fx_retries = 0;
    uint32_t r = HeavyLaatNextRng();
    slot.next_trail_exp_s = 0.40f;
    slot.trail_step = 0u;
    slot.spin_yaw_rad = (float)((r >> 8) & 0xFFu) * 0.02454369f;

    /* Forward/angled horizontal momentum along approach vector (or random banking heading) */
    float vx = vel[0], vy = vel[1];
    float hspeed = sqrtf(vx * vx + vy * vy);
    if (hspeed < 8.0f) {
        float ang = slot.have_anchor
                    ? atan2f(slot.anchor_pos[1] - pos[1], slot.anchor_pos[0] - pos[0]) + 0.38f
                    : slot.spin_yaw_rad;
        vx = 12.0f * cosf(ang);
        vy = 12.0f * sinf(ang);
    } else if (hspeed > 18.0f) {
        float scale = 18.0f / hspeed;
        vx *= scale;
        vy *= scale;
    }
    slot.base_vx = vx;
    slot.base_vy = vy;
    slot.initial_yaw_rad = slot.spin_yaw_rad = atan2f(vy, vx);

    // Solve the fall to the pad or host floor as a fallback when terrain is unavailable.
    const float initial_drop = fmaxf(1.f, pos[2] - slot.ground_z - .8f);
    const float planned = 1.56f + .18f * ((r & 255u) / 255.f);
    slot.crash_gravity = 26.f;
    const float down = fminf(48.f, fmaxf(16.f, initial_drop / planned - .5f * slot.crash_gravity * planned));
    slot.initial_vz = -down;
    const float fall = (sqrtf(down*down + 2.f * slot.crash_gravity * initial_drop) - down) / slot.crash_gravity;
    slot.crash_duration_s = fmaxf(.45f, fminf(12.f, fall));
    // The trace requires CRASHING. Commit that state only after both callbacks confirm the hull.
    const bool traced = HeavyLaatTraceCrash(game, epoch, slot, 12.f, 32);
    if (!traced || epoch != g_wave_epoch || slot.entity != eid || slot.state != HEAVY_LAAT_SLOT_CRASHING)
        return rollback();
    slot.state = backup.state;
    const auto confirmed = [&] {
        if (!HeavyFlightAuthority(epoch) || slot.entity != eid || slot.state != backup.state) return false;
        uint64_t live_res;
        const bool live = HeavyVerifyLiveShootableLaat(game, eid, nullptr, &live_res, nullptr, nullptr,
                                                       nullptr, nullptr, nullptr, &extracted) && live_res == slot.resource;
        int32_t iparent = -1;
        const bool motion_ok = HeavyLaatReadMotion(game, eid, nullptr, nullptr, nullptr, nullptr, &iparent);
        attached = motion_ok && iparent != -1;
        return live && motion_ok && iparent == -1;
    };
    if (!confirmed()) return rollback();

    /* Stage (a): Mid-air engine hit explosion (43u ThrusterExplosion) */
    if (!launched && attempts < 4u) {
        const int fx_rc = HeavyLaatSpawnExplosion(eid, slot.resource, HF_EXPLOSION_GUNSHIP_BEHAVIOR_2, pos);
        const bool valid = confirmed();
        if (epoch != g_wave_epoch || slot.entity != eid || slot.resource != backup.resource || slot.state != backup.state)
            return;
        // An accepted blast must survive a transient post-dispatch read failure.
        if (fx_rc == HF_ACT_REQUESTED) {
            launched = slot.launch_fx_spawned = 1;
            HeavyLaatRecordLaunchedFx(eid, slot.resource);
        } else {
            slot.launch_fx_attempts = ++attempts;
            if (attempts < 4u) return rollback();
        }
        if (!valid) return rollback();
    }
    slot.state = HEAVY_LAAT_SLOT_CRASHING;

    /* Keep live HealthManager HP at 1 so native death doesn't pop the hull out mid-air. */
    uintptr_t hrec = 0u;
    int32_t cur_hp = 0;
    if (HeavyLaatAccessHealthRecord(game, slot.entity, &hrec, &cur_hp) && hrec >= 0x10000u) {
        int32_t hold_hp = 1;
        uint32_t alive_life = 0u;
        (void)ApiWr(hrec + 0x14u, &hold_hp, 4u);
        (void)ApiWr(hrec + 0x19Cu, &alive_life, 4u);
    }
}

static inline void HeavyLaatNotifySpawn(uint32_t entity, uint64_t resource)
{
    if (entity == 0u || entity == 0xFFFFFFFFu || !HeavyIsShootableSeafLaatResource(resource)) return;
    ULONGLONG now_ms = HeavyNowMs();
    int in_scope = (InterlockedCompareExchange(&g_in_admitted_1401_spawn_scope, 0, 0) > 0) ? 1 : 0;
    EnterCriticalSection(&g_lock);
    for (unsigned i = 0u; i < g_pending_laat_count; ++i) {
        if (g_pending_laat_spawns[i].entity == entity) {
            if (in_scope && g_pending_laat_spawns[i].resource == resource) g_pending_laat_spawns[i].in_admitted_scope = 1;
            LeaveCriticalSection(&g_lock);
            return;
        }
    }
    if (g_pending_laat_count < 16u) {
        g_pending_laat_spawns[g_pending_laat_count].entity = entity;
        g_pending_laat_spawns[g_pending_laat_count].resource = resource;
        g_pending_laat_spawns[g_pending_laat_count].spawn_ms = now_ms;
        g_pending_laat_spawns[g_pending_laat_count].in_admitted_scope = in_scope;
        g_pending_laat_spawns[g_pending_laat_count].ambiguous_origin = 0;
        ++g_pending_laat_count;
    }
    LeaveCriticalSection(&g_lock);
}

/* Returns:
 *   1  = enrolled or already tracked
 *   0  = transiently not ready yet (e.g. BehaviorManager row not populated yet; retain pending spawn to retry)
 *  -1  = permanently rejected or entity confirmed absent in EntityManager */
static inline int HeavyLaatEnrollEntity(uintptr_t game, uint32_t eid, uint64_t res, float fallback_ground_z,
                                        int from_spawn_event, ULONGLONG spawn_ms,
                                        int in_admitted_scope, int ambiguous_same_res_spawns)
{
    if (eid == 0u || !HeavyIsShootableSeafLaatResource(res)) return -1;
    for (unsigned i = 0u; i < HEAVY_MAX_TRACKED_LAATS; ++i) {
        if (g_tracked_laats[i].state != HEAVY_LAAT_SLOT_FREE && g_tracked_laats[i].entity == eid) return g_tracked_laats[i].resource == res ? 1 : -1;
    }
    uintptr_t factory = 0u;
    uint64_t verified_res = 0ULL;
    int32_t stage = 0;
    uint32_t bhv_pflags = 0u;
    if (!HeavyVerifyLiveShootableLaat(game, eid, &factory, &verified_res, &stage, &bhv_pflags, NULL, NULL)) {
        int em_st = HeavyCheckEntityEmPresence(game, eid, res);
        return (em_st == 0) ? -1 : 0;
    }
    /* A stale event must not supply scope or authority to another resource. */
    if (verified_res != res) return -1;

    int free_idx = -1;
    for (unsigned i = 0u; i < HEAVY_MAX_TRACKED_LAATS; ++i) {
        if (g_tracked_laats[i].state == HEAVY_LAAT_SLOT_FREE) {
            free_idx = (int)i;
            break;
        }
    }
    if (free_idx < 0) return 0;

    float pos[3];
    int32_t parent = -1;
    if (!HeavyLaatReadMotion(game, eid, pos, NULL, NULL, NULL, &parent)) return 0;
    if (parent != -1) return -1;

    int already_released = ((bhv_pflags & 1u) != 0u || stage >= 7) ? 1 : 0;

    HeavyTrackedLaat& slot = g_tracked_laats[free_idx];
    memset(&slot, 0, sizeof slot);
    slot.state = already_released ? HEAVY_LAAT_SLOT_DEPARTING : HEAVY_LAAT_SLOT_AIRBORNE;
    slot.entity = eid;
    slot.resource = verified_res;
    slot.combat_hp = HEAVY_LAAT_COMBAT_MAX_HP;
    slot.ever_released_cargo = already_released;
    slot.from_spawn_event = from_spawn_event ? 1 : 0;
    slot.in_admitted_scope = in_admitted_scope ? 1 : 0;
    slot.spawn_ms = spawn_ms;
    slot.ambiguous_origin = ambiguous_same_res_spawns;
    slot.next_fire_s = 0.25f;

    if (HeavyLaatReadAnchor(game, eid, slot.anchor_pos)) {
        slot.have_anchor = 1;
        slot.ground_z = slot.anchor_pos[2];
    } else {
        slot.ground_z = fallback_ground_z;
    }

    if (!already_released && slot.from_spawn_event) {
        slot.reservation_bound = HeavyBindInflightShuttleEntity(
            eid, verified_res, 1, spawn_ms, slot.in_admitted_scope,
            slot.have_anchor, slot.have_anchor ? slot.anchor_pos : NULL,
            ambiguous_same_res_spawns);
    }

    float entry_xy = -1.f, entry_alt = 0.f;
    if (slot.have_anchor) {
        const float x = pos[0] - slot.anchor_pos[0], y = pos[1] - slot.anchor_pos[1];
        entry_xy = sqrtf(x*x + y*y);
        entry_alt = pos[2] - slot.ground_z;
    } else if (fallback_ground_z == 0.0f) {
        slot.ground_z = pos[2] - 75.0f;
    }

    uintptr_t hrec = 0u;
    int32_t hm_hp = 0;
    if (HeavyLaatAccessHealthRecord(game, eid, &hrec, &hm_hp) && hrec >= 0x10000u) {
        if (hm_hp > HEAVY_LAAT_COMBAT_MAX_HP || hm_hp <= 0) {
            hm_hp = HEAVY_LAAT_COMBAT_MAX_HP;
            (void)ApiWr(hrec + 0x14u, &hm_hp, 4u);
        }
        slot.combat_hp = hm_hp;
        slot.last_hm_hp = hm_hp;
        slot.have_hm_hp = 1;
    }
    // Retain native targeting protection. Only real health loss can initiate a crash.
    Log("SEAF_LAAT_ENROLL: shuttle=%u res=0x%016llx cargo_released=%d native_ai_exposed=%d event=%d scope=%d ambiguous=%d anchor=%d bound_at_entry=%d stage=%d entry_xy=%.1f entry_alt=%.1f",
        eid, (unsigned long long)verified_res,
        already_released, slot.untargeted_cleared, slot.from_spawn_event,
        slot.in_admitted_scope, slot.ambiguous_origin, slot.have_anchor, slot.reservation_bound,
        stage, entry_xy, entry_alt);
    return 1;
}

constexpr uint64_t HeavyGreenBolt = 0x0534ff3653cc0ceeULL; // Empire ship palette, not the red E-Web
constexpr uint64_t HeavyRepublicGreenBolt = 0xbd55d16f66321399ULL; // content/clonedivers/seaf/laat/republic_green_bolt
static void HeavyRegisterBolt()
{
    ca_imperial_bolt.type = ca_republic_bolt.type = 0;
    if (!g_api->add_projectile) return;
    // Never branch on mode or host role here. Even a refused first row must
    // leave the second registration in the same place in the SDK sequence.
    auto add = [](CaPayload& payload, const char* name, uint64_t effect) {
        HfProjectile bolt{};
        bolt.size = sizeof bolt;
        bolt.name = name;
        bolt.base = HF_PROJECTILE_LAS12_SAI;
        bolt.visual_from = 83; // HMG effect parameters only, no HMG ballistics
        bolt.spawn_effect = effect;
        const uint32_t type = g_api->add_projectile(g_mod, &bolt);
        if (type >= 351 && type <= 1374) payload.type = type;
        else Log("SEAF_LAAT_CAS: projectile registration refused for %s", name);
    };
    add(ca_imperial_bolt, "local/heavy-seaf-presence/shuttle-green", HeavyGreenBolt);
    add(ca_republic_bolt, "local/heavy-seaf-presence/laat-republic-green", HeavyRepublicGreenBolt);
}

static uint32_t HeavyLaatBoltType()
{
    const bool empire = OptionsVerifiedEmpirePack();
    if (!empire && !OptionsVerifiedClonesPack()) return HF_PROJECTILE_LAS12_SAI;
    const CaPayload* bolt = empire ? &ca_imperial_bolt : &ca_republic_bolt;
    if (!bolt->type) {
        static bool warned[2];
        if (!warned[empire]) {
            warned[empire] = true;
            Log("SEAF_LAAT_CAS: %s green bolt unavailable, skipping support fire", empire ? "Imperial" : "Republic");
        }
    }
    return bolt->type;
}

static bool HeavyBoltSafe(uint32_t type)
{
    if (!type || !g_api->get_live) return false;
    if (type != HF_PROJECTILE_LAS12_SAI) {
        const uint64_t effect = type == ca_imperial_bolt.type ? HeavyGreenBolt :
            type == ca_republic_bolt.type ? HeavyRepublicGreenBolt : 0;
        if (!effect || !g_api->projectile_row || ca_imperial_bolt.type == ca_republic_bolt.type) return false;
        HfProjectileSettings row;
        if (!ApiRd(g_api->projectile_row(type), &row, sizeof row) ||
            row.type != type || row.spawn_effect != effect) return false;
    }
    // Confirm a single straight bolt with no bounce or area payload. Live
    // settings can differ from the build catalogue after other mods load.
    static const struct { HfField field; double value; } pins[] = {
        {HF_FIELD(ProjectileSettings, pellet_count), 1},
        {HF_FIELD(ProjectileSettings, velocity), 100},
        {HF_FIELD(ProjectileSettings, drag), 0},
        {HF_FIELD(ProjectileSettings, gravity), 0},
        {HF_FIELD(ProjectileSettings, lifetime), 6},
        {HF_FIELD(ProjectileSettings, lifetime_variance), 0},
        {HF_FIELD(ProjectileSettings, ricochets), 0},
        {HF_FIELD(ProjectileSettings, impact_explosion), 0},
        {HF_FIELD(ProjectileSettings, expiry_explosion), 0}
    };
    for (const auto& pin : pins) {
        HfLiveValue v{};
        if (!g_api->get_live(g_mod, type, &pin.field, &v) ||
            v.now.type != pin.field.type || v.now.number != pin.value) return false;
    }
    return true;
}

static bool HeavyGroundEnemy(uint64_t type)
{
    if (!HeavyIsKnownEnemyResource(type) || HeavyIsProvenNonWalkingResource(type)) return false;
    const auto* a = steer::armor_of(type);
    return !(a && a->skip) && type != HF_ENTITY_GUNSHIP && type != HF_ENTITY_STINGRAY &&
        type != HF_ENTITY_ELEVATED_OVERSEER && type != HF_ENTITY_WATCHER &&
        type != 0x64090088502435DDull && type != 0xF0B26FA9258128D3ull; // Shriekers
}

static bool HeavyLaneClear(const float* from, const float* direction, const HeavyProtection& scene)
{
    // Include overshoot through the full six-second path. Protect the
    // near edge even if the player or relay centre lies beyond the aim.
    double start[3], end[3];
    for (int n = 0; n < 3; ++n) {
        start[n] = from[n];
        end[n] = from[n] + 600.0 * direction[n];
    }
    for (unsigned i = 0; i < scene.count; ++i) {
        const auto& b = scene.bodies[i];
        const double low[] = {b.p[0], b.p[1], b.p[2]};
        const double hi[] = {b.p[0], b.p[1], b.p[2] + 2.5};
        // Allow a diver to sprint across the line during bolt travel.
        double margin = b.radius;
        if (b.kind == HeavyProtection::player || b.kind == HeavyProtection::vehicle)
            margin += fmin(18., sqrt(steer::dist2(start, low)) * .1);
        if (steer::segment_distance(start, end, low, hi) <= margin) return false;
    }
    return true;
}

struct HeavyShot {
    uintptr_t game;
    uint64_t epoch, hull;
    uint32_t ship, type, index;
    HeavyActor enemy;
    float anchor[3], ship_pos[3], target[3], from[3], direction[3];

    bool Hostile() const {
        uintptr_t health, masks;
        int32_t hp;
        uint32_t life, fi, mask;
        const uintptr_t fm = (uintptr_t)hf_global_FactionManager(g_mod);
        return fm && HeavyIndex(fm + 0x12050, enemy.id, fi) == 1 && fi < 65536 &&
            ApiRd(fm + offsetof(HfFactionManager, masks), &masks, 8) && masks >= 0x10000 &&
            ApiRd(masks + fi*4, &mask, 4) && (mask & 0xEu) && !(mask & 1u) &&
            HeavyLaatAccessHealthRecord(game, enemy.id, &health, &hp) && hp > 0 &&
            ApiRd(health + 0x19C, &life, 4) && life == 0;
    }

    static int Recheck(void* data) {
        const auto& s = *(const HeavyShot*)data;
        if (!HeavyFlightAuthority(s.epoch) || s.type != HeavyLaatBoltType() || !HeavyBoltSafe(s.type)) return 0;
        uintptr_t factory;
        uint64_t hull;
        int32_t stage;
        uint32_t flags;
        if (!HeavyVerifyLiveShootableLaat(s.game, s.ship, &factory, &hull, &stage, &flags, nullptr, nullptr) ||
            hull != s.hull || (flags & 1) || stage < 1 || stage >= 7) return 0;
        const auto layout = cd_em_resolve_hf(s.game, g_api->read);
        HeavyActor current;
        float p[3];
        HeavyProtection fresh;
        return s.index < layout.bounded_capacity &&
            ApiRd(cd_em_record_at(factory, layout.records_offset, s.index), &current, sizeof current) &&
            !memcmp(&s.enemy, &current, sizeof current) && s.Hostile() &&
            HeavyLaatReadMotion(s.game, s.enemy.id, p, nullptr, nullptr, nullptr) && !memcmp(p, s.target, 12) &&
            HeavyLaatReadMotion(s.game, s.ship, p, nullptr, nullptr, nullptr) && !memcmp(p, s.ship_pos, 12) &&
            HeavyLaatReadAnchor(s.game, s.ship, p) && !memcmp(p, s.anchor, 12) &&
            HeavyClearOfFlights(s.anchor, s.ship) && HeavyCollectProtection(s.game, fresh) &&
            fresh.Clear(s.anchor) && HeavyLaneClear(s.from, s.direction, fresh) &&
            HeavyFireProtectionReady(s.game, factory) && HeavyFlightAuthority(s.epoch);
    }
};

static void HeavySupportFire(uintptr_t game, uint64_t epoch, HeavyTrackedLaat& slot, uintptr_t factory,
                             const float* pos, const float* vel, const HeavyProtection& scene)
{
    const uint32_t type = HeavyLaatBoltType();
    if (!type || !g_api->global || !HeavyFlightAuthority(epoch) ||
        !HeavyFireProtectionReady(game, factory)) return;
    static HeavyActor actors[CD_EM_MAX_CAPACITY];
    const auto layout = cd_em_resolve_hf(game, g_api->read);
    const uintptr_t rows = cd_em_records_base(factory, layout.records_offset);
    HeavyMotionView motion;
    if (!rows || !ApiRd(rows, actors, layout.bounded_capacity * sizeof *actors) || !motion.Open(game, true)) return;
    HeavyShot shot{};
    shot.game = game; shot.epoch = epoch; shot.ship = slot.entity;
    shot.type = type; shot.hull = slot.resource;
    memcpy(shot.ship_pos, pos, 12);
    memcpy(shot.anchor, slot.anchor_pos, 12);
    // Alternate chin guns. Track direction of flight, retaining the approach
    // heading in a hover instead of rotating the muzzle with every victim.
    float dx = slot.heading[0], dy = slot.heading[1];
    if (dx*dx + dy*dy < .5f) {
        dx = vel[0]; dy = vel[1];
        if (dx*dx + dy*dy < 16.f) { dx = shot.anchor[0]-pos[0]; dy = shot.anchor[1]-pos[1]; }
    }
    float speed = sqrtf(dx*dx + dy*dy);
    if (speed < .01f) { dx = 0; dy = 1; speed = 1; }
    dx /= speed; dy /= speed;
    slot.heading[0] = dx; slot.heading[1] = dy;
    float side = slot.bolts & 1u ? 1.25f : -1.25f;
    shot.from[0] = pos[0] + 4.5f*dx - side*dy;
    shot.from[1] = pos[1] + 4.5f*dy + side*dx;
    shot.from[2] = pos[2] - 1.8f;

    // Prefer threats on the ground close to the drop. Skip an unsafe target
    // and continue looking instead of spraying blindly through the LZ.
    float best = 95.f*95.f;
    HeavyShot selected{};
    for (uint32_t i = 0; i < layout.bounded_capacity; ++i) {
        shot.enemy = actors[i]; shot.index = i;
        if (!shot.enemy.id || shot.enemy.id == UINT32_MAX || !HeavyGroundEnemy(shot.enemy.type)) continue;
        float v[3];
        if (!motion.Read(shot.enemy.id, shot.target, v)) continue;
        const float x = shot.target[0] - shot.anchor[0], y = shot.target[1] - shot.anchor[1];
        const float r2 = x*x + y*y;
        if (r2 < 12*12 || r2 >= best || fabsf(shot.target[2]-shot.anchor[2]) > 22 ||
            fabsf(v[2]) > 6 || v[0]*v[0]+v[1]*v[1] > 25*25) continue;
        float length = 0;
        for (int k = 0; k < 2; ++k) {
            const float lead = length * .01f;
            length = 0;
            for (int n = 0; n < 3; ++n) {
                float delta = shot.target[n] - shot.from[n] + (n == 2 ? 1.0f : v[n]*lead);
                shot.direction[n] = delta;
                length += delta*delta;
            }
            length = sqrtf(length);
        }
        if (length < 12 || length > 200 || shot.direction[2] > -2) continue;
        for (float& d : shot.direction) d /= length;
        if (shot.direction[2] > -.08f || !HeavyLaneClear(shot.from, shot.direction, scene) || !shot.Hostile()) continue;
        best = r2;
        selected = shot;
    }
    if (!selected.enemy.id || !HeavyFlightAuthority(epoch)) return;
    const int rc = HeavyAutoPayload(0, slot.entity, slot.resource, type, selected.from,
                                    selected.direction, "laat-support", HeavyShot::Recheck, &selected);
    if (rc != HF_ACT_REQUESTED || !HeavyFlightAuthority(epoch)) return;
    ++slot.bolts;
    slot.next_fire_s = slot.age_s + (slot.bolts % 3 ? .16f : 1.15f);
    if (slot.bolts == 1)
        Log("SEAF_LAAT_CAS: shuttle=%u target=%u type=%u altitude=%.1f",
            slot.entity, selected.enemy.id, type, pos[2] - slot.ground_z);
}

static inline void HeavyLaatResetAll(uintptr_t game_for_restore)
{
    HeavyLaatUnpublishCrashTable();
    HeavyLaatClearLaunchFx();
    memset(g_heavy_auto_sources,0,sizeof g_heavy_auto_sources);
    EnterCriticalSection(&g_lock);
    g_pending_laat_count = 0u;
    LeaveCriticalSection(&g_lock);

    for (unsigned i = 0u; i < HEAVY_MAX_TRACKED_LAATS; ++i) {
        if (g_tracked_laats[i].state != HEAVY_LAAT_SLOT_FREE) {
            (void)HeavyLaatRestoreUntargetedFlag(game_for_restore, g_tracked_laats[i]);
        }
    }
    HeavyServiceDetachedFlagRestores(game_for_restore, 1);
    memset(g_tracked_laats, 0, sizeof g_tracked_laats);
    g_laat_scan_accum_s = 0.0f;
}

/* Exit and entry may both arrive between director ticks. Retire the old
 * pose, slots and arrivals at exit without accessing the departing world.
 * Idle ticks can still restore flags there. On re-entry the same IDs may
 * belong to new actors, including arrivals already reported before entry. */
static bool g_laat_world_retired;
static inline void HeavyLaatMissionBoundary(bool entering)
{
    g_laat_pkgs_warmed = 0;
    if (!entering) {
        HeavyLaatResetAll(0u);
        g_laat_world_retired = true;
    } else {
        HeavyLaatUnpublishCrashTable();
        HeavyLaatClearLaunchFx();
        if (g_laat_world_retired) {
            memset(g_laat_flag_restores, 0, sizeof g_laat_flag_restores);
            g_laat_world_retired = false;
        }
    }
}

static inline void HeavyLaatLeaveMission(void)
{
    uintptr_t g = (g_api && g_api->module_base) ? g_api->module_base("game.dll", NULL) : 0u;
    HeavyLaatResetAll(g);
    if (HeavyLaatAnyFlagRestorePending()) {
        HeavyServiceDetachedFlagRestores(g, 1);
    }
    if (HeavyLaatAnyTemplateHeld()) {
        HeavyLaatSyncHealthTemplates(0);
    }
}

static inline void HeavyLaatCombatTick(HfMod* mod, float dt, uint32_t state)
{
    static int s_was_active_mission_host = 0;
    (void)mod;
    if (WorkerStopped()) return;
    if (!g_api || !g_mod) {
        HeavyLaatUnpublishCrashTable();
        return;
    }
    if (state == HF_STATE_MISSION && g_laat_world_retired) HeavyLaatMissionBoundary(true);
    const uint64_t epoch = g_wave_epoch;
    // Replicated shots need their visuals on every peer, independent of host changes.
    if (state != HF_STATE_MISSION) {
        g_laat_pkgs_warmed = 0;
    } else if (g_api->size >= offsetof(HfApi, load_package) + sizeof(g_api->load_package) &&
               g_api->load_package != NULL) {
        const bool empire = OptionsVerifiedEmpirePack();
        const uint64_t ids[] = {
            CA_SAI_PACKAGE,
            HEAVY_LAAT_PKG_THRUSTER_EXP,
            empire ? CA_GREEN_PACKAGE : 0
        };
        for (int k = 0; k < 3; ++k) {
            if (!ids[k] || (g_laat_pkgs_warmed & (1 << k))) continue;
            const int result = g_api->load_package(g_mod, ids[k]);
            if (epoch != g_wave_epoch || WorkerStopped()) return;
            // Only pending loads need another poll. Refusal is terminal.
            if (!result || result == HF_PACKAGE_RESIDENT) g_laat_pkgs_warmed |= (1 << k);
        }
    }

    int active_now = (state == HF_STATE_MISSION && HeavyIsHostOrSolo()) ? 1 : 0;
    if (!active_now) {
        uintptr_t g = g_api->module_base ? g_api->module_base("game.dll", NULL) : 0u;
        if (s_was_active_mission_host || InterlockedCompareExchange(&g_laat_crash_pub_active, 0, 0) != 0) {
            HeavyLaatLeaveMission();
            s_was_active_mission_host = 0;
        } else {
            /* A host can lose authority between a spawn callback and its
             * first combat tick. Such arrivals cannot bind on a later tenure. */
            EnterCriticalSection(&g_lock);
            g_pending_laat_count = 0u;
            LeaveCriticalSection(&g_lock);
            if (HeavyLaatAnyFlagRestorePending()) HeavyServiceDetachedFlagRestores(g, 1);
        }
        if (HeavyLaatAnyTemplateHeld()) {
            HeavyLaatSyncHealthTemplates(0);
        }
        return;
    }

    uintptr_t game = g_api->module_base ? g_api->module_base("game.dll", NULL) : 0u;
    if (game == 0u) {
        HeavyLaatUnpublishCrashTable();
        return;
    }

    // Engine callbacks may synchronously retire this mission. Stop before
    // using a slot, motion record or factory from the outgoing generation.
    HeavyProtection protection;
    bool have_protection = false, probed = false;
    if (!s_was_active_mission_host) {
        memset(g_heavy_auto_sources,0,sizeof g_heavy_auto_sources);
        HeavyLaatUnpublishCrashTable();
        memset(g_tracked_laats, 0, sizeof g_tracked_laats);
        g_laat_scan_accum_s = 0.0f;
        HeavyLaatSyncHealthTemplates(1);
        if (!HeavyFlightAuthority(epoch)) { HeavyLaatUnpublishCrashTable(epoch); return; }
        s_was_active_mission_host = 1;
    }

    float step_dt = (dt > 0.0f && dt <= 0.10f) ? dt : ((dt > 0.10f && dt < 2.0f) ? 0.05f : 0.016f);

    float host_origin[3] = {0.0f, 0.0f, 0.0f};
    int have_host_ground = ResolveLivingHostMissionGround(game, NULL, NULL, host_origin);
    float default_ground_z = have_host_ground ? host_origin[2] : 0.0f;
    ULONGLONG tick_now_ms = HeavyNowMs();

    /* 1. Drain HF_ON_SPAWN notifications (retaining entries up to 2.5s if BehaviorManager is not ready yet) */
    HeavyPendingLaatSpawn spawned_batch[16];
    unsigned spawned_n = 0u;
    EnterCriticalSection(&g_lock);
    spawned_n = g_pending_laat_count;
    if (spawned_n > 16u) spawned_n = 16u;
    if (spawned_n > 0u) {
        memcpy(spawned_batch, g_pending_laat_spawns, spawned_n * sizeof(HeavyPendingLaatSpawn));
    }
    g_pending_laat_count = 0u;
    LeaveCriticalSection(&g_lock);

    HeavyPendingLaatSpawn retry_batch[16];
    unsigned retry_n = 0u;
    for (unsigned i = 0u; i < spawned_n; ++i) {
        int same_res_count = 0;
        for (unsigned j = 0u; j < spawned_n; ++j) {
            if (spawned_batch[j].resource == spawned_batch[i].resource) ++same_res_count;
        }
        if (same_res_count > 1) spawned_batch[i].ambiguous_origin = 1;
        int er = HeavyLaatEnrollEntity(
            game, spawned_batch[i].entity, spawned_batch[i].resource, default_ground_z,
            1 /* from_spawn_event */, spawned_batch[i].spawn_ms,
            spawned_batch[i].in_admitted_scope, spawned_batch[i].ambiguous_origin);
        if (!HeavyFlightAuthority(epoch)) { HeavyLaatUnpublishCrashTable(epoch); return; }
        if (er == 0 && tick_now_ms >= spawned_batch[i].spawn_ms &&
            (tick_now_ms - spawned_batch[i].spawn_ms) <= 2500ULL && retry_n < 16u) {
            retry_batch[retry_n++] = spawned_batch[i];
        }
    }
    if (retry_n > 0u) {
        EnterCriticalSection(&g_lock);
        for (unsigned r = 0u; r < retry_n && g_pending_laat_count < 16u; ++r) {
            int dup = 0;
            for (unsigned k = 0u; k < g_pending_laat_count; ++k) {
                if (g_pending_laat_spawns[k].entity == retry_batch[r].entity) {
                    if (g_pending_laat_spawns[k].resource == retry_batch[r].resource)
                        g_pending_laat_spawns[k].ambiguous_origin |= retry_batch[r].ambiguous_origin;
                    dup = 1;
                    break;
                }
            }
            if (!dup) g_pending_laat_spawns[g_pending_laat_count++] = retry_batch[r];
        }
        LeaveCriticalSection(&g_lock);
    }

    /* 2. Periodic 0.30s EM sweep (from_spawn_event == 0 so unreserved sweeps NEVER bind reservations!) */
    g_laat_scan_accum_s += step_dt;
    if (g_laat_scan_accum_s >= 0.30f) {
        g_laat_scan_accum_s = 0.0f;
        HeavyLaatSyncHealthTemplates(1);
        if (!HeavyFlightAuthority(epoch)) { HeavyLaatUnpublishCrashTable(epoch); return; }
        static uint8_t s_scan_em_buf[CD_EM_MAX_CAPACITY * CD_EM_RECORD_STRIDE];
        uintptr_t factory = 0u;
        uint32_t invalid = 0xFFFFFFFFu;
        if (ApiRd(game + 0x346BF98u, &factory, 8u) && factory >= 0x10000u &&
            ApiRd(game + 0x348456Cu, &invalid, 4u)) {
            CdEmLayout layout = cd_em_resolve_hf(game, g_api->read);
            uintptr_t desc_base = cd_em_records_base(factory, layout.records_offset);
            if (desc_base && ApiRd(desc_base, s_scan_em_buf, (size_t)layout.bounded_capacity * CD_EM_RECORD_STRIDE)) {
                for (uint32_t i = 0u; i < layout.bounded_capacity; ++i) {
                    uint64_t res = 0ULL;
                    uint32_t eid = 0u;
                    const uint8_t* d = s_scan_em_buf + (size_t)i * CD_EM_RECORD_STRIDE;
                    uint8_t flags = d[20u];
                    memcpy(&res, d + 0u, 8u);
                    memcpy(&eid, d + 8u, 4u);
                    if (eid == 0u || eid == 0xFFFFFFFFu || eid == invalid || (flags & 1u) == 0u) continue;
                    if (HeavyIsShootableSeafLaatResource(res)) {
                        (void)HeavyLaatEnrollEntity(game, eid, res, default_ground_z, 0, 0ULL, 0, 0);
                        if (!HeavyFlightAuthority(epoch)) { HeavyLaatUnpublishCrashTable(epoch); return; }
                    }
                }
            }
        }
    }

    /* 3. Update each tracked airborne / crashing SEAF LAAT */
    int any_crashing = 0;
    for (unsigned i = 0u; i < HEAVY_MAX_TRACKED_LAATS; ++i) {
        HeavyTrackedLaat& slot = g_tracked_laats[i];
        if (slot.state == HEAVY_LAAT_SLOT_FREE) continue;

        uintptr_t factory = 0u, bhv_rec = 0u, bhv_info = 0u;
        uint64_t live_res = 0ULL;
        int32_t stage = 0;
        uint32_t bhv_pflags = 0u, net_id = 0x7FFFu;
        bool extracted;
        if (!HeavyVerifyLiveShootableLaat(game, slot.entity, &factory, &live_res,
                                          &stage, &bhv_pflags, &bhv_rec, &bhv_info, &net_id, &extracted) ||
            live_res != slot.resource) {
            if (extracted || HeavyCheckEntityEmPresence(game, slot.entity, slot.resource) == 0) {
                HeavyDropPendingFlagRestore(slot.entity);
                HeavyLaatRetire(slot, epoch);
            }
            continue;
        }

        const bool live_anchor = slot.state == HEAVY_LAAT_SLOT_AIRBORNE &&
            HeavyLaatReadAnchor(game, slot.entity, slot.anchor_pos);
        if (live_anchor) {
            slot.have_anchor = 1;
            slot.ground_z = slot.anchor_pos[2];
        } else if (slot.state != HEAVY_LAAT_SLOT_CRASHING && !slot.have_anchor && have_host_ground) {
            slot.ground_z = host_origin[2];
        }

        if (slot.from_spawn_event && !slot.ever_released_cargo && !slot.reservation_bound) {
            slot.reservation_bound = HeavyBindInflightShuttleEntity(
                slot.entity, slot.resource, 1, slot.spawn_ms, slot.in_admitted_scope,
                slot.have_anchor, slot.have_anchor ? slot.anchor_pos : NULL, slot.ambiguous_origin);
            if (slot.reservation_bound)
                Log("SEAF_LAAT_BIND: shuttle=%u after_enrollment=1 age=%.3f", slot.entity, (double)slot.age_s);
        }

        float pos[3] = {0}, vel[3] = {0};
        uint32_t midx = 0u;
        uintptr_t motion = 0u;
        int32_t parent = -1;
        if (!HeavyLaatReadMotion(game, slot.entity, pos, vel, &midx, &motion, &parent) || parent != -1) {
            if (parent != -1 || HeavyCheckEntityEmPresence(game, slot.entity, slot.resource) == 0) {
                HeavyDropPendingFlagRestore(slot.entity);
                HeavyLaatRetire(slot, epoch);
            }
            continue;
        }
        slot.age_s += step_dt;

        int cargo_released = (slot.ever_released_cargo || (bhv_pflags & 1u) != 0u || stage >= 7) ? 1 : 0;
        if (cargo_released) slot.ever_released_cargo = 1;

        const float alt_above_ground = pos[2] - slot.ground_z;
        const float x = pos[0] - slot.anchor_pos[0], y = pos[1] - slot.anchor_pos[1];
        const bool over_pad = x*x + y*y <= 6*6;
        const bool can_face = stage >= 1 && alt_above_ground > 8.f && !over_pad &&
            vel[0]*vel[0] + vel[1]*vel[1] >= 16.f &&
            (live_anchor || (slot.state == HEAVY_LAAT_SLOT_DEPARTING && slot.have_anchor));

        if (slot.state == HEAVY_LAAT_SLOT_DEPARTING) {
            slot.depart_age_s += step_dt;
            uintptr_t hrec = 0u;
            int32_t hm_hp = 0;
            int have_hrec = (HeavyLaatAccessHealthRecord(game, slot.entity, &hrec, &hm_hp) && hrec >= 0x10000u) ? 1 : 0;
            if (have_hrec) {
                if (!slot.have_hm_hp) {
                    slot.last_hm_hp = hm_hp;
                    slot.combat_hp = hm_hp;
                    slot.have_hm_hp = 1;
                } else if (hm_hp < slot.last_hm_hp) {
                    int32_t delta = slot.last_hm_hp - hm_hp;
                    slot.combat_hp -= delta;
                    slot.last_hm_hp = hm_hp;
                }
            }

            unsigned seated_count = 0u;
            int seated_ok = HeavyLaatCountSeatedPassengers(game, factory, slot.entity, &seated_count);
            int in_ramp_window = (!seated_ok && slot.depart_age_s < 4.0f) ||
                                 (seated_ok && seated_count > 0u) ||
                                 (alt_above_ground < 14.0f);

            if (in_ramp_window) {
                /* Expiry of the four-second grace ends HP protection for an
                 * unknown load above the ramp. It cannot confirm empty seats.
                 * Leave native HP alone then and retry on the next update. */
                if (have_hrec && hm_hp < HEAVY_LAAT_RAMP_PROTECT_MIN_HP) {
                    int32_t protect_hp = HEAVY_LAAT_RAMP_PROTECT_MIN_HP;
                    (void)ApiWr(hrec + 0x14u, &protect_hp, 4u);
                    hm_hp = protect_hp;
                    slot.last_hm_hp = protect_hp;
                }
                if (slot.combat_hp < HEAVY_LAAT_RAMP_PROTECT_MIN_HP) {
                    slot.combat_hp = HEAVY_LAAT_RAMP_PROTECT_MIN_HP;
                }
            }

            if (slot.untargeted_cleared) (void)HeavyLaatRestoreUntargetedFlag(game, slot);
            // Only an empty shuttle hit by real weapons can crash on departure.
            if (seated_ok && !in_ramp_window && have_hrec && hm_hp <= HEAVY_LAAT_CRASH_THRESHOLD_HP) {
                HeavyLaatBeginCrash(game, slot, pos, vel, 1);
                if (!HeavyFlightAuthority(epoch)) {
                    HeavyLaatUnpublishCrashTable(epoch);
                    return;
                }
                if (slot.state == HEAVY_LAAT_SLOT_CRASHING) any_crashing = 1;
            } else if (can_face) {
                HeavyFaceFlight(game, slot, bhv_rec, bhv_info, vel[0], vel[1], step_dt);
                if (!HeavyFlightAuthority(epoch)) {
                    HeavyLaatUnpublishCrashTable(epoch);
                    return;
                }
            }
            continue;
        }

        if (slot.state == HEAVY_LAAT_SLOT_AIRBORNE) {
            /* Sync real engine HP damage from player / enemy projectiles & explosions */
            uintptr_t hrec = 0u;
            int32_t hm_hp = 0;
            if (HeavyLaatAccessHealthRecord(game, slot.entity, &hrec, &hm_hp)) {
                if (!slot.have_hm_hp) {
                    slot.last_hm_hp = hm_hp;
                    slot.combat_hp = hm_hp;
                    slot.have_hm_hp = 1;
                } else if (hm_hp < slot.last_hm_hp) {
                    int32_t delta = slot.last_hm_hp - hm_hp;
                    slot.combat_hp -= delta;
                    slot.last_hm_hp = hm_hp;
                }
            }

            if (alt_above_ground < 14.0f) {
                // Protect the final flare and ramp.
                if (hrec >= 0x10000u && hm_hp < HEAVY_LAAT_RAMP_PROTECT_MIN_HP) {
                    int32_t protect_hp = HEAVY_LAAT_RAMP_PROTECT_MIN_HP;
                    (void)ApiWr(hrec + 0x14u, &protect_hp, 4u);
                    hm_hp = protect_hp;
                    slot.last_hm_hp = protect_hp;
                }
                if (slot.combat_hp < HEAVY_LAAT_RAMP_PROTECT_MIN_HP) {
                    slot.combat_hp = HEAVY_LAAT_RAMP_PROTECT_MIN_HP;
                }
            }
            /* Check if real HP damage already shot it down while airborne */
            if (!cargo_released && alt_above_ground > 4.5f && slot.combat_hp <= HEAVY_LAAT_CRASH_THRESHOLD_HP) {
                HeavyLaatBeginCrash(game, slot, pos, vel, 0);
                if (!HeavyFlightAuthority(epoch)) {
                    HeavyLaatUnpublishCrashTable(epoch);
                    return;
                }
                if (slot.state == HEAVY_LAAT_SLOT_CRASHING) any_crashing = 1;
                continue;
            }

            // Include the first native beacon and modifier-1401 as well as
            // director drops. Check every frame during the final flare.
            if (!cargo_released && live_anchor &&
                (slot.age_s >= slot.next_check_s || alt_above_ground <= 14.f)) {
                slot.next_check_s = slot.age_s + .15f;
                if (!have_protection) have_protection = HeavyCollectProtection(game, protection);
                if (!HeavyFlightAuthority(epoch)) { HeavyLaatUnpublishCrashTable(epoch); return; }
                if (!have_protection || !protection.Clear(slot.anchor_pos) ||
                    !HeavyClearOfFlights(slot.anchor_pos, slot.entity) ||
                    (over_pad && alt_above_ground <= 14.f && !protection.Clear(pos))) {
                    float safe[3];
                    bool found = false;
                    // At ramp height climb before moving sideways across a player.
                    if (have_protection && !probed && alt_above_ground > 6.f) {
                        probed = true;
                        found = HeavyAlternateSite(game, epoch, slot.entity, slot.anchor_pos,
                                                   slot.diversion_attempt++, safe);
                        if (!HeavyFlightAuthority(epoch)) { HeavyLaatUnpublishCrashTable(epoch); return; }
                    }
                    HeavyRedirectFlight(game, epoch, slot, pos, found ? safe : slot.anchor_pos, !found);
                    if (!HeavyFlightAuthority(epoch)) { HeavyLaatUnpublishCrashTable(epoch); return; }
                    have_protection = false;
                    continue;
                }
                if (slot.holding) {
                    HeavyRedirectFlight(game, epoch, slot, pos, slot.anchor_pos, false);
                    if (!HeavyFlightAuthority(epoch)) { HeavyLaatUnpublishCrashTable(epoch); return; }
                    have_protection = false;
                    continue;
                }
            }
            // A low pass at the *old* beacon after diversion is not touchdown.
            // Keep checking until the hull reaches its current, confirmed pad.
            const bool landed = live_anchor && have_protection && !slot.holding &&
                slot.age_s > 4.f && alt_above_ground <= 4.5f && over_pad;
            if (cargo_released || landed) {
                Log("SEAF_LAAT_ARRIVAL: shuttle=%u outcome=%s age=%.1fs hp=%d bolts=%u",
                    slot.entity, cargo_released ? "cargo_released" : "touchdown_only",
                    (double)slot.age_s, slot.combat_hp, slot.bolts);
                slot.ever_released_cargo = 1;
                slot.depart_age_s = 0.0f;
                HeavyLaatRestoreUntargetedFlag(game, slot);
                slot.state = HEAVY_LAAT_SLOT_DEPARTING;
                continue;
            }

            if (can_face && !slot.holding) {
                HeavyFaceFlight(game, slot, bhv_rec, bhv_info, vel[0], vel[1], step_dt);
                if (!HeavyFlightAuthority(epoch)) {
                    HeavyLaatUnpublishCrashTable(epoch);
                    return;
                }
            }
            if (live_anchor && !slot.holding && stage >= 1 && alt_above_ground > 5.5f &&
                alt_above_ground <= 120.f && slot.age_s >= slot.next_fire_s) {
                slot.next_fire_s = slot.age_s + .25f;
                if (!have_protection) have_protection = HeavyCollectProtection(game, protection);
                if (!HeavyFlightAuthority(epoch)) { HeavyLaatUnpublishCrashTable(epoch); return; }
                if (have_protection && protection.Clear(slot.anchor_pos)) {
                    HeavySupportFire(game, epoch, slot, factory, pos, vel, protection);
                    if (!HeavyFlightAuthority(epoch)) { HeavyLaatUnpublishCrashTable(epoch); return; }
                    have_protection = false;
                }
            }
            continue;
        }

        if (slot.state == HEAVY_LAAT_SLOT_CRASHING) {
            any_crashing = 1;
            /* Complete the final pose once. A pending passenger read can
             * delay retirement without extending the descent or its spin. */
            bool grounded = slot.impact_fx_stage > 0 || slot.crash_elapsed_s >= slot.crash_duration_s;
            if (!grounded) {
                const float next = fminf(slot.crash_duration_s, slot.crash_elapsed_s + step_dt);
                if (HeavyLaatCrashHeight(slot, next) <= slot.ground_z + 64.8f || next >= slot.crash_duration_s) {
                    if (!HeavyLaatTraceCrash(game, epoch, slot, next, 0) || !HeavyFlightAuthority(epoch)) {
                        HeavyLaatUnpublishCrashTable(epoch);
                        return;
                    }
                    if (!HeavyVerifyLiveShootableLaat(game, slot.entity, nullptr, &live_res, nullptr, nullptr,
                                                      nullptr, nullptr, nullptr, &extracted) || live_res != slot.resource) {
                        if (extracted) HeavyLaatRetire(slot, epoch);
                        continue;
                    }
                }
                int32_t tparent = -1;
                if (!HeavyLaatReadMotion(game, slot.entity, nullptr, nullptr, nullptr, nullptr, &tparent)) continue;
                if (tparent != -1) {
                    HeavyDropPendingFlagRestore(slot.entity);
                    HeavyLaatRetire(slot, epoch);
                    continue;
                }
                slot.crash_elapsed_s = fminf(next, slot.crash_duration_s);
                // The live trace may have extended the dive over a lower floor.
                grounded = slot.crash_elapsed_s >= slot.crash_duration_s;
                slot.spin_yaw_rad = slot.initial_yaw_rad + HeavyCrashSpinRate * slot.crash_elapsed_s;

                /* Hold live HP at 1 while diving so hull remains visible until ground impact */
                uintptr_t hrec = 0u;
                int32_t cur_hp = 0;
                if (HeavyLaatAccessHealthRecord(game, slot.entity, &hrec, &cur_hp) && hrec >= 0x10000u && cur_hp <= 0) {
                    int32_t hold_hp = 1;
                    uint32_t alive_life = 0u;
                    (void)ApiWr(hrec + 0x14u, &hold_hp, 4u);
                    (void)ApiWr(hrec + 0x19Cu, &alive_life, 4u);
                }

                /* Stage (b): Sample the ballistic path at the camera's elapsed time. */
                float dive_vel[3] = {
                    slot.base_vx + HeavyCrashDrift * cosf(slot.spin_yaw_rad),
                    slot.base_vy + HeavyCrashDrift * sinf(slot.spin_yaw_rad),
                    slot.initial_vz - slot.crash_gravity * slot.crash_elapsed_s
                };
                HeavyLaatCrashPosition(slot, slot.crash_elapsed_s, slot.crash_pos);
                if (grounded) {
                    slot.crash_pos[2] = slot.ground_z + 0.8f;
                    dive_vel[0] = dive_vel[1] = dive_vel[2] = 0.0f;
                }

                /* Native callbacks can compact either component table without
                 * changing the mission epoch. Never commit using pre-call rows. */
                const uint32_t eid = slot.entity;
                const uint64_t resource = slot.resource;
                auto refresh_crash = [&]() {
                    if (!HeavyFlightAuthority(epoch) || slot.state != HEAVY_LAAT_SLOT_CRASHING ||
                        slot.entity != eid || slot.resource != resource) return false;
                    if (!HeavyVerifyLiveShootableLaat(game, eid, &factory, &live_res, &stage,
                            &bhv_pflags, &bhv_rec, &bhv_info, &net_id) || live_res != resource ||
                        !HeavyLaatReadMotion(game, eid, NULL, NULL, &midx, &motion, &parent) || parent != -1) return false;
                    uint32_t count, owner;
                    uintptr_t descriptors, desc;
                    uint64_t model;
                    uint8_t authority;
                    return ApiRd(motion + 0x4880u, &count, 4u) && midx < count && count <= 65536u &&
                           ApiRd(motion + 0x48B8u, &descriptors, 8u) && descriptors >= 0x10000u &&
                           ApiRd(descriptors + (size_t)midx * 8u, &desc, 8u) && desc >= 0x10000u &&
                           ApiRd(desc, &model, 8u) && model == resource &&
                           ApiRd(desc + 8u, &owner, 4u) && owner == eid &&
                           ApiRd(desc + 20u, &authority, 1u) && (authority & 1u) && epoch == g_wave_epoch;
                };
                const bool can_set_velocity = refresh_crash();
                if (can_set_velocity) HeavyLaatCallSetVelocity(game, eid, dive_vel);
                if (!can_set_velocity || !refresh_crash() || !HeavyLaatWriteMotionPos(motion, midx, eid, resource, slot.crash_pos)) {
                    if (!HeavyFlightAuthority(epoch)) {
                        HeavyLaatUnpublishCrashTable(epoch);
                        return;
                    }
                    HeavyDropPendingFlagRestore(eid);
                    HeavyLaatRetire(slot, epoch);
                    continue;
                }

                /* Update replicated P+0x1BC waypoint + MarkReplicated(NULL, eid, 0xE00) + spinning facing */
                if (bhv_rec >= 0x10000u) {
                    float rep_wp[3] = {
                        slot.crash_pos[0] + dive_vel[0] * 0.25f,
                        slot.crash_pos[1] + dive_vel[1] * 0.25f,
                        slot.ground_z
                    };
                    if (ApiWr(bhv_rec + 0x1C4u, rep_wp, 12u) && net_id != 0x7FFFu) {
                        HeavyLaatCallMarkReplicated(game, eid, 0xE00u);
                        if (!refresh_crash()) {
                            if (!HeavyFlightAuthority(epoch)) {
                                HeavyLaatUnpublishCrashTable(epoch);
                                return;
                            }
                            HeavyDropPendingFlagRestore(eid);
                            HeavyLaatRetire(slot, epoch);
                            continue;
                        }
                    }
                    if (bhv_info >= 0x10000u) {
                        const float progress = slot.crash_elapsed_s / slot.crash_duration_s;
                        const float pitch = .78539816f + .57595865f * progress; // 45 to 78 degrees down
                        const float horizontal = cosf(pitch);
                        const float spin_face[3] = {cosf(slot.spin_yaw_rad) * horizontal,
                                                    sinf(slot.spin_yaw_rad) * horizontal, -sinf(pitch)};
                        HeavyLaatCallBehaviourFace(game, (void*)bhv_info, (uint8_t*)(bhv_rec + 8u), spin_face);
                        if (!refresh_crash()) {
                            if (!HeavyFlightAuthority(epoch)) {
                                HeavyLaatUnpublishCrashTable(epoch);
                                return;
                            }
                            HeavyDropPendingFlagRestore(eid);
                            HeavyLaatRetire(slot, epoch);
                            continue;
                        }
                    }
                }

                /* Trailing engine fire/smoke bursts during descent */
                if (!grounded &&
                    slot.crash_elapsed_s >= slot.next_trail_exp_s &&
                    slot.crash_pos[2] > slot.ground_z + 2.5f) {
                    slot.next_trail_exp_s = slot.crash_elapsed_s + 0.42f;
                    float trail_pos[3] = {
                        slot.crash_pos[0] - dive_vel[0] * 0.06f,
                        slot.crash_pos[1] - dive_vel[1] * 0.06f,
                        slot.crash_pos[2] + 1.2f
                    };
                    uint32_t trail_type = ((slot.trail_step++ & 1u) == 0u)
                                          ? HF_EXPLOSION_CONSCRIPT_JUMPPACK_DETONATION
                                          : HF_EXPLOSION_GUNSHIP_BEHAVIOR_2;
                    HeavyLaatSpawnExplosion(slot.entity,slot.resource,trail_type,trail_pos);
                    if (!HeavyFlightAuthority(epoch)) {
                        HeavyLaatUnpublishCrashTable(epoch);
                        return;
                    }
                }
            }

            /* Stage (c) & (d): Ground impact fireball + confirmed passenger cleanup BEFORE RemoveEntity */
            if (grounded) {
                const uint32_t impact_eid = slot.entity;
                uintptr_t final_factory = 0u;
                uint64_t final_res = 0ULL;
                const auto verify_impact = [&] {
                    if (slot.entity != impact_eid || slot.state != HEAVY_LAAT_SLOT_CRASHING) return false;
                    const bool live = HeavyVerifyLiveShootableLaat(game, slot.entity, &final_factory, &final_res,
                        nullptr, nullptr, nullptr, nullptr, nullptr, &extracted) && final_res == slot.resource;
                    int32_t iparent = -1;
                    const bool motion_ok = HeavyLaatReadMotion(game, slot.entity, nullptr, nullptr,
                                                              nullptr, nullptr, &iparent);
                    if (live && motion_ok && iparent == -1) return true;
                    if (extracted || (motion_ok && iparent != -1) ||
                        HeavyCheckEntityEmPresence(game, slot.entity, slot.resource) == 0) {
                        HeavyDropPendingFlagRestore(slot.entity);
                        HeavyLaatRetire(slot, epoch);
                    }
                    return false;
                };
                static constexpr uint32_t kImpactTypes[] = {
                    HF_EXPLOSION_GUNSHIP_BEHAVIOR, HF_EXPLOSION_DROPSHIP_BEHAVIOR,
                    HF_EXPLOSION_DROPSHIP_VEHICLE_CRASH
                };
                bool verified = verify_impact();
                while (verified && slot.impact_fx_stage < 3u) {
                    const uint32_t type = kImpactTypes[slot.impact_fx_stage];
                    slot.crash_pos[2] = slot.ground_z + 0.8f;
                    const int fx_rc = HeavyLaatSpawnExplosion(slot.entity, slot.resource, type, slot.crash_pos);
                    if (!HeavyFlightAuthority(epoch)) {
                        HeavyLaatUnpublishCrashTable(epoch);
                        return;
                    }
                    verified = verify_impact();
                    if (slot.entity != impact_eid || slot.state != HEAVY_LAAT_SLOT_CRASHING) break;
                    if (fx_rc != HF_ACT_REQUESTED && ++slot.impact_fx_retries < 8u) break;
                    ++slot.impact_fx_stage;
                    slot.impact_fx_retries = 0;
                }
                if (!verified || slot.impact_fx_stage < 3u) continue;

                const uintptr_t manifest_factory = final_factory;
                if (!slot.manifest_resolved) {
                    unsigned cleared = 0;
                    const int resolved = HeavyKillSeatedLaatPassengers(
                        game, final_factory, slot.entity, final_res, slot.crash_pos, cargo_released, &cleared);
                    if (!HeavyFlightAuthority(epoch)) {
                        HeavyLaatUnpublishCrashTable(epoch);
                        return;
                    }
                    slot.manifest_resolved = resolved;
                    slot.manifest_cleared += cleared;
                }
                unsigned killed_passengers = slot.manifest_cleared;
                if (!verify_impact() || !slot.manifest_resolved || final_factory != manifest_factory ||
                    !HeavyLaatOwnsManifest(game, final_factory, slot.entity, final_res, cargo_released)) {
                    /* Defer hull RemoveEntity and retain slot for next-frame retry so seated passengers never strand! */
                    continue;
                }

                HeavyCallRemoveEntity(game, (void*)final_factory, slot.entity);
                if (!HeavyFlightAuthority(epoch)) {
                    HeavyLaatUnpublishCrashTable(epoch);
                    return;
                }
                HeavyDropPendingFlagRestore(slot.entity);
                if (!cargo_released && !slot.ever_released_cargo) {
                    if (slot.reservation_bound)
                        HeavyReleaseInflightShuttleForEntity(slot.entity, slot.resource, slot.spawn_ms);
                }
                ++g_total_laat_shootdowns;
                const char* crash_phase = (slot.crash_is_takeoff || slot.ever_released_cargo) ? "takeoff" : "approach";
                Log("SEAF_LAAT_SHOTDOWN: shuttle=%u res=0x%016llx phase=%s descent=%.2fs passengers_cleared=%u total_shotdowns=%u",
                    slot.entity, (unsigned long long)final_res, crash_phase, (double)slot.crash_elapsed_s,
                    killed_passengers, g_total_laat_shootdowns);
                HeavyLaatRetire(slot, epoch);
            }
        }
    }

    if (HeavyLaatAnyFlagRestorePending()) {
        HeavyServiceDetachedFlagRestores(game, 0);
    }

    if (any_crashing || HeavyLaatCrashActive()) {
        HeavyLaatPublishCrashTable(game, HeavyFlightAuthority(epoch), epoch);
    }
}

#endif /* HEAVY_SEAF_LAAT_COMBAT_H */

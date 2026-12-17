/* Host-authoritative non-extraction SEAF LAAT vulnerability, enemy anti-air engagement,
 * and multi-stage ballistic crash sequence for Heavy SEAF Presence (build 25480438, SDK 16+).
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

#define HEAVY_LAAT_PKG_TALON_BOLT      0x82DCD83D81A385F3ULL
#define HEAVY_LAAT_PKG_THRUSTER_EXP    0xFB0EBE9BDEE158D6ULL

#define HEAVY_SET_VELOCITY_RVA         0x04A7550u
#define HEAVY_BEHAVIOUR_FACE_RVA       0x04C1530u
#define HEAVY_MOVE_OBJECT_RVA          0x059FED0u
#define HEAVY_MARK_REPLICATED_RVA      0x08449B0u

#define HEAVY_MAX_TRACKED_LAATS        8u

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

enum HeavyLaatCohort {
    HEAVY_LAAT_COHORT_SURVIVOR = 0,
    HEAVY_LAAT_COHORT_APPROACH = 1,
    HEAVY_LAAT_COHORT_TAKEOFF  = 2
};

struct HeavyTrackedLaat {
    int state;
    uint32_t entity;
    uint64_t resource;
    int32_t combat_hp;
    int32_t last_hm_hp;
    int have_hm_hp;
    int aa_doomed;
    int cohort;
    int crash_is_takeoff;
    int32_t synthetic_aa_damage;
    int untargeted_cleared;
    int ever_released_cargo;
    int impact_fx_spawned;
    int manifest_resolved;
    unsigned manifest_cleared;
    int from_spawn_event;
    int in_admitted_scope;
    int reservation_bound;
    int ambiguous_origin;
    ULONGLONG spawn_ms;
    uint64_t orig_bhv_flags;
    float age_s;
    float next_aa_s;
    float depart_age_s;
    float next_depart_aa_s;
    float ground_z;
    int have_anchor;
    float anchor_pos[3];
    float last_pos[3];
    float crash_pos[3];
    float base_vx;
    float base_vy;
    float initial_vz;
    float crash_gravity;
    float crash_elapsed_s;
    float crash_duration_s;
    float next_trail_exp_s;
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
    int active;
};

struct HeavyLaatCrashPubTable {
    HeavyLaatCrashPubSlot slots[HEAVY_MAX_TRACKED_LAATS];
    unsigned count;
    int host_mission_authorized;
};

static HeavyTrackedLaat g_tracked_laats[HEAVY_MAX_TRACKED_LAATS];
static HeavyPendingFlagRestore g_laat_flag_restores[64u];
static SRWLOCK g_laat_crash_srw = SRWLOCK_INIT;
static HeavyLaatCrashPubTable g_laat_crash_pub_table;
static volatile LONG g_laat_crash_pub_active;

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
static unsigned g_consecutive_laat_shootdowns;
static unsigned g_total_laat_shootdowns;
static unsigned g_total_laat_aa_volleys;

static inline uint32_t HeavyLaatNextRng(void)
{
    uint32_t x = g_laat_rng ? g_laat_rng : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_laat_rng = x ? x : 0x6D2B79F5u;
    return g_laat_rng;
}

/* Fail-closed live BehaviorManager (0x3326740) validator:
 * Returns 1 ONLY when `eid` resolves in BehaviorManager (with matching owner descriptor if
 * `bm + 0x58` is populated) AND has readable `bhv_id > 0` with `bhv_id != 202` (Extraction). */
static inline int HeavyVerifyLaatBehaviour(uintptr_t game, uint32_t eid,
                                           int32_t* out_stage, uint32_t* out_bhv_flags,
                                           uintptr_t* out_bhv_rec, uintptr_t* out_bhv_info)
{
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
    if (!ApiRd(rec + 0x00u, &bhv_id, 4u) || bhv_id <= 0 || bhv_id == HEAVY_EXTRACTION_BEHAVIOUR_ID) {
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
                                               uint32_t* out_net_id = NULL)
{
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
    if (!HeavyVerifyLaatBehaviour(game, eid, out_stage, out_bhv_flags, out_bhv_rec, &resolved_info)) {
        return 0;
    }
    if (out_bhv_info) *out_bhv_info = (resolved_info >= 0x10000u) ? resolved_info : matched_daddr;
    if (out_factory) *out_factory = factory;
    if (out_res) *out_res = res;
    if (out_net_id) *out_net_id = net_id;
    return 1;
}

static inline void HeavyLaatUnpublishCrashTable(void)
{
    AcquireSRWLockExclusive(&g_laat_crash_srw);
    InterlockedExchange(&g_laat_crash_pub_active, 0);
    memset(&g_laat_crash_pub_table, 0, sizeof g_laat_crash_pub_table);
    ReleaseSRWLockExclusive(&g_laat_crash_srw);
}

static inline void HeavyLaatPublishCrashTable(uintptr_t game, int authorized)
{
    HeavyLaatCrashPubTable next_tbl;
    memset(&next_tbl, 0, sizeof next_tbl);
    if (authorized && game != 0u) {
        unsigned n = 0u;
        for (unsigned i = 0u; i < HEAVY_MAX_TRACKED_LAATS; ++i) {
            const HeavyTrackedLaat& t = g_tracked_laats[i];
            uint64_t verified_res = 0ULL;
            if (t.state == HEAVY_LAAT_SLOT_CRASHING &&
                t.entity != 0u &&
                HeavyIsShootableSeafLaatResource(t.resource) &&
                Finite3(t.crash_pos) &&
                HeavyVerifyLiveShootableLaat(game, t.entity, NULL, &verified_res, NULL, NULL, NULL, NULL) &&
                verified_res == t.resource) {
                next_tbl.slots[n].entity = t.entity;
                next_tbl.slots[n].resource = verified_res;
                memcpy(next_tbl.slots[n].pos, t.crash_pos, 12u);
                next_tbl.slots[n].active = 1;
                ++n;
            }
        }
        next_tbl.count = n;
        next_tbl.host_mission_authorized = (n > 0u) ? 1 : 0;
    }
    AcquireSRWLockExclusive(&g_laat_crash_srw);
    g_laat_crash_pub_table = next_tbl;
    InterlockedExchange(&g_laat_crash_pub_active, next_tbl.host_mission_authorized ? 1 : 0);
    ReleaseSRWLockExclusive(&g_laat_crash_srw);
}

static void HeavyLaatMoveObjectDetour(void* motion, uint32_t index, float dt, uint64_t r9, uint64_t s5, uint64_t s6)
{
    if (g_orig_move_object) {
        g_orig_move_object(motion, index, dt, r9, s5, s6);
    }
    if (InterlockedCompareExchange(&g_laat_crash_pub_active, 0, 0) == 0 || motion == NULL) return;
    if (!g_api || !g_mod || !g_api->game_state || g_api->game_state(g_mod) != HF_STATE_MISSION || !HeavyIsHostOrSolo()) {
        return;
    }

    const uint8_t* m = (const uint8_t*)motion;
    uint32_t cap = *(const uint32_t*)(m + 0x4880u);
    if (index >= cap || cap > 65536u) return;
    const uint8_t* const* descs = *(const uint8_t* const* const*)(m + 0x48B8u);
    uint8_t* records = *(uint8_t* const*)(m + 0x48C8u);
    uint8_t* positions = *(uint8_t* const*)(m + 0x48D0u);
    uint8_t* sources = *(uint8_t* const*)(m + 0x48D8u);
    if (descs == NULL || records == NULL || positions == NULL) return;
    const uint8_t* desc = descs[index];
    if (desc == NULL) return;

    uint64_t res = 0ULL;
    uint32_t eid = 0u;
    uint8_t auth_flags = desc[20u];
    memcpy(&res, desc + 0u, 8u);
    memcpy(&eid, desc + 8u, 4u);
    if (!eid || (auth_flags & 1u) == 0u || !HeavyIsShootableSeafLaatResource(res)) return;

    float target_pos[3] = {0};
    int matched = 0;
    AcquireSRWLockShared(&g_laat_crash_srw);
    if (g_laat_crash_pub_table.host_mission_authorized && g_laat_crash_pub_table.count > 0u) {
        for (unsigned i = 0u; i < g_laat_crash_pub_table.count; ++i) {
            const HeavyLaatCrashPubSlot& s = g_laat_crash_pub_table.slots[i];
            if (s.active && s.entity == eid && s.resource == res) {
                memcpy(target_pos, s.pos, 12u);
                matched = 1;
                break;
            }
        }
    }
    ReleaseSRWLockShared(&g_laat_crash_srw);
    if (!matched || !Finite3(target_pos)) return;

    /* Live fail-closed behaviour check at mutation boundary so behaviour 202 can never be moved */
    uintptr_t game = g_api->module_base ? g_api->module_base("game.dll", NULL) : 0u;
    if (!HeavyVerifyLaatBehaviour(game, eid, NULL, NULL, NULL, NULL)) return;

    memcpy(positions + (size_t)index * 0xA4u, target_pos, 12u);
    int32_t parent = -1;
    memcpy(&parent, records + (size_t)index * 0x84u + 0x3Cu, 4u);
    if (parent == -1 && sources != NULL) {
        memcpy(sources + (size_t)index * 0x2Cu, target_pos, 12u);
    }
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

static inline int HeavyLaatReadMotion(uintptr_t game, uint32_t eid, float out_pos[3], float out_vel[3],
                                      uint32_t* out_index, uintptr_t* out_motion, int32_t* out_parent = NULL)
{
    if (out_parent) *out_parent = -1;
    uintptr_t motion = 0u, mtable = 0u, mrows = 0u, mrecords = 0u;
    uint32_t mmap[3] = {0}, midx = 0u;
    if (!ApiRd(game + 0x3326558u, &motion, 8u) || motion < 0x10000u ||
        !ApiRd(motion + 0x48A0u, &mtable, 8u) || !ApiRd(motion + 0x48A8u, mmap, 12u) ||
        HeavyMapLookupChecked(mtable, mmap[0], mmap[1], mmap[2], eid, &midx) != 1 || midx >= 65536u ||
        !ApiRd(motion + 0x48D0u, &mrows, 8u) || mrows < 0x10000u) {
        return 0;
    }
    float pos[3] = {0};
    if (!ApiRd(mrows + (size_t)midx * 0xA4u, pos, 12u) || !Finite3(pos)) return 0;
    if (out_pos) memcpy(out_pos, pos, 12u);
    if (out_vel || out_parent) {
        float vel[3] = {0.0f, 0.0f, 0.0f};
        int have_mrecords = (ApiRd(motion + 0x48C8u, &mrecords, 8u) && mrecords >= 0x10000u) ? 1 : 0;
        if (out_parent) {
            int32_t par = -1;
            if (!have_mrecords || !ApiRd(mrecords + (size_t)midx * 0x84u + 0x3Cu, &par, 4u)) {
                return 0;
            }
            *out_parent = par;
        }
        if (out_vel) {
            if (have_mrecords) {
                (void)ApiRd(mrecords + (size_t)midx * 0x84u, vel, 12u);
                if (!Finite3(vel)) { vel[0] = vel[1] = vel[2] = 0.0f; }
            }
            memcpy(out_vel, vel, 12u);
        }
    }
    if (out_index) *out_index = midx;
    if (out_motion) *out_motion = motion;
    return 1;
}

static inline void HeavyLaatWriteMotionPos(uintptr_t motion, uint32_t midx, const float pos[3])
{
    if (motion < 0x10000u || !Finite3(pos)) return;
    uintptr_t mrows = 0u, mrecords = 0u, msources = 0u;
    if (ApiRd(motion + 0x48D0u, &mrows, 8u) && mrows >= 0x10000u) {
        (void)ApiWr(mrows + (size_t)midx * 0xA4u, pos, 12u);
    }
    if (ApiRd(motion + 0x48C8u, &mrecords, 8u) && mrecords >= 0x10000u) {
        int32_t parent;
        if (ApiRd(mrecords + (size_t)midx * 0x84u + 0x3Cu, &parent, 4u) && parent == -1 &&
            ApiRd(motion + 0x48D8u, &msources, 8u) && msources >= 0x10000u) {
            (void)ApiWr(msources + (size_t)midx * 0x2Cu, pos, 12u);
        }
    }
#ifdef HEAVY_SEAF_UNIT_TEST
    if (g_test_move_object_override) {
        g_test_move_object_override((void*)motion, midx, 0.016f, 0ULL, 0ULL, 0ULL);
    }
#endif
}

static inline int HeavyLaatReadAnchor(uintptr_t game, uint32_t eid, float out_anchor[3])
{
    uintptr_t anchors = 0u, atable = 0u, arecs = 0u;
    uint32_t amap[3] = {0}, aidx = 0u;
    if (ApiRd(game + 0x3326658u, &anchors, 8u) && anchors >= 0x10000u &&
        ApiRd(anchors + 0x30u, &atable, 8u) && ApiRd(anchors + 0x38u, amap, 12u) &&
        HeavyMapLookupChecked(atable, amap[0], amap[1], amap[2], eid, &aidx) == 1 && aidx < 65536u &&
        ApiRd(anchors + 0x60u, &arecs, 8u) && arecs >= 0x10000u) {
        float anc[3] = {0};
        if (ApiRd(arecs + (size_t)aidx * 0x20u, anc, 12u) && Finite3(anc)) {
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


/* Actor-root ownership for automatic enemy AA and dying hull effects only.
 * Real player-called/native SEAF weapon handling is not intercepted. */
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
    return friendly
        ? (HeavyIsShootableSeafLaatResource(resource) || CaSeafResource(resource))
        : HeavyIsKnownEnemyResource(resource);
}
static uint64_t HeavyPayloadEpoch(void) { return g_wave_epoch; }
static CaPackageScope g_laat_packages = {HeavyPayloadEpoch, 0, NULL, NULL, 0};
static int HeavyAutoPayload(int explosion,int friendly,uint32_t entity,uint64_t resource,
                            uint32_t type,const float* pos,const float* direction,const char* consumer)
{
    if(!g_api || !g_mod || !g_api->module_base || !entity || entity==UINT32_MAX || !resource)return 0;
    uintptr_t game=g_api->module_base("game.dll",NULL);
    CaDiagnostic diagnostic;CaDiagnosticInit(&diagnostic);
    CaContext base={g_api,g_mod,HeavyAutoAlive,(void*)game,0,&diagnostic,&g_laat_packages,g_wave_epoch},selected={0};uint32_t chosen=0;int rc=0;
    if(game){
        int found=CaChooseSource(&base,&g_heavy_auto_sources[friendly?1:0],HeavyAutoAllowed,
                                 friendly,entity,resource,&selected,&chosen);
        if(!found && friendly && explosion){
            CaDiagnosticInit(&diagnostic);
            found=CaChooseSource(&base,&g_heavy_auto_sources[1],HeavyAutoAllowed,
                                 friendly,0u,0ULL,&selected,&chosen);
        }
        if(found)
            rc=explosion?CaExplosion(&selected,chosen,friendly,type,pos):CaProjectile(&selected,chosen,friendly,type,pos,direction);
    }
    CaReport(&base,consumer,chosen?chosen:entity,selected.resource?selected.resource:resource,friendly,rc,&g_heavy_auto_refused,&g_heavy_auto_accepted);
    return rc;
}
static inline void HeavyLaatSpawnExplosion(uint32_t entity,uint64_t resource,uint32_t exp_type,const float pos[3])
{(void)HeavyAutoPayload(1,1,entity,resource,exp_type,pos,NULL,"laat-hull-effect");}
static inline void HeavyLaatSpawnCrashImpactExplosions(uint32_t entity,uint64_t resource,const float pos[3])
{
    const uint64_t epoch = g_wave_epoch;
    HeavyLaatSpawnExplosion(entity,resource,HF_EXPLOSION_GUNSHIP_BEHAVIOR,pos);
    if (epoch != g_wave_epoch) return;
    HeavyLaatSpawnExplosion(entity,resource,HF_EXPLOSION_DROPSHIP_BEHAVIOR,pos);
    if (epoch != g_wave_epoch) return;
    HeavyLaatSpawnExplosion(entity,resource,HF_EXPLOSION_DROPSHIP_VEHICLE_CRASH,pos);
}
static inline void HeavyLaatFireAaBolt(uint32_t entity,uint64_t resource,const float from[3],const float to[3])
{
    if(!Finite3(from)||!Finite3(to))return;
    float dir[3]={to[0]-from[0],to[1]-from[1],to[2]-from[2]};
    float len2=dir[0]*dir[0]+dir[1]*dir[1]+dir[2]*dir[2];if(len2<1.0f)return;
    float inv=1.0f/sqrtf(len2);for(int n=0;n<3;++n)dir[n]*=inv;
    (void)HeavyAutoPayload(0,0,entity,resource,HF_PROJECTILE_LAS58_TALON,from,dir,"laat-enemy-aa");
}

/* A live combat transport alone is insufficient. A recycled ID can also
 * refer to a different transport, or switch to extraction during cleanup. */
static inline bool HeavyLaatOwnsManifest(uintptr_t game, uintptr_t factory, uint32_t entity, uint64_t resource,
                                         int cargo_released)
{
    uintptr_t current_factory = 0;
    uint64_t current_resource = 0;
    int32_t stage = 0;
    uint32_t flags = 0;
    /* A newly released load changes both proximity fallback and reservation
     * ownership. Defer until the caller refreshes both on its next tick. */
    return g_api && g_mod && g_api->game_state && g_api->game_state(g_mod) == HF_STATE_MISSION &&
           HeavyIsHostOrSolo() &&
           HeavyVerifyLiveShootableLaat(game, entity, &current_factory, &current_resource, &stage, &flags, NULL, NULL) &&
           current_factory == factory && current_resource == resource &&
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
        if (pass && !HeavyLaatOwnsManifest(game, factory, shuttle_eid, resource, cargo_released)) return 0;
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

static inline const char* HeavyLaatCohortName(const HeavyTrackedLaat& slot)
{
    if (slot.cohort == HEAVY_LAAT_COHORT_TAKEOFF) return "takeoff_shootdown";
    if (slot.cohort == HEAVY_LAAT_COHORT_APPROACH || slot.aa_doomed) return "approach_shootdown";
    return "survivor";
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

static inline void HeavyLaatBeginCrash(uintptr_t game, HeavyTrackedLaat& slot, const float pos[3], const float vel[3],
                                       int is_takeoff = 0)
{
    slot.state = HEAVY_LAAT_SLOT_CRASHING;
    slot.crash_is_takeoff = is_takeoff ? 1 : 0;
    memcpy(slot.crash_pos, pos, 12u);
    slot.crash_elapsed_s = 0.0f;
    slot.impact_fx_spawned = 0;
    uint32_t r = HeavyLaatNextRng();
    slot.crash_duration_s = 1.65f + 0.45f * ((float)(r & 0xFFu) / 255.0f); /* 1.65s .. 2.10s (inside 1.5..2.2s) */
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
        vx = 15.0f * cosf(ang);
        vy = 15.0f * sinf(ang);
    } else if (hspeed > 26.0f) {
        float scale = 26.0f / hspeed;
        vx *= scale;
        vy *= scale;
    }
    slot.base_vx = vx;
    slot.base_vy = vy;

    float drop_h = pos[2] - slot.ground_z;
    if (drop_h < 8.0f) drop_h = 8.0f;
    slot.crash_gravity = 20.0f;
    float T = slot.crash_duration_s;
    float v_down0 = (drop_h - 0.5f * slot.crash_gravity * T * T) / T;
    if (v_down0 < 7.0f) v_down0 = 7.0f;
    if (v_down0 > 38.0f) v_down0 = 38.0f;
    slot.initial_vz = -v_down0;

    /* Stage (a): Mid-air engine hit explosion (43u ThrusterExplosion) */
    const uint64_t epoch = g_wave_epoch;
    HeavyLaatSpawnExplosion(slot.entity,slot.resource,HF_EXPLOSION_GUNSHIP_BEHAVIOR_2,pos);
    if (epoch != g_wave_epoch) return;

    /* Keep live HealthManager HP at 1 during the 1.5-2.2s dive so native death doesn't pop hull out mid-air */
    uintptr_t hrec = 0u;
    int32_t cur_hp = 0;
    if (HeavyLaatAccessHealthRecord(game, slot.entity, &hrec, &cur_hp) && hrec >= 0x10000u) {
        int32_t hold_hp = 1;
        uint32_t alive_life = 0u;
        (void)ApiWr(hrec + 0x14u, &hold_hp, 4u);
        (void)ApiWr(hrec + 0x19Cu, &alive_life, 4u);
    }
    if (!is_takeoff) {
        ++g_consecutive_laat_shootdowns;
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
    slot.next_aa_s = 0.35f;

    /* 3-cohort fate split at enrollment:
     *   - APPROACH_SHOOTDOWN: 18% (streak <= 1 so consecutive squad deliveries are never wiped back-to-back)
     *   - TAKEOFF_SHOOTDOWN:  24% (independent of approach streak; all 6 Clones unload onto the ground first!)
     *   - SURVIVOR:           58% (or 76% immediately following an approach shootdown) */
    uint32_t roll = HeavyLaatNextRng() % 100u;
    if (already_released) {
        slot.cohort = HEAVY_LAAT_COHORT_SURVIVOR;
        slot.aa_doomed = 0;
    } else if (g_consecutive_laat_shootdowns < 1u) {
        if (roll < 18u) {
            slot.cohort = HEAVY_LAAT_COHORT_APPROACH;
            slot.aa_doomed = 1;
        } else if (roll < 42u) {
            slot.cohort = HEAVY_LAAT_COHORT_TAKEOFF;
            slot.aa_doomed = 0;
        } else {
            slot.cohort = HEAVY_LAAT_COHORT_SURVIVOR;
            slot.aa_doomed = 0;
        }
    } else {
        if (roll < 24u) {
            slot.cohort = HEAVY_LAAT_COHORT_TAKEOFF;
            slot.aa_doomed = 0;
        } else {
            slot.cohort = HEAVY_LAAT_COHORT_SURVIVOR;
            slot.aa_doomed = 0;
        }
    }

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

    float pos[3] = {0}, vel[3] = {0};
    if (HeavyLaatReadMotion(game, eid, pos, vel, NULL, NULL)) {
        memcpy(slot.last_pos, pos, 12u);
        if (!slot.have_anchor && fallback_ground_z == 0.0f) {
            slot.ground_z = pos[2] - 75.0f;
        }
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
    /* Only the shootdown cohort is exposed to deliberate native AI targeting.
     * Survivor transports retain their native approach protection; stray and
     * player hits still flow through HealthManager and can cause real crashes. */
    if (!already_released && slot.aa_doomed) {
        HeavyLaatClearUntargetedFlag(game, slot);
    }
    Log("SEAF_LAAT_ENROLL: shuttle=%u res=0x%016llx cohort=%s cargo_released=%d native_ai_exposed=%d event=%d scope=%d ambiguous=%d anchor=%d bound_at_entry=%d",
        eid, (unsigned long long)verified_res, HeavyLaatCohortName(slot),
        already_released, slot.untargeted_cleared, slot.from_spawn_event,
        slot.in_admitted_scope, slot.ambiguous_origin, slot.have_anchor, slot.reservation_bound);
    return 1;
}

struct HeavyAaSnapshot {
    struct Enemy { uint32_t id; float pos[3]; uint64_t resource; };
    Enemy rows[CD_EM_MAX_CAPACITY];
    uint32_t capacity;
};
static inline unsigned HeavyLaatGatherNearbyEnemies(HeavyAaSnapshot& scan, uint64_t epoch, uintptr_t game, const float ref_pos[3],
                                                    float out_origins[6][3], unsigned max_origins,
                                                    unsigned* out_stored_origins,uint32_t out_entities[6],uint64_t out_resources[6])
{
    if (out_origins && max_origins > 0u) {
        memset(out_origins, 0, (size_t)max_origins * sizeof(out_origins[0]));
    }
    if (out_stored_origins) *out_stored_origins = 0u;

    if (epoch != g_wave_epoch || !Finite3(ref_pos)) return 0;
    if (!scan.capacity) {
    static uint8_t s_aa_em_buf[CD_EM_MAX_CAPACITY * CD_EM_RECORD_STRIDE];
    uintptr_t factory = 0u;
    uint32_t invalid = 0xFFFFFFFFu;
    if (game == 0u || !Finite3(ref_pos) || !ApiRd(game + 0x346BF98u, &factory, 8u) || factory < 0x10000u) return 0u;
    if (!ApiRd(game + 0x348456Cu, &invalid, 4u)) return 0u;
    CdEmLayout layout = cd_em_resolve_hf(game, g_api->read);
    uintptr_t desc_base = cd_em_records_base(factory, layout.records_offset);
    if (!desc_base || !ApiRd(desc_base, s_aa_em_buf, (size_t)layout.bounded_capacity * CD_EM_RECORD_STRIDE)) return 0u;

    if (epoch != g_wave_epoch || !layout.bounded_capacity) return 0;
    for (uint32_t i = 0; i < layout.bounded_capacity; ++i) {
        scan.rows[i].id=0;
        uint64_t res = 0ULL;
        uint32_t eid = 0u;
        const uint8_t* d = s_aa_em_buf + (size_t)i * CD_EM_RECORD_STRIDE;
        memcpy(&res, d + 0u, 8u);
        memcpy(&eid, d + 8u, 4u);
        if (res == 0ULL || eid == 0u || eid == 0xFFFFFFFFu || eid == invalid) continue;
        if (!HeavyIsKnownEnemyResource(res)) continue;

        float epos[3] = {0};
        bool read=HeavyLaatReadMotion(game, eid, epos, NULL, NULL, NULL);
        if (epoch != g_wave_epoch) return 0;
        if (!read) continue;
        uintptr_t ehrec = 0u;
        int32_t ehp = 1;
        bool hp=HeavyLaatAccessHealthRecord(game, eid, &ehrec, &ehp);
        if (epoch != g_wave_epoch) return 0;
        if (hp && ehp <= 0) continue;
        scan.rows[i]={eid,{epos[0],epos[1],epos[2]},res};
    }
    scan.capacity=layout.bounded_capacity;
    }
    unsigned nearby_count=0, stored=0;
    uint32_t start_off=HeavyLaatNextRng()%scan.capacity;
    for(uint32_t n=0;n<scan.capacity;n++){
        const auto& enemy=scan.rows[(start_off+n)%scan.capacity];
        if(!enemy.id)continue;
        const float* epos=enemy.pos;
        uint32_t eid=enemy.id;
        uint64_t res=enemy.resource;

        float dx = epos[0] - ref_pos[0];
        float dy = epos[1] - ref_pos[1];
        float d2 = dx * dx + dy * dy;
        if (d2 <= 120.0f * 120.0f) {
            ++nearby_count;
            if (out_origins && stored < max_origins && d2 >= 10.0f * 10.0f) {
                out_origins[stored][0] = epos[0];
                out_origins[stored][1] = epos[1];
                out_origins[stored][2] = epos[2] + 2.2f;
                out_entities[stored]=eid;out_resources[stored]=res;
                ++stored;
            }
        }
    }
    if (out_stored_origins) *out_stored_origins = stored;
    return nearby_count;
}

static inline void HeavyLaatResetAll(uintptr_t game_for_restore)
{
    HeavyLaatUnpublishCrashTable();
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
    g_laat_pkgs_warmed = 0;
    g_consecutive_laat_shootdowns = 0u;
}

/* Exit and entry may both arrive between director ticks. Retire the old
 * pose, slots and arrivals at exit without accessing the departing world.
 * Idle ticks can still restore flags there. On re-entry the same IDs may
 * belong to new actors, including arrivals already reported before entry. */
static bool g_laat_world_retired;
static inline void HeavyLaatMissionBoundary(bool entering)
{
    if (!entering) {
        HeavyLaatResetAll(0u);
        g_laat_world_retired = true;
    } else if (g_laat_world_retired) {
        memset(g_laat_flag_restores, 0, sizeof g_laat_flag_restores);
        g_laat_world_retired = false;
    }
}

static inline void HeavyLaatOnSessionEnd(void)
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
    if (!g_api || !g_mod) return;
    if (state == HF_STATE_MISSION && g_laat_world_retired) HeavyLaatMissionBoundary(true);
    int active_now = (state == HF_STATE_MISSION && HeavyIsHostOrSolo()) ? 1 : 0;
    if (!active_now) {
        uintptr_t g = g_api->module_base ? g_api->module_base("game.dll", NULL) : 0u;
        if (s_was_active_mission_host || InterlockedCompareExchange(&g_laat_crash_pub_active, 0, 0) != 0) {
            HeavyLaatOnSessionEnd();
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
    if (game == 0u) return;

    // Engine callbacks may synchronously retire this mission. Stop before
    // using a slot, motion record or factory from the outgoing generation.
    const uint64_t epoch = g_wave_epoch;
    HeavyAaSnapshot scan;
    scan.capacity=0;
    if (!s_was_active_mission_host) {
        memset(g_heavy_auto_sources,0,sizeof g_heavy_auto_sources);
        HeavyLaatUnpublishCrashTable();
        memset(g_tracked_laats, 0, sizeof g_tracked_laats);
        g_laat_scan_accum_s = 0.0f;
        g_laat_pkgs_warmed = 0;
        g_consecutive_laat_shootdowns = 0u;
        HeavyLaatSyncHealthTemplates(1);
        if (epoch != g_wave_epoch) return;
        s_was_active_mission_host = 1;
    }

    // Both requests can change mission synchronously. Keep polling only
    // the pending package. The SDK treats refusal as a terminal result.
    if (g_laat_pkgs_warmed != 3 &&
        g_api->size >= offsetof(HfApi, load_package) + sizeof(g_api->load_package) &&
        g_api->load_package != NULL) {
        const uint64_t ids[] = {HEAVY_LAAT_PKG_TALON_BOLT, HEAVY_LAAT_PKG_THRUSTER_EXP};
        for (int k = 0; k < 2; ++k) {
            if (g_laat_pkgs_warmed & (1 << k)) continue;
            const int result = g_api->load_package(g_mod, ids[k]);
            if (epoch != g_wave_epoch) return;
            if (!result || result == HF_PACKAGE_RESIDENT) g_laat_pkgs_warmed |= (1 << k);
        }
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
        if (epoch != g_wave_epoch) return;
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
        if (epoch != g_wave_epoch) return;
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
                        if (epoch != g_wave_epoch) return;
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
        if (!HeavyVerifyLiveShootableLaat(game, slot.entity, &factory, &live_res,
                                          &stage, &bhv_pflags, &bhv_rec, &bhv_info, &net_id) ||
            live_res != slot.resource) {
            if (HeavyCheckEntityEmPresence(game, slot.entity, slot.resource) == 0) {
                HeavyDropPendingFlagRestore(slot.entity);
                memset(&slot, 0, sizeof slot);
            }
            continue;
        }

        if (!slot.have_anchor && HeavyLaatReadAnchor(game, slot.entity, slot.anchor_pos)) {
            slot.have_anchor = 1;
            slot.ground_z = slot.anchor_pos[2];
        } else if (!slot.have_anchor && have_host_ground) {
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
        if (!HeavyLaatReadMotion(game, slot.entity, pos, vel, &midx, &motion)) {
            if (HeavyCheckEntityEmPresence(game, slot.entity, slot.resource) == 0) {
                HeavyDropPendingFlagRestore(slot.entity);
                memset(&slot, 0, sizeof slot);
            }
            continue;
        }
        slot.age_s += step_dt;

        int cargo_released = (slot.ever_released_cargo || (bhv_pflags & 1u) != 0u || stage >= 7) ? 1 : 0;
        if (cargo_released) slot.ever_released_cargo = 1;

        if (slot.state == HEAVY_LAAT_SLOT_DEPARTING) {
            slot.depart_age_s += step_dt;
            float alt_above_ground = pos[2] - slot.ground_z;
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

            if (in_ramp_window || !seated_ok) {
                /* Expiry of the four-second grace ends HP protection for an
                 * unknown load above the ramp. It cannot confirm empty seats.
                 * Leave native HP alone then and retry on the next update. */
                if (in_ramp_window && have_hrec && hm_hp < HEAVY_LAAT_RAMP_PROTECT_MIN_HP) {
                    int32_t protect_hp = HEAVY_LAAT_RAMP_PROTECT_MIN_HP;
                    (void)ApiWr(hrec + 0x14u, &protect_hp, 4u);
                    hm_hp = protect_hp;
                    slot.last_hm_hp = protect_hp;
                }
                if (in_ramp_window && slot.combat_hp < HEAVY_LAAT_RAMP_PROTECT_MIN_HP) {
                    slot.combat_hp = HEAVY_LAAT_RAMP_PROTECT_MIN_HP;
                }
                if (slot.cohort == HEAVY_LAAT_COHORT_TAKEOFF && seated_ok && seated_count == 0u &&
                    alt_above_ground >= 10.0f) {
                    /* Empty takeoff-doomed gunship lifting off through 10..14m: begin visual AA tracers */
                    if (!slot.untargeted_cleared && !HeavyLaatAnyFlagRestorePending()) {
                        HeavyLaatClearUntargetedFlag(game, slot);
                    }
                    if (slot.depart_age_s >= slot.next_depart_aa_s) {
                        slot.next_depart_aa_s = slot.depart_age_s + 0.35f;
                        float aa_origins[6][3] = {{0}};
                        uint32_t aa_entities[6] = {0};
                        uint64_t aa_resources[6] = {0};
                        unsigned stored_origins = 0u;
                        unsigned nearby_enemies = HeavyLaatGatherNearbyEnemies(scan,epoch,
                            game, pos, aa_origins, 6u, &stored_origins, aa_entities, aa_resources);
                        if (epoch != g_wave_epoch) return;
                        if (nearby_enemies >= 4u && stored_origins > 0u) {
                            unsigned bolts = (nearby_enemies >= 16u) ? 2u : 1u;
                            if (bolts > stored_origins) bolts = stored_origins;
                            for (unsigned b = 0u; b < bolts; ++b) {
                                HeavyLaatFireAaBolt(
                                    aa_entities[b % stored_origins], aa_resources[b % stored_origins],
                                    aa_origins[b % stored_origins], pos);
                                if (epoch != g_wave_epoch) return;
                            }
                            ++g_total_laat_aa_volleys;
                        }
                    }
                } else if (slot.untargeted_cleared) {
                    (void)HeavyLaatRestoreUntargetedFlag(game, slot);
                }
                memcpy(slot.last_pos, pos, 12u);
                continue;
            }

            /* Confirmed 0 seated passengers & alt_above_ground >= 14.0f */
            if (slot.cohort == HEAVY_LAAT_COHORT_TAKEOFF && alt_above_ground <= 65.0f) {
                if (!slot.untargeted_cleared && !HeavyLaatAnyFlagRestorePending()) {
                    HeavyLaatClearUntargetedFlag(game, slot);
                }
                if (alt_above_ground >= 18.0f && have_hrec && hm_hp <= HEAVY_LAAT_CRASH_THRESHOLD_HP) {
                    HeavyLaatBeginCrash(game, slot, pos, vel, 1);
                    if (epoch != g_wave_epoch) return;
                    any_crashing = 1;
                    continue;
                }
                if (slot.depart_age_s >= slot.next_depart_aa_s) {
                    slot.next_depart_aa_s = slot.depart_age_s + 0.35f;
                    float aa_origins[6][3] = {{0}};
                    uint32_t aa_entities[6] = {0};
                    uint64_t aa_resources[6] = {0};
                    unsigned stored_origins = 0u;
                    unsigned nearby_enemies = HeavyLaatGatherNearbyEnemies(scan,epoch,
                        game, pos, aa_origins, 6u, &stored_origins, aa_entities, aa_resources);
                        if (epoch != g_wave_epoch) return;
                    if (nearby_enemies >= 4u) {
                        if (stored_origins > 0u) {
                            unsigned bolts = (nearby_enemies >= 24u) ? 3u : ((nearby_enemies >= 10u) ? 2u : 1u);
                            if (bolts > stored_origins) bolts = stored_origins;
                            for (unsigned b = 0u; b < bolts; ++b) {
                                uint32_t jr = HeavyLaatNextRng();
                                float aim[3] = {
                                    pos[0] + vel[0] * 0.12f + ((float)((int)(jr & 0xFFu) - 128) / 64.0f),
                                    pos[1] + vel[1] * 0.12f + ((float)((int)((jr >> 8) & 0xFFu) - 128) / 64.0f),
                                    pos[2] + ((float)((int)((jr >> 16) & 0x7Fu) - 64) / 64.0f)
                                };
                                HeavyLaatFireAaBolt(
                                    aa_entities[b % stored_origins], aa_resources[b % stored_origins],
                                    aa_origins[b % stored_origins], aim);
                                if (epoch != g_wave_epoch) return;
                            }
                            ++g_total_laat_aa_volleys;
                        }
                        if (alt_above_ground >= 18.0f && alt_above_ground <= 42.0f &&
                            (vel[2] > 1.0f || nearby_enemies >= 6u)) {
                            int32_t aa_dmg = (nearby_enemies >= 6u) ? 520 : 260;
                            slot.synthetic_aa_damage += aa_dmg;
                            slot.combat_hp -= aa_dmg;
                            if (have_hrec) {
                                int32_t write_hp = (slot.combat_hp > 1) ? slot.combat_hp : 1;
                                (void)ApiWr(hrec + 0x14u, &write_hp, 4u);
                                slot.last_hm_hp = write_hp;
                            }
                            if (slot.combat_hp <= HEAVY_LAAT_CRASH_THRESHOLD_HP) {
                                HeavyLaatBeginCrash(game, slot, pos, vel, 1);
                                if (epoch != g_wave_epoch) return;
                                any_crashing = 1;
                                continue;
                            }
                        }
                    }
                }
            } else {
                if (slot.untargeted_cleared) {
                    (void)HeavyLaatRestoreUntargetedFlag(game, slot);
                }
                /* Departing unloaded shuttle above 14m: still allow real weapon hits to crash it */
                if (have_hrec && hm_hp <= HEAVY_LAAT_CRASH_THRESHOLD_HP) {
                    HeavyLaatBeginCrash(game, slot, pos, vel, 1);
                    if (epoch != g_wave_epoch) return;
                    any_crashing = 1;
                }
            }
            memcpy(slot.last_pos, pos, 12u);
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

            float alt_above_ground = pos[2] - slot.ground_z;
            int approach_doomed = (slot.aa_doomed || slot.cohort == HEAVY_LAAT_COHORT_APPROACH) ? 1 : 0;
            if (!approach_doomed && alt_above_ground < 14.0f) {
                /* Protect final touchdown flare (<14m) on survivor/takeoff-cohort shuttles */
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
            if (cargo_released || (slot.age_s > 4.0f && alt_above_ground <= 4.5f)) {
                Log("SEAF_LAAT_ARRIVAL: shuttle=%u cohort=%s outcome=%s age=%.1fs hp=%d synthetic_damage=%d",
                    slot.entity, HeavyLaatCohortName(slot),
                    cargo_released ? "cargo_released" : "touchdown_only", (double)slot.age_s,
                    slot.combat_hp, slot.synthetic_aa_damage);
                /* Safely touched down / began ramp unload! Reset approach streak and transition to departing. */
                slot.ever_released_cargo = 1;
                slot.depart_age_s = 0.0f;
                slot.next_depart_aa_s = 0.35f;
                g_consecutive_laat_shootdowns = 0u;
                HeavyLaatRestoreUntargetedFlag(game, slot);
                slot.state = HEAVY_LAAT_SLOT_DEPARTING;
                continue;
            }

            /* Check if real HP damage already shot it down while airborne */
            if (alt_above_ground > 4.5f && slot.combat_hp <= HEAVY_LAAT_CRASH_THRESHOLD_HP) {
                HeavyLaatBeginCrash(game, slot, pos, vel, 0);
                if (epoch != g_wave_epoch) return;
                any_crashing = 1;
                continue;
            }

            /* Host-authoritative Enemy Anti-Air engagement while incoming/hovering within visual combat range */
            if (alt_above_ground > 5.5f && slot.age_s >= slot.next_aa_s) {
                slot.next_aa_s = slot.age_s + 0.35f;
                const float* ref_xy = slot.have_anchor ? slot.anchor_pos : pos;
                float horiz_dx = pos[0] - ref_xy[0];
                float horiz_dy = pos[1] - ref_xy[1];
                float horiz_d2 = horiz_dx * horiz_dx + horiz_dy * horiz_dy;
                if (horiz_d2 <= 165.0f * 165.0f) {
                    float aa_origins[6][3] = {{0}};
                    uint32_t aa_entities[6]={0};uint64_t aa_resources[6]={0};
                    unsigned stored_origins = 0u;
                    unsigned nearby_enemies = HeavyLaatGatherNearbyEnemies(scan,epoch,game,pos,aa_origins,6u,&stored_origins,aa_entities,aa_resources);
                    if (epoch != g_wave_epoch) return;
                    if (nearby_enemies >= 4u) {
                        if (stored_origins > 0u) {
                            unsigned bolts = (nearby_enemies >= 28u) ? 3u : ((nearby_enemies >= 12u) ? 2u : 1u);
                            if (bolts > stored_origins) bolts = stored_origins;
                            for (unsigned b = 0u; b < bolts; ++b) {
                                uint32_t jr = HeavyLaatNextRng();
                                float aim[3] = {
                                    pos[0] + vel[0] * 0.12f + ((float)((int)(jr & 0xFFu) - 128) / 64.0f),
                                    pos[1] + vel[1] * 0.12f + ((float)((int)((jr >> 8) & 0xFFu) - 128) / 64.0f),
                                    pos[2] + ((float)((int)((jr >> 16) & 0x7Fu) - 64) / 64.0f)
                                };
                                /* Survivor rolls get visible near misses. Otherwise these
                                 * owned projectiles add uncapped native hit damage on top of
                                 * synthetic grazing damage, defeating the survivor budget. */
                                if (!approach_doomed) {
                                    float ax = pos[0] - aa_origins[b % stored_origins][0];
                                    float ay = pos[1] - aa_origins[b % stored_origins][1];
                                    float alen = sqrtf(ax * ax + ay * ay);
                                    if (alen > 1.0f) {
                                        aim[0] += -ay / alen * 24.0f;
                                        aim[1] += ax / alen * 24.0f;
                                    } else aim[0] += 24.0f;
                                }
                                HeavyLaatFireAaBolt(aa_entities[b%stored_origins],aa_resources[b%stored_origins],aa_origins[b%stored_origins],aim);
                                if (epoch != g_wave_epoch) return;
                            }
                            ++g_total_laat_aa_volleys;
                        }

                        /* Apply grazing AA damage, or heavy AA flak bursts (~25-30% shootdown under heavy enemy presence) */
                        int32_t aa_dmg = 22;
                        if (approach_doomed && slot.age_s >= 1.4f &&
                            (nearby_enemies >= 24u || (nearby_enemies >= 12u && (HeavyLaatNextRng() & 1u) == 0u))) {
                            aa_dmg = 300;
                        } else if (nearby_enemies >= 20u) {
                            aa_dmg = 38;
                        }
                        /* A survivor roll must survive our synthetic flak even during a long
                         * approach. Keep real projectile damage independent: never heal HP. */
                        if (!approach_doomed) {
                            const int32_t budget = (HEAVY_LAAT_COMBAT_MAX_HP - HEAVY_LAAT_CRASH_THRESHOLD_HP) / 3;
                            int32_t remaining = budget - slot.synthetic_aa_damage;
                            if (remaining < 0) remaining = 0;
                            if (aa_dmg > remaining) aa_dmg = remaining;
                        }
                        slot.synthetic_aa_damage += aa_dmg;
                        slot.combat_hp -= aa_dmg;
                        if (hrec >= 0x10000u) {
                            int32_t write_hp = (slot.combat_hp > 1) ? slot.combat_hp : 1;
                            (void)ApiWr(hrec + 0x14u, &write_hp, 4u);
                            slot.last_hm_hp = write_hp;
                        }
                        if (slot.combat_hp <= HEAVY_LAAT_CRASH_THRESHOLD_HP) {
                            HeavyLaatBeginCrash(game, slot, pos, vel, 0);
                            if (epoch != g_wave_epoch) return;
                            any_crashing = 1;
                            continue;
                        }
                    }
                }
            }
            memcpy(slot.last_pos, pos, 12u);
            continue;
        }

        if (slot.state == HEAVY_LAAT_SLOT_CRASHING) {
            any_crashing = 1;
            /* Complete the final pose once. A pending passenger read can
             * delay retirement without extending the descent or its spin. */
            bool grounded = slot.impact_fx_spawned != 0;
            if (!grounded) {
                slot.crash_elapsed_s += step_dt;
                slot.spin_yaw_rad += 5.4f * step_dt;

                /* Hold live HP at 1 while diving so hull remains visible until ground impact */
                uintptr_t hrec = 0u;
                int32_t cur_hp = 0;
                if (HeavyLaatAccessHealthRecord(game, slot.entity, &hrec, &cur_hp) && hrec >= 0x10000u && cur_hp <= 0) {
                    int32_t hold_hp = 1;
                    uint32_t alive_life = 0u;
                    (void)ApiWr(hrec + 0x14u, &hold_hp, 4u);
                    (void)ApiWr(hrec + 0x19Cu, &alive_life, 4u);
                }

                /* Stage (b): 1.5-2.2s downward spinning/angled ballistic descent */
                float dive_vel[3] = {
                    slot.base_vx + 4.8f * cosf(slot.spin_yaw_rad),
                    slot.base_vy + 4.8f * sinf(slot.spin_yaw_rad),
                    slot.initial_vz - slot.crash_gravity * slot.crash_elapsed_s
                };
                slot.crash_pos[0] += dive_vel[0] * step_dt;
                slot.crash_pos[1] += dive_vel[1] * step_dt;
                slot.crash_pos[2] += dive_vel[2] * step_dt;
                grounded = slot.crash_pos[2] <= slot.ground_z + 1.8f ||
                           slot.crash_elapsed_s >= slot.crash_duration_s ||
                           slot.crash_elapsed_s >= 2.20f;
                if (grounded) {
                    slot.crash_pos[2] = slot.ground_z + 0.8f;
                    dive_vel[0] = dive_vel[1] = dive_vel[2] = 0.0f;
                }

                /* Native callbacks can compact either component table without
                 * changing the mission epoch. Never commit using pre-call rows. */
                const uint32_t eid = slot.entity;
                const uint64_t resource = slot.resource;
                auto refresh_crash = [&]() {
                    if (epoch != g_wave_epoch || slot.state != HEAVY_LAAT_SLOT_CRASHING ||
                        slot.entity != eid || slot.resource != resource || !g_api->game_state ||
                        g_api->game_state(g_mod) != HF_STATE_MISSION || !HeavyIsHostOrSolo()) return false;
                    if (!HeavyVerifyLiveShootableLaat(game, eid, &factory, &live_res, &stage,
                            &bhv_pflags, &bhv_rec, &bhv_info, &net_id) || live_res != resource ||
                        !HeavyLaatReadMotion(game, eid, NULL, NULL, &midx, &motion)) return false;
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
                HeavyLaatCallSetVelocity(game, eid, dive_vel);
                if (!refresh_crash()) {
                    HeavyLaatUnpublishCrashTable();
                    return;
                }
                HeavyLaatWriteMotionPos(motion, midx, slot.crash_pos);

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
                            HeavyLaatUnpublishCrashTable();
                            return;
                        }
                    }
                    if (bhv_info >= 0x10000u) {
                        float spin_face[3] = { cosf(slot.spin_yaw_rad), sinf(slot.spin_yaw_rad), 0.0f };
                        HeavyLaatCallBehaviourFace(game, (void*)bhv_info, (uint8_t*)(bhv_rec + 8u), spin_face);
                        if (epoch != g_wave_epoch || g_api->game_state(g_mod) != HF_STATE_MISSION ||
                            !HeavyIsHostOrSolo()) {
                            HeavyLaatUnpublishCrashTable();
                            return;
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
                    if (epoch != g_wave_epoch) return;
                }
            }

            /* Stage (c) & (d): Ground impact fireball + confirmed passenger cleanup BEFORE RemoveEntity */
            if (grounded) {
                uintptr_t final_factory = 0u;
                uint64_t final_res = 0ULL;
                if (!HeavyVerifyLiveShootableLaat(game, slot.entity, &final_factory, &final_res,
                                                  NULL, NULL, NULL, NULL) ||
                    final_res != slot.resource) {
                    if (HeavyCheckEntityEmPresence(game, slot.entity, slot.resource) == 0) {
                        HeavyDropPendingFlagRestore(slot.entity);
                        memset(&slot, 0, sizeof slot);
                    }
                    continue;
                }

                float impact_pos[3] = {
                    slot.crash_pos[0],
                    slot.crash_pos[1],
                    slot.ground_z + 0.8f
                };
                if (!slot.impact_fx_spawned) {
                    HeavyLaatSpawnCrashImpactExplosions(slot.entity,slot.resource,impact_pos);
                    if (epoch != g_wave_epoch) return;
                    slot.impact_fx_spawned = 1;
                    slot.crash_pos[2] = slot.ground_z + 0.8f;
                }

                if (!slot.manifest_resolved) {
                    unsigned cleared = 0;
                    const int resolved = HeavyKillSeatedLaatPassengers(
                        game, final_factory, slot.entity, final_res, slot.crash_pos, cargo_released, &cleared);
                    if (epoch != g_wave_epoch) return;
                    slot.manifest_resolved = resolved;
                    slot.manifest_cleared += cleared;
                }
                unsigned killed_passengers = slot.manifest_cleared;
                if (!slot.manifest_resolved ||
                    !HeavyLaatOwnsManifest(game, final_factory, slot.entity, final_res, cargo_released)) {
                    /* Defer hull RemoveEntity and retain slot for next-frame retry so seated passengers never strand! */
                    continue;
                }

                HeavyCallRemoveEntity(game, (void*)final_factory, slot.entity);
                if (epoch != g_wave_epoch) return;
                HeavyDropPendingFlagRestore(slot.entity);
                if (!cargo_released && !slot.ever_released_cargo) {
                    if (slot.reservation_bound)
                        HeavyReleaseInflightShuttleForEntity(slot.entity, slot.resource, slot.spawn_ms);
                }
                ++g_total_laat_shootdowns;
                const char* crash_phase = (slot.crash_is_takeoff || slot.ever_released_cargo) ? "takeoff" : "approach";
                Log("SEAF_LAAT_SHOTDOWN: shuttle=%u res=0x%016llx phase=%s descent=%.2fs passengers_cleared=%u total_shotdowns=%u aa_volleys=%u",
                    slot.entity, (unsigned long long)final_res, crash_phase, (double)slot.crash_elapsed_s,
                    killed_passengers, g_total_laat_shootdowns, g_total_laat_aa_volleys);
                memset(&slot, 0, sizeof slot);
            }
        }
    }

    if (HeavyLaatAnyFlagRestorePending()) {
        HeavyServiceDetachedFlagRestores(game, 0);
    }

    if (any_crashing || InterlockedCompareExchange(&g_laat_crash_pub_active, 0, 0) != 0) {
        HeavyLaatPublishCrashTable(game, 1);
    }
}

#endif /* HEAVY_SEAF_LAAT_COMBAT_H */

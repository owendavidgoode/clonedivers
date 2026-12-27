#include "hellforge_mod.h"
#include <windows.h>
#include <psapi.h>
#include "policy.h"
#include "ultrakill_d12.h"
#include "network_state_guard.h"
#include "network_list.h"
#include "ray_query_guard.h"
#include "tree_query_guard.h"
#include "tree_query_pins.h"
#include "sensor_node_pins.h"
#include "sensor_node_guard.h"
#include "d12_native_slot.h"
#include "d12_cap_diagnostic.h"
#include "air_notifications.h"
#include "owned_aliases.h"
#include "alias_publication.h"

/* ---- Build 25480438 Native Offsets & Constants ----------------------------------------------------------------- */

#define CHAOS_DIRECTOR_RVA      0x3326D10u
#define CHAOS_ENCOUNTER_RVA     0x3326618u
#define CHAOS_FX_QUEUE_RVA      0x346D558u
#define CHAOS_INVALID_SPAWN_RVA 0x3483C4Cu
#define CHAOS_PKG_SYSTEM_RVA    0x347CEB0u
#define CHAOS_PLAYERS_RVA       0x3326468u
#define CHAOS_AVATAR_CONTROLLER_RVA 0x3326D20u
#define CHAOS_LOCAL_USER_RVA    0x347CEF0u
#define CHAOS_ENTITIES_RVA      0x346BF98u
#define CHAOS_HEALTH_RVA        0x3326688u
#define CHAOS_TRANSFORM_RVA     0x3326508u
#define CHAOS_PERCEPTION_RVA    0x3326548u
#define CHAOS_FACTIONS_RVA      0x3326CB8u
#define CHAOS_PASSENGER_RVA     0x3326CC0u

#define CHAOS_ROSTER_BOTS_RVA   0x21CBCB0u
#define CHAOS_ROSTER_SQUIDS_RVA 0x21CE910u
#define CHAOS_ROSTER_BUGS_RVA   0x21CBD60u
#define CHAOS_ROSTER_ROW_STRIDE 0x80u

#define CHAOS_EXE_ENGINE_RVA    0x1A10208u
#define CHAOS_EXE_ENTITIES_RVA  0x1B135B8u
#define CHAOS_EXE_PKG_HAS_LOADED_RVA 0x321330u
#define CHAOS_EXE_PKG_FIND_RVA       0x60DA80u

#define CHAOS_ENTITY_DROPSHIP   0xDB90077E76FAA025ull
#define CHAOS_ENTITY_WARPSHIP   0x74E2285C01DA4F71ull
#define CHAOS_ENTITY_AVATAR     0x4D1C334D294DFA97ull
#define CHAOS_PKG_G3_SMOKE      0xBD90B4FCCB70622Cull
#define CHAOS_EXPLOSION_G3_SMOKE 28u
#define CHAOS_BREACH_FX_ID      0x7Bu
#define CHAOS_ENTITY_BUG_BREACH 0xF4F37221DED4D51BULL

#define CHAOS_CURATED_PER_FACTION 12
#define CHAOS_MAX_PRELOAD_PKGS    40
#define CHAOS_PERCEPTION_STRIDE   0x13F8u
#define CHAOS_CARGO_STRIDE        0x54u
#define CHAOS_SEATS_STRIDE        0x3D8u
#define CHAOS_TRANSPORT_TIMEOUT_S 22.0
#define CHAOS_BREACH_TIMEOUT_S    8.0
#define CHAOS_BREACH_STAGGER_S    3.5f

#define CHAOS_PRELOAD_SETTLE_PREPARE_S 1.5f
#define CHAOS_PRELOAD_SETTLE_S         0.5f
#define CHAOS_PRELOAD_RATE_PREPARE_S   4.0f
#define CHAOS_PRELOAD_RATE_PER_S       12.0f
#define CHAOS_PRELOAD_FACTION_WAIT_S   0.5f

#define CHAOS_PKG_COMBAT_WALKER    0x22749A294788AF66ull
#define CHAOS_PKG_EXO49_ATTE       0xE72D3E9B05C3DB0Bull
#define CHAOS_ENTITY_EXO49_ATTE    0xC2D449ECF7FACAB1ull
#define CHAOS_PKG_EAGLE_BASE       0x2C26BC4C6592FA14ull
#define CHAOS_ENTITY_EAGLE_STRAFE  0x23A60681DD4383ECull
#define CHAOS_ENTITY_EAGLE_AIRSTRIKE 0x2EA01CB1676ACA29ull
#define CHAOS_ENTITY_EAGLE_STORM   0x0BD0F9D59048E9D1ull
#define CHAOS_ENTITY_ENEMY_VULTURE 0x7DA414FB24E482DBull
#define CHAOS_ENTITY_GUNSHIP       0x282EB766C1FFA6A1ull
#define CHAOS_ENEMY_VULTURE_NAME   "clonedivers/chaos/v1/enemy_vulture_strafe"
#define CHAOS_STRAT_ARC170_NAME    "clonedivers/chaos/v1/friendly_arc170_strafe"
#define CHAOS_STRAT_YWING_NAME     "clonedivers/chaos/v1/friendly_ywing_airstrike"
#define CHAOS_STRAT_VULTURE_NAME   "clonedivers/chaos/v1/enemy_vulture_sortie"
#define CHAOS_MAX_CONCURRENT_GUNSHIPS 2
#define CHAOS_MAX_SKYBOX_ORIGINS      8
#define CHAOS_MAX_ORBITAL_ROUNDS      3
#define CHAOS_MAX_OWNED_PKGS       384u
#define CHAOS_RELEASE_SLICE         4u
#define CHAOS_RELEASE_INTERVAL_S    0.25f
#define CHAOS_PREPARE_SHIP_RELEASE_SETTLE_S 1.5f
#define CHAOS_MAX_AUX_BUNDLE_PKGS  8
#define CHAOS_STRAGGLER_MAX_R_M    500.0f

enum { PHASE_INACTIVE = 0, PHASE_ACTIVE = 1, PHASE_ENDED = 2 };

typedef struct ChaosRosterUnit {
    uint32_t role_id;
    uint64_t entity_hash;
    uint8_t row_bytes[CHAOS_ROSTER_ROW_STRIDE];
    uintptr_t row_addr;
    int valid;
} ChaosRosterUnit;

typedef struct ChaosPendingWave {
    int active;
    int is_transport;
    int used_fallback;
    int faction;
    int difficulty;
    int unloaded_count;
    int ship_seen;
    int cargo_patched;
    int squad_size;
    int unmapped_logged;
    uint32_t ship_entity;
    uint32_t drop_zone_ids[2];
    double elapsed;
    double timeout;
    float anchor[3];
    float target[3];
} ChaosPendingWave;

static const uint32_t kCuratedRows[CHAOS_FACTIONS][CHAOS_CURATED_PER_FACTION] = {
    /* Build 25480438 mappings/director.json: six infantry + six challenging ground rows.
     * Aircraft, mission-only actors and boss/tentacle rows stay outside this pool. */
    {0u, 3u, 8u, 14u, 19u, 20u, 24u, 30u, 32u, 33u, 54u, 56u},
    {4u, 5u, 6u, 3u, 0u, 15u, 1u, 8u, 27u, 28u, 38u, 39u},
    {0u, 2u, 3u, 4u, 10u, 6u, 13u, 14u, 17u, 28u, 30u, 32u},
};

static const uint64_t kBaseFactionPackages[CHAOS_FACTIONS][4] = {
    {0xF6B59D283DF68AD0ull, 0xFDF011DAECF24312ull, 0x9E430D763AF434C1ull, 0xC82197FE7045AD5Eull},
    {0x6FBBB2AFFAB096D9ull, 0x046D4441A6DAE0A9ull, 0x00C928EC7E330F9Eull, 0x8801ED6613674D22ull},
    {0x501B113721D6FAF0ull, 0x89DE9C3D26D2ADC1ull, 0x6FA8FB795E82246Dull, 0x7BB9ECF8AC258C77ull},
};

static const uint8_t kExeHasLoadedPin[32] = {
    0x48, 0x83, 0xec, 0x28, 0x48, 0x8b, 0x05, 0xcd, 0xee, 0x6e, 0x01, 0x48, 0x8b, 0xd1, 0x48, 0x8b,
    0x88, 0x00, 0x04, 0x00, 0x00, 0x48, 0x8b, 0x89, 0x08, 0x02, 0x00, 0x00, 0xe8, 0x2f, 0xc7, 0x2e
};
static const uint8_t kExeFindPin[32] = {
    0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x48, 0x89, 0x7c, 0x24, 0x18, 0x8b,
    0xb9, 0x80, 0x00, 0x00, 0x00, 0x45, 0x33, 0xd2, 0x85, 0xff, 0x74, 0x40, 0x48, 0x8b, 0xb1, 0x88
};

/* ---- Runtime State --------------------------------------------------------------------------------------------- */

static const HfApi* hf;
static HfMod* self;
static CdAliasPool g_owned_alias;
/* Process debt never reset by mission boundaries or uncorrelated original births;
 * Clone Wars D12 mode decays individual transport windows after CHAOS_D12_CARGO_WINDOW_TTL_S (60s)
 * once no transport wave for that faction is pending so recurring dropships arrive all mission. */
static unsigned g_d12_cargo_calls[3],g_d12_cargo_troops[3],g_d12_mission_issued;
static double g_d12_cargo_slot_until[3][2];
static unsigned g_d12_cargo_slot_troops[3][2];
static double g_last_chaos_transport_age = -1000.0;
static double g_last_faction_transport_age[CHAOS_FACTIONS] = {-1000.0, -1000.0, -1000.0};
static double g_last_faction_diegetic_age[CHAOS_FACTIONS] = {-1000.0, -1000.0, -1000.0};
static ChaosActiveDropZone g_drop_zones[CHAOS_MAX_DROP_ZONES];
static uint32_t g_drop_zone_sequence = 0u;
static ChaosDeliveryTelemetry g_delivery_stats;
static UkRaycastFn g_ray_original;
#define CHAOS_MAX_TRACKED_NATIVE_GUNSHIPS 8
static uint32_t g_native_gunships[CHAOS_MAX_TRACKED_NATIVE_GUNSHIPS];
#define CHAOS_D12_CARGO_DEBT_TTL_S 50.0
static unsigned g_d12_cargo_ratio_seen[3];
static double g_d12_cargo_ratio_until[3];
static uint8_t g_d12_cargo_ratio_expired[3];
static int g_d12_owned_ever;
static int D12OwnedScope(uintptr_t gbase);
static int D12OwnedGlobalRoom(uintptr_t gbase,uintptr_t director,int faction);
static int D12UnseenPotential(int descriptors_only);
static int D12CarryCallHeadroom(uintptr_t gbase,uintptr_t director,unsigned count);
static double g_owned_wait_log_age[3],g_original_variant_log_age[3];
static volatile LONG g_phase = PHASE_INACTIVE;
static ChaosConfig config;
static ChaosConfig g_ini_config;
static ChaosConfig g_session_config;
static int g_has_session_config = 0;
static int g_d12_config_active = 0;
static uint16_t g_d12_seen_native_mask, g_d12_variety_queued_mask;
static unsigned g_d12_variety_total;
static double g_d12_variety_next_age=45.0;
static int g_d12_variety_requested[12],g_d12_variety_resident[12];
static char g_host_options_path[CD_HOST_OPTIONS_MAX_PATH];
static uint64_t g_host_options_mtime = 0ULL;
static uint32_t g_host_options_size = 0u;
static float g_host_options_poll = 0.0f;
static CdOperationMomentum g_op_momentum;
static CdAdaptiveFrontline g_adaptive_frontline;
static CdCampaignPhase g_last_logged_arc_phase = CD_ARC_RECON_BEACHHEAD;
static int g_arc_phase_logged = 0;
static char g_hellforge_mods_path[CD_HOST_OPTIONS_MAX_PATH];
static uint64_t g_hellforge_mods_mtime = 0ULL;
static CdActiveMode g_detected_mods_mode = CD_MODE_AUTO;
static volatile LONG g_empire_mode_active = 0;
static uint64_t g_published_bridge_mtime = 0ULL;
static char g_published_bridge_text[320];
static uint64_t g_last_bridge_seen_mtime = 0ULL;
static char g_last_bridge_seen_text[512];
static uint64_t g_bridge_user_edit_mtime = 0ULL;
static CdHostOptions g_host_opts;
static int ChaosLauncherWar(void){
    if (!g_host_opts.loaded_from_file || g_host_opts.chaos_intensity == CD_CHAOS_OFF) return 0;
    return g_host_opts.theater_preset == CD_THEATER_STANDARD ||
           g_host_opts.theater_preset == CD_THEATER_LEVEL12_ULTRAKILL ||
           g_host_opts.chaos_intensity == CD_CHAOS_TOTAL_WAR || g_host_opts.target_active_units > 0;
}
/* Retain peak squad size across deaths so a respawn cannot oscillate quotas. */
static int g_peak_players=1;
static int ChaosWarTier(void){return ChaosLauncherWar()?g_peak_players:0;}
static ChaosClock clock_state;
static ChaosTracker g_tracker;
static ChaosPendingWave g_pending;
static int g_native_breach_requested, g_native_breach_resident;
static ChaosEmSnapshot g_em_snap;
static struct { int tracked, untracked_due; uint32_t untracked; } g_recycle_cursor;
/* Observation cache identity only; increment on each successful capture, even at reused ages. */
static uint64_t g_em_capture_serial;
static ChaosSpawnQueue g_spawn_queue;
static ChaosOutpostDoorTable g_outpost_doors;
static ChaosUltrakillState g_ultrakill;
static D12NativeSlotState g_d12_slot;
/* Process lifetime: do not restart the bounded observer on mission transitions. */
static CdCapDiagnostic g_cap_diagnostic;
static int g_last_mission_live_diff = 0;
static float g_prune_accum_s = 0.0f;
static double g_normal_census_next_age = 0.0;
static int g_normal_uncertain[CHAOS_FACTIONS];
static int g_normal_migration_block;
static int g_normal_ownership_known;
static double g_normal_failed_constructor_age=-10000.0;
static int g_normal_population_dispatch = 0;

static unsigned state, landed, previous_role, previous_session_role;
static uint64_t previous_host_peer;
static volatile LONG stopped, g_resetting;
/* Game-thread events can nest inside a native request. Only the outer
 * update retires unsent work. A down is reversible, an end is not. */
static volatile LONG g_world_quiet, g_player_down, g_mission_closed, g_interrupted_tick;
static int g_inside_tick;
static HfFn_ChangeState g_change_state;
static volatile LONG g_changing_state, g_left_mission;
static uintptr_t g_paused_entity_manager, g_paused_mission;
static int ChaosWorkOpen(void)
{
    return !g_changing_state && !g_world_quiet && !g_player_down && !g_mission_closed && !g_interrupted_tick &&
           g_phase!=PHASE_ENDED && !stopped && !g_resetting;
}
static float options_poll, perception_poll;
static char bridge[2048], options[2048], stop_file[2048], status_text[192];
static unsigned long token;
static uint32_t g_prng_state = 0x9E3779B9u;

static int g_pins_checked = 0, g_pins_ok = 0, g_exe_pins_ok = 0;
static int g_native_faction = -1;
static int g_rosters_loaded[CHAOS_FACTIONS];
static ChaosRosterUnit g_rosters[CHAOS_FACTIONS][CHAOS_CURATED_PER_FACTION];
static uint64_t g_preload_pkgs[CHAOS_FACTIONS][CHAOS_MAX_PRELOAD_PKGS];
static int g_preload_count[CHAOS_FACTIONS];
static int g_preload_requested[CHAOS_FACTIONS][CHAOS_MAX_PRELOAD_PKGS];
static int g_preload_built[CHAOS_FACTIONS];
static int g_faction_resident[CHAOS_FACTIONS];
static int g_preload_ready_logged[CHAOS_FACTIONS];
static int g_preload_refmap_warned[CHAOS_FACTIONS];
static int g_bot_smoke_requested = 0;
static int g_bot_smoke_resident = 0;
static float g_preload_mission_time = 0.0f;
static float g_preload_tokens = 0.0f;
static float g_preload_faction_wait[CHAOS_FACTIONS];
static int g_preload_deferred_logged = 0;

static uint32_t g_last_faction_masks[CHAOS_FACTIONS];
static uint32_t g_last_player_mask = 0;
static unsigned g_perception_narrowed_total = 0;
static uint32_t g_last_active_perceivers = 0u;
static int ChaosEnemyFamilyEx(uint64_t resource);

typedef struct ChaosPeerSync {
    uint64_t peer;
    uint8_t resident_mask;
    uint8_t hello_seen;
    uint8_t in_mission;
    uint8_t active;
    double joined_age;
    double mission_entered_age;
    double last_seen_age;
} ChaosPeerSync;

static ChaosPeerSync g_peer_sync[CHAOS_MAX_PEERS];
static uint32_t g_mission_epoch = 1u;
static uint32_t g_ground_sequence;
static uint32_t g_last_sent_status_epoch;
static ChaosSharedState g_last_adopted_state;
static int g_floor_dispatch, g_extraction;
static uint32_t g_tracked_facilities[32];
static uint8_t g_tracked_facility_strikes[32];
static uint32_t g_tracked_facility_count;
static double g_facility_poll_age;
static double g_last_capital_takedown_age = -1000.0;
static int g_extraction_takedown_fired;
static int g_escalation_takedown_fired;
static int g_air_wing_radio_fired;
static int g_takedown_bridge_dirty;
static uint64_t g_local_radio_opts_mtime;
static uint32_t g_local_radio_opts_size;
static uint32_t g_em_snap_local_spawns;
static void ChaosSyncRemoteTakedownMissionAge(void)
{
    ChaosTacticalRadioObserveMissionAge(clock_state.age);
    LONGLONG rem_ms = InterlockedExchange64(&g_tac_remote_takedown_age_ms, -1LL);
    if (rem_ms >= 0LL) {
        double rem_age = (double)rem_ms / 1000.0;
        if (rem_age > g_last_capital_takedown_age) g_last_capital_takedown_age = rem_age;
    }
    if (InterlockedCompareExchange(&g_tac_remote_takedown_need_age, 0L, 1L) == 1L ||
        (g_capital_takedown_seq > 0u && g_last_capital_takedown_age < 0.0)) {
        g_last_capital_takedown_age = (isfinite(clock_state.age) && clock_state.age >= 0.0) ? clock_state.age : 0.0;
    }
}
static void ChaosStampPassenger(ChaosSpawnJob* job)
{
    job->owner_epoch = g_mission_epoch;
    if (++g_ground_sequence == 0u) ++g_ground_sequence;
    job->passenger_id = g_ground_sequence;
    job->combat_floor = (uint8_t)(g_floor_dispatch != 0);
}
static uint32_t g_wave_seq = 0u;
static uint8_t g_last_sent_resident_mask = 0xFFu;
static uint8_t g_last_sent_in_mission = 0xFFu;
static ULONGLONG g_next_client_status_ms;
static int g_message_subscribed;
static float g_share_poll = 0.0f;
static int g_shared_dirty = 0;
static int g_shared_applied = 0;
static double g_last_foreign_spawn_age = -1000.0;
static int g_last_foreign_faction = -1;
static float g_preload_watchdog_s = 0.0f;
static float g_straggler_recycle_s = 0.0f;
static float g_last_wave_anchor[3] = {0.0f, 0.0f, 0.0f};
static int g_has_last_wave_anchor = 0;
static uint64_t g_chaos_owned_pkgs[CHAOS_MAX_OWNED_PKGS];
static uint8_t g_chaos_owned_pkg_evicted[CHAOS_MAX_OWNED_PKGS];
static uint32_t g_chaos_owned_pkg_count = 0u;
/* A retained claim belongs to the package system that received the request. */
static uintptr_t g_chaos_owned_pkg_system;
static unsigned g_ship_release_retries;
static float g_ship_release_delay;
/* Bounded game-thread scratch for the largest validated table. Nested
 * calls invalidate the snapshot, which callers refresh after dispatch. */
static uint8_t s_refmap_scan_buf[65536u * 16u];

enum {
    CHAOS_SORTIE_NONE        = 0,
    CHAOS_SORTIE_ARC170      = 1,
    CHAOS_SORTIE_YWING       = 2,
    CHAOS_SORTIE_VULTURE     = 3,
    CHAOS_SORTIE_TIE_FIGHTER = 4,
    CHAOS_SORTIE_TIE_BOMBER  = 5
};

#define CHAOS_SORTIE_RING_CAP 8
#define CHAOS_PILLAR_RING_CAP 8
#define CHAOS_SORTIE_LUA_LATENCY_S 0.06f  /* menu_bridge.lua polls every 6 frames (~0.05 s) before spawning */
#define CHAOS_SORTIE_FIRE_START_U  0.42f  /* open fire at u=0.42..0.55 so payloads bracket target_pos around u=0.48..0.52 after ~2.0s telegraph */
#define CHAOS_ORBITAL_TELEGRAPH_LEAD_S 2.50f

typedef struct ChaosAirSortieCmd {
    uint32_t seq;
    int kind;
    float p0[3];
    float pm[3];
    float p1[3];
    float dur_s;
} ChaosAirSortieCmd;

typedef struct ChaosPillarCmd {
    uint32_t seq;
    int is_friendly;
    float pos[3];
    float dur_s;
} ChaosPillarCmd;

typedef struct ChaosPillarRingState {
    int count;
    ChaosPillarCmd ring[CHAOS_PILLAR_RING_CAP];
} ChaosPillarRingState;

typedef struct ChaosAirRunState {
    int eagle_pkg_requested;
    int eagle_pkg_resident;
    int gunship_pkg_requested;
    int gunship_pkg_resident;
    float friendly_cd_s;
    float enemy_cd_s;
    float gunship_cd_s;
    uint32_t gunship_entities[CHAOS_MAX_CONCURRENT_GUNSHIPS];
    uint32_t gunship_net_ids[CHAOS_MAX_CONCURRENT_GUNSHIPS];
    float gunship_net_ttl_s[CHAOS_MAX_CONCURRENT_GUNSHIPS];
    int gunship_replica_only;
    int strafe_burst_rem;
    int strafe_is_friendly;
    int strafe_kind;
    int strafe_profile;
    unsigned strafe_run_id, marker_serial, strafe_seq, warning_serial;
    unsigned pass_requested, pass_waiting, pass_refused, pass_exhausted, pass_queued, pass_done;
    uint64_t strafe_started;
    int strafe_wait_logged;
    float strafe_step_cd_s;
    float strafe_age_s;
    float strafe_start[3];
    float strafe_dir[2];
    float strafe_p0[3];
    float strafe_pm[3];
    float strafe_p1[3];
    float strafe_dur_s;
    int strafe_step_idx;
    int sortie_ring_count;
    ChaosAirSortieCmd sortie_ring[CHAOS_SORTIE_RING_CAP];
} ChaosAirRunState;

typedef struct ChaosSkyboxShipOrigin {
    float pos[3];
    char kind[24];
    unsigned generation,id;
} ChaosSkyboxShipOrigin;

typedef struct ChaosOrbitalSalvoRound {
    int active;
    uint32_t pulse;
    unsigned generation,hull_id;
    char hull_kind[24];
    int is_friendly;
    uint32_t explosion_type;
    float fire_delay_s;
    ULONGLONG pulse_until;
    float origin[3];
    float impact[3];
} ChaosOrbitalSalvoRound;

typedef struct ChaosSkyboxOrbitalState {
    float cooldown_s;
    int next_side_friendly;
    uint64_t file_mtime, after_reset;
    int live_friendly_count;
    int live_enemy_count;
    ChaosSkyboxShipOrigin live_friendly[CHAOS_MAX_SKYBOX_ORIGINS];
    ChaosSkyboxShipOrigin live_enemy[CHAOS_MAX_SKYBOX_ORIGINS];
    ChaosOrbitalSalvoRound rounds[CHAOS_MAX_ORBITAL_ROUNDS];
} ChaosSkyboxOrbitalState;

typedef struct ChaosSpawnLogAgg {
    uint32_t window_total;
    uint32_t window_wave;
    uint32_t window_late;
    uint32_t by_faction[CHAOS_FACTIONS];
    float accum_s;
} ChaosSpawnLogAgg;

/* One bounded set of unsent slots. No package handles, actor pointers or
 * accepted requests survive a tick. Each retry uses current hull geometry. */
typedef struct ChaosAttePending {
    uint32_t epoch, hull, tracked;
    unsigned mask, attempts, counted;
    ULONGLONG started;
    float target[3], clearance, elapsed, delay;
} ChaosAttePending;

typedef struct ChaosAtteWalkerState {
    ChaosAttePending pending;
    int pkg_requested;
    int pkg_resident;
    int active;
    uint32_t entity;
    float pos[3];
    float heading_rad;
    float fire_cd_s;
    float redeploy_cd_s;
    float spawn_retry_s;
} ChaosAtteWalkerState;

static ChaosAirRunState g_air_runs;
static ChaosSkyboxOrbitalState g_skybox_orbitals;
static uint32_t g_orbit_pulse;
static int g_hull_feed; /* 1 = native Venator fallback, 2 = Imperial */
static ChaosSpawnLogAgg g_spawn_log_agg;
static ChaosAtteWalkerState g_atte;
static int g_atte_servicing;
static char skybox_origins_path[2048];
static char air_sorties_path[2048], air_receipt_path[2048];
static uint32_t g_air_sortie_seq = 0u;
static ChaosPillarRingState g_pillar_ring;
static int g_air_sorties_file_dirty = 0;
static unsigned g_air_cancel_retries, g_air_clear_retries;
static float g_recent_frame_dt = 0.016f;
static float g_client_aux_time_s = 0.0f;
static int g_client_host_empire_mode = -1;
static int g_spawning_gunship_slot = -1;
static uint64_t g_vulture_entity_id = CHAOS_ENTITY_ENEMY_VULTURE;
#if defined(__GNUC__) || defined(__clang__)
static uint8_t s_atte_spawn_ctx[0x8A0] __attribute__((aligned(16)));
static uint8_t s_atte_spawn_creation[0x58] __attribute__((aligned(8)));
#else
static __declspec(align(16)) uint8_t s_atte_spawn_ctx[0x8A0];
static __declspec(align(8)) uint8_t s_atte_spawn_creation[0x58];
#endif

static int ChaosOwnsPkg(uint64_t pkg_id)
{
    if (!pkg_id) return 0;
    for (uint32_t i = 0; i < g_chaos_owned_pkg_count; i++) {
        if (g_chaos_owned_pkgs[i] == pkg_id) return 1;
    }
    return 0;
}

/* Reserve release bookkeeping before taking a reference. A partial previous
 * teardown can leave the table full even when a new mission needs few packages. */
static int ChaosRecordOwnedPkg(uint64_t pkg_id)
{
    if (g_ship_release_retries && g_chaos_owned_pkg_count) return 0;
    if (!pkg_id || pkg_id == UINT64_MAX) return 0;
    if (ChaosOwnsPkg(pkg_id)) return 1;
    if (g_chaos_owned_pkg_count >= CHAOS_MAX_OWNED_PKGS) return 0;
    g_chaos_owned_pkg_evicted[g_chaos_owned_pkg_count] = 0u;
    g_chaos_owned_pkgs[g_chaos_owned_pkg_count++] = pkg_id;
    return 1;
}

static int ChaosOwnedPkgEvicted(uint64_t pkg_id)
{
    if (!pkg_id) return 0;
    for (uint32_t i = 0; i < g_chaos_owned_pkg_count; i++) {
        if (g_chaos_owned_pkgs[i] == pkg_id) return g_chaos_owned_pkg_evicted[i] != 0u;
    }
    return 0;
}

static void ChaosSetOwnedPkgEvicted(uint64_t pkg_id, uint8_t evicted)
{
    if (!pkg_id) return;
    for (uint32_t i = 0; i < g_chaos_owned_pkg_count; i++) {
        if (g_chaos_owned_pkgs[i] == pkg_id) {
            g_chaos_owned_pkg_evicted[i] = evicted;
            return;
        }
    }
}

/* Optional unit-test overrides cleanly compiled out for shipping DLL */
#ifdef CHAOS_UNIT_TEST
typedef struct ChaosNativeMock {
    uintptr_t game_base;
    size_t game_size;
    uintptr_t exe_base;
    size_t exe_size;
    void* (*spawn_roster_row)(void* dir, const void* row, const float pos[3], uint32_t kind, uint32_t flags,
                              const float target_pos[3], const float* quat4, const void* extra, float delay, uint32_t z);
    uint8_t (*has_headroom)(void* dir, uint32_t kind, uint8_t bypass);
    void (*spawn_transport)(void* em, uint32_t eid, const uint32_t* roles, uint32_t count, const float pos[3],
                            float spacing, const float drop_pos[3], const float target_pos[3], uint64_t ship);
    float* (*project_anchor)(void* em, float out[3], const float in[3], int radius);
    void (*particle_fx)(void* q, uint64_t res, const float pos[3], uint32_t fx, uint32_t se, uint32_t oe, uint64_t cr, uint32_t te);
    void (*breach_burst)(void* q, const float pos[3], uint32_t fx, uint32_t se, uint32_t oe, uint64_t z, uint32_t te);
    const uint8_t* (*lookup_entity_pkgs)(uint64_t entity_hash);
    void (*pkg_request)(void* sys, const uint64_t* ids, uint32_t count);
    void (*pkg_release)(void* sys, const uint64_t* ids, uint32_t count);
    uint8_t (*pkgs_idle)(void* unused);
    int (*alive_override)(uint32_t entity);
    void (*remove_entity)(void* em_root, uint32_t entity);
    uint32_t* (*request_entity_spawn)(uint32_t* out_entity, uint64_t resource, void* creation);
    int (*activate_beacon_override)(uint32_t stratagem_type, const float pos[3]);
} ChaosNativeMock;
static ChaosNativeMock g_mock;
#endif

/* ---- Safe Memory & Utility Helpers ----------------------------------------------------------------------------- */

static int PtrValid(uintptr_t at)
{
    return at >= 0x10000u && at < 0x800000000000ull;
}

static int ReadMem(uintptr_t at, void* out, size_t size)
{
    if (!hf || !hf->read || !PtrValid(at) || size > 0x800000000000ull - at) return 0;
    return hf->read(at, out, size) == 0;
}

static int ReadPtr(uintptr_t at, uintptr_t* out)
{
    uint64_t v = 0;
    if (!ReadMem(at, &v, sizeof v) || v < 0x10000ull || (v >> 32) > 0x7FFFull) return 0;
    *out = (uintptr_t)v;
    return 1;
}

static uint32_t ReadU32(uintptr_t at, uint32_t fallback)
{
    uint32_t v = fallback;
    ReadMem(at, &v, sizeof v);
    return v;
}

static int WriteU32(uintptr_t at, uint32_t val)
{
    if (!hf || !hf->write || !PtrValid(at)) return 0;
    return hf->write(at, &val, sizeof val) == 0;
}

static int ChaosWriteDataU32(uintptr_t at, uint32_t val)
{
#ifdef CHAOS_UNIT_TEST
    return WriteU32(at, val);
#else
    if (!PtrValid(at)) return 0;
    static uintptr_t s_rw_base = 0, s_rw_end = 0;
    if (at >= s_rw_base && at + sizeof(uint32_t) <= s_rw_end) {
        *(volatile uint32_t*)at = val;
        return 1;
    }
    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery((const void*)at, &mbi, sizeof mbi) == sizeof mbi &&
        mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && mbi.Protect == PAGE_READWRITE) {
        uintptr_t base = (uintptr_t)mbi.BaseAddress;
        uintptr_t end = base + (uintptr_t)mbi.RegionSize;
        if (at >= base && at + sizeof(uint32_t) <= end) {
            s_rw_base = base;
            s_rw_end = end;
            *(volatile uint32_t*)at = val;
            return 1;
        }
    }
    return WriteU32(at, val);
#endif
}

static int WriteU64(uintptr_t at, uint64_t val)
{
    if (!hf || !hf->write || !PtrValid(at)) return 0;
    return hf->write(at, &val, sizeof val) == 0;
}

static void SetStatusOnce(const char* text)
{
    if (!hf || !hf->set_status || !text) return;
    if (strcmp(status_text, text) != 0) {
        snprintf(status_text, sizeof status_text, "%s", text);
        hf->set_status(self, status_text);
    }
}

static uint32_t NextRand(void)
{
    uint32_t x = g_prng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_prng_state = x ? x : 0x6D2B79F5u;
    return g_prng_state;
}

static uintptr_t GameBase(size_t* size_out)
{
#ifdef CHAOS_UNIT_TEST
    if (g_mock.game_base) {
        if (size_out) *size_out = g_mock.game_size;
        return g_mock.game_base;
    }
#endif
    return (hf && hf->module_base) ? hf->module_base("game.dll", size_out) : 0;
}

static uintptr_t ExeBase(size_t* size_out)
{
#ifdef CHAOS_UNIT_TEST
    if (g_mock.exe_base) {
        if (size_out) *size_out = g_mock.exe_size;
        return g_mock.exe_base;
    }
#endif
    return (hf && hf->module_base) ? hf->module_base("helldivers2.exe", size_out) : 0;
}

static int HashLookupU32(const uint8_t h[20], uint32_t key, uint32_t* val_out)
{
    uint64_t buckets = 0;
    uint32_t cap = 0, empty = 0, mult = 0;
    if (!key) return 0;
    memcpy(&buckets, h, 8);
    memcpy(&cap, h + 8, 4);
    memcpy(&empty, h + 12, 4);
    memcpy(&mult, h + 16, 4);
    if (buckets < 0x10000ull || cap == 0 || cap > 1048576u) return 0;
    uint32_t start = key * mult;
    uint32_t limit = cap < 4096u ? cap : 4096u;
    for (uint32_t i = 0; i < limit; i++) {
        uint32_t pair[2];
        uintptr_t slot_addr = (uintptr_t)(buckets + (uint64_t)((start + i) % cap) * 8u);
        if (!ReadMem(slot_addr, pair, sizeof pair)) return 0;
        if (pair[0] == key) {
            if (pair[1] == 0xFFFFFFFFu) return 0;
            *val_out = pair[1];
            return 1;
        }
        if (pair[0] == empty) return 0;
    }
    return 0;
}

static int HashFindU32(uintptr_t header, uint32_t key, uint32_t* val_out)
{
    uint8_t h[20];
    return ReadMem(header,h,sizeof h) && HashLookupU32(h,key,val_out);
}
static int ReadyPhase(void);
/* SelectRosterIndex uses a one-byte displacement at game+95321B+5. HF moves
 * the 11-level array to +2c. Vanilla has ten floats at +30. The D12
 * difficulty row deliberately uses tech 11, never a twelfth float. */
static unsigned ChaosWeightOffset(uintptr_t gb,int tech)
{
    uint8_t disp=0;
    if (tech<1 || tech>12 || !gb || !ReadMem(gb+0x95321Bu+5u,&disp,sizeof disp)) return 0;
    if (disp==0x2Cu) return disp+4u*(unsigned)(tech>11?10:tech-1);
    if (disp==0x30u) return disp+4u*(unsigned)(tech>10?9:tech-1);
    return 0;
}

static int ChaosLiveRole(uintptr_t address,unsigned offset,uint64_t unit,uint32_t role)
{
    uint8_t row[CHAOS_ROSTER_ROW_STRIDE];
    uint32_t current;
    uint64_t resource;
    float weight;
    if (!unit || !offset || offset>0x54u || !ReadMem(address,row,sizeof row)) return 0;
    memcpy(&current,row,4); memcpy(&resource,row+8,8); memcpy(&weight,row+offset,4);
    if (!current || current==UINT32_MAX || (role && current!=role) || resource!=unit ||
        !isfinite(weight) || weight<=0.f) return 0;
    /* No positive role draw can be promised from a conditional row
     * without knowledge of the director's active/excluded tags. */
    for (unsigned i=0x58;i<0x78;++i) if (row[i]) return 0;
    return 1;
}

#include "chaos_carbon_abi.h"
#include "chaos_wound_pool_guard.h"
#include "chaos_enemy_cache_guard.h"

/* ---- Fail-Closed Pin Verification ------------------------------------------------------------------------------ */

static int ProveChaosRuntime(void)
{
    if (g_pins_checked) return g_pins_ok;
    size_t gsize = 0;
    uintptr_t gbase = GameBase(&gsize);
    if (!gbase || gsize < 0x3485000u || !hf || hf->size < offsetof(HfApi, read_code) + sizeof hf->read_code || !hf->read_code)
        return 0;

    uint32_t bad_rva = 0;
    const char* bad_name = NULL;
    g_pins_ok = ChaosVerifyCodePins(hf->read_code, gbase, gsize, &bad_rva, &bad_name);
    g_pins_checked = 1;
    if (!g_pins_ok) {
        hf->log(self, "CHAOS_PINS: ok=0 failed_rva=0x%X name=%s; native calls disabled",
                bad_rva, bad_name ? bad_name : "unknown");
        SetStatusOnce("Chaos offline: native code pin mismatch");
        return 0;
    }

    size_t esize = 0;
    uintptr_t ebase = ExeBase(&esize);
    if (ebase && esize >= CHAOS_EXE_ENTITIES_RVA + 0x100u) {
        uint8_t b1[32], b2[32];
        if (hf->read_code(ebase + CHAOS_EXE_PKG_HAS_LOADED_RVA, b1, sizeof b1) == 0 &&
            memcmp(b1, kExeHasLoadedPin, sizeof b1) == 0 &&
            hf->read_code(ebase + CHAOS_EXE_PKG_FIND_RVA, b2, sizeof b2) == 0 &&
            memcmp(b2, kExeFindPin, sizeof b2) == 0) {
            g_exe_pins_ok = 1;
        }
    }

    hf->log(self, "CHAOS_PINS: ok=1 verified=%u exe_pkg_pins=%d", (unsigned)CPIN_COUNT, g_exe_pins_ok);
    return g_pins_ok;
}

/* ---- Native Function Bridges ----------------------------------------------------------------------------------- */

static const uint8_t* CallLookupEntityPkgs(uintptr_t gbase, uint64_t entity_hash)
{
    if(!ChaosWorkOpen())return NULL;
#ifdef CHAOS_UNIT_TEST
    if (g_mock.lookup_entity_pkgs) return g_mock.lookup_entity_pkgs(entity_hash);
#endif
    typedef const uint8_t* (*Fn)(uint64_t);
    return ((Fn)(gbase + kChaosCodePins[CPIN_LOOKUP_ENTITY_PKGS].rva))(entity_hash);
}

static void CallPkgRequest(uintptr_t gbase, void* sys, const uint64_t* ids, uint32_t count)
{
#ifdef CHAOS_UNIT_TEST
    if (g_mock.pkg_request) { g_mock.pkg_request(sys, ids, count); return; }
#endif
    typedef void (*Fn)(void*, const uint64_t*, uint32_t);
    ((Fn)(gbase + kChaosCodePins[CPIN_PKG_REQUEST].rva))(sys, ids, count);
}

/* Game thread only. A synchronous mission end can arrive inside a
 * package request, before or after its reference is actually acquired.
 * Quiesce immediately but do not tear down the in-flight ledger entry
 * until the request returns. No new references on the retired stack. */
static void CompleteMissionEndLocked(void);
static int package_request_active, package_end_pending;
static int ChaosStreamCurrent(uint32_t epoch)
{
    return epoch==g_mission_epoch && ChaosWorkOpen();
}
static int ChaosRequestMissionPackage(uintptr_t gbase, uintptr_t system, uint64_t id)
{
    const uint32_t epoch=g_mission_epoch;
    /* Reserve before the native call so a nested end cannot lose this +1.
     * Duplicate submissions must never take a second unrecorded reference. */
    if (!ChaosWorkOpen() || !system || package_request_active || g_ship_release_retries ||
        (g_chaos_owned_pkg_count && system!=g_chaos_owned_pkg_system)) return 0;
    if (ChaosOwnsPkg(id)) return 1;
    if (!ChaosRecordOwnedPkg(id)) return 0;
    g_chaos_owned_pkg_system=system;
    package_request_active=1;
    CallPkgRequest(gbase,(void*)system,&id,1u);
    package_request_active=0;
    if (package_end_pending) {
        package_end_pending=0;
        CompleteMissionEndLocked();
        return 0;
    }
    return ChaosStreamCurrent(epoch);
}

static void CallPkgRelease(uintptr_t gbase, void* sys, const uint64_t* ids, uint32_t count)
{
#ifdef CHAOS_UNIT_TEST
    if (g_mock.pkg_release) { g_mock.pkg_release(sys, ids, count); return; }
#endif
    typedef void (*Fn)(void*, const uint64_t*, uint32_t);
    ((Fn)(gbase + kChaosCodePins[CPIN_PKG_RELEASE].rva))(sys, ids, count);
}

/* The watchdog may re-arm a confirmed eviction only through the engine.
 * Retire our old claim before a nested end can drain it a second time. */
static int ChaosDropEvictedClaim(uintptr_t gbase, uintptr_t system, uint64_t id, int held)
{
    uint32_t epoch=g_mission_epoch;
    if (!ChaosWorkOpen() || package_request_active || g_ship_release_retries ||
        system!=g_chaos_owned_pkg_system) return 0;
    for (uint32_t i=0;i<g_chaos_owned_pkg_count;++i) {
        if (g_chaos_owned_pkgs[i]!=id) continue;
        uint32_t last=--g_chaos_owned_pkg_count;
        g_chaos_owned_pkgs[i]=g_chaos_owned_pkgs[last];
        g_chaos_owned_pkg_evicted[i]=g_chaos_owned_pkg_evicted[last];
        g_chaos_owned_pkgs[last]=0;
        g_chaos_owned_pkg_evicted[last]=0;
        if (!held) return 1;
        package_request_active=1;
        CallPkgRelease(gbase,(void*)system,&id,1u);
        package_request_active=0;
        if (package_end_pending) {
            package_end_pending=0;
            CompleteMissionEndLocked();
            return 0;
        }
        return ChaosStreamCurrent(epoch);
    }
    return 0;
}

static void CallRemoveEntity(uintptr_t gbase, void* em_root, uint32_t entity)
{
    if (g_phase==PHASE_ENDED || g_changing_state || g_mission_closed || g_world_quiet || g_player_down || g_interrupted_tick) return;
#ifdef CHAOS_UNIT_TEST
    if (g_mock.remove_entity) { g_mock.remove_entity(em_root, entity); return; }
#endif
    typedef void (*Fn)(void*, uint32_t);
    ((Fn)(gbase + kChaosCodePins[CPIN_REMOVE_ENTITY].rva))(em_root, entity);
}

static uint32_t* CallRequestEntitySpawn(uintptr_t gbase, uint32_t* out_entity, uint64_t resource, void* creation)
{
    if(!ChaosWorkOpen())return NULL;
#ifdef CHAOS_UNIT_TEST
    if (g_mock.request_entity_spawn) return g_mock.request_entity_spawn(out_entity, resource, creation);
#endif
    typedef uint32_t* (*Fn)(uint32_t*, uint64_t, void*);
    return ((Fn)(gbase + kChaosCodePins[CPIN_REQUEST_ENTITY_SPAWN].rva))(out_entity, resource, creation);
}

static int CallPkgsIdle(uintptr_t gbase)
{
    if(!ChaosWorkOpen())return 0;
#ifdef CHAOS_UNIT_TEST
    if (g_mock.pkgs_idle) return (int)g_mock.pkgs_idle(NULL);
#endif
    typedef uint8_t (*Fn)(void*);
    return (int)(((Fn)(gbase + kChaosCodePins[CPIN_PKGS_IDLE].rva))(NULL));
}

static int CallHasHeadroom(uintptr_t gbase, void* director, uint32_t kind, uint8_t bypass)
{
    if(!ChaosWorkOpen())return 0;
#ifdef CHAOS_UNIT_TEST
    if (g_mock.has_headroom) return (int)g_mock.has_headroom(director, kind, bypass);
#endif
    typedef uint8_t (*Fn)(void*, uint32_t, uint8_t);
    return (int)(((Fn)(gbase + kChaosCodePins[CPIN_HAS_HEADROOM].rva))(director, kind, bypass));
}

static float* CallProjectAnchor(uintptr_t gbase, void* em, float out_pos[3], const float in_pos[3])
{
    if(!ChaosWorkOpen()){memset(out_pos,0,3*sizeof(float));return NULL;}
#ifdef CHAOS_UNIT_TEST
    if (g_mock.project_anchor) return g_mock.project_anchor(em, out_pos, in_pos, 5);
#endif
    typedef float* (*Fn)(void*, float*, const float*, int);
    return ((Fn)(gbase + kChaosCodePins[CPIN_PROJECT_ANCHOR].rva))(em, out_pos, in_pos, 5);
}

static void CallSpawnTransport(uintptr_t gbase, void* em, uint32_t eid, const uint32_t* roles,
                               uint32_t count, const float pos[3], float spacing,
                               const float drop_pos[3], const float target_pos[3], uint64_t ship)
{
    if(!ChaosWorkOpen())return;
#ifdef CHAOS_UNIT_TEST
    if (g_mock.spawn_transport) {
        g_mock.spawn_transport(em, eid, roles, count, pos, spacing, drop_pos, target_pos, ship);
        return;
    }
#endif
    typedef void (*Fn)(void*, uint32_t, const uint32_t*, uint32_t, const float*, float,
                       const float*, const float*, uint64_t);
    ((Fn)(gbase + kChaosCodePins[CPIN_SPAWN_TRANSPORT].rva))(em, eid, roles, count, pos, spacing,
                                                              drop_pos, target_pos, ship);
}

/* Build 25480438 SpawnRosterRow searches 512 records at director+0x6c0,
 * stride 24, occupied byte +0x12. If all are occupied it leaves r13=NULL,
 * then writes through it at +0x953e44. HasHeadroom checks a DIFFERENT pool;
 * live EM/perception counts also exclude delayed or retiring roster records.
 * Keep 32 records for native bursts and recheck before every native call. */
#define CHAOS_DIRECTOR_ROSTER_OFFSET 0x6c0u
#define CHAOS_DIRECTOR_ROSTER_CAP 512u
#define CHAOS_DIRECTOR_ROSTER_STRIDE 24u
#define CHAOS_DIRECTOR_ROSTER_RESERVE 32u
static int ChaosDirectorRosterFreeSlots(uintptr_t director)
{
    uint8_t rows[CHAOS_DIRECTOR_ROSTER_CAP * CHAOS_DIRECTOR_ROSTER_STRIDE];
    if (!director || !ReadMem(director + CHAOS_DIRECTOR_ROSTER_OFFSET, rows, sizeof rows)) return -1;
    int free_slots = 0;
    for (unsigned i = 0; i < CHAOS_DIRECTOR_ROSTER_CAP; ++i)
        if (!rows[i * CHAOS_DIRECTOR_ROSTER_STRIDE + 0x12u]) ++free_slots;
    return free_slots;
}

static void* CallSpawnRosterRowTracked(uintptr_t gbase, void* director, const void* row, const float pos[3],
                                uint32_t kind, uint32_t flags, const float target_pos[3], float delay_s, int* entered)
{
    *entered=0;
    if (!gbase || !director || !row || !pos || !ChaosWorkOpen() ||
        ChaosDirectorRosterFreeSlots((uintptr_t)director)<=(int)CHAOS_DIRECTOR_ROSTER_RESERVE) return NULL;
    if(g_d12_owned_ever && !D12OwnedScope(gbase) && !D12CarryCallHeadroom(gbase,(uintptr_t)director,1u))return NULL;
    if(!ChaosWorkOpen())return NULL;
    *entered=1;
#ifdef CHAOS_UNIT_TEST
    if (g_mock.spawn_roster_row)
        return g_mock.spawn_roster_row(director, row, pos, kind, flags, target_pos, NULL, NULL, delay_s, 0u);
#endif
    typedef void* (*Fn)(void*, const void*, const float*, uint32_t, uint32_t, const float*,
                        const float*, const void*, float, uint32_t);
    return ((Fn)(gbase + kChaosCodePins[CPIN_SPAWN_ROSTER_ROW].rva))(director, row, pos, kind, flags,
                                                                     target_pos, NULL, NULL, delay_s, 0u);
}

#ifdef CHAOS_UNIT_TEST
static void* CallSpawnRosterRow(uintptr_t gbase, void* director, const void* row, const float pos[3],
                                uint32_t kind, uint32_t flags, const float target_pos[3], float delay_s)
{
    int entered;return CallSpawnRosterRowTracked(gbase,director,row,pos,kind,flags,target_pos,delay_s,&entered);
}
#endif

static void CallTriggerParticleFx(uintptr_t gbase, void* exp_queue, const float pos[3],
                                  uint32_t fx_id, uint32_t invalid_ent)
{
    if(!ChaosWorkOpen())return;
#ifdef CHAOS_UNIT_TEST
    if (g_mock.particle_fx) {
        g_mock.particle_fx(exp_queue, 0ULL, pos, fx_id, invalid_ent, invalid_ent, 0ULL, invalid_ent);
        return;
    }
#endif
    typedef void (*Fn)(void*, uint64_t, const float*, uint32_t, uint32_t, uint32_t, uint64_t, uint32_t);
    ((Fn)(gbase + kChaosCodePins[CPIN_PARTICLE_FX].rva))(exp_queue, 0ULL, pos, fx_id,
                                                         invalid_ent, invalid_ent, 0ULL, invalid_ent);
}

static void CallTriggerBreachBurst(uintptr_t gbase, void* exp_queue, const float pos[3],
                                   uint32_t fx_id, uint32_t invalid_ent)
{
    if(!ChaosWorkOpen())return;
#ifdef CHAOS_UNIT_TEST
    if (g_mock.breach_burst) {
        g_mock.breach_burst(exp_queue, pos, fx_id, invalid_ent, invalid_ent, 0ULL, invalid_ent);
        return;
    }
#endif
    typedef void (*Fn)(void*, const float*, uint32_t, uint32_t, uint32_t, uint64_t, uint32_t);
    ((Fn)(gbase + kChaosCodePins[CPIN_BREACH_BURST].rva))(exp_queue, pos, fx_id,
                                                          invalid_ent, invalid_ent, 0ULL, invalid_ent);
}

/* ---- World State: Entity Liveness, Players, Director, Package Residency ---------------------------------------- */

typedef struct ChaosBulkAliveCtx {
    uintptr_t ebase;
    size_t esize;
    uintptr_t gbase;
    size_t gsize;
    uint32_t ent_size;
    int gens_ok;
    uintptr_t hm;
    uintptr_t hm_records;
    uint32_t hm_cap;
    int hm_ok;
    uint8_t health_header[20];
    uint8_t gens[65536];
} ChaosBulkAliveCtx;

static ChaosBulkAliveCtx g_alive_ctx;

static void ChaosPrepareAliveBatch(uintptr_t ebase, size_t esize, uintptr_t gbase, size_t gsize)
{
    g_alive_ctx.ebase = ebase;
    g_alive_ctx.esize = esize;
    g_alive_ctx.gbase = gbase;
    g_alive_ctx.gsize = gsize;
    g_alive_ctx.ent_size = 0u;
    g_alive_ctx.gens_ok = 0;
    g_alive_ctx.hm_ok = 0;
#ifdef CHAOS_UNIT_TEST
    if (g_mock.alive_override) return;
#endif
    uintptr_t ent_mgr = 0, gens = 0;
    uint32_t sz = 0;
    if (ebase && esize >= CHAOS_EXE_ENTITIES_RVA + 8u &&
        ReadPtr(ebase + CHAOS_EXE_ENTITIES_RVA, &ent_mgr) &&
        ReadMem(ent_mgr + 0x80u, &sz, sizeof sz) && sz > 0u &&
        ReadPtr(ent_mgr + 0x88u, &gens)) {
        uint32_t take = sz < (uint32_t)sizeof(g_alive_ctx.gens) ? sz : (uint32_t)sizeof(g_alive_ctx.gens);
        if (ReadMem(gens, g_alive_ctx.gens, take)) {
            g_alive_ctx.ent_size = sz;
            g_alive_ctx.gens_ok = 1;
        }
    }
    if (gbase && gsize >= CHAOS_HEALTH_RVA + 8u) {
        uintptr_t hm = 0, recs = 0;
        uint32_t hcap = 0;
        if (ReadPtr(gbase + CHAOS_HEALTH_RVA, &hm) &&
            ReadMem(hm + 0x1020u, &hcap, 4) && hcap > 0u &&
            ReadPtr(hm + 0x1058u, &recs)) {
            g_alive_ctx.hm = hm;
            g_alive_ctx.hm_records = recs;
            g_alive_ctx.hm_cap = hcap;
            g_alive_ctx.hm_ok = ReadMem(hm+0x1030u,g_alive_ctx.health_header,20);
        }
    }
}


#include "disappearance_telemetry.h"

/* A final tracker read may need to stage its result until all ownership
 * callbacks have returned. Ordinary prune/health callers still commit inline. */
typedef struct ChaosFinalHealth { uintptr_t generation; int32_t hp; uint32_t life; } ChaosFinalHealth;
static int ChaosReadEntityAlive(uint32_t entity, void* ctx, ChaosFinalHealth* final)
{
#ifdef CHAOS_UNIT_TEST
    if (g_mock.alive_override) return g_mock.alive_override(entity);
#endif
    if (!entity || entity == 0xFFFFFFFFu) { ChaosTracePrune(entity,"invalid_entity",0,0,0); return 0; }
    const ChaosBulkAliveCtx* b = (const ChaosBulkAliveCtx*)ctx;
    uint32_t index = entity & 0x3FFFFFu;
    uint8_t want_gen = (uint8_t)((entity >> 22) & 0xFFu);

    if (b && b->gens_ok && index < sizeof(b->gens)) {
        if (index >= b->ent_size || b->gens[index] != want_gen) { ChaosTracePrune(entity,"bulk_generation_mismatch",0,0,0); return 0; }
        if (b->hm_ok) {
            uint32_t hidx = 0;
            if (HashLookupU32(b->health_header,entity,&hidx) && hidx < b->hm_cap) {
                int32_t hp = 0;
                uint32_t life = 2;
                if (ReadMem(b->hm_records + (uintptr_t)hidx * 0x1B8u + 0x14u, &hp, 4) &&
                    ReadMem(b->hm_records + (uintptr_t)hidx * 0x1B8u + 0x19Cu, &life, 4)) {
                    CdAliasHealth(&g_owned_alias,entity,hp,life);
                    if (life >= 2u || hp <= 0) { ChaosTracePrune(entity,"health_not_alive",1,hp,life); return 0; }
                }
            }
        }
        return 1;
    }

    size_t esize = 0, gsize = 0;
    uintptr_t ebase = ExeBase(&esize);
    uintptr_t gbase = GameBase(&gsize);
    if (!ebase || esize < CHAOS_EXE_ENTITIES_RVA + 8u) { ChaosTracePrune(entity,"entity_manager_unqualified",0,0,0); return 0; }

    uintptr_t ent_mgr = 0, gens = 0;
    uint32_t size = 0;
    uint8_t gen = 0;
    if (!ReadPtr(ebase + CHAOS_EXE_ENTITIES_RVA, &ent_mgr) ||
        !ReadMem(ent_mgr + 0x80u, &size, sizeof size) || index >= size ||
        !ReadPtr(ent_mgr + 0x88u, &gens) ||
        !ReadMem(gens + index, &gen, sizeof gen) ||
        gen != want_gen) {
        ChaosTracePrune(entity,"generation_or_read_unqualified",0,0,0); return 0; }

    /* If entity has a HealthManager record, verify life < 2 and health > 0 */
    if (gbase && gsize >= CHAOS_HEALTH_RVA + 8u) {
        uintptr_t hm = 0, records = 0;
        uint32_t hidx = 0;
        if (ReadPtr(gbase + CHAOS_HEALTH_RVA, &hm) && HashFindU32(hm + 0x1030u, entity, &hidx) &&
            hidx < ReadU32(hm + 0x1020u, 0u) && ReadPtr(hm + 0x1058u, &records)) {
            int32_t hp = 0;
            uint32_t life = 2;
            if (ReadMem(records + (uintptr_t)hidx * 0x1B8u + 0x14u, &hp, 4) &&
                ReadMem(records + (uintptr_t)hidx * 0x1B8u + 0x19Cu, &life, 4)) {
                if (final) {
                    *final = (ChaosFinalHealth){gens + index, hp, life};
                    return hp > 0 && life < 2u;
                }
                CdAliasHealth(&g_owned_alias,entity,hp,life);
                    if (life >= 2u || hp <= 0) { ChaosTracePrune(entity,"health_not_alive",1,hp,life); return 0; }
            }
        }
    }
    return 1;
}

static int EntityAlive(uint32_t entity, void* ctx)
{
    return ChaosReadEntityAlive(entity,ctx,NULL);
}

/* Explicit autonomous payloads: no player-credit high-level API fallback. */
#include "autonomous_emitters.h"
/* CaCurrent also runs immediately before dispatch. Bind that check to the
 * explicit walker owner even if a package callback changes it mid-request. */
static int ChaosAtteCurrent(uint32_t hull, uint32_t epoch);
static uint32_t g_payload_walker, g_payload_walker_epoch;
static const ChaosOrbitalSalvoRound* g_payload_round;
static uint64_t ChaosPayloadEpoch(void)
{
    if(!ChaosWorkOpen() || (g_payload_round && !g_payload_round->active))return UINT64_MAX;
    if (g_payload_walker && !ChaosAtteCurrent(g_payload_walker,g_payload_walker_epoch)) return UINT64_MAX;
    return g_mission_epoch;
}
static int ChaosPayloadPackage(uint64_t id);
static CaPackageScope g_auto_packages = {.current_epoch=ChaosPayloadEpoch, .mission_package=ChaosPayloadPackage};
static CaSourceCache g_auto_sources[2];
/* An air readiness check must not consume the next search page for any
 * other service. The cache is only a hint. CaChooseSource verifies every
 * identity anew and never dispatches a projectile or loads a package. */
static CaSourceCache g_air_sources[2];
static unsigned g_auto_refused,g_auto_accepted;
static int ChaosAutoAllowed(uint32_t entity,uint64_t resource,int friendly,void* user)
{
    (void)user;
    if(friendly)return CaSeafResource(resource) ||
        (entity==g_atte.entity && resource==CHAOS_ENTITY_EXO49_ATTE);
    if(resource==CHAOS_ENTITY_GUNSHIP || resource==CHAOS_ENTITY_DROPSHIP)return 1;
    for(int i=0;i<CD_ALIAS_N;++i)
        if(resource==kCdAliasSpecs[i].base || (g_owned_alias.resources[i] && resource==g_owned_alias.resources[i]))return 1;
    return 0;
}
static int ChaosAirSourceReady(int friendly)
{
    int side=friendly?1:0;
    CaDiagnostic d;CaDiagnosticInit(&d);
    CaContext base={hf,self,EntityAlive,NULL,0,&d,NULL,0},selected={0};
    CaSourceCache* hint=&g_air_sources[side];
    if(!hint->entity && g_auto_sources[side].entity){
        hint->entity=g_auto_sources[side].entity;
        hint->resource=g_auto_sources[side].resource;
    }
    uint32_t entity=0;
    int ok=CaChooseSource(&base,hint,ChaosAutoAllowed,side,0,0,&selected,&entity);
    if(hf && hf->log && self)
        hf->log(self,"CHAOS_AIR_PREFLIGHT: epoch=%u friendly=%d ready=%d stage=%s last_candidate=%s emitter=%u resource=%016llx",
            g_mission_epoch,side,ok,d.stage,d.last_candidate,entity,selected.resource);
    return ok;
}
static int ChaosAutoPayload(int explosion,int friendly,uint32_t preferred,uint64_t resource,
                            uint32_t type,const float* position,const float* direction,const char* consumer)
{
    if(!ChaosWorkOpen())return 0;
    CaDiagnostic diagnostic;CaDiagnosticInit(&diagnostic);
    CaContext base={hf,self,EntityAlive,NULL,0,&diagnostic,&g_auto_packages,g_mission_epoch},selected={0};uint32_t entity=0;
    int rc=0;
    const unsigned flight_epoch=g_mission_epoch,flight_seq=g_air_runs.strafe_seq;
    int air=flight_seq && consumer &&
        (!strcmp(consumer,"air-strafe") || !strcmp(consumer,"friendly-air") || !strcmp(consumer,"enemy-air"));
    CaSourceCache* hint=air?&g_air_sources[friendly?1:0]:&g_auto_sources[friendly?1:0];
    const uint32_t previous_walker=g_payload_walker, previous_epoch=g_payload_walker_epoch;
    g_payload_walker_epoch=flight_epoch;
    g_payload_walker=(resource==CHAOS_ENTITY_EXO49_ATTE)?preferred:0;
    if((resource!=CHAOS_ENTITY_EXO49_ATTE || preferred) &&
       CaChooseSource(&base,hint,ChaosAutoAllowed,friendly,
                      preferred,resource,&selected,&entity))
        rc=explosion?CaExplosion(&selected,entity,friendly,type,position):
                     CaProjectile(&selected,entity,friendly,type,position,direction);
    g_payload_walker=previous_walker;
    g_payload_walker_epoch=previous_epoch;
    if(resource==CHAOS_ENTITY_EXO49_ATTE && (!ReadyPhase() || !ChaosStreamCurrent(flight_epoch)))return rc;
    if(air && flight_epoch==g_mission_epoch && flight_seq==g_air_runs.strafe_seq){
        if(rc==HF_ACT_REQUESTED) ++g_air_runs.pass_requested;
        else if(rc==HF_ACT_WAITING) ++g_air_runs.pass_waiting;
        else if(rc==HF_ACT_DONE) ++g_air_runs.pass_done;
        else if(rc==HF_ACT_QUEUED) ++g_air_runs.pass_queued;
        else {
            ++g_air_runs.pass_refused;
            if(diagnostic.stage && !strcmp(diagnostic.stage,"selection_candidates_exhausted"))
                ++g_air_runs.pass_exhausted;
        }
    }
    CaReport(&base,consumer,entity?entity:preferred,selected.resource?selected.resource:resource,friendly,rc,&g_auto_refused,&g_auto_accepted);
    return rc;
}

static int ChaosNonAliasFamily(uint64_t resource);

/* Classification depends only on the descriptor and resolved roster. Keep
 * first-match precedence for direct resources and their private aliases. */
static void ChaosCountSpecies(unsigned* counts, int f, uint64_t resource)
{
    for (int r = 0; r < CHAOS_CURATED_PER_FACTION; ++r) {
        if (g_rosters[f][r].valid && (g_rosters[f][r].entity_hash == resource ||
            (g_owned_alias.resources[r*3u+f] == resource &&
             g_rosters[f][r].entity_hash == kCdAliasBases[r*3u+f]))) {
            ++counts[r];
            break;
        }
    }
}

static void ChaosRefreshEmSnapshot(uintptr_t gbase, double now_age)
{
    if (g_em_snap.valid && (now_age - g_em_snap.captured_age) >= 0.0 && (now_age - g_em_snap.captured_age) < 0.20) {
        return;
    }
    uintptr_t em = 0;
    if (!gbase || !ReadPtr(gbase + CHAOS_ENTITIES_RVA, &em)) {
        g_em_snap.valid = 0;
        return;
    }
    uint32_t inv = ReadU32(gbase + UK_INVALID_ENTITY_RVA, 0xFFFFFFFFu);
    CdEmLayout layout = cd_em_resolve_hf(gbase, hf ? hf->read : NULL);
    uintptr_t dbase = cd_em_records_base(em, layout.records_offset);
    size_t snap_bytes = (size_t)layout.bounded_capacity * UK_EM_DESCRIPTOR_STRIDE;
    if (!dbase || !ReadMem(dbase, g_em_snap.raw, snap_bytes)) {
        g_em_snap.valid = 0;
        return;
    }
    uint32_t live = 0u, em_walking_ai = 0u;
    int alias_slots[3]={0}, walking_family[3]={0};
    unsigned species[CHAOS_FACTIONS][CHAOS_CURATED_PER_FACTION] = {{0}};
    _Static_assert(sizeof species == sizeof g_em_snap.walking_species, "snapshot roster size");
    for (uint32_t i = 0; i < layout.bounded_capacity; i++) {
        uint32_t eid = 0;
        uint64_t res = 0;
        const uint8_t* slot = g_em_snap.raw + (size_t)i * UK_EM_DESCRIPTOR_STRIDE;
        memcpy(&res, slot + 0u, 8);
        memcpy(&eid, slot + 8u, 4);
        if (res != 0ULL && eid != 0u && eid != 0xFFFFFFFFu && eid != inv) {
            ++live;
            /* Registered resource IDs are fixed before the first capture.
             * Count valid descriptors, including non-walkers, as before. */
            int family=CdAliasFamily(&g_owned_alias,res);
            if (family>=0) ++alias_slots[family];
            if (!ChaosIsProvenNonWalkingResource(res)) {
                if (family < 0) family=ChaosNonAliasFamily(res);
                if (family >= 0) {
                    ++walking_family[family];
                    ChaosCountSpecies(species[family],family,res);
                }
                if (family >= 0 || ChaosIsSeafSoldierResource(res)) ++em_walking_ai;
            }
        }
    }
#ifdef CHAOS_UNIT_TEST
    /* In synthetic arenas where descriptors[] aren't populated per spawn, conservatively fold in tracked live count. */
    if ((uint32_t)g_tracker.total_live > live && (uint32_t)g_tracker.total_live <= layout.bounded_capacity) {
        live = (uint32_t)g_tracker.total_live;
    }
    if ((uint32_t)g_tracker.total_live > em_walking_ai && (uint32_t)g_tracker.total_live <= layout.bounded_capacity) {
        em_walking_ai = (uint32_t)g_tracker.total_live;
    }
#endif
    uint32_t walking_ai = (g_last_active_perceivers > em_walking_ai) ? g_last_active_perceivers : em_walking_ai;
    if (g_em_snap.em_root != em) memset(&g_recycle_cursor, 0, sizeof g_recycle_cursor);
    g_em_snap.em_root = em;
    g_em_snap.desc_base = dbase;
    g_em_snap.desc_end = dbase + snap_bytes;
    g_em_snap.em_cap = layout.bounded_capacity;
    g_em_snap.gwnav_reserve = UK_EM_RESERVE_SLOTS;
    g_em_snap.invalid_entity = inv;
    g_em_snap.live_slots = live;
    g_em_snap.em_walking_ai_slots = em_walking_ai;
    memcpy(g_em_snap.alias_slots,alias_slots,sizeof alias_slots);
    memcpy(g_em_snap.walking_family,walking_family,sizeof walking_family);
    memcpy(g_em_snap.walking_species,species,sizeof species);
    g_em_snap.walking_family_valid = 1;
    g_em_snap.perc_ai_slots = g_last_active_perceivers;
    g_em_snap.walking_ai_slots = walking_ai;
    g_em_snap.free_slots = (live < layout.bounded_capacity) ? (layout.bounded_capacity - live) : 0u;
    g_em_snap.captured_age = now_age;
    g_em_snap.valid = 1;
    g_em_snap_local_spawns = 0u;
    if(!++g_em_capture_serial)++g_em_capture_serial;
}

/* QA sample for existing observations. 0 means lookup unavailable (also
 * normal passive portals), -1 mapped read failed, -2 mapped nonfinite.
 * Preserve normal return value at every non-diagnostic call. */
static int ChaosPoseSample(uintptr_t gbase, uint32_t entity, float pos_out[3], float rotation[4])
{
    uintptr_t tm = 0, data = 0;
    uint32_t idx = 0, cap = 0;
    if (!entity || entity == 0xFFFFFFFFu || !ReadPtr(gbase + CHAOS_TRANSFORM_RVA, &tm)) return 0;
    cap = ReadU32(tm + 0x48u, 0u);
    if (cap == 0 || cap > 1048576u) return 0;
    if (!HashFindU32(tm + 0x40u, entity, &idx)) return 0;
    if (idx >= cap || !ReadPtr(tm + 0x68u, &data)) return -1;
    uintptr_t pose=data + (uintptr_t)idx * 0x308u;
    if (rotation && !ReadMem(pose + 0x2D0u, rotation, 16)) return -1;
    if (!ReadMem(pose + 0x2E0u, pos_out, 12)) return -1;
    return isfinite(pos_out[0]) && isfinite(pos_out[1]) && isfinite(pos_out[2]) ? 1 : -2;
}

static int ChaosPositionSample(uintptr_t gbase, uint32_t entity, float pos_out[3])
{
    return ChaosPoseSample(gbase,entity,pos_out,NULL);
}

static int EntityPosition(uintptr_t gbase, uint32_t entity, float pos_out[3])
{
    return ChaosPositionSample(gbase, entity, pos_out) > 0;
}

static int AvatarFinishedSpawning(uintptr_t gbase, uint32_t avatar)
{
    /* Build25480438 readiness used by the qualified harness controls.lua in_control.
     * Player lifecycle3 already holds during descent; its transform is not a ground anchor yet. */
    uintptr_t controllers = 0;
    uint32_t capacity = 0, count = 0, index = 0, flags = 0;
    if (!ReadPtr(gbase + CHAOS_AVATAR_CONTROLLER_RVA, &controllers) ||
        !ReadMem(controllers + 0x100u, &capacity, 4) || capacity == 0 || capacity > 64u ||
        !ReadMem(controllers + 0x6Cu, &count, 4) || count == 0 || count > 64u ||
        !HashFindU32(controllers + 0xF8u, avatar, &index) || index >= count ||
        !ReadMem(controllers + 0x53D900u + (uintptr_t)index * 0x1238u + 0xF8Cu, &flags, 4))
        return 0;
    return (flags & 0x00800000u) == 0;
}

static int CollectLivingPlayers(uintptr_t gbase, float positions_out[4][3], uint32_t avatars_out[4])
{
    uintptr_t pm = 0, em = 0;
    uint32_t count = 0;
    int living = 0;
    if (!ReadPtr(gbase + CHAOS_PLAYERS_RVA, &pm) || !ReadMem(pm + 0x84u, &count, 4) || count == 0 || count > 4u)
        return 0;
    ReadPtr(gbase + CHAOS_ENTITIES_RVA, &em);
    CdEmLayout layout = cd_em_resolve_hf(gbase, hf ? hf->read : NULL);
    for (uint32_t i = 0; i < count; i++) {
        uint32_t life = ReadU32(pm + 0x2E0u + 0x38u * i, 0u);
        uint32_t net = ReadU32(pm + 0x3A8u + 0x20u * i, 0x7FFFu);
        uint32_t slot = 0, avatar = 0;
        uintptr_t rec = 0;
        if (life != 3u || net == 0x7FFFu || net==UINT32_MAX || !em) continue;
        if (!HashFindU32(em + 0xF22EC8u, net, &slot) || slot >= layout.capacity) continue;
        rec = cd_em_record_at(em, layout.records_offset, slot);
        if (!rec) continue;
        avatar = ReadU32(rec + 8u, 0u);
        if (!avatar || !EntityAlive(avatar, NULL) || !AvatarFinishedSpawning(gbase, avatar)) continue;
        float pos[3];
        if (!EntityPosition(gbase, avatar, pos)) continue;
        if (avatars_out) avatars_out[living] = avatar;
        memcpy(positions_out[living], pos, sizeof pos);
        ++living;
    }
    return living;
}

#include "kill_credit_guard.h"
#include "map_capacity_guard.h"
static CdKillCreditGuard g_kill_credit_guard;
static CdMapCapacityGuard g_map_capacity_guard;
static int ChaosIsEnemyOrAliasResource(uint64_t r)
{
    return ChaosEnemyFamilyEx(r) >= 0;
}
static uint32_t ChaosUnoccupiedAtteEntity(void)
{
    if (!g_atte.active || !g_atte.entity || g_atte.entity == UINT32_MAX) return 0u;
    uintptr_t gbase = GameBase(NULL);
    if (!gbase) return g_atte.entity;
    float ppos[4][3];
    int living = CollectLivingPlayers(gbase, ppos, NULL);
    for (int i = 0; i < living; ++i) {
        float dx = g_atte.pos[0] - ppos[i][0];
        float dy = g_atte.pos[1] - ppos[i][1];
        if (dx * dx + dy * dy < 12.0f * 12.0f) return 0u;
    }
    return g_atte.entity;
}

/* Narrow retry evidence only: documented player lifecycle2 is waiting respawn.
 * Unknown reads/other lifecycles retain configured failure backoff. */
static int ChaosKnownRespawningPlayers(uintptr_t gbase)
{
    uintptr_t pm=0;uint32_t count=0;
    if(!ReadPtr(gbase+CHAOS_PLAYERS_RVA,&pm) || !ReadMem(pm+0x84u,&count,4) || !count || count>4u)return 0;
    for(uint32_t i=0;i<count;++i){uint32_t life=0;if(!ReadMem(pm+0x2e0u+0x38u*i,&life,4) || life!=2u)return 0;}return 1;
}

/* Returns: 2 = all parts resident (state 4), 1 = present in PackageManager (streaming state 1..3 or corrupt >1024),
 *          0 = confirmed absent from PackageManager or confirmed unloaded (part state == 0),
 *         -1 = unknown / transient read failure (callers must NOT treat as unloaded). */
static int PackageStateExe(uintptr_t ebase, size_t esize, uint64_t pkg_id)
{
    uintptr_t engine = 0, manager = 0, resources = 0, list = 0;
    uint32_t count = 0;
    if (!ebase || esize < CHAOS_EXE_ENGINE_RVA + 8u || !g_exe_pins_ok || !pkg_id) return -1;
    if (!ReadPtr(ebase + CHAOS_EXE_ENGINE_RVA, &engine) ||
        !ReadPtr(engine + 0x400u, &manager) ||
        !ReadPtr(manager + 0x208u, &resources) ||
        !ReadMem(resources + 0x80u, &count, 4) || count > 8192u)
        return -1;
    if (count == 0u) return 0;
    if (!ReadPtr(resources + 0x88u, &list)) return -1;

    /* Keep a bounded index hint, never an engine pointer or a stale
     * residency result. Check the live ID and every part on each hit. */
    static uint16_t indices[1024];
    uint16_t *hint=&indices[(pkg_id ^ (pkg_id>>32)) & 1023u];
    uint32_t first=*hint<count ? *hint : 0u;
    int had_read_error = 0;
    for (uint32_t n=0;n<count;++n) {
        uint32_t i=n==0 ? first : n<=first ? n-1u : n;
        uintptr_t pkg = 0, parts_arr = 0;
        uint64_t id = 0;
        uint32_t parts = 0;
        if (!ReadPtr(list + (uintptr_t)i * 8u, &pkg) ||
            !ReadMem(pkg + 0x10u, &id, 8) ||
            !ReadMem(pkg + 0x18u, &parts, 4) || parts == 0) {
            had_read_error = 1;
            continue;
        }
        int matched = (id == pkg_id);
        if (parts > 1024u) {
            if (matched) return 1;
            had_read_error = 1;
            continue;
        }
        if (!ReadPtr(pkg + 0x20u, &parts_arr)) {
            if (matched) return -1;
            had_read_error = 1;
            continue;
        }

        if (!matched) {
            for (uint32_t p = 0; p < parts; p++) {
                uintptr_t part = 0;
                uint64_t part_id = 0;
                if (!ReadPtr(parts_arr + (uintptr_t)p * 8u, &part) ||
                    !ReadMem(part + 0x10u, &part_id, 8)) {
                    had_read_error = 1;
                    continue;
                }
                if (part_id == pkg_id) {
                    matched = 1;
                    break;
                }
            }
        }
        if (!matched) continue;
        *hint=(uint16_t)i;

        int all_resident = 1;
        for (uint32_t p = 0; p < parts; p++) {
            uintptr_t part = 0;
            uint32_t pstate = 0;
            if (!ReadPtr(parts_arr + (uintptr_t)p * 8u, &part) ||
                !ReadMem(part + 0x1Cu, &pstate, 4))
                return -1;
            if (pstate == 0u) return 0;
            if (pstate != 4u) all_resident = 0;
        }
        return all_resident ? 2 : 1;
    }
    return had_read_error ? -1 : 0;
}

static int PackageResidentExe(uintptr_t ebase, size_t esize, uint64_t pkg_id)
{
    return PackageStateExe(ebase, esize, pkg_id) == 2;
}

static int ReadDirectorContext(uintptr_t gbase, uintptr_t* dir_out, int* faction_out, int* diff_out)
{
    uintptr_t dir = 0;
    uint32_t fmask = 0, tech = 0;
    if (!ReadPtr(gbase + CHAOS_DIRECTOR_RVA, &dir)) return 0;
    if (!ReadMem(dir + 0x518BCu, &fmask, 4) || !ReadMem(dir + 0x518C4u, &tech, 4)) return 0;
    int nf = ChaosFactionFromDirectorMask(fmask);
    if (nf < 0 || tech < 1u || tech > 12u) return 0;
    if (dir_out) *dir_out = dir;
    if (faction_out) *faction_out = nf;
    if (diff_out) *diff_out = (int)tech;
    return 1;
}

/* ---- Curated Roster Resolution & Foreign Package Preloader (All-Peer) ------------------------------------------ */

static uint32_t FactionRosterRva(int faction)
{
    if (faction == CHAOS_BOTS) return CHAOS_ROSTER_BOTS_RVA;
    if (faction == CHAOS_SQUIDS) return CHAOS_ROSTER_SQUIDS_RVA;
    if (faction == CHAOS_BUGS) return CHAOS_ROSTER_BUGS_RVA;
    return 0u;
}

static int ResolveCuratedRosterForFaction(uintptr_t gbase, int faction)
{
    if (faction < 0 || faction >= CHAOS_FACTIONS) return 0;
    if (g_rosters_loaded[faction]) return 1;
    uint32_t rva = FactionRosterRva(faction);
    if (!rva) return 0;

    uintptr_t rows_ptr = 0;
    uint32_t row_count = 0;
    if (!ReadPtr(gbase + rva, &rows_ptr) || !ReadMem(gbase + rva + 8u, &row_count, 4) || row_count == 0 || row_count > 512u)
        return 0;

    /* A failed reload also clears rows from the previous mission. */
    g_em_snap.walking_family_valid = 0;
    int loaded = 0;
    for (int i = 0; i < CHAOS_CURATED_PER_FACTION; i++) {
        uint32_t idx = kCuratedRows[faction][i];
        ChaosRosterUnit* u = &g_rosters[faction][i];
        memset(u, 0, sizeof *u);
        if (idx >= row_count) continue;
        uintptr_t raddr = rows_ptr + (uintptr_t)idx * CHAOS_ROSTER_ROW_STRIDE;
        if (!ReadMem(raddr, u->row_bytes, CHAOS_ROSTER_ROW_STRIDE)) continue;
        memcpy(&u->role_id, u->row_bytes + 0x00u, 4);
        memcpy(&u->entity_hash, u->row_bytes + 0x08u, 8);
        if (!u->role_id || !u->entity_hash) continue;
        u->row_addr = raddr;
        u->valid = 1;
        ++loaded;
    }
    if (loaded > 0) g_rosters_loaded[faction] = 1;
    return loaded > 0;
}

static void AddPreloadPkg(int faction, uint64_t pkg_id)
{
    if (!pkg_id || faction < 0 || faction >= CHAOS_FACTIONS) return;
    int count = g_preload_count[faction];
    for (int i = 0; i < count; i++) if (g_preload_pkgs[faction][i] == pkg_id) return;
    if (count < CHAOS_MAX_PRELOAD_PKGS) {
        g_preload_pkgs[faction][count] = pkg_id;
        g_preload_count[faction] = count + 1;
    }
}

static int EffectiveClientEmpireMode(void);
static void BuildPreloadList(uintptr_t gbase, int faction)
{
    if (g_preload_built[faction] || !ResolveCuratedRosterForFaction(gbase, faction)) return;

    if (faction == CHAOS_BUGS) {
        const uint8_t* rec = CallLookupEntityPkgs(gbase, CHAOS_ENTITY_BUG_BREACH);
        uint64_t p0 = 0, p1 = 0;
        /* Do not publish residency without the portal's package closure. */
        if (!rec || !ReadMem((uintptr_t)rec + 8u, &p0, 8u) ||
            !ReadMem((uintptr_t)rec + 16u, &p1, 8u) || (!p0 && !p1)) return;
        AddPreloadPkg(faction, p0);
        AddPreloadPkg(faction, p1);
    }

    for (int i = 0; i < 4; i++) AddPreloadPkg(faction, kBaseFactionPackages[faction][i]);

    if (faction == CHAOS_BOTS || faction == CHAOS_SQUIDS) {
        uint64_t ship = (faction == CHAOS_BOTS) ? CHAOS_ENTITY_DROPSHIP : CHAOS_ENTITY_WARPSHIP;
        const uint8_t* rec = CallLookupEntityPkgs(gbase, ship);
        if (rec) {
            uint64_t p0 = 0, p1 = 0;
            ReadMem((uintptr_t)rec + 8u, &p0, 8);
            ReadMem((uintptr_t)rec + 16u, &p1, 8);
            AddPreloadPkg(faction, p0);
            AddPreloadPkg(faction, p1);
        }
        /* Empire never schedules CIS gunships. A shared package still
         * enters via the carrier, base list or an actual roster row.
         * Clones and clients without a confirmed mode retain the closure. */
        if (faction == CHAOS_BOTS && !EffectiveClientEmpireMode()) {
            const uint8_t* grec = CallLookupEntityPkgs(gbase, CHAOS_ENTITY_GUNSHIP);
            if (grec) {
                uint64_t gp0 = 0, gp1 = 0;
                ReadMem((uintptr_t)grec + 8u, &gp0, 8);
                ReadMem((uintptr_t)grec + 16u, &gp1, 8);
                AddPreloadPkg(faction, gp0);
                AddPreloadPkg(faction, gp1);
            }
        }
    }

    for (int i = 0; i < CHAOS_CURATED_PER_FACTION; i++) {
        if (!g_rosters[faction][i].valid) continue;

        const uint8_t* rec = CallLookupEntityPkgs(gbase, g_rosters[faction][i].entity_hash);
        uint64_t p0 = 0, p1 = 0;
        if (rec) {
            ReadMem((uintptr_t)rec + 8u, &p0, 8);
            ReadMem((uintptr_t)rec + 16u, &p1, 8);
            AddPreloadPkg(faction, p0);
            AddPreloadPkg(faction, p1);
        }
        if (i >= 6 && !p0 && !p1) {
            g_rosters[faction][i].valid = 0;
            g_em_snap.walking_family_valid = 0;
            hf->log(self, "CHAOS_HEAVY_UNAVAILABLE: faction=%s row=%u reason=missing_package_closure",
                    chaos_faction_names[faction], kCuratedRows[faction][i]);
        }
    }

    g_preload_built[faction] = 1;
    hf->log(self, "CHAOS_PRELOAD_PLAN: faction=%s packages=%d",
            chaos_faction_names[faction], g_preload_count[faction]);
}

static int CheckFactionResidency(uintptr_t gbase, uintptr_t ebase, size_t esize, int faction, int* res_out, int* idle_out)
{
    int total = g_preload_count[faction], res = 0, idle = CallPkgsIdle(gbase);
    if (idle_out) *idle_out = idle;
    if (total <= 0) { if (res_out) *res_out = 0; return 0; }
    for (int i = 0; i < total; i++) {
        if (!g_preload_requested[faction][i]) { if (res_out) *res_out = res; return 0; }
        if (PackageResidentExe(ebase, esize, g_preload_pkgs[faction][i])) ++res;
    }
    if (res_out) *res_out = res;
    return idle != 0 && res == total;
}

static unsigned CurrentSessionRole(void)
{
    HfSession session = {0};
    session.role = HF_SESSION_SOLO;
    if (!hf || !hf->session) return HF_SESSION_SOLO;
    hf->session(self, &session);
    return session.role;
}

static int Host(void)
{
    unsigned r = CurrentSessionRole();
    return r == HF_SESSION_SOLO || r == HF_SESSION_HOST;
}

static int IsCoopHost(void)
{
    HfSession session = {0};
    if (!hf || !hf->session) return 0;
    hf->session(self, &session);
    return session.role == HF_SESSION_HOST;
}

static int HasAuthorityApi(void)
{
    return hf && hf->size >= offsetof(HfApi, is_authority) + sizeof hf->is_authority && hf->is_authority != NULL;
}

static int HasChannelSend(void)
{
    return hf && hf->size >= offsetof(HfApi, send) + sizeof hf->send && hf->send != NULL;
}

static int HasChannelShare(void)
{
    return hf && hf->size >= offsetof(HfApi, share_row) + sizeof hf->share_row &&
           hf->share_set != NULL && hf->share_get != NULL;
}

static int EntityAuthorityAllowed(uint32_t entity, uint32_t event_authority)
{
    if (!Host() || !event_authority) return 0;
    if (HasAuthorityApi() && entity != 0u && entity != 0xFFFFFFFFu) {
        int auth = hf->is_authority(self, entity);
        if (auth == 0) return 0;
    }
    return 1;
}

static uint8_t CurrentForeignResidentMask(void)
{
    uint8_t m = 0;
    for (int f = 0; f < CHAOS_FACTIONS; f++) {
        if (f == CHAOS_BUGS && g_native_faction == CHAOS_BUGS && !g_native_breach_resident) continue;
        if (g_faction_resident[f]) m |= (uint8_t)(1u << f);
    }
    if (g_air_runs.eagle_pkg_resident) m |= CHAOS_RES_MASK_EAGLE;
    if (g_atte.pkg_resident) m |= CHAOS_RES_MASK_ATTE;
    if (g_air_runs.gunship_pkg_resident) m |= CHAOS_RES_MASK_GUNSHIP;
    return m;
}

static int EffectiveClientEmpireMode(void)
{
    if (g_client_host_empire_mode >= 0) return g_client_host_empire_mode;
    return InterlockedCompareExchange(&g_empire_mode_active, 0, 0) != 0;
}

static void UpdateAirNoticeTheme(void)
{
    CdActiveMode mode = g_detected_mods_mode;
    if (mode == CD_MODE_AUTO || mode == CD_MODE_REGULAR) {
        if (g_host_opts.active_mode != CD_MODE_AUTO) mode = g_host_opts.active_mode;
    }
    int use_host = g_detected_mods_mode == CD_MODE_AUTO &&
                   (g_host_opts.active_mode == CD_MODE_AUTO || g_host_opts.active_mode == CD_MODE_REGULAR);
    int empire = (use_host && g_client_host_empire_mode >= 0)
        ? g_client_host_empire_mode
        : (mode == CD_MODE_AUTO ? (InterlockedCompareExchange(&g_empire_mode_active, 0, 0) != 0) : (mode == CD_MODE_EMPIRE));
    /* The shared bit distinguishes Empire only. A zero cannot identify Clones. */
    InterlockedExchange(&g_air_notice_theme_mode, empire ? 2L : mode == CD_MODE_CLONES ? 1L : 0L);
}

static uint32_t ResolveSharedGunshipEntity(uint32_t shared_net_id)
{
    /* Strictly fail-closed cross-machine resolution: NEVER fall back to another machine's local entity ID! */
    if (shared_net_id != 0u && shared_net_id != 0x7FFFu && shared_net_id != 0xFFFFFFFFu &&
        hf && hf->size >= offsetof(HfApi, entity_of_network) + sizeof(hf->entity_of_network) &&
        hf->entity_of_network != NULL) {
        uint32_t mapped = hf->entity_of_network(self, shared_net_id);
        if (mapped != 0u && mapped != 0xFFFFFFFFu) return mapped;
    }
    return 0u;
}

static uint8_t ChaosRequiredClientMask(int native_faction)
{
    uint8_t m = (native_faction >= 0 && native_faction < CHAOS_FACTIONS)
                ? ChaosRequiredForeignMask(native_faction) : 0u;
    if (native_faction == CHAOS_BUGS) m |= (uint8_t)(1u << CHAOS_BUGS);
    int empire_mode = EffectiveClientEmpireMode();
    m |= CHAOS_RES_MASK_EAGLE;
    if (!empire_mode) {
        m |= CHAOS_RES_MASK_GUNSHIP | CHAOS_RES_MASK_ATTE;
    }
    return m;
}

static uint32_t ChaosDeclaredPlayers(uintptr_t gbase, uintptr_t* pm)
{
    uint32_t count = 0;
    if (!gbase || !ReadPtr(gbase + CHAOS_PLAYERS_RVA, pm) ||
        !ReadMem(*pm + 0x84u, &count, 4) || count > CHAOS_MAX_PEERS) return 0;
    return count;
}

static int CollectRemotePeers(uintptr_t gbase, uint64_t remote_out[CHAOS_MAX_PEERS])
{
    uintptr_t pm = 0, user = 0;
    uint64_t local_peer = 0;
    int remote_count = 0;

    HfSession session = {.role = UINT32_MAX};
    if (!hf || !hf->session) return -1;
    hf->session(self, &session);
    uint32_t count = ChaosDeclaredPlayers(gbase, &pm);
    if (!count || (session.role != HF_SESSION_HOST &&
                   !(session.role == HF_SESSION_SOLO && count == 1))) return -1;

    if (!ReadPtr(gbase + CHAOS_LOCAL_USER_RVA, &user) ||
        !ReadMem(user + 0xB398u, &local_peer, 8) || !local_peer) return -1;

    for (uint32_t i = 0; i < count; i++) {
        uint64_t p = 0;
        if (!ReadMem(pm + 0x2C8u + (uintptr_t)i * 0x38u, &p, 8) ||
            !p || p == HF_TO_ALL || p == HF_TO_HOST) return -1;
        if (p == local_peer) continue;
        for (int j = 0; j < remote_count; j++) {
            if (remote_out[j] == p) return -1;
        }
        remote_out[remote_count++] = p;
    }
    /* Exactly one declared slot must belong to this machine. */
    return remote_count == (int)count - 1 ? remote_count : -1;
}

static void PublishSharedState(int force)
{
    if (!Host() || !HasChannelShare()) return;
    if (!force && !g_shared_dirty) return;

    ChaosSharedState st;
    memset(&st, 0, sizeof st);
    st.magic = CHAOS_SYNC_MAGIC;
    st.version = CHAOS_SYNC_VERSION;
    st.native_faction = (g_native_faction >= 0 && g_native_faction < CHAOS_FACTIONS)
                        ? (uint8_t)g_native_faction : 0xFFu;
    st.landed = landed ? 1u : 0u;
    st.mission_spawned = (uint16_t)(g_tracker.mission_spawned > 0 ? g_tracker.mission_spawned : 0);
    st.attempts = (uint16_t)(clock_state.attempts > 0xFFFFu ? 0xFFFFu : clock_state.attempts);
    st.epoch = g_mission_epoch;
    st.host_peer = ChaosAirNoticeHostPeer(hf, self);
    double rem = (landed && clock_state.next > clock_state.age) ? (clock_state.next - clock_state.age) : 0.0;
    if (rem > 3600.0) rem = 3600.0;
    st.cooldown_rem_ms = (int32_t)(rem * 1000.0);
    st.last_wave_seq = g_wave_seq;
    st.active_wave = g_pending.active ? 1u : 0u;
    st.active_faction = g_pending.active ? (uint8_t)g_pending.faction : 0xFFu;
    st.empire_mode = (InterlockedCompareExchange(&g_empire_mode_active, 0, 0) != 0) ? 1u : 0u;
    st.capital_takedown_seq = (uint8_t)(g_capital_takedown_seq > 3u ? 3u : g_capital_takedown_seq);
    st.capital_takedown_reason = (uint8_t)g_capital_takedown_reason;
    for (int i = 0; i < CHAOS_MAX_CONCURRENT_GUNSHIPS; ++i) {
        st.gunship_net_ids[i] = g_air_runs.gunship_net_ids[i];
    }

    hf->share_set(self, CHAOS_SHARE_KEY_STATE, &st, sizeof st);
    g_shared_dirty = 0;
}

static void ApplySharedState(const ChaosSharedState* st)
{
    if (Host() || !ChaosSharedStateValid(st)) return;

    if (!ChaosAirNoticeAdoptHostEpoch(hf, self, st->host_peer, st->epoch, &g_mission_epoch)) return;
    /* A polled snapshot is also delivered as a share event. Replaying it
     * must never restart a survivor's remaining cooldown. */
    int repeated = g_shared_applied && !memcmp(st, &g_last_adopted_state, sizeof *st);
    g_last_adopted_state = *st;
    if (st->last_wave_seq > g_wave_seq) g_wave_seq = st->last_wave_seq;
    if (g_native_faction < 0 && st->native_faction < CHAOS_FACTIONS) {
        g_native_faction = (int)st->native_faction;
    }
    if (st->landed && !landed) landed = 1;
    if ((int)st->mission_spawned > g_tracker.mission_spawned) {
        g_tracker.mission_spawned = (int)st->mission_spawned;
    }
    if ((unsigned)st->attempts > clock_state.attempts) {
        clock_state.attempts = (unsigned)st->attempts;
    }
    if (st->landed && !repeated) {
        double rem_s = (st->cooldown_rem_ms > 0) ? ((double)st->cooldown_rem_ms / 1000.0) : 0.0;
        clock_state.next = clock_state.age + rem_s;
    }
    g_client_host_empire_mode = st->empire_mode ? 1 : 0;
    UpdateAirNoticeTheme();
    ChaosSyncRemoteTakedownMissionAge();
    if (st->capital_takedown_seq > g_capital_takedown_seq && st->capital_takedown_seq <= 3u) {
        ULONGLONG now_td = GetTickCount64();
        int was_applied = g_shared_applied;
        g_capital_takedown_seq = (uint32_t)st->capital_takedown_seq;
        g_capital_takedown_reason = (st->capital_takedown_reason >= 1u && st->capital_takedown_reason <= 3u)
                                        ? (uint32_t)st->capital_takedown_reason
                                        : CHAOS_TAKEDOWN_REASON_OUTPOST;
        g_last_capital_takedown_ms = now_td;
        g_last_capital_takedown_age = (isfinite(clock_state.age) && clock_state.age >= 0.0) ? clock_state.age : 0.0;
        g_capital_takedown_publish_until = now_td + 15000ULL;
        InterlockedExchange(&g_capital_takedown_remote_dirty, 1L);
        if (was_applied) {
            ChaosTacticalRadioScheduleTakedown(g_capital_takedown_seq, g_capital_takedown_reason, now_td);
        }
    }
    /* A role change can coincide with exit, before reconciliation runs.
     * A joiner's local network lookups alone never confer removal rights. */
    g_air_runs.gunship_replica_only = 1;
    for (int i = 0; i < CHAOS_MAX_CONCURRENT_GUNSHIPS; ++i) {
        uint32_t net_id = st->gunship_net_ids[i];
        uint32_t resolved = ResolveSharedGunshipEntity(net_id);
        g_air_runs.gunship_net_ids[i] = net_id;
        g_air_runs.gunship_entities[i] = resolved;
        g_air_runs.gunship_net_ttl_s[i] = (net_id != 0u && resolved == 0u) ? 5.0f : 0.0f;
    }
    g_shared_applied = 1;
}

/* Return the count from this same snapshot. An incomplete roster cannot prove a departure. */
static int ReconcilePeers(uintptr_t gbase)
{
    uint64_t remote[CHAOS_MAX_PEERS] = {0};
    int remote_count = CollectRemotePeers(gbase, remote);
    if (remote_count < 0) return -1;

    /* Prune peers that left PlayerManager */
    for (int i = 0; i < CHAOS_MAX_PEERS; i++) {
        if (!g_peer_sync[i].active) continue;
        int still_here = 0;
        for (int j = 0; j < remote_count; j++) {
            if (remote[j] == g_peer_sync[i].peer) { still_here = 1; break; }
        }
        if (!still_here) {
            hf->log(self, "CHAOS_PEER_LEAVE: peer=%llu resident_mask=0x%x",
                    (unsigned long long)g_peer_sync[i].peer, g_peer_sync[i].resident_mask);
            memset(&g_peer_sync[i], 0, sizeof g_peer_sync[i]);
        }
    }

    /* Register newly connected peers (including late joiners) */
    for (int j = 0; j < remote_count; j++) {
        int found = 0, free_slot = -1;
        for (int i = 0; i < CHAOS_MAX_PEERS; i++) {
            if (g_peer_sync[i].active && g_peer_sync[i].peer == remote[j]) { found = 1; break; }
            if (!g_peer_sync[i].active && free_slot < 0) free_slot = i;
        }
        if (!found && free_slot >= 0) {
            g_peer_sync[free_slot].peer = remote[j];
            g_peer_sync[free_slot].resident_mask = 0u;
            g_peer_sync[free_slot].hello_seen = 0u;
            g_peer_sync[free_slot].in_mission = 0u;
            g_peer_sync[free_slot].active = 1u;
            g_peer_sync[free_slot].joined_age = clock_state.age;
            g_peer_sync[free_slot].mission_entered_age = clock_state.age;
            g_peer_sync[free_slot].last_seen_age = clock_state.age;
            g_shared_dirty = 1;
            hf->log(self, "CHAOS_PEER_JOIN: peer=%llu age=%.1fs",
                    (unsigned long long)remote[j], clock_state.age);
        }
    }
    return remote_count;
}

static int PeersReadyForMask(uintptr_t gbase, uint8_t req_mask)
{
    if (!IsCoopHost() || !HasChannelSend() || req_mask == 0u) return 1;
    if (ReconcilePeers(gbase) < 0) return 0;

    for (int i = 0; i < CHAOS_MAX_PEERS; i++) {
        const ChaosPeerSync* p = &g_peer_sync[i];
        if (!p->active) continue;
        double since_join = clock_state.age - p->joined_age;
        if (since_join < 0.0) since_join = 0.0;
        if (!p->hello_seen) {
            if (since_join < CHAOS_LATE_JOIN_HELLO_S) return 0;
            continue;
        }
        if (!p->in_mission) {
            /* H4: Joiner is still in HF_STATE_PREPARE_MISSION (e.g. slow D11 Mega City level gen > 30s):
             * hold spawns up to CHAOS_PEER_PREPARE_GRACE_S (120s safety cap). */
            if (since_join < CHAOS_PEER_PREPARE_GRACE_S) return 0;
            continue;
        }
        double since_mission = clock_state.age - p->mission_entered_age;
        if (since_mission < 0.0) since_mission = 0.0;
        if (((p->resident_mask & req_mask) != req_mask) &&
            since_mission < CHAOS_PEER_PRELOAD_GRACE_S) {
            return 0;
        }
    }
    return 1;
}

static int PeersReadyForFaction(uintptr_t gbase, int chosen)
{
    if (chosen < 0 || chosen >= CHAOS_FACTIONS) return 1;
    return PeersReadyForMask(gbase, (uint8_t)(1u << chosen));
}

/* Strict fail-closed peer barrier for auxiliary mod stratagems & hull entities (Eagle/Vulture, Gunships, AT-TE):
 * while ANY active remote peer is connected, require hello_seen && in_mission && (resident_mask & aux_mask) == aux_mask
 * with NO fail-open grace timeout so missing custom packages on a connected joiner are never spawned against. */
static int StrictPeersReadyForMask(int remote_count, uint8_t aux_mask)
{
    if (remote_count < 0) return 0;
    if (!remote_count || !aux_mask) return 1;
    if (!HasChannelSend() || !g_message_subscribed) return 0;

    int ready = 0;
    for (int i = 0; i < CHAOS_MAX_PEERS; ++i) {
        const ChaosPeerSync* p = &g_peer_sync[i];
        if (!p->active) continue;
        if (!p->hello_seen || !p->in_mission) return 0;
        if ((p->resident_mask & aux_mask) != aux_mask) return 0;
        ++ready;
    }
    return ready == remote_count;
}

static int PeersReadyForAuxMask(uintptr_t gbase, uint8_t aux_mask)
{
    return StrictPeersReadyForMask(ReconcilePeers(gbase), aux_mask);
}

static int ChaosCargoSafeForPeers(int faction, int remote_count)
{
    return !remote_count || faction==g_native_faction ||
        (faction>=0 && faction<3 && g_passenger_hooks_ready && StrictPeersReadyForMask(remote_count,(uint8_t)(1u<<faction)));
}
static void SendClientStatusIfNeeded(unsigned now, uint8_t required_mask)
{
    if (Host() || !HasChannelSend()) return;
    uint8_t mask = CurrentForeignResidentMask();
    uint8_t in_mission = (now == HF_STATE_MISSION) ? 1u : 0u;
    /* A host can discard a queued status while down. Retry even with a full mask
     * and a paused landing clock, using the existing status message. */
    ULONGLONG now_ms = GetTickCount64();
    int need = (g_last_sent_status_epoch != g_mission_epoch) ||
               (mask != g_last_sent_resident_mask) ||
               (in_mission != g_last_sent_in_mission) ||
               (required_mask && now_ms >= g_next_client_status_ms);
    if (!need) return;

    ChaosPeerMsg msg;
    memset(&msg, 0, sizeof msg);
    msg.magic = CHAOS_SYNC_MAGIC;
    msg.version = CHAOS_SYNC_VERSION;
    msg.kind = CHAOS_MSG_PEER_STATUS;
    msg.resident_mask = mask;
    msg.in_mission = in_mission;
    msg.epoch = g_mission_epoch;
    if (hf->send(self, HF_TO_HOST, &msg, sizeof msg) == 0) {
        g_last_sent_status_epoch = g_mission_epoch;
        g_last_sent_resident_mask = mask;
        g_last_sent_in_mission = in_mission;
        g_next_client_status_ms = now_ms + 5000u;
    }
}

static int ChaosIsUltrakillActiveInMission(uintptr_t gbase);
static int ChaosLiveMissionDifficulty(uintptr_t gbase);
static int ChaosNormalCloneWarsPopulation(int diff);
struct ChaosBugTicket;
static int ChaosQueueBreachPassengers(int faction, int diff, int count, uint32_t flags,
                                       const float anchor[3], const float target[3],
                                       uint8_t is_wave_overflow, const struct ChaosBugTicket* t);
static int ChaosBuildEagleAirBundle(uintptr_t gbase, uint64_t out_pkgs[CHAOS_MAX_AUX_BUNDLE_PKGS]);
static int ChaosBuildGunshipBundle(uintptr_t gbase, uint64_t out_pkgs[CHAOS_MAX_AUX_BUNDLE_PKGS]);
static int ChaosBuildAtteBundle(uintptr_t gbase, uint64_t out_pkgs[CHAOS_MAX_AUX_BUNDLE_PKGS]);

static uint8_t* ChaosReadRefMapBuffer(uintptr_t gbase, uintptr_t* out_pkg_sys, uintptr_t* out_entries_addr,
                                      uint32_t* out_cap, uint64_t* out_empty_key)
{
    if (out_pkg_sys) *out_pkg_sys = 0u;
    if (out_entries_addr) *out_entries_addr = 0u;
    if (out_cap) *out_cap = 0u;
    if (out_empty_key) *out_empty_key = 0ULL;

    uintptr_t pkg_sys = 0, map_entries_addr = 0;
    uint32_t map_cap = 0;
    uint64_t empty_key = 0;
    if (!gbase || !ReadPtr(gbase + CHAOS_PKG_SYSTEM_RVA, &pkg_sys)) return NULL;
    /* A temporarily different manager (even one pointing at the same
     * table) is not release evidence. Retain the claims and retry only
     * against their owner. No new acquisition while retirement is pending. */
    if ((g_chaos_owned_pkg_count && g_chaos_owned_pkg_system && pkg_sys!=g_chaos_owned_pkg_system) ||
        !ReadPtr(pkg_sys + 0x00u, &map_entries_addr) ||
        !ReadMem(pkg_sys + 0x08u, &map_cap, 4) ||
        !ReadMem(pkg_sys + 0x10u, &empty_key, 8) ||
        map_cap < 16u || map_cap > 65536u || (map_cap & (map_cap - 1u)) != 0u) {
        return NULL;
    }

    size_t bytes = (size_t)map_cap * 16u;
    uint8_t* buf = s_refmap_scan_buf;
    if (bytes > sizeof s_refmap_scan_buf || !ReadMem(map_entries_addr,buf,bytes)) return NULL;
    if (out_pkg_sys) *out_pkg_sys = pkg_sys;
    if (out_entries_addr) *out_entries_addr = map_entries_addr;
    if (out_cap) *out_cap = map_cap;
    if (out_empty_key) *out_empty_key = empty_key;
    return buf;
}

/* A package callback can replace or resize the reference table. Never
 * read its previous storage or apply its old capacity to a new table.
 * The next pass acquires a fresh snapshot. */
static int ChaosRefreshRefMap(uintptr_t gbase, uintptr_t system, uintptr_t entries,
                              uint32_t cap, uint64_t empty_key, uint8_t* buf)
{
    uintptr_t owner=0, table=0;
    uint32_t size=0;
    uint64_t empty=0;
    return g_phase!=PHASE_ENDED &&
           ReadPtr(gbase+CHAOS_PKG_SYSTEM_RVA,&owner) && owner==system &&
           ReadPtr(owner,&table) && table==entries &&
           ReadMem(owner+8u,&size,sizeof size) && size==cap &&
           ReadMem(owner+16u,&empty,sizeof empty) && empty==empty_key &&
           ReadMem(entries,buf,(size_t)size*16u);
}

static int ChaosEnsureOwnedAuxBundle(uintptr_t gbase, uintptr_t ebase, size_t esize,
                                     const uint64_t* pkgs, int pkg_count,
                                     int* io_requested, int* io_resident);

/* Releases every engine package ref_count acquired by Chaos during the ending mission (#43/#45/#46).
 * Inspects pkg_sys before each RefcountedPackageRelease (game.dll+0x12FE4E0) so only present entries
 * with refcnt >= 1 are decremented (1 -> 0 unloads; >=2 -> N-1 preserves external engine owners; 0 double-free).
 * Retains any unreleased entries in g_chaos_owned_pkgs if refmap reads fail initially or mid-loop. */
static void ReleaseChaosOwnedPackages(uintptr_t gbase)
{
    if (g_chaos_owned_pkg_count == 0u || g_phase==PHASE_ENDED) return;
    if (!gbase || !g_pins_ok || !hf || !hf->read) {
        return;
    }

    uintptr_t pkg_sys = 0, map_entries_addr = 0;
    uint32_t map_cap = 0;
    uint64_t empty_key = 0;
    uint8_t* map_buf = ChaosReadRefMapBuffer(gbase, &pkg_sys, &map_entries_addr, &map_cap, &empty_key);
    if (!map_buf || !pkg_sys) {
        return;
    }

    uint32_t owned_before = g_chaos_owned_pkg_count;
    uint32_t released = 0u, skipped = 0u;

    for (uint32_t i = 0; i < g_chaos_owned_pkg_count; ++i) {
        /* A missing key still requires a full table scan. Bound empty
         * entries too, even if the engine already cleaned the whole map. */
        if (g_phase==PHASE_ENDED || released+skipped>=CHAOS_RELEASE_SLICE) break;
        uint64_t pkg_id = g_chaos_owned_pkgs[i];
        if (!pkg_id) continue;
        uint32_t used = 0u, slot_idx = 0xFFFFFFFFu;
        uint64_t refcnt = 0ULL;
        int present = 0;
        (void)ChaosRefMapInspect(map_buf, map_cap, empty_key, pkg_id, &used, &present, &slot_idx, &refcnt);
        if (present && refcnt >= 1ULL) {
            CallPkgRelease(gbase, (void*)pkg_sys, &pkg_id, 1u);
            g_chaos_owned_pkgs[i] = 0ULL;
            g_chaos_owned_pkg_evicted[i] = 0u;
            ++released;
            if (released+skipped<CHAOS_RELEASE_SLICE && i + 1u < g_chaos_owned_pkg_count &&
                !ChaosRefreshRefMap(gbase,pkg_sys,map_entries_addr,map_cap,empty_key,map_buf)) {
                break;
            }
        } else {
            g_chaos_owned_pkgs[i] = 0ULL;
            g_chaos_owned_pkg_evicted[i] = 0u;
            ++skipped;
        }
    }

    uint32_t remaining = 0u;
    for (uint32_t i = 0; i < g_chaos_owned_pkg_count; ++i) {
        if (g_chaos_owned_pkgs[i] != 0ULL) {
            g_chaos_owned_pkgs[remaining] = g_chaos_owned_pkgs[i];
            g_chaos_owned_pkg_evicted[remaining] = g_chaos_owned_pkg_evicted[i];
            ++remaining;
        }
    }
    for (uint32_t i = remaining; i < CHAOS_MAX_OWNED_PKGS; ++i) {
        g_chaos_owned_pkgs[i] = 0ULL;
        g_chaos_owned_pkg_evicted[i] = 0u;
    }
    g_chaos_owned_pkg_count = remaining;
    if (!remaining) {g_chaos_owned_pkg_system=0;g_ship_release_retries=0;}
    if (g_phase==PHASE_ENDED) return;

    if (hf && self && hf->log && (released > 0u || skipped > 0u || remaining > 0u)) {
        hf->log(self, "CHAOS_PKG_RELEASE: owned=%u released=%u skipped=%u retained=%u",
                owned_before, released, skipped, remaining);
    }
}

static void ReportPreloadStatus(unsigned cur_state, unsigned role, int active_d12, int ready);
static int ChaosScaledTier(int diff);
static int ChaosTierTimer(int live_diff);

static void PreloadForeignFactionPackagesPaced(
    uintptr_t gbase,
    uintptr_t ebase,
    size_t esize,
    float dt,
    unsigned cur_state,
    int pace_requests)
{
    if (package_request_active || !ChaosWorkOpen()) return;
    const uint32_t preload_epoch=g_mission_epoch;
    /* Stream foreign faction packages during BOTH HF_STATE_PREPARE_MISSION (Hellpod drop, gently paced at 4 pkgs/s)
     * and HF_STATE_MISSION (12 pkgs/s) so off-planet Chaos swarms are resident right as landing grace expires. */
    if (cur_state != HF_STATE_MISSION && cur_state != HF_STATE_PREPARE_MISSION) return;

    /* On Solo / Host, skip foreign package preloading entirely while Chaos is disabled ("off" preset).
     * Joined clients still preload so they stay ready for the Host's active config. */
    HfSession session = {0};
    if (hf && hf->session) hf->session(self, &session);
    else session.role = UINT32_MAX;
    if (pace_requests && !config.enabled &&
        (session.role == HF_SESSION_SOLO || session.role == HF_SESSION_HOST)) {
        SetStatusOnce("Chaos Invasions standby (disabled)");
        return;
    }

    int native = -1, diff = 0;
    if (!ReadDirectorContext(gbase, NULL, &native, &diff)) {
        SetStatusOnce("Chaos Invasions: waiting for mission context");
        return;
    }
    if (g_native_faction != native) {
        g_native_faction = native;
        g_shared_dirty = 1;
        hf->log(self, "CHAOS_MISSION_CONTEXT: native_faction=%s difficulty=%d host=%d state=%u",
                chaos_faction_names[native], diff, Host(), cur_state);
    }

    /* Normal Clone Wars population selection also needs the native roster.
     * Resolve its already-authored rows before the foreign-resident fast path;
     * do not request/own native packages through the foreign preloader. */
    const int live_diff = ChaosLiveMissionDifficulty(gbase);
    const int theater = cd_host_options_active_for_difficulty(&g_host_opts, live_diff);
    const int d12 = live_diff == 12 && theater;
    if ((theater || ChaosNormalCloneWarsPopulation(diff) || ChaosScaledTier(live_diff)) &&
        native >= 0 && native < CHAOS_FACTIONS) {
        if (ResolveCuratedRosterForFaction(gbase, native)) {
            g_faction_resident[native] = 1;
        }
    }

    /* Fast path + 5.0s residency watchdog: zero per-tick refmap reads once both foreign factions are resident,
     * while catching & re-streaming any package evicted mid-mission so foreign waves never stop dropping! */
    if (native == CHAOS_BUGS) {
        if (ResolveCuratedRosterForFaction(gbase, CHAOS_BUGS)) {
            g_faction_resident[CHAOS_BUGS] = 1;
            g_preload_built[CHAOS_BUGS] = 1;
        }
        if (!g_native_breach_resident) {
            const uint8_t* rec=CallLookupEntityPkgs(gbase,CHAOS_ENTITY_BUG_BREACH);
            uint64_t pkgs[2]={0};
            if (rec && ReadMem((uintptr_t)rec+8u,pkgs,sizeof pkgs))
                (void)ChaosEnsureOwnedAuxBundle(gbase,ebase,esize,pkgs,2,&g_native_breach_requested,&g_native_breach_resident);
        }
    }
    if (!ChaosStreamCurrent(preload_epoch)) return;
    int all_foreign_resident = 1;
    for (int f = 0; f < CHAOS_FACTIONS; f++) {
        if (f != native && !g_faction_resident[f]) {
            all_foreign_resident = 0;
            break;
        }
    }
    if (all_foreign_resident && pace_requests) {
        g_preload_watchdog_s += dt;
        if (g_preload_watchdog_s < 5.0f) {
            SendClientStatusIfNeeded(cur_state, ChaosRequiredClientMask(native));
            ReportPreloadStatus(cur_state, session.role, d12, 1);
            return;
        }
        g_preload_watchdog_s = 0.0f;
        for (int f = 0; f < CHAOS_FACTIONS; f++) {
            if (f == native || !g_preload_built[f]) continue;
            int evicted = 0;
            for (int i = 0; i < g_preload_count[f]; i++) {
                uint64_t wpkg = g_preload_pkgs[f][i];
                if (PackageStateExe(ebase, esize, wpkg) == 0) {
                    ChaosSetOwnedPkgEvicted(wpkg, 1u);
                    g_preload_requested[f][i] = 0;
                    evicted = 1;
                }
            }
            if (evicted) {
                g_faction_resident[f] = 0;
                all_foreign_resident = 0;
                hf->log(self, "CHAOS_PRELOAD_WATCHDOG: faction=%s package_evicted=1 re_streaming=1",
                        chaos_faction_names[f]);
            }
        }
        if (all_foreign_resident) {
            SendClientStatusIfNeeded(cur_state, ChaosRequiredClientMask(native));
            ReportPreloadStatus(cur_state, session.role, d12, 1);
            return;
        }
    }

    int is_prepare = (cur_state == HF_STATE_PREPARE_MISSION);
    int req_budget = CHAOS_MAX_PRELOAD_PKGS * CHAOS_FACTIONS;
    if (pace_requests) {
        float settle_s = is_prepare ? CHAOS_PRELOAD_SETTLE_PREPARE_S : CHAOS_PRELOAD_SETTLE_S;
        float rate_s   = is_prepare ? CHAOS_PRELOAD_RATE_PREPARE_S   : CHAOS_PRELOAD_RATE_PER_S;
        g_preload_mission_time += dt;
        if (g_preload_mission_time < settle_s) {
            SendClientStatusIfNeeded(cur_state, ChaosRequiredClientMask(native));
            ReportPreloadStatus(cur_state, session.role, d12, 0);
            return;
        }
        g_preload_tokens += dt * rate_s;
        float max_burst = is_prepare ? 2.0f : ((dt >= 0.25f) ? 6.0f : 3.0f);
        if (g_preload_tokens > max_burst) g_preload_tokens = max_burst;
        req_budget = (int)g_preload_tokens;
    }

    uintptr_t pkg_sys = 0, map_entries_addr = 0;
    uint32_t map_cap = 0;
    uint64_t empty_key = 0;
    uint8_t* map_buf = ChaosReadRefMapBuffer(gbase, &pkg_sys, &map_entries_addr, &map_cap, &empty_key);
    if (g_ship_release_retries && g_chaos_owned_pkg_count) return;
    int ready_count = 0;
    int block_next_faction = 0;
    for (int f = 0; f < CHAOS_FACTIONS; f++) {
        if (f == native) continue;

        if (!block_next_faction) {
            BuildPreloadList(gbase, f);

            /* Smoke flare package for Bot dropship arrivals (in HF_STATE_MISSION only; managed via Chaos refmap, never hf->load_package). */
            if (!is_prepare && f == CHAOS_BOTS && !g_bot_smoke_resident) {
                uint64_t smoke_pkg = CHAOS_PKG_G3_SMOKE;
                (void)ChaosEnsureOwnedAuxBundle(gbase, ebase, esize, &smoke_pkg, 1,
                                               &g_bot_smoke_requested, &g_bot_smoke_resident);
                if (!ChaosStreamCurrent(preload_epoch)) goto retired_preload;
                if (map_buf &&
                    !ChaosRefreshRefMap(gbase,pkg_sys,map_entries_addr,map_cap,empty_key,map_buf))
                    goto retired_preload;
            }

            if (map_buf && g_preload_built[f]) {
                for (int i = 0; i < g_preload_count[f]; i++) {
                    if (g_preload_requested[f][i]) continue;
                    uint64_t pkg_id = g_preload_pkgs[f][i];
                    int pkg_state = PackageStateExe(ebase, esize, pkg_id);
                    if (!ChaosStreamCurrent(preload_epoch)) goto retired_preload;
                    /* Already resident in Stingray PackageManager: no request or token needed. */
                    if (pkg_state == 2) {
                        ChaosSetOwnedPkgEvicted(pkg_id, 0u);
                        g_preload_requested[f][i] = 1;
                        continue;
                    }
                    /* Shared package already requested by an earlier Chaos faction in this mission and not evicted:
                     * mark requested without touching pkg_sys or falsely triggering REARM while still queued! */
                    if (ChaosOwnsPkg(pkg_id) && !ChaosOwnedPkgEvicted(pkg_id)) {
                        g_preload_requested[f][i] = 1;
                        continue;
                    }
                    if (pace_requests && req_budget <= 0) break;
                    uint32_t used = 0, slot_idx = 0xFFFFFFFFu;
                    uint64_t refcnt = 0ULL;
                    int already = 0;
                    if (!ChaosRefMapInspect(map_buf, map_cap, empty_key, pkg_id,
                                            &used, &already, &slot_idx, &refcnt)) {
                        if (!g_preload_refmap_warned[f]) {
                            g_preload_refmap_warned[f] = 1;
                            hf->log(self, "CHAOS_PRELOAD_REFUSED: faction=%s pkg=%016llx reason=refmap_75pct used=%u cap=%u",
                                    chaos_faction_names[f], (unsigned long long)pkg_id, used, map_cap);
                        }
                        break;
                    }
                    if (ChaosOwnsPkg(pkg_id)) {
                        /* A pending or shared request never authorizes a decrement. */
                        if (pkg_state!=0 || refcnt>1u) {
                            if (pkg_state<0) break;
                            ChaosSetOwnedPkgEvicted(pkg_id,0);
                            g_preload_requested[f][i]=1;
                            continue;
                        }
                        int held=already && refcnt==1u;
                        if (!ChaosDropEvictedClaim(gbase,pkg_sys,pkg_id,held)) goto retired_preload;
                        if (held && (!ChaosRefreshRefMap(gbase,pkg_sys,map_entries_addr,map_cap,empty_key,map_buf) ||
                            !ChaosRefMapInspect(map_buf,map_cap,empty_key,pkg_id,&used,&already,&slot_idx,&refcnt)))
                            goto retired_preload;
                        hf->log(self,"CHAOS_PRELOAD_REARM: faction=%s pkg=%016llx released=%d",
                                chaos_faction_names[f],(unsigned long long)pkg_id,held);
                    }
                    if (!ChaosStreamCurrent(preload_epoch) ||
                        !ChaosRequestMissionPackage(gbase,pkg_sys,pkg_id)) goto retired_preload;
                    if (pace_requests) {
                        --req_budget;
                        g_preload_tokens -= 1.0f;
                        if (g_preload_tokens < 0.0f) g_preload_tokens = 0.0f;
                    }
                    if (!ChaosRefreshRefMap(gbase,pkg_sys,map_entries_addr,map_cap,empty_key,map_buf))
                        goto retired_preload;
                    g_preload_requested[f][i] = 1;
                }
            }
        }

        if (g_preload_built[f] && !g_faction_resident[f]) {
            int res = 0, idle = 0;
            int loaded=CheckFactionResidency(gbase, ebase, esize, f, &res, &idle);
            if (!ChaosStreamCurrent(preload_epoch)) goto retired_preload;
            if (loaded) {
                g_faction_resident[f] = 1;
                if (!g_preload_ready_logged[f]) {
                    g_preload_ready_logged[f] = 1;
                    hf->log(self, "CHAOS_PRELOAD_READY: faction=%s resident=%d/%d idle=%d host=%d state=%u",
                            chaos_faction_names[f], res, g_preload_count[f], idle, Host(), cur_state);
                }
            }
        }

        if (g_faction_resident[f]) {
            ++ready_count;
        } else if (pace_requests && !block_next_faction) {
            int all_req = g_preload_built[f] && g_preload_count[f] > 0;
            for (int i = 0; all_req && i < g_preload_count[f]; i++) {
                if (!g_preload_requested[f][i]) all_req = 0;
            }
            if (!all_req) {
                block_next_faction = 1;
            } else {
                g_preload_faction_wait[f] += dt;
                if (g_preload_faction_wait[f] < CHAOS_PRELOAD_FACTION_WAIT_S) {
                    block_next_faction = 1;
                }
            }
        }
    }

retired_preload:
    if (!ChaosStreamCurrent(preload_epoch)) return;

    SendClientStatusIfNeeded(cur_state, ChaosRequiredClientMask(native));

    ReportPreloadStatus(cur_state, session.role, d12, ready_count == 2);
}
/* Observation only: these reads NEVER call EntityAlive/CdAliasHealth/trace pruning.
 * History is local to descriptor identity and reset each mission; it grants no credit. */
typedef struct ChaosPopulationHealthCtx {ChaosBulkAliveCtx batch;uintptr_t generations;} ChaosPopulationHealthCtx;
typedef struct ChaosPopulationHealthHistory {uint64_t resource;uint32_t entity;uint8_t positive,killed,live;} ChaosPopulationHealthHistory;
typedef struct ChaosPopulationObservation {int raw[3],known_live[3],known_dead[3],unknown[3],possible[3];int context_generation,context_health;unsigned hash_reads_remaining;int hash_budget_exhausted;} ChaosPopulationObservation;
static ChaosPopulationHealthCtx g_population_health_ctx;
static ChaosPopulationHealthHistory g_population_health_history[UK_EM_MAX_DESCRIPTOR_CAP];
#define CHAOS_OBSERVATION_UNKNOWN 0
#define CHAOS_OBSERVATION_LIVE 1
#define CHAOS_OBSERVATION_DEAD 2
static void ChaosPreparePopulationHealth(ChaosPopulationHealthCtx* ctx)
{
    memset(ctx,0,sizeof *ctx);size_t esize=0,gsize=0;uintptr_t ebase=ExeBase(&esize),gbase=GameBase(&gsize),manager=0,generations=0;uint32_t size=0;
    ctx->batch.ebase=ebase;ctx->batch.esize=esize;ctx->batch.gbase=gbase;ctx->batch.gsize=gsize;
    if(ebase && esize>=CHAOS_EXE_ENTITIES_RVA+8u && ReadPtr(ebase+CHAOS_EXE_ENTITIES_RVA,&manager) &&
       ReadMem(manager+0x80u,&size,4) && size && ReadPtr(manager+0x88u,&generations)){
        uint32_t take=size<sizeof ctx->batch.gens?size:(uint32_t)sizeof ctx->batch.gens;
        if(ReadMem(generations,ctx->batch.gens,take)){ctx->batch.ent_size=size;ctx->batch.gens_ok=1;ctx->generations=generations;}
    }
    uintptr_t hm=0,records=0;uint32_t cap=0;
    if(gbase && gsize>=CHAOS_HEALTH_RVA+8u && ReadPtr(gbase+CHAOS_HEALTH_RVA,&hm) &&
       ReadMem(hm+0x1020u,&cap,4) && cap && ReadPtr(hm+0x1058u,&records)){
        ctx->batch.hm=hm;ctx->batch.hm_records=records;ctx->batch.hm_cap=cap;ctx->batch.hm_ok=1;
    }
}
/* Same established HashFindU32 header/pair contract, one shared observation budget. */
static int ChaosPopulationHashFind(uintptr_t header,uint32_t key,uint32_t* out,unsigned* budget)
{
    if(!key || !*budget)return 0;--*budget;uint8_t h[20];uint64_t buckets=0;uint32_t cap=0,empty=0,mult=0;
    if(!ReadMem(header,h,sizeof h))return 0;memcpy(&buckets,h,8);memcpy(&cap,h+8,4);memcpy(&empty,h+12,4);memcpy(&mult,h+16,4);
    if(buckets<0x10000ull || !cap || cap>1048576u)return 0;uint32_t start=key*mult,limit=cap<4096u?cap:4096u;
    for(uint32_t i=0;i<limit;++i){if(!*budget)return 0;--*budget;uint32_t pair[2];
        if(!ReadMem((uintptr_t)(buckets+(uint64_t)((start+i)%cap)*8u),pair,sizeof pair))return 0;
        if(pair[0]==key){if(pair[1]==UINT32_MAX)return 0;*out=pair[1];return 1;}if(pair[0]==empty)return 0;
    }return 0;
}
static int ChaosPopulationHealthRead(const ChaosPopulationHealthCtx* ctx,uint32_t entity,int prior_positive,int killed,unsigned* hash_budget)
{
    if(!entity || entity==UINT32_MAX || !ctx->batch.gens_ok)return CHAOS_OBSERVATION_UNKNOWN;
    uint32_t index=entity&0x3fffffu;uint8_t expected=(uint8_t)((entity>>22)&0xffu),generation=0;
    if(index>=ctx->batch.ent_size)return CHAOS_OBSERVATION_UNKNOWN;
    if(index<sizeof ctx->batch.gens)generation=ctx->batch.gens[index];
    else if(!ReadMem(ctx->generations+index,&generation,1))return CHAOS_OBSERVATION_UNKNOWN;
    if(generation!=expected)return CHAOS_OBSERVATION_UNKNOWN;
    int32_t hp=0;uint32_t life=0,hidx=0;int health=0;
    if(ctx->batch.hm_ok && ChaosPopulationHashFind(ctx->batch.hm+0x1030u,entity,&hidx,hash_budget) && hidx<ctx->batch.hm_cap &&
       ReadMem(ctx->batch.hm_records+(uintptr_t)hidx*0x1b8u+0x14u,&hp,4) &&
       ReadMem(ctx->batch.hm_records+(uintptr_t)hidx*0x1b8u+0x19cu,&life,4))health=1;
    /* Same full generation after the read; no stale-record death classification. */
    if(!ReadMem(ctx->generations+index,&generation,1) || generation!=expected)return CHAOS_OBSERVATION_UNKNOWN;
    if(health && hp>0 && life<2u)return CHAOS_OBSERVATION_LIVE;
    if(killed || (health && prior_positive && (hp<=0 || life>=2u)))return CHAOS_OBSERVATION_DEAD;
    return CHAOS_OBSERVATION_UNKNOWN; /* initialzero/healthless/unreadable is not death */
}
static int ChaosBuildPopulationObservation(ChaosPopulationObservation* out)
{
    memset(out,0,sizeof *out);if(!g_em_snap.valid)return 0;
    ChaosPreparePopulationHealth(&g_population_health_ctx);out->context_generation=g_population_health_ctx.batch.gens_ok;out->context_health=g_population_health_ctx.batch.hm_ok;
    unsigned hash_budget=4096u;
    for(uint32_t i=0;i<g_em_snap.em_cap;++i){const uint8_t* row=g_em_snap.raw+(size_t)i*UK_EM_DESCRIPTOR_STRIDE;uint64_t resource=0;uint32_t entity=0;
        memcpy(&resource,row,8);memcpy(&entity,row+8,4);int f=ChaosEnemyFamilyEx(resource);
        if(!entity || entity==UINT32_MAX || entity==g_em_snap.invalid_entity || f<0 || ChaosIsProvenNonWalkingResource(resource))continue;
        ChaosPopulationHealthHistory* history=&g_population_health_history[i];
        if(history->entity!=entity || history->resource!=resource){memset(history,0,sizeof *history);history->entity=entity;history->resource=resource;}
        int state=ChaosPopulationHealthRead(&g_population_health_ctx,entity,history->positive,history->killed,&hash_budget);++out->raw[f];
        history->live = state == CHAOS_OBSERVATION_LIVE;
        if(state==CHAOS_OBSERVATION_LIVE){++out->known_live[f];history->positive=1;history->killed=0;}
        else if(state==CHAOS_OBSERVATION_DEAD)++out->known_dead[f];else ++out->unknown[f];
        if(state!=CHAOS_OBSERVATION_DEAD)++out->possible[f];
    }out->hash_reads_remaining=hash_budget;out->hash_budget_exhausted=hash_budget==0;return 1;
}
/* Once any remote peer / co-op role is observed during a mission, never flip solo-only
 * owned_* aliases or solo D12 ground grace ON mid-mission if a peer disconnects (prevents
 * 64-entry [game.dll+0x33264D0] cache overflow at game.dll+0x9017EB and spurious grace pauses). */
static int g_coop_seen_in_mission = 0;
static int g_coop_latch_logged = 0;

static void ChaosUpdateCoopSeenInMission(uintptr_t gbase)
{
    if (g_coop_seen_in_mission || !hf || !self || !hf->game_state || !hf->session) return;
    if (hf->game_state(self) != HF_STATE_MISSION) return;
    HfSession sess = {0};
    sess.role = UINT32_MAX;
    hf->session(self, &sess);
    int coop_now = (sess.role == HF_SESSION_HOST || sess.role == HF_SESSION_JOINER);
    if (!coop_now && gbase) {
        /* Even a partially populated squad precludes solo-only ownership. */
        uintptr_t pm = 0;
        if (ChaosDeclaredPlayers(gbase, &pm) > 1) coop_now = 1;
    }
    if (coop_now) {
        g_coop_seen_in_mission = 1;
        if (!g_coop_latch_logged && hf->log) {
            g_coop_latch_logged = 1;
            hf->log(self, "CHAOS_COOP_MISSION_LATCH: latched=1 role=%u reason=prevent_midmission_solo_alias_flip",
                    (unsigned)sess.role);
        }
    }
}

/* D12 observation is separate from private-alias admission and SDK17 registration. */
static int ChaosD12HealthSelection(uintptr_t gbase)
{
    ChaosUpdateCoopSeenInMission(gbase);
    if (g_coop_seen_in_mission) return 0;
    if(!hf || hf->version<17u || !hf->game_state || !hf->session || !Host() ||
       hf->game_state(self)!=HF_STATE_MISSION || !config.enabled ||
       ChaosLiveMissionDifficulty(gbase)!=12 || !ChaosIsUltrakillActiveInMission(gbase))return 0;
    HfSession session={0};session.role=UINT32_MAX;hf->session(self,&session);
    return session.role==HF_SESSION_SOLO;
}
/* Explicit soloD12 gear window. Existing actors/native damage remain untouched. */
typedef struct ChaosD12GroundGrace {uint32_t avatar;double until;int ready;} ChaosD12GroundGrace;
static ChaosD12GroundGrace g_d12_ground_grace;
static void ChaosUpdateD12GroundGrace(uintptr_t gbase,const uint32_t* avatars,int living)
{
    if(!ChaosD12HealthSelection(gbase))return;
    g_d12_ground_grace.ready=living==1 && avatars && avatars[0] && avatars[0]!=UINT32_MAX;
    if(!g_d12_ground_grace.ready)return;
    if(g_d12_ground_grace.avatar!=avatars[0]){
        g_d12_ground_grace.avatar=avatars[0];int seconds=config.grace>30?config.grace:30;
        g_d12_ground_grace.until=clock_state.age+seconds;
        if(clock_state.next<g_d12_ground_grace.until)clock_state.next=g_d12_ground_grace.until;
        hf->log(self,"CHAOS_D12_GROUND_GRACE: avatar=%u age=%.3f until=%.3f seconds=%d reason=fresh_living_full_avatar native_damage_unchanged=1",avatars[0],clock_state.age,g_d12_ground_grace.until,seconds);
    }
}
static int ChaosD12GroundGraceActive(uintptr_t gbase)
{
    ChaosUpdateCoopSeenInMission(gbase);
    if (g_coop_seen_in_mission) return 0;
    /* A transient unknown live-difficulty read cannot bypass an already-owned
     * soloD12 window. Positive nonD12, oldSDK and co-op retain baseline behavior. */
    if(g_d12_ground_grace.avatar && hf && hf->version>=17u && hf->session && hf->game_state &&
       hf->game_state(self)==HF_STATE_MISSION && config.enabled && ChaosLiveMissionDifficulty(gbase)<=0){
        HfSession session={0};session.role=UINT32_MAX;hf->session(self,&session);if(session.role==HF_SESSION_SOLO)return 1;
    }
    return ChaosD12HealthSelection(gbase) && (!g_d12_ground_grace.ready || !isfinite(clock_state.age) || clock_state.age<g_d12_ground_grace.until);
}
typedef struct ChaosD12ObservationCache {ChaosPopulationObservation view;uint64_t capture,builds,hits;int valid;double log_age,observed_age;} ChaosD12ObservationCache;
static ChaosD12ObservationCache g_d12_observation_cache;
static int ChaosReadD12Observation(ChaosPopulationObservation* out)
{
    if(!g_em_snap.valid){g_d12_observation_cache.valid=0;return 0;}
    if(!g_d12_observation_cache.valid || g_d12_observation_cache.capture!=g_em_capture_serial){
        if(!ChaosBuildPopulationObservation(&g_d12_observation_cache.view))return 0;
        g_d12_observation_cache.capture=g_em_capture_serial;g_d12_observation_cache.valid=1;g_d12_observation_cache.observed_age=clock_state.age;++g_d12_observation_cache.builds;
    }else ++g_d12_observation_cache.hits;
    *out=g_d12_observation_cache.view;
    /* Existing health capture only. A gap is unknown, never filled from stale observations. */
    if(hf && hf->log && clock_state.age>=g_journal.next_sample &&
       g_d12_observation_cache.observed_age==clock_state.age &&
       g_journal.last_capture!=g_em_capture_serial){
        g_journal.next_sample=clock_state.age+1.0;
        g_journal.last_capture=g_em_capture_serial;
        hf->log(self,"CHAOS_LEDGER_LIVE: epoch=%u age=%.3f capture=%llu sampled=%.3f known_live=%d,%d,%d unknown=%d,%d,%d health=%d queue=%u seats=%d,%d,%d alias_debt=%u",
            g_mission_epoch,clock_state.age,(unsigned long long)g_em_capture_serial,g_em_snap.captured_age,
            out->known_live[0],out->known_live[1],out->known_live[2],out->unknown[0],out->unknown[1],out->unknown[2],out->context_health,
            g_spawn_queue.count,g_tracker.reserved[0],g_tracker.reserved[1],g_tracker.reserved[2],CdAliasOutstanding(&g_owned_alias));
    }
    if(clock_state.age<g_d12_observation_cache.log_age || clock_state.age-g_d12_observation_cache.log_age>=15.0){
        g_d12_observation_cache.log_age=clock_state.age;
        hf->log(self,"CHAOS_D12_HEALTH_CACHE: capture=%llu builds=%llu hits=%llu capture_age=%.3f observed_age=%.3f hash_reads_used=%u hash_read_limit=4096 capture_cached_health=1 deferred_cached=0 ledger_retired=0",
            (unsigned long long)g_em_capture_serial,(unsigned long long)g_d12_observation_cache.builds,(unsigned long long)g_d12_observation_cache.hits,g_em_snap.captured_age,g_d12_observation_cache.observed_age,4096u-out->hash_reads_remaining);
    }
    return 1;
}
static void ChaosPopulationObserveKill(uint32_t entity)
{
    if(!g_em_snap.valid || !entity || entity==UINT32_MAX)return;
    for(uint32_t i=0;i<g_em_snap.em_cap;++i){const uint8_t* row=g_em_snap.raw+(size_t)i*UK_EM_DESCRIPTOR_STRIDE;uint32_t eid=0;uint64_t resource=0;memcpy(&eid,row+8,4);memcpy(&resource,row,8);
        if(eid!=entity || ChaosEnemyFamilyEx(resource)<0)continue;ChaosPopulationHealthHistory* history=&g_population_health_history[i];
        if(history->entity!=eid || history->resource!=resource){memset(history,0,sizeof *history);history->entity=eid;history->resource=resource;}history->killed=1;
    }
}


static void ReportPreloadStatus(unsigned cur_state, unsigned role, int active_d12, int ready)
{
    /* SetStatusOnce deduplicates unchanged text. No timer, extra session
     * query or ledger mutation on the resident/watchdog paths. */
    if (!ready)
        SetStatusOnce("Preloading foreign Chaos packages...");
    else if (role != HF_SESSION_SOLO && role != HF_SESSION_HOST)
        SetStatusOnce("Chaos client: foreign packages resident");
    else if (cur_state == HF_STATE_PREPARE_MISSION)
        SetStatusOnce("Chaos Invasions: foreign packages ready for landing");
    else if (role == HF_SESSION_SOLO && active_d12 && !g_coop_seen_in_mission &&
             hf->version >= 17u && config.enabled && g_owned_alias.initialized &&
             (!g_owned_alias.enabled || g_owned_alias.blocked || g_owned_alias.ambiguous ||
              g_owned_alias.death_count >= CD_ALIAS_DEATH_LIMIT)) {
        /* CdAliasBoundary preserves the sticky flags and terminal history.
         * Temporary actor counts, reservations and mission budgets do not
         * prove a process-lifetime block. Registration failures may recur. */
        if (g_owned_alias.enabled)
            SetStatusOnce("Chaos solo D12: limited ground arrivals. Restart the game to retry.");
        else
            SetStatusOnce("Chaos solo D12: limited ground arrivals (registration unavailable)");
    } else
        SetStatusOnce("Chaos Invasions active (foreign factions ready)");
}

#ifdef CHAOS_UNIT_TEST
static void PreloadForeignFactionPackages(uintptr_t gbase, uintptr_t ebase, size_t esize, float dt, unsigned cur_state)
{
    PreloadForeignFactionPackagesPaced(gbase, ebase, esize, dt, cur_state, 0);
}
#endif

/* ---- Ground Anchor Finder -------------------------------------------------------------------------------------- */

static int EntityHasHealthRecord(uintptr_t gbase, size_t gsize, uint32_t entity)
{
    if (!gbase || gsize < CHAOS_HEALTH_RVA + 8u || !entity || entity == 0xFFFFFFFFu) return 0;
    uintptr_t hm = 0, records = 0;
    uint32_t hidx = 0;
    return ReadPtr(gbase + CHAOS_HEALTH_RVA, &hm) &&
           HashFindU32(hm + 0x1030u, entity, &hidx) &&
           hidx < ReadU32(hm + 0x1020u, 0u) &&
           ReadPtr(hm + 0x1058u, &records);
}

static void PruneStaleTrackedUnits(uintptr_t gbase, size_t gsize,
                                   const float (*living_pos)[3], int living_players,
                                   double now_age)
{
    int changed = 0;
    unsigned missing=0,stranded=0;
    int check_health = 1;
#ifdef CHAOS_UNIT_TEST
    if (g_mock.alive_override) check_health = 0;
#endif
    int is_uk = ChaosIsUltrakillActiveInMission(gbase);
    float stranded_r = is_uk ? 320.0f : 150.0f;
    double stranded_age = is_uk ? 45.0 : 180.0;
    int limit = (g_tracker.high_water > 0 && g_tracker.high_water <= CHAOS_MAX_TRACKED)
                ? g_tracker.high_water : CHAOS_MAX_TRACKED;
    for (int i = 0; i < limit; i++) {
        ChaosTrackedUnit* u = &g_tracker.units[i];
        if (!u->active) continue;
        double age = now_age - u->spawn_age;
        if (age < 0.0) age = 0.0;

        if (check_health && gbase && gsize >= CHAOS_HEALTH_RVA + 8u) {
            if (!u->saw_health) {
                if (EntityHasHealthRecord(gbase, gsize, u->entity)) {
                    u->saw_health = 1u;
                } else if (age >= 5.0) {
                    ++missing;
                    u->active = 0u;
                    changed = 1;
                    continue;
                }
            }
        }

        if (living_players > 0 && age >= stranded_age && gbase) {
            float pos[3] = {0.0f, 0.0f, 0.0f};
            if (EntityPosition(gbase, u->entity, pos)) {
                float min_d2 = 1e30f;
                for (int p = 0; p < living_players; p++) {
                    float dx = pos[0] - living_pos[p][0];
                    float dy = pos[1] - living_pos[p][1];
                    float d2 = dx * dx + dy * dy;
                    if (d2 < min_d2) min_d2 = d2;
                }
                if (min_d2 > stranded_r * stranded_r) {
                    ++stranded;
                    u->active = 0u;
                    changed = 1;
                }
            }
        }
    }
    if (changed) ChaosTrackerRecount(&g_tracker);
    if (missing || stranded) hf->log(self,"CHAOS_PRUNE: missing_health=%u stranded=%u",missing,stranded);
}

static int ChaosEnemyFamilyEx(uint64_t resource);

/* Optional positive-death reclamation only: ordinary tracked age180/>500m,
 * emergency walking>=660/>260m, up to32. Living/unknown actors remain counted
 * even under pressure; unchanged capacity gates may consequently defer spawns. */
/* Optional recycler: positive death evidence only; observation cannot retire ownership.
 * Missing/initial-zero/stale/full-ID reuse is UNKNOWN, never a pressure override.
 * At most128 candidate observations and4096 hash reads per pass. */
typedef struct ChaosRecycleDeathPass {
    ChaosPopulationHealthCtx health;
    uintptr_t records;
    unsigned checks, hash_budget, live, unknown, dead;
    int tracked_poll;
    uint32_t tracked_index;
    uint64_t tracked_resource;
} ChaosRecycleDeathPass;
typedef struct ChaosRecycleIdentityHistory {
    uint8_t descriptor[UK_EM_DESCRIPTOR_STRIDE];
    uint8_t positive,killed,retiring;
    double still_since, last_sample, behind_since;
    float anchor[3];
    int32_t hp;
} ChaosRecycleIdentityHistory;
static ChaosRecycleIdentityHistory g_recycle_history[UK_EM_MAX_DESCRIPTOR_CAP];
static ChaosRecycleIdentityHistory* ChaosRecycleHistoryAt(uint32_t index,const uint8_t* row)
{
    ChaosRecycleIdentityHistory* history=&g_recycle_history[index];
    if(memcmp(history->descriptor,row,UK_EM_DESCRIPTOR_STRIDE)!=0){memset(history,0,sizeof *history);memcpy(history->descriptor,row,UK_EM_DESCRIPTOR_STRIDE);}
    return history;
}
/* Stricter than population observation: even a kill witness cannot replace a
 * successful CURRENT health read. No change to the general observer contract. */
static int ChaosRecycleHealthRead(const ChaosPopulationHealthCtx* ctx,uint32_t entity,
                                  const ChaosRecycleIdentityHistory* history,unsigned* budget)
{
    uint32_t index=entity&0x3fffffu,hidx=0,life=0;uint8_t generation=0,expected=(uint8_t)((entity>>22)&0xffu);int32_t hp=0;
    if(!entity || entity==UINT32_MAX || !ctx->batch.gens_ok || !ctx->batch.hm_ok || index>=ctx->batch.ent_size ||
       !ReadMem(ctx->generations+index,&generation,1) || generation!=expected ||
       !ChaosPopulationHashFind(ctx->batch.hm+0x1030u,entity,&hidx,budget) || hidx>=ctx->batch.hm_cap ||
       !ReadMem(ctx->batch.hm_records+(uintptr_t)hidx*0x1b8u+0x14u,&hp,4) ||
       !ReadMem(ctx->batch.hm_records+(uintptr_t)hidx*0x1b8u+0x19cu,&life,4) ||
       !ReadMem(ctx->generations+index,&generation,1) || generation!=expected)return CHAOS_OBSERVATION_UNKNOWN;
    if(hp>0 && life<2u)return CHAOS_OBSERVATION_LIVE;
    if(history->killed || history->positive)return CHAOS_OBSERVATION_DEAD;
    return CHAOS_OBSERVATION_UNKNOWN;
}
static void ChaosRecycleObserveKill(uint32_t entity)
{
    if(!g_em_snap.valid || !entity || entity==UINT32_MAX)return;
    CdEmLayout layout=cd_em_resolve_hf(GameBase(NULL),hf ? hf->read : NULL);
    uintptr_t records=cd_em_records_base(g_em_snap.em_root,layout.records_offset);if(!records)return;
    for(uint32_t i=0;i<g_em_snap.em_cap;++i){
        const uint8_t* row=g_em_snap.raw+(size_t)i*UK_EM_DESCRIPTOR_STRIDE;uint32_t eid=0;uint64_t resource=0;memcpy(&eid,row+8,4);memcpy(&resource,row,8);
        if(eid!=entity || ChaosEnemyFamilyEx(resource)<0)continue;uint8_t current[UK_EM_DESCRIPTOR_STRIDE];
        if(ReadMem(records+(size_t)i*UK_EM_DESCRIPTOR_STRIDE,current,sizeof current) && !memcmp(current,row,sizeof current))ChaosRecycleHistoryAt(i,row)->killed=1;
    }
}
static void ChaosPrepareRecycleDeathPass(ChaosRecycleDeathPass* pass,uintptr_t gbase)
{
    memset(pass,0,sizeof *pass);pass->hash_budget=4096u;
    ChaosPreparePopulationHealth(&pass->health);
    CdEmLayout layout=cd_em_resolve_hf(gbase,hf ? hf->read : NULL);
    pass->records=cd_em_records_base(g_em_snap.em_root,layout.records_offset);
}
static int ChaosRecyclePositiveDeathAt(ChaosRecycleDeathPass* pass,uint32_t entity,uint32_t index)
{
    if(pass->checks>=128u || !pass->records){++pass->unknown;return 0;}++pass->checks;
    /* The emergency descriptor walk already knows the exact slot. */
    uint32_t end=index<g_em_snap.em_cap ? index+1 : g_em_snap.em_cap;
    for(uint32_t i=index==UINT32_MAX ? 0 : index;i<end;++i){
        const uint8_t* row=g_em_snap.raw+(size_t)i*UK_EM_DESCRIPTOR_STRIDE;
        uint32_t eid=0;uint64_t resource=0;memcpy(&eid,row+8,4);memcpy(&resource,row,8);
        if(eid!=entity || ChaosEnemyFamilyEx(resource)<0)continue;
        uint8_t current[UK_EM_DESCRIPTOR_STRIDE];
        if(!ReadMem(pass->records+(size_t)i*UK_EM_DESCRIPTOR_STRIDE,current,sizeof current) ||
           memcmp(current,row,sizeof current)!=0){++pass->unknown;return 0;}
        ChaosRecycleIdentityHistory* history=ChaosRecycleHistoryAt(i,row);
        int state=ChaosRecycleHealthRead(&pass->health,entity,history,&pass->hash_budget);
        if(state==CHAOS_OBSERVATION_LIVE){history->positive=1;history->killed=0;++pass->live;return 0;}
        if(state!=CHAOS_OBSERVATION_DEAD){++pass->unknown;return 0;}
        /* Revalidate full descriptor identity after the health read as well. */
        if(!ReadMem(pass->records+(size_t)i*UK_EM_DESCRIPTOR_STRIDE,current,sizeof current) ||
           memcmp(current,row,sizeof current)!=0){++pass->unknown;return 0;}
        pass->tracked_resource = history->positive && !history->killed ? resource : 0;
        pass->tracked_index = i;
        ++pass->dead;return 1;
    }
    ++pass->unknown;return 0;
}
static int ChaosRecyclePositiveDeath(ChaosRecycleDeathPass* pass,uint32_t entity)
{
    return ChaosRecyclePositiveDeathAt(pass,entity,UINT32_MAX);
}

static int ChaosSameTrackedActor(uint32_t epoch,uintptr_t root,const ChaosTrackedUnit* slot,
                                 const ChaosTrackedUnit* original)
{
    return ChaosStreamCurrent(epoch) && g_em_snap.valid && g_em_snap.em_root==root &&
           slot->active && slot->entity==original->entity && slot->faction==original->faction &&
           slot->spawn_age==original->spawn_age;
}

/* An approved tracked removal can fall between tracker polls. Offer at most
 * one qualified actor an independent final read. Recycler observations and
 * removal are never death credit. A conflicting read vetoes this removal. */
static int ChaosFinalTrackerPoll(ChaosRecycleDeathPass* pass,uintptr_t gbase,uint32_t epoch,uintptr_t root,
                                 const ChaosTrackedUnit* slot,const ChaosTrackedUnit* original)
{
    if(pass->tracked_poll || !pass->tracked_resource || !g_d12_owned_ever || !g_owned_alias.enabled ||
       g_owned_alias.ambiguous || g_owned_alias.blocked || !g_owned_alias.identity_count ||
       !g_normal_ownership_known || g_coop_seen_in_mission || !ReadyPhase() ||
       state!=HF_STATE_MISSION || !config.enabled || g_last_mission_live_diff!=12)return 1;
    if(CdAliasFamily(&g_owned_alias,pass->tracked_resource)!=(int)original->faction)return 1;
    const uint32_t eid=original->entity;
    int i=CdAliasFind(&g_owned_alias,eid);
    if(i<0)return 1;
    CdAliasIdentity id=g_owned_alias.identities[i];
    if(id.detached || id.status!=1 || !id.seen_alive || id.faction!=original->faction)return 1;

    pass->tracked_poll=1;
    size_t offset=(size_t)pass->tracked_index*UK_EM_DESCRIPTOR_STRIDE;
    uintptr_t address=pass->records+offset;
    uint8_t expected[UK_EM_DESCRIPTOR_STRIDE],current[UK_EM_DESCRIPTOR_STRIDE],gen=0;
    memcpy(expected,g_em_snap.raw+offset,sizeof expected);
    ChaosFinalHealth fresh={0};
    if(!D12OwnedScope(gbase) || !ChaosSameTrackedActor(epoch,root,slot,original) ||
       ChaosReadEntityAlive(eid,NULL,&fresh) || !fresh.generation ||
       !ChaosSameTrackedActor(epoch,root,slot,original) || !EntityAuthorityAllowed(eid,1u) ||
       !D12OwnedScope(gbase) || !ChaosSameTrackedActor(epoch,root,slot,original) ||
       !ReadMem(fresh.generation,&gen,1) || gen!=(uint8_t)(eid>>22) ||
       !ReadMem(address,current,sizeof current) || memcmp(expected,current,sizeof current) ||
       !ChaosSameTrackedActor(epoch,root,slot,original) || !ReadyPhase() ||
       !g_owned_alias.enabled || g_owned_alias.ambiguous || g_owned_alias.blocked ||
       (unsigned)i>=g_owned_alias.identity_count || memcmp(&id,&g_owned_alias.identities[i],sizeof id))return 0;
    CdAliasHealth(&g_owned_alias,eid,fresh.hp,fresh.life);
    return 1;
}

/* Independent of the dead-only pressure recycler. Only our private solo
 * infantry can be retired alive. A missed observation, combat damage or
 * travel beyond a small jitter radius starts the entire trial over. The
 * avatar's forward axis is a conservative view proxy, not a camera query. */
static double g_patrol_next, g_patrol_cooldown;
static uint32_t g_patrol_cursor;
static uintptr_t g_patrol_root;
static int ChaosBehindAvatar(uintptr_t game, uint32_t avatar, const float pos[3])
{
    float p[3],q[4];
    if (ChaosPoseSample(game,avatar,p,q)<=0) return 0;
    float len=q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3];
    if (!(len>.9f && len<1.1f)) return 0;
    float fx=2*(q[0]*q[1]-q[3]*q[2])/len, fy=1-2*(q[0]*q[0]+q[2]*q[2])/len;
    float x=pos[0]-p[0],y=pos[1]-p[1],d2=x*x+y*y;
    return d2>260*260 && isfinite(d2) && x*fx+y*fy<-.65f*sqrtf(d2);
}
static int ChaosStillNear(const float a[3], const float b[3])
{
    float x=a[0]-b[0],y=a[1]-b[1],z=a[2]-b[2];
    return x*x+y*y+z*z<=2.5f*2.5f;
}
static void ChaosRetireStalledInfantry(uintptr_t game, uint32_t avatar, const float player[3])
{
    double now=clock_state.age;
    if (!landed || !avatar || !g_pins_ok || !g_em_snap.valid || !ChaosWorkOpen() ||
        !g_owned_alias.enabled || !g_owned_alias.identity_count || !g_normal_ownership_known ||
        g_owned_alias.ambiguous || g_owned_alias.blocked || g_coop_seen_in_mission ||
        g_normal_migration_block || !HasAuthorityApi() || now<g_patrol_next ||
        !isfinite(now) || !Host() || !config.enabled || !ReadyPhase()) return;
    g_patrol_next=now+.25;
    uintptr_t root=g_em_snap.em_root;
    if (g_patrol_root!=root) {
        if (g_patrol_root) memset(g_recycle_history,0,sizeof g_recycle_history);
        g_patrol_root=root;
    }
    uint32_t cap=g_em_snap.em_cap,epoch=g_mission_epoch;
    if (!root || !cap || cap>UK_EM_MAX_DESCRIPTOR_CAP) return;
    /* At most 32 pose lookups/slice and one removal every two seconds. */
    unsigned budget=32;
    for (unsigned step=0;step<cap && budget && ChaosStreamCurrent(epoch);++step) {
        uint32_t i=g_patrol_cursor++%cap;
        const uint8_t* row=g_em_snap.raw+(size_t)i*UK_EM_DESCRIPTOR_STRIDE;
        uint64_t res;uint32_t eid;
        memcpy(&res,row,8);memcpy(&eid,row+8,4);
        if ((row[0x14]&3)!=1 || !res || !eid || eid==UINT32_MAX || eid==g_em_snap.invalid_entity) continue;
        int slot=0;
        while (slot<CD_ALIAS_N && g_owned_alias.resources[slot]!=res) ++slot;
        if (slot==CD_ALIAS_N || kCdAliasSpecs[slot].size>1 || kCdAliasSpecs[slot].mark ||
            ChaosIsProvenNonWalkingResource(kCdAliasSpecs[slot].base)) continue;
        int index=CdAliasFind(&g_owned_alias,eid);
        if (index<0) continue;
        CdAliasIdentity id=g_owned_alias.identities[index];
        if (id.detached || id.status!=1 || !id.seen_alive || id.faction!=slot%3) continue;
        ChaosRecycleIdentityHistory* h=ChaosRecycleHistoryAt(i,row);
        if (h->retiring) continue;
        --budget;
        float pos[3];
        ChaosFinalHealth live={0};
        if (!EntityPosition(game,eid,pos) ||
            !((pos[0]-player[0])*(pos[0]-player[0])+(pos[1]-player[1])*(pos[1]-player[1])>260*260) ||
            !ChaosReadEntityAlive(eid,NULL,&live) || !live.generation || live.life!=0) {
            h->last_sample=0;
            continue;
        }
        if (!h->last_sample || now<=h->last_sample || now-h->last_sample>6.0 ||
            live.hp!=h->hp || !ChaosStillNear(h->anchor,pos)) {
            memcpy(h->anchor,pos,sizeof pos);
            h->still_since=now;
            h->behind_since=0;
            h->hp=live.hp;
        }
        h->last_sample=now;
        if (now-h->still_since<80) continue;
        if (!ChaosBehindAvatar(game,avatar,pos)) { h->behind_since=0;continue; }
        if (!h->behind_since) h->behind_since=now;
        if (now-h->still_since<90 || now-h->behind_since<8 || now<g_patrol_cooldown) continue;

        HfSession role={0};role.role=UINT32_MAX;
        if (!hf->session || !hf->game_state || hf->game_state(self)!=HF_STATE_MISSION) return;
        hf->session(self,&role);
        CdEmLayout layout=cd_em_resolve_hf(game,hf->read);
        uintptr_t current=0,rec=cd_em_record_at(root,layout.records_offset,i);
        uint8_t raw[UK_EM_DESCRIPTOR_STRIDE],gen;
        ChaosFinalHealth final={0};
        if (role.role!=HF_SESSION_SOLO || g_coop_seen_in_mission || !Host() ||
            hf->is_authority(self,eid)!=1 || !ChaosStreamCurrent(epoch) ||
            !ReadPtr(game+CHAOS_ENTITIES_RVA,&current) || root!=current || !rec || i>=layout.bounded_capacity ||
            !EntityPosition(game,eid,pos) || !ChaosStillNear(h->anchor,pos) || !ChaosBehindAvatar(game,avatar,pos) ||
            !ChaosReadEntityAlive(eid,NULL,&final) || final.generation!=live.generation ||
            final.hp!=h->hp || final.life!=0 || !ReadMem(final.generation,&gen,1) || gen!=(uint8_t)(eid>>22) ||
            !ReadMem(rec,raw,sizeof raw) || memcmp(raw,h->descriptor,sizeof raw) ||
            !g_normal_ownership_known || g_normal_migration_block || !g_owned_alias.enabled ||
            g_owned_alias.ambiguous || g_owned_alias.blocked || (unsigned)index>=g_owned_alias.identity_count ||
            memcmp(&id,&g_owned_alias.identities[index],sizeof id) || !ChaosStreamCurrent(epoch)) return;
        h->retiring=1;
        g_patrol_cooldown=now+2;
        g_em_snap.valid=0;
        CallRemoveEntity(game,(void*)root,eid);
        /* An enqueue is neither death evidence nor an alias credit. */
        hf->log(self,"CHAOS_STALLED_INFANTRY: eid=%u still_s=%.1f behind_s=%.1f requested=1 credit=0",
                eid,now-h->still_since,now-h->behind_since);
        return;
    }
}

static void RecycleFarEnemyStragglers(uintptr_t gbase, const float (*living_pos)[3], int living_players,
                                      double now_age, float dt)
{
    if (!Host() || !landed || living_players <= 0 || !gbase || !g_pins_ok) return;
    g_straggler_recycle_s += dt;
    ChaosRefreshEmSnapshot(gbase, now_age);
    if (!g_em_snap.valid || !g_em_snap.em_root) return;

    uint32_t walk_before = g_em_snap.walking_ai_slots;
    int emergency_shed = (walk_before >= UK_EMERGENCY_SHED_WALKING_AI) ? 1 : 0;
    if (!emergency_shed && g_straggler_recycle_s < 1.0f) return;
    if (!emergency_shed) g_straggler_recycle_s = 0.0f;

    const float thresh_r = emergency_shed ? UK_EMERGENCY_SHED_MIN_DIST_M : CHAOS_STRAGGLER_MAX_R_M;
    const float max_d2 = thresh_r * thresh_r;
    const double min_age = emergency_shed ? 1.0 : 180.0;
    int budget = emergency_shed ? UK_EMERGENCY_SHED_MAX_PER_TICK : 12;
    int removed_this_call = 0;
    int tracker_changed = 0;
    const uint32_t epoch=g_mission_epoch;
    const uintptr_t root=g_em_snap.em_root;
    static ChaosRecycleDeathPass death_pass;
    ChaosPrepareRecycleDeathPass(&death_pass,gbase);

    int limit = (g_tracker.high_water > 0 && g_tracker.high_water <= CHAOS_MAX_TRACKED)
                ? g_tracker.high_water : CHAOS_MAX_TRACKED;
    /* Leave half the emergency observations for the descriptor walk. If the
     * tracked pass spent all hash reads or removals, give that walk first turn. */
    unsigned tracked_checks = emergency_shed ? 64u : 128u;
    if (emergency_shed && g_recycle_cursor.untracked_due) limit = 0;
    for (int k = 0; k < limit && budget > 0 && death_pass.checks < tracked_checks && death_pass.hash_budget; ++k) {
        if (g_recycle_cursor.tracked >= limit) g_recycle_cursor.tracked = 0;
        int i = g_recycle_cursor.tracked++;
        ChaosTrackedUnit* u = &g_tracker.units[i];
        if (!u->active) continue;
        double age = now_age - u->spawn_age;
        if (age < min_age) continue;
        float pos[3] = {0.0f, 0.0f, 0.0f};
        if (!EntityPosition(gbase, u->entity, pos)) continue;
        float min_d2 = 1e30f;
        for (int p = 0; p < living_players; ++p) {
            float dx = pos[0] - living_pos[p][0];
            float dy = pos[1] - living_pos[p][1];
            float d2 = dx * dx + dy * dy;
            if (d2 < min_d2) min_d2 = d2;
        }
        if (!(min_d2 > max_d2)) continue;
        const ChaosTrackedUnit original=*u;
        if (EntityAuthorityAllowed(original.entity, 1u) && ChaosRecyclePositiveDeath(&death_pass,original.entity)) {
            if (!ChaosSameTrackedActor(epoch,root,u,&original)) return;
            int allow=ChaosFinalTrackerPoll(&death_pass,gbase,epoch,root,u,&original);
            if (!ChaosSameTrackedActor(epoch,root,u,&original)) return;
            if (!allow) {
                if (tracker_changed) { ChaosTrackerRecount(&g_tracker); g_em_snap.valid=0; }
                return; /* A failed ownership check also ends this pass. */
            }
            CallRemoveEntity(gbase, (void*)root, original.entity);
            if (!ChaosSameTrackedActor(epoch,root,u,&original)) return;
            ChaosTraceRemoval(original.entity,emergency_shed ? "emergency_tracked" : "ordinary_straggler",sqrtf(min_d2),age);
            if (!ChaosSameTrackedActor(epoch,root,u,&original)) return;
            u->active = 0u;
            tracker_changed = 1;
            --budget;
            ++removed_this_call;
            ++g_ultrakill.stragglers_recycled_total;
        }
    }

    if (emergency_shed) g_recycle_cursor.untracked_due = !budget || !death_pass.hash_budget;
    if (emergency_shed && budget > 0 && death_pass.hash_budget) {
        uint32_t cap = g_em_snap.em_cap;
        for (uint32_t k = 0; k < cap && budget > 0 && death_pass.checks < 128u && death_pass.hash_budget; ++k) {
            if (g_recycle_cursor.untracked >= cap) g_recycle_cursor.untracked = 0;
            uint32_t idx = g_recycle_cursor.untracked++;
            const uint8_t* slot = g_em_snap.raw + (size_t)idx * UK_EM_DESCRIPTOR_STRIDE;
            uint64_t res = 0ULL;
            uint32_t eid = 0u;
            uint8_t flags = slot[0x14u];
            memcpy(&res, slot + 0u, 8);
            memcpy(&eid, slot + 8u, 4);
            if (!res || !eid || eid == 0xFFFFFFFFu || eid == g_em_snap.invalid_entity) continue;
            if ((flags & 1u) == 0u || (flags & 2u) != 0u) continue; /* locally owned live enemy only */
            if (ChaosIsProvenNonWalkingResource(res) || ChaosEnemyFamilyEx(res) < 0) continue;
            if (ChaosTrackerHasEntity(&g_tracker, eid)) continue;
            float pos[3] = {0.0f, 0.0f, 0.0f};
            if (!EntityPosition(gbase, eid, pos)) continue;
            float min_d2 = 1e30f;
            for (int p = 0; p < living_players; ++p) {
                float dx = pos[0] - living_pos[p][0];
                float dy = pos[1] - living_pos[p][1];
                float d2 = dx * dx + dy * dy;
                if (d2 < min_d2) min_d2 = d2;
            }
            if (min_d2 > max_d2 && EntityAuthorityAllowed(eid, 1u) && ChaosRecyclePositiveDeathAt(&death_pass,eid,idx)) {
                ChaosTraceRemoval(eid,"emergency_untracked",sqrtf(min_d2),-1.0);
                CallRemoveEntity(gbase, (void*)g_em_snap.em_root, eid);
                --budget;
                ++removed_this_call;
                ++g_ultrakill.stragglers_recycled_total;
            }
        }
    }

    if(death_pass.live || death_pass.unknown){
        static double last_backpressure=-10.0;
        if(now_age-last_backpressure>=5.0 || now_age<last_backpressure){last_backpressure=now_age;
            hf->log(self,"CHAOS_RECYCLE_DEAD_ONLY: emergency=%d walking=%u protected_live=%u protected_unknown=%u positive_dead=%u removed=%d checks=%u hash_reads=%u capacity_unchanged=1",
                    emergency_shed,walk_before,death_pass.live,death_pass.unknown,death_pass.dead,removed_this_call,death_pass.checks,4096u-death_pass.hash_budget);
        }
    }
    if (tracker_changed) ChaosTrackerRecount(&g_tracker);
    if (removed_this_call > 0) {
        g_em_snap.valid = 0; /* Force fresh EM snapshot on next tick so removed entities are never double-removed */
        if (emergency_shed) {
            static double s_last_shed_log_age = -10.0;
            if (now_age - s_last_shed_log_age >= 5.0 || now_age < s_last_shed_log_age) {
                s_last_shed_log_age = now_age;
                hf->log(self, "CHAOS_EMERGENCY_SHED: recycled=%d (>%.0fm) walking_ai_before=%u",
                        removed_this_call, (double)UK_EMERGENCY_SHED_MIN_DIST_M, walk_before);
            }
        }
    }
}

static int FindSafeGroundAnchorEx(uintptr_t gbase, int squad_size, float out_anchor[3], float out_player[3])
{
    float players[4][3];
    int living = CollectLivingPlayers(gbase, players, NULL);
    uintptr_t em = 0;
    if (living <= 0 || !ReadPtr(gbase + CHAOS_ENCOUNTER_RVA, &em)) return 0;

    int mission_diff=ChaosLiveMissionDifficulty(gbase);
    int perimeter=g_host_opts.theater_preset==CD_THEATER_CLONE_WARS || mission_diff>=10;
    int outer_swarm = (squad_size >= 12) || ChaosIsUltrakillActiveInMission(gbase);
    float probe_min_r = outer_swarm ? 98.0f  : 40.0f;
    float probe_max_r = outer_swarm ? 182.0f : 60.0f;
    float valid_min_r = outer_swarm ? 95.0f  : 38.0f;
    float valid_max_r = outer_swarm ? 185.0f : 62.0f;
    float min_all_r   = outer_swarm ? 70.0f  : 28.0f;
    if (perimeter) {
        probe_min_r=ChaosLauncherWar() && mission_diff==10?96:85;
        probe_max_r=175;
        if(ChaosLauncherWar() && mission_diff==11)
            probe_max_r=clock_state.attempts<=(unsigned)living?95:116;
        valid_min_r=85;valid_max_r=175;min_all_r=65;
    }
    int start_p = (int)(NextRand() % (uint32_t)living);
    if(ChaosLauncherWar() && mission_diff==11)
        start_p=(int)(clock_state.attempts%(unsigned)living);
    if (g_host_opts.director_mode != CD_DIRECTOR_STANDARD) {
        int arc_lull = 0;
        CdCampaignPhase arc_phase = cd_resolve_campaign_phase(clock_state.age, g_extraction != 0, &arc_lull);
        int isolated = cd_adaptive_is_player_isolated(players[start_p % living], (const float (*)[3])players, living, 85.0f);
        cd_director_scale_spawn_ring(g_host_opts.director_mode, &probe_min_r, &probe_max_r,
                                     arc_phase, g_op_momentum.score, &g_adaptive_frontline, isolated);
        valid_min_r = probe_min_r - 3.0f;
        if (valid_min_r < 34.0f) valid_min_r = 34.0f;
        valid_max_r = probe_max_r + 3.0f;
        if (min_all_r > valid_min_r - 4.0f) min_all_r = valid_min_r - 4.0f;
        if (min_all_r < 28.0f) min_all_r = 28.0f;
    }
    for (int attempt = 0; attempt < 16; attempt++) {
        int strict = (attempt < 10);
        float max_dz = outer_swarm ? (strict ? 18.0f : 32.0f) : (strict ? 6.0f : 12.0f);
        int pi = (start_p + attempt) % living;
        float angle = (float)(NextRand() % 3600u) * (3.14159265f / 1800.0f);
        float radius = probe_min_r + (float)(NextRand() % 1000u) * 0.001f * (probe_max_r - probe_min_r);
        float seed[3] = {
            players[pi][0] + radius * cosf(angle),
            players[pi][1] + radius * sinf(angle),
            players[pi][2]
        };
        float candidate[3] = {0.0f, 0.0f, 0.0f};
        CallProjectAnchor(gbase, (void*)em, candidate, seed);
        if (!ChaosAnchorValidRange(candidate, players[pi], players, living,
                                   valid_min_r, valid_max_r, min_all_r, max_dz))
            continue;
        if (strict && g_has_last_wave_anchor) {
            float ldx = candidate[0] - g_last_wave_anchor[0];
            float ldy = candidate[1] - g_last_wave_anchor[1];
            if (ldx * ldx + ldy * ldy < 20.0f * 20.0f) continue;
        }
        memcpy(out_anchor, candidate, 12);
        memcpy(out_player, players[pi], 12);
        return 1;
    }
    return 0;
}

/* ---- Wave Dispatch & Staggered Fallback ------------------------------------------------------------------------ */

static int ChaosEnemyFamilyEx(uint64_t resource)
{
    int own=CdAliasFamily(&g_owned_alias,resource);
    return own>=0 ? own : ChaosNonAliasFamily(resource);
}

static int ChaosNonAliasFamily(uint64_t resource)
{
    int fam = ChaosEnemyFamily(resource);
    if (fam >= 0) return fam;
    for (int f = 0; f < CHAOS_FACTIONS; f++) {
        if (!g_rosters_loaded[f]) continue;
        for (int i = 0; i < CHAOS_CURATED_PER_FACTION; i++) {
            if (g_rosters[f][i].valid && g_rosters[f][i].entity_hash == resource)
                return f;
        }
    }
    return -1;
}

static const char* PendingWaveMode(const ChaosPendingWave* w)
{
    if (w->used_fallback) return "fallback";
    if (w->is_transport) return "transport";
    return (w->faction == CHAOS_BUGS) ? "breach" : "roster";
}

static int OwnedAliasLane(uintptr_t gbase,int faction);
static uintptr_t OwnedAliasRowForJob(uintptr_t gbase,int faction,unsigned slot);
static int OriginalVariantKnown(int faction,unsigned slot);
static int OriginalBudgetFull(int f)
{
    const unsigned *n=g_owned_alias.original_uncertain;
    return (unsigned)f>=3u || n[f]>=2u || n[0]+n[1]+n[2]>=4u;
}
/* One cache snapshot for an ordinary mixed formation, never permission to
 * spawn. Prefer the faction's already available private species when the
 * alias ceiling is full. No saved state crosses a draw or a mission. */
static unsigned ChaosD12AvailableRowsEx(int faction, int diff, int* saturated, int* roomy)
{
    if (roomy) *roomy=0;
    if (saturated) *saturated = 0;
    if (diff != 12 || faction < 0 || faction >= CHAOS_FACTIONS || !g_owned_alias.enabled ||
        g_owned_alias.blocked || g_owned_alias.ambiguous || !g_faction_resident[faction]) return 0;
    uintptr_t game = GameBase(NULL);
    if (!D12OwnedScope(game) || !ChaosEnemyCache64PinsVerified(game)) return 0;
    uint64_t hashes[CHAOS_ENEMY_CACHE64_CAP];
    uint32_t used = 0;
    if (!ChaosEnemyCache64ReadTable(game,hashes,&used)) return 0;
    const double now = ChaosEnemyCache64NowAge();
    unsigned ready = 0;
    /* Include each unexpired in-flight identity once, matching the regular
     * guard without refreshing or pruning its reservations during a draw. */
    for (unsigned i=0; i<CHAOS_ENEMY_CACHE64_INFLIGHT_CAP; ++i) {
        const ChaosEnemyCache64Inflight* item = &g_enemy_cache64.inflight[i];
        if (!item->hash || !isfinite(item->expires_age) || item->expires_age <= now ||
            item->expires_age-now > CHAOS_ENEMY_CACHE64_INFLIGHT_TTL_S+1.0 ||
            ChaosEnemyCache64TableContains(hashes,item->hash)) continue;
        ++used;
        for (unsigned row=0; row<CHAOS_CURATED_PER_FACTION; ++row)
            if (g_owned_alias.resources[row*3u+faction]==item->hash) ready |= 1u<<row;
    }
    /* A queued actor can still need a new cache entry. Charge every
     * unsent seat plus all twelve possible types in the new opening. */
    if (roomy && (uint64_t)used+g_spawn_queue.count+CHAOS_CURATED_PER_FACTION<=
                 CHAOS_ENEMY_CACHE64_ALIAS_SOFT_CAP) *roomy=1;
    if (used < CHAOS_ENEMY_CACHE64_ALIAS_SOFT_CAP) return 0;
    if (saturated) *saturated = 1;
    for (unsigned row=0; row<CHAOS_CURATED_PER_FACTION; ++row) {
        if (ChaosEnemyCache64TableContains(hashes,g_owned_alias.resources[row*3u+faction]))
            ready |= 1u<<row;
    }
    return ready;
}

static unsigned ChaosD12AvailableRows(int faction, int diff)
{
    return ChaosD12AvailableRowsEx(faction,diff,NULL,NULL);
}

static int PickRoleArrayAndRowsEligible(int faction, int diff, int count, uint32_t roles_out[6], int row_idx_out[6], int allow_heavy, int direct_row_spawn, unsigned available, int* ordinary,
                                       unsigned mount, int* exact, int* solo_draw)
{
    unsigned offset=ChaosWeightOffset(GameBase(NULL),diff);
    if (!offset || count<=0 || count>6 || (unsigned)faction>=CHAOS_FACTIONS) return 0;
    int weighted[CHAOS_CURATED_PER_FACTION], n_weighted = 0;
    int d = diff>11 ? 11 : diff;
    HfSession weight_session={0};weight_session.role=UINT32_MAX;
    int owned_weights=0;
    if((g_owned_alias.enabled && g_normal_population_dispatch && diff>=7 && diff<=11) || D12OwnedScope(GameBase(NULL))){
        ChaosUpdateCoopSeenInMission(GameBase(NULL));
        hf->session(self,&weight_session);owned_weights=(!g_coop_seen_in_mission && weight_session.role==HF_SESSION_SOLO);
    }
    if (solo_draw) *solo_draw=owned_weights;
    for (int i = 0; i < CHAOS_CURATED_PER_FACTION; i++) {
        if (i >= 6 && (!allow_heavy || diff < 7)) continue;
        if (!g_rosters[faction][i].valid) continue;
        if(owned_weights && OriginalVariantKnown(faction,(unsigned)i) && OriginalBudgetFull(faction) &&
           !OwnedAliasRowForJob(GameBase(NULL),faction,(unsigned)i)){
            if(clock_state.age-g_original_variant_log_age[faction]>=30.0){g_original_variant_log_age[faction]=clock_state.age;
                hf->log(self,"CHAOS_ORIGINAL_VARIANT_LIMIT: faction=%d row=%d permanent_uncertain=%u budget=2 selection=excluded alias_if_materialized=preferred",faction,i,g_owned_alias.original_uncertain[faction]);}
            continue;
        }
        float w;
        memcpy(&w,g_rosters[faction][i].row_bytes+offset,4);
        if(owned_weights)w=kCdAliasSpecs[i*3+faction].weights[d-1];
        /* Only a fully qualified private constructor takes an exact
         * row without asking the director to roll a family. Never export
         * its zero-weight variety exception to a transport role. */
        if (owned_weights && direct_row_spawn && diff==12 && w==0.f) w=0.25f;
        if (isfinite(w) && w > 0.0f) weighted[n_weighted++] = i;
    }
    const int* pool = weighted;
    int pool_n = n_weighted;
    if (!pool_n) return 0;
    int heavy_used = 0;
    for (int i = 0; i < count && i < 6; i++) {
        int eligible[CHAOS_CURATED_PER_FACTION * 2], eligible_n = 0;
        for (int p = 0; p < pool_n; ++p) {
            int row = pool[p];
            if (heavy_used && row >= 6) continue;
            eligible[eligible_n++] = row;
            /* One extra ticket for verified eligible rocket infantry; no extra actors. */
            if (n_weighted > 0 && faction == CHAOS_BOTS && diff >= 11 && diff <= 12 &&
                (g_host_opts.chaos_intensity == CD_CHAOS_CLONE_WARS ||
                 g_host_opts.chaos_intensity == CD_CHAOS_ULTRAKILL) &&
                g_rosters[faction][row].entity_hash == 0x2A12104F2853AE16ULL)
                eligible[eligible_n++] = row;
            /* Two tickets per eligible Voteless, one per Overseer; no new rows/actors. */
            if (n_weighted > 0 && faction == CHAOS_SQUIDS && diff >= 11 && diff <= 12 &&
                (g_host_opts.chaos_intensity == CD_CHAOS_CLONE_WARS || g_host_opts.chaos_intensity == CD_CHAOS_ULTRAKILL) &&
                (g_rosters[faction][row].entity_hash == 0x78E1497571012C47ULL ||
                 g_rosters[faction][row].entity_hash == 0x0ADC9F9173AD8E1DULL ||
                 g_rosters[faction][row].entity_hash == 0x44458A2C52B002FBULL))
                eligible[eligible_n++] = row;
        }
        /* Keep the ordinary draw if usable. Reuse its quotient to choose
         * among eligible private tickets only. Leave the two specially
         * budgeted original variants on their existing selection path. */
        if (!eligible_n) return 0;
        uint32_t roll=NextRand();
        int ticket=(int)(roll%(uint32_t)eligible_n);
        /* One roll per seat. Keep every mountable ticket at its old index.
         * Only unserviceable indices share the remaining weighted pool.
         * Heavy limits still follow the actual row chosen for this seat. */
        if (mount && (!eligible_n || !(mount & (1u<<eligible[ticket])))) {
            int n=0;
            for (int j=0; j<eligible_n; ++j)
                if (mount & (1u<<eligible[j])) eligible[n++]=eligible[j];
            if (!n || !exact) return 0;
            ticket=(int)((roll/(uint32_t)eligible_n) % (uint32_t)n);
            *exact=1;
        }
        int slot=eligible[ticket];
        if (ordinary) ordinary[i]=slot;
        if (slot >= 6) heavy_used = 1; /* The original draw controls this group. */
        if (available && eligible_n && !(available & (1u << slot)) &&
            !OriginalVariantKnown(faction,slot)) {
            /* Never promote light infantry to a heavy. Prefer a heavy
             * replacement for a heavy slot when one is available. */
            int kept=0;
            for (int tier=slot>=6; tier>=0 && !kept; --tier)
                for (int j=0; j<eligible_n; ++j)
                    if ((eligible[j]>=6)==tier && (available & (1u<<eligible[j])) &&
                        !OriginalVariantKnown(faction,eligible[j]))
                        eligible[kept++]=eligible[j];
            if (kept) slot = eligible[(roll/(uint32_t)eligible_n) % (uint32_t)kept];
        }
        row_idx_out[i] = slot;
        roles_out[i] = g_rosters[faction][slot].role_id;
    }
    return 1;
}

static int PickRoleArrayAndRowsMasked(int faction, int diff, int count, uint32_t roles_out[6], int row_idx_out[6], int allow_heavy, int direct_row_spawn, unsigned available, int* ordinary)
{
    return PickRoleArrayAndRowsEligible(faction,diff,count,roles_out,row_idx_out,allow_heavy,direct_row_spawn,
                                       available,ordinary,0u,NULL,NULL);
}

static int PickRoleArrayAndRowsForDelivery(int faction, int diff, int count, uint32_t roles_out[6], int row_idx_out[6], int allow_heavy, int direct_row_spawn)
{
    return PickRoleArrayAndRowsMasked(faction,diff,count,roles_out,row_idx_out,allow_heavy,direct_row_spawn,0u,NULL);
}

static int PickRoleArrayAndRowsEx(int faction, int diff, int count, uint32_t roles_out[6], int row_idx_out[6], int allow_heavy)
{
    return PickRoleArrayAndRowsForDelivery(faction, diff, count, roles_out, row_idx_out, allow_heavy, allow_heavy);
}

static void NormalPopulationPollDelay(const char* reason,int delay)
{
    clock_state.next=clock_state.age+(double)delay;
    hf->log(self,"CHAOS_NORMAL_CADENCE: reason=%s delay=%d age=%.3f next=%.3f acceptance=not_birth_proof",reason,delay,clock_state.age,clock_state.next);
}
static void NormalPopulationPoll(const char* reason){NormalPopulationPollDelay(reason,ChaosNormalCatchupDelay(&config));}
/* U is an unresolved request, not a birth. Never clear it from time, deaths,
 * callbacks without request identity, or global spawn progress. */
static int NormalBeginConstructor(uintptr_t gbase,int faction)
{
    if(!g_normal_ownership_known || !g_normal_population_dispatch || faction<0 || faction>=CHAOS_FACTIONS ||
       g_host_opts.chaos_intensity!=CD_CHAOS_CLONE_WARS || ChaosIsUltrakillActiveInMission(gbase))return 0;
    ++g_normal_uncertain[faction]; /* reserve BEFORE native call / reentrant callback */
    return 1;
}
static void NormalFinishConstructor(int faction,int reserved,int proven_result,int accepted_slot)
{
    if(!reserved)return;
    if(!accepted_slot)g_normal_failed_constructor_age=clock_state.age;
    if(proven_result && g_normal_uncertain[faction]>0)--g_normal_uncertain[faction];
    hf->log(self,"CHAOS_NORMAL_UNCERTAINTY: faction=%d proven=%d escrow=%d,%d,%d release=returned_identity_only acceptance=not_birth_proof",
            faction,proven_result,g_normal_uncertain[0],g_normal_uncertain[1],g_normal_uncertain[2]);
}

static int PickRoleArrayAndRows(int faction, int diff, int count, uint32_t roles_out[6], int row_idx_out[6])
{
    return PickRoleArrayAndRowsEx(faction, diff, count, roles_out, row_idx_out, 1);
}

static int ChaosNormalCloneWarsPopulation(int diff)
{
    return diff >= 1 && diff <= 11 && !ChaosScaledTier(diff) && g_host_opts.chaos_intensity == CD_CHAOS_CLONE_WARS;
}

static void ChaosAddPhysicalDeferredPopulation(int live[CHAOS_FACTIONS])
{
    for(uint32_t q=0;q<g_spawn_queue.count;++q){int f=g_spawn_queue.jobs[(g_spawn_queue.head+q)%UK_SPAWN_QUEUE_CAP].faction;if(f<CHAOS_FACTIONS)++live[f];}
    for(int f=0;f<CHAOS_FACTIONS;++f)live[f]+=g_tracker.reserved[f]+(int)g_owned_alias.planned_pending[f];
}
static void ChaosAddDeferredPopulation(int live[CHAOS_FACTIONS])
{
    for (uint32_t q = 0; q < g_spawn_queue.count; ++q) {
        int f = g_spawn_queue.jobs[(g_spawn_queue.head + q) % UK_SPAWN_QUEUE_CAP].faction;
        if (f < CHAOS_FACTIONS) ++live[f];
    }
    for (int f = 0; f < CHAOS_FACTIONS; ++f) live[f] += g_tracker.reserved[f]+(int)g_owned_alias.planned_pending[f];
    for (uint32_t i = 0; i < UK_MAX_VIRTUAL_BATTALIONS; ++i) {
        const ChaosVirtualBattalion* b = &g_ultrakill.battalions[i];
        if (b->active && b->faction < CHAOS_FACTIONS) live[b->faction] += b->unit_count;
    }
}

static int ChaosReadRawPlannedPopulation(int live[CHAOS_FACTIONS])
{
    memset(live, 0, sizeof(int) * CHAOS_FACTIONS);
    if (!g_em_snap.valid) return 0;
    for (uint32_t i = 0; i < g_em_snap.em_cap; ++i) {
        const uint8_t* row = g_em_snap.raw + (size_t)i * UK_EM_DESCRIPTOR_STRIDE;
        uint64_t resource = 0u; uint32_t entity = 0u;
        memcpy(&resource, row, 8u); memcpy(&entity, row + 8u, 4u);
        int f = ChaosEnemyFamilyEx(resource);
        if (entity && entity != UINT32_MAX && entity != g_em_snap.invalid_entity &&
            f >= 0 && !ChaosIsProvenNonWalkingResource(resource)) ++live[f];
    }
    ChaosAddDeferredPopulation(live);
    return 1;
}

static int ChaosReadPlannedPopulation(int live[CHAOS_FACTIONS])
{
    if(OwnedAliasLane(GameBase(NULL),0) || ChaosD12HealthSelection(GameBase(NULL))){
        ChaosPopulationObservation observation;int d12=ChaosD12HealthSelection(GameBase(NULL));
        if(!(d12?ChaosReadD12Observation(&observation):ChaosBuildPopulationObservation(&observation)))return 0;
        memcpy(live,observation.possible,sizeof observation.possible);ChaosAddDeferredPopulation(live);return 1;
    }
    return ChaosReadRawPlannedPopulation(live);
}

static void ChaosReadNormalOwnedCommitments(ChaosEvidence* ev)
{
    for(int f=0;f<CHAOS_FACTIONS;++f)ev->live[f]=ChaosEffectiveLiveFaction(&g_tracker,f);
    ev->total_live=ChaosEffectiveLiveTotal(&g_tracker);
    ev->mission_spawned=g_tracker.mission_spawned;
    for(uint32_t q=0;q<g_spawn_queue.count;++q){
        int f=g_spawn_queue.jobs[(g_spawn_queue.head+q)%UK_SPAWN_QUEUE_CAP].faction;
        if(f<CHAOS_FACTIONS){++ev->live[f];++ev->total_live;}
    }
}


/* Orphaned known identities remain debt after reset/unqualified tracker prune.
 * Only explicit kill / existing confirmed-health death retires them. */
static int OwnedAliasDebt(int faction)
{
    int n=(int)g_owned_alias.pending[faction];
    for(unsigned i=0;i<g_owned_alias.identity_count;++i){const CdAliasIdentity* e=&g_owned_alias.identities[i];
        if(e->status==1 && (int)e->faction==faction && !ChaosTrackerHasEntity(&g_tracker,e->entity))++n;
    }
    return n;
}
/* Current validated EM observation, not actor-origin/health/creation-epoch proof. */
static int OwnedAliasDescriptors(int counts[3])
{
    memset(counts,0,3*sizeof *counts);if(!g_em_snap.valid)return 0;
    memcpy(counts,g_em_snap.alias_slots,sizeof g_em_snap.alias_slots);
    return 1;
}
static int OwnedAliasAccountingActive(void)
{
    ChaosUpdateCoopSeenInMission(GameBase(NULL));
    if(g_coop_seen_in_mission)return 0;
    if(!g_owned_alias.enabled || !g_normal_population_dispatch || g_host_opts.chaos_intensity!=CD_CHAOS_CLONE_WARS || !hf || !hf->session || hf->game_state(self)!=HF_STATE_MISSION)return 0;
    HfSession session={0};session.role=UINT32_MAX;hf->session(self,&session);return session.role==HF_SESSION_SOLO;
}
static int OwnedAliasTracked(int faction)
{
    int n=0;for(unsigned i=0;i<g_owned_alias.identity_count;++i){const CdAliasIdentity* e=&g_owned_alias.identities[i];if(e->status==1 && (int)e->faction==faction && ChaosTrackerHasEntity(&g_tracker,e->entity))++n;}return n;
}
static int OwnedAliasCapacity(const ChaosEvidence* owned,const int planned[3],int native,ChaosEvidence* committed,int extra[3])
{
    int descriptors[3];if(!OwnedAliasDescriptors(descriptors) || owned->mission_spawned<0 || owned->total_live<0)return 0;
    int64_t total=0;*committed=*owned;
    for(int f=0;f<3;++f){
        int tracked_alias=OwnedAliasTracked(f);int64_t proxy=g_owned_alias.planned_pending[f],pending=g_owned_alias.pending[f],known=CdAliasKnown(&g_owned_alias,f);
        unsigned variant=g_owned_alias.original_uncertain[f];
        if(proxy>pending || planned[f]<proxy+descriptors[f] || owned->live[f]<tracked_alias || g_normal_uncertain[f]<0 || g_normal_uncertain[f]>64 || g_tracker.reserved[f]<0 || g_tracker.reserved[f]>64 || variant>2u)return 0;
        int64_t nonalias_observed=planned[f]-proxy-descriptors[f],nonalias_owned=owned->live[f]-tracked_alias;
        int64_t nonalias=f==native?nonalias_owned:(nonalias_observed>nonalias_owned?nonalias_observed:nonalias_owned);
        int64_t aliases=known+pending;if(aliases<descriptors[f])aliases=descriptors[f];
        int64_t value=nonalias+aliases+g_normal_uncertain[f]+variant;if(value>INT_MAX)return 0;
        committed->live[f]=(int)value;total+=value;extra[f]=g_normal_uncertain[f]+(int)variant+g_tracker.reserved[f];
    }
    if(total>INT_MAX)return 0;committed->total_live=(int)total;committed->mission_spawned=(int)total;return 1;
}
static int NormalEscrowAdmission(int accelerated,const ChaosConfig* base,const ChaosEvidence* owned,
                                 const int planned[3],int native,int chosen,
                                 ChaosConfig* admission,ChaosEvidence* committed)
{
    int count=ChaosNormalAdaptiveAdmission(base,owned,planned,native,chosen,admission,committed);
    if(!accelerated){
        /* Clean D1-D6 are exact32. Ambiguous earlier experimental promises
         * cannot silently disappear from a later low-difficulty capacity model. */
        for(int f=0;f<3;++f)if(OwnedAliasDebt(f)>0 || g_owned_alias.original_uncertain[f])return 0;
        return count;
    }
    if(count<=0 || !g_normal_ownership_known || g_normal_migration_block)return 0;
    if(OwnedAliasAccountingActive() && (g_owned_alias.blocked || g_owned_alias.ambiguous))return 0;
    if(accelerated && OwnedAliasAccountingActive()){
        int extra[3],raw_planned[3];if(!ChaosReadRawPlannedPopulation(raw_planned) || !OwnedAliasCapacity(owned,raw_planned,native,committed,extra))return 0;
        int64_t total_room=64-(int64_t)committed->total_live-extra[0]-extra[1]-extra[2];
        int64_t faction_room=(chosen==native?6:32)-(int64_t)committed->live[chosen]-extra[chosen];
        int64_t room=total_room<faction_room?total_room:faction_room;if(count>room)count=room>0?(int)room:0;
        admission->squad_size=count;return count; /* private request<=oneactor; unproven U remains doubled */
    }
    int shadow[3]={0};
    for(int f=0;f<3;++f){
        /* Ordinary queue/pending promises can also become uncertain+birth.
         * Keep an extra allowance until those promises resolve. */
        shadow[f]=g_normal_uncertain[f]+(int)g_owned_alias.original_uncertain[f]+g_tracker.reserved[f]+OwnedAliasDebt(f);
    }
    for(uint32_t q=0;q<g_spawn_queue.count;++q){
        unsigned f=g_spawn_queue.jobs[(g_spawn_queue.head+q)%UK_SPAWN_QUEUE_CAP].faction;
        if(f<3)++shadow[f];
    }
    int total_shadow=0;
    for(int f=0;f<3;++f){
        if(g_normal_uncertain[f]<0 || g_normal_uncertain[f]>64 || g_tracker.reserved[f]<0 || g_tracker.reserved[f]>64)return 0;
        int debt=g_normal_uncertain[f]+(int)g_owned_alias.original_uncertain[f]+OwnedAliasDebt(f);
        if(committed->live[f]>INT_MAX-debt)committed->live[f]=INT_MAX;
        else committed->live[f]+=debt;
        committed->total_live+=debt;
        total_shadow+=shadow[f];
    }
    committed->mission_spawned=committed->total_live;
    int64_t total_room=64-(int64_t)committed->total_live-total_shadow;
    int64_t faction_room=(chosen==native?6:32)-(int64_t)committed->live[chosen]-shadow[chosen];
    /* One new request may need both permanent U and a later actor. */
    int64_t forecast=total_room<faction_room?total_room:faction_room;
    if(count>forecast/2)count=forecast>0?(int)(forecast/2):0;
    if(count<0)count=0;
    admission->squad_size=count;
    return count;
}


static int NormalUnseenPotential(void)
{
    int total=0;
    for(int f=0;f<3;++f){if(g_normal_uncertain[f]<0 || g_normal_uncertain[f]>64 || g_owned_alias.original_uncertain[f]>2u)return 64;total+=g_normal_uncertain[f]+(int)g_owned_alias.original_uncertain[f];}
    unsigned outstanding=CdAliasOutstanding(&g_owned_alias);if(outstanding>CD_ALIAS_TOTAL && !g_d12_owned_ever)return 64;
    if(g_d12_owned_ever)for(int f=0;f<3;++f)total+=2*(int)g_d12_cargo_troops[f]+2*(int)g_d12_cargo_calls[f];
    if(!outstanding)return total; /* no private debt means no extra EM scan */
    int descriptors[3];int observed_ok=OwnedAliasDescriptors(descriptors);
    for(int f=0;f<3;++f){int observed=observed_ok?descriptors[f]:0;
        int commitment=(int)g_owned_alias.pending[f]+(int)CdAliasKnown(&g_owned_alias,f);
        if(commitment>observed)total+=commitment-observed;
    }return total;
}
static int NormalGlobalRoom(uintptr_t director)
{
    if(!g_em_snap.valid)return 0;
    int64_t debt=NormalUnseenPotential();
    int64_t walking=(int64_t)UK_MAX_WALKING_AI_CAP-g_em_snap.walking_ai_slots-debt;
    uint32_t floor=g_em_snap.gwnav_reserve?g_em_snap.gwnav_reserve:UK_EM_RESERVE_SLOTS;
    int64_t descriptors=(int64_t)g_em_snap.free_slots-floor-debt;
    int64_t roster=(int64_t)ChaosDirectorRosterFreeSlots(director)-CHAOS_DIRECTOR_ROSTER_RESERVE-debt;
    int64_t room=walking<descriptors?walking:descriptors;if(roster<room)room=roster;
    return room<=0?0:room>64?64:(int)room;
}

/* Existing D12 caps, not normal64/32 and not a wire/protocol extension. */
static int D12OwnedScope(uintptr_t gbase){return ChaosD12HealthSelection(gbase);}
static int ChaosCloneWarsD12Active(void)
{
    if (!config.enabled) return 0;
    if (g_host_opts.loaded_from_file &&
        (g_host_opts.chaos_intensity == CD_CHAOS_OFF)) return 0;
    if (g_host_opts.loaded_from_file &&
        (g_host_opts.chaos_intensity == CD_CHAOS_CLONE_WARS || g_host_opts.theater_preset == CD_THEATER_CLONE_WARS)) return 1;
    return g_d12_config_active || g_detected_mods_mode == CD_MODE_CLONES ||
           g_detected_mods_mode == CD_MODE_EMPIRE || InterlockedCompareExchange(&g_empire_mode_active,0,0) != 0;
}
static int ChaosCloneWarsAirPacingActive(void)
{
    return (g_host_opts.chaos_intensity == CD_CHAOS_CLONE_WARS ||
            g_host_opts.theater_preset == CD_THEATER_CLONE_WARS) &&
           (g_host_opts.loaded_from_file ||
            g_detected_mods_mode == CD_MODE_CLONES ||
            g_detected_mods_mode == CD_MODE_EMPIRE);
}
static int ChaosExpireD12CargoWindows(double now_age)
{
    if (!isfinite(now_age)) return 0;
    int changed=0;
    for (int f = 0; f < 3; ++f) {
        if (g_pending.active && g_pending.is_transport && g_pending.faction == f) continue;
        for (int k = 0; k < 2; ++k) {
            if (g_d12_cargo_slot_until[f][k] > 0.0 && now_age >= g_d12_cargo_slot_until[f][k]) {
                changed=1;
                unsigned rel_troops = g_d12_cargo_slot_troops[f][k];
                g_d12_cargo_slot_until[f][k] = 0.0;
                g_d12_cargo_slot_troops[f][k] = 0u;
                if (g_d12_cargo_calls[f] > 0u) --g_d12_cargo_calls[f];
                const unsigned before = g_d12_cargo_troops[f];
                g_d12_cargo_troops[f] = before >= rel_troops ? before - rel_troops : 0u;
                /* Expiring one ship is not a new dispatch. Keep the remaining
                 * ship's planning deadline and decay state. An unseen addition
                 * must still take the ordinary first-observation path. */
                if (g_d12_cargo_ratio_seen[f] == before)
                    g_d12_cargo_ratio_seen[f] = g_d12_cargo_troops[f];
                if (hf && hf->log && self) {
                    hf->log(self, "CHAOS_D12_CARGO_WINDOW_EXPIRED: faction=%d released_troops=%u active_ships=%u active_troops=%u age=%.1f",
                            f, rel_troops, g_d12_cargo_calls[f], g_d12_cargo_troops[f], now_age);
                }
            }
        }
    }
    return changed;
}
static unsigned ChaosActiveGlobalCargoCalls(void)
{
    return g_d12_cargo_calls[0] + g_d12_cargo_calls[1] + g_d12_cargo_calls[2];
}
/* Give native arrivals the first minute. Then cap each off-world
 * formation at a quarter of *nearby live* natives through minute six.
 * The theater includes thousands of virtual units and distant garrisons.
 * Neither they nor a pending native ship earn a local breach. */
static struct {
    double sampled;
    uint32_t epoch;
    int native, nearby, tier, active[3], unlocated, qualified;
    unsigned facilities;
    double next_offer, next_log;
    struct { uint32_t eid; double seen; } drops[4];
    unsigned next_drop;
} g_front;

static int ChaosFrontPack(void)
{
    return ((g_host_opts.loaded_from_file && g_host_opts.theater_preset==CD_THEATER_CLONE_WARS) ||
            g_host_opts.active_mode==CD_MODE_CLONES || g_host_opts.active_mode==CD_MODE_EMPIRE ||
            g_detected_mods_mode==CD_MODE_CLONES || g_detected_mods_mode==CD_MODE_EMPIRE);
}

static int D12OpeningEligible(int native)
{
    /* The pack presets opt in. Leave the standalone INI's foreign
     * invasion rotation intact when there is no launcher or pack. */
    return landed && g_last_mission_live_diff==12 && ChaosCloneWarsD12Active() &&
           ChaosFrontPack() &&
           native==g_native_faction && (unsigned)native<3u &&
           isfinite(clock_state.age) && clock_state.age>=0 && clock_state.age<360;
}

/* Arm local quotas only after the host has sampled this world's squad.
 * A shared map census from another host is not a local observation. */
static int D12Opening(int native)
{
    return g_front.epoch && g_front.epoch==g_mission_epoch && g_front.native==native &&
           D12OpeningEligible(native);
}

static int ChaosHasActiveSessionOverride(void);

static int ChaosFrontEnabled(int tier)
{
    if (!config.enabled || !landed || g_extraction || !ChaosWorkOpen() ||
        !ChaosCombatFloor(tier) || !ChaosFrontPack() || ChaosHasActiveSessionOverride()) return 0;
    return tier == 11 ? ChaosTierTimer(tier) : ChaosCloneWarsD12Active();
}

/* One observation per second for the whole squad. Reuse the same
 * descriptor-generation and health results as the population selector.
 * Unknown actors cannot grant ratio credit. Unlocated live enemies
 * reserve space until a fresh pose is available. */
static void D12SampleFront(uintptr_t gbase, int native, const float (*players)[3], int living)
{
    int tier = g_last_mission_live_diff;
    int opening = D12OpeningEligible(native);
    if ((!opening && !ChaosFrontEnabled(tier)) || (unsigned)native >= 3u ||
        native != g_native_faction || !players || living < 1 || living > 4 ||
        !g_mission_epoch || !ChaosWorkOpen() || !isfinite(clock_state.age)) return;
    if (g_front.epoch == g_mission_epoch && g_front.native == native && g_front.tier == tier &&
        clock_state.age >= g_front.sampled && clock_state.age - g_front.sampled < 1.0) return;
    uint32_t epoch = g_mission_epoch;
    ChaosRefreshEmSnapshot(gbase, clock_state.age);
    if (!g_em_snap.valid || !g_em_snap.em_cap || g_em_snap.em_cap > UK_EM_MAX_DESCRIPTOR_CAP) {
        g_front.qualified = 0;
        return;
    }
    ChaosPopulationObservation view;
    int ok = tier == 12 ? ChaosReadD12Observation(&view) : ChaosBuildPopulationObservation(&view);
    if (!ChaosStreamCurrent(epoch)) return;
    int active[3] = {0}, nearby = 0, unlocated = 0;
    unsigned facilities = 0;
    ok = ok && view.context_generation && view.context_health && !view.hash_budget_exhausted;
    for (uint32_t i = 0; i < g_em_snap.em_cap; ++i) {
        const uint8_t *row = g_em_snap.raw + (size_t)i * UK_EM_DESCRIPTOR_STRIDE;
        uint64_t resource;
        uint32_t eid;
        memcpy(&resource, row, 8);
        memcpy(&eid, row + 8, 4);
        if (!eid || eid == UINT32_MAX || eid == g_em_snap.invalid_entity) continue;
        if (resource == CHAOS_EXTRACTION_PELICAN) g_extraction = 1;
        if (ChaosIsBotFabricatorResource(resource)) facilities |= 1u << CHAOS_BOTS;
        if (ChaosIsSquidOutpostResource(resource)) facilities |= 1u << CHAOS_SQUIDS;
        const ChaosPopulationHealthHistory *h = &g_population_health_history[i];
        if (!ok || !h->live || h->killed || h->entity != eid || h->resource != resource ||
            ChaosIsProvenNonWalkingResource(resource) || ChaosIsSeafSoldierResource(resource)) continue;
        int f = ChaosEnemyFamilyEx(resource);
        if ((unsigned)f >= CHAOS_FACTIONS) continue;
        float pos[3];
        if (!EntityPosition(gbase, eid, pos)) { ++unlocated; continue; }
        int local = 0, close = 0;
        for (int p = 0; p < living; ++p) {
            float dx = pos[0]-players[p][0], dy = pos[1]-players[p][1], dz = pos[2]-players[p][2];
            float d2 = dx*dx + dy*dy;
            if (d2 + dz*dz <= CHAOS_COMBAT_RADIUS_M * CHAOS_COMBAT_RADIUS_M) local = 1;
            if (f == native && d2 <= 185.f*185.f && fabsf(dz) <= 45.f) close = 1;
        }
        active[f] += local;
        nearby += close;
    }
    if (!ChaosStreamCurrent(epoch)) return;
    g_front.epoch = epoch;
    g_front.native = native;
    g_front.nearby = nearby < 80 ? nearby : 80;
    g_front.tier = tier;
    g_front.qualified = ok;
    g_front.sampled = clock_state.age;
    g_front.unlocated = unlocated;
    g_front.facilities = facilities;
    memcpy(g_front.active, active, sizeof active);
}

static int ChaosEntityInEmSnap(uint32_t eid)
{
    if (!g_em_snap.valid || !eid || eid == UINT32_MAX || eid == g_em_snap.invalid_entity) return 0;
    for (uint32_t i = 0; i < g_em_snap.em_cap; ++i) {
        uint64_t r = 0;
        uint32_t e = 0;
        const uint8_t* row = g_em_snap.raw + (size_t)i * UK_EM_DESCRIPTOR_STRIDE;
        memcpy(&r, row, 8);
        memcpy(&e, row + 8u, 4);
        if (r && e == eid) return 1;
    }
    return 0;
}

static int ChaosFrontCommittedSlots(int owned, uint32_t* out)
{
    if (!out || !g_em_snap.valid) return 0;
    int64_t reserved = 0;
    for (int f = 0; f < 3; ++f) {
        if (g_tracker.reserved[f] < 0 || g_tracker.reserved[f] > 64 ||
            g_normal_uncertain[f] < 0 || g_normal_uncertain[f] > 64 ||
            g_owned_alias.original_uncertain[f] > 2u) return 0;
        reserved += g_tracker.reserved[f];
    }
    unsigned known[3] = {0};
    unsigned outstanding = owned ? CdAliasD12Counts(&g_owned_alias, known) : CdAliasOutstanding(&g_owned_alias);
    if (owned ? outstanding > 560u : (outstanding > CD_ALIAS_TOTAL && !g_d12_owned_ever)) return 0;
    if (!owned) for (int f = 0; f < 3; ++f) known[f] = CdAliasKnown(&g_owned_alias, f);
    int aliases[3] = {0};
    if (outstanding && !OwnedAliasDescriptors(aliases)) return 0;
    uint64_t constructors = 0;
    for (int f = 0; f < 3; ++f) {
        constructors += (uint64_t)g_normal_uncertain[f] + g_owned_alias.original_uncertain[f];
        int64_t owned_f = (int64_t)g_owned_alias.pending[f] + known[f];
        if (owned_f > aliases[f]) constructors += (uint64_t)(owned_f - aliases[f]);
    }
    uint64_t unseen_after_snap = constructors > g_em_snap_local_spawns ? constructors - g_em_snap_local_spawns : 0u;
    /* g_pending.squad_size is already booked in g_tracker.reserved; count only active dropzones whose carrier hull is not yet in g_em_snap. */
    uint64_t unseen_carriers = 0;
    for (uint32_t zi = 0; zi < CHAOS_MAX_DROP_ZONES; ++zi) {
        const ChaosActiveDropZone* dz = &g_drop_zones[zi];
        if (!dz->id || dz->cancelled || (isfinite(clock_state.age) && clock_state.age >= dz->expires_age)) continue;
        if (!dz->ship_bound || !ChaosEntityInEmSnap(dz->ship_eid)) ++unseen_carriers;
    }
    uint64_t total = (uint64_t)g_spawn_queue.count + (uint64_t)reserved + unseen_after_snap + unseen_carriers;
    *out = total > UINT32_MAX ? UINT32_MAX : (uint32_t)total;
    return 1;
}

static int ChaosFrontCurrent(int tier)
{
    return g_front.qualified && g_front.epoch && g_front.epoch == g_mission_epoch &&
           g_front.native == g_native_faction && g_front.tier == tier &&
           tier == g_last_mission_live_diff && g_em_snap.valid && clock_state.age >= 60 &&
           clock_state.age >= g_front.sampled && clock_state.age - g_front.sampled <= 1.25 &&
           ChaosFrontEnabled(tier);
}

static int ChaosFrontRoom(const int deferred[3], int owned, uint32_t delivery_overhead)
{
    uint32_t committed = 0u;
    if (!ChaosFrontCurrent(g_front.tier) || !ChaosFrontCommittedSlots(owned, &committed)) return 0;
    return ChaosCombatRoomFor(g_front.tier, clock_state.age, g_em_snap.free_slots,
                              g_front.active[0] + g_front.active[1] + g_front.active[2] + g_front.unlocated,
                              deferred, delivery_overhead, committed);
}

static int D12OpeningRoom(int native, int f, int known, int possible, int deferred, int room)
{
    if (room<=0 || f==native || !D12Opening(native)) return room;
    if (clock_state.age<60 || clock_state.age<g_front.sampled || clock_state.age-g_front.sampled>2.0)
        return 0;
    int local=g_front.nearby<known ? g_front.nearby : known;
    int64_t remaining=(int64_t)local/4-possible-deferred;
    return remaining<=0 ? 0 : remaining<room ? (int)remaining : room;
}

static int D12EffectiveRatioRoomWithLoad(int native, const int known[3], const int possible[3],
                                         const int deferred[3], int faction, int* load, int floor_offer)
{
    if (ChaosCloneWarsD12Active()) {
        int walk_unseen = (g_em_snap.valid ? (int)g_em_snap.walking_ai_slots : 0) + D12UnseenPotential(0);
        if (load) *load = walk_unseen;
        int room=ChaosD12CloneWarsRatioRoomTier(ChaosWarTier(),native,known,possible,deferred,faction,walk_unseen);
        if (room > 0) room = D12OpeningRoom(native,faction,known[native],possible[faction],deferred[faction],room);
        /* Only the current offer and its stamped passengers may use local
         * room. Never change ordinary ratio forecasts or grant extra slots. */
        if (floor_offer && native == g_native_faction && (unsigned)faction < 3u &&
            walk_unseen <= CHAOS_D12_CW_WALKING_SOFT_CEIL) {
            uint32_t overhead = g_floor_dispatch > 0 ? (uint32_t)g_floor_dispatch : 0u;
            int local = ChaosFrontRoom(deferred, 1, overhead);
            if (local > room) room = local;
            /* Recheck new relief against all possible actors, including
             * off-screen ones. A stamped drain is not another offer. */
            if (g_floor_dispatch && faction != native) {
                room = ChaosForeignRoom(possible[faction], deferred[faction], room);
                room = ChaosCombatLaneRoom(12, native, faction, g_front.active, deferred, room);
            }
        }
        return room;
    }
    return ChaosD12RatioRoom(native, known, possible, deferred, faction);
}
static int D12EffectiveRatioRoom(int native, const int known[3], const int possible[3], const int deferred[3], int faction)
{
    return D12EffectiveRatioRoomWithLoad(native,known,possible,deferred,faction,NULL,g_floor_dispatch);
}
/* Surge, timer and virtual promotions use one physical decision. During
 * the opening the first choice is native. Supplemental waves can use the
 * remaining room between primary launches while a carrier is in flight. */
static int D12OpeningChoice(int native, const int room[3], int last)
{
    double since=clock_state.age-g_last_faction_diegetic_age[native];
    /* Even when a native door is out of reach, make a bounded attempt
     * at an independent support lane once every 12s if the squad is
     * already fighting enough locals. */
    if (room[native] && (clock_state.age<60 ||
        (since>=6.0 && (unsigned)clock_state.age%12u>=2u))) return native;
    int a=(native+1)%3, b=(native+2)%3;
    if (room[a] || room[b]) return room[a]>room[b] ||
        (room[a]==room[b] && last!=a) ? a : b;
    return room[native] ? native : -1;
}

static int D12ChooseOpening(int native, const int known[3], const int possible[3],
                            const int deferred[3], unsigned ready)
{
    int room[3]={0};
    for (int f=0;f<3;++f)
        if (ready&(1u<<f)) room[f]=D12EffectiveRatioRoom(native,known,possible,deferred,f);
    return D12OpeningChoice(native,room,g_last_foreign_faction);
}

static int D12CanReserve(int faction){return CdAliasCanReserveD12(&g_owned_alias,faction,(unsigned)(config.total_cap<560?config.total_cap:560),(unsigned)(config.faction_cap<420?config.faction_cap:420));}
#include "field_pressure.h"
static int D12MeasuredPotential(int descriptors_only,CdObservedDebt* detail,int* valid,int* paired_walk,unsigned* roster_known){
    int changed=ChaosExpireD12CargoWindows(clock_state.age);
    if(!g_em_snap.valid)return 560;
    /* WALK and EM are adjacent. Only expiry can call out between them.
     * A changed slot or a failed walk requires a complete recount. */
    if(descriptors_only && paired_walk && *paired_walk>=0 && !changed){
        if(valid)*valid=1;
        return *paired_walk+2*(int)ChaosActiveGlobalCargoCalls();
    }
    unsigned known[3];
    unsigned outstanding=CdAliasD12Counts(&g_owned_alias,known);
    if(outstanding>560u)return 560;
    int aliases[3];if(!OwnedAliasDescriptors(aliases))return 560;int debt=0;
    for(int f=0;f<3;++f){
        if(g_d12_cargo_calls[f]>2u || g_d12_cargo_troops[f]>12u || g_owned_alias.original_uncertain[f]>2u || g_normal_uncertain[f]<0 || g_normal_uncertain[f]>64)return 560;
        int owned=(int)g_owned_alias.pending[f]+(int)known[f];
        CdPressureDebt(detail,(int)g_owned_alias.pending[f],owned,aliases[f],g_normal_uncertain[f],
                       (int)g_owned_alias.original_uncertain[f],(int)g_d12_cargo_troops[f],(int)g_d12_cargo_calls[f]);
        if(owned>aliases[f])debt+=owned-aliases[f];
        debt+=g_normal_uncertain[f]+2*(int)g_owned_alias.original_uncertain[f]+2*(int)g_d12_cargo_troops[f];
        if(descriptors_only)debt+=2*(int)g_d12_cargo_calls[f];
    }
    if (valid) *valid=1;
    if (roster_known) memcpy(roster_known,known,sizeof known);
    if (!descriptors_only && paired_walk) *paired_walk=debt;
    if (detail) {detail->complete=1; detail->weight=debt;}
    return debt;
}
/* The observer only consumes already-computed margins. Each of the three
 * existing potential calculations still runs at its original use site. */
static int D12UnseenPotential(int descriptors_only)
{
    return D12MeasuredPotential(descriptors_only,NULL,NULL,NULL,NULL);
}

static int D12ObservePotential(CdObservedRoom* row, int which, int* paired_walk, unsigned* roster_known)
{
    int valid=0;
    int result = D12MeasuredPotential(which==CD_P_EM,
        row && which==CD_P_WALK ? &row->debt : NULL, row ? &valid : NULL, paired_walk, roster_known);
    if (row && !valid) row->debt.complete=0;
    if (row && which==CD_P_EM) row->descriptors=result;
    if (row && which==CD_P_ROSTER) row->roster=result;
    return result;
}

static CdPressureWindow g_cd_pressure;

static CdPressureLane* CdCurrentPressure(int channel, int family)
{
    return CdPressureSelect(&g_cd_pressure,g_mission_epoch,clock_state.age,channel,family);
}

static void CdReportPressurePoint(int lane, int f, const CdPressureExample* p)
{
    const CdObservedRoom* m=&p->room;
    const CdObservedDebt* d=&m->debt;
    hf->log(self,"CHAOS_PRESSURE_POINT: epoch=%u batch=%u lane=%d f=%d i=%u age=%.3f need=%u room=%u "
            "load=%u,%u,%u,%u margin=%lld,%lld,%lld,%lld,%lld "
            "cap=%u walk=%u queue=%u tracker=%lld promised=%lld alias=%d,%d,%d,%d "
            "other=%d,%d freight=%d,%d ships=%u,%u,%u weight=%d,%d,%d",
            g_cd_pressure.epoch,g_cd_pressure.batch,lane,f,p->serial,p->at,p->required,p->available,
            p->requested,p->hulls,p->troops,p->extra,
            (long long)m->floor[0],(long long)m->floor[1],(long long)m->floor[2],
            (long long)m->floor[3],(long long)m->floor[4],(unsigned)UK_MAX_WALKING_AI_CAP,m->walking,m->queued,
            (long long)m->tracker,(long long)m->promised,d->pending,d->known,d->visible,d->unseen,
            d->normal,d->original,d->ships,d->troops,m->cargo[0],m->cargo[1],m->cargo[2],
            d->weight,m->descriptors,m->roster);
}

static void CdReportPressure(int closing)
{
    CdPressureWindow* w=&g_cd_pressure;
    if (!w->active || (!closing && clock_state.age>=w->since && clock_state.age-w->since<30.0)) return;
    if (!hf || !hf->log || !self || w->epoch != g_mission_epoch) {
        CdPressureClose(w,0);
        return;
    }
    unsigned mask=0, examples=0;
    for (int lane=0; lane<CD_P_LANES; ++lane) for (int f=0; f<3; ++f) {
        const CdPressureLane* s=&w->lane[lane][f];
        if (!s->calls && !s->issued_hulls) continue;
        mask |= 1u << (lane*3+f);
        if (s->first.serial) ++examples;
        if (s->last.serial!=s->first.serial) ++examples;
        hf->log(self,"CHAOS_PRESSURE: epoch=%u batch=%u lane=%d f=%d start=%.3f end=%.3f close=%d lost=%u overflow=%d "
                "calls=%u kind=%u,%u,%u,%u,%u,%u invalid=%u,%u,%u,%u,%u,%u bind=%u,%u,%u,%u,%u ties=%u "
                "positive=%u dry=%u common=%u,%u,%u need=%u,%u,%u cargo=%u,%u,%u",
                w->epoch,w->batch,lane,f,w->since,clock_state.age,closing,w->dropped,s->overflow,
                s->calls,s->kind[0],s->kind[1],s->kind[2],s->kind[3],s->kind[4],s->kind[5],
                s->invalid[0],s->invalid[1],s->invalid[2],s->invalid[3],s->invalid[4],s->invalid[5],
                s->binding[0],s->binding[1],s->binding[2],s->binding[3],s->binding[4],s->tied,
                s->positive,s->without_cargo,s->with_unseen,s->unseen_alone,s->cargo_alone,
                s->need_20,s->need_40,s->other_need,s->admitted_hulls,s->issued_hulls,s->issued_troops);
        if (s->first.serial) CdReportPressurePoint(lane,f,&s->first);
        if (s->last.serial!=s->first.serial) CdReportPressurePoint(lane,f,&s->last);
    }
    hf->log(self,"CHAOS_PRESSURE_SEAL: epoch=%u batch=%u mask=%u points=%u",
        w->epoch,w->batch,mask,examples);
    CdPressureClose(w,1);
}

static void CdEndPressure(int handoff)
{
    if (g_cd_pressure.epoch!=g_mission_epoch || (!g_cd_pressure.active && !g_cd_pressure.batch)) return;
    CdReportPressure(1);
    if (hf && hf->log && self)
        hf->log(self,"CHAOS_PRESSURE_END: epoch=%u batches=%u lost=%u handoff=%d age=%.3f ships=%u,%u,%u",
            g_mission_epoch,g_cd_pressure.batch,g_cd_pressure.dropped,handoff,clock_state.age,
            g_d12_cargo_calls[0],g_d12_cargo_calls[1],g_d12_cargo_calls[2]);
    memset(&g_cd_pressure,0,sizeof(g_cd_pressure));
}

static int D12MeasuredRoom(uintptr_t gbase,uintptr_t director,int faction,CdObservedRoom* row){
    if(row) row->status=CD_P_INELIGIBLE;
    (void)gbase;if(!g_em_snap.valid || !g_owned_alias.enabled || g_owned_alias.blocked || g_owned_alias.ambiguous || !g_normal_ownership_known || g_normal_migration_block)return 0;
    if (row) row->status=CD_P_BAD_TRACKER;
    int64_t reserved=0;for(int f=0;f<3;++f){if(g_tracker.reserved[f]<0 || g_tracker.reserved[f]>64)return 0;reserved+=g_tracker.reserved[f];}
    int include_queue=faction!=-2 && faction<3;int selected=faction>=3?faction-3:faction;
    int64_t promises=(include_queue?g_spawn_queue.count:0u)+reserved;
    /* Stack-local pair only. Never reuse across the director roster read. */
    int paired_walk=-1;
    int64_t room=(int64_t)UK_MAX_WALKING_AI_CAP-g_em_snap.walking_ai_slots-D12ObservePotential(row,CD_P_WALK,&paired_walk,NULL)-promises;
    int64_t walking_margin=room;
    uint32_t floor=g_em_snap.gwnav_reserve?g_em_snap.gwnav_reserve:UK_EM_RESERVE_SLOTS;
    int64_t em=(int64_t)g_em_snap.free_slots-floor-D12ObservePotential(row,CD_P_EM,&paired_walk,NULL)-promises;
    /* Finish the roster read and cargo expiry before taking the final counts.
     * Only local snapshot arithmetic follows. A failed pass leaves the
     * independent family count in place, including its overflow sentinel. */
    int64_t slots=ChaosDirectorRosterFreeSlots(director);
    unsigned known[3]={UINT32_MAX,UINT32_MAX,UINT32_MAX};
    int64_t roster=slots-CHAOS_DIRECTOR_ROSTER_RESERVE-D12ObservePotential(row,CD_P_ROSTER,NULL,known)-promises;
    int64_t life=(int64_t)config.mission_budget-g_d12_mission_issued-promises;
    if(em<room)room=em;if(roster<room)room=roster;if(life<room)room=life;
    if (row) row->status=CD_P_BAD_FAMILY;
    if(selected>=0 && selected<3){
        int raw[3]={0},aliases[3];if(!OwnedAliasDescriptors(aliases))return 0;
        /* Only count the immutable descriptor bytes once per capture.
         * The roster can be resolved or pruned before the next capture.
         * Keep the original scan then, and price every commitment afresh. */
        if (g_em_snap.walking_family_valid)
            memcpy(raw,g_em_snap.walking_family,sizeof raw);
        else {
            for(uint32_t i=0;i<g_em_snap.em_cap;++i){
                const uint8_t* slot=g_em_snap.raw+(size_t)i*UK_EM_DESCRIPTOR_STRIDE;
                uint32_t eid=0;memcpy(&eid,slot+8,4);
                if(!eid || eid==UINT32_MAX || eid==g_em_snap.invalid_entity)continue;
                uint64_t res=0;memcpy(&res,slot,8);
                int family=ChaosEnemyFamilyEx(res);
                if(family>=0 && !ChaosIsProvenNonWalkingResource(res))++raw[family];
            }
        }
        int f=selected;
        if(known[f]==UINT32_MAX)known[f]=CdAliasKnown(&g_owned_alias,f);
        int64_t owned=(int64_t)g_owned_alias.pending[f]+known[f];if(owned<aliases[f])owned=aliases[f];
        int64_t committed=raw[f]-aliases[f]+owned+g_tracker.reserved[f]+2u*g_d12_cargo_troops[f]+2u*g_owned_alias.original_uncertain[f];
        for(uint32_t q=0;include_queue && q<g_spawn_queue.count;++q)if(g_spawn_queue.jobs[(g_spawn_queue.head+q)%UK_SPAWN_QUEUE_CAP].faction==f)++committed;
        int64_t family=(int64_t)config.faction_cap-committed;if(family<room)room=family;
        if (row) {
            row->walking=g_em_snap.walking_ai_slots;
            row->queued=include_queue ? g_spawn_queue.count : 0;
            row->promised=promises; row->tracker=reserved;
            for (int k=0; k<3; ++k) row->cargo[k]=g_d12_cargo_calls[k];
            CdPressureMargins(row,walking_margin,em,roster,life,family);
        }
    }
    return room<=0?0:room>560?560:(int)room;
}
static int D12OwnedGlobalRoom(uintptr_t gbase,uintptr_t director,int faction){
    return D12MeasuredRoom(gbase,director,faction,NULL);
}
static int D12CarryCallHeadroom(uintptr_t gbase,uintptr_t director,unsigned count){
    ChaosRefreshEmSnapshot(gbase,clock_state.age);if(!g_em_snap.valid)return 0;
    uint32_t floor=g_em_snap.gwnav_reserve?g_em_snap.gwnav_reserve:UK_EM_RESERVE_SLOTS;
    return (uint64_t)g_em_snap.walking_ai_slots+D12UnseenPotential(0)+count<=UK_MAX_WALKING_AI_CAP &&
      (uint64_t)D12UnseenPotential(1)+count+floor<=g_em_snap.free_slots && ChaosDirectorRosterFreeSlots(director)>(int)CHAOS_DIRECTOR_ROSTER_RESERVE;
}
/* HOST mechanical policy only: raw descriptors, not known-living census.
 * Do not broaden the coupled solo health/private-ownership predicate. */
static int ChaosD12PhysicalSelection(uintptr_t gbase);
static int D12HostCardinalityScope(uintptr_t gbase)
{
    if(!ChaosD12PhysicalSelection(gbase) || !hf || !hf->session)return 0;
    HfSession session={0};session.role=UINT32_MAX;hf->session(self,&session);
    return session.role==HF_SESSION_HOST || (g_coop_seen_in_mission && hf->version>=17u && session.role==HF_SESSION_SOLO);
}
static int D12PartialCardinalityScope(uintptr_t gbase)
{return D12OwnedScope(gbase) || D12HostCardinalityScope(gbase);}
static int D12HostRatioView(int raw[3],int deferred[3])
{
    memset(raw,0,3*sizeof *raw);memset(deferred,0,3*sizeof *deferred);
    if(!g_em_snap.valid || g_em_snap.em_cap>UK_EM_MAX_DESCRIPTOR_CAP ||
       g_spawn_queue.count>UK_SPAWN_QUEUE_CAP)return 0;
    if(g_em_snap.walking_family_valid)
        memcpy(raw,g_em_snap.walking_family,sizeof g_em_snap.walking_family);
    else for(uint32_t i=0;i<g_em_snap.em_cap;++i){
        const uint8_t* row=g_em_snap.raw+(size_t)i*UK_EM_DESCRIPTOR_STRIDE;
        uint64_t resource=0;uint32_t entity=0;memcpy(&resource,row,8);memcpy(&entity,row+8,4);
        int f=ChaosEnemyFamilyEx(resource);
        if(entity && entity!=UINT32_MAX && entity!=g_em_snap.invalid_entity && f>=0 &&
           !ChaosIsProvenNonWalkingResource(resource))++raw[f];
    }
    for(int f=0;f<3;++f){if(g_tracker.reserved[f]<0 || g_tracker.reserved[f]>64)return 0;deferred[f]=g_tracker.reserved[f];}
    for(uint32_t q=0;q<g_spawn_queue.count;++q){unsigned f=g_spawn_queue.jobs[(g_spawn_queue.head+q)%UK_SPAWN_QUEUE_CAP].faction;if(f<3)++deferred[f];}
    return 1;
}
static int D12HostRatioAdmission(uintptr_t gbase,int faction,int requested)
{
    if(!D12HostCardinalityScope(gbase))return requested;
    int raw[3],deferred[3];if(requested<=0 || !D12HostRatioView(raw,deferred))return 0;
    int room=D12EffectiveRatioRoom(g_native_faction,raw,raw,deferred,faction);
    int admitted=requested<room?requested:room;
    static double last=-100.0;if(clock_state.age<last || clock_state.age-last>=5.0){last=clock_state.age;
        hf->log(self,"CHAOS_D12_HOST_RAW_ADMISSION: faction=%d requested=%d admitted=%d room=%d raw=%d,%d,%d deferred=%d,%d,%d selection_basis=raw_physical_plus_current_promises health_filtered=0 late_birth_guarantee=0",faction,requested,admitted,room,raw[0],raw[1],raw[2],deferred[0],deferred[1],deferred[2]);}
    return admitted;
}

/* Re-evaluate at EACH admission boundary, before queue/cargo promise creation.
 * Cached observation is capture-scoped; deferred commitments are always fresh. */
static unsigned D12ActiveCargoRatioTroops(int f)
{
    if (f < 0 || f >= 3) return 0u;
    unsigned cur = g_d12_cargo_troops[f];
    if (cur == 0u) {
        g_d12_cargo_ratio_seen[f] = 0u;
        g_d12_cargo_ratio_until[f] = 0.0;
        g_d12_cargo_ratio_expired[f] = 0u;
        return 0u;
    }
    if (cur != g_d12_cargo_ratio_seen[f]) {
        double r_ttl = ChaosCloneWarsD12Active() ? CHAOS_TRANSPORT_TIMEOUT_S : CHAOS_D12_CARGO_DEBT_TTL_S;
        g_d12_cargo_ratio_seen[f] = cur;
        g_d12_cargo_ratio_until[f] = isfinite(clock_state.age)
                                     ? (clock_state.age + r_ttl)
                                     : r_ttl;
        g_d12_cargo_ratio_expired[f] = 0u;
    }
    if (!g_d12_cargo_ratio_expired[f] && isfinite(clock_state.age) &&
        clock_state.age >= g_d12_cargo_ratio_until[f] &&
        !(g_pending.active && g_pending.is_transport && g_pending.faction == f)) {
        g_d12_cargo_ratio_expired[f] = 1u;
        if (hf && hf->log && self) {
            hf->log(self, "CHAOS_D12_CARGO_DEBT_DECAY: faction=%d decayed_ratio_troops=%u capacity_debt_retained=%u age=%.1f",
                    f, cur, cur, clock_state.age);
        }
    }
    return g_d12_cargo_ratio_expired[f] ? 0u : cur;
}
/* NULL after an entered private constructor is unresolved, never cancelled.
 * Track only these calls, up to the D12 faction cap. Their planning weight
 * may expire. The process lifetime safety ledger remains authoritative.
 * Birth callbacks are aggregate per faction, so the number excluded from
 * planning can never exceed the continuously outstanding mission count. */
#define CHAOS_D12_NULL_PLAN_SECONDS 60.0
#define CHAOS_D12_NULL_PLAN_MAX 420u
typedef struct ChaosD12NullPlan {
    double until[CHAOS_D12_NULL_PLAN_MAX];
    unsigned head, count, aged;
} ChaosD12NullPlan;
static ChaosD12NullPlan g_d12_null_plan[CHAOS_FACTIONS];

static void D12TrimNullPlan(int f)
{
    ChaosD12NullPlan* plan = &g_d12_null_plan[f];
    unsigned outstanding = g_owned_alias.planned_pending[f];
    if (plan->count <= outstanding) return;
    unsigned remove = plan->count - outstanding;
    plan->head = (plan->head + remove) % CHAOS_D12_NULL_PLAN_MAX;
    plan->count = outstanding;
    plan->aged = plan->aged > remove ? plan->aged - remove : 0;
}

static void D12RememberNullPlan(int f)
{
    ChaosD12NullPlan* plan = &g_d12_null_plan[f];
    if (plan->count >= CHAOS_D12_NULL_PLAN_MAX ||
        plan->count >= g_owned_alias.planned_pending[f] || !isfinite(clock_state.age)) return;
    plan->until[(plan->head + plan->count) % CHAOS_D12_NULL_PLAN_MAX] =
        clock_state.age + CHAOS_D12_NULL_PLAN_SECONDS;
    ++plan->count;
}

static unsigned D12AgedNullPlan(int f)
{
    D12TrimNullPlan(f);
    ChaosD12NullPlan* plan = &g_d12_null_plan[f];
    if (!plan->count || !isfinite(clock_state.age) || !ChaosCloneWarsD12Active()) return 0;
    unsigned before = plan->aged;
    while (plan->aged < plan->count &&
           clock_state.age >= plan->until[(plan->head + plan->aged) % CHAOS_D12_NULL_PLAN_MAX])
        ++plan->aged;
    if (before != plan->aged && hf && hf->log && self)
        hf->log(self, "CHAOS_D12_NULL_PLAN: faction=%d aged=%u pending=%u capacity_retained=1 grace=60",
                f, plan->aged, g_owned_alias.pending[f]);
    return plan->aged;
}

static void D12RatioDeferred(int deferred[3])
{
    memset(deferred,0,3*sizeof *deferred);ChaosAddPhysicalDeferredPopulation(deferred);
    for (int f = 0; f < CHAOS_FACTIONS; ++f) deferred[f] -= (int)D12AgedNullPlan(f);
    /* Ship reservations have separate capacity and planning windows. */
    for(int f=0;f<3;++f){int64_t extra=(int64_t)D12ActiveCargoRatioTroops(f)-g_tracker.reserved[f];
        if(extra>0){int64_t total=(int64_t)deferred[f]+extra;deferred[f]=total>INT32_MAX?INT32_MAX:(int)total;}}
}
/* An earlier ship can be outside the planning window, but still inside
 * the 60s physical window. Booking this hull refreshes aggregate planning.
 * Its own original escorts were admitted without that expired amount.
 * Reduce only the planning top-up in this local recheck. Preserve every
 * tracker reservation, queued job, private commitment and physical hold. */
static int D12OriginalEscort(const ChaosSpawnJob* job,const ChaosActiveDropZone* dz)
{
    return dz && dz->expired_peer_slot && job->drop_zone_id==dz->id &&
           job->faction==dz->faction && !job->native_variety &&
           job->delivery_kind==CHAOS_DELIVERY_DROPZONE_ESCORT && job->owner_epoch==g_mission_epoch &&
           job->passenger_id>dz->original_escort_after && job->passenger_id<=dz->original_escort_through;
}
static void D12EscortDeferred(int f,const ChaosActiveDropZone* dz,int deferred[3])
{
    if(!dz || !dz->expired_peer_slot || dz->expired_peer_slot>2 || f<0 || f>=CHAOS_BUGS ||
       g_native_faction<0 || g_native_faction>=CHAOS_FACTIONS || f==g_native_faction ||
       !ChaosCloneWarsD12Active() || dz->faction!=f ||
       !dz->ship_bound || !dz->touchdown_verified || dz->cancelled ||
       !(clock_state.age>=dz->touchdown_age && clock_state.age<dz->expires_age))return;
    int peer=dz->expired_peer_slot-1;
    unsigned prior=g_d12_cargo_slot_troops[f][peer], current=g_d12_cargo_slot_troops[f][1-peer];
    if(!prior || prior>6 || !current || current>6 || current!=dz->expected_passengers ||
       g_d12_cargo_calls[f]!=2 || g_d12_cargo_troops[f]!=prior+current ||
       g_d12_cargo_ratio_seen[f]!=prior+current || g_d12_cargo_ratio_expired[f] ||
       g_d12_cargo_slot_until[f][1-peer]!=dz->opened_age+CHAOS_D12_CARGO_WINDOW_TTL_S ||
       !(g_d12_cargo_slot_until[f][peer]>clock_state.age &&
         g_d12_cargo_slot_until[f][peer]<g_d12_cargo_slot_until[f][1-peer]))return;
    if(g_tracker.reserved[f]>=0 && (unsigned)g_tracker.reserved[f]<=current &&
       deferred[f]>=(int)(prior+current) && deferred[f]<INT32_MAX)
        deferred[f]-=(int)prior;
}
static int D12RatioAdmissionFor(uintptr_t gbase,int faction,int requested,int dry_breach,
                                const ChaosActiveDropZone* landed, int floor_offer)
{
    if(!D12OwnedScope(gbase))return dry_breach ? 0 : D12HostRatioAdmission(gbase,faction,requested);
    ChaosExpireD12CargoWindows(clock_state.age);
    ChaosPopulationObservation observation;
    if(requested<=0 || !ChaosReadD12Observation(&observation) || !observation.context_generation || !observation.context_health)return 0;
    int deferred[3];D12RatioDeferred(deferred);
    if(landed)D12EscortDeferred(faction,landed,deferred);
    int load=0;
    int room=D12EffectiveRatioRoomWithLoad(g_native_faction,observation.known_live,observation.possible,deferred,faction,&load,floor_offer);
    /* A provisional dry opening cannot borrow the ordinary host path, accept
     * a different quota or displace a ship that became viable during placement. */
    if (dry_breach && (faction != CHAOS_BUGS || room != requested ||
        !ChaosD12DryBreachAllowedTier(ChaosWarTier(),g_native_faction,observation.known_live,observation.possible,
                                  deferred,load,room))) return 0;
    int accepted=requested<room?requested:room;
    static double last=-100.0;
    if(clock_state.age<last || clock_state.age-last>=5.0){last=clock_state.age;
        hf->log(self,"CHAOS_D12_RATIO_ADMISSION: faction=%d requested=%d admitted=%d ratio_room=%d known_native=%d deferred=%d,%d,%d unknown_native_no_entitlement=1 capacity_unchanged=1",faction,requested,accepted,room,g_native_faction>=0&&g_native_faction<3?observation.known_live[g_native_faction]:0,deferred[0],deferred[1],deferred[2]);}
    return accepted;
}

static int D12RatioAdmissionEx(uintptr_t gbase,int faction,int requested,int dry_breach)
{
    return D12RatioAdmissionFor(gbase,faction,requested,dry_breach,NULL,g_floor_dispatch);
}
static int D12RatioAdmission(uintptr_t gbase,int faction,int requested)
{
    return D12RatioAdmissionEx(gbase,faction,requested,0);
}

/* Called only for an already-popped UNSENT job whose ordinary ratio room is0.
 * Surplus unsent promises must not deadlock the still-entitled requests. */
static int D12PoppedUnsentSurplus(uintptr_t gbase,int faction,const ChaosActiveDropZone* landed)
{
    ChaosPopulationObservation observation;
    if(!D12OwnedScope(gbase) || faction<0 || faction>=CHAOS_FACTIONS ||
       !ChaosReadD12Observation(&observation) || !observation.context_generation ||
       !observation.context_health)return 0;
    int deferred[3];D12RatioDeferred(deferred);
    int queued=0;
    for(uint32_t q=0;q<g_spawn_queue.count;++q){
        const ChaosSpawnJob* other=&g_spawn_queue.jobs[(g_spawn_queue.head+q)%UK_SPAWN_QUEUE_CAP];
        if(other->faction!=faction)continue;
        ++queued;
        if(landed && !D12OriginalEscort(other,landed))landed=NULL;
    }
    /* Apply the same local recheck for surplus only for an unmixed cohort. */
    if(landed)D12EscortDeferred(faction,landed,deferred);
    if(queued<=0 || deferred[faction]<queued)return 0;
    /* Local proof only. Never modify private pending, reservations or cargo. */
    deferred[faction]-=queued;
    int entitlement=D12EffectiveRatioRoom(g_native_faction,observation.known_live,
                                          observation.possible,deferred,faction);
    if(entitlement<=0 || queued<entitlement)return 0;
    static double last[3]={-100.0,-100.0,-100.0};
    if(clock_state.age<last[faction] || clock_state.age-last[faction]>=5.0){
        last[faction]=clock_state.age;
        hf->log(self,"CHAOS_D12_UNSENT_CANCEL: faction=%d reason=d12_unsent_ratio_surplus remaining_same_faction_queue=%d entitlement_excluding_unsent_queue=%d constructor_sent=0 issued_debt_untouched=1",
                faction,queued,entitlement);
    }
    return 1; /* Pop already removed exactly this promise; do not requeue it. */
}

/* Foreign promises can make the native floor ask for another Bot
 * outpost while actual Bots already occupy three of five live slots.
 * On the solo physical route, let the other approved deliveries catch
 * up first. Keep the opening and low-population recovery unchanged. */
static unsigned D12LivingCandidates(int native, int tech, const int known[3], unsigned ready)
{
    if (native!=CHAOS_BOTS || g_native_faction!=native || (tech!=11 && tech!=12) ||
        ready!=7u || !isfinite(clock_state.age) || clock_state.age<60.0 ||
        !g_host_opts.loaded_from_file || g_host_opts.theater_preset!=CD_THEATER_CLONE_WARS ||
        known[CHAOS_BOTS]<=0 || known[CHAOS_SQUIDS]<=0 || known[CHAOS_BUGS]<=0) return ready;
    const CdActiveMode mode=g_detected_mods_mode!=CD_MODE_AUTO ? g_detected_mods_mode : g_host_opts.active_mode;
    if (mode!=CD_MODE_CLONES && mode!=CD_MODE_EMPIRE) return ready;
    int64_t bots=known[CHAOS_BOTS], total=bots+known[CHAOS_SQUIDS]+known[CHAOS_BUGS];
    return total>=30 && 5*bots>=3*total ? ready & ~(1u<<CHAOS_BOTS) : ready;
}

static int ChooseTheaterPopulationFactionInternal(uintptr_t gbase, int native, int diff, int batch,int physical_only)
{
    int live[CHAOS_FACTIONS] = {0};
    unsigned species[CHAOS_FACTIONS][CHAOS_CURATED_PER_FACTION] = {{0}};
    unsigned ready = 0u;
    if (!g_em_snap.valid) return -1;
    /* Many virtual battalions can ask about the same capture in one tick.
     * Reuse only the immutable counts. Re-evaluate all queues, commitments,
     * health and peer eligibility at their original call sites. */
    if (g_em_snap.walking_family_valid) {
        memcpy(live,g_em_snap.walking_family,sizeof live);
        memcpy(species,g_em_snap.walking_species,sizeof species);
    } else {
        for (uint32_t i = 0; i < g_em_snap.em_cap; ++i) {
            const uint8_t* row = g_em_snap.raw + (size_t)i * UK_EM_DESCRIPTOR_STRIDE;
            uint64_t resource = 0u;
            uint32_t entity = 0u;
            memcpy(&resource, row, 8u);
            memcpy(&entity, row + 8u, 4u);
            int f = ChaosEnemyFamilyEx(resource);
            if (entity && entity != UINT32_MAX && entity != g_em_snap.invalid_entity &&
                f >= 0 && !ChaosIsProvenNonWalkingResource(resource)) {
                ++live[f];
                ChaosCountSpecies(species[f],f,resource);
            }
        }
    }
    if (native>=0 && native<3) for (int r=0;r<12;++r)
        if (species[native][r]) g_d12_seen_native_mask|=(uint16_t)(1u<<r);
    ChaosPopulationObservation observation;int d12_health=ChaosD12HealthSelection(gbase);
    int health_view=d12_health?ChaosReadD12Observation(&observation):(OwnedAliasLane(gbase,native) && ChaosBuildPopulationObservation(&observation));
    static double last_composition_log = -100.0;
    if (clock_state.age < last_composition_log || clock_state.age - last_composition_log >= 15.0) {
        last_composition_log = clock_state.age;
        const char* target_label = (ChaosCloneWarsD12Active() && ChaosIsUltrakillActiveInMission(gbase))
                                   ? "50/25/25" : "80/10/10";
        hf->log(self, "CHAOS_POPULATION_TARGET: native=%s target=%s bots=%d squids=%d bugs=%d queued=%u walking_ai=%u count_basis=raw_valid_em_descriptors health_filtered=0",
                native >= 0 && native < CHAOS_FACTIONS ? chaos_faction_names[native] : "unknown",
                target_label,
                live[0], live[1], live[2], g_spawn_queue.count, g_em_snap.walking_ai_slots);
        for (int f = 0; f < CHAOS_FACTIONS; ++f) {
            char detail[256]; int used = 0;
            for (int r = 0; r < CHAOS_CURATED_PER_FACTION; ++r)
                used += snprintf(detail + used, sizeof detail - (size_t)used, "%s%u:%u", r ? "," : "", kCuratedRows[f][r], species[f][r]);
            hf->log(self, "CHAOS_POPULATION_SPECIES: faction=%s roster_row_live_counts=%s count_basis=raw_valid_em_descriptors legacy_key=1 health_filtered=0", chaos_faction_names[f], detail);
        }
        if(health_view)hf->log(self,"CHAOS_POPULATION_HEALTH: raw=%d,%d,%d known_live=%d,%d,%d known_dead=%d,%d,%d unknown=%d,%d,%d selection_possible=%d,%d,%d generation_context=%d health_context=%d unknown_policy=count_possible capacity=raw_plus_process_debt ledger_retired_by_observation=0 hash_read_budget_remaining=%u hash_budget_exhausted=%d",
            observation.raw[0],observation.raw[1],observation.raw[2],observation.known_live[0],observation.known_live[1],observation.known_live[2],observation.known_dead[0],observation.known_dead[1],observation.known_dead[2],observation.unknown[0],observation.unknown[1],observation.unknown[2],observation.possible[0],observation.possible[1],observation.possible[2],observation.context_generation,observation.context_health,observation.hash_reads_remaining,observation.hash_budget_exhausted);
    }
    if(health_view)memcpy(live,observation.possible,sizeof observation.possible);
    if(physical_only)ChaosAddPhysicalDeferredPopulation(live);else ChaosAddDeferredPopulation(live);
    for (int f = 0; f < CHAOS_FACTIONS; ++f) {
        if (ChaosWeight(&config, f, diff) > 0 && g_rosters_loaded[f] &&
            (f == native || (g_faction_resident[f] && PeersReadyForFaction(gbase, f)))) ready |= 1u << f;
    }
    if(ChaosNormalCloneWarsPopulation(diff) && !ChaosIsUltrakillActiveInMission(gbase)){
        ChaosEvidence owned={0};ChaosReadNormalOwnedCommitments(&owned);
        for(int f=0;f<3;++f){ChaosConfig a;ChaosEvidence c;
            if(NormalEscrowAdmission(diff>=7,&config,&owned,live,native,f,&a,&c)<=0)ready&=~(1u<<f);
        }
        return ChaosChooseNormalPopulationTarget(native,live,ready,g_last_foreign_faction);
    }
    if(physical_only && D12OwnedScope(gbase)){uintptr_t director=0;if(!ReadDirectorContext(gbase,&director,NULL,NULL))return -1;
        for(int f=0;f<3;++f) {
            const int upstream=(ready&(1u<<f))!=0;
            const int permitted=D12CanReserve(f);
            CdObservedRoom why={0};
            int remaining=permitted ? D12MeasuredRoom(gbase,director,f,&why) : 0;
            if (!permitted || remaining<=0) ready&=~(1u<<f);
            CdPressureLane* lane=CdCurrentPressure(CD_P_CHOICE,f);
            if (!upstream) CdPressureExcluded(lane,CD_P_UPSTREAM);
            else if (!permitted) CdPressureExcluded(lane,CD_P_RESERVE);
            else CdPressureMeasured(lane,&why,clock_state.age,remaining,1,0,0,0,0);
        }
    }
    int chosen;
    if(physical_only && D12OwnedScope(gbase)){
        ChaosExpireD12CargoWindows(clock_state.age);
        if(!health_view || !observation.context_generation || !observation.context_health)return -1;
        int deferred[3];D12RatioDeferred(deferred);
        if (ChaosCloneWarsD12Active()) {
            int walk_unseen = (g_em_snap.valid ? (int)g_em_snap.walking_ai_slots : 0) + D12UnseenPotential(0);
            if (!D12Opening(native)) ready = D12LivingCandidates(native,diff,observation.known_live,ready);
            chosen = D12Opening(native)
                ? D12ChooseOpening(native,observation.known_live,observation.possible,deferred,ready)
                : ChaosD12CloneWarsRatioChooseTier(ChaosWarTier(),native, observation.known_live, observation.possible,
                                                  deferred, ready, g_last_foreign_faction, walk_unseen);
        } else {
            chosen = ChaosD12RatioChoose(native,observation.known_live,observation.possible,deferred,ready,g_last_foreign_faction);
        }
        static double ratio_log=-100.0;
        if(clock_state.age<ratio_log || clock_state.age-ratio_log>=5.0){ratio_log=clock_state.age;
            CdReportPressure(0);
            hf->log(self,"CHAOS_D12_RATIO_TARGET: known=%d,%d,%d possible=%d,%d,%d deferred=%d,%d,%d room=%d,%d,%d ready_mask=%u chosen=%d primary_pending_no_foreign_credit=1 opening=%d nearby=%d",
                observation.known_live[0],observation.known_live[1],observation.known_live[2],observation.possible[0],observation.possible[1],observation.possible[2],deferred[0],deferred[1],deferred[2],
                D12EffectiveRatioRoom(native,observation.known_live,observation.possible,deferred,0),D12EffectiveRatioRoom(native,observation.known_live,observation.possible,deferred,1),D12EffectiveRatioRoom(native,observation.known_live,observation.possible,deferred,2),ready,chosen,D12Opening(native),g_front.nearby);}

    }else if(physical_only && D12HostCardinalityScope(gbase)){
        int raw[3],deferred[3];if(!D12HostRatioView(raw,deferred))return -1;
        chosen=D12Opening(native) ? D12ChooseOpening(native,raw,raw,deferred,ready)
            : ChaosCloneWarsD12Active() ? ChaosD12CloneWarsRatioChooseTier(ChaosWarTier(),native,raw,raw,deferred,ready,g_last_foreign_faction,
                (int)g_em_snap.walking_ai_slots + D12UnseenPotential(0))
            : ChaosD12RatioChoose(native,raw,raw,deferred,ready,g_last_foreign_faction);
        static double host_last=-100.0;if(clock_state.age<host_last || clock_state.age-host_last>=5.0){host_last=clock_state.age;
            hf->log(self,"CHAOS_D12_HOST_RAW_TARGET: raw=%d,%d,%d deferred=%d,%d,%d room=%d,%d,%d ready_mask=%u chosen=%d selection_basis=raw_physical_plus_current_promises health_filtered=0",raw[0],raw[1],raw[2],deferred[0],deferred[1],deferred[2],D12EffectiveRatioRoom(native,raw,raw,deferred,0),D12EffectiveRatioRoom(native,raw,raw,deferred,1),D12EffectiveRatioRoom(native,raw,raw,deferred,2),ready,chosen);}
    }else chosen=ChaosChoosePopulationTargetFair(native,live,batch,ready,g_last_foreign_faction);
    if(physical_only){static double last=-100.0;if(clock_state.age<last || clock_state.age-last>=5.0){last=clock_state.age;
        hf->log(self,"CHAOS_D12_PHYSICAL_TARGET: bots=%d squids=%d bugs=%d ready_mask=%u chosen=%d batch=%d virtual_excluded=1 raw_capacity_unchanged=1 selection_basis=%s",live[0],live[1],live[2],ready,chosen,batch,D12OwnedScope(gbase)?"ratio_target_line_legacy_counts_display_only":(D12HostCardinalityScope(gbase)?"host_raw_target_line_legacy_counts_display_only":"physical_planned"));}}
    return chosen;
}

static int ChooseTheaterPopulationFaction(uintptr_t gbase,int native,int diff,int batch)
{return ChooseTheaterPopulationFactionInternal(gbase,native,diff,batch,0);}
/* Physical counts are host-local observations, not virtual army strength.
 * This does not enable co-op private ownership, health census, or new authority. */
static int ChaosD12PhysicalSelection(uintptr_t gbase)
{
    if(ChaosD12HealthSelection(gbase))return 1; /* exact existing solo SDK17 scope */
    if(!hf || hf->version<16u || !hf->session || !hf->game_state || !Host() ||
       hf->game_state(self)!=HF_STATE_MISSION || !config.enabled ||
       ChaosLiveMissionDifficulty(gbase)!=12 || !ChaosIsUltrakillActiveInMission(gbase))return 0;
    HfSession session={0};session.role=UINT32_MAX;hf->session(self,&session);
    return session.role==HF_SESSION_HOST || (g_coop_seen_in_mission && hf->version>=17u && session.role==HF_SESSION_SOLO);
}
static int ChoosePhysicalTheaterPopulationFaction(uintptr_t gbase,int native,int diff,int batch)
{return ChooseTheaterPopulationFactionInternal(gbase,native,diff,batch,ChaosD12PhysicalSelection(gbase));}

/* Read-only normal-theater telemetry must not depend on the 150s wave timer. */
static void ServiceNormalCloneWarsPopulationCensus(uintptr_t gbase, int diff)
{
    if (!Host() || !landed || !config.enabled || !ChaosNormalCloneWarsPopulation(diff) ||
        ChaosIsUltrakillActiveInMission(gbase) ||
        !isfinite(clock_state.age) || clock_state.age < g_normal_census_next_age) return;
    g_normal_census_next_age = clock_state.age + 15.0;
    ChaosRefreshEmSnapshot(gbase, clock_state.age);
    (void)ChooseTheaterPopulationFaction(gbase, g_native_faction, diff, config.squad_size);
}

static int ResolveTransportCargoSlot(uintptr_t pass_comp, uint32_t active, uintptr_t descs,
                                     uintptr_t cargo_base, uint32_t prev_active, uint32_t ship_hint,
                                     uint32_t* slot_out, uint32_t* ship_out)
{
    uint32_t slot = 0xFFFFFFFFu;
    if (ship_hint != 0u && HashFindU32(pass_comp + 0x20u, ship_hint, &slot) && slot < active) {
        *slot_out = slot;
        *ship_out = ship_hint;
        return 1;
    }
    if (active > prev_active && active <= 256u && descs) {
        for (uint32_t s = prev_active; s < active; s++) {
            uintptr_t edesc = 0;
            uint64_t eres = 0;
            uint32_t eeid = 0, hslot = 0xFFFFFFFFu;
            if (!ReadPtr(descs + (uintptr_t)s * 8u, &edesc) ||
                !ReadMem(edesc, &eres, sizeof eres) || !ChaosIsTransportResource(eres) ||
                !ReadMem(edesc + 8u, &eeid, sizeof eeid))
                continue;
            if (!HashFindU32(pass_comp + 0x20u, eeid, &hslot) || hslot != s) continue;
            if (ReadU32(cargo_base + (uintptr_t)s * CHAOS_CARGO_STRIDE, 99u) != 0u ||
                ReadU32(cargo_base + (uintptr_t)s * CHAOS_CARGO_STRIDE + 0x48u, 0u) != 3u)
                continue;
            *slot_out = s;
            *ship_out = eeid;
            return 1;
        }
    }
    return 0;
}

static uintptr_t ChaosTransportCargoSlot(uintptr_t gbase, int faction, uint32_t prev_active,
                                         uint32_t ship_hint, uint32_t* slot_out, uint32_t* ship_out,
                                         uintptr_t* seats_base)
{
    uintptr_t pass_comp = 0, descs = 0, cargo_base = 0;
    uint32_t active = 0;
    if (!ReadPtr(gbase + CHAOS_PASSENGER_RVA, &pass_comp) ||
        !ReadMem(pass_comp + 0x10u, &active, sizeof active) || active == 0u || active > 256u ||
        !ReadPtr(pass_comp + 0x50u, &cargo_base))
        return 0;
    ReadPtr(pass_comp + 0x38u, &descs);

    uint32_t slot = 0xFFFFFFFFu, ship_eid = ship_hint;
    if (!ResolveTransportCargoSlot(pass_comp, active, descs, cargo_base, prev_active, ship_hint,
                                   &slot, &ship_eid))
        return 0;

    uintptr_t descriptor = 0u;
    uint64_t resource = 0u;
    uint64_t expected = faction == CHAOS_BOTS ? CHAOS_ENTITY_DROPSHIP : CHAOS_ENTITY_WARPSHIP;
    if (!descs || !ReadPtr(descs + (uintptr_t)slot * 8u, &descriptor) ||
        !ReadMem(descriptor, &resource, 8u) || resource != expected ||
        ReadU32(descriptor + 8u, 0u) != ship_eid) return 0;
    if (seats_base) ReadPtr(pass_comp + 0x48u, seats_base);
    if (slot_out) *slot_out = slot;
    if (ship_out) *ship_out = ship_eid;
    return cargo_base + (uintptr_t)slot * CHAOS_CARGO_STRIDE;
}

static int FixTransportCargoSlot(uintptr_t gbase, int faction, uint32_t cargo_faction,
                                 uint32_t prev_active, uint32_t ship_hint,
                                 const int idxs[6], int sq)
{
    uint32_t slot, ship_eid;
    uintptr_t seats_base = 0;
    uintptr_t slot_addr = ChaosTransportCargoSlot(gbase,faction,prev_active,ship_hint,&slot,&ship_eid,&seats_base);
    if (!slot_addr) return 0;
    uint32_t cur_fac = ReadU32(slot_addr, 0xFFFFFFFFu);
    uint32_t kind = ReadU32(slot_addr + 0x48u, 0u);
    if ((cur_fac != 0u && cur_fac != cargo_faction) || kind != 3u) return 0;

    int wrote_fac = 0;
    if (cur_fac == 0u) {
        if (!WriteU32(slot_addr, cargo_faction)) return 0;
        wrote_fac = 1;
    }
    if (!g_pending.ship_entity && ship_eid) g_pending.ship_entity = ship_eid;
    g_pending.cargo_patched = 1;

    uint32_t c_cnt = ReadU32(slot_addr + 0x04u, 0u);
    uint32_t repaired = 0u;
    if (idxs && sq > 0 && c_cnt > 0u && c_cnt <= 16u) {
        uintptr_t seats_addr = seats_base ? (seats_base + (uintptr_t)slot * CHAOS_SEATS_STRIDE) : 0u;
        uint32_t s_cnt = seats_addr ? ReadU32(seats_addr + 0x3CCu, 0u) : 0u;
        for (uint32_t k = 0; k < c_cnt; k++) {
            uint32_t ridx = ReadU32(slot_addr + 0x08u + (uintptr_t)k * 4u, 0u);
            if (ridx == 0xFFFFFFFFu) {
                uint32_t curated = kCuratedRows[faction][idxs[k % (uint32_t)sq]];
                if (WriteU32(slot_addr + 0x08u + (uintptr_t)k * 4u, curated)) {
                    ++repaired;
                    if (seats_addr && s_cnt == c_cnt &&
                        ReadU32(seats_addr + 0x80u + (uintptr_t)k * 4u, 0u) == 0xFFFFFFFFu) {
                        WriteU32(seats_addr + 0x80u + (uintptr_t)k * 4u, curated);
                    }
                }
            }
        }
    }
    if (wrote_fac || repaired > 0u) {
        hf->log(self, "CHAOS_PASSENGER_PATCH: faction=%s ship=%u slot=%u cargo_faction=%u count=%u repaired=%u",
                chaos_faction_names[faction], ship_eid, slot, cargo_faction, c_cnt, repaired);
    }
    return 1;
}

/* The game can retire the director during either SDK write or the
 * synchronous carrier constructor. Reacquire the global for every check.
 * A failed write is ambiguous until the actual pair has been read back. */
static int ChaosDirectorPair(uintptr_t gb,uintptr_t dir,uint32_t mask,uintptr_t roster)
{
    uintptr_t current=0,rows=0;
    uint32_t faction=0;
    return g_phase!=PHASE_ENDED && ReadPtr(gb+CHAOS_DIRECTOR_RVA,&current) && current==dir &&
           ReadMem(dir+0x518BCu,&faction,4) && faction==mask &&
           ReadPtr(dir+0x660u,&rows) && rows==roster;
}
static int ChaosRestoreDirector(uintptr_t gb,uintptr_t dir,uint32_t mask,uintptr_t roster,
                                uint32_t old_mask,uintptr_t old_roster)
{
    for (unsigned attempt=0;attempt<2 && g_phase!=PHASE_ENDED;++attempt) {
        if (roster!=old_roster && ChaosDirectorPair(gb,dir,mask,roster))
            WriteU64(dir+0x660u,old_roster);
        if (mask!=old_mask && ChaosDirectorPair(gb,dir,mask,old_roster))
            WriteU32(dir+0x518BCu,old_mask);
        if (ChaosDirectorPair(gb,dir,old_mask,old_roster)) return 1;
    }
    return 0;
}

static int ChaosTransportRole(uintptr_t gb,int f,int slot,unsigned offset)
{
    if ((unsigned)f>=CHAOS_FACTIONS || (unsigned)slot>=CHAOS_CURATED_PER_FACTION) return 0;
    const ChaosRosterUnit *u=&g_rosters[f][slot];
    uintptr_t roster=gb+FactionRosterRva(f), rows=0;
    uint32_t r=kCuratedRows[f][slot], count=ReadU32(roster+8,0);
    return u->valid && u->role_id && r<count && count<=512 && ReadPtr(roster,&rows) &&
        rows+(uintptr_t)r*CHAOS_ROSTER_ROW_STRIDE==u->row_addr &&
        ChaosLiveRole(u->row_addr,offset,u->entity_hash,u->role_id);
}

static int ChaosFindCachedRosterUnit(uintptr_t gbase, int faction, int max_slots,
                                     unsigned weight_offset, uint64_t ship_hash)
{
    if (faction < 0 || faction >= CHAOS_FACTIONS) return -1;
    if (max_slots > CHAOS_CURATED_PER_FACTION) max_slots = CHAOS_CURATED_PER_FACTION;
    for (int r = 0; r < max_slots; ++r) {
        const ChaosRosterUnit* u = &g_rosters[faction][r];
        if (!u->valid || !u->row_addr || !u->entity_hash) continue;
        if (ship_hash && (!ChaosTransportRole(gbase,faction,r,weight_offset) ||
                          !ChaosUnitCanMountTransport(gbase,ship_hash,u->entity_hash))) continue;
        if (ChaosEnemyCache64IsCached(gbase, u->entity_hash)) return r;
    }
    return -1;
}

#ifdef CHAOS_UNIT_TEST
static void DispatchStaggeredRoster(uintptr_t gbase, uintptr_t director, int faction, int diff, int count,
                                    uint32_t flags, const float anchor[3], const float target[3],
                                    float total_span_s)
{
    uint32_t roles[6] = {0};
    int idxs[6] = {0};
    if (!PickRoleArrayAndRowsForDelivery(faction, diff, count, roles, idxs, 0, 1)) return;

    int dispatched = 0;
    for (int i = 0; i < count && i < 6; i++) {
        const ChaosRosterUnit* u = &g_rosters[faction][idxs[i]];
        if (!u->valid || !u->row_addr) continue;
        uint32_t occ = 0u;
        if (!ChaosEnemyCache64Allows(gbase, u->entity_hash, 0, &occ)) {
            int sub = ChaosFindCachedRosterUnit(gbase, faction, 6, 0, 0ULL);
            if (sub >= 0) {
                u = &g_rosters[faction][sub];
            } else {
                ++g_enemy_cache64.native_skips;
                if ((clock_state.age - g_enemy_cache64.last_skip_log_age >= 15.0 ||
                     clock_state.age < g_enemy_cache64.last_skip_log_age) && hf && hf->log && self) {
                    g_enemy_cache64.last_skip_log_age = clock_state.age;
                    hf->log(self, "CHAOS_ENEMY_CACHE64_GUARD: action=skip_staggered faction=%d row=%d hash=0x%016llX occupied=%u/%u total_skips=%u",
                            faction, idxs[i], (unsigned long long)u->entity_hash,
                            occ, (unsigned)CHAOS_ENEMY_CACHE64_CAP, g_enemy_cache64.native_skips);
                }
                continue;
            }
        }
        float angle = (float)i * (6.2831853f / (float)(count > 0 ? count : 1));
        float jit[3] = {
            anchor[0] + 1.5f * cosf(angle),
            anchor[1] + 1.5f * sinf(angle),
            anchor[2]
        };
        float delay = (count > 1 && total_span_s > 0.0f) ? (total_span_s * (float)i / (float)(count - 1)) : 0.0f;
        void* slot = CallSpawnRosterRow(gbase, (void*)director, (const void*)u->row_addr, jit,
                                        3u, flags, target, delay);
        uint32_t eid = 0;
        if (slot && ReadMem((uintptr_t)slot + 8u, &eid, 4) && eid != 0u && eid != 0xFFFFFFFFu &&
            ChaosTrackerRecordSpawnAt(&g_tracker, faction, eid, 1, clock_state.age)) {
            ++dispatched;
            if (g_pending.active && g_pending.faction == faction) ++g_pending.unloaded_count;
        }
    }
    hf->log(self, "CHAOS_ROSTER_DISPATCH: faction=%s flags=0x%x count=%d immediate=%d anchor=(%.1f,%.1f,%.1f)",
            chaos_faction_names[faction], flags, count, dispatched, anchor[0], anchor[1], anchor[2]);
}
#endif

static void FlushChaosSpawnSummary(const char* reason)
{
    ChaosJournalSummary(reason ? reason : "periodic");
    CdReportPressure(0);
    if (!hf || !hf->log || g_spawn_log_agg.window_total == 0u) return;
    hf->log(self,
            "CHAOS_SPAWN_SUMMARY: reason=%s window_spawns=%u wave_spawns=%u theater_spawns=%u bots=%u squids=%u bugs=%u live_total=%d mission_spawned=%d via_transport=%u via_breach=%u via_dropzone_escort=%u via_outpost=%u via_occluded_defilade=%u blocked_no_source=%u visible_bare_ground=%u",
            reason ? reason : "periodic",
            g_spawn_log_agg.window_total,
            g_spawn_log_agg.window_wave,
            g_spawn_log_agg.window_late,
            g_spawn_log_agg.by_faction[CHAOS_BOTS],
            g_spawn_log_agg.by_faction[CHAOS_SQUIDS],
            g_spawn_log_agg.by_faction[CHAOS_BUGS],
            g_tracker.total_live,
            g_tracker.mission_spawned,
            g_delivery_stats.via_transport,
            g_delivery_stats.via_breach,
            g_delivery_stats.via_dropzone_escort,
            g_delivery_stats.via_outpost,
            g_delivery_stats.via_occluded_defilade, g_delivery_stats.blocked_no_source,
            g_delivery_stats.visible_bare_ground);
    hf->log(self, "CHAOS_GROUND_SUMMARY: epoch=%u direct_requested=%u direct_issued=%u queue=%u seats=%d cancelled_seats=%u candidate_near=%u candidate_unlocated=%u candidate_ambiguous=%u candidate_rejected=%u owner_rejected=%u queue_cancelled=%u deferred_peers=%u alias_debt=%u tombstones=%u blocked=%d",
            g_mission_epoch, g_delivery_stats.direct_requested, g_delivery_stats.direct_issued,
            g_spawn_queue.count, g_tracker.reserved[0]+g_tracker.reserved[1]+g_tracker.reserved[2],
            g_delivery_stats.seats_cancelled, g_delivery_stats.carrier_matches,
            g_delivery_stats.carrier_unlocated, g_delivery_stats.carrier_ambiguous, g_delivery_stats.carrier_rejected,
            g_delivery_stats.owner_rejected, g_delivery_stats.queue_cancelled, g_delivery_stats.peer_deferrals,
            CdAliasOutstanding(&g_owned_alias), g_owned_alias.death_count, g_owned_alias.blocked);
    g_spawn_log_agg.window_total = 0u;
    g_spawn_log_agg.window_wave = 0u;
    g_spawn_log_agg.window_late = 0u;
    memset(g_spawn_log_agg.by_faction, 0, sizeof g_spawn_log_agg.by_faction);
    g_spawn_log_agg.accum_s = 0.0f;
}

/* V/D: passenger id, reason (zero on admission), source kind, source key.
 * W: close the entire outstanding queue in this host epoch, recording its
 * count in one row so teardown cost stays bounded even for a full queue. */
enum ChaosPassengerEnd {
    END_PURGED=1, END_SOURCE, END_PEER, END_BREACH, END_ZONE, END_SHIP,
    END_INVALID, END_SURPLUS, END_ROSTER, END_PACKAGE, END_CACHE, END_BUDGET,
    END_UNISSUED, END_REQUEUE, END_DISABLED, END_BOUNDARY, END_HANDOFF
};
static void ChaosPassengerRecord(const ChaosSpawnJob* job,unsigned reason);

#include "chaos_bug_breach.h"

/* Every reinforcement has a physical source. A remote camera or spectator
 * can see beyond the local horizon, including after a queue delay. */
static float ChaosCurrentMapScale(uintptr_t gbase)
{
    float s = 1.0f;
    if (g_ultrakill.live_radius_factor > 0.25f) {
        s = (g_ultrakill.live_radius_factor * 1024.0f) / 390.0f;
    } else if (gbase && ChaosIsUltrakillActiveInMission(gbase)) {
        s = UltrakillResolveRadiusFactor(&g_host_opts);
    }
    if (!isfinite(s) || s < 1.0f) s = 1.0f;
    if (s > 2.0f) s = 2.0f;
    return s;
}

static ChaosActiveDropZone* ChaosFindDropZone(uint32_t id)
{
    if (!id) return NULL;
    for (unsigned i = 0u; i < CHAOS_MAX_DROP_ZONES; ++i) {
        if (g_drop_zones[i].id == id) return &g_drop_zones[i];
    }
    return NULL;
}

static void ChaosReleaseVariety(const ChaosSpawnJob* job)
{
    if (!job->native_variety || job->owner_epoch != g_mission_epoch || job->row_slot >= 12u) return;
    uint16_t bit = (uint16_t)(1u << job->row_slot);
    if (!(g_d12_variety_queued_mask & bit)) return;
    g_d12_variety_queued_mask &= (uint16_t)~bit;
    if (g_d12_variety_total) --g_d12_variety_total;
}

static void ChaosPassengerRecord(const ChaosSpawnJob* job,unsigned reason)
{
    if (reason) {
        ChaosReleaseVariety(job);
        ++g_delivery_stats.queue_cancelled;
    }
    else ++g_delivery_stats.direct_requested;
    unsigned key=job->breach_id?job->breach_id:(job->drop_zone_id?job->drop_zone_id:job->outpost_eid);
    ChaosJournalAdd(reason?'D':'V',job->faction,job->passenger_id,0,reason,job->delivery_kind,key);
}
static void ChaosCancelQueuedPassengers(unsigned reason)
{
    unsigned count=g_spawn_queue.count;
    if(count){
        for (unsigned i=0; i<count; ++i)
            ChaosReleaseVariety(&g_spawn_queue.jobs[(g_spawn_queue.head+i)%UK_SPAWN_QUEUE_CAP]);
        g_delivery_stats.queue_cancelled+=count;
        ChaosJournalAdd('W',0,0,0,reason,count,0);
    }
    ChaosSpawnQueueReset(&g_spawn_queue);
}
static unsigned ChaosPurgeDropZoneJobs(uint32_t dz_id)
{
    if (!dz_id || g_spawn_queue.count == 0u) return 0u;
    unsigned removed = 0u;
    unsigned total = g_spawn_queue.count;
    for (unsigned q = 0u; q < total; ++q) {
        ChaosSpawnJob job;
        if (!ChaosSpawnQueuePop(&g_spawn_queue, &job)) break;
        if (job.drop_zone_id == dz_id) {
            ChaosPassengerRecord(&job,END_PURGED);
            ++removed;
            continue;
        }
        if(!ChaosSpawnQueuePush(&g_spawn_queue,&job)) ChaosPassengerRecord(&job,END_REQUEUE);
    }
    return removed;
}

static void ChaosReleaseSingleDropZoneReservation(ChaosActiveDropZone* dz)
{
    if (!dz || dz->reserved_active == 0u) return;
    int f = (int)dz->faction;
    int rem = (int)dz->reserved_active;
    dz->reserved_active = 0u;
    if (f >= 0 && f < CHAOS_FACTIONS && rem > 0 && g_tracker.reserved[f] > 0) {
        int take = (g_tracker.reserved[f] < rem) ? g_tracker.reserved[f] : rem;
        g_tracker.reserved[f] -= take;
        ChaosJournalAdd('L',dz->faction,dz->ship_eid,0,dz->id,(unsigned)take,dz->touchdown_verified);
        g_delivery_stats.seats_cancelled += (unsigned)take;
        g_tracker.mission_spawned -= take;
        if (g_tracker.mission_spawned < 0) g_tracker.mission_spawned = 0;
    }
}

static int ChaosPendingZone(const ChaosActiveDropZone* dz)
{
    return dz && dz->id && g_pending.active && g_pending.faction == (int)dz->faction &&
           (dz->id == g_pending.drop_zone_ids[0] || dz->id == g_pending.drop_zone_ids[1]);
}

/* A later wave can overlap an earlier flight of the same faction. Its
 * completion or timeout may release only its own unused seats. */
static int ChaosReleasePendingSeats(void)
{
    int before = g_tracker.reserved[g_pending.faction];
    for (unsigned i = 0; i < CHAOS_MAX_DROP_ZONES; ++i)
        if (ChaosPendingZone(&g_drop_zones[i])) ChaosReleaseSingleDropZoneReservation(&g_drop_zones[i]);
    return before - g_tracker.reserved[g_pending.faction];
}

/* The planning wave is separate from the bounded D12 capacity ledger.
 * End only the affected planning wave when all of its own seats are gone. */
static void ChaosEndLostFlight(const ChaosActiveDropZone* lost)
{
    if (!ChaosPendingZone(lost) || !g_pending.is_transport) return;
    for (unsigned i=0; i<CHAOS_MAX_DROP_ZONES; ++i)
        if (ChaosPendingZone(&g_drop_zones[i]) && g_drop_zones[i].reserved_active) return;
    if (g_pending.unloaded_count >= g_pending.squad_size) return;
    g_pending.active = 0;
    g_shared_dirty = 1;
    if (hf && hf->log && self)
        hf->log(self, "CHAOS_FLIGHT_ENDED: epoch=%u dz=%u confirmed_or_estimated=%d/%d reason=carrier_loss",
                g_mission_epoch, lost->id, g_pending.unloaded_count, g_pending.squad_size);
}

static void ChaosRetirePendingWave(void)
{
    if (!g_pending.active) return;
    if (g_pending.unloaded_count >= g_pending.squad_size) {
        (void)ChaosReleasePendingSeats();
        FlushChaosSpawnSummary("wave_complete");
        if (hf && hf->log && self) {
            hf->log(self,
                    "CHAOS_WAVE_COMPLETE: faction=%s mode=%s unloaded=%d/%d ship_seen=%d elapsed=%.1fs live=%d mission_spawned=%d result=complete",
                    chaos_faction_names[g_pending.faction], PendingWaveMode(&g_pending),
                    g_pending.unloaded_count, g_pending.squad_size, g_pending.ship_seen,
                    g_pending.elapsed, g_tracker.live[g_pending.faction], g_tracker.mission_spawned);
        }
        g_pending.active = 0;
        g_shared_dirty = 1;
        return;
    }

    /* Zero Bare-Ground Pop-In Invariant: if a transport was shot down or timed out after 22s without
     * unloading, release unused reservations cleanly rather than popping bare-ground ghosts! */
    int released = ChaosReleasePendingSeats();
    FlushChaosSpawnSummary("wave_timeout");
    if (hf && hf->log && self) {
        hf->log(self,
                "CHAOS_WAVE_COMPLETE: faction=%s mode=%s unloaded=%d/%d ship_seen=%d elapsed=%.1fs released=%d live=%d mission_spawned=%d result=timeout",
                chaos_faction_names[g_pending.faction], PendingWaveMode(&g_pending),
                g_pending.unloaded_count, g_pending.squad_size, g_pending.ship_seen,
                g_pending.elapsed, released, g_tracker.live[g_pending.faction], g_tracker.mission_spawned);
    }
    g_pending.active = 0;
    g_shared_dirty = 1;
}

static void ServiceChaosDropZones(uintptr_t gbase, int reset)
{
    (void)gbase;
    for (unsigned i = 0u; i < CHAOS_MAX_DROP_ZONES; ++i) {
        ChaosActiveDropZone* dz = &g_drop_zones[i];
        if (!dz->id) continue;
        if (reset || !isfinite(clock_state.age) || clock_state.age < dz->opened_age) {
            (void)ChaosPurgeDropZoneJobs(dz->id);
            ChaosReleaseSingleDropZoneReservation(dz);
            memset(dz, 0, sizeof *dz);
            continue;
        }
        /* Pre-touchdown shoot-down reward: if players destroy the Dropship/Warp Ship on approach,
         * cancel all unspawned touchdown escort heavies and release unused passenger reservations! */
        if (dz->ship_bound && !dz->touchdown_verified && !dz->cancelled) {
            if (!EntityAlive(dz->ship_eid, NULL)) {
                dz->cancelled = 1u;
                unsigned cancelled_escort = ChaosPurgeDropZoneJobs(dz->id);
                ChaosReleaseSingleDropZoneReservation(dz);
                ChaosEndLostFlight(dz);
                if (hf && hf->log && self) {
                    hf->log(self, "CHAOS_DROPZONE_CANCELLED: dz=%u faction=%s ship=%u cancelled_escort=%u elapsed=%.1fs reason=ship_destroyed_pre_touchdown",
                            dz->id,
                            dz->faction < CHAOS_FACTIONS ? chaos_faction_names[dz->faction] : "unknown",
                            dz->ship_eid, cancelled_escort, clock_state.age - dz->opened_age);
                }
            }
        }
        if (dz->cancelled || (isfinite(clock_state.age) && clock_state.age >= dz->expires_age)) {
            int was_cancelled = dz->cancelled != 0u;
            (void)ChaosPurgeDropZoneJobs(dz->id);
            if (!was_cancelled && ChaosPendingZone(dz) && g_pending.is_transport) {
                int other_alive = 0;
                for (unsigned j = 0u; j < CHAOS_MAX_DROP_ZONES; ++j) {
                    const ChaosActiveDropZone* other = &g_drop_zones[j];
                    if (other != dz && ChaosPendingZone(other) && !other->cancelled &&
                        (!isfinite(clock_state.age) || clock_state.age < other->expires_age)) {
                        other_alive = 1;
                        break;
                    }
                }
                if (!other_alive) {
                    ChaosRetirePendingWave();
                }
            }
            ChaosReleaseSingleDropZoneReservation(dz);
            memset(dz, 0, sizeof *dz);
        }
    }
}

static ChaosActiveDropZone* ChaosOpenDropZone(int faction, uint32_t ship_eid, uint8_t passenger_count,
                                              const float lz_pos[3], const float target_pos[3])
{
    ChaosActiveDropZone* slot = NULL;
    for (unsigned i = 0u; i < CHAOS_MAX_DROP_ZONES; ++i) {
        if (!g_drop_zones[i].id) { slot = &g_drop_zones[i]; break; }
    }
    if (!slot) {
        /* Reclaim only completed flights with no remaining escort jobs. */
        double oldest_age = 1e30;
        for (unsigned i = 0u; i < CHAOS_MAX_DROP_ZONES; ++i) {
            if (g_drop_zones[i].reserved_active) continue;
            int queued = 0;
            for (unsigned q = 0; q < g_spawn_queue.count; ++q)
                if (g_spawn_queue.jobs[(g_spawn_queue.head + q) % UK_SPAWN_QUEUE_CAP].drop_zone_id == g_drop_zones[i].id)
                    queued = 1;
            if (!queued && g_drop_zones[i].opened_age < oldest_age) {
                oldest_age = g_drop_zones[i].opened_age;
                slot = &g_drop_zones[i];
            }
        }
        if (slot && slot->id) {
            (void)ChaosPurgeDropZoneJobs(slot->id);
            ChaosReleaseSingleDropZoneReservation(slot);
            memset(slot, 0, sizeof *slot);
        }
    }
    if (!slot) return NULL;
    if (++g_drop_zone_sequence == 0u) ++g_drop_zone_sequence;
    memset(slot, 0, sizeof *slot);
    slot->id = g_drop_zone_sequence;
    slot->faction = (uint8_t)faction;
    if (ship_eid != 0u && ship_eid != UINT32_MAX) {
        slot->ship_eid = ship_eid;
        slot->ship_bound = 1u;
    }
    slot->expected_passengers = passenger_count;
    slot->reserved_active = passenger_count;
    memcpy(slot->lz_pos, lz_pos, 12);
    memcpy(slot->target_pos, target_pos, 12);
    double now = isfinite(clock_state.age) ? clock_state.age : 0.0;
    double td_delay = (faction == CHAOS_BOTS) ? 4.2 : 3.8;
    slot->opened_age = now;
    slot->touchdown_age = now + td_delay;
    slot->expires_age = now + CHAOS_TRANSPORT_TIMEOUT_S;
    return slot;
}

static unsigned ChaosActiveFlightShipsForFaction(uintptr_t gbase, int faction)
{
    if (faction < 0 || faction >= CHAOS_FACTIONS) return 0u;
    if (D12OwnedScope(gbase)) return g_d12_cargo_calls[faction];
    unsigned cnt = 0u;
    for (unsigned i = 0u; i < CHAOS_MAX_DROP_ZONES; ++i) {
        const ChaosActiveDropZone* dz = &g_drop_zones[i];
        if (!dz->id || dz->cancelled || (int)dz->faction != faction) continue;
        if (isfinite(clock_state.age) && clock_state.age >= dz->expires_age) continue;
        if (dz->expected_passengers > 0u && dz->unloaded_passengers >= dz->expected_passengers &&
            (!isfinite(clock_state.age) || clock_state.age >= dz->touchdown_age + 2.0)) continue;
        ++cnt;
    }
    return cnt;
}

static unsigned ChaosActiveFlightShipsGlobal(uintptr_t gbase)
{
    if (D12OwnedScope(gbase)) return ChaosActiveGlobalCargoCalls();
    return ChaosActiveFlightShipsForFaction(gbase, CHAOS_BOTS) +
           ChaosActiveFlightShipsForFaction(gbase, CHAOS_SQUIDS);
}

static int ChaosPeekD12FactionRoomEx(uintptr_t gbase, uintptr_t director, int faction, int requested,
                                     int* dry_breach)
{
    if (dry_breach) *dry_breach = 0;
    if (requested <= 0 || faction < 0 || faction >= CHAOS_FACTIONS) return 0;
    if (D12OwnedScope(gbase)) {
        ChaosExpireD12CargoWindows(clock_state.age);
        ChaosPopulationObservation observation;
        if (!ChaosReadD12Observation(&observation) || !observation.context_generation ||
            !observation.context_health) return 0;
        int deferred[3];
        D12RatioDeferred(deferred);
        int load = 0;
        int room = D12EffectiveRatioRoomWithLoad(g_native_faction, observation.known_live,
                                                 observation.possible, deferred, faction, &load, g_floor_dispatch);
        if (faction == CHAOS_BUGS && faction != g_native_faction && ChaosFrontCurrent(12))
            room = ChaosCombatLaneRoom(12, g_native_faction, faction, g_front.active, deferred, room);
        if (director) {
            int groom = D12OwnedGlobalRoom(gbase, director, faction);
            if (dry_breach && faction == CHAOS_BUGS && requested >= CHAOS_DIEGETIC_MIN_BREACH_BATCH &&
                groom >= room && ChaosD12DryBreachAllowedTier(ChaosWarTier(),g_native_faction, observation.known_live,
                                                         observation.possible, deferred, load, room))
                *dry_breach = 1;
            if (room > groom) room = groom;
        }
        if (room <= 0) return 0;
        return requested < room ? requested : room;
    }
    if (D12HostCardinalityScope(gbase)) {
        int raw[3], deferred[3];
        if (!D12HostRatioView(raw, deferred)) return 0;
        int room = D12EffectiveRatioRoom(g_native_faction, raw, raw, deferred, faction);
        if (faction == CHAOS_BUGS && faction != g_native_faction && ChaosFrontCurrent(12))
            room = ChaosCombatLaneRoom(12, g_native_faction, faction, g_front.active, deferred, room);
        if (room <= 0) return 0;
        return requested < room ? requested : room;
    }
    return requested;
}

static int ChaosPeekD12FactionRoom(uintptr_t gbase, uintptr_t director, int faction, int requested)
{
    return ChaosPeekD12FactionRoomEx(gbase,director,faction,requested,NULL);
}

static int FindDiegeticRingAnchor(uintptr_t gbase, const float (*players)[3], int living,
                                  float min_r, float max_r, float min_all, int limit_bug_surge,
                                  float out_anchor[3], float out_player[3])
{
    uintptr_t em = 0u;
    if (!players || living <= 0 || !ReadPtr(gbase + CHAOS_ENCOUNTER_RVA, &em)) return 0;
    if (g_host_opts.spawn_radius_min_m > 0 && (float)g_host_opts.spawn_radius_min_m > min_r) {
        min_r = (float)g_host_opts.spawn_radius_min_m;
    }
    if (g_host_opts.spawn_radius_max_m > 0 && (float)g_host_opts.spawn_radius_max_m > min_r) {
        max_r = (float)g_host_opts.spawn_radius_max_m;
        if (ChaosLauncherWar() && g_host_opts.spawn_radius_max_m == 365) {
            /* Shorten the approach for D12 squads on the default launcher range.
             * Keep the ship and breach clearances and the full reservation cost. */
            if (g_last_mission_live_diff == 12 && living > 1 && g_host_opts.spawn_radius_min_m == 55)
                max_r = CHAOS_D12_COOP_RING_MAX_M;
            else
                max_r = living == 2 ? 208.0f : 180.0f;
        }
    }
    if (max_r < min_r + 10.0f) max_r = min_r + 10.0f;
    int start_p = (int)(NextRand() % (uint32_t)living);
    if (g_host_opts.director_mode != CD_DIRECTOR_STANDARD) {
        int arc_lull = 0;
        CdCampaignPhase arc_phase = cd_resolve_campaign_phase(clock_state.age, g_extraction != 0, &arc_lull);
        int isolated = cd_adaptive_is_player_isolated(players[start_p % living], players, living, 85.0f);
        cd_director_scale_spawn_ring(g_host_opts.director_mode, &min_r, &max_r,
                                     arc_phase, g_op_momentum.score, &g_adaptive_frontline, isolated);
        if (min_all > min_r - 4.0f) min_all = min_r - 4.0f;
        if (min_all < 28.0f) min_all = 28.0f;
    }
    float span = max_r - min_r;
    /* Three solo traces linked portals at >=300 m to near-immediate
     * tracking loss. Leave room for the existing 12 m projection
     * tolerance and for movement between the three bursts. Keep nearer
     * draws and the RNG stream identical. This never credits a missing unit. */
    const float outer = limit_bug_surge && min_r < 275.f && max_r > 275.f ? 275.f : max_r;
    for (int attempt = 0; attempt < 16; ++attempt) {
        int pi = (start_p + attempt) % living;
        float angle = (float)(NextRand() % 3600u) * (3.14159265f / 1800.0f);
        float radius = min_r + (float)(NextRand() % 1000u) * 0.001f * span;
        if (outer < max_r && radius > outer)
            radius = min_r + (radius - outer) * ((outer - min_r) / (max_r - outer));
        float seed[3] = {
            players[pi][0] + radius * cosf(angle),
            players[pi][1] + radius * sinf(angle),
            players[pi][2]
        };
        float candidate[3] = {0.0f, 0.0f, 0.0f};
        CallProjectAnchor(gbase, (void*)em, candidate, seed);
        if (!ChaosAnchorValidRange(candidate, players[pi], players, living,
                                   min_r - 6.0f, outer + 12.0f, min_all, 42.0f))
            continue;
        memcpy(out_anchor, candidate, 12);
        memcpy(out_player, players[pi], 12);
        return 1;
    }
    return 0;
}

static int FindLiveOutpostApronAnchor(uintptr_t gbase, int faction,
                                      const float (*living_pos)[3], int living_count,
                                      const float* near_hint, float near_hint_max_m,
                                      float out_apron[3], float out_target[3],
                                      uint32_t* out_eid, uint64_t* out_res)
{
    if (!gbase || !g_em_snap.valid || !living_pos || living_count <= 0) return 0;
    if (faction != CHAOS_BOTS && faction != CHAOS_SQUIDS) return 0;

    uint32_t best_eid = 0u;
    uint64_t best_res = 0ULL;
    float best_d2 = 1e30f;
    float best_apron[3] = {0.0f, 0.0f, 0.0f};
    float best_target[3] = {0.0f, 0.0f, 0.0f};
    uintptr_t em = 0u;
    (void)ReadPtr(gbase + CHAOS_ENCOUNTER_RVA, &em);

    uint32_t start = (g_em_snap.em_cap > 0u) ? (NextRand() % g_em_snap.em_cap) : 0u;
    for (uint32_t step = 0u; step < g_em_snap.em_cap; ++step) {
        uint32_t idx = (start + step) % g_em_snap.em_cap;
        const uint8_t* slot = g_em_snap.raw + (size_t)idx * UK_EM_DESCRIPTOR_STRIDE;
        uint64_t res = 0ULL;
        uint32_t eid = 0u;
        memcpy(&res, slot + 0u, 8u);
        int match = (faction == CHAOS_BOTS) ? ChaosIsBotFabricatorResource(res)
                                            : ChaosIsSquidOutpostResource(res);
        if (!match) continue;
        memcpy(&eid, slot + 8u, 4u);
        if (!eid || eid == UINT32_MAX || eid == g_em_snap.invalid_entity) continue;
        if (!EntityAlive(eid, NULL)) continue;
        float opos[3] = {0.0f, 0.0f, 0.0f};
        if (!EntityPosition(gbase, eid, opos)) continue;
        if (!isfinite(opos[0]) || !isfinite(opos[1]) || !isfinite(opos[2])) continue;
        if (opos[0] == 0.0f && opos[1] == 0.0f && opos[2] == 0.0f) continue;

        if (near_hint && near_hint_max_m > 0.0f) {
            float hdx = opos[0] - near_hint[0];
            float hdy = opos[1] - near_hint[1];
            if (hdx * hdx + hdy * hdy > near_hint_max_m * near_hint_max_m) continue;
        }

        float nearest_d2 = 1e30f;
        int nearest_p = 0;
        int too_close = 0;
        for (int p = 0; p < living_count; ++p) {
            float dx = opos[0] - living_pos[p][0];
            float dy = opos[1] - living_pos[p][1];
            float d2 = dx * dx + dy * dy;
            if (d2 < 95.f*95.f) { too_close=1; break; }
            if (d2 < nearest_d2) { nearest_d2 = d2; nearest_p = p; }
        }
        if (too_close) continue;
        if (nearest_d2 > 260.0f * 260.0f) continue;

        float dist = sqrtf(nearest_d2);
        float dir_x = (dist > 1.0f) ? ((living_pos[nearest_p][0] - opos[0]) / dist) : 1.0f;
        float dir_y = (dist > 1.0f) ? ((living_pos[nearest_p][1] - opos[1]) / dist) : 0.0f;
        float apron[3] = {
            opos[0] - 4.5f * dir_x,
            opos[1] - 4.5f * dir_y,
            opos[2]
        };
        if (em) {
            float proj[3] = {0.0f, 0.0f, 0.0f};
            CallProjectAnchor(gbase, (void*)em, proj, apron);
            float pdx = proj[0] - apron[0];
            float pdy = proj[1] - apron[1];
            if (isfinite(proj[0]) && isfinite(proj[1]) && isfinite(proj[2]) &&
                (proj[0] != 0.0f || proj[1] != 0.0f || proj[2] != 0.0f) &&
                pdx * pdx + pdy * pdy <= 1.0f && fabsf(proj[2] - opos[2]) <= 4.0f) {
                memcpy(apron, proj, 12);
            }
        }
        /* Include the doorway scatter radius for every living observer. */
        int apron_clear = 1;
        for (int p = 0; p < living_count; ++p) {
            float adx = apron[0] - living_pos[p][0];
            float ady = apron[1] - living_pos[p][1];
            if (adx*adx+ady*ady < 96.5f*96.5f) { apron_clear=0; break; }
        }
        if (!apron_clear) continue;
        if ((nearest_d2>=110*110 && best_d2<110*110) ||
            ((nearest_d2>=110*110)==(best_d2>=110*110) && nearest_d2<best_d2) || !best_eid) {
            best_d2 = nearest_d2;
            best_eid = eid;
            best_res = res;
            memcpy(best_apron, apron, 12);
            memcpy(best_target, living_pos[nearest_p], 12);
        }
    }
    if (!best_eid) return 0;
    memcpy(out_apron, best_apron, 12);
    memcpy(out_target, best_target, 12);
    if (out_eid) *out_eid = best_eid;
    if (out_res) *out_res = best_res;
    return 1;
}

static int ChaosRemainingEscortSeats(uint32_t zone_id);
static int ChaosEnqueueSpecificDiegeticJobs(int faction, const int* row_slots, int count,
                                            uint32_t flags, const float anchor[3], const float target[3],
                                            uint8_t is_wave_overflow, uint8_t native_variety,
                                            uint8_t delivery_kind, uint32_t breach_id,
                                            uint32_t source_id, double not_before)
{
    if (faction < 0 || faction >= CHAOS_FACTIONS || !g_rosters_loaded[faction] ||
        !row_slots || count <= 0) return 0;
    if (g_host_opts.loaded_from_file && delivery_kind == CHAOS_DELIVERY_DROPZONE_ESCORT) {
        int seats = ChaosRemainingEscortSeats(source_id);
        if (count > seats) count = seats;
    }
    int enqueued = 0;
    for (int i = 0; i < count; ++i) {
        int r = row_slots[i];
        if (r < 0 || r >= CHAOS_CURATED_PER_FACTION) continue;
        const ChaosRosterUnit* u = &g_rosters[faction][r];
        if (!u->valid || !u->row_addr) continue;
        float angle = (float)i * (6.2831853f / (float)(count > 0 ? count : 1));
        float rad = delivery_kind == CHAOS_DELIVERY_OUTPOST
                  ? 0.5f + 0.2f * (float)(i % 6)
                  : 1.2f + 0.5f * (float)(i % 4);
        ChaosSpawnJob job;
        memset(&job, 0, sizeof job);
        job.faction = (uint8_t)faction;
        job.row_slot = (uint8_t)r;
        job.is_wave_overflow = is_wave_overflow;
        job.native_variety = native_variety;
        job.delivery_kind = delivery_kind;
        ChaosStampPassenger(&job);
        job.flags = flags;
        job.pos[0] = anchor[0] + rad * cosf(angle);
        job.pos[1] = anchor[1] + rad * sinf(angle);
        job.pos[2] = anchor[2];
        memcpy(job.target, target, 12);
        job.breach_id = breach_id;
        if (delivery_kind == CHAOS_DELIVERY_OUTPOST) { job.outpost_eid = source_id; job.paced_door = 1u; }
        if (delivery_kind == CHAOS_DELIVERY_DROPZONE_ESCORT) job.drop_zone_id = source_id;
        double door_base = (delivery_kind == CHAOS_DELIVERY_OUTPOST)
                         ? fmax(clock_state.age, ChaosOutpostDoorNextAge(&g_outpost_doors, source_id))
                         : 0.0;
        job.not_before = delivery_kind==CHAOS_DELIVERY_OUTPOST ? door_base+1.5*i : not_before;
        /* Service the job immediately after validating its parent, without a
         * second (unobservable) delay in the engine's queue. */
        job.delay_s = 0.0f;
        if (!ChaosSpawnQueuePush(&g_spawn_queue, &job)) break;
        ChaosPassengerRecord(&job,0);
        ++enqueued;
    }
    return enqueued;
}

/* The director can advertise tech 11 on a solo D12 Bot world. Use
 * the D12 cache hint only for ordinary private passengers. Leave
 * raw manifest draws and their original weight tier untouched. */
static unsigned ChaosPrivateAvailableRows(int faction, int tech, int* roomy)
{
    if (roomy) *roomy=0;
    if (tech==11 && g_native_faction==CHAOS_BOTS &&
        (faction==CHAOS_BUGS || faction==CHAOS_SQUIDS) &&
        g_host_opts.loaded_from_file && g_host_opts.theater_preset==CD_THEATER_CLONE_WARS &&
        g_normal_ownership_known && !g_normal_migration_block &&
        ChaosCloneWarsD12Active() && ChaosWeight(&config,faction,12)>0 && D12CanReserve(faction)) {
        CdActiveMode mode=g_detected_mods_mode!=CD_MODE_AUTO ? g_detected_mods_mode : g_host_opts.active_mode;
        if (mode==CD_MODE_CLONES || mode==CD_MODE_EMPIRE)
            return ChaosD12AvailableRowsEx(faction,12,NULL,roomy); /* Requires live solo D12. */
    }
    return ChaosD12AvailableRows(faction,tech);
}

/* A ticket travels only down the synchronous opening call. No global
 * pointer, package handle or saved row survives the request. */
typedef struct ChaosBugTicket {
    uint32_t epoch, previous, passenger, queued, roll, avatar;
    double age;
    unsigned slot;
} ChaosBugTicket;

static int ChaosBugTicketScope(const ChaosBugTicket* t)
{
    CdActiveMode mode=g_detected_mods_mode!=CD_MODE_AUTO ? g_detected_mods_mode : g_host_opts.active_mode;
    return ReadyPhase() && ChaosStreamCurrent(t->epoch) && t->epoch && landed &&
           t->age==clock_state.age && g_d12_ground_grace.ready && t->age>=g_d12_ground_grace.until &&
           t->avatar && t->avatar==g_d12_ground_grace.avatar && !g_coop_seen_in_mission &&
           g_native_faction==CHAOS_BOTS && (mode==CD_MODE_CLONES || mode==CD_MODE_EMPIRE) &&
           g_host_opts.loaded_from_file && g_host_opts.theater_preset==CD_THEATER_CLONE_WARS &&
           ChaosCloneWarsD12Active() && !g_normal_migration_block && g_normal_ownership_known &&
           g_faction_resident[CHAOS_BUGS] && ChaosWeight(&config,CHAOS_BUGS,12)>0 &&
           g_owned_alias.enabled && !g_owned_alias.blocked && !g_owned_alias.ambiguous;
}

static int ChaosSameBugOpening(const ChaosBugTicket* t, const ChaosBreachOwner* claim,
                               unsigned submitted)
{
    const ChaosActiveBugBreach* owner=claim->slot;
    const uint32_t source=claim->id, portal=claim->portal;
    return ChaosBugTicketScope(t) && source && portal && portal!=UINT32_MAX &&
           t->previous+1u==source && g_breach_sequence==source &&
           (uint64_t)t->passenger+submitted==g_ground_sequence &&
           t->queued+submitted==g_spawn_queue.count && claim->opened==t->age &&
           !owner->requested && !owner->issued && !owner->opening_nulls && !owner->retry_nulls &&
           owner->completed<0.0;
}

/* Keep raw cargo choices alongside optional private escort choices.
 * A cache hint must never change mountability, hull count or manifest. */
/* A draw group admits at most one heavy. Keep the cache mask on every draw. */
static int ChaosDrawGroup(int diff)
{
    return ChaosLauncherWar() && g_d12_config_active && diff>=11 ? 4 : 6;
}

/* On solo Bug fronts both foreign factions share three hulls per minute.
 * Stagger their launches so the first wave cannot take two at once. */
static int ChaosHullLimit(int owned, int native)
{
    return owned && native == CHAOS_BUGS && ChaosLauncherWar() ? 1 : 2;
}

static int ChaosCarrierStagger(int faction)
{
    return ChaosCarrierWaiting(clock_state.age, g_last_faction_transport_age[faction],
                               g_last_chaos_transport_age);
}

/* A marching carrier-only regiment can wait without probing the same
 * closed lane every frame. Preserve potential door and escort routes.
 * Neither this hint nor the front sample can authorize a launch. */
static int ChaosDeferCarrierProbe(uintptr_t gbase, int faction)
{
    if ((unsigned)faction >= CHAOS_BUGS || (faction == CHAOS_BOTS && g_native_faction == CHAOS_BOTS) ||
        !ChaosCarrierStagger(faction) || !ChaosFrontCurrent(12) ||
        (g_front.facilities & (1u << faction)) || !D12OwnedScope(gbase)) return 0;
    for (unsigned i = 0; i < CHAOS_MAX_DROP_ZONES; ++i) {
        const ChaosActiveDropZone *dz = &g_drop_zones[i];
        if (dz->id && dz->ship_bound && !dz->cancelled && dz->faction == faction &&
            clock_state.age + 0.35 < dz->touchdown_age) return 0;
    }
    return 1;
}

static int ChaosMountedLimit(int ships, int escorts)
{
    int reserve = ChaosLauncherWar() && g_d12_config_active ? (escorts < ships ? escorts : ships) : 0;
    return 6 * ships - reserve;
}

static int ChaosPickPlatoonCandidatesMasked(int faction, int diff, int count, int out_rows[32],
                                           int* ordinary, unsigned available)
{
    if (count <= 0) return 0;
    if (count > 32) count = 32;
    int total = 0;
    int group = ChaosDrawGroup(diff);
    for (int base = 0; base < count; base += group) {
        int batch = (count - base < group) ? (count - base) : group;
        uint32_t roles[6] = {0};
        int idxs[6] = {0};
        if (!PickRoleArrayAndRowsMasked(faction,diff,batch,roles,idxs,1,1,available,ordinary ? ordinary+base : NULL)) return 0;
        for (int i = 0; i < batch; ++i) {
            out_rows[total++] = idxs[i];
        }
    }
    return total;
}

static int ChaosPickPlatoonCandidates(int faction, int diff, int count, int out_rows[32], int* ordinary)
{
    if (count <= 0) return 0;
    if (ordinary && faction==CHAOS_SQUIDS && diff==11) {
        uint32_t epoch=g_mission_epoch;
        unsigned available=ChaosPrivateAvailableRows(faction,diff,NULL);
        if (!ChaosStreamCurrent(epoch)) return 0;
        int picked=ChaosPickPlatoonCandidatesMasked(faction,diff,count,out_rows,ordinary,available);
        return ChaosStreamCurrent(epoch) ? picked : 0;
    }
    return ChaosPickPlatoonCandidatesMasked(faction,diff,count,out_rows,ordinary,ChaosD12AvailableRows(faction,diff));
}

/* Use the same single draw-time snapshot as other formations. Only defer an
 * entirely cold discretionary factory group. Mixed groups and the separately
 * budgeted originals still go through the normal per-job drain checks. */
static int ChaosPickBotFactoryRows(int count, int out_rows[32])
{
    int saturated;
    unsigned ready = ChaosD12AvailableRowsEx(CHAOS_BOTS,12,&saturated,NULL);
    int n = ChaosPickPlatoonCandidatesMasked(CHAOS_BOTS,12,count,out_rows,NULL,ready);
    if (!saturated) return n;
    for (int i=0; i<n; ++i) {
        unsigned row = (unsigned)out_rows[i];
        if (row >= CHAOS_CURATED_PER_FACTION || !g_owned_alias.resources[3u*row+CHAOS_BOTS] ||
            (ready & (1u<<row)) || OriginalVariantKnown(CHAOS_BOTS,row)) return n;
    }
    return 0;
}

static int ChaosPickPlatoonRows(int faction, int diff, int count, int out_rows[32])
{
    return ChaosPickPlatoonCandidates(faction,diff,count,out_rows,NULL);
}

/* Count every queued escort when testing the existing top-up limit. */
static int ChaosRemainingEscortSeats(uint32_t zone_id)
{
    int remaining = 4;
    ChaosActiveDropZone* dz=ChaosFindDropZone(zone_id);
    if (g_host_opts.loaded_from_file) {
        if (!dz) return 0;
        if (dz->expected_passengers>2) remaining=6-(int)dz->expected_passengers;
    }
    if(remaining<=0)return 0;
    for (unsigned q=0; q<g_spawn_queue.count; ++q) {
        if (g_spawn_queue.jobs[(g_spawn_queue.head+q)%UK_SPAWN_QUEUE_CAP].drop_zone_id == zone_id &&
            --remaining == 0) break;
    }
    return remaining;
}

/* Smaller top-ups belong only to the solo Clone Wars surge. Keep ordinary
 * formation floors for fresh ships, host play, explicit orders and timers. */
static int ChaosSpareEscortScope(uintptr_t gbase, int faction, uint32_t epoch)
{
    return epoch && epoch == g_mission_epoch && (faction == CHAOS_BOTS || faction == CHAOS_SQUIDS) &&
           g_native_faction >= 0 && g_native_faction < CHAOS_FACTIONS && faction != g_native_faction &&
           (g_host_opts.chaos_intensity == CD_CHAOS_CLONE_WARS ||
            g_host_opts.theater_preset == CD_THEATER_CLONE_WARS) &&
           ChaosCloneWarsD12Active() && D12OwnedScope(gbase) &&
           g_faction_resident[faction] && ChaosWeight(&config,faction,12) > 0 &&
           D12CanReserve(faction);
}

/* No fresh carrier or outpost request here. An ordinary full-size route
 * always takes precedence. Only the bound ship can deliver these jobs. */
static int ChaosFillSpareEscort(uintptr_t gbase, uintptr_t director, int faction,
                                int requested, uint32_t epoch)
{
    if (!director || !isfinite(clock_state.age) || requested <= 0 ||
        !ChaosSpareEscortScope(gbase,faction,epoch)) return 0;
    int limit = requested > 6 ? 6 : requested;
    int best = 0;
    ChaosActiveDropZone* zone = NULL;
    for (unsigned i = 0; i < CHAOS_MAX_DROP_ZONES; ++i) {
        ChaosActiveDropZone* dz = &g_drop_zones[i];
        if (!dz->id || !dz->ship_bound || dz->cancelled || dz->touchdown_verified ||
            (int)dz->faction != faction || !isfinite(dz->opened_age) || !isfinite(dz->touchdown_age) ||
            clock_state.age < dz->opened_age || clock_state.age + 0.35 >= dz->touchdown_age ||
            !EntityAlive(dz->ship_eid,NULL)) continue;
        int spare = ChaosRemainingEscortSeats(dz->id);
        if (spare <= best) continue;
        zone = dz;
        best = spare < limit ? spare : limit;
        if (best == limit) break;
    }
    if (!zone) return 0;
    int admitted = D12RatioAdmission(gbase,faction,best);
    if (admitted <= 0 || D12OwnedGlobalRoom(gbase,director,faction) < admitted ||
        !ChaosSpareEscortScope(gbase,faction,epoch)) return 0;
    int rows[32]={0};
    int count = ChaosPickPlatoonRows(faction,12,admitted,rows);
    int queued = ChaosEnqueueSpecificDiegeticJobs(faction,rows,count,0x3Cu,zone->lz_pos,
        zone->target_pos,0u,0u,CHAOS_DELIVERY_DROPZONE_ESCORT,0u,zone->id,zone->touchdown_age);
    if (queued > 0) {
        g_last_faction_diegetic_age[faction] = clock_state.age;
        g_last_foreign_faction = faction;
    }
    return queued;
}

/* A quota-trimmed surge used to fall through to existing carriers and
 * gateways. Preserve those paths if either is even plausible. Inspect only
 * the current capture, without another placement query or random draw. */
static int ChaosNoWarpFallbackCandidate(void)
{
    if (!g_em_snap.valid || g_em_snap.em_cap>UK_EM_MAX_DESCRIPTOR_CAP) return 0;
    for (unsigned i=0;i<CHAOS_MAX_DROP_ZONES;++i) {
        const ChaosActiveDropZone* dz=&g_drop_zones[i];
        if (dz->id && dz->ship_bound && !dz->cancelled && dz->faction==CHAOS_SQUIDS) return 0;
    }
    for (uint32_t i=0;i<g_em_snap.em_cap;++i) {
        uint64_t res=0;
        memcpy(&res,g_em_snap.raw+(size_t)i*UK_EM_DESCRIPTOR_STRIDE,sizeof res);
        if (ChaosIsSquidOutpostResource(res)) return 0;
    }
    return 1;
}

/* A clock rollback is not evidence of a dry spell for a new hull. */
static int ChaosDryWarpWindow(void)
{
    const double last = g_last_faction_diegetic_age[CHAOS_SQUIDS];
    return isfinite(clock_state.age) && clock_state.age >= 0.0 &&
           (last == -1000.0 || (last >= 0.0 && clock_state.age-last >= CHAOS_DIEGETIC_DRY_SPELL_S));
}

/* Only an automatically promoted outer regiment can leave a remainder
 * marching at this fixed point. It never relocates an explicit order. */
typedef struct ChaosMarchOffer {
    const ChaosVirtualBattalion* owner;
    ChaosVirtualBattalion posted;
    uint32_t epoch;
} ChaosMarchOffer;

static int ChaosMarchCurrent(const ChaosMarchOffer* offer)
{
    const ChaosVirtualBattalion* b=offer->owner;
    return offer->epoch && offer->epoch==g_mission_epoch && b && b->active &&
           b->faction==offer->posted.faction && b->unit_count==offer->posted.unit_count &&
           b->ttl==offer->posted.ttl && !memcmp(b->pos,offer->posted.pos,sizeof b->pos);
}

static int ChaosMarchWarpSite(const ChaosMarchOffer* offer, const float target[3], int count)
{
    if (!ChaosMarchCurrent(offer) || offer->posted.faction!=CHAOS_SQUIDS ||
        count!=offer->posted.unit_count || count<10 || count>14 ||
        !(offer->posted.ttl>0) || !isfinite(offer->posted.ttl)) return 0;
    const float* p=offer->posted.pos;
    float dx=p[0]-target[0], dy=p[1]-target[1], d2=dx*dx+dy*dy;
    return isfinite(target[2]) && isfinite(p[2]) && d2>=85.f*85.f && d2<=160.f*160.f;
}

/* Placement and manifest validation can both invalidate a provisional
 * one-hull fit. No hull, passengers or drop zone have been booked yet. */
static int ChaosWarpFitCurrent(uintptr_t gbase, uintptr_t director, uintptr_t em, uint32_t max_q,
                               uint32_t epoch, int seats, int quota, double age, double last_transport,
                               const ChaosMarchOffer* march)
{
    if (clock_state.age!=age || last_transport!=g_last_chaos_transport_age ||
        g_native_faction!=CHAOS_BOTS || !ChaosSpareEscortScope(gbase,CHAOS_SQUIDS,epoch) ||
        g_d12_cargo_calls[CHAOS_SQUIDS] || ChaosActiveGlobalCargoCalls()>=CHAOS_D12_MAX_GLOBAL_CARGO_SHIPS ||
        (seats<6 && !ChaosDryWarpWindow()) || ReadU32(em + 0x918u,max_q)>=max_q) return 0;
    const double last=g_last_faction_transport_age[CHAOS_SQUIDS];
    if (!(last==-1000.0 || (last>=0.0 && age-last>=CHAOS_D12_CW_TRANSPORT_CD_S)) ||
        !(last_transport==-1000.0 || (last_transport>=0.0 &&
          age-last_transport>=CHAOS_D12_CW_TRANSPORT_GLOBAL_STAGGER_S))) return 0;
    /* Check quota independently of the physical room for this hull. */
    int allowed=ChaosPeekD12FactionRoom(gbase,0,CHAOS_SQUIDS,12);
    if (allowed<seats || (quota<10 && allowed!=quota)) return 0;
    CdObservedRoom check={0};
    int room=D12MeasuredRoom(gbase,director,CHAOS_SQUIDS,&check);
    if (check.status!=CD_P_COMPLETE || room<3*seats+2 || (seats<6 && room>=3*6+2)) return 0;
    if (march) {
        const int priced=quota<12 ? quota : 12;
        if (allowed<priced || room>=3*priced+4 || !ChaosDryWarpWindow() ||
            ChaosD12GroundGraceActive(gbase) || !ChaosNoWarpFallbackCandidate() ||
            !ChaosMarchCurrent(march)) return 0;
    }
    if (quota<10 && (ChaosD12GroundGraceActive(gbase) || !ChaosNoWarpFallbackCandidate())) return 0;
    return epoch==g_mission_epoch;
}

/* On solo Bot fronts, never submit the extra hull implicated in the
 * repeat crashes. Use only spare capacity on an observed native drop.
 * The regular queue still requires a live hover above terrain at issue. */
static int D12NativeBotEscort(uintptr_t gbase, uintptr_t director, int limit,
                               const float (*players)[3], int living, uint32_t epoch)
{
    if (!epoch || !D12Opening(CHAOS_BOTS) || !players || living!=1 ||
        !D12OwnedScope(gbase) || ChaosD12GroundGraceActive(gbase) ||
        !ChaosStreamCurrent(epoch)) return 0;
    for (unsigned k=0;k<4;++k) {
        uint32_t eid=g_front.drops[k].eid;
        double elapsed=clock_state.age-g_front.drops[k].seen;
        if (!eid || elapsed<0 || elapsed>12 || !EntityAlive(eid,NULL)) continue;
        uintptr_t cargo=ChaosTransportCargoSlot(gbase,CHAOS_BOTS,UINT32_MAX,eid,NULL,NULL,NULL);
        if (!cargo || ReadU32(cargo,0)!=ChaosCargoFactionFromFaction(CHAOS_BOTS)) continue;
        uint32_t occupied=ReadU32(cargo+4,0);
        if (!occupied || occupied>=6) continue;
        int spare=occupied<3 ? 4 : 6-(int)occupied;
        if (limit<spare) spare=limit;
        float ship[3],lz[3]={0};
        uintptr_t em=0;
        if (!EntityPosition(gbase,eid,ship) || !ReadPtr(gbase+CHAOS_ENCOUNTER_RVA,&em)) continue;
        float dx=ship[0]-players[0][0],dy=ship[1]-players[0][1];
        if (dx*dx+dy*dy<100.f*100.f || dx*dx+dy*dy>185.f*185.f) continue;
        float seed[3]={ship[0],ship[1],players[0][2]};
        if (!CallProjectAnchor(gbase,(void*)em,lz,seed) ||
            !isfinite(lz[0]) || !isfinite(lz[1]) || !isfinite(lz[2]) ||
            (lz[0]==0 && lz[1]==0 && lz[2]==0) ||
            fabsf(lz[0]-ship[0])>2 || fabsf(lz[1]-ship[1])>2 ||
            ship[2]-lz[2]<3 || ship[2]-lz[2]>26) continue;
        int count=D12RatioAdmission(gbase,CHAOS_BOTS,spare);
        int room=D12OwnedGlobalRoom(gbase,director,CHAOS_BOTS);
        if (count>room) count=room;
        int rows[32]={0};
        if (count<1 || !ChaosPickBotFactoryRows(count,rows) ||
            !ChaosStreamCurrent(epoch) || !D12OwnedScope(gbase) ||
            g_front.drops[k].eid!=eid || !EntityAlive(eid,NULL)) return 0;
        ChaosActiveDropZone *dz=ChaosOpenDropZone(CHAOS_BOTS,eid,0,lz,players[0]);
        if (!dz) return 0;
        dz->opened_age=g_front.drops[k].seen;
        dz->touchdown_age=fmax(clock_state.age,dz->opened_age+4.2);
        dz->expires_age=dz->opened_age+14;
        dz->expected_passengers=(uint8_t)occupied; /* not reserved by Chaos */
        g_front.drops[k].eid=0;
        int n=ChaosEnqueueSpecificDiegeticJobs(CHAOS_BOTS,rows,count,0x3Cu,lz,players[0],
                                              0,0,CHAOS_DELIVERY_DROPZONE_ESCORT,0,dz->id,dz->touchdown_age);
        if (n>0) {
            g_last_faction_diegetic_age[CHAOS_BOTS]=clock_state.age;
            hf->log(self,"CHAOS_NATIVE_DROP: ship=%u cargo=%u escort=%d reserved=0",eid,occupied,n);
        } else memset(dz,0,sizeof *dz);
        return n;
    }
    return 0;
}

static int ChaosDispatchDiegeticPlatoonFrom(uintptr_t gbase, uintptr_t director,
                                            int faction, int diff, int requested_count,
                                            const int* explicit_rows, uint8_t native_variety,
                                            const float (*living_pos)[3], const uint32_t* avatars,
                                            int living_players,
                                            const float in_anchor[3], const float in_target[3],
                                            int allow_anchor_adjust, int is_wave_timer,
                                            const ChaosMarchOffer* march, uint16_t* mounted_variety)
{
    if (!gbase || !Host() || faction < 0 || faction >= CHAOS_FACTIONS || requested_count <= 0) return 0;
    if (!g_rosters_loaded[faction] || !config.enabled) return 0;
    ChaosExpireD12CargoWindows(clock_state.age);
    ServiceChaosDropZones(gbase, 0);

    float local_players[4][3];
    uint32_t local_avatars[4] = {0};
    if (!living_pos || living_players <= 0) {
        living_players = CollectLivingPlayers(gbase, local_players, local_avatars);
        if (living_players > 0) {
            living_pos = (const float (*)[3])local_players;
            avatars = local_avatars;
        }
    }

    (void)avatars;
    if (!isfinite(clock_state.age) || living_players > 4) return 0;
    int sq = requested_count;
    if (sq > 32) sq = 32;
    const int owned_scope = D12OwnedScope(gbase);
    const int d12_scope = owned_scope || D12HostCardinalityScope(gbase);
    int cw_d12 = (diff >= 12 || d12_scope) && ChaosCloneWarsD12Active();
    int dry_spell = !isfinite(clock_state.age) ||
                    g_last_faction_diegetic_age[faction] < -100.0 ||
                    clock_state.age < g_last_faction_diegetic_age[faction] ||
                    (clock_state.age - g_last_faction_diegetic_age[faction]) >= CHAOS_DIEGETIC_DRY_SPELL_S;

    float base_anchor[3] = {0.0f, 0.0f, 0.0f};
    float base_target[3] = {0.0f, 0.0f, 0.0f};
    if (in_anchor) memcpy(base_anchor, in_anchor, 12);
    if (in_target) memcpy(base_target, in_target, 12);
    else if (living_pos && living_players > 0) memcpy(base_target, living_pos[0], 12);

    /* ---- Faction 2: BUGS -> 100% Real Bug Breaches (4-Portal Pool + Active Breach Coalescer) ---- */
    if (faction == CHAOS_BUGS) {
        uint32_t preview_epoch = g_mission_epoch;
        int dry_breach = 0;
        int peek_sq = (!native_variety && d12_scope)
                      ? ChaosPeekD12FactionRoomEx(gbase, director, CHAOS_BUGS, sq, &dry_breach)
                      : sq;
        if (peek_sq <= 0) return 0;

        float attach_dist = (allow_anchor_adjust && !in_anchor) ? 185.0f : CHAOS_BREACH_ATTACH_DIST_M;
        const float* desired_pt = (in_anchor != NULL) ? base_anchor
                                  : ((living_pos && living_players > 0) ? living_pos[0] : NULL);

        if (native_variety && explicit_rows) {
            if (!ChaosBugBreachChannelReady(gbase, peek_sq)) return 0;
            ChaosActiveBugBreach* open_b = ChaosFindAttachableBugBreach(gbase, desired_pt, attach_dist);
            if (open_b && open_b->requested + peek_sq <= CHAOS_BREACH_MAX_REQUESTED) {
                double elapsed = clock_state.age - open_b->opened;
                double next_sw = (elapsed < 3.2) ? (open_b->opened + 3.2) : (open_b->opened + 6.4);
                double nb = (clock_state.age + 0.2 > next_sw) ? (clock_state.age + 0.2) : next_sw;
                int added = ChaosEnqueueSpecificDiegeticJobs(CHAOS_BUGS, explicit_rows, peek_sq, 0x24u,
                                                             open_b->anchor, base_target, 0u, 1u,
                                                             CHAOS_DELIVERY_BREACH, open_b->id, 0u, nb);
                if (added > 0) {
                    open_b->requested += added;
                    open_b->completed = -1.0;
                    if (isfinite(clock_state.age)) g_last_faction_diegetic_age[CHAOS_BUGS] = clock_state.age;
                    return added;
                }
            }
            const char* log_route = is_wave_timer ? "native_wave" : "native_input";
            float br_anchor[3], br_target[3];
            if (allow_anchor_adjust && living_pos && living_players > 0) {
                log_route = "native_ring";
                if (!FindDiegeticRingAnchor(gbase, living_pos, living_players, 75.0f, 150.0f, 55.0f, 0,
                                            br_anchor, br_target)) {
                    if (!in_anchor) return 0;
                    log_route = "native_fallback";
                    memcpy(br_anchor, base_anchor, 12);
                    memcpy(br_target, base_target, 12);
                }
            } else {
                memcpy(br_anchor, base_anchor, 12);
                memcpy(br_target, base_target, 12);
            }
            ServiceChaosBugBreaches(gbase, 0);
            ChaosActiveBugBreach* b = NULL;
            for (unsigned i = 0u; i < CHAOS_MAX_BUG_BREACHES; ++i) {
                if (!g_bug_breaches[i].id) { b = &g_bug_breaches[i]; break; }
            }
            if (!b) return 0;
            memset(b, 0, sizeof *b);
            b->creation[0] = 1u;
            uint32_t sentinel = 0x7FFFu;
            float transform[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, br_anchor[0], br_anchor[1], br_anchor[2], 1};
            memcpy(b->creation + 4, &sentinel, 4);
            memcpy(b->creation + 8, transform, sizeof transform);
            CallRequestEntitySpawn(gbase, &b->portal, CHAOS_ENTITY_BUG_BREACH, b->creation);
            if (!b->portal || b->portal == UINT32_MAX) { memset(b, 0, sizeof *b); return 0; }
            if (++g_breach_sequence == 0u) ++g_breach_sequence;
            b->id = g_breach_sequence;
            b->opened = clock_state.age;
            b->completed = -1.0;
            memcpy(b->anchor, br_anchor, 12);
            b->requested = ChaosEnqueueSpecificDiegeticJobs(CHAOS_BUGS, explicit_rows, peek_sq, 0x24u,
                                                            br_anchor, br_target, 0u, 1u,
                                                            CHAOS_DELIVERY_BREACH, b->id, 0u,
                                                            b->opened + 0.4);
            if (b->requested <= 0) {
                uintptr_t em = 0u;
                if (ReadPtr(gbase + CHAOS_ENTITIES_RVA, &em)) CallRemoveEntity(gbase, (void*)em, b->portal);
                memset(b, 0, sizeof *b);
                return 0;
            }
            --g_em_snap.free_slots;
            ++g_em_snap.live_slots;
            ServiceChaosBugBreaches(gbase, 0);
            if (isfinite(clock_state.age)) g_last_faction_diegetic_age[CHAOS_BUGS] = clock_state.age;
            ChaosLogBreachOpen(b, br_anchor, br_target, log_route);
            return b->requested;
        }

        /* 1. Always try coalescing top-ups (including 1..7 micro-deficits) into an already-open < 6.0s portal! */
        int held = 0;
        int flexible = allow_anchor_adjust && !in_anchor && !in_target && !is_wave_timer;
        int attached = AttachToActiveChaosBugBreachEx(gbase, diff, peek_sq, desired_pt, base_target,
                                                      (uint8_t)(is_wave_timer ? 1u : 0u), attach_dist, 0,
                                                      flexible, (!explicit_rows && !native_variety) ? &held : NULL);
        if (!ChaosStreamCurrent(preview_epoch)) return 0;
        if (held && !attached) return 0; /* Never turn a held top-up into a new portal. */
        if (attached > 0) {
            if (isfinite(clock_state.age)) g_last_faction_diegetic_age[CHAOS_BUGS] = clock_state.age;
            if (CHAOS_BUGS != g_native_faction) g_last_foreign_faction = CHAOS_BUGS;
            if (is_wave_timer) {
                ++g_wave_seq;
                g_shared_dirty = 1;
                PublishSharedState(1);
                hf->log(self, "CHAOS_WAVE_DISPATCH: wave=%u faction=Bugs event=bug_breach_attach diff=%d squad=%d",
                        g_wave_seq, diff, attached);
            }
            return attached;
        }

        /* An idle solo surge may use its entire 6-7 Bug quota on a verified
         * ring. Leave explicit anchors, wave timers and promotions alone. */
        if (d12_scope && peek_sq < CHAOS_DIEGETIC_MIN_BREACH_BATCH) {
            if (!dry_breach || !cw_d12 || explicit_rows || !allow_anchor_adjust || in_anchor ||
                is_wave_timer || living_players != 1 || !ChaosDryBreachIdle(preview_epoch)) return 0;
        }

        const char* log_route = is_wave_timer ? "normal_wave" : "normal_input";
        float br_anchor[3], br_target[3];
        if (allow_anchor_adjust && living_pos && living_players > 0) {
            log_route = "normal_ring";
            /* diff is the director roster tier. An actual D12 mission can
             * use tier 11. Only owned_scope confirms solo live difficulty 12. */
            const CdActiveMode mode = g_detected_mods_mode != CD_MODE_AUTO
                ? g_detected_mods_mode : g_host_opts.active_mode;
            const int limit_surge = owned_scope && (diff == 11 || diff == 12) && cw_d12 && preview_epoch &&
                (mode == CD_MODE_CLONES || mode == CD_MODE_EMPIRE) &&
                g_native_faction == CHAOS_BOTS && !explicit_rows && !native_variety &&
                !is_wave_timer && !in_anchor && !in_target && living_players == 1 &&
                g_host_opts.loaded_from_file && g_host_opts.theater_preset == CD_THEATER_CLONE_WARS &&
                g_host_opts.spawn_radius_min_m == 55 && g_host_opts.spawn_radius_max_m == 365;
            if (!FindDiegeticRingAnchor(gbase, living_pos, living_players, 75.0f, 150.0f, 55.0f,
                                        limit_surge, br_anchor, br_target)) {
                if (!in_anchor) return 0;
                log_route = "normal_fallback";
                memcpy(br_anchor, base_anchor, 12);
                memcpy(br_target, base_target, 12);
            }
            if (limit_surge && (!D12OwnedScope(gbase) || preview_epoch != g_mission_epoch)) return 0;
        } else {
            if (!in_anchor) return 0;
            if (march) {
                uintptr_t em = 0u;
                if (!ChaosMarchCurrent(march) || !living_pos || living_players <= 0 ||
                    !ReadPtr(gbase + CHAOS_ENCOUNTER_RVA, &em)) return 0;
                float seed[3] = { base_anchor[0], base_anchor[1], base_target[2] };
                float projected[3] = { 0.0f, 0.0f, 0.0f };
                CallProjectAnchor(gbase, (void*)em, projected, seed);
                if (!ChaosMarchCurrent(march)) return 0;
                float sdx = projected[0] - seed[0], sdy = projected[1] - seed[1];
                if (!isfinite(sdx) || !isfinite(sdy) || sdx * sdx + sdy * sdy > 36.0f * 36.0f ||
                    !ChaosAnchorValidRange(projected, base_target, living_pos, living_players,
                                           38.0f, 275.0f, 38.0f, 42.0f))
                    return 0;
                memcpy(br_anchor, projected, 12);
                memcpy(br_target, base_target, 12);
            } else {
                memcpy(br_anchor, base_anchor, 12);
                memcpy(br_target, base_target, 12);
            }
        }

        /* A verified solo D12 can report tier 11, excluding four curated
         * Bugs. Take one full-roster ticket from the existing ring roll.
         * Prove its materialization BEFORE acquiring any portal. */
        ChaosBugTicket t={preview_epoch,g_breach_sequence,g_ground_sequence,
                          g_spawn_queue.count,g_prng_state,g_d12_ground_grace.avatar,
                          clock_state.age,g_prng_state%CHAOS_CURATED_PER_FACTION};
        int offer=0;
        if (diff==11 && owned_scope && living_players==1 && !is_wave_timer && !explicit_rows &&
            !in_anchor && !in_target && allow_anchor_adjust && !native_variety && !dry_breach &&
            peek_sq>=CHAOS_DIEGETIC_MIN_BREACH_BATCH && !g_breach_enqueue &&
            t.previous!=UINT32_MAX && t.passenger<=UINT32_MAX-32u &&
            kCdAliasSpecs[t.slot*3+CHAOS_BUGS].weights[10]==0 && ChaosBugTicketScope(&t) &&
            (uint64_t)g_enemy_cache64.peak_occupied+t.queued+CHAOS_CURATED_PER_FACTION<=CHAOS_ENEMY_CACHE64_ALIAS_SOFT_CAP &&
            D12CanReserve(CHAOS_BUGS)) {
            offer=OwnedAliasRowForJob(gbase,CHAOS_BUGS,t.slot)!=0;
            if (!ChaosBugTicketScope(&t) || !D12OwnedScope(gbase) || !ChaosBugTicketScope(&t) ||
                g_breach_enqueue || g_breach_sequence!=t.previous || g_ground_sequence!=t.passenger ||
                g_spawn_queue.count!=t.queued || t.roll!=g_prng_state) return 0;
        }
        int opened = ChaosOpenBreachWithTicket(gbase, diff, peek_sq, br_anchor, br_target,
                                          (uint8_t)(is_wave_timer ? 1u : 0u), 0, log_route,
                                          dry_breach ? preview_epoch : 0u, offer ? &t : NULL);
        if (opened > 0) {
            if (isfinite(clock_state.age)) g_last_faction_diegetic_age[CHAOS_BUGS] = clock_state.age;
            if (CHAOS_BUGS != g_native_faction) g_last_foreign_faction = CHAOS_BUGS;
            if (is_wave_timer) {
                ++g_wave_seq;
                g_shared_dirty = 1;
                PublishSharedState(1);
                hf->log(self, "CHAOS_WAVE_DISPATCH: wave=%u faction=Bugs event=bug_breach diff=%d squad=%d",
                        g_wave_seq, diff, opened);
            }
        }
        return opened;
    }

    /* ---- Factions 0 & 1: BOTS & SQUIDS -> Dropships/Warp Ships + Touchdown Escort + Outpost ---- */
    const int pace_carrier = owned_scope && cw_d12 && ChaosFrontCurrent(12);
    if (pace_carrier && !native_variety && ChaosDeferCarrierProbe(gbase, faction)) {
        ChaosScheduleWaveRetry(&clock_state, is_wave_timer, faction);
        return 0;
    }
    const uint32_t automatic_epoch = cw_d12 && d12_scope && !native_variety &&
                                     !explicit_rows && !is_wave_timer && allow_anchor_adjust &&
                                     !in_anchor && !in_target && living_players == 1 && director
                                   ? g_mission_epoch : 0u;
    /* The D12 row runs director tech 11. Apply the same cache-qualified
     * factory route there, without authorising an extra solo Bot hull. */
    const uint32_t surge_epoch = (diff==12 || (diff==11 && D12Opening(g_native_faction))) ? automatic_epoch : 0u;
    const CdActiveMode escort_mode = g_detected_mods_mode != CD_MODE_AUTO
                                   ? g_detected_mods_mode : g_host_opts.active_mode;
    const uint32_t escort_surge_epoch =
        (diff == 12 || (diff == 11 && owned_scope &&
                        (escort_mode == CD_MODE_CLONES || escort_mode == CD_MODE_EMPIRE)))
        ? automatic_epoch : 0u;
    int peek_sq = (!native_variety && d12_scope)
                  ? ChaosPeekD12FactionRoom(gbase, director, faction, sq)
                  : sq;
    if (peek_sq <= 0) return 0;

    const int min_ship_batch = dry_spell ? CHAOS_DIEGETIC_DRY_SPELL_SHIP_BATCH : CHAOS_DIEGETIC_MIN_SHIP_BATCH;
    if (!native_variety && d12_scope && peek_sq < min_ship_batch)
        return ChaosFillSpareEscort(gbase,director,faction,peek_sq,escort_surge_epoch);

    uintptr_t em = 0u, orig_dir_roster = 0u, pass_comp = 0u;
    uint32_t q_transports = 999u, orig_dir_faction = 0u, prev_pass_active = 0u;
    uintptr_t scoped_roster = gbase + FactionRosterRva(faction);
    uint32_t cargo_faction = ChaosCargoFactionFromFaction(faction);
    uint64_t ship_hash = (faction == CHAOS_BOTS) ? CHAOS_ENTITY_DROPSHIP : CHAOS_ENTITY_WARPSHIP;

    int cd_ready = !pace_carrier || !ChaosCarrierStagger(faction);
    if (cw_d12 && isfinite(clock_state.age)) {
        if (g_last_faction_transport_age[faction] > -100.0 &&
            clock_state.age >= g_last_faction_transport_age[faction] &&
            (clock_state.age - g_last_faction_transport_age[faction]) < CHAOS_D12_CW_TRANSPORT_CD_S) {
            cd_ready = 0;
        }
        if (g_last_chaos_transport_age > -100.0 &&
            clock_state.age >= g_last_chaos_transport_age &&
            (clock_state.age - g_last_chaos_transport_age) < CHAOS_D12_CW_TRANSPORT_GLOBAL_STAGGER_S) {
            cd_ready = 0;
        }
    }

    unsigned fac_flights = ChaosActiveFlightShipsForFaction(gbase, faction);
    unsigned global_flights = ChaosActiveFlightShipsGlobal(gbase);
    int flights_avail = 1;
    if (cw_d12 || D12OwnedScope(gbase)) {
        if (fac_flights >= 2u || global_flights >= CHAOS_D12_MAX_GLOBAL_CARGO_SHIPS) {
            flights_avail = 0;
        }
    }

    uint32_t max_q_transports = cw_d12 ? 6u : 8u;
    const int observe_owned = D12OwnedScope(gbase);
    /* All four repeat faults followed our extra Bot hull on a solo Bot
     * world by about seven seconds. Leave those flights to the game.
     * Continue through the same verified source and retry paths below.
     * The live mission and role check excludes co-op and lower levels. */
    const int native_bot_fallback = ChaosHoldNativeBotTransport(g_native_faction, faction, observe_owned, cw_d12);
    if (native_bot_fallback && automatic_epoch && D12Opening(CHAOS_BOTS)) {
        int n=D12NativeBotEscort(gbase,director,peek_sq,living_pos,living_players,automatic_epoch);
        if (n || !ChaosStreamCurrent(automatic_epoch)) return n;
    }
    int remote_count = ReconcilePeers(gbase);
    int can_transport = !native_bot_fallback && cd_ready &&
                        flights_avail &&
                        director != 0u &&
                        ChaosCargoSafeForPeers(faction, remote_count) &&
                        cargo_faction != 0u &&
                        ReadPtr(gbase + CHAOS_ENCOUNTER_RVA, &em) &&
                        ReadMem(em + 0x918u, &q_transports, 4) && q_transports < max_q_transports &&
                        ReadMem(director + 0x518BCu, &orig_dir_faction, 4) &&
                        ReadPtr(director + 0x660u, &orig_dir_roster);

    int first_mountable_row = -1;
    unsigned weight_offset=can_transport ? ChaosWeightOffset(gbase,diff) : 0;
    if (can_transport) {
        for (int r = 0; r < CHAOS_CURATED_PER_FACTION; ++r) {
            if (ChaosTransportRole(gbase,faction,r,weight_offset) &&
                ChaosUnitCanMountTransport(gbase, ship_hash, g_rosters[faction][r].entity_hash)) {
                first_mountable_row = r;
                break;
            }
        }
        if (first_mountable_row < 0) can_transport = 0;
    }

    if (can_transport) {
        uint32_t ship_occ = 0u;
        int ship_cached = 0;
        int ship_allowed = ChaosEnemyCache64Eval(gbase, ship_hash, 0, 0, &ship_occ, &ship_cached);
        if (!ship_allowed ||
            (!ship_cached && ship_occ + 1u >= CHAOS_ENEMY_CACHE64_NATIVE_SOFT_CAP &&
             ChaosFindCachedRosterUnit(gbase, faction, CHAOS_CURATED_PER_FACTION, weight_offset, ship_hash) < 0)) {
            can_transport = 0;
            ++g_enemy_cache64.native_skips;
            if ((clock_state.age - g_enemy_cache64.last_skip_log_age >= 15.0 ||
                 clock_state.age < g_enemy_cache64.last_skip_log_age) && hf && hf->log && self) {
                g_enemy_cache64.last_skip_log_age = clock_state.age;
                hf->log(self, "CHAOS_ENEMY_CACHE64_GUARD: action=skip_transport_ship faction=%d ship=0x%016llX occupied=%u/%u total_skips=%u",
                        faction, (unsigned long long)ship_hash, ship_occ,
                        (unsigned)CHAOS_ENEMY_CACHE64_CAP, g_enemy_cache64.native_skips);
            }
        }
    }

    const uint32_t fit_epoch = march ? march->epoch : automatic_epoch;
    int fit_warp_seats = 0;
    const double fit_age = clock_state.age;
    const double previous_transport = g_last_chaos_transport_age;
    if (observe_owned && can_transport) {
        int want_ships = (!native_variety && peek_sq >= 7 && q_transports + 1u < max_q_transports)
                       ? ChaosHullLimit(observe_owned, g_native_faction) : 1;
        const int requested=want_ships;
        int avail = 2 - (int)g_d12_cargo_calls[faction];
        int g_avail = (int)CHAOS_D12_MAX_GLOBAL_CARGO_SHIPS - (int)ChaosActiveGlobalCargoCalls();
        if (g_avail < avail) avail = g_avail;
        if (want_ships > avail) want_ships = avail;
        int est_troops = native_variety ? 4 : (peek_sq < want_ships * 6 ? peek_sq : want_ships * 6);
        int extra_escort = native_variety ? peek_sq : 0;
        CdPressureLane* lane=CdCurrentPressure(CD_P_TRANSPORT,faction);
        if (want_ships <= 0) {
            can_transport=0;
            CdPressureExcluded(lane,CD_P_HULL);
        } else {
            CdObservedRoom why={0};
            int required=3*est_troops+2*want_ships+extra_escort;
            const int remaining=D12MeasuredRoom(gbase,director,faction,&why);
            /* A two-hull march can use the same complete one-hull manifest as a
             * surge, but only after a dry spell with no existing source. */
            /* Director combat tech can be 11 on a live solo D12. Only this
             * Squid fit uses that pairing. observe_owned and the preflight
             * checks still require live D12, independent of director tech. */
            const CdActiveMode mode = g_detected_mods_mode != CD_MODE_AUTO
                                    ? g_detected_mods_mode : g_host_opts.active_mode;
            if (remaining<required && why.status==CD_P_COMPLETE &&
                (diff==12 || (diff==11 && (mode==CD_MODE_CLONES || mode==CD_MODE_EMPIRE))) &&
                (remaining>=3*6+2 || (remaining>=3*CHAOS_DIEGETIC_DRY_SPELL_SHIP_BATCH+2 &&
                 first_mountable_row<6 && ChaosDryWarpWindow())) &&
                /* A surge can price as two hulls, or one when quota is
                 * 6..9. Price the dry single-hull fallback independently. */
                !extra_escort && !remote_count &&
                ((automatic_epoch && sq>=12 &&
                  ((want_ships==2 && est_troops>=10) ||
                   (sq<=18 && peek_sq>=6 && peek_sq<=9 &&
                    !g_d12_cargo_calls[faction] && clock_state.age>=CHAOS_DIEGETIC_DRY_SPELL_S))) ||
                 (march && cw_d12 && d12_scope && !explicit_rows && !is_wave_timer &&
                  !allow_anchor_adjust && in_anchor && in_target && living_players==1 &&
                  want_ships==2 && est_troops>=10 && first_mountable_row<6 &&
                  clock_state.age>=CHAOS_DIEGETIC_DRY_SPELL_S && ChaosDryWarpWindow() &&
                  ChaosMarchWarpSite(march,base_target,sq) && !ChaosD12GroundGraceActive(gbase))) &&
                faction==CHAOS_SQUIDS && g_native_faction==CHAOS_BOTS &&
                ChaosSpareEscortScope(gbase,faction,fit_epoch) &&
                ((!march && est_troops==12) || ChaosNoWarpFallbackCandidate())) {
                fit_warp_seats = remaining>=3*6+2 ? 6 : CHAOS_DIEGETIC_DRY_SPELL_SHIP_BATCH;
                want_ships=1;
                est_troops=fit_warp_seats;
                required=3*est_troops+2*want_ships;
            }
            if (remaining<required) can_transport=0;
            CdPressureMeasured(lane,&why,clock_state.age,remaining,required,requested,want_ships,
                               est_troops,extra_escort);
        }
    } else if (observe_owned) {
        CdPressureExcluded(CdCurrentPressure(CD_P_TRANSPORT,faction),
                           CdPressureFlightBlock(cd_ready,flights_avail));
    }
    if (g_d12_owned_ever && !D12OwnedScope(gbase) && can_transport &&
        !D12CarryCallHeadroom(gbase, director, 3u * (unsigned)peek_sq + 4u)) {
        can_transport = 0;
    }

    /* ---- Tier 1: Real CIS Dropships / Squid Warp Ships + Touchdown Drop-Zone Escort ---- */
    if (can_transport) {
        float lz_anchor[3], lz_target[3];
        if (allow_anchor_adjust && living_pos && living_players > 0) {
            if (!FindDiegeticRingAnchor(gbase, living_pos, living_players, 85.0f, 175.0f, 65.0f, 0,
                                        lz_anchor, lz_target)) {
                if (fit_warp_seats==CHAOS_DIEGETIC_DRY_SPELL_SHIP_BATCH) goto warp_fallback;
                if (!in_anchor) return 0;
                memcpy(lz_anchor, base_anchor, 12);
                memcpy(lz_target, base_target, 12);
            }
        } else {
            if (!in_anchor) return 0;
            memcpy(lz_anchor, base_anchor, 12);
            memcpy(lz_target, base_target, 12);
        }

        int admitted = fit_warp_seats ? fit_warp_seats : peek_sq;
        if (!native_variety && d12_scope) {
            admitted = D12RatioAdmission(gbase, faction, admitted);
            if (admitted <= 0) return 0;
        }
        if (fit_warp_seats && (admitted != fit_warp_seats ||
            !ChaosWarpFitCurrent(gbase,director,em,max_q_transports,fit_epoch,fit_warp_seats,
                                 peek_sq,fit_age,previous_transport,march))) return 0;

        int exact_manifest = fit_warp_seats == CHAOS_DIEGETIC_DRY_SPELL_SHIP_BATCH;
        int picked_rows[32] = {0}, private_rows[32] = {0};
        int picked_cnt = 0;
        if (explicit_rows) {
            for (int i = 0; i < admitted && i < 32; ++i) picked_rows[picked_cnt++] = explicit_rows[i];
        } else if (fit_warp_seats && first_mountable_row<6) {
            /* One local mount mask, no persisted permission. Earlier rows
             * failed the initial carrier check. Recheck each actual seat below. */
            unsigned mount = 1u << first_mountable_row;
            for (int i=first_mountable_row+1; i<CHAOS_CURATED_PER_FACTION; ++i)
                if (g_rosters[faction][i].valid &&
                    ChaosUnitCanMountTransport(gbase,ship_hash,g_rosters[faction][i].entity_hash) &&
                    ChaosTransportRole(gbase,faction,i,weight_offset))
                    mount |= 1u << i;
            uint32_t roles[6] = {0};
            if (!PickRoleArrayAndRowsEligible(faction,diff,admitted,roles,picked_rows,1,1,0u,NULL,
                                              mount,&exact_manifest,NULL)) return 0;
            for (int i=0; i<admitted; ++i) private_rows[i] = picked_rows[i];
            picked_cnt = admitted;
        } else {
            picked_cnt = ChaosPickPlatoonCandidates(faction,diff,admitted,private_rows,picked_rows);
        }
        if (picked_cnt <= 0) return 0;

        int mountable_rows[32] = {0}, mountable_cnt = 0;
        int overflow_rows[32]={0};
        int escort_rows[32] = {0}, escort_cnt = 0;

        int variety_seats = 0, variety_mounted = 0;
        if (native_variety && D12OwnedScope(gbase)) {
            /* In Solo D12OwnedScope, keep the exact variety rows as drop-zone touchdown escort jobs
             * so DrainTheaterSpawnQueue applies SDK17 OwnedAliasRowForJob / OriginalVariantReserve
             * while a real 4-troop native escort Dropship / Warp Ship descends overhead! */
            for (int i = 0; i < 4; ++i) mountable_rows[mountable_cnt++] = first_mountable_row;
            for (int i = 0; i < picked_cnt; ++i) escort_rows[escort_cnt++] = picked_rows[i];
        } else {
            for (int i = 0; i < picked_cnt; ++i) {
                int r = picked_rows[i];
                if (r >= 0 && r < CHAOS_CURATED_PER_FACTION && g_rosters[faction][r].valid &&
                    ChaosUnitCanMountTransport(gbase, ship_hash, g_rosters[faction][r].entity_hash)) {
                    overflow_rows[mountable_cnt]=explicit_rows?r:private_rows[i];
                    mountable_rows[mountable_cnt++] = r;
                } else {
                    escort_rows[escort_cnt++] = explicit_rows ? r : private_rows[i];
                }
            }
            /* One normal draw only. No heavy replacement or overflow escort. */
            if (fit_warp_seats && mountable_cnt!=fit_warp_seats) {
                if (fit_warp_seats==CHAOS_DIEGETIC_DRY_SPELL_SHIP_BATCH) goto warp_fallback;
                return 0;
            }
            if (fit_warp_seats && (g_native_faction!=CHAOS_BOTS ||
                !ChaosSpareEscortScope(gbase,faction,fit_epoch))) return 0;
            if (native_variety) variety_seats = mountable_cnt;
            if (!native_variety && mountable_cnt == 0) {
                /* Replace one heavy with its carrier passenger within the admitted limit. */
                --escort_cnt;
                mountable_rows[mountable_cnt++] = first_mountable_row;
            } else if (native_variety && mountable_cnt < 4) {
                while (mountable_cnt < 4) mountable_rows[mountable_cnt++] = first_mountable_row;
            }
        }

        int max_ships = (!native_variety && admitted >= 7 && mountable_cnt >= 7 &&
                         q_transports + 1u < max_q_transports) ? ChaosHullLimit(observe_owned, g_native_faction) : 1;
        if (cw_d12 || D12OwnedScope(gbase)) {
            int fac_rem = 2 - (int)fac_flights;
            int glob_rem = (int)CHAOS_D12_MAX_GLOBAL_CARGO_SHIPS - (int)global_flights;
            int lim = fac_rem < glob_rem ? fac_rem : glob_rem;
            if (max_ships > lim) max_ships = lim;
        }
        /* Keep the full preflight charge. Cap this launch only after
         * checking room, placement and mount eligibility. */
        if (pace_carrier || max_ships <= 0) max_ships = 1;

        /* Only mounted seats consume transport reservations. No spare infantry
         * materialize on the ground when the second hull is unavailable. */
        int mounted_limit = ChaosMountedLimit(max_ships, escort_cnt);
        while(mountable_cnt>mounted_limit){
            --mountable_cnt;
            if(!g_host_opts.loaded_from_file)escort_rows[escort_cnt++]=overflow_rows[mountable_cnt];
        }

        float spacing = 4.0f;
        ReadMem(em + 0x91Cu, &spacing, 4);
        if (!isfinite(spacing) || spacing < 1.0f || spacing > 30.0f) spacing = 4.0f;

        uint32_t scoped_mask = ChaosDirectorMaskFromFaction(faction);
        float dx = lz_target[0] - lz_anchor[0];
        float dy = lz_target[1] - lz_anchor[1];
        float dl = sqrtf(dx * dx + dy * dy);
        float lat_x = (dl > 1.0f) ? (-dy / dl) : 1.0f;
        float lat_y = (dl > 1.0f) ? ( dx / dl) : 0.0f;

        ChaosActiveDropZone* opened_dz[2] = {NULL, NULL};
        int ships_dispatched = 0;
        int total_mounted_dispatched = 0;
        int m_cursor = 0;
        int cargo_patched_any = 0;

        for (int s = 0; s < max_ships && m_cursor < mountable_cnt; ++s) {
            int rem_m = mountable_cnt - m_cursor;
            int ship_n = (max_ships == 1) ? (rem_m > 6 ? 6 : rem_m)
                                          : ((s == 0 && rem_m > 6) ? ((rem_m + 1) / 2 > 6 ? 6 : (rem_m + 1) / 2)
                                                                   : (rem_m > 6 ? 6 : rem_m));
            if (ship_n <= 0) break;

            uint32_t roles[6] = {0};
            int idxs[6] = {0};
            const uint32_t launch_epoch = g_mission_epoch;
            ChaosTransportInit previous_init = g_tls_transport_init;
            memset(&g_tls_transport_init, 0, sizeof g_tls_transport_init);
            g_tls_transport_init.cargo_faction = cargo_faction;

            const int cache64_readable =
                ChaosEnemyCache64PinsVerified(gbase) && ChaosEnemyCache64Inspect(gbase, 0ULL, NULL, NULL);
            uint64_t pending_inflight[7] = {0};
            unsigned pending_inflight_cnt = 0u;
            uint32_t ship_occ = 0u;
            uint32_t max_eff_occ = 0u;
            int ship_present = 0;
            if (!ChaosEnemyCache64Eval(gbase, ship_hash, 0, 0, &ship_occ, &ship_present)) {
                ++g_enemy_cache64.native_skips;
                if ((clock_state.age - g_enemy_cache64.last_skip_log_age >= 15.0 ||
                     clock_state.age < g_enemy_cache64.last_skip_log_age) && hf && hf->log && self) {
                    g_enemy_cache64.last_skip_log_age = clock_state.age;
                    hf->log(self, "CHAOS_ENEMY_CACHE64_GUARD: action=skip_transport_ship faction=%d ship=0x%016llX occupied=%u/%u total_skips=%u",
                            faction, (unsigned long long)ship_hash, ship_occ,
                            (unsigned)CHAOS_ENEMY_CACHE64_CAP, g_enemy_cache64.native_skips);
                }
                g_tls_transport_init = previous_init;
                break;
            }
            if (cache64_readable && !ship_present) {
                pending_inflight[pending_inflight_cnt++] = ship_hash;
                if (ship_occ > max_eff_occ) max_eff_occ = ship_occ;
            }

            for (int k = 0; k < ship_n; ++k) {
                int r = mountable_rows[m_cursor + k];
                if (!ChaosTransportRole(gbase,faction,r,weight_offset) ||
                    !ChaosUnitCanMountTransport(gbase, ship_hash, g_rosters[faction][r].entity_hash)) {
                    if (exact_manifest) break;
                    r = first_mountable_row;
                }
                uint64_t ph = g_rosters[faction][r].entity_hash;
                uint32_t p_occ = 0u;
                int p_present = 0;
                int p_would = ChaosEnemyCache64Eval(gbase, ph, 0, 0, &p_occ, &p_present);
                int in_local = 0;
                for (unsigned pi = 0u; pi < pending_inflight_cnt; ++pi) {
                    if (pending_inflight[pi] == ph) { in_local = 1; break; }
                }
                uint32_t eff_occ = p_occ + ((p_present || in_local) ? 0u : pending_inflight_cnt);
                /* Exact passengers must pass their own cache check below. A cached
                 * alternative must neither replace nor veto an allowed draw. */
                if (!exact_manifest) {
                    if (!p_present && !in_local && (!p_would || eff_occ + 4u >= CHAOS_ENEMY_CACHE64_NATIVE_SOFT_CAP)) {
                        int sub = ChaosFindCachedRosterUnit(gbase, faction, CHAOS_CURATED_PER_FACTION, weight_offset, ship_hash);
                        if (sub >= 0) {
                            r = sub;
                            ph = g_rosters[faction][r].entity_hash;
                            p_present = 0;
                            p_would = ChaosEnemyCache64Eval(gbase, ph, 0, 0, &p_occ, &p_present);
                            in_local = 0;
                            for (unsigned pi = 0u; pi < pending_inflight_cnt; ++pi) {
                                if (pending_inflight[pi] == ph) { in_local = 1; break; }
                            }
                            eff_occ = p_occ + ((p_present || in_local) ? 0u : pending_inflight_cnt);
                        }
                    }
                }
                int p_allowed = (p_present || in_local)
                    ? 1
                    : (p_would && (!cache64_readable || eff_occ < CHAOS_ENEMY_CACHE64_NATIVE_SOFT_CAP));
                if (!p_allowed) {
                    ++g_enemy_cache64.native_skips;
                    if ((clock_state.age - g_enemy_cache64.last_skip_log_age >= 15.0 ||
                         clock_state.age < g_enemy_cache64.last_skip_log_age) && hf && hf->log && self) {
                        g_enemy_cache64.last_skip_log_age = clock_state.age;
                        hf->log(self, "CHAOS_ENEMY_CACHE64_GUARD: action=skip_transport_passenger faction=%d row=%d hash=0x%016llX occupied=%u/%u total_skips=%u",
                                faction, r, (unsigned long long)ph,
                                eff_occ, (unsigned)CHAOS_ENEMY_CACHE64_CAP, g_enemy_cache64.native_skips);
                    }
                    break;
                }
                if (cache64_readable && !p_present && !in_local && pending_inflight_cnt < 7u) {
                    pending_inflight[pending_inflight_cnt++] = ph;
                    if (eff_occ > max_eff_occ) max_eff_occ = eff_occ;
                }
                if (!ChaosTransportRole(gbase,faction,r,weight_offset)) break;
                idxs[k] = r;
                roles[k] = g_rosters[faction][r].role_id;
                g_tls_transport_init.curated_ridx[g_tls_transport_init.curated_count++] = kCuratedRows[faction][r];
            }

            /* The final mount/cache checks can outlive the owning surge. */
            if (fit_warp_seats &&
                !ChaosWarpFitCurrent(gbase,director,em,max_q_transports,fit_epoch,fit_warp_seats,
                                     peek_sq,fit_age,previous_transport,march)) {
                g_tls_transport_init = previous_init;
                return 0;
            }
            if (g_tls_transport_init.curated_count != ship_n) {
                g_tls_transport_init = previous_init;
                break;
            }

            float drop_pt[3] = {
                lz_anchor[0] + (s == 0 ? 0.0f : lat_x * 16.0f),
                lz_anchor[1] + (s == 0 ? 0.0f : lat_y * 16.0f),
                lz_anchor[2]
            };

            /* Open drop zone BEFORE CallSpawnTransport so synchronous OnSpawn binds dz->ship_eid immediately! */
            ChaosActiveDropZone* dz = ChaosOpenDropZone(faction, 0u, (uint8_t)ship_n, drop_pt, lz_target);
            if (!dz) {
                g_tls_transport_init = previous_init;
                break;
            }
            ChaosTrackerReserveWave(&g_tracker, faction, ship_n);
            opened_dz[ships_dispatched] = dz;

            if (ships_dispatched == 0) {
                memset(&g_pending, 0, sizeof g_pending);
                g_pending.active = 1;
                g_pending.is_transport = 1;
                g_pending.faction = faction;
                g_pending.difficulty = diff;
                g_pending.squad_size = ship_n;
                g_pending.timeout = CHAOS_TRANSPORT_TIMEOUT_S;
                memcpy(g_pending.anchor, lz_anchor, 12);
                memcpy(g_pending.target, lz_target, 12);
                if (faction == CHAOS_BOTS && g_bot_smoke_resident && hf && hf->spawn_explosion) {
                    ChaosAutoPayload(1, 0, 0, 0, CHAOS_EXPLOSION_G3_SMOKE, lz_anchor, NULL, "bot-drop-smoke");
                    /* Smoke can synchronously retire the wave and its zone. */
                    if (!ChaosStreamCurrent(launch_epoch)) {
                        memset(&g_tls_transport_init, 0, sizeof g_tls_transport_init);
                        return 0;
                    }
                }
            } else {
                g_pending.squad_size += ship_n;
            }

            g_pending.drop_zone_ids[ships_dispatched] = dz->id;
            g_pending.ship_entity = 0u; /* Do not reuse ship #1 for ship #2. */
            prev_pass_active = 0u;
            if (ReadPtr(gbase + CHAOS_PASSENGER_RVA, &pass_comp)) {
                prev_pass_active = ReadU32(pass_comp + 0x10u, 0u);
            }

            /* The passenger constructor selects roles synchronously using
             * the director's roster. Never submit an empty family, an old
             * roster address, or a half-applied faction/roster pair. */
            int book=D12OwnedScope(gbase);
            int qualified=ChaosDirectorPair(gbase,director,orig_dir_faction,orig_dir_roster);
            for (int k=0;qualified && k<ship_n;++k)
                qualified=ChaosTransportRole(gbase,faction,idxs[k],weight_offset);
            int attempted=qualified && ChaosStreamCurrent(launch_epoch);
            int applied=attempted &&
                (scoped_mask==orig_dir_faction || WriteU32(director+0x518BCu,scoped_mask)) &&
                ChaosDirectorPair(gbase,director,scoped_mask,orig_dir_roster) &&
                ChaosStreamCurrent(launch_epoch) &&
                (scoped_roster==orig_dir_roster || WriteU64(director+0x660u,scoped_roster)) &&
                ChaosDirectorPair(gbase,director,scoped_mask,scoped_roster);
            if (!applied || !ChaosStreamCurrent(launch_epoch)) {
                if (attempted) (void)ChaosRestoreDirector(gbase,director,scoped_mask,scoped_roster,
                                                          orig_dir_faction,orig_dir_roster);
                g_tls_transport_init=previous_init;
                if (!ChaosStreamCurrent(launch_epoch)) return 0;
                ChaosReleaseSingleDropZoneReservation(dz);
                memset(dz,0,sizeof *dz);
                g_pending.drop_zone_ids[ships_dispatched]=0;
                g_pending.squad_size-=ship_n;
                if (!ships_dispatched) memset(&g_pending,0,sizeof g_pending);
                break;
            }
            double r_ttl=cw_d12 ? CHAOS_TRANSPORT_TIMEOUT_S : CHAOS_D12_CARGO_DEBT_TTL_S;
            if (book) {
                ++g_d12_cargo_calls[faction];
                g_d12_cargo_troops[faction] += (unsigned)ship_n;
                g_d12_mission_issued += (unsigned)ship_n;
                CdPressureIssued(CdCurrentPressure(CD_P_TRANSPORT,faction),(unsigned)ship_n);
                g_d12_owned_ever = 1;
                if (cw_d12 && isfinite(clock_state.age)) {
                    for (int k = 0; k < 2; ++k) {
                        if (g_d12_cargo_slot_until[faction][k] <= 0.0) {
                            unsigned prior=g_d12_cargo_slot_troops[faction][1-k];
                            if (dz && !explicit_rows && !native_variety && faction!=g_native_faction &&
                                g_d12_cargo_ratio_expired[faction] && g_d12_cargo_ratio_seen[faction]==prior &&
                                prior>0 && prior<=6 && g_d12_cargo_slot_until[faction][1-k]>clock_state.age)
                                dz->expired_peer_slot=(uint8_t)(2-k);
                            g_d12_cargo_slot_until[faction][k] = clock_state.age + CHAOS_D12_CARGO_WINDOW_TTL_S;
                            g_d12_cargo_slot_troops[faction][k] = (unsigned)ship_n;
                            break;
                        }
                    }
                }
                g_d12_cargo_ratio_seen[faction] = g_d12_cargo_troops[faction];
                g_d12_cargo_ratio_until[faction] = isfinite(clock_state.age) ? (clock_state.age + r_ttl) : r_ttl;
                g_d12_cargo_ratio_expired[faction] = 0u;
            }

            if (pending_inflight_cnt > 0u) {
                double inflight_now = ChaosEnemyCache64NowAge();
                for (unsigned pi = 0u; pi < pending_inflight_cnt; ++pi) {
                    ChaosEnemyCache64RecordInflight(pending_inflight[pi], inflight_now);
                }
                if (max_eff_occ > g_enemy_cache64.peak_occupied) {
                    g_enemy_cache64.peak_occupied = max_eff_occ;
                }
            }
            g_tls_transport_init.active = 1;
            CallSpawnTransport(gbase, (void*)em, 0u, roles, (uint32_t)ship_n, drop_pt, spacing,
                               drop_pt, lz_target, ship_hash);
            int initialized = g_tls_transport_init.curated_count;
            const int hook_patched = g_tls_transport_init.patched;
            int cargo_ready = hook_patched;
            uint32_t tls_ship_eid = g_tls_transport_init.spawned_ship_eid;
            int retired = !ChaosStreamCurrent(launch_epoch);
            g_tls_transport_init = previous_init;
            if (!ChaosRestoreDirector(gbase,director,scoped_mask,scoped_roster,
                                      orig_dir_faction,orig_dir_roster) || retired) return 0;
            if (book)
                hf->log(self, "CHAOS_D12_CARGO_DEBT: faction=%d ships=%u troops=%u per_faction_ships_limit=2 release=%s ratio_ttl_s=%.0f",
                        faction, g_d12_cargo_calls[faction], g_d12_cargo_troops[faction],
                        cw_d12 ? "window_60s" : "never_uncorrelated_birth_or_timeout", r_ttl);
            if (!ChaosStreamCurrent(launch_epoch)) return 0;

            if (faction != g_native_faction) {
                if (FixTransportCargoSlot(gbase, faction, cargo_faction, prev_pass_active,
                                          tls_ship_eid ? tls_ship_eid : g_pending.ship_entity, idxs, ship_n)) {
                    cargo_ready = 1;
                }
            } else if (!native_variety) {
                cargo_ready = 1;
            }
            if (cargo_ready) cargo_patched_any = 1;
            if (dz && !dz->ship_bound) {
                uint32_t bound_eid = tls_ship_eid ? tls_ship_eid : (ships_dispatched == 0 ? g_pending.ship_entity : 0u);
                if (bound_eid != 0u && bound_eid != UINT32_MAX) {
                    dz->ship_eid = bound_eid;
                    dz->ship_bound = 1u;
                }
            }

            if(dz)ChaosJournalAdd('T',dz->faction,dz->ship_eid,0,dz->id,ship_n,dz->ship_bound);
            g_delivery_stats.via_transport += (uint32_t)ship_n;
            /* A failed passenger init can leave a patched ship with no troops. */
            uintptr_t cargo = 0;
            if (variety_seats && initialized > 0 && hook_patched)
                cargo = ChaosTransportCargoSlot(gbase, faction, prev_pass_active, dz->ship_eid, NULL, NULL, NULL);
            uint32_t mounted = cargo ? ReadU32(cargo+4u,0u) : 0u;
            if (mounted > (uint32_t)ship_n) mounted = 0;
            for (int k=0; k<(int)mounted && k<initialized && m_cursor+k<variety_seats; ++k) {
                if (idxs[k]!=mountable_rows[m_cursor+k] ||
                    ReadU32(cargo+8u+4u*k,UINT32_MAX)!=kCuratedRows[faction][idxs[k]]) continue;
                if (mounted_variety) *mounted_variety |= (uint16_t)(1u << idxs[k]);
                ++variety_mounted;
            }
            total_mounted_dispatched += ship_n;
            m_cursor += ship_n;
            ++ships_dispatched;
        }

        /* A mixed six previously stopped before opening a zone. A late
         * refusal must not turn it into a second draw at a different source. */
        if (!ships_dispatched && fit_warp_seats==6 && exact_manifest) return 0;
        if (ships_dispatched > 0) {
            if(!g_host_opts.loaded_from_file){
                while(m_cursor<mountable_cnt && escort_cnt<4*ships_dispatched)
                    escort_rows[escort_cnt++]=overflow_rows[m_cursor++];
            }else if(escort_cnt>ships_dispatched*6-total_mounted_dispatched)
                escort_cnt=ships_dispatched*6-total_mounted_dispatched;
            if (escort_cnt > ships_dispatched*4) escort_cnt=ships_dispatched*4;

            int queued_escort = 0;
            if (ships_dispatched==1 && opened_dz[0] && opened_dz[0]->expired_peer_slot)
                opened_dz[0]->original_escort_after=g_ground_sequence;
            if (escort_cnt > 0 && opened_dz[0] != NULL) {
                if (ships_dispatched >= 2 && opened_dz[1] != NULL && (escort_cnt >= 2 || (g_host_opts.loaded_from_file && opened_dz[0]->expected_passengers==6))) {
                    int half = escort_cnt / 2;
                    queued_escort += ChaosEnqueueSpecificDiegeticJobs(
                        faction, escort_rows, half, 0x3Cu,
                        opened_dz[0]->lz_pos, lz_target,
                        (uint8_t)(is_wave_timer ? 1u : 0u), native_variety,
                        CHAOS_DELIVERY_DROPZONE_ESCORT, 0u,
                        opened_dz[0]->id, opened_dz[0]->touchdown_age);
                    queued_escort += ChaosEnqueueSpecificDiegeticJobs(
                        faction, escort_rows + half, escort_cnt - half, 0x3Cu,
                        opened_dz[1]->lz_pos, lz_target,
                        (uint8_t)(is_wave_timer ? 1u : 0u), native_variety,
                        CHAOS_DELIVERY_DROPZONE_ESCORT, 0u,
                        opened_dz[1]->id, opened_dz[1]->touchdown_age);
                } else {
                    queued_escort += ChaosEnqueueSpecificDiegeticJobs(
                        faction, escort_rows, escort_cnt, 0x3Cu,
                        opened_dz[0]->lz_pos, lz_target,
                        (uint8_t)(is_wave_timer ? 1u : 0u), native_variety,
                        CHAOS_DELIVERY_DROPZONE_ESCORT, 0u,
                        opened_dz[0]->id, opened_dz[0]->touchdown_age);
                }
            }

            if (ships_dispatched==1 && queued_escort>0 && opened_dz[0] && opened_dz[0]->expired_peer_slot)
                opened_dz[0]->original_escort_through=g_ground_sequence;
            g_pending.cargo_patched = cargo_patched_any;
            memcpy(g_last_wave_anchor, lz_anchor, 12);
            g_has_last_wave_anchor = 1;
            if (faction != g_native_faction) g_last_foreign_faction = faction;
            if (isfinite(clock_state.age)) {
                g_last_chaos_transport_age = clock_state.age;
                g_last_faction_transport_age[faction] = clock_state.age;
                g_last_faction_diegetic_age[faction] = clock_state.age;
            }
            ++g_wave_seq;
            g_shared_dirty = 1;
            PublishSharedState(1);
            hf->log(self, "CHAOS_WAVE_DISPATCH: event=%s mode=transport ship=%016llx ships=%d q=%u count=%d queued=%d cargo_patched=%d anchor=(%.1f,%.1f,%.1f)",
                    chaos_names[faction], (unsigned long long)ship_hash, ships_dispatched, q_transports,
                    total_mounted_dispatched, queued_escort, g_pending.cargo_patched,
                    lz_anchor[0], lz_anchor[1], lz_anchor[2]);
            return (native_variety ? variety_mounted : total_mounted_dispatched) + queued_escort;
        }
    }

warp_fallback:
    if (fit_warp_seats && (g_native_faction!=CHAOS_BOTS ||
        !ChaosSpareEscortScope(gbase,faction,fit_epoch))) return 0;
    /* ---- Transport Busy / Cooldown Fallbacks (ZERO Visible Bare-Ground Pop-Ins!) ---- */
    /* 1. For small native variety or escort top-ups (<= 6), attach to an already-descending pre-touchdown drop zone! */
    int partial_fit = 0;
    if (peek_sq <= 6 || (allow_anchor_adjust && d12_scope && !is_wave_timer)) {
        for (unsigned i = 0u; i < CHAOS_MAX_DROP_ZONES; ++i) {
            ChaosActiveDropZone* dz = &g_drop_zones[i];
            if (!dz->id || !dz->ship_bound || dz->cancelled || (int)dz->faction != faction) continue;
            if (isfinite(clock_state.age) && clock_state.age + 0.35 >= dz->touchdown_age) continue;
            if (!EntityAlive(dz->ship_eid, NULL)) continue;
            if (!allow_anchor_adjust && in_anchor) {
                float ddx = dz->lz_pos[0] - in_anchor[0];
                float ddy = dz->lz_pos[1] - in_anchor[1];
                if (ddx * ddx + ddy * ddy > 95.0f * 95.0f) continue;
            }
            int remaining = ChaosRemainingEscortSeats(dz->id);
            int top_up = peek_sq > 4 ? 4 : peek_sq;
            if (remaining < top_up) {
                if (remaining > 0) partial_fit = 1;
                continue;
            }

            int admitted = (!native_variety && d12_scope) ? D12RatioAdmission(gbase, faction, top_up) : top_up;
            if (admitted <= 0) return 0;
            int picked_rows[32] = {0};
            int picked_cnt = explicit_rows ? admitted : ChaosPickPlatoonRows(faction, diff, admitted, picked_rows);
            if (explicit_rows) {
                for (int k = 0; k < admitted && k < 32; ++k) picked_rows[k] = explicit_rows[k];
            }
            int queued = ChaosEnqueueSpecificDiegeticJobs(
                faction, picked_rows, picked_cnt, 0x3Cu,
                dz->lz_pos, dz->target_pos,
                (uint8_t)(is_wave_timer ? 1u : 0u), native_variety,
                CHAOS_DELIVERY_DROPZONE_ESCORT, 0u,
                dz->id, dz->touchdown_age);
            if (queued > 0) {
                if (isfinite(clock_state.age)) g_last_faction_diegetic_age[faction] = clock_state.age;
                if (faction != g_native_faction) g_last_foreign_faction = faction;
                return queued;
            }
        }
    }

    if (g_floor_dispatch) return 0; /* Relief uses only carriers, escorts and breach portals. */

    /* 2. Tier 2: Living Bot Fabricator Apron / Squid Parked Warp Ship or Warp Gateway (75..260 m, min_all >= 65 m) */
    if (living_pos && living_players > 0) {
        float apron[3] = {0.0f, 0.0f, 0.0f};
        float apron_target[3] = {0.0f, 0.0f, 0.0f};
        uint32_t outpost_eid = 0u;
        uint64_t outpost_res = 0ULL;
        const float* near_hint = (!allow_anchor_adjust && !is_wave_timer && in_anchor) ? in_anchor : NULL;
        if (FindLiveOutpostApronAnchor(gbase, faction, living_pos, living_players,
                                       near_hint, 90.0f, apron, apron_target,
                                       &outpost_eid, &outpost_res)) {
            int admitted = (!native_variety && d12_scope) ? D12RatioAdmission(gbase, faction, peek_sq) : peek_sq;
            if (admitted > 0 && D12OwnedScope(gbase)) {
                int groom = D12OwnedGlobalRoom(gbase, director, faction);
                if (admitted > groom) admitted = groom;
            }
            if (admitted <= 0) return 0;
            /* One active manifest per door. Overlapping waves otherwise
             * interleave two identical 1.5 s schedules at the same source. */
            for(unsigned q=0;q<g_spawn_queue.count;++q)
                if(g_spawn_queue.jobs[(g_spawn_queue.head+q)%UK_SPAWN_QUEUE_CAP].outpost_eid==outpost_eid)
                    return 0;
            if (admitted>8) admitted=8;
            int picked_rows[32] = {0};
            const int factory_surge = native_bot_fallback && surge_epoch && g_host_opts.loaded_from_file &&
                (g_host_opts.chaos_intensity == CD_CHAOS_CLONE_WARS ||
                 g_host_opts.theater_preset == CD_THEATER_CLONE_WARS);
            int picked_cnt = explicit_rows ? admitted :
                             factory_surge ? ChaosPickBotFactoryRows(admitted,picked_rows) :
                             ChaosPickPlatoonRows(faction, diff, admitted, picked_rows);
            if (factory_surge && (!picked_cnt || !D12OwnedScope(gbase) || surge_epoch != g_mission_epoch)) return 0;
            if (explicit_rows) {
                for (int k = 0; k < admitted && k < 32; ++k) picked_rows[k] = explicit_rows[k];
            }
            int queued = ChaosEnqueueSpecificDiegeticJobs(
                faction, picked_rows, picked_cnt, 0x3Cu,
                apron, apron_target,
                (uint8_t)(is_wave_timer ? 1u : 0u), native_variety,
                CHAOS_DELIVERY_OUTPOST, 0u, outpost_eid, 0.0);
            if (queued > 0) {
                if (isfinite(clock_state.age)) g_last_faction_diegetic_age[faction] = clock_state.age;
                if (faction != g_native_faction) g_last_foreign_faction = faction;
                ++g_wave_seq;
                g_shared_dirty = 1;
                PublishSharedState(1);
                hf->log(self, "CHAOS_OUTPOST_DISPATCH: faction=%s outpost=%u resource=%016llx count=%d apron=(%.1f,%.1f,%.1f)",
                        chaos_faction_names[faction], outpost_eid, (unsigned long long)outpost_res,
                        queued, apron[0], apron[1], apron[2]);
                return queued;
            }
        }

    }

    if (partial_fit && escort_surge_epoch)
        return ChaosFillSpareEscort(gbase,director,faction,peek_sq,escort_surge_epoch);

    /* No source yet. Keep the deficit for the next physical delivery. */
    ChaosScheduleWaveRetry(&clock_state, is_wave_timer, faction);
    return 0;
}

static int ChaosDispatchDiegeticPlatoonCore(uintptr_t gbase, uintptr_t director,
                                            int faction, int diff, int requested_count,
                                            const int* explicit_rows, uint8_t native_variety,
                                            const float (*living_pos)[3], const uint32_t* avatars,
                                            int living_players,
                                            const float in_anchor[3], const float in_target[3],
                                            int allow_anchor_adjust, int is_wave_timer)
{
    return ChaosDispatchDiegeticPlatoonFrom(gbase,director,faction,diff,requested_count,
        explicit_rows,native_variety,living_pos,avatars,living_players,
        in_anchor,in_target,allow_anchor_adjust,is_wave_timer,NULL,NULL);
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((unused))
#endif
static int ChaosDispatchDiegeticPlatoon(uintptr_t gbase, uintptr_t director,
                                        int faction, int diff, int count,
                                        const float anchor[3], const float player_pos[3],
                                        int allow_anchor_adjust)
{
    return ChaosDispatchDiegeticPlatoonCore(gbase, director, faction, diff, count,
                                            NULL, 0u, NULL, NULL, 0,
                                            anchor, player_pos, allow_anchor_adjust, 0);
}

static void DispatchChaosWave(uintptr_t gbase, uintptr_t director, int faction, int diff,
                              int squad_count, const float anchor[3], const float player_pos[3])
{
    int sq = squad_count > 0 ? squad_count : config.squad_size;
    if (sq < 1) sq = 1;
    if (sq > 32) sq = 32;
    (void)ChaosDispatchDiegeticPlatoonCore(gbase, director, faction, diff, sq,
                                           NULL, 0u, NULL, NULL, 0,
                                           anchor, player_pos, 0, 1);
}

static void ServicePendingWave(uintptr_t gbase, uintptr_t director, float dt)
{
    (void)gbase;
    (void)director;
    if (!g_pending.active) return;
    g_pending.elapsed += (double)dt;
    if (g_pending.unloaded_count >= g_pending.squad_size || g_pending.elapsed >= g_pending.timeout) {
        ChaosRetirePendingWave();
    }
}

/* ---- 250ms Host/Solo Mutual Hostility Perception Pass (Bulk Read + Epoch Cache + Direct RW Store) ------------ */

#define CHAOS_PERC_HT_CAP  8192u
#define CHAOS_BULK_CHUNK   4096u

typedef struct ChaosFacMaskEntry {
    uint32_t epoch;
    uint32_t entity;
    uint32_t mask;
} ChaosFacMaskEntry;

typedef struct ChaosPercCacheEntry {
    uint32_t entity;
    uint32_t applied_ignore;
    uint32_t all_enemy_masks;
    uint32_t player_mask;
    uint32_t mission_epoch;
} ChaosPercCacheEntry;

static ChaosFacMaskEntry s_fac_mask_ht[CHAOS_PERC_HT_CAP];
static uint32_t s_fac_mask_epoch = 1u;
static ChaosPercCacheEntry s_perc_cache_ht[CHAOS_PERC_HT_CAP];
static uint32_t s_perc_pass_seq = 0u;
static uintptr_t s_bulk_desc_ptrs[CHAOS_BULK_CHUNK];
static uint32_t s_bulk_fac_masks[CHAOS_BULK_CHUNK];

static inline int ChaosReadDescFast(uintptr_t desc, uint64_t* res_out, uint32_t* eid_out, uint8_t* flags_out)
{
    if (!PtrValid(desc)) return 0;
    if (g_em_snap.valid && desc >= g_em_snap.desc_base && desc + UK_EM_DESCRIPTOR_STRIDE <= g_em_snap.desc_end) {
        const uint8_t* p = g_em_snap.raw + (size_t)(desc - g_em_snap.desc_base);
        uint64_t r = 0;
        memcpy(&r, p + 0u, 8);
        if (r != 0ULL) {
            *res_out = r;
            if (eid_out) memcpy(eid_out, p + 8u, 4);
            if (flags_out) *flags_out = p[0x14u];
            return 1;
        }
    }
    uint8_t raw[24];
    if (!ReadMem(desc, raw, sizeof raw)) return 0;
    memcpy(res_out, raw + 0u, 8);
    if (eid_out) memcpy(eid_out, raw + 8u, 4);
    if (flags_out) *flags_out = raw[0x14u];
    return 1;
}

static inline void ChaosFacHtInsert(uint32_t epoch, uint32_t entity, uint32_t mask)
{
    if (!entity || entity == 0xFFFFFFFFu || !mask) return;
    uint32_t m = CHAOS_PERC_HT_CAP - 1u;
    uint32_t h = (entity * 0x9E3779B1u);
    h ^= h >> 16;
    for (uint32_t p = 0; p < CHAOS_PERC_HT_CAP; p++) {
        ChaosFacMaskEntry* e = &s_fac_mask_ht[(h + p) & m];
        if (e->epoch != epoch || e->entity == entity) {
            e->epoch = epoch;
            e->entity = entity;
            e->mask = mask;
            return;
        }
    }
}

static inline uint32_t ChaosFacHtFind(uint32_t epoch, uint32_t entity)
{
    if (!entity || entity == 0xFFFFFFFFu) return 0u;
    uint32_t m = CHAOS_PERC_HT_CAP - 1u;
    uint32_t h = (entity * 0x9E3779B1u);
    h ^= h >> 16;
    for (uint32_t p = 0; p < CHAOS_PERC_HT_CAP; p++) {
        const ChaosFacMaskEntry* e = &s_fac_mask_ht[(h + p) & m];
        if (e->epoch != epoch) return 0u;
        if (e->entity == entity) return e->mask;
    }
    return 0u;
}

static void UpdatePerceptionHostility(uintptr_t gbase)
{
    uintptr_t fac_mgr = 0, perc_mgr = 0;
    uintptr_t fac_descs = 0, fac_masks = 0, perc_descs = 0, perc_recs = 0;
    uint32_t fac_count = 0, perc_count = 0;

    if (!ReadPtr(gbase + CHAOS_FACTIONS_RVA, &fac_mgr) ||
        !ReadPtr(gbase + CHAOS_PERCEPTION_RVA, &perc_mgr))
        return;

    if (!ReadMem(fac_mgr + 0x12040u, &fac_count, 4) || fac_count == 0 || fac_count > 65536u ||
        !ReadPtr(fac_mgr + 0x12068u, &fac_descs) || !ReadPtr(fac_mgr + 0x12078u, &fac_masks))
        return;

    if (!ReadMem(perc_mgr + 0x20u, &perc_count, 4) || perc_count > 65536u)
        return;
    if (perc_count == 0u) {
        g_last_active_perceivers = 0u;
        if (g_em_snap.valid) {
            g_em_snap.perc_ai_slots = 0u;
            g_em_snap.walking_ai_slots = g_em_snap.em_walking_ai_slots;
        }
        return;
    }
    if (
        !ReadPtr(perc_mgr + 0x48u, &perc_descs) || !ReadPtr(perc_mgr + 0x50u, &perc_recs))
        return;

    uint32_t epoch = ++s_fac_mask_epoch;
    if (epoch == 0u) {
        memset(s_fac_mask_ht, 0, sizeof s_fac_mask_ht);
        epoch = ++s_fac_mask_epoch;
    }

    /* Never write BHV_FACTIONS: bulk-scan read-only to discover live faction bitmasks & populate O(1) entity->mask map. */
    uint32_t player_mask = 0;
    uint32_t observed_masks[CHAOS_FACTIONS] = {0, 0, 0};

    for (uint32_t base = 0; base < fac_count; base += CHAOS_BULK_CHUNK) {
        uint32_t chunk = (fac_count - base < CHAOS_BULK_CHUNK) ? (fac_count - base) : CHAOS_BULK_CHUNK;
        if (!ReadMem(fac_descs + (uintptr_t)base * 8u, s_bulk_desc_ptrs, (size_t)chunk * sizeof(uintptr_t)) ||
            !ReadMem(fac_masks + (uintptr_t)base * 4u, s_bulk_fac_masks, (size_t)chunk * sizeof(uint32_t))) {
            return;
        }
        for (uint32_t k = 0; k < chunk; k++) {
            uint32_t mask = s_bulk_fac_masks[k];
            uintptr_t desc = s_bulk_desc_ptrs[k];
            if (!mask || !PtrValid(desc)) continue;
            uint64_t resource = 0;
            uint32_t entity = 0;
            if (!ChaosReadDescFast(desc, &resource, &entity, NULL)) continue;
            ChaosFacHtInsert(epoch, entity, mask);
            if (resource == CHAOS_ENTITY_AVATAR) {
                player_mask |= mask;
                continue;
            }
            int fam = ChaosEnemyFamilyEx(resource);
            if (fam >= 0 && !ChaosIsTransportResource(resource)) observed_masks[fam] |= mask;
        }
    }

    uint32_t all_enemy_masks = observed_masks[0] | observed_masks[1] | observed_masks[2];

    uint32_t pass_seq = ++s_perc_pass_seq;
    int force_recheck = ((pass_seq & 15u) == 1u);
#ifdef CHAOS_UNIT_TEST
    force_recheck = 1;
#endif

    unsigned narrowed_now = 0, enemy_perceivers = 0, active_ai_perceivers = 0;
    for (uint32_t base = 0; base < perc_count; base += CHAOS_BULK_CHUNK) {
        uint32_t chunk = (perc_count - base < CHAOS_BULK_CHUNK) ? (perc_count - base) : CHAOS_BULK_CHUNK;
        if (!ReadMem(perc_descs + (uintptr_t)base * 8u, s_bulk_desc_ptrs, (size_t)chunk * sizeof(uintptr_t))) {
            return; /* Do not publish a partial census as a drop in AI pressure. */
        }
        for (uint32_t k = 0; k < chunk; k++) {
            uintptr_t desc = s_bulk_desc_ptrs[k];
            if (!PtrValid(desc)) continue;
            uint64_t resource = 0;
            uint32_t entity = 0;
            uint8_t desc_flags = 0, active = 0;
            if (!ChaosReadDescFast(desc, &resource, &entity, &desc_flags)) return;
            if (!resource || !entity || entity == 0xFFFFFFFFu || (desc_flags & 2u))
                continue;
            if (!ChaosIsProvenNonWalkingResource(resource)) {
                ++active_ai_perceivers;
            }

            int fam = ChaosEnemyFamilyEx(resource);
            if (fam < 0 || ChaosIsTransportResource(resource)) continue;

            uint32_t own_mask = ChaosFacHtFind(epoch, entity);
            if (own_mask == 0u) {
                uint32_t fidx = 0;
                if (!HashFindU32(fac_mgr + 0x12050u, entity, &fidx) || fidx >= fac_count ||
                    !ReadMem(fac_masks + (uintptr_t)fidx * 4u, &own_mask, 4))
                    continue;
            }
            if (own_mask == 0u || (own_mask & player_mask) != 0u) continue;

            uint32_t cslot = ((entity * 0x9E3779B1u) >> 16) & (CHAOS_PERC_HT_CAP - 1u);
            ChaosPercCacheEntry* ce = &s_perc_cache_ht[cslot];
            if (!force_recheck &&
                ce->entity == entity &&
                ce->mission_epoch == g_mission_epoch &&
                ce->all_enemy_masks == all_enemy_masks &&
                ce->player_mask == player_mask) {
                ++enemy_perceivers;
                continue;
            }

            uint32_t idx = base + k;
            uintptr_t rec_addr = perc_recs + (uintptr_t)idx * CHAOS_PERCEPTION_STRIDE;
            uint8_t tail_bytes[9]; /* +0x13E8..+0x13F0 (ignore_mask at +0, active at +8) */
            if (!ReadMem(rec_addr + 0x13E8u, tail_bytes, sizeof tail_bytes)) continue;
            active = tail_bytes[8];
            if (!active) continue;

            uint32_t cur_ignore = 0;
            memcpy(&cur_ignore, tail_bytes, 4);
            ++enemy_perceivers;

            uint32_t next_ignore = ChaosNarrowIgnoreMask(cur_ignore, own_mask, all_enemy_masks, player_mask);
            if (next_ignore != cur_ignore) {
                if (ChaosWriteDataU32(rec_addr + 0x13E8u, next_ignore)) {
                    ++narrowed_now;
                    cur_ignore = next_ignore;
                }
            }
            ce->entity = entity;
            ce->applied_ignore = cur_ignore;
            ce->all_enemy_masks = all_enemy_masks;
            ce->player_mask = player_mask;
            ce->mission_epoch = g_mission_epoch;
        }
    }

    g_last_active_perceivers = (active_ai_perceivers <= 4096u) ? active_ai_perceivers : 4096u;
    if (g_em_snap.valid) {
        g_em_snap.perc_ai_slots = g_last_active_perceivers;
        g_em_snap.walking_ai_slots = g_last_active_perceivers > g_em_snap.em_walking_ai_slots
            ? g_last_active_perceivers : g_em_snap.em_walking_ai_slots;
    }

    if (memcmp(observed_masks, g_last_faction_masks, sizeof observed_masks) != 0 ||
        player_mask != g_last_player_mask || narrowed_now > 0) {
        memcpy(g_last_faction_masks, observed_masks, sizeof observed_masks);
        g_last_player_mask = player_mask;
        g_perception_narrowed_total += narrowed_now;
        hf->log(self, "CHAOS_PERCEPTION: player_mask=0x%x bots=0x%x squids=0x%x bugs=0x%x perceivers=%u narrowed_now=%u narrowed_total=%u",
                player_mask, observed_masks[CHAOS_BOTS], observed_masks[CHAOS_SQUIDS], observed_masks[CHAOS_BUGS],
                enemy_perceivers, narrowed_now, g_perception_narrowed_total);
    }
}

/* ---- Level 12 â€” ULTRAKILL & Full Clone Wars Theater Runtime ---------------------------------------------------- */

static int ChaosLiveMissionDifficulty(uintptr_t gbase)
{
    if (!hf || !hf->read || !gbase) return 0;
    return cd_read_live_mission_difficulty(hf->read, gbase);
}

static int ChaosIsUltrakillActiveInMission(uintptr_t gbase)
{
    int live_diff = ChaosLiveMissionDifficulty(gbase);
    return cd_host_options_active_for_difficulty(&g_host_opts, live_diff);
}

static const char* ChaosD12DisplayName(void)
{
    if (g_host_opts.chaos_intensity == CD_CHAOS_ULTRAKILL ||
        (g_host_opts.theater_preset == CD_THEATER_LEVEL12_ULTRAKILL &&
         g_host_opts.chaos_intensity != CD_CHAOS_CLONE_WARS)) {
        return "ULTRAKILL";
    }
    return (InterlockedCompareExchange(&g_empire_mode_active, 0, 0) != 0)
           ? "STORMTROOPER"
           : "CLONE WARS";
}

static const char* UltrakillTextDetour(uint32_t id, void* a, void* b, void* c)
{
    if (id == D12_NUM_TEXT_ID) {
        return "12";
    }
    if (id == D12_NAME_TEXT_ID) {
        return ChaosD12DisplayName();
    }
    if (g_d12_slot.state != 1 && g_ultrakill.d12_applied && id != 0u) {
        if (id == g_ultrakill.d11_num_text_id && Host()) {
            return "12";
        }
        if (id == g_ultrakill.d11_name_text_id && Host()) {
            return (cd_effective_chaos_intensity(&g_host_opts) == CD_CHAOS_CLONE_WARS)
                   ? ChaosD12DisplayName()
                   : "ULTRAKILL";
        }
    }
    return g_ultrakill.orig_text ? g_ultrakill.orig_text(id, a, b, c) : "";
}

static void UltrakillTryInstallTextHook(const char* where)
{
    if (!hf || !self || hf->size < offsetof(HfApi, hook_ex) + sizeof(hf->hook_ex) || !hf->hook_ex) return;
    if (InterlockedCompareExchange(&g_ultrakill.text_hook_state, 0, 0) != 0) return;

    size_t gsize = 0;
    uintptr_t gbase = GameBase(&gsize);
    if (!gbase || gsize <= UK_ENGINE_API_RVA + 8u) return;

    uintptr_t api_ptr = 0, table_ptr = 0, text_fn = 0;
    if (!ReadPtr(gbase + UK_ENGINE_API_RVA, &api_ptr) ||
        !ReadPtr(api_ptr + UK_ENGINE_API_TABLE_OFF, &table_ptr) ||
        !ReadPtr(table_ptr + UK_ENGINE_TEXT_SLOT_OFF, &text_fn))
        return;

    if (InterlockedCompareExchange(&g_ultrakill.text_hook_state, 1, 0) != 0) return;
    uint8_t probe[4];
    if (!ReadMem(text_fn, probe, sizeof probe)) {
        InterlockedExchange(&g_ultrakill.text_hook_state, 0);
        return;
    }
    if (hf->hook_ex(self, text_fn, (void*)UltrakillTextDetour, (void**)&g_ultrakill.orig_text, 20) != 0) {
        InterlockedExchange(&g_ultrakill.text_hook_state, -1);
        hf->log(self, "CHAOS_ULTRAKILL_TEXT: hook_ex failed at 0x%llx (%s)", (unsigned long long)text_fn, where);
        return;
    }
    InterlockedExchange(&g_ultrakill.text_hook_state, 2);
    hf->log(self, "CHAOS_ULTRAKILL_TEXT: hooked engine text vtable at 0x%llx (%s)", (unsigned long long)text_fn, where);
}

static float g_d12_sync_poll = 0.0f;
static SRWLOCK g_d12_sync_lock = SRWLOCK_INIT;

static void ChaosSyncD12UnlockItemLocked(int force_reg_read)
{
    if (!hf || !self) return;
    if (hf->size >= offsetof(HfApi, logs_folder) + sizeof(hf->logs_folder) &&
        hf->logs_folder != NULL) {
        const char* ldir = hf->logs_folder(self);
        if (ldir && ldir[0]) {
            int rc = D12SyncUnlockItemInFolder(&g_d12_slot, ldir, force_reg_read);
            if (rc == 2) {
                hf->log(self, "CHAOS_D12_ITEM: synced mixId=%u copyOf=%u level=12 in %s\\registered-items.json",
                        (unsigned)D12_UNLOCK_ITEM_ID, (unsigned)D12_SUPER_HELLDIVE_ITEM, ldir);
            }
        }
    }
}

static void ChaosPostLoadEntitiesSync(void)
{
    if (!hf || !self) return;
    if (hf->size >= offsetof(HfApi, logs_folder) + sizeof(hf->logs_folder) &&
        hf->logs_folder != NULL) {
        const char* ldir = hf->logs_folder(self);
        AcquireSRWLockShared(&g_d12_sync_lock);
        int unchanged = (ldir && ldir[0]) ? D12IsUnlockItemStatUnchanged(&g_d12_slot, ldir) : 1;
        ReleaseSRWLockShared(&g_d12_sync_lock);
        if (unchanged) return;
    }
    AcquireSRWLockExclusive(&g_d12_sync_lock);
    ChaosSyncD12UnlockItemLocked(0);
    ReleaseSRWLockExclusive(&g_d12_sync_lock);
}

static void ChaosEnsureD12SlotAndItemEx(int force_reg_read)
{
    if (!hf || !self) return;
    AcquireSRWLockExclusive(&g_d12_sync_lock);
    ChaosSyncD12UnlockItemLocked(force_reg_read);
    size_t gsize = 0;
    uintptr_t gbase = GameBase(&gsize);
    if (gbase) {
        if (g_d12_slot.state == 0) {
            (void)D12TryInstallNativeSlot(&g_d12_slot, hf, self, gbase, gsize, &g_host_opts);
        } else if (g_d12_slot.state == 1 && !g_d12_slot.online_cap_raised) {
            if (D12TrySyncOnlineCap(&g_d12_slot, hf, gbase)) {
                hf->log(self, "CHAOS_D12_CAP: raised online max_difficulty override to 12");
            }
        }
    }
    ReleaseSRWLockExclusive(&g_d12_sync_lock);
}

static void ChaosEnsureD12SlotAndItem(void)
{
    ChaosEnsureD12SlotAndItemEx(0);
}

static void UltrakillCloseDirectorRow(HfDifficultySettings* row)
{
    for (int f = 0; f < 3; ++f) {
        row->patrol_cap[f] = 0u;
        row->patrol_interval[f] = 9999.0f;
    }
    row->encounter_points = 0.0f;
    row->spawner_cooldown = 9999.0f;
    uint32_t zero_reinf = 0u;
    memcpy((uint8_t*)row + UK_DIFF_REINFORCE_CAP_OFF, &zero_reinf, sizeof zero_reinf);
}

static void UltrakillSyncDifficulty12(void)
{
    if (!hf || hf->size < offsetof(HfApi, difficulty_row) + sizeof(hf->difficulty_row) || !hf->difficulty_row) return;
    HfDifficultySettings* row = (HfDifficultySettings*)hf->difficulty_row(11u);
    if (!row || row->level != 11u) return;

    if (!g_ultrakill.d11_snapshot_valid) {
        memcpy(g_ultrakill.d11_baseline, row, sizeof(HfDifficultySettings));
        g_ultrakill.d11_name_text_id = row->name_text;
        g_ultrakill.d11_num_text_id = row->description_text;
        g_ultrakill.d11_snapshot_valid = 1;
    }

    /* Both row builders restore normal patrol settings, even on an unchanged reload. */
    if (g_ultrakill.director_valve_closed && (!Host() || g_host_opts.chaos_intensity == CD_CHAOS_OFF))
        g_ultrakill.director_valve_closed = 0;
    if (g_d12_slot.state == 1 && g_d12_slot.row12 != NULL) {
        if (g_ultrakill.d12_applied) {
            memcpy(row, g_ultrakill.d11_baseline, sizeof(HfDifficultySettings));
            g_ultrakill.d12_applied = 0;
        }
        D12PopulateRow12(&g_d12_slot, &g_host_opts);
        if (g_ultrakill.director_valve_closed) UltrakillCloseDirectorRow(g_d12_slot.row12);
        return;
    }

    int force_all_diffs = Host() &&
                          (g_host_opts.theater_preset == CD_THEATER_LEVEL12_ULTRAKILL ||
                           g_host_opts.chaos_intensity == CD_CHAOS_ULTRAKILL);
    if (force_all_diffs) {
        UltrakillApplyDifficultyRow12(row, g_ultrakill.d11_baseline, &g_host_opts);
        if (g_ultrakill.director_valve_closed) UltrakillCloseDirectorRow(row);
        if (!g_ultrakill.d12_applied) {
            g_ultrakill.d12_applied = 1;
            hf->log(self,
                    "CHAOS_ULTRAKILL_D12: armed=1 preset=%s encounter=%.0f guard=%.0f spawner_cd=%.2fs patrol_cap=%u radius=%.3f (%.1fm)",
                    cd_theater_preset_name(g_host_opts.theater_preset),
                    (double)row->encounter_points, (double)row->guardforce_points,
                    (double)row->spawner_cooldown, row->patrol_cap[0],
                    (double)row->map_radius[0], (double)(row->map_radius[0] * 1024.0f));
        }
    } else if (g_ultrakill.d12_applied) {
        memcpy(row, g_ultrakill.d11_baseline, sizeof(HfDifficultySettings));
        g_ultrakill.d12_applied = 0;
        g_ultrakill.director_valve_closed = 0;
        hf->log(self, "CHAOS_ULTRAKILL_D12: armed=0 restored baseline Difficulty 11 settings");
    }
}

typedef int (*ChaosSetMaxVoicesFn)(unsigned short voices);
typedef bool (*ChaosAudioInitializedFn)(void);
static int ChaosApplyWwiseVoiceLimit(ChaosSetMaxVoicesFn set_limit, ChaosAudioInitializedFn is_init)
{
    if (g_ultrakill.voices_raised) return 1;
    if (!set_limit || !is_init) return -1;
    if (!is_init()) return 0;
    int result=set_limit((unsigned short)UK_WWISE_VOICES);
    if (result==1) g_ultrakill.voices_raised=1;
    return result==1 ? 1 : -2;
}

static volatile LONG g_sensor_bad_nodes;
static volatile LONG g_tree_query_rejected;
/* Process commit is not an estimate of mod memory. Correlate it with
 * owned references once per minute and on world / drain transitions,
 * without walking the engine heap or allocating a sample history. */
static int ChaosMemorySample(uint64_t now,unsigned game)
{
    static uint64_t next;
    static unsigned prior=UINT32_MAX,epoch,draining;
    if (!hf || !hf->log || !self) return 0;
    if (game==prior && epoch==g_mission_epoch && draining==g_ship_release_retries && now<next) return 0;
    prior=game;
    epoch=g_mission_epoch;
    draining=g_ship_release_retries;
    next=now+60000;
    PROCESS_MEMORY_COUNTERS_EX counters={0};
    counters.cb=sizeof counters;
    if (!GetProcessMemoryInfo(GetCurrentProcess(),(PROCESS_MEMORY_COUNTERS*)&counters,sizeof counters)) return 0;
    hf->log(self,"CHAOS_MEMORY: state=%u epoch=%u process_private_mib=%llu peak_commit_mib=%llu owned_packages=%u draining=%u alias_debt=%u queued=%u",
            game,epoch,(unsigned long long)(counters.PrivateUsage>>20),
            (unsigned long long)(counters.PeakPagefileUsage>>20),g_chaos_owned_pkg_count,draining,
            CdAliasOutstanding(&g_owned_alias),g_spawn_queue.count);
    return 1;
}

/* Diagnostics only. The existing observation and rejection paths deliver
 * independent samples. Never join a producer and consumer by counter value.
 * Worker callbacks update one fixed counter per malformed sample only.
 * Only the game thread owns the windows and emits aggregate diagnostics. */
typedef struct QaRayWindow {
    uint64_t previous_ms, last_line_ms, hot_ms;
    uint32_t previous[10], totals[10];
    unsigned epoch, state, active, started, armed, lines;
} QaRayWindow;
static volatile LONG qa_ray_bins[8];
static QaRayWindow qa_ray_window;
static void QaRayObserve(unsigned invalid, int consumer)
{
    unsigned bucket=invalid==0x7fu?0u:invalid==7u?1u:invalid==64u?2u:3u;
    if(invalid) InterlockedIncrement(&qa_ray_bins[(consumer?4u:0u)+bucket]);
}
static void QaRaySample(uint64_t now, unsigned epoch, unsigned game)
{
    QaRayWindow* q=&qa_ray_window;
    if(q->lines>=3600u || !hf || !hf->log || !self)return;
    int transition=q->started && (epoch!=q->epoch || game!=q->state);
    if(q->started && !transition && now>=q->previous_ms && now-q->previous_ms<1000u)return;
    uint32_t d[10];unsigned any=0;
    for(unsigned i=0;i<10;++i){
        volatile LONG* addr=i<8?&qa_ray_bins[i]:i==8?&g_sensor_bad_nodes:&g_tree_query_rejected;
        uint32_t n=(uint32_t)InterlockedCompareExchange(addr,0,0);
        d[i]=n-q->previous[i];q->previous[i]=n;q->totals[i]+=d[i];
        any|=d[i];
    }
    uint64_t span=q->started && now>=q->previous_ms?now-q->previous_ms:0;
    unsigned hot=(d[0]||d[4]);
    if(hot)q->hot_ms=now;
    if(!hot && q->armed && now>=q->hot_ms && now-q->hot_ms>180000u)q->armed=0;
    unsigned emit=any || (transition && q->armed) || q->active ||
        (q->armed && now>=q->last_line_ms && now-q->last_line_ms>=15000u);
    if(emit){
        ++q->lines;
        hf->log(self,"CHAOS_RAY_WINDOW: n=%u ms=%llu span=%llu epoch=%u/%u state=%u/%u edge=%s enqueue=%u,%u,%u,%u reject=%u,%u,%u,%u all7f=%u,%u sensor=%u tree=%u stop=%u",
            q->lines,(unsigned long long)now,(unsigned long long)span,q->epoch,epoch,q->state,game,
            !q->started?"initial":transition?"transition":hot?(q->active?"active":"begin"):q->active?"quiet":"sample",
            d[0],d[1],d[2],d[3],d[4],d[5],d[6],d[7],q->totals[0],q->totals[4],d[8],d[9],q->lines>=3600u);
        q->last_line_ms=now;
    }
    q->armed|=hot;q->active=hot;q->started=1;
    q->epoch=epoch;q->state=game;q->previous_ms=now;
}

#ifndef CHAOS_UNIT_TEST
static UkRayEnqueueFn g_ray_enqueue_original;
static uintptr_t g_ray_game_base;
static size_t g_ray_game_size;
static uintptr_t g_ray_exe_base;
static size_t g_ray_exe_size;
static volatile LONG g_ray_rejected, g_ray_invalid_enqueues;
static HfFn_UnitNodeWorldPosition g_sensor_position_original;
static HfFn_UnitAlive g_sensor_unit_alive;
static HfFn_UnitNumSceneGraphItems g_sensor_node_count;
static volatile LONG g_sensor_unique_logged;
static volatile LONG s_sensor_seen_units[UK_SENSOR_SEEN_SLOTS];
static UkTreeQueryFn g_tree_query_original;
static volatile LONG g_tree_query_observed;

static void TraceTreeCaller(LONG rejected)
{
    void* frames[12];
    USHORT n = CaptureStackBackTrace(0, 12, frames, NULL);
    for (USHORT i = 0; i < n; ++i) {
        uintptr_t at = (uintptr_t)frames[i], rva = at;
        const char* module = "unknown";
        if (at >= g_ray_exe_base && at-g_ray_exe_base < g_ray_exe_size) {
            module = "exe"; rva = at-g_ray_exe_base;
        } else if (at >= g_ray_game_base && at-g_ray_game_base < g_ray_game_size) {
            module = "game"; rva = at-g_ray_game_base;
        }
        hf->log(self, "CHAOS_TREE_CALLER: rejected=%ld frame=%u module=%s rva=0x%llx",
            rejected, (unsigned)i, module, (unsigned long long)rva);
    }
}

static void CheckedTreeQuery(void* shape, void* a2, const void* query,
    void* a4, void* a5, void* collector)
{
    unsigned invalid = UkTreeQueryInvalid(query);
    if (!g_tree_query_observed && InterlockedCompareExchange(&g_tree_query_observed, 1, 0) == 0) {
        hf->log(self, "CHAOS_TREE_QUERY: observed=1 initial_invalid=0x%x", invalid);
        TraceTreeCaller(0); /* First entry, not an invalid-query rejection. */
    }
    if (invalid) {
        LONG count = InterlockedIncrement(&g_tree_query_rejected);
        if (count <= 8 || (count > 0 && !(count & (count-1)))) {
            uint32_t bits[12] = {0};
            if (query) memcpy(bits, (const uint8_t*)query+0x30, sizeof bits);
            hf->log(self, "CHAOS_TREE_QUERY: rejected=%ld mask=0x%x shape=%p query=%p origin=%08x,%08x,%08x direction=%08x,%08x,%08x inverse=%08x,%08x,%08x",
                count, invalid, shape, query, bits[0], bits[1], bits[2],
                bits[4], bits[5], bits[6], bits[8], bits[9], bits[10]);
            if (count <= 8) TraceTreeCaller(count);
        }
        return;
    }
    g_tree_query_original(shape, a2, query, a4, a5, collector);
}

static const float* CheckedSensorPosition(uint32_t unit, int32_t node)
{
    uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    if (caller == g_ray_game_base + 0x7e5695u) {
        int alive = g_sensor_unit_alive(unit) != 0;
        uint32_t count = alive ? g_sensor_node_count(unit) : 0;
        if (!alive || node < 0 || (uint32_t)node >= count) {
            LONG observed = InterlockedIncrement(&g_sensor_bad_nodes);
            if (UkSensorShouldLogUnit(s_sensor_seen_units, &g_sensor_unique_logged, unit)) {
                uint64_t resource = 0;
                uint32_t entity = 0;
                /* A cached match is re-read before reporting its current owner. */
                if (g_em_snap.valid) for (uint32_t i = 0; i < g_em_snap.em_cap; ++i) {
                    uint32_t candidate = 0;
                    memcpy(&candidate, g_em_snap.raw+i*24u+12u, 4);
                    if (candidate != unit) continue;
                    uint8_t current[24];
                    if (hf->read(g_em_snap.desc_base+i*24u, current, sizeof current)) break;
                    memcpy(&candidate, current+12, 4);
                    if (candidate == unit) {
                        memcpy(&resource, current, 8);
                        memcpy(&entity, current+8, 4);
                    }
                    break;
                }
                hf->log(self, "CHAOS_SENSOR_NODE: corrected=%ld unit=%u node=%d count=%u alive=%d entity=%u resource=%016llx action=%s",
                        observed, unit, node, count, alive, entity, (unsigned long long)resource,
                        alive && count ? "root" : "unavailable");
            }
        }
        return UkSensorPositionChecked(g_sensor_position_original, unit, node, alive, count);
    }
    return g_sensor_position_original(unit, node);
}

static uint32_t CheckedRaycast(uint32_t world, const float* origin, const float* direction,
    float length, uint32_t filter, void* hits, uint32_t capacity)
{
    unsigned invalid = UkRayInvalid(origin, direction, length);
    if (invalid) {
        QaRayObserve(invalid,1);
        LONG count = InterlockedIncrement(&g_ray_rejected);
        if (count <= 8 || (count > 0 && !(count & (count-1)))) {
            uintptr_t caller = (uintptr_t)__builtin_return_address(0);
            const char* module = "unknown";
            uintptr_t rva = caller;
            if (caller >= g_ray_game_base && caller-g_ray_game_base < g_ray_game_size) {
                module = "game"; rva = caller-g_ray_game_base;
            } else if (caller >= g_ray_exe_base && caller-g_ray_exe_base < g_ray_exe_size) {
                module = "exe"; rva = caller-g_ray_exe_base;
            }
            uint32_t bits[7] = {0};
            if (origin) memcpy(bits, origin, 12);
            if (direction) memcpy(bits+3, direction, 12);
            memcpy(bits+6, &length, 4);
            hf->log(self, "CHAOS_RAY_QUERY: rejected=%ld invalid=0x%x world=%u filter=%u capacity=%u",
                    count, invalid, world, filter, capacity);
            hf->log(self, "CHAOS_RAY_CALLER: rejected=%ld module=%s rva=0x%llx origin=%08x,%08x,%08x direction=%08x,%08x,%08x length=%08x",
                    count, module, (unsigned long long)rva,
                    bits[0], bits[1], bits[2], bits[3], bits[4], bits[5], bits[6]);
        }
    }
    return UkRaycastChecked(g_ray_original, world, origin, direction, length, filter, hits, capacity);
}

static uint32_t ObserveRayEnqueue(void* queue, uint32_t world, const float* origin,
    const float* direction, float length, uint32_t filter, uint32_t capacity, void* hits)
{
    unsigned invalid = UkRayInvalid(origin, direction, length);
    if (invalid) {
        uintptr_t caller = (uintptr_t)__builtin_return_address(0);
        QaRayObserve(invalid,0);
        LONG count = InterlockedIncrement(&g_ray_invalid_enqueues);
        if (count <= 8 || (count > 0 && !(count & (count-1))))
            hf->log(self, "CHAOS_RAY_PRODUCER: invalid=%ld mask=0x%x caller_game_rva=0x%llx world=%u filter=%u capacity=%u",
                    count, invalid, (unsigned long long)(caller >= g_ray_game_base &&
                    caller-g_ray_game_base < g_ray_game_size ? caller-g_ray_game_base : 0), world, filter, capacity);
    }
    /* Keep the native query handle and lifecycle; the physics boundary rejects invalid rays. */
    return g_ray_enqueue_original(queue, world, origin, direction, length, filter, capacity, hits);
}

static void InstallRayQueryGuard(void)
{
    size_t es = 0, gs = 0;
    uintptr_t eb = ExeBase(&es), gb = GameBase(&gs);
    if (g_ray_original || !hf || !hf->hook) return;
    if (!UkRayCodePinned(eb, es, UK_RAYCAST_RVA, kUkRaycastPin, sizeof kUkRaycastPin, hf->read_code) ||
        !UkRayCodePinned(gb, gs, UK_RAY_ENQUEUE_RVA, kUkRayEnqueuePin, sizeof kUkRayEnqueuePin, hf->read_code)) {
        hf->log(self, "CHAOS_RAY_QUERY: installed=0 reason=code_pin");
        return;
    }
    g_ray_game_base = gb;
    g_ray_game_size = gs;
    g_ray_exe_base = eb;
    g_ray_exe_size = es;
    if (UkNetworkListFunctionPinned(eb, es, UK_TREE_QUERY_RVA, kUkTreeQueryPin, sizeof kUkTreeQueryPin, hf->read_code)) {
        int tree_result = hf->hook(self, eb+UK_TREE_QUERY_RVA, (void*)CheckedTreeQuery, (void**)&g_tree_query_original);
        hf->log(self, "CHAOS_TREE_QUERY: installed=%d result=%d", tree_result == 0, tree_result);
    } else {
        hf->log(self, "CHAOS_TREE_QUERY: installed=0 reason=code_pin");
    }
    int result = hf->hook(self, eb+UK_RAYCAST_RVA, (void*)CheckedRaycast, (void**)&g_ray_original);
    hf->log(self, "CHAOS_RAY_QUERY: installed=%d result=%d", result == 0, result);
    if (result != 0) return;
    result = hf->hook(self, gb+UK_RAY_ENQUEUE_RVA, (void*)ObserveRayEnqueue, (void**)&g_ray_enqueue_original);
    hf->log(self, "CHAOS_RAY_PRODUCER: installed=%d result=%d", result == 0, result);
    /* The installed runtime predates the SDK's names for these functions.
     * Verify each complete implementation before using the SDK's raw hook. */
    if (!UkRayCodePinned(eb, es, UK_SENSORPOSITION_RVA, kUkSensorPositionPin, sizeof kUkSensorPositionPin, hf->read_code) ||
        !UkRayCodePinned(eb, es, UK_UNITALIVE_RVA, kUkUnitAlivePin, sizeof kUkUnitAlivePin, hf->read_code) ||
        !UkRayCodePinned(eb, es, UK_UNITNODECOUNT_RVA, kUkUnitNodeCountPin, sizeof kUkUnitNodeCountPin, hf->read_code)) {
        hf->log(self, "CHAOS_SENSOR_NODE: installed=0 reason=code_pin");
        return;
    }
    g_sensor_unit_alive = (HfFn_UnitAlive)(eb+UK_UNITALIVE_RVA);
    g_sensor_node_count = (HfFn_UnitNumSceneGraphItems)(eb+UK_UNITNODECOUNT_RVA);
    result = hf->hook(self, eb+UK_SENSORPOSITION_RVA, (void*)CheckedSensorPosition, (void**)&g_sensor_position_original);
    hf->log(self, "CHAOS_SENSOR_NODE: installed=%d result=%d", result == 0, result);
}

static UkNetworkReadFn g_network_read_original;
static volatile LONG g_network_empty_states;
#endif

#if !defined(CHAOS_UNIT_TEST) || defined(CHAOS_LIST_FIXTURE)
typedef uintptr_t (*UkNetworkListLifecycleFn)(void*);
static UkNetworkListLifecycleFn g_network_list_ctor, g_network_list_dtor;
typedef uintptr_t (*UkNetworkListAppendFn)(void*, uint32_t);
static UkNetworkListAppendFn g_network_list_append;
static HfFn_SpawnEntityAddComponents g_network_list_components;
static int g_network_list_ready;

/* Keep provenance with our own allocation. Never inspect a prefix of a
 * table obtained from a queue. An equal capacity does not convey ownership. */
typedef struct NetworkListOwner {
    struct NetworkListOwner* next;
    void* queue;
    uint64_t entries[UK_NETWORK_LIST_MAP_SLOTS];
} NetworkListOwner;
static SRWLOCK g_network_owner_lock = SRWLOCK_INIT;
static NetworkListOwner* g_network_owners;

/* Only called with the owner lock held. No callback or allocation under it. */
static NetworkListOwner** NetworkOwnerLink(void* queue)
{
    NetworkListOwner** link = &g_network_owners;
    while (*link && (*link)->queue != queue) link = &(*link)->next;
    return link;
}

static int PublishNetworkList(void* queue, NetworkListOwner* fresh, int adopt)
{
    NetworkListOwner* discard = fresh;
    int ok = 1;
    AcquireSRWLockExclusive(&g_network_owner_lock);
    NetworkListOwner** link = NetworkOwnerLink(queue);
    NetworkListOwner* prior = *link;
    /* Registration inside the original constructor can already have
     * adopted this queue. Preserve its populated map in that case. */
    if (!prior || !UkNetworkListMatches(queue, prior->entries)) {
        if (adopt) ok = UkNetworkListAdopt(queue, fresh->entries);
        else UkNetworkListInitialize(queue, fresh->entries);
        if (ok) {
            fresh->queue = queue;
            fresh->next = prior ? prior->next : NULL;
            *link = fresh;
            discard = prior;
        }
    }
    ReleaseSRWLockExclusive(&g_network_owner_lock);
    if (discard) HeapFree(GetProcessHeap(), 0, discard);
    return ok;
}

static int EnsureNetworkList(void* queue, const char* path)
{
    if (!queue || !g_network_list_ready) return 1;
    uint32_t slots = 0;
    memcpy(&slots, (uint8_t*)queue+UK_NETWORK_LIST_MAP+8, 4);
    if (slots == 0) return 1; /* native non-networked component pass */
    if (slots != UK_NETWORK_LIST_MAP_SLOTS) {
        NetworkListOwner* fresh = HeapAlloc(GetProcessHeap(), HEAP_GENERATE_EXCEPTIONS, sizeof *fresh);
        uint32_t count = 0;
        memcpy(&count, (uint8_t*)queue+0x18, 4);
        if (!PublishNetworkList(queue, fresh, 1)) {
            hf->log(self, "CHAOS_NETWORK_LIST: registration_refused=1 count=%u map_slots=%u", count, slots);
            return 0;
        }
        hf->log(self, "CHAOS_NETWORK_LIST: initialized=1 path=%s prior_count=%u queue=0x%llx capacity=4096 map_slots=8192",
                path, count, (unsigned long long)(uintptr_t)queue);
    }
    return 1;
}

static uintptr_t RegisterNetworkEntity(void* queue, uint32_t network_id)
{
    if (!EnsureNetworkList(queue, "registration")) return 0;
    return g_network_list_append(queue, network_id);
}

static void AddNetworkComponents(void* components, uint8_t* record, const uint8_t* info, void* ids)
{
    /* This documented SDK callback contains the active inlined network-register
     * block at 5816A6. The ids argument is precisely EntityManager+8. */
    if (!EnsureNetworkList(ids, "component_spawn")) return;
    g_network_list_components(components, record, info, ids);
}

static uintptr_t InitializeNetworkList(void* queue)
{
    if (!g_network_list_ready) return g_network_list_ctor(queue);
    /* Fail with the allocator's normal exception on OOM; never run with an
     * overlapping fallback map after the layout has been changed. */
    NetworkListOwner* fresh = HeapAlloc(GetProcessHeap(), HEAP_GENERATE_EXCEPTIONS, sizeof *fresh);
    uintptr_t result = g_network_list_ctor(queue);
    PublishNetworkList(queue, fresh, 0);
    hf->log(self, "CHAOS_NETWORK_LIST: initialized=1 queue=0x%llx capacity=4096 map_slots=8192",
            (unsigned long long)(uintptr_t)queue);
    return result;
}

static uintptr_t DestroyNetworkList(void* queue)
{
    if (!queue || !g_network_list_ready) return g_network_list_dtor(queue);
    /* The publication record identifies our allocation even if the queue
     * has already switched maps or reset its slot count. Detach once so a
     * nested destroy can forward without releasing this allocation twice. */
    NetworkListOwner* claimed = NULL;
    AcquireSRWLockExclusive(&g_network_owner_lock);
    NetworkListOwner** link = NetworkOwnerLink(queue);
    if (*link) {
        claimed = *link;
        *link = claimed->next;
    }
    ReleaseSRWLockExclusive(&g_network_owner_lock);
    uintptr_t result = g_network_list_dtor(queue);
    if (claimed) {
        AcquireSRWLockExclusive(&g_network_owner_lock);
        if (!*NetworkOwnerLink(queue)) UkNetworkListRetire(queue, claimed->entries);
        ReleaseSRWLockExclusive(&g_network_owner_lock);
        HeapFree(GetProcessHeap(), 0, claimed);
    }
    return result;
}

#endif
static volatile LONG g_game_thread_id;
static uint32_t g_owned_alias_destroy_retired;
#ifndef CHAOS_UNIT_TEST
static void InstallNetworkListLayout(void)
{
    size_t size = 0;
    uintptr_t base = GameBase(&size), em = 0;
    if (g_network_list_ready || !hf || !hf->hook || !hf->unhook) return;
    if (!base || !ReadMem(base+0x346BF98u, &em, sizeof em) || em ||
        !UkNetworkListFunctionPinned(base, size, UK_NETWORK_LIST_CTOR, kUkNetworkListCtorPin, sizeof kUkNetworkListCtorPin, hf->read_code) ||
        !UkNetworkListFunctionPinned(base, size, UK_NETWORK_LIST_APPEND, kUkNetworkListAppendPin, sizeof kUkNetworkListAppendPin, hf->read_code) ||
        !UkNetworkListFunctionPinned(base, size, UK_NETWORK_LIST_COMPONENTS, kUkNetworkListComponentsPin, sizeof kUkNetworkListComponentsPin, hf->read_code) ||
        !UkNetworkListFunctionPinned(base, size, UK_NETWORK_LIST_DTOR, kUkNetworkListDtorPin, sizeof kUkNetworkListDtorPin, hf->read_code)) {
        hf->log(self, "CHAOS_NETWORK_LIST: installed=0 reason=late_or_code_pin");
        return;
    }
    int result = UkNetworkListPatch(base, size, hf->read_code, hf->write);
    if (result != 1) {
        hf->log(self, "CHAOS_NETWORK_LIST: installed=0 patch_result=%d", result);
        return;
    }
    int dtor = hf->hook(self, base+UK_NETWORK_LIST_DTOR, (void*)DestroyNetworkList, (void**)&g_network_list_dtor);
    int ctor = dtor == 0 ? hf->hook(self, base+UK_NETWORK_LIST_CTOR, (void*)InitializeNetworkList, (void**)&g_network_list_ctor) : -1;
    int append = ctor == 0 ? hf->hook(self, base+UK_NETWORK_LIST_APPEND, (void*)RegisterNetworkEntity, (void**)&g_network_list_append) : -1;
    int components = append == 0 ? hf->hook(self, base+UK_NETWORK_LIST_COMPONENTS, (void*)AddNetworkComponents, (void**)&g_network_list_components) : -1;
    if (dtor != 0 || ctor != 0 || append != 0 || components != 0) {
        int unhook_append = append == 0 ? hf->unhook(self, base+UK_NETWORK_LIST_APPEND) : 0;
        int unhook_ctor = ctor == 0 ? hf->unhook(self, base+UK_NETWORK_LIST_CTOR) : 0;
        int unhook = dtor == 0 ? hf->unhook(self, base+UK_NETWORK_LIST_DTOR) : 0;
        int rollback = UkNetworkListRestore(base, UK_NETWORK_LIST_SITES, hf->read, hf->write);
        hf->log(self, "CHAOS_NETWORK_LIST: installed=0 ctor=%d dtor=%d append=%d components=%d unhook=%d/%d/%d rollback=%d", ctor, dtor, append, components, unhook_append, unhook_ctor, unhook, rollback);
        return;
    }
    g_network_list_ready = 1;
    hf->log(self, "CHAOS_NETWORK_LIST: installed=1 references=%u capacity=4096 map_slots=8192", (unsigned)UK_NETWORK_LIST_SITES);
}

static uint8_t ReadNetworkState(void* source, uint32_t network_id, UkNetworkState* state)
{
    uint8_t result = g_network_read_original(source, network_id, state);
    uint8_t checked = UkNetworkStateResult(result, state);
    if (result != checked) {
        LONG count = InterlockedIncrement(&g_network_empty_states);
        if (count <= 8 || (count > 0 && !(count & (count - 1)))) {
            uintptr_t vtable = 0;
            ReadPtr((uintptr_t)source, &vtable);
            hf->log(self, "CHAOS_NETWORK_STATE: unavailable_payload=%ld network_id=%u source=0x%llx vtable=0x%llx type=%u map_count=%u map_capacity=%u",
                    count, network_id, (unsigned long long)(uintptr_t)source,
                    (unsigned long long)vtable, state ? state->type : 0,
                    ReadU32((uintptr_t)source + 0x658u, 0), ReadU32((uintptr_t)source + 0x65Cu, 0));
        }
    }
    return checked;
}

static void InstallNetworkStateGuard(void)
{
    size_t size = 0;
    uintptr_t base = ExeBase(&size);
    if (g_network_read_original || !hf || !hf->hook) return;
    if (!UkNetworkReadPinned(base, size, hf->read_code)) {
        hf->log(self, "CHAOS_NETWORK_STATE: installed=0 reason=code_pin");
        return;
    }
    int result = hf->hook(self, base + UK_NETWORK_READ_RVA, (void*)ReadNetworkState,
                          (void**)&g_network_read_original);
    hf->log(self, "CHAOS_NETWORK_STATE: installed=%d result=%d", result == 0, result);
}

static void UltrakillTryEnlargePhysicsPools(void)
{
    if (g_ultrakill.pools_status != 0 || !hf || !hf->read || !hf->write) return;
    size_t gsize = 0;
    uintptr_t gbase = GameBase(&gsize);
    if (!gbase) return;
    int rc = UltrakillPatchPoolsWithOps(gbase, gsize, hf->read, hf->write);
    if (rc == 1) {
        g_ultrakill.pools_status = 1;
        hf->log(self,
                "CHAOS_ULTRAKILL_POOLS: enlarged=1 ragdolls=2048 ragdoll_actors=65536 motions=131072 bodies=524288 static=524288 dynamic=131072 keyframed=32768");
    } else if (rc == 0) {
        g_ultrakill.pools_status = -1;
        hf->log(self, "CHAOS_ULTRAKILL_POOLS: enlarged=0 reason=physics_setup_already_ran");
    } else {
        g_ultrakill.pools_status = -1;
        hf->log(self, "CHAOS_ULTRAKILL_POOLS: enlarged=0 reason=pin_or_write_failure_rollback_status=%d", rc);
    }
}

static void UltrakillRaiseWwiseVoices(void)
{
    if (g_ultrakill.voices_raised) return;
    HMODULE wwise = GetModuleHandleW(L"wwise_pluginw64_release.dll");
    ChaosSetMaxVoicesFn set_limit = wwise
        ? (ChaosSetMaxVoicesFn)(void*)GetProcAddress(wwise, "?SetMaxNumVoicesLimit@SoundEngine@AK@@YA?AW4AKRESULT@@G@Z")
        : NULL;
    ChaosAudioInitializedFn is_init = wwise
        ? (ChaosAudioInitializedFn)(void*)GetProcAddress(wwise, "?IsInitialized@SoundEngine@AK@@YA_NXZ")
        : NULL;
    int ak_res = ChaosApplyWwiseVoiceLimit(set_limit,is_init);
    if (ak_res == 1) {
        hf->log(self, "CHAOS_ULTRAKILL_AUDIO: wwise_max_voices=%u (default=140)", (unsigned)UK_WWISE_VOICES);
    } else {
        hf->log(self,"CHAOS_ULTRAKILL_AUDIO: applied=0 reason=%s retry=next_entities_ready",
            ak_res==-1?"export_unavailable":ak_res==0?"sound_engine_not_initialized":"set_limit_rejected");
    }
}

static int ReadyPhase(void);
static HfFn_ConsumeDamageEvent g_kc_consume_damage_orig;
static HfFn_KillDispatch g_kc_kill_dispatch_orig;
static HfFn_RequestExplosion g_kc_request_explosion_orig;
static int g_kc_hooks_installed;

static uint64_t ChaosConsumeDamageDetour(void* system, uint8_t* event, uint64_t r8, uint64_t r9, uint64_t s5, uint64_t s6)
{
    if (event != NULL && ReadyPhase() && Host() && hf && self) {
        uint64_t creditor = 0ULL;
        memcpy(&creditor, event + 0x18u, 8);
        if (creditor != 0ULL) {
            uint32_t target = 0u, kind = 0u, element = 0u, dnet = 0x7FFFu, onet = 0x7FFFu;
            memcpy(&target, event + 0x00u, 4);
            memcpy(&kind, event + 0x04u, 4);
            memcpy(&element, event + 0x08u, 4);
            memcpy(&dnet, event + 0x10u, 4);
            memcpy(&onet, event + 0x14u, 4);
            uint32_t deid = (dnet != 0x7FFFu && dnet != UINT32_MAX && hf->entity_of_network)
                            ? hf->entity_of_network(self, dnet) : 0u;
            uint32_t oeid = (onet != 0x7FFFu && onet != UINT32_MAX && hf->entity_of_network)
                            ? hf->entity_of_network(self, onet) : 0u;
            if (CdKcShouldStripDamage(&g_kill_credit_guard, hf, self, target, kind, element,
                                      deid, oeid, creditor, ChaosUnoccupiedAtteEntity(),
                                      clock_state.age, ChaosIsEnemyOrAliasResource)) {
                uint64_t zero = 0ULL;
                memcpy(event + 0x18u, &zero, 8);
                uint32_t n = g_kill_credit_guard.stripped_damage;
                if (n <= 8u || (n & (n - 1u)) == 0u) {
                    hf->log(self, "CHAOS_KILL_CREDIT_GUARD: stage=damage action=strip target=%u dealer=%u owner=%u kind=%u element=%u count=%u",
                            target, deid, oeid, kind, element, n);
                }
            }
        }
    }
    return g_kc_consume_damage_orig(system, event, r8, r9, s5, s6);
}

static uint64_t ChaosKillDispatchDetour(void* context, uint64_t creditor, uint32_t victim, uint32_t dealer,
                                        uint32_t kind, uint32_t element, uint64_t s7, uint64_t s8)
{
    if (creditor != 0ULL && ReadyPhase() && Host() && hf && self) {
        if (CdKcShouldStripKill(&g_kill_credit_guard, hf, self, victim, dealer, kind, element,
                                creditor, ChaosUnoccupiedAtteEntity(), clock_state.age,
                                ChaosIsEnemyOrAliasResource)) {
            creditor = 0ULL;
            uint32_t n = g_kill_credit_guard.stripped_kills;
            if (n <= 16u || (n & (n - 1u)) == 0u) {
                hf->log(self, "CHAOS_KILL_CREDIT_GUARD: stage=kill action=strip victim=%u dealer=%u kind=%u element=%u stripped=%u preserved=%u",
                        victim, dealer, kind, element, n, g_kill_credit_guard.preserved_kills);
            }
        } else {
            uint32_t p = g_kill_credit_guard.preserved_kills;
            if (p <= 8u || (p & (p - 1u)) == 0u) {
                hf->log(self, "CHAOS_KILL_CREDIT_GUARD: stage=kill action=preserve victim=%u dealer=%u kind=%u element=%u stripped=%u preserved=%u",
                        victim, dealer, kind, element, g_kill_credit_guard.stripped_kills, p);
            }
        }
    }
    return g_kc_kill_dispatch_orig(context, creditor, victim, dealer, kind, element, s7, s8);
}

static uint64_t ChaosObserveExplosionDetour(void* queue, const float* position, uint32_t type, uint32_t source,
                                            uint32_t owner, uint64_t creditor, uint64_t a7, uint64_t a8,
                                            uint64_t a9, uint64_t a10, uint64_t a11, uint64_t a12,
                                            uint64_t a13, uint64_t a14, uint64_t a15)
{
    if (creditor != 0ULL && ReadyPhase() && Host() && hf && self) {
        CdKcObserveExplosion(&g_kill_credit_guard, hf, self, source, owner, creditor,
                             ChaosUnoccupiedAtteEntity(), clock_state.age, ChaosIsEnemyOrAliasResource);
    }
    return g_kc_request_explosion_orig(queue, position, type, source, owner, creditor,
                                       a7, a8, a9, a10, a11, a12, a13, a14, a15);
}

static void InstallKillCreditGuard(void)
{
    if (g_kc_hooks_installed || !hf || !self) return;
    int rc_dmg = hf_hook_ConsumeDamageEvent(self, ChaosConsumeDamageDetour, &g_kc_consume_damage_orig, 20);
    int rc_kill = hf_hook_KillDispatch(self, ChaosKillDispatchDetour, &g_kc_kill_dispatch_orig, 20);
    int rc_exp = hf_hook_RequestExplosion(self, ChaosObserveExplosionDetour, &g_kc_request_explosion_orig, 20);
    g_kc_hooks_installed = (rc_dmg == 0 && rc_kill == 0);
    hf->log(self, "CHAOS_KILL_CREDIT_GUARD: installed=%d damage_hook=%d kill_hook=%d explosion_hook=%d priority=20",
            g_kc_hooks_installed, rc_dmg, rc_kill, rc_exp);
}

static HfFn_StampIndexInsert g_mcg_stamp_insert_orig;
static HfFn_SpawnEntity g_mcg_spawn_entity_orig;
static int g_mcg_hooks_installed;

static uint32_t* ChaosStampIndexInsertDetour(void* index, float x0, float y0, float x1, float y1, uint64_t* slot)
{
    LONG ovf = 0L;
    uint32_t* res = CdMcgHandleStampInsert(&g_map_capacity_guard, g_mcg_stamp_insert_orig,
                                           index, x0, y0, x1, y1, slot, &ovf);
    if (ovf > 0L && hf && hf->log && self && (ovf <= 8L || (ovf & (ovf - 1L)) == 0L)) {
        hf->log(self, "CHAOS_STAMP_INDEX_GUARD: index_full=1 overflow_sink_used=%ld rect=(%.1f,%.1f,%.1f,%.1f)",
                (long)ovf, (double)x0, (double)y0, (double)x1, (double)y1);
    }
    return res;
}

static uint64_t ChaosSpawnEntityDetour(void* manager, uint32_t entity, uint64_t resource,
                                       const uint8_t* info, uint64_t s5, uint64_t s6)
{
    if (ReadyPhase() && hf && hf->read && self && manager != NULL) {
        uintptr_t gbase = GameBase(NULL);
        int post_landing = (hf->game_state && hf->game_state(self) == HF_STATE_MISSION && clock_state.age > 3.0);
        uint32_t used = 0u;
        int reason = CD_MCG_ALLOW;
        if (!CdMcgShouldAllowSpawn(&g_map_capacity_guard, (uintptr_t)manager, gbase, resource,
                                   post_landing, hf->read, &used, &reason)) {
            LONG n = (reason == CD_MCG_REFUSE_HARD_CAP)
                         ? g_map_capacity_guard.destr_hard_refused
                         : g_map_capacity_guard.destr_soft_refused;
            if (n <= 16L || (n & (n - 1L)) == 0L) {
                hf->log(self, "CHAOS_DESTRUCTIBLE_GUARD: action=%s used=%u cap=%u post_landing=%d resource=0x%016llX count=%ld",
                        reason == CD_MCG_REFUSE_HARD_CAP ? "refuse_hard" : "refuse_soft_reserve",
                        used, (unsigned)CD_MCG_DESTR_HARD_CAP, post_landing,
                        (unsigned long long)resource, (long)n);
            }
            return 0ULL;
        }
    }
    return g_mcg_spawn_entity_orig(manager, entity, resource, info, s5, s6);
}

static void InstallMapCapacityGuard(void)
{
    if (g_mcg_hooks_installed || !hf || !self) return;
    size_t gsize = 0;
    uintptr_t gbase = GameBase(&gsize);
    int pins_ok = (hf->read_code != NULL)
                      ? CdMcgProveDestructiblePins(&g_map_capacity_guard, gbase, gsize, hf->read_code)
                      : 0;
    int rc_stamp = hf_hook_StampIndexInsert(self, ChaosStampIndexInsertDetour, &g_mcg_stamp_insert_orig, 20);
    int rc_spawn = hf_hook_SpawnEntity(self, ChaosSpawnEntityDetour, &g_mcg_spawn_entity_orig, 20);
    g_mcg_hooks_installed = (rc_stamp == 0 && rc_spawn == 0);
    hf->log(self, "CHAOS_MAP_CAPACITY_GUARD: installed=%d destr_pins=%d stamp_hook=%d spawn_hook=%d town_border_defaulted=%d street_props_defaulted=%d preload_cap=%u hard_cap=%u priority=20",
            g_mcg_hooks_installed, pins_ok, rc_stamp, rc_spawn,
            g_map_capacity_guard.town_border_env_set, g_map_capacity_guard.street_props_env_set,
            (unsigned)CD_MCG_DESTR_PRELOAD_CAP, (unsigned)CD_MCG_DESTR_HARD_CAP);
}

static HfFn_LoadEntities g_d12_load_entities_orig;
static int g_d12_load_entities_hooked;

static void ChaosLoadEntitiesDetour(void* ent_state)
{
    g_d12_load_entities_orig(ent_state);
    if (ReadyPhase()) {
        ChaosPostLoadEntitiesSync();
    }
}

static void ChaosHandleOwnedAliasDestroy(HfFn_DestroyEntity orig, void* world, void* record, uint8_t forced);

static HfFn_DestroyEntity g_owned_alias_destroy_orig;
static int g_owned_alias_destroy_hooked;

static void ChaosDestroyEntityDetour(void* world, void* record, uint8_t forced)
{
    ChaosHandleOwnedAliasDestroy(g_owned_alias_destroy_orig, world, record, forced);
}

static void InstallOwnedAliasDestroyHook(void)
{
    if (g_owned_alias_destroy_hooked || !hf || !self) return;
    int rc = hf_hook_DestroyEntity(self, ChaosDestroyEntityDetour, &g_owned_alias_destroy_orig, 20);
    g_owned_alias_destroy_hooked = (rc == 0);
    hf->log(self, "CHAOS_OWNED_ALIAS_DESTROY_HOOK: installed=%d rc=%d priority=20",
            g_owned_alias_destroy_hooked, rc);
}

static void InstallD12EntityLoaderSyncHook(void)
{
    if (g_d12_load_entities_hooked || !hf || !self) return;
    int rc = hf_hook_LoadEntities(self, ChaosLoadEntitiesDetour, &g_d12_load_entities_orig, 1000);
    g_d12_load_entities_hooked = (rc == 0);
    hf->log(self, "CHAOS_D12_ITEM_HOOK: LoadEntities installed=%d rc=%d priority=1000",
            g_d12_load_entities_hooked, rc);
}
#endif

static void OnGameLoaded(HfMod* mod, HfEvent ev, void* user)
{
    (void)mod; (void)ev; (void)user;
#ifndef CHAOS_UNIT_TEST
    UltrakillTryEnlargePhysicsPools();
    size_t scratch_size = 0;
    uintptr_t scratch_base = ExeBase(&scratch_size);
    int scratch_result = UltrakillPatchScratchWithOps(scratch_base, scratch_size, hf->read, hf->write);
    hf->log(self, "CHAOS_CITY_SCRATCH: result=%d reserve_mib=512 commit=on_demand", scratch_result);
    ChaosInstallPassengerHooks(GameBase(NULL));
    ChaosInstallWoundPoolGuard(GameBase(NULL));
    InstallNetworkStateGuard();
    InstallRayQueryGuard();
    InstallNetworkListLayout();
    InstallKillCreditGuard();
    InstallMapCapacityGuard();
    InstallOwnedAliasDestroyHook();
    InstallD12EntityLoaderSyncHook();
#endif
    UltrakillTryInstallTextHook("HF_EVENT_GAME_LOADED");
    ChaosEnsureD12SlotAndItemEx(1);
}



static void OnEntitiesReady(HfMod* mod, HfEvent ev, void* user)
{
    (void)mod; (void)ev; (void)user;
#ifndef CHAOS_UNIT_TEST
    UltrakillRaiseWwiseVoices();
#endif
    if (!g_wound_pool_guard.installed) {
        ChaosInstallWoundPoolGuard(GameBase(NULL));
    }
    if (!g_passenger_hooks_ready) {
        ChaosInstallPassengerHooks(GameBase(NULL));
    }

    UltrakillTryInstallTextHook("HF_EVENT_ENTITIES_READY");
    ChaosEnsureD12SlotAndItemEx(1);
    UltrakillSyncDifficulty12();
}

static int FindTheaterRingAnchor(uintptr_t gbase, const float (*players)[3], int living,
                                 float min_r, float max_r, float out_anchor[3], float out_player[3])
{
    uintptr_t em = 0;
    if (living <= 0 || !ReadPtr(gbase + CHAOS_ENCOUNTER_RVA, &em)) return 0;
    int start_p = (int)(NextRand() % (uint32_t)living);
    float span = (max_r > min_r) ? (max_r - min_r) : 20.0f;
    float min_all = (min_r >= 90.0f) ? 68.0f : 42.0f;
    for (int attempt = 0; attempt < 14; attempt++) {
        int pi = (start_p + attempt) % living;
        float angle = (float)(NextRand() % 3600u) * (3.14159265f / 1800.0f);
        float radius = min_r + (float)(NextRand() % 1000u) * 0.001f * span;
        float seed[3] = {
            players[pi][0] + radius * cosf(angle),
            players[pi][1] + radius * sinf(angle),
            players[pi][2]
        };
        float candidate[3] = {0.0f, 0.0f, 0.0f};
        CallProjectAnchor(gbase, (void*)em, candidate, seed);
        if (!ChaosAnchorValidRange(candidate, players[pi], players, living,
                                   min_r - 6.0f, max_r + 12.0f, min_all, 42.0f))
            continue;
        memcpy(out_anchor, candidate, 12);
        memcpy(out_player, players[pi], 12);
        return 1;
    }
    return 0;
}

#ifdef CHAOS_UNIT_TEST
static int EnqueueTheaterPlatoonEx(int faction, int diff, int count, uint32_t flags,
                                   const float anchor[3], const float target[3], uint8_t is_wave_overflow)
{
    if (faction == CHAOS_BUGS && flags == 0x24u && !g_breach_enqueue) {
        const uint32_t epoch=g_mission_epoch;
        uintptr_t gb = GameBase(NULL);
        int attached = AttachToActiveChaosBugBreach(gb, diff, count, anchor, target, is_wave_overflow);
        if (!ChaosStreamCurrent(epoch) || g_breach_enqueue) return 0;
        if (attached > 0) return attached;
        return OpenChaosBugBreach(gb, diff, count, anchor, target, is_wave_overflow);
    }
    return ChaosQueueBreachPassengers(faction, diff, count, flags, anchor, target, is_wave_overflow, NULL);
}
#endif

static int ChaosQueueBreachPassengers(int faction, int diff, int count, uint32_t flags,
                                       const float anchor[3], const float target[3],
                                       uint8_t is_wave_overflow, const struct ChaosBugTicket* t)
{
    if (faction != CHAOS_BUGS || flags != 0x24u || !g_breach_enqueue) return 0;
    if (faction < 0 || faction >= CHAOS_FACTIONS || !g_rosters_loaded[faction] || count <= 0) return 0;
    int enqueued = 0;
    const ChaosBreachOwner claim = ChaosBreachCapture(g_breach_enqueue);
    if (!ChaosBreachQueueCurrent(&claim)) return 0;
    unsigned first=0;
    int roomy=0;
    unsigned available = ChaosPrivateAvailableRows(faction,diff,&roomy);
    if (!ChaosBreachQueueCurrent(&claim)) return 0;
    if (t && !ChaosSameBugOpening(t, &claim, 0)) return 0;
    if (!roomy || is_wave_overflow || count<CHAOS_DIEGETIC_MIN_BREACH_BATCH ||
        (t && t->roll!=g_prng_state)) t=NULL;
    int group = t ? 6 : ChaosDrawGroup(diff);
    for (int base = 0; base < count; base += group) {
        int batch = (count - base < group) ? (count - base) : group;
        uint32_t roles[6] = {0};
        int idxs[6] = {0};
        if (t) {
            int solo=0;
            if (!PickRoleArrayAndRowsEligible(faction,diff,batch,roles,idxs,1,1,0,NULL,0,NULL,&solo) ||
                !solo) return enqueued;
        } else if (available) {
            if (!PickRoleArrayAndRowsMasked(faction,diff,batch,roles,idxs,1,1,available,NULL)) return enqueued;
        } else if (!PickRoleArrayAndRows(faction,diff,batch,roles,idxs)) return enqueued;
        if (!ChaosBreachQueueCurrent(&claim)) return enqueued;
        if (t && !ChaosSameBugOpening(t, &claim, (unsigned)base)) return enqueued;
        /* No new callbacks with a portal held. Check the complete opening
         * and queue again after each draw. Never change stamped jobs. */
        if (t && base==6 && (!g_rosters[faction][t->slot].valid ||
            !g_rosters[faction][t->slot].row_addr ||
            g_rosters[faction][t->slot].entity_hash!=kCdAliasSpecs[t->slot*3+faction].base)) t=NULL;
        if (t && !base) {
            for (int j=0;j<batch;++j) first|=1u<<idxs[j];
        } else if (t && base==6 && !(first&(1u<<t->slot)) && D12CanReserve(CHAOS_BUGS)) {
            for (int j=0;j<batch;++j)
                if ((first&(1u<<idxs[j])) && (idxs[j]>=6)==(t->slot>=6)) {
                    idxs[j]=(int)t->slot;
                    break;
                }
        }
        for (int i = 0; i < batch; i++) {
            const ChaosRosterUnit* u = &g_rosters[faction][idxs[i]];
            if (!u->valid || !u->row_addr) continue;
            float angle = (float)(base + i) * (6.2831853f / (float)count);
            float rad = 1.5f + 0.66f * (float)((base+i)%6);
            ChaosSpawnJob job;
            memset(&job, 0, sizeof job);
            job.faction = (uint8_t)faction;
            job.row_slot = (uint8_t)idxs[i];
            job.is_wave_overflow = is_wave_overflow;
            job.flags = flags;
            job.pos[0] = anchor[0] + rad * cosf(angle);
            job.pos[1] = anchor[1] + rad * sinf(angle);
            job.pos[2] = anchor[2];
            memcpy(job.target, target, 12);
            {
                unsigned wave=(unsigned)((base+i)*3/count);
                job.breach_id=g_breach_enqueue->id;
                job.delivery_kind=CHAOS_DELIVERY_BREACH;
                ChaosStampPassenger(&job);
                if (g_breach_enqueue_min_not_before > 0.0) {
                    job.not_before=g_breach_enqueue_min_not_before+0.35*(double)((base+i)%3);
                } else {
                    job.not_before=g_breach_enqueue->opened+0.4+3.2*(double)wave;
                }
                job.delay_s=0.0f;
            }
            if (!ChaosSpawnQueuePush(&g_spawn_queue, &job)) return enqueued;
            ChaosPassengerRecord(&job,0);
            ++enqueued;
        }
    }
    return enqueued;
}



static int OwnedAliasLane(uintptr_t gbase,int faction)
{
    ChaosUpdateCoopSeenInMission(gbase);
    if(g_coop_seen_in_mission)return 0;
    if(faction<0 || faction>=3 || !g_owned_alias.enabled ||
       !g_normal_population_dispatch || hf->game_state(self)!=HF_STATE_MISSION ||
       g_host_opts.chaos_intensity!=CD_CHAOS_CLONE_WARS)return 0;
    HfSession session={0};session.role=UINT32_MAX;hf->session(self,&session);
    int diff=ChaosLiveMissionDifficulty(gbase);
    return session.role==HF_SESSION_SOLO && diff>=7 && diff<=11;
}
static uintptr_t OwnedAliasRowForJob(uintptr_t gbase,int faction,unsigned slot)
{
    const uint32_t epoch=g_mission_epoch;
    if (!ChaosStreamCurrent(epoch) || g_normal_migration_block || faction<0 || faction>=CHAOS_FACTIONS ||
        slot>=CHAOS_CURATED_PER_FACTION) return 0;
    const int normal=OwnedAliasLane(gbase,faction);
    if(!ChaosStreamCurrent(epoch) || (!normal && !D12OwnedScope(gbase)) || !ChaosStreamCurrent(epoch) ||
       g_owned_alias.blocked || g_owned_alias.ambiguous || !g_normal_ownership_known)return 0;
    unsigned index=slot*3u+(unsigned)faction;const CdAliasSpec* spec=&kCdAliasSpecs[index];
    if(!g_rosters_loaded[faction] || g_rosters[faction][slot].entity_hash!=spec->base ||
       !g_faction_resident[faction] || !PeersReadyForFaction(gbase,faction))return 0;
    uintptr_t descriptor=gbase+FactionRosterRva(faction),rows=0,found=0;uint32_t count=0;
    if (!ChaosStreamCurrent(epoch)) return 0;
    g_owned_alias.rows[index]=0;
    const uint64_t expected=g_owned_alias.resources[index];
    if (!CdAliasPublished(hf,self,expected,spec->base) || !ChaosStreamCurrent(epoch) ||
        g_owned_alias.resources[index]!=expected) return 0;
    if(!ReadPtr(descriptor,&rows) || !ReadMem(descriptor+8,&count,4) || !rows || !count || count>512)return 0;
    uint8_t current_base[128];
    if(spec->row>=count || !ReadMem(rows+(uintptr_t)spec->row*128u,current_base,sizeof current_base) || !CdAliasRowMatches(current_base,spec,0))return 0;
    uint32_t wanted_group=(uint32_t)(CdAliasHash(kCdAliasGroups[faction])>>32);unsigned matches=0;int collision=0;
    /* A lookup may retire this mission or rebuild the roster. Read the
     * borrowed package pair before the next lookup, then validate the
     * complete roster against the original descriptor after callbacks. */
    uint64_t ap[2]={0},bp[2]={0};
    if (!ChaosStreamCurrent(epoch)) return 0;
    const uint8_t* alias_pkgs=CallLookupEntityPkgs(gbase,expected);
    if (!ChaosStreamCurrent(epoch) || g_owned_alias.resources[index]!=expected || !alias_pkgs ||
        !ReadMem((uintptr_t)alias_pkgs+8,ap,sizeof ap) || (!ap[0] && !ap[1]) ||
        !ChaosStreamCurrent(epoch)) return 0;
    const uint8_t* base_pkgs=CallLookupEntityPkgs(gbase,spec->base);
    if (!ChaosStreamCurrent(epoch) || !base_pkgs ||
        !ReadMem((uintptr_t)base_pkgs+8,bp,sizeof bp) || memcmp(ap,bp,sizeof ap) ||
        !ChaosStreamCurrent(epoch)) return 0;
    size_t esize=0;
    uintptr_t ebase=ExeBase(&esize);
    if ((ap[0] && !PackageResidentExe(ebase,esize,ap[0])) || !ChaosStreamCurrent(epoch) ||
        (ap[1] && !PackageResidentExe(ebase,esize,ap[1])) || !ChaosStreamCurrent(epoch)) return 0;
    if (!(normal ? OwnedAliasLane(gbase,faction) : D12OwnedScope(gbase)) ||
        !ChaosStreamCurrent(epoch) || g_coop_seen_in_mission || !g_normal_ownership_known ||
        g_normal_migration_block || g_owned_alias.resources[index]!=expected ||
        !g_faction_resident[faction] || !g_rosters_loaded[faction] ||
        g_rosters[faction][slot].entity_hash!=spec->base ||
        !(normal ? CdAliasCanReserve(&g_owned_alias,faction) : D12CanReserve(faction))) return 0;
    uintptr_t active=0;
    uint32_t active_count=0;
    if (!ReadPtr(descriptor,&active) || active!=rows || !ReadMem(descriptor+8,&active_count,4) ||
        active_count!=count || !ChaosStreamCurrent(epoch)) return 0;
    /* Read adjacent roster rows together. Keep the scan local to this
     * dispatch. A failed chunk, duplicate row or group collision still
     * invalidates the entire result before any reservation. */
    enum { ROSTER_BATCH = 16 };
    uint8_t block[ROSTER_BATCH][CHAOS_ROSTER_ROW_STRIDE];
    for (uint32_t first=0; first<count; first+=ROSTER_BATCH) {
        uint32_t n=count-first;
        if (n>ROSTER_BATCH) n=ROSTER_BATCH;
        uintptr_t start=rows+(uintptr_t)first*CHAOS_ROSTER_ROW_STRIDE;
        if (!ReadMem(start,block,n*CHAOS_ROSTER_ROW_STRIDE)) return 0;
        for (uint32_t i=0; i<n; ++i) {
            const uint8_t* row=block[i];
            if (first+i==spec->row && !CdAliasRowMatches(row,spec,0)) return 0;
            uint64_t resource=0;
            uint32_t group=0;
            memcpy(&resource,row+8,8);
            memcpy(&group,row,4);
            if (group==wanted_group && CdAliasFamily(&g_owned_alias,resource)!=faction) collision=1;
            if (resource!=g_owned_alias.resources[index]) continue;
            ++matches;
            if (group!=wanted_group || !CdAliasRowMatches(row,spec,1)) return 0;
            found=start+(uintptr_t)i*CHAOS_ROSTER_ROW_STRIDE;
        }
    }
    uintptr_t again=0;uint32_t again_count=0;
    if(matches!=1 || collision || !ReadPtr(descriptor,&again) || !ReadMem(descriptor+8,&again_count,4) || again!=rows || again_count!=count)return 0;
    if (!ChaosStreamCurrent(epoch) || g_owned_alias.resources[index]!=expected) return 0;
    g_owned_alias.rows[index]=found;
    return found;
}

/* Exactly the two observed SDK0.1.58 base-copy refusals; no component stripping. */
static int OriginalVariantKnown(int faction,unsigned slot)
{
    if(faction<0 || faction>=3 || slot>=12u)return 0;uint64_t base=kCdAliasSpecs[slot*3u+(unsigned)faction].base;
    return base==0x20b9c7734daead65ull || base==0xbc242702fb46b7e7ull;
}
static uintptr_t OriginalVariantRow(uintptr_t gbase,int faction,unsigned slot)
{
    if(!(OwnedAliasLane(gbase,faction) || D12OwnedScope(gbase)) || !OriginalVariantKnown(faction,slot) || g_owned_alias.blocked || g_owned_alias.ambiguous || g_normal_migration_block || !g_normal_ownership_known)return 0;
    const CdAliasSpec* spec=&kCdAliasSpecs[slot*3u+(unsigned)faction];uintptr_t desc=gbase+FactionRosterRva(faction),rows=0,again=0;uint32_t count=0,again_count=0;uint8_t row[128];
    if(!ReadPtr(desc,&rows) || !ReadMem(desc+8,&count,4) || !rows || !count || count>512 || spec->row>=count || !ReadMem(rows+spec->row*128u,row,128) || !CdAliasRowMatches(row,spec,0))return 0;
    if(!ReadPtr(desc,&again) || !ReadMem(desc+8,&again_count,4) || again!=rows || again_count!=count)return 0;
    return rows+spec->row*128u;
}
static int OriginalVariantReserveAt(int faction, uintptr_t* d12_director)
{
    *d12_director=0;
    if (OriginalBudgetFull(faction)) return 0;
    uintptr_t game=GameBase(NULL);if(D12OwnedScope(game)){uintptr_t director=0;if(faction<0 || faction>=3 || !D12CanReserve(faction) || !ReadDirectorContext(game,&director,NULL,NULL) || D12OwnedGlobalRoom(game,director,faction+3)<2)return 0;
        *d12_director=director;
        ++g_owned_alias.original_uncertain[faction];return 1;}

    if(faction<0 || faction>=3 || g_owned_alias.blocked || g_owned_alias.ambiguous || g_normal_migration_block || !g_normal_ownership_known)return 0;
    ChaosEvidence owned={0},committed={0};int planned[3],extra[3];
    if(!ChaosReadRawPlannedPopulation(planned))return 0;ChaosReadNormalOwnedCommitments(&owned);
    if(!OwnedAliasCapacity(&owned,planned,g_native_faction,&committed,extra))return 0;
    int room=64-committed.total_live-extra[0]-extra[1]-extra[2];
    int faction_room=(faction==g_native_faction?6:32)-committed.live[faction]-extra[faction];
    if(room<2 || faction_room<2)return 0;
    ++g_owned_alias.original_uncertain[faction]; /* permanent BEFORE constructor; no callback/clock release */
    return 1;
}
#ifdef CHAOS_UNIT_TEST
static int OriginalVariantReserve(int faction)
{
    uintptr_t director;
    return OriginalVariantReserveAt(faction,&director);
}
#endif
/* Optional flying pair. These are exact native rows, never fabricated
 * entities. The uncorrelated-variant budget is process-wide. A timeout,
 * missing return or unrelated native birth cannot give the credit back. */
#define CHAOS_SHRIEKER       UINT64_C(0x64090088502435DD)
#define CHAOS_SHRIEKER_GLOOM UINT64_C(0xF0B26FA9258128D3)
static double g_swarm_due;

static uintptr_t ChaosResidentFlyerRow(uintptr_t gb,uint64_t unit,int tech,uint32_t epoch)
{
    int cached=0;
    if ((unit!=CHAOS_SHRIEKER && unit!=CHAOS_SHRIEKER_GLOOM) ||
        !ChaosEnemyCache64PinsVerified(gb) ||
        !ChaosEnemyCache64Inspect(gb,unit,NULL,&cached) || !cached) return 0;
    size_t size=0;
    uintptr_t exe=ExeBase(&size);
    const uint8_t *rec=CallLookupEntityPkgs(gb,unit);
    uint64_t packages[2];
    if (!ChaosStreamCurrent(epoch) || !rec || !ReadMem((uintptr_t)rec+8,packages,sizeof packages) ||
        (!packages[0] && !packages[1])) return 0;
    for (int i=0;i<2;++i)
        if (packages[i] && (!PackageResidentExe(exe,size,packages[i]) || !ChaosStreamCurrent(epoch))) return 0;
    uintptr_t desc=gb+CHAOS_ROSTER_BUGS_RVA,rows=0,again=0;
    uint32_t count=ReadU32(desc+8,0);
    if (!count || count>512 || !ReadPtr(desc,&rows)) return 0;
    unsigned offset=ChaosWeightOffset(gb,tech);
    for (uint32_t i=0;i<count;++i) {
        uintptr_t row=rows+(uintptr_t)i*CHAOS_ROSTER_ROW_STRIDE;
        uint64_t resource=0;
        if (!ReadMem(row+8,&resource,8)) return 0;
        if (unit==resource && ChaosLiveRole(row,offset,unit,0) &&
            ReadPtr(desc,&again) && again==rows && ReadU32(desc+8,0)==count &&
            ChaosStreamCurrent(epoch)) return row;
    }
    return 0;
}

static void ServiceShriekers(uintptr_t gb,uintptr_t dir,int level,const float (*players)[3],int living)
{
    const uint32_t epoch=g_mission_epoch;
    const int f=CHAOS_BUGS;
    if ((level!=11 && level!=12) || !config.enabled || !landed || !g_pins_ok || !g_exe_pins_ok ||
        !ChaosStreamCurrent(epoch) || !hf || !hf->session || !Host() || living!=1 || !players ||
        !isfinite(clock_state.age) || clock_state.age<g_swarm_due ||
        clock_state.age<(g_native_faction==f ? 45.0 : 90.0) || !ChaosWeight(&config,f,level) ||
        !g_faction_resident[f] || g_spawn_queue.count || g_pending.active ||
        !g_owned_alias.enabled || g_owned_alias.blocked || g_owned_alias.ambiguous ||
        g_normal_migration_block || !g_normal_ownership_known ||
        OriginalBudgetFull(f) || g_tracker.mission_spawned>=config.mission_budget) return;
    g_swarm_due=clock_state.age+6;
    ChaosUpdateCoopSeenInMission(gb);
    HfSession session={0}; session.role=UINT32_MAX;
    hf->session(self,&session);
    if (session.role!=HF_SESSION_SOLO || g_coop_seen_in_mission ||
        ChaosLiveMissionDifficulty(gb)!=level || ChaosD12GroundGraceActive(gb) ||
        (level==12 && !D12OwnedScope(gb)) || !ChaosStreamCurrent(epoch)) return;
    ChaosRefreshEmSnapshot(gb,clock_state.age);
    if (!g_em_snap.valid || g_em_snap.em_cap>UK_EM_MAX_DESCRIPTOR_CAP ||
        g_em_snap.free_slots<(g_em_snap.gwnav_reserve?g_em_snap.gwnav_reserve:UK_EM_RESERVE_SLOTS)+24u ||
        g_em_snap.walking_ai_slots+2u>UK_MAX_WALKING_AI_CAP-UK_DROPSHIP_WALKING_RESERVE) return;
    for (uint32_t i=0;i<g_em_snap.em_cap;++i) {
        size_t off=(size_t)i*UK_EM_DESCRIPTOR_STRIDE;
        const uint8_t *row=g_em_snap.raw+off;
        uint64_t src=0;
        memcpy(&src,row,8);
        int nest=src==HF_ENTITY_SHRIEKER_NEST;
        if (!nest && src!=CHAOS_SHRIEKER && src!=CHAOS_SHRIEKER_GLOOM) continue;
        uint32_t entity=0;
        memcpy(&entity,row+8,4);
        float pos[3];
        if (!entity || entity==UINT32_MAX || entity==g_em_snap.invalid_entity ||
            !EntityPosition(gb,entity,pos)) continue;
        float dx=pos[0]-players[0][0],dy=pos[1]-players[0][1];
        if (dx*dx+dy*dy<110.f*110.f || dx*dx+dy*dy>225.f*225.f ||
            fabsf(pos[2]-players[0][2])>55.f) continue;
        unsigned reads=64;
        ChaosPreparePopulationHealth(&g_population_health_ctx);
        if (ChaosPopulationHealthRead(&g_population_health_ctx,entity,0,0,&reads)!=CHAOS_OBSERVATION_LIVE) continue;
        uintptr_t current=0;
        int tech=0,native=-1;
        if (!ReadDirectorContext(gb,&current,&native,&tech) || current!=dir || tech<11 ||
            native!=g_native_faction || !CallHasHeadroom(gb,(void*)dir,3u,0u) ||
            D12RatioAdmission(gb,f,1)<1 || !ChaosStreamCurrent(epoch)) return;
        uint64_t unit=nest?CHAOS_SHRIEKER:src;
        uintptr_t flyer=ChaosResidentFlyerRow(gb,unit,tech,epoch);
        if (!flyer) continue;
        uint8_t identity[12];
        if (!g_em_snap.desc_base || !ReadMem(g_em_snap.desc_base+off,identity,sizeof identity) ||
            memcmp(identity,row,sizeof identity) || !EntityAlive(entity,NULL) ||
            !ChaosStreamCurrent(epoch)) return;
        pos[0]+=g_owned_alias.original_uncertain[f]?5.f:-5.f;
        pos[2]+=nest ? 15.f : 3.f;
        unsigned before=g_owned_alias.original_uncertain[f];
        uintptr_t reserved_dir=0;
        if (!OriginalVariantReserveAt(f,&reserved_dir)) return;
        int entered=0;
        void *slot=NULL;
        if (ChaosStreamCurrent(epoch) && (level==12 ? reserved_dir==dir : !reserved_dir))
            slot=CallSpawnRosterRowTracked(gb,(void*)dir,(void*)flyer,pos,3u,0x3Cu,players[0],0.f,&entered);
        if (!entered) {
            if (epoch==g_mission_epoch && g_owned_alias.original_uncertain[f]==before+1)
                --g_owned_alias.original_uncertain[f];
            return;
        }
        if (!ChaosStreamCurrent(epoch)) return;
        if (level==12) { ++g_d12_mission_issued; g_d12_owned_ever=1; }
        g_swarm_due=clock_state.age+1.5;
        g_em_snap.valid=0;
        hf->log(self,"CHAOS_SHRIEKER: level=%d source=%u nest=%d resource=%016llx variant_hold=%u slot=%d",
                level,entity,nest,(unsigned long long)unit,before+1,slot!=NULL);
        return;
    }
}

static void OwnedAliasWait(const ChaosSpawnJob* job,const char* reason)
{
    if(!ChaosSpawnQueuePush(&g_spawn_queue,job)){g_owned_alias.blocked=1;ChaosPassengerRecord(job,END_REQUEUE);}
    if(clock_state.age-g_owned_wait_log_age[job->faction]>=30.0){g_owned_wait_log_age[job->faction]=clock_state.age;
        hf->log(self,"CHAOS_OWNED_ALIAS_WAIT: faction=%u row=%u reason=%s pending=%u blocked=%d ambiguous=%d",job->faction,job->row_slot,reason,g_owned_alias.pending[job->faction],g_owned_alias.blocked,g_owned_alias.ambiguous);}
}
static int ChaosNearSource(const float pos[3], const float source[3], float radius, float height)
{
    float dx = pos[0] - source[0], dy = pos[1] - source[1];
    return dx * dx + dy * dy <= radius * radius && fabsf(pos[2] - source[2]) <= height;
}

static int ChaosHoverReady(ChaosActiveDropZone* dz,const float ship[3],double now)
{
    if (now < dz->next_escort_age || ship[2] < dz->lz_pos[2]-2.5f ||
        !ChaosNearSource(ship,dz->lz_pos,14.f,22.f)) return 0;
    double elapsed=now-dz->last_ship_age;
    int settled=dz->last_ship_age>0 && elapsed>=.45 && elapsed<=.6 &&
                now>=dz->opened_age+6.5 && fabsf(ship[2]-dz->last_ship_z)<.35f;
    if (!dz->last_ship_age || elapsed>=.45) {
        dz->last_ship_z=ship[2];
        dz->last_ship_age=now;
    }
    return settled || ChaosNearSource(ship,dz->lz_pos,14.f,13.5f);
}

/* A passive breach may have no dynamic transform. In that case require the
 * exact portal resource and generation in a fresh descriptor, the original
 * placement and an actual burst dispatched at that anchor. Never override
 * a conflicting transform, stale identity or a destroyed portal. */
static int ChaosStaticPortalPresent(const ChaosActiveBugBreach* b)
{
    if (!g_em_snap.valid || !g_em_snap.desc_base || !b->bursts ||
        memcmp(b->creation + 8 + 12 * sizeof(float), b->anchor, sizeof b->anchor)) return 0;
    for (unsigned i = 0; i < g_em_snap.em_cap; ++i) {
        size_t offset = (size_t)i * UK_EM_DESCRIPTOR_STRIDE;
        const uint8_t* row = g_em_snap.raw + offset;
        uint64_t resource;
        uint32_t eid;
        memcpy(&eid, row + 8, 4);
        if (eid != b->portal) continue;
        memcpy(&resource, row, 8);
        uint8_t identity[12];
        return resource == CHAOS_ENTITY_BUG_BREACH &&
               ReadMem(g_em_snap.desc_base + offset, identity, sizeof identity) &&
               !memcmp(identity, row, sizeof identity);
    }
    return 0;
}

static int ChaosVerifyBreachSource(uintptr_t gbase, ChaosActiveBugBreach* b)
{
    if (!b) return 0;
    float portal[3] = {0};
    const char* status;
    int valid = 0;
    int sample = -3;
    if (clock_state.age - b->opened >= 14.0) status = "expired";
    else if (!EntityAlive(b->portal, NULL)) status = "portal_not_live";
    else if ((sample = ChaosPositionSample(gbase, b->portal, portal)) > 0) {
        valid = ChaosNearSource(portal, b->anchor, 3.0f, 4.0f);
        status = valid ? "transform" : "position_mismatch";
    } else {
        valid = ChaosStaticPortalPresent(b);
        if (valid) memcpy(portal, b->anchor, sizeof portal);
        status = valid ? "static_portal" : "unverified_portal";
    }
    if (b->source_status != status) {
        b->source_status = status;
        hf->log(self, "CHAOS_BREACH_SOURCE: portal=%u verified=%d reason=%s bursts=%u pos=(%.1f,%.1f,%.1f) sample=%d",
                b->portal, valid, status, b->bursts, portal[0], portal[1], portal[2], sample);
    }
    return valid;
}

static int ChaosJobHasPhysicalSource(uintptr_t gbase, const ChaosSpawnJob* job)
{
    if (!job || !job->passenger_id || job->owner_epoch != g_mission_epoch ||
        !isfinite(clock_state.age) || job->delay_s != 0.0f ||
        !isfinite(job->not_before) || job->not_before > clock_state.age) return 0;
    if (job->delivery_kind == CHAOS_DELIVERY_BREACH) {
        ChaosActiveBugBreach* b = ChaosFindBreach(job->breach_id);
        return job->faction == CHAOS_BUGS && !job->drop_zone_id && !job->outpost_eid &&
               b && b->portal && b->portal != UINT32_MAX && clock_state.age >= b->opened &&
               ChaosNearSource(job->pos, b->anchor, 5.0f, 1.0f);
    }
    if (job->faction > CHAOS_SQUIDS || job->breach_id) return 0;
    if (job->delivery_kind == CHAOS_DELIVERY_DROPZONE_ESCORT) {
        ChaosActiveDropZone* dz = ChaosFindDropZone(job->drop_zone_id);
        return !job->outpost_eid && dz && dz->faction == job->faction &&
               clock_state.age >= dz->touchdown_age && ChaosNearSource(job->pos, dz->lz_pos, 5.0f, 1.0f);
    }
    if (job->delivery_kind == CHAOS_DELIVERY_OUTPOST) {
        float factory[3];
        return !job->drop_zone_id && job->outpost_eid && job->outpost_eid != UINT32_MAX &&
               EntityAlive(job->outpost_eid, NULL) && EntityPosition(gbase, job->outpost_eid, factory) &&
               ChaosNearSource(job->pos, factory, 7.1f, 4.0f);
    }
    return 0;
}

static void DrainTheaterSpawnQueue(uintptr_t gbase, uintptr_t director)
{
    if(!ChaosWorkOpen() || !Host() || ChaosD12GroundGraceActive(gbase))return;
    if (!config.enabled) {
        ChaosCancelQueuedPassengers(END_DISABLED);
        return;
    }
    if (g_spawn_queue.count == 0u) return;
    ChaosRefreshEmSnapshot(gbase, clock_state.age);
    uint32_t reserve_floor = g_em_snap.gwnav_reserve ? g_em_snap.gwnav_reserve : UK_EM_RESERVE_SLOTS;
    if (!g_em_snap.valid ||
        g_em_snap.free_slots < reserve_floor ||
        g_em_snap.walking_ai_slots >= UK_MAX_WALKING_AI_CAP) {
        return; /* Hard <= 560 walking AI & EntityManager safety floor (< 1,024 GwNav::Bot)! */
    }
    if (!CallHasHeadroom(gbase, (void*)director, 3u, 1u)) {
        return;
    }
    if (ChaosDirectorRosterFreeSlots(director) <= (int)CHAOS_DIRECTOR_ROSTER_RESERVE) return;

    uint32_t budget = (g_recent_frame_dt > 0.022f) ? 1u : UK_MAX_SPAWNS_PER_FRAME;
    uint32_t avail_em = g_em_snap.free_slots - reserve_floor;
    uint32_t avail_walk = UK_MAX_WALKING_AI_CAP - g_em_snap.walking_ai_slots;
    if (avail_em < budget) budget = avail_em;
    if (avail_walk < budget) budget = avail_walk;

    if(D12OwnedScope(gbase)){int room=D12OwnedGlobalRoom(gbase,director,-2);if((int)budget>room)budget=(uint32_t)room;}
    int escrow_room=(D12OwnedScope(gbase)?D12OwnedGlobalRoom(gbase,director,-2):NormalGlobalRoom(director));
    if((D12OwnedScope(gbase)?D12UnseenPotential(0):NormalUnseenPotential())>0 && (int)budget>escrow_room)budget=(uint32_t)escrow_room;
    const uint32_t bg_walk_cap = UK_MAX_WALKING_AI_CAP - UK_DROPSHIP_WALKING_RESERVE;
    ChaosSpawnJob job;
    for (uint32_t n = 0; n < budget && ChaosWorkOpen(); ++n) {
        if((D12OwnedScope(gbase)?D12UnseenPotential(0):NormalUnseenPotential())>0 && (D12OwnedScope(gbase)?D12OwnedGlobalRoom(gbase,director,-2):NormalGlobalRoom(director))<=0)break;
        int allow_bg = ((uint64_t)g_em_snap.walking_ai_slots+(unsigned)(D12OwnedScope(gbase)?D12UnseenPotential(0):NormalUnseenPotential()) < bg_walk_cap) ? 1 : 0;
        if (!ChaosSpawnQueuePopEligible(&g_spawn_queue, allow_bg, clock_state.age, &job)) break;
        if (job.combat_floor && (g_em_snap.free_slots <= CHAOS_COMBAT_EM_RESERVE ||
            !ChaosFrontEnabled(g_last_mission_live_diff) || !g_normal_ownership_known ||
            g_normal_migration_block || g_front.tier != g_last_mission_live_diff)) {
            ChaosPassengerRecord(&job, END_BOUNDARY);
            continue;
        }
        if (!ChaosJobHasPhysicalSource(gbase, &job)) {
            ChaosPassengerRecord(&job,END_SOURCE);
            if (!job.passenger_id || job.owner_epoch != g_mission_epoch) ++g_delivery_stats.owner_rejected;
            ++g_delivery_stats.blocked_no_source;
            continue;
        }
        /* A late join between dispatch and unload changes residency.
         * Check before effects or touchdown. Retry at the tail, and recheck
         * source existence on each turn. No new reservation is created. */
        if (job.faction != g_native_faction &&
            (!g_faction_resident[job.faction] || !PeersReadyForFaction(gbase, (int)job.faction))) {
            ++g_delivery_stats.peer_deferrals;
            if (IsCoopHost() && g_faction_resident[job.faction]) {
                if (!ChaosSpawnQueuePush(&g_spawn_queue, &job)) ChaosPassengerRecord(&job,END_REQUEUE);
            } else if (OwnedAliasLane(gbase,job.faction) || D12OwnedScope(gbase))
                OwnedAliasWait(&job,"faction_or_peer_not_ready");
            else ChaosPassengerRecord(&job,END_PEER);
            continue;
        }
        if (job.breach_id) {
            ChaosActiveBugBreach* breach=ChaosFindBreach(job.breach_id);
            if (!ChaosVerifyBreachSource(gbase, breach)) {
                ChaosPassengerRecord(&job,END_BREACH);
                ++g_delivery_stats.blocked_no_source;
                continue;
            }
        }
        const ChaosActiveDropZone* landed=NULL;
        if (job.drop_zone_id) {
            ChaosActiveDropZone* dz = ChaosFindDropZone(job.drop_zone_id);
            if (!dz || dz->cancelled || (isfinite(clock_state.age) && clock_state.age >= dz->expires_age)) {
                ChaosPassengerRecord(&job,END_ZONE);
                continue;
            }
            if (!dz->ship_bound || !EntityAlive(dz->ship_eid, NULL)) {
                ++g_delivery_stats.blocked_no_source;
                dz->cancelled = 1u;
                ChaosPassengerRecord(&job,END_SHIP);
                unsigned rest_cancelled = ChaosPurgeDropZoneJobs(dz->id) + 1u;
                ChaosReleaseSingleDropZoneReservation(dz);
                ChaosEndLostFlight(dz);
                if (hf && hf->log && self) {
                    hf->log(self, "CHAOS_DROPZONE_CANCELLED: dz=%u faction=%s ship=%u cancelled_escort=%u elapsed=%.1fs reason=ship_destroyed_pre_touchdown",
                            dz->id, dz->faction < CHAOS_FACTIONS ? chaos_faction_names[dz->faction] : "unknown",
                            dz->ship_eid, rest_cancelled, clock_state.age - dz->opened_age);
                }
                continue;
            }
            /* The timer alone is not proof of delivery. Wait for the actual
             * carrier overhead and recheck it for every delayed escort. */
            float ship[3];
            if (!EntityPosition(gbase, dz->ship_eid, ship) ||
                !ChaosHoverReady(dz,ship,clock_state.age)) {
                job.not_before = fmax(clock_state.age + 0.1,dz->next_escort_age);
                if(!ChaosSpawnQueuePush(&g_spawn_queue,&job)) ChaosPassengerRecord(&job,END_REQUEUE);
                continue;
            }
            if (!dz->touchdown_verified) {
                dz->touchdown_verified = 1u;
                if (hf && hf->log && self) {
                    hf->log(self, "CHAOS_DROPZONE_TOUCHDOWN: dz=%u faction=%s ship=%u lz=(%.1f,%.1f,%.1f)",
                            dz->id, dz->faction < CHAOS_FACTIONS ? chaos_faction_names[dz->faction] : "unknown",
                            dz->ship_eid, dz->lz_pos[0], dz->lz_pos[1], dz->lz_pos[2]);
                }
            }
            if (D12OriginalEscort(&job,dz)) landed=dz;
            if (dz->faction == CHAOS_BOTS && !dz->smoke_triggered) {
                dz->smoke_triggered = 1u;
                if (g_bot_smoke_resident && hf && hf->spawn_explosion) {
                    ChaosAutoPayload(1, 0, 0, 0, CHAOS_EXPLOSION_G3_SMOKE, dz->lz_pos, NULL, "bot-drop-smoke");
                    /* The job is off-queue. A nested reset cannot retire it there. */
                    if (job.owner_epoch != g_mission_epoch) return;
                }
            }
        }
        if (job.faction >= CHAOS_FACTIONS || job.row_slot >= CHAOS_CURATED_PER_FACTION) {ChaosPassengerRecord(&job,END_INVALID);continue;}
        /* Pop excluded this unsent job's own promise exactly once. Other queued,
         * private pending and irrevocable original cargo still consume quota. */
        if (!job.native_variety && D12OwnedScope(gbase) && D12RatioAdmissionFor(gbase,(int)job.faction,1,0,landed,job.combat_floor)<=0) {
            if(D12PoppedUnsentSurplus(gbase,(int)job.faction,landed)){ChaosPassengerRecord(&job,END_SURPLUS);continue;}
            OwnedAliasWait(&job,"d12_current_ratio_quota");
            continue;
        }
        const int private_d12=D12OwnedScope(gbase);
        const int private_normal=!private_d12 && g_normal_population_dispatch &&
                                 g_owned_alias.enabled && OwnedAliasLane(gbase,(int)job.faction);
        if (!ChaosStreamCurrent(job.owner_epoch)) return;
        if(private_d12 && D12OwnedGlobalRoom(gbase,director,(int)job.faction+3)<=0){OwnedAliasWait(&job,"d12_fresh_capacity_or_lifetime");continue;}

        const ChaosRosterUnit* u = &g_rosters[job.faction][job.row_slot];
        if (!u->valid || !u->row_addr){if((OwnedAliasLane(gbase,(int)job.faction) || D12OwnedScope(gbase)))OwnedAliasWait(&job,"curated_row_not_ready");else ChaosPassengerRecord(&job,END_ROSTER);continue;}
        if (job.row_slot >= 6u) {
            /* Native rosters can reference optional heavy packages that the mission
             * did not stream. Foreign factions additionally passed the all-peer barrier. */
            const uint8_t* rec = CallLookupEntityPkgs(gbase, u->entity_hash);
            if (!ChaosStreamCurrent(job.owner_epoch)) return;
            uint64_t p0 = 0u, p1 = 0u;
            size_t esize = 0u;
            uintptr_t ebase = ExeBase(&esize);
            if (!rec || !ReadMem((uintptr_t)rec + 8u, &p0, 8u) ||
                !ReadMem((uintptr_t)rec + 16u, &p1, 8u) || (!p0 && !p1) ||
                (p0 && !PackageResidentExe(ebase, esize, p0)) ||
                (p1 && !PackageResidentExe(ebase, esize, p1))){
                if((OwnedAliasLane(gbase,(int)job.faction) || D12OwnedScope(gbase)))OwnedAliasWait(&job,"heavy_base_package_not_resident");
                else ChaosPassengerRecord(&job,END_PACKAGE);
                continue;
            }
        }
        uintptr_t alias_row=OwnedAliasRowForJob(gbase,(int)job.faction,job.row_slot),original_row=0;
        int original_request=0;
        int cache64_fallback_native=0;
        /* A timer wave's overflow waits for its carrier. Other factions can
         * fill the private cache during the descent. For original escorts
         * on this one-hull route, sample each eligible pop independently.
         * A prior constructor in this drain can change availability. Rows
         * 0..2 are the three equally weighted Voteless in the same private
         * group. Never change an explicit row, cargo or a different role. */
        int changed_escort=0;
        if (!ChaosStreamCurrent(job.owner_epoch)) return;
        /* A role or difficulty change during lookup must not turn a
         * private job into an unreserved native constructor. */
        if (!alias_row && (private_d12 || private_normal)) {
            const int current=private_d12 ? D12OwnedScope(gbase) : OwnedAliasLane(gbase,(int)job.faction);
            if (!ChaosStreamCurrent(job.owner_epoch)) return;
            if (!current) {
                ChaosPassengerRecord(&job,END_PEER);
                return;
            }
        }
        if (alias_row && landed && job.is_wave_overflow && job.faction==CHAOS_SQUIDS &&
            job.row_slot<3 && g_native_faction==CHAOS_BOTS && g_host_opts.loaded_from_file &&
            ChaosSpareEscortScope(gbase,CHAOS_SQUIDS,job.owner_epoch)) {
            const unsigned arrival_mask=ChaosD12AvailableRows(CHAOS_SQUIDS,12)&7u;
            if (job.owner_epoch!=g_mission_epoch) return;
            if (arrival_mask && !(arrival_mask & (1<<job.row_slot))) {
                /* Split two ready alternatives without a new random draw. */
                unsigned other=(job.row_slot+1u+(job.passenger_id&1u))%3u;
                if (!(arrival_mask & (1<<other))) other=3u-job.row_slot-other;
                const ChaosRosterUnit* candidate=&g_rosters[CHAOS_SQUIDS][other];
                if (candidate->valid && candidate->row_addr) {
                    uintptr_t sibling=OwnedAliasRowForJob(gbase,CHAOS_SQUIDS,other);
                    /* The publication callback can retire or transfer ownership. */
                    if (job.owner_epoch!=g_mission_epoch) return;
                    if (!ChaosSpareEscortScope(gbase,CHAOS_SQUIDS,job.owner_epoch) ||
                        ChaosD12GroundGraceActive(gbase) || g_native_faction!=CHAOS_BOTS ||
                        !D12OriginalEscort(&job,landed) || landed->cancelled ||
                        !landed->ship_bound || !landed->touchdown_verified ||
                        !(clock_state.age>=landed->touchdown_age && clock_state.age<landed->expires_age)) {
                        if (job.owner_epoch==g_mission_epoch) ChaosPassengerRecord(&job,END_SOURCE);
                        return;
                    }
                    if (sibling) {
                        changed_escort=1;
                        alias_row=sibling;
                        job.row_slot=(uint8_t)other;
                        u=candidate;
                    }
                }
            }
        }
        /* The refresh scope itself can retire the mission and return false.
         * The original alias belongs to the old owner even without a swap. */
        if (!ChaosStreamCurrent(job.owner_epoch)) return;
        if (alias_row) {
            uint64_t alias_hash = g_owned_alias.resources[(unsigned)job.row_slot * 3u + (unsigned)job.faction];
            uint32_t occ = 0u;
            /* A changed escort must still be present at the normal final
             * cache gate. Never take a new slot or retry a lost candidate. */
            int present=0;
            int allowed=changed_escort
                ? ChaosEnemyCache64Eval(gbase,alias_hash,1,0,&occ,&present) && present
                : ChaosEnemyCache64Eval(gbase,alias_hash,1,0,&occ,&present);
            if (!ChaosStreamCurrent(job.owner_epoch)) return;
            if (!allowed) {
                /* A blocked private D12 request has no escrow for a raw
                 * base constructor. End exactly this unsent job. Only
                 * the existing D7-11 policy retains its legacy fallback. */
                if (changed_escort || !OwnedAliasLane(gbase,(int)job.faction)) {
                    ++g_enemy_cache64.owned_refusals;
                    ChaosPassengerRecord(&job,END_CACHE);
                    continue;
                }
                ++g_enemy_cache64.alias_fallbacks;
                if (clock_state.age - g_enemy_cache64.last_fallback_log_age >= 15.0 ||
                    clock_state.age < g_enemy_cache64.last_fallback_log_age) {
                    g_enemy_cache64.last_fallback_log_age = clock_state.age;
                    hf->log(self, "CHAOS_ENEMY_CACHE64_GUARD: action=fallback_native faction=%u row=%u alias=0x%016llX base=0x%016llX occupied=%u/%u total_fallbacks=%u",
                            job.faction, job.row_slot, (unsigned long long)alias_hash,
                            (unsigned long long)u->entity_hash, occ, (unsigned)CHAOS_ENEMY_CACHE64_CAP,
                            g_enemy_cache64.alias_fallbacks);
                }
                alias_row = 0;
                cache64_fallback_native = 1;
            }
        }
        /* For non-alias spawns (native rows or original variants), verify 64-slot cache headroom
         * BEFORE calling OriginalVariantReserve so a skipped spawn never leaks original_uncertain. */
        if (!alias_row) {
            uint32_t occ = 0u;
            if (!ChaosEnemyCache64Eval(gbase, u->entity_hash, 0, 0, &occ, NULL)) {
                ++g_enemy_cache64.native_skips;
                ChaosPassengerRecord(&job,END_CACHE);
                if (clock_state.age - g_enemy_cache64.last_skip_log_age >= 15.0 ||
                    clock_state.age < g_enemy_cache64.last_skip_log_age) {
                    g_enemy_cache64.last_skip_log_age = clock_state.age;
                    hf->log(self, "CHAOS_ENEMY_CACHE64_GUARD: action=skip_uncached faction=%u row=%u hash=0x%016llX alias=0 occupied=%u/%u total_skips=%u",
                            job.faction, job.row_slot, (unsigned long long)u->entity_hash,
                            occ, (unsigned)CHAOS_ENEMY_CACHE64_CAP, g_enemy_cache64.native_skips);
                }
                continue;
            }
        }
        uintptr_t original_director=0;
        unsigned original_before=0, issued_before=0;
        if(!cache64_fallback_native && (OwnedAliasLane(gbase,(int)job.faction) || D12OwnedScope(gbase)) && !alias_row){
            if(OriginalVariantKnown((int)job.faction,job.row_slot)){
                if(OriginalBudgetFull(job.faction)){
                    hf->log(self,"CHAOS_ORIGINAL_VARIANT_QUEUED_CANCEL: faction=%u row=%u reason=budget_exhausted constructor_sent=0",job.faction,job.row_slot);
                    ChaosPassengerRecord(&job,END_BUDGET);
                    continue; /* cancel only OUR not-yet-issued queued promise */
                }
                original_row=OriginalVariantRow(gbase,(int)job.faction,job.row_slot);
                if(original_row){
                    original_before=g_owned_alias.original_uncertain[job.faction];
                    issued_before=g_d12_mission_issued;
                    original_request=OriginalVariantReserveAt((int)job.faction,&original_director);
                }
            }
            if(!original_request){OwnedAliasWait(&job,"row_package_or_capacity_not_ready");continue;}
        }
        if(!ChaosStreamCurrent(job.owner_epoch))return;
        CdAliasUnissuedCheckpoint alias_checkpoint=CdAliasCheckpoint(&g_owned_alias,(int)job.faction);
        int alias_request=alias_row && (D12OwnedScope(gbase)?CdAliasReserveD12(&g_owned_alias,(int)job.faction,(unsigned)(config.total_cap<560?config.total_cap:560),(unsigned)(config.faction_cap<420?config.faction_cap:420)):CdAliasReserve(&g_owned_alias,(int)job.faction));
        if(alias_row && !alias_request){
            if (changed_escort) ChaosPassengerRecord(&job,END_BUDGET);
            else OwnedAliasWait(&job,"alias_reservation_not_ready");
            continue;
        }
        if (alias_request) {
            if (!changed_escort) {
                (void)ChaosEnemyCache64Allows(gbase, g_owned_alias.resources[(unsigned)job.row_slot * 3u + (unsigned)job.faction], 1, NULL);
            }
        } else {
            (void)ChaosEnemyCache64Allows(gbase, u->entity_hash, 0, NULL);
        }
        int uncertain=(alias_request || original_request || cache64_fallback_native)?0:NormalBeginConstructor(gbase,(int)job.faction);
        int charged_d12=D12OwnedScope(gbase);
        if(charged_d12){++g_d12_mission_issued;g_d12_owned_ever=1;}
        uint32_t trace_parent_job = g_trace.active_job;
        uint32_t trace_job = job.passenger_id;
        ChaosActiveBugBreach* src_breach=job.breach_id ? ChaosFindBreach(job.breach_id):NULL;
        ChaosActiveDropZone* src_zone=job.drop_zone_id ? ChaosFindDropZone(job.drop_zone_id):NULL;
        unsigned src_entity=src_breach?src_breach->portal:(src_zone?src_zone->ship_eid:job.outpost_eid);
        g_trace.active_job = trace_job;
        if(job.drop_zone_id){
            ChaosActiveDropZone* source=ChaosFindDropZone(job.drop_zone_id);
            if(source)source->next_escort_age=clock_state.age+.45;
        }
        int constructor_entered=0;
        void* slot = CallSpawnRosterRowTracked(gbase, (void*)director, (const void*)(alias_request?alias_row:(original_request?original_row:u->row_addr)),
                                        job.pos, 3u, job.flags, job.target, job.delay_s,&constructor_entered);
        if (job.owner_epoch != g_mission_epoch) {
            /* An entered request keeps its capacity. Late completion cannot
             * publish a result, settle debt or restore an old parent job. */
            if (g_trace.active_job == trace_job) g_trace.active_job = 0;
            if (hf && hf->log && self)
                hf->log(self, "CHAOS_CONSTRUCTOR_RETIRED: epoch=%u job=%u entered=%d",
                        job.owner_epoch, trace_job, constructor_entered);
            return;
        }
        g_trace.active_job = trace_parent_job;
        if(!constructor_entered){
            ChaosPassengerRecord(&job,END_UNISSUED);
            int cancelled=0;
            if(alias_request)cancelled=CdAliasCancelUnissued(&g_owned_alias,(int)job.faction,alias_checkpoint,0);
            /* A last roster refusal can follow a successful original reservation.
             * Restore only the two local increments, never an entered NULL or
             * a prior world's holdings. Revalidate before touching either. */
            if(original_request && charged_d12 && original_director && original_director==director){
                uintptr_t current=0;
                if(ReadDirectorContext(gbase,&current,NULL,NULL) && current==director && D12OwnedScope(gbase) &&
                   job.owner_epoch==g_mission_epoch && !g_owned_alias.blocked && !g_owned_alias.ambiguous &&
                   g_normal_ownership_known && !g_normal_migration_block &&
                   original_before<2u && g_owned_alias.original_uncertain[job.faction]==original_before+1u &&
                   issued_before<UINT32_MAX && g_d12_mission_issued==issued_before+1u &&
                   g_owned_alias.pending[job.faction]==alias_checkpoint.pending &&
                   g_owned_alias.planned_pending[job.faction]==alias_checkpoint.planned &&
                   g_owned_alias.issued==alias_checkpoint.issued &&
                   g_owned_alias.identity_count==alias_checkpoint.identities &&
                   g_owned_alias.death_count==alias_checkpoint.deaths){
                    --g_owned_alias.original_uncertain[job.faction];
                    --g_d12_mission_issued;
                    cancelled=1;
                }
                if(job.owner_epoch!=g_mission_epoch) return;
            }else if((cancelled || cache64_fallback_native) && D12OwnedScope(gbase) && g_d12_mission_issued)
                --g_d12_mission_issued;
            hf->log(self,"CHAOS_CONSTRUCTOR_NOT_ENTERED: faction=%u alias=%d refunded_exact_unissued=%d native_invoked=0 old_debt_preserved=1",job.faction,alias_request,cancelled);
            continue;
        }
        if (job.breach_id) {
            ChaosActiveBugBreach* breach=ChaosFindBreach(job.breach_id);
            if (breach) ++breach->issued;
        }
        ++g_delivery_stats.direct_issued;
        if (job.breach_id || job.delivery_kind == CHAOS_DELIVERY_BREACH) {
            ++g_delivery_stats.via_breach;
        } else if (job.drop_zone_id || job.delivery_kind == CHAOS_DELIVERY_DROPZONE_ESCORT) {
            ++g_delivery_stats.via_dropzone_escort;
        } else if (job.delivery_kind == CHAOS_DELIVERY_OUTPOST) {
            ++g_delivery_stats.via_outpost;
            if (job.paced_door) ChaosRecordOutpostDoorRelease(&g_outpost_doors, &g_spawn_queue, job.outpost_eid, clock_state.age);
        } else if (job.delivery_kind == CHAOS_DELIVERY_OCCLUDED_DEFILADE) {
            ++g_delivery_stats.via_occluded_defilade;
        } else {
            ++g_delivery_stats.visible_bare_ground;
        }

        uint32_t eid = 0;
        int proven_result=0;
        int returned_identity_read=slot && ReadMem((uintptr_t)slot+8u,&eid,4) && eid!=0u && eid!=UINT32_MAX;
        if (returned_identity_read && !alias_request) {
            proven_result=ChaosTrackerRecordSpawnAt(&g_tracker, (int)job.faction, eid, 0, clock_state.age);
        }
        NormalFinishConstructor((int)job.faction,uncertain,proven_result,slot!=NULL);
        if(original_request){if(!slot)g_normal_failed_constructor_age=clock_state.age;hf->log(self,"CHAOS_ORIGINAL_VARIANT_REQUEST: faction=%u row=%u resource=%016llx permanent_uncertain=%u lifetime_budget=2 slot=%d returned_eid=%u ownership=not_assumed_from_callback permanent_reserve=conservative returned_identity=%d no_callback_release=1",job.faction,job.row_slot,(unsigned long long)u->entity_hash,g_owned_alias.original_uncertain[job.faction],slot!=NULL,eid,proven_result);}
        if(alias_request){
            if (!slot) {
                g_normal_failed_constructor_age = clock_state.age;
                if (D12OwnedScope(gbase) && ChaosCloneWarsD12Active() &&
                    g_owned_alias.planned_pending[job.faction] > alias_checkpoint.planned) {
                    D12RememberNullPlan((int)job.faction);
                    ChaosBreachNullOpening(&job, src_entity);
                }
            }
            hf->log(self,"CHAOS_OWNED_ALIAS_REQUEST: faction=%u resource=%016llx pending=%u known=%u returned_eid=%u return=provisional slot=%d",
                job.faction,(unsigned long long)g_owned_alias.resources[job.row_slot*3u+job.faction],g_owned_alias.pending[job.faction],CdAliasKnown(&g_owned_alias,(int)job.faction),eid,slot!=NULL);
        }
        if(!slot && job.faction<3u)++g_journal.nulls[job.faction];
        ChaosJournalAdd(slot?'Q':'N',job.faction,eid,alias_request?g_owned_alias.resources[job.row_slot*3u+job.faction]:u->entity_hash,
                        trace_job,job.delivery_kind,src_entity);
        ChaosTraceQueue(trace_job,(int)job.faction,job.row_slot,alias_request?g_owned_alias.resources[job.row_slot*3u+job.faction]:u->entity_hash,eid,slot != NULL);
        ++g_ultrakill.multi_ring_spawns_total;
        if (g_em_snap.valid && g_em_snap.free_slots > 0u) {
            --g_em_snap.free_slots;
            if (alias_request || original_request || uncertain) ++g_em_snap_local_spawns;
            ++g_em_snap.live_slots;
            ++g_em_snap.em_walking_ai_slots;
            ++g_em_snap.walking_ai_slots;
        }
    }
}

static void UltrakillSyncDirectorPatrolValve(int close_valve)
{
    HfDifficultySettings* active_row = NULL;
    const HfDifficultySettings* base_row = NULL;
    if (g_d12_slot.state == 1 && g_d12_slot.row12 != NULL) {
        active_row = g_d12_slot.row12;
        base_row = (const HfDifficultySettings*)g_d12_slot.row12_baseline;
    } else if (g_ultrakill.d12_applied && g_ultrakill.d11_snapshot_valid &&
               hf && hf->size >= offsetof(HfApi, difficulty_row) + sizeof(hf->difficulty_row) && hf->difficulty_row) {
        active_row = (HfDifficultySettings*)hf->difficulty_row(11u);
        base_row = (const HfDifficultySettings*)g_ultrakill.d11_baseline;
    }
    if (!active_row) return;

    (void)base_row;
    if (close_valve) {
        if (!g_ultrakill.director_valve_closed) {
            UltrakillCloseDirectorRow(active_row);
            g_ultrakill.director_valve_closed = 1;
        }
    } else if (g_ultrakill.director_valve_closed) {
        for (int f = 0; f < 3; ++f) {
            active_row->patrol_cap[f] = UK_D12_PATROL_CAP;
            active_row->patrol_interval[f] = UK_D12_PATROL_INTERVAL_S;
        }
        active_row->encounter_points = UK_D12_ENCOUNTER_POINTS;
        active_row->spawner_cooldown = UK_D12_SPAWNER_COOLDOWN_S;
        uint32_t reinf_cap = UK_D12_REINFORCE_CAP;
        memcpy((uint8_t*)active_row + UK_DIFF_REINFORCE_CAP_OFF, &reinf_cap, sizeof reinf_cap);
        g_ultrakill.director_valve_closed = 0;
    }
}

static void UltrakillSyncMissionTheater(uintptr_t gbase, uintptr_t director, float dt)
{
    int native_raw[3]={0}, native_deferred[3]={0};
    int have_native_share=ChaosCloneWarsD12Active() && g_native_faction>=0 && g_native_faction<3 &&
        D12HostRatioView(native_raw,native_deferred);
    int native_count=have_native_share?native_raw[g_native_faction]+native_deferred[g_native_faction]:0;
    /* Observe HellForge Level 11/12 2.0x generated playable & border radii (~780 m playable / 1,022 m border)
     * without shrinking or overwriting lg+0x2D70! */
    uintptr_t ctx = 0, lg = 0;
    uint32_t mode = 0;
    if (ReadPtr(gbase + UK_CONTEXT_RVA, &ctx) && ReadPtr(ctx + UK_CONTEXT_LG_OFF, &lg) &&
        ReadMem(lg + UK_LG_MODE_OFF, &mode, 4) && mode == 3u) {
        float cur_r = 0.0f, border_r = 0.0f;
        if (ReadMem(lg + UK_LG_PLAYABLE_RADIUS_OFF, &cur_r, 4) &&
            ReadMem(lg + UK_LG_BORDER_RADIUS_OFF, &border_r, 4) &&
            isfinite(cur_r) && isfinite(border_r) && cur_r > 0.25f && border_r >= 0.45f) {
            if (fabsf(cur_r - g_ultrakill.live_radius_factor) > 0.005f) {
                float rm = cur_r * 1024.0f;
                float area = 3.14159265f * rm * rm * 1e-6f;
                hf->log(self, "CHAOS_ULTRAKILL_AREA: radius_factor=%.3f radius_m=%.1f area_km2=%.2f border_m=%.1f",
                        (double)cur_r, (double)rm, (double)area, (double)(border_r * 1024.0f));
            }
            g_ultrakill.live_radius_factor = cur_r;
        }
    }

    /* Tight Director patrol & reinforcement valve (<= 560 true walking AI):
     * Close native patrol/traveller/straggler caps and zero reinforce_budget whenever true walking AI >= 480
     * (or EM free slots < 256) so D12 outposts + Pelicans NEVER approach the 1,024 GwNav::Bot ceiling
     * while 700-850 static map entities in EntityManager never falsely choke spawns. */
    if (g_em_snap.valid &&
        (g_em_snap.walking_ai_slots >= UK_DIRECTOR_VALVE_STOP_WALKING ||
         (have_native_share && native_count >= 240) ||
         g_em_snap.free_slots < UK_EM_RESERVE_SLOTS)) {
        UltrakillSyncDirectorPatrolValve(1);
        if (director) {
            float cur_budget = 0.0f;
            if (ReadMem(director + UK_DIR_REINFORCE_BUDGET_OFF, &cur_budget, 4) &&
                isfinite(cur_budget) && cur_budget > 0.0f) {
                uint32_t zero_bits = 0u;
                ChaosWriteDataU32(director + UK_DIR_REINFORCE_BUDGET_OFF, zero_bits);
            }
        }
    } else if (g_em_snap.valid &&
               (!have_native_share || native_count <= 220) &&
               g_em_snap.walking_ai_slots <= UK_DIRECTOR_VALVE_RESUME_WALKING &&
               g_em_snap.free_slots >= UK_EM_RESERVE_SLOTS + 64u) {
        UltrakillSyncDirectorPatrolValve(0);
        g_ultrakill.budget_refresh_s -= dt;
        if (g_ultrakill.budget_refresh_s <= 0.0f) {
            g_ultrakill.budget_refresh_s = 4.0f;
            float cur_budget = 0.0f;
            if (director &&
                ReadMem(director + UK_DIR_REINFORCE_BUDGET_OFF, &cur_budget, 4) &&
                isfinite(cur_budget) && cur_budget < 500.0f) {
                float topup = 750.0f;
                uint32_t bits = 0;
                memcpy(&bits, &topup, 4);
                ChaosWriteDataU32(director + UK_DIR_REINFORCE_BUDGET_OFF, bits);
            }
        }
    }
}

static int ProjectileExecuted(int result)
{
    /* WAITING must be retried; QUEUED has no synchronous execution result. */
    return result == HF_ACT_DONE || result == HF_ACT_REQUESTED;
}

static void ServiceVirtualBattalions(uintptr_t gbase, int native, int diff,
                                     const float (*players)[3], int living, float dt)
{
    if (living <= 0) return;
    const uint32_t march_epoch = g_mission_epoch;
    int live_diff = ChaosLiveMissionDifficulty(gbase);
    if (march_epoch != g_mission_epoch) return;
    int want_virtual = UltrakillTargetVirtualUnitsForDiff(&g_host_opts, live_diff);
    float salvo_rate = 3.5f;
    if (g_host_opts.director_mode != CD_DIRECTOR_STANDARD) {
        int arc_lull = 0;
        CdCampaignPhase arc_phase = cd_resolve_campaign_phase(clock_state.age, g_extraction != 0, &arc_lull);
        want_virtual = cd_director_scale_virtual_budget(g_host_opts.director_mode, want_virtual,
                                                        arc_phase, arc_lull, &g_adaptive_frontline);
        if (g_host_opts.director_mode == CD_DIRECTOR_ADAPTIVE_FRONTLINE) {
            salvo_rate *= cd_adaptive_perf_scale(g_adaptive_frontline.frame_dt_ema_s);
        }
    }
    float max_map_r = (g_ultrakill.live_radius_factor > 0.40f && g_ultrakill.live_radius_factor <= 1.05f)
                      ? (g_ultrakill.live_radius_factor * 1024.0f - 25.0f)
                      : 755.0f;
    if (max_map_r < 320.0f) max_map_r = 320.0f;
    if (max_map_r > 960.0f) max_map_r = 960.0f;

    g_ultrakill.salvo_budget_tokens += dt * salvo_rate;
    if (g_ultrakill.salvo_budget_tokens > 3.0f) g_ultrakill.salvo_budget_tokens = 3.0f;
    uint32_t reserve_floor = g_em_snap.gwnav_reserve ? g_em_snap.gwnav_reserve : UK_EM_RESERVE_SLOTS;
    int can_fire_proj = (hf && hf->size >= offsetof(HfApi, spawn_projectile) + sizeof(hf->spawn_projectile) &&
                         hf->spawn_projectile != NULL &&
                         g_em_snap.valid && g_em_snap.free_slots >= reserve_floor);

    uint32_t active_regs = 0u, active_units = 0u;
    int first_free = -1;
    int last_enemy_idx = -1, last_clone_idx = -1;
    /* Maintain the co-op latch even with only distant or allied groups.
     * Do not cache any admission, role, difficulty or readiness result. */
    if (config.enabled) ChaosUpdateCoopSeenInMission(gbase);
    if (march_epoch != g_mission_epoch) return;

    for (uint32_t i = 0; i < UK_MAX_VIRTUAL_BATTALIONS; i++) {
        ChaosVirtualBattalion* b = &g_ultrakill.battalions[i];
        if (!b->active) {
            if (first_free < 0) first_free = (int)i;
            continue;
        }
        b->ttl -= dt;
        if (b->ttl <= 0.0f || b->unit_count == 0u) {
            b->active = 0u;
            if (first_free < 0) first_free = (int)i;
            continue;
        }

        b->pos[0] += b->vel[0] * dt;
        b->pos[1] += b->vel[1] * dt;

        /* Clamp inside walkable planet disk */
        float r2_origin = b->pos[0] * b->pos[0] + b->pos[1] * b->pos[1];
        if (r2_origin > max_map_r * max_map_r) {
            float inv = max_map_r / sqrtf(r2_origin);
            b->pos[0] *= inv;
            b->pos[1] *= inv;
            b->vel[0] = -b->vel[0];
            b->vel[1] = -b->vel[1];
        }

        float nearest_d2 = 1e30f;
        int nearest_p = 0;
        for (int p = 0; p < living; p++) {
            float dx = b->pos[0] - players[p][0];
            float dy = b->pos[1] - players[p][1];
            float d2 = dx * dx + dy * dy;
            if (d2 < nearest_d2) { nearest_d2 = d2; nearest_p = p; }
        }

        /* Only an enemy inside the actual promotion radius can become a
         * physical group. Keep marching, firing and counting everyone else.
         * Each eligible offer still gets fresh readiness and grace checks. */
        const float promo_r = 135.0f + 55.0f * (ChaosCurrentMapScale(gbase) - 1.0f);
        if (march_epoch != g_mission_epoch) return;
        if (b->faction < CHAOS_FACTIONS && nearest_d2 < promo_r * promo_r) {
            int eff_native = (native >= 0) ? native : g_native_faction;
            int fac_ready = g_rosters_loaded[b->faction] &&
                            (((int)b->faction == eff_native) ||
                             (g_faction_resident[b->faction] && PeersReadyForFaction(gbase, (int)b->faction)));
            if (march_epoch != g_mission_epoch) return;
            const int in_grace = config.enabled && ChaosD12GroundGraceActive(gbase);
            if (march_epoch != g_mission_epoch) return;
            int res_total = g_tracker.reserved[0] + g_tracker.reserved[1] + g_tracker.reserved[2];
            uint32_t res_walk = (res_total > 0) ? (uint32_t)res_total : 0u;
            if (config.enabled && !in_grace && fac_ready &&
                !ChaosDeferCarrierProbe(gbase, b->faction) &&
                ChoosePhysicalTheaterPopulationFaction(gbase, eff_native, diff, 20) == (int)b->faction &&
                march_epoch == g_mission_epoch &&
                g_tracker.mission_spawned + (int)g_spawn_queue.count + 24 <= config.mission_budget &&
                g_spawn_queue.count + 24u < UK_SPAWN_QUEUE_CAP &&
                g_em_snap.valid &&
                g_em_snap.free_slots >= reserve_floor + 28u &&
                g_em_snap.walking_ai_slots + g_spawn_queue.count + res_walk + 24u <= (UK_MAX_WALKING_AI_CAP - UK_DROPSHIP_WALKING_RESERVE)) {
                uintptr_t promo_dir = 0u;
                (void)ReadDirectorContext(gbase, &promo_dir, NULL, NULL);
                int partial=D12PartialCardinalityScope(gbase);
                if (march_epoch!=g_mission_epoch) return;
                int swarm_n=partial ? (int)b->unit_count : (b->unit_count>=18u ? (int)b->unit_count : 20);
                const int offer_scope=partial || b->faction==CHAOS_BUGS;
                const ChaosMarchOffer offer={b,*b,march_epoch};
                float site[3];memcpy(site,b->pos,sizeof site);
                int valid_site=1;
                if(b->faction!=CHAOS_BUGS){
                    uintptr_t em=0;
                    float seed[3]={site[0],site[1],players[nearest_p][2]};
                    valid_site=ReadPtr(gbase+CHAOS_ENCOUNTER_RVA,&em);
                    if(valid_site)CallProjectAnchor(gbase,(void*)em,site,seed);
                    if(!ChaosMarchCurrent(&offer))return;
                    valid_site=valid_site && ChaosNearSource(site,seed,36,42) &&
                        ChaosAnchorValidRange(site,players[nearest_p],players,living,65,275,65,42);
                }
                int promoted=valid_site ? ChaosDispatchDiegeticPlatoonFrom(gbase,promo_dir,(int)b->faction,diff,swarm_n,
                    NULL,0u,players,NULL,living,site,players[nearest_p],0,0,offer_scope ? &offer : NULL,NULL) : 0;
                if (march_epoch!=g_mission_epoch || (offer_scope && !ChaosMarchCurrent(&offer))) return;
                if (promoted > 0) {
                    if ((int)b->faction != eff_native) g_last_foreign_faction = (int)b->faction;
                    g_ultrakill.promotions_total += (uint32_t)promoted;
                    if (partial && (uint32_t)promoted<b->unit_count) {
                        b->unit_count-=(uint8_t)promoted;
                        /* This remainder is still marching. Count it before the
                         * replenish pass so the theater never replaces it twice. */
                        ++active_regs;
                        active_units += b->unit_count;
                    } else b->active = 0u;
                    continue;
                }
            }
        }

        if (march_epoch != g_mission_epoch) return;

        /* Steer into the visible 150..365 m battle ring framing the squad */
        if (nearest_d2 > 1.0f) {
            float dist = sqrtf(nearest_d2);
            float dir_x = (players[nearest_p][0] - b->pos[0]) / dist;
            float dir_y = (players[nearest_p][1] - b->pos[1]) / dist;
            float tangent_x = -dir_y;
            float tangent_y = dir_x;
            float radial = (dist > 365.0f) ? 3.2f : (dist < 150.0f ? -2.6f : 0.4f);
            float swirl = (b->faction == UK_VIRTUAL_FACTION_CLONES) ? 2.2f : -2.2f;
            b->vel[0] = dir_x * radial + tangent_x * swirl;
            b->vel[1] = dir_y * radial + tangent_y * swirl;
        }

        b->fire_cooldown -= dt;
        if (b->faction == UK_VIRTUAL_FACTION_CLONES) last_clone_idx = (int)i;
        else last_enemy_idx = (int)i;

        /* Exchange visible non-explosive laser salvos strictly inside 140..380 m around the squad */
        if (can_fire_proj && b->fire_cooldown <= 0.0f && g_ultrakill.salvo_budget_tokens >= 1.0f &&
            nearest_d2 >= 140.0f * 140.0f && nearest_d2 <= 380.0f * 380.0f) {
            int opp_idx = (b->faction == UK_VIRTUAL_FACTION_CLONES) ? last_enemy_idx : last_clone_idx;
            if (opp_idx >= 0 && g_ultrakill.battalions[opp_idx].active) {
                const ChaosVirtualBattalion* opp = &g_ultrakill.battalions[opp_idx];
                float dx = opp->pos[0] - b->pos[0];
                float dy = opp->pos[1] - b->pos[1];
                float len2d = sqrtf(dx * dx + dy * dy);
                if (len2d >= 20.0f && len2d <= 280.0f) {
                    float base_z = players[nearest_p][2] + 12.0f;
                    if (base_z < 16.0f) base_z = 16.0f;
                    float muzzle[3] = {b->pos[0], b->pos[1], base_z};
                    float dir[3] = {dx / len2d, dy / len2d, -0.03f};
                    uint32_t proj = (b->faction == UK_VIRTUAL_FACTION_CLONES)
                                    ? HF_PROJECTILE_LAS12_SAI
                                    : HF_PROJECTILE_LAS58_TALON;
                    int fired = ChaosAutoPayload(0,b->faction==UK_VIRTUAL_FACTION_CLONES,0,0,proj,muzzle,dir,"regiment");
                    if (march_epoch != g_mission_epoch) return;
                    g_ultrakill.salvo_budget_tokens -= 1.0f;
                    if (ProjectileExecuted(fired)) ++g_ultrakill.salvos_fired_total;
                    b->fire_cooldown = 1.05f + (float)(NextRand() % 800u) * 0.001f;
                }
            }
        }

        ++active_regs;
        active_units += b->unit_count;
    }

    /* Spawn up to 8 new outer-ring regiments per tick in the 145..375 m ring until virtual force meets target */
    int spawns_left = 8;
    while ((int)active_units < want_virtual && spawns_left-- > 0) {
        int slot = -1;
        for (uint32_t i = (first_free >= 0 ? (uint32_t)first_free : 0u); i < UK_MAX_VIRTUAL_BATTALIONS; i++) {
            if (!g_ultrakill.battalions[i].active) { slot = (int)i; first_free = (int)i + 1; break; }
        }
        if (slot < 0) break;

        int pi = (int)(NextRand() % (uint32_t)living);
        float angle = (float)(NextRand() % 3600u) * (3.14159265f / 1800.0f);
        float radius = 145.0f + (float)(NextRand() % 230u); /* 145..375 m visible horizon ring */
        float px = players[pi][0] + radius * cosf(angle);
        float py = players[pi][1] + radius * sinf(angle);
        float r2 = px * px + py * py;
        if (r2 > max_map_r * max_map_r) {
            float inv = (max_map_r - 20.0f) / sqrtf(r2);
            px *= inv;
            py *= inv;
        }

        ChaosVirtualBattalion* nb = &g_ultrakill.battalions[slot];
        memset(nb, 0, sizeof *nb);
        nb->active = 1u;
        unsigned clone_share = (g_host_opts.director_mode == CD_DIRECTOR_BEHIND_ENEMY_LINES) ? 12u : 40u;
        if ((NextRand() % 100u) < clone_share) {
            nb->faction = UK_VIRTUAL_FACTION_CLONES;
        } else {
            unsigned mix = NextRand() % 100u;
            int ef = mix < 80u ? native : (native + (mix < 90u ? 1 : 2)) % CHAOS_FACTIONS;
            nb->faction = (uint8_t)((ef >= 0 && ef < CHAOS_FACTIONS) ? ef : 0);
        }
        nb->unit_count = (uint8_t)(10u + (NextRand() % 5u));
        nb->pos[0] = px;
        nb->pos[1] = py;
        nb->pos[2] = players[pi][2] + 2.0f;
        nb->fire_cooldown = 0.25f + (float)(NextRand() % 900u) * 0.001f;
        nb->ttl = 65.0f + (float)(NextRand() % 40u);
        ++active_regs;
        active_units += nb->unit_count;
    }

    if (g_host_opts.director_mode != CD_DIRECTOR_STANDARD && (int)active_units > want_virtual + 24) {
        for (uint32_t i = 0; i < UK_MAX_VIRTUAL_BATTALIONS && (int)active_units > want_virtual; ++i) {
            ChaosVirtualBattalion* b = &g_ultrakill.battalions[i];
            if (!b->active || b->engaged) continue;
            active_units = (active_units >= b->unit_count) ? (active_units - b->unit_count) : 0u;
            if (active_regs > 0u) --active_regs;
            b->active = 0u;
        }
    }

    g_ultrakill.virtual_regiments_active = active_regs;
    g_ultrakill.virtual_units_total = active_units;
}

/* ---- Deliverable 5A: Periodic Friendly Eagle Storm & Enemy Gunship Strafing Runs (D11 & D12) ------------------- */

/* Requests & verifies auxiliary mission package bundles strictly via refmap-checked CallPkgRequest + ChaosRecordOwnedPkg
 * (never hf->load_package, avoiding both 60 Hz non-catalogue log floods and permanent session package leaks). */
static int ChaosEnsureOwnedAuxBundle(uintptr_t gbase, uintptr_t ebase, size_t esize,
                                     const uint64_t* pkgs, int pkg_count,
                                     int* io_requested, int* io_resident)
{
    if (package_request_active || !ChaosWorkOpen() || !pkgs || pkg_count<1 ||
        pkg_count>CHAOS_MAX_AUX_BUNDLE_PKGS) return 0;
    if (*io_resident) return 1;
    const uint32_t owner_epoch=g_mission_epoch;
    uint64_t unique_pkgs[CHAOS_MAX_AUX_BUNDLE_PKGS];
    int unique_cnt = 0;
    for (int i = 0; i < pkg_count; ++i) {
        uint64_t pid = pkgs[i];
        if (pid == 0ULL || pid == ~0ULL) continue;
        int dup = 0;
        for (int j = 0; j < unique_cnt; ++j) {
            if (unique_pkgs[j] == pid) { dup = 1; break; }
        }
        if (!dup && unique_cnt < CHAOS_MAX_AUX_BUNDLE_PKGS) {
            unique_pkgs[unique_cnt++] = pid;
        }
    }
    if (unique_cnt == 0) return 0;

    if (!*io_requested && gbase && g_pins_ok) {
        uintptr_t pkg_sys = 0, map_addr = 0;
        uint32_t map_cap = 0;
        uint64_t empty_key = 0;
        uint8_t* map_buf = ChaosReadRefMapBuffer(gbase, &pkg_sys, &map_addr, &map_cap, &empty_key);
        if (g_ship_release_retries && g_chaos_owned_pkg_count) return 0;
        if (map_buf && pkg_sys) {
            int all_handled = 1;
            if (!ChaosStreamCurrent(owner_epoch)) return 0;
            for (int k = 0; k < unique_cnt; ++k) {
                uint64_t pid = unique_pkgs[k];
                if (ChaosOwnsPkg(pid)) continue;
                uint32_t used = 0, slot_idx = 0xFFFFFFFFu;
                uint64_t refcnt = 0ULL;
                int already = 0;
                if (!ChaosRefMapInspect(map_buf, map_cap, empty_key, pid, &used, &already, &slot_idx, &refcnt)) {
                    all_handled = 0;
                    break;
                }
                if (!ChaosStreamCurrent(owner_epoch) ||
                    !ChaosRequestMissionPackage(gbase,pkg_sys,pid)) return 0;
                if (!ChaosRefreshRefMap(gbase,pkg_sys,map_addr,map_cap,empty_key,map_buf)) {
                    all_handled = 0;
                    break;
                }
            }
            if (all_handled) *io_requested = 1;
        }
    }

    if (*io_requested) {
        int ready = CallPkgsIdle(gbase) != 0;
        if (!ChaosStreamCurrent(owner_epoch)) return 0;
        for (int k = 0; ready && k < unique_cnt; ++k) {
            if (PackageStateExe(ebase, esize, unique_pkgs[k]) != 2) ready = 0;
        }
        if (ready && ChaosStreamCurrent(owner_epoch)) {
            *io_resident = 1;
            return 1;
        }
    }
    return 0;
}

/* SDK load_package retains a session reference. Use the same capped
 * mission ledger as transport, even for a payload shared by many rounds. */
static int ChaosPayloadPackage(uint64_t id)
{
    if (!ChaosWorkOpen() || !id || id==UINT64_MAX || !g_pins_ok || package_request_active) return 0;
    size_t esize=0;
    uintptr_t gbase=GameBase(NULL), ebase=ExeBase(&esize);
    if (!gbase || !ebase || !esize) return 0;
    uintptr_t owner=0;
    if (g_ship_release_retries || !ReadPtr(gbase+CHAOS_PKG_SYSTEM_RVA,&owner) ||
        (g_chaos_owned_pkg_count && owner!=g_chaos_owned_pkg_system)) return 0;
    int requested=ChaosOwnsPkg(id),resident=0;
    if (ChaosEnsureOwnedAuxBundle(gbase,ebase,esize,&id,1,&requested,&resident))
        return HF_PACKAGE_RESIDENT;
    return requested ? HF_PACKAGE_LOADING : 0;
}

static int ChaosBuildAtteBundle(uintptr_t gbase, uint64_t out_pkgs[CHAOS_MAX_AUX_BUNDLE_PKGS])
{
    int n = 0;
    if (gbase && g_pins_ok) {
        const uint8_t* rec = CallLookupEntityPkgs(gbase, CHAOS_ENTITY_EXO49_ATTE);
        if (rec) {
            uint64_t p0 = 0ULL, p1 = 0ULL;
            if (ReadMem((uintptr_t)rec + 8u, &p0, 8) && p0 != 0ULL && p0 != ~0ULL) out_pkgs[n++] = p0;
            if (ReadMem((uintptr_t)rec + 16u, &p1, 8) && p1 != 0ULL && p1 != ~0ULL) out_pkgs[n++] = p1;
        }
    }
    out_pkgs[n++] = CHAOS_PKG_COMBAT_WALKER;
    out_pkgs[n++] = CHAOS_PKG_EXO49_ATTE;
    return n;
}

static int ChaosPointClearOfPlayers(const float pt[3], const float (*players)[3], int living, float min_r)
{
    float r2 = min_r * min_r;
    for (int i = 0; i < living; ++i) {
        float dx = pt[0] - players[i][0];
        float dy = pt[1] - players[i][1];
        if (!isfinite(dx) || !isfinite(dy) || !isfinite(players[i][2]) || dx * dx + dy * dy < r2) return 0;
    }
    return 1;
}

static int ChaosPickAirRunTargetWithIdentity(uintptr_t gbase, const float (*players)[3], int living,
                                 float min_r, float max_r, float min_clear_r,
                                 float out_pos[3], float out_dir[2], uint32_t* tracked)
{
    if (tracked) *tracked=0;
    if (living <= 0) return 0;
    /* Prefer a live tracked enemy inside min_r..max_r relative to the NEAREST living co-op player */
    int limit = (g_tracker.high_water > 0 && g_tracker.high_water <= CHAOS_MAX_TRACKED)
                ? g_tracker.high_water : CHAOS_MAX_TRACKED;
    for (int i = 0; i < limit; ++i) {
        if (!g_tracker.units[i].active) continue;
        float epos[3];
        const uint32_t selected=g_tracker.units[i].entity;
        if (!EntityPosition(gbase, selected, epos)) continue;
        if (!ChaosPointClearOfPlayers(epos, players, living, min_clear_r)) continue;
        float best_d2 = 1e30f;
        int best_p = 0;
        for (int p = 0; p < living; ++p) {
            float pdx = epos[0] - players[p][0];
            float pdy = epos[1] - players[p][1];
            float pd2 = pdx * pdx + pdy * pdy;
            if (pd2 < best_d2) {
                best_d2 = pd2;
                best_p = p;
            }
        }
        if (best_d2 >= min_r * min_r && best_d2 <= max_r * max_r && best_d2 > 1.0f) {
            float dx = epos[0] - players[best_p][0];
            float dy = epos[1] - players[best_p][1];
            float d = sqrtf(best_d2);
            if (tracked) *tracked=selected;
            memcpy(out_pos, epos, 12);
            out_dir[0] = -dy / d;
            out_dir[1] = dx / d;
            return 1;
        }
    }

    uintptr_t em = 0;
    int has_em = ReadPtr(gbase + CHAOS_ENCOUNTER_RVA, &em);
    int pi = (int)(NextRand() % (uint32_t)living);
    for (int attempt = 0; attempt < 12; ++attempt) {
        float ang = (float)(NextRand() % 3600u) * (3.14159265f / 1800.0f);
        float rad = min_r + (float)(NextRand() % 1000u) * 0.001f * (max_r - min_r);
        float cand[3] = {
            players[pi][0] + rad * cosf(ang),
            players[pi][1] + rad * sinf(ang),
            players[pi][2]
        };
        if (has_em) {
            float proj[3] = {0.0f, 0.0f, 0.0f};
            CallProjectAnchor(gbase, (void*)em, proj, cand);
            if (isfinite(proj[0]) && isfinite(proj[1]) && isfinite(proj[2]) &&
                !(proj[0] == 0.0f && proj[1] == 0.0f && proj[2] == 0.0f)) {
                memcpy(cand, proj, 12);
            }
        }
        if (!ChaosPointClearOfPlayers(cand, players, living, min_clear_r)) continue;
        memcpy(out_pos, cand, 12);
        out_dir[0] = -sinf(ang);
        out_dir[1] = cosf(ang);
        return 1;
    }
    return 0;
}

static int ChaosPickAirRunTarget(uintptr_t gbase, const float (*players)[3], int living,
                                 float min_r, float max_r, float min_clear_r,
                                 float out_pos[3], float out_dir[2])
{
    return ChaosPickAirRunTargetWithIdentity(gbase,players,living,min_r,max_r,min_clear_r,out_pos,out_dir,NULL);
}

static int ChaosBuildEagleAirBundle(uintptr_t gbase, uint64_t out_pkgs[CHAOS_MAX_AUX_BUNDLE_PKGS])
{
    int n = 0;
    out_pkgs[n++] = CHAOS_PKG_EAGLE_BASE;
    if (gbase && g_pins_ok) {
        const uint64_t ents[2] = {CHAOS_ENTITY_EAGLE_STORM, CHAOS_ENTITY_EAGLE_AIRSTRIKE};
        for (int e = 0; e < 2 && n + 1 < CHAOS_MAX_AUX_BUNDLE_PKGS; ++e) {
            const uint8_t* rec = CallLookupEntityPkgs(gbase, ents[e]);
            if (!rec) continue;
            uint64_t p0 = 0ULL, p1 = 0ULL;
            if (ReadMem((uintptr_t)rec + 8u, &p0, 8) && p0 != 0ULL && p0 != ~0ULL && n < CHAOS_MAX_AUX_BUNDLE_PKGS)
                out_pkgs[n++] = p0;
            if (ReadMem((uintptr_t)rec + 16u, &p1, 8) && p1 != 0ULL && p1 != ~0ULL && n < CHAOS_MAX_AUX_BUNDLE_PKGS)
                out_pkgs[n++] = p1;
        }
    }
    return n;
}

static int ChaosBuildGunshipBundle(uintptr_t gbase, uint64_t out_pkgs[CHAOS_MAX_AUX_BUNDLE_PKGS])
{
    int n = 0;
    if (gbase && g_pins_ok) {
        const uint8_t* rec = CallLookupEntityPkgs(gbase, CHAOS_ENTITY_GUNSHIP);
        if (rec) {
            uint64_t p0 = 0ULL, p1 = 0ULL;
            if (ReadMem((uintptr_t)rec + 8u, &p0, 8) && p0 != 0ULL && p0 != ~0ULL) out_pkgs[n++] = p0;
            if (ReadMem((uintptr_t)rec + 16u, &p1, 8) && p1 != 0ULL && p1 != ~0ULL) out_pkgs[n++] = p1;
        }
    }
    out_pkgs[n++] = kBaseFactionPackages[CHAOS_BOTS][0];
    out_pkgs[n++] = kBaseFactionPackages[CHAOS_BOTS][1];
    return n;
}



/* Reuse the same per-mission residency flags as ChaosEnsureOwnedAuxBundle
 * before resolving entity packages. Each bundle can become ready independently. */
static void ChaosWarmAirBundles(uintptr_t gbase, uintptr_t ebase, size_t esize, int empire_mode)
{
    const uint32_t air_epoch=g_mission_epoch;
    if (!g_air_runs.eagle_pkg_resident) {
        uint64_t eagle_pkgs[CHAOS_MAX_AUX_BUNDLE_PKGS];
        int eagle_cnt = ChaosBuildEagleAirBundle(gbase, eagle_pkgs);
        (void)ChaosEnsureOwnedAuxBundle(gbase, ebase, esize, eagle_pkgs, eagle_cnt,
                                        &g_air_runs.eagle_pkg_requested, &g_air_runs.eagle_pkg_resident);
        if (!ChaosStreamCurrent(air_epoch)) return;
    }
    if (!empire_mode && !g_air_runs.gunship_pkg_resident) {
        uint64_t gs_pkgs[CHAOS_MAX_AUX_BUNDLE_PKGS];
        int gs_cnt = ChaosBuildGunshipBundle(gbase, gs_pkgs);
        (void)ChaosEnsureOwnedAuxBundle(gbase, ebase, esize, gs_pkgs, gs_cnt,
                                        &g_air_runs.gunship_pkg_requested, &g_air_runs.gunship_pkg_resident);
    }
}

static int ChaosWarmWalkerBundle(uintptr_t gbase, uintptr_t ebase, size_t esize)
{
    if (g_atte.pkg_resident) return 1;
    uint64_t pkgs[CHAOS_MAX_AUX_BUNDLE_PKGS];
    int count = ChaosBuildAtteBundle(gbase, pkgs);
    return ChaosEnsureOwnedAuxBundle(gbase, ebase, esize, pkgs, count,
                                     &g_atte.pkg_requested, &g_atte.pkg_resident);
}

static void ChaosRecordNativeGunship(uint32_t eid)
{
    if (eid == 0u || eid == UINT32_MAX) return;
    for (int i = 0; i < CHAOS_MAX_CONCURRENT_GUNSHIPS; ++i) {
        if (g_air_runs.gunship_entities[i] == eid) return;
    }
    int free_idx = -1;
    for (int i = 0; i < CHAOS_MAX_TRACKED_NATIVE_GUNSHIPS; ++i) {
        if (g_native_gunships[i] == eid) return;
        if (g_native_gunships[i] == 0u && free_idx < 0) free_idx = i;
    }
    if (free_idx >= 0) g_native_gunships[free_idx] = eid;
}

static int ChaosCountLiveNativeGunships(uintptr_t gbase)
{
    (void)gbase;
    int live_cnt = 0;
    for (int i = 0; i < CHAOS_MAX_TRACKED_NATIVE_GUNSHIPS; ++i) {
        uint32_t eid = g_native_gunships[i];
        if (eid == 0u) continue;
        int is_chaos = 0;
        for (int k = 0; k < CHAOS_MAX_CONCURRENT_GUNSHIPS; ++k) {
            if (g_air_runs.gunship_entities[k] == eid) { is_chaos = 1; break; }
        }
        if (is_chaos || !EntityAlive(eid, NULL)) {
            g_native_gunships[i] = 0u;
            continue;
        }
        ++live_cnt;
    }
    if (g_em_snap.valid) {
        for (uint32_t s = 0u; s < g_em_snap.em_cap; ++s) {
            const uint8_t* p = g_em_snap.raw + (size_t)s * UK_EM_DESCRIPTOR_STRIDE;
            uint64_t res = 0ULL;
            uint32_t eid = 0u;
            memcpy(&res, p + 0u, 8u);
            if (res != CHAOS_ENTITY_GUNSHIP) continue;
            memcpy(&eid, p + 8u, 4u);
            if (!eid || eid == UINT32_MAX || eid == g_em_snap.invalid_entity) continue;
            int already = 0;
            for (int k = 0; k < CHAOS_MAX_CONCURRENT_GUNSHIPS; ++k) {
                if (g_air_runs.gunship_entities[k] == eid) { already = 1; break; }
            }
            for (int k = 0; !already && k < CHAOS_MAX_TRACKED_NATIVE_GUNSHIPS; ++k) {
                if (g_native_gunships[k] == eid) { already = 1; break; }
            }
            if (!already && EntityAlive(eid, NULL)) {
                ChaosRecordNativeGunship(eid);
                ++live_cnt;
            }
        }
    }
    return live_cnt;
}

static int SpawnEntityHullAtPose(uintptr_t gbase, uint64_t resource_id,
                                 const float pos[3], float heading_rad, uint32_t* out_eid)
{
    if (out_eid) *out_eid = 0u;
    if (!gbase || !g_pins_ok || !g_em_snap.valid || !g_em_snap.em_root || !resource_id) return 0;

    uint16_t ctor_ready = 1u;
#ifndef CHAOS_UNIT_TEST
    if (!ReadMem(g_em_snap.em_root + 0xF3F828u, &ctor_ready, sizeof ctor_ready) || ctor_ready != 1u) {
        return 0;
    }
#else
    (void)ctor_ready;
#endif
    memset(s_atte_spawn_ctx, 0, sizeof s_atte_spawn_ctx);
    memset(s_atte_spawn_creation, 0, sizeof s_atte_spawn_creation);
    s_atte_spawn_creation[0] = 1u;
    uint32_t unit_sentinel = 0x7FFFu;
    memcpy(s_atte_spawn_creation + 4u, &unit_sentinel, 4u);

    float c = cosf(heading_rad);
    float s = sinf(heading_rad);
    float transform[16] = {
        c,    s,    0.0f, 0.0f,
       -s,    c,    0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        pos[0], pos[1], pos[2], 1.0f
    };
    memcpy(s_atte_spawn_creation + 8u, transform, sizeof transform);
    void* ctx_ptr = s_atte_spawn_ctx;
    memcpy(s_atte_spawn_creation + 0x48u, &ctx_ptr, sizeof ctx_ptr);

    uint32_t cache_occ = 0u;
    if (!ChaosEnemyCache64Allows(gbase, resource_id, 0, &cache_occ)) {
        ++g_enemy_cache64.native_skips;
        if ((clock_state.age - g_enemy_cache64.last_skip_log_age >= 15.0 ||
             clock_state.age < g_enemy_cache64.last_skip_log_age) && hf && hf->log && self) {
            g_enemy_cache64.last_skip_log_age = clock_state.age;
            hf->log(self, "CHAOS_ENEMY_CACHE64_GUARD: action=skip_hull hash=0x%016llX occupied=%u/%u total_skips=%u",
                    (unsigned long long)resource_id, cache_occ, (unsigned)CHAOS_ENEMY_CACHE64_CAP,
                    g_enemy_cache64.native_skips);
        }
        return 0;
    }

    uint32_t spawned_eid = 0u;
    CallRequestEntitySpawn(gbase, &spawned_eid, resource_id, s_atte_spawn_creation);
    if (spawned_eid == 0u || spawned_eid == 0xFFFFFFFFu) return 0;
    if (out_eid) *out_eid = spawned_eid;
    return 1;
}

static int EntityHasResourceInEm(uint32_t eid, uint64_t expected_res);

static void ResolvePendingMigratedGunships(uintptr_t gbase, float dt)
{
    if (!Host()) return;
    for (int i = 0; i < CHAOS_MAX_CONCURRENT_GUNSHIPS; ++i) {
        if (g_air_runs.gunship_entities[i] == 0u && g_air_runs.gunship_net_ids[i] != 0u) {
            uint32_t resolved = ResolveSharedGunshipEntity(g_air_runs.gunship_net_ids[i]);
            if (resolved != 0u && EntityAlive(resolved, NULL)) {
                ChaosRefreshEmSnapshot(gbase, clock_state.age);
                if (g_em_snap.valid && EntityHasResourceInEm(resolved, CHAOS_ENTITY_GUNSHIP)) {
                    g_air_runs.gunship_entities[i] = resolved;
                    g_air_runs.gunship_net_ttl_s[i] = 0.0f;
                    g_shared_dirty = 1;
                    continue;
                }
            }
            g_air_runs.gunship_net_ttl_s[i] -= dt;
            if (g_air_runs.gunship_net_ttl_s[i] <= 0.0f) {
                g_air_runs.gunship_net_ids[i] = 0u;
                g_air_runs.gunship_net_ttl_s[i] = 0.0f;
                g_shared_dirty = 1;
            }
        }
    }
}

static void DespawnActiveGunships(uintptr_t gbase)
{
    uintptr_t em = 0;
    int is_host = Host();
    int have_em = (is_host && !g_air_runs.gunship_replica_only && gbase && g_pins_ok &&
                   hf && hf->read && ReadPtr(gbase + CHAOS_ENTITIES_RVA, &em));
    int changed = 0;
    for (int i = 0; i < CHAOS_MAX_CONCURRENT_GUNSHIPS; ++i) {
        uint32_t eid = g_air_runs.gunship_entities[i];
        if (eid != 0u && eid != 0xFFFFFFFFu) {
            if (have_em && EntityAuthorityAllowed(eid, 1u)) {
                CallRemoveEntity(gbase, (void*)em, eid);
            }
            g_air_runs.gunship_entities[i] = 0u;
            g_air_runs.gunship_net_ids[i] = 0u;
            g_air_runs.gunship_net_ttl_s[i] = 0.0f;
            changed = 1;
        } else if (!is_host) {
            g_air_runs.gunship_entities[i] = 0u;
            g_air_runs.gunship_net_ids[i] = 0u;
            g_air_runs.gunship_net_ttl_s[i] = 0.0f;
        }
    }
    if (is_host && changed) {
        g_shared_dirty = 1;
    }
}

static const char* ChaosSortieKindName(int kind)
{
    switch (kind) {
        case CHAOS_SORTIE_ARC170:      return "arc170";
        case CHAOS_SORTIE_YWING:       return "ywing";
        case CHAOS_SORTIE_VULTURE:     return "vulture";
        case CHAOS_SORTIE_TIE_FIGHTER: return "tie_fighter";
        case CHAOS_SORTIE_TIE_BOMBER:  return "tie_bomber";
        default:                       return "arc170";
    }
}

static float ChaosSortieDuration(int kind)
{
    if (kind == CHAOS_SORTIE_YWING || kind == CHAOS_SORTIE_TIE_BOMBER) return 4.60f;
    if (kind == CHAOS_SORTIE_VULTURE) return 4.40f;
    return 4.20f;
}

/* One atomic visual stream. Lua derives the marker from the spline midpoint minus low_alt. */
static int ChaosTryWriteAirSortiesState(unsigned mission_state)
{
    if (!air_sorties_path[0]) return 0;
    if (mission_state == 0u && !g_air_sorties_file_dirty) return 1;
    char tmp_path[2100];
    int tn = snprintf(tmp_path, sizeof tmp_path, "%s.tmp", air_sorties_path);
    if (tn <= 0 || (size_t)tn >= sizeof tmp_path) return 0;
    if (cd_get_file_mtime_100ns(tmp_path,NULL)<0 || cd_get_file_mtime_100ns(air_sorties_path,NULL)<0) return 0;
    FILE* f = fopen(tmp_path, "wb");
    if (!f) return 0;
    int ok = fprintf(f, "session=%lu\nstate=%u\n", token, mission_state) > 0;
    if (ok && mission_state == HF_STATE_MISSION) {
        for (int i = 0; ok && i < g_air_runs.sortie_ring_count; ++i) {
            const ChaosAirSortieCmd* c = &g_air_runs.sortie_ring[i];
            if (!c->seq) continue;
            if (c->kind == CHAOS_SORTIE_NONE) {
                ok = fprintf(f, "cancel=%u\n", c->seq) > 0;
                continue;
            }
            ok = fprintf(f, "s=%u,%s,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.2f\n",
                         c->seq, ChaosSortieKindName(c->kind),
                         (double)c->p0[0], (double)c->p0[1], (double)c->p0[2],
                         (double)c->pm[0], (double)c->pm[1], (double)c->pm[2],
                         (double)c->p1[0], (double)c->p1[1], (double)c->p1[2],
                         (double)c->dur_s) > 0;
        }
        if(ok && g_hull_feed)ok=fprintf(f,"hulls=%s\n",g_hull_feed==2?"isd":"venator")>0;
        ULONGLONG now=GetTickCount64();
        if (ok && g_capital_takedown_seq > 0u && now < g_capital_takedown_publish_until) {
            ok = fprintf(f, "takedown=%u,%u\n", g_capital_takedown_seq, g_capital_takedown_reason) > 0;
        }
        for(int i=0;ok && i<CHAOS_MAX_ORBITAL_ROUNDS;++i){
            const ChaosOrbitalSalvoRound *rd=&g_skybox_orbitals.rounds[i];
            if(rd->pulse && now<rd->pulse_until)
                ok=fprintf(f,"o=%u,%u,%u,%.2f,%.2f,%.2f\n",rd->pulse,rd->generation,rd->hull_id,
                           (double)rd->impact[0],(double)rd->impact[1],(double)rd->impact[2])>0;
        }
    }
    if (fflush(f) != 0) ok = 0;
    if (fclose(f) != 0) ok = 0;
    if (!ok || !MoveFileExA(tmp_path, air_sorties_path, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileA(tmp_path);
        return 0;
    }
    g_air_cancel_retries=g_air_clear_retries=0;
    g_air_sorties_file_dirty = (mission_state == HF_STATE_MISSION) ? 1 : 0;
    return 1;
}

/* Lua uses the process token across worlds. A reader can temporarily deny
 * replacement at a boundary. Retry only the empty state, even on the ship.
 * Any successful publication above supersedes this obligation. */
static int ChaosWriteAirSortiesState(unsigned mission_state)
{
    int ok=ChaosTryWriteAirSortiesState(mission_state);
    if(!mission_state)g_hull_feed=0;
    if(!mission_state && !ok && g_air_sorties_file_dirty)g_air_clear_retries=4;
    return ok;
}

/* A cancellation replaces only its own command in the bounded stream.
 * A prior climb or the next pass keeps its own sequence and TTL. */
static int ChaosCancelLocalVisual(uint32_t seq)
{
    if(!seq)return 0;
    for(int i=0;i<g_air_runs.sortie_ring_count;i++){
        ChaosAirSortieCmd* c=&g_air_runs.sortie_ring[i];
        if(c->seq!=seq)continue;
        c->kind=CHAOS_SORTIE_NONE;
        if(!ChaosWriteAirSortiesState(HF_STATE_MISSION)){
            g_air_cancel_retries=4;
            return 0;
        }
        return 1;
    }
    return 0;
}

/* Publishes a 3D aircraft dive + steep climb-out spline to ChaosAirSorties.values:
 *   - Friendly ARC-170 / Y-Wing / TIE: -420 m, z+160 -> 0 m, z+36 -> +650 m, z+280 (4.20s / 4.60s)
 *   - Enemy CIS Vulture Droid: slowed to 175 m/s (-310 m, z+135 -> 0 m, z+34 -> +460 m, z+245 over 4.40s)
 * Returns 0 (and leaves the sortie ring untouched) when the file could not be published. */
static int ChaosDispatchLuaAirSortie(int kind, const float target_pos[3], const float dir2d[2],
                                     float out_p0[3], float out_pm[3], float out_p1[3])
{
    if (!isfinite(target_pos[0]) || !isfinite(target_pos[1]) || !isfinite(target_pos[2]) ||
        !isfinite(dir2d[0]) || !isfinite(dir2d[1]))
        return 0;
    float dlen = sqrtf(dir2d[0] * dir2d[0] + dir2d[1] * dir2d[1]);
    float dx = (dlen > 0.01f) ? (dir2d[0] / dlen) : 1.0f;
    float dy = (dlen > 0.01f) ? (dir2d[1] / dlen) : 0.0f;
    int is_vulture  = (kind == CHAOS_SORTIE_VULTURE);
    float entry_d   = is_vulture ? 310.0f : 420.0f;
    float exit_d    = is_vulture ? 460.0f : 650.0f;
    float entry_alt = is_vulture ? 135.0f : 160.0f;
    float low_alt   = is_vulture ?  34.0f :  36.0f;
    float exit_alt  = is_vulture ? 245.0f : 280.0f;
    float dur_s     = ChaosSortieDuration(kind);

    ChaosAirSortieCmd cmd;
    memset(&cmd, 0, sizeof cmd);
    cmd.seq = ++g_air_sortie_seq;
    if (cmd.seq == 0u) cmd.seq = ++g_air_sortie_seq;
    cmd.kind = kind;
    cmd.p0[0] = target_pos[0] - dx * entry_d;
    cmd.p0[1] = target_pos[1] - dy * entry_d;
    cmd.p0[2] = target_pos[2] + entry_alt;
    cmd.pm[0] = target_pos[0];
    cmd.pm[1] = target_pos[1];
    cmd.pm[2] = target_pos[2] + low_alt;
    cmd.p1[0] = target_pos[0] + dx * exit_d;
    cmd.p1[1] = target_pos[1] + dy * exit_d;
    cmd.p1[2] = target_pos[2] + exit_alt;
    cmd.dur_s = dur_s;

    ChaosAirSortieCmd saved_ring[CHAOS_SORTIE_RING_CAP];
    int saved_count = g_air_runs.sortie_ring_count;
    memcpy(saved_ring, g_air_runs.sortie_ring, sizeof saved_ring);
    if (g_air_runs.sortie_ring_count < CHAOS_SORTIE_RING_CAP) {
        g_air_runs.sortie_ring[g_air_runs.sortie_ring_count++] = cmd;
    } else {
        for (int i = 1; i < CHAOS_SORTIE_RING_CAP; ++i) {
            g_air_runs.sortie_ring[i - 1] = g_air_runs.sortie_ring[i];
        }
        g_air_runs.sortie_ring[CHAOS_SORTIE_RING_CAP - 1] = cmd;
    }
    if (!ChaosWriteAirSortiesState(HF_STATE_MISSION)) {
        memcpy(g_air_runs.sortie_ring, saved_ring, sizeof saved_ring);
        g_air_runs.sortie_ring_count = saved_count;
        return 0;
    }

    if (out_p0) memcpy(out_p0, cmd.p0, 12);
    if (out_pm) memcpy(out_pm, cmd.pm, 12);
    if (out_p1) memcpy(out_p1, cmd.p1, 12);
    return 1;
}

static void ChaosEvalAirSplinePos(const float p0[3], const float pm[3], const float p1[3],
                                  float u, float out[3])
{
    if (u < 0.0f) u = 0.0f;
    if (u > 1.0f) u = 1.0f;
    float om = 1.0f - u;
    for (int a = 0; a < 3; ++a) {
        float c = 2.0f * pm[a] - 0.5f * (p0[a] + p1[a]);
        out[a] = om * om * p0[a] + 2.0f * om * u * c + u * u * p1[a];
    }
}

static const char* ChaosAirActionOutcome(int rc)
{
    switch (rc) {
    case HF_ACT_DONE: return "done_not_visual_proof";
    case HF_ACT_REQUESTED: return "requested_not_impact_proof";
    case HF_ACT_QUEUED: return "queued_not_execution_proof";
    case HF_ACT_WAITING: return "waiting";
    default: return "refused_or_unknown";
    }
}

/* A payload is linked to a unique ground marker and a resident visual
 * aircraft. The Lua producer renews a short lease after successful transforms. */
static uint64_t ChaosHullFileTime(void);
#ifdef CHAOS_UNIT_TEST
static int (*g_test_air_receipt)(unsigned,int);
#endif
/* The host checks once before each step. A failed check aborts the pass,
 * so there is at most one diagnostic per lease. Peer polling stays silent. */
static int ChaosAirReceiptDenied(unsigned seq,int report,const char* reason,uint64_t age)
{
    if(report && hf && hf->log && self)
        hf->log(self,"CHAOS_RECEIPT_DENIED: epoch=%u seq=%u reason=%s stale_age_ms=%llu",
                g_mission_epoch,seq,reason,(unsigned long long)(age/10000u));
    return 0;
}

static int ChaosAirActorPresentChecked(unsigned seq,int kind,int report)
{
#ifdef CHAOS_UNIT_TEST
    if (g_test_air_receipt) return g_test_air_receipt(seq,kind);
#endif
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!seq || !token || !air_receipt_path[0]) return ChaosAirReceiptDenied(seq,report,"uninitialized",0);
    if (!GetFileAttributesExA(air_receipt_path,GetFileExInfoStandard,&fa))
        return ChaosAirReceiptDenied(seq,report,"attributes_unavailable",0);
    if ((fa.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) ||
        fa.nFileSizeHigh || !fa.nFileSizeLow || fa.nFileSizeLow>512)
        return ChaosAirReceiptDenied(seq,report,"invalid_metadata",0);
    uint64_t stamp=((uint64_t)fa.ftLastWriteTime.dwHighDateTime<<32)|fa.ftLastWriteTime.dwLowDateTime;
    uint64_t now=ChaosHullFileTime();
    if (stamp<g_air_runs.strafe_started) return ChaosAirReceiptDenied(seq,report,"before_lease",0);
    if (now<stamp) return ChaosAirReceiptDenied(seq,report,"future_stamp",0);
    if (now-stamp>4500000ULL) return ChaosAirReceiptDenied(seq,report,"stale",now-stamp);
    HANDLE file=CreateFileA(air_receipt_path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                            NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if (file==INVALID_HANDLE_VALUE) return ChaosAirReceiptDenied(seq,report,"open_failed",0);
    char body[513],head[64],entry[72];
    DWORD got=0;
    BOOL ok=ReadFile(file,body,fa.nFileSizeLow,&got,NULL);
    CloseHandle(file);
    if (!ok || got!=fa.nFileSizeLow || memchr(body,0,got))
        return ChaosAirReceiptDenied(seq,report,"bad_read",0);
    body[got]=0;
    snprintf(head,sizeof head,"session=%lu\n",token);
    snprintf(entry,sizeof entry,"\nvisual=%u,%s\n",seq,ChaosSortieKindName(kind));
    if (strncmp(head,body,strlen(head))) return ChaosAirReceiptDenied(seq,report,"other_session",0);
    if (!strstr(body,"\ncomplete\n")) return ChaosAirReceiptDenied(seq,report,"incomplete",0);
    if (!strstr(body,entry)) return ChaosAirReceiptDenied(seq,report,"entry_missing",0);
    return 1;
}

static int ChaosAirActorPresent(unsigned seq,int kind)
{
    return ChaosAirActorPresentChecked(seq,kind,0);
}

#include "air_visual.h"

static void ChaosAirPassResult(const char* why)
{
    if(!g_air_runs.strafe_seq || !hf || !hf->log)return;
    hf->log(self,"CHAOS_AIR_RESULT: epoch=%u seq=%u marker=%u warning=%u reason=%s requested=%u waiting=%u refused=%u selection_exhausted=%u done=%u queued=%u impact_proven=0",
        g_mission_epoch,g_air_runs.strafe_seq,g_air_runs.marker_serial,g_air_runs.warning_serial,why,
        g_air_runs.pass_requested,g_air_runs.pass_waiting,g_air_runs.pass_refused,g_air_runs.pass_exhausted,g_air_runs.pass_done,g_air_runs.pass_queued);
}
static void ChaosAbortAirPass(uintptr_t gbase,const char* why)
{
    if(!g_air_runs.strafe_burst_rem)return;
    (void)gbase;
    unsigned seq=g_air_runs.strafe_seq;
    g_air_runs.strafe_burst_rem=0;
    if(!seq)return;
    if (Host()) {
        ChaosCheckAirMarker(g_air_runs.marker_serial,1);
        (void)ChaosCancelLocalVisual(seq);
    }
    ChaosAirPassResult(why);
    ChaosAirNoticeCancel(hf,self,!g_air_runs.strafe_is_friendly,g_air_runs.warning_serial,g_mission_epoch);
    hf->log(self,"CHAOS_AIR_CANCEL: seq=%u epoch=%u marker=%u reason=%s",seq,g_mission_epoch,g_air_runs.marker_serial,why);
    g_air_runs.strafe_seq=0;
}
/* A rejected step is terminal. A WAITING step is retried in place, before
 * advancing the counter. Never try later steps to recover a denied first one. */
static int ChaosStopOnAirRefusal(uintptr_t gbase)
{
    if(!g_air_runs.strafe_seq || !g_air_runs.pass_refused)return 0;
    int partial=(g_air_runs.pass_requested || g_air_runs.pass_done || g_air_runs.pass_queued);
    const char* reason=g_air_runs.pass_exhausted ?
        (partial?"emitter_lost_partial":"emitter_lost_before_request") :
        (partial?"payload_refused_partial":"payload_refused_before_request");
    ChaosAbortAirPass(gbase,reason);
    return 1;
}
/* Never draw the foot of a beam at flight altitude or guessed player height.
 * Both air passes and each individual orbital round need a current ground fix. */
static int AirVisualGround(uintptr_t gbase,float tpos[3],const float (*players)[3],int living,float clearance)
{
    uintptr_t em=0;
    float point[3]={0};
    if(!g_pins_ok || !players || living<=0 || !ReadPtr(gbase+CHAOS_ENCOUNTER_RVA,&em) ||
       !isfinite(tpos[0]) || !isfinite(tpos[1]) || !isfinite(tpos[2]))return 0;
    if(!CallProjectAnchor(gbase,(void*)em,point,tpos) || !ChaosWorkOpen())return 0;
    float dx=point[0]-tpos[0],dy=point[1]-tpos[1];
    if(dx*dx+dy*dy>25.f || fabsf(point[2]-tpos[2])>20.f ||
       !isfinite(point[0]) || !isfinite(point[1]) || !isfinite(point[2]) ||
       !(point[0] || point[1] || point[2]) ||
       !ChaosPointClearOfPlayers(point,players,living,clearance))return 0;
    memcpy(tpos,point,sizeof point);
    return 1;
}
static int ChaosBeginAirPass(uintptr_t gbase,int friendly,int kind,float tpos[3],const float tdir[2],
                             float start[3],float mid[3],float end[3],const float (*players)[3],int living)
{
    const char* deny=NULL;
    unsigned serial=0;
    if(kind==CHAOS_SORTIE_NONE)deny="no_hostile_aircraft_provider";
    else if(!g_air_runs.eagle_pkg_resident)deny="air_wing_not_resident";
    else if(!PeersReadyForAuxMask(gbase,CHAOS_RES_MASK_EAGLE))deny="peer_not_ready";
    else if(friendly!=(kind!=CHAOS_SORTIE_VULTURE))deny="wrong_marker_side";
    else if(g_air_notice_screen<=0)deny="hud_unavailable";
    else if(ChaosAirTerminalPending())deny="previous_remote_close_pending";
    else if(!ChaosAirSourceReady(friendly))deny="no_verified_emitter";
    else if(!AirVisualGround(gbase,tpos,players,living,friendly?36.0f:24.0f))deny="marker_not_grounded";
    else {
        g_air_runs.strafe_started=ChaosHullFileTime();
        if(!ChaosDispatchLuaAirSortie(kind,tpos,tdir,start,mid,end))deny="flight_publish_failed";
        else{
            serial=g_air_sortie_seq;
            if(!AirVisualStart(gbase,serial))deny="visual_sync_failed";
        }
    }
    if(deny){
        if(serial){
            ChaosCheckAirMarker(serial,1);
            (void)ChaosCancelLocalVisual(serial);
        }
        hf->log(self,"CHAOS_AIR_DENIED: friendly=%d epoch=%u reason=%s",friendly,g_mission_epoch,deny);
        return 0;
    }
    g_air_runs.marker_serial=serial;
    g_air_runs.warning_serial=0u;
    g_air_runs.pass_requested=g_air_runs.pass_waiting=g_air_runs.pass_refused=g_air_runs.pass_exhausted=g_air_runs.pass_done=g_air_runs.pass_queued=0;
    g_air_runs.strafe_seq=g_air_sortie_seq;
    hf->log(self,"CHAOS_AIR_LEASE: epoch=%u seq=%u marker=%u aircraft=%s friendly=%d lead=%.2f",
            g_mission_epoch,g_air_sortie_seq,serial,ChaosSortieKindName(kind),friendly,
            (double)(CHAOS_SORTIE_FIRE_START_U*ChaosSortieDuration(kind)));
    return 1;
}

/* Return the first failing predicate. A missing living-player sample
 * alone is not proof of a death or a host migration. */
static const char* ChaosAirStopReason(int authority, int on_ground, int living, int enabled)
{
    if (!authority) return "lost_authority";
    if (!on_ground) return "not_landed";
    if (!enabled) return "air_runs_disabled";
    if (living <= 0) return "no_living_players";
    return NULL;
}

/* External requests can synchronously retire a pass or clear the salvo.
 * A nested service can still cancel, but cannot start or service another
 * flight until this call returns. Do not write into its retired owner. */
static int g_flight_request_busy;
static int ChaosFlightRequest(ChaosOrbitalSalvoRound* round,int blast,int friendly,uint32_t type,
                              const float* pos,const float* dir,const char* name,int* outcome)
{
    const unsigned epoch=g_mission_epoch, seq=g_air_runs.strafe_seq;
    g_flight_request_busy=1;
    g_payload_round=round;
    int rc=ChaosAutoPayload(blast,friendly,0,0,type,pos,dir,name);
    g_payload_round=NULL;
    g_flight_request_busy=0;
    if(outcome)*outcome=rc;
    if(!ChaosStreamCurrent(epoch))return 0;
    return round ? round->active : (seq==g_air_runs.strafe_seq && g_air_runs.strafe_burst_rem>0);
}

static void ServiceTacticalAirRuns(uintptr_t gbase, uintptr_t ebase, size_t esize, int live_diff,
                                   const float (*living_pos)[3], int living_players, float dt)
{
    int is_host = Host();
    int empire_mode = (InterlockedCompareExchange(&g_empire_mode_active, 0, 0) != 0);
    if (is_host && landed) {
        ResolvePendingMigratedGunships(gbase, dt);
    }
    const char* stop_reason = ChaosAirStopReason(is_host, landed, living_players, config.air_runs_enabled);
    if (stop_reason) {
        ChaosAbortAirPass(gbase, stop_reason);
        if (is_host && !config.air_runs_enabled) {
            DespawnActiveGunships(gbase);
        }
        return;
    }
    if (live_diff < 11 && !ChaosIsUltrakillActiveInMission(gbase)) {
        ChaosAbortAirPass(gbase,"difficulty_changed");
        DespawnActiveGunships(gbase);
        return;
    }
    if (g_flight_request_busy) return;
    if (empire_mode) {
        DespawnActiveGunships(gbase);
    }

    ChaosRefreshEmSnapshot(gbase, clock_state.age);
    uint32_t reserve_floor = g_em_snap.gwnav_reserve ? g_em_snap.gwnav_reserve : UK_EM_RESERVE_SLOTS;
    int can_proj = (hf && hf->size >= offsetof(HfApi, spawn_projectile) + sizeof(hf->spawn_projectile) &&
                    hf->spawn_projectile != NULL &&
                    g_em_snap.valid && g_em_snap.free_slots >= reserve_floor + 8u);
    int can_expl = (hf && hf->size >= offsetof(HfApi, spawn_explosion) + sizeof(hf->spawn_explosion) &&
                    hf->spawn_explosion != NULL &&
                    g_em_snap.valid && g_em_snap.free_slots >= reserve_floor + 8u);

    const uint32_t bundle_epoch=g_mission_epoch;
    ChaosWarmAirBundles(gbase, ebase, esize, empire_mode);
    if (!ChaosStreamCurrent(bundle_epoch)) return;

    /* Prune destroyed / shot-down CIS HMP Gunships so replacements can patrol in */
    int active_gunships = 0;
    int free_gs_slot = -1;
    for (int i = 0; i < CHAOS_MAX_CONCURRENT_GUNSHIPS; ++i) {
        uint32_t eid = g_air_runs.gunship_entities[i];
        if (eid != 0u && eid != 0xFFFFFFFFu && EntityAlive(eid, NULL)) {
            ++active_gunships;
        } else if (eid == 0u && g_air_runs.gunship_net_ids[i] != 0u && g_air_runs.gunship_net_ttl_s[i] > 0.0f) {
            ++active_gunships;
        } else {
            if (eid != 0u || g_air_runs.gunship_net_ids[i] != 0u) g_shared_dirty = 1;
            g_air_runs.gunship_entities[i] = 0u;
            g_air_runs.gunship_net_ids[i] = 0u;
            g_air_runs.gunship_net_ttl_s[i] = 0.0f;
            if (free_gs_slot < 0) free_gs_slot = i;
        }
    }

    /* Drain 1:1 synchronized fighter cannon rakes + Y-Wing / Vulture ground blasts along the 3D dive spline.
     * Match menu_bridge.lua's frame-dt guard (dt <= 0 || dt > 0.25 -> 1/60s) so >250 ms hitches cannot separate muzzles. */
    float sortie_dt = (isfinite(dt) && dt > 0.0f && dt <= 0.25f) ? dt : (1.0f / 60.0f);
    if (g_air_runs.strafe_burst_rem > 0) {
        g_air_runs.strafe_age_s += sortie_dt;
        if (g_air_runs.strafe_age_s > 5.0f) {
            hf->log(self, "CHAOS_AIR_PAYLOAD_EXPIRED: run=%u friendly=%d profile=%d remaining=%d age=%.2f",
                g_air_runs.strafe_run_id, g_air_runs.strafe_is_friendly, g_air_runs.strafe_profile,
                g_air_runs.strafe_burst_rem, (double)g_air_runs.strafe_age_s);
            ChaosAbortAirPass(gbase,"payload_timeout");
        }
    }
    if (g_air_runs.strafe_burst_rem > 0) {
        g_air_runs.strafe_step_cd_s -= sortie_dt;
        if (g_air_runs.strafe_seq && g_air_runs.strafe_step_cd_s<=0.0f) {
            if (!ChaosCheckAirMarker(g_air_runs.marker_serial,0))
                ChaosAbortAirPass(gbase,"lost_warning");
            else if (!PeersReadyForAuxMask(gbase,CHAOS_RES_MASK_EAGLE))
                ChaosAbortAirPass(gbase,"peer_changed");
            else if (!AirVisualPeersReady(gbase,g_air_runs.strafe_seq))
                ChaosAbortAirPass(gbase,"peer_marker_unconfirmed");
            else if (!ChaosAirActorPresentChecked(g_air_runs.strafe_seq,g_air_runs.strafe_kind,1))
                ChaosAbortAirPass(gbase,"aircraft_or_marker_unconfirmed");
            else if(!g_air_visual.ready){
                g_air_visual.ready=1;
                hf->log(self,"CHAOS_VISUAL_RECEIPT: epoch=%u seq=%u marker=%u side=%s peer_gate=1 submitted=1 visible_proven=0",
                    g_mission_epoch,g_air_runs.strafe_seq,g_air_runs.marker_serial,g_air_runs.strafe_is_friendly?"blue":"red");
            }
        }
        while (g_air_runs.strafe_burst_rem > 0 && g_air_runs.strafe_step_cd_s <= 0.0f) {
            int step = g_air_runs.strafe_step_idx;
            int is_bomber = (g_air_runs.strafe_kind == CHAOS_SORTIE_YWING ||
                             g_air_runs.strafe_kind == CHAOS_SORTIE_TIE_BOMBER);
            g_air_runs.strafe_step_cd_s += is_bomber ? 0.11f : 0.08f;
            float along = ((float)step - 3.5f) * (is_bomber ? 6.5f : 4.5f);
            float impact[3] = {
                g_air_runs.strafe_start[0] + g_air_runs.strafe_dir[0] * along,
                g_air_runs.strafe_start[1] + g_air_runs.strafe_dir[1] * along,
                g_air_runs.strafe_start[2]
            };
            if (ChaosPointClearOfPlayers(impact, living_pos, living_players, 22.0f)) {
                float muzzle[3];
                if (g_air_runs.strafe_kind != CHAOS_SORTIE_NONE) {
                    /* Muzzle rides the aircraft: same elapsed-time parameter Lua animates with (minus its poll latency) */
                    float dur = (g_air_runs.strafe_dur_s > 0.1f) ? g_air_runs.strafe_dur_s : 1.75f;
                    float u_flt = (g_air_runs.strafe_age_s - CHAOS_SORTIE_LUA_LATENCY_S) / dur;
                    ChaosEvalAirSplinePos(g_air_runs.strafe_p0, g_air_runs.strafe_pm, g_air_runs.strafe_p1,
                                          u_flt, muzzle);
                } else {
                    float alt = g_air_runs.strafe_is_friendly ? 36.0f : 40.0f;
                    muzzle[0] = impact[0] - g_air_runs.strafe_dir[0] * 28.0f;
                    muzzle[1] = impact[1] - g_air_runs.strafe_dir[1] * 28.0f;
                    muzzle[2] = impact[2] + alt;
                }
                if (can_proj && (!g_air_runs.strafe_is_friendly || g_air_runs.strafe_profile == 0)) {
                    float dx = impact[0] - muzzle[0];
                    float dy = impact[1] - muzzle[1];
                    float dz = (impact[2] + 0.8f) - muzzle[2];
                    float len = sqrtf(dx * dx + dy * dy + dz * dz);
                    if (len > 1.0f) {
                        float dir[3] = {dx / len, dy / len, dz / len};
                        uint32_t proj = g_air_runs.strafe_is_friendly
                                        ? ((step & 1)
                                           ? HF_PROJECTILE_MG206_HEAVY_MACHINE_GUN
                                           : HF_PROJECTILE_LAS12_SAI)
                                        : HF_PROJECTILE_LAS58_TALON;
                        int fired;
                        if (!ChaosFlightRequest(NULL,0,g_air_runs.strafe_is_friendly,proj,muzzle,dir,"air-strafe",&fired)) return;
                        if ((fired == HF_ACT_WAITING && !g_air_runs.strafe_wait_logged) ||
                            (fired != HF_ACT_WAITING && (step == 0 || fired == 0)))
                            hf->log(self, "CHAOS_AIR_PAYLOAD: run=%u friendly=%d profile=%d step=%d kind=projectile type=%u rc=%d outcome=%s",
                                g_air_runs.strafe_run_id, g_air_runs.strafe_is_friendly,
                                g_air_runs.strafe_profile, step, proj, fired,
                                ChaosAirActionOutcome(fired));
                        if (ChaosStopOnAirRefusal(gbase)) break;
                        if (fired == HF_ACT_WAITING) {
                            g_air_runs.strafe_wait_logged = 1;
                            g_air_runs.strafe_step_cd_s = 0.1f;
                            break;
                        }
                    }
                }
                /* Y-Wing / TIE Bomber carpet bombing stick (4 HE blasts) + Vulture heavy strafe impacts (2 blasts) */
                if (can_expl) {
                    int drop_bomb = is_bomber && (step == 2 || step == 4 || step == 6 || step == 7) &&
                                    ChaosPointClearOfPlayers(impact, living_pos, living_players, 28.0f);
                    int vulture_blast = (g_air_runs.strafe_kind == CHAOS_SORTIE_VULTURE) && (step == 4 || step == 8) &&
                                        ChaosPointClearOfPlayers(impact, living_pos, living_players, 26.0f);
                    if (g_air_runs.strafe_is_friendly && g_air_runs.strafe_profile != 0) {
                        static const uint32_t payloads[8] = {0u,
                            HF_EXPLOSION_EAGLE_AIRSTRIKE_PAYLOAD_IMPACT,
                            HF_EXPLOSION_EAGLE_CLUSTER_BOMB_PAYLOAD_EXPIRY,
                            HF_EXPLOSION_EAGLE_NAPALM_AIRSTRIKE_PAYLOAD_IMPACT,
                            HF_EXPLOSION_EAGLE_SMOKE_STRIKE_PAYLOAD_IMPACT,
                            HF_EXPLOSION_EAGLE_110MM_ROCKET_PODS_PAYLOAD_IMPACT,
                            HF_EXPLOSION_EAGLE_500KG_BOMB_PAYLOAD_IMPACT,
                            HF_EXPLOSION_EAGLE_GAS_AIRSTRIKE_PAYLOAD_IMPACT};
                        int profile = g_air_runs.strafe_profile;
                        float clearance = profile == 6 ? 65.0f : 40.0f;
                        int release = profile == 6 ? step == 4 : (step == 2 || step == 4 || step == 6);
                        if (profile > 0 && profile < 8 && release &&
                            ChaosPointClearOfPlayers(impact, living_pos, living_players, clearance)) {
                            int rc;
                            if (!ChaosFlightRequest(NULL,1,1,payloads[profile],impact,NULL,"friendly-air",&rc)) return;
                            if (rc != HF_ACT_WAITING || !g_air_runs.strafe_wait_logged)
                                hf->log(self, "CHAOS_AIR_PAYLOAD: run=%u friendly=1 profile=%d step=%d kind=explosion type=%u rc=%d outcome=%s pos=(%.1f,%.1f,%.1f)",
                                    g_air_runs.strafe_run_id, profile, step, payloads[profile], rc,
                                    ChaosAirActionOutcome(rc),
                                    (double)impact[0], (double)impact[1], (double)impact[2]);
                            if (ChaosStopOnAirRefusal(gbase)) break;
                            if (rc == HF_ACT_WAITING) {
                                g_air_runs.strafe_wait_logged = 1;
                                g_air_runs.strafe_step_cd_s = 0.1f;
                                break; /* Retain step and impact while SDK loads this payload closure. */
                            }
                        }
                    } else if (!g_air_runs.strafe_is_friendly && (drop_bomb || vulture_blast)) {
                        if (!ChaosFlightRequest(NULL,1,0,HF_EXPLOSION_ORBITAL_120MM_HE_BARRAGE_SHELL_IMPACT_2,impact,NULL,"enemy-air",NULL)) return;
                        if (ChaosStopOnAirRefusal(gbase)) break;
                    }
                }
            }
            ++g_air_runs.strafe_step_idx;
            g_air_runs.strafe_wait_logged = 0;
            --g_air_runs.strafe_burst_rem;
            if(!g_air_runs.strafe_burst_rem && g_air_runs.strafe_seq){
                ChaosAirPassResult("finished");
                if(IsCoopHost())(void)AirVisualSend(AIR_VIS_DONE,g_air_runs.strafe_seq,NULL);
                g_air_visual.active=0;
                g_air_runs.strafe_seq=0;
            }
        }
    }

    /* Eight Eagle payload profiles, including Gas, through owned projectile/explosion APIs.
     * Never activate slotless native Eagle stratagems. */
    int cw_air_pacing = ChaosCloneWarsAirPacingActive();
    if (g_air_runs.friendly_cd_s <= 0.0f) {
        g_air_runs.friendly_cd_s = cw_air_pacing
                                   ? (3.5f + (float)(NextRand() % 21u) * 0.1f)
                                   : (1.1f + (float)(NextRand() % 7u) * 0.1f);
    } else {
        g_air_runs.friendly_cd_s -= dt;
        if (g_air_runs.friendly_cd_s <= 0.0f) {
            g_air_runs.friendly_cd_s = cw_air_pacing
                                       ? (11.5f + (float)(NextRand() % 46u) * 0.1f)
                                       : (2.8f + (float)(NextRand() % 14u) * 0.1f);
            float tpos[3], tdir[2];
            if (g_air_runs.strafe_burst_rem == 0 &&
                (ChaosAirProfileForRun(g_ultrakill.friendly_air_runs_total) == 0 ? can_proj : can_expl) &&
                g_em_snap.valid && g_em_snap.free_slots >= reserve_floor + 12u &&
                ChaosPickAirRunTarget(gbase, living_pos, living_players, 48.0f, 118.0f, 36.0f, tpos, tdir)) {
                int profile = ChaosAirProfileForRun(g_ultrakill.friendly_air_runs_total);
                int use_bomber = (profile != 0 && profile != 5);
                int skind = empire_mode
                            ? (use_bomber ? CHAOS_SORTIE_TIE_BOMBER : CHAOS_SORTIE_TIE_FIGHTER)
                            : (use_bomber ? CHAOS_SORTIE_YWING : CHAOS_SORTIE_ARC170);
                float sp0[3] = {0}, spm[3] = {0}, sp1[3] = {0};
                int sortie_ok = ChaosBeginAirPass(gbase,1,skind,tpos,tdir,sp0,spm,sp1,living_pos,living_players);
                if (sortie_ok) {
                    g_air_runs.strafe_is_friendly = 1;
                    g_air_runs.strafe_kind = sortie_ok ? skind : CHAOS_SORTIE_NONE;
                    g_air_runs.strafe_profile = profile;
                    g_air_runs.strafe_run_id = g_ultrakill.friendly_air_runs_total + 1u;
                    g_air_runs.strafe_wait_logged = 0;
                    g_air_runs.strafe_dur_s = ChaosSortieDuration(skind);
                    g_air_runs.strafe_burst_rem = 8;
                    g_air_runs.strafe_age_s = 0.0f;
                    g_air_runs.strafe_step_idx = 0;
                    g_air_runs.strafe_step_cd_s = sortie_ok
                                                  ? (CHAOS_SORTIE_FIRE_START_U * g_air_runs.strafe_dur_s)
                                                  : 0.0f;
                    memcpy(g_air_runs.strafe_start, tpos, 12);
                    memcpy(g_air_runs.strafe_dir, tdir, 8);
                    if (sortie_ok) {
                        memcpy(g_air_runs.strafe_p0, sp0, 12);
                        memcpy(g_air_runs.strafe_pm, spm, 12);
                        memcpy(g_air_runs.strafe_p1, sp1, 12);
                    }
                    int warned=ChaosAirNoticeReplicated(hf,self,0,ChaosAirProfileName(profile),g_mission_epoch);
                    g_air_runs.warning_serial=warned?g_air_notice_current[0]:0u;
                    if(!warned){ChaosAbortAirPass(gbase,"hud_unavailable");return;}
                    ++g_ultrakill.friendly_air_runs_total;
                hf->log(self, "CHAOS_AIR_RUN: side=friendly_eagle_storm aircraft=%s sortie=%d visual=%d profile=%d stratagem=\"%s\" pos=(%.1f,%.1f,%.1f) total=%u",
                        ChaosSortieKindName(skind), sortie_ok, 1, profile, ChaosAirProfileName(profile),
                        (double)tpos[0], (double)tpos[1], (double)tpos[2],
                        g_ultrakill.friendly_air_runs_total);
                }
            }
        }
    }

    /* Initial landing grace already governs ground waves through ChaosDue below
     * this service. Apply that same mission clock to NEW hostile air/HMP dispatch.
     * Preload, friendly Eagle cadence and already-owned active payloads remain
     * serviced above; do not despawn, hide or make existing enemies invulnerable.
     * Also honor the existing full-avatar D12 respawn window. Friendly work and
     * in-flight payloads above remain unchanged; freeze NEW hostile cooldowns. */
    if (!isfinite(clock_state.age) || clock_state.age < (double)config.grace ||
        ChaosD12GroundGraceActive(gbase)) return;

    /* Enemy Air Presence: real diving CIS Vulture Droid strafing sorties (175 m/s) + silent red ground marker */
    if (g_air_runs.enemy_cd_s <= 0.0f) {
        g_air_runs.enemy_cd_s = cw_air_pacing
                                ? (4.0f + (float)(NextRand() % 21u) * 0.1f)
                                : (1.6f + (float)(NextRand() % 8u) * 0.1f);
    } else {
        g_air_runs.enemy_cd_s -= dt;
        if (g_air_runs.enemy_cd_s <= 0.0f) {
            g_air_runs.enemy_cd_s = cw_air_pacing
                                    ? (9.5f + (float)(NextRand() % 41u) * 0.1f)
                                    : (3.0f + (float)(NextRand() % 14u) * 0.1f);
            float tpos[3], tdir[2];
            if (g_air_runs.strafe_burst_rem) {
                g_air_runs.enemy_cd_s=0.2f;
            } else if ((can_proj || can_expl) &&
                g_em_snap.valid && g_em_snap.free_slots >= reserve_floor + 12u &&
                ChaosPickAirRunTarget(gbase, living_pos, living_players, 38.0f, 105.0f, 24.0f, tpos, tdir)) {
                float vp0[3] = {0}, vpm[3] = {0}, vp1[3] = {0};
                int vulture_ok = ChaosBeginAirPass(gbase,0,empire_mode ? CHAOS_SORTIE_NONE : CHAOS_SORTIE_VULTURE,
                                                     tpos,tdir,vp0,vpm,vp1,living_pos,living_players);
                if (vulture_ok) {
                    g_air_runs.strafe_is_friendly = 0;
                    g_air_runs.strafe_profile = -1;
                    g_air_runs.strafe_run_id = g_ultrakill.enemy_air_runs_total + 1u;
                    g_air_runs.strafe_wait_logged = 0;
                    g_air_runs.strafe_kind = vulture_ok ? CHAOS_SORTIE_VULTURE : CHAOS_SORTIE_NONE;
                    g_air_runs.strafe_dur_s = ChaosSortieDuration(CHAOS_SORTIE_VULTURE);
                    g_air_runs.strafe_burst_rem = 10;
                    g_air_runs.strafe_age_s = 0.0f;
                    g_air_runs.strafe_step_idx = 0;
                    g_air_runs.strafe_step_cd_s = vulture_ok
                                                  ? (CHAOS_SORTIE_FIRE_START_U * g_air_runs.strafe_dur_s)
                                                  : 0.0f;
                    memcpy(g_air_runs.strafe_start, tpos, 12);
                    memcpy(g_air_runs.strafe_dir, tdir, 8);
                    if (vulture_ok) {
                        memcpy(g_air_runs.strafe_p0, vp0, 12);
                        memcpy(g_air_runs.strafe_pm, vpm, 12);
                        memcpy(g_air_runs.strafe_p1, vp1, 12);
                    }
                    int warned=ChaosAirNoticeReplicated(hf,self,1,"Fighter strafing run",g_mission_epoch);
                    g_air_runs.warning_serial=warned?g_air_notice_current[1]:0u;
                    if(!warned){ChaosAbortAirPass(gbase,"hud_unavailable");return;}
                    ++g_ultrakill.enemy_air_runs_total;
                hf->log(self, "CHAOS_AIR_RUN: side=enemy_vulture_strafe sortie=%d visual=%d active_gunships=%d pos=(%.1f,%.1f,%.1f) total=%u",
                        vulture_ok, 1, active_gunships,
                        (double)tpos[0], (double)tpos[1], (double)tpos[2],
                        g_ultrakill.enemy_air_runs_total);
                }
            }
        }
    }

    /* Clones D11/D12 shootable CIS HMP Gunship cap: count live native Gunship Facility hulls alongside
     * Chaos-owned HMP Gunships so factory-equipped Bot maps never exceed 2 concurrent HMPs, while Squid,
     * Bug, and factory-less Bot maps maintain up to 2 shootable hovering CIS HMP Gunships (~93% uptime). */
    CdActiveMode gunship_mode = (g_detected_mods_mode != CD_MODE_AUTO)
                               ? g_detected_mods_mode : g_host_opts.active_mode;
    if (gunship_mode == CD_MODE_CLONES &&
        (cd_host_options_active_for_difficulty(&g_host_opts, live_diff) ||
         (live_diff == 11 && g_host_opts.chaos_intensity == CD_CHAOS_CLONE_WARS))) {
        int live_native_gs = ChaosCountLiveNativeGunships(gbase);
        if (active_gunships + live_native_gs >= CHAOS_MAX_CONCURRENT_GUNSHIPS) return;
    }

    /* Periodic shootable airborne CIS HMP Gunships (0x282EB766C1FFA6A1, capped at 2 concurrent) */
    if (g_air_runs.gunship_cd_s <= 0.0f) {
        g_air_runs.gunship_cd_s = 14.0f + (float)(NextRand() % 8u);
    } else {
        g_air_runs.gunship_cd_s -= dt;
        if (g_air_runs.gunship_cd_s <= 0.0f) {
            g_air_runs.gunship_cd_s = 28.0f + (float)(NextRand() % 12u);
            uint8_t gs_peer_mask = CHAOS_RES_MASK_GUNSHIP |
                                   (g_native_faction == CHAOS_BOTS ? 0u : (uint8_t)(1u << CHAOS_BOTS));
            if (free_gs_slot >= 0 && g_air_runs.gunship_pkg_resident &&
                g_em_snap.valid && g_em_snap.free_slots >= reserve_floor + 16u &&
                InterlockedCompareExchange(&g_empire_mode_active, 0, 0) == 0 &&
                PeersReadyForAuxMask(gbase, gs_peer_mask) &&
                (g_native_faction == CHAOS_BOTS || PeersReadyForFaction(gbase, CHAOS_BOTS))) {
                float gpos[3], gdir[2];
                if (ChaosPickAirRunTarget(gbase, living_pos, living_players, 62.0f, 125.0f, 38.0f, gpos, gdir)) {
                    float air_pos[3] = {gpos[0], gpos[1], gpos[2] + 35.0f};
                    float hdg = atan2f(living_pos[0][1] - gpos[1], living_pos[0][0] - gpos[0]);
                    uint32_t gs_eid = 0u;
                    g_air_runs.gunship_entities[free_gs_slot] = 0u;
                    g_air_runs.gunship_net_ids[free_gs_slot] = 0u;
                    g_air_runs.gunship_net_ttl_s[free_gs_slot] = 0.0f;
                    g_spawning_gunship_slot = free_gs_slot;
                    int gs_spawned = SpawnEntityHullAtPose(gbase, CHAOS_ENTITY_GUNSHIP, air_pos, hdg, &gs_eid);
                    g_spawning_gunship_slot = -1;
                    if (gs_spawned) {
                        g_air_runs.gunship_entities[free_gs_slot] = gs_eid;
                        g_shared_dirty = 1;
                        ++active_gunships;
                        ++g_ultrakill.enemy_gunships_spawned_total;
                        hf->log(self, "CHAOS_GUNSHIP_SPAWN: entity=%u resource=%016llx active=%d pos=(%.1f,%.1f,%.1f) total=%u",
                                gs_eid, (unsigned long long)CHAOS_ENTITY_GUNSHIP, active_gunships,
                                (double)air_pos[0], (double)air_pos[1], (double)air_pos[2],
                                g_ultrakill.enemy_gunships_spawned_total);
                    } else {
                        g_air_runs.gunship_entities[free_gs_slot] = 0u;
                        g_air_runs.gunship_net_ids[free_gs_slot] = 0u;
                    }
                }
            }
        }
    }
}

/* ---- Deliverable 5C (Item #7): Totally Surprise Skybox Capital Ship Orbitals (Friendly & Enemy, Zero Beacon) ---- */

/* Only the surface fleet can publish a hull. A snapshot has a generation,
 * a stable per-hull ID, a session token, and a final count for torn writes. */
static uint64_t ChaosHullFileTime(void)
{
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    return ((uint64_t)now.dwHighDateTime << 32) | now.dwLowDateTime;
}

static int ChaosParseHullSnapshot(char* buf)
{
    char* cur = buf;
    unsigned long session=0;
    unsigned gen=0, count=0, line_no=0;
    int nf=0, ne=0, complete=0;
    unsigned ids[CHAOS_MAX_SKYBOX_ORIGINS*2];
    while (*cur) {
        char* nl=strchr(cur,'\n');
        if (!nl) return 0;
        *nl=0;
        if (nl>cur && nl[-1]=='\r') nl[-1]=0;
        char junk;
        if (line_no==0) {
            if (sscanf(cur,"session=%lu%c",&session,&junk)!=1 || !session || session!=token) return 0;
        } else if (line_no==1) {
            if (sscanf(cur,"generation=%u%c",&gen,&junk)!=1 || !gen) return 0;
        } else if (!strncmp(cur,"complete=",9)) {
            if (sscanf(cur,"complete=%u%c",&count,&junk)!=1 || nl[1] || !count ||
                count!=(unsigned)(nf+ne)) return 0;
            complete=1;
        } else {
            ChaosSkyboxShipOrigin row={0};
            int friendly=cur[0]=='f';
            if ((!friendly && cur[0]!='e') || cur[1]!='=' ||
                sscanf(cur+2,"%f,%f,%f,%23[a-z],%u%c",&row.pos[0],&row.pos[1],&row.pos[2],
                       row.kind,&row.id,&junk)!=5 || !row.id ||
                !(fabsf(row.pos[0])<50000.f && fabsf(row.pos[1])<50000.f &&
                  row.pos[2]>100.f && row.pos[2]<20000.f)) return 0;
            if (friendly ? (nf>=CHAOS_MAX_SKYBOX_ORIGINS || strcmp(row.kind,EffectiveClientEmpireMode()?"isd":"venator")) :
                (EffectiveClientEmpireMode() || ne>=CHAOS_MAX_SKYBOX_ORIGINS ||
                 (strcmp(row.kind,"lucrehulk") && strcmp(row.kind,"providence")))) return 0;
            for(int i=0;i<nf+ne;i++)if(ids[i]==row.id)return 0;
            ids[nf+ne]=row.id;
            row.generation=gen;
            if(friendly)g_skybox_orbitals.live_friendly[nf++]=row;
            else g_skybox_orbitals.live_enemy[ne++]=row;
        }
        cur=nl+1;
        ++line_no;
    }
    if(!complete)return 0;
    g_skybox_orbitals.live_friendly_count=nf;
    g_skybox_orbitals.live_enemy_count=ne;
    return 1;
}

static void LoadSkyboxOriginsFile(void)
{
    WIN32_FILE_ATTRIBUTE_DATA fad;
    uint64_t now=ChaosHullFileTime();
    if (skybox_origins_path[0] &&
        GetFileAttributesExA(skybox_origins_path, GetFileExInfoStandard, &fad) &&
        !(fad.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
        !fad.nFileSizeHigh && fad.nFileSizeLow && fad.nFileSizeLow<=4096u) {
        uint64_t stamp=((uint64_t)fad.ftLastWriteTime.dwHighDateTime<<32)|fad.ftLastWriteTime.dwLowDateTime;
        if (stamp>g_skybox_orbitals.after_reset && stamp<=now && now-stamp<=50000000ULL) {
            if (stamp==g_skybox_orbitals.file_mtime) return;
            HANDLE h=CreateFileA(skybox_origins_path,GENERIC_READ,
                FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
            if(h!=INVALID_HANDLE_VALUE){
                char buf[4097];
                DWORD got=0;
                BOOL ok=ReadFile(h,buf,fad.nFileSizeLow,&got,NULL);
                CloseHandle(h);
                if(ok && got==fad.nFileSizeLow && !memchr(buf,0,got)){
                    buf[got]=0;
                    if(ChaosParseHullSnapshot(buf)){
                        g_skybox_orbitals.file_mtime=stamp;
                        return;
                    }
                }
            }
        }
    }
    g_skybox_orbitals.file_mtime=0;
    g_skybox_orbitals.live_friendly_count=g_skybox_orbitals.live_enemy_count=0;
}
static int ChaosFindLiveHull(int friendly, unsigned generation, unsigned id, ChaosSkyboxShipOrigin* out)
{
    int empire=EffectiveClientEmpireMode();
    if (empire && !friendly) return 0;
    int n=friendly?g_skybox_orbitals.live_friendly_count:g_skybox_orbitals.live_enemy_count;
    ChaosSkyboxShipOrigin* src=friendly?g_skybox_orbitals.live_friendly:g_skybox_orbitals.live_enemy;
    if (n<=0 || n>CHAOS_MAX_SKYBOX_ORIGINS ||
        (friendly && strcmp(src[0].kind,empire?"isd":"venator"))) return 0;
    if (!id && !generation) {
        *out=src[NextRand()%(unsigned)n];
        return out->id && out->generation;
    }
    for (int i=0;i<n;i++) if (src[i].generation==generation && src[i].id==id) {
        *out=src[i];
        return 1;
    }
    return 0;
}

/* Never retry a submitted blast. Pulse is a short-lived, visual-only
 * receipt for an observed enqueue and cannot trigger a second dispatch. */
static void ChaosClearSkyboxRounds(const char* reason)
{
    for (int r=0;r<CHAOS_MAX_ORBITAL_ROUNDS;++r) {
        const ChaosOrbitalSalvoRound* rd=&g_skybox_orbitals.rounds[r];
        if ((rd->active || rd->pulse) && hf && hf->log && self)
            hf->log(self,"CHAOS_SKYBOX_CANCEL: generation=%u hull=%u round=%d reason=%s stage=%s",
                    rd->generation,rd->hull_id,r,reason,rd->pulse?"post_fire":"pre_fire");
    }
    memset(g_skybox_orbitals.rounds,0,sizeof g_skybox_orbitals.rounds);
}

static void ServiceSkyboxOrbitalStrikes(uintptr_t gbase, int live_diff,
                                        const float (*living_pos)[3], int living_players, float dt)
{
    const char* stop = ChaosAirStopReason(Host(), landed, living_players, config.air_runs_enabled);
    if (stop) {
        ChaosClearSkyboxRounds(stop);
        return;
    }
    if (live_diff < 11 && !ChaosIsUltrakillActiveInMission(gbase)) {
        ChaosClearSkyboxRounds("difficulty_changed");
        return;
    }
    if (g_flight_request_busy || !ChaosWorkOpen() || !living_pos || living_players>4) return;
    int feed=EffectiveClientEmpireMode()?2:1;
    if (g_hull_feed!=feed) {
        g_hull_feed=feed;
        if (!ChaosWriteAirSortiesState(HF_STATE_MISSION)) g_hull_feed=0;
    }

    ChaosRefreshEmSnapshot(gbase, clock_state.age);
    uint32_t reserve_floor = g_em_snap.gwnav_reserve ? g_em_snap.gwnav_reserve : UK_EM_RESERVE_SLOTS;
    int capacity=g_em_snap.valid && g_em_snap.free_slots>=reserve_floor+8u;
    int any_active_round=0,changed=0;
    ULONGLONG now=GetTickCount64();
    for (int r=0;r<CHAOS_MAX_ORBITAL_ROUNDS;++r) {
        ChaosOrbitalSalvoRound* rd=&g_skybox_orbitals.rounds[r];
        if (rd->pulse && now>=rd->pulse_until) {
            rd->pulse=0;
            changed=1;
        }
        if (!rd->active) continue;
        any_active_round=1;
        ChaosSkyboxShipOrigin current;
        const char* deny=NULL;
        if (!ChaosFindLiveHull(rd->is_friendly,rd->generation,rd->hull_id,&current) ||
            strcmp(rd->hull_kind,current.kind)) deny="lost_source";
        else {
            memcpy(rd->origin,current.pos,sizeof rd->origin);
            rd->fire_delay_s-=dt;
            if (rd->fire_delay_s>0.f) continue;
            float ground[3];
            memcpy(ground,rd->impact,sizeof ground);
            if (!capacity || !CaOrbitalImpact(rd->explosion_type)) deny="payload_unavailable";
            else if (!AirVisualGround(gbase,ground,living_pos,living_players,rd->is_friendly?36.f:22.f) ||
                     fabsf(ground[2]-rd->impact[2])>3.f || current.pos[2]<ground[2]+80.f)
                deny="terrain_or_clearance";
            else {
                int rc=0;
                if (!ChaosFlightRequest(rd,1,rd->is_friendly,rd->explosion_type,ground,NULL,
                                        "orbital-impact",&rc)) return;
                if (rc==HF_ACT_WAITING && rd->fire_delay_s>-.75f) continue;
                if (rc!=HF_ACT_REQUESTED) deny="impact_not_confirmed";
                else {
                    /* No rifle rounds in midair. The Lua renderer consumes
                     * only this exact hull and its accepted terrain point. */
                    memcpy(rd->impact,ground,sizeof ground);
                    if (!++g_orbit_pulse) ++g_orbit_pulse;
                    rd->pulse=g_orbit_pulse;
                    rd->pulse_until=now+200;
                    changed=1;
                    hf->log(self,"CHAOS_SKYBOX_FIRE: generation=%u hull=%u kind=%s round=%d ground=(%.2f,%.2f,%.2f) explosion=%u enqueued=1 pulse=%u",
                            rd->generation,rd->hull_id,rd->hull_kind,r,(double)ground[0],(double)ground[1],
                            (double)ground[2],rd->explosion_type,rd->pulse);
                }
            }
        }
        if (!ChaosWorkOpen()) return;
        rd->active=0;
        if (deny) hf->log(self,"CHAOS_SKYBOX_CANCEL: generation=%u hull=%u round=%d reason=%s stage=pre_fire",
                          rd->generation,rd->hull_id,r,deny);
    }
    if (changed) ChaosWriteAirSortiesState(HF_STATE_MISSION);

    if (g_skybox_orbitals.cooldown_s <= 0.0f) {
        g_skybox_orbitals.cooldown_s = 20.0f + (float)(NextRand() % 11u);
        g_skybox_orbitals.next_side_friendly = 1;
        return;
    }

    g_skybox_orbitals.cooldown_s -= dt;
    if (g_skybox_orbitals.cooldown_s > 0.0f || any_active_round || !capacity) return;

    int is_friendly = EffectiveClientEmpireMode() || g_skybox_orbitals.next_side_friendly;
    g_skybox_orbitals.next_side_friendly = !is_friendly;

    ChaosSkyboxShipOrigin ship;
    if (!ChaosFindLiveHull(is_friendly,0,0,&ship)) {
        g_skybox_orbitals.cooldown_s=5.f;
        hf->log(self,"CHAOS_SKYBOX_DENIED: side=%d reason=no_current_hull",is_friendly);
        return;
    }
    g_skybox_orbitals.cooldown_s = 35.0f + (float)(NextRand() % 31u);
    float center_t[3], unused_dir[2];
    float min_r = is_friendly ? 45.0f : 24.0f;
    float max_r = is_friendly ? 135.0f : 68.0f;
    float clear_r = is_friendly ? 36.0f : 22.0f;
    if (!ChaosPickAirRunTarget(gbase, living_pos, living_players, min_r, max_r, clear_r, center_t, unused_dir))
        return;

    int heavy_hull = is_friendly || !strcmp(ship.kind,"lucrehulk");
    int planned=0;
    int beacon_ok = 0; /* Surprise capital-ship fire has ZERO ground warning beacon. */
    for (int r = 0; r < CHAOS_MAX_ORBITAL_ROUNDS; ++r) {
        ChaosOrbitalSalvoRound* rd = &g_skybox_orbitals.rounds[r];
        memset(rd, 0, sizeof *rd);
        float jitter_ang = (float)(NextRand() % 3600u) * (3.14159265f / 1800.0f);
        float jitter_rad = (r == 0) ? 0.0f : (4.0f + (float)(NextRand() % 7u));
        float cand_imp[3] = {
            center_t[0] + jitter_rad * cosf(jitter_ang),
            center_t[1] + jitter_rad * sinf(jitter_ang),
            center_t[2]
        };
        if (!ChaosPointClearOfPlayers(cand_imp,living_pos,living_players,clear_r))
            memcpy(cand_imp,center_t,sizeof cand_imp);
        if (!AirVisualGround(gbase,cand_imp,living_pos,living_players,clear_r) ||
            ship.pos[2]<cand_imp[2]+80.f) continue;
        ++planned;
        rd->active=1;
        rd->generation=ship.generation;
        rd->hull_id=ship.id;
        memcpy(rd->hull_kind,ship.kind,sizeof rd->hull_kind);
        rd->is_friendly = is_friendly;
        rd->explosion_type = (heavy_hull && r == CHAOS_MAX_ORBITAL_ROUNDS - 1)
                             ? HF_EXPLOSION_ORBITAL_PRECISION_STRIKE_SHELL_IMPACT
                             : HF_EXPLOSION_ORBITAL_120MM_HE_BARRAGE_SHELL_IMPACT_2;
        rd->fire_delay_s = CHAOS_ORBITAL_TELEGRAPH_LEAD_S + 0.40f * (float)r;
        memcpy(rd->origin, ship.pos, 12);
        memcpy(rd->impact, cand_imp, 12);
    }

    if (!planned || !ChaosWorkOpen()) return;
    if (is_friendly) ++g_ultrakill.friendly_orbitals_total;
    else ++g_ultrakill.enemy_orbitals_total;
    ChaosAirNoticeReplicated(hf, self, !is_friendly, "Orbital barrage", g_mission_epoch);

    hf->log(self,
            "CHAOS_SKYBOX_ORBITAL: side=%s ship=%s beacon=%d telegraph_s=%.2f origin=(%.1f,%.1f,%.1f) target=(%.1f,%.1f,%.1f) rounds=%d f_total=%u e_total=%u generation=%u hull=%u",
            EffectiveClientEmpireMode() ? "friendly_empire" : is_friendly ? "friendly_republic" : "enemy_cis",
            ship.kind,
            beacon_ok,
            (double)CHAOS_ORBITAL_TELEGRAPH_LEAD_S,
            (double)ship.pos[0], (double)ship.pos[1], (double)ship.pos[2],
            (double)center_t[0], (double)center_t[1], (double)center_t[2],
            planned,
            g_ultrakill.friendly_orbitals_total,
            g_ultrakill.enemy_orbitals_total, ship.generation, ship.id);
}

/* ---- Deliverable 5B: Autonomous Friendly Republic AT-TE Fire-Support Walker Prototype (D12 Clones) ------------ */

static void DespawnAtteWalkerIfActive(uintptr_t gbase)
{
    uint32_t eid = g_atte.entity;
    if (Host() && eid != 0u && eid != 0xFFFFFFFFu && EntityAuthorityAllowed(eid, 1u) &&
        gbase && g_pins_ok && hf && hf->read) {
        uintptr_t em = 0;
        if (ReadPtr(gbase + CHAOS_ENTITIES_RVA, &em)) {
            CallRemoveEntity(gbase, (void*)em, eid);
        }
    }
    g_atte.active = 0;
    g_atte.entity = 0u;
    g_atte.pending.mask = 0;
}

static int SpawnAutonomousAtteHull(uintptr_t gbase, const float pos[3], float heading_rad, uint32_t* out_eid)
{
    return SpawnEntityHullAtPose(gbase, CHAOS_ENTITY_EXO49_ATTE, pos, heading_rad, out_eid);
}

static int ChaosAtteCurrent(uint32_t hull, uint32_t epoch)
{
    if (!ReadyPhase() || !ChaosStreamCurrent(epoch) || !hull || hull==UINT32_MAX ||
        !g_atte.active || g_atte.entity!=hull || !Host()) return 0;
    return ReadyPhase() && ChaosStreamCurrent(epoch) &&
           hf && hf->game_state && hf->game_state(self)==HF_STATE_MISSION &&
           landed && config.atte_walker_support &&
           !InterlockedCompareExchange(&g_empire_mode_active,0,0) &&
           g_atte.active && g_atte.entity==hull && ReadyPhase() && ChaosStreamCurrent(epoch);
}

static int ChaosAtteRetryTarget(uintptr_t gbase, ChaosAttePending* work,
                                const float (*players)[3], int count)
{
    if (work->tracked) {
        if (!ChaosTrackerHasEntity(&g_tracker,work->tracked) || !EntityAlive(work->tracked,NULL) ||
            !EntityPosition(gbase,work->tracked,work->target)) return 0;
    } else if (work->clearance==24.0f &&
               (!g_has_last_wave_anchor || memcmp(work->target,g_last_wave_anchor,sizeof work->target))) return 0;
    if (!ChaosPointClearOfPlayers(work->target,players,count,work->clearance)) return 0;
    float dx=work->target[0]-g_atte.pos[0], dy=work->target[1]-g_atte.pos[1];
    float d2=dx*dx+dy*dy;
    if (work->tracked && work->clearance==22.0f) return d2>=28*28 && d2<=205*205;
    if (work->tracked) {
        float nearest=1e30f;
        for (int i=0;i<count;++i) {
            float x=work->target[0]-players[i][0], y=work->target[1]-players[i][1];
            if (x*x+y*y<nearest) nearest=x*x+y*y;
        }
        return d2>=25*25 && nearest>=95*95 && nearest<=165*165;
    }
    return d2>=25*25 && (work->clearance!=24.0f || d2<=220*220);
}

static void ChaosAtteDispatch(ChaosAttePending work)
{
    const uint32_t hull=work.hull, epoch=work.epoch;
    if (!ChaosAtteCurrent(hull,epoch)) return;
    float center[3]; memcpy(center,g_atte.pos,sizeof center);
    float dx=work.target[0]-center[0], dy=work.target[1]-center[1];
    float dz=(work.target[2]+1.0f)-(center[2]+4.8f);
    float len=sqrtf(dx*dx+dy*dy+dz*dz);
    if (!isfinite(len) || len<=5.0f) return;
    float dir[3]={dx/len,dy/len,dz/len};
    unsigned waiting=0;
    for (unsigned i=0;i<6;++i) {
        if (!(work.mask & (1u<<i))) continue;
        float origin[3]={center[0],center[1],center[2]+4.8f};
        if (i==1) origin[2]+=0.25f;
        if (i>=2) {
            float offset=(i&1)?1.35f:-1.35f;
            origin[0]-=dir[1]*offset;
            origin[1]+=dir[0]*offset;
            origin[2]=center[2]+(i<4?2.9f:3.3f);
        }
        int rc=ChaosAutoPayload(0,1,hull,CHAOS_ENTITY_EXO49_ATTE,
                  i<2?HF_PROJECTILE_MG206_HEAVY_MACHINE_GUN:HF_PROJECTILE_LAS12_SAI,
                  origin,dir,i<2?"atte-dorsal":"atte-ball");
        if (!ChaosAtteCurrent(hull,epoch)) return;
        if (rc==HF_ACT_WAITING) waiting|=1u<<i;
        if (ProjectileExecuted(rc) && !work.counted) {
            ++g_ultrakill.atte_salvos_total;
            work.counted=1;
        }
    }
    if (waiting && work.attempts<8) {
        work.mask=waiting;
        work.delay=0.1f;
        g_atte.pending=work;
    }
}

static void ChaosAtteService(uintptr_t gbase, uintptr_t ebase, size_t esize, int live_diff,
                                        const float (*living_pos)[3], int living_players, float dt)
{
    const uint32_t epoch=g_mission_epoch;
    ChaosAttePending work;
    if (g_atte.pending.mask) work=g_atte.pending; else work.mask=0;
    g_atte.pending.mask=0; /* Every exit cancels unless explicitly rearmed. */
    int want_atte = Host() &&
                    landed &&
                    living_players > 0 &&
                    live_diff >= 12 &&
                    config.atte_walker_support != 0 &&
                    InterlockedCompareExchange(&g_empire_mode_active, 0, 0) == 0;
    if (!want_atte) {
        if (g_atte.active || g_atte.entity != 0u) {
            DespawnAtteWalkerIfActive(gbase);
        }
        return;
    }

    ChaosRefreshEmSnapshot(gbase, clock_state.age);
    uint32_t reserve_floor = g_em_snap.gwnav_reserve ? g_em_snap.gwnav_reserve : UK_EM_RESERVE_SLOTS;
    if (!ChaosWarmWalkerBundle(gbase, ebase, esize) || !ChaosStreamCurrent(epoch)) return;

    if (g_atte.redeploy_cd_s > 0.0f) g_atte.redeploy_cd_s -= dt;
    if (g_atte.spawn_retry_s > 0.0f) g_atte.spawn_retry_s -= dt;

    /* Deploy or leapfrog-redeploy outer-perimeter Republic AT-TE fire-support walker (78..112 m from squad).
     * Never latches g_atte.active or fires salvos unless SpawnAutonomousAtteHull yields a valid live hull entity! */
    if (!g_atte.active && g_atte.spawn_retry_s <= 0.0f &&
        g_em_snap.valid && g_em_snap.free_slots >= reserve_floor + 16u &&
        PeersReadyForAuxMask(gbase, CHAOS_RES_MASK_ATTE)) {
        g_atte.spawn_retry_s = 3.0f;
        float wpos[3], target_player[3];
        /* A ground vehicle cannot use the air-target helper's unprojected player-height fallback. */
        if (FindTheaterRingAnchor(gbase, living_pos, living_players, 78.0f, 112.0f, wpos, target_player) &&
            ChaosPointClearOfPlayers(wpos, living_pos, living_players, 46.0f)) {
            int near_p = 0;
            float near_d2 = 1e30f;
            for (int p = 0; p < living_players; ++p) {
                float pdx = living_pos[p][0] - wpos[0];
                float pdy = living_pos[p][1] - wpos[1];
                float pd2 = pdx * pdx + pdy * pdy;
                if (pd2 < near_d2) { near_d2 = pd2; near_p = p; }
            }
            float hdg = atan2f(living_pos[near_p][1] - wpos[1], living_pos[near_p][0] - wpos[0]);
            uint32_t eid = 0u;
            if (SpawnAutonomousAtteHull(gbase, wpos, hdg, &eid) && eid != 0u && eid != 0xFFFFFFFFu) {
                if (!ReadyPhase() || !ChaosStreamCurrent(epoch) || !Host() ||
                    !ReadyPhase() || !ChaosStreamCurrent(epoch) || !hf->game_state || hf->game_state(self)!=HF_STATE_MISSION ||
                    !ChaosStreamCurrent(epoch) || g_atte.active) return;
                work.mask=0;
                g_atte.active = 1;
                g_atte.entity = eid;
                memcpy(g_atte.pos, wpos, 12);
                g_atte.heading_rad = hdg;
                g_atte.fire_cd_s = 2.0f;
                g_atte.redeploy_cd_s = 20.0f;
                hf->log(self, "CHAOS_ATTE_DEPLOY: entity=%u pos=(%.1f,%.1f,%.1f) mode=autonomous_perimeter_leapfrog",
                        eid, (double)wpos[0], (double)wpos[1], (double)wpos[2]);
            }
        }
    }
    if (!g_atte.active || g_atte.entity == 0u || g_atte.entity == 0xFFFFFFFFu) return;

    /* Require a live physical hull with a valid world transform every tick before firing any salvo */
    const uint32_t hull=g_atte.entity;
    int alive=EntityAlive(hull,NULL);
    if (!ChaosStreamCurrent(epoch) || g_atte.entity!=hull) return;
    if (!alive) {
        g_atte.active = 0;
        g_atte.entity = 0u;
        g_atte.spawn_retry_s = 18.0f;
        return;
    }
    {
        float live_hull[3];
        int located=EntityPosition(gbase,hull,live_hull);
        if (!ChaosStreamCurrent(epoch) || g_atte.entity!=hull) return;
        if (!located) {
            DespawnAtteWalkerIfActive(gbase);
            g_atte.spawn_retry_s = 6.0f;
            return;
        }
        memcpy(g_atte.pos, live_hull, 12);
    }

    float min_player_d2 = 1e30f;
    for (int p = 0; p < living_players; ++p) {
        float dx = g_atte.pos[0] - living_pos[p][0];
        float dy = g_atte.pos[1] - living_pos[p][1];
        float d2 = dx * dx + dy * dy;
        if (d2 < min_player_d2) min_player_d2 = d2;
    }

    /* Yield immediately if any player approaches within 18m (inspecting / boarding safety) */
    if (min_player_d2 < 18.0f * 18.0f) return;

    /* When the squad advances > 165m away from the stationary fire-support hull, leapfrog AT-TE forward on perimeter */
    if (min_player_d2 > 165.0f * 165.0f && g_atte.redeploy_cd_s <= 0.0f) {
        DespawnAtteWalkerIfActive(gbase);
        g_atte.spawn_retry_s = 0.25f;
        return;
    }

    /* Fire heavy dorsal cannon + quad laser turret salvos from the live hull transform every 3.6..4.8s */
    g_atte.fire_cd_s -= dt;
    if (work.mask && g_atte.fire_cd_s>0.0f) {
        work.elapsed+=dt;
        work.delay-=dt;
        if (hull!=work.hull || epoch!=work.epoch || !ChaosAtteCurrent(hull,epoch) || work.elapsed>=1.2f ||
            GetTickCount64()-work.started>=1200u || !g_em_snap.valid ||
            g_em_snap.free_slots<reserve_floor+8u || !hf ||
            hf->size<offsetof(HfApi,spawn_projectile)+sizeof(hf->spawn_projectile) || !hf->spawn_projectile) return;
        if (work.delay>0.0f) { g_atte.pending=work; return; }
        if (!ChaosAtteRetryTarget(gbase,&work,living_pos,living_players)) return;
        ++work.attempts;
        ChaosAtteDispatch(work);
        return;
    }
    if (g_atte.fire_cd_s <= 0.0f &&
        hf && hf->size >= offsetof(HfApi, spawn_projectile) + sizeof(hf->spawn_projectile) &&
        hf->spawn_projectile != NULL &&
        g_em_snap.valid && g_em_snap.free_slots >= reserve_floor + 8u) {
        g_atte.fire_cd_s = 3.6f + (float)(NextRand() % 1200u) * 0.001f;
        work=(ChaosAttePending){.epoch=epoch,.hull=hull,.mask=63,.started=GetTickCount64(),.clearance=32.0f};

        float target[3] = {0.0f, 0.0f, 0.0f};
        int have_target = 0;
        int limit = (g_tracker.high_water > 0 && g_tracker.high_water <= CHAOS_MAX_TRACKED)
                    ? g_tracker.high_water : CHAOS_MAX_TRACKED;
        for (int i = 0; i < limit; ++i) {
            if (!g_tracker.units[i].active) continue;
            float epos[3];
            const uint32_t selected=g_tracker.units[i].entity;
            if (!EntityPosition(gbase, selected, epos)) continue;
            if (!ChaosPointClearOfPlayers(epos, living_pos, living_players, 22.0f)) continue;
            float dx = epos[0] - g_atte.pos[0];
            float dy = epos[1] - g_atte.pos[1];
            float d2 = dx * dx + dy * dy;
            if (d2 >= 28.0f * 28.0f && d2 <= 205.0f * 205.0f) {
                memcpy(target, epos, 12);
                work.tracked=selected;
                work.clearance=22.0f;
                have_target = 1;
                break;
            }
        }
        if (!have_target && g_has_last_wave_anchor &&
            ChaosPointClearOfPlayers(g_last_wave_anchor, living_pos, living_players, 24.0f)) {
            float dx = g_last_wave_anchor[0] - g_atte.pos[0];
            float dy = g_last_wave_anchor[1] - g_atte.pos[1];
            float d2 = dx * dx + dy * dy;
            if (d2 >= 25.0f * 25.0f && d2 <= 220.0f * 220.0f) {
                memcpy(target, g_last_wave_anchor, 12);
                work.clearance=24.0f;
                have_target = 1;
            }
        }
        if (!have_target) {
            float tdir[2];
            if (ChaosPickAirRunTargetWithIdentity(gbase, living_pos, living_players, 95.0f, 165.0f, 32.0f, target, tdir, &work.tracked)) {
                float dx = target[0] - g_atte.pos[0];
                float dy = target[1] - g_atte.pos[1];
                if (dx * dx + dy * dy >= 25.0f * 25.0f) have_target = 1;
            }
        }

        if (have_target) {
            memcpy(work.target,target,sizeof target);
            ChaosAtteDispatch(work);
        }
    }
}

static void ServiceAutonomousAtteWalker(uintptr_t gbase, uintptr_t ebase, size_t esize, int live_diff,
                                        const float (*living_pos)[3], int living_players, float dt)
{
    if (g_atte_servicing || !ReadyPhase()) return;
    g_atte_servicing=1;
    ChaosAtteService(gbase,ebase,esize,live_diff,living_pos,living_players,dt);
    g_atte_servicing=0;
}

static void ServiceD12NativeVarietyPlatoon(uintptr_t gbase,uintptr_t director,int native,int diff,
                                          const float (*players)[3],int living)
{
    /* Selection, package and dispatch callbacks may end or replace the
     * active mission. Never update a successor's mask or cooldown. */
    const uint32_t epoch=g_mission_epoch;
    if (!ChaosStreamCurrent(epoch)) return;
    uint64_t unseen_walk = 0;
    if (D12OwnedScope(gbase)) {
        /* Tech 11 always fails the variety gate. Keep expiry and its log
         * callbacks before Host(), without counting unused commitments. */
        if (diff==11) ChaosExpireD12CargoWindows(clock_state.age);
        else unseen_walk=(uint64_t)D12UnseenPotential(0);
    }
    if (!ChaosStreamCurrent(epoch) || !Host() || !landed || diff<12 || !ChaosCloneWarsD12Active() || native<0 || native>=3 ||
        !g_rosters_loaded[native] || !g_em_snap.valid || clock_state.age<g_d12_variety_next_age ||
        g_d12_variety_total>=12 || (uint64_t)g_em_snap.walking_ai_slots+unseen_walk+6ULL>480ULL) return;
    /* Refresh species evidence even when the population selector has no quota work. */
    (void)ChooseTheaterPopulationFactionInternal(gbase,native,diff,1,0);
    if (!ChaosStreamCurrent(epoch)) return;
    size_t esize=0; uintptr_t ebase=ExeBase(&esize);
    int missing_rows[4] = {0};
    int missing_cnt = 0;
    unsigned rem_cap = (g_d12_variety_total < 12u) ? (12u - g_d12_variety_total) : 0u;
    int max_take = (rem_cap < 4u) ? (int)rem_cap : 4;
    for (unsigned r=0; r<12 && missing_cnt<max_take; ++r) {
        if (!ChaosStreamCurrent(epoch)) return;
        if ((g_d12_seen_native_mask|g_d12_variety_queued_mask)&(1u<<r)) continue;
        const ChaosRosterUnit* u=&g_rosters[native][r];
        if (!u->valid || !u->row_addr) continue;
        if (r>=6) {
            const uint8_t* rec=CallLookupEntityPkgs(gbase,u->entity_hash); uint64_t pkgs[2]={0};
            if (!ChaosStreamCurrent(epoch)) return;
            if (!rec || !ReadMem((uintptr_t)rec+8,pkgs,sizeof pkgs) || (!pkgs[0] && !pkgs[1])) continue;
            int resident=(!pkgs[0] || PackageResidentExe(ebase,esize,pkgs[0])) && (!pkgs[1] || PackageResidentExe(ebase,esize,pkgs[1]));
            if (!ChaosStreamCurrent(epoch)) return;
            if (!resident && D12OwnedScope(gbase)) resident=ChaosEnsureOwnedAuxBundle(gbase,ebase,esize,pkgs,2,&g_d12_variety_requested[r],&g_d12_variety_resident[r]);
            if (!ChaosStreamCurrent(epoch)) return;
            /* Co-op optional heavy packages have no per-species client acknowledgement. */
            if (!resident) continue;
        }
        if (D12OwnedScope(gbase)) {
            if (D12OwnedGlobalRoom(gbase,director,native)<=0) continue;
            /* Two SDK base-copy refusals already have a bounded original-variant
             * lane. Keep its exact row proof and permanent reservation budget. */
            if (!ChaosStreamCurrent(epoch)) return;
            const uintptr_t row=OwnedAliasRowForJob(gbase,native,r);
            if (!ChaosStreamCurrent(epoch)) return;
            if (!row &&
                (!OriginalVariantKnown(native,r) || !OriginalVariantRow(gbase,native,r) ||
                 OriginalBudgetFull(native))) continue;
        }
        missing_rows[missing_cnt++] = (int)r;
    }
    if (!ChaosStreamCurrent(epoch)) return;
    if (missing_cnt <= 0) {
        g_d12_variety_next_age = clock_state.age + 35.0;
        hf->log(self,"CHAOS_D12_NATIVE_VARIETY: native=%s missing_mask=0x%03x enqueued=0",chaos_faction_names[native],(~g_d12_seen_native_mask)&0xFFF);
        return;
    }
    const uint32_t before = g_ground_sequence;
    uint16_t delivered = 0;
    int dispatched = ChaosDispatchDiegeticPlatoonFrom(gbase, director, native, diff, missing_cnt,
                                                      missing_rows, 1u, players, NULL, living,
                                                      NULL, NULL, 1, 0, NULL, &delivered);
    if (!ChaosStreamCurrent(epoch)) return;
    if (dispatched <= 0) {
        g_d12_variety_next_age = clock_state.age + 4.0;
        return;
    }
    g_d12_variety_next_age = clock_state.age + 35.0;
    /* Mounted rows and accepted ground jobs need not form a prefix of the draw. */
    for (unsigned i=0; i<g_spawn_queue.count; ++i) {
        const ChaosSpawnJob* job=&g_spawn_queue.jobs[(g_spawn_queue.head+i)%UK_SPAWN_QUEUE_CAP];
        if (job->owner_epoch!=epoch || job->passenger_id-before-1u >= g_ground_sequence-before) continue;
        if (job->native_variety && job->faction==native && job->row_slot<12)
            delivered |= (uint16_t)(1u << job->row_slot);
    }
    int recorded = 0;
    for (int i = 0; i < missing_cnt && g_d12_variety_total < 12u; ++i) {
        if (!(delivered & (1u << missing_rows[i]))) continue;
        g_d12_variety_queued_mask |= (uint16_t)(1u << missing_rows[i]);
        ++g_d12_variety_total;
        ++recorded;
    }
    hf->log(self,"CHAOS_D12_NATIVE_VARIETY: native=%s missing_mask=0x%03x enqueued=%d",chaos_faction_names[native],(~g_d12_seen_native_mask)&0xFFF,recorded);
}

/* One new physical formation at a time. The native side can have plenty
 * of theoretical ratio room but no free hulls. Try an independent breach
 * or carrier in the same pass without opening a second pending manifest. */
static int ServiceCombatFloor(uintptr_t gbase, uintptr_t director, int native, int tech,
                              const float (*players)[3], const uint32_t *avatars, int living)
{
    const int tier = g_last_mission_live_diff;
    const uint32_t epoch = g_mission_epoch;
    if (!gbase || !director || !players || living < 1 || living > 4 || !epoch ||
        native != g_native_faction || (unsigned)native >= 3u || !g_pins_ok || g_floor_dispatch ||
        clock_state.age < 60 || clock_state.age < g_front.next_offer || !ChaosFrontEnabled(tier) ||
        !Host() || hf->game_state(self) != HF_STATE_MISSION || ChaosLiveMissionDifficulty(gbase) != tier ||
        !g_normal_ownership_known || g_normal_migration_block || ChaosD12GroundGraceActive(gbase)) return 0;
    if (!ChaosStreamCurrent(epoch)) return 0;
    g_front.next_offer = clock_state.age + 1.0;
    D12SampleFront(gbase, native, players, living);
    if (!ChaosStreamCurrent(epoch) || !g_front.qualified || g_extraction ||
        !g_em_snap.valid || g_em_snap.free_slots <= CHAOS_COMBAT_EM_RESERVE || g_spawn_queue.count >= 128u) return 0;

    int owned = tier == 12 && D12OwnedScope(gbase);
    if (tier == 12 && !owned && !D12HostCardinalityScope(gbase)) return 0;
    int deferred[3] = {0};
    if (owned) D12RatioDeferred(deferred);
    else ChaosAddPhysicalDeferredPopulation(deferred);
    int offer = ChaosFrontRoom(deferred, owned, 1u);
    int accepted = 0, chosen = -1;
    unsigned tried = 0;
    if (offer > 0) {
        int extra = owned ? D12UnseenPotential(0) : NormalUnseenPotential();
        int64_t walk = (int64_t)g_em_snap.walking_ai_slots + extra + g_spawn_queue.count;
        for (int f = 0; f < 3; ++f) walk += g_tracker.reserved[f];
        /* D11's 156 is an owned cap, checked below. World AI includes
         * unowned patrols and allied troops across the whole map. */
        int limit = CHAOS_D12_CW_WALKING_SOFT_CEIL;
        if (tier == 12 && config.total_cap < limit) limit = config.total_cap;
        if (walk >= limit) offer = 0;
        else if (walk + offer > limit) offer = (int)(limit - walk);
        if (!owned) {
            int free = NormalGlobalRoom(director) - (int)g_spawn_queue.count;
            for (int f = 0; f < 3; ++f) free -= g_tracker.reserved[f];
            if (offer > free) offer = free > 0 ? free : 0;
        }
    }
    if (!ChaosStreamCurrent(epoch)) return 0;
    /* A fresh top-up waits for a whole breach-sized deficit. Preserve
     * the exact room for drains and for the normal dry-ship paths. */
    if (offer > 0 && offer < CHAOS_DIEGETIC_MIN_BREACH_BATCH) {
        g_front.next_offer = clock_state.age + CHAOS_COMBAT_RETRY_S;
        return 0;
    }
    if (offer > 0) {
        ChaosEvidence ev = {0};
        ev.host = ev.mission = ev.players = ev.placement = ev.population_known = 1;
        ev.native_faction = native;
        ev.difficulty = tech;
        ev.arrival = g_pins_ok;
        ev.constructor = CallHasHeadroom(gbase, (void*)director, 3u, tier == 12);
        ChaosReadNormalOwnedCommitments(&ev);
        ev.mission_spawned += (int)g_spawn_queue.count;
        while (tried != 7u && ChaosStreamCurrent(epoch) && !g_extraction) {
            int f = ChaosCombatChoice(native, g_front.active, 7u & ~tried);
            if (f < 0) break;
            tried |= 1u << f;
            int minimum = f == CHAOS_BUGS ? CHAOS_DIEGETIC_MIN_BREACH_BATCH : CHAOS_DIEGETIC_DRY_SPELL_SHIP_BATCH;
            int lane = ChaosCombatLaneRoom(tier, native, f, g_front.active, deferred, offer);
            if (lane < minimum || ChaosWeight(&config, f, tech) <= 0 ||
                (g_pending.active && f != CHAOS_BUGS) || (owned && !D12CanReserve(f))) continue;
            ev.closure = g_rosters_loaded[f];
            ev.resident = f == native || g_faction_resident[f];
            ev.peers = f == native || PeersReadyForFaction(gbase, f);
            if (ChaosRefuseSizedEx(&config, &ev, f, 1, minimum)) continue;
            ChaosConfig sized = config;
            if (sized.squad_size > lane) sized.squad_size = lane;
            int n = ChaosEffectiveSquadSize(&sized, &ev, f);
            uint32_t delivery_slots = (f == CHAOS_BUGS || n <= 6) ? 1u : 2u;
            int fac_room = ChaosFrontRoom(deferred, owned, delivery_slots);
            if (n > fac_room) n = fac_room;
            if (n < minimum) continue;
            if (n > CHAOS_D12_CW_NATIVE_REINFORCE_BATCH && f == native)
                n = CHAOS_D12_CW_NATIVE_REINFORCE_BATCH;
            if (!ChaosStreamCurrent(epoch) || g_extraction || !Host()) return 0;
            g_floor_dispatch = (int)delivery_slots;
            accepted = ChaosDispatchDiegeticPlatoonCore(gbase, director, f, tech, n, NULL, 0,
                                                        players, avatars, living, NULL, NULL, 1, 0);
            g_floor_dispatch = 0;
            if (!ChaosStreamCurrent(epoch)) return 0;
            if (accepted > 0) {
                chosen = f;
                g_front.next_offer = ChaosCombatPace(&clock_state, tier);
                break;
            }
        }
    }
    if (offer && !accepted) g_front.next_offer = clock_state.age + CHAOS_COMBAT_RETRY_S;
    if (accepted > 0 || clock_state.age >= g_front.next_log) {
        g_front.next_log = clock_state.age + 5.0;
        hf->log(self, "CHAOS_COMBAT_FLOOR: epoch=%u tier=%d radius_m=260 target=%d hostile=%d,%d,%d unlocated=%d deferred=%d,%d,%d em_free=%u walking_ai=%u offer=%d tried=%u faction=%d accepted=%d",
                epoch, tier, ChaosCombatFloor(tier), g_front.active[0], g_front.active[1], g_front.active[2],
                g_front.unlocated, deferred[0], deferred[1], deferred[2], g_em_snap.free_slots,
                g_em_snap.walking_ai_slots, offer, tried, chosen, accepted);
    }
    return accepted;
}

static void ServiceUltrakillTheater(uintptr_t gbase, uintptr_t director, int native, int diff,
                                    const float (*living_pos)[3], int living_players, float dt)
{
    if (!Host() || !landed) return;
    int live_diff = ChaosLiveMissionDifficulty(gbase);
    if (!cd_host_options_active_for_difficulty(&g_host_opts, live_diff)) return;

    if (native >= 0 && native < CHAOS_FACTIONS && !g_rosters_loaded[native]) {
        if (ResolveCuratedRosterForFaction(gbase, native)) {
            g_faction_resident[native] = 1;
        }
    }

    ChaosRefreshEmSnapshot(gbase, clock_state.age);
    const uint32_t variety_epoch=g_mission_epoch;
    D12SampleFront(gbase,native,living_pos,living_players);
    if (!ChaosStreamCurrent(variety_epoch)) return;
    ServiceD12NativeVarietyPlatoon(gbase,director,native,diff,living_pos,living_players);
    if (!ChaosStreamCurrent(variety_epoch)) return;
    UltrakillSyncMissionTheater(gbase, director, dt);
    DrainTheaterSpawnQueue(gbase, director);
    /* Keep the patrol valve and queue active. Only the timer adds D10/D11 waves. */
    if (live_diff <= 0 || ChaosTierTimer(live_diff)) return;

    int has_remote = 0;
    if (IsCoopHost()) {
        for (int i = 0; i < CHAOS_MAX_PEERS; i++) {
            if (g_peer_sync[i].active) { has_remote = 1; break; }
        }
    }

    int target_real = UltrakillTargetRealAiCap(&g_host_opts, has_remote);
    if (g_host_opts.director_mode != CD_DIRECTOR_STANDARD) {
        int arc_lull = 0;
        CdCampaignPhase arc_phase = cd_resolve_campaign_phase(clock_state.age, g_extraction != 0, &arc_lull);
        target_real = cd_director_scale_real_ai_cap(g_host_opts.director_mode, target_real,
                                                    arc_phase, arc_lull, g_op_momentum.score, &g_adaptive_frontline);
    }
    int surge_cap = target_real;
    int reserve_walk_cap = (int)(UK_MAX_WALKING_AI_CAP - UK_DROPSHIP_WALKING_RESERVE);
    if (surge_cap > reserve_walk_cap) surge_cap = reserve_walk_cap;
    int cur_walking = g_em_snap.valid ? (int)g_em_snap.walking_ai_slots : g_tracker.total_live;
    int res_in_flight = g_tracker.reserved[0] + g_tracker.reserved[1] + g_tracker.reserved[2];
    if (res_in_flight < 0) res_in_flight = 0;
    int committed_walking = cur_walking + (int)g_spawn_queue.count + res_in_flight;

    g_ultrakill.surge_accum_s += dt;
    if (g_ultrakill.surge_accum_s >= 1.05f && living_players > 0 && !ChaosD12GroundGraceActive(gbase)) {
        g_ultrakill.surge_accum_s = 0.0f;
        uint32_t surge_reserve = g_em_snap.gwnav_reserve ? g_em_snap.gwnav_reserve : UK_EM_RESERVE_SLOTS;
        if (g_em_snap.valid &&
            committed_walking < surge_cap &&
            (uint32_t)committed_walking < (UK_MAX_WALKING_AI_CAP - UK_DROPSHIP_WALKING_RESERVE) &&
            g_spawn_queue.count < 128u &&
            g_tracker.mission_spawned + (int)g_spawn_queue.count < config.mission_budget &&
            g_em_snap.free_slots >= surge_reserve + 24u) {

            /* Reconcile native director + owned queued units toward 50/25/25 (D12 Clone Wars) or 80/10/10. */
            int chosen = ChoosePhysicalTheaterPopulationFaction(gbase, native, diff, 24);

            if (chosen >= 0 && chosen < CHAOS_FACTIONS &&
                g_rosters_loaded[chosen] && (chosen == native || g_faction_resident[chosen]) &&
                (chosen == native || PeersReadyForFaction(gbase, chosen))) {
                int swarm_count = 12 + (int)(NextRand() % 7u); /* 12..18 cohesive diegetic wave batch */
                if (g_host_opts.director_mode != CD_DIRECTOR_STANDARD) {
                    int arc_lull = 0;
                    CdCampaignPhase arc_phase = cd_resolve_campaign_phase(clock_state.age, g_extraction != 0, &arc_lull);
                    swarm_count = cd_director_scale_wave_batch(g_host_opts.director_mode, swarm_count,
                                                               arc_phase, arc_lull, g_op_momentum.score,
                                                               &g_adaptive_frontline, 0);
                }
                if (ChaosCloneWarsD12Active() && chosen == native &&
                    swarm_count > CHAOS_D12_CW_NATIVE_REINFORCE_BATCH) {
                    swarm_count = CHAOS_D12_CW_NATIVE_REINFORCE_BATCH;
                }
                int rem_walk = surge_cap - committed_walking;
                int rem_budget = config.mission_budget - g_tracker.mission_spawned - (int)g_spawn_queue.count;
                if (swarm_count > rem_budget) swarm_count = rem_budget;
                if (swarm_count > rem_walk) swarm_count = rem_walk;
                if (swarm_count >= 1) {
                    int added = ChaosDispatchDiegeticPlatoonCore(gbase, director, chosen, diff, swarm_count,
                                                                  NULL, 0u, living_pos, NULL, living_players,
                                                                  NULL, NULL, 1, 0);
                    /* One busy foreign channel must not stall a second faction
                     * with its own positive deficit and independent source. */
                    if (!added && D12PartialCardinalityScope(gbase) && chosen != native) {
                        int other = 3 - native - chosen;
                        if (other >= 0 && other < CHAOS_FACTIONS && ChaosWeight(&config, other, diff) > 0 &&
                            g_rosters_loaded[other] && g_faction_resident[other] && PeersReadyForFaction(gbase, other) &&
                            (!D12OwnedScope(gbase) || D12CanReserve(other))) {
                            added=ChaosDispatchDiegeticPlatoonCore(gbase, director, other, diff, swarm_count,
                                                                   NULL, 0u, living_pos, NULL, living_players,
                                                                   NULL, NULL, 1, 0);
                        }
                        /* Foreign hulls can both be in flight. Native relief still
                         * passes the same fresh cardinality and reservation gates. */
                        if(!added && ChaosLauncherWar() && g_rosters_loaded[native] &&
                           (!D12OwnedScope(gbase) || D12CanReserve(native))){
                            if(swarm_count>CHAOS_D12_CW_NATIVE_REINFORCE_BATCH)
                                swarm_count=CHAOS_D12_CW_NATIVE_REINFORCE_BATCH;
                            (void)ChaosDispatchDiegeticPlatoonCore(gbase,director,native,diff,swarm_count,
                                NULL,0u,living_pos,NULL,living_players,NULL,NULL,1,0);
                        }
                    }
                }
            }
        }
    }

    ServiceVirtualBattalions(gbase, native, diff, living_pos, living_players, dt);

    g_ultrakill.telemetry_accum_s += dt;
    if (g_ultrakill.telemetry_accum_s >= 5.0f) {
        g_ultrakill.telemetry_accum_s = 0.0f;
        uint32_t real_units = g_em_snap.valid ? g_em_snap.live_slots : (uint32_t)g_tracker.total_live;
        uint32_t walk_units = g_em_snap.valid ? g_em_snap.walking_ai_slots : (uint32_t)g_tracker.total_live;
        uint32_t total_theater = walk_units + g_ultrakill.virtual_units_total;
        float r_m = (g_ultrakill.live_radius_factor > 0.1f
                     ? g_ultrakill.live_radius_factor * 1024.0f
                     : 390.0f * UltrakillResolveRadiusFactor(&g_host_opts));
        float area_km2 = 3.14159265f * r_m * r_m * 1e-6f;
        hf->log(self,
                "CHAOS_THEATER_TELEMETRY: preset=%s real_em_live=%u walking_ai=%u em_walk=%u perc=%u em_free=%u chaos_tracked=%d virtual_regiments=%u virtual_units=%u total_theater_units=%u queued=%u recycled=%u air_f=%u air_e=%u gunships=%u orb_f=%u orb_e=%u atte_salvos=%u radius_m=%.1f area_km2=%.2f salvos=%u promoted=%u via_transport=%u via_breach=%u via_dropzone_escort=%u via_outpost=%u via_occluded_defilade=%u blocked_no_source=%u visible_bare_ground=%u",
                cd_theater_preset_name(g_host_opts.theater_preset),
                real_units,
                walk_units,
                g_em_snap.valid ? g_em_snap.em_walking_ai_slots : 0u,
                g_em_snap.valid ? g_em_snap.perc_ai_slots : 0u,
                g_em_snap.valid ? g_em_snap.free_slots : 0u,
                g_tracker.total_live,
                g_ultrakill.virtual_regiments_active,
                g_ultrakill.virtual_units_total,
                total_theater,
                g_spawn_queue.count,
                g_ultrakill.stragglers_recycled_total,
                g_ultrakill.friendly_air_runs_total,
                g_ultrakill.enemy_air_runs_total,
                g_ultrakill.enemy_gunships_spawned_total,
                g_ultrakill.friendly_orbitals_total,
                g_ultrakill.enemy_orbitals_total,
                g_ultrakill.atte_salvos_total,
                (double)r_m,
                (double)area_km2,
                g_ultrakill.salvos_fired_total,
                g_ultrakill.promotions_total,
                g_delivery_stats.via_transport,
                g_delivery_stats.via_breach,
                g_delivery_stats.via_dropzone_escort,
                g_delivery_stats.via_outpost,
                g_delivery_stats.via_occluded_defilade, g_delivery_stats.blocked_no_source,
                g_delivery_stats.visible_bare_ground);
    }
}

/* ---- Config Bridge, Kill Switch, Events & Game-Thread Loop ----------------------------------------------------- */

static int ClampInt_(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static void FormatBridgeValues(char* out, size_t cap)
{
    snprintf(out, cap,
             "session=%lu\nenabled=%d\ncooldown_seconds=%d\nlanding_grace_seconds=%d\ntotal_cap=%d\n"
             "faction_cap=%d\nsquad_size=%d\nmission_budget=%d\ndroid_weight=%d\n"
             "squid_weight=%d\nbug_weight=%d\nair_runs_enabled=%d\natte_walker_support=%d\n",
             token,
             config.enabled ? 1 : 0,
             ClampInt_(config.cooldown, 10, 900),
             ClampInt_(config.grace, 6, 300),
             ClampInt_(config.total_cap, 1, 640),
             ClampInt_(config.faction_cap, 1, 400),
             ClampInt_(config.squad_size, 1, 32),
             ClampInt_(config.mission_budget, 1, 25000),
             ClampInt_(config.bots_weight, 0, 200),
             ClampInt_(config.squids_weight, 0, 200),
             ClampInt_(config.bugs_weight, 0, 200),
             config.air_runs_enabled ? 1 : 0,
             config.atte_walker_support ? 1 : 0);
}

static void Publish(void)
{
    FormatBridgeValues(g_published_bridge_text, sizeof g_published_bridge_text);
    FILE* f = bridge[0] && cd_get_file_mtime_100ns(bridge,NULL)>=0 ? fopen(bridge, "wb") : NULL;
    if (f) {
        fputs(g_published_bridge_text, f);
        fclose(f);
        cd_get_file_mtime_100ns(bridge, &g_published_bridge_mtime);
        g_last_bridge_seen_mtime = g_published_bridge_mtime;
        snprintf(g_last_bridge_seen_text, sizeof g_last_bridge_seen_text, "%s", g_published_bridge_text);
    }
}

static void ChaosUpdateConfig(const ChaosConfig* next)
{
    const int was_enabled = config.enabled;
    config = *next;
    if (!config.enabled) {
        ServiceChaosDropZones(GameBase(NULL), 1);
        ChaosCancelQueuedPassengers(END_DISABLED);
        if (g_pending.active) {
            ChaosTrackerReleaseUnusedReservations(&g_tracker, g_pending.faction);
            memset(&g_pending, 0, sizeof g_pending);
        }
    }
    /* Mission deadlines share one clock. A promoted host keeps the shared wave deadline. */
    if (!landed) ChaosReset(&clock_state, &config);
    else if (!g_shared_applied || !was_enabled || !config.enabled) {
        clock_state.next = clock_state.age + config.grace;
        if (g_d12_config_active && clock_state.next < g_d12_ground_grace.until)
            clock_state.next = g_d12_ground_grace.until;
    }
    g_shared_dirty = 1;
}

static void LoadOptions(const char* path, int session_required)
{
    if (!path || !path[0]) return;
    uint64_t bm = 0ULL;
    if (cd_get_file_mtime_100ns(path,&bm)!=1) return;
#ifndef CHAOS_UNIT_TEST
    if (session_required && bm && (bm==g_published_bridge_mtime || bm==g_last_bridge_seen_mtime)) return;
#endif
    FILE* f = fopen(path, "rb");
    char raw_buf[512];
    char line[160];
    ChaosConfig next = config;
    int count = 0;
    unsigned long session = 0;
    if (!f) return;
    if (session_required) {
        size_t got = fread(raw_buf, 1, sizeof(raw_buf) - 1u, f);
        raw_buf[got] = '\0';
        if ((g_published_bridge_text[0] && strcmp(raw_buf, g_published_bridge_text) == 0) ||
            (g_last_bridge_seen_text[0] && strcmp(raw_buf, g_last_bridge_seen_text) == 0 &&
             bm != 0ULL && bm == g_last_bridge_seen_mtime)) {
            fclose(f);
            return;
        }
        fseek(f, 0, SEEK_SET);
    }
    if (session_required &&
        (!fgets(line, sizeof line, f) || sscanf(line, "session=%lu", &session) != 1 || session != token)) {
        fclose(f);
        return;
    }
    while (fgets(line, sizeof line, f)) {
        if (!strchr(line, '\n') && !feof(f)) { fclose(f); return; }
        if (line[0] == '#' || line[0] == '\r' || line[0] == '\n') continue;
        if (!ChaosParse(&next, line)) { fclose(f); return; }
        ++count;
    }
    int valid = !ferror(f) && (!session_required || count == 12);
    fclose(f);
    if (!valid) return;
    if (!session_required) {
        g_ini_config = next;
    } else {
        if (bm == 0ULL) cd_get_file_mtime_100ns(path, &bm);
        if (bm != 0ULL) g_last_bridge_seen_mtime = bm;
        snprintf(g_last_bridge_seen_text, sizeof g_last_bridge_seen_text, "%s", raw_buf);
        const int pacing_unchanged =
            config.enabled == next.enabled &&
            config.cooldown == next.cooldown &&
            config.grace == next.grace &&
            config.total_cap == next.total_cap &&
            config.faction_cap == next.faction_cap &&
            config.squad_size == next.squad_size &&
            config.mission_budget == next.mission_budget &&
            config.bots_weight == next.bots_weight &&
            config.squids_weight == next.squids_weight &&
            config.bugs_weight == next.bugs_weight;
        if (pacing_unchanged) {
            g_ini_config.air_runs_enabled = next.air_runs_enabled;
            g_ini_config.atte_walker_support = next.atte_walker_support;
            if (g_has_session_config) {
                g_session_config.air_runs_enabled = next.air_runs_enabled;
                g_session_config.atte_walker_support = next.atte_walker_support;
            }
            if (memcmp(&config, &next, sizeof next) != 0) {
                config.air_runs_enabled = next.air_runs_enabled;
                config.atte_walker_support = next.atte_walker_support;
                g_shared_dirty = 1;
            }
            return;
        }
        if (bm != 0ULL) g_bridge_user_edit_mtime = bm;
        g_session_config = next;
        g_has_session_config = 1;
        g_d12_config_active = 0;
        if (g_host_opts.theater_preset == CD_THEATER_LEVEL12_ULTRAKILL)
            g_host_opts.theater_preset = CD_THEATER_CLONE_WARS;
        if (g_host_opts.chaos_intensity == CD_CHAOS_ULTRAKILL || g_host_opts.chaos_intensity == CD_CHAOS_CLONE_WARS)
            g_host_opts.chaos_intensity = CD_CHAOS_STANDARD;
        UltrakillSyncDifficulty12();
    }
    if (memcmp(&config, &next, sizeof next) != 0) {
        ChaosUpdateConfig(&next);
        hf->log(self, "CHAOS_OPTIONS: enabled=%d cooldown=%d grace=%d cap=%d faction_cap=%d squad=%d budget=%d",
                config.enabled, config.cooldown, config.grace, config.total_cap, config.faction_cap,
                config.squad_size, config.mission_budget);
    }
}

static int ChaosScaledTier(int diff){
    return (diff==10 || diff==11) && ChaosLauncherWar();
}
static void ChaosScaleDefaults(ChaosConfig* cfg,int diff){
    if(!ChaosScaledTier(diff))return;
    cfg->cooldown=diff==10?25:10;
    cfg->grace=diff==10?8:6;
    cfg->squad_size=10;
    cfg->total_cap=diff==10?64:156;
    cfg->faction_cap=diff==10?40:72;
    cfg->mission_budget=diff==10?3600:10000;
}
/* Cover the first rotation before returning to steady pacing. Only
 * adjust the next deadline. No second dispatch within a due tick. */
static void ChaosTierOpening(int diff,int living){
    if(diff==11 && living>1 && clock_state.attempts<(unsigned)living)
        clock_state.next=clock_state.age+7;
}

static int ChaosTierChoice(int diff,int native,int last,unsigned attempts){
    if(diff==11 && ChaosWeight(&config,native,diff)>0 &&
       (clock_state.age<360 ? (clock_state.age<60 || attempts%3!=0) :
                             (attempts%7==0 || attempts%7==3)))return native;
    if(last>=0 && last<3 && last!=native)return 3-native-last;
    return ChaosChooseForeignRotated(&config,native,diff,last,NextRand());
}

static void ChaosApplyEffectiveHostConfig(int live_diff, const char* log_tag)
{
    CdChaosIntensity eff_mode = cd_effective_chaos_for_difficulty(&g_host_opts, live_diff);
    ChaosConfig next;
    ChaosApplyHostIntensity(&next, &g_ini_config, eff_mode);
    if (g_host_opts.target_active_units > 0 && cd_host_options_active_for_difficulty(&g_host_opts, live_diff)) {
        int governed = UltrakillTargetRealAiCap(&g_host_opts, 0);
        next.total_cap = governed;
        next.faction_cap = (governed * 3) / 4;
    }
    ChaosScaleDefaults(&next,live_diff);
    if (g_host_opts.director_mode == CD_DIRECTOR_BEHIND_ENEMY_LINES) {
        next.atte_walker_support = 0;
        next.cooldown = cd_director_scale_cooldown(CD_DIRECTOR_BEHIND_ENEMY_LINES, next.cooldown,
                                                   CD_ARC_RECON_BEACHHEAD, 0, 0, NULL);
    }
    UltrakillSyncDifficulty12();
    if (memcmp(&config, &next, sizeof next) != 0) {
        ChaosUpdateConfig(&next);
        if (bridge[0]) Publish();
        hf->log(self, "%s: live_diff=%d intensity=%s preset=%s director=%s enabled=%d cooldown=%d grace=%d cap=%d faction_cap=%d squad=%d budget=%d",
                log_tag, live_diff, cd_chaos_intensity_name(eff_mode), cd_theater_preset_name(g_host_opts.theater_preset),
                cd_director_mode_name(g_host_opts.director_mode),
                config.enabled, config.cooldown, config.grace,
                config.total_cap, config.faction_cap, config.squad_size, config.mission_budget);
    }
}

static int ChaosHasActiveSessionOverride(void)
{
    if (!g_has_session_config) return 0;
    if (!g_host_opts.loaded_from_file) return 1;
    return cd_session_override_is_newer(g_host_options_mtime, g_bridge_user_edit_mtime);
}

static int ChaosTierTimer(int live_diff)
{
    return ChaosScaledTier(live_diff) && !ChaosHasActiveSessionOverride();
}

static void ChaosRestoreNonD12Config(int live_diff, const char* log_tag)
{
    int session_active = ChaosHasActiveSessionOverride();
    g_d12_config_active = 0;
    if (!session_active && g_host_opts.loaded_from_file) {
        ChaosApplyEffectiveHostConfig(live_diff, log_tag);
        return;
    }
    ChaosConfig target = session_active ? g_session_config : g_ini_config;
    UltrakillSyncDifficulty12();
    if (memcmp(&config, &target, sizeof target) != 0) {
        ChaosUpdateConfig(&target);
        if (bridge[0]) Publish();
        if (hf && self && hf->log) {
            hf->log(self, "%s: live_diff=%d source=%s enabled=%d cooldown=%d grace=%d cap=%d faction_cap=%d squad=%d budget=%d",
                    log_tag, live_diff, session_active ? "session" : "ini",
                    config.enabled, config.cooldown, config.grace,
                    config.total_cap, config.faction_cap, config.squad_size, config.mission_budget);
        }
    }
}

static int ChaosSyncLiveDifficultyConfig(uintptr_t gbase)
{
    int live_diff = ChaosLiveMissionDifficulty(gbase);
    if (live_diff <= 0) return 0;
    if (live_diff == g_last_mission_live_diff) return 1;
    g_last_mission_live_diff = live_diff;
    if (live_diff >= 12) {
        g_d12_config_active = (g_host_opts.chaos_intensity != CD_CHAOS_OFF) ? 1 : 0;
        if (g_d12_config_active || g_host_opts.loaded_from_file) {
            ChaosApplyEffectiveHostConfig(live_diff, "CHAOS_DIFF_GATE");
        }
        return 1;
    }
    if (ChaosHasActiveSessionOverride()) {
        if (g_d12_config_active) {
            ChaosRestoreNonD12Config(live_diff, "CHAOS_DIFF_GATE");
        }
        return 1;
    }
    if (g_host_opts.loaded_from_file) {
        g_d12_config_active = 0;
        ChaosApplyEffectiveHostConfig(live_diff, "CHAOS_DIFF_GATE");
    } else if (g_d12_config_active) {
        ChaosRestoreNonD12Config(live_diff, "CHAOS_DIFF_GATE");
    }
    return 1;
}

static void RefreshActivePackMode(int is_poll)
{
    if (g_hellforge_mods_path[0]) {
        uint64_t mm = 0ULL;
        int mst = cd_get_file_mtime_100ns(g_hellforge_mods_path, &mm);
        if (mst != 1) {
            g_hellforge_mods_mtime = 0ULL;
            g_detected_mods_mode = CD_MODE_AUTO;
        } else if (mst == 1 && (!is_poll || mm != g_hellforge_mods_mtime)) {
            uint64_t read_mtime = 0ULL;
            CdActiveMode det = CD_MODE_AUTO;
            int drc = cd_detect_hellforge_mods_mode_file(g_hellforge_mods_path, &read_mtime, &det);
            if (drc >= 0) {
                g_hellforge_mods_mtime = read_mtime ? read_mtime : mm;
                g_detected_mods_mode = det;
            } else {
                g_hellforge_mods_mtime=0;
                g_detected_mods_mode=CD_MODE_AUTO;
            }
        }
    } else {
        g_hellforge_mods_mtime = 0ULL;
        g_detected_mods_mode = CD_MODE_AUTO;
    }

    CdActiveMode eff = g_detected_mods_mode;
    if ((eff==CD_MODE_AUTO || eff==CD_MODE_REGULAR) && g_host_opts.active_mode!=CD_MODE_AUTO)
        eff=g_host_opts.active_mode;
    InterlockedExchange(&g_empire_mode_active, (eff == CD_MODE_EMPIRE) ? 1L : 0L);
    UpdateAirNoticeTheme();
}

static void RefreshLocalTacticalRadioPref(int is_poll)
{
    if (!g_host_options_path[0]) return;
    uint64_t hm = 0ULL, hsz = 0ULL;
    int st = cd_get_file_stat_100ns(g_host_options_path, &hm, &hsz);
    if (st == 0) {
        if (g_local_radio_opts_mtime != 0ULL || g_local_radio_opts_size != 0u) {
            g_local_radio_opts_mtime = 0ULL;
            g_local_radio_opts_size = 0u;
            ChaosTacticalRadioSetEnabled(1);
            ChaosTacticalRadioSetVolumePct(100);
        }
        return;
    }
    if (st < 0) return;
    if (is_poll && !cd_host_file_stat_changed(g_local_radio_opts_mtime, g_local_radio_opts_size, hm, hsz)) return;
    CdHostOptions ho;
    if (cd_load_host_options_file(g_host_options_path, &ho) == 1) {
        g_local_radio_opts_mtime = ho.mtime_100ns;
        g_local_radio_opts_size = ho.file_size_bytes;
        ChaosTacticalRadioSetEnabled(ho.tactical_radio_comms);
        ChaosTacticalRadioSetVolumePct(ho.tactical_radio_volume_pct);
    }
}

static void LoadHostOptions(int is_poll)
{
    if (hf && self && hf->session) {
        HfSession sess = {0};
        sess.role = 0xFFFFFFFFu;
        hf->session(self, &sess);
        if (sess.role == HF_SESSION_JOINER) {
            RefreshLocalTacticalRadioPref(is_poll);
            if (!is_poll) RefreshActivePackMode(0);
            return;
        }
    }
    uint64_t hm = 0ULL, hsz = 0ULL;
    CdHostOptions ho;
    int changed = g_host_options_path[0] && cd_get_file_stat_100ns(g_host_options_path, &hm, &hsz) == 1 &&
                  (!is_poll || cd_host_file_stat_changed(g_host_options_mtime, g_host_options_size, hm, hsz) ||
                   cd_host_file_stat_changed(g_local_radio_opts_mtime, g_local_radio_opts_size, hm, hsz));
    int parsed = changed && cd_load_host_options_file(g_host_options_path, &ho) == 1;
    if (parsed) {
        g_local_radio_opts_mtime = ho.mtime_100ns;
        g_local_radio_opts_size = ho.file_size_bytes;
        ChaosTacticalRadioSetEnabled(ho.tactical_radio_comms);
        ChaosTacticalRadioSetVolumePct(ho.tactical_radio_volume_pct);
        /* A presentation-only edit (tacticalRadioComms, tacticalRadioVolumePct,
         * walkerHudOpacityPct, walkerStartFirstPerson, or walkerToggleVk changed with all
         * gameplay options identical) must never clear an active in-game session config
         * override or reapply host gameplay mutators, whereas an explicit Launcher Apply
         * re-save applies normally. */
        if (is_poll && g_host_opts.loaded_from_file &&
            !cd_host_presentation_options_equal(&g_host_opts, &ho) &&
            cd_host_gameplay_options_equal(&g_host_opts, &ho)) {
            cd_host_copy_presentation_options(&g_host_opts, &ho);
            g_host_opts.mtime_100ns = ho.mtime_100ns;
            g_host_opts.file_size_bytes = ho.file_size_bytes;
            g_host_options_mtime = ho.mtime_100ns;
            g_host_options_size = ho.file_size_bytes;
            RefreshActivePackMode(is_poll);
            return;
        }
    }
    int loaded = parsed && !(is_poll && cd_session_override_is_newer(hm, g_bridge_user_edit_mtime));
    CdDirectorMode prev_director = g_host_opts.director_mode;
    if (loaded) {
        g_host_opts = ho;
        g_host_options_mtime = ho.mtime_100ns;
        g_host_options_size = ho.file_size_bytes;
    }
    RefreshActivePackMode(is_poll);
    if (!loaded) return;
    g_has_session_config = 0;
    int live_diff = 0;
    if (hf && self && hf->game_state && hf->game_state(self) == HF_STATE_MISSION) {
        live_diff = ChaosLiveMissionDifficulty(GameBase(NULL));
        if (live_diff > 0) g_last_mission_live_diff = live_diff;
        else live_diff = g_last_mission_live_diff;
    }
    g_d12_config_active = (live_diff >= 12 && ho.chaos_intensity != CD_CHAOS_OFF) ? 1 : 0;
    ChaosApplyEffectiveHostConfig(live_diff, "CHAOS_HOST_OPTIONS");
    if (is_poll && landed && config.enabled) {
        int arc_lull = 0;
        CdCampaignPhase arc_phase = cd_resolve_campaign_phase(clock_state.age, g_extraction != 0, &arc_lull);
        int eff_cd = cd_director_scale_cooldown(g_host_opts.director_mode, config.cooldown,
                                                arc_phase, arc_lull, g_op_momentum.score, &g_adaptive_frontline);
        double max_next = clock_state.age + (double)eff_cd;
        if (g_d12_config_active && max_next < g_d12_ground_grace.until) max_next = g_d12_ground_grace.until;
        if (clock_state.next > max_next) clock_state.next = max_next;
    }
    if (is_poll && prev_director != ho.director_mode && hf && self && hf->log) {
        g_arc_phase_logged = 0;
        hf->log(self, "CHAOS_DIRECTOR_RELOAD: director=%s prev=%s live_diff=%d momentum=%d",
                cd_director_mode_name(ho.director_mode), cd_director_mode_name(prev_director),
                live_diff, g_op_momentum.score);
    }
}

static void ResetMissionState(void);

/* Initialization and the game-thread update are the stop-file poll points.
 * Synchronous callbacks may run inside a package operation or mission teardown.
 * Keep them free of filesystem I/O and never tear down from a readiness query. */
static ULONGLONG next_stop_check;
static int Killed(void)
{
    if (!InterlockedCompareExchange(&stopped, 0, 0) && stop_file[0]) {
        ULONGLONG now=GetTickCount64();
        if(now<next_stop_check)return 0;
        next_stop_check=now+1000;
        DWORD a = GetFileAttributesA(stop_file);
        if ((a != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_FILE_NOT_FOUND) &&
            InterlockedCompareExchange(&stopped, 1, 0) == 0) {
            ResetMissionState();
            hf->log(self, "CHAOS_STOP: latched until session restart");
            SetStatusOnce("Chaos stopped until next session");
        }
    }
    return InterlockedCompareExchange(&stopped, 0, 0) != 0;
}

static int ReadyPhase(void)
{
    return InterlockedCompareExchange(&g_phase, PHASE_ACTIVE, PHASE_ACTIVE) == PHASE_ACTIVE &&
           !InterlockedCompareExchange(&stopped, 0, 0) &&
           !InterlockedCompareExchange(&g_resetting, 0, 0);
}

/* Caller owns g_resetting until all retirement callbacks are complete. */
static void ResetMissionStateLocked(int cleanup_active_world)
{
    int had_mission_landed = g_op_momentum.mission_landed;
    int new_momentum = cd_operation_momentum_complete_mission(&g_op_momentum);
    if (had_mission_landed && g_host_opts.director_mode == CD_DIRECTOR_CAMPAIGN_ARC && hf && self && hf->log) {
        hf->log(self, "CHAOS_DIRECTOR_MOMENTUM: missions=%u score=%d", g_op_momentum.missions_played, new_momentum);
    }
    cd_adaptive_frontline_init(&g_adaptive_frontline);
    g_arc_phase_logged = 0;
    g_last_logged_arc_phase = CD_ARC_RECON_BEACHHEAD;
    g_paused_entity_manager=g_paused_mission=0;
    g_extraction = g_floor_dispatch = 0;
    memset(g_tracked_facilities, 0, sizeof g_tracked_facilities);
    g_tracked_facility_count = 0u;
    g_facility_poll_age = 0.0;
    g_last_capital_takedown_age = -1000.0;
    g_extraction_takedown_fired = 0;
    g_escalation_takedown_fired = 0;
    g_air_wing_radio_fired = 0;
    g_em_snap_local_spawns = 0u;
    memset(&g_front,0,sizeof g_front);
    g_auto_packages.resident=0;
    g_swarm_due=0;
    if ((g_kill_credit_guard.stripped_damage || g_kill_credit_guard.stripped_kills || g_kill_credit_guard.preserved_kills) &&
        hf && hf->log && self) {
        hf->log(self, "CHAOS_KILL_CREDIT_SUMMARY: stripped_damage=%u stripped_kills=%u preserved_kills=%u",
                g_kill_credit_guard.stripped_damage, g_kill_credit_guard.stripped_kills, g_kill_credit_guard.preserved_kills);
    }
    CdKcReset(&g_kill_credit_guard);
    if ((g_map_capacity_guard.stamp_overflow_count > 0L ||
         g_map_capacity_guard.destr_soft_refused > 0L ||
         g_map_capacity_guard.destr_hard_refused > 0L ||
         g_map_capacity_guard.peak_destr_used > 0u) &&
        hf && hf->log && self) {
        hf->log(self, "CHAOS_MAP_CAPACITY_SUMMARY: peak_destr=%u soft_refused=%ld hard_refused=%ld stamp_overflow=%ld",
                g_map_capacity_guard.peak_destr_used,
                (long)g_map_capacity_guard.destr_soft_refused,
                (long)g_map_capacity_guard.destr_hard_refused,
                (long)g_map_capacity_guard.stamp_overflow_count);
    }
    CdMcgMissionReset(&g_map_capacity_guard);
    ChaosLogAndResetWoundPoolGuardSummary();
    ChaosLogAndResetEnemyCache64Summary();
    CdEndPressure(0);
    g_peak_players=1;
    g_coop_seen_in_mission = 0;
    g_coop_latch_logged = 0;
    if (g_owned_alias_destroy_retired > 0u && hf && hf->log && self) {
        hf->log(self, "CHAOS_OWNED_ALIAS_DESTROY_SUMMARY: epoch=%u retired=%u",
                g_mission_epoch, g_owned_alias_destroy_retired);
    }
    g_owned_alias_destroy_retired = 0u;
    if(g_owned_alias.issued && hf && hf->log && self)hf->log(self,"CHAOS_OWNED_ALIAS_BOUNDARY: pending=%u,%u,%u known=%u,%u,%u carry=capacity_only current_planning=reset no_cancellation_claim=1 closing_epoch=%u detached=1 process_stale_births=%u process_stale_health=%u process_stale_kills=%u",g_owned_alias.pending[0],g_owned_alias.pending[1],g_owned_alias.pending[2],CdAliasKnown(&g_owned_alias,0),CdAliasKnown(&g_owned_alias,1),CdAliasKnown(&g_owned_alias,2),g_mission_epoch,g_owned_alias.stale_births,g_owned_alias.stale_health,g_owned_alias.stale_kills);
    memset(g_auto_sources,0,sizeof g_auto_sources);
    memset(g_air_sources,0,sizeof g_air_sources);
    CdAliasBoundary(&g_owned_alias);
    memset(g_d12_null_plan, 0, sizeof g_d12_null_plan);
    memset(g_population_health_history,0,sizeof g_population_health_history);
    memset(g_recycle_history,0,sizeof g_recycle_history);
    memset(&g_recycle_cursor,0,sizeof g_recycle_cursor);
    g_patrol_next=g_patrol_cooldown=0;
    g_patrol_cursor=0;
    g_patrol_root=0;
    g_d12_seen_native_mask=0; g_d12_variety_queued_mask=0; g_d12_variety_total=0; g_d12_variety_next_age=45.0;
    memset(g_d12_variety_requested,0,sizeof g_d12_variety_requested);
    memset(g_d12_variety_resident,0,sizeof g_d12_variety_resident);
    g_d12_mission_issued=0; /* process cargo/alias debt deliberately retained for <=560 safety; ratio lock cleared across mission boundary */
    g_d12_owned_ever=0;
    for(int f=0;f<3;++f){g_d12_cargo_ratio_seen[f]=g_d12_cargo_troops[f];g_d12_cargo_ratio_until[f]=0.0;g_d12_cargo_ratio_expired[f]=(g_d12_cargo_troops[f]>0u)?1u:0u;}
    memset(&g_d12_ground_grace,0,sizeof g_d12_ground_grace);
    memset(&g_d12_observation_cache,0,sizeof g_d12_observation_cache);g_d12_observation_cache.log_age=-100.0;
    memset(g_owned_wait_log_age,0,sizeof g_owned_wait_log_age);memset(g_original_variant_log_age,0,sizeof g_original_variant_log_age);
    ChaosAbortAirPass(GameBase(NULL),"mission_boundary");
    ChaosAirNoticeClear();
    ChaosTacticalRadioResetMission();
    uintptr_t cur_gbase = GameBase(NULL);
    /* Finish old-world flight cancellation before closing its journal. */
    UltrakillSyncDirectorPatrolValve(0);
    AirVisualReset();g_air_cancel_retries=0;
    /* Entity IDs from the outgoing manager must never be resolved or
     * removed in a different world. Only an in-place stop can despawn. */
    ServiceChaosBugBreaches(cleanup_active_world ? cur_gbase : 0, 1);
    ServiceChaosDropZones(cur_gbase, 1);
    g_breach_enqueue=NULL;
    g_breach_enqueue_min_not_before=0;
    ChaosOutpostDoorReset(&g_outpost_doors);
    ChaosCancelQueuedPassengers(END_BOUNDARY);
    FlushChaosSpawnSummary("mission_reset");
    ChaosTraceReset();
    g_native_breach_requested=0;
    g_native_breach_resident=0;
    if (cleanup_active_world) {
        DespawnActiveGunships(cur_gbase);
        DespawnAtteWalkerIfActive(cur_gbase);
    }
    g_world_quiet=g_player_down=g_mission_closed=g_left_mission=0;
    uint32_t prior_claims=g_chaos_owned_pkg_count;
    int defer_prepare_ship = (hf && self && hf->game_state && hf->game_state(self) == HF_STATE_PREPARE_SHIP);
    if (!defer_prepare_ship) {
        ReleaseChaosOwnedPackages(cur_gbase);
    }
    g_ship_release_retries = g_chaos_owned_pkg_count ? 1u : 0u;
    if (defer_prepare_ship && g_chaos_owned_pkg_count) {
        g_ship_release_delay = CHAOS_PREPARE_SHIP_RELEASE_SETTLE_S;
    } else {
        g_ship_release_delay = g_chaos_owned_pkg_count
            ? (prior_claims - g_chaos_owned_pkg_count < CHAOS_RELEASE_SLICE ? 1.f : CHAOS_RELEASE_INTERVAL_S)
            : 0.f;
    }
    memset(&g_air_runs, 0, sizeof g_air_runs);
    memset(&g_pillar_ring, 0, sizeof g_pillar_ring);
    memset(g_native_gunships, 0, sizeof g_native_gunships);
    /* Keep the capacity debt across missions, along with its release clock.
     * Clearing only the clock turns a finite flight into a permanent block. */
    for (int f = 0; f < CHAOS_FACTIONS; ++f)
        for (int k = 0; k < 2; ++k)
            if (g_d12_cargo_slot_until[f][k] > 0.0)
                g_d12_cargo_slot_until[f][k] = CHAOS_D12_CARGO_WINDOW_TTL_S;
    g_last_chaos_transport_age = -1000.0;
    for (int f = 0; f < CHAOS_FACTIONS; ++f) {
        g_last_faction_transport_age[f] = -1000.0;
        g_last_faction_diegetic_age[f] = -1000.0;
    }
    memset(&g_delivery_stats, 0, sizeof g_delivery_stats);
    ChaosWriteAirSortiesState(0u);
#ifndef CHAOS_UNIT_TEST
    memset((void*)s_sensor_seen_units, 0, sizeof s_sensor_seen_units);
    InterlockedExchange(&g_sensor_unique_logged, 0L);
#endif
    ChaosClearSkyboxRounds("mission_boundary");
    memset(&g_skybox_orbitals, 0, sizeof g_skybox_orbitals);
    g_skybox_orbitals.after_reset=ChaosHullFileTime();
    memset(&g_spawn_log_agg, 0, sizeof g_spawn_log_agg);
    memset(&g_atte, 0, sizeof g_atte);
    landed = 0;
    g_native_faction = -1;
    g_last_foreign_faction = -1;
    g_preload_watchdog_s = 0.0f;
    g_straggler_recycle_s = 0.0f;
    g_normal_census_next_age = 0.0;
    memset(g_normal_uncertain,0,sizeof g_normal_uncertain);g_normal_migration_block=0;g_normal_failed_constructor_age=-10000.0;g_normal_population_dispatch=0;
    g_bot_smoke_requested = 0;
    g_bot_smoke_resident = 0;
    memset(&g_pending, 0, sizeof g_pending);
    memset(g_last_faction_masks, 0, sizeof g_last_faction_masks);
    memset(g_faction_resident, 0, sizeof g_faction_resident);
    memset(g_preload_ready_logged, 0, sizeof g_preload_ready_logged);
    memset(g_preload_refmap_warned, 0, sizeof g_preload_refmap_warned);
    memset(g_preload_requested, 0, sizeof g_preload_requested);
    memset(g_preload_built, 0, sizeof g_preload_built);
    memset(g_preload_count, 0, sizeof g_preload_count);
    memset(g_rosters_loaded, 0, sizeof g_rosters_loaded);
    g_em_snap.walking_family_valid = 0;
    memset(g_peer_sync, 0, sizeof g_peer_sync);
    memset(g_preload_faction_wait, 0, sizeof g_preload_faction_wait);
    g_preload_mission_time = 0.0f;
    g_client_aux_time_s = 0.0f;
    g_client_host_empire_mode = -1;
    UpdateAirNoticeTheme();
    g_spawning_gunship_slot = -1;
    g_preload_tokens = 0.0f;
    g_preload_deferred_logged = 0;
    g_last_player_mask = 0;
    g_last_active_perceivers = 0u;
    g_last_sent_resident_mask = 0xFFu;
    g_last_sent_in_mission = 0xFFu;
    g_next_client_status_ms = 0;
    g_share_poll = 0.0f;
    g_shared_dirty = 0;
    g_shared_applied = 0;
    g_last_foreign_spawn_age = -1000.0;
    memset(g_last_wave_anchor, 0, sizeof g_last_wave_anchor);
    g_has_last_wave_anchor = 0;
    g_wave_seq = 0u;
    g_prune_accum_s = 0.0f;
    g_em_snap.valid = 0;
    ChaosSpawnQueueReset(&g_spawn_queue);
    memset(g_ultrakill.battalions, 0, sizeof g_ultrakill.battalions);
    g_ultrakill.surge_accum_s = 0.0f;
    g_ultrakill.telemetry_accum_s = 0.0f;
    g_ultrakill.budget_refresh_s = 0.0f;
    g_ultrakill.salvo_budget_tokens = 0.0f;
    g_ultrakill.virtual_units_total = 0u;
    g_ultrakill.virtual_regiments_active = 0u;
    g_ultrakill.live_radius_factor = 0.0f;
    g_last_mission_live_diff = 0;
    if (g_d12_config_active) {
        ChaosRestoreNonD12Config(0, "CHAOS_MISSION_RESET");
    }
    memset(s_perc_cache_ht, 0, sizeof s_perc_cache_ht);
    s_perc_pass_seq = 0u;
    if (++g_mission_epoch == 0u) ++g_mission_epoch;
    g_ground_sequence = 0;
    g_last_sent_status_epoch = 0;
    memset(&g_last_adopted_state, 0, sizeof g_last_adopted_state);
    memset(g_tracked_facilities, 0, sizeof g_tracked_facilities);
    memset(g_tracked_facility_strikes, 0, sizeof g_tracked_facility_strikes);
    g_tracked_facility_count = 0u;
    g_facility_poll_age = 0.0;
    g_last_capital_takedown_age = -1000.0;
    g_extraction_takedown_fired = 0;
    g_escalation_takedown_fired = 0;
    g_air_wing_radio_fired = 0;
    g_takedown_bridge_dirty = 0;
    previous_host_peer = 0ULL;
    ChaosTacticalRadioResetMission();
    ChaosReset(&clock_state, &config);
    ChaosTrackerReset(&g_tracker);
}

static void ResetMissionState(void)
{
    if (InterlockedCompareExchange(&g_resetting, 1, 0) != 0) return;
    ResetMissionStateLocked(!g_inside_tick && state==HF_STATE_MISSION && hf && self && hf->game_state &&
                            hf->game_state(self)==HF_STATE_MISSION && !g_world_quiet && !g_player_down);
    InterlockedExchange(&g_resetting, 0);
}

/* The same gate covers request return, reset and state refresh. Session
 * shutdown may have been signalled while the request was in progress. */
static void CompleteMissionEndLocked(void)
{
    if (g_phase==PHASE_ACTIVE && !stopped) {
        ResetMissionStateLocked(0);
        if (g_phase==PHASE_ACTIVE && hf && self && hf->game_state)
            state = hf->game_state(self);
        g_mission_closed=state==HF_STATE_MISSION;
    }
    InterlockedExchange(&g_resetting, 0);
}

static int ChaosIsInMissionFlow(unsigned s)
{
    return s == HF_STATE_MISSION || s == HF_STATE_PREPARE_MISSION;
}

static int EntityHasResourceInEm(uint32_t eid, uint64_t expected_res)
{
    if (!g_em_snap.valid || g_em_snap.desc_end <= g_em_snap.desc_base) return 0;
    uint32_t cap = (uint32_t)((g_em_snap.desc_end - g_em_snap.desc_base) / UK_EM_DESCRIPTOR_STRIDE);
    if (cap > UK_EM_MAX_DESCRIPTOR_CAP) cap = UK_EM_MAX_DESCRIPTOR_CAP;
    for (uint32_t s = 0u; s < cap; ++s) {
        const uint8_t* p = g_em_snap.raw + (size_t)s * UK_EM_DESCRIPTOR_STRIDE;
        uint64_t res = 0ULL;
        uint32_t slot_eid = 0u;
        memcpy(&res, p + 0u, 8u);
        if (res != expected_res) continue;
        memcpy(&slot_eid, p + 8u, 4u);
        if (slot_eid == eid) return 1;
    }
    return 0;
}

static void ReconcileMigratedGunships(uintptr_t gbase)
{
    uint32_t found[CHAOS_MAX_CONCURRENT_GUNSHIPS];
    uint32_t found_net[CHAOS_MAX_CONCURRENT_GUNSHIPS];
    uint32_t pending_net[CHAOS_MAX_CONCURRENT_GUNSHIPS];
    int found_cnt = 0;
    int pending_cnt = 0;

    uintptr_t em = 0;
    int have_em = 0;
    uint32_t invalid_eid = 0xFFFFFFFFu;
    if (gbase && ProveChaosRuntime() && hf && hf->read) {
        have_em = ReadPtr(gbase + CHAOS_ENTITIES_RVA, &em);
        invalid_eid = ReadU32(gbase + UK_INVALID_ENTITY_RVA, 0xFFFFFFFFu);
        g_em_snap.valid = 0;
        ChaosRefreshEmSnapshot(gbase, clock_state.age);
    }

    /* Reconcile ONLY Chaos-owned gunship_net_ids[] replicated via ChaosSharedState â€” strictly fail-closed via
     * entity_of_network so host-local entity IDs or native Automaton Gunship Facility spawns are NEVER touched! */
    for (int i = 0; i < CHAOS_MAX_CONCURRENT_GUNSHIPS; ++i) {
        uint32_t net_id = g_air_runs.gunship_net_ids[i];
        if (net_id == 0u || net_id == 0x7FFFu || net_id == 0xFFFFFFFFu) continue;
        uint32_t eid = ResolveSharedGunshipEntity(net_id);
        if (eid == 0u) {
            int pdup = 0;
            for (int j = 0; j < pending_cnt; ++j) {
                if (pending_net[j] == net_id) { pdup = 1; break; }
            }
            if (!pdup && pending_cnt < CHAOS_MAX_CONCURRENT_GUNSHIPS) {
                pending_net[pending_cnt++] = net_id;
            }
            continue;
        }
        if (eid == 0xFFFFFFFFu || eid == invalid_eid) continue;
        int dup = 0;
        for (int j = 0; j < found_cnt; ++j) {
            if (found[j] == eid) { dup = 1; break; }
        }
        if (dup) continue;
        if (!EntityAlive(eid, NULL)) continue;
        if (!g_em_snap.valid || !EntityHasResourceInEm(eid, CHAOS_ENTITY_GUNSHIP)) continue;
        found[found_cnt] = eid;
        found_net[found_cnt] = net_id;
        ++found_cnt;
    }

    memset(g_air_runs.gunship_entities, 0, sizeof g_air_runs.gunship_entities);
    memset(g_air_runs.gunship_net_ids, 0, sizeof g_air_runs.gunship_net_ids);
    memset(g_air_runs.gunship_net_ttl_s, 0, sizeof g_air_runs.gunship_net_ttl_s);
    g_air_runs.gunship_replica_only = 0; /* Only validated local slots are installed below. */
    int keep_allowed = config.air_runs_enabled && (InterlockedCompareExchange(&g_empire_mode_active, 0, 0) == 0);
    int adopted = 0;
    for (int k = 0; k < found_cnt; ++k) {
        if (keep_allowed && adopted < CHAOS_MAX_CONCURRENT_GUNSHIPS) {
            g_air_runs.gunship_entities[adopted] = found[k];
            g_air_runs.gunship_net_ids[adopted] = found_net[k];
            ++adopted;
        } else if (have_em && Host() && EntityAuthorityAllowed(found[k], 1u)) {
            CallRemoveEntity(gbase, (void*)em, found[k]);
        }
    }
    for (int p = 0; p < pending_cnt && adopted < CHAOS_MAX_CONCURRENT_GUNSHIPS; ++p) {
        g_air_runs.gunship_net_ids[adopted] = pending_net[p];
        g_air_runs.gunship_net_ttl_s[adopted] = 5.0f;
        ++adopted;
    }
}

static void HandleHostMigration(unsigned old_host, unsigned new_host)
{
    if (old_host == new_host) return;
    unsigned queued = g_spawn_queue.count, portals = 0;
    for (unsigned i = 0; i < CHAOS_MAX_BUG_BREACHES; ++i)
        if (g_bug_breaches[i].id) ++portals;
    /* Discard only local unsent work. Do not issue world mutations against
     * portal EIDs after losing authority. Never cancel an entered alias. */
    ChaosCancelQueuedPassengers(END_HANDOFF);
    memset(g_bug_breaches, 0, sizeof g_bug_breaches);
    g_breach_enqueue = NULL;
    g_breach_enqueue_min_not_before = 0;
    g_d12_variety_queued_mask = 0;
    g_d12_variety_total = 0;
    memset(g_peer_sync, 0, sizeof g_peer_sync);
    g_em_snap.valid = 0;
    g_d12_observation_cache.valid = 0;
    ChaosClearSkyboxRounds("authority_handoff");
    memset(&g_skybox_orbitals,0,sizeof g_skybox_orbitals);
    g_skybox_orbitals.after_reset=ChaosHullFileTime();
    memset(g_auto_sources,0,sizeof g_auto_sources);
    memset(g_air_sources,0,sizeof g_air_sources);
    CdAliasBoundary(&g_owned_alias);
    memset(g_d12_null_plan, 0, sizeof g_d12_null_plan);
    /* Unknown escrow blocks the accelerated normal lane for this mission.
     * Do not poison later clean missions if the private ledger is empty. */
    if (CdAliasOutstanding(&g_owned_alias) || g_owned_alias.original_uncertain[0] ||
        g_owned_alias.original_uncertain[1] || g_owned_alias.original_uncertain[2])
        g_owned_alias.ambiguous = 1;
    g_normal_migration_block = 1;
    ChaosAbortAirPass(GameBase(NULL),"owner_change");
    AirVisualReset();g_air_cancel_retries=0;
    g_air_runs.sortie_ring_count=0;
    ChaosWriteAirSortiesState(0u);
    ChaosAirNoticeClear();
    int released = 0;
    if (g_pending.active) {
        released = g_tracker.reserved[g_pending.faction];
        ChaosTrackerReleaseUnusedReservations(&g_tracker, g_pending.faction);
        memset(&g_pending, 0, sizeof g_pending);
    }
    ServiceChaosDropZones(GameBase(NULL), 1);

    ChaosTrackerPrune(&g_tracker, EntityAlive, NULL);
    memset(g_last_faction_masks, 0, sizeof g_last_faction_masks);
    g_last_player_mask = 0;
    g_last_active_perceivers = 0u;
    perception_poll = 0.0f;
    g_share_poll = 0.0f;
    CdEndPressure(1);
    if (++g_mission_epoch == 0u) ++g_mission_epoch;
    g_ground_sequence = 0;
    g_last_sent_status_epoch = 0;
    memset(&g_last_adopted_state, 0, sizeof g_last_adopted_state);
    g_client_host_empire_mode = -1;
    UpdateAirNoticeTheme();

    if (!old_host && new_host) {
        /* During a mission retry the channel may still hold the previous
         * world's row. Never bootstrap pending IDs from it in preparation. */
        if (state == HF_STATE_MISSION && !g_shared_applied && HasChannelShare()) {
            ChaosSharedState st;
            if (hf->share_get(self, CHAOS_SHARE_KEY_STATE, &st, sizeof st) >= sizeof st &&
                ChaosSharedStateValid(&st)) {
                for (int i = 0; i < CHAOS_MAX_CONCURRENT_GUNSHIPS; ++i) {
                    uint32_t net_id = st.gunship_net_ids[i];
                    uint32_t resolved = ResolveSharedGunshipEntity(net_id);
                    g_air_runs.gunship_net_ids[i] = net_id;
                    g_air_runs.gunship_entities[i] = resolved;
                    g_air_runs.gunship_net_ttl_s[i] = (net_id != 0u && resolved == 0u) ? 5.0f : 0.0f;
                }
                if (st.capital_takedown_seq > g_capital_takedown_seq && st.capital_takedown_seq <= 3u) {
                    ULONGLONG now_td = GetTickCount64();
                    g_capital_takedown_seq = (uint32_t)st.capital_takedown_seq;
                    g_capital_takedown_reason = (st.capital_takedown_reason >= 1u && st.capital_takedown_reason <= 3u)
                                                    ? (uint32_t)st.capital_takedown_reason
                                                    : CHAOS_TAKEDOWN_REASON_OUTPOST;
                    g_last_capital_takedown_ms = now_td;
                    if (isfinite(clock_state.age)) g_last_capital_takedown_age = clock_state.age;
                    g_capital_takedown_publish_until = now_td + 15000ULL;
                    g_takedown_bridge_dirty = ChaosWriteAirSortiesState(HF_STATE_MISSION) ? 0 : 1;
                }
            }
        }
        ReconcilePeers(GameBase(NULL));
        ReconcileMigratedGunships(GameBase(NULL));
        ChaosSyncRemoteTakedownMissionAge();
        g_shared_dirty = 1;
        PublishSharedState(1);
    } else if (old_host && !new_host) {
        g_shared_applied = 0;
        g_last_sent_resident_mask = 0xFFu;
        g_last_sent_in_mission = 0xFFu;
        g_next_client_status_ms = 0;
        memset(g_ultrakill.battalions, 0, sizeof g_ultrakill.battalions);
        g_ultrakill.virtual_units_total = 0u;
        g_ultrakill.virtual_regiments_active = 0u;
        memset(g_air_runs.gunship_entities, 0, sizeof g_air_runs.gunship_entities);
        memset(g_air_runs.gunship_net_ids, 0, sizeof g_air_runs.gunship_net_ids);
        memset(g_air_runs.gunship_net_ttl_s, 0, sizeof g_air_runs.gunship_net_ttl_s);
        ChaosClearSkyboxRounds("lost_authority");
        g_atte.active = 0;
        g_atte.entity = 0u;
        g_atte.pending.mask = 0;
        g_atte.fire_cd_s = 0.0f;
        g_atte.redeploy_cd_s = 0.0f;
        g_atte.spawn_retry_s = 0.0f;
    }
    UltrakillSyncDifficulty12();

    double rem = (landed && clock_state.next > clock_state.age) ? (clock_state.next - clock_state.age) : 0.0;
    hf->log(self,
            "CHAOS_HOST_MIGRATION: old_host=%u new_host=%u landed=%u live=%d mission_spawned=%d released=%d cooldown_rem=%.1fs epoch=%u discarded_jobs=%u detached_portals=%u alias_outstanding=%u",
            old_host, new_host, landed, g_tracker.total_live, g_tracker.mission_spawned, released, rem,
            g_mission_epoch, queued, portals, CdAliasOutstanding(&g_owned_alias));
}

static void HandleJoinerUpstreamHostChanged(uint64_t old_host_peer, uint64_t new_host_peer)
{
    if (!old_host_peer || !new_host_peer || old_host_peer == new_host_peer) return;
    g_shared_applied = 0;
    memset(&g_last_adopted_state, 0, sizeof g_last_adopted_state);
    g_client_host_empire_mode = -1;
    ChaosAirNoticeClear();
    AirVisualReset();
    g_air_cancel_retries = 0;
    g_air_runs.sortie_ring_count = 0;
    ChaosWriteAirSortiesState(0u);
    ChaosClearSkyboxRounds("upstream_host_changed");
    memset(&g_skybox_orbitals, 0, sizeof g_skybox_orbitals);
    g_skybox_orbitals.after_reset = ChaosHullFileTime();
    memset(g_air_runs.gunship_entities, 0, sizeof g_air_runs.gunship_entities);
    memset(g_air_runs.gunship_net_ids, 0, sizeof g_air_runs.gunship_net_ids);
    memset(g_air_runs.gunship_net_ttl_s, 0, sizeof g_air_runs.gunship_net_ttl_s);
    g_air_runs.gunship_replica_only = 0;
    if (++g_mission_epoch == 0u) ++g_mission_epoch;
    g_last_sent_status_epoch = 0;
    g_last_sent_resident_mask = 0xFFu;
    g_last_sent_in_mission = 0xFFu;
    g_next_client_status_ms = 0;
    g_share_poll = 0.0f;
    UpdateAirNoticeTheme();
    if (hf && self && hf->log) {
        hf->log(self,
                "CHAOS_UPSTREAM_HOST_CHANGED: old_host_peer=%llu new_host_peer=%llu epoch=%u takedown_seq=%u live=%d mission_spawned=%d",
                (unsigned long long)old_host_peer, (unsigned long long)new_host_peer,
                g_mission_epoch, g_capital_takedown_seq, g_tracker.total_live, g_tracker.mission_spawned);
    }
}

static void HandleHostSessionTopologyChanged(unsigned old_session_role, unsigned new_session_role,
                                             unsigned cur_state, int was_in_mission)
{
    if (old_session_role == new_session_role) return;
    uintptr_t gbase = GameBase(NULL);
    unsigned pruned = 0u;
    if (old_session_role == HF_SESSION_HOST && new_session_role == HF_SESSION_SOLO) {
        if (was_in_mission && cur_state == HF_STATE_MISSION) {
            /* Keep mission co-op latch active across mid-mission all-peers departure so solo-only
             * owned aliases never flip on mid-mission. */
            if (!g_coop_seen_in_mission) {
                g_coop_seen_in_mission = 1;
                if (!g_coop_latch_logged && hf && self && hf->log) {
                    g_coop_latch_logged = 1;
                    hf->log(self, "CHAOS_COOP_MISSION_LATCH: latched=1 role=%u reason=prevent_midmission_solo_alias_flip",
                            old_session_role);
                }
            }
        } else if (cur_state != HF_STATE_MISSION) {
            g_coop_seen_in_mission = 0;
            g_coop_latch_logged = 0;
        }
        for (int i = 0; i < CHAOS_MAX_PEERS; ++i) {
            if (!g_peer_sync[i].active) continue;
            if (hf && self && hf->log) {
                hf->log(self, "CHAOS_PEER_LEAVE: peer=%llu resident_mask=0x%x",
                        (unsigned long long)g_peer_sync[i].peer, g_peer_sync[i].resident_mask);
            }
            memset(&g_peer_sync[i], 0, sizeof g_peer_sync[i]);
            ++pruned;
        }
        ChaosAirTerminalClear();
        UltrakillSyncDifficulty12();
        if (hf && self && hf->log) {
            hf->log(self, "CHAOS_HOST_TOPOLOGY: old_role=%u new_role=%u state=%u pruned_peers=%u coop_latched=%d",
                    old_session_role, new_session_role, cur_state, pruned, g_coop_seen_in_mission);
        }
    } else if (old_session_role == HF_SESSION_SOLO && new_session_role == HF_SESSION_HOST) {
        if (cur_state == HF_STATE_MISSION) {
            ChaosUpdateCoopSeenInMission(gbase);
        }
        (void)ReconcilePeers(gbase);
        g_shared_dirty = 1;
        PublishSharedState(1);
        UltrakillSyncDifficulty12();
        if (hf && self && hf->log) {
            hf->log(self, "CHAOS_HOST_TOPOLOGY: old_role=%u new_role=%u state=%u pruned_peers=0 coop_latched=%d",
                    old_session_role, new_session_role, cur_state, g_coop_seen_in_mission);
        }
    }
}

static void OnMessage(HfMod* mod, const HfEventInfo* info, void* user)
{
    (void)mod; (void)user;
    if (!ReadyPhase() || !ChaosWorkOpen() || !info || info->size < sizeof(HfMessageEvent)) return;
    const HfMessageEvent* m = (const HfMessageEvent*)info;
    if (AirVisualReceive(m)) return;
    if (ChaosAirNoticeReceive(hf, self, m, g_mission_epoch)) return;
    if (m->bytes < sizeof(ChaosPeerMsg) || !m->from || !Host()) return;

    ChaosPeerMsg pm;
    memcpy(&pm, m->data, sizeof pm);
    if (!ChaosPeerMsgValid(&pm) || pm.in_mission > 1u || (pm.resident_mask & 0xC0u)) return;
    /* A peer first reports its own epoch, then adopts the host's snapshot.
     * Stale positive receipts cannot attest residency after handoff. */
    int slot = -1, free_slot = -1;
    for (int i = 0; i < CHAOS_MAX_PEERS; i++) {
        if (g_peer_sync[i].active && g_peer_sync[i].peer == m->from) { slot = i; break; }
        if (!g_peer_sync[i].active && free_slot < 0) free_slot = i;
    }
    if (pm.epoch != g_mission_epoch) {
        /* A peer still preparing can only learn our epoch after joining.
         * Retain its full preparation grace without accepting a single
         * residency bit. An older packet cannot revoke current readiness. */
        if (slot >= 0 && !g_peer_sync[slot].hello_seen) {
            g_peer_sync[slot].hello_seen = 1u;
            g_peer_sync[slot].in_mission = 0u;
            g_peer_sync[slot].resident_mask = 0u;
        }
        g_shared_dirty = 1;
        return;
    }
    if (slot < 0) {
        if (free_slot < 0) return;
        slot = free_slot;
        g_peer_sync[slot].peer = m->from;
        g_peer_sync[slot].active = 1u;
        g_peer_sync[slot].joined_age = clock_state.age;
        g_peer_sync[slot].mission_entered_age = clock_state.age;
    }
    int first_hello = !g_peer_sync[slot].hello_seen;
    uint8_t prev_mask = g_peer_sync[slot].resident_mask;
    uint8_t prev_in_mission = g_peer_sync[slot].in_mission;
    g_peer_sync[slot].hello_seen = 1u;
    g_peer_sync[slot].resident_mask = pm.resident_mask;
    g_peer_sync[slot].in_mission = pm.in_mission;
    if (pm.in_mission && (first_hello || !prev_in_mission)) {
        /* H4: Joiner entered HF_STATE_MISSION (directly or after slow PrepareMission): grant full post-entry preload grace. */
        g_peer_sync[slot].mission_entered_age = clock_state.age;
    }
    g_peer_sync[slot].last_seen_age = clock_state.age;
    if (first_hello || prev_mask != pm.resident_mask || prev_in_mission != pm.in_mission) {
        hf->log(self, "CHAOS_PEER_READY: peer=%llu resident_mask=0x%x in_mission=%u",
                (unsigned long long)m->from, pm.resident_mask, pm.in_mission);
        if (first_hello) PublishSharedState(1);
        else g_shared_dirty=1;
    }
}

static void OnShare(HfMod* mod, const HfEventInfo* info, void* user)
{
    (void)mod; (void)user;
    if (!ReadyPhase() || !ChaosWorkOpen() || !info || info->size < sizeof(HfShareEvent)) return;
    const HfShareEvent* s = (const HfShareEvent*)info;
    if (s->key != CHAOS_SHARE_KEY_STATE || s->bytes < sizeof(ChaosSharedState) || Host()) return;

    ChaosSharedState st;
    memcpy(&st, s->value, sizeof st);
    ApplySharedState(&st);
}

/* SDK 20 has no parent on a spawn callback. Match a unique nearby
 * candidate, never simply the oldest flight of the same faction. A single
 * foreign wave without a transform is reported as an estimate. These
 * estimates never release alias debt or authorize a queued birth. */
static ChaosActiveDropZone* ChaosPassengerEstimate(int family, uint32_t entity)
{
    if (g_trace.active_job || family < 0 || family > CHAOS_SQUIDS ||
        !entity || entity == UINT32_MAX || !isfinite(clock_state.age) ||
        g_tracker.reserved[family] <= 0 || ChaosTrackerHasEntity(&g_tracker,entity)) return NULL;
    float pos[3];
    int located = EntityPosition(GameBase(NULL),entity,pos);
    ChaosActiveDropZone* candidate = NULL;
    unsigned flights = 0, first=0;
    for (unsigned i=0; i<CHAOS_MAX_DROP_ZONES; ++i) {
        ChaosActiveDropZone* dz = &g_drop_zones[i];
        if (!dz->id || dz->cancelled || dz->faction != family) continue;
        for (unsigned k=0; k<6; ++k) if (dz->seat_entities[k] == entity) return NULL;
        if (!dz->reserved_active || dz->unloaded_passengers >= dz->expected_passengers ||
            dz->unloaded_passengers >= 6 || clock_state.age < dz->opened_age ||
            clock_state.age >= dz->expires_age) continue;
        ++flights;
        if(!first)first=dz->id;
        if (located && !ChaosNearSource(pos,dz->lz_pos,18.0f,60.0f)) continue;
        if (!located && family == g_native_faction) continue;
        if (candidate) {
            ++g_delivery_stats.carrier_ambiguous;
            ChaosJournalAdd('A',family,entity,0,candidate->id,dz->id,located);
            return NULL;
        }
        candidate = dz;
    }
    if (!candidate) {
        if (flights) {
            ++g_delivery_stats.carrier_rejected;
            ChaosJournalAdd('X',family,entity,0,first,flights,located);
        }
        return NULL;
    }
    ChaosJournalAdd('C',family,entity,0,candidate->id,candidate->ship_eid,located);
    if (located) ++g_delivery_stats.carrier_matches;
    else ++g_delivery_stats.carrier_unlocated;
    return candidate;
}

static void OnSpawn(HfMod* mod, const HfEventInfo* info, void* user)
{
    (void)mod; (void)user;
    if (!ReadyPhase() || !info || info->size < sizeof(HfSpawnEvent)) return;
    if (hf->game_state(self) != HF_STATE_MISSION) return;
    const HfSpawnEvent* e = (const HfSpawnEvent*)info;
    if (e->resource == CHAOS_EXTRACTION_PELICAN && e->entity && e->entity != UINT32_MAX)
        g_extraction = 1;
    if (Host() && e->entity != 0u && e->entity != UINT32_MAX) {
        CdKcOnSpawn(&g_kill_credit_guard, hf, self, e->entity, e->resource, ChaosIsEnemyOrAliasResource);
    }
    int fam = ChaosEnemyFamilyEx(e->resource);

    if (!Host()) {
        if (!ChaosWorkOpen()) return;
        /* Read-only client / late-joiner passive tracking for host-migration budget & population continuity.
         * Chaos-owned gunships are carried explicitly via ChaosSharedState so native Gunships are never adopted. */
        if (fam < 0 || ChaosIsTransportResource(e->resource) ||
            e->resource == CHAOS_ENTITY_GUNSHIP || e->resource == 0x19E18B46EC55D94Aull) return;
        if (g_native_faction < 0) {
            uintptr_t gbase = GameBase(NULL);
            int native = -1, diff = 0;
            if (gbase && g_pins_ok && ReadDirectorContext(gbase, NULL, &native, &diff)) {
                g_native_faction = native;
            }
        }
        if (g_native_faction >= 0 && fam != g_native_faction) {
            if (ChaosTrackerRecordSpawnAt(&g_tracker, fam, e->entity, 0, clock_state.age)) {
                if (!g_shared_applied && (clock_state.age - g_last_foreign_spawn_age) >= 15.0) {
                    g_last_foreign_spawn_age = clock_state.age;
                    ++clock_state.attempts;
                    if (clock_state.next < clock_state.age + (double)config.cooldown) {
                        clock_state.next = clock_state.age + (double)config.cooldown;
                    }
                }
                hf->log(self, "CHAOS_PEER_OBSERVE: faction=%s entity=%u resource=%016llx auth=%u live=%d mission_spawned=%d",
                        chaos_faction_names[fam], e->entity, (unsigned long long)e->resource,
                        e->authority, g_tracker.live[fam], g_tracker.mission_spawned);
            }
        }
        return;
    }

    if (ChaosIsKnownCorpseWrapper(e->resource)) return;

    if (!EntityAuthorityAllowed(e->entity, e->authority)) {
        if (g_pending.active && fam != g_native_faction && e->resource != CHAOS_ENTITY_AVATAR &&
            g_pending.unmapped_logged < 2) {
            ++g_pending.unmapped_logged;
            hf->log(self, "CHAOS_SPAWN_UNMAPPED: faction=%s entity=%u resource=%016llx auth=0 pending_faction=%s elapsed=%.1fs",
                    (fam >= 0 && fam < CHAOS_FACTIONS) ? chaos_faction_names[fam] : "unknown",
                    e->entity, (unsigned long long)e->resource,
                    chaos_faction_names[g_pending.faction], g_pending.elapsed);
        }
        return;
    }

    int alias_family=CdAliasFamily(&g_owned_alias,e->resource);
    if(alias_family>=0){
        int adopted=CdAliasBirth(&g_owned_alias,alias_family,e->entity,e->info.update);
        if (adopted > 0) D12TrimNullPlan(alias_family);
        if(adopted>0 && ChaosTrackerRecordSpawnAt(&g_tracker,alias_family,e->entity,0,clock_state.age)){
            g_shared_dirty=1;ChaosTraceBirth(alias_family,e->entity,e->resource);
            ChaosTraceBirthSource(alias_family,e->entity,e->resource,0,0);
            ++g_spawn_log_agg.window_total;++g_spawn_log_agg.window_late;++g_spawn_log_agg.by_faction[alias_family];
        }
        hf->log(self,"CHAOS_OWNED_ALIAS_BIRTH: faction=%d entity=%u resource=%016llx adoption=%d pending=%u known=%u ambiguous=%d blocked=%d",
            alias_family,e->entity,(unsigned long long)e->resource,adopted,g_owned_alias.pending[alias_family],CdAliasKnown(&g_owned_alias,alias_family),g_owned_alias.ambiguous,g_owned_alias.blocked);
        return;
    }

    /* Accept a late private birth above for safety accounting only. */
    if(!ChaosWorkOpen())return;
    if (e->resource == CHAOS_ENTITY_GUNSHIP) {
        int is_chaos_gs = 0;
        if (e->entity != 0u && e->entity != 0xFFFFFFFFu &&
            e->network != 0u && e->network != 0x7FFFu && e->network != 0xFFFFFFFFu) {
            if (g_spawning_gunship_slot >= 0 && g_spawning_gunship_slot < CHAOS_MAX_CONCURRENT_GUNSHIPS) {
                g_air_runs.gunship_entities[g_spawning_gunship_slot] = e->entity;
                g_air_runs.gunship_net_ids[g_spawning_gunship_slot] = e->network;
                g_shared_dirty = 1;
                is_chaos_gs = 1;
            } else {
                for (int i = 0; i < CHAOS_MAX_CONCURRENT_GUNSHIPS; ++i) {
                    if (g_air_runs.gunship_entities[i] == e->entity) {
                        is_chaos_gs = 1;
                        if (g_air_runs.gunship_net_ids[i] != e->network) {
                            g_air_runs.gunship_net_ids[i] = e->network;
                            g_shared_dirty = 1;
                        }
                    }
                }
            }
        } else if (e->entity != 0u && e->entity != 0xFFFFFFFFu) {
            if (g_spawning_gunship_slot >= 0 && g_spawning_gunship_slot < CHAOS_MAX_CONCURRENT_GUNSHIPS) {
                is_chaos_gs = 1;
            } else {
                for (int i = 0; i < CHAOS_MAX_CONCURRENT_GUNSHIPS; ++i) {
                    if (g_air_runs.gunship_entities[i] == e->entity) { is_chaos_gs = 1; break; }
                }
            }
        }
        if (!is_chaos_gs && e->entity != 0u && e->entity != 0xFFFFFFFFu) {
            ChaosRecordNativeGunship(e->entity);
        }
        return;
    }

    if (fam < 0) {
        if (g_pending.active && e->resource != CHAOS_ENTITY_AVATAR && g_pending.unmapped_logged < 2) {
            ++g_pending.unmapped_logged;
            hf->log(self, "CHAOS_SPAWN_UNMAPPED: faction=unknown entity=%u resource=%016llx auth=1 pending_faction=%s elapsed=%.1fs",
                    e->entity, (unsigned long long)e->resource,
                    chaos_faction_names[g_pending.faction], g_pending.elapsed);
        }
        return;
    }

    if (ChaosIsTransportResource(e->resource)) {
        /* A ship the game created can provide a real escort source. No
         * seat edits, reservations or adoption by an unrelated request. */
        if (e->resource==CHAOS_ENTITY_DROPSHIP && e->entity && e->entity!=UINT32_MAX &&
            !g_tls_transport_init.active && D12Opening(CHAOS_BOTS) && !g_coop_seen_in_mission) {
            unsigned i=g_front.next_drop++ % 4;
            g_front.drops[i].eid=e->entity;
            g_front.drops[i].seen=clock_state.age;
        }
        int in_wave = (g_pending.active && g_pending.faction == fam);
        int matching_request = in_wave && g_tls_transport_init.active &&
            e->resource == (fam == CHAOS_BOTS ? CHAOS_ENTITY_DROPSHIP : CHAOS_ENTITY_WARPSHIP);
        int bound_dz = 0;
        for (unsigned i = 0u; i < CHAOS_MAX_DROP_ZONES; ++i) {
            ChaosActiveDropZone* dz = &g_drop_zones[i];
            if (!dz->id || dz->cancelled || (int)dz->faction != fam) continue;
            if (dz->ship_bound && dz->ship_eid == e->entity) {
                bound_dz = ChaosPendingZone(dz);
                matching_request = 0;
                break;
            }
        }
        /* Only a synchronous creation receipt can bind a ship by faction.
         * A later unrelated vanilla ship must never adopt orphaned escorts. */
        if (matching_request && !g_pending.ship_entity &&
            (!g_tls_transport_init.spawned_ship_eid || g_tls_transport_init.spawned_ship_eid == e->entity) &&
            e->entity && e->entity != UINT32_MAX) {
            g_tls_transport_init.spawned_ship_eid = e->entity;
            ++g_pending.ship_seen;
            g_pending.ship_entity = e->entity;
            if (!g_pending.cargo_patched && g_pins_ok) {
                uintptr_t gbase = GameBase(NULL);
                uint32_t cf = ChaosCargoFactionFromFaction(fam);
                if (gbase && cf) {
                    FixTransportCargoSlot(gbase, fam, cf, UINT32_MAX, e->entity, NULL, 0);
                }
            }
        }
        if (in_wave || bound_dz || (g_native_faction >= 0 && fam != g_native_faction)) {
            hf->log(self, "CHAOS_TRANSPORT_SPAWN: faction=%s entity=%u resource=%016llx ship_seen=%d elapsed=%.1fs cargo_patched=%d",
                    chaos_faction_names[fam], e->entity, (unsigned long long)e->resource,
                    in_wave ? g_pending.ship_seen : (bound_dz ? 1 : 0),
                    in_wave ? g_pending.elapsed : 0.0,
                    in_wave ? g_pending.cargo_patched : 1);
        }
        return;
    }
    if (e->resource == 0x19E18B46EC55D94Aull) return;

    unsigned near_before=g_delivery_stats.carrier_matches;
    ChaosActiveDropZone* passenger_dz = ChaosPassengerEstimate(fam,e->entity);
    int located_seat=near_before!=g_delivery_stats.carrier_matches;

    /* Aggregate spawn telemetry in-memory (flushed every ~12s, on wave completion, and on mission reset)
     * instead of synchronous per-unit main-thread disk flushes that caused hitch spikes under heavy waves! */
    if (passenger_dz &&
        !(D12OwnedScope(GameBase(NULL)) && CdAliasFamily(&g_owned_alias,e->resource)>=0)) {
        if (ChaosTrackerRecordSpawnAt(&g_tracker, fam, e->entity, 1, clock_state.age)) {
            if (ChaosPendingZone(passenger_dz)) ++g_pending.unloaded_count;
            passenger_dz->seat_entities[passenger_dz->unloaded_passengers++] = e->entity;
            --passenger_dz->reserved_active;
            g_shared_dirty = 1;
            ChaosTraceBirth(fam,e->entity,e->resource);
            ChaosTraceBirthSource(fam,e->entity,e->resource,located_seat?1:2,passenger_dz->id);
            ++g_spawn_log_agg.window_total;
            ++g_spawn_log_agg.window_wave;
            if (fam >= 0 && fam < CHAOS_FACTIONS) ++g_spawn_log_agg.by_faction[fam];
        }
    } else if (g_native_faction >= 0 && fam != g_native_faction) {
        if (ChaosTrackerRecordSpawnAt(&g_tracker, fam, e->entity, 0, clock_state.age)) {
            g_shared_dirty = 1;
            ChaosTraceBirth(fam,e->entity,e->resource);
            ChaosTraceBirthSource(fam,e->entity,e->resource,3,0);
            ++g_spawn_log_agg.window_total;
            ++g_spawn_log_agg.window_late;
            if (fam >= 0 && fam < CHAOS_FACTIONS) ++g_spawn_log_agg.by_faction[fam];
        }
    }
}

static void OnOwnedAliasKill(HfMod* mod,const HfEventInfo* info,void* user)
{
    (void)mod;(void)user;
    if(!ReadyPhase() || !Host() || !info || info->size<sizeof(HfKillEvent))return;
    const HfKillEvent* event=(const HfKillEvent*)info;
    ChaosPopulationObserveKill(event->victim);
    ChaosRecycleObserveKill(event->victim);
    CdAliasDeath(&g_owned_alias,event->victim);
}

/* Authoritative same-mission DestroyEntity (game.dll+0xFDC820) retirement witness:
 * Native director patrol culling / distance despawns destroy owned_alias actors via
 * RemoveEntity -> PendingRemovalPass -> DestroyEntity without emitting KillDispatch
 * (HF_ON_KILL) or leaving a HealthManager corpse row for 250ms tracker polls.
 * Retires an active (!detached, status==1) same-mission owned_alias actor ONLY when:
 *   1. Executed on the authoritative game thread in HF_STATE_MISSION solo/host scope;
 *   2. `world` matches live EntityManager and `record` aligns to offset +0 or +8 of a
 *      valid 24-byte EntityDescriptor holding an owned_alias resource and matching EID;
 *   3. EngineEntityIndex generation equals (eid >> 22) BEFORE `orig`; and
 *   4. AFTER `orig` returns in the same mission epoch, EngineEntityIndex generation has
 *      advanced AND the descriptor's EID slot no longer holds `eid` (refused `forced==0`
 *      ownership checks or partial/unverified mutations fail closed).
 * Prior-mission (`detached==1`) reservations are never touched. */
static void ChaosHandleOwnedAliasDestroy(HfFn_DestroyEntity orig, void* world, void* record, uint8_t forced)
{
    if (!orig) return;
    int qualified = 0;
    DWORD gt = (DWORD)InterlockedCompareExchange(&g_game_thread_id, 0, 0);
    size_t gsize = 0, esize = 0;
    uintptr_t gbase = 0, ebase = 0, live_em = 0, desc_addr = 0, ent_mgr = 0, gens = 0;
    uint32_t ent_size = 0, eid = 0, idx = 0, epoch_before = 0;
    uint64_t res_before = 0ULL;
    uint8_t want_gen = 0;
    int fam = -1;
    CdAliasIdentity id_before = {0};

    if (gt != 0u && GetCurrentThreadId() == gt &&
        world != NULL && record != NULL &&
        ReadyPhase() && !package_request_active &&
        hf != NULL && self != NULL && hf->read != NULL && hf->game_state != NULL &&
        hf->game_state(self) == HF_STATE_MISSION &&
        Host() && !g_coop_seen_in_mission &&
        g_owned_alias.enabled && !g_owned_alias.blocked && !g_owned_alias.ambiguous &&
        g_owned_alias.identity_count > 0u && g_owned_alias.identity_count <= CD_ALIAS_IDENTITIES) {
        /* Fast 12-byte pre-screen inside the 24-byte slot (safe for both +0 and +8 offsets)
         * so 99.9% of non-alias entity destructions skip layout/manager reads completely. */
        uint8_t probe[12];
        uintptr_t rec_ptr = (uintptr_t)record;
        if (ReadMem(rec_ptr, probe, sizeof probe)) {
            uint32_t eid_at_0 = 0u, eid_at_8 = 0u;
            memcpy(&eid_at_0, probe + 0u, 4);
            memcpy(&eid_at_8, probe + 8u, 4);
            int hit8 = (eid_at_8 != 0u && eid_at_8 != UINT32_MAX) ? CdAliasFind(&g_owned_alias, eid_at_8) : -1;
            int hit0 = (hit8 < 0 && eid_at_0 != 0u && eid_at_0 != UINT32_MAX) ? CdAliasFind(&g_owned_alias, eid_at_0) : -1;
            if ((hit8 >= 0 && !g_owned_alias.identities[hit8].detached && g_owned_alias.identities[hit8].status == 1u) ||
                (hit0 >= 0 && !g_owned_alias.identities[hit0].detached && g_owned_alias.identities[hit0].status == 1u)) {
                gbase = GameBase(&gsize);
                ebase = ExeBase(&esize);
                if (gbase && gsize >= CHAOS_ENTITIES_RVA + 8u &&
                    ebase && esize >= CHAOS_EXE_ENTITIES_RVA + 8u &&
                    ReadPtr(gbase + CHAOS_ENTITIES_RVA, &live_em) && live_em == (uintptr_t)world) {
                    CdEmLayout layout = cd_em_resolve_hf(gbase, hf->read);
                    uintptr_t dbase = cd_em_records_base(live_em, layout.records_offset);
                    size_t table_bytes = (size_t)layout.capacity * CD_EM_RECORD_STRIDE;
                    if (dbase != 0u && table_bytes >= CD_EM_RECORD_STRIDE &&
                        dbase <= UINTPTR_MAX - table_bytes &&
                        rec_ptr >= dbase && rec_ptr < dbase + table_bytes) {
                        size_t rel = rec_ptr - dbase;
                        size_t rem = rel % CD_EM_RECORD_STRIDE;
                        if (rem == 0u || rem == CD_EM_NET_ENTITY_FIELD) {
                            desc_addr = dbase + (rel - rem);
                            uint8_t desc_before[CD_EM_RECORD_STRIDE];
                            if (desc_addr + CD_EM_RECORD_STRIDE <= dbase + table_bytes &&
                                ReadMem(desc_addr, desc_before, sizeof desc_before)) {
                                memcpy(&res_before, desc_before + 0u, 8);
                                memcpy(&eid, desc_before + 8u, 4);
                                uint32_t inv_eid = ReadU32(gbase + UK_INVALID_ENTITY_RVA, 0xFFFFFFFFu);
                                fam = CdAliasFamily(&g_owned_alias, res_before);
                                if (fam >= 0 && fam < CHAOS_FACTIONS &&
                                    eid != 0u && eid != UINT32_MAX && eid != inv_eid) {
                                    int found = CdAliasFind(&g_owned_alias, eid);
                                    if (found >= 0) {
                                        id_before = g_owned_alias.identities[found];
                                        idx = eid & 0x3FFFFFu;
                                        want_gen = (uint8_t)((eid >> 22) & 0xFFu);
                                        uint8_t gen_before = 0u;
                                        if (!id_before.detached && id_before.status == 1u &&
                                            (int)id_before.faction == fam &&
                                            ReadPtr(ebase + CHAOS_EXE_ENTITIES_RVA, &ent_mgr) &&
                                            ReadMem(ent_mgr + 0x80u, &ent_size, 4) && idx < ent_size &&
                                            ReadPtr(ent_mgr + 0x88u, &gens) &&
                                            ReadMem(gens + idx, &gen_before, 1) && gen_before == want_gen) {
                                            epoch_before = g_mission_epoch;
                                            qualified = 1;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    orig(world, record, forced);
    if (!qualified) return;

    if (!ReadyPhase() || package_request_active || epoch_before != g_mission_epoch ||
        (DWORD)InterlockedCompareExchange(&g_game_thread_id, 0, 0) != gt ||
        !hf || !self || !hf->read || !hf->game_state ||
        hf->game_state(self) != HF_STATE_MISSION ||
        !Host() || g_coop_seen_in_mission ||
        !g_owned_alias.enabled || g_owned_alias.blocked || g_owned_alias.ambiguous ||
        g_owned_alias.identity_count > CD_ALIAS_IDENTITIES) {
        return;
    }
    uintptr_t live_em_after = 0u, ent_mgr_after = 0u, gens_after = 0u;
    uint32_t ent_size_after = 0u, eid_after = 0u;
    uint8_t gen_after = want_gen;
    uint8_t desc_after[CD_EM_RECORD_STRIDE];
    if (!ReadPtr(gbase + CHAOS_ENTITIES_RVA, &live_em_after) || live_em_after != live_em ||
        !ReadPtr(ebase + CHAOS_EXE_ENTITIES_RVA, &ent_mgr_after) || ent_mgr_after != ent_mgr ||
        !ReadMem(ent_mgr + 0x80u, &ent_size_after, 4) || idx >= ent_size_after ||
        !ReadPtr(ent_mgr + 0x88u, &gens_after) || gens_after != gens ||
        !ReadMem(gens + idx, &gen_after, 1) ||
        !ReadMem(desc_addr, desc_after, sizeof desc_after)) {
        return;
    }
    memcpy(&eid_after, desc_after + 8u, 4);
    if (gen_after == want_gen || eid_after == eid) return;

    int found_after = CdAliasFind(&g_owned_alias, eid);
    if (found_after < 0) return;
    CdAliasIdentity id_after = g_owned_alias.identities[found_after];
    if (id_after.detached || id_after.status != 1u || id_after.entity != eid ||
        id_after.faction != id_before.faction || id_after.update != id_before.update) {
        return;
    }
    ChaosPopulationObserveKill(eid);
    ChaosRecycleObserveKill(eid);
    CdAliasDeath(&g_owned_alias, eid);
    if (CdAliasDeathSeen(&g_owned_alias, eid)) {
        uint32_t n = ++g_owned_alias_destroy_retired;
        if (hf->log && (n <= 8u || (n & (n - 1u)) == 0u)) {
            hf->log(self, "CHAOS_OWNED_ALIAS_DESTROY_RETIRE: faction=%d entity=%u resource=%016llx retired=%u known=%u pending=%u",
                    fam, eid, (unsigned long long)res_before, n,
                    CdAliasKnown(&g_owned_alias, fam), g_owned_alias.pending[fam]);
        }
    }
}

/* SDK ChangeState runs the old exit handler BEFORE writing the new
 * state observed by HF_ON_MISSION_END. Just close admission here. Never
 * release packages, touch entities or take a lock inside the handler. */
static void ChaosChangeState(void *game,uint32_t next,void *data)
{
    InterlockedIncrement(&g_changing_state);
    if (state==HF_STATE_MISSION && g_phase==PHASE_ACTIVE) {
        if (next!=HF_STATE_MISSION) {
            g_mission_closed=1;
            g_left_mission=1;
        } else if (g_left_mission) g_left_mission=2; /* full retry between two polls */
        if (g_inside_tick) g_interrupted_tick=1;
    }
    g_change_state(game,next,data);
    InterlockedDecrement(&g_changing_state);
}

static void OnMissionEnd(HfMod* mod, const HfEventInfo* info, void* user)
{
    (void)mod; (void)info; (void)user;
    if (g_changing_state || !ReadyPhase() || InterlockedCompareExchange(&g_resetting,1,0) != 0) return;
    if(g_inside_tick)g_interrupted_tick=1;
    if (package_request_active) {
        package_end_pending=1;
        return;
    }
    CompleteMissionEndLocked();
}

/* A local beacon can precede the shared extraction shuttle. Its spawn and
 * the EM snapshot also cover remote callers and a host taking over. */
static void OnExtractionBeacon(HfMod* mod,const HfEventInfo* info,void* user)
{
    (void)mod; (void)user;
    if (!ReadyPhase() || !info || info->size < sizeof(HfStratagemEvent) ||
        hf->game_state(self) != HF_STATE_MISSION) return;
    uint32_t type = ((const HfStratagemEvent*)info)->type;
    if (type == HF_STRATAGEM_EXTRACTION_BEACON || type == HF_STRATAGEM_EMERGENCY_EXTRACTION_BEACON ||
        type == HF_STRATAGEM_IMMEDIATE_EXTRACTION_BEACON || type == HF_STRATAGEM_EXTRACT)
        g_extraction = 1;
}

static void OnPlayerChange(HfMod* mod,const HfEventInfo* info,void* user)
{
    (void)mod;(void)user;
    if(!ReadyPhase() || !info)return;
    if(info->kind==HF_ON_MISSION_START) {
        if (!g_left_mission) g_mission_closed=0;
    } else g_player_down=1;
    if(g_inside_tick)g_interrupted_tick=1;
}

static void OnSessionEnd(HfMod* mod, HfEvent ev, void* user)
{
    /* SDK v20 contract (hellforge_mod.h:60-65): HF_EVENT_SESSION_END runs on the loader watch thread
     * or under Windows process-exit loader lock â€” never call game.dll functions here.
     * In-session mission teardown is handled on the game thread via ResetMissionState(). */
    (void)mod; (void)ev; (void)user;
    InterlockedExchange(&g_phase, PHASE_ENDED);
}

static void PreloadClientAuxBundles(uintptr_t gbase, uintptr_t ebase, size_t esize, float dt, unsigned cur_state)
{
    /* Unconditionally preload Eagle, Gunship (!empire_mode), and AT-TE (!empire_mode) bundles on joiners (!Host())
     * regardless of joiner-local config.enabled / air_runs_enabled / atte_walker_support toggles so the host's
     * active configuration never stalls on a joiner's local settings. */
    if (Host() || !gbase || !g_pins_ok) return;
    float settle_s = (cur_state == HF_STATE_PREPARE_MISSION) ? CHAOS_PRELOAD_SETTLE_PREPARE_S : CHAOS_PRELOAD_SETTLE_S;
    g_client_aux_time_s += dt;
    if (g_client_aux_time_s < settle_s) return;
    if (cur_state == HF_STATE_PREPARE_MISSION) {
        if (g_native_faction < 0 || g_native_faction >= CHAOS_FACTIONS) return;
        for (int f = 0; f < CHAOS_FACTIONS; ++f) {
            if (f != g_native_faction && !g_faction_resident[f]) return;
        }
    }

    int empire_mode = EffectiveClientEmpireMode();
    const uint32_t bundle_epoch=g_mission_epoch;
    ChaosWarmAirBundles(gbase, ebase, esize, empire_mode);
    if (!ChaosStreamCurrent(bundle_epoch)) return;
    if (!empire_mode) (void)ChaosWarmWalkerBundle(gbase, ebase, esize);
}

/* One bounded slice on the game thread, including direct retries
 * which skip SHIP. Never call engine cleanup from SESSION_END. */
static void ChaosDrainRetiredClaims(float dt)
{
    if(!g_ship_release_retries || (g_ship_release_delay-=dt)>0 ||
       InterlockedCompareExchange(&g_resetting,1,0)!=0)return;
    uint32_t before=g_chaos_owned_pkg_count;
    if(g_phase==PHASE_ACTIVE && before)ReleaseChaosOwnedPackages(GameBase(NULL));
    if(!g_chaos_owned_pkg_count)g_ship_release_retries=0;
    g_ship_release_delay=g_chaos_owned_pkg_count
        ? (before-g_chaos_owned_pkg_count<CHAOS_RELEASE_SLICE ? 1.f : CHAOS_RELEASE_INTERVAL_S)
        : 0.f;
    InterlockedExchange(&g_resetting,0);
}

static uintptr_t ChaosMissionWorld(uintptr_t gbase)
{
    /* SDK 20 GameMode.mode and GameMode.mission disappear on transition. */
    uintptr_t mode=0,mission=0;
    return gbase && ReadPtr(gbase+0x33266A0u,&mode) && ReadU32(mode+8u,0u)==1u &&
           ReadPtr(mode+0x38u,&mission) ? mission : 0;
}

/* The engine can stay in state 4 throughout elimination. Leave the
 * director, EM, refcounts and every issued private reservation alone.
 * Portal IDs belong to the retiring world and must not be destroyed here. */
static void ChaosPauseWorld(uintptr_t gbase, const char* reason)
{
    if(g_world_quiet)return;
    g_world_quiet=1;
    memset(&g_front,0,sizeof g_front);
    unsigned queued=g_spawn_queue.count;
    ChaosAbortAirPass(gbase,reason);
    ChaosClearSkyboxRounds(reason);
    /* Keep the peer's last sequence so a delayed BEGIN cannot replay. */
    g_air_visual.active=0;
    g_air_runs.sortie_ring_count=0;
    g_air_cancel_retries=0;
    ChaosWriteAirSortiesState(0u);
    ChaosAirNoticeHide();
    g_atte.pending.mask=0;
    g_d12_ground_grace.ready=0;
    ChaosCancelQueuedPassengers(END_BOUNDARY);
    ServiceChaosDropZones(0,1);
    memset(&g_pending,0,sizeof g_pending);
    for (unsigned i=0;i<UK_EM_MAX_DESCRIPTOR_CAP;++i) g_recycle_history[i].last_sample=0;
    g_paused_mission=ChaosMissionWorld(gbase);
    g_paused_entity_manager=0;
    if (g_paused_mission) ReadPtr(gbase+CHAOS_ENTITIES_RVA,&g_paused_entity_manager);
    g_breach_enqueue=NULL;
    g_breach_enqueue_min_not_before=0;
    memset(g_ultrakill.battalions,0,sizeof g_ultrakill.battalions);
    g_ultrakill.virtual_units_total=g_ultrakill.virtual_regiments_active=0;
    g_ultrakill.salvo_budget_tokens=g_ultrakill.surge_accum_s=0;
    g_preload_tokens=0;
    g_em_snap.valid=g_d12_observation_cache.valid=0;
    g_shared_dirty=1;
    hf->log(self,"CHAOS_QUIESCE: epoch=%u reason=%s queued_cancelled=%u alias_debt=%u owned_packages=%u",
            g_mission_epoch,reason,queued,CdAliasOutstanding(&g_owned_alias),g_chaos_owned_pkg_count);
}

/* A temporary wipe may leave passive portals. Retire them without
 * another burst, only in their own world with matching resource + EID. */
static void ChaosRetirePausedPortals(uintptr_t gbase, uintptr_t mission)
{
    uintptr_t em=0;
    if (mission==g_paused_mission && Host() && g_paused_entity_manager &&
        ReadPtr(gbase+CHAOS_ENTITIES_RVA,&em) && em==g_paused_entity_manager) {
        ChaosRefreshEmSnapshot(gbase,clock_state.age);
        for (unsigned i=0;i<CHAOS_MAX_BUG_BREACHES && ChaosWorkOpen();++i) {
            uint32_t id=g_bug_breaches[i].portal;
            if (id && EntityHasResourceInEm(id,CHAOS_ENTITY_BUG_BREACH) &&
                EntityAlive(id,NULL) && EntityAuthorityAllowed(id,1u))
                CallRemoveEntity(gbase,(void*)em,id);
        }
    }
    memset(g_bug_breaches,0,sizeof g_bug_breaches);
    g_paused_entity_manager=g_paused_mission=0;
}

/* Returns:
 *   1 = positively alive
 *   0 = inconclusive read (retain without incrementing missing strikes)
 *  -1 = positively dead in HealthManager (hp <= 0 or life >= 2)
 *  -2 = absent / generation-recycled in a verified EntityManager + EM snapshot */
static int ChaosInspectTrackedFacility(uintptr_t gbase, uint32_t entity)
{
    if (!entity || entity == UINT32_MAX) return -2;
#ifdef CHAOS_UNIT_TEST
    if (g_mock.alive_override) return g_mock.alive_override(entity) ? 1 : -1;
#endif
    size_t esize = 0, gsize = 0;
    uintptr_t ebase = ExeBase(&esize);
    (void)GameBase(&gsize);
    if (!ebase || esize < CHAOS_EXE_ENTITIES_RVA + 8u) return 0;
    uintptr_t ent_mgr = 0, gens = 0;
    uint32_t size = 0;
    uint8_t gen = 0;
    uint32_t index = entity & 0x3FFFFFu;
    uint8_t want_gen = (uint8_t)((entity >> 22) & 0xFFu);
    if (!ReadPtr(ebase + CHAOS_EXE_ENTITIES_RVA, &ent_mgr) ||
        !ReadMem(ent_mgr + 0x80u, &size, sizeof size) ||
        !ReadPtr(ent_mgr + 0x88u, &gens)) {
        return 0; /* Inconclusive manager read */
    }
    if (index >= size) return -2;
    if (!ReadMem(gens + index, &gen, sizeof gen)) return 0; /* Inconclusive generation read */
    if (gen != want_gen) return -2;

    if (gbase && gsize >= CHAOS_HEALTH_RVA + 8u) {
        uintptr_t hm = 0, records = 0;
        uint32_t hidx = 0;
        if (ReadPtr(gbase + CHAOS_HEALTH_RVA, &hm) && HashFindU32(hm + 0x1030u, entity, &hidx) &&
            hidx < ReadU32(hm + 0x1020u, 0u) && ReadPtr(hm + 0x1058u, &records)) {
            int32_t hp = 0;
            uint32_t life = 2;
            if (ReadMem(records + (uintptr_t)hidx * 0x1B8u + 0x14u, &hp, 4) &&
                ReadMem(records + (uintptr_t)hidx * 0x1B8u + 0x19Cu, &life, 4)) {
                if (life >= 2u || hp <= 0) return -1;
            }
        }
    }
    for (uint32_t i = 0u; i < g_em_snap.em_cap; ++i) {
        const uint8_t* row = g_em_snap.raw + (size_t)i * UK_EM_DESCRIPTOR_STRIDE;
        uint64_t res = 0ULL;
        uint32_t slot_eid = 0u;
        memcpy(&res, row, 8u);
        memcpy(&slot_eid, row + 8u, 4u);
        if (slot_eid == entity && (ChaosIsBotFabricatorResource(res) || ChaosIsSquidOutpostResource(res))) {
            return 1;
        }
    }
    return -2;
}

static int ChaosTriggerCapitalTakedown(uint32_t reason)
{
    if (!Host() || !landed || !ChaosWorkOpen() || g_capital_takedown_seq >= 3u) return 0;
    LONG theme = InterlockedCompareExchange(&g_air_notice_theme_mode, 0L, 0L);
    if (theme != 1L && theme != 2L) return 0;
    if (!isfinite(clock_state.age) || clock_state.age < 25.0) return 0;
    ChaosSyncRemoteTakedownMissionAge();
    ULONGLONG now_ms = GetTickCount64();
    /* Honor the >= 120s per-category cooldown across all capital takedowns, including after host migration. */
    if (g_capital_takedown_seq > 0u) {
        if ((clock_state.age - g_last_capital_takedown_age) < 120.0) return 0;
        if (g_last_capital_takedown_ms != 0ULL && now_ms >= g_last_capital_takedown_ms &&
            (now_ms - g_last_capital_takedown_ms) < TAC_RADIO_CATEGORY_CD_MS) {
            return 0;
        }
    }

    ++g_capital_takedown_seq;
    g_capital_takedown_reason = reason;
    g_last_capital_takedown_age = clock_state.age;
    g_last_capital_takedown_ms = now_ms;
    g_capital_takedown_publish_until = now_ms + 15000ULL;
    g_takedown_bridge_dirty = ChaosWriteAirSortiesState(HF_STATE_MISSION) ? 0 : 1;
    (void)ChaosAirNoticeSendTakedown(hf, self, g_capital_takedown_seq, reason, g_mission_epoch);
    g_shared_dirty = 1;
    PublishSharedState(0);
    ChaosTacticalRadioScheduleTakedown(g_capital_takedown_seq, reason, now_ms);
    if (hf && self && hf->log) {
        hf->log(self, "CHAOS_CAPITAL_TAKEDOWN: seq=%u reason=%u epoch=%u age=%.1f theme=%ld",
                g_capital_takedown_seq, reason, g_mission_epoch, clock_state.age, (long)theme);
    }
    return 1;
}

static void ServiceCapitalTakedownsAndTacticalRadio(uintptr_t gbase, int live_diff)
{
    ChaosSyncRemoteTakedownMissionAge();
    ULONGLONG now_ms = GetTickCount64();
    LONG theme = InterlockedCompareExchange(&g_air_notice_theme_mode, 0L, 0L);
    (void)ChaosTacticalRadioServicePending(hf, self, now_ms, theme);
    if (g_takedown_bridge_dirty) {
        if (now_ms >= g_capital_takedown_publish_until || ChaosWriteAirSortiesState(HF_STATE_MISSION)) {
            g_takedown_bridge_dirty = 0;
        }
    }
    if (!Host() || !landed || !ChaosWorkOpen() || (theme != 1L && theme != 2L)) return;

    /* 1. Extraction beacon / Pelican phase: splash an overhead cruiser or announce LZ hold */
    if (g_extraction && !g_extraction_takedown_fired) {
        g_extraction_takedown_fired = 1;
        if (!ChaosTriggerCapitalTakedown(CHAOS_TAKEDOWN_REASON_EXTRACTION)) {
            (void)ChaosTacticalRadioEmit(
                TAC_CAT_EXTRACTION,
                "EXTRACTION CORRIDOR ACTIVE // HOLD LANDING ZONE",
                "LAMBDA EXTRACTION INBOUND // SECURE LANDING ZONE",
                now_ms, theme);
        }
    }

    /* 2. Outpost / Fabricator destruction (1 Hz bounded scan requiring positive death or 2 successive absent snapshots) */
    if (gbase && isfinite(clock_state.age) && clock_state.age >= g_facility_poll_age + 1.0) {
        g_facility_poll_age = clock_state.age;
        ChaosRefreshEmSnapshot(gbase, clock_state.age);
        if (g_em_snap.valid && g_em_snap.em_cap > 0u && g_em_snap.em_cap <= UK_EM_MAX_DESCRIPTOR_CAP) {
            int destroyed_facility = 0;
            uint32_t keep = 0u;
            for (uint32_t k = 0u; k < g_tracked_facility_count; ++k) {
                uint32_t eid = g_tracked_facilities[k];
                uint8_t strikes = g_tracked_facility_strikes[k];
                if (!eid) continue;
                int st = ChaosInspectTrackedFacility(gbase, eid);
                if (st == 1) {
                    g_tracked_facilities[keep] = eid;
                    g_tracked_facility_strikes[keep] = 0u;
                    ++keep;
                } else if (st == 0) {
                    /* Inconclusive read: retain facility and strike count unchanged */
                    g_tracked_facilities[keep] = eid;
                    g_tracked_facility_strikes[keep] = strikes;
                    ++keep;
                } else if (st == -1) {
                    destroyed_facility = 1;
                } else {
                    ++strikes;
                    if (strikes >= 2u) {
                        destroyed_facility = 1;
                    } else {
                        g_tracked_facilities[keep] = eid;
                        g_tracked_facility_strikes[keep] = strikes;
                        ++keep;
                    }
                }
            }
            g_tracked_facility_count = keep;
            if (destroyed_facility) {
                (void)ChaosTriggerCapitalTakedown(CHAOS_TAKEDOWN_REASON_OUTPOST);
            }
            for (uint32_t i = 0u; i < g_em_snap.em_cap && g_tracked_facility_count < 32u; ++i) {
                const uint8_t* row = g_em_snap.raw + (size_t)i * UK_EM_DESCRIPTOR_STRIDE;
                uint64_t res = 0ULL;
                uint32_t eid = 0u;
                memcpy(&res, row, 8u);
                memcpy(&eid, row + 8u, 4u);
                if (!eid || eid == UINT32_MAX || eid == g_em_snap.invalid_entity) continue;
                if (!ChaosIsBotFabricatorResource(res) && !ChaosIsSquidOutpostResource(res)) continue;
                int seen = 0;
                for (uint32_t k = 0u; k < g_tracked_facility_count; ++k) {
                    if (g_tracked_facilities[k] == eid) { seen = 1; break; }
                }
                if (!seen && ChaosInspectTrackedFacility(gbase, eid) == 1) {
                    g_tracked_facilities[g_tracked_facility_count] = eid;
                    g_tracked_facility_strikes[g_tracked_facility_count] = 0u;
                    ++g_tracked_facility_count;
                }
            }
        }
    }

    /* 3. Battle escalation / theater milestone cruiser takedown (guarantees live orbital climax on non-outpost maps too) */
    if (!g_escalation_takedown_fired && isfinite(clock_state.age) && clock_state.age >= 155.0) {
        int milestone = (g_tracker.mission_spawned >= 42) ||
                        (g_ultrakill.multi_ring_spawns_total >= 42u) ||
                        (live_diff >= 10 && clock_state.age >= 185.0);
        if (g_host_opts.director_mode == CD_DIRECTOR_CAMPAIGN_ARC) {
            int lull = 0;
            CdCampaignPhase ph = cd_resolve_campaign_phase(clock_state.age, g_extraction != 0, &lull);
            if (ph == CD_ARC_EXTRACTION_CLIMAX || (ph == CD_ARC_COUNTER_ATTACK_SURGE && clock_state.age >= 190.0)) {
                milestone = 1;
            }
        }
        if (milestone && ChaosTriggerCapitalTakedown(CHAOS_TAKEDOWN_REASON_ESCALATION)) {
            g_escalation_takedown_fired = 1;
        }
    }

    /* 4. Sparse high-signal tactical radio callouts (45s global / 120s category cooldown) */
    if (!g_air_wing_radio_fired && g_ultrakill.friendly_air_runs_total >= 1u) {
        if (ChaosTacticalRadioEmit(
                TAC_CAT_ALLIED_WAVE,
                "AIR WING ON STATION // CLOSE AIR SUPPORT ACTIVE",
                "TIE FLIGHT ON STATION // STRIKE SUPPORT ACTIVE",
                now_ms, theme)) {
            g_air_wing_radio_fired = 1;
        }
    }
    if (live_diff >= 10 && (g_tracker.total_live >= 22 || g_ultrakill.enemy_air_runs_total >= 2u) &&
        clock_state.age >= 65.0) {
        (void)ChaosTacticalRadioEmit(
            TAC_CAT_ARMOR_SURGE,
            "LONG-RANGE SENSORS // HEAVY CIS REINFORCEMENT SURGE",
            "AUSPEX CONTACT // HEAVY REBEL REINFORCEMENTS",
            now_ms, theme);
    }
}

static void ChaosUpdate(HfMod* mod, float dt, void* user)
{
    (void)mod; (void)user;
    InterlockedExchange(&g_game_thread_id, (LONG)GetCurrentThreadId());
    if(package_request_active)return;
    /* A long frame must still observe retirement. Never spend that elapsed
     * time on catch-up work. */
    int stalled=!isfinite(dt) || dt<0 || dt>5;
    if(stalled)dt=0;
    if(stopped){ChaosDrainRetiredClaims(dt);return;}
    if(!ReadyPhase() || Killed())return;
    g_recent_frame_dt = dt;
    if(g_air_clear_retries){
        --g_air_clear_retries;
        if(!ChaosTryWriteAirSortiesState(0u) && !g_air_clear_retries)
            hf->log(self,"CHAOS_VISUAL_RETIRE: clear_failed retries=4");
    }

    unsigned now = hf->game_state(self);
    if (g_left_mission==2 && now==HF_STATE_MISSION) ResetMissionState();
    unsigned session_role = CurrentSessionRole();
    unsigned host = (session_role == HF_SESSION_SOLO || session_role == HF_SESSION_HOST) ? 1u : 0u;
    unsigned role_changed = (host != previous_role);
    unsigned session_role_changed = (previous_session_role != 0xFFFFFFFFu && session_role != previous_session_role);
    uint64_t cur_host_peer = host ? 0ULL : ChaosAirNoticeHostPeer(hf, self);
    int stable_state=now==state;
    int in_flow_prev = ChaosIsInMissionFlow(state);
    int in_flow_now = ChaosIsInMissionFlow(now);
    if(now==HF_STATE_SHIP)g_normal_ownership_known=1; /* positively observed clean ship ownership */

    if (!in_flow_prev || !in_flow_now) {
        if (now != state) {
            unsigned prev_state = state;
            unsigned old_sess_role = previous_session_role;
            state = now;
            previous_role = host;
            previous_session_role = session_role;
            previous_host_peer = (!host && in_flow_now && cur_host_peer != 0ULL) ? cur_host_peer : 0ULL;
            ResetMissionState();
            if (now == HF_STATE_PREPARE_SHIP && prev_state != HF_STATE_PREPARE_SHIP &&
                g_ship_release_retries && g_ship_release_delay < CHAOS_PREPARE_SHIP_RELEASE_SETTLE_S) {
                g_ship_release_delay = CHAOS_PREPARE_SHIP_RELEASE_SETTLE_S;
            }
            if (!role_changed && session_role_changed && host) {
                HandleHostSessionTopologyChanged(old_sess_role, session_role, now, prev_state == HF_STATE_MISSION);
            }
        } else {
            unsigned old_sess_role = previous_session_role;
            previous_role = host;
            previous_session_role = session_role;
            previous_host_peer = 0ULL;
            if (!role_changed && session_role_changed && host) {
                HandleHostSessionTopologyChanged(old_sess_role, session_role, now, 0);
            }
            if(now==HF_STATE_SHIP || now==HF_STATE_PREPARE_SHIP)ChaosDrainRetiredClaims(dt);
            if(!ReadyPhase())return;
        }
        if (role_changed) {
            if (host) g_host_options_poll = 0.0f;
            UltrakillSyncDifficulty12();
        }
    } else if (now != state) {
        unsigned prev_state = state;
        unsigned old_sess_role = previous_session_role;
        uint64_t prev_hp = previous_host_peer;
        state = now;
        previous_role = host;
        previous_session_role = session_role;
        if (prev_state == HF_STATE_MISSION && now == HF_STATE_PREPARE_MISSION) {
            ResetMissionState();
            prev_hp = 0ULL;
        } else if (prev_state == HF_STATE_PREPARE_MISSION && now == HF_STATE_MISSION && !g_shared_applied) {
            landed = 0;
            memset(&g_pending, 0, sizeof g_pending);
            ChaosReset(&clock_state, &config);
            ChaosTrackerReset(&g_tracker);
        }
        if (role_changed) {
            previous_host_peer = (!host && cur_host_peer != 0ULL) ? cur_host_peer : 0ULL;
            if (host) g_host_options_poll = 0.0f;
            HandleHostMigration(host ? 0u : 1u, host);
        } else if (host) {
            previous_host_peer = 0ULL;
            if (session_role_changed) {
                HandleHostSessionTopologyChanged(old_sess_role, session_role, now, prev_state == HF_STATE_MISSION);
            } else {
                UltrakillSyncDifficulty12();
            }
        } else {
            if (cur_host_peer != 0ULL && prev_hp != 0ULL && cur_host_peer != prev_hp) {
                HandleJoinerUpstreamHostChanged(prev_hp, cur_host_peer);
            }
            if (cur_host_peer != 0ULL) previous_host_peer = cur_host_peer;
            UltrakillSyncDifficulty12();
        }
    } else if (role_changed) {
        if (host) g_host_options_poll = 0.0f;
        HandleHostMigration(previous_role, host);
        previous_role = host;
        previous_session_role = session_role;
        previous_host_peer = (!host && cur_host_peer != 0ULL) ? cur_host_peer : 0ULL;
    } else {
        unsigned old_sess_role = previous_session_role;
        previous_session_role = session_role;
        if (host) {
            previous_host_peer = 0ULL;
            if (session_role_changed) {
                HandleHostSessionTopologyChanged(old_sess_role, session_role, now, now == HF_STATE_MISSION);
            }
        } else if (cur_host_peer != 0ULL) {
            if (previous_host_peer != 0ULL && cur_host_peer != previous_host_peer) {
                HandleJoinerUpstreamHostChanged(previous_host_peer, cur_host_peer);
            }
            previous_host_peer = cur_host_peer;
        }
    }
    if(in_flow_now && in_flow_prev && g_ship_release_retries && stable_state){
        ChaosDrainRetiredClaims(dt);
        if(!ReadyPhase())return;
    }
    if(g_mission_closed || g_interrupted_tick)return;
    if(now==HF_STATE_MISSION && !in_flow_prev) {
        options_poll = 0;
        g_host_options_poll = 0.0f;
    }
    if (now == HF_STATE_MISSION) ChaosUpdateCoopSeenInMission(GameBase(NULL));

    if (options_poll <= 0.0f) g_host_options_poll = 0.0f;
    options_poll -= dt;
    if (options_poll <= 0.0f) {
        options_poll = 1.0f;
        LoadOptions(bridge, 1);
        LoadSkyboxOriginsFile();
    }
    g_host_options_poll -= dt;
    if (g_host_options_poll <= 0.0f) {
        g_host_options_poll = CD_HOST_OPTIONS_POLL_S;
        LoadHostOptions(1);
    }

    /* Read-only existing config/getter observation, at most 1Hz. No cap sync or
     * menu writes; keep late shipboard refusal evidence across mission resets. */
    uint64_t qa_tick_ms=GetTickCount64();
    ChaosMemorySample(qa_tick_ms,now);
    QaRaySample(qa_tick_ms,g_mission_epoch,now);
    double cap_now = (double)qa_tick_ms / 1000.0;
    if ((!g_cap_diagnostic.sampled || cap_now-g_cap_diagnostic.last_sample >= 1.0) &&
        (!g_cap_diagnostic.started || cap_now-g_cap_diagnostic.start <= 1800.0) &&
        g_cap_diagnostic.lines < 120u) {
        size_t cap_size=0; uintptr_t cap_game=GameBase(&cap_size);
        (void)CdCapDiagnosticTick(&g_cap_diagnostic,hf,self,cap_game,
                                 g_d12_slot.state==1,g_d12_slot.online_cap_raised,cap_now);
    }
    if (!in_flow_now) {
        g_d12_sync_poll -= dt;
        if (now < HF_STATE_SHIP || g_d12_sync_poll <= 0.0f) {
            ChaosEnsureD12SlotAndItem();
            if (now < HF_STATE_SHIP) {
                g_d12_sync_poll = 0.0f;
            } else if (g_d12_slot.state == 1 && g_d12_slot.online_cap_raised && g_d12_slot.item_synced) {
                g_d12_sync_poll = 5.0f;
            } else {
                g_d12_sync_poll = 0.10f;
            }
        }
        return;
    }

    /* Pre-stream foreign faction packages during HF_STATE_PREPARE_MISSION (Hellpod drop, gently paced at 4 pkgs/s)
     * so off-planet Chaos waves are resident and ready right as the 6-8s landing grace expires! */
    if (now == HF_STATE_PREPARE_MISSION) {
        if (stalled)return;
        if (ProveChaosRuntime()) {
            size_t pgsize = 0, pesize = 0;
            uintptr_t pgbase = GameBase(&pgsize), pebase = ExeBase(&pesize);
            if (pgbase) {
                const uint32_t preparing=g_mission_epoch;
                PreloadForeignFactionPackagesPaced(pgbase, pebase, pesize, dt, now, 1);
                if (!ChaosStreamCurrent(preparing)) return;
                if (!host) PreloadClientAuxBundles(pgbase, pebase, pesize, dt, now);
                if (!ChaosStreamCurrent(preparing)) return;
            }
        }
        if (!host) {
            SendClientStatusIfNeeded(now, ChaosRequiredClientMask(g_native_faction));
        }
        return;
    }
    if (now != HF_STATE_MISSION) return;

    if (!ProveChaosRuntime()) return;

    size_t gsize = 0, esize = 0;
    uintptr_t gbase = GameBase(&gsize), ebase = ExeBase(&esize);
    float living_pos[4][3];uint32_t living_avatars[4]={0};
    uintptr_t mission_world=ChaosMissionWorld(gbase);
    int living_players=mission_world?CollectLivingPlayers(gbase,living_pos,living_avatars):0;
    if(!mission_world || !living_players){
        if (mission_world && host && !living_players) {
            cd_operation_momentum_observe_tick(&g_op_momentum, 0, g_extraction != 0, 0.0);
        }
        ChaosPauseWorld(gbase,mission_world?"no_living_players":"mission_transition");
        /* Advance the poll deadline without issuing work or creating a
         * catch-up burst. A known solo respawn keeps its short retry. */
        if(mission_world && host && ChaosDue(&clock_state,&config,dt,landed) &&
           g_normal_ownership_known && !g_normal_migration_block &&
           !g_owned_alias.blocked && !g_owned_alias.ambiguous &&
           OwnedAliasLane(gbase,g_native_faction) && ChaosKnownRespawningPlayers(gbase))
            NormalPopulationPoll("known_respawn_no_players");
        if(ChaosAirTerminalPending())ChaosAirTerminalTick(hf,self,g_mission_epoch,GetTickCount64());
        return;
    }
    if(stalled || g_interrupted_tick)return;
    g_player_down=0;
    if(g_world_quiet){
        g_world_quiet=0;
        ChaosRetirePausedPortals(gbase,mission_world);
        hf->log(self,"CHAOS_RESUME: epoch=%u living=%d",g_mission_epoch,living_players);
    }
    if(!ChaosWorkOpen())return;
    ChaosInstallPassengerHooks(gbase);

    if (!g_map_capacity_guard.mission_enter_logged && hf && hf->read && hf->log) {
        g_map_capacity_guard.mission_enter_logged = 1;
        uint32_t d_high = 0u, d_cnt = 0u, d_nxt = 0u;
        (void)CdMcgReadDestructibleUsage(gbase, hf->read, &d_high, &d_cnt, &d_nxt);
        uint32_t d_used = d_cnt > d_nxt ? d_cnt : d_nxt;
        if (d_used > g_map_capacity_guard.peak_destr_used) g_map_capacity_guard.peak_destr_used = d_used;
        uintptr_t ent_state = 0;
        if (hf->read(gbase + CHAOS_ENTITIES_RVA, &ent_state, sizeof ent_state) == 0 && ent_state >= 0x10000u) {
            (void)CdMcgResolveDestructibleComponents(&g_map_capacity_guard, ent_state, gbase, hf->read);
        }
        hf->log(self, "CHAOS_MAP_CAPACITY_SNAPSHOT: stage=mission_enter destr_comp_mask=%d first_comp=%d destr_count=%u destr_next=%u destr_high=%u soft_refused=%ld hard_refused=%ld stamp_overflow=%ld",
                g_map_capacity_guard.comp_mask_ready, g_map_capacity_guard.first_comp_index,
                d_cnt, d_nxt, d_high,
                (long)g_map_capacity_guard.destr_soft_refused,
                (long)g_map_capacity_guard.destr_hard_refused,
                (long)g_map_capacity_guard.stamp_overflow_count);
    }

    if(ChaosAirTerminalPending())ChaosAirTerminalTick(hf,self,g_mission_epoch,GetTickCount64());
    if(g_air_cancel_retries){
        --g_air_cancel_retries;
        if(!ChaosWriteAirSortiesState(HF_STATE_MISSION) && !g_air_cancel_retries)
            hf->log(self,"CHAOS_VISUAL_RETIRE: publish_failed ttl_only=1");
    }
    /* All-peer curated foreign package preloading (smoothly paced, with 5.0s residency watchdog) */
    const uint32_t stream_epoch=g_mission_epoch;
    PreloadForeignFactionPackagesPaced(gbase, ebase, esize, dt, now, 1);
    if (!ChaosStreamCurrent(stream_epoch)) return;
    if (!host) {
        PreloadClientAuxBundles(gbase, ebase, esize, dt, now);
        if (!ChaosStreamCurrent(stream_epoch)) return;
    }

    g_prune_accum_s += dt;
    if (g_tracker.total_live <= 32 || g_prune_accum_s >= 0.25f) {
        g_prune_accum_s = 0.0f;
        ChaosPrepareAliveBatch(ebase, esize, gbase, gsize);
        g_trace.pruning = 1;
        ChaosTrackerPrune(&g_tracker, EntityAlive, &g_alive_ctx);
        g_trace.pruning = 0;
    }
    ChaosJournalPump(0);

    if(living_players>g_peak_players)g_peak_players=living_players;
    if(g_d12_owned_ever && now==HF_STATE_MISSION && hf && hf->session){HfSession role={0};role.role=UINT32_MAX;hf->session(self,&role);if(role.role!=HF_SESSION_SOLO)g_owned_alias.ambiguous=1;}
    ChaosUpdateD12GroundGrace(gbase,living_avatars,living_players);

    if (!host) {
        /* H4: Transmit in_mission: 0 -> 1 immediately on Tick 1 in HF_STATE_MISSION (even if Director context is still settling). */
        SendClientStatusIfNeeded(now, ChaosRequiredClientMask(g_native_faction));
        AirVisualClientTick();
        if (InterlockedCompareExchange(&g_capital_takedown_remote_dirty, 0L, 0L) != 0L) {
            ULONGLONG now_cl = GetTickCount64();
            if (now_cl >= g_capital_takedown_publish_until || ChaosWriteAirSortiesState(HF_STATE_MISSION)) {
                InterlockedExchange(&g_capital_takedown_remote_dirty, 0L);
            }
        }
        (void)ChaosTacticalRadioServicePending(
            hf, self, GetTickCount64(), InterlockedCompareExchange(&g_air_notice_theme_mode, 0L, 0L));
        /* Client / late-joiner: consume host state snapshot & keep clock aligned cleanly, NEVER spawn/mutate */
        if (landed) clock_state.age += (double)dt;
        ChaosSyncRemoteTakedownMissionAge();
        g_share_poll -= dt;
        if (HasChannelShare() && (!g_shared_applied || g_share_poll <= 0.0f)) {
            g_share_poll = 1.0f;
            ChaosSharedState st;
            if (hf->share_get(self, CHAOS_SHARE_KEY_STATE, &st, sizeof st) >= sizeof st) {
                ApplySharedState(&st);
            }
        }
        if (!landed && living_players > 0) {
            landed = 1;
            if (!g_shared_applied) clock_state.next = clock_state.age + (double)config.grace;
        }
        return;
    }

    /* Authoritative Host / Solo path below */
    cd_adaptive_frontline_update(&g_adaptive_frontline, dt, (const float (*)[3])living_pos, living_players);
    cd_operation_momentum_observe_tick(&g_op_momentum, living_players, g_extraction != 0, (double)dt);
    if (g_host_opts.director_mode == CD_DIRECTOR_CAMPAIGN_ARC && landed) {
        int arc_lull = 0;
        CdCampaignPhase arc_phase = cd_resolve_campaign_phase(clock_state.age, g_extraction != 0, &arc_lull);
        if (!g_arc_phase_logged || arc_phase != g_last_logged_arc_phase) {
            g_last_logged_arc_phase = arc_phase;
            g_arc_phase_logged = 1;
            if (hf && self && hf->log) {
                hf->log(self, "CHAOS_DIRECTOR_PHASE: mode=campaign-arc phase=%s momentum=%d age=%.1f",
                        cd_campaign_phase_name(arc_phase), g_op_momentum.score, clock_state.age);
            }
            if (clock_state.age >= 20.0 && arc_phase == CD_ARC_COUNTER_ATTACK_SURGE) {
                (void)ChaosTacticalRadioEmit(
                    TAC_CAT_PHASE,
                    "SECTOR ESCALATION // CIS COUNTER-OFFENSIVE",
                    "FLEET DIRECTIVE // REBEL COUNTER-ATTACK",
                    GetTickCount64(), InterlockedCompareExchange(&g_air_notice_theme_mode, 0L, 0L));
            } else if (clock_state.age >= 20.0 && arc_phase == CD_ARC_EXTRACTION_CLIMAX) {
                (void)ChaosTacticalRadioEmit(
                    TAC_CAT_PHASE,
                    "PRIORITY ALERT // FINAL STAND — ALL SECTORS HOT",
                    "HIGH COMMAND // MAXIMUM HOSTILE CONVERGENCE",
                    GetTickCount64(), InterlockedCompareExchange(&g_air_notice_theme_mode, 0L, 0L));
            }
        }
    }
    if (g_prune_accum_s == 0.0f) {
        PruneStaleTrackedUnits(gbase, gsize, living_pos, living_players, clock_state.age);
    }
    RecycleFarEnemyStragglers(gbase, living_pos, living_players, clock_state.age, dt);
    if (living_players==1) ChaosRetireStalledInfantry(gbase,living_avatars[0],living_pos[0]);
    if (!ChaosWorkOpen()) return;
    ReconcilePeers(gbase);

    /* 250ms Host/Solo mutual-hostility perception narrowing */
    perception_poll -= dt;
    if (perception_poll <= 0.0f) {
        perception_poll = 0.25f;
        if (config.enabled || g_tracker.total_live > 0) {
            ChaosRefreshEmSnapshot(gbase, clock_state.age);
            UpdatePerceptionHostility(gbase);
        }
    }

    uintptr_t director = 0;
    int native = -1, diff = 0;
    if (!ReadDirectorContext(gbase, &director, &native, &diff)) {
        /* Player state is already known here. Do not resume a stale warning
         * or pending salvo after a respawn during a director outage. Keep
         * the ordinary pause if the only missing input is the director. */
        const char* stop = ChaosAirStopReason(host, landed, living_players, config.air_runs_enabled);
        if (stop) {
            ChaosAbortAirPass(gbase, stop);
            ChaosClearSkyboxRounds(stop);
        }
        return;
    }

    ServicePendingWave(gbase, director, dt);
    ServiceChaosBugBreaches(gbase, 0);
    if (!ChaosStreamCurrent(stream_epoch)) return;
    ServiceChaosDropZones(gbase, 0);
    /* Keep the inherited deadline until the first valid host tier sync. */
    const int tier_synced = ChaosSyncLiveDifficultyConfig(gbase);
    if (tier_synced) g_shared_applied = 0;

    if (!landed && living_players > 0) {
        landed = 1;
        ChaosReset(&clock_state, &config);
        if(ChaosD12HealthSelection(gbase) && clock_state.next<g_d12_ground_grace.until)clock_state.next=g_d12_ground_grace.until;
        g_shared_dirty = 1;
        hf->log(self, "CHAOS_LANDING: host=1 native_faction=%d grace=%ds", native, config.grace);
    }

    ServiceNormalCloneWarsPopulationCensus(gbase, diff);
    const unsigned prior_ground=g_ultrakill.multi_ring_spawns_total;

    if (ChaosIsUltrakillActiveInMission(gbase)) {
        ServiceUltrakillTheater(gbase, director, native, diff, living_pos, living_players, dt);
        if (!ChaosStreamCurrent(stream_epoch)) return;
    } else if (config.enabled && g_spawn_queue.count > 0u) {
        DrainTheaterSpawnQueue(gbase, director);
    }
    if (!ChaosStreamCurrent(stream_epoch)) return;

    if (tier_synced && !stalled)
        ServiceCombatFloor(gbase, director, native, diff, living_pos, living_avatars, living_players);
    if (!ChaosStreamCurrent(stream_epoch)) return;
    if (g_spawn_log_agg.window_total > 0u) {
        g_spawn_log_agg.accum_s += dt;
        if (g_spawn_log_agg.accum_s >= 12.0f) {
            FlushChaosSpawnSummary("periodic");
        }
    }

    {
        int live_diff_now = ChaosLiveMissionDifficulty(gbase);
        if (live_diff_now <= 0) live_diff_now = diff;
        /* Never add a third roster constructor to a paced queue frame. */
        if (prior_ground==g_ultrakill.multi_ring_spawns_total && tier_synced)
            ServiceShriekers(gbase,director,live_diff_now,living_pos,living_players);
        if (!ChaosStreamCurrent(stream_epoch)) return;
        ServiceTacticalAirRuns(gbase, ebase, esize, live_diff_now, living_pos, living_players, dt);
        if (!ChaosStreamCurrent(stream_epoch)) return;
        ServiceSkyboxOrbitalStrikes(gbase, live_diff_now, living_pos, living_players, dt);
        if (!ChaosStreamCurrent(stream_epoch)) return;
        ServiceAutonomousAtteWalker(gbase, ebase, esize, live_diff_now, living_pos, living_players, dt);
        if (!ChaosStreamCurrent(stream_epoch)) return;
        ServiceCapitalTakedownsAndTacticalRadio(gbase, live_diff_now);
        if (!ChaosStreamCurrent(stream_epoch)) return;
    }

    g_share_poll -= dt;
    if ((g_shared_dirty && g_share_poll<=1.75f) || g_share_poll <= 0.0f) {
        g_share_poll = 2.0f;
        PublishSharedState(g_share_poll == 2.0f);
    }

    if (!tier_synced && (g_host_opts.loaded_from_file || cd_host_options_active_for_difficulty(&g_host_opts, 0))) {
        /* Keep mission time moving without spending an unscaled wave. */
        if (landed) clock_state.age += dt;
        return;
    }
    if (!ChaosDue(&clock_state, &config, dt, landed != 0)) return;
    if (g_host_opts.director_mode != CD_DIRECTOR_STANDARD) {
        int arc_lull = 0;
        CdCampaignPhase arc_phase = cd_resolve_campaign_phase(clock_state.age, g_extraction != 0, &arc_lull);
        int dyn_cd = cd_director_scale_cooldown(g_host_opts.director_mode, config.cooldown,
                                                arc_phase, arc_lull, g_op_momentum.score, &g_adaptive_frontline);
        clock_state.next = clock_state.age + (double)dyn_cd;
    }
    if(ChaosD12GroundGraceActive(gbase))return;
    g_shared_dirty = 1;

    int scaled_wave = ChaosTierTimer(g_last_mission_live_diff);
    int is_uk_wave = !scaled_wave && ChaosIsUltrakillActiveInMission(gbase);
    int normal_population_wave = !is_uk_wave && ChaosNormalCloneWarsPopulation(diff);
    int population_wave = is_uk_wave || normal_population_wave;
    int accelerated_population_wave=normal_population_wave && diff>=7;
    g_normal_population_dispatch=accelerated_population_wave;
    if(accelerated_population_wave){
        /* Never replace the one legacy transport receipt or pile new cohorts
         * onto accepted but undrained queue jobs. Their original drains continue. */
        if(g_pending.active || g_spawn_queue.count>0u){
            if(living_players>0)NormalPopulationPollDelay("pending_cohort_no_new_dispatch",2);
            return;
        }
        if(clock_state.age<g_normal_failed_constructor_age+(double)config.cooldown){
            clock_state.next=g_normal_failed_constructor_age+(double)config.cooldown;
            return;
        }
        if(!g_normal_ownership_known || g_normal_migration_block){
            hf->log(self,"CHAOS_NORMAL_CADENCE: reason=unknown_prior_host_escrow next=%.3f acceptance=blocked",clock_state.next);
            return;
        }

    }
    int allow_native_wave = 0;
    int chosen = -1;
    if (population_wave) {
        ChaosRefreshEmSnapshot(gbase, clock_state.age);
        /* Normal partial waves select the next missing unit; projecting a full
         * four-unit wave can incorrectly prefer native over a one-unit foreign deficit. */
        chosen = ChoosePhysicalTheaterPopulationFaction(gbase, native, diff, normal_population_wave ? 1 : config.squad_size);
        allow_native_wave = (chosen == native);
    } else if (scaled_wave) {
        ChaosTierOpening(g_last_mission_live_diff,living_players);
        chosen=ChaosTierChoice(g_last_mission_live_diff,native,g_last_foreign_faction,clock_state.attempts);
        allow_native_wave=chosen==native;
    } else {
        chosen = ChaosChooseForeignRotated(&config, native, diff, g_last_foreign_faction, NextRand());
    }
    ChaosEvidence ev = {0};
    ev.host = (int)host;
    ev.mission = 1;
    ev.players = living_players > 0;
    ev.native_faction = native;
    ev.difficulty = diff;
    ev.closure = (chosen >= 0 && g_rosters_loaded[chosen]);
    ev.resident = (chosen >= 0 && (allow_native_wave || g_faction_resident[chosen]));
    ev.peers = allow_native_wave ? 1 : PeersReadyForFaction(gbase, chosen);
    ev.placement = 1;
    {
        uint8_t bypass_hr = 0u;
        ChaosRefreshEmSnapshot(gbase, clock_state.age);
        uint32_t uk_reserve = g_em_snap.gwnav_reserve ? g_em_snap.gwnav_reserve : UK_EM_RESERVE_SLOTS;
        uint32_t min_free = is_uk_wave ? uk_reserve : 32u;
        if (is_uk_wave && g_em_snap.valid && g_em_snap.free_slots >= uk_reserve &&
            g_em_snap.walking_ai_slots < UK_MAX_WALKING_AI_CAP) {
            bypass_hr = 1u;
        }
        ev.constructor = (chosen >= 0) &&
                         g_em_snap.valid &&
                         (g_em_snap.free_slots >= min_free) &&
                         (g_em_snap.walking_ai_slots < UK_MAX_WALKING_AI_CAP) &&
                         CallHasHeadroom(gbase, (void*)director, 3u, bypass_hr);
    }
    ev.arrival = g_pins_ok;
    ev.population_known = 1;
    for (int f = 0; f < CHAOS_FACTIONS; f++) ev.live[f] = ChaosEffectiveLiveFaction(&g_tracker, f);
    ev.total_live = ChaosEffectiveLiveTotal(&g_tracker);
    ev.mission_spawned = g_tracker.mission_spawned;
    if (normal_population_wave || scaled_wave) {
        /* Deferred jobs consume normal/scaled owned caps/budget before they spawn. */
        ChaosReadNormalOwnedCommitments(&ev);
        if (!normal_population_wave) ev.mission_spawned += (int)g_spawn_queue.count;
    }

    ChaosConfig admission_config = config;
    ChaosEvidence admission_ev = ev;
    int normal_admitted_size = 0;
    int planned[CHAOS_FACTIONS] = {0};
    int normal_population_known = normal_population_wave ? ChaosReadPlannedPopulation(planned) : 1;
    if (normal_population_wave) admission_ev.population_known = normal_population_known;
    if (normal_population_wave && normal_population_known) {
        normal_admitted_size = NormalEscrowAdmission(accelerated_population_wave,&config, &ev, planned, native, chosen,
                                                           &admission_config, &admission_ev);
        if(accelerated_population_wave){
            int global_room=NormalGlobalRoom(director)-(int)g_spawn_queue.count;
            if(normal_admitted_size>global_room)normal_admitted_size=global_room>0?global_room:0;
            admission_config.squad_size=normal_admitted_size;
        }
        hf->log(self, "CHAOS_NORMAL_ADMISSION: native=%d chosen=%d planned=%d,%d,%d committed=%d owned_faction=%d total_ceiling=64 foreign_ceiling=32 primary_ceiling=6 count=%d lifetime_spawned=%d budget_kind=concurrent escrow=%d,%d,%d forecast_extra_unresolved_birth=1 forecast_scope=unproven_U_only alias_debt=single original_variant_U=%u,%u,%u alias_process_pending=%u,%u,%u alias_current_planning=%u,%u,%u",
                native, chosen, planned[0], planned[1], planned[2], admission_ev.total_live,
                chosen >= 0 && chosen < CHAOS_FACTIONS ? ev.live[chosen] : 0,
                normal_admitted_size, g_tracker.mission_spawned,g_normal_uncertain[0],g_normal_uncertain[1],g_normal_uncertain[2],g_owned_alias.original_uncertain[0],g_owned_alias.original_uncertain[1],g_owned_alias.original_uncertain[2],g_owned_alias.pending[0],g_owned_alias.pending[1],g_owned_alias.pending[2],g_owned_alias.planned_pending[0],g_owned_alias.planned_pending[1],g_owned_alias.planned_pending[2]);
    }
    const char* refuse_why = normal_population_wave
        ? ChaosRefuseSizedEx(&admission_config, &admission_ev, chosen, allow_native_wave, 1)
        : ChaosRefuseEx(&config, &ev, chosen, allow_native_wave);
    if (normal_population_wave && !refuse_why && normal_admitted_size <= 0)
        refuse_why = "adaptive_target_or_capacity_full";
    if (refuse_why && allow_native_wave && !population_wave &&
        !(scaled_wave && g_last_mission_live_diff==11 && clock_state.age<60)) {
        allow_native_wave = 0;
        chosen = ChaosChooseForeignRotated(&config, native, diff, g_last_foreign_faction, NextRand());
        ev.closure = (chosen >= 0 && g_rosters_loaded[chosen]);
        ev.resident = (chosen >= 0 && g_faction_resident[chosen]);
        ev.peers = PeersReadyForFaction(gbase, chosen);
        refuse_why = ChaosRefuse(&config, &ev, chosen);
    }
    if (refuse_why && !allow_native_wave && !population_wave && chosen >= 0 && chosen < CHAOS_FACTIONS && native >= 0 && native < CHAOS_FACTIONS &&
        (strcmp(refuse_why, "population_cap") == 0 ||
         strcmp(refuse_why, "faction_packages_not_resident") == 0 ||
         strcmp(refuse_why, "peer_and_late_join_barrier_unqualified") == 0)) {
        int alt = 3 - native - chosen;
        if (alt >= 0 && alt < CHAOS_FACTIONS && alt != native && alt != chosen &&
            ChaosWeight(&config, alt, diff) > 0) {
            ChaosEvidence alt_ev = ev;
            alt_ev.closure = g_rosters_loaded[alt];
            alt_ev.resident = g_faction_resident[alt];
            alt_ev.peers = PeersReadyForFaction(gbase, alt);
            if (ChaosRefuse(&config, &alt_ev, alt) == NULL) {
                chosen = alt;
                ev = alt_ev;
                refuse_why = NULL;
            }
        }
    }
    if(refuse_why && accelerated_population_wave && normal_population_known && chosen<0 && ev.players &&
       (!OwnedAliasAccountingActive() || (!g_owned_alias.blocked && !g_owned_alias.ambiguous)) && ChaosNormalPopulationBalanced(planned,native)){
        NormalPopulationPoll("known_balanced_no_spawn");
        return;
    }
    if (refuse_why) {
        const ChaosConfig* log_config = normal_population_wave ? &admission_config : &config;
        const ChaosEvidence* log_ev = normal_population_wave ? &admission_ev : &ev;
        int fac_live = (chosen >= 0 && chosen < CHAOS_FACTIONS) ? log_ev->live[chosen] : 0;
        hf->log(self, "CHAOS_SKIP: attempt=%u event=%s reason=%s faction_live=%d/%d total=%d/%d squad=%d spawned=%d/%d walking_ai=%u em_live=%u em_free=%u budget_kind=%s lifetime_spawned=%d",
                clock_state.attempts, (chosen >= 0 && chosen < 3) ? chaos_names[chosen] : "none",
                refuse_why, fac_live, log_config->faction_cap, log_ev->total_live, log_config->total_cap,
                log_config->squad_size, log_ev->mission_spawned, log_config->mission_budget,
                g_em_snap.valid ? g_em_snap.walking_ai_slots : 0u,
                g_em_snap.valid ? g_em_snap.live_slots : 0u,
                g_em_snap.valid ? g_em_snap.free_slots : 0u,
                normal_population_wave ? "concurrent" : "lifetime",g_tracker.mission_spawned);
        if(accelerated_population_wave && normal_population_known && OwnedAliasLane(gbase,native) &&
           g_normal_ownership_known && !g_normal_migration_block && !g_owned_alias.blocked && !g_owned_alias.ambiguous && !strcmp(refuse_why,"no_live_mission_players") && ChaosKnownRespawningPlayers(gbase))
            NormalPopulationPoll("known_respawn_no_players");
        return;
    }

    int eff_sq = normal_population_wave ? normal_admitted_size : ChaosEffectiveSquadSize(&config, &ev, chosen);
    if (is_uk_wave && allow_native_wave && ChaosCloneWarsD12Active() &&
        eff_sq > CHAOS_D12_CW_NATIVE_REINFORCE_BATCH) {
        eff_sq = CHAOS_D12_CW_NATIVE_REINFORCE_BATCH;
    }
    if (eff_sq <= 0) return;
    if (scaled_wave && g_last_mission_live_diff == 11 && clock_state.age >= 60) {
        D12SampleFront(gbase, native, living_pos, living_players);
        if (!ChaosStreamCurrent(stream_epoch)) return;
        if ((unsigned)chosen < CHAOS_FACTIONS && ChaosFrontCurrent(11) && g_front.active[chosen]) {
            int incoming = (int)g_spawn_queue.count;
            for (int i = 0; i < 3; ++i) incoming += g_tracker.reserved[i];
            if (ChaosTierSurplus(11, g_front.active, ev.total_live, incoming, eff_sq)) return;
        }
    }

    float anchor[3], target[3];
    if (!FindSafeGroundAnchorEx(gbase, eff_sq, anchor, target)) {
        hf->log(self, "CHAOS_SKIP: attempt=%u event=%s reason=all_player_clearance_and_navmesh_unqualified",
                clock_state.attempts, chaos_names[chosen]);
        return;
    }
    if (!normal_population_wave && g_host_opts.director_mode != CD_DIRECTOR_STANDARD) {
        int arc_lull = 0;
        CdCampaignPhase arc_phase = cd_resolve_campaign_phase(clock_state.age, g_extraction != 0, &arc_lull);
        int isolated = cd_adaptive_is_player_isolated(target, (const float (*)[3])living_pos, living_players, 85.0f);
        int max_sq = ChaosEffectiveSquadSize(&config, &ev, chosen);
        eff_sq = cd_director_scale_wave_batch(g_host_opts.director_mode, eff_sq,
                                              arc_phase, arc_lull, g_op_momentum.score,
                                              &g_adaptive_frontline, isolated);
        if (eff_sq > max_sq) eff_sq = max_sq;
        if (is_uk_wave && allow_native_wave && ChaosCloneWarsD12Active() &&
            eff_sq > CHAOS_D12_CW_NATIVE_REINFORCE_BATCH) {
            eff_sq = CHAOS_D12_CW_NATIVE_REINFORCE_BATCH;
        }
        if (eff_sq <= 0) return;
    }

    if (accelerated_population_wave) {
        int delivered = ChaosDispatchDiegeticPlatoonCore(gbase, director, chosen, diff, eff_sq,
                                                        NULL, 0u, living_pos, living_avatars, living_players,
                                                        anchor, target, 0, 1);
        if (delivered > 0) NormalPopulationPoll("physical_delivery_accepted");
        else NormalPopulationPollDelay("delivery_channel_busy", 2);
    } else {
        DispatchChaosWave(gbase, director, chosen, diff, eff_sq, anchor, target);
    }
}

static void Tick(HfMod* mod,float dt,void* user)
{
    if(g_inside_tick || g_changing_state)return;
    g_inside_tick=1;
    ChaosUpdate(mod,dt,user);
    if(g_interrupted_tick && g_player_down && ReadyPhase() && state==HF_STATE_MISSION && !g_mission_closed){
        uintptr_t gbase=GameBase(NULL);
        float players[4][3];
        if(!ChaosMissionWorld(gbase) || !CollectLivingPlayers(gbase,players,NULL))
            ChaosPauseWorld(gbase,"player_down");
    }
    g_inside_tick=g_interrupted_tick=0;
}

HF_MOD_EXPORT int hellforge_mod_init(const HfApi* api, HfMod* mod)
{
    if (!api || api->version < 20 ||
        api->size < offsetof(HfApi, set_status) + sizeof api->set_status ||
        !api->build_id || !api->build_id() || strcmp(api->build_id(), "25480438") != 0 ||
        !api->log || !api->set_status || !api->session || !api->game_state ||
        !api->subscribe || !api->on_game_thread || !api->on || !api->mod_folder ||
        !api->read || !api->read_code || !api->write || !api->module_base)
        return 1;

    hf = api;
    self = mod;
    CdKcReset(&g_kill_credit_guard);
    CdMcgInit(&g_map_capacity_guard);
#ifndef CHAOS_UNIT_TEST
    CdMcgApplyDefaultDifficultyEnv(&g_map_capacity_guard);
#endif
    g_normal_ownership_known=0; /* hotload in mission cannot reconstruct prior escrow */
    ChaosAirNoticeInit(api, mod);
    AirVisualReset();
    InterlockedExchange(&g_phase, PHASE_ACTIVE);
    config = ChaosDefaults();
    g_ini_config = config;
    memset(&g_session_config, 0, sizeof g_session_config);
    g_has_session_config = 0;
    g_d12_config_active = 0;
    g_host_options_path[0] = 0;
    g_host_options_mtime = 0ULL;
    g_host_options_size = 0u;
    g_host_options_poll = 0.0f;
    g_local_radio_opts_mtime = 0ULL;
    g_local_radio_opts_size = 0u;
    g_tac_wav_ready = 0;
    g_tac_wav_vol_pct = 0;
    g_tac_wav_build_count = 0u;
    InterlockedExchange(&g_tac_radio_volume_pct, 100L);
    ChaosTacticalRadioSetEnabled(1);
    cd_operation_momentum_reset_session(&g_op_momentum);
    cd_adaptive_frontline_init(&g_adaptive_frontline);
    g_arc_phase_logged = 0;
    g_last_logged_arc_phase = CD_ARC_RECON_BEACHHEAD;
    g_hellforge_mods_path[0] = 0;
    g_hellforge_mods_mtime = 0ULL;
    g_detected_mods_mode = CD_MODE_AUTO;
    InterlockedExchange(&g_empire_mode_active, 0L);
    InterlockedExchange(&g_air_notice_theme_mode, 0L);
    g_published_bridge_mtime = 0ULL;
    g_published_bridge_text[0] = 0;
    g_last_bridge_seen_mtime = 0ULL;
    g_last_bridge_seen_text[0] = 0;
    g_bridge_user_edit_mtime = 0ULL;
    g_host_opts = cd_host_options_defaults();
    memset(&g_d12_slot, 0, sizeof g_d12_slot);
    memset(&g_skybox_orbitals, 0, sizeof g_skybox_orbitals);
    g_skybox_orbitals.after_reset=ChaosHullFileTime();
    memset(&g_spawn_log_agg, 0, sizeof g_spawn_log_agg);
    skybox_origins_path[0] = 0;
    air_sorties_path[0] = 0;
    g_air_sortie_seq = 0u;
    g_air_sorties_file_dirty = 0;
    g_air_clear_retries = 0;
    g_recent_frame_dt = 0.016f;
    g_client_aux_time_s = 0.0f;
    g_client_host_empire_mode = -1;
    g_spawning_gunship_slot = -1;
    g_vulture_entity_id = CHAOS_ENTITY_ENEMY_VULTURE;
    g_d12_sync_poll = 0.0f;
    g_last_mission_live_diff = 0;
    status_text[0] = 0;

    const char* folder = api->mod_folder(mod);
    if (!folder || strlen(folder) > 1800) return 1;
    snprintf(options, sizeof options, "%s\\options.ini", folder);
    snprintf(stop_file, sizeof stop_file, "%s\\chaos.stop", folder);
    LoadOptions(options, 0);
    cd_resolve_host_options_path(folder, g_host_options_path, sizeof g_host_options_path);
    cd_resolve_hellforge_mods_path(folder, g_hellforge_mods_path, sizeof g_hellforge_mods_path);
    LoadHostOptions(0);
    ChaosTacticalRadioEnsureAudio();

    char base[1600];
    DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", base, sizeof base);
    if (n && n < sizeof base) {
        char directory[1900];
        snprintf(directory, sizeof directory, "%s\\Clonedivers", base);
        CreateDirectoryA(directory, NULL);
        snprintf(bridge, sizeof bridge, "%s\\ChaosInvasions.values", directory);
        snprintf(skybox_origins_path, sizeof skybox_origins_path, "%s\\ChaosSkyboxOrigins.values", directory);
        snprintf(air_receipt_path, sizeof air_receipt_path, "%s\\ChaosAirReceipt.values", directory);
        snprintf(air_sorties_path, sizeof air_sorties_path, "%s\\ChaosAirSorties.values", directory);
    }

    token = GetCurrentProcessId();
    g_prng_state ^= (uint32_t)token ^ 0xA5A55A5Au;
    LoadSkyboxOriginsFile();
    Publish();
    g_air_sorties_file_dirty = 1;
    ResetMissionState();
    state = api->game_state(mod);
    if(state==HF_STATE_SHIP)g_normal_ownership_known=1;
    previous_session_role = CurrentSessionRole();
    previous_role = (previous_session_role == HF_SESSION_SOLO || previous_session_role == HF_SESSION_HOST) ? 1u : 0u;
    previous_host_peer = (!previous_role && ChaosIsInMissionFlow(state)) ? ChaosAirNoticeHostPeer(api, mod) : 0ULL;

    next_stop_check=0;
    if (Killed()) return 0;
    next_stop_check=0;

    /* Register custom CIS Vulture Droid Eagle delivery entity for empire-tie-switch binding compatibility.
     * Autonomous air sorties NEVER call add_stratagem or ActivateStratagemBeacon (slot=-1), avoiding [rcx+8] AV! */
    if (api->size >= offsetof(HfApi, add_entity) + sizeof(api->add_entity) &&
        api->add_entity != NULL) {
        static const char* const kVultureOwnComps[] = {"UnitComponentData", "EagleComponentData", NULL};
        HfEntity vulture_ent = {.size = sizeof vulture_ent};
        vulture_ent.base = CHAOS_ENTITY_EAGLE_STRAFE;
        vulture_ent.name = CHAOS_ENEMY_VULTURE_NAME;
        vulture_ent.own_components = kVultureOwnComps;
        uint64_t reg_vulture = api->add_entity(mod, &vulture_ent);
        if (reg_vulture != 0ULL) {
            g_vulture_entity_id = reg_vulture;
        }
    }

    if (api->on(mod, HF_EVENT_SESSION_END, OnSessionEnd, NULL) != 0) {
        InterlockedExchange(&g_phase, PHASE_ENDED);
        return 1;
    }
    (void)api->on(mod, HF_EVENT_GAME_LOADED, OnGameLoaded, NULL);
    (void)api->on(mod, HF_EVENT_ENTITIES_READY, OnEntitiesReady, NULL);
    ChaosEnsureD12SlotAndItemEx(1);
    if(CdAliasRegister(&g_owned_alias,api,mod) && !api->subscribe(mod,HF_ON_KILL,OnOwnedAliasKill,NULL,0)){
        g_owned_alias.enabled=0;g_owned_alias.blocked=1;
    }
    api->log(mod,"CHAOS_OWNED_ALIAS_INIT: experimental=1 solo_only=1 sdk17_registration_queued=%d all_rows_materialized=not_implied static_max=36 foreign_types_max=24 alias_actor_cap=64 faction_cap=32 primary_admission_cap=6 native_metadata_checked=1 pending_persists=1",g_owned_alias.enabled);
    if (!api->subscribe(mod, HF_ON_SPAWN, OnSpawn, NULL, 0) ||
        !api->subscribe(mod, HF_ON_MISSION_END, OnMissionEnd, NULL, 100) ||
        !api->subscribe(mod, HF_ON_STRATAGEM, OnExtractionBeacon, NULL, 100) ||
        !api->subscribe(mod, HF_ON_PLAYER_DOWN, OnPlayerChange, NULL, 100) ||
        !api->subscribe(mod, HF_ON_MISSION_START, OnPlayerChange, NULL, 100) ||
        !api->on_game_thread(mod, Tick, NULL)) {
        InterlockedExchange(&g_phase, PHASE_ENDED);
        return 1;
    }
    if (!api->hook_function || hf_hook_ChangeState(mod,ChaosChangeState,&g_change_state,100))
        api->log(mod,"CHAOS_TRANSITION: ChangeState unavailable, using mission events and world checks");
    g_message_subscribed = HasChannelSend() && api->subscribe(mod, HF_ON_MESSAGE, OnMessage, NULL, 0);
    if (!g_message_subscribed)
        api->log(mod, "CHAOS_PEER_CHANNEL: HF_ON_MESSAGE unavailable, strict remote admissions disabled");
    if (HasChannelShare()) api->subscribe(mod, HF_ON_SHARE, OnShare, NULL, 0);

    SetStatusOnce("Chaos Invasions " CHAOS_MOD_VERSION " ready");
    api->log(mod, "CHAOS_INIT: version=" CHAOS_MOD_VERSION " build=25480438 sdk=20 beacon_hook=%d preset=%s d12_name=\"%s\" enabled=%d cooldown=%d grace=%d cap=%d faction_cap=%d squad=%d budget=%d",
             0,
             cd_theater_preset_name(g_host_opts.theater_preset),
             ChaosD12DisplayName(),
             config.enabled, config.cooldown, config.grace, config.total_cap, config.faction_cap,
             config.squad_size, config.mission_budget);
    return 0;
}



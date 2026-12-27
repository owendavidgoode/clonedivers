/* Unit tests for Heavy SEAF Presence 1.2.0-clonedivers.48:
 *   1. 10-argument ActivateStratagemBeacon (0x6ABDB0) ABI contract (verifying s7..s10 == 0 under stack poison)
 *   2. Positive mission-ground landing gate (immune to stale ship spawn, 15s grace, 4->5 reset, demotion reset)
 *   3. 1-unit/tick synchronous squad equip budget & QPC ring-buffer breadcrumbs
 *   4. clonedivers-host-options.json ("standard" / "heavy" / "constant") + default constant=0 + mtime precedence
 */
#define HEAVY_SEAF_UNIT_TEST 1
#include <process.h>
#define SEAF_TEST
// Retain the enqueue fault injection and exit counter around the real delivery code.
#define heavy_seaf_spawn_squad bundled_spawn_squad
#define heavy_seaf_squads_exit bundled_squads_exit
#include "../src/seaf_squads/seaf_squads.cpp"
#undef heavy_seaf_squads_exit
#undef heavy_seaf_spawn_squad
#include "../src/heavy_seaf_presence.cpp"
#include "../src/options_menu.cpp"
#include "../src/tm_tick.cpp"

#ifndef HEAVY_LAAT_UNTARGETED_BIT
#define HEAVY_LAAT_UNTARGETED_BIT (1ULL << 35)
#endif

/* The separate roster fixture exercises the pool. */
extern "C" int heavy_squad_pool_init(const HfApi*, HfMod*) { return 0; }
static unsigned delivery_exits, pool_exits, pool_entries;
extern "C" void heavy_seaf_squads_exit(void) { ++delivery_exits; bundled_squads_exit(); }
extern "C" void heavy_squad_pool_exit(void) { ++pool_exits; }
extern "C" void heavy_squad_pool_enter(void) { ++pool_entries; }
extern "C" int heavy_pool_role(uint32_t) { return 0; }
static int (*custom_queue_result)();
extern "C" int heavy_seaf_spawn_squad(unsigned squad, const float* position, uint64_t reservation) {
    return custom_queue_result ? custom_queue_result() : bundled_spawn_squad(squad, position, reservation);
}
extern "C" int heavy_seaf_live_troops(void) { return 0; }

static unsigned g_checks = 0;
static unsigned g_failed = 0;

#define CHECK(cond, msg) do { \
    ++g_checks; \
    if (!(cond)) { \
        ++g_failed; \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
    } \
} while (0)

/* ---- Mock game.dll arena & HfApi ---- */
static uint32_t g_mock_role = HF_SESSION_SOLO;
static uint32_t g_mock_state = HF_STATE_SHIP;
static char g_mock_folder[512];
static uint32_t g_mock_player_life = 3u; /* 3 even on ship -> reproduces stale ship spawn! */
static uint32_t g_mock_mission_mode = 1u; /* 1 on ship, 3 on mission ground */
static int32_t g_mock_avatar_hp = 100;

static uintptr_t g_fake_game = 0x0000019000000000ULL;
static uint8_t g_ai_director[0x52000];
static uint8_t g_context_obj[0xAF000];
static uint8_t g_settings_obj[0x400];
static uint8_t g_players_obj[0x600];
static uint8_t g_player_rec[32];
static uint32_t g_player_map_buckets[16 * 2];
static uint8_t g_factory_obj[0xF40000];
static int g_mock_fail_factory_read = 0;
static int g_mock_fail_invalid_read = 0;
static int g_mock_fail_desc_read = 0;
static uint32_t g_net_map_buckets[16 * 2];
static uint32_t mock_id_map[128 * 2], mock_wield_map[32 * 2], mock_wielders[32];
static HfWieldableManager mock_weapons;
static uint8_t mock_hit[0x118], mock_shot[0x40];
static uint8_t g_user_obj[0xC000];
static uint8_t g_transform_src[0x4900];
static uint32_t g_transform_buckets[256 * 2];
static uint8_t g_transform_rows[128 * 0xA4];
static uint8_t g_transform_records[128 * 0x84];
static uint8_t g_transform_sources[128 * 0x2C];
static const uint8_t* g_transform_descs[128];
static uint8_t g_health_mgr[0x1100];
static uint32_t g_health_buckets[256 * 2];
static uint8_t g_health_rows[128 * 0x1B8];
static uint8_t g_bhv_mgr[0x100];
static uint32_t g_bhv_buckets[256 * 2];
static uint8_t g_bhv_rows[32 * 0x1F8];
static uint8_t g_anchors_mgr[0x100];
static uint32_t g_anchor_buckets[256 * 2];
static uint8_t g_anchor_rows[32 * 0x20];
static uint8_t g_bhv_flags_mgr[0x80];
static uint32_t g_bhv_flags_buckets[256 * 2];
static uint64_t g_bhv_flags_vals[32];
static uint8_t g_passenger_mgr[0x80];
static uint32_t g_passenger_buckets[256 * 2];
static uint8_t g_passenger_rows[16 * 0x3D8];
static uint8_t g_ride_mgr[0x80];
static uint32_t g_ride_buckets[256 * 2];
static uint8_t g_ride_rows[32 * 8];
static uint8_t g_hcd_strat116[HEAVY_LAAT_HEALTH_STRIDE];
static uint8_t g_hcd_mod1401[HEAVY_LAAT_HEALTH_STRIDE];
static uint8_t g_hcd_extraction[HEAVY_LAAT_HEALTH_STRIDE];
static uint8_t g_hcd_vehicle[HEAVY_LAAT_HEALTH_STRIDE];
static uint8_t g_hcd_turret[HEAVY_LAAT_HEALTH_STRIDE];
static int g_mock_share_ext_hcd = 0;
static int g_mock_share_tur_hcd = 0;
static int g_mock_fail_hcd_write = 0;
static int g_mock_fail_bhv_flags_write = 0;
static int g_mock_fail_passenger_read = 0;
static int g_crash_fault;
static unsigned g_waypoint_writes;
static unsigned g_health_writes;
static int g_mock_fail_motion_row = -1;
static int g_mock_fail_parent_row = -1;

struct MockExplosionCall { uint32_t type; float pos[3]; };
struct MockProjectileCall { uint32_t type; float from[3]; float dir[3]; };
static MockExplosionCall g_mock_explosions[128];
static unsigned g_mock_explosion_count = 0;
static int g_mock_refuse_exp130 = 0;
static MockProjectileCall g_mock_projectiles[256];
static unsigned g_mock_projectile_count = 0;

static void mock_map_clear(uint32_t* buckets, uint32_t cap)
{
    for (uint32_t i = 0; i < cap * 2u; ++i) buckets[i] = 0xFFFFFFFFu;
}

static void mock_map_put(uint32_t* buckets, uint32_t cap, uint32_t key, uint32_t val)
{
    for (uint32_t n = 0; n < cap; ++n) {
        uint32_t slot = ((key + n) & (cap - 1u)) * 2u;
        if (buckets[slot] == 0xFFFFFFFFu || buckets[slot] == key) {
            buckets[slot] = key;
            buckets[slot + 1u] = val;
            return;
        }
    }
}
static uint8_t g_strat_def_116[0x200];
static uint8_t g_strat_row_custom[0x200];
static uint64_t g_strat_payload_buf[2] = { 0x75F7E96AF7DCD303ULL, 0x3EC790806D0B0540ULL };
static uint8_t g_strat_manager[144];
static uint8_t g_seaf_template[96];
static int g_mock_fail_template_read = 0;

/* Recorded 10-arg ActivateStratagemBeacon call values */
static HfStratagemEvent* g_replay_call;
static unsigned g_activate_calls = 0;
static int32_t g_last_element = 0;
static uint32_t g_last_thrower = 0;
static uint32_t g_last_type = 0;
static uint64_t g_last_s7 = 0xFFFFFFFFFFFFFFFFULL;
static uint64_t g_last_s8 = 0xFFFFFFFFFFFFFFFFULL;
static uint64_t g_last_s9 = 0xFFFFFFFFFFFFFFFFULL;
static uint64_t g_last_s10 = 0xFFFFFFFFFFFFFFFFULL;

static bool g_test_return_during_activation;
static bool g_expire_at_activation;

static uint64_t mock_activate_10arg(void* manager, int32_t element, uint32_t thrower,
                                    const float* position, void* record, uint32_t type,
                                    uint64_t s7, uint64_t s8, uint64_t s9, uint64_t s10)
{
    (void)manager;
    const auto* front = (const uint8_t*)record;
    float pad[3], forward[3];
    memcpy(pad, front + 0x610, sizeof pad);
    memcpy(forward, front + 0x3C0, sizeof forward);
    const float dx = pad[0] - position[0], dy = pad[1] - position[1];
    const float distance = sqrtf(dx*dx + dy*dy), dz = position[2] - pad[2];
    CHECK(type == 116 && front[0x3BD] == 1 && !memcmp(pad, g_last_seaf_landing, 12),
          "director preserves the cleared pad and sets explicit facing only for 116");
    CHECK(distance >= 329.99f && distance <= 390.01f && dz >= 58.f && dz <= 72.f &&
          dz / distance > .17f && dz / distance < .20f, "shallow director entry");
    CHECK(fabsf(forward[0] - dx/distance) < .0001f && fabsf(forward[1] - dy/distance) < .0001f &&
          forward[2] == 0.f, "dispatcher faces the pad even when the caller is elsewhere");
    ++g_activate_calls;
    if (g_expire_at_activation) { ++g_test_now_ms_override; g_expire_at_activation=false; }
    if (g_replay_call) OnCallIn(g_mod,&g_replay_call->info,NULL);
    if (g_test_return_during_activation) {
        g_test_return_during_activation=false;
        HfStateEvent edge={};
        edge.info.kind=HF_ON_STATE;edge.info.size=sizeof edge;edge.info.update=1;
        edge.from=HF_STATE_MISSION;edge.to=HF_STATE_SHIP;
        HeavyCallBoundary(g_mod,&edge.info,NULL);
        edge.info.update=2;edge.from=HF_STATE_SHIP;edge.to=HF_STATE_MISSION;
        HeavyCallBoundary(g_mod,&edge.info,NULL);
    }
    g_last_element = element;
    g_last_thrower = thrower;
    g_last_type = type;
    g_last_s7 = s7;
    g_last_s8 = s8;
    g_last_s9 = s9;
    g_last_s10 = s10;
    return 1ULL;
}

static unsigned char mock_search_site(void* mgr_copy, uint32_t zero, const void* src, float* approach, int flag)
{
    (void)zero; (void)src; (void)flag;
    uintptr_t ctl = 0;
    memcpy(&ctl, (const unsigned char*)mgr_copy + 0x68, 8);
    float landing[3] = { approach[0] + 5.0f, approach[1] + 5.0f, approach[2] };
    memcpy((void*)(ctl + 0x650), landing, 12);
    return 1;
}

/* Poison stack slots before calling CallSeaf / Tick to catch any uninitialized tail-arg leak! */
static __attribute__((noinline)) void poison_stack(void)
{
    volatile uint64_t junk[32];
    for (int i = 0; i < 32; ++i) junk[i] = 0xDEADBEEFCAFEBABEULL ^ (uint64_t)i;
    (void)junk[0];
}

/* Synthetic placement responses. A negative index means every point misses. */
static unsigned test_probe_us = 500;
static int test_landing_success;
static const float* test_manual_site;
static unsigned test_landing_n;
static float test_landing_points[165][3];

static unsigned char test_landing_response(void* mgr_copy, uint32_t zero, const void* src, float* approach, int flag)
{
    const unsigned n = test_landing_n++;
    if (g_test_site_clock_us) g_test_site_clock_us += test_probe_us;
    if (n < 165u) memcpy(test_landing_points[n], approach, sizeof test_landing_points[n]);
    if (test_landing_success == -2 && n == 1u) {
        approach[0] = NAN;
        return 1;
    }
    if ((int)n != test_landing_success) return 0;
    if (test_manual_site) {
        float fixed[3] = {test_manual_site[0]-5.0f,test_manual_site[1]-5.0f,test_manual_site[2]};
        return mock_search_site(mgr_copy,zero,src,fixed,flag);
    }
    /* The last manual point ordinarily falls close to the beacon. Supply a
     * distinct legal response there to test the final-index success path. */
    if (n == 84u) {
        float legal[3] = {approach[0] + 10.0f, approach[1] + 10.0f, approach[2]};
        return mock_search_site(mgr_copy, zero, src, legal, flag);
    }
    return mock_search_site(mgr_copy, zero, src, approach, flag);
}

static void verify_clock_samples()
{
    HeavySiteSample sample = {};
    sample.begin = 100;
    sample.Probe(120, 123, false, false, false);
    sample.Probe(126, 146, true, false, false);
    sample.Probe(147, 151, true, true, false);
    sample.Probe(153, 158, true, true, true);
    sample.dispatch_begin = 161;
    sample.Finish(216);
    CHECK(!sample.invalid && sample.Wall() == 116 && sample.Search() == 38 && sample.Outside() == 23,
          "caller total separates search, dispatch and other work");
    CHECK(sample.Dispatch() == 55 && sample.longest == 20 && sample.peak_index == 2 && sample.native == 32,
          "peak query and accepted request measured separately");
    CHECK(sample.checks == 4 && sample.accepted == 1 && sample.nearby == 1 && sample.nonfinite == 1 && sample.misses == 1,
          "every rejected site has one reason");
    CHECK(HeavySiteUs(15000001, 10000000) == 1500000 && HeavySiteUs(1, 0) == 0, "microseconds are clock scaled");
    HeavySiteSample bad = {};
    bad.begin = 60;
    bad.Probe(63, 62, false, false, false);
    bad.Finish(77);
    CHECK(bad.invalid && !bad.native, "clock inversion cannot wrap native time");
    HeavySiteSample missing = {};
    missing.begin = 60;
    missing.Finish(0);
    CHECK(missing.invalid && !missing.Wall(), "missing counter cannot prove a fast result");
}

static void verify_landing_order(unsigned sites, int wide, bool first_ring_early=false, bool sweep=false)
{
    const float heights[] = {0.0f,3.0f,-3.0f,6.0f,-6.0f};
    const float regular[] = {0.0f,15.0f,30.0f};
    const float extended[] = {0.0f,20.0f,45.0f,80.0f,120.0f};
    const float* radius = wide ? extended : regular;
    CHECK(test_landing_n == sites, "exact total placement attempts");
    for (unsigned i = 0; i < sites && i < 165u; ++i) {
        const unsigned early[] = {0,5,1,2,3,4};
        static const unsigned ring_order[] = {
            10,15,20,25,30,35,40, 6,7,8,9, 11,12,13,14, 16,17,18,19,
            21,22,23,24, 26,27,28,29, 31,32,33,34, 36,37,38,39, 41,42,43,44
        };
        const unsigned index = first_ring_early && i < 6u ? early[i] :
            sweep && i >= 6u && i < 45u ? ring_order[i-6u] : i;
        const unsigned xy = index / 5u;
        const unsigned ring = xy ? 1u + (xy - 1u) / 8u : 0u;
        const unsigned angle = xy ? (xy - 1u) % 8u : 0u;
        const float theta = (float)angle * .7853982f;
        const float* origin = test_landing_points[0];
        CHECK(fabsf(test_landing_points[i][0] - (origin[0] + radius[ring] * cosf(theta))) < .002f &&
              fabsf(test_landing_points[i][1] - (origin[1] + radius[ring] * sinf(theta))) < .002f &&
              fabsf(test_landing_points[i][2] - (origin[2] + heights[index % 5u])) < .002f,
              "stationary wave preserves candidate and height order");
    }
}

static int test_site_action;
static int test_nested_request;
static unsigned char test_site_event(void* mgr_copy, uint32_t zero, const void* src, float* approach, int flag)
{
    const unsigned char found = test_landing_response(mgr_copy, zero, src, approach, flag);
    if (test_site_action == 1) g_mock_role = HF_SESSION_JOINER;
    if (test_site_action == 2) g_test_now_ms_override = g_call_started + kHeavyCallWindowMs;
    if (test_site_action == 3) g_wave_plan.Clear();
    if (test_site_action == 4) {
        test_site_action = 0;
        test_nested_request = TimedCallSeaf(g_fake_game, 0, 116u, NULL);
    }
    if (test_site_action == 5) g_mock_player_life = 2u;
    return found;
}

static void test_site_reset(int desired)
{
    // Exactly four 500 us misses in the standard deferred-search fixture.
    // Use a deterministic clock rather than relying on processor speed.
    g_test_site_clock_us = 1000000u;
    test_probe_us = 500;
    g_test_search_override = test_landing_response;
    test_landing_n = 0;
    test_landing_success = desired;
    test_site_action = 0;
    test_nested_request = 0;
    g_wave_plan.Clear();
    g_manual_plan.Clear();
    g_wave_sites = 0;
    g_have_last_seaf_landing = 0;
}

// Leader with a blocked prefix. Use the 45 measured misses in order,
// a legal point at 45, and a synthetic 10 ms of other work per frame.
// Measure the actual director tick, including ordinary service boundaries.
static void verify_leader_recovery(HfMod* mod)
{
    static const unsigned cost[] = {
        16761,21600,18438,20099,18268,24326,30951,34718,41848,25256,
        49014,40431,50583,46416,30030,35129,37490,33002,36286,29438,
        19273,20463,21836,28590,26824,10311,13521,9644,11886,10712,
        9685,10107,8448,10858,8727,13792,20370,13052,13927,10878,
        23951,20801,26095,22201,16914,4797,4876
    };
    const unsigned before=g_activate_calls;
    const ULONGLONG prior=g_test_now_ms_override;
    auto begin = [mod]() {
        HeavyResetCallSession();
        g_mock_state=HF_STATE_SHIP;
        Tick(mod,2.5f,NULL);
        g_mock_state=HF_STATE_MISSION;
        g_test_now_ms_override+=10000u;
        Tick(mod,0.25f,NULL);
        g_test_now_ms_override+=3000u;
        Tick(mod,0.25f,NULL);
        g_test_now_ms_override+=4000u;
        test_site_reset(-1);
    };
    begin();
    unsigned run=0, peak=0, span=0, total=0;
    float dt=.25f;
    for (unsigned frame=0; frame<240u && g_activate_calls==before; ++frame) {
        const unsigned n=test_landing_n;
        if (n>=sizeof cost/sizeof cost[0]) break;
        test_probe_us=cost[n];
        if (n>=45u) test_landing_success=(int)n;
        Tick(mod,dt,NULL);
        const unsigned used=test_landing_n>n ? cost[n] : 0;
        total+=used;
        run=used>=16667u ? run+1u : 0u;
        if (run>peak) peak=run;
        dt=(10000u+used)/1000000.f;
        span+=10000u+used;
        g_test_now_ms_override+=10u+used/1000u;
    }
    fprintf(stderr,"leader recovery probes=%u calls=%u peak=%u probe_us=%u span_us=%u\n",
            test_landing_n,g_activate_calls-before,peak,total,span);
    CHECK(test_landing_n==47 && total==1052623u && g_activate_calls==before+1 &&
          g_inflight_shuttles[0].remaining_troops==6,"same queries, one fresh dispatch and reservation");
    CHECK(peak<=2u && span<=2000000u,"no long streak or accumulated director backoff");
    CHECK(!memcmp(test_landing_points[45],test_landing_points[46],sizeof test_landing_points[45]),
          "regular service revalidates the current site");
    if (test_landing_n==47u) {
        --test_landing_n; // The recheck repeated the last ordinal.
        verify_landing_order(46u,1,false,true);
    }

    begin();
    test_probe_us=16666u;
    Tick(mod,.25f,NULL);
    Tick(mod,.016f,NULL);
    CHECK(test_landing_n==2u,"subthreshold miss never delays optional work");
    test_probe_us=16667u;
    Tick(mod,.016f,NULL);
    Tick(mod,.016f,NULL);
    CHECK(test_landing_n==3u,"one optional frame of recovery at the threshold");
    const unsigned at_recovery=test_landing_n;
    Tick(mod,.016f,NULL);
    CHECK(test_landing_n==at_recovery+1,"the following frame resumes the same search");
    Tick(mod,.25f,NULL);
    CHECK(test_landing_n==at_recovery+2,"regular service is never held");
    Tick(mod,.004f,NULL);
    Tick(mod,.012f,NULL);
    CHECK(test_landing_n==at_recovery+3,"even a frame without survey budget consumes recovery");

    HeavyQueuedCall request={};
    request.stamp=1u; request.started=g_test_now_ms_override; request.thrower=500;
    request.beacon[0]=700.f; request.beacon[1]=200.f;
    HeavyBeginCall(request);
    CHECK(HeavyTryFollowup(HeavyNowMs(),g_fake_game,1,0),"manual search started");
    Tick(mod,.016f,NULL);
    CHECK(g_manual_plan.next==2u && g_wave_plan.next==at_recovery+3,"manual survey keeps priority");

    begin();
    test_probe_us=16667u;
    Tick(mod,.25f,NULL);
    g_wave_plan.regular_at=3u;
    Tick(mod,.25f,NULL);
    Tick(mod,.016f,NULL);
    CHECK(g_wave_plan.next==3u && test_landing_n==3u,"keep the last survey before a reserved check");
    Tick(mod,.016f,NULL);
    CHECK(test_landing_n==3u,"a reserved check still waits for regular service");
    g_wave_plan.next=162u; // final three positions
    Tick(mod,.25f,NULL);
    Tick(mod,.016f,NULL);
    CHECK(g_wave_plan.next==164u,"preserve the final optional opportunity");
    test_landing_success=(int)test_landing_n;
    Tick(mod,.25f,NULL);
    CHECK(g_activate_calls==before+2 && g_inflight_shuttles[0].remaining_troops==6,
          "the last candidate remains available to regular service");
    g_mock_state=HF_STATE_SHIP;
    Tick(mod,2.5f,NULL);
    g_mock_state=HF_STATE_MISSION;
    test_site_reset(-1);
    g_test_now_ms_override=prior;
    g_activate_calls=before;
}

static void verify_site_allowance()
{
    HeavySiteSample sample = {};
    sample.begin = 40000;
    CHECK(!HeavySiteBudgetSpent(sample,1000000,45000), "a new turn permits a single indivisible probe");
    sample.checks = 1;
    CHECK(!HeavySiteBudgetSpent(sample,1000000,41999), "fast miss can continue");
    CHECK(HeavySiteBudgetSpent(sample,1000000,42000), "two millisecond threshold is inclusive");
    CHECK(HeavySiteBudgetSpent(sample,1000000,240000), "one slow candidate stops the turn");
    CHECK(HeavySiteBudgetSpent(sample,0,40100), "missing frequency stops extra probes");
    CHECK(HeavySiteBudgetSpent(sample,1000000,39999), "clock inversion stops extra probes");
    sample.invalid = 1;
    CHECK(HeavySiteBudgetSpent(sample,1000000,40100), "invalid measurement cannot expand work");
    sample.invalid = 0;
    sample.checks = 4;
    CHECK(!HeavySiteBudgetSpent(sample,1000000,40001), "four cheap misses do not delay the next candidate");
    HeavySiteCursor trial = {};
    trial.BeginTurn(1000, 10, 20, 0, 116, true);
    trial.next = 12;
    const uint64_t g = trial.generation;
    trial.BeginTurn(1250, 10, 20, 0, 116, true);
    CHECK(trial.next == 12 && trial.turns == 2 && trial.started == 1000 && trial.generation == g,
          "the same squad resumes its ordinal and start time");
    trial.BeginTurn(1500, 11, 20, 0, 116, true);
    CHECK(!trial.next && trial.turns == 1 && trial.generation != g, "different owner starts fresh");
    trial.next = 4;
    trial.BeginTurn(1750, 11, 21, 0, 116, true);
    CHECK(!trial.next && trial.started == 1750, "replacement character cannot inherit work");
    trial.next = 9;
    trial.BeginTurn(2000, 11, 21, 1, 116, true);
    CHECK(!trial.next && trial.squad == 1, "different squad cannot inherit work");
    trial.next = 8;
    trial.BeginTurn(2250, 11, 21, 1, 116, false);
    CHECK(!trial.next && trial.limit == 85u, "search profile change starts at the center");
    trial.next = 7;
    trial.BeginTurn(2500, 11, 21, 1, CUSTOM_SQUAD_BASE, false);
    CHECK(!trial.next && trial.type == CUSTOM_SQUAD_BASE, "different roster resets the sweep");
    trial.next = 9;
    trial.BeginTurn(2499, 11, 21, 1, CUSTOM_SQUAD_BASE, false);
    CHECK(!trial.next && trial.started == 2499, "a clock discontinuity retires the ordinal");
    trial.Clear();
    CHECK(!trial.Pending() && !trial.next && !trial.type && !trial.started, "cleared plan retains no identity");
}

/* The fourth set83nat09 visit had 59 measured slow misses on squad 2.
 * A slow automatic follow-up still owes the entire sweep. Compare distinct
 * points and the order of first visits without assuming a particular hit. */
static void verify_slow_followup()
{
    const unsigned before = g_activate_calls;
    const ULONGLONG now = g_test_now_ms_override;
    test_site_reset(-1);
    test_probe_us = 77006u;
    CHECK(TimedCallSeaf(g_fake_game,1,116u,NULL)==HEAVY_SITE_DEFER, "costly second squad remains owed");
    HeavySurveyPending(1,1);
    const unsigned between = test_landing_n - 1u;
    int rc = HEAVY_SITE_DEFER;
    for (unsigned turn=1; turn<165u && rc==HEAVY_SITE_DEFER; ++turn) {
        g_test_now_ms_override += 250;
        rc=TimedCallSeaf(g_fake_game,1,116u,NULL);
    }
    CHECK(rc==3 && test_landing_n==165u && g_activate_calls==before,
          "a difficult automatic follow-up still visits every distinct point exactly once");
    unsigned firsts=0, distinct=0;
    for (unsigned i=0;i<165u;++i) {
        bool seen=false, same=false;
        for (unsigned j=0;j<i;++j) {
            if (!memcmp(test_landing_points[i],test_landing_points[j],2*sizeof(float))) {
                seen=true;
                if (test_landing_points[i][2]==test_landing_points[j][2]) same=true;
            }
        }
        CHECK(!same, "backoff never repeats a rejected point");
        if (!seen) { ++distinct; firsts += i+1u; }
    }
    fprintf(stderr,"SITES27 followup=165 distinct=%u total_to_first=%u between=%u\n",distinct,firsts,between);
    CHECK(distinct==33u && firsts==561u, "costly wave spreads the next checks across 33 horizontal locations");
    CHECK(!between, "a severe follow-up miss must not start another long query between services");

    // Every possible switchover retains precisely the original 165 ordinals.
    // A replacement owner or narrower profile must start in the old order.
    for (unsigned spent=1;spent<=165u;++spent) {
        HeavySiteCursor plan={};
        plan.BeginTurn(1,8,9,1,116,true);
        plan.next=spent;
        plan.MissedFollowup(17000);
        bool seen[165]={};
        bool valid=true;
        for (unsigned index=0;index<165u;++index) {
            plan.next=index;
            const unsigned at=plan.Ordinal();
            if (at>=165u || seen[at] || (index<spent && at!=index)) { valid=false; break; }
            seen[at]=true;
            if (index>=spent) plan.MissedFollowup(22000);
        }
        CHECK(valid && plan.service_only, "all late switchover points retain a unique complete sweep");
        plan.BeginTurn(2,8,10,1,116,false);
        CHECK(!plan.service_only && !plan.spread_from && plan.Ordinal()==0,
              "a fresh character does not inherit pacing or an offset");
    }

    // A slow regular miss, then cheap work again. Retain the same physical
    // point for the ordinary validation of a promising survey result.
    test_site_reset(5);
    test_probe_us=16667u;
    CHECK(TimedCallSeaf(g_fake_game,1,116u,NULL)==HEAVY_SITE_DEFER, "threshold miss deferred");
    test_probe_us=500;
    CHECK(TimedCallSeaf(g_fake_game,1,116u,NULL)==HEAVY_SITE_DEFER && test_landing_n==5u,
          "ordinary services keep progressing");
    HeavySurveyPending(1,1);
    CHECK(test_landing_n==6u && g_wave_plan.wait_for_service && g_activate_calls==before,
          "cheap work enables the optional survey again without dispatching");
    test_landing_success=6;
    CHECK(TimedCallSeaf(g_fake_game,1,116u,NULL)==0 && test_landing_n==7u &&
          !memcmp(test_landing_points[5],test_landing_points[6],sizeof test_landing_points[5]) &&
          g_activate_calls==before+1u,"regular service confirms exactly one shuttle");

    test_site_reset(-1);
    test_probe_us=16666u;
    CHECK(TimedCallSeaf(g_fake_game,1,116u,NULL)==HEAVY_SITE_DEFER, "sub-threshold miss");
    HeavySurveyPending(1,1);
    CHECK(test_landing_n==2u && !memcmp(test_landing_points[0],test_landing_points[1],2*sizeof(float)),
          "ordinary misses keep their prior order and cadence");
    g_activate_calls=before;
    g_test_now_ms_override=now;
    test_site_reset(-1);
}

// A slow terrain miss can lead to an entire sweep of one blocked side.
// Try all eight rotations, then the adverse case of just one clear direction.
static void verify_slow_first_ring()
{
    // Logged automatic leader searches, versions 166, 171 and 429.
    // Each ends with survey and regular confirmation of the same point.
    // Index by the actual candidate, not by its place in the new sequence.
    static const unsigned probe[3][42]={
        {5012,4242,4024,3199,3709,5795,6098,6827,3442,6776,14699,
         13375,15859,5688,15546,14127,14262,11380,5554,17221,2236,2525},
        {3893,4147,3763,4419,3687,5576,6276,5469,3479,5936,11300,
         9769,11053,3789,11182,11135,11360,16251,4719,10469,1455,1457},
        {3290,3556,2868,3005,2607,3547,5419,5255,3664,4164,5283,
         3835,3631,3630,2617,3553,3231,2937,3095,2710,3090,3293,
         2956,3160,2700,3020,3344,2945,3698,2844,3393,3987,4158,
         2753,5660,7242,6443,8907,5305,7095,4589,3098}
    };
    static unsigned wave, accepted;
    const unsigned prior=g_activate_calls;
    const ULONGLONG saved=g_test_now_ms_override;
    const auto timing=g_lead_timing;
    unsigned total=0, us=0;
    for (wave=0;wave<3u;++wave) {
        test_site_reset(-1);
        g_lead_timing={};
        accepted=0;
        g_test_search_override=[](void* mgr, uint32_t zero, const void* src, float* p, int flag) -> unsigned char {
            unsigned index=0;
            if (test_landing_n) {
                const float* origin=test_landing_points[0];
                const float height[]={0.f,3.f,-3.f,6.f,-6.f};
                for (index=1;index<41u;++index) {
                    const float angle=index>=5 ? (index/5u-1u)*.7853982f : 0.f;
                    const float radius=index>=5 ? 20.f : 0.f;
                    if (fabsf(p[0]-(origin[0]+radius*cosf(angle)))<.002f &&
                        fabsf(p[1]-(origin[1]+radius*sinf(angle)))<.002f &&
                        fabsf(p[2]-(origin[2]+height[index%5u]))<.002f) break;
                }
            }
            const unsigned good=wave==2u ? 40u : 20u;
            CHECK(index<=good && (!accepted || index==good),"only recorded sites tried before the hit");
            if (index==good) {
                if (accepted++) ++index;
                test_landing_success=(int)test_landing_n;
            }
            test_probe_us=probe[wave][index];
            return test_landing_response(mgr,zero,src,p,flag);
        };
        const uint64_t start=g_test_site_clock_us;
        CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL)==HEAVY_SITE_DEFER,"begin slow first ring");
        for (unsigned i=0;i<42u && g_wave_plan.CanSurvey();++i) {
            g_test_now_ms_override+=30u;
            HeavySurveyPending(1,0);
        }
        CHECK(g_wave_plan.wait_for_service && !g_wave_sites && g_activate_calls==prior+wave && accepted==1,
              "no flight from a provisional survey");
        g_test_now_ms_override+=250u;
        CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL)==0 && g_activate_calls==prior+wave+1u &&
              g_wave_sites==1 && accepted==2,"validate each leader exactly once on regular service");
        total+=test_landing_n;
        us+=(unsigned)(g_test_site_clock_us-start);
    }
    fprintf(stderr,"LEAD_RING probes=%u probe_us=%u accepted=%u\n",total,us,g_activate_calls-prior);
    CHECK(total==34u && us==162541u,"slow empty prefixes try remaining first-ring base sites first");
    // Every timing hint names a physical point. Preserve that fact even
    // when the very early neighbour and the first-ring sweep both apply.
    for (unsigned early=0;early<2u;++early) {
        for (unsigned hint=1;hint<165u;++hint) {
            HeavySiteCursor cur={};
            cur.BeginTurn(1,1,1,0,116u,true);
            cur.regular_at=hint;
            for (cur.next=1;cur.next<=6u;++cur.next)
                cur.MissedLeadSite(early ? 33334u : HEAVY_SITE_TURN_US);
            bool seen[165]={};
            bool exact=true;
            for (cur.next=0;cur.next<165u;++cur.next) {
                const unsigned ordinal=cur.Ordinal();
                if (ordinal>=165u || seen[ordinal] || (ordinal==hint)!=(cur.next==cur.regular_at))
                    exact=false;
                if (ordinal<165u) seen[ordinal]=true;
            }
            CHECK(exact,"all sites once with regular service at the original hinted point");
        }
    }
    // A short turn, non-empty result or missing measurement breaks the
    // six-miss prefix. Leave followers and other call types alone.
    for (unsigned mode=0;mode<6u;++mode) {
        HeavySiteCursor cur={};
        cur.BeginTurn(1,1,1,mode==2u,mode==3u ? 117u : 116u,mode!=4u);
        if (mode==5u) cur.provisional_used=true;
        for (cur.next=1;cur.next<=6u;++cur.next) {
            if (mode==1u && cur.next==3u) continue;
            cur.MissedLeadSite(mode==0u && cur.next==3u ? HEAVY_SITE_TURN_US-1u : HEAVY_SITE_TURN_US);
        }
        cur.next=6;
        CHECK(cur.Ordinal()==6u,"only an eligible full prefix moves raised sites");
    }
    g_lead_timing=timing;
    g_test_now_ms_override=saved;
    test_site_reset(-1);
}

static void verify_repeated_lead_ring()
{
    // D12 automatic leaders 232, 237 and 242, same avatar. Prices
    // belong to the physical test points. Every query uses a new origin.
    static const unsigned times[3][9] = {
        {32008,32139,32561,38531,47040,33934,35562,37607,49175},
        {56243,50904,44819,56150,50651,51737,24181,35533,33499},
        {34690,27198,34614,31335,33740,32644,24111,33172,35880}
    };
    const auto timing=g_lead_timing;
    const ULONGLONG saved=g_test_now_ms_override;
    const unsigned before=g_activate_calls;
    static unsigned wave, long_probes;
    long_probes=0;
    unsigned probes=0,micros=0,wrong_service=0;
    g_lead_timing={};
    for(wave=0;wave<3;++wave) {
        test_site_reset(-1);
        g_test_search_override=[](void* mgr, uint32_t zero, const void* src, float* p, int flag) -> unsigned char {
            const unsigned ordinal=g_wave_plan.Ordinal();
            const unsigned order[2][9]={{0,1,2,3,4,5,10,15,20},{0,5,1,2,3,4,10,15,20}};
            unsigned i=0;
            while(i<9 && order[wave!=0][i]!=ordinal) ++i;
            CHECK(i<9,"leader uses a measured first-ring site");
            if(i>=9) return 0;
            test_probe_us=times[wave][i];
            if(test_probe_us>50000u) ++long_probes;
            if(ordinal==20u) {
                CHECK(test_landing_n && fabsf(p[0]-test_landing_points[0][0]+14.142136f)<.01f &&
                      fabsf(p[1]-test_landing_points[0][1]-14.142136f)<.01f &&
                      fabsf(p[2]-test_landing_points[0][2])<.01f,"same legal ring point relative to current host");
                test_landing_success=(int)test_landing_n;
            }
            return test_landing_response(mgr,zero,src,p,flag);
        };
        const uint64_t start=g_test_site_clock_us;
        int rc=HEAVY_SITE_DEFER;
        for(unsigned n=0;n<10 && rc==HEAVY_SITE_DEFER;++n) {
            g_test_now_ms_override+=220u;
            rc=TimedCallSeaf(g_fake_game,0,116u,NULL);
            if(wave && !n && g_wave_plan.CanSurvey()) ++wrong_service;
        }
        CHECK(!rc && g_activate_calls==before+wave+1u && g_lead_timing.ordinal==20u,
              "one validated leader with the physical timing hint");
        probes+=test_landing_n;
        micros+=(unsigned)(g_test_site_clock_us-start);
    }
    fprintf(stderr,"LEAD_REPEAT probes=%u probe_us=%u over50=%u accepted=%u\n",
            probes,micros,long_probes,g_activate_calls-before);
    CHECK(probes==13 && micros==498869 && long_probes==1 && !wrong_service,"avoid repeating blocked prefixes");

    // If the new check misses, no position can disappear, duplicate or
    // move back more than one turn compared to the same unhinted sweep.
    for(unsigned hint=10;hint<=40;hint+=5) for(unsigned slow=0;slow<=1;++slow)
    for(unsigned early=0;early<=1;++early) {
        HeavySiteCursor cur={},regular={};
        HeavySiteCursor* cursors[]={&cur,&regular};
        for(auto* ptr : cursors) {
            ptr->BeginTurn(1,1,1,0,116u,true);
            ptr->regular_at=ptr==&cur ? hint : 0u;
            for(ptr->next=1;ptr->next<=6u;++ptr->next)
                ptr->MissedLeadSite(ptr->next==1u ? (early?33334u:16667u) : (slow?3000u:500u));
        }
        bool exact=true;
        unsigned original=0;
        for(cur.next=0;cur.next<165u;++cur.next) {
            if(cur.next==1u) { if(cur.Ordinal()!=hint || cur.CanSurvey()) exact=false; continue; }
            if(regular.LeadOrdinal(original)==hint) ++original;
            if(cur.Ordinal()!=regular.LeadOrdinal(original++)) exact=false;
        }
        CHECK(exact,"only the previous accepted base moves ahead of its neighbours");
        cur.next=2;
        cur.BeginTurn(2,1,2,0,116u,true);
        cur.next=1;
        CHECK(cur.Ordinal()==1u && !cur.regular_at,"replacement avatar retires the prior base");
    }
    for(int mode=0;mode<6;++mode) {
        HeavySiteCursor c={};
        c.BeginTurn(1,1,1,mode==1,mode==2?117u:116u,mode!=3);
        c.regular_at=mode==4?45u:mode==5?16u:20u;
        c.next=1;
        c.MissedLeadSite(mode==0?16666u:16667u);
        CHECK(c.Ordinal()==1u,"ordinary, follower, outer or raised sites keep their order");
    }
    g_lead_timing=timing;
    g_activate_calls=before;
    g_test_now_ms_override=saved;
    test_site_reset(-1);
}

static void verify_expensive_lead_center()
{
    // Reproduce four automatic leaders on the same map. The five center
    // heights missed, then the first 20 m site passed survey and service.
    static const unsigned times[4][7] = {
        {46717,51102,60962,60142,58660,13420,12197},
        {46884,58164,49609,70007,47740,12528,12232},
        {46736,46405,45538,47406,48268,11497,11573},
        {47400,51378,47172,49713,44670,10682,10709}
    };
    static unsigned wave, hits;
    const unsigned before=g_activate_calls;
    const ULONGLONG prior=g_test_now_ms_override;
    const auto hint=g_lead_timing;
    unsigned checks=0, micros=0;

    for (wave=0;wave<4u;++wave) {
        g_lead_timing={};
        test_site_reset(-1);
        hits=0;
        g_test_search_override=[](void* mgr, uint32_t zero, const void* src, float* p, int flag) -> unsigned char {
            unsigned idx=0;
            if (test_landing_n) {
                const float* origin=test_landing_points[0];
                if (fabsf(p[0]-origin[0]-20.f)<.002f && fabsf(p[1]-origin[1])<.002f &&
                    fabsf(p[2]-origin[2])<.002f) {
                    idx=hits++ ? 6u : 5u;
                    test_landing_success=(int)test_landing_n;
                } else {
                    const float z=p[2]-origin[2];
                    idx=z==3.f ? 1u : z==-3.f ? 2u : z==6.f ? 3u : 4u;
                }
            }
            test_probe_us=times[wave][idx];
            return test_landing_response(mgr,zero,src,p,flag);
        };
        const uint64_t start=g_test_site_clock_us;
        int rc=TimedCallSeaf(g_fake_game,0,116u,NULL);
        for (unsigned i=0;rc==HEAVY_SITE_DEFER && i<6u;++i) {
            g_test_now_ms_override+=100u;
            HeavySurveyPending(1,0);
            if (g_wave_plan.wait_for_service || !g_wave_plan.CanSurvey()) break;
        }
        CHECK(g_activate_calls==before+wave && hits==1u && !g_wave_sites,"first ring hit remains provisional");
        g_test_now_ms_override+=250u;
        CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL)==0 && g_activate_calls==before+wave+1u &&
              hits==2 && g_wave_sites==1,"fresh validation delivers the same request once");
        checks+=test_landing_n;
        micros+=(unsigned)(g_test_site_clock_us-start);
    }
    fprintf(stderr,"LEAD_CENTER checks=%u probe_us=%u accepted=%u\n",checks,micros,g_activate_calls-before);
    CHECK(checks==12u && micros==282575u,"severe center misses avoid four repeats before the first low neighbour");
    // All candidates survive when the neighbour is also blocked. A raised
    // center is still reachable one probe later, even with a prior hint.
    for (unsigned slow=0;slow<2u;++slow) {
        test_site_reset(-1);
        test_probe_us=33333u+slow;
        g_lead_timing={};
        int rc=HEAVY_SITE_DEFER;
        for (unsigned i=0;i<165u && rc==HEAVY_SITE_DEFER;++i) {
            rc=TimedCallSeaf(g_fake_game,0,116u,NULL);
            g_test_now_ms_override+=250u;
        }
        CHECK(rc==3 && !g_wave_plan.Pending() && g_activate_calls==before+4u,
              "threshold control preserves exhaustion without dispatch");
        verify_landing_order(165u,1,slow!=0,true);
    }
    test_site_reset(2);
    test_probe_us=50000;
    CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL)==HEAVY_SITE_DEFER &&
          TimedCallSeaf(g_fake_game,0,116u,NULL)==HEAVY_SITE_DEFER &&
          TimedCallSeaf(g_fake_game,0,116u,NULL)==0 && g_activate_calls==before+5u &&
          g_lead_timing.ordinal==1u, "a raised center still works and records its true ordinal");
    verify_landing_order(3u,1,true);
    test_site_reset(-1);
    test_probe_us=50000;
    CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL)==HEAVY_SITE_DEFER &&
          g_wave_plan.regular_at==2u && g_wave_plan.CanSurvey(),
          "a matching raised-site timing hint follows the original location");
    HeavySurveyPending(1,0);
    CHECK(g_wave_plan.next==2u && !g_wave_plan.CanSurvey(), "the reserved point waits for regular service");
    for (unsigned j=0;j<7u;++j) {
        HeavySiteCursor c={};
        c.BeginTurn(1,10,20,j==1 ? 1 : 0,j==2 ? 117u : 116u,j!=3);
        c.next=j==4 ? 2u : 1u;
        c.provisional_used=j==5;
        c.regular_at=5u;
        c.MissedLeadSite(j==6 ? 33333u : 33334u);
        CHECK(c.Ordinal()==(j ? c.next : 5u) && c.regular_at==(j ? 5u : 1u),
              "only a slow, fresh wide leader at the first point moves the prior check");
        c.BeginTurn(2,10,21,0,116u,true);
        c.next=1;
        CHECK(c.Ordinal()==1u && c.regular_at==0u, "a new owner starts in the default order");
    }
    g_lead_timing=hint;
    g_test_now_ms_override=prior;
    g_activate_calls=before;
    test_site_reset(-1);
}

static void verify_blocked_sectors()
{
    const unsigned before = g_activate_calls;
    const ULONGLONG now = g_test_now_ms_override;
    static unsigned clear;
    const unsigned widths[] = {4u, 1u};
    for (int squad=1; squad<=2; ++squad) {
        // A costly empty center changes only the order of the first eight
        // base heights. Provisional hits and nearby rejects retain priority.
        HeavySiteCursor plan={};
        plan.BeginTurn(1,8,9,squad,116,true);
        plan.next=1;
        plan.MissedFollowup(50000u,true);
        bool seen[165]={};
        bool ordered=true;
        for (unsigned i=0;i<165u;++i) {
            plan.next=i;
            unsigned at=plan.Ordinal();
            if (at>=165u || seen[at] ||
                (i>=1u && i<=8u && (at<5u || at>40u || at%5u)) ||
                (i>8u && i<=32u && at!=i*5u) ||
                (i>=33u && at!=((i-33u)/4u)*5u+1u+(i-33u)%4u)) {
                ordered=false;
                break;
            }
            seen[at]=true;
        }
        CHECK(ordered, "all 165 points survive with later bases and all raised heights in their original order");
        plan.BeginTurn(2,8,10,squad,116,true);
        CHECK(plan.Ordinal()==0 && !plan.service_only, "a different character restores the original sweep");
        for (int control=0;control<6;++control) {
            HeavySiteCursor check={};
            check.BeginTurn(1,8,9,control==5 ? 0 : squad,116,control!=3);
            check.provisional_used = control==2;
            check.next = control==4 ? 2u : 1u;
            check.MissedFollowup(control==1 ? 49999u : 50000u,control!=0);
            CHECK(check.Ordinal()==5u, "unchanged first base on rejection, shorter stall, recheck, ordinary, partial or lead search");
        }
        for (unsigned width : widths) {
            unsigned worst=0, total=0;
            for (unsigned first=0; first<8u; ++first) {
                test_site_reset(-1);
                clear=0;
                for (unsigned i=0;i<width;++i) clear |= 1u << ((i + first) % 8u);
                test_probe_us=50000;
                g_test_search_override = [](void* mgr, uint32_t zero, const void* src, float* p, int flag) -> unsigned char {
                    if (test_landing_n) {
                        for (unsigned d=0; d<8u; ++d) {
                            const float a=(float)d * 0.7853982f;
                            if ((clear & (1u<<d)) && fabsf(p[0]-test_landing_points[0][0]-20.0f*cosf(a))<.002f &&
                                fabsf(p[1]-test_landing_points[0][1]-20.0f*sinf(a))<.002f)
                                test_landing_success=(int)test_landing_n;
                        }
                    }
                    return test_landing_response(mgr,zero,src,p,flag);
                };
                const unsigned dispatched = g_activate_calls;
                int rc=HEAVY_SITE_DEFER;
                for (int i=0; i<9 && rc==HEAVY_SITE_DEFER; ++i) {
                    g_test_now_ms_override += 250;
                    rc=TimedCallSeaf(g_fake_game,squad,116u,NULL);
                }
                CHECK(rc==0 && g_activate_calls==dispatched+1u && test_landing_n>=2u,
                      "one verified landing per slow directional search");
                const unsigned ring=test_landing_n-1u;
                total+=ring;
                if (ring>worst) worst=ring;
            }
            fprintf(stderr,"SECTOR squad_index=%d clear=%u ring_checks=%u worst=%u\n",squad,width,total,worst);
            if (width==4u)
                CHECK(total==12u && worst==2u,"blocked semicircle finds a clear point within the first opposite pair");
            else
                CHECK(total==36u && worst==8u,"one open sector still gets a complete first ring");
        }
    }
    g_activate_calls=before;
    g_test_now_ms_override=now;
    test_site_reset(-1);
}

static void verify_adaptive_slices()
{
    const unsigned before = g_activate_calls;
    const ULONGLONG prior = g_test_now_ms_override;
    test_site_reset(-1);
    test_probe_us = 7;
    CHECK(TimedCallSeaf(g_fake_game, 0, 116u, NULL) == 3 &&
          test_landing_n == 165u && g_last_site_sample.Search() == 1155 &&
          !g_wave_plan.Pending(), "cheap exhaustive misses finish on the initial service");
    verify_landing_order(165u,1);
    test_site_reset(164);
    test_probe_us = 10;
    CHECK(TimedCallSeaf(g_fake_game, 0, 116u, NULL) == 0 &&
          test_landing_n == 165u && g_activate_calls == before+1u &&
          !g_wave_plan.Pending(), "fast last candidate dispatches without an arbitrary four-probe wait");

    // Closed case retained aggregate probe cost and peak only. This is one
    // synthetic distribution with the same sum, peak position and hit index.
    test_site_reset(25);
    uint64_t total = 0, longest = 0;
    HeavySiteSurveyClock clock = {};
    float elapsed = .25f;
    for (unsigned i = 0; i < 26; ++i) {
        test_probe_us = i == 4u ? 137972u : (i == 0u ? 62969u : 62958u);
        if (elapsed >= .25f) {
            elapsed = 0;
            clock.Reset();
            CHECK(TimedCallSeaf(g_fake_game, 0, 116u, NULL) == HEAVY_SITE_DEFER,
                  "slow miss defers a squad without consuming it");
        } else {
            CHECK(clock.Allow(elapsed), "intermediate probe follows the regular update clock");
            HeavySurveyPending(1,0);
        }
        CHECK(test_landing_n == i + 1u && g_last_site_sample.first == i &&
              !g_last_site_sample.invalid && g_last_site_sample.checks == 1 &&
              !g_wave_sites && !g_have_last_seaf_landing && g_activate_calls == before+1u,
              "one indivisible slow probe per update, no intervening dispatch");
        const uint64_t cost = g_last_site_sample.Search();
        if (cost > longest) longest = cost;
        total += cost;
        // Model a 16 ms game frame plus the cost of this query.
        elapsed += .016f + (float)cost / 1000000.f;
        g_test_now_ms_override += 16u + cost / 1000u;
    }
    CHECK(total == 1711933 && longest == 137972 && g_wave_plan.wait_for_service &&
          g_wave_plan.next == 25u, "aggregate-shaped slow trace is split, pending revalidation");
    verify_landing_order(26,1,true,true);
    while (elapsed < .25f) {
        if (clock.Allow(elapsed)) HeavySurveyPending(1,0);
        elapsed += .016f;
        g_test_now_ms_override += 16u;
    }
    CHECK(test_landing_n == 26u, "parked site cannot consume another early update");
    test_landing_success = 26;
    CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL) == 0 && test_landing_n == 27 &&
          g_activate_calls == before+2u && !g_wave_plan.Pending() &&
          !memcmp(test_landing_points[25], test_landing_points[26], 3*sizeof(float)),
          "regular service rechecks exactly one provisional hit and commits exactly once");

    // A candidate that evaporates at revalidation cannot keep forcing
    // paired probes. Exhaust the tail without accepting a second survey.
    test_site_reset(4);
    CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL) == HEAVY_SITE_DEFER, "start failed validation case");
    HeavySurveyPending(1,0);
    CHECK(test_landing_n == 5 && g_wave_plan.wait_for_service, "one pending recheck");
    int rc = HEAVY_SITE_DEFER;
    for (unsigned i=0; i<165u && rc==HEAVY_SITE_DEFER; ++i) {
        const unsigned was = test_landing_n;
        HeavySurveyPending(1,0);
        CHECK(test_landing_n == was, "never survey another successful position twice");
        rc = TimedCallSeaf(g_fake_game,0,116u,NULL);
    }
    CHECK(rc == 3 && test_landing_n == 166 && !g_wave_plan.Pending() &&
          g_activate_calls==before+2u, "finite 165 plus one validation even with a disappearing hit");
    g_activate_calls = before;
    g_test_now_ms_override = prior;
    test_site_reset(-1);
}

/* set83nat10 field 2. Actual high-cost successful probes and service
 * ordinals, with a synthetic miss prefix (ordinary rows were capped).
 * No terrain result from a preceding shuttle may be reused. */
static void verify_repeated_lead_site()
{
    const unsigned before = g_activate_calls;
    const unsigned reports = g_site_reports;
    const ULONGLONG now = g_test_now_ms_override;
    const unsigned optional[] = {63304u, 67619u};
    const unsigned regular[] = {63988u, 63834u};
    unsigned queries = 0, early = 0, us = 0;
    for (unsigned wave = 0; wave < 2; ++wave) {
        test_site_reset(20);
        // Reach ordinal 20 after 16 or 15 turns, respectively. The first
        // wave's third turn is the one recorded 52.821 ms miss.
        for (unsigned turn = 0; turn < 16u - wave; ++turn) {
            test_probe_us = !wave && turn == 2u ? 52821u :
                            (turn >= 3u && turn < 7u + wave ? 1000u : 2000u);
            if (turn % 7u == 0u)
                CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL)==HEAVY_SITE_DEFER,
                      "blocked leader remains pending");
            else HeavySurveyPending(1,0);
        }
        CHECK(test_landing_n==20u && g_wave_plan.next==20u, "same twenty preceding candidates");
        test_probe_us=optional[wave];
        HeavySurveyPending(1,0);
        if (test_landing_n>20u) { us+=optional[wave]; ++early; }
        CHECK(g_activate_calls==before+wave && !g_wave_sites && !g_have_last_seaf_landing,
              "optional work never launches a shuttle");
        test_probe_us=regular[wave];
        test_landing_success=(int)test_landing_n;
        CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL)==0 && g_activate_calls==before+wave+1u &&
              g_last_site_sample.first==20u && g_last_site_sample.Search()==regular[wave],
              "current service validates the current site and dispatches once");
        queries+=test_landing_n;
        us+=regular[wave];
    }
    fprintf(stderr,"SITES28 repeated leader total_queries=%u optional_hits=%u hit_us=%u services=2\n",queries,early,us);
    CHECK(queries==43u && early==1u && us==191126u, "second costly provisional probe avoided");

    // An optional batch may reach the reserved ordinal partway through.
    // The player moves before ordinary service and that point now fails.
    test_site_reset(-1);
    test_probe_us=710u;
    CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL)==HEAVY_SITE_DEFER, "begin changed terrain");
    for (unsigned i=0;i<8u;++i) HeavySurveyPending(1,0);
    CHECK(test_landing_n==20u && g_wave_plan.next==20u && g_activate_calls==before+2u,
          "stop inside optional batch without consuming the reserved point");
    if (test_landing_n==20u) {
        float saved, moved;
        memcpy(&saved,g_transform_rows+0xA4u,sizeof saved);
        moved=saved+100.0f;
        memcpy(g_transform_rows+0xA4u,&moved,sizeof moved);
        test_probe_us=2000;
        CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL)==HEAVY_SITE_DEFER && test_landing_n==21u &&
              g_wave_plan.next==21u && g_activate_calls==before+2u && !g_wave_sites,
              "a moved or blocked target still needs a fresh successful query");
        memcpy(g_transform_rows+0xA4u,&saved,sizeof saved);
        test_landing_points[20][0]-=100.0f;
        verify_landing_order(21,1);
        test_landing_success=21;
        CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL)==0 && test_landing_n==22 &&
              g_activate_calls==before+3u, "ordinary search resumes after a changed result");
    }
    g_activate_calls=before;
    g_test_now_ms_override=now;
    g_site_reports=reports;
    test_site_reset(-1);
}

static void verify_stationary_wave(int hit)
{
    const unsigned prior = g_activate_calls;
    const unsigned expected = hit < 0 ? 165u : (unsigned)hit + 1u;
    test_site_reset(hit);
    for (unsigned turn = 0; turn < 165u; ++turn) {
        const unsigned previous = test_landing_n;
        int used = 0;
        const int rc = TimedCallSeaf(g_fake_game, 0, 116u, NULL, &used);
        CHECK(used && test_landing_n > previous && test_landing_n <= previous + 4, "bounded progress");
        CHECK(g_last_site_sample.first == previous && g_last_site_sample.turn == turn + 1u &&
              g_last_site_sample.checks == test_landing_n - previous, "reported turn and ordinal");
        if (test_landing_n < expected) {
            CHECK(rc == HEAVY_SITE_DEFER && g_wave_plan.Pending() && g_wave_plan.next == test_landing_n &&
                  !g_wave_sites && !g_have_last_seaf_landing && g_activate_calls == prior,
                  "a deferred search has no landing, reservation or dispatch");
            g_test_now_ms_override += 250;
            continue;
        }
        CHECK(rc == (hit < 0 ? 3 : 0) && !g_wave_plan.Pending(), "terminal result after final tested candidate");
        break;
    }
    CHECK(g_activate_calls == prior + (hit >= 0 ? 1u : 0u), "exactly one dispatch for a legal site");
    verify_landing_order(expected, 1);
}

static void verify_automatic_host_clearance()
{
    const unsigned prior = g_activate_calls;
    float host[3];
    memcpy(host, g_transform_rows + 1u * 0xA4u, sizeof host);
    // Reproduce the observed horizontal offset from the stationary host.
    float fixed[3] = {host[0] + 3.4776f, host[1] + 3.7875f, host[2]};
    test_manual_site = fixed;
    for (int squad = 0; squad < 2; ++squad) {
        test_site_reset(0);
        const int rc = TimedCallSeaf(g_fake_game, squad, 116u, NULL);
        CHECK(rc == HEAVY_SITE_DEFER && g_last_site_sample.nearby == 1 &&
              !g_have_last_seaf_landing && !g_wave_sites && g_activate_calls == prior,
              "automatic shuttle excludes near-host site even for an offset squad");
    }
    fixed[0] = host[0] + 28.0f;
    fixed[1] = host[1];
    test_landing_success = (int)test_landing_n;
    g_test_now_ms_override += 250u;
    CHECK(TimedCallSeaf(g_fake_game, 1, 116u, NULL) == 0 &&
          g_activate_calls == prior + 1 && g_wave_sites == 1,
          "automatic retry accepts the 28-metre boundary exactly once");
    test_manual_site = NULL;
    test_site_reset(-1);
}

static void verify_moving_wave()
{
    const unsigned prior = g_activate_calls;
    float saved[3];
    memcpy(saved, g_transform_rows + 1u * 0xA4u, sizeof saved);
    test_site_reset(164);
    for (unsigned i = 0; i < 165u && test_landing_n < 165u; ++i) {
        const unsigned first = test_landing_n;
        const float shift = (i % 5u == 2u ? 300.0f : 0.0f) + (float)i;
        float pos[3] = {saved[0] + shift, saved[1], saved[2]};
        memcpy(g_transform_rows + 1u * 0xA4u, pos, sizeof pos);
        g_test_now_ms_override += 250;
        int rc = TimedCallSeaf(g_fake_game,0,116u,NULL);
        CHECK(test_landing_n > first && test_landing_n <= first + 4u && g_last_site_sample.first == first,
              "motion and teleports do not starve the tail of the sequence");
        CHECK(rc == (test_landing_n < 165u ? HEAVY_SITE_DEFER : 0),
              "only the final legal point commits the moving wave");
        /* Normalize each observed origin before checking every ordinal. */
        for (unsigned j = first; j < test_landing_n && j < 165u; ++j)
            test_landing_points[j][0] -= shift;
    }
    memcpy(g_transform_rows + 1u * 0xA4u, saved, sizeof saved);
    verify_landing_order(165u, 1);
    CHECK(g_activate_calls == prior + 1 && !g_wave_plan.Pending(), "single moving dispatch");
}

static void verify_custom_queue_site()
{
    const auto saved_support=g_support_count, saved_rng=g_rng, saved_type=g_call_type;
    const ULONGLONG saved=g_test_now_ms_override;
    const unsigned native=g_activate_calls;
    const float site[3]={1100.0f,100.0f,0.0f};
    seaf::prepared=seaf::assets_ready=true;
    g_support_count=0; // Bundled waves work without external beacon registrations.
    g_call_type=2001u;
    for (int mode=0;mode<3;++mode) {
        HeavyResetCallSession();
        HeavyClearInflightSeaf();
        test_site_reset(0);
        test_manual_site=site;
        HeavyQueuedCall call={};
        call.started=HeavyNowMs();
        call.thrower=10u;
        call.beacon[0]=1000.0f;
        HeavyBeginCall(call);
        if (!mode) {
            custom_queue_result=[](){return 0;};
            CHECK(HeavyTryFollowup(HeavyNowMs(),g_fake_game,1,1) && test_landing_n==1,
                  "a refused custom enqueue still spent its service turn");
            CHECK(g_wave_sites==1 && !g_have_last_seaf_landing && !g_manual_landing_valid &&
                  g_call_left==2 && !g_inflight_shuttles[0].remaining_troops,
                  "the beacon alone survives refusal without a phantom landing");
            custom_queue_result=NULL;
            test_landing_n=0;
            g_test_now_ms_override+=250;
            CHECK(HeavyTryFollowup(HeavyNowMs(),g_fake_game,1,1) && g_call_left==1 &&
                  g_wave_sites==2 && g_manual_landing_valid && g_have_last_seaf_landing &&
                  !memcmp(g_manual_landing,site,sizeof site) && g_inflight_shuttles[0].remaining_troops==6,
                  "the same legal landing on retry commits one flight");
        } else if (mode==1) {
            g_wave_sites=2;
            memset(g_wave_site[1],0,sizeof site);
            g_test_now_ms_override=g_call_started+kHeavyCallWindowMs-1;
            custom_queue_result=[](){
                ++g_test_now_ms_override;
                HfStratagemEvent next={};
                next.info.kind=HF_ON_STRATAGEM;next.info.size=sizeof next;next.info.update=1;
                next.type=g_call_type;next.thrower=20;next.position[0]=2000.0f;
                OnCallIn(g_mod,&next.info,NULL);
                return 1;
            };
            CHECK(HeavyTryFollowup(HeavyNowMs(),g_fake_game,1,1) && g_call_thrower==20 &&
                  g_call_left==2 && !g_manual_landing_valid && g_wave_sites==3 &&
                  !memcmp(g_wave_site[2],site,sizeof site) && g_inflight_shuttles[0].remaining_troops==6,
                  "inline throw preserves the original site threshold and both new slots");
        } else {
            custom_queue_result=[](){
                HfStateEvent edge={};
                edge.info.kind=HF_ON_STATE;edge.info.size=sizeof edge;edge.info.update=1;
                edge.from=HF_STATE_MISSION;edge.to=HF_STATE_SHIP;
                HeavyCallBoundary(g_mod,&edge.info,NULL);
                edge.info.update=2;edge.from=HF_STATE_SHIP;edge.to=HF_STATE_MISSION;
                HeavyCallBoundary(g_mod,&edge.info,NULL);
                return 1;
            };
            CHECK(HeavyTryFollowup(HeavyNowMs(),g_fake_game,1,1) && !g_have_beacon &&
                  !g_have_last_seaf_landing && g_wave_sites==1 && !g_inflight_shuttles[0].remaining_troops,
                  "a retired queue cannot publish the site or reserve in a fresh mission");
        }
        CHECK(g_activate_calls==native,"custom service never calls the native beacon");
    }
    custom_queue_result=NULL;
    test_manual_site=NULL;
    g_test_now_ms_override=saved;
    seaf::prepared=seaf::assets_ready=false;
    g_support_count=saved_support;g_rng=saved_rng;g_call_type=saved_type;
    HeavyResetCallSession();
    HeavyClearInflightSeaf();
}

static void verify_manual_dispatch_expiry()
{
    const uint32_t old_type = g_call_type;
    const ULONGLONG saved = g_test_now_ms_override;
    g_call_type = 2001u;
    for (int crossing=0; crossing<2; ++crossing) {
        HeavyResetCallSession();
        HeavyClearInflightSeaf();
        test_site_reset(0);
        const unsigned prior=g_activate_calls;
        HfStratagemEvent msg={};
        msg.info.kind=HF_ON_STRATAGEM;
        msg.info.size=sizeof msg;
        msg.info.update=0;
        msg.type=g_call_type;
        msg.thrower=10u;
        msg.position[0]=1000.0f;
        OnCallIn(g_mod,&msg.info,NULL);
        CHECK(g_call_left==2 && g_call_thrower==10u,"first throw accepted");
        g_test_now_ms_override=g_call_started+kHeavyCallWindowMs-1u;
        const ULONGLONG issued=HeavyNowMs();
        msg.info.update=1;
        msg.thrower=20u;
        msg.position[0]=2000.0f;
        g_expire_at_activation=true;
        g_test_return_during_activation=crossing!=0;
        g_replay_call=&msg;
        CHECK(HeavyTryFollowup(issued,g_fake_game,1,0),"dispatch owns one service turn");
        g_replay_call=NULL;
        CHECK(g_activate_calls==prior+1u && !g_expire_at_activation,"first call entered dispatch once");
        if (crossing) {
            CHECK(!g_have_beacon && !g_inflight_shuttles[0].remaining_troops,
                  "outgoing dispatch cannot charge the next mission");
        } else {
            CHECK(g_call_thrower==20u && g_call_left==2 && g_call_k==1 && !g_manual_landing_valid,
                  "fresh call keeps its own slots and sites");
            CHECK(g_inflight_shuttles[0].admitted_ms==issued &&
                  g_inflight_shuttles[0].remaining_troops==HEAVY_PELICAN_CARGO_TROOPS &&
                  !g_inflight_shuttles[1].remaining_troops,
                  "same-mission expiry retains the one dispatched shuttle");
        }
    }
    g_test_now_ms_override=saved;
    g_call_type=old_type;
    HeavyResetCallSession();
    HeavyClearInflightSeaf();
}

static void verify_queued_calls()
{
    HeavyResetCallSession();
    HeavyClearInflightSeaf();
    test_site_reset(-1);
    const unsigned prior = g_activate_calls;
    const uint32_t previous_type = g_call_type;
    g_call_type = 2001u;
    const ULONGLONG began = g_test_now_ms_override;
    HfStratagemEvent msg = {};
    msg.info.kind = HF_ON_STRATAGEM;
    msg.info.size = sizeof msg;
    msg.info.update = 771;
    msg.type = g_call_type;
    for (unsigned owner = 1; owner <= 5; ++owner) {
        msg.thrower = owner * 10u;
        msg.position[0] = 1000.0f * (float)owner;
        OnCallIn(g_mod,&msg.info,NULL);
        OnCallIn(g_mod,&msg.info,NULL);
    }
    CHECK(g_call_thrower == 10u && g_call_waiting == 3u, "one player per queue entry, full queue is bounded");
    for (unsigned owner = 1; owner <= 4; ++owner) {
        CHECK(g_call_thrower == owner * 10u && g_call_started == began && g_call_left == 2 &&
              !g_manual_plan.Pending(), "FIFO retains original player time without inheriting a cursor");
        test_landing_n = 0;
        test_landing_success = -1;
        g_test_now_ms_override += 250;
        CHECK(HeavyTryFollowup(HeavyNowMs(),g_fake_game,1,0) && g_manual_plan.Pending(),
              "first misses leave both slots intact");
        const unsigned next = g_manual_plan.next;
        msg.thrower = owner * 10u;
        msg.position[0] = 1000.0f * (float)owner;
        OnCallIn(g_mod,&msg.info,NULL);
        CHECK(g_manual_plan.next == next && g_call_waiting == 4u - owner && g_call_started == began,
              "same-timestamp replay cannot alter deferred state");
        for (unsigned slot = 0; slot < 2; ++slot) {
            test_landing_success = (int)test_landing_n;
            g_test_now_ms_override += 250;
            g_replay_call = &msg;
            CHECK(HeavyTryFollowup(HeavyNowMs(),g_fake_game,1,0), "legal queued follow-up");
            g_replay_call = NULL;
            CHECK(g_activate_calls == prior + (owner-1)*2u + slot + 1u && !g_manual_plan.Pending(),
                  "single commitment even when another notification arrives during dispatch");
        }
    }
    CHECK(!g_have_beacon && !g_call_waiting && !g_call_left && g_activate_calls == prior + 8,
          "all admitted player calls drain once");
    g_call_type = previous_type;
    HeavyResetCallSession();
    HeavyClearInflightSeaf();
}

static void verify_between_services()
{
    const unsigned before = g_activate_calls;
    const unsigned reports = g_site_reports;
    const ULONGLONG save_time = g_test_now_ms_override;
    HeavyResetCallSession();
    HeavyClearInflightSeaf();
    const int rates[] = {30, 60, 120, 240, 500};
    for (int fps : rates) {
        HeavySiteSurveyClock clock = {};
        unsigned slices = 0;
        for (int frame = 1; frame <= fps/4+1; ++frame) {
            const float elapsed = (float)frame/(float)fps;
            const float prior = clock.last;
            if (clock.Allow(elapsed)) {
                ++slices;
                CHECK(elapsed - prior >= .015f && elapsed < .25f, "an early update cannot coincide with service");
                CHECK(!clock.Allow(elapsed), "a delayed update cannot accumulate catch-up probes");
            }
        }
        CHECK(slices <= 12 && slices == (fps == 30 ? 7u : 12u), "bounded budget across frame rates");
        clock.Reset();
        CHECK(clock.last == 0.f && !clock.slices && !clock.Allow(.01f) && clock.Allow(.21f) &&
              !clock.Allow(.2101f) && !clock.Allow(.18f) && !clock.Allow(.25f) && !clock.Allow(NAN),
              "late, regressed, missing and scheduled frames add no catch-up");
    }
    // Every possible survey hit, the last candidate and total exhaustion.
    // At 500 us per probe the first turn has room for four attempts.
    // A candidate on the far side of a ring can project back onto the
    // host. Keep the returned site legal at every ordinal in this sweep.
    const float safe_survey_site[3] = {150, 235, 15};
    test_manual_site = safe_survey_site;
    for (int hit = 4; hit <= 165; ++hit) {
        test_site_reset(hit);
        const unsigned prior = g_activate_calls;
        HeavySurveyPending(1, 0);
        CHECK(!test_landing_n, "an intermediate update cannot start a squad");
        CHECK(TimedCallSeaf(g_fake_game, 0, 116u, NULL) == HEAVY_SITE_DEFER, "start a scheduled search");
        const unsigned initial = test_landing_n;
        const uint64_t version = g_wave_plan.generation;
        HeavySurveyPending(0, 0);
        HeavySurveyPending(1, 1);
        CHECK(test_landing_n == initial, "no survey for a completed wave or wrong squad");
        for (int frame = 1; frame <= 165 && g_wave_plan.CanSurvey(); ++frame) {
            const unsigned seen = test_landing_n;
            g_test_now_ms_override += 12u;
            HeavySurveyPending(1, 0);
            CHECK(test_landing_n > seen && test_landing_n <= seen + 4 && g_last_site_sample.first == seen,
                  "one bounded continuation per early update");
            CHECK(!g_have_last_seaf_landing && !g_wave_sites && !g_inflight_shuttles[0].remaining_troops &&
                  g_activate_calls == prior && g_wave_plan.Pending() && g_wave_plan.generation == version &&
                  !g_last_site_sample.dispatch_begin && !g_last_site_sample.invalid,
                  "an intermediate result has no dispatch, occupied site or reservation");
        }
        const bool needs_recheck = hit < 164;
        const unsigned count = test_landing_n;
        CHECK(count == (needs_recheck ? (unsigned)hit + 1 : 164u) &&
              g_wave_plan.next == (needs_recheck ? (unsigned)hit : 164u) &&
              g_wave_plan.wait_for_service == needs_recheck &&
              g_last_site_sample.recheck == (unsigned)needs_recheck, "correct pending ordinal and final boundary");
        verify_landing_order(count, 1);
        for (int i = 0; i < 8; ++i) HeavySurveyPending(1, 0);
        CHECK(count == test_landing_n && prior == g_activate_calls, "a parked survey stays idle");
        if (needs_recheck) test_landing_success = (int)count;
        g_test_now_ms_override += 16u;
        CHECK(TimedCallSeaf(g_fake_game, 0, 116u, NULL) == (hit == 165 ? 3 : 0) &&
              test_landing_n == count + 1u && g_activate_calls == prior + (hit == 165 ? 0u : 1u) &&
              !g_wave_plan.Pending() && !g_last_site_sample.recheck && !g_last_site_sample.invalid,
              "a fresh scheduled result is required even after a successful survey");
        if (needs_recheck && count < 165u && count)
            CHECK(!memcmp(test_landing_points[count], test_landing_points[count-1], sizeof(float)*3),
                  "a stationary host rechecks the same candidate");
    }
    test_manual_site = nullptr;
    // The first provisional hit disappears. Retesting must resume from that
    // ordinal, using the current position rather than its previous result.
    test_site_reset(-1);
    const unsigned old = g_activate_calls;
    CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL) == HEAVY_SITE_DEFER, "set up a moving recheck");
    const unsigned p = test_landing_n;
    test_landing_success = (int)p;
    HeavySurveyPending(1, 0);
    CHECK(g_wave_plan.wait_for_service && g_wave_plan.next == p, "provisional hit parked");
    float saved[3];
    memcpy(saved, g_transform_rows + 1u * 0xA4u, sizeof saved);
    float moved[3] = {saved[0] + 145.f, saved[1], saved[2]};
    memcpy(g_transform_rows + 1u * 0xA4u, moved, sizeof moved);
    g_test_now_ms_override += 250;
    CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL) == HEAVY_SITE_DEFER && g_last_site_sample.first == p &&
          g_activate_calls == old && !g_wave_sites && !g_wave_plan.CanSurvey() && g_wave_plan.next > p &&
          fabsf(test_landing_points[p+1][0] - test_landing_points[p][0] - 145.f) < .002f,
          "disappeared point has no credit, recheck follows the new origin");
    memcpy(g_transform_rows + 1u * 0xA4u, saved, sizeof saved);
    const unsigned post_recheck = test_landing_n;
    HeavySurveyPending(1, 0);
    CHECK(test_landing_n == post_recheck, "no second provisional success after rejected recheck");
    test_site_reset(-1);
    CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL) == HEAVY_SITE_DEFER, "start a fresh survey");
    test_site_action = 3;
    g_test_search_override = test_site_event;
    HeavySurveyPending(1, 0);
    CHECK(!g_wave_plan.Pending() && g_activate_calls == old, "a retired generation cannot resume");
    // Player requests take priority. A provisional manual hit still waits
    // for the ordinary admission check. The original deadline still wins.
    for (int stop = 0; stop < 3; ++stop) {
        HeavyResetCallSession();
        HeavyClearInflightSeaf();
        test_site_reset(-1);
        const unsigned prior = g_activate_calls;
        CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL) == HEAVY_SITE_DEFER, "wave waiting before request");
        const unsigned previous = g_wave_plan.next;
        HeavyQueuedCall call = {};
        call.stamp = 50u + stop;
        call.thrower = 490u;
        call.started = g_test_now_ms_override;
        call.beacon[0] = 700.0f;
        call.beacon[1] = 200.0f;
        call.beacon[2] = 40.0f;
        HeavyBeginCall(call);
        HeavySurveyPending(1, 0);
        CHECK(g_wave_plan.next == previous && test_landing_n == previous, "a new request parks the automatic lane");
        test_landing_n = 0;
        CHECK(HeavyTryFollowup(HeavyNowMs(), g_fake_game, 1, 0) && g_manual_plan.CanSurvey(), "manual initial miss");
        test_landing_success = (int)test_landing_n;
        if (stop == 2) {
            test_site_action = 2;
            g_test_search_override = test_site_event;
        }
        HeavySurveyPending(1, 0);
        CHECK(g_call_left == 2 && g_activate_calls == prior && !g_inflight_shuttles[0].remaining_troops &&
              !g_call_dispatching && g_wave_plan.next == previous &&
              g_manual_plan.wait_for_service == (stop != 2), "a survey cannot consume a manual squad");
        test_landing_success = (int)test_landing_n;
        g_test_now_ms_override += 250;
        const int used = HeavyTryFollowup(HeavyNowMs(), g_fake_game, stop != 1, 0);
        if (!stop)
            CHECK(used && g_call_left == 1 && g_activate_calls == prior + 1 &&
                  g_inflight_shuttles[0].remaining_troops == 6, "manual scheduled recheck charges one shuttle");
        else
            CHECK(!used && !g_have_beacon && g_activate_calls == prior && !g_inflight_shuttles[0].remaining_troops,
                  "lost capacity and expired manual requests cannot dispatch a parked hit");
    }
    HeavyResetCallSession();
    HeavyClearInflightSeaf();
    test_site_reset(-1);
    g_activate_calls = before;
    g_test_now_ms_override = save_time;
    g_site_reports = reports;
}

static void init_mock_world(void)
{
    memset(g_ai_director, 0, sizeof g_ai_director);
    memset(g_context_obj, 0, sizeof g_context_obj);
    memset(g_settings_obj, 0, sizeof g_settings_obj);
    memset(g_players_obj, 0, sizeof g_players_obj);
    memset(g_player_rec, 0, sizeof g_player_rec);
    memset(g_factory_obj, 0, sizeof g_factory_obj);
    memset(g_user_obj, 0, sizeof g_user_obj);
    memset(g_transform_src, 0, sizeof g_transform_src);
    memset(g_transform_rows, 0, sizeof g_transform_rows);
    memset(g_health_mgr, 0, sizeof g_health_mgr);
    memset(g_health_rows, 0, sizeof g_health_rows);
    memset(g_strat_def_116, 0, sizeof g_strat_def_116);
    memset(g_strat_row_custom, 0, sizeof g_strat_row_custom);
    memset(g_strat_manager, 0, sizeof g_strat_manager);

    /* Director: 1 SEAF roster entry + SEAF_TAG */
    uint32_t rcount = 1u, tcount = 1u, seaf_tag = SEAF_TAG;
    memcpy(g_ai_director + 0x518ACu, &rcount, 4);
    memcpy(g_ai_director + 0x51914u, &tcount, 4);
    memcpy(g_ai_director + 0x518D4u, &seaf_tag, 4);

    /* Context -> Settings (mode at +0x1E4, section ptr at +0x2C8) */
    uintptr_t settings_ptr = (uintptr_t)g_settings_obj;
    memcpy(g_context_obj + 0xAE288u, &settings_ptr, 8);
    uintptr_t section_ptr = 0x0000019012340000ULL;
    memcpy(g_settings_obj + 0x1E4u, &g_mock_mission_mode, 4);
    memcpy(g_settings_obj + 0x2C8u, &section_ptr, 8);

    /* LocalUser peer = 0xABCD12345678ULL, placed in Co-op Slot 2 (testing non-slot-0!) */
    uint64_t local_peer = 0xABCD12345678ULL;
    memcpy(g_user_obj + 0xB398u, &local_peer, 8);

    uint32_t pcount = 3u, locals = 1u;
    memcpy(g_players_obj + 0x84u, &pcount, 4);
    memcpy(g_players_obj + 0x88u, &locals, 4);

    /* Slot 2 = local player: owner=0x77, net=0x33, char_id=0x555 */
    uint32_t owner_id = 0x77u, net_id = 0x33u, char_id = 0x555u;
    memcpy(g_player_rec + 8u, &owner_id, 4);
    uintptr_t prec_ptr = (uintptr_t)g_player_rec;
    memcpy(g_players_obj + 0x2C8u + 2u * 0x38u, &local_peer, 8);
    memcpy(g_players_obj + 0x2E0u + 2u * 0x38u, &g_mock_player_life, 4);
    memcpy(g_players_obj + 0x3A8u + 2u * 0x20u, &net_id, 4);
    memcpy(g_players_obj + 0xE8u + 2u * 8u, &prec_ptr, 8);

    /* Player owner map at players + 0xD0 */
    for (int i = 0; i < 32; ++i) g_player_map_buckets[i] = 0xFFFFFFFFu;
    g_player_map_buckets[(owner_id & 15u) * 2u] = owner_id;
    g_player_map_buckets[(owner_id & 15u) * 2u + 1u] = 2u;
    uintptr_t pmap_ptr = (uintptr_t)g_player_map_buckets;
    uint32_t map_meta[3] = { 16u, 0xFFFFFFFFu, 1u };
    memcpy(g_players_obj + 0xD0u, &pmap_ptr, 8);
    memcpy(g_players_obj + 0xD8u, map_meta, 12);

    /* Factory network->entity map at factory + 0xF22EC8 */
    for (int i = 0; i < 32; ++i) g_net_map_buckets[i] = 0xFFFFFFFFu;
    g_net_map_buckets[(net_id & 15u) * 2u] = net_id;
    g_net_map_buckets[(net_id & 15u) * 2u + 1u] = 5u;
    uintptr_t nmap_ptr = (uintptr_t)g_net_map_buckets;
    memcpy(g_factory_obj + 0xF22EC8u, &nmap_ptr, 8);
    memcpy(g_factory_obj + 0xF22ED0u, map_meta, 12);
    memcpy(g_factory_obj + 0xF32F18u + 5u * 24u + 8u, &char_id, 4);
    memcpy(g_factory_obj + 0xF32F18u + 5u * 24u + 16u, &net_id, 4);

    /* Transform map for char_id=0x555 -> position (100, 200, 15) */
    uint32_t map256_meta[3] = { 256u, 0xFFFFFFFFu, 1u };
    memset(g_transform_records, 0, sizeof g_transform_records);
    memset(g_transform_sources, 0, sizeof g_transform_sources);
    memset(g_transform_descs, 0, sizeof g_transform_descs);
    for (uint32_t i = 0; i < 128u; ++i) {
        int32_t no_parent = -1;
        memcpy(g_transform_records + (size_t)i * 0x84u + 0x3Cu, &no_parent, 4u);
    }
    mock_map_clear(g_transform_buckets, 256u);
    mock_map_put(g_transform_buckets, 256u, char_id, 1u);
    uint32_t tcap = 128u;
    uintptr_t tmap_ptr = (uintptr_t)g_transform_buckets;
    uintptr_t tdescs_ptr = (uintptr_t)g_transform_descs;
    uintptr_t trecs_ptr = (uintptr_t)g_transform_records;
    uintptr_t trows_ptr = (uintptr_t)g_transform_rows;
    uintptr_t tsrcs_ptr = (uintptr_t)g_transform_sources;
    memcpy(g_transform_src + 0x4880u, &tcap, 4);
    memcpy(g_transform_src + 0x48A0u, &tmap_ptr, 8);
    memcpy(g_transform_src + 0x48A8u, map256_meta, 12);
    memcpy(g_transform_src + 0x48B8u, &tdescs_ptr, 8);
    memcpy(g_transform_src + 0x48C8u, &trecs_ptr, 8);
    memcpy(g_transform_src + 0x48D0u, &trows_ptr, 8);
    memcpy(g_transform_src + 0x48D8u, &tsrcs_ptr, 8);
    float pos[3] = { 100.0f, 200.0f, 15.0f };
    memcpy(g_transform_rows + 1u * 0xA4u, pos, 12);

    /* HealthManager for char_id=0x555 */
    mock_map_clear(g_health_buckets, 256u);
    mock_map_put(g_health_buckets, 256u, char_id, 1u);
    uint32_t hcap = 128u;
    uintptr_t hmap_ptr = (uintptr_t)g_health_buckets;
    uintptr_t hrows_ptr = (uintptr_t)g_health_rows;
    memcpy(g_health_mgr + 0x1020u, &hcap, 4);
    memcpy(g_health_mgr + 0x1030u, &hmap_ptr, 8);
    memcpy(g_health_mgr + 0x1038u, map256_meta, 12);
    memcpy(g_health_mgr + 0x1058u, &hrows_ptr, 8);
    uint32_t hlife = 0u;
    memcpy(g_health_rows + 1u * 0x1B8u + 0x14u, &g_mock_avatar_hp, 4);
    memcpy(g_health_rows + 1u * 0x1B8u + 0x19Cu, &hlife, 4);

    /* BehaviorManager (0x3326740), BHV_ANCHORS (0x3326658), BHV_FLAGS (0x3326430),
     * PassengerComponent (0x3326CC0), and RideManager (0x3326A88) */
    memset(g_bhv_mgr, 0, sizeof g_bhv_mgr);
    memset(g_bhv_rows, 0, sizeof g_bhv_rows);
    mock_map_clear(g_bhv_buckets, 256u);
    uintptr_t bmap_ptr = (uintptr_t)g_bhv_buckets, brows_ptr = (uintptr_t)g_bhv_rows;
    memcpy(g_bhv_mgr + 0x40u, &bmap_ptr, 8);
    memcpy(g_bhv_mgr + 0x48u, map256_meta, 12);
    memcpy(g_bhv_mgr + 0x60u, &brows_ptr, 8);

    memset(g_anchors_mgr, 0, sizeof g_anchors_mgr);
    memset(g_anchor_rows, 0, sizeof g_anchor_rows);
    mock_map_clear(g_anchor_buckets, 256u);
    uintptr_t amap_ptr = (uintptr_t)g_anchor_buckets, arows_ptr = (uintptr_t)g_anchor_rows;
    memcpy(g_anchors_mgr + 0x30u, &amap_ptr, 8);
    memcpy(g_anchors_mgr + 0x38u, map256_meta, 12);
    memcpy(g_anchors_mgr + 0x60u, &arows_ptr, 8);

    memset(g_bhv_flags_mgr, 0, sizeof g_bhv_flags_mgr);
    memset(g_bhv_flags_vals, 0, sizeof g_bhv_flags_vals);
    mock_map_clear(g_bhv_flags_buckets, 256u);
    uintptr_t fmap_ptr = (uintptr_t)g_bhv_flags_buckets, fvals_ptr = (uintptr_t)g_bhv_flags_vals;
    memcpy(g_bhv_flags_mgr + 0x18u, &fmap_ptr, 8);
    memcpy(g_bhv_flags_mgr + 0x20u, map256_meta, 12);
    memcpy(g_bhv_flags_mgr + 0x38u, &fvals_ptr, 8);

    memset(g_passenger_mgr, 0, sizeof g_passenger_mgr);
    memset(g_passenger_rows, 0xFF, sizeof g_passenger_rows);
    mock_map_clear(g_passenger_buckets, 256u);
    uintptr_t pass_map_ptr = (uintptr_t)g_passenger_buckets, pass_rows_ptr = (uintptr_t)g_passenger_rows;
    memcpy(g_passenger_mgr + 0x20u, &pass_map_ptr, 8);
    memcpy(g_passenger_mgr + 0x28u, map256_meta, 12);
    memcpy(g_passenger_mgr + 0x48u, &pass_rows_ptr, 8);

    memset(g_ride_mgr, 0, sizeof g_ride_mgr);
    memset(g_ride_rows, 0, sizeof g_ride_rows);
    mock_map_clear(g_ride_buckets, 256u);
    uintptr_t rmap_ptr = (uintptr_t)g_ride_buckets, rrows_ptr = (uintptr_t)g_ride_rows;
    memcpy(g_ride_mgr + 0x18u, &rmap_ptr, 8);
    memcpy(g_ride_mgr + 0x20u, map256_meta, 12);
    memcpy(g_ride_mgr + 0x38u, &rrows_ptr, 8);

    auto init_hcd = [](uint8_t* rec) {
        memset(rec, 0, HEAVY_LAAT_HEALTH_STRIDE);
        int32_t hp = 5000;
        uint32_t armor = 5u;
        float exp_pct = 0.0f;
        memcpy(rec + 0x00u, &hp, 4u);
        memcpy(rec + 0x118u, &armor, 4u);
        memcpy(rec + 0x184u, &exp_pct, 4u);
        for (unsigned z = 0; z < 4u; ++z) {
            uintptr_t zb = (uintptr_t)z * 0x228u + 0x2CCu;
            uint32_t zarmor = 5u;
            float zshare = 0.25f;
            memcpy(rec + zb + 0x14u, &zarmor, 4u);
            memcpy(rec + zb + 0x34u, &zshare, 4u);
        }
    };
    init_hcd(g_hcd_strat116);
    init_hcd(g_hcd_mod1401);
    init_hcd(g_hcd_extraction);
    init_hcd(g_hcd_vehicle);
    init_hcd(g_hcd_turret);
    g_mock_share_ext_hcd = 0;
    g_mock_share_tur_hcd = 0;
    g_mock_fail_hcd_write = 0;
    g_mock_fail_bhv_flags_write = 0;
    g_mock_fail_passenger_read = 0;
    g_mock_fail_motion_row = -1;
    g_mock_fail_parent_row = -1;
    g_mock_fail_template_read = 0;

    /* Stratagem 116 definition & StratagemManager */
    uint32_t stype = 116u, sdeliv = 6u, smark = 0xC0u, swaves = 0u, spcount = 2u;
    uint64_t spayload = (uint64_t)(uintptr_t)g_strat_payload_buf;
    uint64_t spkg = 0x9988776655443322ULL;
    memcpy(g_strat_def_116 + 0x00u, &stype, 4);
    memcpy(g_strat_def_116 + 0x3Cu, &sdeliv, 4);
    memcpy(g_strat_def_116 + 0x78u, &smark, 4);
    memcpy(g_strat_def_116 + 0x98u, &spayload, 8);
    memcpy(g_strat_def_116 + 0xA0u, &spcount, 4);
    memcpy(g_strat_def_116 + 0xA8u, &spkg, 8);
    memcpy(g_strat_def_116 + 0x12Cu, &swaves, 4);

    uintptr_t world_ptr = 0x0000019099990000ULL;
    memcpy(g_strat_manager + 8u, &world_ptr, 8);

    /* Default SEAF template: 6,6,6, 12,18, 0.25,0.25,0.5,1,1, 10,18, ..., 1.6x4 at +80 */
    memset(g_seaf_template, 0, sizeof g_seaf_template);
    uint32_t tu[5] = { 6u, 6u, 6u, 12u, 18u };
    float tf[5] = { 0.25f, 0.25f, 0.5f, 1.0f, 1.0f };
    uint32_t tadm[2] = { 10u, 18u };
    float ttail[4] = { 1.6f, 1.6f, 1.6f, 1.6f };
    memcpy(g_seaf_template + 0u, tu, 20u);
    memcpy(g_seaf_template + 20u, tf, 20u);
    memcpy(g_seaf_template + 40u, tadm, 8u);
    memcpy(g_seaf_template + 80u, ttail, 16u);
    HeavyResetTemplateState();
}

static int g_mock_reloc_em_enabled = 0;
static uintptr_t g_mock_factory_override = 0u;
static int32_t g_mock_reloc_em_offset = 0;
static uint32_t g_mock_reloc_em_cap = 4096u;
static uint8_t* g_mock_reloc_em_base = NULL;
static size_t g_mock_reloc_em_bytes = 0u;

// Closed set83nat17 squad 2, versions 52 and 57. Charge the recorded probe
// costs by terrain point, including the separate regular confirmation. The
// raised-only sensitivity changes hit identity while keeping those costs.
static void verify_sustained_followup()
{
    static const unsigned costs[][17]={
        {10610,10599,10251,10253,12027,13677,13669,13893,13719,10688,10706,10527,10657,11231,12182,10606,11406},
        {9558,9410,9657,11628,9464,14226,14227,13974,14420,11338,10106,9778,10224,10049,10309,11560,11631}
    };
    const unsigned expected[][2]={{100135,113804},{97240,111467}};
    static unsigned wave, hit, accepted;
    const unsigned before=g_activate_calls;
    const ULONGLONG now=g_test_now_ms_override;
    HeavyResetWaveSearch();
    for (wave=0;wave<2u;++wave) for (unsigned raised=0;raised<2u;++raised) {
        test_site_reset(0);
        g_test_now_ms_override+=25000u;
        CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL)==0,"leader precedes follower");
        const unsigned prior=g_activate_calls;
        test_landing_n=accepted=0;
        hit=raised ? 6u : 15u;
        g_test_search_override=[](void* mgr,uint32_t zero,const void* src,float* p,int flag)->unsigned char {
            unsigned i=0;
            if (test_landing_n) {
                const float* origin=test_landing_points[0];
                const float height[]={0.f,3.f,-3.f,6.f,-6.f};
                for (i=1;i<16u;++i) {
                    const float angle=i>=5 ? (i/5u-1u)*.7853982f : 0.f;
                    const float radius=i>=5 ? 20.f : 0.f;
                    if (fabsf(p[0]-origin[0]-radius*cosf(angle))<.002f &&
                        fabsf(p[1]-origin[1]-radius*sinf(angle))<.002f &&
                        fabsf(p[2]-origin[2]-height[i%5u])<.002f) break;
                }
            }
            CHECK(i<16u && (!accepted || i==hit),"only measured points, regular service confirms the same point");
            test_landing_success=i==hit ? (int)test_landing_n : -1;
            if (i==hit && accepted++) i=16u;
            test_probe_us=costs[wave][i];
            return test_landing_response(mgr,zero,src,p,flag);
        };
        const uint64_t start=g_test_site_clock_us;
        CHECK(TimedCallSeaf(g_fake_game,1,116u,NULL)==HEAVY_SITE_DEFER,"begin measured follower");
        for (unsigned i=0;i<16u && g_wave_plan.CanSurvey();++i) {
            g_test_now_ms_override+=16u;
            HeavySurveyPending(1,1);
        }
        CHECK(g_wave_plan.wait_for_service && accepted==1u && g_activate_calls==prior,"no dispatch from survey");
        g_test_now_ms_override+=250u;
        CHECK(TimedCallSeaf(g_fake_game,1,116u,NULL)==0 && accepted==2u && g_activate_calls==prior+1u,
              "dispatch once on regular validation");
        const unsigned elapsed=(unsigned)(g_test_site_clock_us-start);
        fprintf(stderr,"FOLLOW112 version=%u hit=%u checks=%u us=%u\n",52u+5u*wave,hit,test_landing_n,elapsed);
        CHECK(elapsed==expected[wave][raised] && test_landing_n==9u+raised,"fixed-cost replay including confirmation");
    }

    // Exercise the live timing observer with the same cursor as the director.
    const auto prefix=[](unsigned control,bool hint) {
        HeavyResetWaveSearch();
        test_site_reset(-1);
        const unsigned squad=control==1 ? 2u : 1u;
        for (unsigned i=1;i<=6u;++i) {
            HeavySiteCursor& plan=g_wave_plan;
            plan.BeginTurn(i,8,9,squad,control==2 ? 117u : 116u,control!=3);
            if (i==1u && hint) g_follow_timing={8,9,true,true};
            HeavySiteSample s={};
            s.first=i-1u; s.turn=i; s.generation=plan.generation;
            s.checks=s.misses=1;
            s.native=i%2u ? 2000u : 16666u;
            if (i==3u) {
                if (control==4) s.native=1999u;
                if (control==5) s.native=16667u;
                if (control==6) s.misses=0;
                if (control==7) s.checks=s.misses=2;
                if (control==8) plan.provisional_used=true;
                if (control==9) s.invalid=1;
            }
            ++plan.next;
            plan.MissedFollowup(s.native,s.misses!=0);
            HeavyObserveFollowTiming(s,squad,HEAVY_SITE_DEFER,false);
            if (hint && i==1u) CHECK(plan.Ordinal()==5u,"prior early base still first");
        }
        return g_wave_plan;
    };
    for (unsigned control=1;control<=9u;++control) {
        HeavySiteCursor p=prefix(control,false);
        CHECK(control==5 ? p.spread_from==3u && p.Ordinal()==20u : p.Ordinal()==6u,
              "exclude later squads, other types, narrow, cheap, spread, nonempty, multiple, provisional and invalid");
    }
    for (unsigned hint=0;hint<2u;++hint) {
        HeavySiteCursor trained=prefix(0,hint);
        CHECK(trained.Ordinal()==10u,"six single empty turns at inclusive bounds promote next unseen base");
        bool complete=true;
        // 165 means no switch before exhaustion.
        for (unsigned spent=7u;spent<=165u && complete;++spent) {
            HeavySiteCursor c=trained;
            bool seen[165]={};
            for (unsigned i=0;i<165u;++i) {
                c.next=i;
                if (i==spent) c.MissedFollowup(16667u,true);
                const unsigned at=c.Ordinal();
                if (at>=165u || seen[at] || (i<spent && i>at+2u) ||
                    (i==spent && i<=16u && at!=(i==7u ? 15u : 20u))) { complete=false; break; }
                seen[at]=true;
            }
        }
        CHECK(complete,"all 165 probes once with every subsequent spread and at most two positions of prefix delay");
        for (unsigned change=0;change<7u;++change) {
            HeavySiteCursor c=trained;
            if (change==6) c.Clear();
            c.BeginTurn(change==5 ? 1u : 7u,8u+(change==0),9u+(change==1),1+(change==2),116u+(change==3),change!=4);
            c.next=6;
            CHECK(c.Ordinal()==6u,"owner, actor, squad, type, profile, time reversal or reset drops all learning");
        }
    }
    g_activate_calls=before;
    g_test_now_ms_override=now;
    HeavyResetWaveSearch();
    test_site_reset(-1);
}

// set83nat18 versions 42,47,52,57,62,67. Each logged service made
// a single probe. Costs are attached to points, not call positions.
// Hold terrain and the host still for this timing replay.
static void verify_follow_hint(void (*identity)(uint32_t,uint32_t))
{
    static const unsigned costs[][3]={
        {7319,48741,16369},{7014,36424,13332},{4535,30741,9954},
        {4092,27394,9525},{6160,28945,10614},{5583,29114,10049}
    };
    const unsigned prior=g_activate_calls;
    const ULONGLONG saved=g_test_now_ms_override;
    static unsigned wave;
    static int target;
    static unsigned charged, raised;
    charged=raised=0;
    HeavyResetWaveSearch();
    auto start = []() {
        test_site_reset(0);
        g_test_now_ms_override+=25000u;
        CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL)==0,"preceding leader dispatched");
        test_landing_n=0;
        g_test_search_override=[](void* mgr,uint32_t zero,const void* src,float* p,int flag)->unsigned char {
            int candidate=0;
            if (test_landing_n) {
                const float* base=test_landing_points[0];
                if (fabsf(p[0]-base[0]-20.0f)<.002f && p[1]==base[1] && p[2]==base[2]) candidate=2;
                else if (p[0]==base[0] && p[1]==base[1] && p[2]==base[2]+3.0f) candidate=1;
                else candidate=3;
            }
            test_probe_us=candidate<3 ? costs[wave][candidate] : 500u;
            charged+=test_probe_us;
            raised+=candidate==1;
            test_landing_success=candidate==target ? (int)test_landing_n : -1;
            return test_landing_response(mgr,zero,src,p,flag);
        };
        g_test_now_ms_override+=250u;
        CHECK(TimedCallSeaf(g_fake_game,1,116u,NULL)==HEAVY_SITE_DEFER && test_landing_n==1,
              "automatic follower still starts with a fresh center");
    };
    auto serve = []() {
        g_test_now_ms_override+=250u;
        return TimedCallSeaf(g_fake_game,1,116u,NULL);
    };
    target=2;
    unsigned probes=0;
    for (wave=0; wave<6; ++wave) {
        start();
        g_test_now_ms_override+=16u;
        HeavySurveyPending(1,1);
        int rc=serve();
        probes+=test_landing_n;
        CHECK(rc==0 && g_activate_calls==prior+2u*(wave+1u) && g_wave_sites==2,
              "same verified site, same regular turn, one follower");
        CHECK(test_landing_n==(wave%2u ? 2u : 3u),
              "one slow raised miss earns only one later early neighbor");
    }
    fprintf(stderr,"FOLLOW109 probes=%u raised=%u us=%u dispatch=%u\n",probes,raised,charged,g_activate_calls-prior);
    CHECK(probes==15 && raised==3 && charged==212973u,
          "avoid three expensive optional misses with no repeated base checks");
    // A changed site can cost one extra ordinary service if the raised
    // center is now the only hit. Always try it immediately on rejection.
    auto train = [&]() {
        HeavyResetWaveSearch();
        wave=0;
        target=2;
        start();
        HeavySurveyPending(1,1);
        CHECK(serve()==0 && test_landing_n==3,"learn only after an actual dispatched neighbour");
    };
    train();
    charged=0;
    target=1;
    start();
    int rc=serve();
    if (rc==HEAVY_SITE_DEFER) rc=serve();
    fprintf(stderr,"FOLLOW109 raised-only probes=%u us=%u\n",test_landing_n,charged);
    CHECK(rc==0 && test_landing_n<=3u && test_landing_points[test_landing_n-1u][2]==test_landing_points[0][2]+3.f,
          "displaced height delayed by at most one check");

    // Exercise every possible expensive switch after the promoted point.
    train();
    start();
    CHECK(!g_wave_plan.CanSurvey(),"a predicted neighbour waits for ordinary service");
    bool unique=true;
    for (unsigned spent=2u;spent<=165u;++spent) {
        HeavySiteCursor c=g_wave_plan;
        c.next=spent;
        c.MissedFollowup(50000u,true);
        bool seen[165]={};
        for (unsigned i=0;i<165u;++i) {
            c.next=i;
            const unsigned at=c.Ordinal();
            if (at>=165u || seen[at] || (!i && at) || (i==1u && at!=5u) || (i==2u && at!=1u)) {
                unique=false;
                break;
            }
            seen[at]=true;
        }
    }
    CHECK(unique,"all 165 points exactly once at every later switch including a failed hint");
    // Even a hit at the promoted position must pass current host clearance.
    float host[3];
    memcpy(host,g_transform_rows+1u*0xA4u,sizeof host);
    test_manual_site=host;
    unsigned before=g_activate_calls;
    CHECK(serve()==HEAVY_SITE_DEFER && g_last_site_sample.nearby && g_activate_calls==before,
          "ordinary clearance vetoes an unsafe promoted base");
    test_manual_site=NULL;
    target=1;
    CHECK(serve()==0 && g_activate_calls==before+1u,"resume at the raised point with one dispatch");

    // Closed Empire cost profiles: set83nat16 v182 and set83nat17 v42/v47.
    // These are negative controls by service index, not a terrain map.
    const unsigned control_us[][5]={{73853,68085,73177,87000,0},
                                     {17808,24169,17366,13647,0},
                                     {15018,20353,14282,11847,9671}};
    for (unsigned j=0;j<3;++j) {
        if (j<2) train(); // even an available hint cannot preempt a slow center
        test_site_reset(0);
        CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL)==0,"control leader");
        test_landing_n=0;
        const unsigned last=j==2 ? 4u : 3u;
        test_landing_success=(int)last;
        unsigned total=0;
        for (unsigned i=0;i<=last;++i) {
            test_probe_us=control_us[j][i];
            if (j==2 && i==1) {
                CHECK(g_wave_plan.CanSurvey() && g_wave_plan.Ordinal()==1u,"control retains height order");
                HeavySurveyPending(1,1);
            } else CHECK(serve()==(i==last ? 0 : HEAVY_SITE_DEFER),"preserve ordinary control sequence");
            total+=(unsigned)g_last_site_sample.Search();
        }
        fprintf(stderr,"FOLLOW109 control=%u probes=%u us=%u\n",j,test_landing_n,total);
        CHECK(test_landing_n==last+1u,"control count unchanged");
        start();
        CHECK(g_wave_plan.CanSurvey() && g_wave_plan.Ordinal()==1u,"no hint from a later hit");
    }
    // Drop stale timing across mission, missed leader, failed request
    // and a different follower. Resetting the cursor alone models a new wave.
    for (int control=0;control<8;++control) {
        train();
        if (control==4) identity(0x78u,0x555u);
        if (control==5) identity(0x77u,0x556u);
        if (control==0) HeavyResetWaveSearch();
        if (control==6) {
            test_site_reset(-1);
            const uint8_t saved_diff=g_settings_obj[CD_LG_DIFFICULTY_OFF];
            g_settings_obj[CD_LG_DIFFICULTY_OFF]=10u;
            CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL)==HEAVY_SITE_DEFER && g_wave_plan.limit==85u,
                  "ordinary profile replaces the wide search");
            g_settings_obj[CD_LG_DIFFICULTY_OFF]=saved_diff;
        }
        if (control==7) HeavyResetCallSession();
        if (control==1) {
            test_site_reset(0);
            CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL)==0,"leader without a matching follower");
        }
        if (control==2) {
            test_site_reset(0);
            g_mock_role=HF_SESSION_JOINER;
            CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL)==HEAVY_SITE_INVALIDATED,"lost authority");
            g_mock_role=HF_SESSION_SOLO;
        }
        if (control==3) {
            test_site_reset(0);
            CHECK(TimedCallSeaf(g_fake_game,2,116u,NULL)==0,"a different follower");
        }
        start();
        CHECK(g_wave_plan.CanSurvey() && g_wave_plan.Ordinal()==1u,"no stale promotion");
        if (control>=4) identity(0x77u,0x555u);
    }
    // A blocked or moved base under the promoted order must not launch
    // from a saved world location or reuse a prior success.
    train();
    start();
    const float shifted=host[0]+40.0f;
    memcpy(g_transform_rows+0xA4u,&shifted,sizeof shifted);
    g_test_search_override=test_landing_response;
    test_landing_success=-1;
    test_probe_us=50000u;
    before=g_activate_calls;
    CHECK(serve()==HEAVY_SITE_DEFER && g_activate_calls==before &&
          fabsf(test_landing_points[1][0]-test_landing_points[0][0]-60.f)<.002f,
          "the promoted probe follows this turn's live position");
    CHECK(serve()==HEAVY_SITE_DEFER && test_landing_n==3u &&
          test_landing_points[2][2]==test_landing_points[0][2]+3.0f,
          "even a very slow failed promotion resumes at the displaced height");
    memcpy(g_transform_rows+0xA4u,host,sizeof host);
    HeavyResetWaveSearch();
    g_activate_calls=prior;
    g_test_now_ms_override=saved;
    test_site_reset(-1);
}

// The hint only postpones optional work for one matching automatic leader.
static void verify_lead_scope()
{
    // Reuse the synthetic player's keys without resetting the fixture's
    // difficulty or the unrelated admission template.
    const auto identity=[](uint32_t owner, uint32_t actor) {
        memcpy(g_player_rec + 8u, &owner, sizeof owner);
        mock_map_clear(g_player_map_buckets,16u);
        mock_map_put(g_player_map_buckets,16u,owner,2u);
        memcpy(g_factory_obj + 0xF32F18u + 5u * 24u + 8u, &actor, sizeof actor);
        mock_map_clear(g_transform_buckets,256u);
        mock_map_put(g_transform_buckets,256u,actor,1u);
    };
    const unsigned before = g_activate_calls, reports = g_site_reports;
    verify_sustained_followup();
    verify_follow_hint(identity);
    for (unsigned i=0; i<7; ++i) {
        HeavyResetCallSession();
        test_site_reset(4);
        CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL)==HEAVY_SITE_DEFER && test_landing_n==4,
              "ordinary leading prefix");
        test_probe_us=i==1 ? 16666 : 16667;
        CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL)==0 && test_landing_n==5,
              "regular service alone also qualifies a costly point");
        if (i==2) identity(0x78u,0x555u);
        if (i==3) identity(0x77u,0x556u);
        if (i==4) {
            HfStateEvent e={};
            e.info.kind=HF_ON_STATE; e.info.size=sizeof e; e.info.update=1;
            e.from=HF_STATE_MISSION; e.to=HF_STATE_SHIP;
            HeavyCallBoundary(g_mod,&e.info,NULL);
            e.info.update=2; e.from=HF_STATE_SHIP; e.to=HF_STATE_MISSION;
            HeavyCallBoundary(g_mod,&e.info,NULL);
        }
        if (i==5) HeavyResetCallSession();
        test_site_reset(-1);
        int index=i==6 ? 1 : 0;
        CHECK(TimedCallSeaf(g_fake_game,index,116u,NULL)==HEAVY_SITE_DEFER && test_landing_n==4,
              "next search reaches the same index");
        HeavySurveyPending(1,index);
        CHECK(test_landing_n==(i==0 ? 4u : 8u),
              "exclude cheap sites, different owners and characters, boundaries, sessions and followers");
        if (i==2 || i==3) identity(0x77u,0x555u);
    }
    HeavyResetCallSession();
    test_site_reset(-1);
    g_activate_calls=before;
    g_site_reports=reports;
}

static int OwnershipRead(uintptr_t at,void* out,size_t size);
static HeavyRay test_ray;
static uint32_t test_query_hash = 0x2315515D;
static int mock_read(uintptr_t at, void* out, size_t n)
{
    if (test_ray) {
        uintptr_t physics = (uintptr_t)g_settings_obj, slot = (uintptr_t)test_ray;
        if (at == g_fake_game + 0x3326328 && n == 8) { memcpy(out, &physics, 8); return 0; }
        if (at == physics + 0x68 && n == 8) { memcpy(out, &slot, 8); return 0; }
        if (at == slot - 0x77DEC0 + 0x27B9440 + 4*20 + 12 && n == 4) {
            memcpy(out, &test_query_hash, 4); return 0;
        }
    }
    if(OwnershipRead(at,out,n))return 0;
    if (at == g_fake_game + 0x3326730 && n == 8) { uintptr_t p = (uintptr_t)&mock_weapons; memcpy(out,&p,8); return 0; }
    if (g_mock_reloc_em_enabled && n == 7u) {
        if (at == g_fake_game + CD_EM_SITE_REC8_RVA) {
            uint8_t b[7] = {0x48u, 0x8Du, 0x80u, 0, 0, 0, 0};
            int32_t v = g_mock_reloc_em_offset / 8;
            memcpy(b + 3u, &v, 4u);
            memcpy(out, b, 7u);
            return 0;
        }
        if (at == g_fake_game + CD_EM_SITE_REC1_RVA) {
            uint8_t b[7] = {0x49u, 0x8Du, 0x85u, 0, 0, 0, 0};
            memcpy(b + 3u, &g_mock_reloc_em_offset, 4u);
            memcpy(out, b, 7u);
            return 0;
        }
        if (at == g_fake_game + CD_EM_SITE_CNT1_RVA) {
            uint8_t b[7] = {0x8Bu, 0xD0u, 0xBAu, 0, 0, 0, 0};
            memcpy(b + 3u, &g_mock_reloc_em_cap, 4u);
            memcpy(out, b, 7u);
            return 0;
        }
        if (at == g_fake_game + CD_EM_SITE_CNT2_RVA) {
            uint8_t b[7] = {0xF3u, 0x00u, 0x3Du, 0, 0, 0, 0};
            memcpy(b + 3u, &g_mock_reloc_em_cap, 4u);
            memcpy(out, b, 7u);
            return 0;
        }
    }
    if (g_mock_factory_override != 0u &&
        at >= g_mock_factory_override &&
        at + n <= g_mock_factory_override + 0x2000000u) {
        memcpy(out, (const void*)at, n);
        return 0;
    }
    if (g_mock_reloc_em_base != NULL &&
        at >= (uintptr_t)g_mock_reloc_em_base &&
        at + n <= (uintptr_t)g_mock_reloc_em_base + g_mock_reloc_em_bytes) {
        memcpy(out, (const void*)at, n);
        return 0;
    }
    static const unsigned char SEARCH_BYTES[] = { 0x40,0x55,0x53,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x48,0x8d,0x6c,0x24,0x80,0x48,0x81,0xec,0x80,0x01,0x00,0x00,0x48,0x8b,0x05,0xf2,0x30,0xf9,0x01 };
    static const unsigned char QUERY_BYTES[] = { 0x48,0x8b,0xc4,0x48,0x89,0x58,0x20,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8d,0xa8,0x48,0xfe,0xff,0xff };
    static const unsigned char DISPATCH_BYTES[] = { 0x48,0x89,0x5c,0x24,0x18,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8d,0xac,0x24,0xb0,0xfc,0xff,0xff,0x48,0x81,0xec,0x50,0x04,0x00,0x00,0x48,0x8b,0x05,0x3a,0x02,0xf9,0x01 };

    /* Keep dynamic mock globals synced into structs */
    memcpy(g_settings_obj + 0x1E4u, &g_mock_mission_mode, 4);
    memcpy(g_players_obj + 0x2E0u + 2u * 0x38u, &g_mock_player_life, 4);
    memcpy(g_health_rows + 1u * 0x1B8u + 0x14u, &g_mock_avatar_hp, 4);

    if (g_crash_fault == 5 && at == (uintptr_t)g_bhv_mgr + 0x58u) {
        g_crash_fault = 0;
        return 1;
    }
    if (g_crash_fault == 6 && at == (uintptr_t)g_transform_records + 2u * 0x84u + 0x3Cu) {
        g_crash_fault = 0;
        return 1;
    }
    if (g_mock_fail_passenger_read==2 && at == (uintptr_t)g_passenger_rows+0x280u+4u*4u) return 1;
    if ((g_mock_fail_passenger_read == 4 && at == (uintptr_t)g_passenger_mgr + 0x38u) ||
        (g_mock_fail_passenger_read == 5 && at == (uintptr_t)g_ride_mgr + 0x30u)) return 1;
    if (g_mock_fail_passenger_read==3 && at == (uintptr_t)g_passenger_rows+0x280u+15u*4u) {
        uint64_t replacement=HEAVY_LAAT_RES_MOD1401;
        memcpy(g_factory_obj+0xF32F18u+15u*24u,&replacement,8u);
        g_mock_fail_passenger_read=0;
    }
    if (at == g_fake_game + 0x6A8F00u && n <= sizeof SEARCH_BYTES) { memcpy(out, SEARCH_BYTES, n); return 0; }
    if (at == g_fake_game + 0x13CAA80u && n <= sizeof QUERY_BYTES) { memcpy(out, QUERY_BYTES, n); return 0; }
    if (at == g_fake_game + 0x6ABDB0u && n <= sizeof DISPATCH_BYTES) { memcpy(out, DISPATCH_BYTES, n); return 0; }
    if (at == g_fake_game + NATIVE_1401_SPAWN_RVA && n <= sizeof NATIVE_1401_PROLOGUE) { memcpy(out, NATIVE_1401_PROLOGUE, n); return 0; }
    if (at == g_fake_game + DIRECTOR_RVA && n == 8) { uintptr_t p = (uintptr_t)g_ai_director; memcpy(out, &p, 8); return 0; }
    if (at == g_fake_game + 0x3326340u && n == 8) { uintptr_t p = (uintptr_t)g_context_obj; memcpy(out, &p, 8); return 0; }
    if (at == g_fake_game + 0x3483C34u && n == 4) { uint32_t inv = 0xFFFFFFFFu; memcpy(out, &inv, 4); return 0; }
    if (at == g_fake_game + 0x348456Cu && n == 4) {
        if (g_mock_fail_invalid_read) return 1;
        uint32_t inv = 0xFFFFFFFFu; memcpy(out, &inv, 4); return 0;
    }
    if (at == g_fake_game + 0x3326468u && n == 8) { uintptr_t p = (uintptr_t)g_players_obj; memcpy(out, &p, 8); return 0; }
    if (at == g_fake_game + 0x346BF98u && n == 8) {
        if (g_mock_fail_factory_read) return 1;
        uintptr_t p = g_mock_factory_override ? g_mock_factory_override : (uintptr_t)g_factory_obj;
        memcpy(out, &p, 8);
        return 0;
    }
    if (g_mock_fail_desc_read && at == (uintptr_t)g_factory_obj + 0xF32F18u) return 1;
    if (at == g_fake_game + 0x347CEF0u && n == 8) { uintptr_t p = (uintptr_t)g_user_obj; memcpy(out, &p, 8); return 0; }
    if (at == g_fake_game + 0x3326558u && n == 8) { uintptr_t p = (uintptr_t)g_transform_src; memcpy(out, &p, 8); return 0; }
    if (at == g_fake_game + 0x3326688u && n == 8) { uintptr_t p = (uintptr_t)g_health_mgr; memcpy(out, &p, 8); return 0; }
    if (at == g_fake_game + 0x3326740u && n == 8) { uintptr_t p = (uintptr_t)g_bhv_mgr; memcpy(out, &p, 8); return 0; }
    if (at == g_fake_game + 0x3326658u && n == 8) { uintptr_t p = (uintptr_t)g_anchors_mgr; memcpy(out, &p, 8); return 0; }
    if (at == g_fake_game + 0x3326430u && n == 8) { uintptr_t p = (uintptr_t)g_bhv_flags_mgr; memcpy(out, &p, 8); return 0; }
    if (at == g_fake_game + 0x3326CC0u && n == 8) {
        if (g_mock_fail_passenger_read==1) return 1;
        uintptr_t p = (uintptr_t)g_passenger_mgr; memcpy(out, &p, 8); return 0;
    }
    if (at == g_fake_game + 0x3326A88u && n == 8) { uintptr_t p = (uintptr_t)g_ride_mgr; memcpy(out, &p, 8); return 0; }
    if (at == g_fake_game + 0x37CB600u + 116u * 8u && n == 8) { uintptr_t p = (uintptr_t)g_strat_def_116; memcpy(out, &p, 8); return 0; }
    if (at == g_fake_game + 0x33266B0u && n == 8) { uintptr_t p = (uintptr_t)g_strat_manager; memcpy(out, &p, 8); return 0; }

    struct Region { uintptr_t base; size_t size; };
    const Region regions[] = {
        { (uintptr_t)g_ai_director, sizeof g_ai_director },
        { (uintptr_t)g_context_obj, sizeof g_context_obj },
        { (uintptr_t)g_settings_obj, sizeof g_settings_obj },
        { (uintptr_t)g_players_obj, sizeof g_players_obj },
        { (uintptr_t)g_player_rec, sizeof g_player_rec },
        { (uintptr_t)g_player_map_buckets, sizeof g_player_map_buckets },
        { (uintptr_t)g_factory_obj, sizeof g_factory_obj },
        { (uintptr_t)g_net_map_buckets, sizeof g_net_map_buckets },
        { (uintptr_t)g_user_obj, sizeof g_user_obj },
        { (uintptr_t)g_transform_src, sizeof g_transform_src },
        { (uintptr_t)g_transform_buckets, sizeof g_transform_buckets },
        { (uintptr_t)g_transform_descs, sizeof g_transform_descs },
        { (uintptr_t)g_transform_rows, sizeof g_transform_rows },
        { (uintptr_t)g_transform_records, sizeof g_transform_records },
        { (uintptr_t)g_transform_sources, sizeof g_transform_sources },
        { (uintptr_t)g_health_mgr, sizeof g_health_mgr },
        { (uintptr_t)g_health_buckets, sizeof g_health_buckets },
        { (uintptr_t)g_health_rows, sizeof g_health_rows },
        { (uintptr_t)g_bhv_mgr, sizeof g_bhv_mgr },
        { (uintptr_t)g_bhv_buckets, sizeof g_bhv_buckets },
        { (uintptr_t)g_bhv_rows, sizeof g_bhv_rows },
        { (uintptr_t)g_anchors_mgr, sizeof g_anchors_mgr },
        { (uintptr_t)g_anchor_buckets, sizeof g_anchor_buckets },
        { (uintptr_t)g_anchor_rows, sizeof g_anchor_rows },
        { (uintptr_t)mock_id_map, sizeof mock_id_map }, { (uintptr_t)mock_wield_map, sizeof mock_wield_map },
        { (uintptr_t)mock_wielders, sizeof mock_wielders }, { (uintptr_t)&mock_weapons, sizeof mock_weapons },
        { (uintptr_t)mock_hit, sizeof mock_hit }, { (uintptr_t)mock_shot, sizeof mock_shot },
        { (uintptr_t)g_bhv_flags_mgr, sizeof g_bhv_flags_mgr },
        { (uintptr_t)g_bhv_flags_buckets, sizeof g_bhv_flags_buckets },
        { (uintptr_t)g_bhv_flags_vals, sizeof g_bhv_flags_vals },
        { (uintptr_t)g_passenger_mgr, sizeof g_passenger_mgr },
        { (uintptr_t)g_passenger_buckets, sizeof g_passenger_buckets },
        { (uintptr_t)g_passenger_rows, sizeof g_passenger_rows },
        { (uintptr_t)g_ride_mgr, sizeof g_ride_mgr },
        { (uintptr_t)g_ride_buckets, sizeof g_ride_buckets },
        { (uintptr_t)g_ride_rows, sizeof g_ride_rows },
        { (uintptr_t)g_hcd_strat116, sizeof g_hcd_strat116 },
        { (uintptr_t)g_hcd_mod1401, sizeof g_hcd_mod1401 },
        { (uintptr_t)g_hcd_extraction, sizeof g_hcd_extraction },
        { (uintptr_t)g_hcd_vehicle, sizeof g_hcd_vehicle },
        { (uintptr_t)g_hcd_turret, sizeof g_hcd_turret },
        { (uintptr_t)g_strat_def_116, sizeof g_strat_def_116 },
        { (uintptr_t)g_strat_row_custom, sizeof g_strat_row_custom },
        { (uintptr_t)g_strat_payload_buf, sizeof g_strat_payload_buf },
        { (uintptr_t)g_strat_manager, sizeof g_strat_manager },
        { (uintptr_t)g_seaf_template, sizeof g_seaf_template },
    };
    if (g_mock_fail_motion_row >= 0) {
        uintptr_t bad_row = (uintptr_t)g_transform_rows + (size_t)g_mock_fail_motion_row * 0xA4u;
        if (at >= bad_row && at < bad_row + 0xA4u) return 1;
    }
    if (g_mock_fail_parent_row >= 0) {
        uintptr_t bad_par = (uintptr_t)g_transform_records + (size_t)g_mock_fail_parent_row * 0x84u + 0x3Cu;
        if (at <= bad_par && at + n > bad_par) return 1;
    }
    if (g_mock_fail_template_read &&
        at >= (uintptr_t)g_seaf_template &&
        at < (uintptr_t)g_seaf_template + sizeof g_seaf_template) {
        return 1;
    }
    for (const auto& r : regions) {
        if (at >= r.base && at + n <= r.base + r.size) {
            memcpy(out, (const void*)at, n);
            return 0;
        }
    }
    return 1;
}

static int mock_write(uintptr_t at, const void* src, size_t n)
{
    if (at == (uintptr_t)g_bhv_rows + 0x1C4u) ++g_waypoint_writes;
    if (at >= (uintptr_t)g_health_rows && at < (uintptr_t)g_health_rows + sizeof g_health_rows) ++g_health_writes;
    if (g_mock_fail_hcd_write &&
        ((at >= (uintptr_t)g_hcd_strat116 && at < (uintptr_t)g_hcd_strat116 + sizeof g_hcd_strat116) ||
         (at >= (uintptr_t)g_hcd_mod1401 && at < (uintptr_t)g_hcd_mod1401 + sizeof g_hcd_mod1401))) {
        return 1;
    }
    if (g_mock_fail_bhv_flags_write &&
        at >= (uintptr_t)g_bhv_flags_vals &&
        at < (uintptr_t)g_bhv_flags_vals + sizeof g_bhv_flags_vals) {
        return 1;
    }
    struct WrRegion { uintptr_t base; size_t size; };
    const WrRegion wregions[] = {
        { (uintptr_t)g_anchor_rows, sizeof g_anchor_rows },
        { (uintptr_t)g_strat_row_custom, sizeof g_strat_row_custom },
        { (uintptr_t)g_ai_director, sizeof g_ai_director },
        { (uintptr_t)g_transform_rows, sizeof g_transform_rows },
        { (uintptr_t)g_transform_sources, sizeof g_transform_sources },
        { (uintptr_t)g_health_rows, sizeof g_health_rows },
        { (uintptr_t)g_bhv_rows, sizeof g_bhv_rows },
        { (uintptr_t)g_bhv_flags_vals, sizeof g_bhv_flags_vals },
        { (uintptr_t)g_passenger_rows, sizeof g_passenger_rows },
        { (uintptr_t)g_hcd_strat116, sizeof g_hcd_strat116 },
        { (uintptr_t)g_hcd_mod1401, sizeof g_hcd_mod1401 },
        { (uintptr_t)g_hcd_extraction, sizeof g_hcd_extraction },
        { (uintptr_t)g_hcd_vehicle, sizeof g_hcd_vehicle },
        { (uintptr_t)g_hcd_turret, sizeof g_hcd_turret },
    };
    for (const auto& r : wregions) {
        if (at >= r.base && at + n <= r.base + r.size) {
            memcpy((void*)at, src, n);
            return 0;
        }
    }
    return 1;
}

/* After g_mock_cas_pass more template writes, the next g_mock_cas_refuse are refused. */
static unsigned g_mock_cas_pass = 0u, g_mock_cas_refuse = 0u;

static int mock_write_u32_if(HfMod*, uintptr_t at, uint32_t expected, uint32_t replacement)
{
    if (at >= (uintptr_t)g_seaf_template && at + 4u <= (uintptr_t)g_seaf_template + sizeof g_seaf_template) {
        uint32_t cur = 0u;
        if (g_mock_cas_refuse) {
            if (g_mock_cas_pass) --g_mock_cas_pass;
            else { --g_mock_cas_refuse; return 1; }
        }
        memcpy(&cur, (const void*)at, 4u);
        if (cur != expected) return 1;
        memcpy((void*)at, &replacement, 4u);
        return 0;
    }
    return 1;
}

#include <cstdarg>

static char g_mock_logs[64][384];
static unsigned g_mock_log_count = 0u;

static void mock_log(HfMod*, const char* fmt, ...)
{
    if (!fmt) return;
    char buf[384] = {0};
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    snprintf(g_mock_logs[g_mock_log_count % 64u], sizeof g_mock_logs[0], "%s", buf);
    ++g_mock_log_count;
}

static int mock_logs_contain(const char* needle)
{
    unsigned n = g_mock_log_count < 64u ? g_mock_log_count : 64u;
    for (unsigned i = 0u; i < n; ++i) {
        if (strstr(g_mock_logs[i], needle) != NULL) return 1;
    }
    return 0;
}
static const char* mock_build_id(void) { return "25480438"; }
static const char* mock_mod_folder(HfMod*) { return g_mock_folder; }
static void mock_session(HfMod*, HfSession* out) { memset(out, 0, sizeof *out); out->role = g_mock_role; out->version = 1u; }
static uint32_t mock_game_state(HfMod*) { return g_mock_state; }
static uintptr_t mock_module_base(const char* name, size_t* sz)
{
    if (test_ray && !strcmp(name, "helldivers2.exe")) return (uintptr_t)test_ray - 0x77DEC0;
    if (strcmp(name, "game.dll") == 0) { if (sz) *sz = 74727424u; return g_fake_game; }
    return 0;
}
static int mock_code_matches(uintptr_t, const char*) { return 1; }
static HfStratagem registered_call;
static uint32_t mock_add_stratagem(HfMod*, const HfStratagem* call) {
    registered_call = *call;
    return 501u;
}
static uintptr_t mock_stratagem_row(uint32_t id) { return id == 501u ? (uintptr_t)g_strat_row_custom : 0u; }
static HfDamagePreListener pre_listener;
static int mock_subscribe(HfMod*, uint32_t kind, HfListener callback, void*, int32_t) {
    if (kind==HF_ON_DAMAGE_PRE) pre_listener=(HfDamagePreListener)callback;
    return 1;
}
static HfEventCallback g_session_end_cb = NULL;
static HfEventCallback g_game_loaded_cb = NULL;
static HfEventCallback g_entities_ready_cb = NULL;
static unsigned g_mock_orig_1401_calls = 0;
static void mock_orig_1401_spawn(uintptr_t, uintptr_t, uintptr_t, uintptr_t) { ++g_mock_orig_1401_calls; }
static uintptr_t mock_component_record(const char* component, uint64_t entity, uint32_t* out_stride)
{
    if (component == NULL || strcmp(component, "HealthComponentData") != 0) return 0u;
    if (out_stride) *out_stride = HEAVY_LAAT_HEALTH_STRIDE;
    if (entity == HEAVY_RES_EXTRACTION_PELICAN) return (uintptr_t)g_hcd_extraction;
    if (entity == HEAVY_RES_VEHICLE_TRANSPORT) return (uintptr_t)g_hcd_vehicle;
    if (entity == HEAVY_RES_PELICAN_TURRET) return (uintptr_t)g_hcd_turret;
    if (entity == HEAVY_LAAT_RES_STRAT116) {
        if (g_mock_share_ext_hcd) return (uintptr_t)g_hcd_extraction;
        if (g_mock_share_tur_hcd) return (uintptr_t)g_hcd_turret;
        return (uintptr_t)g_hcd_strat116;
    }
    if (entity == HEAVY_LAAT_RES_MOD1401) return (uintptr_t)g_hcd_mod1401;
    return 0u;
}
static bool g_mock_exit_on_impact = false;
static void (*g_mock_on_explosion)(uint32_t);
static int mock_spawn_explosion(HfMod*, uint32_t type, const float* pos)
{
    if (type == HF_EXPLOSION_DROPSHIPCRASH && g_mock_refuse_exp130) return 0;
    if (g_mock_explosion_count < 128u) {
        g_mock_explosions[g_mock_explosion_count].type = type;
        if (pos) memcpy(g_mock_explosions[g_mock_explosion_count].pos, pos, 12u);
        ++g_mock_explosion_count;
    }
    if (g_mock_on_explosion) g_mock_on_explosion(type);
    if (g_mock_exit_on_impact) {
        g_mock_exit_on_impact = false;
        HfStateEvent edge{};
        edge.info.kind = HF_ON_STATE;
        edge.info.size = sizeof edge;
        edge.info.update = g_call_floor + 1;
        edge.from = HF_STATE_MISSION;
        edge.to = HF_STATE_SHIP;
        HeavyCallBoundary(g_mod, &edge.info, NULL);
    }
    return 1;
}
static int mock_spawn_projectile(HfMod*, uint32_t type, const float* pos, const float* dir)
{
    if (g_mock_projectile_count < 256u) {
        g_mock_projectiles[g_mock_projectile_count].type = type;
        if (pos) memcpy(g_mock_projectiles[g_mock_projectile_count].from, pos, 12u);
        if (dir) memcpy(g_mock_projectiles[g_mock_projectile_count].dir, dir, 12u);
        ++g_mock_projectile_count;
    }
    return 1;
}

#include "ownership_api_mock.h"
static void mock_orig_move_object(void*, uint32_t, float, uint64_t, uint64_t, uint64_t) {}
static int mock_hook(HfMod*, uintptr_t target, void* detour, void** orig)
{
    (void)detour;
    if (target == g_fake_game + NATIVE_1401_SPAWN_RVA) {
        *orig = (void*)mock_orig_1401_spawn;
        return 0;
    }
    if (target == g_fake_game + HEAVY_MOVE_OBJECT_RVA) {
        *orig = (void*)mock_orig_move_object;
        return 0;
    }
    return 1;
}
static int mock_hook_ex(HfMod* m, uintptr_t target, void* detour, void** orig, int32_t)
{
    return mock_hook(m, target, detour, orig);
}
static int mock_on(HfMod*, HfEvent ev, HfEventCallback cb, void*)
{
    if (ev == HF_EVENT_SESSION_END) g_session_end_cb = cb;
    else if (ev == HF_EVENT_GAME_LOADED) g_game_loaded_cb = cb;
    else if (ev == HF_EVENT_ENTITIES_READY) g_entities_ready_cb = cb;
    return 0;
}
static HfTickCallback g_tick_cb = NULL;
static int mock_on_game_thread(HfMod*, HfTickCallback cb, void*) { g_tick_cb = cb; return 1; }

static int write_file_mtime(const char* path, const char* text, uint64_t mtime_100ns)
{
    FILE* f = fopen(path, "wb");
    if (!f) return 0;
    size_t n = strlen(text);
    size_t wr = fwrite(text, 1, n, f);
    fclose(f);
    if (wr != n) return 0;
    HANDLE h = CreateFileA(path, FILE_WRITE_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    FILETIME ft;
    ft.dwLowDateTime = (DWORD)(mtime_100ns & 0xFFFFFFFFULL);
    ft.dwHighDateTime = (DWORD)(mtime_100ns >> 32);
    BOOL ok = SetFileTime(h, NULL, NULL, &ft);
    CloseHandle(h);
    return ok != 0;
}

#include "../src/seaf_squads/spawn_notes.h"

static void check_spawn_inbox()
{
    seaf::SpawnInbox inbox;
    seaf::SpawnNote note{1u, 2u, 0, 3u};
    CHECK(!inbox.push(0, note) && !inbox.take(), "no ship spawns accepted");
    inbox.open();
    const auto first = inbox.generation();
    for (unsigned i=0; i<529; ++i) {
        note.entity = i;
        CHECK(inbox.push(first, note), "accept current mission note");
    }
    const auto* old = inbox.take();
    CHECK(old && old->count==512, "bound pending notes");
    if (old) {
        for (unsigned i=0; i<old->count; ++i)
            CHECK((*old)[i].entity==i+17, "overflow preserves the newest 512 in order");
        note.entity = 999;
        CHECK(inbox.push(first, note) && (*old)[0].entity==17, "callback during a drain goes to the next batch");
    }
    const auto* next = inbox.take();
    CHECK(next && next->count==1 && (*next)[0].entity==999 && !inbox.take(), "drain each note once");
    CHECK(inbox.push(first, note), "queued before return");
    inbox.close();
    CHECK(!inbox.push(first, note) && !inbox.take(), "return abandons queued notes and rejects late callbacks");
    inbox.open();
    CHECK(inbox.generation()!=first && !inbox.push(first, note), "previous owner cannot join a new mission");
    CHECK(inbox.push(inbox.generation(), note), "new host accepts current notes");
    seaf::SpawnLogBudget log;
    for (int mission=0; mission<2; ++mission) {
        unsigned detail=0, notices=0;
        for (unsigned i=0; i<4096; ++i) {
            detail += log.admit();
            notices += log.notify();
        }
        CHECK(detail==200 && notices==1, "one suppression line per mission");
        log.clear();
    }
}

static void verify_site_report_cap()
{
    const unsigned before_calls = g_activate_calls;
    const unsigned before_reports = g_site_reports;
    const unsigned before_logs = g_mock_log_count;
    const ULONGLONG before_time = g_test_now_ms_override;
    const uint64_t before_clock = g_test_site_clock_us;

    HeavyResetCallSession();
    test_site_reset(-1);
    g_site_reports = 0u;
    g_mock_log_count = 0u;
    test_probe_us = 500u;
    for (unsigned i = 0u; i < 66u; ++i) {
        g_test_now_ms_override += 250u;
        (void)TimedCallSeaf(g_fake_game, 0, 116u, NULL);
    }
    CHECK(g_site_reports == 64u && g_mock_log_count == 64u && mock_logs_contain("SEAF_SITE:"),
          "ordinary cheap site samples stop logging after the first 64");

    g_mock_log_count = 0u;
    test_probe_us = 16666u;
    g_test_now_ms_override += 250u;
    CHECK(TimedCallSeaf(g_fake_game, 0, 116u, NULL) == HEAVY_SITE_DEFER &&
          g_last_site_sample.Wall() == 16666u && g_site_reports == 64u && g_mock_log_count == 0u,
          "capped sub-frame sample at 16666 us stays suppressed");

    g_mock_log_count = 0u;
    test_probe_us = 16667u;
    g_test_now_ms_override += 250u;
    CHECK(TimedCallSeaf(g_fake_game, 0, 116u, NULL) == HEAVY_SITE_DEFER &&
          g_last_site_sample.Wall() == 16667u && g_site_reports == 64u && g_mock_log_count == 1u &&
          mock_logs_contain("SEAF_SITE:") && mock_logs_contain("total_us=16667 ") &&
          mock_logs_contain("probe_us=16667 "),
          "capped sample at the 16667 us frame budget boundary is logged");

    const unsigned late_slow_us[] = { 17000u, 32000u, 49000u };
    for (unsigned us : late_slow_us) {
        char expect[32];
        snprintf(expect, sizeof expect, "total_us=%u ", us);
        g_mock_log_count = 0u;
        test_probe_us = us;
        g_test_now_ms_override += 250u;
        CHECK(TimedCallSeaf(g_fake_game, 0, 116u, NULL) == HEAVY_SITE_DEFER &&
              g_site_reports == 64u && g_mock_log_count == 1u &&
              mock_logs_contain("SEAF_SITE:") && mock_logs_contain(expect),
              "late over-frame site in 17..49 ms range is still logged after cap");
    }

    g_mock_log_count = 0u;
    test_probe_us = 500u;
    g_test_now_ms_override += 250u;
    CHECK(TimedCallSeaf(g_fake_game, 0, 116u, NULL) == HEAVY_SITE_DEFER &&
          g_site_reports == 64u && g_mock_log_count == 0u,
          "late cheap sample stays suppressed after late slow reports");

    HeavySiteSample split = {};
    split.begin = 1000u;
    split.Probe(1000u, 2000u, true, true, true);
    split.dispatch_begin = 2000u;
    split.Finish(18000u);
    g_mock_log_count = 0u;
    ReportHeavySite(split, 0, 0, 0, 17u);
    CHECK(g_mock_log_count == 1u && mock_logs_contain("total_us=17000 ") &&
          mock_logs_contain("dispatch_us=16000 "),
          "capped turn exceeding one frame across probe and dispatch is logged");

    HeavySiteSample invalid = {};
    invalid.begin = 0u;
    invalid.Probe(1000u, 31000u, false, false, false);
    invalid.Finish(31000u);
    g_mock_log_count = 0u;
    ReportHeavySite(invalid, 0, HEAVY_SITE_DEFER, 0, 0u);
    CHECK(invalid.invalid && g_mock_log_count == 0u,
          "invalid QPC sample below coarse threshold cannot bypass cap");
    ReportHeavySite(invalid, 0, HEAVY_SITE_DEFER, 0, 50u);
    CHECK(g_mock_log_count == 1u && mock_logs_contain("SEAF_SITE:") && mock_logs_contain("valid=0 "),
          "existing 50 ms coarse fallback remains active after cap");

    HeavySiteSample empty = {};
    empty.begin = 1000u;
    empty.Finish(30000u);
    g_mock_log_count = 0u;
    ReportHeavySite(empty, 0, 1, 0, 0u);
    CHECK(g_mock_log_count == 0u, "zero-probe turn below 200 ms stays suppressed");
    ReportHeavySite(empty, 0, 1, 0, 200u);
    CHECK(g_mock_log_count == 1u && mock_logs_contain("probes=0 "),
          "zero-probe 200 ms stall report stays compatible");

    HeavyResetCallSession();
    test_site_reset(-1);
    g_test_site_clock_us = before_clock;
    g_activate_calls = before_calls;
    g_site_reports = before_reports;
    g_mock_log_count = before_logs;
    g_test_now_ms_override = before_time;
}

// The damage fixture binds the Pelican-1 chin gun to local ID 0x560 and network ID 11.
static void verify_pelican_turret(const unsigned& realized)
{
    const auto world = HeavyCurrentWorld();
    CHECK(world.Actor(0x560, false, true) == HeavySide::air, "native Pelican turret resolves as air");
    const unsigned before = realized;
    HeavyRealizePellet(nullptr,45,17,mock_shot,0x560,1,2,3,4,5,6,7);
    CHECK(realized == before + 1, "Pelican-1 keeps its native shot even without a clear SEAF lane");

    HfDamageEvent hit{};
    hit.dealer = hit.owner = 11;
    hit.target = 0x555;
    CHECK(world.Prevent(hit), "Pelican-1 cannot damage a Helldiver");
    hit.target = 0x55a;
    CHECK(!world.Prevent(hit), "Pelican-1 can damage an enemy");
}

#include "flight_safety.h"

// Only the fixture depends on Chaos. The installed mod must stand alone.
#include "../../chaos-invasions/src/owned_alias_specs.h"

static void census_slot(unsigned slot, uint64_t type, uint32_t id)
{
    const HeavyActor actor{type, id, slot + 1000, 0x7FFF, 1};
    memcpy(g_factory_obj + CD_EM_DEFAULT_OFFSET + slot * sizeof actor, &actor, sizeof actor);
}

static void verify_walking_aliases()
{
    HeavyClearInflightSeaf();
    HeavyEnsureSeafSoldierHashes();
    const auto old_role = g_mock_role, old_state = g_mock_state;
    g_mock_role = HF_SESSION_HOST;
    g_mock_state = HF_STATE_MISSION;
    constexpr uint64_t prop = 0x123456789abcdef0ULL, corpse = 0x62928899DAC02979ULL;
    CHECK(!HeavyIsWalkingAiResource(prop) && !HeavyIsWalkingAiResource(corpse) &&
          !HeavyIsWalkingAiResource(0x49674794A165EDA8ULL) && !HeavyIsWalkingAiResource(seaf::shuttle_resource),
          "static props, corpses, dismembered parts and shuttles are not walkers");
    for (unsigned i = 0; i < 36; ++i) {
        const uint64_t alias = HeavyMurmur64A(kCdAliasNames[i]);
        CHECK(HeavyWalkingBase(alias) == kCdAliasSpecs[i].base &&
              HeavyIsWalkingAiResource(kCdAliasSpecs[i].base) && HeavyIsWalkingAiResource(alias),
              kCdAliasNames[i]);
        CHECK(!HeavyIsSeafSoldierResource(alias) && !HeavyGroundEnemy(alias),
              "counting a private enemy never gives it a friendly slot or a new LAAT target");
        census_slot(i, alias, i + 1);
    }
    census_slot(36, prop, 37);
    census_slot(37, corpse, 38);
    uint32_t walkers = 0, live = 0;
    int friendly = -1;
    CHECK(HeavyInspectEmAndWalkingAi(g_fake_game, nullptr, nullptr, &live, &walkers, &friendly) &&
          walkers == 36 && live == 38 && !friendly, "all 36 Chaos aliases count once");
    for (unsigned i = 38; i < 506; ++i) census_slot(i, kCdAliasBases[0], i + 1);
    CHECK(HeavyCanAdmitSeafSpawn(g_fake_game, 24, nullptr, &walkers, nullptr) && walkers == 504,
          "a full shuttle fits at 504 walkers including private enemies");
    census_slot(506, HeavyMurmur64A(kCdAliasNames[0]), 507);
    CHECK(!HeavyCanAdmitSeafSpawn(g_fake_game, 24, nullptr, &walkers, nullptr) && walkers == 505,
          "one more private bot consumes the last full shuttle margin");
    for (unsigned i = 507; i < 680; ++i) census_slot(i, kCdAliasBases[0], i + 1);
    census_slot(680, g_seaf_soldier_hashes[0], 681);
    const auto old_remove = g_test_remove_entity_override;
    g_test_remove_entity_override = [](void*, uint32_t id) { CHECK(id == 681, "only the SEAF soldier can be culled"); };
    CHECK(!HeavyCullExcessSeafOnGameThread(g_fake_game, 24), "679 walkers do not trigger emergency removal");
    census_slot(681, HeavyMurmur64A(kCdAliasNames[35]), 682);
    CHECK(HeavyCullExcessSeafOnGameThread(g_fake_game, 24) == 1, "an alias reaches the 680 emergency threshold");
    g_test_remove_entity_override = old_remove;
    g_mock_role = old_role;
    g_mock_state = old_state;
    HeavyClearInflightSeaf();
}

static void verify_shuttle_headroom()
{
    constexpr uint64_t enemy = 0x0002BA767DF856F3ULL, prop = 0x123456789abcdef0ULL;
    HeavyClearInflightSeaf();
    auto admit = [] { return HeavyCanAdmitSeafSpawn(g_fake_game, 24, nullptr, nullptr, nullptr); };
    for (unsigned walkers = 504; walkers <= 510; ++walkers) {
        for (unsigned i = 0; i < 2048; ++i)
            census_slot(i, i < walkers ? enemy : prop, i + 1);
        for (unsigned free = 1; free <= 263; ++free) {
            census_slot(2048 - free, 0, 0);
            if (free >= 255)
                CHECK(admit() == (walkers == 504 && free == 263), "book six walkers and seven entity slots");
        }
    }
    for (unsigned i = 498; i < 510; ++i) census_slot(i, prop, i + 1);
    for (unsigned i = 264; i <= 269; ++i) census_slot(2048 - i, 0, 0);
    const auto now = HeavyNowMs();
    HeavyRecordAdmittedSeafShuttle(now, 0);
    CHECK(!admit(), "269 free slots cannot cover two incoming hulls and twelve passengers");
    census_slot(2048 - 270, 0, 0);
    CHECK(admit(), "two complete flights leave exactly 256 free slots at 498 walkers");
    census_slot(498, enemy, 499);
    CHECK(!admit(), "499 walkers and twelve booked passengers would exceed 510");
    census_slot(498, prop, 499);
    CHECK(HeavyBindInflightShuttleEntity(9000, seaf::shuttle_resource, 1, now, 0, 0, nullptr, 0),
          "a spawn can bind the reservation before the census sees its hull");
    census_slot(2048 - 270, seaf::shuttle_resource, 9001);
    CHECK(!admit(), "an unrelated hull does not settle a booked slot");
    census_slot(2048 - 270, prop, 9000);
    CHECK(!admit(), "a reused ID cannot settle the hull slot");
    census_slot(2048 - 270, seaf::shuttle_resource, 9000);
    CHECK(admit(), "a bound hull present in the census costs no second descriptor");
    census_slot(2048 - 269, prop, 9002);
    CHECK(!admit(), "the six passengers remain booked after hull materialization");
    HeavyClearInflightSeaf();
}

static void verify_steering_admission()
{
    const auto saved_game = brain.cfg.game;
    const int saved_smart = g_smarter_seaf;
    brain.cfg.game = g_fake_game;
    g_smarter_seaf = 1;
    HeavyClearInflightSeaf();
    memset(g_factory_obj + CD_EM_DEFAULT_OFFSET, 0, 2048 * CD_EM_RECORD_STRIDE);
    for (unsigned i = 0; i < 58; ++i) census_slot(i, g_seaf_soldier_hashes[0], i + 1);
    CHECK(HeavyCanAdmitSeafSpawn(g_fake_game, 78, nullptr, nullptr, nullptr), "58 + 6 fits the steering table");
    HeavyRecordAdmittedSeafShuttle(HeavyNowMs(), 58);
    CHECK(!HeavyCanAdmitSeafSpawn(g_fake_game, 96, nullptr, nullptr, nullptr), "booked seats count against steering capacity");
    HeavyClearInflightSeaf();
    census_slot(58, g_seaf_soldier_hashes[0], 59);
    CHECK(!HeavyCanAdmitSeafSpawn(g_fake_game, 78, nullptr, nullptr, nullptr), "59 + 6 would exceed steering capacity");
    g_smarter_seaf = 0;
    CHECK(HeavyCanAdmitSeafSpawn(g_fake_game, 78, nullptr, nullptr, nullptr), "native AI retains the configured wave ceiling");
    g_smarter_seaf = saved_smart;
    brain.cfg.game = saved_game;
    HeavyClearInflightSeaf();
}

static unsigned support_constructors, late_support_fault, zero_results;
static bool empty_hull, uncertain_hull, full_queue;
static uint32_t* mock_squad_constructor(uint32_t* out, uint64_t type, void* creation)
{
    ++support_constructors;
    const auto& d = *seaf::deliveries.back();
    CHECK(creation == d.creation && type == seaf::shuttle_resource, "bundled constructor receives the cleared shuttle");
    const unsigned booked = support_constructors - zero_results;
    CHECK(g_inflight_shuttles[booked-1].remaining_troops == 6 &&
          !g_inflight_shuttles[booked].remaining_troops, "one reservation per flight before native re-entry");
    if (full_queue) CHECK(!heavy_seaf_squads_can_spawn(), "the constructing call still occupies its six custom seats");
    if (empty_hull) { ++zero_results; *out = 0; return out; }
    *out = 0x9000 + support_constructors;
    if (uncertain_hull) return out; // Nonzero ID, no verifiable descriptor.
    const seaf::Descriptor desc{type, *out, 10 + support_constructors, 21 + support_constructors, 1};
    auto* row = g_factory_obj + CD_EM_DEFAULT_OFFSET + support_constructors * sizeof desc;
    memcpy(row, &desc, sizeof desc);
    mock_map_put(mock_id_map, 128, *out, support_constructors);
    mock_map_put(g_net_map_buckets, 16, desc.network, support_constructors);
    mock_map_put(g_anchor_buckets, 256, *out, 0);
    memcpy(g_anchor_rows, d.target, 12);
    mock_map_put(g_passenger_buckets, 256, *out, 0);
    uintptr_t owner = (uintptr_t)row, list = (uintptr_t)g_factory_obj + 0x8000, roles = list + 8;
    memcpy((void*)list, &owner, 8);
    memcpy(g_passenger_mgr + 0x38, &list, 8);
    memcpy(g_passenger_mgr + 0x50, &roles, 8);
    const unsigned roster[] = {1, 6, 0, 1, 2, 3, 4, 5};
    memcpy((void*)roles, roster, sizeof roster);
    for (unsigned i = 0; i < 6; ++i) memcpy(g_factory_obj + 0x9000 + i*0x80, &d.roles[i], 4);
    return out;
}

static unsigned g_test_pkg_req_calls = 0u;
static unsigned g_test_pkg_rel_calls = 0u;
static unsigned g_test_pkg_double_frees = 0u;
struct MockSeafPkgEntry { uint64_t key; uint64_t ref; };
static MockSeafPkgEntry g_mock_seaf_pkg_entries[64];

static void mock_seaf_pkg_request(void* sys, const uint64_t* ids, uint32_t count)
{
    (void)sys;
    for (uint32_t c = 0u; c < count; ++c) {
        ++g_test_pkg_req_calls;
        uint64_t id = ids[c];
        int free_slot = -1;
        for (int i = 0; i < 64; ++i) {
            if (g_mock_seaf_pkg_entries[i].key == id) {
                ++g_mock_seaf_pkg_entries[i].ref;
                free_slot = -2;
                break;
            }
            if (free_slot == -1 && g_mock_seaf_pkg_entries[i].key == ~0ULL) free_slot = i;
        }
        if (free_slot >= 0) {
            g_mock_seaf_pkg_entries[free_slot].key = id;
            g_mock_seaf_pkg_entries[free_slot].ref = 1ULL;
        }
    }
}

static void mock_seaf_pkg_release(void* sys, const uint64_t* ids, uint32_t count)
{
    (void)sys;
    for (uint32_t c = 0u; c < count; ++c) {
        ++g_test_pkg_rel_calls;
        uint64_t id = ids[c];
        bool found = false;
        for (int i = 0; i < 64; ++i) {
            if (g_mock_seaf_pkg_entries[i].key == id) {
                found = true;
                if (g_mock_seaf_pkg_entries[i].ref == 0ULL) ++g_test_pkg_double_frees;
                else --g_mock_seaf_pkg_entries[i].ref;
                break;
            }
        }
        if (!found) ++g_test_pkg_double_frees;
    }
}

void* seaf::test_native(unsigned rva)
{
    if (rva == 0xFD9710u) return (void*)mock_squad_constructor;
    if (rva == seaf::package_request_rva) return (void*)mock_seaf_pkg_request;
    if (rva == seaf::package_release_rva) return (void*)mock_seaf_pkg_release;
    require(false, "unexpected native call in delivery fixture");
    return nullptr;
}

static void verify_support_beacons(HfApi& api)
{
    const auto saved = api;
    const auto old_state = g_mock_state, old_role = g_mock_role, old_mode = g_mock_mission_mode;
    g_mock_state = HF_STATE_MISSION;
    g_mock_role = HF_SESSION_HOST;
    seaf::game = g_fake_game;
    seaf::prepared = seaf::assets_ready = true;
    api.read_code = [](uintptr_t at, void* out, size_t n) {
        for (const auto& pin : seaf_pins) if (at == g_fake_game + pin.rva && n == strlen(pin.hex)/2) {
            for (size_t i = 0; i < n; ++i) sscanf(pin.hex + i*2, "%2hhx", (unsigned char*)out + i);
            return 0;
        }
        return 1;
    };
    api.read = [](uintptr_t at, void* out, size_t n) {
        const unsigned def[0x118/4] = {3257524892u,2,0,222864895u,1,0,4203048215u,2,0,2356301476u,1,0,
                                       0,0,0,0,0,0,0,0,0,0,0,0,SEAF_TAG};
        const auto base = g_fake_game + SEAF_DEF_RVA;
        if (at >= base && at + n <= base + sizeof def) { memcpy(out, (const uint8_t*)def + (at - base), n); return 0; }
        if (at == (uintptr_t)g_factory_obj + 15986472 && n == 0x8A0) {
            if (late_support_fault == 1) g_mock_fail_desc_read = 1;
            if (late_support_fault == 2) g_mock_role = HF_SESSION_JOINER;
        }
        if (at == g_fake_game + 0x21CB890 && n == 8) { uintptr_t p = (uintptr_t)g_factory_obj + 0x9000; memcpy(out, &p, n); return 0; }
        if (at == g_fake_game + 0x21CB898 && n == 4) { unsigned count = 6; memcpy(out, &count, n); return 0; }
        return mock_read(at, out, n);
    };
    auto reset = [] {
        init_mock_world();
        HeavyResetCallSession();
        HeavyClearInflightSeaf();
        bundled_squads_exit();
        seaf::Tick(g_mod, .016f, nullptr);
        support_constructors = late_support_fault = zero_results = 0;
        empty_hull = uncertain_hull = full_queue = false;
        g_settings_obj[CD_LG_DIFFICULTY_OFF] = 7;
        g_factory_obj[0xF3F828] = 1;
        memset(g_factory_obj + CD_EM_DEFAULT_OFFSET, 0xff, 24);
        mock_map_clear(mock_id_map, 128);
        const uintptr_t map = (uintptr_t)mock_id_map;
        const uint32_t meta[] = {128, UINT32_MAX, 1};
        memcpy(g_factory_obj + 0xF1AEB0, &map, 8);
        memcpy(g_factory_obj + 0xF1AEB8, meta, sizeof meta);
    };
    const float pad[3] = {300, 200, 15};
    auto beacon = [&](unsigned squad) {
        HfStratagemEvent e{};
        e.info.kind = HF_ON_STRATAGEM; e.info.size = sizeof e; e.info.update = squad + 1;
        e.type = g_support_types[squad] = 601 + squad;
        e.position[2] = 80;
        auto* manager = g_factory_obj + 0x13C0;
        const uintptr_t handles = (uintptr_t)g_factory_obj + 0x2000, identity = handles + 8;
        const uintptr_t elements = handles + 64, states = handles + 128;
        manager[52] = manager[56] = 1;
        memcpy(manager + 96, &handles, 8); memcpy(manager + 104, &states, 8); memcpy(manager + 120, &elements, 8);
        const seaf::Descriptor d{1, 99, 0, 0, 1};
        memcpy((void*)handles, &identity, 8); memcpy((void*)identity, &d, sizeof d);
        memcpy((void*)(elements + 12), &e.type, 4); memcpy((void*)(elements + 28), pad, 12);
        *(uint8_t*)(elements + 60) = 1;
        memcpy((void*)(states + 48), e.position, 12);
        OnCallIn(g_mod, &e.info, nullptr);
    };
    for (unsigned squad = 0; squad < 4; ++squad) {
        reset();
        seaf::live_troops.resize(18);
        beacon(squad);
        CHECK(seaf::pending_calls.empty() && !support_constructors &&
              strstr(g_mock_logs[(g_mock_log_count-1)%64], "custom squad limit"), "18 custom troops block every beacon");
        for (unsigned limit = 0; limit < 4; ++limit) {
            reset();
            beacon(squad);
            CHECK(seaf::pending_calls.size() == 1, "valid owned support beacon queues");
            if (limit == 0) for (unsigned i = 0; i < 510; ++i) census_slot(10+i, kCdAliasBases[0], 100+i);
            if (limit == 1) for (unsigned i = 0; i < 1848; ++i) census_slot(10+i, 0x123456789abcdef0ULL, 100+i);
            if (limit == 2) for (unsigned i = 0; i < 19; ++i) put_actor(10+i, 100+i, g_seaf_soldier_hashes[0], 100, 200, 15);
            if (limit == 3) g_settings_obj[CD_LG_DIFFICULTY_OFF] = 0;
            seaf::DispatchCalls();
            CHECK(!support_constructors && seaf::pending_calls.empty() && !g_inflight_shuttles[0].remaining_troops &&
                  strstr(g_mock_logs[(g_mock_log_count-1)%64], "population gate"), "recheck walking, entity, friendly and difficulty limits at dispatch");
        }
        reset();
        beacon(squad);
        g_mock_fail_desc_read = 1;
        seaf::DispatchCalls();
        g_mock_fail_desc_read = 0;
        CHECK(!support_constructors && !g_inflight_shuttles[0].remaining_troops &&
              seaf::pending_calls.size() == 1 && seaf::pending_calls.front().attempt == 1,
              "a site retry holds custom capacity without charging a flight");
        seaf::DispatchCalls();
        CHECK(support_constructors == 1 && seaf::jobs.size() == 1 && seaf::jobs.front().squad == squad &&
              !memcmp(g_inflight_shuttles[0].expected_anchor, pad, 12), "each cleared beacon delivers once at its landing point");
    }
    reset();
    for (unsigned i = 0; i < 4; ++i) beacon(i);
    CHECK(seaf::pending_calls.size() == 3, "only three six-seat calls can queue together");
    for (unsigned i = 0; i < 504; ++i) census_slot(10+i, kCdAliasBases[0], 100+i);
    full_queue = true;
    seaf::DispatchCalls();
    CHECK(support_constructors == 1 && seaf::pending_calls.empty() && !g_inflight_shuttles[1].remaining_troops,
          "the last six walking slots can be claimed only once");
    reset();
    for (unsigned i = 0; i < 4; ++i) beacon(i);
    full_queue = true;
    seaf::DispatchCalls();
    CHECK(support_constructors == 3 && seaf::jobs.size() == 3 && seaf::pending_calls.empty() &&
          HeavyReconcileInflightSeaf(HeavyNowMs(), 0) == 18, "three overlapping flights can fill all 18 seats exactly once");
    for (unsigned fault = 1; fault <= 2; ++fault) {
        reset();
        beacon(0);
        late_support_fault = fault;
        seaf::DispatchCalls();
        CHECK(!support_constructors && seaf::pending_calls.empty() && seaf::deliveries.empty() &&
              !g_inflight_shuttles[0].remaining_troops, "loss of census or authority after site clearance cancels the flight");
        g_mock_fail_desc_read = 0;
        g_mock_role = HF_SESSION_HOST;
    }
    reset();
    beacon(0);
    g_mock_role = HF_SESSION_JOINER;
    seaf::Tick(g_mod, .016f, nullptr);
    beacon(1);
    CHECK(seaf::pending_calls.empty() && !support_constructors && !g_inflight_shuttles[0].remaining_troops,
          "demotion retires pending deliveries and a joiner cannot replace them");
    g_mock_role = HF_SESSION_SOLO;
    reset();
    empty_hull = true;
    for (unsigned i = 0; i < 3; ++i) {
        beacon(i);
        seaf::DispatchCalls();
        CHECK(zero_results == i+1 && seaf::jobs.empty() && seaf::pending_calls.empty() && !seaf::unverified_troops &&
              HeavyReconcileInflightSeaf(HeavyNowMs(), 0) == 0, "zero means none made, with no custom seats or flight retained");
    }
    empty_hull = false;
    seaf::live_troops.resize(12);
    beacon(3);
    seaf::DispatchCalls();
    CHECK(support_constructors == 4 && seaf::jobs.size() == 1 && g_inflight_shuttles[0].remaining_troops == 6,
          "three zero results still leave room for the next six-seat flight");
    reset();
    beacon(0);
    seaf::DispatchCalls();
    const auto first = g_inflight_shuttles[0];
    empty_hull = true;
    beacon(1);
    seaf::DispatchCalls();
    CHECK(zero_results == 1 && !memcmp(&first, &g_inflight_shuttles[0], sizeof first) &&
          !g_inflight_shuttles[1].remaining_troops, "a zero result leaves the other flight at the same site intact");
    reset();
    const auto saved_rng = g_rng, saved_mode = g_mock_mission_mode;
    g_mock_mission_mode = 3;
    HeavyQueuedCall request{};
    request.started = HeavyNowMs();
    memcpy(request.beacon, pad, sizeof pad);
    HeavyBeginCall(request);
    CHECK(HeavyTryFollowup(request.started, g_fake_game, 1, 1) && seaf::pending_calls.size() == 1 &&
          g_inflight_shuttles[0].remaining_troops == 6 && !g_inflight_shuttles[1].remaining_troops,
          "the follow-up scheduler reserves one custom flight");
    empty_hull = true;
    seaf::DispatchCalls();
    CHECK(zero_results == 1 && !seaf::unverified_troops && !g_inflight_shuttles[0].remaining_troops,
          "a zero result releases the director's pre-booked flight");
    g_rng = saved_rng;
    g_mock_mission_mode = saved_mode;
    g_wave_sites = g_have_last_seaf_landing = 0;
    reset();
    const auto stale = HeavyRecordAdmittedSeafShuttle(HeavyNowMs(), 0, seaf::shuttle_resource, pad);
    CHECK(heavy_seaf_spawn_squad(0, pad, stale), "queue a delayed director flight");
    const auto later = g_inflight_shuttles[0].expires_ms;
    CHECK(HeavyReconcileInflightSeaf(later, 0) == 0, "the delayed flight's booking expires");
    const auto replacement = HeavyRecordAdmittedSeafShuttle(later, 0, seaf::shuttle_resource, pad);
    empty_hull = true;
    seaf::DispatchCalls();
    CHECK(zero_results == 1 && g_inflight_shuttles[0].reservation == replacement &&
          g_inflight_shuttles[0].remaining_troops == 6, "a delayed zero cannot cancel a reused reservation slot");
    reset();
    beacon(0);
    uncertain_hull = true;
    seaf::DispatchCalls();
    CHECK(support_constructors == 1 && seaf::jobs.empty() && seaf::unverified_troops == 6 &&
          g_inflight_shuttles[0].remaining_troops == 6,
          "an unverifiable nonzero ID retains the flight reservation");
    seaf::live_troops.resize(12);
    beacon(1);
    CHECK(seaf::pending_calls.empty(), "an unverified constructor cannot free six custom seats for another beacon");
    reset();
    seaf::live_troops.resize(12);
    CHECK(heavy_seaf_squads_can_spawn(), "retiring the mission clears the uncertain custom seats");
    const auto booked = HeavyRecordAdmittedSeafShuttle(HeavyNowMs(), 0, seaf::shuttle_resource, pad);
    CHECK(heavy_seaf_spawn_squad(0, pad, booked), "director queues a pre-booked custom flight");
    seaf::DispatchCalls();
    CHECK(support_constructors == 1 && !g_inflight_shuttles[1].remaining_troops, "director is never charged twice");
    beacon(1);
    CHECK(seaf::pending_calls.empty(), "an outstanding director job and living custom troops share the limit");
    reset();
    seaf::prepared = seaf::assets_ready = false;
    memset(g_support_types, 0, sizeof g_support_types);
    api = saved;
    g_mock_state = old_state;
    g_mock_role = old_role;
    g_mock_mission_mode = old_mode;
    init_mock_world();
}

static bool g_v29_null_director_on_ship = false;
static uintptr_t g_v29_fake_exe = 0x0000018000000000ULL;
static uint8_t g_v29_pkg_sys[32];
static unsigned g_v29_load_pkg_calls = 0u;
static uint64_t g_v29_exe_pkg_ids[8];
static uint8_t g_v29_exe_part_obj[32];
static uintptr_t g_v29_exe_part_arr[1];
static uint8_t g_v29_exe_pkg_objs[8][64];
static uintptr_t g_v29_exe_pkg_list[8];
static uint8_t g_v29_exe_res_mgr[256];
static uint8_t g_v29_exe_mgr[600];
static uint8_t g_v29_exe_root[1100];

static void verify_v29_coop_hardening(HfApi& api)
{
    const auto saved = api;
    const auto old_state = g_mock_state, old_role = g_mock_role, old_mode = g_mock_mission_mode;

    /* Set up mock pkg_sys (game + package_system_rva) & fake exe package residency list for the 4 uncatalogued packages */
    for (int i = 0; i < 64; ++i) {
        g_mock_seaf_pkg_entries[i].key = ~0ULL;
        g_mock_seaf_pkg_entries[i].ref = 0ULL;
    }
    memset(g_v29_pkg_sys, 0, sizeof g_v29_pkg_sys);
    uintptr_t entries_ptr = (uintptr_t)g_mock_seaf_pkg_entries;
    uint32_t pkg_cap = 64u;
    uint64_t empty_k = ~0ULL;
    memcpy(g_v29_pkg_sys + 0, &entries_ptr, 8);
    memcpy(g_v29_pkg_sys + 8, &pkg_cap, 4);
    memcpy(g_v29_pkg_sys + 16, &empty_k, 8);

    static const uint64_t kUncat[4] = {
        0x6EB59430A00A525Cull, 0x522BE23400CC6086ull,
        0x73CFBBF2E883AF96ull, 0xF230D2D2ADCC034Aull
    };
    memset(g_v29_exe_part_obj, 0, sizeof g_v29_exe_part_obj);
    uint32_t part_ready = 4u;
    memcpy(g_v29_exe_part_obj + 28, &part_ready, 4);
    g_v29_exe_part_arr[0] = (uintptr_t)g_v29_exe_part_obj;
    for (int i = 0; i < 4; ++i) {
        g_v29_exe_pkg_ids[i] = kUncat[i];
        memset(g_v29_exe_pkg_objs[i], 0, sizeof g_v29_exe_pkg_objs[i]);
        uint32_t one_part = 1u;
        uintptr_t parr = (uintptr_t)g_v29_exe_part_arr;
        memcpy(g_v29_exe_pkg_objs[i] + 16, &kUncat[i], 8);
        memcpy(g_v29_exe_pkg_objs[i] + 24, &one_part, 4);
        memcpy(g_v29_exe_pkg_objs[i] + 32, &parr, 8);
        g_v29_exe_pkg_list[i] = (uintptr_t)g_v29_exe_pkg_objs[i];
    }
    memset(g_v29_exe_res_mgr, 0, sizeof g_v29_exe_res_mgr);
    uint32_t exe_pkg_cnt = 4u;
    uintptr_t plist_ptr = (uintptr_t)g_v29_exe_pkg_list;
    memcpy(g_v29_exe_res_mgr + 128, &exe_pkg_cnt, 4);
    memcpy(g_v29_exe_res_mgr + 136, &plist_ptr, 8);
    memset(g_v29_exe_mgr, 0, sizeof g_v29_exe_mgr);
    uintptr_t rmgr_ptr = (uintptr_t)g_v29_exe_res_mgr;
    memcpy(g_v29_exe_mgr + 520, &rmgr_ptr, 8);
    memset(g_v29_exe_root, 0, sizeof g_v29_exe_root);
    uintptr_t emgr_ptr = (uintptr_t)g_v29_exe_mgr;
    memcpy(g_v29_exe_root + 1024, &emgr_ptr, 8);

    api.module_base = [](const char* name, size_t* sz) -> uintptr_t {
        if (name && strcmp(name, "helldivers2.exe") == 0) {
            if (sz) *sz = 0x3000000u;
            return g_v29_fake_exe;
        }
        if (sz) *sz = 0x4000000u;
        return g_fake_game;
    };
    api.load_package = [](HfMod*, uint64_t) -> int {
        ++g_v29_load_pkg_calls;
        return HF_PACKAGE_RESIDENT;
    };
    api.read_code = [](uintptr_t at, void* out, size_t n) -> int {
        for (const auto& pin : seaf_pins) {
            if (at == g_fake_game + pin.rva && n == strlen(pin.hex) / 2u) {
                for (size_t i = 0; i < n; ++i) sscanf(pin.hex + i * 2u, "%2hhx", (unsigned char*)out + i);
                return 0;
            }
        }
        if (at == g_fake_game + seaf::package_request_rva && n == strlen(seaf::package_request_proof) / 2u) {
            for (size_t i = 0; i < n; ++i) sscanf(seaf::package_request_proof + i * 2u, "%2hhx", (unsigned char*)out + i);
            return 0;
        }
        if (at == g_fake_game + seaf::package_release_rva && n == strlen(seaf::package_release_proof) / 2u) {
            for (size_t i = 0; i < n; ++i) sscanf(seaf::package_release_proof + i * 2u, "%2hhx", (unsigned char*)out + i);
            return 0;
        }
        return 1;
    };
    api.read = [](uintptr_t at, void* out, size_t n) -> int {
        if (g_v29_null_director_on_ship && at == g_fake_game + DIRECTOR_RVA && n == 8u) {
            uintptr_t zero = 0u;
            memcpy(out, &zero, 8u);
            return 0;
        }
        if (at == g_fake_game + seaf::package_system_rva && n == 8u) {
            uintptr_t sys = (uintptr_t)g_v29_pkg_sys;
            memcpy(out, &sys, 8u);
            return 0;
        }
        if (at == g_v29_fake_exe + 27329032u && n == 8u) {
            uintptr_t root = (uintptr_t)g_v29_exe_root;
            memcpy(out, &root, 8u);
            return 0;
        }
        if (at == g_fake_game + 58504704u + 116u * 8u && n == 8u) {
            uintptr_t row = (uintptr_t)g_strat_def_116;
            memcpy(out, &row, 8u);
            return 0;
        }
        const unsigned def[0x118 / 4] = {3257524892u,2,0,222864895u,1,0,4203048215u,2,0,2356301476u,1,0,
                                         0,0,0,0,0,0,0,0,0,0,0,0,SEAF_TAG};
        const auto base = g_fake_game + SEAF_DEF_RVA;
        if (at >= base && at + n <= base + sizeof def) {
            memcpy(out, (const uint8_t*)def + (at - base), n);
            return 0;
        }
        if (at == g_fake_game + 0x21CB890u && n == 8u) {
            uintptr_t p = (uintptr_t)g_factory_obj + 0x9000u;
            memcpy(out, &p, n);
            return 0;
        }
        if (at == g_fake_game + 0x21CB898u && n == 4u) {
            unsigned count = 6u;
            memcpy(out, &count, n);
            return 0;
        }
        if (at >= 0x10000u && (
            (at >= (uintptr_t)g_v29_pkg_sys && at + n <= (uintptr_t)g_v29_pkg_sys + sizeof g_v29_pkg_sys) ||
            (at >= (uintptr_t)g_mock_seaf_pkg_entries && at + n <= (uintptr_t)g_mock_seaf_pkg_entries + sizeof g_mock_seaf_pkg_entries) ||
            (at >= (uintptr_t)g_v29_exe_root && at + n <= (uintptr_t)g_v29_exe_root + sizeof g_v29_exe_root) ||
            (at >= (uintptr_t)g_v29_exe_mgr && at + n <= (uintptr_t)g_v29_exe_mgr + sizeof g_v29_exe_mgr) ||
            (at >= (uintptr_t)g_v29_exe_res_mgr && at + n <= (uintptr_t)g_v29_exe_res_mgr + sizeof g_v29_exe_res_mgr) ||
            (at >= (uintptr_t)g_v29_exe_pkg_list && at + n <= (uintptr_t)g_v29_exe_pkg_list + sizeof g_v29_exe_pkg_list) ||
            (at >= (uintptr_t)g_v29_exe_pkg_objs && at + n <= (uintptr_t)g_v29_exe_pkg_objs + sizeof g_v29_exe_pkg_objs) ||
            (at >= (uintptr_t)g_v29_exe_part_arr && at + n <= (uintptr_t)g_v29_exe_part_arr + sizeof g_v29_exe_part_arr) ||
            (at >= (uintptr_t)g_v29_exe_part_obj && at + n <= (uintptr_t)g_v29_exe_part_obj + sizeof g_v29_exe_part_obj))) {
            memcpy(out, (const void*)at, n);
            return 0;
        }
        return mock_read(at, out, n);
    };

    /* ---- 1. H4 & H7.3(B): Joiner skips HF_STATE_SHIP package warmup; Host warms on HF_STATE_SHIP with NULL director
     *         ([game.dll+0x3326D10] == 0) without latching failed=true; and RefcountedPackageRelease (0x12FE4E0)
     *         symmetrically releases held_packages on teardown without double-freeing! ---- */
    init_mock_world();
    seaf::api = &api;
    seaf::mod = g_mod;
    seaf::game = g_fake_game;
    seaf::held_packages.clear();
    seaf::failed = false;
    seaf::prepared = true;
    seaf::assets_ready = false;
    seaf::asset_wait = 0.0f;
    seaf::asset_elapsed = 0.0f;
    seaf::patrol_package = kUncat[0];
    g_v29_load_pkg_calls = 0u;
    g_test_pkg_req_calls = g_test_pkg_rel_calls = g_test_pkg_double_frees = 0u;
    g_v29_null_director_on_ship = true;

    /* Joiner on HF_STATE_SHIP -> zero package requests! */
    g_mock_state = HF_STATE_SHIP;
    g_mock_role = HF_SESSION_JOINER;
    seaf::Tick(g_mod, 0.6f, nullptr);
    CHECK(g_v29_load_pkg_calls == 0u && g_test_pkg_req_calls == 0u && !seaf::assets_ready && !seaf::failed,
          "H4: non-host joiner skips HF_STATE_SHIP squad package warmup burst");

    /* Host on HF_STATE_SHIP with NULL [game.dll+0x3326D10] -> warms all packages cleanly without null-director brick! */
    g_mock_role = HF_SESSION_HOST;
    seaf::Tick(g_mod, 0.6f, nullptr);
    CHECK(seaf::assets_ready && !seaf::failed && g_test_pkg_req_calls == 4u && seaf::held_packages.size() == 4u,
          "H4: HF_STATE_SHIP host warmup succeeds with null AI director without latching failed=true");
    g_v29_null_director_on_ship = false;

    /* Simulate 1 shared external ref (ref == 2) on kUncat[0] and 1 engine-evicted entry (ref == 0) on kUncat[1],
     * AND spawn the real background Worker thread with g_worker_stop_event to verify hellforge_mod_unload wakes and
     * confirms Worker thread termination BEFORE tearing down shared state (and refuses teardown on join timeout)! */
    for (int i = 0; i < 64; ++i) {
        if (g_mock_seaf_pkg_entries[i].key == kUncat[0]) g_mock_seaf_pkg_entries[i].ref = 2ULL;
        if (g_mock_seaf_pkg_entries[i].key == kUncat[1]) g_mock_seaf_pkg_entries[i].ref = 0ULL;
    }
    {
        /* 1) Timeout followed by successful retry WITHOUT resetting g_worker_stop or g_unload_packages_released:
         *    - First attempt times out (returns 1, preserves g_worker_thread, keeps held_packages intact).
         *    - Once the blocked worker unblocks, the retry returns 0, closes g_worker_thread, AND still releases held_packages! */
        HANDLE gate_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
        HANDLE stuck_worker = CreateThread(NULL, 0, [](LPVOID ev) -> DWORD {
            WaitForSingleObject((HANDLE)ev, 5000u);
            return 0;
        }, gate_ev, 0, NULL);
        InterlockedExchange(&g_worker_stop, 0);
        InterlockedExchange(&g_unload_packages_released, 0);
        InterlockedExchangePointer(&g_worker_thread, stuck_worker);
        g_worker_unload_wait_ms = 20u;
        CHECK(hellforge_mod_unload(&api, g_mod, HF_UNLOAD_REPLACE) == 1 &&
              WorkerStopped() &&
              g_unload_packages_released == 0 &&
              g_test_pkg_rel_calls == 0u &&
              !seaf::held_packages.empty() && seaf::assets_ready &&
              g_worker_thread == stuck_worker,
              "hellforge_mod_unload refuses to tear down shared state if background worker has not exited");

        /* Unblock stuck_worker and retry unload directly with g_worker_stop STILL set from the timed-out attempt: */
        g_worker_unload_wait_ms = 10000u;
        SetEvent(gate_ev);
        CHECK(hellforge_mod_unload(&api, g_mod, HF_UNLOAD_REPLACE) == 0 &&
              g_worker_thread == NULL &&
              g_unload_packages_released == 1,
              "hellforge_mod_unload retry after prior timeout joins worker and completes teardown");
        CloseHandle(gate_ev);
    }
    CHECK(g_test_pkg_rel_calls == 3u && g_test_pkg_double_frees == 0u &&
          seaf::held_packages.empty() && !seaf::assets_ready,
          "H7.3(B): RefcountedPackageRelease (0x12FE4E0) releases only ref>=1 held_packages on post-timeout unload retry with zero double-frees");
    /* An extra idempotent unload call must NOT re-release packages: */
    CHECK(hellforge_mod_unload(&api, g_mod, HF_UNLOAD_REPLACE) == 0 &&
          g_test_pkg_rel_calls == 3u && g_test_pkg_double_frees == 0u,
          "idempotent repeated hellforge_mod_unload after completed teardown does not re-release packages");
    for (int i = 0; i < 64; ++i) {
        if (g_mock_seaf_pkg_entries[i].key == kUncat[0]) {
            CHECK(g_mock_seaf_pkg_entries[i].ref == 1ULL, "H7.3(B): externally shared package decrements 2 -> 1");
        } else if (g_mock_seaf_pkg_entries[i].key != ~0ULL) {
            CHECK(g_mock_seaf_pkg_entries[i].ref == 0ULL, "H7.3(B): exclusive held packages decrement to 0");
        }
    }

    /* 2) Real Worker thread sleeping inside SleepWorkerMs(5000): wake via g_worker_stop_event + join before teardown! */
    {
        InterlockedExchange(&g_worker_stop, 0);
        InterlockedExchange(&g_unload_packages_released, 0);
        HANDLE stop_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
        InterlockedExchangePointer(&g_worker_stop_event, stop_ev);
        HANDLE live_worker = CreateThread(NULL, 0, Worker, NULL, 0, NULL);
        CHECK(live_worker != NULL, "spawned real Heavy SEAF Worker thread for unload join test");
        InterlockedExchangePointer(&g_worker_thread, live_worker);
        Sleep(15); /* let Worker enter SleepWorkerMs(5000) wait */
        CHECK(hellforge_mod_unload(&api, g_mod, HF_UNLOAD_REPLACE) == 0 &&
              g_worker_thread == NULL && g_worker_stop_event == NULL &&
              g_unload_packages_released == 1,
              "hellforge_mod_unload wakes and joins live Worker thread before tearing down shared state");
    }
    /* Restore active worker & delivery state for subsequent tests */
    InterlockedExchange(&g_worker_stop, 0);
    InterlockedExchange(&g_unload_packages_released, 0);
    seaf::deliveries_retired = false;
    seaf::squad_buffers_retired = false;
    seaf::assets_ready = true;

    /* ---- 2. H5: Bounded UnverifiedShuttle ownership & 25.0s gone-reclamation (no permanent 18-troop brick!) ---- */
    g_mock_state = HF_STATE_MISSION;
    g_mock_role = HF_SESSION_HOST;
    g_mock_mission_mode = 3u;
    init_mock_world();
    g_strat_payload_buf[0] = seaf::cargo_resource;
    g_strat_payload_buf[1] = seaf::shuttle_resource;
    HeavyResetCallSession();
    HeavyClearInflightSeaf();
    bundled_squads_exit();
    seaf::Tick(g_mod, 0.016f, nullptr);
    seaf::prepared = seaf::assets_ready = true;
    g_settings_obj[CD_LG_DIFFICULTY_OFF] = 7u;
    g_factory_obj[0xF3F828] = 1u;
    memset(g_factory_obj + CD_EM_DEFAULT_OFFSET, 0xff, 24u);
    mock_map_clear(mock_id_map, 128u);
    {
        const uintptr_t map = (uintptr_t)mock_id_map;
        const uint32_t meta[] = {128u, UINT32_MAX, 1u};
        memcpy(g_factory_obj + 0xF1AEB0, &map, 8);
        memcpy(g_factory_obj + 0xF1AEB8, meta, sizeof meta);
    }
    support_constructors = late_support_fault = zero_results = 0u;
    empty_hull = full_queue = false;
    uncertain_hull = true;
    uint32_t unv_ids[3] = {0u, 0u, 0u};
    for (unsigned s = 0; s < 3u; ++s) {
        const float h5_pad[3] = {300.0f + (float)s * 80.0f, 200.0f, 15.0f};
        CHECK(heavy_seaf_spawn_squad(s + 1u, h5_pad, 0ULL) == 1, "queue custom squad before throw");
        seaf::DispatchCalls();
        CHECK(seaf::unverified_shuttles.size() == s + 1u, "post-spawn throw records UnverifiedShuttle");
        unv_ids[s] = seaf::unverified_shuttles.back().shuttle_id;
        CHECK(unv_ids[s] != 0u && heavy_seaf_squad_owned(unv_ids[s]) == 1,
              "H5: unverified shuttle is owned by heavy_seaf_squad_owned so squad_pool never double-equips it");
        /* Materialize hull descriptor in EntityManager (simulating throw after descriptor creation, while shuttle is still flying) */
        const seaf::Descriptor hdesc{seaf::shuttle_resource, unv_ids[s], 10u + s, 21u + s, 1u};
        memcpy(g_factory_obj + CD_EM_DEFAULT_OFFSET + (10u + s) * sizeof hdesc, &hdesc, sizeof hdesc);
        mock_map_put(mock_id_map, 128u, unv_ids[s], 10u + s);
    }
    uncertain_hull = false;
    CHECK(seaf::unverified_troops == 18u && !heavy_seaf_squads_can_spawn(),
          "H5: 3 in-flight unverified shuttles temporarily hold all 18 seats");
    /* Advance 26s while shuttle descriptors are STILL present in EntityManager -> not yet gone, stays reserved! */
    for (int f = 0; f < 26; ++f) seaf::Tick(g_mod, 1.0f, nullptr);
    CHECK(seaf::unverified_troops == 18u && !heavy_seaf_squads_can_spawn(),
          "H5: live unverified shuttles retain seats until presence == gone");
    /* Despawn the 3 shuttles from EntityManager (presence == gone) -> next Tick (>= 25s) reclaims all 18 seats! */
    mock_map_clear(mock_id_map, 128u);
    memset(g_factory_obj + CD_EM_DEFAULT_OFFSET + 10u * sizeof(seaf::Descriptor), 0xff, 3u * sizeof(seaf::Descriptor));
    seaf::Tick(g_mod, 0.5f, nullptr);
    CHECK(seaf::unverified_shuttles.empty() && seaf::unverified_troops == 0u && seaf::deliveries.empty() &&
          !heavy_seaf_squad_owned(unv_ids[0]) && heavy_seaf_squads_can_spawn(),
          "H5: despawned unverified shuttles reclaim all 18 seats and orphaned deliveries after 25s in same mission");

    /* ---- 3. H6.2: Pause background Worker VirtualQuery sweeps in HF_STATE_PREPARE_SHIP & once resolved ---- */
    {
        EnterCriticalSection(&g_lock);
        const int saved_rescan = g_rescan, saved_rcnt = g_range_count, saved_sq = g_squad;
        const uintptr_t saved_tpl = g_tpl;
        g_rescan = 1;
        g_range_count = 0;
        g_tpl = 0u;
        g_squad = 0;
        LeaveCriticalSection(&g_lock);

        g_test_worker_table_scans = g_test_worker_template_scans = 0u;
        int w_misses = 0;
        g_mock_state = HF_STATE_PREPARE_SHIP;
        CHECK(HeavyWorkerStepOnce(&w_misses) == 0 &&
              g_test_worker_table_scans == 0u && g_test_worker_template_scans == 0u,
              "H6.2: Worker pauses VirtualQuery sweeps during HF_STATE_PREPARE_SHIP");

        EnterCriticalSection(&g_lock);
        g_rescan = 0;
        g_range_count = 1;
        g_tpl = (uintptr_t)g_seaf_template;
        g_squad = 1;
        LeaveCriticalSection(&g_lock);
        g_mock_state = HF_STATE_SHIP;
        CHECK(HeavyWorkerStepOnce(&w_misses) == 1 &&
              g_test_worker_table_scans == 0u && g_test_worker_template_scans == 0u,
              "H6.2: Worker skips VirtualQuery sweeps on HF_STATE_SHIP once g_range_count > 0 && g_tpl != 0");

        EnterCriticalSection(&g_lock);
        g_rescan = saved_rescan;
        g_range_count = saved_rcnt;
        g_tpl = saved_tpl;
        g_squad = saved_sq;
        LeaveCriticalSection(&g_lock);
    }

    /* ---- 4. H7.3(A): Per-shuttle PassengerComponent (0x3326CC0) unload & hull-despawn reconciliation ---- */
    {
        init_mock_world();
        HeavyClearInflightSeaf();
        const ULONGLONG t0 = 50000ULL;
        const uint32_t bound_eid = 0x7701u;
        /* Book 1 bound shuttle (0x7701) + 1 unbound shuttle while 10 SEAF soldiers are alive on the ground */
        HeavyRecordAdmittedSeafShuttle(t0, 10, seaf::shuttle_resource);
        CHECK(HeavyBindInflightShuttleEntity(bound_eid, seaf::shuttle_resource, 1, t0, 0, 0, nullptr, 0) == 1,
              "bind shuttle 0x7701");
        HeavyRecordAdmittedSeafShuttle(t0, 10, seaf::shuttle_resource);

        /* Populate PassengerComponent (0x3326CC0) & RideManager (0x3326A88) with 6 seated troopers on 0x7701 */
        mock_map_clear(g_passenger_buckets, 256u);
        mock_map_clear(g_ride_buckets, 256u);
        memset(g_passenger_rows, 0, sizeof g_passenger_rows);
        memset(g_ride_rows, 0, sizeof g_ride_rows);
        uintptr_t ptable = (uintptr_t)g_passenger_buckets, pseats = (uintptr_t)g_passenger_rows, pnull = 0u;
        uint32_t pmeta[3] = {256u, UINT32_MAX, 1u};
        memcpy(g_passenger_mgr + 0x20, &ptable, 8);
        memcpy(g_passenger_mgr + 0x28, pmeta, 12);
        memcpy(g_passenger_mgr + 0x38, &pnull, 8);
        memcpy(g_passenger_mgr + 0x48, &pseats, 8);
        mock_map_put(g_passenger_buckets, 256u, bound_eid, 0u);

        uintptr_t rtable = (uintptr_t)g_ride_buckets, rrows = (uintptr_t)g_ride_rows;
        uint32_t rmeta[3] = {256u, UINT32_MAX, 1u};
        memcpy(g_ride_mgr + 0x18, &rtable, 8);
        memcpy(g_ride_mgr + 0x20, rmeta, 12);
        memcpy(g_ride_mgr + 0x30, &pnull, 8);
        memcpy(g_ride_mgr + 0x38, &rrows, 8);
        for (unsigned k = 0; k < 6u; ++k) {
            uint32_t peid = 0x8800u + k;
            uint32_t mounted_ride = 1u;
            memcpy(g_passenger_rows + 0x280u + k * 4u, &peid, 4);
            mock_map_put(g_ride_buckets, 256u, peid, k);
            memcpy(g_ride_rows + k * 8u, &mounted_ride, 4);
        }

        /* While all 6 troopers are still seated on 0x7701 -> both flights stay booked (12 troops) */
        CHECK(HeavyReconcileInflightSeaf(t0 + 100ULL, 10, g_fake_game, 1, 1u) == 12 &&
              (g_inflight_seated_seen_mask & 1u) != 0u,
              "H7.3(A): seated troopers keep bound shuttle reservation active");

        /* Now all 6 troopers unload from 0x7701 (ride_val -> 0x7FFF) WHILE 3 existing troopers die (10 + 6 - 3 = 13, net +3)! */
        for (unsigned k = 0; k < 6u; ++k) {
            uint32_t unmounted = 0x7FFFu;
            memcpy(g_ride_rows + k * 8u, &unmounted, 4);
        }
        int rem_after_unload = HeavyReconcileInflightSeaf(t0 + 350ULL, 13, g_fake_game, 1, 1u);
        CHECK(g_inflight_shuttles[0].remaining_troops == 0 && g_inflight_shuttles[1].remaining_troops == 6 &&
              rem_after_unload == 6,
              "H7.3(A): bound shuttle releases all 6 seats on PassengerComponent unload despite concurrent deaths, preserving unbound flight");

        /* Also verify bound hull despawn (present_hulls 1 -> 0 after hull_seen_in_census) releases immediately */
        HeavyClearInflightSeaf();
        HeavyRecordAdmittedSeafShuttle(t0 + 500ULL, 13, seaf::shuttle_resource);
        CHECK(HeavyBindInflightShuttleEntity(0x7702u, seaf::shuttle_resource, 1, t0 + 500ULL, 0, 0, nullptr, 0) == 1,
              "bind shuttle 0x7702");
        CHECK(HeavyReconcileInflightSeaf(t0 + 600ULL, 13, g_fake_game, 1, 1u) == 6 &&
              (g_inflight_hull_seen_mask & 1u) != 0u,
              "shuttle 0x7702 observed in census");
        CHECK(HeavyReconcileInflightSeaf(t0 + 700ULL, 13, g_fake_game, 1, 0u) == 0 &&
              g_inflight_shuttles[0].remaining_troops == 0,
              "H7.3(A): bound shuttle despawning from EntityManager immediately releases its 6-seat reservation");
        HeavyClearInflightSeaf();
    }

    api = saved;
    g_mock_state = old_state;
    g_mock_role = old_role;
    g_mock_mission_mode = old_mode;
    init_mock_world();
}
static bool cliff, clear_remote, self_hit;
static uint32_t mock_density_ray(uint32_t query, const float* eye, const float* dir, float length,
                                 uint32_t filter, void* out, uint32_t capacity)
{
    CHECK(query == 0x80000004u && !filter && capacity == 1, "closest damage LOS query");
    float* hit = (float*)out;
    if (dir[2] == -1) {
        hit[0] = eye[0]; hit[1] = eye[1];
        hit[2] = cliff && eye[2] < 60.f ? -25.f : -15.f;
    } else {
        if (clear_remote && eye[1] > 210) return 0;
        for (unsigned i = 0; i < 3; ++i) hit[i] = eye[i] + dir[i] * (self_hit ? 1.f : length/2);
    }
    return 1;
}

static void verify_mesa_and_recycling(HfMod* fake_mod)
{
    g_mock_role = HF_SESSION_HOST;
    g_mock_player_life = 3;
    g_mock_state = HF_STATE_MISSION;
    g_mock_avatar_hp = 100;
    g_mock_mission_mode = 3;
    init_mock_world();
    g_settings_obj[CD_LG_DIFFICULTY_OFF] = 12;
    test_ray = mock_density_ray;
    const unsigned calls = g_activate_calls;
    for (auto excluded : {HEAVY_RES_EXTRACTION_PELICAN, HEAVY_RES_VEHICLE_TRANSPORT, HEAVY_RES_PELICAN_TURRET}) {
        test_site_reset(0);
        g_strat_payload_buf[1] = excluded;
        CHECK(TimedCallSeaf(g_fake_game, 0, 116, nullptr) == 2 && g_activate_calls == calls &&
              !g_wave_sites && !g_have_last_seaf_landing, "mismatched 116 hull gets no dispatch or reservation");
    }
    g_strat_payload_buf[1] = HEAVY_LAAT_RES_STRAT116;
    test_site_reset(165);
    test_probe_us = 7;
    CHECK(TimedCallSeaf(g_fake_game, 0, 116, nullptr) == HEAVY_SITE_DEFER &&
          test_landing_n == 165 && g_wave_plan.Outer() && g_wave_plan.limit == 197 &&
          g_activate_calls == calls, "165 genuine misses defer a finite player-centred pass");
    CHECK(TimedCallSeaf(g_fake_game, 0, 116, nullptr) == 0 && g_activate_calls == calls+1 &&
          g_last_site_sample.outer == 1 && g_last_seaf_landing[2] == -15.f,
          "flat outer site 30 m below the original probe plane dispatches one shuttle");
    const float x = g_last_seaf_landing[0]-100, y = g_last_seaf_landing[1]-200;
    CHECK(x*x+y*y >= 45*45 && x*x+y*y <= 115*115, "actual touchdown in player annulus");

    for (int blocked = 0; blocked < 5; ++blocked) {
        init_mock_world();
        g_settings_obj[CD_LG_DIFFICULTY_OFF] = 12;
        test_site_reset(165);
        test_probe_us = 500;
        int rc = HEAVY_SITE_DEFER;
        for (unsigned turn=0; turn<50 && rc==HEAVY_SITE_DEFER && !g_wave_plan.Outer(); ++turn)
            rc = TimedCallSeaf(g_fake_game, 0, 116, nullptr);
        CHECK(rc == HEAVY_SITE_DEFER && g_wave_plan.Outer() && test_landing_n == 165,
              "165 misses accumulated across separately budgeted turns");
        float point[3] = {100+x,200+y,-15};
        cliff = blocked == 0;
        if (blocked == 1) put_actor(7,0x706,HF_ENTITY_FX12_SHIELD_GENERATOR_RELAY,100+x,200+y+14,-15);
        if (blocked == 2) put_actor(7,0x706,0x2b11c9e4980ec479ULL,100+x,200+y+27.9f,10);
        if (blocked == 3) {
            point[0] = 215.1f; point[1] = 200;
            test_manual_site = point;
        }
        if (blocked == 4) {
            CHECK(TimedCallSeaf(g_fake_game, 0, 116, nullptr, nullptr, true) == HEAVY_SITE_RECHECK,
                  "a survey cannot dispatch an outer hit");
            put_actor(7,0x706,HF_ENTITY_FX12_SHIELD_GENERATOR_RELAY,100+x,200+y,-15);
            test_landing_success = 166;
        }
        for (int turn = 0; turn < 10 && rc == HEAVY_SITE_DEFER; ++turn)
            rc = TimedCallSeaf(g_fake_game, 0, 116, nullptr);
        CHECK(rc == 3 && test_landing_n == (blocked==4 ? 198u : 197u) && g_activate_calls == calls+1,
              "cliff, dome, equipment, displaced site and late relay cannot pass outer validation");
        test_manual_site = nullptr;
        cliff = false;
    }
    init_mock_world();
    g_settings_obj[CD_LG_DIFFICULTY_OFF] = 12;
    test_site_reset(-2); test_probe_us = 7;
    CHECK(TimedCallSeaf(g_fake_game, 0, 116, nullptr) == 3 && test_landing_n == 165,
          "rejected primary terrain is not a 165/165 miss");
    test_query_hash = 0;
    test_site_reset(-1); test_probe_us = 7;
    CHECK(TimedCallSeaf(g_fake_game, 0, 116, nullptr) == 3 && test_landing_n == 165,
          "unknown physics query cannot authorize a fallback");
    test_query_hash = 0x2315515D;
    g_test_site_clock_us = 0;
    g_test_search_override = mock_search_site;

    static unsigned removed;
    static uint32_t last_id;
    g_test_remove_entity_override = [](void*,uint32_t id) {
        ++removed;
        last_id = id;
        CHECK(id >= 0x7000 && id < 0x7006, "only a distant soldier is retired");
        if (id >= 0x7000 && id < 0x7006)
            memset(g_factory_obj + 0xF32F18 + (10+id-0x7000)*24,0,24);
    };
    auto populate = [](unsigned count) {
        HeavyClearInflightSeaf();
        init_mock_world();
        removed = last_id = 0;
        for (unsigned i = 0; i < count; ++i)
            put_actor(10+i, 0x7000+i, g_seaf_soldier_hashes[0], i<6 ? 400.f : 120.f, 200, 15);
        put_actor(6,0x600,steer::avatar_type,100,250,15,0);
        mock_map_put(g_net_map_buckets,16,0,6);
        uint32_t life = 3, net = 0;
        memcpy(g_players_obj+0x2E0+3*0x38,&life,4);
        memcpy(g_players_obj+0x3A8+3*0x20,&net,4);
    };
    auto run = [](unsigned first, unsigned end) {
        for (unsigned i=first; i<end; ++i) {
            g_test_now_ms_override = 1000000ULL + i*250;
            int n = HeavyCullExcessSeafOnGameThread(g_fake_game,78,true);
            CHECK(n >= 0 && n <= 1, "one retirement per director turn");
        }
    };
    populate(78);
    run(0,100);
    CHECK(!removed && !HeavyCanAdmitSeafSpawn(g_fake_game,78,nullptr,nullptr,nullptr),
          "24.75 seconds of cover cannot free a seat");
    run(100,140);
    fprintf(stderr, "SEAF44 starting=78 retired=%u last=%x\n", removed, last_id);
    CHECK(removed == 6 && HeavyCanAdmitSeafSpawn(g_fake_game,78,nullptr,nullptr,nullptr),
          "full field recovers a complete six-seat wave through actual removals");
    const auto saved_game = brain.cfg.game;
    const int saved_smart = g_smarter_seaf;
    brain.cfg.game = g_fake_game;
    g_smarter_seaf = 1;
    populate(60);
    run(0,100);
    int living = 0;
    CHECK(!removed && !HeavyCanAdmitSeafSpawn(g_fake_game,78,&living,nullptr,nullptr) && living == 60,
          "60 soldiers fill the steering budget until the cover window completes");
    for (unsigned i=100; i<120 && living>58; ++i) {
        run(i,i+1);
        const int admit = HeavyCanAdmitSeafSpawn(g_fake_game,78,&living,nullptr,nullptr);
        CHECK(admit == (living == 58), "a six-seat flight resumes only when it fits");
    }
    CHECK(removed == 2 && living == 58 && HeavyCanAdmitSeafSpawn(g_fake_game,78,nullptr,nullptr,nullptr),
          "Smarter Allies recovers from 60 to 58 and admits a full shuttle");
    populate(65);
    CHECK(!HeavyCullExcessSeafOnGameThread(g_fake_game,78) && !removed,
          "steering limits never lower the hard overflow ceiling");
    g_smarter_seaf = saved_smart;
    brain.cfg.game = saved_game;
    populate(71);
    run(0,110);
    CHECK(!removed,"do not retire below ceiling minus six");
    populate(72);
    run(0,110);
    CHECK(removed==1,"retire once at ceiling minus six");
    populate(78);
    clear_remote = true;
    run(0,115);
    CHECK(!removed, "one living remote with LOS prevents removal");
    clear_remote = false;
    run(115,185);
    self_hit = true;
    run(185,195);
    self_hit = false;
    run(195,235);
    CHECK(!removed, "self intersections reset the timer");
    put_actor(6,0x600,steer::avatar_type,180,200,15,0);
    run(235,350);
    CHECK(!removed, "220 metres from the remote is protected");
    put_actor(6,0x600,steer::avatar_type,100,250,15,0);
    run(350,430);
    test_query_hash = 0;
    run(430,431);
    test_query_hash = 0x2315515D;
    run(431,500);
    run(600,660);
    CHECK(!removed,"an unreadable query or an observation gap discards old cover");
    HeavyClearInflightSeaf();
    run(660,715);
    CHECK(!removed,"a fresh mission cannot inherit eligibility");
    populate(78);
    memset(g_ride_mgr + 0x18, 0, 8);
    run(0,115);
    CHECK(!removed,"an unreadable ride map never proves a soldier is on foot");
    populate(78);
    for (unsigned i=0;i<6;i++) {
        if (i<3) mock_map_put(g_ride_buckets,256,0x7000+i,i); // zero is an occupied seat
        else g_health_rows[(10+i)*0x1B8 + 0x19C]=2;
    }
    run(0,115);
    CHECK(!removed,"mounted and dying soldiers are ineligible");
    populate(78);
    run(0,80);
    for (unsigned i=0;i<6;i++)
        put_actor(10+i,0x00700000+i,g_seaf_soldier_hashes[0],400,200,15);
    run(80,140);
    CHECK(!removed,"a replacement soldier at the same slot cannot inherit the old timer");
    /* Urgent cull on the first active mission frame retains confirmed difficulty across director init. */
    ++g_wave_epoch;
    g_settings_obj[CD_LG_DIFFICULTY_OFF] = 12;
    InterlockedExchange(&g_seaf_cull_urgent, 1);
    Tick(fake_mod, 0.05f, NULL);
    CHECK(InterlockedCompareExchange(&g_last_confirmed_mission_diff, 0, 0) == 12,
          "urgent cull on initial mission frame records D12");
    g_settings_obj[CD_LG_DIFFICULTY_OFF] = 0;
    Tick(fake_mod, 0.30f, NULL);
    CHECK(InterlockedCompareExchange(&g_last_confirmed_mission_diff, 0, 0) == 12,
          "director initialization tick does not erase urgent confirmed difficulty");
    g_settings_obj[CD_LG_DIFFICULTY_OFF] = 12;
    test_ray = nullptr;
    g_test_remove_entity_override = nullptr;
    HeavyClearInflightSeaf();
    fprintf(stderr,"SEAF44 primary=165 outer=32 clearance=28 dome=15 hidden_ms=25000 radius=220 cap=78\n");
}

static bool crash_table_empty()
{
    HeavyLaatCrashPubTable empty{};
    return !g_laat_crash_pub_active && !memcmp(&g_laat_crash_pub_table, &empty, sizeof empty);
}

static void verify_crash_callbacks(HfApi& api, HfMod* mod)
{
    constexpr uint32_t eid = 0xA803, index = 14;
    constexpr int32_t hit_hp = 240;
    static constexpr int32_t extraction = HEAVY_EXTRACTION_BEHAVIOUR_ID;
    const auto role = g_mock_role;
    auto& first = g_tracked_laats[0];
    const auto& second = g_tracked_laats[1];
    auto start_pair = [&](int state) {
        HeavyLaatCombatTick(mod, .05f, HF_STATE_SHIP);
        init_mock_world();
        g_mock_role = HF_SESSION_HOST;
        for (unsigned i = 0; i < 2; ++i) {
            put_actor(index+i, eid+i, HEAVY_LAAT_RES_MOD1401, 20+40*i, 20, 100, 0x100+i);
            g_transform_descs[index+i] = g_factory_obj + 0xF32F18 + (index+i)*24;
            mock_map_put(g_bhv_buckets, 256, eid+i, i);
            const int32_t behaviour[] = {667, 0, !i && state == HEAVY_LAAT_SLOT_DEPARTING ? 7 : 2};
            memcpy(g_bhv_rows + i*0x1F8, behaviour, sizeof behaviour);
            if (i || state == HEAVY_LAAT_SLOT_CRASHING)
                memcpy(g_health_rows + (index+i)*0x1B8 + 0x14, &hit_hp, 4);
            HeavyLaatNotifySpawn(eid+i, HEAVY_LAAT_RES_MOD1401);
        }
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        CHECK(first.entity == eid && first.state == state && second.entity == eid+1 &&
              second.state == HEAVY_LAAT_SLOT_CRASHING &&
              g_laat_crash_pub_table.count == (state == HEAVY_LAAT_SLOT_CRASHING ? 2u : 1u),
              "second shuttle starts with a published crash");
        g_mock_explosion_count = 0;
    };

    const auto velocity = g_test_set_velocity_override;
    {
        start_pair(HEAVY_LAAT_SLOT_AIRBORNE);
        // A player on the pad forces a hold. The next hull needs both HP and velocity writes.
        mock_map_put(g_anchor_buckets, 256, eid, 0);
        memcpy(g_anchor_rows, g_transform_rows + 0xA4, 12);
        const float flare[] = {100, 200, 20};
        memcpy(g_transform_rows + index*0xA4, flare, 12);
        memset(g_health_rows + (index+1)*0x1B8 + 0x14, 0, 4);
        const auto function = api.function;
        static unsigned logs_at_mark, velocities;
        api.function = [](HfMod* m, const char* name) -> uintptr_t {
            if (!strcmp(name, "BehaviourMoveTo")) return (uintptr_t)+[](void*, const float*) {};
            if (!strcmp(name, "MarkReplicated")) return (uintptr_t)+[](void*, uint32_t id, uint32_t) {
                CHECK(id == eid, "redirect marks the first hull");
                logs_at_mark = g_mock_log_count;
                g_mock_role = HF_SESSION_JOINER;
            };
            return OwnershipFunction(m, name);
        };
        g_test_set_velocity_override = [](void*, uint32_t, const float*) { ++velocities; };
        const auto other = second;
        const unsigned writes = g_health_writes;
        const uint64_t epoch = g_wave_epoch;
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        api.function = function;
        g_test_set_velocity_override = velocity;
        CHECK(first.holding && g_mock_role == HF_SESSION_JOINER && g_wave_epoch == epoch &&
              g_mock_log_count == logs_at_mark, "same-epoch demotion in MarkReplicated stops the redirect");
        CHECK(crash_table_empty() && !velocities && writes == g_health_writes && !memcmp(&other, &second, sizeof other),
              "demoted redirect withdraws published crashes before the next hull's HP or velocity writes");
    }

    const auto rep = g_test_mark_replicated_override;
    const auto face = g_test_behaviour_face_override;
    enum { linked, linked_in_ray, extracted, after_replication, before_trail, before_impact };
    for (auto fault : {linked, linked_in_ray, extracted, after_replication, before_trail, before_impact}) {
        start_pair(HEAVY_LAAT_SLOT_CRASHING);
        if (fault == linked || fault == linked_in_ray) {
            g_tracked_laats[1].next_trail_exp_s = 1.f;
            g_test_set_velocity_override = [](void*, uint32_t id, const float*) {
                CHECK(id != eid, "linked hull never receives velocity");
            };
            if (fault == linked) memset(g_transform_records + index*0x84 + 0x3C, 0, 4);
            else {
                first.ground_z = 40.f; // Bring the upcoming pose within terrain probe range.
                memset(g_health_rows + index*0x1B8 + 0x14, 0, 4);
                g_health_rows[index*0x1B8 + 0x19C] = 2;
                test_ray = [](uint32_t, const float*, const float*, float, uint32_t, void*, uint32_t) -> uint32_t {
                    memset(g_transform_records + index*0x84 + 0x3C, 0, 4);
                    return 0;
                };
            }
        }
        if (fault == extracted) memcpy(g_bhv_rows, &extraction, 4);
        if (fault == after_replication) g_test_mark_replicated_override = [](void*, uint32_t id, uint32_t) {
            if (id == eid) memcpy(g_bhv_rows, &extraction, 4);
        };
        if (fault == before_trail || fault == before_impact) {
            if (fault == before_trail) first.next_trail_exp_s = 0;
            else first.crash_duration_s = .05f;
            g_test_behaviour_face_override = [](HeavyBehaviourCtx*, const float*) {
                memcpy(g_bhv_rows, &extraction, 4);
            };
        }
        float elapsed = 0;
        for (int step = 1; step <= (fault == linked ? 12 : 2); ++step) {
            const unsigned writes = g_health_writes;
            HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
            if (fault == linked_in_ray && step == 1) {
                int32_t hp, life;
                memcpy(&hp, g_health_rows + index*0x1B8 + 0x14, 4);
                memcpy(&life, g_health_rows + index*0x1B8 + 0x19C, 4);
                CHECK(hp == 0 && life == 2 && g_health_writes == writes,
                      "attachment during the live ray vetoes both health-hold writes on a dead hull");
            }
            elapsed += .05f;
            test_ray = nullptr;
            g_test_mark_replicated_override = rep;
            g_test_behaviour_face_override = face;
            HeavyLaatCrashPubSlot pose;
            CHECK(first.state == HEAVY_LAAT_SLOT_FREE &&
                  !HeavyLaatPublishedCrash(eid, pose) && !g_mock_explosion_count,
                  "linked or extracted hull retires without leaving a pose or impact");
            CHECK(g_laat_crash_pub_table.count == 1 && HeavyLaatPublishedCrash(eid+1, pose) &&
                  pose.elapsed_s == elapsed && pose.elapsed_s == second.crash_elapsed_s &&
                  !memcmp(pose.pos, g_transform_rows + (index+1)*0xA4, 12) &&
                  !memcmp(pose.pos, g_transform_sources + (index+1)*0x2C, 12),
                  "second crash advances and publishes its committed pose on every tick");
        }
        g_test_set_velocity_override = velocity;
        if (fault == linked) {
            int32_t hp;
            memcpy(&hp, g_health_rows + index*0x1B8 + 0x14, 4);
            CHECK(hp == 1 && HeavyLaatEnrollEntity(g_fake_game, eid, HEAVY_LAAT_RES_MOD1401, 15, 0, 0, 0, 0) == -1 &&
                  first.state == HEAVY_LAAT_SLOT_FREE, "linked 1 HP hull remains ineligible across two EM sweeps");
        }
    }

    {
        start_pair(HEAVY_LAAT_SLOT_DEPARTING);
        first.have_anchor = 1;
        first.ground_z = first.anchor_pos[2] = 40.f;
        const auto backup = first;
        const float pos[] = {20, 20, 100}, vel[] = {12, 0, 0};
        test_ray = [](uint32_t, const float* from, const float*, float, uint32_t, void* out, uint32_t) -> uint32_t {
            const float hit[] = {from[0], from[1], 90.f};
            memcpy(out, hit, sizeof hit);
            g_crash_fault = 5;
            return 1;
        };
        HeavyLaatBeginCrash(g_fake_game, first, pos, vel, 1);
        CHECK(!g_crash_fault && !g_mock_explosion_count && first.ground_z == 40.f && !memcmp(&first, &backup, sizeof first),
              "failed validation over high terrain restores the departing hull's floor and all crash fields");
        test_ray = [](uint32_t, const float*, const float*, float, uint32_t, void*, uint32_t) -> uint32_t {
            HeavyLaatResetAll();
            return 0;
        };
        HeavyLaatBeginCrash(g_fake_game, first, pos, vel, 1);
        test_ray = nullptr;
        CHECK(!first.entity && first.state == HEAVY_LAAT_SLOT_FREE && !g_mock_explosion_count && crash_table_empty(),
              "a same-epoch reset in the terrain ray cannot resurrect the old flight");
    }

    enum { trace_demotion, trace_unreadable, trace_attached, blast_demotion, blast_extraction,
           blast_attached, blast_replacement, blast_unreadable, blast_parent_unreadable };
    for (auto state : {HEAVY_LAAT_SLOT_AIRBORNE, HEAVY_LAAT_SLOT_DEPARTING}) {
        for (auto fault : {trace_demotion, trace_unreadable, trace_attached, blast_demotion, blast_extraction,
                           blast_attached, blast_replacement, blast_unreadable, blast_parent_unreadable}) {
            start_pair(state);
            memcpy(g_health_rows + index*0x1B8 + 0x14, &hit_hp, 4);
            const unsigned writes = g_health_writes;
            const auto other = second;
            const uint64_t epoch = g_wave_epoch;
            const bool retire = fault == blast_extraction || fault == trace_attached || fault == blast_attached;
            static bool demote;
            demote = fault == trace_demotion || fault == blast_demotion;
            if (fault == trace_attached) {
                test_ray = [](uint32_t, const float*, const float*, float, uint32_t, void*, uint32_t) -> uint32_t {
                    memset(g_transform_records + index*0x84 + 0x3C, 0, 4);
                    return 0;
                };
            } else if (fault == trace_demotion || fault == trace_unreadable) {
                test_ray = [](uint32_t, const float*, const float*, float, uint32_t, void*, uint32_t) -> uint32_t {
                    if (demote) g_mock_role = HF_SESSION_JOINER;
                    else g_crash_fault = 5; // Fail the next behaviour lookup, with the hull still present.
                    return 0;
                };
            } else if (fault == blast_attached) {
                g_mock_on_explosion = [](uint32_t) { memset(g_transform_records + index*0x84 + 0x3C, 0, 4); };
            } else if (fault == blast_parent_unreadable) {
                g_mock_on_explosion = [](uint32_t) { g_mock_fail_parent_row = index; };
            } else if (fault == blast_unreadable) {
                g_mock_on_explosion = [](uint32_t) { g_crash_fault = 5; };
            } else if (fault == blast_replacement) {
                g_mock_on_explosion = [](uint32_t) {
                    const uint64_t replacement = HEAVY_LAAT_RES_STRAT116;
                    memcpy(g_factory_obj + 0xF32F18 + index*24, &replacement, 8);
                };
            } else {
                g_mock_on_explosion = [](uint32_t) {
                    if (demote) g_mock_role = HF_SESSION_JOINER;
                    else memcpy(g_bhv_rows, &extraction, 4);
                };
            }
            HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
            test_ray = nullptr;
            g_mock_on_explosion = nullptr;
            g_mock_fail_parent_row = -1;
            CHECK(epoch == g_wave_epoch && !g_crash_fault && writes == g_health_writes &&
                  g_mock_explosion_count == unsigned(fault >= blast_demotion),
                  "aborted crash leaves both health fields untouched and stops at the failed callback");
            CHECK(first.state == (retire ? HEAVY_LAAT_SLOT_FREE : state) &&
                  !hellforge_hsp_query_crashing_shuttle(eid, nullptr, nullptr, nullptr),
                  "launch rolls back on uncertainty and retires an extracted or attached hull");
            if (demote)
                CHECK(g_mock_role == HF_SESSION_JOINER && crash_table_empty() && !memcmp(&other, &second, sizeof other),
                      "same-epoch demotion withdraws the old frame before touching the next shuttle");
            else
                CHECK(second.crash_elapsed_s == .05f && hellforge_hsp_query_crashing_shuttle(eid+1, nullptr, nullptr, nullptr),
                      "a rejected launch leaves the other shuttle flying");
            if (fault == blast_unreadable || fault == blast_parent_unreadable) {
                HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
                CHECK(first.state == HEAVY_LAAT_SLOT_CRASHING && g_mock_explosion_count == 1 &&
                      g_mock_explosions[0].type == HF_EXPLOSION_GUNSHIP_BEHAVIOR_2 &&
                      hellforge_hsp_query_crashing_shuttle(eid, nullptr, nullptr, nullptr),
                      "a transient post-blast miss recovers on the next tick without repeating the launch explosion");
            }
        }
    }
    {
        start_pair(HEAVY_LAAT_SLOT_CRASHING);
        first.crash_duration_s = .05f;
        CHECK(HeavyLaatCrashHeight(first, .05f) > first.ground_z + 64.8f,
              "the planned end is above the normal live probe window");
        test_ray = [](uint32_t, const float* from, const float*, float, uint32_t, void* out, uint32_t) -> uint32_t {
            const float hit[] = {from[0], from[1], 10.f};
            memcpy(out, hit, sizeof hit);
            return 1;
        };
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        test_ray = nullptr;
        CHECK(first.ground_z == 10.f && first.crash_elapsed_s == .05f && first.crash_duration_s > .05f &&
              first.crash_pos[2] == HeavyLaatCrashHeight(first, .05f) && !g_mock_explosion_count,
              "the final frame probes even above the window and continues the dive without impact");
    }

    enum ImpactFault { extract, attach, miss_behaviour, miss_parent };
    for (auto fault : {extract, attach, miss_behaviour, miss_parent}) for (unsigned stop : {1u, 2u, 3u}) {
        start_pair(HEAVY_LAAT_SLOT_CRASHING);
        first.crash_duration_s = .05f;
        static ImpactFault change;
        static unsigned convert_at;
        change = fault;
        convert_at = stop;
        g_mock_on_explosion = [](uint32_t) {
            if (g_mock_explosion_count != convert_at) return;
            if (change == extract) memcpy(g_bhv_rows, &extraction, 4);
            if (change == attach) memset(g_transform_records + index*0x84 + 0x3C, 0, 4);
            if (change == miss_behaviour) g_crash_fault = 5;
            if (change == miss_parent) g_mock_fail_parent_row = index;
        };
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        g_mock_on_explosion = nullptr;
        g_mock_fail_parent_row = -1;
        CHECK(!g_crash_fault && g_mock_explosion_count == stop && second.crash_elapsed_s == .05f &&
              HeavyCheckEntityEmPresence(g_fake_game, eid, HEAVY_LAAT_RES_MOD1401) == 1,
              "failed impact verification stops blasts and removal without stalling the other shuttle");
        if (fault == extract || fault == attach) {
            CHECK(first.state == HEAVY_LAAT_SLOT_FREE &&
                  !hellforge_hsp_query_crashing_shuttle(eid, nullptr, nullptr, nullptr),
                  "extraction or attachment during impact immediately retires the live hull");
            continue;
        }
        CHECK(first.state == HEAVY_LAAT_SLOT_CRASHING && first.impact_fx_stage == stop && !first.manifest_resolved &&
              first.crash_pos[2] == first.ground_z + .8f &&
              hellforge_hsp_query_crashing_shuttle(eid, nullptr, nullptr, nullptr),
              "a transient post-blast miss retains the grounded hull before passenger cleanup");
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        CHECK(g_mock_explosion_count == 3 && g_mock_explosions[0].type == HF_EXPLOSION_GUNSHIP_BEHAVIOR &&
              g_mock_explosions[1].type == HF_EXPLOSION_DROPSHIP_BEHAVIOR &&
              g_mock_explosions[2].type == HF_EXPLOSION_DROPSHIP_VEHICLE_CRASH &&
              !memcmp(g_mock_explosions[0].pos, g_mock_explosions[1].pos, 12) &&
              !memcmp(g_mock_explosions[0].pos, g_mock_explosions[2].pos, 12) &&
              first.state == HEAVY_LAAT_SLOT_FREE &&
              HeavyCheckEntityEmPresence(g_fake_game, eid, HEAVY_LAAT_RES_MOD1401) == 0,
              "recovery finishes each impact blast once in order at the same position, then removes the hull");
    }

    {
        start_pair(HEAVY_LAAT_SLOT_AIRBORNE);
        memcpy(g_health_rows + index*0x1B8 + 0x14, &hit_hp, 4);
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        CHECK(first.state == HEAVY_LAAT_SLOT_CRASHING && g_mock_explosion_count == 1 &&
              g_mock_explosions[0].type == HF_EXPLOSION_GUNSHIP_BEHAVIOR_2,
              "the first launch dispatches one thruster explosion");
        g_crash_fault = 4; // Fail one behaviour read after SetVelocity, leaving the hull in EM.
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        int32_t parent, hp;
        memcpy(&hp, g_health_rows + index*0x1B8 + 0x14, 4);
        CHECK(!g_crash_fault && first.state == HEAVY_LAAT_SLOT_FREE && hp == 1 &&
              HeavyCheckEntityEmPresence(g_fake_game, eid, HEAVY_LAAT_RES_MOD1401) == 1 &&
              HeavyLaatReadMotion(g_fake_game, eid, nullptr, nullptr, nullptr, nullptr, &parent) && parent == -1,
              "a mid-dive read failure retires the slot while the unparented 1 HP hull survives");
        for (int i = 0; i < 2; ++i) HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        CHECK(first.state == HEAVY_LAAT_SLOT_FREE && g_laat_scan_accum_s == .25f,
              "the retired hull waits for the next EM sweep");
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        CHECK(first.entity == eid && first.state == HEAVY_LAAT_SLOT_CRASHING && !first.from_spawn_event &&
              !g_laat_scan_accum_s && g_mock_explosion_count == 1,
              "the 0.30s sweep re-enrolls the 1 HP hull without replaying its launch explosion");
    }

    {
        start_pair(HEAVY_LAAT_SLOT_CRASHING);
        first.crash_duration_s = .05f;
        const uint64_t impact_epoch = g_wave_epoch;
        g_mock_exit_on_impact = true;
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        CHECK(!g_mock_exit_on_impact && g_wave_epoch != impact_epoch,
              "W02: impact callback changes mission before the batch ends");
        CHECK(g_mock_explosion_count == 1 && g_mock_explosions[0].type == HF_EXPLOSION_GUNSHIP_BEHAVIOR &&
              crash_table_empty() && !HeavyLaatHasLaunchedFx(eid, HEAVY_LAAT_RES_MOD1401) && !g_laat_launch_fx_cursor,
              "W02: mission exit clears launch history and stops the retired impact after the first blast");
        g_mock_exit_on_impact = false;
        for (uint32_t i = 0; i < 16; ++i) HeavyLaatRecordLaunchedFx(eid+i, HEAVY_LAAT_RES_MOD1401);
        CHECK(HeavyLaatHasLaunchedFx(eid, HEAVY_LAAT_RES_MOD1401) && !HeavyLaatHasLaunchedFx(eid, HEAVY_LAAT_RES_STRAT116),
              "launch history distinguishes two resources sharing an entity ID");
        HeavyLaatRecordLaunchedFx(eid, HEAVY_LAAT_RES_STRAT116);
        CHECK(!HeavyLaatHasLaunchedFx(eid, HEAVY_LAAT_RES_MOD1401) && HeavyLaatHasLaunchedFx(eid+1, HEAVY_LAAT_RES_MOD1401) &&
              HeavyLaatHasLaunchedFx(eid, HEAVY_LAAT_RES_STRAT116), "the 17th launch replaces the oldest pair");
        HfStateEvent entry{};
        entry.info.kind = HF_ON_STATE;
        entry.info.size = sizeof entry;
        entry.info.update = g_call_floor + 1;
        entry.from = HF_STATE_SHIP;
        entry.to = HF_STATE_MISSION;
        HeavyCallBoundary(mod, &entry.info, nullptr);
        CHECK(!HeavyLaatHasLaunchedFx(eid, HEAVY_LAAT_RES_STRAT116) &&
              !HeavyLaatHasLaunchedFx(eid+1, HEAVY_LAAT_RES_MOD1401) && !g_laat_launch_fx_cursor,
              "mission entry clears launch history before IDs can be reused");
    }

    {
        start_pair(HEAVY_LAAT_SLOT_AIRBORNE);
        memcpy(g_health_rows + index*0x1B8 + 0x14, &hit_hp, 4);
        const auto load = api.load_package;
        g_laat_packages.resident = 0;
        api.load_package = [](HfMod*, uint64_t id) {
            CHECK(id == HEAVY_LAAT_PKG_THRUSTER_EXP, "launch requests its thruster package");
            return HF_PACKAGE_LOADING;
        };
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        api.load_package = load;
        CHECK(first.state == HEAVY_LAAT_SLOT_AIRBORNE && first.launch_fx_attempts == 1 &&
              !first.launch_fx_spawned && !HeavyLaatHasLaunchedFx(eid, first.resource) && !g_mock_explosion_count,
              "HF_ACT_WAITING leaves the launch unconsumed");
        g_mock_on_explosion = [](uint32_t) { HeavyLaatResetAll(); };
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        g_mock_on_explosion = nullptr;
        CHECK(g_mock_explosion_count == 1 && first.state == HEAVY_LAAT_SLOT_FREE &&
              !first.launch_fx_spawned && !g_laat_launch_fx_cursor && crash_table_empty(),
              "a reset during the accepted retry cannot repopulate the retired slot or launch history");
    }

    const auto remove = g_test_remove_entity_override;
    const auto read = api.read;
    static unsigned full_after, refused;
    const auto full_queue = [](uintptr_t at, void* out, size_t size) {
        if (at == (uintptr_t)&own_queue.count && size == 4 && g_mock_explosion_count >= full_after) {
            const uint32_t full = 256;
            memcpy(out, &full, 4);
            ++refused;
            return 0;
        }
        return mock_read(at, out, size);
    };
    for (bool permanent : {false, true}) {
        start_pair(HEAVY_LAAT_SLOT_AIRBORNE);
        memcpy(g_health_rows + index*0x1B8 + 0x14, &hit_hp, 4);
        g_tracked_laats[1].next_trail_exp_s = 10.f;
        full_after = refused = 0;
        api.read = full_queue;
        const unsigned writes = g_health_writes;
        for (unsigned attempt = 1; attempt <= (permanent ? 3u : 1u); ++attempt) {
            HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
            CHECK(refused == attempt && first.launch_fx_attempts == attempt && !g_mock_explosion_count && g_health_writes == writes &&
                  first.state == HEAVY_LAAT_SLOT_AIRBORNE && !first.launch_fx_spawned &&
                  !HeavyLaatHasLaunchedFx(eid, first.resource),
                  "a full queue rolls back launch without a health hold or launch history");
        }
        if (!permanent) api.read = read;
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        CHECK(first.state == HEAVY_LAAT_SLOT_CRASHING && first.launch_fx_spawned == !permanent &&
              HeavyLaatHasLaunchedFx(eid, first.resource) == !permanent &&
              (permanent ? refused == 4 && !g_mock_explosion_count :
               g_mock_explosion_count == 1 && g_mock_explosions[0].type == HF_EXPLOSION_GUNSHIP_BEHAVIOR_2),
              "launch retries once when space returns or starts the dive after four refusals");
        first.crash_duration_s = .05f;
        if (permanent) {
            for (unsigned i = 0; i < 24 && first.state == HEAVY_LAAT_SLOT_CRASHING; ++i)
                HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
            api.read = read;
            CHECK(refused == 4 + 3*8 && !g_mock_explosion_count && first.state == HEAVY_LAAT_SLOT_FREE &&
                  HeavyCheckEntityEmPresence(g_fake_game, eid, HEAVY_LAAT_RES_MOD1401) == 0,
                  "eight refusals per impact blast cannot strand a hull even when launch also failed");
            continue;
        }
        full_after = 2; // Accepted launch and first impact blast.
        api.read = full_queue;
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        api.read = read;
        CHECK(refused == 2 && g_mock_explosion_count == 2 && first.impact_fx_stage == 1 && first.impact_fx_retries == 1 &&
              first.state == HEAVY_LAAT_SLOT_CRASHING && !first.manifest_resolved &&
              HeavyCheckEntityEmPresence(g_fake_game, eid, HEAVY_LAAT_RES_MOD1401) == 1,
              "a full queue on blast two leaves the grounded hull pending until the next tick");
        static unsigned hull_removals;
        hull_removals = 0;
        g_test_remove_entity_override = [](void*, uint32_t id) {
            ++hull_removals;
            CHECK(id == eid && g_mock_explosion_count == 4 &&
                  g_mock_explosions[1].type == HF_EXPLOSION_GUNSHIP_BEHAVIOR &&
                  g_mock_explosions[2].type == HF_EXPLOSION_DROPSHIP_BEHAVIOR &&
                  g_mock_explosions[3].type == HF_EXPLOSION_DROPSHIP_VEHICLE_CRASH,
                  "all three impact blasts dispatch once in order before hull removal");
        };
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        g_test_remove_entity_override = remove;
        CHECK(hull_removals == 1 && first.state == HEAVY_LAAT_SLOT_FREE,
              "blast two retries on the next tick and cleanup removes the hull once");
    }

    for (unsigned passengers : {2u, 1u}) {
        start_pair(HEAVY_LAAT_SLOT_CRASHING);
        first.crash_duration_s = .05f;
        mock_map_put(g_passenger_buckets, 256, eid, 0);
        for (unsigned i = 0; i < passengers; ++i) {
            const uint32_t rider = eid+2+i;
            put_actor(index+2+i, rider, g_seaf_soldier_hashes[0], 20, 20, 16);
            memcpy(g_passenger_rows + 0x280 + 4*i, &rider, 4);
            mock_map_put(g_ride_buckets, 256, rider, i);
        }
        static unsigned removals;
        static bool attach_hull;
        removals = 0;
        attach_hull = passengers == 2;
        g_test_remove_entity_override = [](void*, uint32_t id) {
            ++removals;
            CHECK(id == eid+2, "only the first passenger may be removed before the shuttle changes ownership");
            if (attach_hull) memset(g_transform_records + index*0x84 + 0x3C, 0, 4);
            else memcpy(g_bhv_rows, &extraction, 4);
        };
        const unsigned writes = g_health_writes;
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        g_test_remove_entity_override = remove;
        CHECK(removals == 1 && g_health_writes == writes + 2 && first.state == HEAVY_LAAT_SLOT_FREE &&
              !hellforge_hsp_query_crashing_shuttle(eid, nullptr, nullptr, nullptr) &&
              second.crash_elapsed_s == .05f, "attachment or extraction on passenger removal immediately retires the slot");
        if (attach_hull) {
            uint32_t seat, hp, life;
            memcpy(&seat, g_passenger_rows + 0x284, 4);
            memcpy(&hp, g_health_rows + (index+3)*0x1B8 + 0x14, 4);
            memcpy(&life, g_health_rows + (index+3)*0x1B8 + 0x19C, 4);
            CHECK(seat == eid+3 && hp == 500 && life == 0, "attachment preserves the second passenger and seat");
        }
    }
    enum { trail, impact, passenger, hull };
    for (auto callback : {trail, impact, passenger, hull}) {
        start_pair(HEAVY_LAAT_SLOT_CRASHING);
        if (callback == trail) first.next_trail_exp_s = 0;
        else first.crash_duration_s = .05f;
        if (callback == passenger) {
            const uint32_t rider = 0xA805;
            put_actor(index+2, rider, g_seaf_soldier_hashes[0], 20, 20, 16);
            mock_map_put(g_passenger_buckets, 256, eid, 0);
            memcpy(g_passenger_rows + 0x280, &rider, 4);
            mock_map_put(g_ride_buckets, 256, rider, 0);
        }
        if (callback == trail || callback == impact)
            g_mock_on_explosion = [](uint32_t) { g_mock_role = HF_SESSION_JOINER; };
        else
            g_test_remove_entity_override = [](void*, uint32_t) { g_mock_role = HF_SESSION_JOINER; };
        const auto other = second;
        const uint64_t epoch = g_wave_epoch;
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        g_mock_on_explosion = nullptr;
        g_test_remove_entity_override = remove;
        CHECK(g_wave_epoch == epoch && g_mock_role == HF_SESSION_JOINER && crash_table_empty() &&
              !memcmp(&other, &second, sizeof other) && first.manifest_resolved == (callback == hull) && first.entity == eid &&
              g_mock_explosion_count == (callback == trail || callback == impact ? 1u : 3u),
              "demotion during trail, impact or removal stops effects and the rest of the tick");
    }
    g_mock_role = role;
}

static void verify_high_shootdowns(HfMod* mod)
{
    constexpr uint32_t eid = 0xA800, index = 14;
    enum Surface { no_controller, miss, no_ray, hillside };
    const struct { float altitude, dt; Surface surface; bool anchor; } cases[] = {
        {180, .10f, no_controller, true}, {400, .05f, miss, false}, {800, .016f, no_ray, true},
        {180, .033f, hillside, true}, {250, .05f, hillside, true}, {400, .05f, hillside, true}, {800, .10f, hillside, false},
        {800, .016f, hillside, true}
    };
    static unsigned probes, columns;
    static bool miss_ray;
    static float last_xy[2], top, last_z;
    for (const auto& c : cases) {
        HeavyLaatCombatTick(mod, c.dt, HF_STATE_SHIP);
        init_mock_world();
        const float start = 15.f + c.altitude;
        put_actor(index, eid, HEAVY_LAAT_RES_MOD1401, 200, 300, start);
        g_transform_descs[index] = g_factory_obj + 0xF32F18 + index*24;
        float vx = 12;
        memcpy(g_transform_records + index*0x84, &vx, 4);
        mock_map_put(g_bhv_buckets, 256, eid, 0);
        const int32_t behaviour[] = {667, 0, 2};
        memcpy(g_bhv_rows, behaviour, sizeof behaviour);
        if (c.anchor) {
            mock_map_put(g_anchor_buckets, 256, eid, 0);
            const float pad[] = {140, 260, 15};
            memcpy(g_anchor_rows, pad, 12);
        }
        if (c.surface == no_controller) memset(g_strat_manager + 8, 0, 8);
        probes = columns = 0;
        top = start + 64.f;
        miss_ray = c.surface == miss;
        test_ray = [](uint32_t, const float* from, const float* dir, float range, uint32_t, void* out, uint32_t) -> uint32_t {
            ++probes;
            CHECK(dir[2] == -1 && from[0] > 200 && from[0] <= 345,
                  "sample terrain along the forward dive, away from the pad");
            if (from[2] == top) ++columns;
            else CHECK(columns && !memcmp(from, last_xy, sizeof last_xy) && from[2] < last_z && from[2] > last_z - range,
                       "each lower ray overlaps the previous segment at the same flight sample");
            memcpy(last_xy, from, sizeof last_xy);
            last_z = from[2];
            if (miss_ray) return 0;
            const float hit[] = {from[0], from[1], 15.f - .25f*(from[0] - 200.f)};
            memcpy(out, hit, 12);
            return 1;
        };
        if (c.surface == no_ray) test_ray = nullptr;
        HeavyLaatNotifySpawn(eid, HEAVY_LAAT_RES_MOD1401);
        HeavyLaatCombatTick(mod, c.dt, HF_STATE_MISSION);
        const int32_t hit_hp = 240;
        memcpy(g_health_rows + index*0x1B8 + 0x14, &hit_hp, 4);
        HeavyLaatCombatTick(mod, c.dt, HF_STATE_MISSION);
        const auto& slot = g_tracked_laats[0];
        CHECK(slot.state == HEAVY_LAAT_SLOT_CRASHING && slot.initial_vz == -48.f &&
              slot.have_anchor == c.anchor, "high-altitude damage starts a verified crash");
        const float duration = slot.crash_duration_s;
        if (c.surface == hillside) {
            float predicted[3];
            HeavyLaatCrashPosition(slot, duration, predicted);
            const unsigned intervals = unsigned(ceilf((duration - .05f) * 32.f / 11.95f));
            CHECK(columns == 1 + intervals + 6 + 1 && intervals <= 32 && slot.ground_z < 10 &&
                  last_xy[0] > 220 && fabsf(last_xy[0] - predicted[0]) < .02f &&
                  fabsf(last_xy[1] - predicted[1]) < .02f,
                  "forward scan stops at the first crossing and refines the predicted impact XY");
        } else {
            const float reach = (sqrtf(48*48 + 52*(c.altitude - 96.f)) - 48) / 26;
            const unsigned expected_columns = c.surface == miss
                ? 1u + unsigned(ceilf((reach - .05f) * 32.f / 11.95f)) : 0u;
            CHECK(columns == expected_columns && slot.ground_z == 15,
                  "the first miss within 96 m of the reference floor keeps the anchor/host fallback");
        }
        const float floor = slot.ground_z;
        const float expected = (sqrtf(48*48 + 52*(start-floor-.8f))-48)/26;
        CHECK(fabsf(duration-expected) < .0001f && duration > 2.2f, "duration solves the full ballistic fall");
        // Keep the final camera frame while the passenger read is unavailable.
        g_mock_fail_passenger_read = 1;
        float previous = start;
        for (unsigned step = 0; step < 800 && !slot.impact_fx_stage; ++step) {
            HeavyLaatCombatTick(mod, c.dt, HF_STATE_MISSION);
            float elapsed = 0, length = 0;
            CHECK(hellforge_hsp_query_crashing_shuttle(eid, &elapsed, &length, nullptr) && length == duration &&
                  elapsed == slot.crash_elapsed_s && elapsed <= duration, "camera tracks the full high dive");
            const float z = slot.crash_pos[2];
            CHECK(slot.ground_z == floor && fabsf(z - (start - 48*elapsed - 13*elapsed*elapsed)) < .001f &&
                  z <= previous && previous-z <= (48 + 26*elapsed)*c.dt + .001f &&
                  !memcmp(slot.crash_pos, g_transform_rows + index*0xA4, 12), "no vertical snap through impact");
            previous = z;
        }
        CHECK(slot.impact_fx_stage == 3u && slot.crash_elapsed_s == duration && previous == floor + .8f,
              "ground contact occurs on the final partial frame");
        if (c.surface == hillside)
            CHECK(fabsf(last_xy[0] - slot.crash_pos[0]) < .02f && fabsf(last_xy[1] - slot.crash_pos[1]) < .02f,
                  "sampled XY matches the actual horizontal impact");
        printf("LAAT fall=%.0fm dt=%.3f ground=%.3f duration=%.4f probes=%u\n", c.altitude, c.dt, floor, duration, probes);
        g_mock_fail_passenger_read = 0;
        HeavyLaatCombatTick(mod, c.dt, HF_STATE_MISSION);
        CHECK(slot.state == HEAVY_LAAT_SLOT_FREE && crash_table_empty(), "high crash retires after impact");
        test_ray = nullptr;
    }
}

static void verify_cliff_shootdowns(HfMod* mod)
{
    constexpr uint32_t eid = 0xA801, index = 14;
    static float edge, height;
    for (bool nearby : {false, true}) for (bool visible_at_start : {true, false}) {
        HeavyLaatCombatTick(mod, .05f, HF_STATE_SHIP);
        init_mock_world();
        put_actor(index, eid, HEAVY_LAAT_RES_MOD1401, 0, 0, nearby ? 22 : 180);
        g_transform_descs[index] = g_factory_obj + 0xF32F18 + index*24;
        const float vx = 12;
        memcpy(g_transform_records + index*0x84, &vx, 4);
        mock_map_put(g_bhv_buckets, 256, eid, 0);
        const int32_t behaviour[] = {667, 0, 2};
        memcpy(g_bhv_rows, behaviour, sizeof behaviour);
        mock_map_put(g_anchor_buckets, 256, eid, 0);
        const float pad[] = {-60, -40, 0};
        memcpy(g_anchor_rows, pad, 12);
        edge = nearby ? 3.f : 25.f;
        const float top = nearby ? 18.f : 40.f;
        height = visible_at_start ? top : 0.f;
        test_ray = [](uint32_t, const float* from, const float*, float, uint32_t, void* out, uint32_t) -> uint32_t {
            const float hit[] = {from[0], from[1], from[0] >= edge ? height : 0.f};
            memcpy(out, hit, sizeof hit);
            return 1;
        };
        HeavyLaatNotifySpawn(eid, HEAVY_LAAT_RES_MOD1401);
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        const int32_t hit_hp = 240;
        memcpy(g_health_rows + index*0x1B8 + 0x14, &hit_hp, 4);
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        const auto& slot = g_tracked_laats[0];
        float predicted[3];
        HeavyLaatCrashPosition(slot, slot.crash_duration_s, predicted);
        CHECK(slot.state == HEAVY_LAAT_SLOT_CRASHING && slot.base_vx == 12 &&
              slot.ground_z == height &&
              (visible_at_start ? predicted[0] >= edge && predicted[0] < edge + .1f : predicted[0] > edge + 2.f),
              "predict the first crossing with the visible surface");
        height = top;
        g_mock_fail_passenger_read = 1;
        for (unsigned i = 0; i < 60 && !slot.impact_fx_stage; ++i) {
            HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
            CHECK(slot.impact_fx_stage == 3u || slot.crash_pos[0] < edge,
                  "no airborne frame penetrates the rising plateau");
        }
        float elapsed, duration;
        CHECK(slot.impact_fx_stage == 3u && slot.ground_z == top && slot.crash_pos[2] == top + .8f &&
              slot.crash_pos[0] >= edge && slot.crash_pos[0] < edge + .1f &&
              !memcmp(slot.crash_pos, g_transform_rows + index*0xA4, 12) &&
              hellforge_hsp_query_crashing_shuttle(eid, &elapsed, &duration, nullptr) &&
              elapsed == duration && duration == slot.crash_elapsed_s,
              "the hull and camera finish at the cliff, never before its edge or below it");
        if (nearby)
            CHECK(fabsf(slot.crash_duration_s - .19f) < .01f && slot.crash_elapsed_s == slot.crash_duration_s,
                  "confirmed near impact ends the dive before the flat-ground minimum");
        printf("LAAT cliff=%s x=%.4f z=%.1f time=%.4f\n", visible_at_start ? "predicted" : "live",
               slot.crash_pos[0], slot.crash_pos[2], slot.crash_elapsed_s);
        g_mock_fail_passenger_read = 0;
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        CHECK(slot.state == HEAVY_LAAT_SLOT_FREE && crash_table_empty(), "cliff impact retires the hull");
        test_ray = nullptr;
    }

    // Include a late crossing where even a ray from hull + 64 starts below the plateau.
    const struct { float floor, x, altitude, vx; } steps[] = {
        {0, 15, 54, 12}, {-40, 15, 54, 12}, {40, 0, 100, 18}, {-40, 0, 85, 15}
    };
    for (const auto& [floor, x, altitude, vx] : steps) {
        static bool rising;
        rising = floor != 40.f;
        HeavyLaatCombatTick(mod, .05f, HF_STATE_SHIP);
        init_mock_world();
        put_actor(index, eid, HEAVY_LAAT_RES_MOD1401, x, 0, altitude);
        g_transform_descs[index] = g_factory_obj + 0xF32F18 + index*24;
        memcpy(g_transform_records + index*0x84, &vx, 4);
        mock_map_put(g_bhv_buckets, 256, eid, 0);
        const int32_t behaviour[] = {667, 0, 2}, hit_hp = 240;
        memcpy(g_bhv_rows, behaviour, sizeof behaviour);
        memcpy(g_health_rows + index*0x1B8 + 0x14, &hit_hp, 4);
        mock_map_put(g_anchor_buckets, 256, eid, 0);
        const float pad[] = {-60, -40, floor};
        memcpy(g_anchor_rows, pad, 12);
        const HeavyRay step_ray = [](uint32_t, const float* from, const float*, float range, uint32_t,
                                     void* out, uint32_t) -> uint32_t {
            const float z = (from[0] >= 25.f) == rising ? 40.f : -40.f;
            if (from[2] < z || from[2] - range > z) return 0;
            const float hit[] = {from[0], from[1], z};
            memcpy(out, hit, sizeof hit);
            return 1;
        };
        test_ray = rising ? step_ray : nullptr; // Start the drop-off with the mesa fallback.
        g_mock_explosion_count = 0;
        HeavyLaatNotifySpawn(eid, HEAVY_LAAT_RES_MOD1401);
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        const auto& slot = g_tracked_laats[0];
        const float planned = slot.crash_duration_s;
        float predicted[3];
        HeavyLaatCrashPosition(slot, planned, predicted);
        CHECK(slot.state == HEAVY_LAAT_SLOT_CRASHING && slot.ground_z == 40.f && predicted[0] >= 25.f,
              "launch predicts the high cliff or a mesa touchdown beyond the edge");
        if (altitude == 85.f)
            CHECK(predicted[0] < 25.1f && predicted[2] + 64.f < 40.f,
                  "the late crossing hits the cliff face while the ballistic hull is below its top by over 64 m");
        test_ray = step_ray;
        g_mock_fail_passenger_read = 1;
        bool extended = false;
        for (int i = 0; i < 70 && !slot.impact_fx_stage; ++i) {
            HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
            if (slot.crash_elapsed_s < planned)
                CHECK(slot.ground_z == 40.f && slot.crash_duration_s == planned,
                      "open air before the planned impact cannot lower the predicted floor");
            if (rising)
                CHECK(slot.crash_pos[0] < 25.f || slot.crash_pos[2] >= 40.8f, "no pose penetrates the plateau");
            else if (slot.crash_elapsed_s == planned)
                extended = !slot.impact_fx_stage && slot.crash_duration_s > planned && slot.ground_z == -40.f &&
                           fabsf(slot.crash_pos[2] - 40.8f) < .001f;
        }
        const float z = rising ? 40.8f : -39.2f;
        CHECK((rising || extended) && slot.impact_fx_stage == 3u && slot.crash_elapsed_s == slot.crash_duration_s &&
              slot.crash_pos[0] >= 25.f && fabsf(slot.crash_pos[2] - z) < .001f &&
              !memcmp(slot.crash_pos, g_transform_rows + index*0xA4, 12) &&
              g_mock_explosion_count >= 3 &&
              g_mock_explosions[g_mock_explosion_count-3].type == HF_EXPLOSION_GUNSHIP_BEHAVIOR &&
              !memcmp(slot.crash_pos, g_mock_explosions[g_mock_explosion_count-3].pos, 12),
              "impact meets the plateau at 40.8 m or the canyon at -39.2 m after extending the dive");
        printf("LAAT step anchor=%.0f origin_z=%.0f vx=%.0f x=%.4f z=%.1f planned=%.4f impact=%.4f\n",
               floor, altitude, vx, slot.crash_pos[0], slot.crash_pos[2], planned, slot.crash_duration_s);
        g_mock_fail_passenger_read = 0;
        test_ray = nullptr;
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        CHECK(slot.state == HEAVY_LAAT_SLOT_FREE && crash_table_empty(), "step impact retires the hull");
    }

    // The launch scan sees only the mesa. Live probes reveal the valley beyond x=10.
    HeavyLaatCombatTick(mod, .05f, HF_STATE_SHIP);
    init_mock_world();
    put_actor(index, eid, HEAVY_LAAT_RES_MOD1401, 0, 0, 100);
    g_transform_descs[index] = g_factory_obj + 0xF32F18 + index*24;
    const float vx = 12;
    memcpy(g_transform_records + index*0x84, &vx, 4);
    mock_map_put(g_bhv_buckets, 256, eid, 0);
    const int32_t behaviour[] = {667, 0, 2}, hit_hp = 240;
    memcpy(g_bhv_rows, behaviour, sizeof behaviour);
    memcpy(g_health_rows + index*0x1B8 + 0x14, &hit_hp, 4);
    edge = 200.f;
    test_ray = [](uint32_t, const float* from, const float*, float, uint32_t, void* out, uint32_t) -> uint32_t {
        const float hit[] = {from[0], from[1], from[0] < edge ? 40.f : 0.f};
        memcpy(out, hit, sizeof hit);
        return 1;
    };
    g_mock_explosion_count = 0;
    HeavyLaatNotifySpawn(eid, HEAVY_LAAT_RES_MOD1401);
    HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
    const auto& slot = g_tracked_laats[0];
    const float mesa_time = slot.crash_duration_s;
    CHECK(slot.state == HEAVY_LAAT_SLOT_CRASHING && slot.ground_z == 40.f &&
          fabsf(HeavyLaatCrashHeight(slot, mesa_time) - 40.8f) < .001f, "launch predicts contact on the mesa");
    edge = 10.f;
    g_mock_fail_passenger_read = 1;
    bool passed_mesa = false;
    for (unsigned i = 0; i < 60 && !slot.impact_fx_stage; ++i) {
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        if (slot.crash_elapsed_s > mesa_time && !slot.impact_fx_stage && slot.crash_pos[2] < 40.8f)
            passed_mesa = true;
    }
    float elapsed, duration;
    CHECK(passed_mesa && slot.ground_z == 0 && slot.crash_duration_s > mesa_time &&
          fabsf(HeavyLaatCrashHeight(slot, slot.crash_duration_s) - .8f) < .001f &&
          hellforge_hsp_query_crashing_shuttle(eid, &elapsed, &duration, nullptr) &&
          elapsed == duration && duration == slot.crash_duration_s, "the published dive extends along the same parabola");
    CHECK(slot.impact_fx_stage == 3u && slot.crash_pos[2] == .8f && g_mock_explosion_count >= 3 &&
          g_mock_explosions[g_mock_explosion_count-3].type == HF_EXPLOSION_GUNSHIP_BEHAVIOR &&
          !memcmp(g_mock_explosions[g_mock_explosion_count-3].pos, slot.crash_pos, 12) &&
          !memcmp(slot.crash_pos, g_transform_rows + index*0xA4, 12), "impact blasts and motion meet the valley at z=0.8");
    g_mock_fail_passenger_read = 0;
    test_ray = nullptr;
    HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
    CHECK(slot.state == HEAVY_LAAT_SLOT_FREE && crash_table_empty(), "valley impact retires the hull");
}

static void verify_move_object(HfApi& api)
{
    const auto original = g_orig_move_object;
    const auto read = api.read;
    const auto write = api.write;
    const unsigned mxcsr = _mm_getcsr();
    static void (*during_verify)();
    static unsigned calls, writes;
    static uint8_t* actor = g_factory_obj + 0xF32F18u + 15u * 24u;
    static uint8_t* parent = g_transform_records + 2*0x84 + 0x3C;
    const auto* desc = g_transform_descs[2];
    uint8_t header[0x60], owner[24], pos[12], src[12];
    memcpy(header, g_transform_src + 0x4880, sizeof header);
    memcpy(owner, actor, sizeof owner);
    memcpy(pos, g_transform_rows + 2*0xA4, 12);
    memcpy(src, g_transform_sources + 2*0x2C, 12);
    g_orig_move_object = [](void*, uint32_t, float, uint64_t, uint64_t, uint64_t) {
        ++calls;
        _mm_setcsr(0x3f80u);
        SetLastError(0x1234);
    };
    api.read = [](uintptr_t at, void* out, size_t size) {
        const int rc = mock_read(at, out, size);
        if (during_verify && at == (uintptr_t)g_bhv_rows + 0x1e8) {
            auto change = during_verify;
            during_verify = nullptr;
            change();
        }
        _mm_setcsr(0x1f80u);
        SetLastError(0x4321);
        return rc;
    };
    api.write = [](uintptr_t at, const void* in, size_t size) {
        ++writes;
        return mock_write(at, in, size);
    };
    auto move = [&](void* motion, uint32_t index) {
        calls = writes = 0;
        HeavyLaatMoveObjectDetour(motion, index, .016f, 0, 0, 0);
        const DWORD err = GetLastError();
        const unsigned flags = _mm_getcsr();
        _mm_setcsr(mxcsr);
        CHECK(calls == 1 && err == 0x1234 && flags == 0x3f80u,
              "MoveObject preserves original last-error and MXCSR on every exit");
    };
    move(nullptr, 2);
    CHECK(!writes, "null motion");
    move((void*)0x10000, 2);
    CHECK(!writes, "unreadable motion");
    move(g_transform_src, UINT32_MAX);
    CHECK(!writes, "out-of-range motion index");
    const uint64_t epoch = g_wave_epoch;
    const uint32_t role = g_mock_role;
    const uint32_t state = g_mock_state;
    const struct { const char* reason; void (*change)(); } faults[] = {
        {"retired mission", [] { ++g_wave_epoch; HeavyLaatPublishCrashTable(g_fake_game, 1); }},
        {"parent attached during behaviour check", [] { memset(parent, 0, 4); }},
        {"mission ended", [] { g_mock_state = HF_STATE_SHIP; }},
        {"demoted host", [] { g_mock_role = HF_SESSION_JOINER; }},
        {"withdrawn snapshot", [] { HeavyLaatUnpublishCrashTable(); }},
        {"shortened motion array", [] { uint32_t n = 2; memcpy(g_transform_src + 0x4880, &n, 4); }},
        {"oversized motion array", [] { uint32_t n = 65537; memcpy(g_transform_src + 0x4880, &n, 4); }},
        {"descriptor array", [] { memset(g_transform_src + 0x48b8, 0, 8); }},
        {"record array", [] { memset(g_transform_src + 0x48c8, 0, 8); }},
        {"relocated positions", [] { auto p = g_transform_rows + 0xa4; memcpy(g_transform_src + 0x48d0, &p, 8); }},
        {"relocated sources", [] { auto p = g_transform_sources + 0x2c; memcpy(g_transform_src + 0x48d8, &p, 8); }},
        {"reused descriptor", [] { g_transform_descs[2] = g_transform_descs[20]; }},
        {"other entity", [] { actor[8] ^= 1; }},
        {"other allowed resource", [] { uint64_t r = HEAVY_LAAT_RES_MOD1401; memcpy(actor, &r, 8); }},
        {"lost authority", [] { actor[20] = 0; }},
    };
    for (const auto& fault : faults) {
        during_verify = fault.change;
        move(g_transform_src, 2);
        CHECK(!during_verify && !writes && !memcmp(pos, g_transform_rows + 2*0xA4, 12) &&
              !memcmp(src, g_transform_sources + 2*0x2C, 12), fault.reason);
        if (g_mock_role != role || g_mock_state != state) CHECK(crash_table_empty(), "lost authority clears the table");
        if (g_wave_epoch != epoch)
            CHECK(hellforge_hsp_query_crashing_shuttle(g_tracked_laats[0].entity, nullptr, nullptr, nullptr),
                  "an old motion callback cannot clear the next mission's publication");
        memset(parent, 0xff, 4);
        g_wave_epoch = epoch;
        g_mock_role = role;
        g_mock_state = state;
        g_transform_descs[2] = desc;
        memcpy(g_transform_src + 0x4880, header, sizeof header);
        memcpy(actor, owner, sizeof owner);
        HeavyLaatPublishCrashTable(g_fake_game, 1);
    }
    api.session = [](HfMod* m, HfSession* session) {
        mock_session(m, session);
        ++g_wave_epoch;
    };
    move(g_transform_src, 2);
    api.session = mock_session;
    CHECK(!writes && g_wave_epoch != epoch && HeavyLaatCrashActive(),
          "authority check that outlives its epoch cannot unpublish");
    g_wave_epoch = epoch;

    memset(parent, 0, 4);
    move(g_transform_src, 2);
    CHECK(!writes, "already attached hull cannot be pinned");
    memset(parent, 0xff, 4);
    move(g_transform_src, 2);
    CHECK(writes == 2 && !memcmp(pos, g_transform_sources + 2*0x2C, 12), "valid crash pins position and source");
    memcpy(g_transform_sources + 2*0x2C, src, 12);
    api.write = [](uintptr_t at, const void* in, size_t size) {
        ++writes;
        actor[20] = 0;
        return mock_write(at, in, size);
    };
    move(g_transform_src, 2);
    CHECK(writes == 1 && !memcmp(src, g_transform_sources + 2*0x2C, 12), "recheck authority before source write");
    memcpy(actor, owner, sizeof owner);
    const auto& crash = g_tracked_laats[0];
    writes = 0;
    CHECK(!HeavyLaatWriteMotionPos((uintptr_t)g_transform_src, 2, crash.entity, crash.resource, crash.crash_pos) &&
          writes == 1 && !memcmp(src, g_transform_sources + 2*0x2C, 12),
          "game-thread commit rechecks motion authority after writing position");
    memcpy(actor, owner, sizeof owner);

    api.write = [](uintptr_t at, const void* in, size_t size) {
        ++writes;
        memset(parent, 0, 4);
        return mock_write(at, in, size);
    };
    writes = 0;
    CHECK(!HeavyLaatWriteMotionPos((uintptr_t)g_transform_src, 2, crash.entity, crash.resource, crash.crash_pos) &&
          writes == 1 && !memcmp(src, g_transform_sources + 2*0x2C, 12),
          "game-thread commit rejects a hull attached between motion writes");
    memset(parent, 0xff, 4);

    api.write = [](uintptr_t at, const void* in, size_t size) {
        if (++writes == 1) during_verify = [] { memset(parent, 0, 4); };
        return mock_write(at, in, size);
    };
    move(g_transform_src, 2);
    CHECK(!during_verify && writes == 1 && !memcmp(src, g_transform_sources + 2*0x2C, 12),
          "parent attached during the second behaviour check vetoes the source write");
    memset(parent, 0xff, 4);

    api.write = [](uintptr_t at, const void* in, size_t size) {
        const int rc = mock_write(at, in, size);
        if (++writes == 1) {
            g_tracked_laats[0].crash_pos[0] += 10;
            HeavyLaatPublishCrashTable(g_fake_game, 1);
        }
        return rc;
    };
    move(g_transform_src, 2);
    CHECK(writes == 1 && !memcmp(pos, g_transform_rows + 2*0xA4, 12) &&
          !memcmp(src, g_transform_sources + 2*0x2C, 12),
          "a newer pose between writes cannot supply a different source");
    memcpy(g_tracked_laats[0].crash_pos, pos, 12);
    HeavyLaatPublishCrashTable(g_fake_game, 1);

    api.write = [](uintptr_t, const void*, size_t) { ++writes; return 1; };
    move(g_transform_src, 2);
    CHECK(writes == 1, "failed detour position write vetoes source");
    writes = 0;
    CHECK(!HeavyLaatWriteMotionPos((uintptr_t)g_transform_src, 2, crash.entity, crash.resource, crash.crash_pos) &&
          writes == 1, "failed game-thread position write vetoes source");
    g_orig_move_object = original;
    api.read = read;
    api.write = write;
}

// Inspect the actual staged archive independently of the Python writer.
static void verify_patch_900(const char* path)
{
    FILE* file = fopen(path, "rb");
    CHECK(file, "open staged patch_900");
    if (!file) return;
    uint32_t header[3]{};
    struct Row { uint64_t id, type, offset, unused[4]; uint32_t size, rest[5]; } rows[3]{};
    static_assert(sizeof(Row) == 80);
    CHECK(fread(header, sizeof header, 1, file) == 1 && header[0] == 0xf0000011 &&
          header[1] == 3 && header[2] == 3 && !fseek(file, 72 + 3*32, SEEK_SET) &&
          fread(rows, sizeof rows, 1, file) == 1, "three patch_900 directory entries");
    bool sai = false, bolt = false;
    for (const auto& row : rows) {
        CHECK(row.id != 0x68e80476c1c602f5ULL, "never replace Empire's E-Web loadout");
        if (row.id == 0x28569b6c8c641298ULL && row.type == 0xad9c6d9ed1e5e77aULL) {
            struct { uint32_t version, hash, count, reserved; uint64_t entries[47][2]; } pack{};
            static_assert(sizeof pack == 768);
            sai = row.size == sizeof pack && !fseek(file, (long)row.offset, SEEK_SET) &&
                  fread(&pack, sizeof pack, 1, file) == 1 && pack.version == 1 && pack.count == 47;
            unsigned republic = 0;
            for (unsigned i = 0; i < 47; ++i) {
                const auto& entry = pack.entries[i];
                if (entry[0] == 0xa8193123526fad64ULL && entry[1] == HeavyRepublicGreenBolt) ++republic;
                if (!i) continue;
                const auto& prev = pack.entries[i-1];
                CHECK(prev[0] < entry[0] || (prev[0] == entry[0] && prev[1] < entry[1]),
                      "SAI entries strictly sorted by type and ID");
            }
            CHECK(republic == 1, "exactly one private Republic bolt in the SAI package");
        }
        if (row.id == 0xbd55d16f66321399ULL && row.type == 0xa8193123526fad64ULL) {
            uint8_t particle[4320]{};
            bolt = row.size == sizeof particle && !fseek(file, (long)row.offset, SEEK_SET) &&
                   fread(particle, sizeof particle, 1, file) == 1;
            for (int start : {1688, 3552}) {
                const uint64_t material = start == 1688 ? 0x910d04198ffa572aULL : 0x6d07a67b2581fe8aULL;
                CHECK(!memcmp(particle + start - 808, &material, 8), "preserve Clones bolt material");
                const float green[] = {15.3f, 255.f, 20.4f};
                for (int i = 0; i < 10; ++i)
                    CHECK(!memcmp(particle + start + 12*i, green, 12), "Republic green curve stop");
            }
        }
    }
    fclose(file);
    CHECK(sai && bolt, "patch_900 includes the 47-entry SAI package and private Republic particle");
}

static void verify_offline_compiler(const char* root, const char* exe)
{
    // Probe the real script in a separate workspace. No SDK or CLI is required
    // to reject a switched compiler root, an ordinary directory or a wrong Zig.
    _putenv_s("HEAVY_TEST_ROOT", root);
    _putenv_s("HEAVY_TEST_EXE", exe);
    _putenv_s("HEAVY_TEST_FILE", __FILE__);
    const char* probe = R"(
        $ErrorActionPreference='Stop'
        $script=Join-Path (Split-Path -Parent $env:HEAVY_TEST_FILE) '..\build-offline.ps1'
        $work=Join-Path $env:HEAVY_TEST_ROOT ('compiler-'+[guid]::NewGuid().ToString('N'))
        $a=Join-Path $work 'A'
        $b=Join-Path $work 'B'
        $link=Join-Path $work 'workspace\tools\zig'
        New-Item -ItemType Directory -Force -Path $a,$b,(Split-Path $link) | Out-Null
        Copy-Item -LiteralPath $env:HEAVY_TEST_EXE -Destination (Join-Path $a 'zig.exe')
        function Assert-CompilerRefused($target,$expected) {
            try { & $script -BuildDir $work -ZigRoot $target -CliPath (Join-Path $work 'app\cli\missing.exe') }
            catch { if ($_.Exception.Message -like $expected) { return }; throw }
            throw 'Unexpected build success'
        }
        $junction=New-Item -ItemType Junction -Path $link -Target $a
        try {
            Assert-CompilerRefused $b 'Compiler junction target differs*'
            Assert-CompilerRefused ($a+'/./') 'Expected Zig 0.17.0*'
        } finally { $junction.Delete() }
        New-Item -ItemType Directory -Path $link | Out-Null
        Assert-CompilerRefused $a 'Compiler junction target differs*'
    )";
    CHECK(_spawnlp(_P_WAIT, "powershell.exe", "powershell.exe", "-NoProfile", "-NonInteractive",
                   "-ExecutionPolicy", "Bypass", "-Command", probe, nullptr) == 0, "offline compiler pin and junction checks");
}

static void verify_build_rejection(HfApi api, HfMod* mod)
{
    const auto before = g_mock_log_count;
    InterlockedExchange(&g_worker_stop, 1);
    for (unsigned test = 0; test < 4; ++test) {
        HfApi bad = api;
        if (test == 0) bad.build_id = [] { return "254804380"; };
        if (test == 1) bad.build_id = []() -> const char* { return nullptr; };
        if (test == 2) bad.build_id = nullptr;
        if (test == 3) bad.size = offsetof(HfApi, game_state);
        const int refused = hellforge_mod_init(&bad, mod);
        CHECK(refused == 1 && !g_api && !g_mod && WorkerStopped() && !g_rescan &&
              !g_tick_cb && !g_game_loaded_cb && !g_entities_ready_cb && !g_session_end_cb &&
              !pre_listener && !registered_call.name && !g_tpl && !g_native_1401_spawn &&
              g_mock_log_count == before, "invalid build or short API rejected before startup");
        if (!refused) break;
    }
}

static void check_call_in_labels(const char* mods_dir)
{
    char order[512];
    snprintf(order, sizeof order, "%s\\hellforge-mods.json", mods_dir);
    const char* regular = "SEAF Reinforcement";
    CHECK(registered_call.title && !strcmp(registered_call.title, regular),
          "startup without a mod order registers the standalone title");
    const struct {
        const char* json;
        const char* title;
        const char* description;
    } cases[] = {
        {R"({"order":["pack.ef3458f5-f409-4f24-8933-05fdc10a2101"]})",
         "Imperial Squad Reinforcement", "Imperial garrison sends a stormtrooper squad"},
        {R"({"order":["pack.b7b312b3-d764-4c7e-a287-3ce7e6b62101"]})",
         "Republic Clone Squad", "Grand Army of the Republic deploys a clone trooper squad"},
        {R"({"order":["pack.e9f12495-c8e7-49f8-89d3-53538a9e9938"]})",
         "Republic Clone Squad", "Grand Army of the Republic deploys a clone trooper squad"},
        {R"({"order":["local.heavy-seaf-presence"]})", regular, "Heavy SEAF Presence"},
        {R"({"order":["pack.ef3458f5-f409-4f24-8933-05fdc10a2101"],"disabled":["pack.ef3458f5-f409-4f24-8933-05fdc10a2101"]})",
         regular, "Heavy SEAF Presence"},
        {R"({"order":["pack.ef3458f5-f409-4f24-8933-05fdc10a2101","pack.b7b312b3-d764-4c7e-a287-3ce7e6b62101"]})",
         regular, "Heavy SEAF Presence"},
    };
    for (const auto& c : cases) {
        CHECK(write_file_mtime(order, c.json, 134000000000000000ULL), "stage active mod order");
        OptionsMenuStart(g_api, g_mod);
        g_last_host_opts.active_mode = CD_MODE_EMPIRE; // A stale preference cannot enable a pack.
        registered_call = {};
        RegisterCallIn();
        const auto call = registered_call;
        CHECK(call.title && !strcmp(call.title, c.title), c.title);
        CHECK(call.description && strstr(call.description, c.description) && strstr(call.description, "beacon") &&
              (!strcmp(c.title, regular) || !strstr(call.description, "SEAF")), "call-in description matches active pack");
        CHECK(call.description && strstr(call.description, "Host and solo calls can receive two additional squads if capacity allows."),
              "only host and solo calls advertise conditional follow-ups");
        const auto role = g_mock_role;
        g_mock_role = HF_SESSION_JOINER;
        registered_call = {};
        RegisterCallIn();
        CHECK(call.description && registered_call.description && !strcmp(registered_call.description, call.description) &&
              registered_call.title && !strcmp(registered_call.title, c.title), "joiners register the same title and description");
        g_mock_role = role;
        CHECK(call.name && !strcmp(call.name, "local/heavy_seaf_presence/reinforcement") &&
              call.code && !strcmp(call.code, "LRLRUD") && call.cooldown == 90.0f && call.uses == -1 &&
              call.category == HF_CATEGORY_SUPPLY && call.beam == HF_BEAM_BLUE && g_call_type == 501u,
              "localization preserves the registered supply stratagem");
    }
    CHECK(DeleteFileA(order), "remove test mod order");
    OptionsMenuStart(g_api, g_mod);
}

int main(int argc, char** argv)
{
    if (argc == 2 && strstr(argv[0], "zig.exe") && !strcmp(argv[1], "version")) { puts("0.16.0"); return 0; } // fixture Zig
    if ((argc != 2 && argc != 3) || !argv[1][0]) {
        fprintf(stderr, "Provide the test fixture directory and optionally the staged patch_900 path.\n");
        return 2;
    }
    verify_patch_900(argc == 3 ? argv[2] : "data/9ba626afa44a3aa3.patch_900");
    check_spawn_inbox();
    const char* root = argv[1];
    char mods_dir[512], unpacked_base[512], unpacked_pkg[512], unpacked_mod[512], ini_path[512], host_json[512];
    snprintf(mods_dir, sizeof mods_dir, "%s\\mods", root);
    snprintf(unpacked_base, sizeof unpacked_base, "%s\\mods\\.unpacked", root);
    snprintf(unpacked_pkg, sizeof unpacked_pkg, "%s\\mods\\.unpacked\\seaf5", root);
    snprintf(unpacked_mod, sizeof unpacked_mod, "%s\\mods\\.unpacked\\seaf5\\heavy", root);
    snprintf(ini_path, sizeof ini_path, "%s\\options.ini", unpacked_mod);
    snprintf(host_json, sizeof host_json, "%s\\mods\\clonedivers-host-options.json", root);

    CreateDirectoryA(root, NULL);
    verify_offline_compiler(root, argv[0]);
    CreateDirectoryA(mods_dir, NULL);
    CreateDirectoryA(unpacked_base, NULL);
    CreateDirectoryA(unpacked_pkg, NULL);
    CreateDirectoryA(unpacked_mod, NULL);
    SetEnvironmentVariableA("LOCALAPPDATA", root);
    DeleteFileA(host_json);

    CHECK(write_file_mtime(ini_path, "constant=0\nsupport_squads=0\ntank_hunters=0\ninterval_seconds=120\nsquads_per_wave=1\n", 134000000000000000ULL),
          "write default options.ini");
    snprintf(g_mock_folder, sizeof g_mock_folder, "%s", unpacked_mod);

    init_mock_world();
    g_test_search_override = mock_search_site;
    g_test_activate_override = mock_activate_10arg;

    HfApi api{};
    api.size = sizeof api;
    api.version = 20;
    api.log = mock_log;
    api.build_id = mock_build_id;
    api.mod_folder = mock_mod_folder;
    api.session = mock_session;
    api.game_state = mock_game_state;
    api.module_base = mock_module_base;
    api.read = mock_read;
    api.write = mock_write;
    api.write_u32_if = mock_write_u32_if;
    api.code_matches = mock_code_matches;
    api.hook = mock_hook;
    api.hook_ex = mock_hook_ex;
    api.add_stratagem = mock_add_stratagem;
    static unsigned registrations, refuse_registration;
    api.add_projectile = [](HfMod*, const HfProjectile* p) -> uint32_t {
        const bool republic = registrations++ % 2 == 1;
        CHECK(p->size == sizeof *p && p->base == HF_PROJECTILE_LAS12_SAI &&
              p->visual_from == 83 && !p->damage && !p->impact_explosion && !p->expiry_explosion,
              "both ship effects inherit the same safe SAI ballistics");
        CHECK(!strcmp(p->name, republic ? "local/heavy-seaf-presence/laat-republic-green" :
                                         "local/heavy-seaf-presence/shuttle-green") &&
              p->spawn_effect == (republic ? 0xbd55d16f66321399ULL : 0x0534ff3653cc0ceeULL),
              "SDK registration order and private particle identities are fixed");
        if (refuse_registration == (republic ? 2u : 1u)) return 0;
        auto& row = republic ? own_republic : own_green;
        row.type = republic ? 352 : 351;
        row.spawn_effect = p->spawn_effect;
        return row.type;
    };
    api.projectile_row = [](uint32_t t) {
        return t == own_green.type ? (uintptr_t)&own_green :
            t == own_republic.type ? (uintptr_t)&own_republic : uintptr_t(0);
    };
    api.stratagem_row = mock_stratagem_row;
    api.subscribe = mock_subscribe;
    api.on = mock_on;
    api.on_game_thread = mock_on_game_thread;
    api.component_record = mock_component_record;
    api.spawn_explosion = mock_spawn_explosion;
    api.spawn_projectile = mock_spawn_projectile;
    api.global=OwnershipGlobal;api.function=OwnershipFunction;api.is_authority=OwnershipAuthority;api.entity_of_network=OwnershipFromNetwork;api.get_live=OwnershipLive;api.load_package=OwnershipLoad;

    const HfApi* api_ptr = &api;
    HfMod* fake_mod = (HfMod*)&api_ptr;

    /* 1. Default startup without clonedivers-host-options.json -> constant MUST default to 0! */
    api.version = 19;
    CHECK(hellforge_mod_init(&api, fake_mod) == 1, "refuse SDK < 20");
    api.version = 20;
    verify_build_rejection(api, fake_mod);
    CHECK(!registrations, "rejected builds register no projectiles");
    CHECK(hellforge_mod_init(&api, fake_mod) == 0, "init succeeds on SDK 20");
    CHECK(registrations == 2 && ca_imperial_bolt.type == 351 && ca_republic_bolt.type == 352,
          "initialization always requests Empire followed by Republic");
    CHECK(!OptionsEmpire() && !OptionsClones(), "standalone startup has no Star Wars mode");
    check_call_in_labels(mods_dir);
    verify_support_beacons(api);
    CHECK(ca_republic_bolt.count == 1 && ca_republic_bolt.packages[0] == CA_SAI_PACKAGE &&
          !ca_republic_bolt.packages[1] && ca_imperial_bolt.count == 2 &&
          ca_imperial_bolt.packages[0] == CA_SAI_PACKAGE && ca_imperial_bolt.packages[1] == CA_GREEN_PACKAGE,
          "only Imperial shots require both ship packages");
    {
        const auto prev_role = g_mock_role;
        const auto prev_mode = g_pack_mode;
        g_mock_role = HF_SESSION_JOINER;
        g_pack_mode = CD_MODE_EMPIRE;
        HeavyRegisterBolt();
        CHECK(registrations == 4 && ca_imperial_bolt.type == 351 && ca_republic_bolt.type == 352,
              "Empire joiner allocates the same two SDK rows in order");
        refuse_registration = 1;
        HeavyRegisterBolt();
        CHECK(registrations == 6 && !ca_imperial_bolt.type && ca_republic_bolt.type == 352,
              "first registration refusal cannot skip the second request");
        refuse_registration = 2;
        g_pack_mode = CD_MODE_CLONES;
        HeavyRegisterBolt();
        CHECK(registrations == 8 && ca_imperial_bolt.type == 351 && !ca_republic_bolt.type,
              "a refused Republic row cannot accidentally select the Empire visual");
        refuse_registration = 0;
        HeavyRegisterBolt();
        g_pack_mode = prev_mode;
        g_mock_role = prev_role;
    }
    CHECK(OptionsConstant() == 0, "constant defaults to 0 when host options absent");
    CHECK(OptionsExtraSquads() == 0, "extra_squads defaults to 0");

    /* 2. Host options presets ("standard", "heavy", "constant") + mtime precedence */
    const uint64_t t0 = 134300000000000000ULL;
    CHECK(write_file_mtime(host_json, "{\"format\":1,\"chaosIntensity\":\"standard\",\"heavySeaf\":\"heavy\",\"fasterCorpseCleanup\":true}", t0),
          "write heavySeaf=heavy");
    OptionsMenuPoll(1.5f);
    CHECK(OptionsConstant() == 0 && OptionsSupportSquads() == 1 && OptionsExtraSquads() == 2 && OptionsSquadsPerWave() == 2,
          "heavySeaf=heavy sets support=1, extra=2 while keeping constant=0!");

    CHECK(OptionsTankHunters() == 1 && g_bridge_vals[2] == 1, "support enables targeting without a menu");
    CHECK(write_file_mtime(host_json, "{\"format\":1,\"heavySeaf\":\"standard\"}", t0 + 10000000ULL), "standard preset");
    OptionsMenuPoll(1.5f);
    CHECK(!OptionsTankHunters() && !g_bridge_vals[2], "standard resets automatic targeting");
    CHECK(write_file_mtime(host_json, "{\"format\":1,\"heavySeaf\":\"constant\"}", t0 + 20000000ULL), "constant preset");
    OptionsMenuPoll(1.5f);
    CHECK(OptionsTankHunters() && g_bridge_vals[2], "constant enables targeting");

    /* Live in-game MODS page edit via HeavySeafMenu.values with newer mtime (t0 + 40s) */
    CHECK(write_file_mtime(g_bridge_path, "constant=0\nsupport_squads=0\ntank_hunters=0\ninterval_seconds=180\nsquads_per_wave=3\n", t0 + 400000000ULL),
          "write newer session bridge edit");
    OptionsMenuPoll(1.5f);
    CHECK(OptionsWaveIntervalMs() == 180000 && OptionsSquadsPerWave() == 3, "session bridge edit applied");

    /* Older host options write (t0 + 20s < t0 + 40s) must NOT overwrite session edit */
    CHECK(write_file_mtime(host_json, "{\"format\":1,\"chaosIntensity\":\"standard\",\"heavySeaf\":\"constant\",\"fasterCorpseCleanup\":true}", t0 + 200000000ULL),
          "write stale host options");
    OptionsMenuPoll(1.5f);
    CHECK(OptionsConstant() == 0 && OptionsWaveIntervalMs() == 180000, "newer session edit wins over older host options");

    /* Newer Launcher Apply (t0 + 80s > t0 + 40s) -> "constant" activates constant=1! */
    CHECK(write_file_mtime(host_json, "{\"format\":1,\"chaosIntensity\":\"standard\",\"heavySeaf\":\"constant\",\"fasterCorpseCleanup\":true}", t0 + 800000000ULL),
          "write newer host options constant");
    OptionsMenuPoll(1.5f);
    CHECK(OptionsConstant() == 1 && OptionsSupportSquads() == 1 && OptionsSquadsPerWave() == 1 && OptionsWaveIntervalMs() == 90000,
          "newer Launcher Apply enables constant mode");

    CHECK(!OptionsTankHunters() && !g_bridge_vals[2], "session targeting opt-out survives newer launcher preset");

    /* Verify Clone Wars Grand Army preset ("heavySeaf":"clone-wars") -> 1-slot native 116u squads (support=0), 24s cadence, ceiling clamped <= 96, extra_squads=0 (SquadStep=0) */
    CHECK(write_file_mtime(host_json, "{\"format\":1,\"theaterPreset\":\"clone-wars\",\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"fasterCorpseCleanup\":true,\"seafWaveCeiling\":200}", t0 + 900000000ULL),
          "write clone-wars host options");
    OptionsMenuPoll(1.5f);
    CHECK(OptionsConstant() == 1 && OptionsSupportSquads() == 0 && OptionsCloneWars() == 1 &&
          OptionsSquadsPerWave() == 2 && OptionsWaveIntervalMs() == 24000 &&
          OptionsWaveCeiling() == 96 && OptionsExtraSquads() == 0 && SquadStep() == 0,
          "clone-wars preset configures 24s 2-squad native 116u Clone Trooper drops with bounded ceiling=96 and extra_squads=0");
    {
        unsigned saved_mask = g_session_edit_mask;
        g_session_edit_mask = 0u;
        CHECK(write_file_mtime(host_json, "{\"format\":1,\"theaterPreset\":\"clone-wars\",\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"fasterCorpseCleanup\":true,\"seafWaveCeiling\":200}", t0 + 910000000ULL),
              "reload clone-wars without session opt-out");
        OptionsMenuPoll(1.5f);
        CHECK(OptionsTankHunters() == 1 && g_bridge_vals[2] == 1,
              "clone-wars enables Tank Hunter heavy targeting by default for native 116u Tank Hunter drops");
        g_session_edit_mask = saved_mask;
        g_tank_hunters = 0;
        BridgeWrite();
    }

    /* Exercise the production admission gate, including every failed census read. */
    memset(g_factory_obj + 0xF32F18u, 0, 2048u * 24u);
    verify_walking_aliases();
    verify_shuttle_headroom();
    verify_steering_admission();
    memset(g_factory_obj + 0xF32F18u, 0, 2048u * 24u);
    CHECK(HeavyCanAdmitSeafSpawn(g_fake_game, 24, NULL, NULL, NULL) == 1, "empty EntityManager admits a shuttle");
    CHECK(HeavyCanAdmitSeafSpawn(0u, 24, NULL, NULL, NULL) == 0, "null game base fails closed");
    g_mock_fail_factory_read = 1;
    CHECK(HeavyCanAdmitSeafSpawn(g_fake_game, 24, NULL, NULL, NULL) == 0, "failed factory pointer read fails closed");
    g_mock_fail_factory_read = 0;
    g_mock_fail_invalid_read = 1;
    CHECK(HeavyCanAdmitSeafSpawn(g_fake_game, 24, NULL, NULL, NULL) == 0, "failed sentinel read fails closed");
    g_mock_fail_invalid_read = 0;
    g_mock_fail_desc_read = 1;
    CHECK(HeavyCanAdmitSeafSpawn(g_fake_game, 24, NULL, NULL, NULL) == 0, "failed descriptor bulk read fails closed");
    g_mock_fail_desc_read = 0;
    for (uint32_t i = 0; i < 510u; ++i) {
        uint64_t res = 0x0002BA767DF856F3ULL;
        uint32_t eid = 1000u + i;
        memcpy(g_factory_obj + 0xF32F18u + (size_t)i * 24u + 0u, &res, 8);
        memcpy(g_factory_obj + 0xF32F18u + (size_t)i * 24u + 8u, &eid, 4);
    }
    CHECK(HeavyCanAdmitSeafSpawn(g_fake_game, 24, NULL, NULL, NULL) == 0, "510 walking AI units blocks SEAF spawn before GwNav::Bot 1,024 pool");
    HeavyClearInflightSeaf();
    init_mock_world();

    /* Restore constant mode for the wave-1 landing gate assertions below */
    CHECK(write_file_mtime(host_json, "{\"format\":1,\"chaosIntensity\":\"standard\",\"heavySeaf\":\"constant\",\"fasterCorpseCleanup\":true}", t0 + 1000000000ULL),
          "restore constant mode for landing gate test");
    OptionsMenuPoll(1.5f);
    CHECK(OptionsCloneWars() == 0 && OptionsWaveCeiling() == 24 && SquadStep() == 0,
          "reverting from clone-wars to constant keeps standard ceiling=24 and extra_squads=0");

    CHECK(OptionsSmarterSeaf() == 1, "old five-field bridge and INI retain default steering");
    /* 3. Positive Mission-Ground Landing Gate & Stale Ship-Spawn Immunity + 10-arg 0x6ABDB0 ABI */
    /* On ship (state=HF_STATE_SHIP) with player life==3 (reproducing stale ship spawn!): */
    g_mock_state = HF_STATE_SHIP;
    g_mock_mission_mode = 1u;
    g_mock_player_life = 3u;
    g_test_now_ms_override = 100000ULL;
    Tick(fake_mod, 2.5f, NULL);
    CHECK(g_landing_gate.landed == 0 && g_activate_calls == 0, "ship state keeps landed=0 despite life==3");

    /* Enter HF_STATE_MISSION while still dropping in Hellpod (mission_mode != 3 -> not on ground yet) */
    g_mock_state = HF_STATE_MISSION;
    g_mock_mission_mode = 2u; /* Hellpod drop, not ground mode 3 */
    g_test_now_ms_override = 105000ULL;
    Tick(fake_mod, 2.5f, NULL);
    g_test_now_ms_override = 108000ULL;
    Tick(fake_mod, 2.5f, NULL); /* ArmMission succeeds here, 6.7s before ground control! */
    g_test_now_ms_override = 125000ULL; /* +20s in Hellpod/cutscene -> STILL must NOT dispatch! */
    Tick(fake_mod, 2.5f, NULL);
    CHECK(g_landing_gate.landed == 0 && g_activate_calls == 0,
          "zero automatic dispatches before positive mission-ground host presence (fixes historical r4 bug!)");

    /* Host lands on mission ground at t = 130,000 ms (mode == 3, slot 2 local peer alive) */
    g_mock_mission_mode = 3u;
    g_test_now_ms_override = 130000ULL;
    Tick(fake_mod, 2.5f, NULL);
    CHECK(g_landing_gate.landed == 1 && g_landing_gate.grace_ready == 0 && g_activate_calls == 0,
          "landing gate armed at t=130000ms, holding during 15s grace");

    /* At +14,900 ms (144,900 ms) -> still inside 15s grace -> 0 dispatches! */
    g_test_now_ms_override = 144900ULL;
    Tick(fake_mod, 2.5f, NULL);
    CHECK(g_landing_gate.grace_ready == 0 && g_activate_calls == 0, "holds strictly through 14.9s");

    /* At +15,000 ms (145,000 ms) with poisoned stack -> dispatches wave 1 via 10-arg 0x6ABDB0! */
    poison_stack();
    g_test_now_ms_override = 145000ULL;
    Tick(fake_mod, 2.5f, NULL);
    CHECK(g_landing_gate.grace_ready == 1 && g_activate_calls == 1u,
          "wave 1 dispatches cleanly after 15,000 ms post-landing grace");
    CHECK(g_last_element == -1 && g_last_thrower == 0x77u && g_last_type == 116u,
          "slot-2 local host owner (0x77) and stratagem 116 passed accurately");
    CHECK(g_last_s7 == 0ULL && g_last_s8 == 0ULL && g_last_s9 == 0ULL && g_last_s10 == 0ULL,
          "all 4 tail stack/register args (s7..s10) deterministically zeroed despite poisoned caller stack!");

    /* A one-frame owner change must fence pending work before the 250 ms
     * director throttle. Seed both source caches, one beacon and a flight. */
    g_heavy_auto_sources[0]=CaSourceCache{110000,123,1};
    g_heavy_auto_sources[1]=CaSourceCache{120000,456,2};
    g_call_left=2;g_have_beacon=1;g_recent_seaf_count=1;
    g_wave_plan.BeginTurn(240000, 17, 18, 0, 116u, true);
    g_manual_plan.BeginTurn(240000, 17, 18, 1, 116u, false);
    g_wave_plan.next=40;
    g_manual_plan.next=8;
    g_manual_plan.wait_for_service=g_manual_plan.provisional_used=true;
    g_inflight_shuttles[0].remaining_troops=6;
    g_mock_role=HF_SESSION_JOINER;
    Tick(fake_mod,0.001f,NULL);
    CHECK(!g_heavy_auto_sources[0].entity && !g_heavy_auto_sources[1].entity &&
          !g_heavy_auto_sources[0].cursor && !g_heavy_auto_sources[1].cursor,
          "1ms demotion forgets both old source identities and scan positions");
    CHECK(!g_wave_plan.Pending() && !g_manual_plan.Pending() && !g_manual_plan.provisional_used &&
          !g_wave_plan.owner && !g_manual_plan.character, "1ms demotion discards both landing cursors");
    CHECK(!g_call_left && !g_have_beacon && !g_recent_seaf_count &&
          !g_inflight_shuttles[0].remaining_troops && !g_landing_gate.landed,
          "1ms demotion fences outgoing beacon, landing, cull and inflight work");
    /* Joiner check: demote HOST -> JOINER -> resets gate & performs zero dispatches */
    g_mock_role = HF_SESSION_JOINER;
    g_test_now_ms_override = 250000ULL;
    Tick(fake_mod, 2.5f, NULL);
    CHECK(g_landing_gate.landed == 0 && g_activate_calls == 1u, "HF_SESSION_JOINER resets gate and dispatches nothing");

    /* Mission exit (state 4 -> 5) resets landing gate cleanly */
    g_mock_role = HF_SESSION_SOLO;
    g_mock_state = 5u;
    g_test_now_ms_override = 255000ULL;
    Tick(fake_mod, 2.5f, NULL);
    CHECK(g_landing_gate.landed == 0 && g_landing_gate.grace_ready == 0, "state != HF_STATE_MISSION resets landed=0");

    /* Synchronous world change during an automatic dispatch. Its return
     * must not publish the old mission's reservation into the next one. */
    g_mock_state=HF_STATE_MISSION;
    g_test_now_ms_override=258000ULL;
    Tick(fake_mod,0.5f,NULL);
    g_test_now_ms_override=261000ULL;
    Tick(fake_mod,0.5f,NULL);
    g_test_return_during_activation=true;
    g_test_now_ms_override=276000ULL;
    Tick(fake_mod,0.5f,NULL);
    CHECK(!g_test_return_during_activation && g_activate_calls==2u && !HeavySiteSearchBusy,
          "rapid exit and entry ran inside one automatic dispatch");
    CHECK(!g_inflight_shuttles[0].remaining_troops && g_inflight_last_living<0,
          "old dispatch result cannot reserve after mission identity changes");
    g_mock_state=HF_STATE_SHIP;
    Tick(fake_mod,0.5f,NULL);
    HeavyResetCallSession();

    /* 4. Verify 1-unit/tick synchronous equip pacing & QPC breadcrumbs */
    unsigned equipped_slots = 0;
    for (unsigned frame = 0; frame < 6u; ++frame) {
        HeavyEquipBeginFrame();
        unsigned equipped_this_frame = 0;
        /* Simulate 2 concurrent 6-passenger shuttles trying to equip all 6 soldiers in one tick */
        for (unsigned attempt = 0; attempt < 12u; ++attempt) {
            if (HeavyEquipConsumeOne()) {
                unsigned bc = HeavyBreadcrumbEnter(HEAVY_BC_POOL_EQUIP, 900u, 1000u + equipped_slots, equipped_slots);
                double dt_ms = HeavyBreadcrumbLeave(bc, 1);
                CHECK(dt_ms >= 0.0, "QPC breadcrumb duration non-negative");
                ++equipped_this_frame;
                ++equipped_slots;
            }
        }
        CHECK(equipped_this_frame == 1u, "strictly 1 soldier unit equipped per game frame");
    }
    CHECK(equipped_slots == 6u, "6-passenger squad completes cleanly across 6 frames");

    unsigned bc_count = 0, bc_head = 0;
    const HeavyBreadcrumb* ring = HeavyBreadcrumbRing(&bc_count, &bc_head);
    CHECK(ring != NULL && bc_count >= 7u, "breadcrumb ring recorded CallSeaf + 6 soldier equips without disk flush");

    /* 4a. rev2 P1-4: giving up on the SEAF template (g_squad 3) never strands this mod's numbers in it. Before the
     *     latch the native 12/18, 10/18 go back; when that write fails too, the ship and the loss of the host role
     *     keep trying, while g_squad stays 3. */
    {
        auto tpl_is = [](uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
            uint32_t v[4];
            memcpy(&v[0], g_seaf_template + 12u, 4u); memcpy(&v[1], g_seaf_template + 16u, 4u);
            memcpy(&v[2], g_seaf_template + 40u, 4u); memcpy(&v[3], g_seaf_template + 44u, 4u);
            return v[0] == a && v[1] == b && v[2] == c && v[3] == d;
        };
        auto applied_is = [](uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
            return g_applied_vals[0] == a && g_applied_vals[1] == b && g_applied_vals[2] == c && g_applied_vals[3] == d;
        };
        auto gate = [&]() {
            init_mock_world();
            g_mock_log_count = 0u;
            g_mock_cas_pass = g_mock_cas_refuse = 0u;
            g_tpl = (uintptr_t)g_seaf_template;
            g_squad = 1;
            SyncTemplateState(g_tpl, 0, 1, 0);
            return g_squad == 2 && tpl_is(0u, 0u, 0u, 0u) && applied_is(0u, 0u, 0u, 0u);
        };
        g_mock_role = HF_SESSION_SOLO;

        /* (1) A write fails midway (6 over the first 0 applies, the second is refused): no half-written cap and no
         *     closed gate is left behind. */
        CHECK(gate(), "P1-4: the gate closes native drops (0/0, 0/0) before the failing write");
        g_mock_cas_pass = 1u; g_mock_cas_refuse = 1u;
        SyncTemplateState(g_tpl, 1, 0, 1); /* wants 6/6, 16/24 */
        CHECK(g_mock_cas_refuse == 0u && mock_logs_contain("did not apply"), "P1-4: the second template write was refused");
        CHECK(g_squad == 3 && tpl_is(12u, 18u, 10u, 18u) && applied_is(12u, 18u, 10u, 18u),
              "P1-4: a failed template write restores native 12/18, 10/18 before latching g_squad = 3");
        CHECK(mock_logs_contain("native defaults 12/18, admission 10/18 put back"), "P1-4: the restore before the latch is logged");

        /* (2) Every write refused: latched with the gate still closed; the ship puts the native caps back. */
        CHECK(gate(), "P1-4: gate closed again");
        g_mock_cas_refuse = 1000u;
        SyncTemplateState(g_tpl, 0, 0, 0);
        CHECK(g_squad == 3 && tpl_is(0u, 0u, 0u, 0u) && applied_is(0u, 0u, 0u, 0u),
              "P1-4: with every write refused the latch still holds this mod's closed gate");
        CHECK(mock_logs_contain("could not be put back yet"), "P1-4: the failed restore is logged once");
        g_mock_state = HF_STATE_SHIP;
        g_test_now_ms_override = 280000ULL;
        Tick(fake_mod, 2.5f, NULL);
        CHECK(g_squad == 3 && tpl_is(0u, 0u, 0u, 0u), "P1-4: a ship retry that is refused changes nothing");
        g_mock_cas_refuse = 0u;
        g_test_now_ms_override = 281000ULL;
        Tick(fake_mod, 2.5f, NULL);
        CHECK(tpl_is(0u, 0u, 0u, 0u), "P1-4: ship retries are at most every 2 s");
        g_test_now_ms_override = 282000ULL;
        Tick(fake_mod, 2.5f, NULL);
        CHECK(g_squad == 3 && tpl_is(12u, 18u, 10u, 18u) && applied_is(12u, 18u, 10u, 18u),
              "P1-4: ship state restores native 12/18, 10/18 while g_squad == 3");
        memset(g_seaf_template + 12u, 0, 8u);
        g_test_now_ms_override = 285000ULL;
        Tick(fake_mod, 2.5f, NULL);
        CHECK(g_squad == 3 && tpl_is(0u, 0u, 10u, 18u), "P1-4: once restored, a given-up template is no longer written");

        /* (3) Numbers this mod did not write are left alone; its own closed per-drop gate beside them is not. */
        CHECK(gate(), "P1-4: gate closed a third time");
        { uint32_t other[2] = {7u, 9u}; memcpy(g_seaf_template + 40u, other, 8u); }
        SyncTemplateState(g_tpl, 0, 0, 0);
        CHECK(g_squad == 3 && tpl_is(12u, 18u, 7u, 9u) && mock_logs_contain("SEAF cap left alone"),
              "P1-4: unexpected admission 7/9 is left alone while this mod's 0/0 per drop returns to 12/18");
        g_test_now_ms_override = 288000ULL;
        Tick(fake_mod, 2.5f, NULL);
        CHECK(g_squad == 3 && tpl_is(12u, 18u, 7u, 9u), "P1-4: the ship never overwrites numbers this mod did not write");

        /* (4) Latched in a mission with the gate closed: the mission leaves it alone, losing the host role restores. */
        CHECK(gate(), "P1-4: gate closed a fourth time");
        g_mock_cas_refuse = 1000u;
        SyncTemplateState(g_tpl, 0, 0, 0);
        g_mock_cas_refuse = 0u;
        g_mock_state = HF_STATE_MISSION;
        g_mock_mission_mode = 3u;
        g_mock_player_life = 3u;
        g_test_now_ms_override = 291000ULL;
        Tick(fake_mod, 0.5f, NULL);
        CHECK(g_squad == 3 && tpl_is(0u, 0u, 0u, 0u), "P1-4: a given-up template is not managed during the mission");
        g_mock_role = HF_SESSION_JOINER;
        g_test_now_ms_override = 292000ULL;
        Tick(fake_mod, 0.5f, NULL);
        CHECK(g_squad == 3 && tpl_is(12u, 18u, 10u, 18u) && mock_logs_contain("host role lost"),
              "P1-4: losing the host role restores native 12/18, 10/18 while g_squad == 3");
        g_mock_role = HF_SESSION_SOLO;
        g_mock_state = HF_STATE_SHIP;
        g_test_now_ms_override = 293000ULL;
        Tick(fake_mod, 2.5f, NULL);

        /* (5) Transient ApiRd failure after gating to 0/0, 0/0 preserves g_tpl and g_applied_vals while latching
         *     g_squad = 3, allowing ship-return and host-loss recovery to restore 12/18, 10/18 once readable again. */
        CHECK(gate(), "P1-4: gate closed before transient template read failure");
        g_mock_fail_template_read = 1;
        SyncTemplateState(g_tpl, 0, 0, 0);
        CHECK(g_squad == 3 && g_tpl == (uintptr_t)g_seaf_template &&
              tpl_is(0u, 0u, 0u, 0u) && applied_is(0u, 0u, 0u, 0u) &&
              mock_logs_contain("could not be read"),
              "P1-4: transient template read failure latches g_squad = 3 while preserving g_tpl and applied 0/0, 0/0");
        g_mock_state = HF_STATE_SHIP;
        g_test_now_ms_override = 295000ULL;
        Tick(fake_mod, 2.5f, NULL);
        CHECK(g_squad == 3 && g_tpl == (uintptr_t)g_seaf_template && tpl_is(0u, 0u, 0u, 0u),
              "P1-4: ship retry while template remains unreadable keeps g_tpl armed");
        g_mock_fail_template_read = 0;
        g_test_now_ms_override = 297000ULL;
        Tick(fake_mod, 2.5f, NULL);
        CHECK(g_squad == 3 && tpl_is(12u, 18u, 10u, 18u) && applied_is(12u, 18u, 10u, 18u),
              "P1-4: ship return restores native 12/18, 10/18 once transient read failure clears");

        CHECK(gate(), "P1-4: gate closed before transient read failure + host-loss recovery");
        g_mock_fail_template_read = 1;
        SyncTemplateState(g_tpl, 0, 0, 0);
        g_mock_state = HF_STATE_MISSION;
        g_mock_mission_mode = 3u;
        g_mock_player_life = 3u;
        g_test_now_ms_override = 298000ULL;
        Tick(fake_mod, 0.5f, NULL);
        g_mock_fail_template_read = 0;
        g_mock_role = HF_SESSION_JOINER;
        g_test_now_ms_override = 300000ULL;
        Tick(fake_mod, 0.5f, NULL);
        CHECK(g_squad == 3 && tpl_is(12u, 18u, 10u, 18u),
              "P1-4: host-loss recovery restores native 12/18, 10/18 after transient read failure clears");
        g_mock_role = HF_SESSION_SOLO;

        /* (6) Genuine framing change when ApiRd succeeds drops g_tpl without claiming stock values. */
        CHECK(gate(), "P1-4: gate closed before framing mismatch");
        g_seaf_template[0] ^= 0xFFu;
        SyncTemplateState(g_tpl, 0, 0, 0);
        CHECK(g_squad == 3 && g_tpl == 0u && applied_is(0u, 0u, 0u, 0u) &&
              mock_logs_contain("does not match the game's framing bytes"),
              "P1-4: genuine framing mismatch drops g_tpl without falsely claiming stock values");
        g_mock_state = HF_STATE_SHIP;
        g_test_now_ms_override = 301000ULL;
        Tick(fake_mod, 2.5f, NULL);
    }

    /* 4b. Verify Difficulty-12 gating of default Clone Wars SEAF drops AND SEAF troop template (D1..11 keep native 12/18, 10/18; D12 raises to 72/78, 70/78; Ship/D5 restores 12/18, 10/18!) */
    init_mock_world();
    g_tpl = (uintptr_t)g_seaf_template;
    g_squad = 1;
    g_applied_step = 0;
    CHECK(write_file_mtime(host_json, "{\"format\":1,\"theaterPreset\":\"clone-wars\",\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"fasterCorpseCleanup\":true,\"seafWaveCeiling\":78}", t0 + 2000000000ULL),
          "write clone-wars options for D10 vs D12 mission gate test");
    OptionsMenuPoll(1.5f);
    g_mock_role = HF_SESSION_SOLO;
    g_mock_state = HF_STATE_SHIP;
    g_test_now_ms_override = 295000ULL;
    Tick(fake_mod, 2.5f, NULL);
    {
        uint32_t tvals[4] = {0};
        memcpy(&tvals[0], g_seaf_template + 12u, 4u);
        memcpy(&tvals[1], g_seaf_template + 16u, 4u);
        memcpy(&tvals[2], g_seaf_template + 40u, 4u);
        memcpy(&tvals[3], g_seaf_template + 44u, 4u);
        CHECK(tvals[0] == 12u && tvals[1] == 18u && tvals[2] == 10u && tvals[3] == 18u,
              "clone-wars preset keeps native 12/18, 10/18 SEAF template on Ship");
    }

    g_mock_state = HF_STATE_MISSION;
    g_mock_mission_mode = 3u;
    g_mock_player_life = 3u;
    g_settings_obj[CD_LG_DIFFICULTY_OFF] = 10u; /* Difficulty 10 (< 12): must NOT auto-dispatch Clone Wars waves OR raise template! */
    g_activate_calls = 0;
    g_test_now_ms_override = 300000ULL;
    Tick(fake_mod, 2.5f, NULL);
    g_test_now_ms_override = 304000ULL;
    Tick(fake_mod, 2.5f, NULL);
    g_test_now_ms_override = 325000ULL;
    Tick(fake_mod, 2.5f, NULL);
    CHECK(g_activate_calls == 0u, "clone-wars preset dispatches ZERO automatic SEAF waves on Difficulty 10");
    {
        uint32_t tvals[4] = {0};
        memcpy(&tvals[0], g_seaf_template + 12u, 4u);
        memcpy(&tvals[1], g_seaf_template + 16u, 4u);
        memcpy(&tvals[2], g_seaf_template + 40u, 4u);
        memcpy(&tvals[3], g_seaf_template + 44u, 4u);
        CHECK(tvals[0] == 12u && tvals[1] == 18u && tvals[2] == 10u && tvals[3] == 18u,
              "clone-wars preset preserves native 12/18, 10/18 SEAF template on Difficulty 10");
    }

    g_settings_obj[CD_LG_DIFFICULTY_OFF] = 12u; /* Difficulty 12: Clone Wars activates 2-squad native 116u wave AND zeroes native modifier-1401 template 0/0, 0/0! */
    g_test_now_ms_override = 330000ULL;
    Tick(fake_mod, 2.5f, NULL);
    g_test_now_ms_override = 333000ULL;
    Tick(fake_mod, 2.5f, NULL);
    CHECK(g_activate_calls == 2u && g_last_type == 116u, "Difficulty 12 dispatches 2-squad Clone Wars Republic SEAF wave");
    {
        uint32_t tvals[4] = {99u, 99u, 99u, 99u};
        memcpy(&tvals[0], g_seaf_template + 12u, 4u);
        memcpy(&tvals[1], g_seaf_template + 16u, 4u);
        memcpy(&tvals[2], g_seaf_template + 40u, 4u);
        memcpy(&tvals[3], g_seaf_template + 44u, 4u);
        CHECK(tvals[0] == 0u && tvals[1] == 0u && tvals[2] == 0u && tvals[3] == 0u,
              "Difficulty 12 Clone Wars (Constant drops=1) zeroes BOTH per_drop (0/0) and admission (0/0) so native modifier 1401 never bursts Pelicans");
    }

    /* Returning to Ship after Difficulty 12 restores SEAF template back to native 12/18, 10/18! */
    g_mock_state = HF_STATE_SHIP;
    g_test_now_ms_override = 336000ULL;
    Tick(fake_mod, 2.5f, NULL);
    {
        uint32_t tvals[4] = {0};
        memcpy(&tvals[0], g_seaf_template + 12u, 4u);
        memcpy(&tvals[1], g_seaf_template + 16u, 4u);
        memcpy(&tvals[2], g_seaf_template + 40u, 4u);
        memcpy(&tvals[3], g_seaf_template + 44u, 4u);
        CHECK(tvals[0] == 12u && tvals[1] == 18u && tvals[2] == 10u && tvals[3] == 18u,
              "returning to Ship after Difficulty 12 restores native 12/18, 10/18 SEAF template");
    }

    /* 4c. Explicit forced 'level12-ultrakill' MUST keep continuous SEAF waves active on Difficulties 1..11 (both default & clone-wars SEAF) */
    g_mock_state = HF_STATE_SHIP;
    g_test_now_ms_override = 340000ULL;
    Tick(fake_mod, 2.5f, NULL);
    init_mock_world();
    CHECK(write_file_mtime(host_json, "{\"format\":1,\"theaterPreset\":\"level12-ultrakill\",\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"fasterCorpseCleanup\":true}", t0 + 3000000000ULL),
          "write forced level12-ultrakill options with clone-wars SEAF");
    OptionsMenuPoll(1.5f);
    g_mock_state = HF_STATE_MISSION;
    g_mock_mission_mode = 3u;
    g_mock_player_life = 3u;
    g_settings_obj[CD_LG_DIFFICULTY_OFF] = 5u; /* Difficulty 5 (< 12) with forced level12-ultrakill! */
    g_activate_calls = 0;
    g_test_now_ms_override = 350000ULL;
    Tick(fake_mod, 2.5f, NULL);
    g_test_now_ms_override = 354000ULL;
    Tick(fake_mod, 2.5f, NULL);
    g_test_now_ms_override = 370000ULL;
    Tick(fake_mod, 2.5f, NULL);
    g_test_now_ms_override = 373000ULL;
    Tick(fake_mod, 2.5f, NULL);
    CHECK(g_activate_calls == 2u && g_last_type == 116u,
          "forced level12-ultrakill preset dispatches 2-squad Clone Wars SEAF waves on Difficulty 5");

    CHECK(write_file_mtime(host_json, "{\"format\":1,\"theaterPreset\":\"level12-ultrakill\",\"chaosIntensity\":\"ultrakill\",\"heavySeaf\":\"standard\",\"fasterCorpseCleanup\":true}", t0 + 4000000000ULL),
          "write forced level12-ultrakill options with standard SEAF");
    OptionsMenuPoll(1.5f);
    {
        int ecw = -1, econ = -1, esq = -1, eiv = -1, eceil = -1;
        OptionsResolveForDifficulty(5, &ecw, &econ, &esq, &eiv, &eceil);
        CHECK(ecw == 0 && econ == 1 && esq == 1 && eiv == 90000,
              "forced level12-ultrakill with heavySeaf=standard still enables continuous SEAF waves on Difficulty 5");
    }

    /* 4d. Review #3 P2: Unrelated menu edits (Tank Hunter toggle via UMM OnChange OR wave interval via bridge)
     *     under default clone-wars preset MUST NOT bypass Difficulty-12 gating on Difficulty 5! */
    init_mock_world();
    g_tpl = (uintptr_t)g_seaf_template;
    g_squad = 1;
    g_applied_step = 0;
    CHECK(write_file_mtime(host_json, "{\"format\":1,\"theaterPreset\":\"clone-wars\",\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"fasterCorpseCleanup\":true,\"seafWaveCeiling\":78}", t0 + 5000000000ULL),
          "write clone-wars options before unrelated menu edit on D5");
    OptionsMenuPoll(1.5f);
    {
        /* Simulate UMM OnChange toggling Tank Hunter (row 2) AND changing wave interval to 60s (row 3) */
        umm_value bval{};
        bval.type = UMM_BOOL;
        bval.u.b = 1;
        OnChange(&g_callback[2], 1, &bval, NULL, NULL, 0, 0);
        umm_value nval{};
        nval.type = UMM_NUM;
        nval.u.n = 60.0;
        OnChange(&g_callback[3], 1, &nval, NULL, NULL, 0, 0);

        /* Also verify HeavySeafMenu.values bridge edit changing interval to 75s while leaving constant=1 untouched */
        CHECK(write_file_mtime(g_bridge_path, "constant=1\nsupport_squads=0\ntank_hunters=1\ninterval_seconds=75\nsquads_per_wave=2\n",
                               MenuNowFileTime100ns() + 50000000ULL),
              "write unrelated bridge interval edit under clone-wars");
        OptionsMenuPoll(1.5f);

        int ecw = -1, econ = -1, esq = -1, eiv = -1, eceil = -1;
        OptionsResolveForDifficulty(5, &ecw, &econ, &esq, &eiv, &eceil);
        CHECK(ecw == 0 && econ == 0 && esq == 1 && eiv == 75000 && eceil == 24 &&
              OptionsEffectiveCloneWars(5) == 0 && SquadStepForDifficulty(5) == 0,
              "unrelated D5 menu edits keep constant=0, clone_wars=0, SquadStep=0 on Difficulty 5");

        /* Run mission Tick on Difficulty 5 past 15s landing grace -> ZERO automatic Clone Wars waves! */
        g_mock_state = HF_STATE_MISSION;
        g_mock_mission_mode = 3u;
        g_mock_player_life = 3u;
        g_settings_obj[CD_LG_DIFFICULTY_OFF] = 5u;
        g_activate_calls = 0;
        g_test_now_ms_override = 400000ULL;
        Tick(fake_mod, 2.5f, NULL);
        g_test_now_ms_override = 404000ULL;
        Tick(fake_mod, 2.5f, NULL);
        g_test_now_ms_override = 425000ULL;
        Tick(fake_mod, 2.5f, NULL);
        CHECK(g_activate_calls == 0u, "unrelated menu edits dispatch ZERO automatic waves on Difficulty 5");

        /* Switching to Difficulty 12 still activates Clone Wars waves while honoring explicit 75s interval edit! */
        OptionsResolveForDifficulty(12, &ecw, &econ, &esq, &eiv, &eceil);
        CHECK(ecw == 1 && econ == 1 && esq == 2 && eiv == 75000 && eceil == 78 &&
              OptionsEffectiveCloneWars(12) == 1 && SquadStepForDifficulty(12) == 0,
              "Difficulty 12 activates Clone Wars (ceiling=78, SquadStep=0) while preserving explicit 75s session interval edit");
        const CdHostOptions saved = g_last_host_opts;
        const unsigned edits = g_session_edit_mask;
        g_session_edit_mask=0;
        g_last_host_opts.heavy_seaf=CD_HEAVY_SEAF_CONSTANT;
        g_last_host_opts.theater_preset=CD_THEATER_CLONE_WARS;
        for(int d=10; d<=12; d++){
            OptionsResolveForDifficulty(d,&ecw,&econ,&esq,&eiv,&eceil);
            CHECK(econ && esq==(d==10?1:2) && eiv==(d==10?90000:d==11?54000:24000)
                  && eceil==(d==10?24:d==11?36:78), "launcher tier cadence and ceiling");
        }
        for (int requested : {-1, 6, 48, 61, 78, 96, 200}) {
            g_last_host_opts.seaf_wave_ceiling = requested;
            OptionsResolveForDifficulty(12,&ecw,&econ,&esq,&eiv,&eceil);
            CHECK(ecw && eceil == (requested < 0 ? 78 : requested < 48 ? 48 : requested > 96 ? 96 : requested),
                  "D12 Clone Wars and Empire use the bounded launcher ceiling");
        }
        g_host_opts_loaded = 0;
        OptionsResolveForDifficulty(12,&ecw,&econ,&esq,&eiv,&eceil);
        CHECK(ecw && eceil == 78, "D12 defaults to 78 without a host file");
        g_host_opts_loaded = 1;
        g_last_host_opts=saved;
        g_session_edit_mask=edits;
    }

    /* 4e. HellForge 0.5.0-beta relocated 4,096-record EntityManager: independent AI and descriptor reserves
     *     and ResolveLivingHostMissionGround at descriptor slot 2,800 (> 2,048). */
    {
        init_mock_world();
        g_mock_state = HF_STATE_MISSION;
        g_mock_mission_mode = 3u;
        g_mock_player_life = 3u;
        g_mock_avatar_hp = 100;
        uint8_t* near_mem = (uint8_t*)calloc(1u, 0x2000000u);
        CHECK(near_mem != NULL, "allocated relocated 4,096-record EM arena for heavy_seaf_test");
        if (near_mem != NULL) {
            memcpy(near_mem, g_factory_obj, sizeof g_factory_obj);
            g_mock_factory_override = (uintptr_t)near_mem;
            g_mock_reloc_em_base = near_mem + 0x1500000u; /* 0x1500000 is divisible by 24 */
            g_mock_reloc_em_bytes = 4096u * 24u;
            g_mock_reloc_em_offset = 0x1500000;
            g_mock_reloc_em_enabled = 1;

            uint32_t inv = 0xFFFFFFFFu;
            for (uint32_t i = 0; i < 4096u; ++i) {
                memcpy(g_mock_reloc_em_base + (size_t)i * 24u + 8u, &inv, 4u);
            }
            /* 480 known walking enemies plus 800 static map objects must allow reinforcements. */
            for (uint32_t i = 0; i < 480u; ++i) {
                uint64_t res = 0x0002BA767DF856F3ULL;
                uint32_t eid = 0x5000u + i;
                memcpy(g_mock_reloc_em_base + (size_t)i * 24u + 0u, &res, 8u);
                memcpy(g_mock_reloc_em_base + (size_t)i * 24u + 8u, &eid, 4u);
            }
            for (uint32_t i = 1000u; i < 1800u; ++i) {
                uint64_t res = 0x123456789ABCDEF0ULL;
                uint32_t eid = 0x6000u + i;
                memcpy(g_mock_reloc_em_base + (size_t)i * 24u, &res, 8u);
                memcpy(g_mock_reloc_em_base + (size_t)i * 24u + 8u, &eid, 4u);
            }
            uint32_t walk = 0u, live = 0u, free_slots = 0u;
            CHECK(HeavyInspectEmAndWalkingAi(g_fake_game, NULL, &free_slots, &live, &walk, NULL) &&
                  walk == 480u && live == 1280u && free_slots == 2816u,
                  "800 map props occupy descriptors but do not consume walking AI headroom");
            CHECK(HeavyCanAdmitSeafSpawn(g_fake_game, 24, NULL, NULL, NULL) == 1,
                  "4,096-slot relocated EM allows wave with 480 walking AI plus 800 props");
            /* Add 30 more walking AI (510 walking AI == HEAVY_MAX_WALKING_AI_GATE -> BLOCK!) */
            for (uint32_t i = 480u; i < 510u; ++i) {
                uint64_t res = 0x0002BA767DF856F3ULL;
                uint32_t eid = 0x5000u + i;
                memcpy(g_mock_reloc_em_base + (size_t)i * 24u + 0u, &res, 8u);
                memcpy(g_mock_reloc_em_base + (size_t)i * 24u + 8u, &eid, 4u);
            }
            CHECK(HeavyCanAdmitSeafSpawn(g_fake_game, 24, NULL, NULL, NULL) == 0,
                  "4,096-slot relocated EM blocks wave at 510 walking AI to protect <1,024 GwNav::Bot ceiling");

            /* Move local host player's network map entry (net_id=0x33 -> char_id=0x555) to relocated slot 2,800 (> 2,048!) */
            uint32_t net_id = 0x33u, slot2800 = 2800u, char_id = 0x555u;
            g_net_map_buckets[(net_id & 15u) * 2u] = net_id;
            g_net_map_buckets[(net_id & 15u) * 2u + 1u] = slot2800;
            uint64_t av_res = 0x4D1C334D294DFA97ULL;
            memcpy(g_mock_reloc_em_base + (size_t)slot2800 * 24u + 0u, &av_res, 8u);
            memcpy(g_mock_reloc_em_base + (size_t)slot2800 * 24u + 8u, &char_id, 4u);
            memcpy(g_mock_reloc_em_base + (size_t)slot2800 * 24u + 16u, &net_id, 4u);

            uint32_t out_owner = 0u, out_char = 0u;
            float out_origin[3] = {0};
            CHECK(ResolveLivingHostMissionGround(g_fake_game, &out_owner, &out_char, out_origin) == 1 && out_char == char_id,
                  "ResolveLivingHostMissionGround resolves local host avatar at relocated descriptor slot 2,800");

            // Check the same limit on high slots. One callback replaces
            // the factory or recycles the next identity in its original slot.
            HeavyClearRecentSeafSpawns();
            static unsigned high_calls, high_change;
            g_test_remove_entity_override=[](void*,uint32_t eid) {
                CHECK(eid==0x9000u+89u-high_calls,"preserve descending order in the high slots");
                if (++high_calls!=1) return;
                if (high_change==1) g_mock_factory_override=0;
                if (high_change==2) {
                    const uint32_t generation=86;
                    memcpy(g_mock_reloc_em_base+4088u*24u+16u,&generation,4);
                }
            };
            for (high_change=0;high_change<3;++high_change) {
                high_calls=0;
                g_mock_factory_override=(uintptr_t)near_mem;
                for (uint32_t j=0;j<90u;++j) {
                    uint8_t* row=g_mock_reloc_em_base+(4000u+j)*24u;
                    const uint32_t id=0x9000u+j;
                    memset(row,0,24u);
                    memcpy(row,&g_seaf_soldier_hashes[j%11u],8u);
                    memcpy(row+8u,&id,4u);
                }
                HeavyCullExcessSeafOnGameThread(g_fake_game,48);
                fprintf(stderr,"BOUND111 high=%u count=%u\n",high_change,high_calls);
                CHECK(high_calls==(high_change ? 1u : 32u),"bounded high-slot cleanup respects ownership");
            }
            g_test_remove_entity_override=NULL;
            g_mock_reloc_em_enabled = 0;
            g_mock_factory_override = 0u;
            g_mock_reloc_em_base = NULL;
            free(near_mem);
        }
    }

    /* 4f. P0 Crash Fix Verification (68476c40 & f0da2ba8):
     *     - Native modifier-1401 Pelican hook (0x94DC20) blocks drops at >= 48 living SEAF OR >= 660 walking AI (including 896!).
     *     - Dynamic template admission (+40/+44) zeroes to 0/0 when gated and restores 40/48 when below.
     *     - Clone Wars D12 7.0s fast landing grace (holds at 6.9s, fires at 7.0s). */
    {
        init_mock_world();
        g_tpl = (uintptr_t)g_seaf_template;
        g_squad = 1;
        g_applied_step = 0;
        g_applied_gate_closed = 0;
        g_native_1401_spawn = NULL;
        g_native_1401_blocked_drops = 0u;
        g_native_1401_allowed_drops = 0u;
        g_mock_orig_1401_calls = 0u;

        CHECK(g_game_loaded_cb != NULL, "HF_EVENT_GAME_LOADED callback registered");
        if (g_game_loaded_cb) g_game_loaded_cb(fake_mod, HF_EVENT_GAME_LOADED, NULL);
        CHECK(g_native_1401_spawn == mock_orig_1401_spawn, "native modifier-1401 Pelican spawner (0x94DC20) hooked cleanly");

        CHECK(write_file_mtime(host_json, "{\"format\":1,\"theaterPreset\":\"clone-wars\",\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"fasterCorpseCleanup\":true}", MenuNowFileTime100ns() + 100000000ULL),
              "write clone-wars options for P0 native-1401 gate & 7s grace test");
        OptionsMenuPoll(1.5f);

        g_mock_role = HF_SESSION_SOLO;
        g_mock_state = HF_STATE_SHIP;
        g_test_now_ms_override = 500000ULL;
        Tick(fake_mod, 2.5f, NULL);

        g_mock_state = HF_STATE_MISSION;
        g_mock_mission_mode = 3u;
        g_mock_player_life = 3u;
        g_settings_obj[CD_LG_DIFFICULTY_OFF] = 12u;
        g_activate_calls = 0u;

        /* Ground entry at 510,000 ms -> ArmMission at 513,000 ms -> +6,900 ms (516,900 ms) still held; +7,000 ms (517,000 ms) fires! */
        g_test_now_ms_override = 510000ULL;
        Tick(fake_mod, 0.5f, NULL);
        g_test_now_ms_override = 513000ULL;
        Tick(fake_mod, 0.5f, NULL);
        g_test_now_ms_override = 516900ULL;
        Tick(fake_mod, 0.5f, NULL);
        CHECK(g_landing_gate.grace_ready == 0 && g_activate_calls == 0u, "Clone Wars 7s grace holds at +6.9s");
/* Exactly one shuttle fits when the manual and automatic requests coincide. */
        {
            const uint32_t previous_type=g_call_type;
            g_call_type=2001u;
            HeavyEnsureSeafSoldierHashes();
            HeavyClearInflightSeaf();
            for (uint32_t i=0;i<42u;++i) {
                uint32_t eid=0x7000u+i;
                mock_map_put(g_transform_buckets, 256, eid, 10+i);
                const float distant[3] = {800.f, 600.f + i, 10.f};
                memcpy(g_transform_rows + (10+i)*0xA4, distant, 12);
                unsigned char* d=g_factory_obj+0xF32F18u+(10u+i)*24u;
                memcpy(d,&g_seaf_soldier_hashes[i%11u],8u);
                memcpy(d+8,&eid,4u);
            }
            HfStratagemEvent call={};
            call.info.kind=HF_ON_STRATAGEM;call.info.size=sizeof call;call.info.update=120;
            call.type=g_call_type;call.thrower=77u;call.position[0]=400.0f;
            OnCallIn(fake_mod,&call.info,NULL);
            CHECK(g_call_left==2 && g_have_beacon,"manual throw queues only the two Heavy follow-ups");
            g_test_now_ms_override=517000ULL;
            g_replay_call=&call;
            Tick(fake_mod,0.5f,NULL);
            g_replay_call=NULL;
            CHECK(g_landing_gate.grace_ready==1 && g_activate_calls==1 && g_call_left==1 && g_call_k==2,
                  "manual occupies the only available shuttle at automatic eligibility");
            OnCallIn(fake_mod,&call.info,NULL);
            CHECK(g_call_left==1 && g_call_k==2,"duplicate before the next tick cannot reload the committed slot");
            HfStratagemEvent newer=call;
            ++newer.info.update;newer.position[0]+=100.0f;
            OnCallIn(fake_mod,&newer.info,NULL);
            CHECK(g_call_left==1 && g_beacon[0]==400.0f,"an overlap cannot replace accepted work");
            CHECK(!HeavyCanAdmitSeafSpawn(g_fake_game,48,NULL,NULL,NULL),"one real admission covers last headroom");
            CHECK(!HeavyTryFollowup(517001ULL,g_fake_game,0,0) && !g_have_beacon && !g_call_left,
                  "blocked second follow-up is terminal without changing admission rules");
            CHECK(!HeavyCanAdmitSeafSpawn(g_fake_game,48,NULL,NULL,NULL),"abandonment leaves committed reservation intact");
            OnCallIn(fake_mod,&call.info,NULL);
            CHECK(!g_have_beacon && g_activate_calls==1,"old update cannot replay after terminal");
            memset(g_factory_obj+0xF32F18u+10u*24u,0,42u*24u);
            HeavyClearInflightSeaf();
            g_activate_calls=0;
            g_wave_sites=0;
            /* Leave the automatic request due. First dispatch without a competing legal call wins. */
            g_test_now_ms_override=517250ULL;
            Tick(fake_mod,0.25f,NULL);
            CHECK(g_activate_calls==1 && g_landing_gate.grace_ready,"automatic service resumes on following director turn");
            call.info.update=122;
            OnCallIn(fake_mod,&call.info,NULL);
            HeavyExpireCall(517250ULL+kHeavyCallWindowMs-1);
            CHECK(g_have_beacon && g_call_left==2,"not expired before the next legal call window");
            HeavyExpireCall(517250ULL+kHeavyCallWindowMs);
            OnCallIn(fake_mod,&call.info,NULL);
            CHECK(!g_have_beacon && !g_call_left,"expiry is terminal even for an exact duplicate");
            call.info.update=123;
            OnCallIn(fake_mod,&call.info,NULL);
            HeavyExpireCall(517249ULL);
            CHECK(!g_have_beacon,"clock rollback abandons unsent follow-ups");
            call.info.update=124;
            OnCallIn(fake_mod,&call.info,NULL);
            g_wave_plan.BeginTurn(517250, 7, 8, 0, 116u, true);
            g_manual_plan.BeginTurn(517250, 7, 8, 1, 116u, false);
            g_manual_plan.next=49;
            g_wave_plan.next=73;
            g_wave_plan.wait_for_service=g_wave_plan.provisional_used=true;
            HeavyClearInflightSeaf();
            HeavyRecordAdmittedSeafShuttle(517250ULL,3);
            g_recent_seaf_count=1;
            InterlockedExchange(&g_seaf_cull_urgent,1);
            HfStateEvent state_edge={};
            state_edge.info.kind=HF_ON_STATE;state_edge.info.size=sizeof state_edge;state_edge.info.update=125;
            state_edge.from=HF_STATE_MISSION;state_edge.to=HF_STATE_SHIP;
            /* The transport subscriber can miss the inactive tick entirely. */
            HeavyLaatNotifySpawn(0xFE11u, HEAVY_LAAT_RES_STRAT116);
            g_tracked_laats[0].state=HEAVY_LAAT_SLOT_CRASHING;
            g_tracked_laats[0].entity=0xFE11u;
            g_tracked_laats[0].resource=HEAVY_LAAT_RES_STRAT116;
            g_tracked_laats[0].manifest_resolved=1;
            g_laat_crash_pub_table.count=1;
            g_laat_crash_pub_table.host_mission_authorized=1;
            InterlockedExchange(&g_laat_crash_pub_active,1);
            const unsigned old_delivery_exits = delivery_exits, old_pool_exits = pool_exits;
            const unsigned old_pool_entries = pool_entries;
            HeavyCallBoundary(fake_mod,&state_edge.info,NULL);
            CHECK(!g_pending_laat_count && g_tracked_laats[0].state==HEAVY_LAAT_SLOT_FREE &&
                  !g_tracked_laats[0].manifest_resolved && crash_table_empty(),
                  "W02: exit withdraws outgoing arrival, crash pose and resolved manifest immediately");
            CHECK(!g_call_left && !g_have_beacon,"world exit abandons pending work before any tick");
            CHECK(!g_wave_plan.Pending() && !g_manual_plan.Pending() && !g_wave_plan.provisional_used,
                  "an exit with no intervening tick retires the pending scan and tentative site");
            CHECK(!g_inflight_shuttles[0].remaining_troops && g_inflight_last_living<0 &&
                  !g_recent_seaf_count && !g_seaf_cull_urgent,
                  "exit retires outgoing reservations and recent IDs without requiring a tick");
            /* Early new-world callbacks can precede their state notification. */
            HeavyRecordAdmittedSeafShuttle(517251ULL,1);
            HeavyLaatNotifySpawn(0xFE11u, HEAVY_LAAT_RES_MOD1401);
            g_recent_seaf_count=1;
            InterlockedExchange(&g_seaf_cull_urgent,1);
            HeavyCallBoundary(fake_mod,&state_edge.info,NULL); /* duplicate exit */
            state_edge.info.update=130;state_edge.from=HF_STATE_SHIP;state_edge.to=HF_STATE_MISSION;
            HeavyCallBoundary(fake_mod,&state_edge.info,NULL);
            call.info.update=126;
            OnCallIn(fake_mod,&call.info,NULL);
            CHECK(!g_have_beacon,"unseen prior-world update cannot be accepted after re-entry");
            call.info.update=130;
            OnCallIn(fake_mod,&call.info,NULL);
            CHECK(g_call_left==2 && g_have_beacon,"a new mission accepts same-frame fresh input");
            g_manual_plan.BeginTurn(517250, 7, 8, 1, 116u, false);
            g_manual_plan.next=13;
            state_edge.info.update=125;state_edge.from=HF_STATE_MISSION;state_edge.to=HF_STATE_SHIP;
            HeavyCallBoundary(fake_mod,&state_edge.info,NULL);
            CHECK(g_call_left==2 && g_manual_plan.next==13,"late old transition cannot clear new ownership");
            CHECK(delivery_exits == old_delivery_exits + 1 && pool_exits == old_pool_exits + 1,
                  "one accepted exit retires both squad paths exactly once before the next tick");
            CHECK(pool_entries == old_pool_entries + 1, "one host re-entry accepts early squad observations");
            CHECK(g_pending_laat_count==1 && g_pending_laat_spawns[0].resource==HEAVY_LAAT_RES_MOD1401,
                  "W02: no-tick re-entry preserves reused ID for the new transport");
            CHECK(g_inflight_shuttles[0].remaining_troops==6 && g_inflight_last_living==1 &&
                  g_recent_seaf_count==1 && g_seaf_cull_urgent,
                  "duplicate exit, fresh entry and stale exit preserve early incoming evidence");
            HeavyClearRecentSeafSpawns();
            HeavyEndCall("end of fixture");
            g_wave_sites=0;
/* Zero is a legal first update. Another owner at exactly the
             * same stamp must survive repeated callback re-entry. */
            HeavyResetCallSession();
            HeavyClearInflightSeaf();
            g_wave_sites=0;
            call.info.update=0;
            call.thrower=111u;
            newer=call;newer.thrower=222u;newer.position[0]=825.0f;
            OnCallIn(fake_mod,&call.info,NULL);
            OnCallIn(fake_mod,&newer.info,NULL);
            OnCallIn(fake_mod,&call.info,NULL);
            CHECK(g_call_left==2 && g_call_waiting==1 && g_call_thrower==111u,"distinct same-update requests queue once each");
            state_edge.info.update=0;state_edge.from=HF_STATE_SHIP;state_edge.to=HF_STATE_MISSION;
            HeavyCallBoundary(fake_mod,&state_edge.info,NULL);
            CHECK(g_call_left==2 && g_call_waiting==1,"a pre-state-signal call belongs to the entering mission");
            const unsigned count_before=g_activate_calls;
            for (unsigned turn=0;turn<4;turn++) {
                g_replay_call=turn<2?&call:&newer;
                CHECK(g_call_thrower==g_replay_call->thrower && g_beacon[0]==g_replay_call->position[0],"each explicit owner keeps the original landing target");
                CHECK(HeavyCanAdmitSeafSpawn(g_fake_game,48,NULL,NULL,NULL),"one admission for one service turn");
                CHECK(HeavyTryFollowup(517250ULL,g_fake_game,1,0),"each turn consumes exactly one eligible follow-up");
                g_replay_call=NULL;
                CHECK(g_activate_calls==count_before+turn+1,"reentrant duplicate cannot redispatch or refill a wave");
            }
            CHECK(!g_have_beacon && !g_call_left && !g_call_waiting,"both explicit waves finish after four unique follow-ups");
            OnCallIn(fake_mod,&call.info,NULL);OnCallIn(fake_mod,&newer.info,NULL);
            CHECK(!g_have_beacon,"interleaved replay after completion is ignored");
            HeavyClearInflightSeaf();
            g_wave_sites=0;
            call.info.update=1;
            OnCallIn(fake_mod,&call.info,NULL);
            g_mock_player_life=2u;
            for (unsigned i=0;i<360;++i) {
                CHECK(!HeavyTryFollowup(517250ULL+250ULL*i,g_fake_game,1,0),"a pre-dispatch wait never consumes an automatic turn");
            }
            CHECK(g_call_left==2 && g_activate_calls==count_before+4u,"a long transient wait creates no reservation or dispatch");
            CHECK(!HeavyTryFollowup(517250ULL+kHeavyCallWindowMs,g_fake_game,1,0) && !g_call_left && !g_have_beacon,
                  "deadline closes even a permanently unavailable owner");
            g_mock_player_life=3u;
            call.info.update=UINT64_MAX;
            OnCallIn(fake_mod,&call.info,NULL);
            CHECK(g_call_left==2,"highest stamp remains representable");
            state_edge.info.update=UINT64_MAX;state_edge.from=HF_STATE_MISSION;state_edge.to=HF_STATE_SHIP;
            HeavyCallBoundary(fake_mod,&state_edge.info,NULL);
            OnCallIn(fake_mod,&newer.info,NULL);
            newer.info.update=UINT64_MAX;
            OnCallIn(fake_mod,&newer.info,NULL);
            CHECK(!g_call_left && !g_have_beacon,"exit cannot wrap the mission floor or accept late input at its stamp");
            HeavyResetCallSession();
            newer.info.update=0;
            OnCallIn(fake_mod,&newer.info,NULL);
            CHECK(g_call_left==2 && g_call_thrower==222u,"fresh session starts at update zero despite prior high-water mark");
            HeavyResetCallSession();
            g_wave_sites=0;
            g_call_type=previous_type;
            g_call_seen=HeavyCallSeen{};g_call_floor=0;
        }

        {
            const unsigned before_calls = g_activate_calls;
            const unsigned before_reports = g_site_reports;
            const ULONGLONG before_time = g_test_now_ms_override;
            HeavyResetCallSession();
            HeavyClearInflightSeaf();

            verify_leader_recovery(fake_mod);
            verify_clock_samples();
            verify_site_report_cap();
            verify_site_allowance();
            verify_adaptive_slices();
            verify_slow_followup();
            verify_expensive_lead_center();
            verify_slow_first_ring();
            verify_repeated_lead_ring();
            verify_blocked_sectors();
            verify_stationary_wave(0);
            verify_stationary_wave(3);
            verify_stationary_wave(4);
            verify_stationary_wave(164);
            verify_stationary_wave(-1);
            verify_stationary_wave(-2);
            verify_automatic_host_clearance();
            verify_moving_wave();
            verify_queued_calls();
            verify_manual_dispatch_expiry();
            verify_custom_queue_site();
            verify_between_services();
            verify_repeated_lead_site();
            verify_lead_scope();

            /* A hit loses its authority if the owner leaves, the mission ends,
             * or the character becomes invalid during the placement query. */
            const unsigned after_sweeps = g_activate_calls;
            for (int action = 1; action <= 5; action += 2) {
                test_site_reset(0);
                test_site_action = action;
                g_test_search_override = test_site_event;
                int spent = 0;
                CHECK(TimedCallSeaf(g_fake_game, 0, 116u, NULL, &spent) == HEAVY_SITE_INVALIDATED && spent,
                      "ineligible late hit cannot activate");
                CHECK(test_landing_n == 1 && !g_wave_plan.Pending() && !g_wave_sites &&
                      !g_have_last_seaf_landing && g_activate_calls == after_sweeps,
                      "invalidated turn retains no site or credit");
                g_mock_role = HF_SESSION_SOLO;
                g_mock_player_life = 3u;
            }
            test_site_reset(0);
            test_site_action = 4;
            g_test_search_override = test_site_event;
            CHECK(TimedCallSeaf(g_fake_game, 0, 116u, NULL) == 0 && test_nested_request == HEAVY_SITE_DEFER &&
                  test_landing_n == 1 && g_activate_calls == after_sweeps + 1u && !HeavySiteSearchBusy,
                  "reentrant work never nests a second probe");

            test_site_reset(-1);
            const unsigned prior = g_activate_calls;
            CHECK(TimedCallSeaf(g_fake_game, 0, 116u, NULL) == HEAVY_SITE_DEFER &&
                  g_wave_plan.Pending() && g_wave_plan.next > 0 && g_wave_plan.next <= 4u,
                  "automatic plan established before a player call");
            const unsigned deferred = g_wave_plan.next;
            const uint64_t version = g_wave_plan.generation;
            HeavyQueuedCall request = {};
            request.stamp = 9;
            request.started = g_test_now_ms_override;
            request.thrower = 500;
            request.beacon[0] = 700.0f;
            request.beacon[1] = 200.0f;
            request.beacon[2] = 40.0f;
            HeavyBeginCall(request);
            test_landing_n = 0;
            test_landing_success = 84;
            for (unsigned i = 0; i < 85u && g_call_left == 2; ++i) {
                const unsigned before = test_landing_n;
                g_test_now_ms_override += 250u;
                CHECK(HeavyTryFollowup(HeavyNowMs(),g_fake_game,1,0), "follow-up consumes this service");
                CHECK(test_landing_n > before && test_landing_n <= before + 4, "bounded manual progress");
                CHECK(g_call_started == request.started && g_call_thrower == request.thrower &&
                      g_call_event == request.stamp && g_beacon[0] == request.beacon[0],
                      "turns preserve the accepted player, beacon and deadline");
                CHECK(g_wave_plan.next == deferred && g_wave_plan.generation == version, "automatic work suspended");
                if (test_landing_n < 85u)
                    CHECK(g_call_left == 2 && g_call_k == 1 && g_wave_sites == 1 && g_activate_calls == prior &&
                          g_manual_plan.Pending() && g_manual_plan.next == test_landing_n &&
                          !g_inflight_shuttles[0].remaining_troops && !g_have_last_seaf_landing,
                          "a manual miss holds both requested squads and reserves nothing");
            }
            verify_landing_order(85u, 0);
            CHECK(!g_manual_plan.Pending() && g_call_left == 1 && g_call_k == 2 && g_wave_sites == 2 &&
                  g_activate_calls == prior + 1 && g_inflight_shuttles[0].remaining_troops == 6,
                  "one legal manual landing commits exactly one shuttle");
            test_landing_n = 0;
            test_landing_success = -1;
            g_test_now_ms_override += 250u;
            CHECK(HeavyTryFollowup(HeavyNowMs(),g_fake_game,1,0) && g_manual_plan.Pending() &&
                  g_manual_plan.next == test_landing_n && g_manual_plan.squad == 2,
                  "last requested squad starts with a fresh ordinal");
            CHECK(!HeavyTryFollowup(HeavyNowMs(),g_fake_game,0,0) && !g_call_left && !g_manual_plan.Pending() &&
                  !g_have_beacon && g_inflight_shuttles[0].remaining_troops == 6 && g_activate_calls == prior + 1,
                  "capacity loss abandons pending work without revoking the committed shuttle");
            CHECK(g_wave_plan.next == deferred && g_wave_plan.generation == version, "waiting wave remains separate");
            CHECK(TimedCallSeaf(g_fake_game,0,116u,NULL) == HEAVY_SITE_DEFER && g_last_site_sample.first == deferred &&
                  g_wave_plan.next > deferred, "automatic wave resumes after the player turn");
            HeavyClearInflightSeaf();

            for (int action = 1; action <= 2; ++action) {
                test_site_reset(0);
                request.started = g_test_now_ms_override;
                ++request.stamp;
                HeavyBeginCall(request);
                test_site_action = action;
                g_test_search_override = test_site_event;
                CHECK(HeavyTryFollowup(HeavyNowMs(),g_fake_game,1,0), "authority change used the manual turn");
                CHECK(!g_call_left && !g_have_beacon && !g_manual_plan.Pending() && !g_have_last_seaf_landing &&
                      !g_inflight_shuttles[0].remaining_troops && g_activate_calls == prior + 1 && test_landing_n == 1,
                      "loss of authority or expiry during a probe cannot reserve or activate");
                g_mock_role = HF_SESSION_SOLO;
            }

            test_site_reset(-1);
            request.started = g_test_now_ms_override;
            ++request.stamp;
            HeavyBeginCall(request);
            for (unsigned i = 0; i < 85u && g_call_left == 2; ++i) {
                g_test_now_ms_override += 250;
                CHECK(HeavyTryFollowup(HeavyNowMs(),g_fake_game,1,0), "even a terminal miss owns its service");
            }
            CHECK(test_landing_n == 85 && g_call_left == 1 && g_call_k == 2 && !g_manual_plan.Pending() &&
                  !g_inflight_shuttles[0].remaining_troops && g_activate_calls == prior + 1,
                  "all candidates must fail before consuming a squad as unplaceable");
            g_test_now_ms_override = request.started + kHeavyCallWindowMs;
            CHECK(!HeavyTryFollowup(HeavyNowMs(),g_fake_game,1,0) && !g_have_beacon && test_landing_n == 85,
                  "a timed out second follow-up cannot use another turn");

            /* A previous automatic wave can fill the shared list before
             * the throw. A new wave can reset it between follow-ups. */
            test_site_reset(0);
            HeavyClearInflightSeaf();
            memset(g_wave_site,0,sizeof g_wave_site);
            g_wave_sites=3;
            request.started=g_test_now_ms_override;
            ++request.stamp;
            HeavyBeginCall(request);
            const unsigned at_throw=g_activate_calls;
            float fixed_site[3];
            memcpy(fixed_site,request.beacon,sizeof fixed_site);
            test_manual_site=fixed_site;
            for (int k=0;k<4;++k) {
                if (k==2) g_wave_sites=0;
                fixed_site[0]=request.beacon[0]+(k==0?0.0f:k==3?40.0f:20.0f);
                test_landing_success=(int)test_landing_n;
                g_test_now_ms_override+=250u;
                CHECK(HeavyTryFollowup(HeavyNowMs(),g_fake_game,1,0),"manual probe owns its turn");
                const unsigned issued=(unsigned)(k+1)/2u;
                CHECK(g_activate_calls==at_throw+issued && g_call_left==2-(int)issued,
                      "own beacon and prior landing stay excluded, exact 20m is admitted");
                if (!(k&1)) CHECK(g_manual_plan.Pending() && !g_have_last_seaf_landing,
                      "an overlapping site cannot consume a squad");
            }
            CHECK(!g_have_beacon && !g_call_waiting,"both eligible follow-ups finish once");
            test_manual_site=NULL;
            HeavyClearInflightSeaf();
            test_site_reset(-1);
            g_activate_calls = before_calls;
            g_test_now_ms_override = before_time;
            g_site_reports = before_reports;
            g_test_site_clock_us = 0;
            g_test_search_override = mock_search_site;
            g_wave_sites = g_have_last_seaf_landing = 0;
            HeavyResetCallSession();
            HeavyClearInflightSeaf();
        }

        /* Under low population (1 player entity), native 1401 Pelican drop is allowed */
        Native1401SpawnDetour(0x1234u, 0u, 0u, 0u);
        CHECK(g_mock_orig_1401_calls == 1u && g_native_1401_blocked_drops == 0u,
              "native 1401 Pelican drop allowed when living_seaf < 78 and walking_ai < 510");

        /* The old 48-troop clamp would block an otherwise legal D12 call here. */
        HeavyEnsureSeafSoldierHashes();
        for (uint32_t i = 0; i < 78u; ++i) {
            if (i == 48u) {
                CHECK(OptionsWaveCeiling() == 78 &&
                      HeavyCanAdmitSeafSpawn(g_fake_game, 78, nullptr, nullptr, nullptr),
                      "48 living SEAF still leave room for a full D12 shuttle");
            }
            uint64_t sres = g_seaf_soldier_hashes[i % 11u];
            uint32_t eid = 0x7000u + i;
            memcpy(g_factory_obj + 0xF32F18u + (size_t)(10u + i) * 24u + 0u, &sres, 8u);
            memcpy(g_factory_obj + 0xF32F18u + (size_t)(10u + i) * 24u + 8u, &eid, 4u);
        }
        Native1401SpawnDetour(0x1234u, 0u, 0u, 0u);
        CHECK(g_mock_orig_1401_calls == 1u && g_native_1401_blocked_drops == 1u,
              "native 1401 Pelican drop blocked synchronously at 78 living SEAF");
        g_test_now_ms_override = 518000ULL;
        Tick(fake_mod, 0.5f, NULL);
        {
            uint32_t adm[2] = {99u, 99u};
            memcpy(&adm[0], g_seaf_template + 40u, 4u);
            memcpy(&adm[1], g_seaf_template + 44u, 4u);
            CHECK(adm[0] == 0u && adm[1] == 0u, "template admission (+40/+44) dynamically clamped to 0/0 at 78 SEAF");
        }

        /* Reproduce tonight's exact crash scenario: 0 SEAF alive, real_em_live = 896 (>= 660 walking AI) -> BLOCKED! */
        memset(g_factory_obj + 0xF32F18u + 10u * 24u, 0, 900u * 24u);
        for (uint32_t i = 0; i < 896u; ++i) {
            uint64_t eres = 0x0002BA767DF856F3ULL;
            uint32_t eid = 0x9000u + i;
            memcpy(g_factory_obj + 0xF32F18u + (size_t)(10u + i) * 24u + 0u, &eres, 8u);
            memcpy(g_factory_obj + 0xF32F18u + (size_t)(10u + i) * 24u + 8u, &eid, 4u);
        }
        Native1401SpawnDetour(0x1234u, 0u, 0u, 0u);
        CHECK(g_mock_orig_1401_calls == 1u && g_native_1401_blocked_drops == 2u,
              "native 1401 Pelican drop blocked synchronously at real_em_live=896 (prevents helldivers2.exe+0x801b03 crash!)");

        /* Corpse wrappers (200 corpses + 350 walking AI = 550 EM >= 510, 350 walking AI < 510 & 550 < 590) do NOT falsely block SEAF drops;
         * under Constant drops=0 (heavySeaf="heavy"), per_drop is capped to 6/6 (1 shuttle) and admission opens to 22/30! */
        CHECK(write_file_mtime(host_json, "{\"format\":1,\"theaterPreset\":\"standard\",\"chaosIntensity\":\"standard\",\"heavySeaf\":\"heavy\",\"fasterCorpseCleanup\":true}", MenuNowFileTime100ns() + 200000000ULL),
              "switch to heavySeaf=heavy (constant=0, extra=2) to verify 6/6 1-shuttle per_drop cap");
        OptionsMenuPoll(1.5f);
        g_settings_obj[CD_LG_DIFFICULTY_OFF] = 10u;
        memset(g_factory_obj + 0xF32F18u + 10u * 24u, 0, 900u * 24u);
        for (uint32_t i = 0; i < 350u; ++i) {
            uint64_t eres = 0x0002BA767DF856F3ULL;
            uint32_t eid = 0x9000u + i;
            memcpy(g_factory_obj + 0xF32F18u + (size_t)(10u + i) * 24u + 0u, &eres, 8u);
            memcpy(g_factory_obj + 0xF32F18u + (size_t)(10u + i) * 24u + 8u, &eid, 4u);
        }
        for (uint32_t i = 0; i < 200u; ++i) {
            uint64_t cres = 0x62928899DAC02979ULL; /* Corpse wrapper */
            uint32_t eid = 0xB000u + i;
            memcpy(g_factory_obj + 0xF32F18u + (size_t)(370u + i) * 24u + 0u, &cres, 8u);
            memcpy(g_factory_obj + 0xF32F18u + (size_t)(370u + i) * 24u + 8u, &eid, 4u);
        }
        g_test_now_ms_override = 519000ULL;
        Tick(fake_mod, 0.5f, NULL);
        Native1401SpawnDetour(0x1234u, 0u, 0u, 0u);
        {
            uint32_t tvals[4] = {0u, 0u, 0u, 0u};
            memcpy(&tvals[0], g_seaf_template + 12u, 4u);
            memcpy(&tvals[1], g_seaf_template + 16u, 4u);
            memcpy(&tvals[2], g_seaf_template + 40u, 4u);
            memcpy(&tvals[3], g_seaf_template + 44u, 4u);
            CHECK(g_mock_orig_1401_calls == 2u && tvals[0] == 6u && tvals[1] == 6u && tvals[2] == 22u && tvals[3] == 30u,
                  "350 walking AI + 200 corpses permits native 1401 Pelican and caps per_drop to 6/6 (1 shuttle) with 22/30 admission");
        }
        /* Restore clone-wars (ceiling=48) for 4g in-flight cargo reservation & #82 excess SEAF culling tests below */
        CHECK(write_file_mtime(host_json, "{\"format\":1,\"theaterPreset\":\"clone-wars\",\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"seafWaveCeiling\":48,\"fasterCorpseCleanup\":true}", MenuNowFileTime100ns() + 300000000ULL),
              "restore clone-wars for 4g & #82 culling tests"); g_settings_obj[CD_LG_DIFFICULTY_OFF] = 12u;
        OptionsMenuPoll(1.5f);

        /* 4g. In-flight Pelican cargo reservation (+6/shuttle, reconciled on troop spawn or 25s expiry, cleared on mission reset):
         *     - 47 living SEAF (< 48 ceiling, < 6 remaining) blocks a new 6-troop shuttle (no overshoot to 53!)
         *     - 42 living SEAF admits 1st shuttle (42 + 6 == 48), blocks 2nd in-flight shuttle (42 + 6 + 6 > 48),
         *       expires after 25s if unloaded=0, reconciles immediately when 6 troops spawn, and clears on SHIP reset. */
        HeavyClearInflightSeaf();
        memset(g_factory_obj + 0xF32F18u + 10u * 24u, 0, 900u * 24u);
        for (uint32_t i = 0; i < 47u; ++i) {
            uint64_t sres = g_seaf_soldier_hashes[i % 11u];
            uint32_t eid = 0x7200u + i;
            memcpy(g_factory_obj + 0xF32F18u + (size_t)(10u + i) * 24u + 0u, &sres, 8u);
            memcpy(g_factory_obj + 0xF32F18u + (size_t)(10u + i) * 24u + 8u, &eid, 4u);
        }
        g_test_now_ms_override = 520000ULL;
        unsigned orig_before_47 = g_mock_orig_1401_calls;
        Native1401SpawnDetour(0x1234u, 0u, 0u, 0u);
        CHECK(g_mock_orig_1401_calls == orig_before_47,
              "47 living SEAF with 48 ceiling blocks 6-troop Pelican to prevent overshoot above 48");

        /* Drop 5 casualties -> 42 living SEAF: 1st Pelican admitted (42 + 6 == 48), 2nd in-flight Pelican blocked! */
        memset(g_factory_obj + 0xF32F18u + (10u + 42u) * 24u, 0, 5u * 24u);
        g_test_now_ms_override = 520500ULL;
        Native1401SpawnDetour(0x1234u, 0u, 0u, 0u);
        CHECK(g_mock_orig_1401_calls == orig_before_47 + 1u,
              "42 living SEAF admits 1st Pelican (42 + 6 == 48)");
        g_test_now_ms_override = 521000ULL;
        Native1401SpawnDetour(0x1234u, 0u, 0u, 0u);
        CHECK(g_mock_orig_1401_calls == orig_before_47 + 1u,
              "2nd Pelican blocked while 1st Pelican's +6 cargo is still in flight");

        /* Advance >= 25s without landing -> reservation expires cleanly so capacity never leaks */
        g_test_now_ms_override = 545600ULL;
        Native1401SpawnDetour(0x1234u, 0u, 0u, 0u);
        CHECK(g_mock_orig_1401_calls == orig_before_47 + 2u,
              "25s in-flight TTL expires unlanded Pelican reservation cleanly");

        /* Unload 6 troopers into EntityManager (42 -> 48), then take 6 casualties (48 -> 42) at +2s (< 25s):
         * spawn reconciliation retires the +6 reservation immediately so next shuttle admits without waiting 25s! */
        for (uint32_t i = 42u; i < 48u; ++i) {
            uint64_t sres = g_seaf_soldier_hashes[i % 11u];
            uint32_t eid = 0x7200u + i;
            memcpy(g_factory_obj + 0xF32F18u + (size_t)(10u + i) * 24u + 0u, &sres, 8u);
            memcpy(g_factory_obj + 0xF32F18u + (size_t)(10u + i) * 24u + 8u, &eid, 4u);
        }
        g_test_now_ms_override = 546000ULL;
        Native1401SpawnDetour(0x1234u, 0u, 0u, 0u);
        CHECK(g_mock_orig_1401_calls == orig_before_47 + 2u,
              "48 landed SEAF reconciles in-flight cargo and still blocks at ceiling");
        memset(g_factory_obj + 0xF32F18u + (10u + 42u) * 24u, 0, 6u * 24u);
        g_test_now_ms_override = 547000ULL;
        Native1401SpawnDetour(0x1234u, 0u, 0u, 0u);
        CHECK(g_mock_orig_1401_calls == orig_before_47 + 3u,
              "after spawn reconciliation + 6 casualties (48 -> 42), next Pelican admits immediately without waiting 25s");

        /* Returning to SHIP must not wait for the 2 second idle interval. */
        g_call_left=2;g_have_beacon=1;
        g_heavy_auto_sources[1]=CaSourceCache{120000,456,2};
        g_mock_state=HF_STATE_SHIP;
        Tick(fake_mod,0.001f,NULL);
        CHECK(!g_call_left && !g_have_beacon && !g_heavy_auto_sources[1].entity &&
              !g_inflight_shuttles[0].remaining_troops,"1ms ship edge closes prior host work");
        HfStratagemEvent stale={};stale.info.kind=HF_ON_STRATAGEM;stale.info.size=sizeof stale;
        const uint32_t saved_call_type=g_call_type;
        g_call_type=2001;
        stale.type=g_call_type;stale.position[0]=100;
        OnCallIn(fake_mod,&stale.info,NULL);
        CHECK(!g_call_left && !g_have_beacon,"late call-in on ship cannot leak into next mission");
        g_mock_state=HF_STATE_MISSION;
        OnCallIn(fake_mod,&stale.info,NULL);
        CHECK(g_call_left==2 && g_have_beacon,"current host call-in still queues two follow-up squads");
        g_call_type=saved_call_type;
        /* Returning to SHIP clears in-flight reservations */
        g_mock_state = HF_STATE_SHIP;
        g_test_now_ms_override = 550000ULL;
        Tick(fake_mod, 2.5f, NULL);
        CHECK(g_inflight_last_living == -1 && g_inflight_shuttles[0].remaining_troops == 0,
              "mission exit to HF_STATE_SHIP clears all in-flight Pelican reservations");

        /* Keep the 42 live troops. Only one six-seat flight fits on each return. */
        const unsigned soak_start = g_checks;
        g_call_type = 2001;
        for (unsigned i = 0; i < 64; ++i) {
            g_mock_role = HF_SESSION_HOST;
            g_mock_state = HF_STATE_MISSION;
            g_test_now_ms_override += 8;
            HfStateEvent edge = {{sizeof(edge), HF_ON_STATE, g_call_floor + 1}, HF_STATE_SHIP, HF_STATE_MISSION};
            HeavyCallBoundary(fake_mod, &edge.info, nullptr);
            Tick(fake_mod, 0.001f, nullptr);
            unsigned flights = g_mock_orig_1401_calls;
            Native1401SpawnDetour(0x1234u, 0u, 0u, 0u);
            CHECK(g_mock_orig_1401_calls == flights + 1 && g_inflight_shuttles[0].remaining_troops == 6,
                  "new mission admits its first flight");
            Native1401SpawnDetour(0x1234u, 0u, 0u, 0u);
            CHECK(g_mock_orig_1401_calls == flights + 1, "second flight would exceed the troop ceiling");
            stale.info.update = edge.info.update + 1;
            OnCallIn(fake_mod, &stale.info, nullptr);
            CHECK(g_have_beacon && g_call_left == 2, "new call accepted despite reused thrower");
            if (i & 1) {
                g_mock_role = HF_SESSION_JOINER;
                Tick(fake_mod, 0.001f, nullptr);
                CHECK(!g_have_beacon && !g_call_left && g_inflight_last_living == -1, "demotion cancels host work");
                OnCallIn(fake_mod, &stale.info, nullptr);
                CHECK(!g_have_beacon && !g_call_left, "joiner cannot queue a call");
                g_mock_role = HF_SESSION_HOST;
                Tick(fake_mod, 0.001f, nullptr);
                OnCallIn(fake_mod, &stale.info, nullptr);
                CHECK(!g_have_beacon && !g_call_left, "promotion cannot replay a cancelled call");
                ++stale.info.update;
                OnCallIn(fake_mod, &stale.info, nullptr);
                CHECK(g_have_beacon && g_call_left == 2, "promoted host accepts a fresh call");
            }
            g_mock_state = HF_STATE_SHIP;
            edge.from = HF_STATE_MISSION;
            edge.to = HF_STATE_SHIP;
            edge.info.update = stale.info.update + 1;
            HeavyCallBoundary(fake_mod, &edge.info, nullptr);
            Tick(fake_mod, 0.001f, nullptr);
            OnCallIn(fake_mod, &stale.info, nullptr);
            CHECK(!g_have_beacon && !g_call_left, "ship rejects stale beacon and clears pending calls");
            for (const auto& flight : g_inflight_shuttles)
                CHECK(!flight.remaining_troops && !flight.bound_entity && !flight.expires_ms, "no retained flight");
        }
        g_call_type = saved_call_type;
        g_mock_role = HF_SESSION_SOLO;
        printf("SEAF soak 64 missions, %u checks\n", g_checks - soak_start);

        /* 4h. #82 Game-Thread Excess SEAF Culling via RemoveEntity (0xFDC310):
         *     - Spawning 54 SEAF soldiers (> 48 ceiling) triggers urgent next-frame cull of 6 newest soldiers -> 48 left!
         *     - Surging walking_ai to 705 (>= 700) culls SEAF soldiers immediately on game thread! */
        static unsigned s_mock_removed_seaf = 0u;
        static uint32_t s_last_removed_eid = 0u;
        static unsigned s_cull_edge;
        static unsigned s_inner_removals;
        struct LocalRemoveHook {
            static void call(void* em_root, uint32_t eid) {
                if (em_root == (void*)g_factory_obj && eid != 0u) {
                    ++s_mock_removed_seaf;
                    s_last_removed_eid = eid;
                    const unsigned edge=s_cull_edge;
                    s_cull_edge=0;
                    if (edge==1) {
                        HfStateEvent e={};
                        e.info.kind=HF_ON_STATE; e.info.size=sizeof e; e.info.update=g_call_floor+1;
                        e.from=HF_STATE_MISSION; e.to=HF_STATE_SHIP;
                        HeavyCallBoundary(g_mod,&e.info,NULL);
                        ++e.info.update; e.from=HF_STATE_SHIP; e.to=HF_STATE_MISSION;
                        HeavyCallBoundary(g_mod,&e.info,NULL);
                    } else if (edge==2) {
                        g_mock_role=HF_SESSION_JOINER;
                    } else if (edge==3) {
                        g_mock_fail_factory_read=1;
                    } else if (edge==4) {
                        // Same numeric ID, different actor on the next descriptor.
                        const uint64_t replacement=0x0002BA767DF856F3ULL;
                        memcpy(g_factory_obj+0xF32F18u+62u*24u,&replacement,8u);
                    } else if (edge==5 || edge==6) {
                        const unsigned before=s_mock_removed_seaf;
                        if (edge==5) HeavyCullExcessSeafOnGameThread(g_fake_game,48);
                        else Tick(g_mod,0.30f,NULL);
                        s_inner_removals=s_mock_removed_seaf-before;
                    }
                    for (uint32_t s = 0; s < 2048u; ++s) {
                        uint32_t cur = 0u;
                        memcpy(&cur, g_factory_obj + 0xF32F18u + (size_t)s * 24u + 8u, 4u);
                        if (cur == eid) {
                            memset(g_factory_obj + 0xF32F18u + (size_t)s * 24u, 0, 24u);
                            break;
                        }
                    }
                }
            }
        };
        g_test_remove_entity_override = LocalRemoveHook::call;
        g_mock_state = HF_STATE_MISSION;
        g_mock_mission_mode = 3u;
        g_settings_obj[CD_LG_DIFFICULTY_OFF] = 12u;
        memset(g_factory_obj + 0xF32F18u + 10u * 24u, 0, 900u * 24u);
        for (uint32_t i = 0; i < 54u; ++i) {
            uint64_t sres = g_seaf_soldier_hashes[i % 11u];
            uint32_t eid = 0x8100u + i;
            memcpy(g_factory_obj + 0xF32F18u + (size_t)(10u + i) * 24u + 0u, &sres, 8u);
            memcpy(g_factory_obj + 0xF32F18u + (size_t)(10u + i) * 24u + 8u, &eid, 4u);
            if (i >= 48u) {
                HfSpawnEvent sev{};
                sev.info.size = sizeof sev;
                sev.info.kind = HF_ON_SPAWN;
                sev.entity = eid;
                sev.resource = sres;
                sev.authority = 1u;
                OnSeafSpawnWatch(fake_mod, &sev.info, NULL);
            }
        }
        g_test_now_ms_override = 552000ULL;
        // Both recent-first and reverse-order sweeps can lose ownership
        // while the synchronous callback is still on the stack.
        uint8_t* rows=g_factory_obj+0xF32F18u+10u*24u;
        uint8_t original[54*24];
        memcpy(original,rows,sizeof original);
        for (unsigned edge=1;edge<=6;++edge) {
            for (int recent=0;recent<2;++recent) {
                memcpy(rows,original,sizeof original);
                HeavyClearRecentSeafSpawns();
                if (recent) {
                    g_recent_seaf_spawns[0]=0x8134u;
                    g_recent_seaf_spawns[1]=0x8135u;
                    g_recent_seaf_count=2;
                }
                s_mock_removed_seaf=0;
                s_cull_edge=edge;
                HeavyCullExcessSeafOnGameThread(g_fake_game,48);
                g_mock_fail_factory_read=0;
                g_mock_role=HF_SESSION_SOLO;
                fprintf(stderr,"BOUND111 edge=%u recent=%d removals=%u nested=%u\n",
                        edge,recent,s_mock_removed_seaf,s_inner_removals);
                if (edge>=5) {
                    CHECK(!s_inner_removals && s_mock_removed_seaf==6,"nested pressure cannot repeat a removal");
                } else {
                    CHECK(!s_cull_edge && s_mock_removed_seaf==1 && s_last_removed_eid==0x8135u,
                          "retired cull cannot continue after a synchronous ownership change");
                    CHECK(!memcmp(rows+52u*24u+8u,original+52u*24u+8u,16),
                          "next actor remains untouched after retirement");
                }
            }
        }
        // Reproduce a single 49/48 ordinary-service callback. Even when
        // no other removal is due, admission must not resume in a new epoch.
        memcpy(rows,original,49u*24u);
        memset(rows+49u*24u,0,5u*24u);
        HeavyClearRecentSeafSpawns();
        s_cull_edge=1;
        s_mock_removed_seaf=0;
        Tick(fake_mod,0.30f,NULL);
        fprintf(stderr,"BOUND111 regular removals=%u after=%d\n",s_mock_removed_seaf,g_inflight_last_living);
        CHECK(!s_cull_edge && s_mock_removed_seaf==1 && g_inflight_last_living==-1,
              "a retired service must not repopulate admission state");
        memcpy(rows,original,sizeof original);
        s_mock_removed_seaf=0;
        for (unsigned i=48;i<54;++i) {
            HfSpawnEvent incoming{};
            incoming.info.size=sizeof incoming; incoming.info.kind=HF_ON_SPAWN;
            incoming.entity=0x8100u+i; incoming.resource=g_seaf_soldier_hashes[i%11u];
            incoming.authority=1;
            OnSeafSpawnWatch(fake_mod,&incoming.info,NULL);
        }
        Tick(fake_mod, 0.016f, NULL); /* Single 16ms frame (< 0.25s!) must still execute urgent spawn cull! */
        CHECK(s_mock_removed_seaf == 6u && s_last_removed_eid != 0u,
              "#82: urgent game-thread cull removes 6 excess SEAF soldiers (> 48 ceiling) on the very next 16ms frame");

        /* Regression (D12 -> failed difficulty read 0 -> D12):
         * With 78 living allies under the default D12 Clone Wars ceiling (seafWaveCeiling = -1 -> 78),
         * a transient failed difficulty read (0) must preserve the confirmed D12 ceiling (78) across
         * BOTH urgent 16ms and regular 0.30s director ticks instead of falling back to D1 (24). */
        {
            CdHostOptions saved_opts = g_last_host_opts;
            g_last_host_opts.seaf_wave_ceiling = -1;
            memset(g_factory_obj + 0xF32F18u + 10u * 24u, 0, 900u * 24u);
            for (uint32_t i = 0; i < 78u; ++i) {
                uint64_t sres = g_seaf_soldier_hashes[i % 11u];
                uint32_t eid = 0x8200u + i;
                memcpy(g_factory_obj + 0xF32F18u + (size_t)(10u + i) * 24u + 0u, &sres, 8u);
                memcpy(g_factory_obj + 0xF32F18u + (size_t)(10u + i) * 24u + 8u, &eid, 4u);
            }
            HeavyClearRecentSeafSpawns();
            s_mock_removed_seaf = 0u;
            g_settings_obj[CD_LG_DIFFICULTY_OFF] = 12u;
            g_test_now_ms_override = 552500ULL;
            Tick(fake_mod, 0.30f, NULL);
            CHECK(s_mock_removed_seaf == 0u, "D12 confirmed ceiling (78) retains all 78 living allies");

            /* Transient failed difficulty read (0): neither urgent nor regular tick may cull healthy allies! */
            g_settings_obj[CD_LG_DIFFICULTY_OFF] = 0u;
            InterlockedExchange(&g_seaf_cull_urgent, 1);
            Tick(fake_mod, 0.016f, NULL);
            g_test_now_ms_override = 552800ULL;
            Tick(fake_mod, 0.30f, NULL);
            CHECK(s_mock_removed_seaf == 0u, "D12 -> failed read (0) preserves confirmed 78 ceiling across urgent & regular ticks");

            /* Also verify completely unconfirmed mission entry (reset -> diff 0) suspends cap removal while keeping walking-AI limit. */
            HeavyResetConfirmedDifficulty();
            InterlockedExchange(&g_seaf_cull_urgent, 1);
            Tick(fake_mod, 0.016f, NULL);
            g_test_now_ms_override = 552950ULL;
            Tick(fake_mod, 0.30f, NULL);
            CHECK(s_mock_removed_seaf == 0u, "unconfirmed difficulty (0) suspends cap-based ally removal");

            /* Recovery back to D12 -> still 0 removed; restore 48-troop fixture for walking_ai >= 700 check below. */
            g_settings_obj[CD_LG_DIFFICULTY_OFF] = 12u;
            Tick(fake_mod, 0.30f, NULL);
            CHECK(s_mock_removed_seaf == 0u, "D12 -> failed read -> D12 recovery retains all 78 allies");
            g_last_host_opts = saved_opts;
            memset(g_factory_obj + 0xF32F18u + 10u * 24u, 0, 900u * 24u);
            memcpy(rows, original, 48u * 24u);
        }

        /* Add 660 Automaton enemies alongside 45 SEAF -> walking_ai >= 705 (>= 700) -> culls SEAF down below 700! */
        s_mock_removed_seaf = 0u;
        for (uint32_t i = 0; i < 660u; ++i) {
            uint64_t eres = 0x0002BA767DF856F3ULL;
            uint32_t eid = 0xC000u + i;
            memcpy(g_factory_obj + 0xF32F18u + (size_t)(80u + i) * 24u + 0u, &eres, 8u);
            memcpy(g_factory_obj + 0xF32F18u + (size_t)(80u + i) * 24u + 8u, &eid, 4u);
        }
        g_test_now_ms_override = 553000ULL;
        Tick(fake_mod, 0.30f, NULL);
        CHECK(s_mock_removed_seaf >= 12u,
              "#82: walking_ai >= 700 emergency game-thread cull sheds SEAF soldiers via RemoveEntity (0xFDC310)");
        g_test_remove_entity_override = NULL;
    }

    verify_flight_safety(api, fake_mod);
    verify_damage_safety(api, fake_mod);

    /* 5a. Strict Non-Extraction & Vehicle Cargo Exclusion Guard:
     *     - Only 0x3EC790806D0B0540 (Stratagem 116) and 0xA56F9F7E8CD25D04 (Modifier 1401) are shootable.
     *     - Extraction Pelican (0xEF3A4136B21592CB / behaviour 202), Vehicle LAAT/c (0x75BE82ED8592A6B3),
     *       Pelican Chin Turret (0x8365609B35EF6672), and extraction beacons (7, 98, 111, 148) are NEVER touched! */
    {
        g_mock_state = HF_STATE_SHIP;
        g_mock_role = HF_SESSION_SOLO;
        g_test_now_ms_override = 560000ULL;
        Tick(fake_mod, 2.5f, NULL);
        init_mock_world();

        CHECK(HeavyIsShootableSeafLaatResource(HEAVY_LAAT_RES_STRAT116) == 1 &&
              HeavyIsShootableSeafLaatResource(HEAVY_LAAT_RES_MOD1401) == 1,
              "Stratagem-116 and Modifier-1401 SEAF reinforcement shuttles are shootable");
        CHECK(HeavyIsShootableSeafLaatResource(HEAVY_RES_EXTRACTION_PELICAN) == 0 &&
              HeavyIsShootableSeafLaatResource(HEAVY_RES_VEHICLE_TRANSPORT) == 0 &&
              HeavyIsShootableSeafLaatResource(HEAVY_RES_PELICAN_TURRET) == 0 &&
              HeavyIsShootableSeafLaatResource(0ULL) == 0 &&
              HeavyIsShootableSeafLaatResource(0xDB90077E76FAA025ULL) == 0,
              "Extraction Pelican, Vehicle Cargo LAAT/c, Pelican Turret, and other dropships strictly excluded");
        CHECK(HeavyIsExcludedExtractionStratagem(7u) == 1 &&
              HeavyIsExcludedExtractionStratagem(98u) == 1 &&
              HeavyIsExcludedExtractionStratagem(111u) == 1 &&
              HeavyIsExcludedExtractionStratagem(148u) == 1 &&
              HeavyIsExcludedExtractionStratagem(116u) == 0 &&
              HeavyIsExcludedExtractionStratagem(501u) == 0,
              "Extraction stratagem beacons (7, 98, 111, 148) strictly excluded");

        /* Hard shared-record guard: if HealthComponentData ever aliased Extraction Pelican, refuse to write! */
        g_mock_share_ext_hcd = 1;
        HeavyLaatSyncHealthTemplates(1);
        uint32_t ext_armor = 0u;
        int32_t ext_hp = 0;
        memcpy(&ext_hp, g_hcd_extraction + 0x00u, 4u);
        memcpy(&ext_armor, g_hcd_extraction + 0x118u, 4u);
        CHECK(ext_hp == 5000 && ext_armor == 5u,
              "shared-record guard refuses to touch HealthComponentData aliased with Extraction Pelican");
        g_mock_share_ext_hcd = 0;

        CHECK(write_file_mtime(host_json, "{\"format\":1,\"theaterPreset\":\"standard\",\"chaosIntensity\":\"standard\",\"heavySeaf\":\"standard\",\"fasterCorpseCleanup\":true}", MenuNowFileTime100ns() + 400000000ULL),
              "write standard host options for LAAT isolation tests");
        OptionsMenuPoll(1.5f);
        CHECK(OptionsTankHunters() && g_bridge_vals[2], "explicit targeting survives standard preset");

        /* Enter mission as host -> lowers armor on 116 & 1401 ONLY; leaves Extraction & Vehicle records untouched */
        g_mock_state = HF_STATE_MISSION;
        g_mock_mission_mode = 3u;
        g_mock_player_life = 3u;
        g_test_now_ms_override = 565000ULL;
        Tick(fake_mod, 0.05f, NULL);
        {
            uint32_t a116 = 99u, a1401 = 99u, aext = 0u, aveh = 0u, z0_116 = 99u;
            int32_t hp116 = 0, hpext = 0, hpveh = 0;
            float exp116 = 0.0f, expext = 99.0f;
            memcpy(&hp116, g_hcd_strat116 + 0x00u, 4u);
            memcpy(&a116, g_hcd_strat116 + 0x118u, 4u);
            memcpy(&exp116, g_hcd_strat116 + 0x184u, 4u);
            memcpy(&z0_116, g_hcd_strat116 + 0x2CCu + 0x14u, 4u);
            memcpy(&a1401, g_hcd_mod1401 + 0x118u, 4u);
            memcpy(&hpext, g_hcd_extraction + 0x00u, 4u);
            memcpy(&aext, g_hcd_extraction + 0x118u, 4u);
            memcpy(&expext, g_hcd_extraction + 0x184u, 4u);
            memcpy(&hpveh, g_hcd_vehicle + 0x00u, 4u);
            memcpy(&aveh, g_hcd_vehicle + 0x118u, 4u);
            CHECK(hp116 == HEAVY_LAAT_COMBAT_MAX_HP && a116 == 2u && z0_116 == 2u && exp116 == 1.0f && a1401 == 2u,
                  "SEAF LAAT HealthComponentData lowered to armor=2, hp=1800, explosive=1.0 on mission host");
            CHECK(hpext == 5000 && aext == 5u && expext == 0.0f && hpveh == 5000 && aveh == 5u,
                  "Extraction Pelican and Vehicle LAAT/c HealthComponentData remain 100% untouched");
        }

        /* Demoting HOST -> JOINER restores SEAF LAAT HealthComponentData back to vanilla armor=5, hp=5000 */
        g_mock_role = HF_SESSION_JOINER;
        Tick(fake_mod, 0.05f, NULL);
        {
            uint32_t a116 = 0u, a1401 = 0u;
            int32_t hp116 = 0;
            memcpy(&hp116, g_hcd_strat116 + 0x00u, 4u);
            memcpy(&a116, g_hcd_strat116 + 0x118u, 4u);
            memcpy(&a1401, g_hcd_mod1401 + 0x118u, 4u);
            CHECK(hp116 == 5000 && a116 == 5u && a1401 == 5u,
                  "HOST -> JOINER demotion restores SEAF LAAT HealthComponentData");
        }
        g_mock_role = HF_SESSION_SOLO;
        Tick(fake_mod, 0.05f, NULL);

        /* Spawn live Extraction Pelican (0xEF3A4136B21592CB), Vehicle Cargo LAAT/c (0x75BE82ED8592A6B3),
         * AND a shuttle bearing extraction behaviour_id == 202 at critical HP=10 amidst 32 live enemies:
         * ZERO AA bolts, ZERO explosions, ZERO motion edits, ZERO flag edits, and ZERO removals may occur! */
        static unsigned s_excl_removed = 0u;
        static unsigned s_excl_vel = 0u;
        static unsigned s_excl_move = 0u;
        static unsigned s_excl_rep = 0u;
        struct ExclHooks {
            static void rem(void*, uint32_t) { ++s_excl_removed; }
            static void vel(void*, uint32_t, const float*) { ++s_excl_vel; }
            static void mov(void*, uint32_t, float, uint64_t, uint64_t, uint64_t) { ++s_excl_move; }
            static void rep(void*, uint32_t, uint32_t) { ++s_excl_rep; }
        };
        g_test_remove_entity_override = ExclHooks::rem;
        g_test_set_velocity_override = ExclHooks::vel;
        g_test_move_object_override = ExclHooks::mov;
        g_test_mark_replicated_override = ExclHooks::rep;
        g_mock_explosion_count = 0u;
        g_mock_projectile_count = 0u;

        auto put_live_unit = [](uint32_t em_slot, uint32_t eid, uint64_t res, uint32_t mrow,
                                float x, float y, float z, int32_t hp, int32_t bhv_id, uint32_t brow) {
            uint8_t* d = g_factory_obj + 0xF32F18u + (size_t)em_slot * 24u;
            memset(d, 0, 24u);
            memcpy(d + 0u, &res, 8u);
            memcpy(d + 8u, &eid, 4u);
            d[20u] = 1u; /* host authority */
            mock_map_put(g_transform_buckets, 256u, eid, mrow);
            float p[3] = { x, y, z };
            memcpy(g_transform_rows + (size_t)mrow * 0xA4u, p, 12u);
            g_transform_descs[mrow] = d;
            mock_map_put(g_health_buckets, 256u, eid, mrow);
            uint32_t life = 0u;
            memcpy(g_health_rows + (size_t)mrow * 0x1B8u + 0x14u, &hp, 4u);
            memcpy(g_health_rows + (size_t)mrow * 0x1B8u + 0x19Cu, &life, 4u);
            if (bhv_id > 0) {
                mock_map_put(g_bhv_buckets, 256u, eid, brow);
                int32_t stg = 2;
                memcpy(g_bhv_rows + (size_t)brow * 0x1F8u + 0x00u, &bhv_id, 4u);
                memcpy(g_bhv_rows + (size_t)brow * 0x1F8u + 0x08u, &stg, 4u);
                mock_map_put(g_bhv_flags_buckets, 256u, eid, brow);
                g_bhv_flags_vals[brow] = HEAVY_LAAT_UNTARGETED_BIT | 0x55ULL;
            }
        };

        put_live_unit(20u, 0xE001u, HEAVY_RES_EXTRACTION_PELICAN, 2u, 110.0f, 205.0f, 65.0f, 10, 202, 0u);
        put_live_unit(21u, 0xE002u, HEAVY_RES_VEHICLE_TRANSPORT,  3u, 115.0f, 210.0f, 65.0f, 10, 667, 1u);
        put_live_unit(22u, 0xE003u, HEAVY_LAAT_RES_STRAT116,      4u, 118.0f, 212.0f, 65.0f, 10, 202, 2u);
        for (uint32_t e = 0u; e < 32u; ++e) {
            put_live_unit(40u + e, 0xD000u + e, 0x0002BA767DF856F3ULL, 10u + e,
                          135.0f + (float)(e % 8u) * 3.0f, 225.0f + (float)(e / 8u) * 3.0f, 15.0f, 150, 0, 0u);
        }

        uint32_t excl_eids[3] = { 0xE001u, 0xE002u, 0xE003u };
        uint64_t excl_res[3]  = { HEAVY_RES_EXTRACTION_PELICAN, HEAVY_RES_VEHICLE_TRANSPORT, HEAVY_LAAT_RES_STRAT116 };
        for (unsigned k = 0u; k < 3u; ++k) {
            HfSpawnEvent sev{};
            sev.info.size = sizeof sev;
            sev.info.kind = HF_ON_SPAWN;
            sev.entity = excl_eids[k];
            sev.resource = excl_res[k];
            sev.authority = 1u;
            OnSeafSpawnWatch(fake_mod, &sev.info, NULL);
        }
        for (unsigned step = 0u; step < 30u; ++step) {
            Tick(fake_mod, 0.05f, NULL);
        }
        CHECK(g_mock_projectile_count == 0u && g_mock_explosion_count == 0u &&
              s_excl_removed == 0u && s_excl_vel == 0u && s_excl_move == 0u && s_excl_rep == 0u,
              "Extraction Pelican, Vehicle LAAT/c, and behaviour-202 shuttle receive ZERO AA fire, ZERO explosions, ZERO motion edits, and ZERO removals");
        CHECK((g_bhv_flags_vals[0] & HEAVY_LAAT_UNTARGETED_BIT) != 0ULL &&
              (g_bhv_flags_vals[1] & HEAVY_LAAT_UNTARGETED_BIT) != 0ULL &&
              (g_bhv_flags_vals[2] & HEAVY_LAAT_UNTARGETED_BIT) != 0ULL,
              "BHV_FLAGS bit 35 untouched on Extraction Pelican, Vehicle LAAT/c, and behaviour-202 shuttle");

        g_test_remove_entity_override = NULL;
        g_test_set_velocity_override = NULL;
        g_test_move_object_override = NULL;
        g_test_mark_replicated_override = NULL;
    }

    /* Both transport resources retain native AI protection. Real HP loss
     * can still trigger the crash sequence and ordered passenger cleanup. */
    {
        g_mock_state = HF_STATE_SHIP;
        g_mock_role = HF_SESSION_SOLO;
        g_test_now_ms_override = 570000ULL;
        Tick(fake_mod, 2.5f, NULL);
        init_mock_world();

        g_mock_state = HF_STATE_MISSION;
        g_mock_mission_mode = 3u;
        g_mock_player_life = 3u;
        g_mock_explosion_count = 0u;
        g_mock_projectile_count = 0u;
        g_mock_refuse_exp130 = 0;


        static uint32_t s_removed_order[32];
        static unsigned s_removed_count = 0u;
        static unsigned s_vel_calls = 0u;
        static bool s_fail_final_parent = false;
        static bool s_exit_on_first = false;
        static unsigned s_change_after_first = 0u;
        static float s_last_vel[3] = {0};
        static float s_min_vz = 0.0f;
        static unsigned s_move_calls = 0u;
        static unsigned s_rep_calls = 0u;
        static uint32_t s_last_rep_mask = 0u;
        static unsigned s_face_calls = 0u;
        static float s_face[3];
        static uintptr_t s_last_face_desc = 0u;
        static uintptr_t s_last_face_p = 0u;
        memset(s_removed_order, 0, sizeof s_removed_order);
        s_removed_count = 0u;
        s_vel_calls = 0u;
        s_move_calls = 0u;
        s_rep_calls = 0u;
        s_last_rep_mask = 0u;
        s_face_calls = 0u;
        s_last_face_desc = 0u;
        s_last_face_p = 0u;

        struct CrashHooks {
            static void rem(void* em_root, uint32_t eid) {
                if (em_root == (void*)g_factory_obj && eid != 0u) {
                    if (eid == 0xE201u && s_change_after_first) {
                        if (s_change_after_first == 1u) {
                            int32_t extraction = HEAVY_EXTRACTION_BEHAVIOUR_ID;
                            memcpy(g_bhv_rows, &extraction, 4u);
                        } else if (s_change_after_first == 2u) {
                            uint32_t disembarked = 0x7FFFu;
                            memcpy(g_ride_rows + 8u, &disembarked, 4u);
                        } else if (s_change_after_first == 3u || s_change_after_first == 5u) {
                            uint64_t other_resource = s_change_after_first == 3u ? 1234u : g_seaf_soldier_hashes[0];
                            memcpy(g_factory_obj + 0xF32F18u + 26u * 24u, &other_resource, 8u);
                        } else if (s_change_after_first == 6u) {
                            int32_t released = 7;
                            memcpy(g_bhv_rows + 8u, &released, 4u);
                        } else {
                            g_mock_fail_passenger_read = 4;
                        }
                        s_change_after_first = 0;
                    }
                    if (s_exit_on_first && eid == 0xE201u) {
                        s_exit_on_first = false;
                        HfStateEvent edge{};
                        edge.info.kind = HF_ON_STATE;
                        edge.info.size = sizeof edge;
                        edge.info.update = g_call_floor + 1;
                        edge.from = HF_STATE_MISSION;
                        edge.to = HF_STATE_SHIP;
                        HeavyCallBoundary(g_mod, &edge.info, NULL);
                    }
                    if (s_fail_final_parent && eid == 0xE205u) {
                        s_fail_final_parent = false;
                        g_mock_fail_parent_row = 2;
                    }
                    if (s_removed_count < 32u) s_removed_order[s_removed_count++] = eid;
                    for (uint32_t s = 0; s < 2048u; ++s) {
                        uint32_t cur = 0u;
                        memcpy(&cur, g_factory_obj + 0xF32F18u + (size_t)s * 24u + 8u, 4u);
                        if (cur == eid) {
                            memset(g_factory_obj + 0xF32F18u + (size_t)s * 24u, 0, 24u);
                            break;
                        }
                    }
                }
            }
            static void vel(void*, uint32_t, const float* v) {
                ++s_vel_calls;
                if (g_crash_fault == 1) g_transform_descs[2] = g_transform_descs[20];
                if (g_crash_fault == 2) g_mock_role = HF_SESSION_JOINER;
                if (g_crash_fault == 3) g_crash_fault = 6; // Fail the parent read only after SetVelocity.
                if (g_crash_fault == 4) g_crash_fault = 5;
                if (v) memcpy(s_last_vel, v, 12u);
                if (v && v[2] < s_min_vz) s_min_vz = v[2];
            }
            static void mov(void*, uint32_t, float, uint64_t, uint64_t, uint64_t) {
                ++s_move_calls;
            }
            static void rep(void*, uint32_t, uint32_t mask) {
                ++s_rep_calls;
                s_last_rep_mask = mask;
            }
            static void face(HeavyBehaviourCtx* ctx, const float* direction) {
                ++s_face_calls;
                memcpy(s_face, direction, sizeof s_face);
                if (ctx) {
                    s_last_face_desc = (uintptr_t)ctx->entity;
                    s_last_face_p = (uintptr_t)ctx->p;
                }
            }
        };
        g_test_remove_entity_override = CrashHooks::rem;
        g_test_set_velocity_override = CrashHooks::vel;
        g_test_move_object_override = CrashHooks::mov;
        g_test_mark_replicated_override = CrashHooks::rep;
        g_test_behaviour_face_override = CrashHooks::face;

        HeavyEnsureSeafSoldierHashes();
        /* Populate 32 live nearby enemies at z=15.0 within 40-60m horizontal distance */
        for (uint32_t e = 0u; e < 32u; ++e) {
            uint32_t eid = 0xD200u + e;
            uint64_t eres = 0x0002BA767DF856F3ULL;
            uint8_t* d = g_factory_obj + 0xF32F18u + (size_t)(50u + e) * 24u;
            memcpy(d + 0u, &eres, 8u);
            memcpy(d + 8u, &eid, 4u);
            d[20u] = 1u;
            uint32_t mrow = 20u + e;
            mock_map_put(g_transform_buckets, 256u, eid, mrow);
            float ep[3] = { 140.0f + (float)(e % 8u) * 3.0f, 230.0f + (float)(e / 8u) * 3.0f, 15.0f };
            memcpy(g_transform_rows + (size_t)mrow * 0xA4u, ep, 12u);
            g_transform_descs[mrow] = d;
            mock_map_put(g_health_buckets, 256u, eid, mrow);
            int32_t ehp = 150;
            uint32_t elife = 0u;
            memcpy(g_health_rows + (size_t)mrow * 0x1B8u + 0x14u, &ehp, 4u);
            memcpy(g_health_rows + (size_t)mrow * 0x1B8u + 0x19Cu, &elife, 4u);
        }

        /* Spawn airborne Stratagem-116 SEAF LAAT (eid = 0xE116u) at z=75.0 over anchor z=15.0 */
        const uint32_t shuttle_eid = 0xE116u;
        {
            uint64_t sres = HEAVY_LAAT_RES_STRAT116;
            uint8_t* sd = g_factory_obj + 0xF32F18u + 15u * 24u;
            memcpy(sd + 0u, &sres, 8u);
            memcpy(sd + 8u, &shuttle_eid, 4u);
            sd[20u] = 1u;
            mock_map_put(g_transform_buckets, 256u, shuttle_eid, 2u);
            float spos[3] = { 112.0f, 208.0f, 75.0f };
            float svel[3] = { -10.0f, -6.0f, -2.0f };
            memcpy(g_transform_rows + 2u * 0xA4u, spos, 12u);
            memcpy(g_transform_records + 2u * 0x84u, svel, 12u);
            g_transform_descs[2u] = sd;

            mock_map_put(g_anchor_buckets, 256u, shuttle_eid, 0u);
            float anc[3] = { 146.0f, 236.0f, 15.0f };
            memcpy(g_anchor_rows + 0u * 0x20u, anc, 12u);

            mock_map_put(g_bhv_buckets, 256u, shuttle_eid, 0u);
            int32_t bid = 667, bstg = 2;
            uint32_t bpflags = 0u;
            memcpy(g_bhv_rows + 0u * 0x1F8u + 0x00u, &bid, 4u);
            memcpy(g_bhv_rows + 0u * 0x1F8u + 0x08u, &bstg, 4u);
            memcpy(g_bhv_rows + 0u * 0x1F8u + 0x1E8u, &bpflags, 4u);

            mock_map_put(g_bhv_flags_buckets, 256u, shuttle_eid, 0u);
            g_bhv_flags_vals[0] = HEAVY_LAAT_UNTARGETED_BIT | 0x77ULL;

            mock_map_put(g_health_buckets, 256u, shuttle_eid, 2u);
            int32_t shp = HEAVY_LAAT_COMBAT_MAX_HP;
            uint32_t slife = 0u;
            memcpy(g_health_rows + 2u * 0x1B8u + 0x14u, &shp, 4u);
            memcpy(g_health_rows + 2u * 0x1B8u + 0x19Cu, &slife, 4u);

            /* 6 SEAF passengers in PassengerComponent: 5 seated (0xE201..0xE205) + 1 unloaded on ground (0xE206) */
            mock_map_put(g_passenger_buckets, 256u, shuttle_eid, 0u);
            /* A recycled ID may point to another eligible transport. Never
             * commit the stale passenger snapshot to the replacement. */
            uint32_t stale=0xE2FFu;
            memcpy(g_passenger_rows+0x280u,&stale,4u);
            unsigned stale_count=0;
            g_mock_fail_passenger_read=3;
            int stale_result=HeavyKillSeatedLaatPassengers(g_fake_game,(uintptr_t)g_factory_obj,
                                                         shuttle_eid,sres,spos,0,&stale_count);
            memcpy(&stale,g_passenger_rows+0x280u,4u);
            CHECK(!g_mock_fail_passenger_read && !stale_result && !stale_count && stale==0xE2FFu,
                  "W02: re-check the exact transport at manifest commit even for another eligible resource");
            g_mock_fail_passenger_read=0;
            memcpy(sd,&sres,8u);
            for (uint32_t p = 0u; p < 6u; ++p) {
                uint32_t peid = 0xE201u + p;
                uint64_t pres = g_seaf_soldier_hashes[p];
                uint8_t* pd = g_factory_obj + 0xF32F18u + (size_t)(25u + p) * 24u;
                memcpy(pd + 0u, &pres, 8u);
                memcpy(pd + 8u, &peid, 4u);
                pd[20u] = 1u;
                uint32_t pmrow = 4u + p;
                mock_map_put(g_transform_buckets, 256u, peid, pmrow);
                /* Place unloaded ground trooper 0xE206 uphill at z = 23.0f (ground_z + 8.0f > +3.5f!) with ride_val == 0x7FFF */
                float ppos[3] = { 102.0f, 202.0f, (p < 5u) ? 75.0f : 23.0f };
                memcpy(g_transform_rows + (size_t)pmrow * 0xA4u, ppos, 12u);
                g_transform_descs[pmrow] = pd;
                mock_map_put(g_health_buckets, 256u, peid, pmrow);
                int32_t php = 100;
                uint32_t plife = 0u;
                memcpy(g_health_rows + (size_t)pmrow * 0x1B8u + 0x14u, &php, 4u);
                memcpy(g_health_rows + (size_t)pmrow * 0x1B8u + 0x19Cu, &plife, 4u);
                memcpy(g_passenger_rows + 0x280u + (size_t)p * 4u, &peid, 4u);
                mock_map_put(g_ride_buckets, 256u, peid, p);
                uint32_t rval = (p < 5u) ? 1u : 0x7FFFu;
                memcpy(g_ride_rows + (size_t)p * 8u, &rval, 4u);
            }

            /* Isolate a two-actor manifest. The first callback exits the mission
             * while the second actor is still reachable in the old factory. */
            uint8_t* records = g_factory_obj + 0xF32F18u + 25u * 24u;
            uint8_t* health = g_health_rows + 4u * 0x1B8u;
            uint8_t* seats = g_passenger_rows + 0x280u;
            uint8_t old_records[2 * 24], old_health[2 * 0x1B8], old_seats[6 * 4];
            memcpy(old_records, records, sizeof old_records);
            memcpy(old_health, health, sizeof old_health);
            memcpy(old_seats, seats, sizeof old_seats);
            /* An optional descriptor table may be explicitly absent. An
             * unreadable pointer or non-null low address is indeterminate. */
            for (int fault = 4; fault <= 7; ++fault) {
                uint8_t* field = (fault & 1) ? g_ride_mgr + 0x30u : g_passenger_mgr + 0x38u;
                uintptr_t bad = fault >= 6 ? 1u : 0u;
                memcpy(field, &bad, sizeof bad);
                g_mock_fail_passenger_read = fault;
                memset(seats + 8, 0xFF, 16);
                unsigned count = 0;
                CHECK(!HeavyLaatCountSeatedPassengers(g_fake_game, (uintptr_t)g_factory_obj, shuttle_eid, &count) &&
                      count == 0, "W02: an indeterminate descriptor cannot supply a confirmed seat count");
                int result = HeavyKillSeatedLaatPassengers(g_fake_game, (uintptr_t)g_factory_obj,
                                                          shuttle_eid, sres, spos, 0, &count);
                CHECK(!result && !count && !s_removed_count && !memcmp(seats, old_seats, 8) &&
                      !memcmp(records, old_records, sizeof old_records) &&
                      !memcmp(health, old_health, sizeof old_health),
                      "W02: indeterminate passenger or ride descriptor cannot authorize cleanup");
                memset(field, 0, sizeof bad);
                g_mock_fail_passenger_read = 0;
                memcpy(records, old_records, sizeof old_records);
                memcpy(health, old_health, sizeof old_health);
                memcpy(seats, old_seats, sizeof old_seats);
                s_removed_count = 0;
            }
            /* A synchronous callback can change another seat without a mission exit.
             * Keep that actor and both aliases intact until fresh confirmation. */
            for (unsigned change = 1; change <= 6; ++change) {
                memset(seats + 8, 0xFF, 16);
                memcpy(seats + 8, old_seats + 4, 4);
                s_change_after_first = change;
                unsigned count = 0;
                int done = HeavyKillSeatedLaatPassengers(g_fake_game, (uintptr_t)g_factory_obj,
                                                         shuttle_eid, sres, spos, 0, &count);
                CHECK(!s_change_after_first && count == 1 && s_removed_count == 1 &&
                      s_removed_order[0] == 0xE201u,
                      "W02: extraction, unloading, occupant replacement or uncertainty stops stale cleanup");
                CHECK(!memcmp(seats + 4, old_seats + 4, 4) && !memcmp(seats + 8, old_seats + 4, 4) &&
                      !memcmp(health + 0x1B8, old_health + 0x1B8, 0x1B8) &&
                      !memcmp(records + 24 + 8, old_records + 24 + 8, 16),
                      "W02: pending seat aliases, actor and health must survive the callback unchanged");
                if (change == 5) CHECK(!done, "W02: a new eligible actor needs a fresh manifest");
                if (change == 1 || change == 4 || change == 6) {
                    CHECK(!done, "W02: no completion under extraction, new cargo release or unreadable ownership");
                    g_mock_fail_passenger_read = 0;
                    memcpy(g_bhv_rows, &bid, 4u);
                    count = 0;
                    done = HeavyKillSeatedLaatPassengers(g_fake_game, (uintptr_t)g_factory_obj,
                                                         shuttle_eid, sres, spos, change == 6, &count);
                    CHECK(done && count == 1 && s_removed_count == 2 && s_removed_order[1] == 0xE202u,
                          "W02: safe retry resumes only the remaining passenger");
                }
                memcpy(g_bhv_rows + 8u, &bstg, 4u);
                uint32_t aboard = 1u;
                memcpy(g_ride_rows + 8, &aboard, 4u);
                memcpy(records, old_records, sizeof old_records);
                memcpy(health, old_health, sizeof old_health);
                memcpy(seats, old_seats, sizeof old_seats);
                s_removed_count = 0;
            }
            memset(seats + 8, 0xFF, 16);
            const uint64_t outgoing = g_wave_epoch;
            s_exit_on_first = true;
            unsigned cleared = 0;
            int resolved = HeavyKillSeatedLaatPassengers(g_fake_game, (uintptr_t)g_factory_obj,
                                                        shuttle_eid, sres, spos, 0, &cleared);
            CHECK(!s_exit_on_first && outgoing != g_wave_epoch, "W02: first removal accepted a mission exit");
            CHECK(!resolved && !cleared && s_removed_count == 1 && s_removed_order[0] == 0xE201u,
                  "W02: retired manifest cannot dispatch the next removal or report completion");
            CHECK(!memcmp(records + 24, old_records + 24, 24) &&
                  !memcmp(health + 0x1B8, old_health + 0x1B8, 0x1B8),
                  "W02: second actor record and health remain byte-identical across exit");
            memcpy(records, old_records, sizeof old_records);
            memcpy(health, old_health, sizeof old_health);
            memcpy(seats, old_seats, sizeof old_seats);
            s_removed_count = 0;
            HfStateEvent entry{};
            entry.info.kind = HF_ON_STATE;
            entry.info.size = sizeof entry;
            entry.info.update = g_call_floor + 1;
            entry.from = HF_STATE_SHIP;
            entry.to = HF_STATE_MISSION;
            HeavyCallBoundary(g_mod, &entry.info, NULL);

            static unsigned first, second, green, exit_at;
            auto prior_loader = api.load_package;
            api.load_package = [](HfMod*, uint64_t id) -> int {
                bool bolt = id == CA_SAI_PACKAGE;
                if (bolt) ++first;
                else if (id == HEAVY_LAAT_PKG_THRUSTER_EXP) ++second;
                else if (id == CA_GREEN_PACKAGE) ++green;
                else return HF_PACKAGE_RESIDENT;
                if (exit_at && first + second + green == exit_at) {
                    HfStateEvent leave{};
                    leave.info.kind = HF_ON_STATE;
                    leave.info.size = sizeof leave;
                    leave.info.update = g_call_floor + 1;
                    leave.from = HF_STATE_MISSION;
                    leave.to = HF_STATE_SHIP;
                    HeavyCallBoundary(g_mod, &leave.info, NULL);
                }
                if (!exit_at && id == HEAVY_LAAT_PKG_THRUSTER_EXP && second < 4) return HF_PACKAGE_LOADING;
                return HF_PACKAGE_RESIDENT;
            };
            unsigned bad = 0;
            const auto old_mode = g_pack_mode;
            g_pack_mode = CD_MODE_EMPIRE;
            for (exit_at = 1; exit_at <= 3; ++exit_at) {
                first = second = green = 0;
                uint64_t prior_epoch = g_wave_epoch;
                HeavyLaatCombatTick(fake_mod, 0.01f, HF_STATE_MISSION);
                CHECK(prior_epoch != g_wave_epoch, "W02: load changed mission");
                fprintf(stderr, "WARM26 exit=%u calls=%u warmed=%d scan=%.2f\n",
                        exit_at, first + second + green, g_laat_pkgs_warmed, g_laat_scan_accum_s);
                bad += first + second + green != exit_at || g_laat_pkgs_warmed || g_laat_scan_accum_s != 0;
                entry.info.update = g_call_floor + 1;
                HeavyCallBoundary(g_mod, &entry.info, NULL);
                g_laat_pkgs_warmed = 0;
            }
            const auto prior_preference = g_last_host_opts.active_mode;
            const auto prior_role = g_mock_role;
            g_last_host_opts.active_mode = CD_MODE_EMPIRE;
            for (auto role : {HF_SESSION_HOST, HF_SESSION_JOINER}) {
                g_mock_role = role;
                for (auto mode : {CD_MODE_AUTO, CD_MODE_REGULAR, CD_MODE_CLONES, CD_MODE_EMPIRE}) {
                    g_pack_mode = mode;
                    exit_at = first = second = green = 0;
                    HeavyLaatCombatTick(fake_mod, .01f, HF_STATE_SHIP);
                    CHECK(!first && !second && !green && !g_laat_pkgs_warmed,
                          "outside mission every peer clears warm state without loading packages");
                    if (role == HF_SESSION_JOINER) HeavyLaatNotifySpawn(shuttle_eid, sres);
                    for (int i = 0; i < 6; ++i) HeavyLaatCombatTick(fake_mod, .01f, HF_STATE_MISSION);
                    CHECK(first == 1 && second == 4 && green == 1 && g_laat_pkgs_warmed == 7,
                          "host and joiner warm SAI, thruster and green bolt packages in every mode and poll only pending loads");
                    if (role == HF_SESSION_JOINER)
                        CHECK(!g_pending_laat_count && g_tracked_laats[0].state == HEAVY_LAAT_SLOT_FREE &&
                              !g_laat_scan_accum_s && crash_table_empty() && !g_mock_projectile_count,
                              "a joiner cannot enroll, scan, publish or fire while warming visuals");
                }
            }
            g_mock_role = prior_role;
            HeavyLaatCombatTick(fake_mod, .01f, HF_STATE_MISSION);
            CHECK(first == 1 && second == 4 && green == 1, "promotion does not reload resident packages");
            entry.info.update = g_call_floor + 1;
            HeavyCallBoundary(g_mod, &entry.info, NULL);
            CHECK(!g_laat_pkgs_warmed, "a new mission entry invalidates the previous package state");
            g_last_host_opts.active_mode = prior_preference;
            g_pack_mode = old_mode;
            api.load_package = prior_loader;
            CHECK(!bad, "W02: a retired tick cannot finish warmup or touch the next scan");
            g_laat_scan_accum_s = 0.0f;
        }

        HeavyClearInflightSeaf();
        const auto before_burst_mode = g_pack_mode;
        g_pack_mode = CD_MODE_CLONES;
        g_test_now_ms_override = 575000ULL;
        HeavyRecordAdmittedSeafShuttle(575000ULL, 6);
        CHECK(g_inflight_shuttles[0].remaining_troops == 6, "in-flight cargo reservation armed before shootdown");

        g_test_now_ms_override = 575050ULL;
        HfSpawnEvent laat_sp{};
        laat_sp.info.size = sizeof laat_sp;
        laat_sp.info.kind = HF_ON_SPAWN;
        laat_sp.entity = shuttle_eid;
        laat_sp.resource = HEAVY_LAAT_RES_STRAT116;
        laat_sp.authority = 1u;
        OnSeafSpawnWatch(fake_mod, &laat_sp.info, NULL);

        g_test_now_ms_override = 575100ULL;
        g_laat_rng = 1u;
        Tick(fake_mod, 0.05f, NULL);
        CHECK(g_laat_rng == 1u &&
              (g_bhv_flags_vals[0] & HEAVY_LAAT_UNTARGETED_BIT) != 0ULL,
              "LAAT retains native approach protection and no preassigned fate");
        CHECK(g_tracked_laats[0].state == HEAVY_LAAT_SLOT_AIRBORNE && g_tracked_laats[0].entity == shuttle_eid,
              "Stratagem-116 SEAF LAAT enrolled as airborne");

        for (unsigned step = 0u; step < 19u; ++step) {
            Tick(fake_mod, 0.05f, NULL);
        }
        CHECK(g_mock_projectile_count == 3, "one three-round burst in the first second");
        for (unsigned i = 0; i < g_mock_projectile_count; ++i) {
            const auto& bolt = g_mock_projectiles[i];
            const float* d = bolt.dir;
            CHECK(bolt.type == 352 && d[2] < -.3f && d[0] > 0 && d[1] > 0 &&
                  fabsf(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]-1) < .001f && fabsf(bolt.from[2]-73.2f)<.01f,
                  "Republic bolts leave the chin and travel down to hostiles");
            if (i) CHECK(fabsf(bolt.from[1] - g_mock_projectiles[i-1].from[1]) > 1,
                         "alternate the two muzzles");
        }
        CHECK(g_tracked_laats[0].combat_hp == HEAVY_LAAT_COMBAT_MAX_HP,
              "a crowded LZ cannot inflict scripted damage");
        for (unsigned step = 0u; step < 2400u; ++step) Tick(fake_mod, 0.05f, NULL);
        int32_t held_native_hp;
        memcpy(&held_native_hp, g_health_rows + 2u * 0x1B8u + 0x14u, 4);
        CHECK(g_tracked_laats[0].state == HEAVY_LAAT_SLOT_AIRBORNE &&
              held_native_hp == HEAVY_LAAT_COMBAT_MAX_HP &&
              g_tracked_laats[0].combat_hp == held_native_hp,
              "120 seconds over hostiles without any automatic HP subtraction");

        g_pack_mode = before_burst_mode;
        /* Drop HealthManager HP below threshold (240 <= 360) -> Stage (a) mid-air ThrusterExplosion (43u) */
        int (*query)(uint32_t, float*, float*, float*) = hellforge_hsp_query_crashing_shuttle;
        float elapsed = -1.f, duration = -1.f, spin = -1.f;
        CHECK(!query(shuttle_eid, &elapsed, &duration, &spin) && elapsed == -1.f && duration == -1.f && spin == -1.f,
              "airborne shuttles have no published crash");
        const unsigned level_faces = s_face_calls;
        int32_t hit_hp = 240;
        memcpy(g_health_rows + 2u * 0x1B8u + 0x14u, &hit_hp, 4u);
        Tick(fake_mod, 0.05f, NULL);
        CHECK(g_tracked_laats[0].state == HEAVY_LAAT_SLOT_CRASHING,
              "HP <= 360 transitions airborne SEAF LAAT into crashing state");
        CHECK(g_tracked_laats[0].crash_duration_s >= 1.50f && g_tracked_laats[0].crash_duration_s <= 2.20f,
              "crash ballistic descent duration lies strictly inside 1.5s..2.2s");
        CHECK(g_tracked_laats[0].crash_gravity == 26.f && g_tracked_laats[0].initial_vz <= -16.f,
              "shootdown starts with a downward plunge and increased gravity");
        CHECK(query(shuttle_eid, &elapsed, &duration, &spin) == 1 && elapsed == 0.f &&
              duration == g_tracked_laats[0].crash_duration_s && spin == g_tracked_laats[0].spin_yaw_rad &&
              !query(shuttle_eid+1, nullptr, nullptr, nullptr), "camera reads only the crashing entity");
        const float initial_spin = spin;
        g_tracked_laats[0].spin_yaw_rad = 77.f;
        CHECK(query(shuttle_eid, nullptr, nullptr, &spin) && spin == initial_spin,
              "camera sees a snapshot, never unpublished game-thread state");
        g_tracked_laats[0].spin_yaw_rad = initial_spin;
        InterlockedExchange(&g_laat_crash_pub_active, 0);
        CHECK(!query(shuttle_eid, nullptr, nullptr, nullptr), "inactive publication refuses the camera");
        InterlockedExchange(&g_laat_crash_pub_active, 1);
        g_laat_crash_pub_table.host_mission_authorized = 0;
        CHECK(!query(shuttle_eid, nullptr, nullptr, nullptr), "unauthorized publication refuses the camera");
        g_laat_crash_pub_table.host_mission_authorized = 1;
        g_laat_crash_pub_table.slots[0].active = 0;
        CHECK(!query(shuttle_eid, nullptr, nullptr, nullptr), "inactive crash slot refuses the camera");
        HeavyLaatPublishCrashTable(g_fake_game, 1);
        CHECK(query(shuttle_eid, nullptr, nullptr, nullptr), "camera may query status without outputs");
        verify_move_object(api);
        CHECK(g_mock_explosion_count >= 1u && g_mock_explosions[0].type == HF_EXPLOSION_GUNSHIP_BEHAVIOR_2 &&
              g_mock_explosions[0].pos[2] > 65.0f,
              "Stage (a): mid-air engine hit spawns 43u ThrusterExplosion at airborne shuttle altitude");
        {
            int32_t held_hp = 0;
            memcpy(&held_hp, g_health_rows + 2u * 0x1B8u + 0x14u, 4u);
            CHECK(held_hp == 1, "live HealthManager HP held at 1 during crash dive so hull stays visible until impact");
        }

        // Each failed commit can retire the hull. Replay the same launch for each independent fault.
        const auto launch = g_tracked_laats[0];
        {
            const auto write = api.write;
            static unsigned attempts, sources;
            api.write = [](uintptr_t at, const void* in, size_t size) {
                if (at == (uintptr_t)g_transform_rows + 2*0xA4) {
                    ++attempts;
                    return 1;
                }
                if (at == (uintptr_t)g_transform_sources + 2*0x2C) ++sources;
                return mock_write(at, in, size);
            };
            const unsigned reps = s_rep_calls, waypoints = g_waypoint_writes;
            HeavyLaatCombatTick(fake_mod, .016f, HF_STATE_MISSION);
            api.write = write;
            CHECK(attempts == 1 && !sources && reps == s_rep_calls && waypoints == g_waypoint_writes,
                  "failed game-thread position write vetoes source, waypoint and MarkReplicated");
            CHECK(g_tracked_laats[0].state == HEAVY_LAAT_SLOT_FREE && crash_table_empty(),
                  "failed position write retires the uncommitted pose");
        }

        {
            g_tracked_laats[0] = launch;
            HeavyLaatPublishCrashTable(g_fake_game, 1);
            float source[3], wp[3];
            memcpy(source, g_transform_sources + 2u * 0x2Cu, sizeof source);
            memcpy(wp, g_bhv_rows + 0x1C4u, sizeof wp);
            const auto write = api.write;
            static unsigned pos_writes, src_writes;
            pos_writes = src_writes = 0;
            api.write = [](uintptr_t at, const void* in, size_t size) {
                if (at == (uintptr_t)g_transform_rows + 2u * 0xA4u) {
                    ++pos_writes;
                    const int rc = mock_write(at, in, size);
                    g_mock_role = HF_SESSION_JOINER;
                    return rc;
                }
                if (at == (uintptr_t)g_transform_sources + 2u * 0x2Cu) ++src_writes;
                return mock_write(at, in, size);
            };
            const unsigned reps = s_rep_calls, waypoints = g_waypoint_writes, faces = s_face_calls;
            HeavyLaatCombatTick(fake_mod, .016f, HF_STATE_MISSION);
            api.write = write;
            CHECK(pos_writes == 1u && src_writes == 0u &&
                  !memcmp(source, g_transform_sources + 2u * 0x2Cu, sizeof source) &&
                  !memcmp(wp, g_bhv_rows + 0x1C4u, sizeof wp) &&
                  waypoints == g_waypoint_writes && reps == s_rep_calls && faces == s_face_calls &&
                  crash_table_empty() && !query(shuttle_eid, nullptr, nullptr, nullptr),
                  "host demotion during position write vetoes source, waypoint, MarkReplicated and facing and withdraws publication");
            g_mock_role = HF_SESSION_SOLO;
        }

        /* Motion row relocation during SetVelocity binds to the new row; relocation between position and source writes aborts source & waypoint commits */
        {
            const uint8_t* saved_desc2 = g_transform_descs[2];
            const uint8_t* saved_desc15 = g_transform_descs[15];
            uint8_t saved_rec15[0x84], saved_row15[0xA4], saved_src15[0x2C];
            memcpy(saved_rec15, g_transform_records + 15u * 0x84u, sizeof saved_rec15);
            memcpy(saved_row15, g_transform_rows + 15u * 0xA4u, sizeof saved_row15);
            memcpy(saved_src15, g_transform_sources + 15u * 0x2Cu, sizeof saved_src15);
            float old_row2[3], old_src2[3];
            memcpy(old_row2, g_transform_rows + 2u * 0xA4u, sizeof old_row2);
            memcpy(old_src2, g_transform_sources + 2u * 0x2Cu, sizeof old_src2);

            g_tracked_laats[0] = launch;
            HeavyLaatPublishCrashTable(g_fake_game, 1);
            const auto prev_vel = g_test_set_velocity_override;
            g_test_set_velocity_override = [](void*, uint32_t, const float* v) {
                ++s_vel_calls;
                if (v) memcpy(s_last_vel, v, 12u);
                memcpy(g_transform_records + 15u * 0x84u, g_transform_records + 2u * 0x84u, 0x84u);
                memcpy(g_transform_rows + 15u * 0xA4u, g_transform_rows + 2u * 0xA4u, 0xA4u);
                memcpy(g_transform_sources + 15u * 0x2Cu, g_transform_sources + 2u * 0x2Cu, 0x2Cu);
                g_transform_descs[15] = g_transform_descs[2];
                g_transform_descs[2] = g_transform_descs[20];
                mock_map_put(g_transform_buckets, 256u, g_tracked_laats[0].entity, 15u);
            };
            HeavyLaatCombatTick(fake_mod, .016f, HF_STATE_MISSION);
            g_test_set_velocity_override = prev_vel;
            CHECK(g_tracked_laats[0].state == HEAVY_LAAT_SLOT_CRASHING &&
                  !memcmp(old_row2, g_transform_rows + 2u * 0xA4u, sizeof old_row2) &&
                  !memcmp(old_src2, g_transform_sources + 2u * 0x2Cu, sizeof old_src2) &&
                  !memcmp(g_tracked_laats[0].crash_pos, g_transform_rows + 15u * 0xA4u, 12u) &&
                  !memcmp(g_tracked_laats[0].crash_pos, g_transform_sources + 15u * 0x2Cu, 12u),
                  "motion-table compaction during SetVelocity commits both position and source to the relocated row without touching the old row");

            /* Now relocate from row 15 back to row 2 MID-WRITE (during position write on row 15) -> vetoes source write on both rows and retires uncommitted pose */
            float pre_src15[3], pre_wp[3];
            memcpy(pre_src15, g_transform_sources + 15u * 0x2Cu, sizeof pre_src15);
            memcpy(pre_wp, g_bhv_rows + 0x1C4u, sizeof pre_wp);
            const auto write = api.write;
            static unsigned mid_src_writes;
            mid_src_writes = 0;
            api.write = [](uintptr_t at, const void* in, size_t size) {
                if (at == (uintptr_t)g_transform_rows + 15u * 0xA4u) {
                    const int rc = mock_write(at, in, size);
                    g_transform_descs[2] = g_transform_descs[15];
                    mock_map_put(g_transform_buckets, 256u, g_tracked_laats[0].entity, 2u);
                    return rc;
                }
                if (at == (uintptr_t)g_transform_sources + 15u * 0x2Cu ||
                    at == (uintptr_t)g_transform_sources + 2u * 0x2Cu) ++mid_src_writes;
                return mock_write(at, in, size);
            };
            const unsigned reps = s_rep_calls, waypoints = g_waypoint_writes, faces = s_face_calls;
            HeavyLaatCombatTick(fake_mod, .016f, HF_STATE_MISSION);
            api.write = write;
            CHECK(mid_src_writes == 0u &&
                  !memcmp(pre_src15, g_transform_sources + 15u * 0x2Cu, sizeof pre_src15) &&
                  !memcmp(old_src2, g_transform_sources + 2u * 0x2Cu, sizeof old_src2) &&
                  !memcmp(pre_wp, g_bhv_rows + 0x1C4u, sizeof pre_wp) &&
                  waypoints == g_waypoint_writes && reps == s_rep_calls && faces == s_face_calls &&
                  g_tracked_laats[0].state == HEAVY_LAAT_SLOT_FREE && crash_table_empty(),
                  "motion row relocation between position and source writes vetoes source, waypoint, MarkReplicated and facing");

            g_transform_descs[2] = saved_desc2;
            g_transform_descs[15] = saved_desc15;
            memcpy(g_transform_records + 15u * 0x84u, saved_rec15, sizeof saved_rec15);
            memcpy(g_transform_rows + 15u * 0xA4u, saved_row15, sizeof saved_row15);
            memcpy(g_transform_sources + 15u * 0x2Cu, saved_src15, sizeof saved_src15);
            mock_map_put(g_transform_buckets, 256u, shuttle_eid, 2u);
        }

        for (int fault = 1; fault <= 4; ++fault) {
            g_tracked_laats[0] = launch;
            HeavyLaatPublishCrashTable(g_fake_game, 1);
            unsigned writes = g_waypoint_writes;
            const uint8_t* original_desc = g_transform_descs[2];
            float row[3], source[3], wp[3];
            memcpy(row, g_transform_rows + 2u * 0xA4u, sizeof row);
            memcpy(source, g_transform_sources + 2u * 0x2Cu, sizeof source);
            memcpy(wp, g_bhv_rows + 0x1C4u, sizeof wp);
            unsigned velocities = s_vel_calls, reps = s_rep_calls, faces = s_face_calls;
            g_crash_fault = fault;
            Tick(fake_mod, 0.016f, NULL);
            CHECK(s_vel_calls == velocities + 1u, "velocity callback exercised");
            CHECK(!memcmp(source, g_transform_sources + 2u * 0x2Cu, sizeof source),
                  "unknown parent or invalidated crash cannot write motion source");
            if (fault == 4)
                CHECK(!g_crash_fault && writes == g_waypoint_writes && faces == s_face_calls,
                      "behavior table read fault after velocity prevents waypoint writes and native facing");
            if (fault != 3) {
                CHECK(!query(shuttle_eid, nullptr, nullptr, nullptr),
                      "lost authority or failed revalidation withdraws the snapshot");
                CHECK(!memcmp(row, g_transform_rows + 2u * 0xA4u, sizeof row) &&
                      !memcmp(wp, g_bhv_rows + 0x1C4u, sizeof wp) && reps == s_rep_calls && faces == s_face_calls,
                      "recycled motion descriptor or demotion cancels position and behavior commits");
            } else CHECK(!g_crash_fault, "faulted parent read reached");
            CHECK(crash_table_empty() && g_tracked_laats[0].state ==
                  (fault == 2 ? HEAVY_LAAT_SLOT_CRASHING : HEAVY_LAAT_SLOT_FREE),
                  "only a per-hull failure retires the slot, demotion just withdraws publication");
            g_transform_descs[2] = original_desc;
            g_mock_role = HF_SESSION_SOLO;
            g_crash_fault = 0;
        }

        /* Step Stage (b) descent + verify MoveObject detour gates & transient PassengerComponent retry before hull removal */
        g_tracked_laats[0] = launch;
        HeavyLaatPublishCrashTable(g_fake_game, 1);
        unsigned dive_steps = 0u;
        int injected_pass_fail = 0;
        for (; dive_steps < 55u && g_tracked_laats[0].state == HEAVY_LAAT_SLOT_CRASHING; ++dive_steps) {
            /* Inject a 1-frame PassengerComponent read failure right when shuttle nears ground impact */
            if (!injected_pass_fail && g_tracked_laats[0].crash_pos[2] <= 21.0f) {
                g_mock_fail_passenger_read = 1;
            }
            Tick(fake_mod, 0.05f, NULL);
            const auto& dive = g_tracked_laats[0];
            CHECK(query(shuttle_eid, &elapsed, &duration, &spin) &&
                  elapsed == dive.crash_elapsed_s && duration == dive.crash_duration_s &&
                  spin == dive.spin_yaw_rad && elapsed <= duration &&
                  fabsf(spin-initial_spin-5.4f*elapsed)<.001f,
                  "camera timing, spin and pose agree through impact");
            CHECK(s_face[2] < -.7f && fabsf(s_face[0]*s_face[0]+s_face[1]*s_face[1]+s_face[2]*s_face[2]-1)<.0001f &&
                  fabsf(s_face[0]*sinf(spin)-s_face[1]*cosf(spin))<.0001f,
                  "pitched crash direction is a unit vector with the published yaw");
            CHECK(fabsf(dive.crash_pos[2] - (75.f+dive.initial_vz*elapsed-13.f*elapsed*elapsed)) < .001f,
                  "pose uses exact gravity integration through the final partial frame");
            if (g_mock_fail_passenger_read && g_tracked_laats[0].impact_fx_stage == 3u) {
                injected_pass_fail = 1;
                unsigned exp_at_defer = g_mock_explosion_count;
                const unsigned impact_vel = s_vel_calls, impact_rep = s_rep_calls, impact_face = s_face_calls;
                const float impact_time = g_tracked_laats[0].crash_elapsed_s;
                const float impact_yaw = g_tracked_laats[0].spin_yaw_rad;
                CHECK(s_last_vel[0]==0.f && s_last_vel[1]==0.f && s_last_vel[2]==0.f,
                      "W02: first impact stops descent while waiting for the manifest");
                CHECK(g_tracked_laats[0].state == HEAVY_LAAT_SLOT_CRASHING && s_removed_count == 0u,
                      "transient PassengerComponent read failure defers hull RemoveEntity and retains crash state");
                g_mock_fail_passenger_read = 2;
                Tick(fake_mod,0.05f,NULL);
                CHECK(!g_tracked_laats[0].manifest_resolved && !s_removed_count &&
                      g_mock_explosion_count==exp_at_defer,
                      "seat 5 failure leaves first four passengers and hull intact, no second impact");
                CHECK(s_vel_calls==impact_vel && s_rep_calls==impact_rep && s_face_calls==impact_face,
                      "W02: a blocked manifest cannot reissue flight updates");
                CHECK(g_tracked_laats[0].spin_yaw_rad==impact_yaw && g_tracked_laats[0].crash_elapsed_s==impact_time,
                      "W02: blocked cleanup cannot extend the dive or rotate a grounded hull");
                CHECK(query(shuttle_eid,&elapsed,&duration,&spin) && elapsed==duration && spin==impact_yaw &&
                      s_face[2]<-.97f, "grounded camera timing and nose-down pose freeze during cleanup");
                uint32_t first_seat=0;
                memcpy(&first_seat,g_passenger_rows+0x280u,4);
                CHECK(first_seat==0xE201u,"late read failure preserves earlier seat identity");
                memcpy(g_passenger_rows+0x280u+6u*4u,&first_seat,4);
                const uint32_t extra_seats[] = {0xE206u, 0xE2FFu, 0xE2FFu, 0xE205u};
                memcpy(g_passenger_rows+0x280u+7u*4u,extra_seats,sizeof extra_seats);
                g_mock_fail_passenger_read = 0;
                s_fail_final_parent = true;
                s_change_after_first = 4;
                Tick(fake_mod, 0.05f, NULL);
                CHECK(g_mock_fail_passenger_read == 4 && !g_tracked_laats[0].manifest_resolved &&
                      s_removed_count == 1 && g_tracked_laats[0].manifest_cleared == 1,
                      "W02: preserve partial progress while a callback leaves the roster unreadable");
                g_mock_fail_passenger_read = 0;
                Tick(fake_mod, 0.05f, NULL);
                CHECK(!s_fail_final_parent && g_mock_fail_parent_row == 2 &&
                      s_removed_count==5u && g_tracked_laats[0].manifest_resolved &&
                      g_tracked_laats[0].manifest_cleared==5u && g_tracked_laats[0].state==HEAVY_LAAT_SLOT_CRASHING,
                      "an unreadable parent after the last passenger defers hull removal with the manifest resolved");
                CHECK(query(shuttle_eid,nullptr,nullptr,nullptr), "a deferred hull retains its grounded camera pose");
                uint32_t seats[11];
                memcpy(seats,g_passenger_rows+0x280u,sizeof seats);
                CHECK(seats[0]==UINT32_MAX && seats[6]==UINT32_MAX && seats[10]==UINT32_MAX,
                      "W02: every alias of a resolved passenger is cleared with one removal");
                CHECK(seats[8]==UINT32_MAX && seats[9]==UINT32_MAX,
                      "W02: all aliases of an absent entity are cleared");
                CHECK(seats[5]==0xE206u && seats[7]==0xE206u,
                      "W02: duplicated disembarked passenger remains untouched");
                g_mock_fail_parent_row = -1;
                Tick(fake_mod, 0.05f, NULL);
                CHECK(g_mock_explosion_count == exp_at_defer,
                      "deferred retry does not duplicate ground impact explosions");
                ++dive_steps;
                break;
            }
            if (g_tracked_laats[0].state == HEAVY_LAAT_SLOT_CRASHING) {
                /* Verify MoveObject detour pins valid host mission LAAT, and rejects joiner / non-owned / behaviour-202 */
                float bogus[3] = { 0.0f, 0.0f, 999.0f };
                memcpy(g_transform_rows + 2u * 0xA4u, bogus, 12u);
                g_mock_role = HF_SESSION_JOINER;
                HeavyLaatMoveObjectDetour(g_transform_src, 2u, 0.016f, 0ULL, 0ULL, 0ULL);
                float untouched[3] = {0};
                memcpy(untouched, g_transform_rows + 2u * 0xA4u, 12u);
                CHECK(untouched[2] == 999.0f, "MoveObject detour refuses to write on HF_SESSION_JOINER");
                CHECK(crash_table_empty(), "host loss immediately withdraws crash publication");
                g_mock_role = HF_SESSION_SOLO;
                HeavyLaatPublishCrashTable(g_fake_game, 1);

                uint8_t* sd = g_factory_obj + 0xF32F18u + 15u * 24u;
                sd[20u] = 0u; /* clear authority bit */
                HeavyLaatMoveObjectDetour(g_transform_src, 2u, 0.016f, 0ULL, 0ULL, 0ULL);
                memcpy(untouched, g_transform_rows + 2u * 0xA4u, 12u);
                CHECK(untouched[2] == 999.0f, "MoveObject detour refuses to write when authority bit 0 is clear");
                sd[20u] = 1u;

                int32_t ext_bid = 202, ok_bid = 667;
                memcpy(g_bhv_rows + 0u * 0x1F8u + 0x00u, &ext_bid, 4u);
                HeavyLaatMoveObjectDetour(g_transform_src, 2u, 0.016f, 0ULL, 0ULL, 0ULL);
                memcpy(untouched, g_transform_rows + 2u * 0xA4u, 12u);
                CHECK(untouched[2] == 999.0f, "MoveObject detour refuses to write when live behaviour_id == 202");
                CHECK(!query(shuttle_eid, nullptr, nullptr, nullptr) && crash_table_empty(),
                      "extraction transition withdraws the camera pose before the next tick");
                memcpy(g_bhv_rows + 0u * 0x1F8u + 0x00u, &ok_bid, 4u);
                HeavyLaatPublishCrashTable(g_fake_game, 1);

                HeavyLaatMoveObjectDetour(g_transform_src, 2u, 0.016f, 0ULL, 0ULL, 0ULL);
                float pinned[3] = {0};
                memcpy(pinned, g_transform_rows + 2u * 0xA4u, 12u);
                CHECK(pinned[2] < 90.0f, "MoveObject detour pins crashing SEAF LAAT position under SRWLOCK");
            }
        }
        g_mock_fail_passenger_read = 0;
        float dive_seconds = (float)dive_steps * 0.05f;
        CHECK(injected_pass_fail == 1, "transient PassengerComponent failure & retry path exercised");
        CHECK(g_tracked_laats[0].state == HEAVY_LAAT_SLOT_FREE && dive_seconds >= 1.45f && dive_seconds <= 2.35f,
              "Stage (b): crashing SEAF LAAT completes ballistic descent to ground impact in ~1.5-2.2s");
        CHECK(s_vel_calls > 10u && s_min_vz < -10.0f && s_last_vel[2] == 0.0f && s_move_calls > 10u &&
              s_rep_calls > 10u && s_last_rep_mask == 0xE00u,
              "Stage (b): SetVelocity (0x4A7550), MoveObject (0x59FED0), and MarkReplicated(0xE00) driven throughout descent");
        CHECK(!query(shuttle_eid, nullptr, nullptr, nullptr), "removed hull has no camera state");
        CHECK(s_face_calls > level_faces + 10u &&
              s_last_face_desc == (uintptr_t)(g_factory_obj + 0xF32F18u + 15u * 24u) &&
              s_last_face_p == (uintptr_t)(g_bhv_rows + 0u * 0x1F8u + 8u),
              "Stage (b): BehaviourFace (0x4C1530) receives verified {EntityDescriptor*, bhv_rec + 8}");

        int saw_trail_133 = 0, saw_impact_39 = 0, saw_impact_130 = 0;
        for (unsigned e = 1u; e < g_mock_explosion_count; ++e) {
            if (g_mock_explosions[e].type == HF_EXPLOSION_CONSCRIPT_JUMPPACK_DETONATION) saw_trail_133 = 1;
            if (g_mock_explosions[e].type == HF_EXPLOSION_GUNSHIP_BEHAVIOR) saw_impact_39 = 1;
            if (g_mock_explosions[e].type == HF_EXPLOSION_DROPSHIPCRASH) saw_impact_130 = 1;
        }
        CHECK(saw_trail_133 == 1 && saw_impact_39 == 1 && saw_impact_130 == 0,
              "Stage (c): trailing smoke/fire bursts (133u) + catalogued ground impact fireball39 spawned without unsupported130");

        CHECK(s_removed_count == 6u &&
              s_removed_order[0] == 0xE201u && s_removed_order[1] == 0xE202u &&
              s_removed_order[2] == 0xE203u && s_removed_order[3] == 0xE204u &&
              s_removed_order[4] == 0xE205u && s_removed_order[5] == shuttle_eid,
              "Stage (d): all 5 seated PassengerComponent troopers removed strictly BEFORE RemoveEntity on shuttle hull (unloaded ground trooper 0xE206 preserved!)");
        CHECK(g_inflight_shuttles[0].remaining_troops == 0,
              "Stage (d): HeavyExpireOneInflightShuttle immediately reconciles in-flight cargo reservation on crash");

        /* Native Modifier-1401 with real HP loss and catalogued fallback. */
        s_removed_count = 0u;
        g_mock_explosion_count = 0u;
        g_mock_refuse_exp130 = 1;

        const uint32_t mod1401_eid = 0xE401u;
        {
            uint64_t mres = HEAVY_LAAT_RES_MOD1401;
            uint8_t* md = g_factory_obj + 0xF32F18u + 16u * 24u;
            memcpy(md + 0u, &mres, 8u);
            memcpy(md + 8u, &mod1401_eid, 4u);
            md[20u] = 1u;
            mock_map_put(g_transform_buckets, 256u, mod1401_eid, 3u);
            float mpos[3] = { 114.0f, 210.0f, 70.0f };
            float mvel[3] = { -12.0f, -5.0f, -1.5f };
            memcpy(g_transform_rows + 3u * 0xA4u, mpos, 12u);
            memcpy(g_transform_records + 3u * 0x84u, mvel, 12u);
            g_transform_descs[3u] = md;
            mock_map_put(g_anchor_buckets, 256u, mod1401_eid, 1u);
            float manc[3] = { 104.0f, 204.0f, 15.0f };
            memcpy(g_anchor_rows + 1u * 0x20u, manc, 12u);
            mock_map_put(g_bhv_buckets, 256u, mod1401_eid, 1u);
            int32_t bid = 667, bstg = 2;
            memcpy(g_bhv_rows + 1u * 0x1F8u + 0x00u, &bid, 4u);
            memcpy(g_bhv_rows + 1u * 0x1F8u + 0x08u, &bstg, 4u);
            mock_map_put(g_health_buckets, 256u, mod1401_eid, 3u);
            int32_t mhp = HEAVY_LAAT_COMBAT_MAX_HP;
            memcpy(g_health_rows + 3u * 0x1B8u + 0x14u, &mhp, 4u);
        }

        /* Let 0.30s periodic EM sweep auto-discover Modifier-1401 shuttle even without HF_ON_SPAWN */
        for (unsigned step = 0u; step < 8u; ++step) {
            Tick(fake_mod, 0.05f, NULL);
        }
        CHECK(g_tracked_laats[0].state == HEAVY_LAAT_SLOT_AIRBORNE && g_tracked_laats[0].entity == mod1401_eid,
              "0.30s EM sweep auto-enrolls Modifier-1401 SEAF dropship (0xA56F9F7E8CD25D04)");
        memcpy(g_health_rows + 3u * 0x1B8u + 0x14u, &hit_hp, 4u);

        for (unsigned step = 0u; step < 120u && g_tracked_laats[0].state != HEAVY_LAAT_SLOT_FREE; ++step) {
            Tick(fake_mod, 0.05f, NULL);
        }
        int saw_fb_39 = 0, saw_fb_153 = 0, saw_fb_81 = 0;
        for (unsigned e = 0u; e < g_mock_explosion_count; ++e) {
            if (g_mock_explosions[e].type == HF_EXPLOSION_GUNSHIP_BEHAVIOR) saw_fb_39 = 1;
            if (g_mock_explosions[e].type == HF_EXPLOSION_DROPSHIP_BEHAVIOR) saw_fb_153 = 1;
            if (g_mock_explosions[e].type == HF_EXPLOSION_DROPSHIP_VEHICLE_CRASH) saw_fb_81 = 1;
        }
        CHECK(s_removed_count == 1u && s_removed_order[0] == mod1401_eid &&
              saw_fb_39 == 1 && saw_fb_153 == 1 && saw_fb_81 == 1,
              "real damage to modifier-1401 still triggers 39u + catalogued 153u/81u crash blasts");

        g_mock_refuse_exp130 = 0;
        for (bool at_launch : {true, false}) {
            HeavyLaatCombatTick(fake_mod, .05f, HF_STATE_SHIP);
            init_mock_world();
            constexpr uint32_t eid = 0xA802, index = 14;
            put_actor(index, eid, HEAVY_LAAT_RES_MOD1401, 20, 20, 50);
            g_transform_descs[index] = g_factory_obj + 0xF32F18 + index*24;
            mock_map_put(g_bhv_buckets, 256, eid, 0);
            const int32_t behaviour[] = {667, 0, 2};
            memcpy(g_bhv_rows, behaviour, sizeof behaviour);
            HeavyLaatNotifySpawn(eid, HEAVY_LAAT_RES_MOD1401);
            HeavyLaatCombatTick(fake_mod, .05f, HF_STATE_MISSION);
            auto* health = g_health_rows + index*0x1B8;
            memcpy(health + 0x14, &hit_hp, 4);
            if (!at_launch) {
                HeavyLaatCombatTick(fake_mod, .05f, HF_STATE_MISSION);
                CHECK(query(eid, nullptr, nullptr, nullptr), "descent begins with a published crash");
                memset(health + 0x14, 0, 4);
            }
            health[0x19C] = 2;
            uint8_t prior_health[0x1B8];
            memcpy(prior_health, health, sizeof prior_health);
            const unsigned blasts = g_mock_explosion_count, velocities = s_vel_calls;
            const LONG64 revision = HeavyLaatCrashRevision();
            test_ray = [](uint32_t, const float*, const float*, float, uint32_t, void*, uint32_t) -> uint32_t {
                const int32_t extraction = HEAVY_EXTRACTION_BEHAVIOUR_ID;
                memcpy(g_bhv_rows, &extraction, 4);
                return 0;
            };
            HeavyLaatCombatTick(fake_mod, .05f, HF_STATE_MISSION);
            test_ray = nullptr;
            CHECK(g_bhv_rows[0] == 202 && g_tracked_laats[0].state == HEAVY_LAAT_SLOT_FREE &&
                  HeavyLaatCrashRevision() > revision && crash_table_empty(),
                  "extraction during either terrain scan retires the hull and withdraws its pose immediately");
            CHECK(g_mock_explosion_count == blasts && s_vel_calls == velocities &&
                  !memcmp(prior_health, health, sizeof prior_health),
                  "a terrain callback switching to extraction vetoes blasts, health holds and velocity");
        }
        verify_crash_callbacks(api, fake_mod);
        verify_high_shootdowns(fake_mod);
        verify_cliff_shootdowns(fake_mod);
        g_test_remove_entity_override = NULL;
        g_test_set_velocity_override = NULL;
        g_test_move_object_override = NULL;
        g_test_mark_replicated_override = NULL;
        g_test_behaviour_face_override = NULL;
    }

    /* 5c. Review #108 Regression Suite:
     *     - Pelican Turret shared-record guard + OnEntitiesReadyLaat pre-tick demotion & transient restore-write retry
     *     - Fail-closed missing BehaviorManager entry on allowlisted SEAF LAAT
     *     - Re-resolved BHV_FLAGS map address on restore after component row relocation
     *     - No fire at enemies immediately under the landing point
     *     - Bound in-flight reservation isolation against unreserved & departing shuttle crashes */
    {
        g_mock_state = HF_STATE_SHIP;
        g_mock_role = HF_SESSION_SOLO;
        g_test_now_ms_override = 590000ULL;
        Tick(fake_mod, 2.5f, NULL);
        init_mock_world();

        /* 1. Turret shared-record guard */
        g_mock_share_tur_hcd = 1;
        HeavyLaatSyncHealthTemplates(1);
        uint32_t tur_armor = 0u;
        memcpy(&tur_armor, g_hcd_turret + 0x118u, 4u);
        CHECK(tur_armor == 5u && g_laat_tpl_backups[0].held == 0,
              "shared-record guard refuses to modify HealthComponentData aliased with Pelican Chin Turret");
        g_mock_share_tur_hcd = 0;
        HeavyLaatSyncHealthTemplates(0);

        /* 2. OnEntitiesReadyLaat applies template BEFORE first mission Tick, then immediate demotion + transient write failure retries until restored! */
        CHECK(g_entities_ready_cb != NULL, "HF_EVENT_ENTITIES_READY callback registered");
        g_mock_state = HF_STATE_MISSION;
        g_mock_role = HF_SESSION_SOLO;
        if (g_entities_ready_cb) g_entities_ready_cb(fake_mod, HF_EVENT_ENTITIES_READY, NULL);
        uint32_t cur_a116 = 0u;
        memcpy(&cur_a116, g_hcd_strat116 + 0x118u, 4u);
        CHECK(cur_a116 == 2u && HeavyLaatAnyTemplateHeld() == 1,
              "OnEntitiesReadyLaat lowers SEAF LAAT armor on mission host before first combat tick");

        /* A queued callback can arrive before the first owning frame. */
        HeavyLaatNotifySpawn(0xE501u, HEAVY_LAAT_RES_STRAT116);
        HeavyRecordAdmittedSeafShuttle(g_test_now_ms_override,0);
        CHECK(g_pending_laat_count==1 && g_inflight_shuttles[0].remaining_troops==6,
              "pre-tick pending and reservation accepted");
        /* Demote BEFORE any host mission Tick + fail first restore write -> must retain held=1 and succeed on retry! */
        g_mock_role = HF_SESSION_JOINER;
        g_mock_fail_hcd_write = 1;
        Tick(fake_mod, 0.05f, NULL);
        memcpy(&cur_a116, g_hcd_strat116 + 0x118u, 4u);
        CHECK(cur_a116 == 2u && HeavyLaatAnyTemplateHeld() == 1,
              "failed restore write retains b.held=1 even when demoted before first active mission tick");
        CHECK(!g_pending_laat_count && !g_inflight_shuttles[0].remaining_troops,
              "pre-tick demotion cannot rebind old queue or cargo");
        g_mock_fail_hcd_write = 0;
        Tick(fake_mod, 0.05f, NULL);
        memcpy(&cur_a116, g_hcd_strat116 + 0x118u, 4u);
        CHECK(cur_a116 == 5u && HeavyLaatAnyTemplateHeld() == 0,
              "subsequent tick retries and restores HealthComponentData cleanly after write recovery");

        /* 3. Fail-closed missing BehaviorManager entry */
        g_mock_role = HF_SESSION_SOLO;
        g_mock_mission_mode = 3u;
        g_mock_player_life = 3u;
        g_test_now_ms_override = 591000ULL;
        Tick(fake_mod, 0.30f, NULL); /* Complete Tick's initial mission-entry reset before reservation tests */
        g_mock_projectile_count = 0u;
        g_mock_explosion_count = 0u;
        {
            uint32_t no_bhv_eid = 0xE501u;
            uint64_t sres = HEAVY_LAAT_RES_STRAT116;
            uint8_t* nd = g_factory_obj + 0xF32F18u + 17u * 24u;
            memcpy(nd + 0u, &sres, 8u);
            memcpy(nd + 8u, &no_bhv_eid, 4u);
            nd[20u] = 1u;
            mock_map_put(g_transform_buckets, 256u, no_bhv_eid, 6u);
            float npos[3] = { 105.0f, 205.0f, 70.0f };
            memcpy(g_transform_rows + 6u * 0xA4u, npos, 12u);
            g_transform_descs[6u] = nd;
            mock_map_put(g_health_buckets, 256u, no_bhv_eid, 6u);
            int32_t nhp = 10;
            memcpy(g_health_rows + 6u * 0x1B8u + 0x14u, &nhp, 4u);
            CHECK(HeavyVerifyLiveShootableLaat(g_fake_game, no_bhv_eid, NULL, NULL, NULL, NULL, NULL, NULL) == 0,
                  "missing BehaviorManager entry fails closed on allowlisted SEAF LAAT");
            memset(nd, 0, 24u);
        }

        /* 4. No close-range shots + BHV_FLAGS row relocation on restore + bound reservation isolation */
        static unsigned s_c5_removed = 0u;
        struct C5Rem {
            static void call(void* em_root, uint32_t eid) {
                if (em_root == (void*)g_factory_obj && eid != 0u) {
                    ++s_c5_removed;
                    for (uint32_t s = 0; s < 2048u; ++s) {
                        uint32_t cur = 0u;
                        memcpy(&cur, g_factory_obj + 0xF32F18u + (size_t)s * 24u + 8u, 4u);
                        if (cur == eid) { memset(g_factory_obj + 0xF32F18u + (size_t)s * 24u, 0, 24u); break; }
                    }
                }
            }
        };
        g_test_remove_entity_override = C5Rem::call;

        /* Place 8 enemies directly under x=102, y=202 (dx=2, dy=2, inside the minimum engagement distance) */
        for (uint32_t e = 0u; e < 8u; ++e) {
            uint32_t eid = 0xD600u + e;
            uint64_t eres = 0x0002BA767DF856F3ULL;
            uint8_t* d = g_factory_obj + 0xF32F18u + (size_t)(90u + e) * 24u;
            memcpy(d + 0u, &eres, 8u);
            memcpy(d + 8u, &eid, 4u);
            d[20u] = 1u;
            uint32_t mrow = 70u + e;
            mock_map_put(g_transform_buckets, 256u, eid, mrow);
            float ep[3] = { 103.5f, 203.5f, 15.0f };
            memcpy(g_transform_rows + (size_t)mrow * 0xA4u, ep, 12u);
            g_transform_descs[mrow] = d;
            mock_map_put(g_health_buckets, 256u, eid, mrow);
            int32_t ehp = 150;
            memcpy(g_health_rows + (size_t)mrow * 0x1B8u + 0x14u, &ehp, 4u);
        }

        const uint32_t reloc_shuttle = 0xE601u;
        {
            uint64_t sres = HEAVY_LAAT_RES_STRAT116;
            uint8_t* sd = g_factory_obj + 0xF32F18u + 18u * 24u;
            memcpy(sd + 0u, &sres, 8u);
            memcpy(sd + 8u, &reloc_shuttle, 4u);
            sd[20u] = 1u;
            mock_map_put(g_transform_buckets, 256u, reloc_shuttle, 7u);
            float spos[3] = { 102.0f, 202.0f, 70.0f };
            memcpy(g_transform_rows + 7u * 0xA4u, spos, 12u);
            g_transform_descs[7u] = sd;
            mock_map_put(g_anchor_buckets, 256u, reloc_shuttle, 2u);
            float anc[3] = { 102.0f, 202.0f, 15.0f };
            memcpy(g_anchor_rows + 2u * 0x20u, anc, 12u);
            mock_map_put(g_bhv_buckets, 256u, reloc_shuttle, 2u);
            int32_t bid = 667, bstg = 2;
            memcpy(g_bhv_rows + 2u * 0x1F8u + 0x00u, &bid, 4u);
            memcpy(g_bhv_rows + 2u * 0x1F8u + 0x08u, &bstg, 4u);
            mock_map_put(g_bhv_flags_buckets, 256u, reloc_shuttle, 3u);
            g_bhv_flags_vals[3] = HEAVY_LAAT_UNTARGETED_BIT | 0x33ULL;
            mock_map_put(g_health_buckets, 256u, reloc_shuttle, 7u);
            int32_t shp = HEAVY_LAAT_COMBAT_MAX_HP;
            memcpy(g_health_rows + 7u * 0x1B8u + 0x14u, &shp, 4u);
        }

        HeavyClearInflightSeaf();
        /* Reserve +6 for Stratagem-116 shuttle `reloc_shuttle` */
        g_test_now_ms_override = 595000ULL;
        HeavyRecordAdmittedSeafShuttle(595000ULL, 0, HEAVY_LAAT_RES_STRAT116);
        HfSpawnEvent sp6{};
        sp6.info.size = sizeof sp6;
        sp6.info.kind = HF_ON_SPAWN;
        sp6.entity = reloc_shuttle;
        sp6.resource = HEAVY_LAAT_RES_STRAT116;
        sp6.authority = 1u;
        OnSeafSpawnWatch(fake_mod, &sp6.info, NULL);

        g_mock_projectile_count = 0u;
        g_test_now_ms_override = 595100ULL;
        poison_stack();
        for (unsigned step = 0u; step < 12u; ++step) {
            Tick(fake_mod, 0.05f, NULL);
        }
        CHECK(g_mock_projectile_count == 0u,
              "nearby enemies under the shuttle do not trigger any automatic shots");
        CHECK(g_inflight_shuttles[0].bound_entity == reloc_shuttle && g_inflight_shuttles[0].remaining_troops == 6,
              "Stratagem-116 reservation binds specifically to enrolled Stratagem-116 shuttle");

        int32_t released_stg = 8;
        memcpy(g_bhv_rows + 2u * 0x1F8u + 0x08u, &released_stg, 4u);
        Tick(fake_mod, 0.05f, NULL);
        CHECK(g_tracked_laats[0].state == HEAVY_LAAT_SLOT_DEPARTING &&
              (g_bhv_flags_vals[3] & HEAVY_LAAT_UNTARGETED_BIT) != 0ULL,
              "touchdown transitions to DEPARTING while preserving native targeting protection bit 35");

        /* Demote HOST -> JOINER then re-enter mission host and re-enroll departing reloc_shuttle */
        g_mock_role = HF_SESSION_JOINER;
        Tick(fake_mod, 0.05f, NULL);
        g_mock_role = HF_SESSION_SOLO;
        g_test_now_ms_override = 595500ULL;
        Tick(fake_mod, 0.35f, NULL);

        /* 5. Same-resource (0x3EC790806D0B0540) unreserved isolation + delayed-enrollment correlation +
         *    absent-RideManager 1-frame passenger motion-read failure retry: */
        HeavyClearInflightSeaf();
        s_c5_removed = 0u;
        float expected_anc[3] = { 102.0f, 202.0f, 15.0f };
        g_test_now_ms_override = 596000ULL;
        HeavyRecordAdmittedSeafShuttle(596000ULL, 0, HEAVY_LAAT_RES_STRAT116, expected_anc, 0);
        g_test_now_ms_override = 596100ULL;

        /* Spawn THREE non-reserved shuttles and crash them ALL:
         *  (a) departing unloaded `reloc_shuttle` (0xE601, same resource, cargo_released == 1),
         *  (b) same-resource `sweep_116` (0xE603, HEAVY_LAAT_RES_STRAT116 at SAME anchor, discovered ONLY by 0.30s EM sweep, no HF_ON_SPAWN!),
         *  (c) same-resource `other_anc_116` (0xE604, HEAVY_LAAT_RES_STRAT116 via HF_ON_SPAWN at unrelated beacon {185, 275, 15})!
         * NONE of the three may bind or release the admitted +6 reservation for {102, 202, 15}! */
        const uint32_t sweep_116 = 0xE603u;
        const uint32_t other_anc_116 = 0xE604u;
        {
            int32_t low_hp = 100, bid = 667, bstg = 2;
            memcpy(g_health_rows + 7u * 0x1B8u + 0x14u, &low_hp, 4u); /* shoot down departing reloc_shuttle */

            /* (b) sweep_116: same resource + same anchor, NO HF_ON_SPAWN */
            uint64_t sres = HEAVY_LAAT_RES_STRAT116;
            uint8_t* d1 = g_factory_obj + 0xF32F18u + 19u * 24u;
            memcpy(d1 + 0u, &sres, 8u);
            memcpy(d1 + 8u, &sweep_116, 4u);
            d1[20u] = 1u;
            mock_map_put(g_transform_buckets, 256u, sweep_116, 8u);
            float p1[3] = { 105.0f, 205.0f, 62.0f };
            memcpy(g_transform_rows + 8u * 0xA4u, p1, 12u);
            g_transform_descs[8u] = d1;
            mock_map_put(g_anchor_buckets, 256u, sweep_116, 3u);
            memcpy(g_anchor_rows + 3u * 0x20u, expected_anc, 12u);
            mock_map_put(g_bhv_buckets, 256u, sweep_116, 3u);
            memcpy(g_bhv_rows + 3u * 0x1F8u + 0x00u, &bid, 4u);
            memcpy(g_bhv_rows + 3u * 0x1F8u + 0x08u, &bstg, 4u);
            mock_map_put(g_health_buckets, 256u, sweep_116, 8u);
            memcpy(g_health_rows + 8u * 0x1B8u + 0x14u, &low_hp, 4u);

            /* (c) other_anc_116: same resource + HF_ON_SPAWN, different beacon {185, 275, 15} */
            uint8_t* d2 = g_factory_obj + 0xF32F18u + 20u * 24u;
            memcpy(d2 + 0u, &sres, 8u);
            memcpy(d2 + 8u, &other_anc_116, 4u);
            d2[20u] = 1u;
            mock_map_put(g_transform_buckets, 256u, other_anc_116, 9u);
            float p2[3] = { 185.0f, 275.0f, 62.0f };
            float anc2[3] = { 185.0f, 275.0f, 15.0f };
            memcpy(g_transform_rows + 9u * 0xA4u, p2, 12u);
            g_transform_descs[9u] = d2;
            mock_map_put(g_anchor_buckets, 256u, other_anc_116, 4u);
            memcpy(g_anchor_rows + 4u * 0x20u, anc2, 12u);
            mock_map_put(g_bhv_buckets, 256u, other_anc_116, 4u);
            memcpy(g_bhv_rows + 4u * 0x1F8u + 0x00u, &bid, 4u);
            memcpy(g_bhv_rows + 4u * 0x1F8u + 0x08u, &bstg, 4u);
            mock_map_put(g_health_buckets, 256u, other_anc_116, 9u);
            memcpy(g_health_rows + 9u * 0x1B8u + 0x14u, &low_hp, 4u);
        }
        HfSpawnEvent sp_other{};
        sp_other.info.size = sizeof sp_other;
        sp_other.info.kind = HF_ON_SPAWN;
        sp_other.entity = other_anc_116;
        sp_other.resource = HEAVY_LAAT_RES_STRAT116;
        sp_other.authority = 1u;
        OnSeafSpawnWatch(fake_mod, &sp_other.info, NULL);

        for (unsigned step = 0u; step < 55u; ++step) {
            Tick(fake_mod, 0.05f, NULL);
        }
        CHECK(s_c5_removed == 3u &&
              g_inflight_shuttles[0].remaining_troops == 6 &&
              g_inflight_shuttles[0].bound_entity == 0u,
              "crashing departing shuttle + same-resource sweep shuttle + same-resource other-anchor shuttle preserves admitted +6 reservation");

        /* Now test DELAYED ENROLLMENT of the actual admitted Stratagem-116 shuttle (`admitted_116` = 0xE605)
         * PLUS a passenger (`0xE615`) ABSENT from RideManager with a 1-frame motion-read failure at impact! */
        s_c5_removed = 0u;
        static uint32_t s_c5_order[8];
        static unsigned s_c5_order_n = 0u;
        s_c5_order_n = 0u;
        struct C5OrderRem {
            static void call(void* em_root, uint32_t eid) {
                if (em_root == (void*)g_factory_obj && eid != 0u) {
                    if (s_c5_order_n < 8u) s_c5_order[s_c5_order_n++] = eid;
                    for (uint32_t s = 0; s < 2048u; ++s) {
                        uint32_t cur = 0u;
                        memcpy(&cur, g_factory_obj + 0xF32F18u + (size_t)s * 24u + 8u, 4u);
                        if (cur == eid) { memset(g_factory_obj + 0xF32F18u + (size_t)s * 24u, 0, 24u); break; }
                    }
                }
            }
        };
        g_test_remove_entity_override = C5OrderRem::call;

        const uint32_t admitted_116 = 0xE605u;
        const uint32_t no_ride_pass = 0xE615u;
        {
            uint64_t sres = HEAVY_LAAT_RES_STRAT116;
            uint8_t* da = g_factory_obj + 0xF32F18u + 21u * 24u;
            memcpy(da + 0u, &sres, 8u);
            memcpy(da + 8u, &admitted_116, 4u);
            da[20u] = 1u;
            mock_map_put(g_transform_buckets, 256u, admitted_116, 10u);
            float pa[3] = { 104.0f, 204.0f, 65.0f };
            memcpy(g_transform_rows + 10u * 0xA4u, pa, 12u);
            g_transform_descs[10u] = da;
            mock_map_put(g_health_buckets, 256u, admitted_116, 10u);
            int32_t hp = HEAVY_LAAT_COMBAT_MAX_HP;
            memcpy(g_health_rows + 10u * 0x1B8u + 0x14u, &hp, 4u);
            /* Intentionally omit BehaviorManager & BHV_ANCHORS on frame 1 to test delayed enrollment! */

            /* Passenger 0xE615 in PassengerComponent row 1, ABSENT from RideManager, parented (parent=10) inside shuttle */
            uint64_t pres = g_seaf_soldier_hashes[0];
            uint8_t* dp = g_factory_obj + 0xF32F18u + 22u * 24u;
            memcpy(dp + 0u, &pres, 8u);
            memcpy(dp + 8u, &no_ride_pass, 4u);
            dp[20u] = 1u;
            mock_map_put(g_transform_buckets, 256u, no_ride_pass, 11u);
            memcpy(g_transform_rows + 11u * 0xA4u, pa, 12u);
            int32_t parent_idx = 10;
            memcpy(g_transform_records + 11u * 0x84u + 0x3Cu, &parent_idx, 4u);
            g_transform_descs[11u] = dp;
            mock_map_put(g_health_buckets, 256u, no_ride_pass, 11u);
            int32_t php = 100;
            memcpy(g_health_rows + 11u * 0x1B8u + 0x14u, &php, 4u);
            mock_map_put(g_passenger_buckets, 256u, admitted_116, 1u);
            memcpy(g_passenger_rows + 1u * 0x3D8u + 0x280u, &no_ride_pass, 4u);
        }

        g_test_now_ms_override = 596300ULL;
        HfSpawnEvent sp_adm{};
        sp_adm.info.size = sizeof sp_adm;
        sp_adm.info.kind = HF_ON_SPAWN;
        sp_adm.entity = admitted_116;
        sp_adm.resource = HEAVY_LAAT_RES_STRAT116;
        sp_adm.authority = 1u;
        OnSeafSpawnWatch(fake_mod, &sp_adm.info, NULL);

        /* Frame 1: BehaviorManager not populated yet -> pending spawn retained, not enrolled yet */
        g_test_now_ms_override = 596350ULL;
        Tick(fake_mod, 0.05f, NULL);
        CHECK(g_pending_laat_count == 1u && g_inflight_shuttles[0].bound_entity == 0u,
              "delayed BehaviorManager retains HF_ON_SPAWN entry in pending queue for retry");

        /* Frame 2: Populate BehaviorManager ( omits BHV_ANCHORS for one more frame! ) */
        {
            mock_map_put(g_bhv_buckets, 256u, admitted_116, 5u);
            int32_t bid = 667, bstg = 2;
            memcpy(g_bhv_rows + 5u * 0x1F8u + 0x00u, &bid, 4u);
            memcpy(g_bhv_rows + 5u * 0x1F8u + 0x08u, &bstg, 4u);
        }
        g_test_now_ms_override = 596400ULL;
        Tick(fake_mod, 0.05f, NULL);
        CHECK(g_pending_laat_count == 0u && g_inflight_shuttles[0].bound_entity == 0u,
              "enrolled shuttle waits for BHV_ANCHORS before binding anchor-correlated reservation");

        /* Frame 3: Populate BHV_ANCHORS matching expected_anc -> binds reservation! */
        mock_map_put(g_anchor_buckets, 256u, admitted_116, 5u);
        memcpy(g_anchor_rows + 5u * 0x20u, expected_anc, 12u);
        g_test_now_ms_override = 596450ULL;
        Tick(fake_mod, 0.05f, NULL);
        CHECK(g_inflight_shuttles[0].bound_entity == admitted_116 && g_inflight_shuttles[0].remaining_troops == 6,
              "delayed enrollment + delayed BHV_ANCHORS binds admitted shuttle reservation cleanly");

        /* Shoot down `admitted_116` and inject 1-frame motion-read failure on absent-RideManager passenger `no_ride_pass` (row 11) */
        {
            int32_t low_hp = 100;
            memcpy(g_health_rows + 10u * 0x1B8u + 0x14u, &low_hp, 4u);
        }
        int deferred_no_ride = 0;
        for (unsigned step = 0u; step < 55u; ++step) {
            int slot_idx = -1;
            for (unsigned s = 0u; s < HEAVY_MAX_TRACKED_LAATS; ++s) {
                if (g_tracked_laats[s].state == HEAVY_LAAT_SLOT_CRASHING &&
                    g_tracked_laats[s].entity == admitted_116) {
                    slot_idx = (int)s;
                    break;
                }
            }
            if (!deferred_no_ride && slot_idx >= 0 && g_tracked_laats[slot_idx].crash_pos[2] <= 21.0f) {
                g_mock_fail_motion_row = 11; /* Fail motion read ONLY for passenger 0xE615 */
            }
            Tick(fake_mod, 0.05f, NULL);
            if (g_mock_fail_motion_row == 11 && slot_idx >= 0 && g_tracked_laats[slot_idx].impact_fx_stage == 3u) {
                deferred_no_ride = 1;
                CHECK(s_c5_order_n == 0u && g_tracked_laats[slot_idx].state == HEAVY_LAAT_SLOT_CRASHING,
                      "1-frame motion-read failure on absent-RideManager passenger defers hull RemoveEntity");
                /* Next frame: allow mrows (> 6m from impact) but fail mrecords+midx*0x84+0x3C parent-link read! */
                g_mock_fail_motion_row = -1;
                g_mock_fail_parent_row = 11;
                Tick(fake_mod, 0.05f, NULL);
                CHECK(s_c5_order_n == 0u && g_tracked_laats[slot_idx].state == HEAVY_LAAT_SLOT_CRASHING,
                      "1-frame parent-link read failure on >6m absent-RideManager passenger also defers hull RemoveEntity");
                g_mock_fail_parent_row = -1;
                Tick(fake_mod, 0.05f, NULL);
                break;
            }
        }
        g_mock_fail_motion_row = -1;
        g_mock_fail_parent_row = -1;
        CHECK(deferred_no_ride == 1 && s_c5_order_n == 2u &&
              s_c5_order[0] == no_ride_pass && s_c5_order[1] == admitted_116 &&
              g_inflight_shuttles[0].remaining_troops == 0,
              "after motion+parent read recovery, absent-RideManager passenger is removed BEFORE hull and bound reservation clears");

        g_test_remove_entity_override = NULL;
    }

    /* 5d. Every seed retains native protection. Real damage may still
     * destroy a shuttle above the ramp once its seats are proven empty. */
    {
        g_mock_state = HF_STATE_SHIP;
        g_mock_role = HF_SESSION_SOLO;
        g_test_now_ms_override = 610000ULL;
        Tick(fake_mod, 2.5f, NULL);
        init_mock_world();
        g_mock_state = HF_STATE_MISSION;
        g_mock_mission_mode = 3u;

        for (unsigned e = 0u; e < 8u; ++e) {
            uint32_t eeid = 0xD100u + e;
            uint64_t eres = 0x856E9710E45E760FULL;
            uint8_t* ed = g_factory_obj + 0xF32F18u + (size_t)(30u + e) * 24u;
            memcpy(ed + 0u, &eres, 8u);
            memcpy(ed + 8u, &eeid, 4u);
            ed[20u] = 1u;
            uint32_t trow = 20u + e;
            mock_map_put(g_transform_buckets, 256u, eeid, trow);
            float epos[3] = { 130.0f + (float)e * 4.0f, 225.0f, 15.0f };
            memcpy(g_transform_rows + (size_t)trow * 0xA4u, epos, 12u);
            g_transform_descs[trow] = ed;
            mock_map_put(g_health_buckets, 256u, eeid, trow);
            int32_t ehp = 150;
            memcpy(g_health_rows + (size_t)trow * 0x1B8u + 0x14u, &ehp, 4u);
        }

        static unsigned s_d_removed = 0u;
        static uint32_t s_d_removed_eids[16];
        struct DRem {
            static void call(void* em_root, uint32_t eid) {
                if (em_root == (void*)g_factory_obj && eid != 0u) {
                    if (s_d_removed < 16u) s_d_removed_eids[s_d_removed] = eid;
                    ++s_d_removed;
                    for (uint32_t s = 0; s < 2048u; ++s) {
                        uint32_t cur = 0u;
                        memcpy(&cur, g_factory_obj + 0xF32F18u + (size_t)s * 24u + 8u, 4u);
                        if (cur == eid) { memset(g_factory_obj + 0xF32F18u + (size_t)s * 24u, 0, 24u); break; }
                    }
                }
            }
        };
        g_test_remove_entity_override = DRem::call;

        /* No automatic losses or deliberate AI exposure. */
        {
            const uint32_t probe_eid = 0xE701u;
            uint64_t sres = HEAVY_LAAT_RES_STRAT116;
            uint8_t* dp = g_factory_obj + 0xF32F18u + 40u * 24u;
            memcpy(dp + 0u, &sres, 8u);
            memcpy(dp + 8u, &probe_eid, 4u);
            dp[20u] = 1u;
            mock_map_put(g_transform_buckets, 256u, probe_eid, 30u);
            float ppos[3] = { 100.0f, 200.0f, 65.0f };
            memcpy(g_transform_rows + 30u * 0xA4u, ppos, 12u);
            g_transform_descs[30u] = dp;
            mock_map_put(g_bhv_buckets, 256u, probe_eid, 7u);
            int32_t bid = 667, bstg = 2;
            memcpy(g_bhv_rows + 7u * 0x1F8u + 0x00u, &bid, 4u);
            memcpy(g_bhv_rows + 7u * 0x1F8u + 0x08u, &bstg, 4u);
            mock_map_put(g_bhv_flags_buckets, 256u, probe_eid, 11u);
            mock_map_put(g_health_buckets, 256u, probe_eid, 30u);
            int32_t hp = HEAVY_LAAT_COMBAT_MAX_HP;
            memcpy(g_health_rows + 30u * 0x1B8u + 0x14u, &hp, 4u);

            {
                HeavyInflightShuttle saved[HEAVY_MAX_INFLIGHT_SHUTTLES];
                memcpy(saved, g_inflight_shuttles, sizeof saved);
                int prev_living=g_inflight_last_living;
                memset(g_inflight_shuttles,0,sizeof g_inflight_shuttles);
                memset(g_tracked_laats,0,sizeof g_tracked_laats);
                uint32_t prior_rng=g_laat_rng;
                CHECK(HeavyLaatEnrollEntity(g_fake_game, probe_eid, HEAVY_LAAT_RES_MOD1401,15.f,1,1001,1,0)==-1,
                    "wrong resource delayed event denied before enrollment");
                CHECK(g_tracked_laats[0].state==HEAVY_LAAT_SLOT_FREE && g_laat_rng==prior_rng,"no stale enrollment or cohort roll");
                HeavyRecordAdmittedSeafShuttle(1000,0,sres,NULL,0);
                CHECK(HeavyLaatEnrollEntity(g_fake_game,probe_eid,sres,15.f,1,1001,0,1)==1,"same-resource observation tracked");
                const HeavyTrackedLaat& entry=g_tracked_laats[0];
                CHECK(entry.ambiguous_origin && !entry.reservation_bound,"unanchored ambiguous origin left unbound");
                CHECK(!HeavyBindInflightShuttleEntity(probe_eid,sres,1,1001,0,0,NULL,entry.ambiguous_origin),"retry cannot shed ambiguity");
                CHECK(HeavyBindInflightShuttleEntity(probe_eid,sres,1,1001,1,0,NULL,1),"admitted scope confirms one reservation");
                CHECK(!HeavyBindInflightShuttleEntity(probe_eid,HEAVY_LAAT_RES_MOD1401,1,1001,1,0,NULL,0),"already-bound mismatch denied");
                CHECK(!HeavyBindInflightShuttleEntity(probe_eid,sres,1,999,1,0,NULL,0),"pre-admission generation denied");
                CHECK(!HeavyBindInflightShuttleEntity(probe_eid,sres,0,1001,1,0,NULL,0),"sweep cannot acquire binding");
                HeavyReleaseInflightShuttleForEntity(probe_eid,HEAVY_LAAT_RES_MOD1401,1001);
                HeavyReleaseInflightShuttleForEntity(probe_eid,sres,999);
                CHECK(!HeavyBindInflightShuttleEntity(probe_eid,sres,1,1002,1,0,NULL,0),"same resource, different spawn in the same window");
                CHECK(HeavyBindInflightShuttleEntity(probe_eid,sres,1,1001,1,0,NULL,0),"same spawn and resource revalidated");
                HeavyReleaseInflightShuttleForEntity(probe_eid,sres,1002);
                CHECK(g_inflight_shuttles[0].bound_entity==probe_eid,"mismatched release retains original ticket");
                HeavyReleaseInflightShuttleForEntity(probe_eid,sres,1001);
                CHECK(!g_inflight_shuttles[0].remaining_troops,"valid matching release");
                memcpy(g_inflight_shuttles,saved,sizeof saved);g_inflight_last_living=prev_living;
                memset(g_tracked_laats,0,sizeof g_tracked_laats);g_laat_rng=prior_rng;
                puts("LAAT_ORIGIN tested reservation origin, retry ambiguity, stale identity and release controls");
            }
            for (uint32_t n = 1; n <= 2000; ++n) {
                for (int released = 0; released < 2; ++released) {
                    int32_t stage = released ? 7 : 2;
                    memcpy(g_bhv_rows + 7u*0x1F8u + 8, &stage, 4);
                    g_laat_rng = n;
                    g_bhv_flags_vals[11] = HEAVY_LAAT_UNTARGETED_BIT | 0x11ULL;
                    memset(g_tracked_laats, 0, sizeof g_tracked_laats);
                    CHECK(HeavyLaatEnrollEntity(g_fake_game, probe_eid, sres, 15.f, 0, 0, 0, 0) == 1 &&
                          g_tracked_laats[0].state == (released ? HEAVY_LAAT_SLOT_DEPARTING : HEAVY_LAAT_SLOT_AIRBORNE),
                          "enrollment follows native flight stage");
                    CHECK(g_laat_rng == n && g_bhv_flags_vals[11] == (HEAVY_LAAT_UNTARGETED_BIT | 0x11ULL),
                          "neither approach nor takeoff rolls a loss or exposes the hull to enemy AI");
                }
            }
            memset(dp, 0, 24u);
            memset(g_tracked_laats, 0, sizeof g_tracked_laats);
        }

        /* 2. Full ramp, safe climb and real takeoff hit. */
        {
            const uint32_t tk_eid = 0xE750u;
            uint64_t sres = HEAVY_LAAT_RES_STRAT116;
            uint8_t* dt = g_factory_obj + 0xF32F18u + 41u * 24u;
            memcpy(dt + 0u, &sres, 8u);
            memcpy(dt + 8u, &tk_eid, 4u);
            dt[20u] = 1u;
            mock_map_put(g_transform_buckets, 256u, tk_eid, 31u);
            float tpos[3] = { 102.0f, 202.0f, 55.0f };
            float tvel[3] = { 0.0f, 0.0f, -6.0f };
            float tanc[3] = { 102.0f, 202.0f, 15.0f };
            memcpy(g_transform_rows + 31u * 0xA4u, tpos, 12u);
            memcpy(g_transform_records + 31u * 0x84u, tvel, 12u);
            g_transform_descs[31u] = dt;
            mock_map_put(g_anchor_buckets, 256u, tk_eid, 8u);
            memcpy(g_anchor_rows + 8u * 0x20u, tanc, 12u);
            mock_map_put(g_bhv_buckets, 256u, tk_eid, 8u);
            int32_t bid = 667, bstg = 2;
            memcpy(g_bhv_rows + 8u * 0x1F8u + 0x00u, &bid, 4u);
            memcpy(g_bhv_rows + 8u * 0x1F8u + 0x08u, &bstg, 4u);
            mock_map_put(g_bhv_flags_buckets, 256u, tk_eid, 12u);
            g_bhv_flags_vals[12] = HEAVY_LAAT_UNTARGETED_BIT | 0x55ULL;
            mock_map_put(g_health_buckets, 256u, tk_eid, 31u);
            int32_t hp = HEAVY_LAAT_COMBAT_MAX_HP;
            memcpy(g_health_rows + 31u * 0x1B8u + 0x14u, &hp, 4u);

            mock_map_put(g_passenger_buckets, 256u, tk_eid, 2u);
            for (unsigned c = 0u; c < 6u; ++c) {
                uint32_t ceid = 0xE760u + c;
                uint64_t cres = g_seaf_soldier_hashes[0];
                uint8_t* cd = g_factory_obj + 0xF32F18u + (size_t)(42u + c) * 24u;
                memcpy(cd + 0u, &cres, 8u);
                memcpy(cd + 8u, &ceid, 4u);
                cd[20u] = 1u;
                uint32_t ctrow = 32u + c;
                mock_map_put(g_transform_buckets, 256u, ceid, ctrow);
                float cpos[3] = { 104.0f + (float)c, 204.0f, 15.0f };
                memcpy(g_transform_rows + (size_t)ctrow * 0xA4u, cpos, 12u);
                g_transform_descs[ctrow] = cd;
                mock_map_put(g_health_buckets, 256u, ceid, ctrow);
                int32_t chp = 100;
                memcpy(g_health_rows + (size_t)ctrow * 0x1B8u + 0x14u, &chp, 4u);
                memcpy(g_passenger_rows + 2u * 0x3D8u + 0x280u + (size_t)c * 4u, &ceid, 4u);
                mock_map_put(g_ride_buckets, 256u, ceid, 10u + c);
                uint32_t rval = 1u;
                memcpy(g_ride_rows + (size_t)(10u + c) * 8u, &rval, 4u);
            }

            g_mock_log_count = 0u;
            g_test_now_ms_override = 612000ULL;
            HfSpawnEvent sp_tk{};
            sp_tk.info.size = sizeof sp_tk;
            sp_tk.info.kind = HF_ON_SPAWN;
            sp_tk.entity = tk_eid;
            sp_tk.resource = sres;
            sp_tk.authority = 1u;
            OnSeafSpawnWatch(fake_mod, &sp_tk.info, NULL);
            Tick(fake_mod, 0.05f, NULL);

            CHECK(g_tracked_laats[0].state == HEAVY_LAAT_SLOT_AIRBORNE &&
                  (g_bhv_flags_vals[12] & HEAVY_LAAT_UNTARGETED_BIT) && !mock_logs_contain("cohort="),
                  "no scripted takeoff loss at enrollment");

            float pad_pos[3] = { 102.0f, 202.0f, 19.0f };
            memcpy(g_transform_rows + 31u * 0xA4u, pad_pos, 12u);
            int32_t ramp_stg = 7;
            memcpy(g_bhv_rows + 8u * 0x1F8u + 0x08u, &ramp_stg, 4u);
            Tick(fake_mod, 0.05f, NULL);
            CHECK(g_tracked_laats[0].state == HEAVY_LAAT_SLOT_DEPARTING &&
                  mock_logs_contain("SEAF_LAAT_ARRIVAL:") &&
                  mock_logs_contain("outcome=cargo_released"),
                  "touchdown transitions to DEPARTING and logs SEAF_LAAT_ARRIVAL");

            int32_t near_dead_hp = 40;
            memcpy(g_health_rows + 31u * 0x1B8u + 0x14u, &near_dead_hp, 4u);
            Tick(fake_mod, 0.05f, NULL);
            int32_t clamped_hp = 0;
            memcpy(&clamped_hp, g_health_rows + 31u * 0x1B8u + 0x14u, 4u);
            CHECK(g_tracked_laats[0].state == HEAVY_LAAT_SLOT_DEPARTING && clamped_hp >= 250,
                  "pad-unload guard clamps hm_hp >= 250 (420) and refuses crash while Clones are seated at alt=4m");

            for (unsigned c = 0u; c < 5u; ++c) {
                uint32_t unseated = 0x7FFFu;
                memcpy(g_ride_rows + (size_t)(10u + c) * 8u, &unseated, 4u);
            }
            float climb_pos[3] = { 102.0f, 202.0f, 37.0f };
            float climb_vel[3] = { 3.0f, 1.0f, 7.5f };
            memcpy(g_transform_rows + 31u * 0xA4u, climb_pos, 12u);
            memcpy(g_transform_records + 31u * 0x84u, climb_vel, 12u);
            memcpy(g_health_rows + 31u * 0x1B8u + 0x14u, &near_dead_hp, 4u);
            Tick(fake_mod, 0.05f, NULL);
            memcpy(&clamped_hp, g_health_rows + 31u * 0x1B8u + 0x14u, 4u);
            CHECK(g_tracked_laats[0].state == HEAVY_LAAT_SLOT_DEPARTING && clamped_hp >= 250,
                  "RideManager guard protects shuttle even above 14m while last trooper finishes disembarking");

            /* The last passenger is still seated. Expiring the initial HP
             * grace must not turn a failed manifest read into an empty hull. */
            g_tracked_laats[0].depart_age_s = 3.90f;
            g_mock_fail_passenger_read = 4;
            memcpy(g_health_rows + 31u * 0x1B8u + 0x14u, &near_dead_hp, 4u);
            Tick(fake_mod, 0.05f, NULL);
            memcpy(&clamped_hp, g_health_rows + 31u * 0x1B8u + 0x14u, 4u);
            CHECK(clamped_hp == HEAVY_LAAT_RAMP_PROTECT_MIN_HP,
                  "W02: unknown seats retain the original grace below four seconds");
            g_tracked_laats[0].depart_age_s = 4.0f;
            memcpy(g_health_rows + 31u * 0x1B8u + 0x14u, &near_dead_hp, 4u);
            const unsigned shots_before = g_mock_projectile_count;
            for (int i = 0; i < 12; ++i) {
                g_mock_fail_passenger_read = 4 + (i & 1);
                Tick(fake_mod, 0.05f, NULL);
            }
            memcpy(&clamped_hp, g_health_rows + 31u * 0x1B8u + 0x14u, 4u);
            printf("W02 unreadable departure: crashing=%d hp=%d removed=%u\n",
                   g_tracked_laats[0].state == HEAVY_LAAT_SLOT_CRASHING, clamped_hp, s_d_removed);
            CHECK(g_tracked_laats[0].state == HEAVY_LAAT_SLOT_DEPARTING && !s_d_removed &&
                  g_mock_projectile_count == shots_before && clamped_hp == near_dead_hp,
                  "W02: persistent passenger/ride uncertainty defers departure loss without extending HP grace");
            const HeavyTrackedLaat waiting = g_tracked_laats[0];
            g_mock_fail_passenger_read = 0;
            Tick(fake_mod, 0.05f, NULL);
            memcpy(&clamped_hp, g_health_rows + 31u * 0x1B8u + 0x14u, 4u);
            CHECK(g_tracked_laats[0].state == HEAVY_LAAT_SLOT_DEPARTING &&
                  clamped_hp == HEAVY_LAAT_RAMP_PROTECT_MIN_HP,
                  "W02: resumed seat evidence protects the last rider before normal takeoff");

            uint32_t unseated = 0x7FFFu;
            memcpy(g_ride_rows + 15u * 8u, &unseated, 4u);
            float tk_climb_pos[3] = { 106.0f, 204.0f, 41.0f };
            memcpy(g_transform_rows + 31u * 0xA4u, tk_climb_pos, 12u);
            int32_t full_hp = HEAVY_LAAT_COMBAT_MAX_HP;
            memcpy(g_health_rows + 31u * 0x1B8u + 0x14u, &full_hp, 4u);
            g_tracked_laats[0].combat_hp = full_hp;
            g_tracked_laats[0].last_hm_hp = full_hp;

            s_d_removed = 0u;
            g_mock_projectile_count = 0u;
            g_mock_log_count = 0u;
            for (unsigned step = 0; step < 120; ++step) Tick(fake_mod, 0.05f, NULL);
            CHECK(g_tracked_laats[0].state == HEAVY_LAAT_SLOT_DEPARTING &&
                  g_tracked_laats[0].combat_hp == full_hp && g_mock_projectile_count == 0 && !s_d_removed,
                  "no AA, fire or scripted damage on climb-out over enemies");
            memcpy(g_health_rows + 31u * 0x1B8u + 0x14u, &near_dead_hp, 4u);
            int saw_crashing = 0;
            for (unsigned step = 0u; step < 90u && g_tracked_laats[0].state != HEAVY_LAAT_SLOT_FREE; ++step) {
                Tick(fake_mod, 0.05f, NULL);
                if (g_tracked_laats[0].state == HEAVY_LAAT_SLOT_CRASHING) {
                    saw_crashing = 1;
                    float t, length;
                    CHECK(hellforge_hsp_query_crashing_shuttle(tk_eid, &t, &length, nullptr) &&
                          t >= 0 && t <= length && length < 1.5f, "short takeoff crash publishes its actual duration");
                }
            }
            CHECK(saw_crashing == 1 && g_mock_projectile_count == 0,
                  "real climb-out damage still starts the empty hull crash");
            CHECK(s_d_removed == 1u && s_d_removed_eids[0] == tk_eid,
                  "takeoff crash removes ONLY the empty shuttle hull and leaves all 6 disembarked Clones alive");
            CHECK(!mock_logs_contain("aa_volleys="), "no scripted anti-air traffic");
            CHECK(mock_logs_contain("SEAF_LAAT_SHOTDOWN:") &&
                  mock_logs_contain("phase=takeoff") &&
                  mock_logs_contain("passengers_cleared=0"),
                  "SEAF_LAAT_SHOTDOWN logs phase=takeoff and passengers_cleared=0");

            /* Replay the waiting slot against the now absent hull. */
            g_tracked_laats[0] = waiting;
            g_mock_fail_passenger_read = 5;
            Tick(fake_mod, 0.05f, NULL);
            CHECK(g_tracked_laats[0].state == HEAVY_LAAT_SLOT_FREE && s_d_removed == 1u,
                  "W02: a missing hull still retires once while seat evidence is unavailable");
            g_mock_fail_passenger_read = 0;
        }

        /* 3. Verify phase=approach logged on an approach shootdown */
        {
            const uint32_t ap_eid = 0xE790u;
            uint64_t sres = HEAVY_LAAT_RES_STRAT116;
            uint8_t* da = g_factory_obj + 0xF32F18u + 50u * 24u;
            memcpy(da + 0u, &sres, 8u);
            memcpy(da + 8u, &ap_eid, 4u);
            da[20u] = 1u;
            mock_map_put(g_transform_buckets, 256u, ap_eid, 40u);
            float apos[3] = { 104.0f, 204.0f, 58.0f };
            float avel[3] = { -10.0f, 0.0f, -2.0f };
            float aanc[3] = { 104.0f, 204.0f, 15.0f };
            memcpy(g_transform_rows + 40u * 0xA4u, apos, 12u);
            memcpy(g_transform_records + 40u * 0x84u, avel, 12u);
            g_transform_descs[40u] = da;
            mock_map_put(g_anchor_buckets, 256u, ap_eid, 9u);
            memcpy(g_anchor_rows + 9u * 0x20u, aanc, 12u);
            mock_map_put(g_bhv_buckets, 256u, ap_eid, 9u);
            int32_t bid = 667, bstg = 2;
            memcpy(g_bhv_rows + 9u * 0x1F8u + 0x00u, &bid, 4u);
            memcpy(g_bhv_rows + 9u * 0x1F8u + 0x08u, &bstg, 4u);
            mock_map_put(g_bhv_flags_buckets, 256u, ap_eid, 13u);
            g_bhv_flags_vals[13] = HEAVY_LAAT_UNTARGETED_BIT | 0x22ULL;
            mock_map_put(g_health_buckets, 256u, ap_eid, 40u);
            int32_t low_hp = 120;
            memcpy(g_health_rows + 40u * 0x1B8u + 0x14u, &low_hp, 4u);

            g_mock_log_count = 0u;
            s_d_removed = 0u;
            g_test_now_ms_override = 615000ULL;
            HfSpawnEvent sp_ap{};
            sp_ap.info.size = sizeof sp_ap;
            sp_ap.info.kind = HF_ON_SPAWN;
            sp_ap.entity = ap_eid;
            sp_ap.resource = sres;
            sp_ap.authority = 1u;
            OnSeafSpawnWatch(fake_mod, &sp_ap.info, NULL);
            for (unsigned step = 0u; step < 60u && (step == 0u || g_tracked_laats[0].state != HEAVY_LAAT_SLOT_FREE); ++step) {
                Tick(fake_mod, 0.05f, NULL);
            }
            CHECK(s_d_removed == 1u &&
                  !mock_logs_contain("cohort=") && mock_logs_contain("phase=approach"),
                  "real approach hit logged without any scripted loss");
        }

        g_test_remove_entity_override = NULL;
    }

    CHECK(write_file_mtime(g_bridge_path, "constant=1\nsupport_squads=1\ntank_hunters=0\ninterval_seconds=90\nsquads_per_wave=1\nsmarter_seaf=0\n", t0+1100000000ULL), "six-field bridge");
    BridgePoll();
    CHECK(!OptionsSmarterSeaf(), "Lua bridge turns steering off");
    umm_value smart_value = Bool(1);
    OnChange(&g_callback[5],1,&smart_value,NULL,NULL,0,0);
    CHECK(OptionsSmarterSeaf(), "UMM switches steering back on");
    CHECK(!heavy_seaf_squads_ready() && WaveCallTypeFor(1)==116u, "unready bundled delivery uses native fallback");

    /* Startup derives tank_hunters from the launcher preset; in-session toggles survive preset reloads. */
    const uint64_t restart = MenuNowFileTime100ns() + 1000000000ULL;
    g_mock_role = HF_SESSION_SOLO;
    CHECK(write_file_mtime(host_json, "{\"format\":1,\"heavySeaf\":\"standard\"}", restart), "standard on restart");
    OptionsMenuStart(&api, fake_mod);
    CHECK(!OptionsTankHunters() && !g_bridge_vals[2] && !OptionsConstant(), "standard startup defaults targeting off");
    umm_value tank_on = Bool(1);
    OnChange(&g_callback[2], 1, &tank_on, NULL, NULL, 0, 0);
    CHECK(OptionsTankHunters() && g_bridge_vals[2], "in-session UMM targeting opt-in");
    CHECK(write_file_mtime(host_json, "{\"format\":1,\"heavySeaf\":\"standard\"}", restart + 20000000ULL), "preset reload during session");
    LoadHostOptions(1);
    CHECK(OptionsTankHunters() && g_bridge_vals[2], "in-session targeting survives live preset reload");
    CHECK(write_file_mtime(host_json, "{\"format\":1,\"heavySeaf\":\"clone-wars\"}", restart + 40000000ULL), "clone-wars on restart");
    OptionsMenuStart(&api, fake_mod);
    CHECK(OptionsTankHunters() && g_bridge_vals[2], "clone-wars startup enables default targeting");

    CHECK(OptionsWaveCeiling() == 78, "Clone Wars startup default without an override");
    verify_mesa_and_recycling(fake_mod);

    /* Two published crashes. Extraction must leave the other camera target intact. */
    init_mock_world();
    g_mock_role = HF_SESSION_HOST;
    g_mock_state = HF_STATE_MISSION;
    memset(g_tracked_laats, 0, sizeof g_tracked_laats);
    for (unsigned i = 0; i < 2; ++i) {
        auto& slot = g_tracked_laats[i];
        slot.state = HEAVY_LAAT_SLOT_CRASHING;
        slot.entity = 0xB101u + i;
        slot.resource = HEAVY_LAAT_RES_STRAT116;
        slot.crash_duration_s = 6;
        put_actor(14 + i, slot.entity, slot.resource, 30, 20, 40);
        mock_map_put(g_bhv_buckets, 256, slot.entity, i);
        int32_t behaviour = 667;
        memcpy(g_bhv_rows + i*0x1F8, &behaviour, 4);
    }
    // Detect A's extraction after the publisher validated both A and B. A need
    // not have appeared in the previous frame for its withdrawal to matter.
    for (unsigned prior : {2u, 1u, 0u}) {
        int32_t normal = 667;
        memcpy(g_bhv_rows, &normal, 4);
        g_tracked_laats[0].state = prior == 2 ? HEAVY_LAAT_SLOT_CRASHING : HEAVY_LAAT_SLOT_AIRBORNE;
        HeavyLaatPublishCrashTable(g_fake_game, prior != 0);
        CHECK(g_laat_crash_pub_table.count == prior, "old publication contains both shuttles, just B, or neither");
        g_tracked_laats[0].state = HEAVY_LAAT_SLOT_CRASHING;
        api.session = [](HfMod* m, HfSession* session) {
            mock_session(m, session);
            int32_t extraction = 202;
            memcpy(g_bhv_rows, &extraction, 4);
            CHECK(!HeavyVerifyLaatBehaviour(g_fake_game, 0xB101, nullptr, nullptr, nullptr, nullptr),
                  "late extraction detected during publication");
        };
        HeavyLaatPublishCrashTable(g_fake_game, 1);
        api.session = mock_session;
        CHECK(!hellforge_hsp_query_crashing_shuttle(0xB101, nullptr, nullptr, nullptr) &&
              hellforge_hsp_query_crashing_shuttle(0xB102, nullptr, nullptr, nullptr) == int(prior != 0) &&
              g_laat_crash_pub_table.count == unsigned(prior != 0),
              "withdrawal invalidates even a first publication without affecting the other published shuttle");
        g_tracked_laats[1].crash_elapsed_s += 1;
        HeavyLaatPublishCrashTable(g_fake_game, 1);
        float elapsed = 0;
        CHECK(g_laat_crash_pub_table.count == 1 &&
              hellforge_hsp_query_crashing_shuttle(0xB102, &elapsed, nullptr, nullptr) &&
              elapsed == g_tracked_laats[1].crash_elapsed_s,
              "repeated behaviour 202 cannot freeze the other camera target");
    }
    {
        /* v1.2.0-clonedivers.48: Dynamic Battle Director modes, 2s mtime+size hot-reload, & HF_SESSION_JOINER no-op */
        const auto saved_role = g_mock_role;
        const auto saved_state = g_mock_state;
        const uint64_t t_dir = 135100000000000000ULL;

        /* 1. HF_SESSION_JOINER must ignore clonedivers-host-options.json changes completely */
        CHECK(write_file_mtime(host_json,
              "{\"format\":1,\"theaterPreset\":\"clone-wars\",\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"directorMode\":\"standard\",\"fasterCorpseCleanup\":true}",
              t_dir), "write standard clone-wars baseline");
        g_mock_role = HF_SESSION_HOST;
        g_session_edit_mask = 0u;
        OptionsMenuPoll(1.5f);
        CHECK(OptionsDirectorMode() == CD_DIRECTOR_STANDARD && OptionsConstant() == 1 && OptionsWaveCeiling() == 78,
              "host adopts standard clone-wars baseline");

        g_mock_role = HF_SESSION_JOINER;
        CHECK(write_file_mtime(host_json,
              "{\"format\":1,\"theaterPreset\":\"clone-wars\",\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"directorMode\":\"behind-enemy-lines\",\"fasterCorpseCleanup\":true,\"seafWaveCeiling\":8}",
              t_dir + 10000000ULL), "write behind-enemy-lines while joiner");
        OptionsMenuPoll(1.5f);
        CHECK(OptionsConstant() == 1 && OptionsWaveCeiling() == 78 && OptionsDirectorMode() == CD_DIRECTOR_STANDARD,
              "HF_SESSION_JOINER hot-reload poll is a 100% no-op");

        /* 2. Host promotion + same-mtime size change hot-reload */
        g_mock_role = HF_SESSION_HOST;
        OptionsMenuPoll(1.5f);
        CHECK(OptionsDirectorMode() == CD_DIRECTOR_BEHIND_ENEMY_LINES && OptionsConstant() == 0 && OptionsWaveCeiling() == 8,
              "behind-enemy-lines suppresses routine constant SEAF dropships and sets minimal beacon ceiling=8");
        int bel_cw = -1, bel_con = -1, bel_sq = 0, bel_iv = 0, bel_ceil = 0;
        OptionsResolveForDifficulty(12, &bel_cw, &bel_con, &bel_sq, &bel_iv, &bel_ceil);
        CHECK(bel_con == 0 && bel_cw == 0 && bel_ceil == 8,
              "OptionsResolveForDifficulty(12) suppresses automatic Clone Wars waves in behind-enemy-lines");

        /* Write DIFFERENT size JSON with IDENTICAL mtime -> size delta hot-reloads campaign-arc within <= 2s! */
        CHECK(write_file_mtime(host_json,
              "{\"format\":1,\"theaterPreset\":\"clone-wars\",\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"directorMode\":\"campaign-arc\",\"fasterCorpseCleanup\":true,\"seafWaveCeiling\":84}",
              t_dir + 10000000ULL), "same-mtime size change to campaign-arc");
        OptionsMenuPoll(1.5f);
        CHECK(OptionsDirectorMode() == CD_DIRECTOR_CAMPAIGN_ARC && OptionsConstant() == 1 && OptionsWaveCeiling() == 84,
              "same-mtime payload size change triggers live hot-reload to campaign-arc");

        /* 3. Campaign Arc 3-phase allied push + Operation Momentum & Adaptive Frontline SEAF scaling */
        int arc_con = 1, arc_sq = 2, arc_iv = 24000, arc_ex = 0, arc_ceil = 78, sup1401 = 0;
        uint64_t arc_grace = 7000ULL;
        cd_director_apply_seaf_policy(CD_DIRECTOR_CAMPAIGN_ARC, CD_ARC_RECON_BEACHHEAD, 0, 0, nullptr,
                                      &arc_con, &arc_sq, &arc_iv, &arc_ex, &arc_ceil, &arc_grace, &sup1401);
        int surge_con = 1, surge_sq = 2, surge_iv = 24000, surge_ex = 0, surge_ceil = 78;
        uint64_t surge_grace = 7000ULL;
        cd_director_apply_seaf_policy(CD_DIRECTOR_CAMPAIGN_ARC, CD_ARC_COUNTER_ATTACK_SURGE, 0, 2, nullptr,
                                      &surge_con, &surge_sq, &surge_iv, &surge_ex, &surge_ceil, &surge_grace, &sup1401);
        CHECK(surge_sq > arc_sq && surge_iv < arc_iv && surge_ceil > arc_ceil && surge_ceil <= HEAVY_MAX_BOT_SAFE_SEAF_CEILING &&
              surge_grace < arc_grace,
              "Campaign Arc surge + positive momentum accelerates LAAT/Lambda readiness while staying <= 96 bot-safe ceiling");

        CdAdaptiveFrontline af_low{};
        cd_adaptive_frontline_init(&af_low);
        for (int i = 0; i < 40; ++i) cd_adaptive_frontline_update(&af_low, 0.038f, nullptr, 2);
        int ad_con = 1, ad_sq = 2, ad_iv = 24000, ad_ex = 0, ad_ceil = 78;
        uint64_t ad_grace = 7000ULL;
        cd_director_apply_seaf_policy(CD_DIRECTOR_ADAPTIVE_FRONTLINE, CD_ARC_RECON_BEACHHEAD, 0, 0, &af_low,
                                      &ad_con, &ad_sq, &ad_iv, &ad_ex, &ad_ceil, &ad_grace, &sup1401);
        CHECK(ad_ceil < 50 && ad_iv > 24000,
              "Adaptive Frontline trims allied SEAF ceiling and stretches drop cadence when frame time rises");

        g_mock_role = saved_role;
        g_mock_state = saved_state;
    }

    verify_v29_coop_hardening(api);

    const LONG64 before_retire = HeavyLaatCrashRevision();
    HeavyLaatRetire(g_tracked_laats[0], g_wave_epoch);
    CHECK(HeavyLaatCrashRevision() == before_retire + 1 && g_laat_crash_pub_table.count == 1,
          "retirement invalidates in-flight work even for an unpublished entity");

    // Hold the lock across the registered event, readers and a late publisher.
    // A bounded wait makes any accidental SRW acquisition a test failure.
    const LONG64 before_end = HeavyLaatCrashRevision();
    const auto last_frame = g_laat_crash_pub_table;
    CHECK(g_session_end_cb != nullptr, "session end callback registered");
    AcquireSRWLockExclusive(&g_laat_crash_srw);
    HANDLE stopped = CreateThread(nullptr, 0, [](void* mod) -> DWORD {
        auto rejected = [] {
            HeavyLaatCrashPubSlot pose;
            HeavyLaatPinCrash((uintptr_t)g_transform_src, 15);
            return !HeavyLaatPublishedCrash(0xB102, pose) &&
                   !hellforge_hsp_query_crashing_shuttle(0xB102, nullptr, nullptr, nullptr);
        };
        InterlockedExchange(&g_laat_crash_pub_active, 0);
        if (!g_session_end_cb || !rejected()) return 1;
        InterlockedExchange(&g_laat_crash_pub_active, 1);
        g_session_end_cb((HfMod*)mod, HF_EVENT_SESSION_END, nullptr);
        if (!WorkerStopped() || g_laat_crash_pub_active || !rejected()) return 2;
        HeavyLaatPublishCrashTable(g_fake_game, 1);
        if (g_laat_crash_pub_active) return 3;
        // Simulate a publisher racing the stop notification.
        InterlockedExchange(&g_laat_crash_pub_active, 1);
        const bool hidden = rejected();
        InterlockedExchange(&g_laat_crash_pub_active, 0);
        return hidden ? 0 : 4;
    }, fake_mod, 0, nullptr);
    const bool finished = stopped && WaitForSingleObject(stopped, 2000) == WAIT_OBJECT_0;
    ReleaseSRWLockExclusive(&g_laat_crash_srw);
    DWORD result = 1;
    if (stopped) {
        if (!finished) WaitForSingleObject(stopped, 2000);
        GetExitCodeThread(stopped, &result);
        CloseHandle(stopped);
    }
    CHECK(finished && !result && WorkerStopped() && !g_laat_crash_pub_active &&
          HeavyLaatCrashRevision() == before_end + 1 &&
          !memcmp(&last_frame, &g_laat_crash_pub_table, sizeof last_frame),
          "session end revokes the untouched table and all late readers without waiting for the SRW lock");

    DeleteFileA(host_json);
    printf("heavy_seaf_test: %u checks, %u failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}

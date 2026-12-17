#define main ChaosBaselineMain
#include "chaos_test.c"
#undef main

static char source_line[256];
static unsigned source_lines;
static unsigned g_log53_dropzone_cancel;
static unsigned g_log53_dropzone_touchdown;
static unsigned g_log53_spawn_summary_diegetic;
static unsigned g_log53_theater_telemetry_diegetic;

static void CaptureLog53(HfMod* m, const char* fmt, ...)
{
    char buf[1536];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (strstr(buf,"CHAOS_BREACH_SOURCE:")) {
        snprintf(source_line,sizeof source_line,"%.255s",buf);++source_lines;
    }
    if (strstr(buf, "CHAOS_DROPZONE_CANCELLED:")) ++g_log53_dropzone_cancel;
    if (strstr(buf, "CHAOS_DROPZONE_TOUCHDOWN:")) ++g_log53_dropzone_touchdown;
    if (strstr(buf, "CHAOS_SPAWN_SUMMARY:") &&
        strstr(buf, "via_transport=") &&
        strstr(buf, "via_breach=") &&
        strstr(buf, "via_dropzone_escort=") &&
        strstr(buf, "via_outpost=") &&
        strstr(buf, "via_occluded_defilade=") &&
        strstr(buf, "visible_bare_ground=0")) {
        ++g_log53_spawn_summary_diegetic;
    }
    if (strstr(buf, "CHAOS_THEATER_TELEMETRY:") &&
        strstr(buf, "via_transport=") &&
        strstr(buf, "via_breach=") &&
        strstr(buf, "via_dropzone_escort=") &&
        strstr(buf, "via_outpost=") &&
        strstr(buf, "via_occluded_defilade=") &&
        strstr(buf, "visible_bare_ground=0")) {
        ++g_log53_theater_telemetry_diegetic;
    }
    Log(m, "%s", buf);
}

/* Mock transport mount tables: rows 0..5 mountable (kind=7), rows 6..11 heavy unmountable (kind=0). */
static uint8_t g_ship_meta53[16];
static uint8_t g_mount_ok53[0x24];
static uint8_t g_mount_heavy_no53[0x24];

static const uint8_t* MockShipMeta53(uint64_t ship)
{
    if (!ChaosIsTransportResource(ship)) return NULL;
    memset(g_ship_meta53, 0, sizeof g_ship_meta53);
    uint32_t kind = 7u;
    memcpy(g_ship_meta53 + 8u, &kind, 4u);
    return g_ship_meta53;
}

static const uint8_t* MockMountTable53(uint64_t unit)
{
    for (int f = 0; f < 2; ++f) {
        for (int r = 6; r < CHAOS_CURATED_PER_FACTION; ++r) {
            if (g_rosters[f][r].valid && g_rosters[f][r].entity_hash == unit) {
                memset(g_mount_heavy_no53, 0, sizeof g_mount_heavy_no53);
                return g_mount_heavy_no53;
            }
        }
    }
    memset(g_mount_ok53, 0, sizeof g_mount_ok53);
    uint32_t kind = 7u;
    memcpy(g_mount_ok53 + 0u, &kind, 4u);
    return g_mount_ok53;
}

static unsigned g_orig_attach53_calls = 0u;
static void* g_orig_attach53_comp = NULL;
static uint32_t g_orig_attach53_slot = 0xFFFFFFFFu;

static void MockOrigPassengerAttach53(void* comp, uint32_t slot)
{
    ++g_orig_attach53_calls;
    g_orig_attach53_comp = comp;
    g_orig_attach53_slot = slot;
}

static void SeedEntityWithTransform53(uint32_t desc_idx, uint32_t eid, uint64_t resource,
                                      float x, float y, float z)
{
    uint8_t* row = g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)desc_idx * UK_EM_DESCRIPTOR_STRIDE;
    memset(row, 0, UK_EM_DESCRIPTOR_STRIDE);
    memcpy(row + 0u, &resource, 8u);
    memcpy(row + 8u, &eid, 4u);
    uint32_t tslot = eid % 32u;
    g_tm_buckets[tslot].k = eid;
    g_tm_buckets[tslot].v = tslot;
    float pos[3] = {x, y, z};
    memcpy(g_tm_data[tslot] + 0x2E0u, pos, 12u);
}

/* -------------------------------------------------------------------------------------------------
 * 1. Solo (D12OwnedScope) & Co-op (D12HostCardinalityScope) Wave Coalescer, Cadence & Native Variety
 * ------------------------------------------------------------------------------------------------- */
enum { INIT_FAILED53, EMPTY_CARGO53, UNPATCHED53, STALE_FACTION53, PATCHED53 };
static int cargo_case53;
static void VarietyCargo53(void* em, uint32_t eid, const uint32_t* roles, uint32_t count,
                          const float pos[3], float spacing, const float drop[3],
                          const float target[3], uint64_t ship)
{
    MockSpawnTransport(em,eid,roles,count,pos,spacing,drop,target,ship);
    CHECK(g_tls_transport_init.curated_count==4);
    if (cargo_case53==EMPTY_CARGO53) {
        uint32_t active=0,zero=0;
        memcpy(&active,g_pass_comp_mem+0x10u,4);
        CHECK(active && active<=16u);
        memcpy(g_pass_cargo_mem+(active-1u)*CHAOS_CARGO_STRIDE+4u,&zero,4);
    } else if (cargo_case53==INIT_FAILED53) g_tls_transport_init.curated_count=0;
    if (cargo_case53==STALE_FACTION53) g_native_faction=-1;
    g_tls_transport_init.patched=cargo_case53!=UNPATCHED53 && cargo_case53!=STALE_FACTION53;
}

static void TestCoopAndSoloWaveCoalescerAndVariety53(void)
{
    const HfApi* saved = hf;
    D12Setup38(80);
    uintptr_t game = (uintptr_t)g_arena_game;
    uintptr_t director = (uintptr_t)g_director_mem;
    g_host_opts.loaded_from_file = 1;
    g_host_opts.active_mode = CD_MODE_CLONES;
    g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
    g_host_opts.theater_preset = CD_THEATER_CLONE_WARS;
    g_detected_mods_mode = CD_MODE_CLONES;
    g_fire_sync_transport_onspawn = 1;

    float anch[3] = {220.0f, 200.0f, 12.0f};
    float tgt[3]  = {100.0f, 200.0f, 10.0f};

    /* --- Part A: Solo D12OwnedScope --- */
    CHECK(D12OwnedScope(game) && !D12HostCardinalityScope(game));
    clock_state.age = 200.0;
    g_last_chaos_transport_age = -1000.0;
    for (int f = 0; f < 3; ++f) {
        g_last_faction_transport_age[f] = -1000.0;
        g_last_faction_diegetic_age[f] = -1000.0;
    }
    ChaosSpawnQueueReset(&g_spawn_queue);

    /* 2-unit Bot deficit (38 live vs 40 target) is HELD (0 ships, 0 bare-ground queue jobs). */
    Ratio41View(38, 0, 80);
    unsigned tr0 = g_transport_calls;
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BOTS, 12, 24, anch, tgt, 0) == 0);
    CHECK(g_transport_calls == tr0 && g_spawn_queue.count == 0u);

    /* Dry-spell (>= 15s) 4-unit Bot deficit (36 live vs 40 target) dispatches 1 CIS Dropship! */
    Ratio41View(36, 0, 80);
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BOTS, 12, 24, anch, tgt, 0) == 4);
    CHECK(g_transport_calls == tr0 + 1u && g_last_ship == CHAOS_ENTITY_DROPSHIP);
    ServiceChaosDropZones(game, 1);
    ChaosSpawnQueueReset(&g_spawn_queue);
    g_pending.active = 0;
    ChaosTrackerReleaseUnusedReservations(&g_tracker, CHAOS_BOTS);

    /* Non-dry-spell (+9.0s < 15.0s, >= 8.0s faction cd): 5-unit deficit (< 6) is HELD, 6-unit launches! */
    clock_state.age = 209.0;
    memset(g_d12_cargo_calls, 0, sizeof g_d12_cargo_calls);
    memset(g_d12_cargo_troops, 0, sizeof g_d12_cargo_troops);
    memset(g_d12_cargo_slot_until, 0, sizeof g_d12_cargo_slot_until);
    memset(g_d12_cargo_slot_troops, 0, sizeof g_d12_cargo_slot_troops);
    Ratio41View(35, 0, 80); /* room = 5 < CHAOS_DIEGETIC_MIN_SHIP_BATCH (6) */
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BOTS, 12, 24, anch, tgt, 0) == 0);
    CHECK(g_transport_calls == tr0 + 1u && g_spawn_queue.count == 0u);

    Ratio41View(34, 0, 80); /* room = 6 >= CHAOS_DIEGETIC_MIN_SHIP_BATCH (6) */
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BOTS, 12, 24, anch, tgt, 0) == 6);
    CHECK(g_transport_calls == tr0 + 2u);
    ServiceChaosDropZones(game, 1);
    ChaosSpawnQueueReset(&g_spawn_queue);
    g_pending.active = 0;
    ChaosTrackerReleaseUnusedReservations(&g_tracker, CHAOS_BOTS);

    /* Exercise legacy overflow and its deferred cargo accounting without a host file. */
    g_host_opts.loaded_from_file = 0;
    /* Hull A still consumes 60s capacity after its planning window.
     * A second ship cannot recreate those six old planning promises. */
    clock_state.age=234.0;
    Ratio41View(30,0,80);
    g_pending.active=1;
    CHECK(g_pending.is_transport && g_pending.faction==CHAOS_BOTS && D12ActiveCargoRatioTroops(0)==6);
    g_pending.active=0;
    CHECK(!D12ActiveCargoRatioTroops(CHAOS_BOTS));
    CHECK(g_d12_cargo_troops[CHAOS_BOTS]==6 && D12RatioAdmission(game,CHAOS_BOTS,10)==10);
    CHECK(ChaosDispatchDiegeticPlatoon(game,director,CHAOS_BOTS,12,10,anch,tgt,0)==10);
    CHECK(g_transport_calls==tr0+3 && g_spawn_queue.count==4 && g_d12_cargo_calls[0]==2);
    CHECK(g_d12_cargo_troops[0]==12 && D12UnseenPotential(0)>=24);
    ChaosSpawnJob escort=g_spawn_queue.jobs[g_spawn_queue.head];
    ChaosActiveDropZone* zone=ChaosFindDropZone(escort.drop_zone_id);
    CHECK(zone && zone->ship_bound && !escort.native_variety);
    FixtureTransform(zone->ship_eid,zone->lz_pos);
    unsigned calls_before=g_roster_calls;
    g_recent_frame_dt=0.016f;
    clock_state.age=239;
    Ratio41View(40,0,80);
    DrainTheaterSpawnQueue(game,director);
    CHECK(zone->touchdown_verified && g_roster_calls==calls_before && g_spawn_queue.count==4);
    clock_state.age=240;
    Ratio41View(30,0,80);
    int deferred[3];D12RatioDeferred(deferred);
    CHECK(D12RatioAdmission(game,CHAOS_BOTS,1)==0);
    CHECK(D12ActiveCargoRatioTroops(0)==12 && deferred[0]==16);
    /* Neither a later attachment nor a mismatched hold earns the adjustment. */
    ChaosSpawnQueue originals=g_spawn_queue;
    for(unsigned q=0;q<4;++q)
        g_spawn_queue.jobs[(g_spawn_queue.head+q)%UK_SPAWN_QUEUE_CAP].passenger_id+=100;
    DrainTheaterSpawnQueue(game,director);
    CHECK(g_spawn_queue.count==4 && g_roster_calls==calls_before);
    g_spawn_queue=originals;
    g_d12_cargo_slot_until[0][1]+=1;
    DrainTheaterSpawnQueue(game,director);
    CHECK(g_spawn_queue.count==4 && g_roster_calls==calls_before);
    g_d12_cargo_slot_until[0][1]-=1;
    g_spawn_queue=originals;
    g_tracker.reserved[0]++;
    DrainTheaterSpawnQueue(game,director);
    CHECK(g_spawn_queue.count==4 && g_roster_calls==calls_before);
    g_tracker.reserved[0]--;
    g_spawn_queue=originals;
    for(int i=0;i<4;++i){clock_state.age+=.5;DrainTheaterSpawnQueue(game,director);}
    fprintf(stderr,"CARGO77 hard=%u active=%u reserved=%d pre_deferred=%d queue=%u entered=%u\n",
        g_d12_cargo_troops[0],D12ActiveCargoRatioTroops(0),g_tracker.reserved[0],deferred[0],g_spawn_queue.count,g_roster_calls-calls_before);
    CHECK(g_roster_calls==calls_before+4 && !g_spawn_queue.count && g_d12_cargo_troops[0]==12);
    ServiceChaosDropZones(game,1);
    g_pending.active=0;
    ChaosTrackerReleaseUnusedReservations(&g_tracker,CHAOS_BOTS);
    clock_state.age=269;
    ChaosExpireD12CargoWindows(clock_state.age);
    CHECK(g_d12_cargo_calls[0]==1 && g_d12_cargo_troops[0]==6 && !D12ActiveCargoRatioTroops(0));

    /* Reverse slot order, hold B until 294s. Keep any direct constructor debt.
     * One newer Bot has consumed a seat since booking. */
    D12RatioDeferred(deferred);
    int other=deferred[0];
    CHECK(other>=0 && other<=4);
    Ratio41View(30-other,0,80);
    CHECK(ChaosDispatchDiegeticPlatoon(game,director,CHAOS_BOTS,12,10,anch,tgt,0)==10);
    CHECK(g_d12_cargo_calls[0]==2 && g_spawn_queue.count==4);
    zone=ChaosFindDropZone(g_spawn_queue.jobs[g_spawn_queue.head].drop_zone_id);
    CHECK(zone && zone->ship_bound);
    FixtureTransform(zone->ship_eid,zone->lz_pos);
    clock_state.age=274;
    Ratio41View(31-other,0,80);
    unsigned cancelled=g_delivery_stats.queue_cancelled;
    calls_before=g_roster_calls;
    originals=g_spawn_queue;
    g_spawn_queue.jobs[(g_spawn_queue.head+3)%UK_SPAWN_QUEUE_CAP].passenger_id+=100;
    DrainTheaterSpawnQueue(game,director);
    CHECK(g_spawn_queue.count==4 && g_roster_calls==calls_before && g_delivery_stats.queue_cancelled==cancelled);
    g_spawn_queue=originals;
    for(int i=0;i<4;++i){DrainTheaterSpawnQueue(game,director);clock_state.age+=.5;}
    fprintf(stderr,"CARGO77 reversed other=%d queue=%u entered=%u cancelled=%u\n",
            other,g_spawn_queue.count,g_roster_calls-calls_before,g_delivery_stats.queue_cancelled-cancelled);
    CHECK(g_roster_calls==calls_before+3 && !g_spawn_queue.count && g_d12_cargo_troops[0]==12);
    CHECK(g_delivery_stats.queue_cancelled==cancelled+1);
    ServiceChaosDropZones(game,1);
    g_pending.active=0;
    ChaosTrackerReleaseUnusedReservations(&g_tracker,CHAOS_BOTS);
    clock_state.age=294;
    ChaosExpireD12CargoWindows(clock_state.age);
    CHECK(g_d12_cargo_calls[0]==1 && g_d12_cargo_troops[0]==6);

    /* A mission boundary must preserve the temporary capacity reservation and
     * its expiry together. Otherwise every following mission loses one slot. */
    CHECK(g_d12_cargo_calls[CHAOS_BOTS] == 1u);
    ResetMissionState();
    CHECK(g_d12_cargo_calls[CHAOS_BOTS] == 1u);
    ChaosExpireD12CargoWindows(CHAOS_D12_CARGO_WINDOW_TTL_S - 0.01);
    CHECK(g_d12_cargo_calls[CHAOS_BOTS] == 1u);
    ChaosExpireD12CargoWindows(CHAOS_D12_CARGO_WINDOW_TTL_S);
    CHECK(!g_d12_cargo_calls[CHAOS_BOTS] && !g_d12_cargo_troops[CHAOS_BOTS]);

    /* --- Part B: Co-op D12HostCardinalityScope Parity (Coalescer + 8s/4s Stagger + Multi-Ship + Native Variety) --- */
    ResetMissionState();
    D12Setup38(80);
    role = HF_SESSION_HOST;
    alias_test_api.version = 16;
    Host42View(38, 0, 80);
    CHECK(D12HostCardinalityScope(game) && !D12OwnedScope(game));
    clock_state.age = 300.0;
    g_last_chaos_transport_age = -1000.0;
    for (int f = 0; f < 3; ++f) {
        g_last_faction_transport_age[f] = -1000.0;
        g_last_faction_diegetic_age[f] = -1000.0;
        g_faction_resident[f] = 1;
        g_rosters_loaded[f] = 1;
    }

    /* 1) Co-op micro-deficit (2 Bots: 38 vs 40 target) is HELD for dropship, NOT popped on bare ground! */
    tr0 = g_transport_calls;
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BOTS, 12, 24, anch, tgt, 0) == 0);
    CHECK(g_transport_calls == tr0 && g_spawn_queue.count == 0u);

    /* 2) Co-op dry-spell 4-unit deficit launches 1 CIS Dropship at age=300.0 */
    Host42View(36, 0, 80);
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BOTS, 12, 24, anch, tgt, 0) == 4);
    CHECK(g_transport_calls == tr0 + 1u && g_last_ship == CHAOS_ENTITY_DROPSHIP);

    /* 3) Global 4.0s stagger holds Squid Warp Ship at +2.5s (age=302.5), then allows Squid Warp Ship at +4.5s (age=304.5)! */
    clock_state.age = 302.5;
    Host42View(40, 20, 80); /* Squid room = 20 */
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_SQUIDS, 12, 14, anch, tgt, 0) == 0);
    CHECK(g_transport_calls == tr0 + 1u);

    clock_state.age = 304.5;
    /* Note: 1 Bot ship is currently in flight, so CHAOS_D12_MAX_GLOBAL_CARGO_SHIPS (3) leaves room for 2 Squid ships! */
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_SQUIDS, 12, 14, anch, tgt, 0) == 14);
    CHECK(g_transport_calls == tr0 + 3u && g_last_ship == CHAOS_ENTITY_WARPSHIP);
    CHECK(g_spawn_queue.count == 2u); /* 12 mounted across 2 Warp Ships + 2 touchdown escort! */

    CHECK(g_drop_zones[1].ship_eid != g_drop_zones[2].ship_eid);
    CHECK(g_drop_zones[1].ship_bound && g_drop_zones[2].ship_bound);

    /* 4) With 1 Bot + 2 Squid = 3 global active transport flights (CHAOS_D12_MAX_GLOBAL_CARGO_SHIPS == 3),
     *    another Bot ship is blocked until flights finish/clear! */
    clock_state.age = 313.0;
    Host42View(10, 20, 80);
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BOTS, 12, 12, anch, tgt, 0) == 0);
    CHECK(g_transport_calls == tr0 + 3u);

    /* Clear flight drop zones and test q_transports = 5 (caps sq>=10 wave at 1 ship) and q_transports = 6 (holds). */
    ServiceChaosDropZones(game, 1);
    ChaosSpawnQueueReset(&g_spawn_queue);
    g_pending.active = 0;
    ChaosTrackerReleaseUnusedReservations(&g_tracker, CHAOS_BOTS);
    ChaosTrackerReleaseUnusedReservations(&g_tracker, CHAOS_SQUIDS);

    uintptr_t em = 0u;
    CHECK(ReadPtr(game + CHAOS_ENCOUNTER_RVA, &em));
    uint32_t q5 = 5u;
    memcpy((void*)(em + 0x918u), &q5, 4u);
    clock_state.age = 325.0;
    Host42View(10, 20, 80);
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BOTS, 12, 14, anch, tgt, 0) == 10);
    CHECK(g_transport_calls == tr0 + 4u); /* Only 1 ship launched because q_transports + 1 == 6! */
    CHECK(g_spawn_queue.count == 4u); /* One hull, four paced escorts. */

    ServiceChaosDropZones(game, 1);
    ChaosSpawnQueueReset(&g_spawn_queue);
    g_pending.active = 0;
    ChaosTrackerReleaseUnusedReservations(&g_tracker, CHAOS_BOTS);

    uint32_t q6 = 6u;
    memcpy((void*)(em + 0x918u), &q6, 4u);
    clock_state.age = 340.0;
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BOTS, 12, 14, anch, tgt, 0) == 0);
    CHECK(g_transport_calls == tr0 + 4u && g_spawn_queue.count == 0u);
    uint32_t q0 = 0u;
    memcpy((void*)(em + 0x918u), &q0, 4u);

    /* 5) Co-op ServiceD12NativeVarietyPlatoon (fixing (D12OwnedScope ? ... : 0) dead-code bug!):
     *    On native Bot planet in Co-op HOST mode, delivers missing native species via real CIS Dropship! */
    uint32_t bot_mask = CHAOS_NATIVE_BOTS_BIT;
    memcpy(g_director_mem + 0x518BCu, &bot_mask, 4u);
    g_native_faction = CHAOS_BOTS;
    Host42View(60, 0, 0);
    SeedEntityWithTransform53(0u, 101u, 0x1122ULL, 100.0f, 200.0f, 10.0f);
    float players[1][3] = {{100.0f, 200.0f, 10.0f}};
    g_d12_seen_native_mask = 0x0001u; /* row 0 seen, rows 1..5 missing */
    g_d12_variety_queued_mask = 0u;
    g_d12_variety_total = 0u;
    g_d12_variety_next_age = 350.0;
    clock_state.age = 355.0;
    landed = 1u;
    g_mock.spawn_transport=VarietyCargo53;
    for (cargo_case53=INIT_FAILED53;cargo_case53<PATCHED53;++cargo_case53) {
        unsigned before_failed=g_transport_calls;
        ServiceD12NativeVarietyPlatoon(game,director,CHAOS_BOTS,12,players,1);
        CHECK(g_transport_calls==before_failed+1 && !g_spawn_queue.count);
        if (cargo_case53==STALE_FACTION53) {
            /* Slot repair succeeded without the passenger hook. */
            CHECK(g_native_faction==-1 && g_pending.cargo_patched);
            g_native_faction=CHAOS_BOTS;
        }
        CHECK(!g_d12_variety_total && !g_d12_variety_queued_mask && g_d12_variety_next_age==clock_state.age+4);
        ServiceChaosDropZones(game,1);
        g_pending.active=0;
        ChaosTrackerReleaseUnusedReservations(&g_tracker,CHAOS_BOTS);
        clock_state.age+=36;
        Host42View(60,0,0);
    }
    unsigned tr_var = g_transport_calls;
    ServiceD12NativeVarietyPlatoon(game, director, CHAOS_BOTS, 12, players, 1);
    g_mock.spawn_transport=MockSpawnTransport;
    CHECK(g_transport_calls == tr_var + 1u && g_d12_variety_total == 4u);
    CHECK((g_d12_variety_queued_mask & 0x001Eu) == 0x001Eu);
    g_host_opts.loaded_from_file=1;
    g_host_opts.theater_preset=CD_THEATER_CLONE_WARS;
    g_host_opts.target_active_units=820;
    g_test_ship_meta=MockShipMeta53;
    g_test_mount_table=MockMountTable53;
    g_d12_seen_native_mask=0x03Fu;
    /* Each ship mounts four filler troops and has room for two missing heavies. */
    for (int wave=0;wave<2;++wave) {
        ServiceChaosDropZones(game,1);
        g_pending.active=0;
        ChaosTrackerReleaseUnusedReservations(&g_tracker,CHAOS_BOTS);
        clock_state.age+=36;
        Host42View(60,0,0);
        ServiceD12NativeVarietyPlatoon(game,director,CHAOS_BOTS,12,players,1);
        CHECK(g_transport_calls==tr_var+2u+wave && g_pending.squad_size==4);
        CHECK(g_spawn_queue.count==2 && g_d12_variety_total==6u+2*wave);
        CHECK(g_d12_variety_queued_mask==(wave?0x3DEu:0x0DEu));
        if (wave==1) {
            ChaosConfig enabled=config, disabled=config;
            disabled.enabled=0;
            ChaosSpawnJob job={.native_variety=1,.row_slot=10,.delivery_kind=CHAOS_DELIVERY_BREACH,.breach_id=17};
            ChaosStampPassenger(&job);
            CHECK(ChaosSpawnQueuePush(&g_spawn_queue,&job));
            job.row_slot=11;
            job.breach_id=0;
            job.delivery_kind=CHAOS_DELIVERY_OUTPOST;
            ChaosStampPassenger(&job);
            CHECK(ChaosSpawnQueuePush(&g_spawn_queue,&job));
            g_d12_variety_queued_mask|=0xC00u;
            g_d12_variety_total+=2;
            CHECK(ChaosWithdrawBreachPassengers(17)==1);
            CHECK(g_spawn_queue.count==3 && g_d12_variety_total==9 && g_d12_variety_queued_mask==0xBDEu);
            ChaosUpdateConfig(&disabled);
            CHECK(!g_spawn_queue.count && g_d12_variety_total==6 && g_d12_variety_queued_mask==0xDEu);
            ChaosUpdateConfig(&enabled);
            clock_state.age+=36;
            Host42View(60,0,0);
            ServiceD12NativeVarietyPlatoon(game,director,CHAOS_BOTS,12,players,1);
            CHECK(g_spawn_queue.count==2 && g_d12_variety_total==8 && g_d12_variety_queued_mask==0x3DEu);
        }
        for(int j=0;j<2;++j){
            ChaosSpawnJob job;
            CHECK(ChaosSpawnQueuePop(&g_spawn_queue,&job));
            CHECK(job.native_variety && job.row_slot==6+wave*2+j);
        }
    }
    g_test_ship_meta=NULL;
    g_test_mount_table=NULL;
    CHECK(g_delivery_stats.visible_bare_ground == 0u);

    ServiceChaosDropZones(game, 1);
    ChaosSpawnQueueReset(&g_spawn_queue);
    alias_test_api.version = 20;
    memset(&g_owned_alias, 0, sizeof g_owned_alias);
    hf = saved;
    ResetMissionState();
}

/* -------------------------------------------------------------------------------------------------
 * 2. Bug Breaches: 4-Portal Pool, < 6.0s Coalescer, Single Admission & Zero -1 Bare-Ground Fallthrough
 * ------------------------------------------------------------------------------------------------- */
static void TestD12NullPlanning53(void)
{
    const HfApi* saved = hf;
    D12Setup38(60);
    uintptr_t game = (uintptr_t)g_arena_game;
    uintptr_t director = (uintptr_t)g_director_mem;
    g_native_faction = CHAOS_BOTS;
    g_host_opts.loaded_from_file = 1;
    g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
    g_host_opts.theater_preset = CD_THEATER_CLONE_WARS;
    clock_state.age = 400.0;
    Ratio41View(60, 0, 0);
    CHECK(D12OwnedScope(game) && ChaosCloneWarsD12Active());
    /* A 23-request unresolved floor would strand a 30-Bug target below
     * the minimum 8-unit breach forever. A non-NULL private promise stays. */
    for (int i = 0; i < 24; ++i) {
        CHECK(CdAliasReserveD12(&g_owned_alias, CHAOS_BUGS, 560, 420));
        if (i < 23) D12RememberNullPlan(CHAOS_BUGS);
    }
    CHECK(D12RatioAdmission(game, CHAOS_BUGS, 32) == 6);
    clock_state.age = 459.99;
    Ratio41View(60, 0, 0);
    CHECK(D12RatioAdmission(game, CHAOS_BUGS, 32) == 6);
    int hard = D12OwnedGlobalRoom(game, director, CHAOS_BUGS);
    int unseen = D12UnseenPotential(0);
    clock_state.age = 460.0;
    Ratio41View(60, 0, 0);
    CHECK(D12RatioAdmission(game, CHAOS_BUGS, 32) == 29);
    CHECK(ChaosPeekD12FactionRoom(game, director, CHAOS_BUGS, 32) == 29);
    CHECK(D12OwnedGlobalRoom(game, director, CHAOS_BUGS) == hard &&
          D12UnseenPotential(0) == unseen && CdAliasOutstanding(&g_owned_alias) == 24);
    CHECK(g_owned_alias.planned_pending[2] == 24 && g_owned_alias.pending[2] == 24);
    /* Outside Clone Wars the ordinary 1/8 planning rule sees every commitment. */
    g_host_opts.chaos_intensity = CD_CHAOS_OFF;
    CHECK(!ChaosCloneWarsD12Active());
    Ratio41View(240, 0, 0);
    int deferred[3];
    D12RatioDeferred(deferred);
    CHECK(deferred[2] == 24 && ChaosD12RatioRoom(0, (int[3]){240,0,0},
          (int[3]){240,0,0}, deferred, 2) == 6);
    g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
    /* Late callbacks transfer hard reservations exactly once. */
    HfSpawnEvent e = {0};
    e.info.size = sizeof e;
    e.resource = g_owned_alias.resources[2];
    e.authority = 1;
    for (unsigned i = 0; i < 24; ++i) {
        e.entity = 333333u + i;
        OnSpawn(self, (const HfEventInfo*)&e, NULL);
        OnSpawn(self, (const HfEventInfo*)&e, NULL);
        CHECK(CdAliasOutstanding(&g_owned_alias) == 24 && g_owned_alias.pending[2] == 23u - i);
        CHECK(g_d12_null_plan[2].count == 23u - i);
        CdAliasHealth(&g_owned_alias, e.entity, 100, 0);
        CdAliasHealth(&g_owned_alias, e.entity, 0, 2);
        CHECK(CdAliasReserveD12(&g_owned_alias, CHAOS_BOTS, 560, 420));
    }
    CHECK(!g_d12_null_plan[2].aged);
    /* Forty simulated minutes of repeated failed bursts. Planning recovers
     * each minute, while every prior reservation remains in hard capacity. */
    for (unsigned minute = 0; minute < 40; ++minute) {
        for (unsigned i = 0; i < 8; ++i) {
            CHECK(CdAliasReserveD12(&g_owned_alias, CHAOS_BUGS, 560, 420));
            D12RememberNullPlan(CHAOS_BUGS);
        }
        D12RatioDeferred(deferred);
        CHECK(deferred[2] == 8);
        clock_state.age += 60.0;
        D12RatioDeferred(deferred);
        CHECK(!deferred[2] && g_owned_alias.pending[2] == (minute + 1u) * 8u);
    }
    CHECK(CdAliasOutstanding(&g_owned_alias) == 344);
    g_em_snap.walking_ai_slots = 220;
    CHECK(D12OwnedGlobalRoom(game, director, CHAOS_BUGS) == 0);
    ResetMissionState();
    CHECK(!g_d12_null_plan[2].count && !g_d12_null_plan[2].aged &&
          !g_owned_alias.planned_pending[2] && g_owned_alias.pending[2] == 320u);
    memset(&g_owned_alias, 0, sizeof g_owned_alias);
    hf = saved;
}

/* A small deficit can ride a verified incoming ship. Never open a new
 * ship for it, enlarge the 14-escort limit or convert it to a ground job. */
static void TestForeignSurge76(void)
{
    const HfApi* saved=hf;
    D12Setup38(80);
    uintptr_t game=(uintptr_t)g_arena_game, director=(uintptr_t)g_director_mem;
    g_host_opts.loaded_from_file=1;
    g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
    g_host_opts.theater_preset=CD_THEATER_CLONE_WARS;
    float players[1][3]={{100,200,10}}, lz[3]={210,200,10};
    unsigned tr=g_transport_calls, calls=g_roster_calls;
    int seats=0, partial=0, bugs=0;
    clock_state.age=200;
    for (int f=0; f<2; ++f) {
        g_last_faction_transport_age[f]=g_last_faction_diegetic_age[f]=clock_state.age;
        ChaosActiveDropZone* dz=ChaosOpenDropZone(f,5010u+f,0u,lz,players[0]);
        CHECK(dz && dz->ship_bound && EntityAlive(dz->ship_eid,NULL));
        Ratio41View(f?0:38,f?38:0,80);
        CHECK(!ChaosFillSpareEscort(game,director,f,2,g_mission_epoch+1u));
        CHECK(!ChaosDispatchDiegeticPlatoonCore(game,director,f,12,12,NULL,0,
                                               players,NULL,1,NULL,NULL,1,1));
        unsigned saved_walking=g_em_snap.walking_ai_slots;
        g_em_snap.walking_ai_slots=560;
        CHECK(!ChaosDispatchDiegeticPlatoonCore(game,director,f,12,12,NULL,0,
                                               players,NULL,1,NULL,NULL,1,0));
        g_em_snap.walking_ai_slots=saved_walking;
        for(int n=1;n<=5;++n) {
            Ratio41View(f?0:40-n,f?40-n:0,80);
            CHECK(ChaosPeekD12FactionRoom(game,director,f,12)==n);
            CHECK(!ChaosDispatchDiegeticPlatoonCore(game,director,f,12,12,NULL,0,
                                                   players,NULL,1,lz,NULL,0,0));
            int added=ChaosDispatchDiegeticPlatoonCore(game,director,f,12,12,NULL,0,
                                                       players,NULL,1,NULL,NULL,1,0);
            seats+=added;
            CHECK(g_spawn_queue.count==(unsigned)added);
            for(unsigned i=0;i<g_spawn_queue.count;i++){
                ChaosSpawnJob* j=&g_spawn_queue.jobs[(g_spawn_queue.head+i)%UK_SPAWN_QUEUE_CAP];
                CHECK(j->drop_zone_id==dz->id && j->owner_epoch==g_mission_epoch &&
                      j->delivery_kind==CHAOS_DELIVERY_DROPZONE_ESCORT && j->not_before==dz->touchdown_age);
            }
            DrainTheaterSpawnQueue(game,director);
            CHECK(g_roster_calls==calls && g_transport_calls==tr);
            ChaosSpawnQueueReset(&g_spawn_queue);
        }
        Ratio41View(0,0,80);
        int rows[12]={0};
        CHECK(ChaosEnqueueSpecificDiegeticJobs(f,rows,2,0x3c,lz,players[0],0,0,
                CHAOS_DELIVERY_DROPZONE_ESCORT,0,dz->id,dz->touchdown_age)==2);
        partial+=ChaosDispatchDiegeticPlatoonCore(game,director,f,12,12,NULL,0,
                                                   players,NULL,1,NULL,NULL,1,0);
        CHECK(!ChaosDispatchDiegeticPlatoonCore(game,director,f,12,12,NULL,0,
                                               players,NULL,1,NULL,NULL,1,0));
        CHECK(g_spawn_queue.count==4 && g_transport_calls==tr);
        CHECK(!ChaosRemainingEscortSeats(dz->id));
        /* A second hull can take the entire group. Prefer it to a partial
         * fit on the first and cancel only its own jobs on loss. */
        ChaosSpawnQueueReset(&g_spawn_queue);
        CHECK(ChaosEnqueueSpecificDiegeticJobs(f,rows,2,0x3c,lz,players[0],0,0,
                CHAOS_DELIVERY_DROPZONE_ESCORT,0,dz->id,dz->touchdown_age)==2);
        ChaosActiveDropZone* second=ChaosOpenDropZone(f,5020u+f,0u,lz,players[0]);
        CHECK(second && ChaosDispatchDiegeticPlatoonCore(game,director,f,12,12,NULL,0,
                                                  players,NULL,1,NULL,NULL,1,0)==4);
        CHECK(g_spawn_queue.jobs[(g_spawn_queue.head+2)%UK_SPAWN_QUEUE_CAP].drop_zone_id==second->id);
        g_mock_dead_entities[g_mock_dead_count++]=second->ship_eid;
        ServiceChaosDropZones(game,0);
        CHECK(g_spawn_queue.count==2 && !second->id && dz->id);
        g_mock_dead_count=0;
        ChaosSpawnQueueReset(&g_spawn_queue);
        Ratio41View(f?0:38,f?38:0,80);
        CHECK(ChaosDispatchDiegeticPlatoonCore(game,director,f,12,12,NULL,0,
                                               players,NULL,1,NULL,NULL,1,0)==2);
        g_mock_dead_entities[g_mock_dead_count++]=dz->ship_eid;
        ServiceChaosDropZones(game,0);
        CHECK(!g_spawn_queue.count && !dz->id && g_roster_calls==calls);
        g_mock_dead_count=0;
        dz=ChaosOpenDropZone(f,5031u+f,0u,lz,players[0]);
        CHECK(dz && dz->ship_bound);
        clock_state.age=dz->touchdown_age-0.34;
        CHECK(!ChaosDispatchDiegeticPlatoonCore(game,director,f,12,12,NULL,0,
                                               players,NULL,1,NULL,NULL,1,0));
        ServiceChaosDropZones(game,1);
        CHECK(!ChaosDispatchDiegeticPlatoonCore(game,director,f,12,12,NULL,0,
                                               players,NULL,1,NULL,NULL,1,0));
    }
    /* Real throttle timing with mock receipts. Two seats at 3.15 seconds
     * on a Warp Ship only become issuable at a verified touchdown. */
    Ratio41View(0,38,80);
    ChaosActiveDropZone* incoming=ChaosOpenDropZone(CHAOS_SQUIDS,5030u,0u,lz,players[0]);
    clock_state.age+=3.15;
    CHECK(incoming && ChaosDispatchDiegeticPlatoonCore(game,director,1,12,12,NULL,0,
                                                    players,NULL,1,NULL,NULL,1,0)==2);
    FixtureTransform(incoming->ship_eid,lz);
    DrainTheaterSpawnQueue(game,director);
    CHECK(g_spawn_queue.count==2 && g_roster_calls==calls);
    clock_state.age=incoming->touchdown_age+0.1;
    g_mock_return_roster_entities=1;
    g_mock_roster_emit_sync_callback=1;
    DrainTheaterSpawnQueue(game,director);
    CHECK(g_spawn_queue.count==1 && g_roster_calls==calls+1 && incoming->touchdown_verified);
    clock_state.age+=.44;
    DrainTheaterSpawnQueue(game,director);
    CHECK(g_spawn_queue.count==1 && g_roster_calls==calls+1);
    clock_state.age+=.02;
    DrainTheaterSpawnQueue(game,director);
    CHECK(!g_spawn_queue.count && g_roster_calls==calls+2 && incoming->touchdown_verified);
    CHECK(CdAliasKnown(&g_owned_alias,1)==2);
    g_mock_roster_emit_sync_callback=0;g_mock_return_roster_entities=0;
    ServiceChaosDropZones(game,1);
    /* Known and possible counts sampled on a Bots world. Preserve the
     * unknown members, the other foreign lane and all original quotas. */
    g_native_faction=CHAOS_BOTS;
    int known[3]={45,18,11}, possible[3]={54,22,15}, zero[3]={0};
    CHECK(!ChaosD12DryBreachAllowed(0,known,(int[3]){54,18,15},zero,150,7));
    CHECK(!ChaosD12DryBreachAllowed(0,known,(int[3]){54,30,15},zero,150,7));
    CHECK(!ChaosD12DryBreachAllowed(0,known,possible,(int[3]){0,0,1},150,6));
    CHECK(ChaosD12DryBreachAllowed(1,(int[3]){18,45,11},(int[3]){22,54,15},zero,150,7));
    CHECK(!ChaosD12DryBreachAllowed(0,(int[3]){45,0,15},possible,zero,150,7)); /* exactly 25% */
    CHECK(ChaosD12DryBreachAllowed(0,(int[3]){53,16,16},(int[3]){63,20,19},(int[3]){6,4,0},150,7));
    for(int n=6;n<=7;++n){
        Ratio41View(n==6?43:45,18,11);
        memcpy(g_d12_observation_cache.view.possible,possible,sizeof possible);
        g_last_faction_diegetic_age[2]=clock_state.age-16;
        CHECK(ChaosPeekD12FactionRoom(game,director,2,12)==n);
        bugs+=ChaosDispatchDiegeticPlatoonCore(game,director,2,12,12,NULL,0,
                                                players,NULL,1,NULL,NULL,1,0);
        ServiceChaosBugBreaches(game,1);
        CHECK(!g_spawn_queue.count);
    }
    printf("FOREIGN76 small=%d partial=%d quiet=%d new_ships=%u\n",seats,partial,bugs,g_transport_calls-tr);
    CHECK(seats==28 && partial==4 && bugs==13 && g_transport_calls==tr);
    role=HF_SESSION_HOST;
    g_native_faction=CHAOS_BUGS;
    Host42View(38,0,80);
    CHECK(ChaosPeekD12FactionRoom(game,director,0,12)==2);
    CHECK(ChaosOpenDropZone(0,5040u,0u,lz,players[0]));
    CHECK(!ChaosDispatchDiegeticPlatoonCore(game,director,0,12,12,NULL,0,
                                            players,NULL,1,NULL,NULL,1,0));
    CHECK(!g_spawn_queue.count && !D12OwnedScope(game));
    role=HF_SESSION_SOLO;
    memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}

/* Solo Clone Wars: ordinary surge, not a timer or a virtual promotion. */
static void TestCrowdedBreach75(void)
{
    const HfApi* saved=hf;
    D12Setup38(120);
    uintptr_t game=(uintptr_t)g_arena_game, director=(uintptr_t)g_director_mem;
    g_native_faction=CHAOS_BOTS;
    g_host_opts.loaded_from_file=1;
    g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
    g_host_opts.theater_preset=CD_THEATER_CLONE_WARS;
    float players[1][3]={{100,200,10}};
    clock_state.age=400.0;
    ServiceChaosBugBreaches(game,1);
    ChaosSpawnQueueReset(&g_spawn_queue);
    CHECK(D12OwnedScope(game) && ChaosBugBreachChannelReady(game,8));
    const int known[3]={120,40,34}, zero[3]={0};
    CHECK(ChaosD12DryBreachAllowed(CHAOS_BOTS,known,known,zero,461,6));
    CHECK(!ChaosD12DryBreachAllowed(CHAOS_BOTS,known,known,zero,460,6));
    CHECK(!ChaosD12DryBreachAllowed(CHAOS_BUGS,known,known,zero,461,6));
    CHECK(!ChaosD12DryBreachAllowed(CHAOS_BOTS,known,(int[3]){120,46,34},zero,461,6)); /* 60% */
    CHECK(!ChaosD12DryBreachAllowed(CHAOS_BOTS,known,(int[3]){120,40,33},(int[3]){0,0,1},461,6));
    CHECK(ChaosD12DryBreachAllowed(CHAOS_SQUIDS,(int[3]){40,120,34},(int[3]){40,120,34},zero,461,6));
    /* Same six places, but no relief for a recent source, available ship,
     * explicit target, timer, undersized request, opt-out or capacity clip. */
    for (int mode=0;mode<9;++mode) {
        Ratio41View(120,mode==1?36:40,mode==6?32:34);
        g_em_snap.walking_ai_slots=mode==6?554:461;
        g_last_faction_diegetic_age[CHAOS_BUGS]=clock_state.age-(mode==0?14.99:15.0);
        if(mode==5)g_host_opts.chaos_intensity=CD_CHAOS_OFF;
        if(mode==7)g_d12_observation_cache.view.context_health=0;
        unsigned before=g_req_entity_spawn_calls;
        if (mode==5) {
            /* Off disables the theater upstream of formation selection. */
            CHECK(!ChaosIsUltrakillActiveInMission(game) && !ChaosCloneWarsD12Active());
            ServiceUltrakillTheater(game,director,CHAOS_BOTS,12,players,1,1.1f);
        } else {
            if(mode==8)config.enabled=0;
            CHECK(!ChaosDispatchDiegeticPlatoonCore(game,director,CHAOS_BUGS,12,mode==4?6:12,NULL,0,
                 players,NULL,1,mode==2?players[0]:NULL,NULL,mode!=2,mode==3));
            if(mode==8)config.enabled=1;
        }
        CHECK(!g_spawn_queue.count && g_req_entity_spawn_calls==before);
        g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
    }
    /* Cross the preview/admission boundary without relying on a timing race. */
    float ring[3]={195,200,10};
    uint32_t epoch=g_mission_epoch;
    unsigned openings=g_req_entity_spawn_calls;
    int dry=0;
    Ratio41View(120,40,34);g_em_snap.walking_ai_slots=461;
    CHECK(ChaosPeekD12FactionRoomEx(game,director,CHAOS_BUGS,12,&dry)==6 && dry);
    Ratio41View(120,36,34); /* Same Bug quota but a ship is now viable. */
    CHECK(!OpenChaosBugBreachEx(game,12,6,ring,players[0],0,0,"normal_ring",epoch));
    Ratio41View(120,40,33); /* The original quota has changed. */
    CHECK(!OpenChaosBugBreachEx(game,12,6,ring,players[0],0,0,"normal_ring",epoch));
    Ratio41View(120,40,34);
    CHECK(!OpenChaosBugBreachEx(game,12,6,ring,players[0],0,0,"normal_ring",epoch+1u));
    CHECK(!g_spawn_queue.count && g_req_entity_spawn_calls==openings);
    unsigned matched=0;
    for (int room=5; room<=8; ++room) {
        Ratio41View(120,40,40-room);
        g_em_snap.walking_ai_slots=461;
        CHECK(ChaosPeekD12FactionRoom(game,director,CHAOS_BUGS,12)==room);
        g_last_faction_diegetic_age[CHAOS_BUGS]=clock_state.age-15.0;
        unsigned calls=g_roster_calls;
        int added=ChaosDispatchDiegeticPlatoonCore(game,director,CHAOS_BUGS,12,12,NULL,0,
                                                    players,NULL,1,NULL,NULL,1,0);
        printf("CROWDED75 room=%d added=%d queued=%u\n",room,added,g_spawn_queue.count);
        if (added==(room<6?0:room)) ++matched;
        CHECK(g_spawn_queue.count==(unsigned)added && calls==g_roster_calls);
        if (!added) continue;
        ChaosActiveBugBreach* b=&g_bug_breaches[0];
        CHECK(b->id && b->portal && b->requested==added);
        unsigned waves[3]={0};
        for(unsigned i=0;i<g_spawn_queue.count;++i){
            ChaosSpawnJob* j=&g_spawn_queue.jobs[(g_spawn_queue.head+i)%UK_SPAWN_QUEUE_CAP];
            CHECK(j->breach_id==b->id && j->owner_epoch==g_mission_epoch);
            for(int w=0;w<3;++w) if(fabs(j->not_before-b->opened-0.4-3.2*w)<1e-5)++waves[w];
        }
        CHECK(waves[0]>=2 && waves[1]>=2 && waves[2]>=2);
        ServiceChaosBugBreaches(game,1);
        CHECK(!g_spawn_queue.count);
    }
    CHECK(matched==4);
    /* Exercise the existing service loop rather than assuming enqueue means
     * delivery. Transfer each entered promise to a synchronous mock receipt. */
    Ratio41View(120,40,34);
    g_em_snap.walking_ai_slots=461;
    g_last_faction_diegetic_age[CHAOS_BUGS]=clock_state.age-15.0;
    g_mock_return_roster_entities=1;
    g_mock_roster_emit_sync_callback=1;
    unsigned calls=g_roster_calls;
    CHECK(ChaosDispatchDiegeticPlatoonCore(game,director,CHAOS_BUGS,12,12,NULL,0,
                                          players,NULL,1,NULL,NULL,1,0)==6);
    ChaosActiveBugBreach* first=&g_bug_breaches[0];
    FixtureTransform(first->portal,first->anchor);
    for(int frame=1;frame<=600;++frame){
        clock_state.age=400.0+frame/60.0;
        ServiceChaosBugBreaches(game,0);
        Ratio41View(120,40,34+(int)CdAliasKnown(&g_owned_alias,2));
        g_em_snap.walking_ai_slots=461;
        unsigned before=g_roster_calls;
        DrainTheaterSpawnQueue(game,director);
        CHECK(g_roster_calls-before<=2u);
        CHECK(g_spawn_queue.count+CdAliasOutstanding(&g_owned_alias)==6);
        if(frame==120 || frame==300 || frame==480)CHECK(g_roster_calls-calls==(frame==120?2u:frame==300?4u:6u));
    }
    CHECK(!first->id && !g_spawn_queue.count && CdAliasKnown(&g_owned_alias,2)==6);
    g_mock_roster_emit_sync_callback=0;g_mock_return_roster_entities=0;

    /* The same raw ratio on a co-op host keeps the ordinary eight floor. */
    role=HF_SESSION_HOST;
    Host42View(120,40,34);
    g_em_snap.walking_ai_slots=461;
    g_last_faction_diegetic_age[CHAOS_BUGS]=clock_state.age-16.0;
    CHECK(!D12OwnedScope(game) && D12HostCardinalityScope(game));
    CHECK(ChaosPeekD12FactionRoom(game,director,CHAOS_BUGS,12)==6);
    openings=g_req_entity_spawn_calls;
    CHECK(!OpenChaosBugBreachEx(game,12,6,ring,players[0],0,0,"normal_ring",epoch));
    CHECK(g_req_entity_spawn_calls==openings && !g_spawn_queue.count);
    CHECK(!ChaosDispatchDiegeticPlatoonCore(game,director,CHAOS_BUGS,12,12,NULL,0,
                                           players,NULL,1,NULL,NULL,1,0));
    role=HF_SESSION_SOLO;
    memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}

static unsigned static_portal_rows53;
static void* CaptureStaticPortalRow53(void* dir, const void* row, const float pos[3],
                                     uint32_t kind, uint32_t flags, const float target[3],
                                     const float* quat4, const void* extra, float delay, uint32_t z)
{
    /* A missing dynamic transform must never supply the constructor's position. */
    unsigned anchors = 0;
    for (unsigned i = 0; i < CHAOS_MAX_BUG_BREACHES; ++i) {
        const ChaosActiveBugBreach* b = &g_bug_breaches[i];
        if (b->id && ChaosNearSource(pos, b->anchor, 5.0f, 1.0f)) ++anchors;
    }
    CHECK(anchors == 1 && pos[2] == 10.0f && delay == 0.0f);
    ++static_portal_rows53;
    return MockSpawnRosterRow(dir, row, pos, kind, flags, target, quat4, extra, delay, z);
}

static void* RetireRoster79(void* dir, const void* row, const float pos[3], uint32_t kind,
                            uint32_t flags, const float target_pos[3], const float* quat4,
                            const void* extra, float delay, uint32_t z)
{
    (void)MockSpawnRosterRow(dir,row,pos,kind,flags,target_pos,quat4,extra,delay,z);
    ResetMissionState();
    return NULL;
}

static void TestBreachOpening79(void)
{
    const HfApi* saved = hf;
    unsigned failures = 0;
    for (int blocked = 0; blocked <= 2; ++blocked) {
        D12Setup38(80);
        uintptr_t game = (uintptr_t)g_arena_game;
        uintptr_t dir = (uintptr_t)g_director_mem;
        g_native_faction = CHAOS_BOTS;
        g_host_opts.loaded_from_file = 1;
        g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
        g_host_opts.theater_preset = CD_THEATER_CLONE_WARS;
        clock_state.age = 400.0;
        ServiceChaosBugBreaches(game, 1);
        ChaosSpawnQueueReset(&g_spawn_queue);
        g_spawn_queue.head = g_spawn_queue.tail = UK_SPAWN_QUEUE_CAP - 5u;
        float a[3] = {195,200,10}, b[3] = {100,295,10}, target[3] = {100,200,10};
        Ratio41View(80,0,0);
        CHECK(D12OwnedScope(game));
        CHECK(OpenChaosBugBreach(game, 12, 12, a, target, 0u) == 12);
        CHECK(OpenChaosBugBreach(game, 12, 8, b, target, 0u) == 8);
        ChaosActiveBugBreach* first = &g_bug_breaches[0];
        ChaosActiveBugBreach* second = &g_bug_breaches[1];
        FixtureTransform(first->portal, first->anchor);
        FixtureTransform(second->portal, second->anchor);
        uint32_t other[8];
        for (unsigned j = 0; j < 8; ++j) {
            ChaosSpawnJob* peer = &g_spawn_queue.jobs[(g_spawn_queue.head+12+j)%UK_SPAWN_QUEUE_CAP];
            other[j] = peer->passenger_id;
            peer->not_before = 406.8;
        }

        if (blocked == 2) {
            uint32_t before = g_mission_epoch;
            unsigned entered = g_roster_calls;
            g_mock.spawn_roster_row = RetireRoster79;
            g_trace.active_job = 999u;
            clock_state.age += 0.6;
            Ratio41View(80,0,0);
            DrainTheaterSpawnQueue(game, dir);
            CHECK(g_mission_epoch != before && g_roster_calls == entered + 1);
            fprintf(stderr, "BREACH79 retired direct=%u parent=%u pending=%u\n",
                    g_delivery_stats.direct_issued, g_trace.active_job, g_owned_alias.pending[2]);
            failures += g_delivery_stats.direct_issued || g_trace.active_job || g_spawn_queue.count ||
                        g_owned_alias.pending[2] != 1u || g_owned_alias.planned_pending[2] != 0u;
            g_mock.spawn_roster_row = MockSpawnRosterRow;
            memset(&g_owned_alias, 0, sizeof g_owned_alias);
            hf = saved;
            ResetMissionState();
            continue;
        }
        unsigned before = g_roster_calls, closed = g_delivery_stats.queue_cancelled;
        g_mock_return_roster_entities = g_mock_roster_emit_sync_callback = 1;
        g_mock_null_roster_remaining = blocked ? 6 : 5;
        float dt = g_recent_frame_dt;
        g_recent_frame_dt = 0.024f;
        clock_state.age += 0.6;
        for (unsigned n = 1; n <= 6; ++n) {
            if (n == 5) {
                clock_state.age = 403.8;
                ServiceChaosBugBreaches(game, 0);
            }
            Ratio41View(80,0,(int)CdAliasKnown(&g_owned_alias, 2));
            DrainTheaterSpawnQueue(game, dir);
            CHECK(g_roster_calls == before + n && first->issued == (unsigned)n);
            if (n < 6) CHECK(g_spawn_queue.count == 20u - n);
        }
        g_recent_frame_dt = dt;
        unsigned withdrawn = g_delivery_stats.queue_cancelled - closed;
        int attach = ChaosFindAttachableBugBreach(game, a, 65.0f) == first;
        fprintf(stderr, "BREACH79 null=%d withdrawn=%u remaining=%u attach=%d pending=%u\n",
                5 + blocked, withdrawn, g_spawn_queue.count, attach, g_owned_alias.pending[2]);
        failures += withdrawn != (blocked ? 6u : 0u) || attach == blocked ||
                    g_spawn_queue.count != (blocked ? 8u : 14u);
        CHECK(g_owned_alias.pending[2] == (unsigned)(5 + blocked));
        CHECK(g_d12_null_plan[2].count == g_owned_alias.pending[2]);
        CHECK(g_d12_null_plan[2].aged == 0 && CdAliasOutstanding(&g_owned_alias) == 6);
        for (unsigned j = 0; j < 8; ++j) {
            const ChaosSpawnJob* job = &g_spawn_queue.jobs[(g_spawn_queue.head+g_spawn_queue.count-8+j)%UK_SPAWN_QUEUE_CAP];
            CHECK(job->passenger_id == other[j] && job->breach_id == second->id);
        }
        clock_state.age = 407.0;
        ServiceChaosBugBreaches(game, 0);
        for (unsigned tick = 0; tick < 25; ++tick) {
            Ratio41View(80,0,(int)CdAliasKnown(&g_owned_alias, 2));
            DrainTheaterSpawnQueue(game, dir);
        }
        CHECK(!g_spawn_queue.count && second->issued == 8u);
        failures += first->issued != (blocked ? 6u : 12u);
        CHECK(g_owned_alias.pending[2] == (unsigned)(5 + blocked));
        CHECK(!g_delivery_stats.visible_bare_ground);
        ServiceChaosBugBreaches(game, 1);
        g_mock_roster_emit_sync_callback = g_mock_return_roster_entities = 0;
        memset(&g_owned_alias, 0, sizeof g_owned_alias);
        hf = saved;
        ResetMissionState();
    }
    CHECK(failures == 0);
}

static void TestBugBreach4SlotCoalescing53(void)
{
    const HfApi* saved = hf;
    D12Setup38(80);
    uintptr_t game = (uintptr_t)g_arena_game;
    uintptr_t director = (uintptr_t)g_director_mem;
    /* Set native faction to Bots (80 live -> Bugs target = 40) so Bugs are foreign on D12 Clone Wars! */
    uint32_t bot_mask = CHAOS_NATIVE_BOTS_BIT;
    memcpy(g_director_mem + 0x518BCu, &bot_mask, 4u);
    g_native_faction = CHAOS_BOTS;
    g_host_opts.loaded_from_file = 1;
    g_host_opts.active_mode = CD_MODE_CLONES;
    g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
    g_host_opts.theater_preset = CD_THEATER_CLONE_WARS;
    g_detected_mods_mode = CD_MODE_CLONES;
    BuildPreloadList(game, CHAOS_BUGS);
    g_native_breach_resident = 1;
    g_faction_resident[CHAOS_BUGS] = 1;
    g_rosters_loaded[CHAOS_BUGS] = 1;
    clock_state.age = 400.0;
    ServiceChaosBugBreaches(game, 1);
    ChaosSpawnQueueReset(&g_spawn_queue);

    float tgt[3] = {100.0f, 200.0f, 10.0f};
    float a0[3]  = {195.0f, 200.0f, 10.0f}; /* 95 m east */
    float a0_near[3] = {225.0f, 220.0f, 10.0f}; /* 36 m from a0 (<= 65 m!) */
    float a1[3]  = {100.0f, 295.0f, 10.0f}; /* 95 m north (> 65 m from a0) */
    float a2[3]  = {  5.0f, 200.0f, 10.0f}; /* 95 m west (> 65 m from all) */
    float a3[3]  = {100.0f, 105.0f, 10.0f}; /* 95 m south (> 65 m from all) */
    float a4[3]  = {180.0f, 280.0f, 10.0f}; /* > 65 m from a2/a3, used when all 4 slots are > 6.0s */

    /* 1) < 8 micro-deficit (5 bugs: 35 live vs 40 target) with 0 open breaches is HELD (0 portals, 0 jobs)! */
    Ratio41View(80, 0, 35);
    unsigned req0 = g_req_entity_spawn_calls;
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BUGS, 12, 24, a0, tgt, 0) == 0);
    CHECK(g_req_entity_spawn_calls == req0 && g_spawn_queue.count == 0u);

    /* 2) >= 8 deficit (10 bugs: 30 live vs 40 target) opens Portal #1 and verifies single-admission accuracy! */
    Ratio41View(80, 0, 30);
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BUGS, 12, 10, a0, tgt, 0) == 10);
    CHECK(g_req_entity_spawn_calls == req0 + 1u && g_bug_breaches[0].id != 0u);
    CHECK(g_bug_breaches[0].requested == 10 && g_spawn_queue.count == 10u);
    /* Single-admission proof: 30 live + 10 queued == 40 target -> remaining D12RatioAdmission room is EXACTLY 0! */
    CHECK(D12RatioAdmission(game, CHAOS_BUGS, 24) == 0);

    /* 3) Increase Bug room by 4 (26 live + 10 queued = 36 vs 40 target -> 4 micro-deficit) at +2.0s (< 6.0s):
     *    AttachToActiveChaosBugBreach coalesces all 4 bugs into Portal #1 without spawning a 2nd portal! */
    clock_state.age = 402.0;
    Ratio41View(80, 0, 26);
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BUGS, 12, 24, a0_near, tgt, 0) == 4);
    CHECK(g_req_entity_spawn_calls == req0 + 1u);
    CHECK(g_bug_breaches[0].requested == 14 && g_spawn_queue.count == 14u);
    CHECK(D12RatioAdmission(game, CHAOS_BUGS, 24) == 0);

    /* 4) Open Portals #2, #3, and #4 concurrently across 3 distinct sectors (> 65 m apart)! */
    Ratio41View(160, 0, 0); /* Bug target = 80 -> plenty of room for 3 more 10-bug portals */
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BUGS, 12, 10, a1, tgt, 0) == 10);
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BUGS, 12, 10, a2, tgt, 0) == 10);
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BUGS, 12, 10, a3, tgt, 0) == 10);
    CHECK(g_req_entity_spawn_calls == req0 + 4u);
    for (unsigned s = 0u; s < 4u; ++s) CHECK(g_bug_breaches[s].id != 0u);

    /* 5) Advance past 6.0s (age=409.0, so elapsed >= 7.0s on all 4 open portals, none yet drained):
     *    All 4 portals are busy & past the < 6.0s attach window -> OpenChaosBugBreach returns 0 (NEVER -1!),
     *    zero bare-ground jobs are queued, and a marching Bug virtual battalion stays active! */
    clock_state.age = 409.0;
    unsigned q_before_full = g_spawn_queue.count;
    CHECK(OpenChaosBugBreach(game, 12, 10, a4, tgt, 1u) == 0);
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BUGS, 12, 10, a4, tgt, 0) == 0);
    CHECK(g_spawn_queue.count == q_before_full);

    memset(g_ultrakill.battalions, 0, sizeof g_ultrakill.battalions);
    g_ultrakill.battalions[0].active = 1u;
    g_ultrakill.battalions[0].faction = CHAOS_BUGS;
    g_ultrakill.battalions[0].unit_count = 20u;
    g_ultrakill.battalions[0].ttl = 60.0f;
    g_ultrakill.battalions[0].pos[0] = 180.0f;
    g_ultrakill.battalions[0].pos[1] = 200.0f;
    g_ultrakill.battalions[0].pos[2] = 10.0f;
    float players[1][3] = {{100.0f, 200.0f, 10.0f}};
    ServiceVirtualBattalions(game, CHAOS_BOTS, 12, players, 1, 0.1f);
    CHECK(g_ultrakill.battalions[0].active == 1u); /* Kept marching — NEVER popped on bare ground! */
    CHECK(g_spawn_queue.count == q_before_full);

    /* Regression: the mock constructor normally installs a transform even
     * for passive portals. Exercise actual queue issuance without that entry,
     * retaining the portal's real descriptor and three burst calls. */
    ChaosActiveBugBreach* first = &g_bug_breaches[0];
    CHECK(ChaosVerifyBreachSource(game, first));
    for (unsigned i = 0; i < 4; ++i) {
        ChaosActiveBugBreach* b = &g_bug_breaches[i];
        SeedEntityWithTransform53(680u + i, b->portal, CHAOS_ENTITY_BUG_BREACH,
                                  b->anchor[0], b->anchor[1], b->anchor[2]);
        g_tm_buckets[b->portal % 32u].k = UINT32_MAX;
    }
    g_em_snap.valid = 0;
    ChaosRefreshEmSnapshot(game, clock_state.age);
    CHECK(first->bursts == 3u && ChaosVerifyBreachSource(game, first));
    first->bursts = 0;
    CHECK(!ChaosVerifyBreachSource(game, first));
    first->bursts = 3;
    uint8_t* desc = g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 680u * UK_EM_DESCRIPTOR_STRIDE;
    desc[0] ^= 1u; /* stale cache and changed resource */
    CHECK(!ChaosVerifyBreachSource(game, first));
    desc[0] ^= 1u;
    desc[8] ^= 1u; /* stale cache and changed identity */
    CHECK(!ChaosVerifyBreachSource(game, first));
    desc[8] ^= 1u;
    const HfApi* before_api=hf;
    HfApi capture=*hf;capture.log=CaptureLog53;hf=&capture;
    first->source_status=NULL;
    CHECK(ChaosVerifyBreachSource(game,first) && strstr(source_line,"sample=0"));
    float malformed[3]={NAN,0,0};
    FixtureTransform(first->portal,malformed);
    first->source_status=NULL;
    CHECK(ChaosVerifyBreachSource(game,first) && strstr(source_line,"sample=-2"));
    unsigned lines=source_lines;
    for(int n=0;n<200;n++) CHECK(ChaosVerifyBreachSource(game,first));
    CHECK(lines==source_lines);
    g_tm_buckets[first->portal%32u].v=32u;
    first->source_status=NULL;
    CHECK(ChaosVerifyBreachSource(game,first) && strstr(source_line,"sample=-1"));
    FixtureTransform(first->portal,first->anchor);
    CHECK(ChaosVerifyBreachSource(game,first) && strstr(source_line,"sample=1"));
    hf=before_api;
    float moved[3] = {a0[0] + 100.0f, a0[1], a0[2]};
    FixtureTransform(first->portal, moved);
    CHECK(!ChaosVerifyBreachSource(game, first));
    g_tm_buckets[first->portal % 32u].k = UINT32_MAX;
    CHECK(ChaosVerifyBreachSource(game, first));
    /* Drain breach jobs and verify via_breach counter increments while visible_bare_ground remains 0! */
    Ratio41View(160, 0, 0);
    g_mock_null_roster_remaining = 2;
    static_portal_rows53 = 0;
    g_mock.spawn_roster_row = CaptureStaticPortalRow53;
    uint32_t vb_before = g_delivery_stats.via_breach;
    DrainTheaterSpawnQueue(game, director);
    g_mock.spawn_roster_row = MockSpawnRosterRow;
    CHECK(static_portal_rows53 == g_delivery_stats.via_breach - vb_before);
    CHECK(g_d12_null_plan[2].count == static_portal_rows53);
    g_mock_null_roster_remaining = 0;
    CHECK(g_delivery_stats.via_breach > vb_before && g_delivery_stats.visible_bare_ground == 0u);

    /* Close the physical portals early without clearing the queue records. */
    unsigned before_dead_portals = g_roster_calls;
    for (unsigned i = 0; i < CHAOS_MAX_BUG_BREACHES; ++i)
        g_mock_dead_entities[g_mock_dead_count++] = g_bug_breaches[i].portal;
    for (unsigned i = 0; i < q_before_full; ++i) DrainTheaterSpawnQueue(game, director);
    CHECK(!g_spawn_queue.count && g_roster_calls == before_dead_portals);

    ServiceChaosBugBreaches(game, 1);
    ChaosSpawnQueueReset(&g_spawn_queue);
    memset(&g_owned_alias, 0, sizeof g_owned_alias);
    hf = saved;
    ResetMissionState();
}

/* -------------------------------------------------------------------------------------------------
 * 3. CIS Dropship (+4.2s) & Squid Warp Ship (+3.8s) Touchdown Escort + Shoot-Down Cancellation
 * ------------------------------------------------------------------------------------------------- */
static void InitDropFixture79(HfApi* api)
{
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 12u);
    ResetMockCountersAndModState();
    FullAliasSetup(CHAOS_BUGS);
    *api = *hf;
    api->log = CaptureLog53;
    api->spawn_explosion = MockSpawnExplosion;
    hf = api;
    ownership_test_api = api;
    role = HF_SESSION_HOST;
    game_state = HF_STATE_MISSION;
    landed = 1u;
    CHECK(ProveChaosRuntime() == 1);
    g_test_ship_meta = MockShipMeta53;
    g_test_mount_table = MockMountTable53;
    g_fire_sync_transport_onspawn = 1;
    g_bot_smoke_resident = 1;
    g_em_snap.valid = 0;
    ChaosRefreshEmSnapshot((uintptr_t)g_arena_game, 500.0);
}

static int replace_director79;
static void RetireTransport79(void* em, uint32_t eid, const uint32_t* roles, uint32_t count,
                              const float pos[3], float spacing, const float drop[3],
                              const float target[3], uint64_t ship)
{
    MockSpawnTransport(em, eid, roles, count, pos, spacing, drop, target, ship);
    ResetMissionState();
    if (replace_director79) {
        /* A new owner published its own pair before the older call returned. */
        WriteU32((uintptr_t)g_director_mem + 0x518BCu, CHAOS_NATIVE_SQUIDS_BIT);
        WriteU64((uintptr_t)g_director_mem + 0x660u, (uintptr_t)g_arena_game);
    }
}

static void TestRetiredDispatch79(void)
{
    const HfApi* saved = hf;
    const HfApi* saved_own_api = ownership_test_api;
    HfApi api;
    unsigned failed = 0;
    for (int point = 0; point < 3; ++point) {
        InitDropFixture79(&api);
        uintptr_t game = (uintptr_t)g_arena_game;
        uintptr_t dir = (uintptr_t)g_director_mem;
        clock_state.age = 500.0;
        g_last_chaos_transport_age = g_last_faction_transport_age[CHAOS_BOTS] = -1000.0;
        unsigned epoch = g_mission_epoch, before = g_transport_calls;
        uint32_t mask = ReadU32(dir + 0x518BCu, 0u);
        uintptr_t roster = 0, after = 0;
        CHECK(ReadPtr(dir + 0x660u, &roster));
        replace_director79 = point == 2;
        if (point == 0) {
            nested_delay = 0;
            g_nested_payload = ResetMissionState;
        } else {
            g_mock.spawn_transport = RetireTransport79;
        }
        float anchor[3] = {210, 200, 12}, target[3] = {100, 200, 10};
        int mixed[8] = {0, 1, 2, 3, 6, 7, 8, 9};
        int sent = ChaosDispatchDiegeticPlatoonCore(game, dir, CHAOS_BOTS, 12, 8,
                          mixed, 0u, NULL, NULL, 0, anchor, target, 0, 0);
        CHECK(!g_nested_payload && g_mission_epoch != epoch);
        if (replace_director79) {
            mask = CHAOS_NATIVE_SQUIDS_BIT;
            roster = game;
        }
        int kept = ReadU32(dir + 0x518BCu, 0u) == mask &&
                   ReadPtr(dir + 0x660u, &after) && after == roster;
        fprintf(stderr, "LAUNCH79 point=%d calls=%u sent=%d escorts=%u booked=%u scope=%d\n",
                point, g_transport_calls - before, sent, g_spawn_queue.count,
                g_delivery_stats.via_transport, kept);
        failed += !kept || sent || g_transport_calls - before != (unsigned)(point != 0) ||
                  g_spawn_queue.count || g_wave_seq || g_has_last_wave_anchor ||
                  g_delivery_stats.via_transport || g_tracker.reserved[CHAOS_BOTS] ||
                  g_pending.active || g_tls_transport_init.active;
        g_test_ship_meta = TestDefaultShipMeta;
        g_test_mount_table = TestDefaultMountTable;
        g_mock.spawn_transport = MockSpawnTransport;
        memset(&g_owned_alias, 0, sizeof g_owned_alias);
        ownership_test_api = saved_own_api;
        hf = saved;
        ResetMissionState();
    }
    CHECK(failed == 0);
}

static void TestTouchdownEscortAndShootDownCancellation53(void)
{
    const HfApi* saved = hf;
    const HfApi* saved_own_api = ownership_test_api;
    HfApi cap_api;
    InitDropFixture79(&cap_api);
    uintptr_t game = (uintptr_t)g_arena_game;
    uintptr_t director = (uintptr_t)g_director_mem;

    float anch[3] = {210.0f, 200.0f, 12.0f};
    float tgt[3]  = {100.0f, 200.0f, 10.0f};
    int mixed_rows[8] = {0, 1, 2, 3, 6, 7, 8, 9}; /* 4 mountable + 4 unmountable heavies */

    /* --- Case A: Bot Dropship shot down on approach (+2.0s < +4.2s) -> heavies CANCELLED & 0 smoke! --- */
    clock_state.age = 500.0;
    g_last_chaos_transport_age = -1000.0;
    g_last_faction_transport_age[CHAOS_BOTS] = -1000.0;
    g_log53_dropzone_cancel = 0u;
    unsigned roster0 = g_roster_calls;
    int disp = ChaosDispatchDiegeticPlatoonCore(game, director, CHAOS_BOTS, 12, 8,
                                                mixed_rows, 0u, NULL, NULL, 0,
                                                anch, tgt, 0, 0);
    CHECK(disp == 8 && g_drop_zones[0].id != 0u && g_drop_zones[0].ship_bound == 1u);
    CHECK(g_spawn_queue.count == 4u);
    uint32_t shot_bot_ship = g_drop_zones[0].ship_eid;
    /* Shoot down the descending CIS Dropship at +2.0s! */
    clock_state.age = 502.0;
    g_mock_dead_entities[g_mock_dead_count++] = shot_bot_ship;
    unsigned exp_before_cancel = g_mock_explosion_calls;
    ServiceChaosDropZones(game, 0);
    clock_state.age = 505.0;
    DrainTheaterSpawnQueue(game, director);
    CHECK(g_log53_dropzone_cancel == 1u);
    CHECK(g_spawn_queue.count == 0u && g_roster_calls == roster0);
    CHECK(g_mock_explosion_calls == exp_before_cancel); /* ZERO touchdown G-3 smoke when shot down! */

    /* --- Case B: Squid Warp Ship shot down on approach (+1.5s < +3.8s) -> Harvesters/Fleshmobs CANCELLED! --- */
    g_mock_dead_count = 0;
    clock_state.age = 510.0;
    g_last_chaos_transport_age = -1000.0;
    g_last_faction_transport_age[CHAOS_SQUIDS] = -1000.0;
    disp = ChaosDispatchDiegeticPlatoonCore(game, director, CHAOS_SQUIDS, 12, 8,
                                            mixed_rows, 0u, NULL, NULL, 0,
                                            anch, tgt, 0, 0);
    CHECK(disp == 8 && g_spawn_queue.count == 4u);
    uint32_t shot_squid_ship = 0u;
    for (unsigned i = 0u; i < CHAOS_MAX_DROP_ZONES; ++i) {
        if (g_drop_zones[i].id && g_drop_zones[i].faction == CHAOS_SQUIDS) {
            shot_squid_ship = g_drop_zones[i].ship_eid;
            break;
        }
    }
    CHECK(shot_squid_ship != 0u);
    unsigned lost_before = g_delivery_stats.queue_cancelled;
    /* Destroy Warp Ship right before DrainTheaterSpawnQueue runs at +3.9s (verifies Drain's direct liveness check too!) */
    clock_state.age = 513.9;
    g_mock_dead_entities[g_mock_dead_count++] = shot_squid_ship;
    DrainTheaterSpawnQueue(game, director);
    CHECK(g_log53_dropzone_cancel == 2u);
    fprintf(stderr,"GROUND59 lost_ship=1 removed=4 cancelled=%u\n",g_delivery_stats.queue_cancelled-lost_before);
    CHECK(g_delivery_stats.queue_cancelled == lost_before+4u);
    CHECK(g_spawn_queue.count == 0u && g_roster_calls == roster0);

    /* --- Case C: Surviving Bot Dropship (+4.2s -> G-3 smoke + heavies) & Squid Warp Ship (+3.8s -> heavies)! --- */
    g_mock_dead_count = 0;
    clock_state.age = 530.0;
    g_last_chaos_transport_age = -1000.0;
    g_last_faction_transport_age[CHAOS_BOTS] = -1000.0;
    g_log53_dropzone_touchdown = 0u;
    disp = ChaosDispatchDiegeticPlatoonCore(game, director, CHAOS_BOTS, 12, 8,
                                            mixed_rows, 0u, NULL, NULL, 0,
                                            anch, tgt, 0, 0);
    CHECK(disp == 8 && g_spawn_queue.count == 4u);
    /* At +3.5s (< 4.2s), 0 premature heavies spawn! */
    clock_state.age = 533.5;
    DrainTheaterSpawnQueue(game, director);
    CHECK(g_roster_calls == roster0 && g_spawn_queue.count == 4u);

    /* At +4.3s (>= 4.2s) with ship alive: G-3 smoke fires at dz->lz_pos and heavies drain! */
    unsigned exp_td = g_mock_explosion_calls;
    uint32_t esc_before = g_delivery_stats.via_dropzone_escort;
    uint32_t expected[4]={0};
    for(unsigned j=0;j<4;++j)expected[j]=g_spawn_queue.jobs[(g_spawn_queue.head+j)%UK_SPAWN_QUEUE_CAP].passenger_id;
    unsigned journal_at=g_journal.count;
    clock_state.age = 534.3;
    g_recent_frame_dt = 0.016f;
    DrainTheaterSpawnQueue(game, director);
    DrainTheaterSpawnQueue(game, director);
    CHECK(g_roster_calls==roster0+1 && g_spawn_queue.count==3);
    for(int k=0;k<3;k++){clock_state.age+=.5;DrainTheaterSpawnQueue(game,director);}
    CHECK(g_mock_explosion_calls == exp_td + 1u && g_mock_explosion_type == CHAOS_EXPLOSION_G3_SMOKE);
    CHECK(g_log53_dropzone_touchdown == 1u);
    CHECK(g_roster_calls == roster0 + 4u && g_spawn_queue.count == 0u);
    CHECK(g_delivery_stats.via_dropzone_escort == esc_before + 4u);
    CHECK(g_delivery_stats.queue_cancelled == lost_before+4u);
    unsigned matched=0u;
    for(unsigned j=journal_at;j<g_journal.count;++j){
        ChaosJournalRow row=g_journal.rows[(g_journal.head+j)%CHAOS_JOURNAL_CAP];
        if(row.tag=='Q'||row.tag=='N'){
            for(unsigned k=0;k<4;k++)if(row.a==expected[k] && row.c && row.b==CHAOS_DELIVERY_DROPZONE_ESCORT)matched|=1u<<k;
        }
    }
    CHECK(matched==15u);

    /* Surviving Squid Warp Ship (+3.8s touchdown column): held at +3.2s, drains at +3.9s! */
    clock_state.age = 545.0;
    disp = ChaosDispatchDiegeticPlatoonCore(game, director, CHAOS_SQUIDS, 12, 8,
                                            mixed_rows, 0u, NULL, NULL, 0,
                                            anch, tgt, 0, 0);
    CHECK(disp == 8 && g_spawn_queue.count == 4u);
    clock_state.age = 548.2; /* +3.2s < +3.8s */
    DrainTheaterSpawnQueue(game, director);
    CHECK(g_spawn_queue.count == 4u);
    clock_state.age = 548.9; /* +3.9s >= +3.8s */
    DrainTheaterSpawnQueue(game, director);
    CHECK(g_spawn_queue.count==3);
    for(int k=0;k<3;k++){clock_state.age+=.5;DrainTheaterSpawnQueue(game,director);}
    CHECK(g_spawn_queue.count == 0u && g_delivery_stats.via_dropzone_escort == esc_before + 8u);
    CHECK(g_delivery_stats.visible_bare_ground == 0u);

    ServiceChaosDropZones(game, 1);
    /* Never adopt an unrelated hull when no receipt was observed. */
    unsigned before_orphan = g_roster_calls;
    clock_state.age = 570.0;
    ChaosActiveDropZone* orphan = ChaosOpenDropZone(CHAOS_BOTS, 0u, 0u, anch, tgt);
    CHECK(orphan && !orphan->ship_bound);
    CHECK(ChaosEnqueueSpecificDiegeticJobs(CHAOS_BOTS, mixed_rows, 4, 0x3Cu, anch, tgt, 1u, 0u,
                                         CHAOS_DELIVERY_DROPZONE_ESCORT, 0u, orphan->id, orphan->touchdown_age) == 4);
    HfSpawnEvent stray = {0};
    stray.info.size = sizeof stray;
    stray.entity = 5007u;
    stray.resource = CHAOS_ENTITY_DROPSHIP;
    stray.authority = 1;
    FixtureTransform(stray.entity, anch);
    OnSpawn(self, (const HfEventInfo*)&stray, NULL);
    CHECK(!orphan->ship_bound);
    clock_state.age += 4.3;
    DrainTheaterSpawnQueue(game, director);
    CHECK(!g_spawn_queue.count && g_roster_calls == before_orphan);
    ServiceChaosDropZones(game, 1);

    /* A delayed carrier can approach, but may never unload on its timer alone.
     * A departure after the first drain also blocks the remaining escort. */
    ChaosActiveDropZone* delayed = ChaosOpenDropZone(CHAOS_BOTS, 5010u, 0u, anch, tgt);
    CHECK(delayed && delayed->ship_bound);
    CHECK(ChaosEnqueueSpecificDiegeticJobs(CHAOS_BOTS, mixed_rows, 4, 0x3Cu, anch, tgt, 1u, 0u,
                                         CHAOS_DELIVERY_DROPZONE_ESCORT, 0u, delayed->id, delayed->touchdown_age) == 4);
    clock_state.age += 4.3;
    float away[3] = {350.0f, 200.0f, 15.0f};
    FixtureTransform(delayed->ship_eid, away);
    for (int i = 0; i < 4; ++i) DrainTheaterSpawnQueue(game, director);
    CHECK(g_spawn_queue.count == 4u && g_roster_calls == before_orphan && !delayed->touchdown_verified);
    clock_state.age += 0.2;
    FixtureTransform(delayed->ship_eid, anch);
    DrainTheaterSpawnQueue(game, director);
    CHECK(g_spawn_queue.count==3 && g_roster_calls==before_orphan+1 && delayed->touchdown_verified);
    clock_state.age+=.5;
    DrainTheaterSpawnQueue(game,director);
    CHECK(g_spawn_queue.count == 2u && g_roster_calls == before_orphan + 2 && delayed->touchdown_verified);
    g_mock_dead_entities[g_mock_dead_count++] = delayed->ship_eid;
    clock_state.age+=.5;
    DrainTheaterSpawnQueue(game,director);
    CHECK(!g_spawn_queue.count && g_roster_calls == before_orphan + 2);
    ServiceChaosDropZones(game, 1);

    /* No live flight can be evicted to make space for a new one. */
    for (unsigned i = 0; i < CHAOS_MAX_DROP_ZONES; ++i) {
        CHECK(ChaosOpenDropZone(CHAOS_SQUIDS, 5020u + i, 2u, anch, tgt));
        ChaosTrackerReserveWave(&g_tracker, CHAOS_SQUIDS, 2);
    }
    CHECK(!ChaosOpenDropZone(CHAOS_BOTS, 5099u, 4u, anch, tgt));
    CHECK(g_tracker.reserved[CHAOS_SQUIDS] == 2 * CHAOS_MAX_DROP_ZONES);
    ServiceChaosDropZones(game, 1);
    CHECK(!g_tracker.reserved[CHAOS_SQUIDS]);

    /* A synchronous reset during touchdown clears the queue. It must also
     * stop the popped old escort before its constructor or a new admission. */
    ChaosActiveDropZone* closing=ChaosOpenDropZone(CHAOS_BOTS,5098u,0u,anch,tgt);
    CHECK(closing && closing->ship_bound);
    FixtureTransform(closing->ship_eid,anch);
    CHECK(ChaosEnqueueSpecificDiegeticJobs(CHAOS_BOTS,mixed_rows,4,0x3Cu,anch,tgt,1u,0u,
           CHAOS_DELIVERY_DROPZONE_ESCORT,0u,closing->id,closing->touchdown_age)==4);
    unsigned old_epoch=g_mission_epoch, old_calls=g_roster_calls;
    nested_delay=0; g_nested_payload=ResetMissionState;
    clock_state.age+=4.3;
    DrainTheaterSpawnQueue(game,director);
    fprintf(stderr,"NESTED epoch=%u->%u queue=%u stale_requests=%u\n",
            old_epoch,g_mission_epoch,g_spawn_queue.count,g_roster_calls-old_calls);
    CHECK(!g_nested_payload && old_epoch!=g_mission_epoch);
    CHECK(!g_spawn_queue.count && g_roster_calls==old_calls);
    g_test_ship_meta = TestDefaultShipMeta;
    g_test_mount_table = TestDefaultMountTable;
    memset(&g_owned_alias, 0, sizeof g_owned_alias);
    ownership_test_api = saved_own_api;
    hf = saved;
    ResetMissionState();
}

/* -------------------------------------------------------------------------------------------------
 * 4. SEAF Pelican Safety: ChaosHookPassengerSeatAttach Early Pass-Through on Non-Chaos Transports
 * ------------------------------------------------------------------------------------------------- */
static void TestSeafPelicanPassengerHookPassthrough53(void)
{
    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT, 10u);
    ResetMockCountersAndModState();

    const uint64_t pelican_hashes[2] = {
        0x3EC790806D0B0540ULL, /* SEAF squad Pelican dropoff */
        0xA56F9F7E8CD25D04ULL  /* Extraction / vehicle Pelican */
    };

    void (*saved_orig)(void*, uint32_t) = g_orig_passenger_attach;
    g_orig_passenger_attach = MockOrigPassengerAttach53;

    for (int p = 0; p < 2; ++p) {
        uint32_t slot = 0u;
        uint32_t active = 1u;
        memcpy(g_pass_comp_mem + 0x10u, &active, 4u);
        g_pass_descs_storage[slot].resource = pelican_hashes[p];
        g_pass_descs_storage[slot].entity = 9100u + (uint32_t)p;
        g_pass_desc_ptrs[slot] = &g_pass_descs_storage[slot];

        uint8_t* cargo = g_pass_cargo_mem + (size_t)slot * CHAOS_CARGO_STRIDE;
        uint8_t* seats = g_pass_seats_mem + (size_t)slot * CHAOS_SEATS_STRIDE;
        memset(cargo, 0xA5, CHAOS_CARGO_STRIDE);
        memset(seats, 0x5A, CHAOS_SEATS_STRIDE);
        /* Seed cf=1 (SEAF friendly faction), cc=6, seat_count=6, and distinct seat indices so any mutation is caught! */
        uint32_t cf = 1u, cc = 6u, sc = 6u;
        memcpy(cargo + 0x00u, &cf, 4u);
        memcpy(cargo + 0x04u, &cc, 4u);
        memcpy(seats + 0x3CCu, &sc, 4u);
        for (uint32_t i = 0u; i < 6u; ++i) {
            uint32_t cargo_val = 10u + i;
            uint32_t seat_val  = 90u + i;
            memcpy(cargo + 0x08u + (size_t)i * 4u, &cargo_val, 4u);
            memcpy(seats + 0x80u + (size_t)i * 4u, &seat_val, 4u);
        }
        uint8_t cargo_before[CHAOS_CARGO_STRIDE];
        uint8_t seats_before[CHAOS_SEATS_STRIDE];
        memcpy(cargo_before, cargo, CHAOS_CARGO_STRIDE);
        memcpy(seats_before, seats, CHAOS_SEATS_STRIDE);

        g_orig_attach53_calls = 0u;
        g_orig_attach53_comp = NULL;
        g_orig_attach53_slot = 0xFFFFFFFFu;
        ChaosHookPassengerSeatAttach(g_pass_comp_mem, slot);

        CHECK(g_orig_attach53_calls == 1u);
        CHECK(g_orig_attach53_comp == g_pass_comp_mem && g_orig_attach53_slot == slot);
        CHECK(memcmp(cargo, cargo_before, CHAOS_CARGO_STRIDE) == 0);
        CHECK(memcmp(seats, seats_before, CHAOS_SEATS_STRIDE) == 0);
    }

    /* Also confirm foreign CIS Dropship STILL repairs zeroed cargo.faction=0->3 and invalid 0xFFFFFFFF seat rows! */
    uint32_t bug_mask = CHAOS_NATIVE_BUGS_BIT;
    memcpy(g_director_mem + 0x518BCu, &bug_mask, 4u);
    g_pass_descs_storage[0].resource = CHAOS_ENTITY_DROPSHIP;
    uint8_t* cargo = g_pass_cargo_mem;
    uint8_t* seats = g_pass_seats_mem;
    uint32_t cf0 = 0u, cc4 = 4u, sc4 = 4u;
    memcpy(cargo + 0x00u, &cf0, 4u);
    memcpy(cargo + 0x04u, &cc4, 4u);
    memcpy(seats + 0x3CCu, &sc4, 4u);
    for (uint32_t i = 0u; i < 4u; ++i) {
        uint32_t r = i, stale = 0xFFFFFFFFu;
        memcpy(cargo + 0x08u + (size_t)i * 4u, &r, 4u);
        memcpy(seats + 0x80u + (size_t)i * 4u, &stale, 4u);
    }
    ChaosHookPassengerSeatAttach(g_pass_comp_mem, 0u);
    uint32_t synced_cf = 0u, synced_sc = 0u, synced_s0 = 0xFFFFFFFFu;
    memcpy(&synced_cf, cargo + 0x00u, 4u);
    memcpy(&synced_sc, seats + 0x3CCu, 4u);
    memcpy(&synced_s0, seats + 0x80u, 4u);
    CHECK(synced_cf == 3u && synced_sc == 4u && synced_s0 == 0u);

    g_orig_passenger_attach = saved_orig;
}

/* -------------------------------------------------------------------------------------------------
 * 5. Large-Map Physical Sources, Outpost Apron, Flat-Map Hold & Telemetry
 * ------------------------------------------------------------------------------------------------- */
/* Extra native Bot transports in solo D12 coincided with repeated landing
 * failures. Exercise the real producer with an idle flight budget. */
static const uint8_t* (*variety_lookup)(uint64_t);
static unsigned variety_fault, variety_calls;
static const uint8_t* VarietyBoundaryLookup(uint64_t hash)
{
    const uint8_t* answer=variety_lookup(hash);
    if (++variety_calls==1u) {
        if (variety_fault==1) ++g_mission_epoch;
        if (variety_fault==2) g_phase=PHASE_ENDED;
    }
    return answer;
}

static void TestD12VarietyBoundary(void)
{
    const HfApi* saved=hf;
    const uintptr_t game=(uintptr_t)g_arena_game, director=(uintptr_t)g_director_mem;
    float players[1][3]={{100,200,10}};
    unsigned stale=0, missed=0, healthy=0;
    for (int i=0; i<6; ++i) {
        hf=saved;
        D12Setup38(0);
        g_native_faction=CHAOS_BOTS;
        g_host_opts.loaded_from_file=1;
        g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
        g_host_opts.theater_preset=CD_THEATER_CLONE_WARS;
        landed=1;
        clock_state.age=400;
        g_last_chaos_transport_age=g_last_faction_transport_age[CHAOS_BOTS]=-1000;
        g_last_faction_diegetic_age[CHAOS_BOTS]=-1000;
        SeedEntityWithTransform53(3u,6101u,0x4FB8EB356AC8553EULL,240,200,10);
        g_em_snap.valid=0;
        Ratio41View(65,16,16);
        ChaosRefreshEmSnapshot(game,clock_state.age);
        const unsigned target=i>=3?7:0;
        const uint16_t queued=(uint16_t)(0xFFFu^(1u<<target));
        g_d12_seen_native_mask=0;
        g_d12_variety_queued_mask=queued;
        g_d12_variety_total=11;
        g_d12_variety_next_age=399.0;
        const LONG phase=g_phase;
        const uint32_t epoch=g_mission_epoch;
        const unsigned ships=g_transport_calls, calls=g_roster_calls;
        variety_lookup=g_mock.lookup_entity_pkgs;
        variety_fault=(unsigned)i%3;
        variety_calls=0;
        g_mock.lookup_entity_pkgs=VarietyBoundaryLookup;
        ServiceD12NativeVarietyPlatoon(game,director,CHAOS_BOTS,12,players,1);
        g_mock.lookup_entity_pkgs=variety_lookup;
        if (!variety_calls) ++missed;
        if (variety_fault) {
            if (variety_calls!=1 || g_d12_variety_total!=11 ||
                g_d12_variety_queued_mask!=queued || g_d12_variety_next_age!=399 ||
                g_spawn_queue.count || g_roster_calls!=calls || g_transport_calls!=ships) ++stale;
        } else if (g_d12_variety_total==12 && g_spawn_queue.count==1 &&
                   g_d12_variety_queued_mask==0xFFFu && g_d12_variety_next_age==435) ++healthy;
        printf("VARIETY_GUARD row=%u fault=%u lookups=%u submitted=%u total=%u cooldown=%.1f\n",
               target,variety_fault,variety_calls,g_spawn_queue.count,
               (unsigned)g_d12_variety_total,g_d12_variety_next_age);
        g_phase=phase;g_mission_epoch=epoch;
        hf=saved;memset(&g_owned_alias,0,sizeof g_owned_alias);ResetMissionState();
    }
    printf("VARIETY_GUARD stale=%u missed=%u healthy=%u\n",stale,missed,healthy);
    CHECK(!stale && !missed && healthy==2);
}

static void TestSoloBotOutpost78(void)
{
    TestD12VarietyBoundary();
    const HfApi* saved = hf;
    uintptr_t game = (uintptr_t)g_arena_game, director = (uintptr_t)g_director_mem;
    float players[1][3] = {{100,200,10}}, anchor[3] = {240,200,10};
    CHECK(ChaosHoldNativeBotTransport(CHAOS_BOTS,CHAOS_BOTS,1,1));
    CHECK(!ChaosHoldNativeBotTransport(CHAOS_BOTS,CHAOS_BOTS,0,1));
    CHECK(!ChaosHoldNativeBotTransport(CHAOS_BOTS,CHAOS_BOTS,1,0));
    CHECK(!ChaosHoldNativeBotTransport(CHAOS_BOTS,CHAOS_SQUIDS,1,1));
    CHECK(!ChaosHoldNativeBotTransport(CHAOS_BUGS,CHAOS_BOTS,1,1));
    for (int scenario = 0; scenario < 5; ++scenario) {
        const int source = scenario == 1 || scenario == 2 || scenario == 3;
        const int variety = scenario == 3, timer = scenario == 4;
        int rows[5] = {0,1,2,3,4};
        D12Setup38(0);
        g_native_faction = CHAOS_BOTS;
        g_host_opts.loaded_from_file = 1;
        g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
        g_host_opts.theater_preset = CD_THEATER_CLONE_WARS;
        clock_state.age = 400.0;
        g_last_chaos_transport_age = g_last_faction_transport_age[CHAOS_BOTS] = -1000.0;
        g_last_faction_diegetic_age[CHAOS_BOTS] = -1000.0;
        if (source) SeedEntityWithTransform53(3u,6101u,0x4FB8EB356AC8553EULL,240,200,10);
        g_em_snap.valid = 0;
        Ratio41View(65,16,16);
        CHECK(D12OwnedScope(game) && ChaosCloneWarsD12Active());
        unsigned ships = g_transport_calls, before = g_roster_calls;
        int queued = ChaosDispatchDiegeticPlatoonCore(game,director,CHAOS_BOTS,12,5,
            variety ? rows : NULL,(uint8_t)variety,players,NULL,1,
            variety ? NULL : anchor,variety ? NULL : players[0],variety,timer);
        fprintf(stderr,"SOLO-BOT78 factory=%d submitted=%d ships=%u queued=%u debt=%u\n",
            source,queued,g_transport_calls-ships,g_spawn_queue.count,g_d12_cargo_troops[CHAOS_BOTS]);
        CHECK(g_transport_calls == ships);
        CHECK(!g_d12_cargo_calls[CHAOS_BOTS] && !g_d12_cargo_troops[CHAOS_BOTS]);
        CHECK(queued == 5*source && g_spawn_queue.count == (unsigned)queued);
        if (source) {
            for (unsigned i=0; i<g_spawn_queue.count; ++i) {
                ChaosSpawnJob* j=&g_spawn_queue.jobs[(g_spawn_queue.head+i)%UK_SPAWN_QUEUE_CAP];
                CHECK(j->delivery_kind == CHAOS_DELIVERY_OUTPOST && j->outpost_eid == 6101u);
            }
            if (scenario == 1) g_mock_dead_entities[g_mock_dead_count++]=6101u;
            for(int i=0;i<8;i++){clock_state.age+=1.5;DrainTheaterSpawnQueue(game,director);}
            CHECK(!g_spawn_queue.count);
            CHECK(g_roster_calls == before + (scenario == 1 ? 0u : 5u));
            g_mock_dead_count=0;
        }
    }
    hf = saved;
}

static void TestSoloBotOutpostCache(void)
{
    const HfApi* saved = hf;
    uintptr_t game = (uintptr_t)g_arena_game, director = (uintptr_t)g_director_mem;
    float players[1][3] = {{100,200,10}}, anchor[3] = {240,200,10};
    int rows[5] = {0,1,2,3,4};
    uint64_t table[64] = {0};
    for (int c=0; c<=11; ++c) {
        D12Setup38(0);
        g_native_faction = CHAOS_BOTS;
        g_host_opts.loaded_from_file = 1;
        g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
        g_host_opts.theater_preset = CD_THEATER_CLONE_WARS;
        if (c==10) g_host_opts.loaded_from_file=0;
        if (c==11) {
            g_host_opts.chaos_intensity=CD_CHAOS_ULTRAKILL;
            g_host_opts.theater_preset=CD_THEATER_LEVEL12_ULTRAKILL;
        }
        clock_state.age = 400.0;
        g_last_faction_diegetic_age[CHAOS_BOTS] = -1000.0;
        SeedEntityWithTransform53(3u,6101u,0x4FB8EB356AC8553EULL,240,200,10);
        g_em_snap.valid = 0;
        Ratio41View(60,16,16);
        g_test_enemy_cache64 = c==6 ? NULL : table;
        ChaosEnemyCache64ClearInflight();
        for (unsigned i=0;i<44u;++i) table[i]=0x10000u+i;
        if (c==1 || c==3 || c==4 || c==5) table[43]=0;
        if (c==2) table[0]=g_owned_alias.resources[0];
        if (c==3 || c==4) ChaosEnemyCache64RecordInflight(g_owned_alias.resources[0],clock_state.age);
        if (c==4) clock_state.age+=CHAOS_ENEMY_CACHE64_INFLIGHT_TTL_S;
        if (c==5) ChaosEnemyCache64RecordInflight(0x12345u,clock_state.age);
        const int timer=c==7, target=c==8, variety=c==9;
        g_prng_state = 21000u;
        unsigned before=g_roster_calls, blocked=g_enemy_cache64.owned_refusals, ships=g_transport_calls;
        int queued=ChaosDispatchDiegeticPlatoonCore(game,director,CHAOS_BOTS,12,variety?5:12,
            variety?rows:NULL,(uint8_t)variety,players,NULL,1,target?anchor:NULL,
            target?players[0]:NULL,!target,timer);
        CHECK(g_spawn_queue.count==(unsigned)queued && g_transport_calls==ships);
        CHECK(!g_tracker.reserved[CHAOS_BOTS] && !g_d12_cargo_calls[CHAOS_BOTS]);
        if (c==1) table[43]=0x1002b;
        for(int i=0;i<12 && g_spawn_queue.count;++i){
            DrainTheaterSpawnQueue(game,director);
            clock_state.age+=1.5;
        }
        fprintf(stderr,"FACTORY-CACHE case=%d queued=%d sent=%u cache=%u remaining=%u\n",
                c,queued,g_roster_calls-before,g_enemy_cache64.owned_refusals-blocked,g_spawn_queue.count);
        CHECK(queued==((c==0 || c==5)?0:variety?5:8));
        if (c==0 || c==5) CHECK(g_last_faction_diegetic_age[0]==-1000. && g_roster_calls==before);
        if (c==1) CHECK(g_enemy_cache64.owned_refusals-blocked==8u && g_roster_calls==before);
        if (c==2 || c==3) CHECK(g_roster_calls-before==8u);
    }
    /* The draw and service checks must agree for a frozen snapshot.
     * Confirm mixed and named manifests retain every row and the RNG stream. */
    for (int mode=0; mode<3; ++mode) {
        D12Setup38(0);
        g_native_faction=CHAOS_BOTS;
        clock_state.age=400.;
        g_test_enemy_cache64=table;
        ChaosEnemyCache64ClearInflight();
        for (unsigned i=0;i<44u;++i) table[i]=0x10000u+i;
        if (mode) table[0]=g_owned_alias.resources[3u*(mode==1?7:0)];
        unsigned held=0, mixed=0, named=0;
        for (unsigned i=0;i<1024u;++i) {
            int draw[32], actual[32], count=6+(int)(i%7), warm=0, original=0;
            g_prng_state=21000u+i;
            CHECK(ChaosPickPlatoonRows(CHAOS_BOTS,12,count,draw)==count);
            uint32_t end=g_prng_state;
            for (int j=0;j<count;++j) {
                original |= OriginalVariantKnown(CHAOS_BOTS,(unsigned)draw[j]);
                warm += ChaosEnemyCache64Eval(game,g_owned_alias.resources[3u*draw[j]],1,0,NULL,NULL);
            }
            g_prng_state=21000u+i;
            int booked=ChaosPickBotFactoryRows(count,actual);
            CHECK(g_prng_state==end && memcmp(draw,actual,(size_t)count*sizeof(int))==0);
            CHECK(booked==((original || warm)?count:0));
            held+=!booked; named+=original; mixed+=(warm && warm<count);
        }
        fprintf(stderr,"FACTORY-DRAW mode=%d held=%u mixed=%u named=%u\n",mode,held,mixed,named);
        CHECK(named && (mode==0 ? held>0 : mixed>0));
        if (mode==2) CHECK(!held);
    }
    g_test_enemy_cache64=NULL;
    ChaosEnemyCache64ClearInflight();
    hf = saved;
}

static void TestPhysicalOutpostAndTelemetry53(void)
{
    const HfApi* saved = hf;
    const HfApi* saved_own_api = ownership_test_api;
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 12u);
    ResetMockCountersAndModState();
    FullAliasSetup(CHAOS_BUGS);
    HfApi cap_api = *hf;
    cap_api.log = CaptureLog53;
    hf = &cap_api;
    ownership_test_api = &cap_api;

    uintptr_t game = (uintptr_t)g_arena_game;
    uintptr_t director = (uintptr_t)g_director_mem;
    role = HF_SESSION_HOST;
    game_state = HF_STATE_MISSION;
    landed = 1u;
    CHECK(ProveChaosRuntime() == 1);

    alias_level[CD_LG_DIFFICULTY_OFF] = 12;
    ChaosSyncLiveDifficultyConfig(game);
    g_ultrakill.live_radius_factor = 780.0f / 1024.0f;
    CHECK(fabsf(ChaosCurrentMapScale(game) - 2.0f) < 0.01f);

    float players[2][3] = {
        {100.0f, 200.0f, 10.0f},
        { 90.0f, 210.0f, 10.0f}
    };
    uint32_t avatars[2] = {101u, 102u};
    SeedEntityWithTransform53(0u, 101u, 0x1122ULL, 100.0f, 200.0f, 10.0f);
    g_em_snap.valid = 0;
    ChaosRefreshEmSnapshot(game, 600.0);

    float cand_mid[3] = {250.0f, 200.0f, 10.0f};
    float cand_horizon[3] = {595.0f, 200.0f, 10.0f};
    uintptr_t em = 0u;
    CHECK(ReadPtr(game + CHAOS_ENCOUNTER_RVA, &em));
    uint32_t busy_q = 8u;
    memcpy((void*)(em + 0x918u), &busy_q, 4u);
    ChaosSpawnQueueReset(&g_spawn_queue);

    /* 8a) Flat map + no outpost: holds cleanly & keeps marching virtual regiment active (at 150 m < 190 m on 2.0x)! */
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BOTS, 12, 8, cand_mid, players[0], 0) == 0);
    CHECK(g_spawn_queue.count == 0u);
    memset(g_ultrakill.battalions, 0, sizeof g_ultrakill.battalions);
    g_ultrakill.battalions[0].active = 1u;
    g_ultrakill.battalions[0].faction = CHAOS_BOTS;
    g_ultrakill.battalions[0].unit_count = 20u;
    g_ultrakill.battalions[0].ttl = 60.0f;
    g_ultrakill.battalions[0].pos[0] = 250.0f; /* 150 m < 190 m promotion radius on 2.0x map! */
    g_ultrakill.battalions[0].pos[1] = 200.0f;
    g_ultrakill.battalions[0].pos[2] = 10.0f;
    ServiceVirtualBattalions(game, CHAOS_BUGS, 12, players, 1, 0.1f);
    CHECK(g_ultrakill.battalions[0].active == 1u && g_spawn_queue.count == 0u);

    /* 8b) Seed living Automaton Fabricator at (240, 200, 10) [140 m] -> Tier 2 Outpost Apron promotes regiment! */
    uint32_t promo_before = g_ultrakill.promotions_total;
    SeedEntityWithTransform53(3u, 6101u, 0x4FB8EB356AC8553EULL, 240.0f, 200.0f, 10.0f);
    g_em_snap.valid = 0;
    ChaosRefreshEmSnapshot(game, 603.0);
    ServiceVirtualBattalions(game, CHAOS_BUGS, 12, players, 1, 0.1f);
    CHECK(g_ultrakill.promotions_total == promo_before + 8u && g_spawn_queue.count == 8u);
    for(unsigned k=0;k<8;k++){
        ChaosSpawnJob* job=&g_spawn_queue.jobs[(g_spawn_queue.head+k)%UK_SPAWN_QUEUE_CAP];
        CHECK(job->outpost_eid==6101u && job->pos[0]>240 && job->not_before==clock_state.age+1.5*k);
    }
    CHECK(g_ultrakill.battalions[0].active && g_ultrakill.battalions[0].unit_count==12);
    uint32_t outp_before = g_delivery_stats.via_outpost;
    g_recent_frame_dt = 0.016f;
    for(int step=0;step<8;++step){
        DrainTheaterSpawnQueue(game,director);
        CHECK(g_spawn_queue.count==7u-step);
        clock_state.age+=1.5;
    }
    CHECK(g_delivery_stats.via_outpost == outp_before + 8u && g_spawn_queue.count == 0u);

    /* Destroy the factory after admission. No deferred job survives it. */
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BOTS, 12, 8, cand_mid, players[0], 0) == 8);
    unsigned before_destroyed = g_roster_calls;
    g_mock_dead_entities[g_mock_dead_count++] = 6101u;
    for(int step=0;step<8;++step){clock_state.age+=1.5;DrainTheaterSpawnQueue(game,director);}
    CHECK(!g_spawn_queue.count && g_roster_calls == before_destroyed);
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BOTS, 12, 8, cand_mid, players[0], 0) == 0);
    g_mock_dead_count = 0;
    memset(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 3u * UK_EM_DESCRIPTOR_STRIDE, 0, UK_EM_DESCRIPTOR_STRIDE);

    /* 8c) Seed living Squid Warp Gateway (0x7DF314C744F0D935ULL) at (245, 200, 10) -> Tier 2 Outpost Apron! */
    SeedEntityWithTransform53(4u, 6202u, 0x7DF314C744F0D935ULL, 245.0f, 200.0f, 10.0f);
    g_em_snap.valid = 0;
    ChaosRefreshEmSnapshot(game, 604.0);
    CHECK(ChaosDispatchDiegeticPlatoon(game, director, CHAOS_SQUIDS, 12, 8, cand_mid, players[0], 0) == 8);
    for(int step=0;step<8;++step){clock_state.age+=1.5;DrainTheaterSpawnQueue(game,director);}
    CHECK(g_delivery_stats.via_outpost == outp_before + 16u && g_spawn_queue.count == 0u);
    memset(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 4u * UK_EM_DESCRIPTOR_STRIDE, 0, UK_EM_DESCRIPTOR_STRIDE);
    g_em_snap.valid = 0;
    ChaosRefreshEmSnapshot(game, 605.0);

    /* No physical source. Neither distance nor missing remote viewpoints
     * authorize a raw spawn, including an old job already in the queue. */
    unsigned before = g_roster_calls;
    for (int f = 0; f < 2; ++f) {
        for (int diff = 1; diff <= 12; ++diff) {
            CHECK(!ChaosDispatchDiegeticPlatoonCore(game, director, f, diff, 8, NULL, 0u,
                                                     players, avatars, 2, cand_horizon, players[0], 0, 0));
            CHECK(!ChaosDispatchDiegeticPlatoon(game, director, f, diff, 8, cand_mid, players[0], 0));
            CHECK(!EnqueueTheaterPlatoonEx(f, diff, 8, 0x3Cu, cand_mid, players[0], 1u));
            CHECK(g_spawn_queue.count == 0u);
        }
    }
    for (unsigned kind = 0; kind <= CHAOS_DELIVERY_OCCLUDED_DEFILADE; ++kind) {
        ChaosSpawnJob j = {0};
        j.delivery_kind = (uint8_t)kind;
        memcpy(j.pos, cand_horizon, 12);
        CHECK(ChaosSpawnQueuePush(&g_spawn_queue, &j));
        DrainTheaterSpawnQueue(game, director);
        CHECK(!g_spawn_queue.count && g_roster_calls == before);
    }
    CHECK(g_delivery_stats.blocked_no_source >= 6u);
    CHECK(!g_delivery_stats.visible_bare_ground && !g_delivery_stats.via_occluded_defilade);

    /* A busy transport queue must resume normal deliveries without factories. */
    uint32_t empty = 0;
    memcpy((void*)(em + 0x918u), &empty, 4u);
    for (int side = 0; side < 2; ++side) {
        role = side ? HF_SESSION_HOST : HF_SESSION_SOLO;
        for (int diff = 1; diff <= 11; ++diff) {
            alias_level[CD_LG_DIFFICULTY_OFF] = (uint8_t)diff;
            g_host_opts.active_mode = diff & 1 ? CD_MODE_EMPIRE : CD_MODE_CLONES;
            for (int f = 0; f < 2; ++f) {
                clock_state.age += 25.0;
                unsigned prev = g_transport_calls;
                WriteU32((uintptr_t)g_pass_comp_mem + 0x10u, 0u);
                CHECK(ChaosDispatchDiegeticPlatoonCore(game, director, f, diff, 4, NULL, 0u,
                                                        players, avatars, 2, cand_mid, players[0], 0, 1) == 4);
                CHECK(g_transport_calls == prev + 1 && g_drop_zones[0].ship_bound);
                CHECK(!g_delivery_stats.visible_bare_ground);
                ServiceChaosDropZones(game, 1);
                g_pending.active = 0;
            }
        }
    }
    alias_level[CD_LG_DIFFICULTY_OFF] = 12u;
    /* 9) Telemetry proof: CHAOS_SPAWN_SUMMARY & CHAOS_THEATER_TELEMETRY log all 6 diegetic counters with visible_bare_ground=0! */
    g_log53_spawn_summary_diegetic = 0u;
    g_log53_theater_telemetry_diegetic = 0u;
    g_spawn_log_agg.window_total = 1u;
    FlushChaosSpawnSummary("diegetic53_proof");
    uint8_t* live_ctx = (uint8_t*)calloc(1, 0xAF000u);
    uint8_t* live_lg  = (uint8_t*)calloc(1, 0x3000u);
    memcpy(g_arena_game + UK_CONTEXT_RVA, &live_ctx, 8u);
    memcpy(live_ctx + UK_CONTEXT_LG_OFF, &live_lg, 8u);
    live_lg[CD_LG_DIFFICULTY_OFF] = 12u;
    g_ultrakill.telemetry_accum_s = 16.0f;
    ServiceUltrakillTheater(game, director, CHAOS_BUGS, 12, players, 1, 0.1f);
    CHECK(g_log53_spawn_summary_diegetic >= 1u);
    CHECK(g_log53_theater_telemetry_diegetic >= 1u);
    CHECK(g_delivery_stats.visible_bare_ground == 0u);

    memset(g_arena_game + UK_CONTEXT_RVA, 0, 8u);
    free(live_lg);
    free(live_ctx);
    uint32_t q_zero = 0u;
    memcpy((void*)(em + 0x918u), &q_zero, 4u);
    memset(&g_owned_alias, 0, sizeof g_owned_alias);
    ownership_test_api = saved_own_api;
    hf = saved;
    ResetMissionState();
}

/* Automatic solo D12 Bot-world pressure. Keep explicit/dry orders and other
 * modes separate. Anchor projection can invalidate a provisional fit. */
enum FitCase {
    FIT_AUTO, FIT_ORDER, FIT_TIMER, FIT_VARIETY, FIT_PAIR, FIT_WORLD, FIT_BOT, FIT_PRESET,
    FIT_BLOCKED, FIT_TRACKER, FIT_QUOTA, FIT_COOLDOWN, FIT_MIXED, FIT_STOCK, FIT_QUEUE, FIT_DEBT, FIT_MISSING,
    FIT_RECENT, FIT_EDGE, FIT_RESET, FIT_HEAVY_ONLY,
    FIT_CACHE_NO_SQUID, FIT_CACHE_ALT, FIT_CACHE_ALT53, FIT_CACHE_ALT54, FIT_CACHE_ALT55, FIT_CACHE_LIMIT,
    FIT_FIELD, FIT_REGULAR, FIT_D11, FIT_LOWER,
    FIT_EPOCH, FIT_HOST, FIT_PEER, FIT_ROOM, FIT_RATIO, FIT_BUSY,
    FIT_SHORT, FIT_STALE, FIT_STAGGER, FIT_NOROOM, FIT_RECOVER, FIT_LOST, FIT_CACHE, FIT_LATE, FIT_LATE_STOCK, FIT_LATE_EPOCH, FIT_BOUND,
    FIT_FINAL_ROOM, FIT_FINAL_RATIO, FIT_FINAL_TIME, FIT_FINAL_ROLE, FIT_FINAL_SERVICE, FIT_FINAL_EPOCH,
    FIT_FINAL_STAGGER, FIT_FINAL_QUEUE, FIT_FINAL_RECOVER, FIT_FINAL_QUOTA, FIT_FINAL_GRACE
};
static int fit_change;
static unsigned fit_lookups;
static const uint8_t* FitMountTable(uint64_t unit)
{
    ++fit_lookups;
    if (fit_change==FIT_LOST && fit_lookups>6) return NULL;
    if (fit_change==FIT_LATE && fit_lookups>(config.mission_budget==16 ? 16u : 18u)) return NULL;
    if (fit_change==FIT_LATE_EPOCH && fit_lookups==19) ++g_mission_epoch;
    if (fit_lookups==(config.mission_budget==26 ? 19u : 17u)) {
        if (fit_change==FIT_FINAL_ROOM) config.mission_budget=13;
        if (fit_change==FIT_FINAL_RATIO) Ratio41View(80,37,0);
        if (fit_change==FIT_FINAL_GRACE) g_d12_ground_grace.until=clock_state.age+30;
        if (fit_change==FIT_FINAL_TIME) clock_state.age-=1.0;
        if (fit_change==FIT_FINAL_ROLE) role=HF_SESSION_HOST;
        if (fit_change==FIT_FINAL_SERVICE) g_last_faction_diegetic_age[1]=clock_state.age;
        if (fit_change==FIT_FINAL_EPOCH) ++g_mission_epoch;
        if (fit_change==FIT_FINAL_STAGGER) g_last_chaos_transport_age=clock_state.age;
        if (fit_change==FIT_FINAL_RECOVER) config.mission_budget=20;
        if (fit_change==FIT_FINAL_QUOTA) Ratio41View(80,35,0);
        if (fit_change==FIT_FINAL_QUEUE) {
            uintptr_t em=0;
            CHECK(ReadPtr((uintptr_t)g_arena_game+CHAOS_ENCOUNTER_RVA,&em));
            WriteU32(em+0x918u,6u);
        }
    }
    return MockMountTable53(unit);
}
static float* ChangeFitAnchor(void* em, float out[3], const float in[3], int radius)
{
    if (fit_change==FIT_EPOCH) ++g_mission_epoch;
    if (fit_change==FIT_HOST) role=HF_SESSION_HOST;
    if (fit_change==FIT_PEER) g_coop_seen_in_mission=1;
    if (fit_change==FIT_ROOM) config.mission_budget=19;
    if (fit_change==FIT_SHORT) config.mission_budget=13;
    if (fit_change==FIT_RECOVER) config.mission_budget=20;
    if (fit_change==FIT_STALE) g_last_faction_diegetic_age[CHAOS_SQUIDS]=clock_state.age;
    if (fit_change==FIT_STAGGER) g_last_chaos_transport_age=clock_state.age;
    if (fit_change==FIT_NOROOM) Ratio41View(80,37,0);
    if (fit_change==FIT_RATIO) Ratio41View(80,35,0);
    if (fit_change==FIT_BUSY) WriteU32((uintptr_t)em+0x918u,6u);
    return MockProjectAnchor(em,out,in,radius);
}

static void CheckExactWarpCargo(void* em, uint32_t eid, const uint32_t* roles, uint32_t count,
                                const float pos[3], float spacing, const float drop[3],
                                const float target[3], uint64_t ship)
{
    CHECK(count==4 && g_tls_transport_init.curated_count==4);
    for (unsigned i=0;i<4;++i)
        CHECK(g_tls_transport_init.curated_ridx[i]==kCuratedRows[CHAOS_SQUIDS][0]);
    MockSpawnTransport(em,eid,roles,count,pos,spacing,drop,target,ship);
}

static int TestSingleWarpFit(int tech)
{
    const CdActiveMode prior_mode=g_detected_mods_mode;
    const HfApi* saved=hf;
    static const struct { int kind, room, count, ships, mounted, queued, entitlement; } cases[]={
        {FIT_RECENT,19,12,0,0,0}, {FIT_AUTO,20,6,1,6,0}, {FIT_AUTO,20,4,1,4,0},
        {FIT_AUTO,32,10,0,0,0}, {FIT_AUTO,32,11,0,0,0}, {FIT_AUTO,40,12,2,12,0},
        {FIT_AUTO,50,18,2,12,0}, {FIT_ORDER,32,12}, {FIT_TIMER,32,12}, {FIT_PAIR,32,12},
        {FIT_VARIETY,32,12,1,4,2},
        {FIT_WORLD,32,12}, {FIT_BOT,32,12}, {FIT_PRESET,32,12}, {FIT_BLOCKED,32,12},
        {FIT_TRACKER,32,12}, {FIT_QUOTA,32,12}, {FIT_COOLDOWN,32,12}, {FIT_MIXED,32,12,1,6,0},
        {FIT_QUEUE,32,12}, {FIT_DEBT,32,12}, {FIT_MISSING,32,12}, {FIT_BUSY,32,12},
        {FIT_EPOCH,32,12}, {FIT_HOST,32,12}, {FIT_PEER,32,12}, {FIT_ROOM,32,12},
        {FIT_RATIO,32,12}, {FIT_STOCK,32,12,1,6,0}, {FIT_AUTO,32,12,1,6,0}, {FIT_AUTO,20,12,1,6,0},
        {FIT_AUTO,39,18,1,6,0},
        {FIT_AUTO,13,12}, {FIT_AUTO,14,12,1,4}, {FIT_AUTO,19,18,1,4}, {FIT_AUTO,16,11},
        {FIT_MIXED,16,12,1,4}, {FIT_STOCK,16,12,1,4}, {FIT_EDGE,16,12,1,4}, {FIT_RESET,16,12},
        {FIT_ORDER,16,12}, {FIT_TIMER,16,12}, {FIT_PAIR,16,12}, {FIT_WORLD,16,12}, {FIT_PRESET,16,12},
        {FIT_HEAVY_ONLY,16,12}, {FIT_BLOCKED,16,12}, {FIT_COOLDOWN,16,12}, {FIT_MISSING,16,12},
        {FIT_EPOCH,16,12}, {FIT_HOST,16,12}, {FIT_PEER,16,12}, {FIT_SHORT,16,12}, {FIT_BUSY,16,12},
        {FIT_LATE,32,12}, {FIT_LATE_STOCK,32,12,0,0,8}, {FIT_LATE_EPOCH,32,12},
        {FIT_LATE,16,12,0,0,8},
        {FIT_LOST,32,12}, {FIT_RECOVER,16,12}, {FIT_LOST,16,12}, {FIT_CACHE,16,12},
        {FIT_NOROOM,16,12}, {FIT_STALE,16,12}, {FIT_STAGGER,16,12},
        /* A 12..18-seat surge truncated by ratio is still a fresh two-hull
         * request. Never resize a literal ten/eleven or an explicit order. */
        {FIT_AUTO,27,12,1,6,0,10}, {FIT_AUTO,26,18,1,6,0,11},
        {FIT_AUTO,16,12,1,4,0,10}, {FIT_AUTO,14,18,1,4,0,11},
        {FIT_MIXED,20,12,1,6,0,10}, {FIT_MIXED,19,12,1,4,0,11},
        {FIT_AUTO,34,12,2,10,0,10}, {FIT_AUTO,37,12,2,11,0,11},
        {FIT_AUTO,13,12,0,0,0,10}, {FIT_RECENT,16,12,0,0,0,11},
        {FIT_ORDER,26,12,0,0,0,10}, {FIT_PAIR,26,12,0,0,0,11},
        {FIT_TIMER,26,12,0,0,0,10}, {FIT_EPOCH,26,12,0,0,0,11},
        {FIT_BUSY,26,12,0,0,0,10}, {FIT_RATIO,26,12,0,0,0,11},
        {FIT_HOST,26,12,0,0,0,10}, {FIT_PEER,26,12,0,0,0,11},
        {FIT_LATE,26,12,0,0,8,10}, {FIT_SHORT,16,12,0,0,0,11},
        {FIT_LATE_STOCK,16,12,0,0,8,11}, {FIT_BOUND,26,12,0,0,4,10},
        /* A fresh surge clipped to 6..9 has room for exactly one dry four.
         * Keep direct small orders and previously legal sources unchanged. */
        {FIT_AUTO,14,12,1,4,0,6}, {FIT_AUTO,15,14,1,4,0,7},
        {FIT_AUTO,18,17,1,4,0,8}, {FIT_AUTO,19,18,1,4,0,9},
        {FIT_MIXED,16,12,1,4,0,7}, {FIT_EDGE,16,12,1,4,0,8},
        {FIT_AUTO,20,12,1,6,0,6}, {FIT_AUTO,13,12,0,0,0,7},
        {FIT_AUTO,16,6}, {FIT_AUTO,16,9}, {FIT_AUTO,16,19,0,0,0,8},
        {FIT_RECENT,16,12,0,0,0,6}, {FIT_RESET,16,12,0,0,0,6},
        {FIT_ORDER,16,12,0,0,0,7}, {FIT_TIMER,16,12,0,0,0,7},
        {FIT_PAIR,16,12,0,0,0,7}, {FIT_COOLDOWN,16,12,0,0,0,7},
        {FIT_LATE,16,12,0,0,8,8}, {FIT_BOUND,16,12,0,0,4,9},
        {FIT_HOST,16,12,0,0,0,6}, {FIT_PEER,16,12,0,0,0,7},
        {FIT_SHORT,16,12,0,0,0,8}, {FIT_RECOVER,16,12,0,0,0,9},
        {FIT_BUSY,16,12,0,0,0,7}, {FIT_STAGGER,16,12,0,0,0,6},
        {FIT_EPOCH,16,12,0,0,0,7}, {FIT_STALE,16,12,0,0,0,8},
        {FIT_NOROOM,16,12,0,0,0,9}, {FIT_CACHE,16,12,0,0,0,6},
        {FIT_FINAL_ROOM,16,12,0,0,0,7}, {FIT_FINAL_RATIO,16,12,0,0,0,7},
        {FIT_FINAL_TIME,16,12,0,0,0,7}, {FIT_FINAL_ROLE,16,12,0,0,0,7},
        {FIT_FINAL_SERVICE,16,12,0,0,0,7}, {FIT_FINAL_EPOCH,16,12,0,0,0,7},
        /* Recheck earlier four- and six-seat fits at final mount as well. */
        {FIT_FINAL_ROOM,16,12}, {FIT_FINAL_RATIO,16,12},
        {FIT_FINAL_TIME,16,12}, {FIT_FINAL_SERVICE,16,12},
        {FIT_FINAL_ROOM,26,12}, {FIT_FINAL_RATIO,26,12}, {FIT_FINAL_TIME,26,12},
        {FIT_FINAL_STAGGER,16,12,0,0,0,8}, {FIT_FINAL_QUEUE,16,12,0,0,0,7},
        {FIT_FINAL_RECOVER,16,12,0,0,0,8}, {FIT_FINAL_QUOTA,16,12,0,0,0,7},
        {FIT_FINAL_GRACE,16,12,0,0,0,7},
        {FIT_FIELD,30,12,1,6}, {FIT_FIELD,14,12,1,4},
        {FIT_CACHE_NO_SQUID,14,12,1,4},
        {FIT_CACHE_ALT,14,12,1,4}, {FIT_CACHE_ALT53,14,12,1,4}, {FIT_CACHE_ALT54,14,12,1,4}, {FIT_CACHE_ALT55,14,12,1,4},
        {FIT_CACHE_LIMIT,14,12},
        {FIT_REGULAR,30,12}, {FIT_D11,30,12}, {FIT_LOWER,30,12}
    };
    int mismatches=0;
    uint32_t single_draw=0, dry_draw=0;
    for (unsigned i=0; i<sizeof cases/sizeof cases[0]; ++i) {
        D12Setup38(80);
        uintptr_t game=(uintptr_t)g_arena_game, director=(uintptr_t)g_director_mem;
        int k=cases[i].kind, f=k==FIT_BOT ? CHAOS_BOTS : CHAOS_SQUIDS;
        if (tech==12 && k>=FIT_REGULAR && k<=FIT_LOWER) { hf=saved; continue; }
        if (tech==11) g_detected_mods_mode=k==FIT_REGULAR ? CD_MODE_REGULAR : CD_MODE_CLONES;
        g_native_faction=k==FIT_WORLD ? CHAOS_BUGS : k==FIT_BOT ? CHAOS_SQUIDS : CHAOS_BOTS;
        SeedFairTiePrimaryDescriptors(g_native_faction,80);
        WriteU32(director+0x518BCu,ChaosDirectorMaskFromFaction(g_native_faction));
        WriteU64(director+0x660u,game+FactionRosterRva(g_native_faction));
        g_em_snap.valid=0;
        g_host_opts.loaded_from_file=1;
        g_host_opts.chaos_intensity=k==FIT_PRESET ? CD_CHAOS_ULTRAKILL : CD_CHAOS_CLONE_WARS;
        g_host_opts.theater_preset=k==FIT_PRESET ? CD_THEATER_LEVEL12_ULTRAKILL : CD_THEATER_CLONE_WARS;
        g_fire_sync_transport_onspawn=1;
        float players[2][3]={{100,200,10},{101,201,10}};
        clock_state.age=60.039;
        if (cases[i].entitlement>=6 && cases[i].entitlement<=9) {
            clock_state.age=131.0;
            CHECK(!ChaosD12GroundGraceActive(game));
        }
        g_last_chaos_transport_age=g_last_faction_transport_age[f]=-1000.0;
        g_last_faction_diegetic_age[f]=-1000.0;
        Ratio41View(g_native_faction==0?80:0,g_native_faction==1?80:0,g_native_faction==2?80:0);
        config.mission_budget=cases[i].room;
        if (k==FIT_FIELD) {
            /* set83nat19 roster pressure. Model the carried aggregate as
             * pending in one other family, not a claim about its split. */
            clock_state.age=cases[i].room==30 ? 30.011 : 31.062;
            config.mission_budget=720;
            g_owned_alias.issued=g_owned_alias.pending[CHAOS_BUGS]=401u;
            g_em_snap.walking_ai_slots=104u;
            const unsigned occupied=CHAOS_DIRECTOR_ROSTER_CAP-CHAOS_DIRECTOR_ROSTER_RESERVE-401u-cases[i].room;
            memset(g_director_mem+CHAOS_DIRECTOR_ROSTER_OFFSET,1,occupied*CHAOS_DIRECTOR_ROSTER_STRIDE);
            CHECK(ChaosDirectorRosterFreeSlots(director)==CHAOS_DIRECTOR_ROSTER_RESERVE+401u+cases[i].room);
        }
        if (k==FIT_BOUND) {
            float lz[3]={210,200,10};
            CHECK(ChaosOpenDropZone(f,5011u,0u,lz,players[0])!=NULL);
        }
        if (k==FIT_RECENT) g_last_faction_diegetic_age[f]=clock_state.age-14.99;
        if (k==FIT_EDGE) g_last_faction_diegetic_age[f]=clock_state.age-15.0;
        if (k==FIT_RESET) g_last_faction_diegetic_age[f]=clock_state.age+1.0;
        if (k==FIT_BLOCKED) g_owned_alias.ambiguous=1;
        if (k==FIT_TRACKER) g_tracker.reserved[0]=-1;
        if (k==FIT_QUOTA) g_owned_alias.death_count=CD_ALIAS_DEATH_LIMIT;
        if (k==FIT_COOLDOWN) g_last_chaos_transport_age=clock_state.age;
        if (k==FIT_DEBT) g_normal_uncertain[0]=65;
        if (k==FIT_MISSING) g_faction_resident[f]=0;
        if (k==FIT_QUEUE) {
            uintptr_t em=0;
            CHECK(ReadPtr(game+CHAOS_ENCOUNTER_RVA,&em));
            WriteU32(em+0x918u,6u);
        }
        if (k>=FIT_EPOCH) g_mock.project_anchor=ChangeFitAnchor;
        fit_change=k;
        /* Full roster seeds 1 and 7 yield mixed and all-mountable draws.
         * The other controls isolate capacity using ordinary light rows. */
        g_prng_state=(k==FIT_STOCK || k==FIT_LATE_STOCK) ? 7u : 1u;
        g_test_ship_meta=MockShipMeta53;
        fit_lookups=0;
        g_test_mount_table=FitMountTable;
        uint64_t table[64]={0};
        /* Seed 31 draws row zero for all four exact seats. A different cached
         * row must neither block an allowed draw nor evade the native limit. */
        if (k>=FIT_CACHE_NO_SQUID && k<=FIT_CACHE_LIMIT) {
            g_mock.spawn_transport=CheckExactWarpCargo;
            g_prng_state=31u;
            ChaosEnemyCache64ClearInflight();
            unsigned occupied=k==FIT_CACHE_LIMIT ? 56u : k>=FIT_CACHE_ALT ? 52u+(unsigned)(k-FIT_CACHE_ALT) : 52u;
            for (unsigned j=0;j<occupied;++j) table[j]=0x10000u+j;
            table[0]=CHAOS_ENTITY_WARPSHIP;
            if (k!=FIT_CACHE_NO_SQUID) table[1]=g_rosters[f][1].entity_hash;
            g_test_enemy_cache64=table;
        }
        if (k==FIT_CACHE || k==FIT_LATE_STOCK) {
            for (unsigned j=0;j<56;++j) table[j]=0x10000u+j;
            table[0]=CHAOS_ENTITY_WARPSHIP;
            g_test_enemy_cache64=table;
        }
        if (k>=FIT_LATE && k<=FIT_LATE_EPOCH) {
            SeedEntityWithTransform53(4u,6202u,0x7DF314C744F0D935ULL,245,200,10);
            g_em_snap.valid=0;
            ChaosRefreshEmSnapshot(game,clock_state.age);
        }
        if (cases[i].entitlement) {
            Ratio41View(80,40-cases[i].entitlement,0);
            CHECK(ChaosPeekD12FactionRoom(game,director,f,cases[i].count)==cases[i].entitlement);
        }
        if (k==FIT_HEAVY_ONLY)
            for (int r=0;r<6;++r) g_rosters[f][r].valid=0;
        if (k!=FIT_STOCK && k!=FIT_MIXED && k!=FIT_HEAVY_ONLY && k<FIT_LATE)
            for (int r=6;r<CHAOS_CURATED_PER_FACTION;++r) g_rosters[f][r].valid=0;
        CdObservedRoom why={0};
        int room=D12MeasuredRoom(game,director,f,&why);
        if (k==FIT_BLOCKED || k==FIT_TRACKER || k==FIT_DEBT)
            CHECK(!room && why.status!=CD_P_COMPLETE);
        else CHECK(room==cases[i].room && why.status==CD_P_COMPLETE);
        unsigned before=g_transport_calls;
        int rows[12]={0};
        if (k==FIT_D11) alias_level[CD_LG_DIFFICULTY_OFF]=11;
        int n=ChaosDispatchDiegeticPlatoonCore(game,director,f,k==FIT_LOWER ? 10 : tech,cases[i].count,
            k==FIT_ORDER?rows:NULL,k==FIT_VARIETY,players,NULL,k==FIT_PAIR?2:1,NULL,NULL,1,k==FIT_TIMER);
        if (g_mock.spawn_transport==CheckExactWarpCargo) g_mock.spawn_transport=MockSpawnTransport;
        g_test_enemy_cache64=NULL;
        unsigned ships=g_transport_calls-before, troops=g_d12_cargo_troops[f];
        printf("warp case=%u kind=%d room=%d valid=%d want=%d n=%d ships=%u mounted=%u jobs=%u held=%d charged=%u rng=%u\n",
               i,k,room,why.status==CD_P_COMPLETE,cases[i].count,n,ships,troops,g_spawn_queue.count,
               g_tracker.reserved[f],g_d12_mission_issued,g_prng_state);
        if (k==FIT_D11) {
            CHECK(!D12OwnedScope(game) && !troops && !g_d12_mission_issued && ships==2 && n==12);
            hf=saved;
            continue;
        }
        if (ships!=cases[i].ships || troops!=cases[i].mounted || g_spawn_queue.count!=cases[i].queued ||
            n!=(k==FIT_VARIETY?0:cases[i].mounted)+cases[i].queued || g_tracker.reserved[f]!=cases[i].mounted ||
            g_d12_mission_issued!=cases[i].mounted || g_d12_cargo_calls[f]!=ships) ++mismatches;
        if (k>=FIT_FINAL_ROOM && fit_lookups<(cases[i].room==26 ? 19u : 17u)) ++mismatches;
        if (k==FIT_AUTO && cases[i].count==6) single_draw=g_prng_state;
        if (k==FIT_AUTO && cases[i].count==4) dry_draw=g_prng_state;
        if (k==FIT_MIXED || (k==FIT_AUTO && ships==1 && cases[i].count>=12))
            mismatches += g_prng_state!=(room<20 ? dry_draw : single_draw);
        if (ships==1) {
            if (k==FIT_MIXED || k==FIT_STOCK)
                CHECK(fit_lookups<=CHAOS_CURATED_PER_FACTION+2u*troops);
            if (cases[i].count>=12 && k!=FIT_VARIETY) {
                CdPressureLane* lane=CdCurrentPressure(CD_P_TRANSPORT,f);
                CHECK(lane && !lane->need_40 && lane->admitted_hulls==1);
                CHECK(lane->issued_hulls==1 && lane->issued_troops==troops);
                if (room<20) {
                    CHECK(lane->calls==1 && lane->other_need==1 && !lane->need_20 && troops==4);
                    CHECK(g_d12_cargo_slot_until[f][0]==clock_state.age+60.0);
                } else CHECK(lane->need_20==1 && troops==6);
            }
            if (cases[i].entitlement) {
                CHECK(g_d12_cargo_slot_until[f][0]==clock_state.age+60.0);
                ChaosExpireD12CargoWindows(clock_state.age+59.99);
                CHECK(g_d12_cargo_calls[f]==1 && g_d12_cargo_troops[f]==troops);
            }
            CHECK(g_last_ship==CHAOS_ENTITY_WARPSHIP && g_pending.squad_size==troops);
            CHECK(g_d12_cargo_slot_troops[f][0]==troops && g_d12_cargo_ratio_seen[f]==troops);
        }
        g_mock.project_anchor=MockProjectAnchor;
        hf=saved;
    }
    g_detected_mods_mode=prior_mode;
    printf("warp %s tech=%d mismatches=%u\n",__func__,tech,(unsigned)mismatches);
    return mismatches;
}

/* Closed visit 2: one old hard hold, quota 22 at takeoff, 16 original
 * escorts, two private rows still usable at touchdown. Isolate the three
 * equally weighted Voteless rows. The log does not identify denied rows. */
enum MarchCase {
    MARCH_NORMAL, MARCH_NEAR, MARCH_FAR, MARCH_RECENT, MARCH_INVALID, MARCH_TIMEOUT,
    MARCH_FALLBACK, MARCH_HOST, MARCH_PEER, MARCH_COOLDOWN, MARCH_STALE,
    MARCH_MOVED, MARCH_QUOTA, MARCH_SATURATED, MARCH_SERVICE, MARCH_MOUNT,
    MARCH_REASSIGNED, MARCH_WORLD, MARCH_REVOKED, MARCH_GRACE
};
static int march_fault, march_triggered;
static const uint8_t* MarchTable(uint64_t unit)
{
    if (fit_lookups==16u && march_fault>=MARCH_STALE) {
        ChaosVirtualBattalion* b=&g_ultrakill.battalions[0];
        ++march_triggered;
        if (march_fault==MARCH_STALE) ++g_mission_epoch;
        if (march_fault==MARCH_MOVED) b->pos[1]+=1;
        if (march_fault==MARCH_QUOTA) Ratio41View(80,37,0);
        if (march_fault==MARCH_SATURATED) g_em_snap.walking_ai_slots+=14;
        if (march_fault==MARCH_SERVICE) g_last_faction_diegetic_age[CHAOS_SQUIDS]=clock_state.age;
        if (march_fault==MARCH_MOUNT) { ++fit_lookups; return NULL; }
        if (march_fault==MARCH_REASSIGNED) b->faction=CHAOS_BUGS;
        if (march_fault==MARCH_WORLD) g_native_faction=CHAOS_BUGS;
        if (march_fault==MARCH_REVOKED) role=HF_SESSION_HOST;
        if (march_fault==MARCH_GRACE) g_d12_ground_grace.until=clock_state.age+1.0;
    }
    return FitMountTable(unit);
}

/* The patrol loop sees about 180 virtual groups in the four-return
 * D12 fixture. Distant marches and allied scenery cannot be promoted. */
static unsigned march_sessions, march_retire;
static void MarchSession(HfMod* m,HfSession* s)
{
    ++march_sessions;
    Session(m,s);
    if (march_sessions==march_retire) {
        ++g_mission_epoch;
        memset(g_ultrakill.battalions,0,sizeof g_ultrakill.battalions);
        ChaosVirtualBattalion* other=&g_ultrakill.battalions[179];
        other->active=1; other->ttl=60.f; other->unit_count=11;
        other->faction=UK_VIRTUAL_FACTION_CLONES;
        g_ultrakill.virtual_regiments_active=1;
        g_ultrakill.virtual_units_total=11;
    }
}

static void TestRemoteMarchWork(void)
{
    const HfApi* saved=hf;
    unsigned failures=0;
    for(int c=0;c<6;++c) {
        D12Setup38(80);
        HfApi api=*hf;
        api.session=MarchSession;
        hf=&api;
        uintptr_t game=(uintptr_t)g_arena_game;
        g_native_faction=CHAOS_BOTS;
        g_host_opts.loaded_from_file=1;
        g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
        g_host_opts.theater_preset=CD_THEATER_CLONE_WARS;
        g_host_opts.virtual_theater_budget=2050;
        g_ultrakill.live_radius_factor=c==3 ? .38f : .92f;
        g_coop_seen_in_mission=0;
        role=c==2 ? HF_SESSION_HOST : HF_SESSION_SOLO;
        float players[1][3]={{100,200,10}};
        clock_state.age=250;
        Ratio41View(80,1,25);
        g_prng_state=7;
        memset(g_ultrakill.battalions,0,sizeof g_ultrakill.battalions);
        for(unsigned i=0;i<180;++i) {
            ChaosVirtualBattalion* b=&g_ultrakill.battalions[i];
            b->active=1; b->unit_count=12; b->ttl=60;
            b->faction=(uint8_t)(c==1 ? UK_VIRTUAL_FACTION_CLONES : i%4u);
            b->pos[0]=c==0 ? 290.f : c==1 ? 200.f : c==3 ? 236.f : 380.f;
            b->pos[1]=200; b->pos[2]=10; b->fire_cooldown=2;
        }
        if(c>=4) {
            ChaosVirtualBattalion* last=&g_ultrakill.battalions[179];
            last->faction=CHAOS_SQUIDS;
            last->pos[0]=289.9f;
            if(c==5) g_d12_ground_grace.until=clock_state.age+1.;
            /* Keep all physical offers unissued. Eligibility must still be
             * tested afresh, including the last slot and the grace period. */
            g_em_snap.free_slots=1u;
        }
        unsigned before=trace_read_calls;
        const unsigned ships=g_transport_calls, actors=g_roster_calls;
        march_sessions=0;
        ServiceVirtualBattalions(game,CHAOS_BOTS,12,players,1,.1f);
        unsigned reads=trace_read_calls-before;
        printf("REMOTE case=%d reads=%u sessions=%u rng=%u count=%u units=%u coop=%d\n",
               c,reads,march_sessions,g_prng_state,g_ultrakill.virtual_regiments_active,
               g_ultrakill.virtual_units_total,g_coop_seen_in_mission);
        CHECK(g_ultrakill.virtual_regiments_active==180 && g_ultrakill.virtual_units_total==2160);
        CHECK(ships==g_transport_calls && actors==g_roster_calls && !g_spawn_queue.count);
        CHECK(g_coop_seen_in_mission==(c==2));
        if(c<4) CHECK(g_prng_state==7);
        for(unsigned i=0;i<180;++i) {
            const ChaosVirtualBattalion* b=&g_ultrakill.battalions[i];
            CHECK(b->active && b->unit_count==12 && b->ttl<60.f && b->fire_cooldown<2.f);
            CHECK(b->vel[1]!=0.f);
        }
        if(c<4 && (reads>100u || march_sessions>20u)) ++failures;
        if(c>=4) CHECK(march_sessions>=4);
        role=HF_SESSION_SOLO;
        memset(&g_owned_alias,0,sizeof g_owned_alias);
        hf=saved;
        ResetMissionState();
    }
    /* A callback can retire this mission before a choice even qualifies.
     * Its replacement's one group and totals must survive untouched. */
    for(int point=1;point<=2;++point) {
        D12Setup38(80);
        HfApi api=*hf;
        api.session=MarchSession;
        hf=&api;
        uintptr_t game=(uintptr_t)g_arena_game;
        role=HF_SESSION_SOLO;
        g_coop_seen_in_mission=0;
        g_native_faction=CHAOS_BOTS;
        g_host_opts.loaded_from_file=1;
        g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
        g_host_opts.theater_preset=CD_THEATER_CLONE_WARS;
        g_ultrakill.live_radius_factor=.92f;
        clock_state.age=250;
        Ratio41View(80,1,25);
        memset(g_ultrakill.battalions,0,sizeof g_ultrakill.battalions);
        ChaosVirtualBattalion* b=&g_ultrakill.battalions[0];
        b->active=1; b->unit_count=12; b->faction=CHAOS_SQUIDS;
        b->pos[0]=215.f; b->pos[1]=200.f; b->pos[2]=10.f;
        b->ttl=10.f; b->fire_cooldown=2.f;
        float players[1][3]={{100,200,10}};
        unsigned before=g_mission_epoch;
        march_sessions=0;
        march_retire=point;
        ServiceVirtualBattalions(game,CHAOS_BOTS,12,players,1,.1f);
        march_retire=0;
        const ChaosVirtualBattalion* other=&g_ultrakill.battalions[179];
        printf("MARCH reset=%d sessions=%u active=%u units=%u other_ttl=%.2f\n",point,
               march_sessions,g_ultrakill.virtual_regiments_active,g_ultrakill.virtual_units_total,other->ttl);
        CHECK(g_mission_epoch!=before);
        if (g_ultrakill.virtual_regiments_active!=1 || g_ultrakill.virtual_units_total!=11 ||
            !other->active || other->ttl!=60.f || other->unit_count!=11 || b->active || g_spawn_queue.count)
            ++failures;
        memset(&g_owned_alias,0,sizeof g_owned_alias);
        hf=saved;
        ResetMissionState();
    }
    CHECK(!failures);
}

/* A marching outer regiment may spend only what its own verified ship
 * carries. The rest stays virtual. Model four returns worth of retained
 * capacity separately from the current decision and its physical quota. */
static int TestCrowdedWarpPromotion(int tech)
{
    const CdActiveMode prior_mode=g_detected_mods_mode;
    const HfApi* saved=hf;
    static const struct { int room, units, deliver, fault; } cases[]={
        {14,12,0,MARCH_NEAR},{14,12,0,MARCH_FAR},{14,12,0,MARCH_RECENT},
        {14,12,0,MARCH_INVALID},{14,12,0,MARCH_TIMEOUT},{14,12,0,MARCH_FALLBACK},
        {14,12,0,MARCH_HOST},{14,12,0,MARCH_PEER},{14,12,0,MARCH_COOLDOWN},
        {14,12,0,MARCH_STALE},{14,12,0,MARCH_MOVED},{14,12,0,MARCH_QUOTA},
        {14,12,0,MARCH_SATURATED},{14,12,0,MARCH_SERVICE},{14,12,0,MARCH_MOUNT},
        {14,12,0,MARCH_REASSIGNED},{14,12,0,MARCH_WORLD},{14,12,0,MARCH_REVOKED},
        {14,12,0,MARCH_GRACE},
        {13,12,0},{14,10,4},{14,12,4},{17,13,4},{18,14,4},{19,11,4},{20,12,6},{23,12,6},{33,10,6},{39,14,6},{23,12,6}
    };
    unsigned mismatches=0;
    for (unsigned i=0;i<sizeof cases/sizeof cases[0];++i) {
        D12Setup38(80);
        uintptr_t game=(uintptr_t)g_arena_game, director=(uintptr_t)g_director_mem;
        g_native_faction=CHAOS_BOTS;
        SeedFairTiePrimaryDescriptors(CHAOS_BOTS,80);
        WriteU32(director+0x518BCu,ChaosDirectorMaskFromFaction(CHAOS_BOTS));
        WriteU64(director+0x660u,game+FactionRosterRva(CHAOS_BOTS));
        g_em_snap.valid=0;
        g_host_opts.loaded_from_file=1;
        g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
        g_host_opts.theater_preset=CD_THEATER_CLONE_WARS;
        g_fire_sync_transport_onspawn=1;
        g_last_foreign_faction=CHAOS_BUGS;
        float players[1][3]={{100,200,10}};
        clock_state.age=250;
        g_last_chaos_transport_age=g_last_faction_transport_age[CHAOS_SQUIDS]=-1000.0;
        g_last_faction_diegetic_age[CHAOS_SQUIDS]=clock_state.age-15;
        g_prng_state=7u;
        g_test_ship_meta=MockShipMeta53;
        g_test_mount_table=FitMountTable;
        fit_change=FIT_AUTO;
        fit_lookups=0;
        Ratio41View(80,1,25);
        g_owned_alias.issued=g_owned_alias.pending[CHAOS_BUGS]=400u;
        g_em_snap.walking_ai_slots=560u-400u-cases[i].room;
        CdObservedRoom why={0};
        CHECK(D12MeasuredRoom(game,director,CHAOS_SQUIDS,&why)==cases[i].room &&
              why.status==CD_P_COMPLETE && why.walking==g_em_snap.walking_ai_slots);
        CHECK(!ChaosD12GroundGraceActive(game) && ChaosNoWarpFallbackCandidate());
        CHECK(ChoosePhysicalTheaterPopulationFaction(game,CHAOS_BOTS,12,20)==CHAOS_SQUIDS);
        memset(g_ultrakill.battalions,0,sizeof g_ultrakill.battalions);
        /* A real offer behind a full group of out-of-range marches must
         * not inherit a decision from another slot or be skipped. */
        const unsigned at=i+1==sizeof cases/sizeof cases[0] ? 179u : 0u;
        for (unsigned j=0;j<at;++j) {
            ChaosVirtualBattalion* other=&g_ultrakill.battalions[j];
            other->active=1; other->unit_count=12; other->ttl=60;
            other->faction=(uint8_t)(j%4u);
            other->pos[0]=400; other->pos[1]=200; other->pos[2]=10;
            other->fire_cooldown=2;
        }
        ChaosVirtualBattalion* b=&g_ultrakill.battalions[at];
        b->active=1;
        b->faction=CHAOS_SQUIDS;
        b->unit_count=(uint8_t)cases[i].units;
        b->pos[0]=215;
        b->pos[1]=200;
        b->pos[2]=10;
        b->ttl=60;
        march_fault=cases[i].fault;
        march_triggered=0;
        g_test_mount_table=MarchTable;
        if (march_fault==MARCH_NEAR) b->pos[0]=184.99f;
        if (march_fault==MARCH_FAR) b->pos[0]=261.0f;
        if (march_fault==MARCH_RECENT) g_last_faction_diegetic_age[CHAOS_SQUIDS]+=.01;
        if (march_fault==MARCH_INVALID) b->ttl=NAN;
        if (march_fault==MARCH_TIMEOUT) b->ttl=.10f;
        if (march_fault==MARCH_FALLBACK) {
            float lz[3]={95,200,10};
            CHECK(ChaosOpenDropZone(CHAOS_SQUIDS,5011u,0u,lz,players[0])!=NULL);
            CHECK(!ChaosNoWarpFallbackCandidate());
        }
        if (march_fault==MARCH_HOST) role=HF_SESSION_HOST;
        if (march_fault==MARCH_PEER) g_coop_seen_in_mission=1;
        if (march_fault==MARCH_COOLDOWN) g_last_chaos_transport_age=clock_state.age;
        const unsigned ships=g_transport_calls, jobs=g_roster_calls;
        const unsigned before=g_ultrakill.promotions_total;
        if (tech==11) g_detected_mods_mode=CD_MODE_EMPIRE;
        ServiceVirtualBattalions(game,CHAOS_BOTS,tech,players,1,.1f);
        const unsigned delivered=g_ultrakill.promotions_total-before;
        const unsigned expected=(unsigned)cases[i].deliver;
        if (march_fault) printf("MARCH fault=%d lookups=%u reached=%d ",march_fault,fit_lookups,march_triggered);
        printf("MARCH room=%d units=%d ships=%u seats=%u left=%u held=%u jobs=%u charged=%u\n",
               cases[i].room,cases[i].units,g_transport_calls-ships,delivered,b->unit_count,
               CdAliasOutstanding(&g_owned_alias),g_spawn_queue.count,g_d12_mission_issued);
        if (march_fault==MARCH_HOST || march_fault==MARCH_PEER) {
            /* Unchanged non-owned route on this fixture. */
            CHECK(g_transport_calls==ships+2 && delivered==12 && !b->active &&
                  g_tracker.reserved[CHAOS_SQUIDS]==10 && g_spawn_queue.count==2 &&
                  !g_d12_mission_issued && !g_d12_cargo_calls[CHAOS_SQUIDS]);
            hf=saved;
            continue;
        }
        if (!march_fault) {
            uint32_t regs=0, units=0;
            for (unsigned j=0;j<UK_MAX_VIRTUAL_BATTALIONS;++j) {
                const ChaosVirtualBattalion* live=&g_ultrakill.battalions[j];
                if (live->active) { ++regs; units+=live->unit_count; }
            }
            CHECK(regs==g_ultrakill.virtual_regiments_active && units==g_ultrakill.virtual_units_total);
        }
        if (delivered!=expected || g_transport_calls!=ships+(expected!=0) ||
            march_triggered!=(march_fault>=MARCH_STALE) ||
            (march_fault==MARCH_TIMEOUT ? (b->active && b->ttl<65.0f) :
             (!b->active || b->unit_count+expected!=(unsigned)cases[i].units)) ||
            g_d12_cargo_calls[CHAOS_SQUIDS]!=(expected!=0) || g_d12_cargo_troops[CHAOS_SQUIDS]!=expected ||
            g_tracker.reserved[CHAOS_SQUIDS]!=(int)expected || g_d12_mission_issued!=expected) ++mismatches;
        CHECK(CdAliasOutstanding(&g_owned_alias)==400 && g_roster_calls==jobs && !g_spawn_queue.count);
        if (expected && delivered) {
            CHECK(g_last_ship==CHAOS_ENTITY_WARPSHIP && g_pending.squad_size==(int)expected &&
                  g_d12_cargo_slot_until[CHAOS_SQUIDS][0]==clock_state.age+60.0);
        }
        hf=saved;
    }
    g_detected_mods_mode=prior_mode;
    printf("warp %s tech=%d mismatches=%u\n",__func__,tech,(unsigned)mismatches);
    return mismatches;
}

static int warp_fault, warp_hits, warp_scope_reads;
static uint64_t* warp_cache;
static void* WarpArrivalRecord(HfMod* mod,HfRef entity,const char* comp,uint32_t layout,uint32_t size)
{
    if (warp_fault==17 && entity==g_owned_alias.resources[1]) warp_scope_reads=1;
    if (entity==g_owned_alias.resources[7]) {
        ++warp_hits;
        if (warp_fault==6) return NULL;
        if (warp_fault==7) warp_cache[1]=0x10001u;
        if (warp_fault==8) ++g_mission_epoch;
        if (warp_fault==9) role=HF_SESSION_HOST;
        if (warp_fault==10) g_test_enemy_cache64=NULL;
        if (warp_fault==11) g_d12_ground_grace.until=clock_state.age+30.0;
        if (warp_fault==12) warp_cache[1]=0;
    }
    return AliasTestRecord(mod,entity,comp,layout,size);
}

static unsigned RetireWarpScope(HfMod* mod)
{
    /* Once row publication finishes, the two state reads in the final
     * D12OwnedScope belong to the lookup. The next is the refresh scope. */
    if (warp_scope_reads && g_owned_alias.rows[1] && ++warp_scope_reads==4)
        reenter_state=1;
    return GameState(mod);
}

static void* ChangeWarpCache(void* dir, const void* row, const float pos[3], uint32_t kind,
                             uint32_t flags, const float target[3], const float* quat,
                             const void* extra, float delay, uint32_t z)
{
    void* result=MockSpawnRosterRow(dir,row,pos,kind,flags,target,quat,extra,delay,z);
    if (warp_fault==13) warp_cache[1]=g_owned_alias.resources[1]; /* original replaces sibling */
    if (warp_fault==14) warp_cache[2]=g_owned_alias.resources[1]; /* both ready */
    if (warp_fault==15) warp_cache[43]=0x1002bu;                 /* full */
    if (warp_fault==16) warp_cache[43]=0;                        /* room */
    return result;
}

static void TestWarpEscortArrival(void)
{
    const HfApi* saved=hf;
    uintptr_t game=(uintptr_t)g_arena_game, director=(uintptr_t)g_director_mem;
    int mismatch=0;
    for (int c=0;c<=17;++c) {
        D12Setup38(80);
        g_native_faction=CHAOS_BOTS;
        SeedFairTiePrimaryDescriptors(CHAOS_BOTS,80);
        WriteU32(director+0x518BCu,ChaosDirectorMaskFromFaction(CHAOS_BOTS));
        WriteU64(director+0x660u,game+FactionRosterRva(CHAOS_BOTS));
        g_em_snap.valid=0;
        g_host_opts.loaded_from_file=1;
        g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
        g_host_opts.theater_preset=CD_THEATER_CLONE_WARS;
        g_fire_sync_transport_onspawn=1;
        g_test_ship_meta=MockShipMeta53;
        g_test_mount_table=MockMountTable53;
        g_d12_cargo_calls[1]=1;
        g_d12_cargo_troops[1]=g_d12_cargo_slot_troops[1][0]=g_d12_cargo_ratio_seen[1]=6;
        g_d12_cargo_slot_until[1][0]=clock_state.age+30;
        g_d12_cargo_ratio_expired[1]=1;
        g_last_chaos_transport_age=g_last_faction_transport_age[1]=-1000.0;
        g_last_faction_diegetic_age[1]=-1000.0;
        float players[1][3]={{100,200,10}}, anchor[3]={220,200,10};
        for (unsigned r=3;r<12;++r) g_rosters[1][r].valid=0;
        Ratio41View(45,0,0);
        g_prng_state=1;
        uint64_t table[64]={0};
        g_test_enemy_cache64=table;
        int rows[24]={0};
        unsigned ships=g_transport_calls;
        /* Keep legacy jobs across a host file reload. New ships cannot queue this many. */
        g_host_opts.loaded_from_file=0;
        CHECK(ChaosDispatchDiegeticPlatoonCore(game,director,1,12,24,c==2?rows:NULL,0,
              players,NULL,1,anchor,players[0],0,c!=3)==10);
        g_host_opts.loaded_from_file=1;
        CHECK(g_transport_calls==ships+1 && g_spawn_queue.count==4 && g_d12_mission_issued==6);
        ChaosSpawnJob* first=&g_spawn_queue.jobs[g_spawn_queue.head];
        ChaosActiveDropZone* dz=ChaosFindDropZone(first->drop_zone_id);
        CHECK(dz && dz->ship_bound && (c==2 || D12OriginalEscort(first,dz)));
        FixtureTransform(dz->ship_eid,dz->lz_pos);
        unsigned ready=0;
        for (unsigned i=0;i<4;++i)
            ready+=g_spawn_queue.jobs[(g_spawn_queue.head+i)%UK_SPAWN_QUEUE_CAP].row_slot==2;
        for (unsigned i=0;i<44;++i) table[i]=0x10000u+i;
        g_rosters[1][4].valid=1;
        table[0]=g_owned_alias.resources[13]; /* valid, different class */
        if (c!=1) table[1]=g_owned_alias.resources[7];
        if (c==4) g_test_enemy_cache64_pin_fail=1;
        if (c==5) {
            g_host_opts.chaos_intensity=CD_CHAOS_ULTRAKILL;
            g_host_opts.theater_preset=CD_THEATER_LEVEL12_ULTRAKILL;
        }
        HfApi local=*hf;
        if (c>=6) {
            /* Force all arrivals to need the cached third alternative. */
            for (unsigned i=0;i<4;++i)
                g_spawn_queue.jobs[(g_spawn_queue.head+i)%UK_SPAWN_QUEUE_CAP].row_slot=0;
            ready=0;
            warp_fault=c;
            warp_cache=table;
            warp_hits=0;
            local.record=WarpArrivalRecord;
            if (c>=13 && c<=16) {
                first->row_slot=2; /* first pop uses the cached sibling */
                ready=1;
                if (c==15) table[43]=0;
                g_mock.spawn_roster_row=ChangeWarpCache;
            }
            if (c==17) {
                table[1]=g_owned_alias.resources[1];
                ready=4;
                warp_scope_reads=0;
                local.game_state=RetireWarpScope;
            }
            hf=&local;
        }
        clock_state.age=dz->touchdown_age+0.01;
        Ratio41View(73,0,31);
        if (c==10 || c==12) g_recent_frame_dt=0.025f;
        uint32_t epoch=g_mission_epoch;
        unsigned journal=g_journal.count, calls=g_roster_calls;
        unsigned refused=g_enemy_cache64.owned_refusals, rng=g_prng_state;
        g_mock_return_roster_entities=1;
        g_mock_roster_emit_sync_callback=1;
        for (int i=0;i<(c>=13?2:c>=8?1:12) && g_spawn_queue.count;++i){
            DrainTheaterSpawnQueue(game,director);
            clock_state.age+=.5;
        }
        unsigned issued=g_roster_calls-calls,blocked=g_enemy_cache64.owned_refusals-refused;
        printf("arrival case=%d ready=%u entered=%u refused=%u remaining=%u charges=%u holds=%u\n",
               c,ready,issued,blocked,g_spawn_queue.count,g_d12_mission_issued,g_d12_cargo_troops[1]);
        if (c==17) {
            mismatch+=g_mission_epoch!=epoch+1 || issued || blocked || g_spawn_queue.count ||
                      g_d12_mission_issued || g_owned_alias.pending[1] || warp_scope_reads<4;
            hf=saved;
            warp_cache=NULL;
            g_test_enemy_cache64=NULL;
            continue;
        }
        unsigned entries=0,ends=0;
        for (unsigned i=journal;i<g_journal.count;++i) {
            const ChaosJournalRow* row=&g_journal.rows[(g_journal.head+i)%CHAOS_JOURNAL_CAP];
            if (row->tag=='Q') {
                if (c>=13 && entries==1) {
                    unsigned expected=c==15 ? 7 : 1;
                    printf("second case=%d alias_index=%u expected=%u\n",c,
                           row->resource==g_owned_alias.resources[1]?1u:
                           row->resource==g_owned_alias.resources[7]?7u:UINT32_MAX,expected);
                    mismatch+=row->resource!=g_owned_alias.resources[expected];
                } else CHECK(row->resource==g_owned_alias.resources[7]);
                CHECK(row->c==dz->ship_eid);
                ++entries;
            }
            if (row->tag=='D' && row->a==END_CACHE) ++ends;
        }
        CHECK(entries==issued && ends==blocked);
        if (c==0) mismatch += issued!=4 || blocked!=0 || ready!=2;
        if (c==1 || c==2 || c==4 || (c>=6 && c<=12)) CHECK(!issued);
        if (c==6) mismatch+=warp_hits!=4;
        if (c==3 || c==5) CHECK(issued==ready);
        if (c>=6) mismatch+=!warp_hits;
        if (c>=13) {
            mismatch+=issued!=2 || blocked || g_spawn_queue.count!=2;
            g_mock.spawn_roster_row=MockSpawnRosterRow;
        } else if (c>=8)
            mismatch+=g_spawn_queue.count!=3 || warp_hits!=1 || blocked!=(unsigned)(c==10 || c==12);
        else CHECK(!g_spawn_queue.count && issued+blocked==4);
        CHECK(rng==g_prng_state);
        role=HF_SESSION_SOLO;
        warp_cache=NULL;
        CHECK(g_transport_calls==ships+1 && g_d12_cargo_calls[1]==2 && g_d12_cargo_troops[1]==12);
        CHECK(g_d12_mission_issued==6+issued);
        g_test_enemy_cache64=NULL;
        g_test_enemy_cache64_pin_fail=0;
        hf=saved;
    }
    CHECK(!mismatch);
}

/* Reproduce a cold 8-seat opening from visit four. The original queue
 * must reach its second burst before the existing refusal policy decides. */
static void TestUnresolvedBugTopUp(void)
{
    const HfApi* saved=hf;
    unsigned failures=0;
    for (int c=0;c<=9;++c) {
        D12Setup38(80);
        uintptr_t game=(uintptr_t)g_arena_game, dir=(uintptr_t)g_director_mem;
        g_native_faction=CHAOS_BOTS;
        g_host_opts.loaded_from_file=1;
        g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
        g_host_opts.theater_preset=CD_THEATER_CLONE_WARS;
        clock_state.age=400.0;
        ServiceChaosBugBreaches(game,1);
        ChaosSpawnQueueReset(&g_spawn_queue);
        g_spawn_queue.head=g_spawn_queue.tail=UK_SPAWN_QUEUE_CAP-5u;
        float a[3]={195,200,10}, b[3]={230,200,10}, players[1][3]={{100,200,10}};
        Ratio41View(80,0,0);
        CHECK(OpenChaosBugBreach(game,12,8,a,players[0],0u)==8);
        ChaosActiveBugBreach* first=&g_bug_breaches[0];
        FixtureTransform(first->portal,first->anchor);
        unsigned calls=g_roster_calls;
        g_mock_return_roster_entities=g_mock_roster_emit_sync_callback=1;
        g_mock_null_roster_remaining=c==1 ? 4 : 5;
        clock_state.age=400.6;
        g_recent_frame_dt=0.024f;
        int attempts=c==4?2:3;
        for (int j=0;j<attempts;++j) {
            Ratio41View(80,0,0);
            DrainTheaterSpawnQueue(game,dir);
        }
        CHECK(first->opening_nulls==(unsigned)attempts && first->issued==first->opening_nulls);
        if (c==2 || c==3) {
            CHECK(OpenChaosBugBreach(game,12,8,b,players[0],0u)==8);
            FixtureTransform(g_bug_breaches[1].portal,b);
        }
        if (c==5) {
            /* Only one remaining current retry. Foreign-epoch jobs cannot
             * justify withholding the next real passenger. */
            for (unsigned j=1;j<g_spawn_queue.count;++j)
                ++g_spawn_queue.jobs[(g_spawn_queue.head+j)%UK_SPAWN_QUEUE_CAP].owner_epoch;
        }
        if (c==6) {
            g_host_opts.chaos_intensity=CD_CHAOS_ULTRAKILL;
            g_host_opts.theater_preset=CD_THEATER_LEVEL12_ULTRAKILL;
        }
        if (c==7) {
            clock_state.age=403.8;
            ServiceChaosBugBreaches(game,0);
            Ratio41View(80,0,0);
            DrainTheaterSpawnQueue(game,dir);
            ++attempts;
            CHECK(first->retry_nulls==1 && first->opening_nulls==4);
        }
        if (c==8) {
            role=HF_SESSION_HOST;
            SeedFairTiePrimaryDescriptors(CHAOS_BOTS,80);
            g_em_snap.valid=0;
        }
        if (c==9) g_native_faction=CHAOS_SQUIDS;
        unsigned before=g_spawn_queue.count, seq=g_breach_sequence;
        ChaosSpawnQueue original=g_spawn_queue;
        Ratio41View(c==9?0:80,c==9?80:0,0);
        int n=ChaosDispatchDiegeticPlatoonCore(game,dir,CHAOS_BUGS,12,c==2?8:4,NULL,0,
            players,NULL,1,c==3?NULL:a,c==3?NULL:players[0],c==3,0);
        int extra=0, after=0;
        if (c==0) {
            clock_state.age=402.7;
            Ratio41View(80,0,0);
            extra=ChaosDispatchDiegeticPlatoonCore(game,dir,CHAOS_BUGS,12,7,NULL,0,
                players,NULL,1,a,players[0],0,0);
        }
        CHECK(seq==g_breach_sequence && g_spawn_queue.count==before+n+extra);
        CHECK(g_roster_calls==calls+attempts && g_owned_alias.pending[2]==(unsigned)attempts);
        for (unsigned j=0;j<before;++j) {
            const ChaosSpawnJob* job=&g_spawn_queue.jobs[(g_spawn_queue.head+j)%UK_SPAWN_QUEUE_CAP];
            CHECK(!memcmp(job,&original.jobs[(original.head+j)%UK_SPAWN_QUEUE_CAP],sizeof *job));
        }
        unsigned added=first->requested-8, other=g_bug_breaches[1].requested;
        failures+=added!=(unsigned)(c>=4 && c!=7?4:0) || other!=(unsigned)(c==2?8:c==3?12:0);
        if (c<=1) {
            clock_state.age=403.8;
            ServiceChaosBugBreaches(game,0);
            for (unsigned j=0;j<2;++j) {
                Ratio41View(80,0,(int)CdAliasKnown(&g_owned_alias,2));
                DrainTheaterSpawnQueue(game,dir);
            }
            CHECK(first->issued==5 && g_roster_calls==calls+5);
            CHECK(g_owned_alias.pending[2]==(unsigned)(5-c));
            Ratio41View(80,0,(int)CdAliasKnown(&g_owned_alias,2));
            after=ChaosDispatchDiegeticPlatoonCore(game,dir,CHAOS_BUGS,12,4,NULL,0,
                players,NULL,1,a,players[0],0,0);
            CHECK(after==4*c && seq==g_breach_sequence);
        }
        printf("probe case=%d added=%u sibling=%u after=%d issued=%u pending=%u cancelled=%u\n",
               c,added,other,after,first->issued,g_owned_alias.pending[2],g_delivery_stats.queue_cancelled);
        role=HF_SESSION_SOLO;
        ServiceChaosBugBreaches(game,1);
        g_mock_null_roster_remaining=0;
        g_mock_return_roster_entities=g_mock_roster_emit_sync_callback=0;
        memset(&g_owned_alias,0,sizeof g_owned_alias);
        hf=saved;
        ResetMissionState();
    }
    CHECK(!failures);
}

/* Default solo Clone Wars Bug surge. A custom 54 m lower bound is below
 * the 75 m route floor, giving the original 75..365 sample for each seed. */
static int ring_projects, ring_forced;
static float* ProjectBugRing(void* em,float out[3],const float in[3],int radius)
{
    ++ring_projects;
    MockProjectAnchor(em,out,in,radius);
    if (ring_forced==3) ++g_mission_epoch;
    if (ring_forced==4) role=HF_SESSION_HOST;
    if (ring_forced==1 || (ring_forced==2 && ring_projects==1))
        out[0]=412.f,out[1]=200.f,out[2]=12.f; /* valid terrain, 312 m */
    return out;
}

static unsigned breach_interrupt, breach_swaps;
static ChaosActiveBugBreach moved_breach;
static void SwapOpeningOnSession(HfMod* m,HfSession* session)
{
    Session(m,session);
    if (!g_breach_enqueue || breach_swaps) return;
    ++breach_swaps;
    ChaosActiveBugBreach* current=g_breach_enqueue;
    switch (breach_interrupt) {
      case 1: current->id=997; current->portal=58622; current->requested=17; break;
      case 2: current->portal=58622; break;
      case 3: ++g_mission_epoch; break;
      case 4: g_phase=PHASE_ENDED; break;
      case 5: current->opened+=1.0; break;
      case 6:
        g_breach_enqueue=&moved_breach;
        g_breach_enqueue_min_not_before=123.5;
        break;
    }
}

static void TestOpeningRetirement(void)
{
    const HfApi* saved=hf;
    const CdActiveMode prior=g_detected_mods_mode;
    unsigned bad=0, healthy=0, missed=0, removed=0;
    for (uint32_t tech=11;tech<=12;++tech)
    for (int attach=0;attach<2;++attach)
    for (breach_interrupt=0;breach_interrupt<7;++breach_interrupt) {
        hf=saved;
        D12Setup38(120);
        g_detected_mods_mode=CD_MODE_AUTO;
        uintptr_t game=(uintptr_t)g_arena_game, director=(uintptr_t)g_director_mem;
        uint32_t bots=CHAOS_NATIVE_BOTS_BIT;
        memcpy(g_director_mem+0x518BCu,&bots,sizeof bots);
        memcpy(g_director_mem+0x518C4u,&tech,sizeof tech);
        int native=-1,reported=0;
        CHECK(ReadDirectorContext(game,&director,&native,&reported));
        CHECK(native==CHAOS_BOTS && reported==(int)tech && ChaosLiveMissionDifficulty(game)==12);
        g_native_faction=native;
        g_host_opts.loaded_from_file=1;
        g_host_opts.active_mode=CD_MODE_CLONES;
        g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
        g_host_opts.theater_preset=CD_THEATER_CLONE_WARS;
        float target[3]={100,200,10}, anchor[3]={200,200,10};
        clock_state.age=400.0;
        ServiceChaosBugBreaches(game,1);
        ChaosSpawnQueueReset(&g_spawn_queue);
        CHECK(D12OwnedScope(game) && ChaosBugBreachChannelReady(game,12));
        Ratio41View(120,40,20);
        ChaosActiveBugBreach* b=&g_bug_breaches[0];
        if (attach) {
            CHECK(OpenChaosBugBreach(game,reported,8,anchor,target,0)==8);
            FixtureTransform(b->portal,b->anchor);
        }
        HfApi temp=*hf;
        const HfApi* base=hf;
        temp.session=SwapOpeningOnSession;
        hf=&temp;
        unsigned before=g_remove_entity_calls, queued=g_spawn_queue.count;
        uint32_t epoch=g_mission_epoch;
        LONG phase=g_phase;
        breach_swaps=0;
        moved_breach=(ChaosActiveBugBreach){.id=998,.portal=58623,.opened=398,.requested=8};
        int held=0;
        int result=attach
            ? AttachToActiveChaosBugBreachEx(game,reported,6,anchor,target,0,65.0f,1,0,&held)
            : OpenChaosBugBreach(game,reported,12,anchor,target,0);
        hf=base;
        int expected=attach?6:12;
        if (!breach_swaps) ++missed;
        if (!breach_interrupt) {
            if (result==expected && b->requested==(attach?14:12) && !held &&
                g_spawn_queue.count==queued+expected && !g_breach_enqueue) ++healthy;
        } else {
            int stale=result || (attach && !held) || g_spawn_queue.count!=queued ||
                b->requested!=(breach_interrupt==1 ? 17 : (attach?8:0)) ||
                (breach_interrupt==1 && b->id!=997) ||
                (breach_interrupt<=2 && b->portal!=58622) ||
                (breach_interrupt==5 && b->opened!=401.0) ||
                (breach_interrupt==6 ? (g_breach_enqueue!=&moved_breach ||
                    g_breach_enqueue_min_not_before!=123.5) : g_breach_enqueue!=NULL);
            if (before!=g_remove_entity_calls) ++removed;
            bad+=stale!=0;
            if (stale) printf("BREACH_HANDOFF tech=%u attach=%d fault=%u submitted=%d queued=%u id=%u portal=%u requested=%d removes=%u\n",
                          tech,attach,breach_interrupt,result,g_spawn_queue.count-queued,b->id,
                          b->portal,b->requested,g_remove_entity_calls-before);
        }
        g_mission_epoch=epoch;
        g_phase=phase;
        g_breach_enqueue=NULL;
        g_breach_enqueue_min_not_before=0;
        ChaosSpawnQueueReset(&g_spawn_queue);
        memset(g_bug_breaches,0,sizeof g_bug_breaches);
        hf=saved;
        memset(&g_owned_alias,0,sizeof g_owned_alias);
        ResetMissionState();
    }
    g_detected_mods_mode=prior;
    printf("BREACH_HANDOFF stale=%u removed=%u missed=%u healthy=%u\n",bad,removed,missed,healthy);
    CHECK(!bad && !removed && !missed && healthy==4);
}

static unsigned varied_checks, varied_held;
static int varied_fault;
static void* VariedRecord(HfMod* mod,HfRef entity,const char* comp,uint32_t layout,uint32_t size)
{
    ++varied_checks;
    if(g_breach_enqueue)++varied_held;
    if(varied_fault==1)return NULL;
    if(varied_fault==2)++g_mission_epoch;
    if(varied_fault==3)role=HF_SESSION_HOST;
    if(varied_fault==4)g_phase=PHASE_ENDED;
    if(varied_fault==5)++g_breach_sequence;
    if(varied_fault==6)++g_ground_sequence;
    return AliasTestRecord(mod,entity,comp,layout,size);
}

static void TestBugTicket(uint32_t tech,CdActiveMode mode)
{
    const HfApi* saved=hf;
    CdActiveMode prior_mode=g_detected_mods_mode;
    D12Setup38(120);
    g_detected_mods_mode=CD_MODE_AUTO;
    g_host_opts.active_mode=mode;
    uintptr_t game=(uintptr_t)g_arena_game, director=(uintptr_t)g_director_mem;
    /* Actual D12 campaigns can present a D11 director roster. Resolve
     * both independently just as the game loop does. */
    uint32_t bots=CHAOS_NATIVE_BOTS_BIT;
    memcpy(g_director_mem+0x518BCu,&bots,sizeof bots);
    memcpy(g_director_mem+0x518C4u,&tech,sizeof tech);
    int native=-1,reported=0;
    CHECK(ReadDirectorContext(game,&director,&native,&reported));
    CHECK(native==CHAOS_BOTS && reported==(int)tech && ChaosLiveMissionDifficulty(game)==12);
    g_native_faction=native;
    g_host_opts.loaded_from_file=1;
    g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
    g_host_opts.theater_preset=CD_THEATER_CLONE_WARS;
    g_host_opts.spawn_radius_max_m=365;
    float players[1][3]={{100,200,10}};
    clock_state.age=400.0;
    ServiceChaosBugBreaches(game,1);
    ChaosSpawnQueueReset(&g_spawn_queue);
    CHECK(D12OwnedScope(game) && ChaosBugBreachChannelReady(game,12));
    g_mock.project_anchor=ProjectBugRing;ring_forced=0;
    g_host_opts.spawn_radius_min_m=55;
    HfApi api=*hf;api.record=VariedRecord;hf=&api;
    uint64_t table[64]={0};
    g_test_enemy_cache64=table;
    g_test_enemy_cache64_pin_fail=0;
    ChaosEnemyCache64ClearInflight();
    LONG phase=g_phase;g_phase=PHASE_ACTIVE;
    unsigned landed_before=landed;landed=1;
    const unsigned free0=g_em_snap.free_slots, live0=g_em_snap.live_slots;
    unsigned changed=0,heavy=0,types=0,protected=0,proofs=0,seats=0,good_seed=0;
    varied_checks=varied_held=0;
    for(unsigned seed=21000;seed<21256;++seed) {
        uint32_t state=0;
        int known[18]={0}, forced[18]={0};
        unsigned num=8+seed%11;
        for(int c=0;c<=10;++c){
            ServiceChaosBugBreaches(game,1);
            ChaosSpawnQueueReset(&g_spawn_queue);
            Ratio41View(120,30,10);
            g_em_snap.walking_ai_slots=250;
            g_em_snap.free_slots=free0;g_em_snap.live_slots=live0;
            g_last_faction_diegetic_age[CHAOS_BUGS]=clock_state.age-15.0;
            g_prng_state=seed;
            for(unsigned i=0;i<33;++i)table[i]=i<32 || c==0 ? 0x88888000u+i : 0;
            g_enemy_cache64.peak_occupied=0;
            ChaosEnemyCache64ClearInflight();
            if(c==2)ChaosEnemyCache64RecordInflight(0x9000u,clock_state.age);
            if(c==3){
                ChaosSpawnJob prior={0};prior.faction=CHAOS_SQUIDS;prior.row_slot=3;
                CHECK(ChaosSpawnQueuePush(&g_spawn_queue,&prior));
            }
            g_d12_ground_grace.until=c==7 ? 410 : 130;
            g_host_opts.active_mode=c==8 ? CD_MODE_REGULAR : mode;
            varied_fault=c==4;
            g_test_enemy_cache64_pin_fail=c==5;
            g_host_opts.theater_preset=(c==6 || c==10) ? CD_THEATER_LEVEL12_ULTRAKILL : CD_THEATER_CLONE_WARS;
            g_host_opts.target_active_units=c==6 ? 720 : -1;
            unsigned before=g_req_entity_spawn_calls, proof=varied_checks, queued=g_spawn_queue.count;
            int added=ChaosDispatchDiegeticPlatoonCore(game,director,CHAOS_BUGS,reported,(int)num,NULL,0,
                                                       players,NULL,1,NULL,NULL,1,c==9);
            ChaosActiveBugBreach* b=&g_bug_breaches[0];
            if(added!=(int)num)printf("seed=%u c=%d added=%d num=%u\n",seed,c,added,num);
            CHECK(added==(int)num && b->id && b->portal && b->requested==added && g_spawn_queue.count==num+queued);
            CHECK(g_req_entity_spawn_calls==before+1 && varied_checks-proof<=1 && !varied_held);
            if (c>=6) CHECK(varied_checks==proof);
            if(!c)state=g_prng_state;
            CHECK(state==g_prng_state);
            unsigned first=0, delta=0;
            for(unsigned i=0;i<num;++i){
                const ChaosSpawnJob* job=&g_spawn_queue.jobs[(g_spawn_queue.head+i+queued)%UK_SPAWN_QUEUE_CAP];
                int r=job->row_slot;
                CHECK(job->breach_id==b->id && job->owner_epoch==g_mission_epoch && job->delivery_kind==CHAOS_DELIVERY_BREACH);
                if(!c)known[i]=r;
                if(i<6)first|=1u<<known[i];
                /* Compare the two forced profiles using the same four-row groups. */
                if(c==6){forced[i]=r;continue;}
                if(c!=1){CHECK(r==(c==10?forced[i]:known[i]));if(c)++protected;continue;}
                ++seats;
                if(known[i]==r)continue;
                CHECK(++delta==1 && i>=6 && i<12 && (first&(1u<<known[i])) && (known[i]>=6)==(r>=6));
                CHECK(kCdAliasSpecs[r*3+CHAOS_BUGS].weights[10]==0);
                types|=1u<<r;++changed;heavy+=r>=6;
                if(!good_seed)good_seed=seed;
            }
            if(c==1) proofs+=varied_checks-proof;
            CHECK(!CdAliasOutstanding(&g_owned_alias));
        }
    }
    printf("RING VARIETY mode=%d changed=%u seats=%u heavy=%u types=%x protected=%u proofs=%u held=%u seed=%u\n",
            mode,changed,seats,heavy,types,protected,proofs,varied_held,good_seed);
    CHECK(types==0x59 && good_seed);
    ServiceChaosBugBreaches(game,1);ChaosSpawnQueueReset(&g_spawn_queue);
    g_host_opts.theater_preset=CD_THEATER_CLONE_WARS;
    g_test_enemy_cache64_pin_fail=0;
    for(int fault=2;fault<=6;++fault) {
        unsigned epoch=g_mission_epoch, seq=g_breach_sequence, passenger=g_ground_sequence;
        unsigned before=g_req_entity_spawn_calls;
        Ratio41View(120,30,10);g_em_snap.walking_ai_slots=250;
        g_prng_state=good_seed;varied_fault=fault;
        int result=ChaosDispatchDiegeticPlatoonCore(game,director,CHAOS_BUGS,reported,8+good_seed%11,NULL,0,
                                                     players,NULL,1,NULL,NULL,1,0);
        CHECK(!result && !g_spawn_queue.count && !g_breach_enqueue && g_req_entity_spawn_calls==before);
        g_mission_epoch=epoch;g_breach_sequence=seq;g_ground_sequence=passenger;
        g_phase=PHASE_ACTIVE;role=HF_SESSION_SOLO;g_coop_seen_in_mission=0;
    }
    /* The dispatch caller alone can offer a scoped ticket. Direct calls,
     * attachments and explicit requests never inherit that selection. */
    varied_fault=0;
    unsigned prior=varied_checks;
    float point[3]={194,200,10};
    Ratio41View(120,30,10);
    g_prng_state=good_seed;
    CHECK(OpenChaosBugBreach(game,11,8,point,players[0],0)==8);
    CHECK(AttachToActiveChaosBugBreach(game,11,3,point,players[0],0)==3);
    ServiceChaosBugBreaches(game,1);
    int explicit_rows[4]={1,2,1,2};
    CHECK(ChaosDispatchDiegeticPlatoonCore(game,director,CHAOS_BUGS,11,4,explicit_rows,1,
                                          players,NULL,1,NULL,NULL,1,0)==4);
    for(unsigned i=0;i<4;++i)CHECK(g_spawn_queue.jobs[(g_spawn_queue.head+i)%UK_SPAWN_QUEUE_CAP].row_slot==explicit_rows[i]);
    CHECK(varied_checks==prior);
    ServiceChaosBugBreaches(game,1);
    g_test_enemy_cache64=NULL;g_phase=phase;landed=landed_before;
    g_detected_mods_mode=prior_mode;
    hf=saved;memset(&g_owned_alias,0,sizeof g_owned_alias);ResetMissionState();
}

static void TestSoloBugRing(uint32_t tech,CdActiveMode mode)
{
    const HfApi* saved=hf;
    CdActiveMode prior_mode=g_detected_mods_mode;
    D12Setup38(120);
    g_detected_mods_mode=CD_MODE_AUTO;
    g_host_opts.active_mode=mode;
    uintptr_t game=(uintptr_t)g_arena_game, director=(uintptr_t)g_director_mem;
    /* Actual D12 campaigns can present a D11 director roster. Resolve
     * both independently just as the game loop does. */
    uint32_t bots=CHAOS_NATIVE_BOTS_BIT;
    memcpy(g_director_mem+0x518BCu,&bots,sizeof bots);
    memcpy(g_director_mem+0x518C4u,&tech,sizeof tech);
    int native=-1,reported=0;
    CHECK(ReadDirectorContext(game,&director,&native,&reported));
    CHECK(native==CHAOS_BOTS && reported==(int)tech && ChaosLiveMissionDifficulty(game)==12);
    g_native_faction=native;
    g_host_opts.loaded_from_file=1;
    g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
    g_host_opts.theater_preset=CD_THEATER_CLONE_WARS;
    g_host_opts.spawn_radius_max_m=365;
    float players[1][3]={{100,200,10}};
    clock_state.age=400.0;
    ServiceChaosBugBreaches(game,1);
    ChaosSpawnQueueReset(&g_spawn_queue);
    CHECK(D12OwnedScope(game) && ChaosBugBreachChannelReady(game,12));
    g_mock.project_anchor=ProjectBugRing;
    ring_forced=0;
    unsigned old_far=0,new_far=0,old_tail=0,new_tail=0,stable=0,outer=0;
    float highest=0.f;
    for (uint32_t seed=1;seed<=128;++seed) {
        uint32_t state=0;
        float old_radius=0.f;
        for (int guarded=0;guarded<2;++guarded) {
            g_host_opts.spawn_radius_min_m=guarded ? 55 : 54;
            Ratio41View(120,40,20);
            g_em_snap.walking_ai_slots=321;
            g_last_faction_diegetic_age[CHAOS_BUGS]=clock_state.age-15.0;
            ring_projects=0;
            g_prng_state=seed;
            unsigned before=g_req_entity_spawn_calls;
            int added=ChaosDispatchDiegeticPlatoonCore(game,director,CHAOS_BUGS,reported,12,NULL,0,
                                                       players,NULL,1,NULL,NULL,1,0);
            ChaosActiveBugBreach* b=&g_bug_breaches[0];
            CHECK(added==12 && b->id && b->portal && b->requested==added && g_spawn_queue.count==12);
            CHECK(g_req_entity_spawn_calls==before+1 && ring_projects==1);
            float dx=b->anchor[0]-100.f,dy=b->anchor[1]-200.f;
            float r=sqrtf(dx*dx+dy*dy);
            CHECK(r>=74.999f && r<=365.f);
            if (!guarded) {
                old_far+=r>=300.f;
                old_tail+=r>275.001f;
                old_radius=r;
                state=g_prng_state;
            } else {
                new_far+=r>=300.f;
                new_tail+=r>275.001f;
                if (r>highest) highest=r;
                if (old_radius<=275.f) {
                    CHECK(old_radius==r);
                    ++stable;
                }
                outer+=r>200.f;
                CHECK(state==g_prng_state);
            }
            ServiceChaosBugBreaches(game,1);
            CHECK(!g_spawn_queue.count && !b->id && !CdAliasOutstanding(&g_owned_alias));
        }
    }
    printf("RING tech=%d mode=%d seeds=128 at300=%u/%u over275=%u/%u stable=%u outer=%u max=%.2f\n",
           reported,(int)mode,old_far,new_far,old_tail,new_tail,stable,outer,highest);
    CHECK(old_far && !new_far && !new_tail && outer>0 && stable+old_tail==128);
    /* Projection still needs the final distance and clearance check. */
    for (ring_forced=1;ring_forced<=2;++ring_forced) {
        Ratio41View(120,40,20);
        g_em_snap.walking_ai_slots=321;
        g_last_faction_diegetic_age[CHAOS_BUGS]=clock_state.age-15.0;
        ring_projects=0;
        unsigned openings=g_req_entity_spawn_calls;
        int added=ChaosDispatchDiegeticPlatoonCore(game,director,CHAOS_BUGS,reported,12,NULL,0,
                                                   players,NULL,1,NULL,NULL,1,0);
        if (ring_forced==1) {
            CHECK(!added && !g_spawn_queue.count && !g_bug_breaches[0].id);
            CHECK(ring_projects==16 && openings==g_req_entity_spawn_calls);
        } else {
            CHECK(added==12 && g_spawn_queue.count==12 && ring_projects==2);
            CHECK(g_req_entity_spawn_calls==openings+1);
        }
        ServiceChaosBugBreaches(game,1);
    }
    /* The default radius is not a global limit. Exercise the real callers
     * using a 312 m site and leave the owner, quotas and charge rules intact. */
    for (int c=0;c<12;++c) {
        g_host_opts.active_mode=c==10 ? CD_MODE_REGULAR : mode;
        g_coop_seen_in_mission=0;
        role=HF_SESSION_SOLO;
        g_host_opts.spawn_radius_max_m=c==0 ? 380 : 365;
        g_host_opts.spawn_radius_min_m=c==1 ? 90 : 55;
        if (c==2 || c==3) {
            if (c==2) role=HF_SESSION_HOST;
            else g_coop_seen_in_mission=1;
            Host42View(120,40,20);
            CHECK(!D12OwnedScope(game) && D12HostCardinalityScope(game));
        } else {
            Ratio41View(120,40,20);
        }
        if (c==4) {
            alias_level[CD_LG_DIFFICULTY_OFF]=11;
            CHECK(!D12OwnedScope(game));
        }
        g_em_snap.walking_ai_slots=321;
        g_last_faction_diegetic_age[CHAOS_BUGS]=clock_state.age-15.0;
        ring_projects=0;
        ring_forced=c==8 ? 3 : c==9 ? 4 : 1;
        unsigned openings=g_req_entity_spawn_calls;
        const uint32_t epoch=g_mission_epoch;
        const float explicit_site[3]={412,200,12};
        float pair[2][3]={{100,200,10},{100,210,10}};
        int added=ChaosDispatchDiegeticPlatoonCore(game,director,CHAOS_BUGS,c==11 ? 10 : reported,12,NULL,0,
                          pair,NULL,c==5 ? 2 : 1,c==6 ? explicit_site : NULL,
                          c==6 ? players[0] : NULL,c!=6,c==7);
        printf("RING control=%d projected=%d count=%d\n",c,ring_projects,added);
        if (c<8 || c>=10) {
            CHECK(added==12 && g_spawn_queue.count==12 && ring_projects==(c==6 ? 0 : 1));
            CHECK(g_req_entity_spawn_calls==openings+1 && g_bug_breaches[0].anchor[0]==412.f);
        } else {
            CHECK(!added && !g_spawn_queue.count && !g_bug_breaches[0].id && ring_projects==1);
            CHECK(g_req_entity_spawn_calls==openings);
        }
        alias_level[CD_LG_DIFFICULTY_OFF]=12;
        role=HF_SESSION_SOLO;
        g_coop_seen_in_mission=0;
        g_mission_epoch=epoch;
        ServiceChaosBugBreaches(game,1);
    }
    ring_forced=0;
    g_mock.project_anchor=MockProjectAnchor;
    memset(&g_owned_alias,0,sizeof g_owned_alias);
    hf=saved;
    ResetMissionState();
    g_detected_mods_mode=prior_mode;
}

static void TestExhaustedOpeningProbes(void)
{
    const HfApi* saved = hf;
    unsigned failures = 0;
    for (int c = 0; c < 5; ++c) {
        D12Setup38(80);
        uintptr_t game = (uintptr_t)g_arena_game, dir = (uintptr_t)g_director_mem;
        g_native_faction = CHAOS_BOTS;
        g_host_opts.loaded_from_file = 1;
        g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
        g_host_opts.theater_preset = CD_THEATER_CLONE_WARS;
        clock_state.age = 400.0;
        ServiceChaosBugBreaches(game, 1);
        ChaosSpawnQueueReset(&g_spawn_queue);
        g_spawn_queue.head = g_spawn_queue.tail = UK_SPAWN_QUEUE_CAP - 5u;
        float a[3] = {195,200,10}, b[3] = {230,200,10}, players[1][3] = {{100,200,10}};
        Ratio41View(80,0,0);
        CHECK(OpenChaosBugBreach(game,12,8,a,players[0],0u) == 8);
        ChaosActiveBugBreach* first = &g_bug_breaches[0];
        FixtureTransform(first->portal,first->anchor);
        unsigned calls = g_roster_calls;
        float dt = g_recent_frame_dt;
        g_recent_frame_dt = 0.024f;
        g_mock_return_roster_entities = g_mock_roster_emit_sync_callback = 1;
        g_mock_null_roster_remaining = c == 1 ? 2 : c == 2 ? 3 : 4;
        clock_state.age = 400.6;
        /* One original job retired before entry. The next two entered. */
        ChaosSpawnJob dropped;
        CHECK(ChaosSpawnQueuePop(&g_spawn_queue,&dropped));
        ChaosPassengerRecord(&dropped,END_CACHE);
        for (int j = 0; j < 2; ++j) {
            Ratio41View(80,0,0);
            DrainTheaterSpawnQueue(game,dir);
        }
        CHECK(first->issued == 2 && first->opening_nulls == 2 && g_spawn_queue.count == 5);
        if (c == 3) {
            Ratio41View(80,0,0);
            CHECK(OpenChaosBugBreach(game,12,8,b,players[0],0u) == 8);
            FixtureTransform(g_bug_breaches[1].portal,b);
        }
        if (c == 4) {
            ChaosSpawnQueue intact = g_spawn_queue;
            /* Eight split into 3 / 3 / 2. Exclude one of the three probes
             * before challenging whether the remaining pair is usable. */
            ++g_spawn_queue.jobs[(g_spawn_queue.head+2)%UK_SPAWN_QUEUE_CAP].owner_epoch;
            ChaosSpawnQueue savedQueue = g_spawn_queue;
            ChaosSpawnJob* one = &g_spawn_queue.jobs[g_spawn_queue.head];
            ChaosSpawnJob* two = &g_spawn_queue.jobs[(g_spawn_queue.head+1)%UK_SPAWN_QUEUE_CAP];
            ++two->owner_epoch;
            CHECK(!ChaosBreachAwaitingProbes(first));
            g_spawn_queue = savedQueue;
            two->passenger_id = one->passenger_id;
            CHECK(!ChaosBreachAwaitingProbes(first));
            g_spawn_queue = savedQueue;
            two->pos[0] += 50.0f;
            CHECK(!ChaosBreachAwaitingProbes(first));
            g_spawn_queue = savedQueue;
            g_spawn_queue.jobs[(g_spawn_queue.head+4)%UK_SPAWN_QUEUE_CAP].not_before = 400.4;
            CHECK(!ChaosBreachAwaitingProbes(first));
            g_spawn_queue = savedQueue;
            two->not_before = 414.0;
            CHECK(!ChaosBreachAwaitingProbes(first));
            g_spawn_queue = intact;
            clock_state.age = 403.2;
            CHECK(!ChaosBreachAwaitingProbes(first));
        }
        ChaosSpawnQueue original = g_spawn_queue;
        unsigned seq = g_breach_sequence;
        Ratio41View(80,0,0);
        int n = ChaosDispatchDiegeticPlatoonCore(game,dir,CHAOS_BUGS,12,4,NULL,0,
            players,NULL,1,c == 3 ? NULL : a,c == 3 ? NULL : players[0],c == 3,0);
        CHECK(seq == g_breach_sequence && g_spawn_queue.count == original.count+n);
        for (unsigned j = 0; j < original.count; ++j) {
            unsigned index = (original.head+j)%UK_SPAWN_QUEUE_CAP;
            CHECK(!memcmp(&g_spawn_queue.jobs[index],&original.jobs[index],sizeof(ChaosSpawnJob)));
        }
        CHECK(g_owned_alias.pending[2] == 2 && g_roster_calls == calls+2);
        unsigned added = first->requested-8, sibling = g_bug_breaches[1].requested;
        failures += added != (c == 4 ? 4u : 0u) || sibling != (c == 3 ? 12u : 0u);
        int after = 0;
        if (c < 3) {
            clock_state.age = 403.8;
            ServiceChaosBugBreaches(game,0);
            for (int j = 0; j < 2; ++j) {
                Ratio41View(80,0,(int)CdAliasKnown(&g_owned_alias,2));
                DrainTheaterSpawnQueue(game,dir);
            }
            CHECK(first->issued == 4 && g_roster_calls == calls+4);
            CHECK(g_owned_alias.pending[2] == (c == 0 ? 4u : c == 1 ? 2u : 3u));
            Ratio41View(80,0,(int)CdAliasKnown(&g_owned_alias,2));
            after = ChaosDispatchDiegeticPlatoonCore(game,dir,CHAOS_BUGS,12,4,NULL,0,players,NULL,1,a,players[0],0,0);
            CHECK(after == (c ? 4 : 0) && seq == g_breach_sequence);
        }
        printf("two-probe case=%d first=%u sibling=%u after=%d entered=%u pending=%u cancelled=%u\n",
               c,added,sibling,after,first->issued,g_owned_alias.pending[2],g_delivery_stats.queue_cancelled);
        g_recent_frame_dt = dt;
        ServiceChaosBugBreaches(game,1);
        g_mock_null_roster_remaining = 0;
        g_mock_return_roster_entities = g_mock_roster_emit_sync_callback = 0;
        memset(&g_owned_alias,0,sizeof g_owned_alias);
        hf = saved;
        ResetMissionState();
    }
    fflush(stdout);
    CHECK(!failures);
}

static unsigned CountInflightCache64Entries(void)
{
    unsigned n = 0u;
    for (unsigned i = 0u; i < CHAOS_ENEMY_CACHE64_INFLIGHT_CAP; ++i) {
        if (g_enemy_cache64.inflight[i].hash != 0ULL) ++n;
    }
    return n;
}

/* Reproduces set83nat21 Visit 4 (epoch=16): a 2-ship Squid flight whose
 * passengers were unattributed ('A' carrier_ambiguous, unloaded=0/10) followed
 * by chained respawn-grace windows must still retire g_pending at 22s and
 * expire its 60s D12 cargo windows by age 120s rather than locking CD_P_HULL
 * until grace ends at 196s. Also verifies direct drop-zone expiry retirement. */
static void TestRespawnGracePendingTransportRetirement(void)
{
    const CdActiveMode prior_mode = g_detected_mods_mode;
    const HfApi* saved = hf;
    D12Setup38(80);
    uintptr_t game = (uintptr_t)g_arena_game, director = (uintptr_t)g_director_mem;
    g_native_faction = CHAOS_BOTS;
    g_detected_mods_mode = CD_MODE_CLONES;
    SeedFairTiePrimaryDescriptors(CHAOS_BOTS, 80);
    WriteU32(director + 0x518BCu, ChaosDirectorMaskFromFaction(CHAOS_BOTS));
    WriteU64(director + 0x660u, game + FactionRosterRva(CHAOS_BOTS));
    g_em_snap.valid = 0;
    g_host_opts.loaded_from_file = 1;
    g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
    g_host_opts.theater_preset = CD_THEATER_CLONE_WARS;
    g_fire_sync_transport_onspawn = 1;
    g_test_ship_meta = MockShipMeta53;
    g_test_mount_table = MockMountTable53;
    for (int r = 6; r < CHAOS_CURATED_PER_FACTION; ++r) g_rosters[CHAOS_SQUIDS][r].valid = 0;
    config.mission_budget = 120;
    g_prng_state = 7u;

    float players[1][3] = {{100.0f, 200.0f, 10.0f}};
    clock_state.age = 60.0;
    g_last_chaos_transport_age = g_last_faction_transport_age[CHAOS_SQUIDS] = -1000.0;
    g_last_faction_diegetic_age[CHAOS_SQUIDS] = -1000.0;
    Ratio41View(80, 30, 0);

    unsigned tr_before = g_transport_calls;
    int launched = ChaosDispatchDiegeticPlatoonCore(game, director, CHAOS_SQUIDS, 11, 12,
                                                    NULL, 0u, players, NULL, 1, NULL, NULL, 1, 0);
    CHECK(launched == 10 && g_transport_calls == tr_before + 2u);
    CHECK(g_pending.active == 1 && g_pending.is_transport == 1 && g_pending.faction == CHAOS_SQUIDS);
    CHECK(g_pending.squad_size == 10 && g_pending.unloaded_count == 0);
    CHECK(g_d12_cargo_calls[CHAOS_SQUIDS] == 2u);
    CHECK(g_d12_cargo_slot_until[CHAOS_SQUIDS][0] == 120.0 && g_d12_cargo_slot_until[CHAOS_SQUIDS][1] == 120.0);

    /* Chain respawn-grace windows from age 65..196s with zero unloaded credit. */
    memset(&g_d12_ground_grace, 0, sizeof g_d12_ground_grace);
    uint32_t gen = 1u;
    for (int t = 61; t <= 195; ++t) {
        clock_state.age = (double)t;
        if (t == 65 || t == 90 || t == 115 || t == 140 || t == 166) {
            uint32_t avatar = 77u + (gen++ << 22);
            ChaosUpdateD12GroundGrace(game, &avatar, 1);
            CHECK(ChaosD12GroundGraceActive(game));
        }
        if (t >= 65) CHECK(ChaosD12GroundGraceActive(game));
        ServicePendingWave(game, director, 1.0f);
        ServiceChaosDropZones(game, 0);
        ChaosExpireD12CargoWindows(clock_state.age);
        if (t == 81) CHECK(g_pending.active == 1);
        if (t == 82) {
            CHECK(!g_pending.active && g_tracker.reserved[CHAOS_SQUIDS] == 0);
        }
        if (t == 119) {
            CHECK(g_d12_cargo_calls[CHAOS_SQUIDS] == 2u);
        }
        if (t == 120) {
            CHECK(g_d12_cargo_calls[CHAOS_SQUIDS] == 0u && D12ActiveCargoRatioTroops(CHAOS_SQUIDS) == 0u);
        }
    }

    /* Immediately after grace expires at age 196.1s, Squid Warp Ships can fly without CD_P_HULL block. */
    clock_state.age = 196.1;
    CHECK(!ChaosD12GroundGraceActive(game));
    Ratio41View(80, 30, 0);
    CdCurrentPressure(CD_P_TRANSPORT, CHAOS_SQUIDS)->kind[CD_P_HULL] = 0u;
    tr_before = g_transport_calls;
    int relaunched = ChaosDispatchDiegeticPlatoonCore(game, director, CHAOS_SQUIDS, 11, 12,
                                                      NULL, 0u, players, NULL, 1, NULL, NULL, 1, 0);
    CHECK(relaunched == 10 && g_transport_calls == tr_before + 2u);
    CHECK(CdCurrentPressure(CD_P_TRANSPORT, CHAOS_SQUIDS)->kind[CD_P_HULL] == 0u);

    /* Staggered bound drop zones: direct ServiceChaosDropZones expiry retires g_pending
     * only when the final bound drop zone of g_pending expires. */
    ChaosActiveDropZone* dz0 = ChaosFindDropZone(g_pending.drop_zone_ids[0]);
    ChaosActiveDropZone* dz1 = ChaosFindDropZone(g_pending.drop_zone_ids[1]);
    CHECK(dz0 != NULL && dz1 != NULL);
    dz0->expires_age = 218.0;
    dz1->expires_age = 219.0;
    clock_state.age = 218.0;
    ServiceChaosDropZones(game, 0);
    CHECK(g_pending.active == 1 && g_tracker.reserved[CHAOS_SQUIDS] == 5);
    clock_state.age = 219.0;
    ServiceChaosDropZones(game, 0);
    CHECK(!g_pending.active && g_tracker.reserved[CHAOS_SQUIDS] == 0);

    ServiceChaosDropZones(game, 1);
    memset(&g_d12_ground_grace, 0, sizeof g_d12_ground_grace);
    memset(&g_owned_alias, 0, sizeof g_owned_alias);
    g_detected_mods_mode = prior_mode;
    hf = saved;
    ResetMissionState();
}

/* Aborted transport manifests and unreserved queue waits must not record
 * phantom hashes in g_enemy_cache64.inflight, while intra-ship uncached draws
 * still enforce the 56-slot native soft cap and committed spawns record inflight. */
static void TestAbortedDispatchDoesNotLeakInflightCache64(void)
{
    const CdActiveMode prior_mode = g_detected_mods_mode;
    const HfApi* saved = hf;
    D12Setup38(80);
    uintptr_t game = (uintptr_t)g_arena_game, director = (uintptr_t)g_director_mem;
    g_native_faction = CHAOS_BOTS;
    g_detected_mods_mode = CD_MODE_CLONES;
    SeedFairTiePrimaryDescriptors(CHAOS_BOTS, 80);
    WriteU32(director + 0x518BCu, ChaosDirectorMaskFromFaction(CHAOS_BOTS));
    WriteU64(director + 0x660u, game + FactionRosterRva(CHAOS_BOTS));
    g_em_snap.valid = 0;
    g_host_opts.loaded_from_file = 1;
    g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
    g_host_opts.theater_preset = CD_THEATER_CLONE_WARS;
    g_fire_sync_transport_onspawn = 1;
    g_test_ship_meta = MockShipMeta53;
    g_test_mount_table = MockMountTable53;
    for (int r = 6; r < CHAOS_CURATED_PER_FACTION; ++r) g_rosters[CHAOS_SQUIDS][r].valid = 0;
    config.mission_budget = 60;

    float players[1][3] = {{100.0f, 200.0f, 10.0f}};
    float lz[3] = {210.0f, 200.0f, 10.0f};
    clock_state.age = 100.0;
    g_last_chaos_transport_age = g_last_faction_transport_age[CHAOS_SQUIDS] = -1000.0;
    g_last_faction_diegetic_age[CHAOS_SQUIDS] = -1000.0;
    Ratio41View(80, 28, 0);

    uint64_t table[64] = {0};
    for (unsigned j = 0u; j < 54u; ++j) table[j] = 0x20000ULL + j;
    ChaosEnemyCache64ClearInflight();
    g_test_enemy_cache64 = table;

    /* At 54/64 occupied with no cached Squid rows, uncached Warp Ship (55) +
     * row 0 (56) + row 1 (57 > 56) must abort without polluting inflight. */
    int two_species[4] = {0, 0, 1, 1};
    unsigned tr_before = g_transport_calls;
    int aborted = ChaosDispatchDiegeticPlatoonCore(game, director, CHAOS_SQUIDS, 12, 4,
                                                   two_species, 0u, players, NULL, 1, lz, players[0], 0, 0);
    CHECK(aborted == 0 && g_transport_calls == tr_before && !g_pending.active);
    CHECK(CountInflightCache64Entries() == 0u);

    /* Because inflight was not polluted by the aborted attempt, a 1-species
     * 4-seat Squid flight (Warp Ship = 55, row 0 = 56) succeeds immediately! */
    int one_species[4] = {0, 0, 0, 0};
    int committed = ChaosDispatchDiegeticPlatoonCore(game, director, CHAOS_SQUIDS, 12, 4,
                                                     one_species, 0u, players, NULL, 1, lz, players[0], 0, 0);
    CHECK(committed == 4 && g_transport_calls == tr_before + 1u);
    CHECK(CountInflightCache64Entries() == 2u);
    ServiceChaosDropZones(game, 1);
    g_pending.active = 0;

    /* Queued alias job waiting on alias reservation capacity must not leak inflight. */
    g_test_enemy_cache64 = NULL;
    hf = saved;
    D12Setup38(80);
    game = (uintptr_t)g_arena_game;
    director = (uintptr_t)g_director_mem;
    g_host_opts.loaded_from_file = 1;
    g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
    g_host_opts.theater_preset = CD_THEATER_CLONE_WARS;
    memset(table, 0, sizeof table);
    for (unsigned j = 0u; j < 43u; ++j) table[j] = 0x30000ULL + j;
    ChaosEnemyCache64ClearInflight();
    g_test_enemy_cache64 = table;
    clock_state.age = 200.0;
    Ratio41View(0, 38, 80);
    ChaosActiveDropZone* dz = ChaosOpenDropZone(CHAOS_SQUIDS, 5030u, 0u, lz, players[0]);
    CHECK(dz != NULL && dz->ship_bound && EntityAlive(dz->ship_eid, NULL));
    FixtureTransform(dz->ship_eid, lz);
    int escort_row[1] = {0};
    CHECK(ChaosEnqueueSpecificDiegeticJobs(CHAOS_SQUIDS, escort_row, 1, 0x3Cu, lz, players[0],
                                           0u, 0u, CHAOS_DELIVERY_DROPZONE_ESCORT, 0u,
                                           dz->id, dz->touchdown_age) == 1);
    clock_state.age = dz->touchdown_age + 0.1;
    int saved_fcap = config.faction_cap;
    config.faction_cap = 0;
    unsigned calls_before = g_roster_calls;
    DrainTheaterSpawnQueue(game, director);
    CHECK(g_spawn_queue.count == 1u && g_roster_calls == calls_before);
    CHECK(CountInflightCache64Entries() == 0u);

    /* Once capacity opens, draining commits the spawn and records inflight. */
    config.faction_cap = saved_fcap;
    g_mock_return_roster_entities = 1;
    g_mock_roster_emit_sync_callback = 1;
    DrainTheaterSpawnQueue(game, director);
    CHECK(g_spawn_queue.count == 0u && g_roster_calls == calls_before + 1u);
    CHECK(CountInflightCache64Entries() == 1u);

    g_mock_return_roster_entities = 0;
    g_mock_roster_emit_sync_callback = 0;
    g_test_enemy_cache64 = NULL;
    ChaosEnemyCache64ClearInflight();
    ServiceChaosDropZones(game, 1);
    memset(&g_owned_alias, 0, sizeof g_owned_alias);
    g_detected_mods_mode = prior_mode;
    hf = saved;
    ResetMissionState();
}

/* Live solo D12 missions whose director reports combat tech tier 11 must allow
 * foreign Squid spare-escort top-ups on Clones and Empire, while rejecting
 * Regular mode, non-D12 missions, wave timers, and native Bot carriers. */
static void TestTier11LiveD12ForeignSpareEscort(void)
{
    const CdActiveMode prior_mode = g_detected_mods_mode;
    const HfApi* saved = hf;
    D12Setup38(80);
    uintptr_t game = (uintptr_t)g_arena_game, director = (uintptr_t)g_director_mem;
    g_native_faction = CHAOS_BOTS;
    g_host_opts.loaded_from_file = 1;
    g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
    g_host_opts.theater_preset = CD_THEATER_CLONE_WARS;
    float players[1][3] = {{100.0f, 200.0f, 10.0f}};
    float lz[3] = {210.0f, 200.0f, 10.0f};
    clock_state.age = 200.0;
    g_last_faction_transport_age[CHAOS_SQUIDS] = g_last_faction_diegetic_age[CHAOS_SQUIDS] = clock_state.age;
    ChaosActiveDropZone* squid_dz = ChaosOpenDropZone(CHAOS_SQUIDS, 5910u, 0u, lz, players[0]);
    ChaosActiveDropZone* bot_dz = ChaosOpenDropZone(CHAOS_BOTS, 5911u, 0u, lz, players[0]);
    CHECK(squid_dz && squid_dz->ship_bound && bot_dz && bot_dz->ship_bound);

    const CdActiveMode allowed_modes[2] = {CD_MODE_CLONES, CD_MODE_EMPIRE};
    for (int m = 0; m < 2; ++m) {
        g_detected_mods_mode = allowed_modes[m];
        ChaosSpawnQueueReset(&g_spawn_queue);
        Ratio41View(80, 37, 0);
        CHECK(ChaosPeekD12FactionRoom(game, director, CHAOS_SQUIDS, 12) == 3);
        int added = ChaosDispatchDiegeticPlatoonCore(game, director, CHAOS_SQUIDS, 11, 12,
                                                     NULL, 0u, players, NULL, 1, NULL, NULL, 1, 0);
        CHECK(added == 3 && g_spawn_queue.count == 3u);
    }

    /* Regular mode, wave timers, native Bots, and live D11 stay excluded. */
    ChaosSpawnQueueReset(&g_spawn_queue);
    g_detected_mods_mode = CD_MODE_REGULAR;
    Ratio41View(80, 37, 0);
    CHECK(ChaosDispatchDiegeticPlatoonCore(game, director, CHAOS_SQUIDS, 11, 12,
                                           NULL, 0u, players, NULL, 1, NULL, NULL, 1, 0) == 0);

    g_detected_mods_mode = CD_MODE_CLONES;
    CHECK(ChaosDispatchDiegeticPlatoonCore(game, director, CHAOS_SQUIDS, 11, 12,
                                           NULL, 0u, players, NULL, 1, NULL, NULL, 1, 1) == 0);
    Ratio41View(37, 80, 0);
    CHECK(ChaosPeekD12FactionRoom(game, director, CHAOS_BOTS, 3) == 3);
    g_last_faction_transport_age[CHAOS_BOTS] = g_last_faction_diegetic_age[CHAOS_BOTS] = clock_state.age;
    CHECK(ChaosDispatchDiegeticPlatoonCore(game, director, CHAOS_BOTS, 11, 3,
                                           NULL, 0u, players, NULL, 1, NULL, NULL, 1, 0) == 0);

    role = HF_SESSION_HOST;
    CHECK(!D12OwnedScope(game) && D12HostCardinalityScope(game));
    CHECK(ChaosDispatchDiegeticPlatoonCore(game, director, CHAOS_SQUIDS, 11, 3,
                                           NULL, 0u, players, NULL, 1, NULL, NULL, 1, 0) == 0);
    role = HF_SESSION_SOLO;

    alias_level[CD_LG_DIFFICULTY_OFF] = 11u;
    CHECK(!D12OwnedScope(game));
    CHECK(ChaosFillSpareEscort(game, director, CHAOS_SQUIDS, 3, g_mission_epoch) == 0);
    alias_level[CD_LG_DIFFICULTY_OFF] = 12u;

    ChaosSpawnQueueReset(&g_spawn_queue);
    ServiceChaosDropZones(game, 1);
    memset(&g_owned_alias, 0, sizeof g_owned_alias);
    g_detected_mods_mode = prior_mode;
    hf = saved;
    ResetMissionState();
}

static int g_bug_march_proj_mode;
static float g_bug_march_proj_z;
static float* MockBugMarchProject(void* em, float out[3], const float in[3], int radius)
{
    (void)em;
    (void)radius;
    if (g_bug_march_proj_mode == 1) {
        memset(out, 0, 12);
        return out;
    }
    if (g_bug_march_proj_mode == 2) {
        out[0] = in[0] + 40.0f;
        out[1] = in[1];
        out[2] = in[2];
        return out;
    }
    if (g_bug_march_proj_mode == 3) {
        out[0] = in[0];
        out[1] = in[1];
        out[2] = in[2] + 50.0f;
        return out;
    }
    if (g_bug_march_proj_mode == 4) {
        g_ultrakill.battalions[0].unit_count = 9u;
    }
    out[0] = in[0];
    out[1] = in[1];
    out[2] = g_bug_march_proj_z;
    return out;
}

static void TestPromotedBugMarchProjectsGroundAnchor(void)
{
    const CdActiveMode prior_mode = g_detected_mods_mode;
    const HfApi* saved = hf;
    float* (*saved_proj)(void*, float*, const float*, int) = g_mock.project_anchor;

    D12Setup38(80);
    uintptr_t game = (uintptr_t)g_arena_game, director = (uintptr_t)g_director_mem;
    role = HF_SESSION_SOLO;
    g_coop_seen_in_mission = 0;
    g_detected_mods_mode = CD_MODE_CLONES;
    g_native_faction = CHAOS_BOTS;
    g_host_opts.loaded_from_file = 1;
    g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
    g_host_opts.theater_preset = CD_THEATER_CLONE_WARS;
    g_ultrakill.live_radius_factor = 0.92f;
    BuildPreloadList(game, CHAOS_BUGS);
    g_faction_resident[CHAOS_BUGS] = 1;
    g_preload_built[CHAOS_BUGS] = 1;
    clock_state.age = 220.0;
    g_mock.project_anchor = MockBugMarchProject;

    /* 1. Unnavigable water/chasm, far horizontal snap, steep cliff, or mutated
     * march offer must decline promotion before opening a portal or booking debt. */
    float players_hill[1][3] = {{100.0f, 200.0f, 47.1f}};
    for (int mode = 1; mode <= 4; ++mode) {
        ServiceChaosBugBreaches(game, 1);
        ChaosSpawnQueueReset(&g_spawn_queue);
        Ratio41View(90, 24, 12);
        memset(g_ultrakill.battalions, 0, sizeof g_ultrakill.battalions);
        ChaosVirtualBattalion* b = &g_ultrakill.battalions[0];
        b->active = 1u;
        b->faction = CHAOS_BUGS;
        b->unit_count = 11u;
        b->ttl = 60.0f;
        b->fire_cooldown = 3.0f;
        b->pos[0] = 250.0f;
        b->pos[1] = 200.0f;
        b->pos[2] = 49.1f; /* unprojected player_z + 2.0 above a valley */
        g_bug_march_proj_mode = mode;
        g_bug_march_proj_z = 16.8f;
        uint32_t promo_before = g_ultrakill.promotions_total;
        ServiceVirtualBattalions(game, CHAOS_BOTS, 12, players_hill, 1, 0.1f);
        CHECK(g_ultrakill.promotions_total == promo_before);
        CHECK(g_spawn_queue.count == 0u && !g_bug_breaches[0].id);
        CHECK(g_owned_alias.pending[CHAOS_BUGS] == 0u);
        CHECK(b->active == 1u);
    }

    /* 2. Hilly valley below plateau (player z=47.1, virtual march z=49.1, real
     * ground z=16.8 -> dz=-30.3 m) projects onto z=16.8 m and opens cleanly. */
    g_bug_march_proj_mode = 0;
    g_bug_march_proj_z = 16.8f;
    ServiceChaosBugBreaches(game, 1);
    ChaosSpawnQueueReset(&g_spawn_queue);
    Ratio41View(90, 24, 12);
    memset(g_ultrakill.battalions, 0, sizeof g_ultrakill.battalions);
    ChaosVirtualBattalion* b = &g_ultrakill.battalions[0];
    b->active = 1u;
    b->faction = CHAOS_BUGS;
    b->unit_count = 11u;
    b->ttl = 60.0f;
    b->fire_cooldown = 3.0f;
    b->pos[0] = 250.0f;
    b->pos[1] = 200.0f;
    b->pos[2] = 49.1f;
    uint32_t promo_before = g_ultrakill.promotions_total;
    ServiceVirtualBattalions(game, CHAOS_BOTS, 12, players_hill, 1, 0.1f);
    CHECK(g_ultrakill.promotions_total == promo_before + 11u);
    CHECK(!b->active && g_bug_breaches[0].id != 0u);
    CHECK(fabsf(g_bug_breaches[0].anchor[0] - 250.0f) < 0.01f);
    CHECK(fabsf(g_bug_breaches[0].anchor[1] - 200.0f) < 0.01f);
    CHECK(fabsf(g_bug_breaches[0].anchor[2] - 16.8f) < 0.01f);
    CHECK(g_spawn_queue.count == 11u);
    for (unsigned q = 0; q < g_spawn_queue.count; ++q) {
        const ChaosSpawnJob* j = &g_spawn_queue.jobs[(g_spawn_queue.head + q) % UK_SPAWN_QUEUE_CAP];
        CHECK(fabsf(j->pos[2] - 16.8f) < 0.01f);
    }

    /* 3. Explicit non-march Bug order keeps its caller-supplied anchor verbatim. */
    ServiceChaosBugBreaches(game, 1);
    ChaosSpawnQueueReset(&g_spawn_queue);
    g_bug_march_proj_z = 29.5f;
    float explicit_anchor[3] = {240.0f, 200.0f, 41.25f};
    int explicit_added = ChaosDispatchDiegeticPlatoon(game, director, CHAOS_BUGS, 12, 8,
                                                      explicit_anchor, players_hill[0], 0);
    CHECK(explicit_added == 8 && g_bug_breaches[0].id != 0u);
    CHECK(fabsf(g_bug_breaches[0].anchor[2] - 41.25f) < 0.01f);

    ServiceChaosBugBreaches(game, 1);
    ChaosSpawnQueueReset(&g_spawn_queue);
    g_mock.project_anchor = saved_proj;
    memset(&g_owned_alias, 0, sizeof g_owned_alias);
    g_detected_mods_mode = prior_mode;
    hf = saved;
    ResetMissionState();
}

static void TestMissionClockChanges(void)
{
    const HfApi* saved=hf;
    uintptr_t game=(uintptr_t)g_arena_game;
    for(int scenario=0;scenario<3;++scenario){
        int d=scenario==1 ? 11 : 10;
        InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT,d);
        role=HF_SESSION_JOINER;
        game_state=HF_STATE_SHIP;
        ResetMockCountersAndModState();
        uintptr_t world=(uintptr_t)alias_world,level=(uintptr_t)alias_level;
        memcpy(g_arena_game+CD_LG_CONTEXT_RVA,&world,sizeof world);
        memcpy(alias_world+CD_LG_CONTEXT_OFF,&level,sizeof level);
        alias_level[CD_LG_DIFFICULTY_OFF]=(uint8_t)d;
        g_host_opts.loaded_from_file=1;
        g_host_opts.theater_preset=CD_THEATER_STANDARD;
        config=g_ini_config=ChaosDefaults();
        game_state=HF_STATE_MISSION;
        Seconds(5);
        ChaosSharedState st={0};
        st.magic=CHAOS_SYNC_MAGIC;st.version=CHAOS_SYNC_VERSION;
        st.host_peer=1001;st.native_faction=CHAOS_BUGS;st.landed=1;
        st.attempts=9;st.epoch=3;st.cooldown_rem_ms=24000;
        ApplySharedState(&st);
        double age=clock_state.age;
        CHECK(age>0 && g_shared_applied && clock_state.next==age+24);
        role=HF_SESSION_HOST;
        if (scenario==2) {
            /* Standard must wait even when the inherited deadline has passed. */
            alias_level[CD_LG_DIFFICULTY_OFF]=0;
            Seconds(25);
            CHECK(g_shared_applied && clock_state.age==age+25 && clock_state.next==age+24);
            CHECK(clock_state.attempts==9 && !g_transport_calls && !g_roster_calls);
            alias_level[CD_LG_DIFFICULTY_OFF]=(uint8_t)d;
            Seconds(1);
            CHECK(!g_shared_applied && config.total_cap==64 && clock_state.attempts==10);
            CHECK(clock_state.next==clock_state.age+config.cooldown);
            continue;
        }
        if (d==10) {
            g_host_opts.theater_preset=CD_THEATER_LEVEL12_ULTRAKILL;
            alias_level[CD_LG_DIFFICULTY_OFF]=0;
            Seconds(1);
            CHECK(g_shared_applied && clock_state.age==age+1 && clock_state.next==age+24);
            alias_level[CD_LG_DIFFICULTY_OFF]=(uint8_t)d;
            Seconds(1);
            CHECK(!g_shared_applied && clock_state.next==age+24 && clock_state.attempts==9);
            Seconds(21);
        } else Seconds(23);
        CHECK(host_migration_logs==1 && config.total_cap==(d==10?64:156));
        CHECK(clock_state.age==age+23 && clock_state.next==age+24 && clock_state.attempts==9);
        CHECK(!g_transport_calls && !g_roster_calls);
        Seconds(1);
        CHECK(clock_state.attempts==10 && clock_state.age==age+24);
        CHECK(!g_shared_applied);
        g_host_opts.chaos_intensity=CD_CHAOS_OFF;
        ChaosApplyEffectiveHostConfig(d,"off");
        clock_state.next=clock_state.age;
        Seconds(1);
        CHECK(!config.enabled && clock_state.attempts==11 && clock_state.next==clock_state.age+150);
        g_host_opts.chaos_intensity=CD_CHAOS_STANDARD;
        ChaosApplyEffectiveHostConfig(d,"on");
        CHECK(config.enabled && clock_state.next==clock_state.age+config.grace);
        Seconds(config.grace-1);
        CHECK(clock_state.attempts==11);
        Seconds(1);
        CHECK(clock_state.attempts==12);

        g_host_opts.theater_preset=CD_THEATER_LEVEL12_ULTRAKILL;
        ChaosApplyEffectiveHostConfig(d,"forced");
        alias_level[CD_LG_DIFFICULTY_OFF]=0;
        ChaosSyncLiveDifficultyConfig(game);
        CHECK(ChaosLiveMissionDifficulty(game)==0 && g_last_mission_live_diff==d);
        CHECK(config.total_cap==(d==10?64:156));
        float players[1][3]={{100,200,10}};
        g_ultrakill.surge_accum_s=2;
        ServiceUltrakillTheater(game,(uintptr_t)g_director_mem,CHAOS_BUGS,d,players,1,1.1f);
        CHECK(g_ultrakill.surge_accum_s==2);

        char tmp[MAX_PATH];
        CHECK(GetTempPathA(sizeof tmp,tmp) && GetTempFileNameA(tmp,"w14",0,g_host_options_path));
        CHECK(WriteTextWithMtime(g_host_options_path,
            "{\"theaterPreset\":\"level12-ultrakill\",\"targetActiveUnits\":720}",134409000000000000ULL));
        g_host_options_mtime=g_bridge_user_edit_mtime=0;
        g_host_opts.target_active_units=-1;
        options_poll=0;
        clock_state.next=clock_state.age;
        unsigned attempts=clock_state.attempts;
        Seconds(1);
        CHECK(g_host_opts.target_active_units==720 && g_last_mission_live_diff==d);
        CHECK(config.total_cap==(d==10?64:156) && config.cooldown==(d==10?25:10));
        CHECK(clock_state.attempts==attempts && clock_state.next==clock_state.age-1);
        CHECK(DeleteFileA(g_host_options_path));
        g_host_options_path[0]=0;
        alias_level[CD_LG_DIFFICULTY_OFF]=(uint8_t)d;
        Seconds(1);
        CHECK(ChaosTierTimer(g_last_mission_live_diff));
        CHECK(clock_state.attempts==attempts+1 && clock_state.next==clock_state.age+config.cooldown);

        game_state=HF_STATE_SHIP;
        Seconds(1);
        CHECK(!g_last_mission_live_diff);
        alias_level[CD_LG_DIFFICULTY_OFF]=0;
        game_state=HF_STATE_MISSION;
        Seconds(1);
        CHECK(landed && !g_last_mission_live_diff);
        clock_state.next=clock_state.age;
        double due=clock_state.next;
        attempts=clock_state.attempts;
        Seconds(2);
        CHECK(clock_state.age==due+2 && clock_state.next==due && clock_state.attempts==attempts);
    }
    D12Setup38(0);
    landed=1;
    g_host_opts.loaded_from_file=1;
    clock_state=(ChaosClock){600,605,13};
    uint32_t avatar=99;
    ChaosUpdateD12GroundGrace(game,&avatar,1);
    CHECK(g_d12_ground_grace.until==630 && clock_state.next==630);
    g_d12_cargo_slot_until[0][0]=640;
    g_d12_cargo_slot_troops[0][0]=g_d12_cargo_troops[0]=6;
    g_d12_cargo_calls[0]=1;
    g_host_opts.chaos_intensity=CD_CHAOS_OFF;
    ChaosApplyEffectiveHostConfig(12,"off");
    CHECK(!config.enabled && clock_state.age==600 && clock_state.attempts==13);
    g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
    ChaosApplyEffectiveHostConfig(12,"on");
    CHECK(config.enabled && clock_state.age==600 && clock_state.next==630 && clock_state.attempts==13);
    for(int i=0;i<29;++i) CHECK(!ChaosDue(&clock_state,&config,1,1));
    CHECK(ChaosD12GroundGraceActive(game));
    CHECK(ChaosDue(&clock_state,&config,1,1) && !ChaosD12GroundGraceActive(game));
    CHECK(!ChaosExpireD12CargoWindows(639) && g_d12_cargo_calls[0]==1);
    CHECK(ChaosExpireD12CargoWindows(640) && !g_d12_cargo_calls[0]);
    memset(&g_owned_alias,0,sizeof g_owned_alias);
    hf=saved;
    ResetMissionState();
    CHECK(!clock_state.age && !clock_state.attempts);
}

static void TestLauncherTiersAndSeats(void)
{
    CdHostOptions saved=g_host_opts;
    int previous=g_d12_config_active;
    ChaosActiveDropZone zone=g_drop_zones[0];
    g_drop_zones[0]=(ChaosActiveDropZone){.id=73};
    for (int p=CD_THEATER_STANDARD;p<=CD_THEATER_CLONE_WARS;++p) {
        g_host_opts=cd_host_options_defaults();
        g_host_opts.loaded_from_file=1;
        g_host_opts.theater_preset=(CdTheaterPreset)p;
        if (p!=CD_THEATER_STANDARD) g_host_opts.target_active_units=p==CD_THEATER_CLONE_WARS?820:720;
        for (int m=CD_CHAOS_STANDARD;m<=CD_CHAOS_CLONE_WARS;++m) {
            g_host_opts.chaos_intensity=(CdChaosIntensity)m;
            for (int seats=2;seats<=6;++seats) {
                g_drop_zones[0].expected_passengers=seats;
                CHECK(ChaosRemainingEscortSeats(73)==6-seats);
            }
            CHECK(!ChaosScaledTier(9) && !ChaosScaledTier(12));
            CHECK(ChaosScaledTier(10)==(m!=CD_CHAOS_OFF) && ChaosScaledTier(11)==(m!=CD_CHAOS_OFF));
            if (m==CD_CHAOS_OFF) continue;
            ChaosConfig a,b;
            ChaosApplyHostIntensity(&a,NULL,cd_effective_chaos_for_difficulty(&g_host_opts,10));
            b=a;
            ChaosScaleDefaults(&a,10);
            ChaosScaleDefaults(&b,11);
            CHECK(a.cooldown==25 && b.cooldown==10 && a.total_cap==64 && b.total_cap==156);
            CHECK(a.squad_size==10 && b.squad_size==10 && a.mission_budget<b.mission_budget);
            g_d12_config_active=1;
            CHECK(ChaosMountedLimit(1,0)==6 && ChaosMountedLimit(2,3)==10);
            CHECK(ChaosDrawGroup(11)==4 && ChaosDrawGroup(12)==4);
            CHECK(ChaosHullLimit(1,CHAOS_BUGS)==1 && ChaosHullLimit(0,CHAOS_BUGS)==2);
        }
        g_host_opts.loaded_from_file=0;
        CHECK(ChaosRemainingEscortSeats(73)==4 && !ChaosScaledTier(10) && !ChaosScaledTier(11));
    }
    const char json[]="{\"theaterPreset\":\"level12-ultrakill\"}";
    CHECK(cd_parse_host_options_json(json,strlen(json),&g_host_opts)==1);
    CHECK(g_host_opts.target_active_units==-1 && g_host_opts.loaded_from_file);
    for (int d=10;d<=12;++d) {
        ChaosConfig cfg;
        CdChaosIntensity intensity=cd_effective_chaos_for_difficulty(&g_host_opts,d);
        CHECK(intensity==CD_CHAOS_ULTRAKILL && ChaosTierTimer(d)==(d<12));
        ChaosApplyHostIntensity(&cfg,NULL,intensity);
        ChaosScaleDefaults(&cfg,d);
        CHECK(cfg.total_cap==(d==10?64:d==11?156:560));
        CHECK(cfg.mission_budget==(d==10?3600:d==11?10000:25000));
    }
    g_drop_zones[0]=zone;
    g_host_opts=saved;
    g_d12_config_active=previous;
}

static void TestHoverAndDefaults(void)
{
    ChaosActiveDropZone dz={0};
    float pos[3]={0,0,60};
    CHECK(!ChaosHoverReady(&dz,pos,5));
    pos[2]=25;
    CHECK(!ChaosHoverReady(&dz,pos,5.5));
    pos[2]=22;
    CHECK(!ChaosHoverReady(&dz,pos,6));
    CHECK(!ChaosHoverReady(&dz,pos,6.4));
    CHECK(ChaosHoverReady(&dz,pos,6.5));
    pos[2]=20;
    CHECK(!ChaosHoverReady(&dz,pos,7));
    pos[2]=13.5f;
    CHECK(ChaosHoverReady(&dz,pos,7.1));
    pos[2]=-2.6f;
    CHECK(!ChaosHoverReady(&dz,pos,7.2));
    pos[0]=14.1f;pos[2]=0;
    CHECK(!ChaosHoverReady(&dz,pos,7.3));
    CdHostOptions previous=g_host_opts;
    g_host_opts=cd_host_options_defaults();
    g_host_opts.loaded_from_file=1;
    g_host_opts.theater_preset=CD_THEATER_CLONE_WARS;
    ChaosConfig base=ChaosDefaults(),trial=base;
    g_host_opts.chaos_intensity=CD_CHAOS_STANDARD;
    ChaosScaleDefaults(&trial,11);
    CHECK(!memcmp(&base,&trial,sizeof base));
    g_host_opts.chaos_intensity=CD_CHAOS_OFF;
    ChaosScaleDefaults(&trial,10);
    CHECK(!memcmp(&base,&trial,sizeof base));
    g_host_opts.chaos_intensity=CD_CHAOS_TOTAL_WAR;
    ChaosScaleDefaults(&trial,10);
    CHECK(trial.cooldown==25 && trial.mission_budget==3600);
    ChaosScaleDefaults(&trial,11);
    CHECK(trial.cooldown==10 && trial.mission_budget==10000);
    g_host_opts=previous;

    /* Post-stall factory door release enforces >= 1.5s spacing from actual release */
    ChaosSpawnQueue q={0};
    for(int i=0;i<3;++i){
        ChaosSpawnJob j={0};
        j.faction=CHAOS_BOTS;
        j.delivery_kind=CHAOS_DELIVERY_OUTPOST;
        j.paced_door=1u;
        j.outpost_eid=4242u;
        j.not_before=10.0+1.5*i;
        CHECK(ChaosSpawnQueuePush(&q,&j));
    }
    ChaosSpawnJob popped={0};
    ChaosOutpostDoorTable dtbl={0};
    CHECK(ChaosSpawnQueuePopEligible(&q,1,20.0,&popped) && popped.outpost_eid==4242u);
    ChaosRecordOutpostDoorRelease(&dtbl,&q,popped.outpost_eid,20.0);
    CHECK(!ChaosSpawnQueuePopEligible(&q,1,20.0,&popped));
    CHECK(!ChaosSpawnQueuePopEligible(&q,1,21.4,&popped));
    CHECK(ChaosSpawnQueuePopEligible(&q,1,21.5,&popped) && popped.outpost_eid==4242u);
    ChaosRecordOutpostDoorRelease(&dtbl,&q,popped.outpost_eid,21.5);
    CHECK(!ChaosSpawnQueuePopEligible(&q,1,22.9,&popped));
    CHECK(ChaosSpawnQueuePopEligible(&q,1,23.0,&popped) && popped.outpost_eid==4242u);
    ChaosRecordOutpostDoorRelease(&dtbl,&q,popped.outpost_eid,23.0);
    /* Consecutive manifest on the same door after queue empties respects the 24.5s per-door deadline */
    CHECK(fabs(ChaosOutpostDoorNextAge(&dtbl,4242u)-24.5)<1e-6);
}

int main(void)
{
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    HfApi api = {0};
    api.version = 20;
    api.size = sizeof api;
    api.build_id = Build;
    api.mod_folder = Folder;
    api.log = Log;
    api.set_status = Status;
    api.subscribe = Subscribe;
    api.on_game_thread = OnTick;
    api.on = OnEvent;
    api.session = Session;
    api.game_state = GameState;
    api.read = MockRead;
    api.write = MockWrite;
    api.module_base = MockModuleBase;
    api.read_code = MockReadCode;
    api.global = MockGlobal;
    api.load_package = OwnershipLoadPackage;
    api.function = OwnershipFunction;
    api.get_live = OwnershipLive;
    api.spawn_explosion = MockSpawnExplosion;
    api.is_authority = MockIsAuthority;
    api.entity_of_network = MockEntityOfNetwork;
    hf = &api;
    ownership_test_api = &api;
    self = (HfMod*)&ownership_test_api;
    InterlockedExchange(&g_phase, PHASE_ACTIVE);

    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT, 12u);
    ResetMockCountersAndModState();
    TestLauncherTiersAndSeats();
    TestHoverAndDefaults();
    TestCoopAndSoloWaveCoalescerAndVariety53();
    TestD12NullPlanning53();
    TestCrowdedBreach75();
    TestForeignSurge76();
    TestBreachOpening79();
    TestOpeningRetirement();
    TestBugBreach4SlotCoalescing53();
    TestTouchdownEscortAndShootDownCancellation53();
    TestRetiredDispatch79();
    TestSeafPelicanPassengerHookPassthrough53();
    TestPhysicalOutpostAndTelemetry53();
    TestSoloBotOutpost78();
    TestSoloBotOutpostCache();
    TestRemoteMarchWork();
    CHECK(!TestSingleWarpFit(12));
    TestWarpEscortArrival();
    CHECK(!TestCrowdedWarpPromotion(12));
    int surge_miss=TestSingleWarpFit(11);
    int march_miss=TestCrowdedWarpPromotion(11);
    CHECK(!surge_miss && !march_miss);
    TestUnresolvedBugTopUp();
    TestExhaustedOpeningProbes();
    TestBugTicket(11,CD_MODE_CLONES);TestBugTicket(11,CD_MODE_EMPIRE);
    TestSoloBugRing(12u,CD_MODE_CLONES);
    TestSoloBugRing(11u,CD_MODE_CLONES);
    TestSoloBugRing(11u,CD_MODE_EMPIRE);
    TestRespawnGracePendingTransportRetirement();
    TestAbortedDispatchDoesNotLeakInflightCache64();
    TestTier11LiveD12ForeignSpareEscort();
    TestPromotedBugMarchProjectsGroundAnchor();
    TestMissionClockChanges();
    printf("PASS %u " CHAOS_MOD_VERSION " diegetic spawn delivery and physical source checks\n", checks);
    return 0;
}

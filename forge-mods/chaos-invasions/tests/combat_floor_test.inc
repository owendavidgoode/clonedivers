/* SDK 20 relocated 4,096-slot table over the fixture's 0xF50000-byte
 * arena. A stock 2,048-slot table can never meet the >2400-free gate. */
static void CombatLayout(int enable)
{
    const uint32_t rvas[] = {CD_EM_SITE_REC8_RVA, CD_EM_SITE_REC1_RVA, CD_EM_SITE_CNT1_RVA, CD_EM_SITE_CNT2_RVA};
    uint8_t sites[][7] = {{0x48,0x8D,0x80}, {0x49,0x8D,0x85}, {0x8B,0xD0,0xBA}, {0xF3,0,0x3D}};
    uint32_t values[] = {UK_EM_DESCRIPTORS_OFF/8, UK_EM_DESCRIPTORS_OFF, 4096, 4096};
    for (int i=0; i<4; ++i) {
        memcpy(sites[i]+3, &values[i], 4);
        if (!enable) memset(sites[i],0,7);
        memcpy(g_arena_game+rvas[i], sites[i], 7);
    }
    g_em_snap.valid = 0;
}

static void CombatSetupOn(uintptr_t game,int tier,int pack,int native)
{
    FullAliasSetup(native);
    alias_level[CD_LG_DIFFICULTY_OFF] = (uint8_t)tier;
    g_host_opts.loaded_from_file = 1;
    g_host_opts.chaos_intensity = CD_CHAOS_TOTAL_WAR;
    g_host_opts.theater_preset = CD_THEATER_CLONE_WARS;
    g_detected_mods_mode = g_host_opts.active_mode = pack ? CD_MODE_EMPIRE : CD_MODE_CLONES;
    g_normal_population_dispatch = 0;
    g_last_mission_live_diff = 0; /* Reapply the selected launcher profile even at D11. */
    CHECK(ChaosSyncLiveDifficultyConfig(game));
    SeedFairTiePrimaryDescriptors(native,12);
    D12HealthMap38();
    CombatLayout(1);
}

static void CombatSetup(uintptr_t game,int tier,int pack)
{
    CombatSetupOn(game,tier,pack,CHAOS_SQUIDS);
}

static void TestCombatPacing102(void)
{
    const HfApi *saved = hf;
    CdActiveMode mode = g_detected_mods_mode;
    unsigned before = checks;
    int fury[3] = {14,17,74}, due[3] = {11,0,0};
    CHECK(ChaosCombatRoom(12,590,3150,105,due)==16);
    CHECK(!ChaosCombatLaneRoom(12,0,2,fury,due,16));
    CHECK(ChaosCombatLaneRoom(12,0,1,fury,due,16)==16);
    CHECK(ChaosCombatLaneRoom(12,2,2,fury,due,16)==16);
    CHECK(!ChaosForeignRoom(109,1,16) && !ChaosForeignRoom(111,0,16));
    CHECK(ChaosForeignRoom(100,3,16)==7 && !ChaosForeignRoom(0,-1,16));
    int growing[3] = {30,24,58}, booked[3] = {0,0,0};
    CHECK(ChaosCombatLaneRoom(12,0,2,growing,booked,16)==8); /* 66/120 */
    booked[2]=8;
    CHECK(!ChaosCombatLaneRoom(12,0,2,growing,booked,16));
    int remote[3] = {7,8,69}, empty[3] = {0};
    CHECK(!ChaosCombatLaneRoom(12,0,2,remote,empty,16));
    CHECK(ChaosCombatLaneRoom(12,0,2,empty,empty,16)==16);
    CHECK(ChaosCombatLaneRoom(11,1,2,empty,empty,10)==10);
    CHECK(!ChaosCombatLaneRoom(10,0,2,empty,empty,16));
    int sparse[3] = {32,14,16};
    CHECK(!ChaosTierSurplus(11,sparse,55,0,10));
    CHECK(ChaosTierSurplus(11,sparse,55,1,10));
    CHECK(!ChaosTierSurplus(11,sparse,30,1,10));
    CHECK(!ChaosTierSurplus(10,sparse,55,1,10) && !ChaosTierSurplus(12,sparse,55,1,10));
    CHECK(!ChaosCarrierWaiting(61,-1000,-1000));
    CHECK(ChaosCarrierWaiting(89.999,60,60) && !ChaosCarrierWaiting(90,60,60));
    CHECK(ChaosCarrierWaiting(79.999,30,60) && !ChaosCarrierWaiting(80,30,60));
    CHECK(ChaosCarrierWaiting(74.999,-1000,60) && !ChaosCarrierWaiting(75,-1000,60));

    uintptr_t game=(uintptr_t)g_arena_game, dir=(uintptr_t)g_director_mem, em=0;
    const float p[4][3]={{100,100,20}}, nearpos[3]={140,100,20};
    uint32_t avatar=77;
    for (int tier=11;tier<=12;++tier) {
        CombatSetupOn(game,tier,0,CHAOS_BOTS);
        for (int i=1;i<=12;++i) FixtureTransform(74000u+i,nearpos);
        clock_state.age=0;
        ChaosUpdateD12GroundGrace(game,&avatar,1);
        for (int gap=1;gap<8;++gap) {
            clock_state.age=560+gap*2;
            D12SampleFront(game,0,p,1);
            CHECK(ChaosFrontCurrent(tier));
            g_front.active[0]=ChaosCombatFloor(tier)-gap;
            CHECK(!ServiceCombatFloor(game,dir,0,11,p,&avatar,1));
            CHECK(g_front.next_offer==clock_state.age+2 && !g_front.next_log);
            CHECK(!g_transport_calls && !g_spawn_queue.count);
        }
        ResetMissionState();
        CombatLayout(0);
        hf=saved;
        g_detected_mods_mode=mode;
    }

    /* The fixture's transform cache holds 32 entities. Replay the sampled
     * 105-hostile front directly after qualifying the live SDK table. */
    CombatSetupOn(game,12,0,CHAOS_BOTS);
    for (int i=1;i<=12;++i) FixtureTransform(74000u+i,nearpos);
    clock_state.age=0;
    ChaosUpdateD12GroundGrace(game,&avatar,1);
    clock_state.age=590;
    D12SampleFront(game,0,p,1);
    CHECK(ChaosFrontCurrent(12) && D12OwnedScope(game));
    CHECK(ReadPtr(game+CHAOS_ENCOUNTER_RVA,&em));
    WriteU32(em+0x918,8u);
    /* Distant actors count toward the world ceiling even on an otherwise
     * empty local front. A final booked seat uses the last unit of room. */
    int world[3]={14,17,109}, one[3]={0,0,1};
    g_floor_dispatch=1;
    CHECK(D12EffectiveRatioRoom(0,world,world,empty,2)==1);
    CHECK(!D12EffectiveRatioRoom(0,world,world,one,2));
    g_floor_dispatch=0;
    g_tracker.reserved[0]=11;
    memcpy(g_front.active,fury,sizeof fury);
    CHECK(!ChaosPeekD12FactionRoom(game,dir,2,16));
    CHECK(!ServiceCombatFloor(game,dir,0,11,p,&avatar,1));
    CHECK(!g_spawn_queue.count && !g_bug_breaches[0].id && !g_transport_calls);
    CHECK(g_front.next_offer==592 && !g_floor_dispatch);
    /* Opening the other lane delivers one hull and retains every booked
     * seat past touchdown and the shorter planning timeout. */
    clock_state.age=592;
    WriteU32(em+0x918,0u);
    D12SampleFront(game,0,p,1);
    memcpy(g_front.active,fury,sizeof fury);
    g_fire_sync_transport_onspawn=1;
    CHECK(ServiceCombatFloor(game,dir,0,11,p,&avatar,1)>0);
    CHECK(g_transport_calls==1 && g_last_ship==CHAOS_ENTITY_WARPSHIP);
    CHECK(!g_d12_cargo_calls[0] && g_d12_cargo_calls[1]==1 && !g_bug_breaches[0].id);
    unsigned held=g_d12_cargo_troops[1];
    CHECK(held && held<=6 && g_d12_cargo_slot_until[1][0]==652);
    clock_state.age=615;
    D12SampleFront(game,0,p,1);
    CHECK(ChaosDeferCarrierProbe(game,1));
    g_front.facilities=1u<<1;
    CHECK(!ChaosDeferCarrierProbe(game,1));
    g_front.facilities=0;
    clock_state.age=622;
    D12SampleFront(game,0,p,1);
    CHECK(!ChaosDeferCarrierProbe(game,1));
    CHECK(!ChaosExpireD12CargoWindows(651.99) && g_d12_cargo_troops[1]==held);
    CHECK(g_pending.active && g_pending.is_transport && g_pending.faction==1);
    CHECK(!ChaosExpireD12CargoWindows(652) && g_d12_cargo_troops[1]==held);
    g_pending.active=0; /* manifest settled */
    CHECK(ChaosExpireD12CargoWindows(652) && !g_d12_cargo_troops[1] && !g_d12_cargo_calls[1]);
    ResetMissionState();
    CombatLayout(0);
    hf=saved;
    g_detected_mods_mode=mode;
    /* Empire's unscaled pack allows two Bot ships by default. On a
     * sampled Bug front the first wave must still leave another slot. */
    CombatSetupOn(game,12,1,CHAOS_BUGS);
    g_host_opts.loaded_from_file=0;
    g_has_session_config=0;
    for (int i=1;i<=12;++i) FixtureTransform(74000u+i,nearpos);
    clock_state.age=0;
    ChaosUpdateD12GroundGrace(game,&avatar,1);
    clock_state.age=456;
    g_fire_sync_transport_onspawn=1;
    CHECK(!ChaosWarTier() && ChaosHullLimit(1,CHAOS_BUGS)==2);
    CHECK(ServiceCombatFloor(game,dir,2,11,p,&avatar,1)>0);
    CHECK(g_transport_calls==1 && g_d12_cargo_calls[0]==1 && g_d12_cargo_slot_until[0][0]==516);
    clock_state.age=470;
    D12SampleFront(game,2,p,1);
    CHECK(ChaosDeferCarrierProbe(game,0) && ChaosDeferCarrierProbe(game,1));
    clock_state.next=482;
    CHECK(!ChaosDispatchDiegeticPlatoonCore(game,dir,0,12,8,NULL,0,p,&avatar,1,NULL,NULL,1,1));
    CHECK(clock_state.next==472);
    clock_state.next=482;
    CHECK(!ChaosDispatchDiegeticPlatoonCore(game,dir,0,12,8,NULL,0,p,&avatar,1,NULL,NULL,1,0));
    CHECK(clock_state.next==482);
    clock_state.age=471;
    CHECK(ChaosDeferCarrierProbe(game,0) && !ChaosDeferCarrierProbe(game,1));
    clock_state.age=472;
    CHECK(!ChaosFrontCurrent(12) && !ChaosDeferCarrierProbe(game,0)); /* stale sample */
    ResetMissionState();
    CombatLayout(0);
    hf=saved;
    g_detected_mods_mode=mode;
    printf("PASS %u combat pacing checks, Fury-I and Empire replay, full cargo escrow and sub-batch holds\n",checks-before);
}

static void TestCombatFloor(void)
{
    TestCombatPacing102();
    unsigned before = checks;
    int due[3] = {0};
    CHECK(!ChaosCombatRoom(10,120,3150,0,due));
    CHECK(!ChaosCombatRoom(12,59.999,3150,0,due));
    CHECK(!ChaosCombatRoom(12,NAN,3150,0,due));
    CHECK(!ChaosCombatRoom(12,60,2400,0,due));
    CHECK(!ChaosCombatRoom(12,60,2401,0,due));
    CHECK(!ChaosCombatRoom(11,60,2401,0,due));
    CHECK(ChaosCombatRoom(12,60,2402,0,due) == 1);
    CHECK(ChaosCombatRoom(12,60,2417,0,due) == 16);
    CHECK(ChaosCombatRoom(11,60,2411,0,due) == 10);
    due[0] = 10;
    CHECK(ChaosCombatRoom(11,70,2500,61,due) == 1);
    CHECK(!ChaosCombatRoom(12,90,3150,122,due));
    due[0] = 3;
    CHECK(ChaosCombatRoom(11,66,2409,13,due) == 5); /* 2409 - (2400 + 1 portal + 3 queued) == 5 (< 8 breach min) */
    CHECK(ChaosCombatRoom(11,66,2412,13,due) == 8); /* 2412 - (2400 + 1 portal + 3 queued) == 8 */
    due[0] = 0;
    CHECK(ChaosCombatRoomFor(12,136,2401,6,due,0u,0u) == 1); /* Final popped passenger charges 0 extra portals */

    const HfApi *saved = hf;
    CdActiveMode mode = g_detected_mods_mode;
    for (int coop=0; coop<2; ++coop)
    for (int tier=11; tier<=12; ++tier) for (int pack=0; pack<2; ++pack) {
        uintptr_t game = (uintptr_t)g_arena_game, dir = (uintptr_t)g_director_mem;
        CombatSetup(game,tier,pack);
        uint32_t avatar = 77;
        const float p[4][3] = {{100,100,20}, {800,100,20}};
        const float inside[3] = {215,100,20}, edge[3] = {360,100,20}, outside[3] = {360.1f,100,20};
        const float other[3] = {600,100,20};
        for (int j=1; j<=12; ++j) FixtureTransform(74000u+j,inside);
        FixtureTransform(74001,edge);
        FixtureTransform(74002,outside);
        FixtureTransform(74003,other);
        uint8_t *base = g_emgr_mem + UK_EM_DESCRIPTORS_OFF;
        uint64_t ally = UINT64_C(0x14453B8FCB040099), ship = CHAOS_ENTITY_WARPSHIP;
        memcpy(base + 4*UK_EM_DESCRIPTOR_STRIDE,&ally,8);
        memcpy(base + 7*UK_EM_DESCRIPTOR_STRIDE,&ship,8);
        d12_health38[4][0x19c] = 2;
        ++d12_generations38[74006];
        clock_state.age = 0;
        ChaosUpdateD12GroundGrace(game,&avatar,1);
        clock_state.age = 59.5;
        CHECK(!ServiceCombatFloor(game,dir,1,11,p,&avatar,1));
        clock_state.age = 61;
        D12SampleFront(game,1,p,2);
        CHECK(g_front.qualified && g_front.active[1]==7 && g_front.nearby==5 && !g_front.unlocated);
        CHECK(g_em_snap.em_cap==4096 && g_em_snap.walking_ai_slots>7 && g_em_snap.free_slots>2400);
        CHECK(!g_front.active[0] && !g_front.active[2]);
        CHECK(!ServiceCombatFloor(game,dir,1,11,p,&avatar,0));
        g_world_quiet = 1;
        CHECK(!ServiceCombatFloor(game,dir,1,11,p,&avatar,1));
        g_world_quiet = 0;
        g_mission_closed = 1;
        CHECK(!ServiceCombatFloor(game,dir,1,11,p,&avatar,1));
        g_mission_closed = 0;
        role = HF_SESSION_JOINER;
        CHECK(!ServiceCombatFloor(game,dir,1,11,p,&avatar,1));
        role = coop ? HF_SESSION_HOST : HF_SESSION_SOLO;
        g_coop_seen_in_mission = coop;
        CHECK(!g_spawn_queue.count && !g_transport_calls);

        /* Match 19:13Z. Keep the ships busy and leave only a sparse
         * local native squad. The accepted breach must survive drain. */
        clock_state.age = 130;
        uintptr_t encounter = 0;
        CHECK(ReadPtr(game + CHAOS_ENCOUNTER_RVA, &encounter));
        WriteU32(encounter+0x918,8u);
        D12SampleFront(game,1,p,1);
        CHECK(g_front.active[1]==6 && g_front.nearby==5);
        if (tier==12) CHECK(D12RatioAdmission(game,2,16)==1);
        g_em_snap.free_slots = 2400;
        CHECK(!ServiceCombatFloor(game,dir,1,11,p,&avatar,1));
        clock_state.age += 2;
        D12SampleFront(game,1,p,1);
        g_em_snap.walking_ai_slots = 180; /* D11 owned cap must not include the distant garrison */
        int n = ServiceCombatFloor(game,dir,1,11,p,&avatar,1);
        CHECK(n>=8 && g_spawn_queue.count==(unsigned)n && !g_transport_calls);
        CHECK(g_bug_breaches[0].id && !g_floor_dispatch);
        for (unsigned i=0; i<g_spawn_queue.count; ++i) {
            const ChaosSpawnJob *job = &g_spawn_queue.jobs[(g_spawn_queue.head+i)%UK_SPAWN_QUEUE_CAP];
            CHECK(job->combat_floor && job->delivery_kind==CHAOS_DELIVERY_BREACH &&
                  job->breach_id==g_bug_breaches[0].id);
        }
        CHECK(!ServiceCombatFloor(game,dir,1,11,p,&avatar,1));
        clock_state.age += 1;
        D12SampleFront(game,1,p,1);
        unsigned calls = g_roster_calls;
        DrainTheaterSpawnQueue(game,dir);
        CHECK(g_roster_calls > calls && g_roster_calls-calls <= UK_MAX_SPAWNS_PER_FRAME);
        CHECK(!g_delivery_stats.visible_bare_ground);
        CHECK(g_spawn_queue.count>0);
        clock_state.age += 4;
        D12SampleFront(game,1,p,1);
        g_em_snap.free_slots = 2400;
        calls = g_roster_calls;
        DrainTheaterSpawnQueue(game,dir);
        CHECK(g_roster_calls==calls);
        HfStratagemEvent event = {0};
        event.info.size = sizeof event;
        event.type = HF_STRATAGEM_OIL_RIG_EXTRACT;
        OnExtractionBeacon(self,&event.info,NULL);
        CHECK(!g_extraction);
        event.type = HF_STRATAGEM_EMERGENCY_EXTRACTION_BEACON;
        OnExtractionBeacon(self,&event.info,NULL);
        calls = g_roster_calls;
        clock_state.age += 9;
        DrainTheaterSpawnQueue(game,dir);
        CHECK(g_extraction && g_roster_calls == calls && !ServiceCombatFloor(game,dir,1,11,p,&avatar,1));
        ResetMissionState();
        CHECK(!g_extraction && !g_front.qualified);

        /* The next mission can use a native carrier on an empty front. */
        CombatSetup(game,tier,pack);
        for(int i=1;i<=12;i++) FixtureTransform(74000u+i,other);
        role=coop?HF_SESSION_HOST:HF_SESSION_SOLO;
        g_coop_seen_in_mission=coop;
        clock_state.age=0;
        ChaosUpdateD12GroundGrace(game,&avatar,1);
        clock_state.age=130;
        g_fire_sync_transport_onspawn=1;
        CHECK(ServiceCombatFloor(game,dir,1,11,p,&avatar,1)>0);
        CHECK(!g_front.active[1] && g_transport_calls && g_last_ship==CHAOS_ENTITY_WARPSHIP);
        CHECK(!g_bug_breaches[0].id && !g_floor_dispatch);
        HfSpawnEvent pelican = {0};
        pelican.info.size=sizeof pelican;
        pelican.resource=CHAOS_EXTRACTION_PELICAN;
        pelican.entity=91121;
        OnSpawn(self,&pelican.info,NULL);
        CHECK(g_extraction);
        ResetMissionState();
        CombatLayout(0);
        hf = saved;
        g_detected_mods_mode = mode;
    }
    /* Through Tick, hold the ordinary timer until 62s and close the ship
     * lane. D11 must preserve the next full wave even with a six-second
     * cooldown between top-ups. D12 keeps a three-second stagger. */
    for (int tier=11; tier<=12; ++tier) for (int pack=0; pack<2; ++pack) {
        uintptr_t game = (uintptr_t)g_arena_game, encounter = 0;
        CombatSetup(game,tier,pack);
        const float nearby[3] = {110,100,20};
        for (int i=1; i<=12; ++i) FixtureTransform(74000u+i,nearby);
        CHECK(ReadPtr(game + CHAOS_ENCOUNTER_RVA,&encounter));
        WriteU32(encounter + 0x918,8u);
        clock_state.age = 0;
        landed = 0;
        Tick(self,.1f,NULL);
        clock_state.age = 59;
        clock_state.next = 62;
        Tick(self,.1f,NULL);
        CHECK(!g_front.next_offer && !g_spawn_queue.count);
        clock_state.age = 61;
        Tick(self,.1f,NULL);
        CHECK(g_front.qualified && g_front.active[1]==12 && !g_transport_calls);
        CHECK(g_spawn_queue.count==(tier==11 ? 10u : 16u) &&
              g_spawn_queue.jobs[g_spawn_queue.head].combat_floor);
        CHECK(clock_state.next==(tier==11 ? 62.0 : 64.0));
        CHECK(g_front.next_offer==(tier==11 ? 67.0 : 64.0));
        ResetMissionState();
        CombatLayout(0);
        hf = saved;
        g_detected_mods_mode = mode;
    }
    /* Boundary regressions:
     * 1) D11 queued-passenger slot accounting: 2,417 initial free slots admits a 10-passenger breach (1 portal -> 2,416).
     *    After 7 spawn and 3 remain queued (2,409 free), a second breach at +6s sees only 5 free slots after reserving
     *    the 3 queued passengers + 1 portal and is refused (0 overbooked/discarded passengers). With 2,420 initial free
     *    slots (2,412 free with 3 queued), a second 8-passenger breach is admitted and all 18 passengers drain cleanly.
     * 2) D12 final-passenger drain without double portal charge: 2,409 initial free slots admits an 8-passenger breach
     *    when ordinary ratio entitlement is exhausted; at 2,401 free before the 8th passenger, drain admits the final
     *    passenger without charging a second portal. */
    for (int sub = 0; sub < 3; ++sub) {
        int tier = sub == 2 ? 12 : 11;
        uint32_t target_initial_free = sub == 0 ? 2417u : sub == 1 ? 2420u : 2409u;
        uintptr_t game = (uintptr_t)g_arena_game, dir = (uintptr_t)g_director_mem, encounter = 0;
        CombatSetup(game, tier, 0);
        uint32_t avatar = 77;
        const float p[4][3] = {{100, 100, 20}};
        const float inside[3] = {215, 100, 20};
        /* Leave only 2 live native Squids so D12 ordinary foreign ratio entitlement (known/2 == 1) is exhausted after passenger #1. */
        for (int j = 1; j <= 12; ++j) {
            FixtureTransform(74000u + j, inside);
            if (j > 2) ++d12_generations38[74000u + j];
        }
        CHECK(ReadPtr(game + CHAOS_ENCOUNTER_RVA, &encounter));
        WriteU32(encounter + 0x918, 8u);
        role = HF_SESSION_SOLO;
        g_coop_seen_in_mission = 0;
        clock_state.age = 0.0;
        ChaosUpdateD12GroundGrace(game, &avatar, 1);
        clock_state.age = 61.0;
        D12SampleFront(game, 1, p, 1);
        CHECK(g_front.qualified && g_em_snap.free_slots > target_initial_free);
        uint32_t pad_needed = g_em_snap.free_slots - target_initial_free;
        uint8_t* desc_base = g_emgr_mem + UK_EM_DESCRIPTORS_OFF;
        uint64_t prop_res = CHAOS_ENTITY_WARPSHIP;
        uint32_t padded = 0;
        for (uint32_t slot = 900u; slot < 4096u && padded < pad_needed; ++slot) {
            uint64_t cur_r = 0;
            uint32_t cur_e = 0;
            memcpy(&cur_r, desc_base + (size_t)slot * UK_EM_DESCRIPTOR_STRIDE, 8);
            memcpy(&cur_e, desc_base + (size_t)slot * UK_EM_DESCRIPTOR_STRIDE + 8u, 4);
            if (!cur_r && !cur_e) {
                uint32_t eid = 95000u + padded++;
                memcpy(desc_base + (size_t)slot * UK_EM_DESCRIPTOR_STRIDE, &prop_res, 8);
                memcpy(desc_base + (size_t)slot * UK_EM_DESCRIPTOR_STRIDE + 8u, &eid, 4);
            }
        }
        CHECK(padded == pad_needed);
        g_em_snap.valid = 0;
        clock_state.age = 62.5;
        D12SampleFront(game, 1, p, 1);
        CHECK(g_em_snap.free_slots == target_initial_free);

        g_mock_return_roster_entities = 1;
        g_mock_roster_emit_sync_callback = 1;
        g_mock_roster_entity_count = 0;
        unsigned start_calls = g_roster_calls;

        int first_n = ServiceCombatFloor(game, dir, 1, 11, p, &avatar, 1);
        int expected_first = sub == 2 ? 8 : 10;
        CHECK(first_n == expected_first && g_spawn_queue.count == (unsigned)expected_first);
        /* Materialize the breach portal's 1 descriptor in g_emgr_mem to match live engine entity allocation. */
        {
            uint32_t portal_eid = g_bug_breaches[0].portal;
            uint64_t portal_res = CHAOS_ENTITY_WARPSHIP;
            memcpy(desc_base + 899u * UK_EM_DESCRIPTOR_STRIDE, &portal_res, 8);
            memcpy(desc_base + 899u * UK_EM_DESCRIPTOR_STRIDE + 8u, &portal_eid, 4);
        }

        if (sub < 2) {
            /* Drain waves 0 and 1 at +4.0s (7 of 10 passengers, <=2/frame); 3 wave-2 passengers remain queued until +6.8s. */
            clock_state.age = 66.5;
            for (int step = 0; step < 5; ++step) DrainTheaterSpawnQueue(game, dir);
            CHECK(g_roster_calls - start_calls == 7u && g_spawn_queue.count == 3u);
            clock_state.age = 68.5; /* >= g_front.next_offer (68.5), while wave-2 (69.3) is still queued */
            g_em_snap.valid = 0;
            D12SampleFront(game, 1, p, 1);
            CHECK(g_em_snap.free_slots == target_initial_free - 1u - 7u);
            int second_n = ServiceCombatFloor(game, dir, 1, 11, p, &avatar, 1);
            if (sub == 0) {
                CHECK(second_n == 0 && g_spawn_queue.count == 3u);
            } else {
                CHECK(second_n == 8 && g_spawn_queue.count == 11u);
                uint32_t portal2_eid = g_bug_breaches[1].portal ? g_bug_breaches[1].portal : 94998u;
                memcpy(desc_base + 898u * UK_EM_DESCRIPTOR_STRIDE, &prop_res, 8);
                memcpy(desc_base + 898u * UK_EM_DESCRIPTOR_STRIDE + 8u, &portal2_eid, 4);
            }
            for (int step = 0; step < 16 && g_spawn_queue.count > 0; ++step) {
                clock_state.age += 1.8;
                g_em_snap.valid = 0;
                D12SampleFront(game, 1, p, 1);
                DrainTheaterSpawnQueue(game, dir);
            }
            unsigned expected_total = sub == 0 ? 10u : 18u;
            CHECK(g_spawn_queue.count == 0u && g_roster_calls - start_calls == expected_total);
        } else {
            /* D12 8-passenger breach from 2,409 initial free slots (waves of 3, 3, 2): drain waves 0 & 1 (6 passengers -> 2,402 free),
             * then wave 2 drains #7 (leaving 2,401 free) and #8 (final passenger -> 2,400 free) without charging a second portal! */
            for (int step = 0; step < 16 && g_spawn_queue.count > 0; ++step) {
                clock_state.age += 1.8;
                g_em_snap.valid = 0;
                D12SampleFront(game, 1, p, 1);
                if (g_spawn_queue.count == 2u) CHECK(g_em_snap.free_slots == 2402u);
                DrainTheaterSpawnQueue(game, dir);
            }
            CHECK(g_spawn_queue.count == 0u && g_roster_calls - start_calls == 8u);
            g_em_snap.valid = 0;
            clock_state.age += 1.2;
            D12SampleFront(game, 1, p, 1);
            CHECK(g_em_snap.free_slots == 2400u);

            /* 3) Mixed visible carrier + D12 escort regression:
             *    With 2,406 free slots, a visible carrier in g_em_snap, 5 reserved passengers (both g_tracker.reserved and
             *    g_pending.squad_size == 5), and 1 eligible D12 combat_floor escort when ordinary ratio entitlement is
             *    exhausted, ChaosFrontCommittedSlots charges 5 (not 11) after popping the escort, allowing it to drain! */
            for (uint32_t free_idx = 0; free_idx < 6u; ++free_idx) {
                memset(desc_base + (size_t)(900u + free_idx) * UK_EM_DESCRIPTOR_STRIDE, 0, UK_EM_DESCRIPTOR_STRIDE);
            }
            const float hover_pt[3] = {160.0f, 100.0f, 22.0f};
            const float lz_pt[3] = {160.0f, 100.0f, 20.0f};
            uint32_t vis_ship_eid = 77701u;
            uint64_t vis_ship_res = CHAOS_ENTITY_DROPSHIP;
            FixtureTransform(vis_ship_eid, hover_pt);
            /* Reuse one occupied prop slot for the visible carrier so total free_slots becomes 2,406. */
            memcpy(desc_base + 906u * UK_EM_DESCRIPTOR_STRIDE, &vis_ship_res, 8);
            memcpy(desc_base + 906u * UK_EM_DESCRIPTOR_STRIDE + 8u, &vis_ship_eid, 4);
            ChaosActiveDropZone* dz = ChaosOpenDropZone(CHAOS_BOTS, vis_ship_eid, 5u, lz_pt, p[0]);
            CHECK(dz != NULL && dz->ship_bound == 1u);
            dz->touchdown_verified = 1u;
            dz->touchdown_age = clock_state.age;
            ChaosTrackerReserveWave(&g_tracker, CHAOS_BOTS, 5);
            memset(&g_pending, 0, sizeof g_pending);
            g_pending.active = 1;
            g_pending.is_transport = 1;
            g_pending.faction = CHAOS_BOTS;
            g_pending.difficulty = 12;
            g_pending.squad_size = 5;
            g_pending.drop_zone_ids[0] = dz->id;
            g_pending.ship_entity = vis_ship_eid;

            g_floor_dispatch = 1;
            int escort_row = 0;
            int eq = ChaosEnqueueSpecificDiegeticJobs(CHAOS_BOTS, &escort_row, 1, 0x3Cu, lz_pt, p[0],
                                                      0u, 0u, CHAOS_DELIVERY_DROPZONE_ESCORT, 0u,
                                                      dz->id, clock_state.age);
            g_floor_dispatch = 0;
            CHECK(eq == 1 && g_spawn_queue.count == 1u);

            clock_state.age += 1.2;
            g_em_snap.valid = 0;
            D12SampleFront(game, 1, p, 1);
            CHECK(g_em_snap.free_slots == 2406u);
            uint32_t pre_pop_committed = 0u;
            CHECK(ChaosFrontCommittedSlots(1, &pre_pop_committed) && pre_pop_committed == 6u);
            unsigned before_escort = g_roster_calls;
            DrainTheaterSpawnQueue(game, dir);
            CHECK(g_spawn_queue.count == 0u && g_roster_calls == before_escort + 1u);
            g_em_snap.valid = 0;
            clock_state.age += 1.2;
            D12SampleFront(game, 1, p, 1);
            CHECK(g_em_snap.free_slots == 2405u);
        }

        g_mock_return_roster_entities = 0;
        g_mock_roster_emit_sync_callback = 0;
        g_mock_roster_entity_count = 0;
        ResetMissionState();
        CombatLayout(0);
        hf = saved;
        g_detected_mods_mode = mode;
    }
    memset(&g_owned_alias,0,sizeof g_owned_alias);
    printf("PASS %u combat floor checks, both packs, live 260m count, busy carrier to breach and extraction\n",checks-before);
}

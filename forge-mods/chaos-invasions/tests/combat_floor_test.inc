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

static void CombatSetup(uintptr_t game,int tier,int pack)
{
    FullAliasSetup(CHAOS_SQUIDS);
    alias_level[CD_LG_DIFFICULTY_OFF] = (uint8_t)tier;
    g_host_opts.loaded_from_file = 1;
    g_host_opts.chaos_intensity = CD_CHAOS_TOTAL_WAR;
    g_host_opts.theater_preset = CD_THEATER_CLONE_WARS;
    g_detected_mods_mode = g_host_opts.active_mode = pack ? CD_MODE_EMPIRE : CD_MODE_CLONES;
    g_normal_population_dispatch = 0;
    g_last_mission_live_diff = 0; /* Reapply the selected launcher profile even at D11. */
    CHECK(ChaosSyncLiveDifficultyConfig(game));
    SeedFairTiePrimaryDescriptors(CHAOS_SQUIDS,12);
    D12HealthMap38();
    CombatLayout(1);
}

static void TestCombatFloor(void)
{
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
    due[0] = 0;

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
    memset(&g_owned_alias,0,sizeof g_owned_alias);
    printf("PASS %u combat floor checks, both packs, live 260m count, busy carrier to breach and extraction\n",checks-before);
}

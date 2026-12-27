/* Repeat the live 49/0/0 map census with a subset inside the squad's
 * battle ring. D12 uses combat tech 11 on all three home worlds. */
static void TestOpening253(void)
{
    const HfApi *saved=hf;
    CdActiveMode mode=g_detected_mods_mode;
    unsigned before=checks;
    for (int pack=0;pack<2;++pack) for (int native=0;native<3;++native) {
        FullAliasSetup(native);
        uintptr_t game=(uintptr_t)g_arena_game, dir=(uintptr_t)g_director_mem;
        alias_level[CD_LG_DIFFICULTY_OFF]=12;
        g_host_opts.loaded_from_file=1;
        g_host_opts.chaos_intensity=CD_CHAOS_TOTAL_WAR;
        g_host_opts.theater_preset=CD_THEATER_CLONE_WARS;
        g_detected_mods_mode=g_host_opts.active_mode=pack?CD_MODE_EMPIRE:CD_MODE_CLONES;
        CHECK(ChaosSyncLiveDifficultyConfig(game));
        config.air_runs_enabled=0;
        config.atte_walker_support=0;
        SeedFairTiePrimaryDescriptors(native,49);
        D12HealthMap38();
        uint32_t avatar=77;
        float p[4][3]={{100,100,20}}, nearpos[3]={220,100,20}, farpos[3]={492,100,20};
        for (unsigned j=1;j<=28;++j) FixtureTransform(74000u+j,j<=24?nearpos:farpos);
        clock_state.age=0;
        ChaosUpdateD12GroundGrace(game,&avatar,1);
        CHECK(ChaosD12GroundGraceActive(game));
        clock_state.age=30.002;
        ChaosRefreshEmSnapshot(game,clock_state.age);
        D12SampleFront(game,native,p,1);
        CHECK(D12Opening(native) && g_front.nearby==24);
        CHECK(!ChaosD12GroundGraceActive(game) && D12OwnedScope(game));
        int a=(native+1)%3,b=(native+2)%3;
        for (int count=20;count<=24;++count)
            CHECK(ChoosePhysicalTheaterPopulationFaction(game,native,11,count)==native);
        CHECK(!D12RatioAdmission(game,a,24) && !D12RatioAdmission(game,b,24));
        CHECK(!ChaosPeekD12FactionRoom(game,dir,a,24) && !ChaosPeekD12FactionRoom(game,dir,b,24));
        CHECK(D12RatioAdmission(game,native,12)==12);
        clock_state.age=60.1;
        CHECK(!D12RatioAdmission(game,a,24)); /* stale */
        D12SampleFront(game,native,p,1);
        CHECK(D12RatioAdmission(game,a,24)==6 && D12RatioAdmission(game,b,24)==6);
        g_tracker.reserved[a]=4;
        CHECK(D12RatioAdmission(game,a,24)==2);
        g_tracker.reserved[a]=0;
        role=HF_SESSION_HOST;
        CHECK(D12RatioAdmission(game,a,24)==6 && D12RatioAdmission(game,b,24)==6);
        role=HF_SESSION_SOLO;g_coop_seen_in_mission=0;
        clock_state.age=130;
        for(unsigned i=1;i<=24;++i) FixtureTransform(74000+i,farpos);
        D12SampleFront(game,native,p,1);
        CHECK(!g_front.nearby && !D12RatioAdmission(game,a,24));
        CHECK(ChoosePhysicalTheaterPopulationFaction(game,native,11,24)==native);
        CHECK(ChaosTierChoice(11,native,-1,1)==native);
        if (native==CHAOS_BOTS) {
            /* Exercise the game's carrier, not the known-crashing extra hull. */
            CHECK(!g_transport_calls && !g_spawn_queue.count);
            g_fire_sync_transport_onspawn=1;
            uint32_t roles[4]={1,1,1,1};
            float overhead[3]={220,100,32};
            MockSpawnTransport(NULL,0,roles,4,overhead,1,overhead,p[0],CHAOS_ENTITY_DROPSHIP);
            CHECK(g_front.next_drop==1 && g_front.drops[0].eid==778);
            CHECK(!D12NativeBotEscort(game,dir,12,p,1,g_mission_epoch)); /* unresolved cargo */
            uint32_t faction=3;
            memcpy(g_pass_cargo_mem,&faction,4);
            g_force_anchor_missing=1;
            CHECK(!D12NativeBotEscort(game,dir,12,p,1,g_mission_epoch));
            g_force_anchor_missing=0;
            CHECK(ChaosDispatchDiegeticPlatoonCore(game,dir,native,11,12,NULL,0,p,NULL,1,
                                                  NULL,NULL,1,0)==2);
            CHECK(g_transport_calls==1 && g_spawn_queue.count==2 && !g_tracker.reserved[0]);
            CHECK(!g_d12_cargo_calls[0] && !g_front.drops[0].eid);
            CHECK(!D12NativeBotEscort(game,dir,12,p,1,g_mission_epoch));
            DrainTheaterSpawnQueue(game,dir);
            CHECK(!g_roster_calls);
            clock_state.age+=4.4;
            g_em_snap.valid=0;
            ChaosRefreshEmSnapshot(game,clock_state.age);
            DrainTheaterSpawnQueue(game,dir);
            CHECK(g_roster_calls==1 && g_drop_zones[0].touchdown_verified);
            g_mock_alive=0;
            clock_state.age+=.5;
            DrainTheaterSpawnQueue(game,dir);
            CHECK(g_roster_calls==1 && !g_spawn_queue.count);
            g_mock_alive=1;
        } else {
            CHECK(ChaosDispatchDiegeticPlatoonCore(game,dir,native,11,12,NULL,0,p,NULL,1,
                                                  NULL,NULL,1,0)>0);
            if (native==CHAOS_BUGS) CHECK(g_bug_breaches[0].id && !g_transport_calls);
            else CHECK(g_transport_calls && g_last_ship==CHAOS_ENTITY_WARPSHIP);
        }
        clock_state.age=360;
        CHECK(!D12Opening(native));
        ResetMissionState();
        CHECK(!g_front.epoch);
        hf=saved;g_detected_mods_mode=mode;
    }
    memset(&g_owned_alias,0,sizeof g_owned_alias);
    printf("PASS %u local opening, 2 packs x 3 planets, native carrier and co-op checks\n",checks-before);
}

static void TestFlyers253(void)
{
    unsigned before=checks;
    const HfApi *saved=hf;
    CdActiveMode mode=g_detected_mods_mode;
    for (int level=11;level<=12;++level) for (int pack=0;pack<=1;++pack) {
        FullAliasSetup(CHAOS_BUGS);
        uintptr_t game=(uintptr_t)g_arena_game,dir=(uintptr_t)g_director_mem;
        g_host_opts.active_mode=g_detected_mods_mode=pack ? CD_MODE_EMPIRE : CD_MODE_CLONES;
        g_host_opts.loaded_from_file=1;
        g_host_opts.theater_preset=CD_THEATER_CLONE_WARS;
        alias_level[CD_LG_DIFFICULTY_OFF]=(uint8_t)level;
        CHECK(ChaosSyncLiveDifficultyConfig(game));
        CHECK(ProveChaosRuntime() && g_exe_pins_ok);
        D12HealthMap38();
        uint32_t avatar=77;
        clock_state.age=0;
        ChaosUpdateD12GroundGrace(game,&avatar,1);
        SeedFairTiePrimaryDescriptors(CHAOS_BUGS,12);
        float p[4][3]={{100,100,20}},source[3]={240,100,34};
        uint64_t unit=pack ? CHAOS_SHRIEKER_GLOOM : CHAOS_SHRIEKER;
        uint64_t src=pack ? unit : HF_ENTITY_SHRIEKER_NEST;
        uint8_t *entry=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+UK_EM_DESCRIPTOR_STRIDE;
        memcpy(entry,&src,8);
        FixtureTransform(74001u,source);
        uint8_t *row=alias_rows[CHAOS_BUGS][41];
        memcpy(row+8,&unit,8);
        uint64_t cache[64]={0};
        g_test_enemy_cache64=cache;
        uint64_t pkg=0xab4411c500000002ull;
        uint64_t companion=pkg+1;
        CHECK(g_lookup_count<128);
        int slot=g_lookup_count++;
        g_lookup_hashes[slot]=unit;
        g_lookup_recs[slot].pkg0=pkg;
        g_lookup_recs[slot].pkg1=companion;
        AddExeResidentPkg(pkg,1,4);
        clock_state.age=100;
        unsigned requests=g_pkg_request_calls;
        ServiceShriekers(game,dir,level,p,1);
        CHECK(!g_roster_calls && !g_owned_alias.original_uncertain[2]);
        cache[0]=unit;
        clock_state.age+=7;
        ServiceShriekers(game,dir,level,p,1);
        CHECK(!g_roster_calls && !g_owned_alias.original_uncertain[2]);
        AddExeResidentPkg(companion,1,4);
        CHECK(ChaosResidentFlyerRow(game,unit,11,g_mission_epoch)==(uintptr_t)row);
        uint32_t off=ChaosWeightOffset(game,11);
        float one=1,zero=0;
        memcpy(row+off,&zero,4);
        clock_state.age+=7;
        ServiceShriekers(game,dir,level,p,1);
        CHECK(!g_roster_calls && !g_owned_alias.original_uncertain[2]);
        memcpy(row+off,&one,4);
        ++d12_generations38[74001];
        clock_state.age+=7;
        ServiceShriekers(game,dir,level,p,1);
        CHECK(!g_roster_calls && !g_owned_alias.original_uncertain[2]);
        --d12_generations38[74001];
        clock_state.age+=7;
        ServiceShriekers(game,dir,level,p,1);
        CHECK(g_roster_calls==1 && g_owned_alias.original_uncertain[2]==1);
        ServiceShriekers(game,dir,level,p,1);
        CHECK(g_roster_calls==1);
        clock_state.age+=2;
        AddExeResidentPkg(companion,1,0);
        ServiceShriekers(game,dir,level,p,1);
        CHECK(g_roster_calls==1 && g_owned_alias.original_uncertain[2]==1);
        AddExeResidentPkg(companion,1,4);
        clock_state.age+=7;
        ServiceShriekers(game,dir,level,p,1);
        CHECK(g_roster_calls==2 && g_owned_alias.original_uncertain[2]==2);
        clock_state.age+=90;
        ServiceShriekers(game,dir,level,p,1);
        CHECK(g_roster_calls==2 && requests==g_pkg_request_calls);
        CHECK(level==11 || g_d12_mission_issued==2);
        g_test_enemy_cache64=NULL;
        ResetMissionState();
        CHECK(g_owned_alias.original_uncertain[2]==2 && !g_swarm_due);
        memset(&g_owned_alias,0,sizeof g_owned_alias);
        hf=saved;g_detected_mods_mode=mode;
    }
    printf("PASS %u D11/D12 Shrieker residency and reservation checks\n",checks-before);
}

static void TestWeights253(void)
{
    const HfApi *saved=hf;
    uintptr_t gb=(uintptr_t)g_arena_game,dir=(uintptr_t)g_director_mem;
    uintptr_t bugs=gb+CHAOS_ROSTER_BUGS_RVA, bots=gb+CHAOS_ROSTER_BOTS_RVA;
    float a[3]={250,100,20},b[3]={100,100,20};
    for (int fault=0;fault<7;++fault) {
        FullAliasSetup(CHAOS_BUGS);
        CHECK(ChaosDirectorPair(gb,dir,CHAOS_NATIVE_BUGS_BIT,bugs));
        role=HF_SESSION_HOST;
        g_fire_sync_transport_onspawn=1;
        /* The mask and the roster each fail before the write or at
         * readback. Also fault each restore once after a valid call. */
        if (fault<2) g_mock_fail_write_countdown=fault;
        else if (fault<4) {
            g_mock_corrupt_readback_addr=dir+(fault==2 ? 0x518BCu : 0x660u);
            g_mock_corrupt_readback_once=2;
        } else if (fault<6) g_mock_fail_write_countdown=fault-2;
        DispatchChaosWave(gb,dir,CHAOS_BOTS,11,6,a,b);
        CHECK(g_mock_fail_write_countdown==-1 && !g_mock_corrupt_readback_once);
        CHECK(ChaosDirectorPair(gb,dir,CHAOS_NATIVE_BUGS_BIT,bugs));
        CHECK(g_transport_calls==(fault>=4));
        if (fault<4) CHECK(!g_roster_calls && !g_tracker.reserved[0] && !g_pending.squad_size);
        else CHECK(g_scoped_director_roster_during_transport==bots &&
                   g_scoped_director_faction_during_transport==CHAOS_NATIVE_BOTS_BIT);
        g_mock_corrupt_readback_addr=0;
        hf=saved;
        ResetMissionState();
    }
    FullAliasSetup(CHAOS_BUGS);
    uintptr_t replacement=dir+64;
    memcpy(g_arena_game+CHAOS_DIRECTOR_RVA,&replacement,8);
    CHECK(!ChaosRestoreDirector(gb,dir,CHAOS_NATIVE_BUGS_BIT,bugs,CHAOS_NATIVE_BOTS_BIT,bots));
    memcpy(g_arena_game+CHAOS_DIRECTOR_RVA,&dir,8);
    CHECK(ChaosDirectorPair(gb,dir,CHAOS_NATIVE_BUGS_BIT,bugs));
    /* Build 25480438: movss uses disp8, followed immediately by test r14b,r14b. */
    const uint8_t weight_read[]={0xF3,0x0F,0x10,0x44,0x87,0x30,0x45,0x84,0xF6};
    memcpy(g_arena_game+0x95321B,weight_read,sizeof weight_read);
    CHECK(ChaosWeightOffset(gb,1)==0x30 && ChaosWeightOffset(gb,10)==0x54);
    CHECK(ChaosWeightOffset(gb,12)==0x54);
    g_arena_game[0x953220]=0x34;
    CHECK(!ChaosWeightOffset(gb,11));
    g_arena_game[0x953220]=0x2C;
    g_mock_fail_read_addr=gb+0x953220;
    g_mock_fail_read_countdown=0;
    CHECK(!ChaosWeightOffset(gb,11));
    g_mock_fail_read_addr=0;
    CHECK(ChaosWeightOffset(gb,1)==0x2c && ChaosWeightOffset(gb,10)==0x50);
    CHECK(ChaosWeightOffset(gb,11)==0x54 && ChaosWeightOffset(gb,12)==0x54);
    CHECK(!ChaosTransportRole(gb,0,0,0x54)); /* low-tier conscript */
    CHECK(!ChaosTransportRole(gb,1,8,0x54)); /* event-only */
    CHECK(ChaosTransportRole(gb,0,1,0x54));
    uint8_t *row=alias_rows[0][3];
    float nan=NAN;memcpy(row+0x54,&nan,4);
    CHECK(!ChaosTransportRole(gb,0,1,0x54));
    role=HF_SESSION_HOST;
    float zero=0;
    for(int i=0;i<12;++i){
        memcpy(g_rosters[0][i].row_bytes+0x54,&zero,4);
        memcpy((void*)(g_rosters[0][i].row_addr+0x54),&zero,4);
    }
    uint32_t roles[6]={0};int slots[6]={0};
    CHECK(!PickRoleArrayAndRows(0,12,6,roles,slots));
    DispatchChaosWave(gb,dir,0,11,6,a,b);
    CHECK(!g_transport_calls && !g_roster_calls && !g_tracker.reserved[0]);
    CHECK(ReadU32((uintptr_t)g_director_mem+0x518BC,0)==CHAOS_NATIVE_BUGS_BIT);
    hf=saved;
    ResetMissionState();
    memset(&g_owned_alias,0,sizeof g_owned_alias);
}

static void TestStalledInfantry253(void)
{
    const HfApi* saved=hf;
    unsigned before=checks;
    CdActiveMode mode=g_detected_mods_mode;
    for (int pack=0;pack<2;++pack) {
        FullAliasSetup(CHAOS_BOTS);
        g_detected_mods_mode=g_host_opts.active_mode=pack?CD_MODE_EMPIRE:CD_MODE_CLONES;
        alias_level[CD_LG_DIFFICULTY_OFF]=12;
        uintptr_t game=(uintptr_t)g_arena_game;
        CHECK(ChaosSyncLiveDifficultyConfig(game));
        D12HealthMap38();
        g_mock.alive_override=NULL;
        g_pins_ok=landed=1;
        uint32_t eid=74001u,avatar=101;
        float player[3]={100,200,10},pos[3]={100,-100,10},q[4]={0,0,0,1};
        FixtureTransform(avatar,player);
        uint8_t* rotation=g_tm_data[avatar%32]+0x2D0;
        memcpy(rotation,q,sizeof q);
        CHECK(CdAliasReserve(&g_owned_alias,CHAOS_BUGS));
        CHECK(CdAliasBirth(&g_owned_alias,CHAOS_BUGS,eid,1)==1);
        CdAliasHealth(&g_owned_alias,eid,100,0);
        uint8_t* r=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+500u*UK_EM_DESCRIPTOR_STRIDE;
        uint64_t resource=g_owned_alias.resources[CHAOS_BUGS];
        memcpy(r,&resource,8);memcpy(r+8,&eid,4);r[0x14]=1;
        unsigned start=g_remove_entity_calls;
        /* Movement, valid damage, unknown generation, near player, world
         * interruption and wrong view must all defer a healthy removal. */
        for (unsigned tick=1;tick<=612;++tick) {
            clock_state.age=tick;
            pos[0]=100+(float)(tick%2)*.4f;
            if (tick==80) pos[0]+=4;
            if (tick==160) d12_health38[0][0x14]=90;
            d12_generations38[eid]=tick==240;
            pos[1]=tick==320?100:-100;
            q[2]=tick>=400 && tick<500?1:0;
            q[3]=1-q[2];
            memcpy(rotation,q,sizeof q);
            g_interrupted_tick=tick>=500 && tick<512;
            g_mock_auth_deny_entity=tick>=602 && tick<605?(int)eid:0;
            g_owned_alias.identities[0].detached=tick==605;
            g_owned_alias.ambiguous=tick==606;
            g_coop_seen_in_mission=tick==607;
            FixtureTransform(eid,pos);
            ChaosRefreshEmSnapshot(game,clock_state.age);
            if(tick==608) r[12]^=1;
            ChaosRetireStalledInfantry(game,avatar,player);
            if(tick==608) r[12]^=1;
            CHECK(g_remove_entity_calls==start+(tick>=609));
            CHECK(CdAliasKnown(&g_owned_alias,CHAOS_BUGS)==1 && !g_owned_alias.death_count);
            if (tick==150) CHECK(g_recycle_history[500].still_since==81);
            if (tick==230) CHECK(g_recycle_history[500].still_since==160);
            if (tick==310) CHECK(g_recycle_history[500].still_since==241);
            if (tick==401) CHECK(g_recycle_history[500].still_since==321);
            if (tick==601) CHECK(g_recycle_history[500].still_since==512);
        }
        CHECK(g_last_removed_entity==eid);
        g_mock.alive_override=MockAlive;
        hf=saved;
        ResetMissionState();
        memset(&g_owned_alias,0,sizeof g_owned_alias);
    }
    g_detected_mods_mode=mode;
    printf("PASS %u stalled alias observation and removal checks\n",checks-before);
}

/* Real Tick / mission ledger tests. No counter resets inside a simulated sortie. */
static void TestRelease253(void)
{
    TestWeights253();
    TestFlyers253();
    TestStalledInfantry253();
    unsigned before=checks;
    for (int empire=0;empire<=1;++empire) {
        game_state=HF_STATE_MISSION;
        role=HF_SESSION_SOLO;
        InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT,11u);
        memset(&g_owned_alias,0,sizeof g_owned_alias);
        ResetMockCountersAndModState();
        InterlockedExchange(&g_empire_mode_active,empire);
        CHECK(ProveChaosRuntime() && g_exe_pins_ok);
        g_auto_packages.mission_package=ChaosPayloadPackage;
        uintptr_t game=(uintptr_t)g_arena_game;
        const uint64_t shared=ca_payloads[1].packages[0];
        MockPkgRequest(NULL,&shared,1);
        CaContext ctx={hf,self,EntityAlive,NULL,0,NULL,&g_auto_packages,g_mission_epoch};
        for (unsigned sec=0;sec<1200;++sec) {
            for (unsigned j=0;j<sizeof ca_payloads/sizeof ca_payloads[0];++j) {
                const CaPayload *p=&ca_payloads[j];
                CHECK(CaReady(&ctx,p->kind,p->type)==HF_ACT_DONE);
            }
            CHECK(g_chaos_owned_pkg_count>12 && g_pkg_request_calls==g_chaos_owned_pkg_count+1);
        }
        unsigned owned=g_chaos_owned_pkg_count;
        uint64_t tick=GetTickCount64();
        CHECK(ChaosMemorySample(tick,HF_STATE_MISSION));
        CHECK(!ChaosMemorySample(tick+59999,HF_STATE_MISSION));
        CHECK(ChaosMemorySample(tick+60000,HF_STATE_MISSION));
        CHECK(!g_pkg_release_calls && !g_pkg_double_free_errors);
        CHECK(ChaosRequestMissionPackage(game,(uintptr_t)g_pkg_sys_mem,shared));
        CHECK(g_chaos_owned_pkg_count==owned && g_pkg_request_calls==owned+1);
        AddExeResidentPkg(shared,2u,0u);
        CHECK(ChaosPayloadPackage(shared)==HF_PACKAGE_LOADING && g_pkg_request_calls==owned+1);
        AddExeResidentPkg(shared,2u,4u);
        CHECK(ChaosPayloadPackage(shared)==HF_PACKAGE_RESIDENT);

        g_owned_alias.enabled=1;
        CHECK(CdAliasReserve(&g_owned_alias,0) && CdAliasReserve(&g_owned_alias,0));
        CHECK(CdAliasBirth(&g_owned_alias,0,456u,1u)==1);
        unsigned debt=CdAliasOutstanding(&g_owned_alias);
        CHECK(debt==2u);
        ChaosSpawnJob job={0};
        CHECK(FixturePushJob(&g_spawn_queue,&job));
        g_air_runs.strafe_burst_rem=3;
        g_skybox_orbitals.rounds[0].active=1;
        g_atte.pending.mask=3;
        g_bug_breaches[0].id=7;
        g_bug_breaches[0].portal=12345u;
        g_air_visual.last=75;
        g_air_visual.active=75;
        landed=1;
        clock_state.age=1159.;
        uint32_t life=2;
        memcpy(g_pm_mem+0x2e0,&life,4);
        HfEventInfo down={.kind=HF_ON_PLAYER_DOWN};
        OnPlayerChange(self,&down,NULL);
        CHECK(!ChaosWorkOpen() && !ChaosPayloadPackage(shared));
        Tick(self,8.f,NULL); /* even a long frame must see the wipe */
        CHECK(g_world_quiet && !g_spawn_queue.count && !g_atte.pending.mask);
        CHECK(!g_air_runs.strafe_burst_rem && !g_skybox_orbitals.rounds[0].active);
        CHECK(!g_air_visual.active && g_air_visual.last==75);
        float ground[3],point[3]={100,200,10};
        CHECK(!CallProjectAnchor(game,NULL,ground,point) && !CallLookupEntityPkgs(game,1234));
        Seconds(15);
        CHECK(g_pkg_request_calls==owned+1 && !g_req_entity_spawn_calls && !g_remove_entity_calls);
        CHECK(!g_transport_calls && !g_roster_calls && CdAliasOutstanding(&g_owned_alias)==debt);
        CHECK(g_chaos_owned_pkg_count==owned); /* still a possible respawn */

        OnMissionEnd(self,NULL,NULL);
        CHECK(!g_remove_entity_calls && g_mission_closed && !ChaosWorkOpen());
        CHECK(g_pkg_release_calls==CHAOS_RELEASE_SLICE && g_chaos_owned_pkg_count==owned-CHAOS_RELEASE_SLICE);
        int changed=4;
        MockRefChange(&changed);
        Seconds(4);
        CHECK(g_pkg_release_calls==CHAOS_RELEASE_SLICE && g_chaos_owned_pkg_count==owned-CHAOS_RELEASE_SLICE);
        CHECK(!ChaosPayloadPackage(shared) && !g_pkg_double_free_errors);
        MockRefChange(&changed);
        life=3;
        memcpy(g_pm_mem+0x2e0,&life,4);
        Seconds(3);
        CHECK(g_mission_closed && g_pkg_release_calls==owned && !g_chaos_owned_pkg_count);
        CHECK(g_pkg_request_calls==owned+1 && !g_pkg_double_free_errors);
        CHECK(CdAliasOutstanding(&g_owned_alias)==debt && !g_owned_alias.planned_pending[0]);
        for (int i=0;i<256;++i) CHECK(g_ref_slots[i].ref==(g_ref_slots[i].key==shared));
        MockPkgRelease(NULL,&shared,1);
        CHECK(!g_pkg_double_free_errors);

        HfEventInfo start={.kind=HF_ON_MISSION_START};
        OnPlayerChange(self,&start,NULL);
        CHECK(ChaosWorkOpen());
        HfGameMode* mode=NULL;
        memcpy(&mode,g_arena_game+0x33266A0u,sizeof mode);
        mode->mode=0;
        Tick(self,0.25f,NULL);
        CHECK(!ChaosWorkOpen() && !g_remove_entity_calls && !g_req_entity_spawn_calls);
        CHECK(CdAliasOutstanding(&g_owned_alias)==debt);
        mode->mode=1;
        CHECK(mock_change==ChaosChangeState && state==HF_STATE_MISSION);
        unsigned epoch=g_mission_epoch,entries=state_entries;
        mock_change(&game_state,HF_STATE_PREPARE_MISSION,&state_entries);
        CHECK(!g_changing_state && g_mission_closed && !ChaosWorkOpen());
        mock_change(&game_state,HF_STATE_MISSION,&state_entries);
        CHECK(!ChaosWorkOpen() && state_entries==entries+2);
        Tick(self,6.f,NULL); /* two transitions between successive polls */
        CHECK(g_mission_epoch==epoch+1 && !g_left_mission && !g_mission_closed);
        CHECK(CdAliasOutstanding(&g_owned_alias)==debt);
        printf("MISSION253 empire=%d seconds=1200 owned=%u released=%u external=1 debt=%u\n",
               empire,owned,g_pkg_release_calls-1,debt);
    }
    memset(&g_owned_alias,0,sizeof g_owned_alias);
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT,5u);
    ResetMockCountersAndModState();
    printf("PASS %u mission retirement and payload ownership checks\n",checks-before);
}

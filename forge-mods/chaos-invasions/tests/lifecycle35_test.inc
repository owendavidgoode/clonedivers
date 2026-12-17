/*35 process-capacity debt survives ordinary state boundaries; planning is local. */
static void Life35Spawn(int f,uint32_t entity,unsigned descriptor){
    uint8_t* rec=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+descriptor*UK_EM_DESCRIPTOR_STRIDE;uint64_t resource=g_owned_alias.resources[f];memcpy(rec,&resource,8);memcpy(rec+8,&entity,4);
    HfSpawnEvent e={0};e.info.size=sizeof e;e.info.kind=HF_ON_SPAWN;e.entity=entity;e.resource=resource;e.authority=1;OnSpawn(self,(const HfEventInfo*)&e,NULL);g_em_snap.valid=0;
}
static void Life35MissionRestart(void){
    game_state=HF_STATE_SHIP;OnMissionEnd(self,NULL,NULL);CHECK(!g_owned_alias.ambiguous);
    memset(g_emgr_mem+UK_EM_DESCRIPTORS_OFF+500u*UK_EM_DESCRIPTOR_STRIDE,0,300u*UK_EM_DESCRIPTOR_STRIDE);g_em_snap.valid=0;
    Tick(self,1,NULL);game_state=HF_STATE_MISSION;Tick(self,1,NULL);
    for(int f=0;f<3;++f){CHECK(ResolveCuratedRosterForFaction((uintptr_t)g_arena_game,f));g_faction_resident[f]=1;}
    g_normal_population_dispatch=1;g_normal_ownership_known=1;
}
static void TestLifecycle35PlanningAndBounds(void){
    const HfApi* saved=hf;FullAliasSetup(CHAOS_BUGS);
    for(int n=0;n<30;++n)CHECK(CdAliasReserve(&g_owned_alias,0));Life35MissionRestart();CHECK(g_owned_alias.pending[0]==30 && !g_owned_alias.planned_pending[0]);
    CHECK(CdAliasReserve(&g_owned_alias,0));CHECK(g_owned_alias.planned_pending[0]==1);
    Life35Spawn(0,210001,500); /* delayed old request while new planning proxy exists */
    CHECK(g_owned_alias.pending[0]==30 && !g_owned_alias.planned_pending[0] && CdAliasKnown(&g_owned_alias,0)==1);
    ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);int planned[3];CHECK(ChaosReadPlannedPopulation(planned));CHECK(planned[0]==1);
    ChaosEvidence owned={0},committed={0};ChaosReadNormalOwnedCommitments(&owned);ChaosConfig a=config;
    int count=NormalEscrowAdmission(1,&config,&owned,planned,CHAOS_BUGS,CHAOS_BOTS,&a,&committed);CHECK(committed.live[0]==31 && count>=0 && count<=1);
    CHECK(CdAliasReserve(&g_owned_alias,0));Life35Spawn(0,210002,501); /* later new request; origin isn't inferred */
    CHECK(g_owned_alias.pending[0]==30 && CdAliasKnown(&g_owned_alias,0)==2 && !g_owned_alias.planned_pending[0]);
    ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);CHECK(ChaosReadPlannedPopulation(planned));ChaosReadNormalOwnedCommitments(&owned);
    count=NormalEscrowAdmission(1,&config,&owned,planned,CHAOS_BUGS,CHAOS_BOTS,&a,&committed);CHECK(committed.live[0]==32 && count==0);
    CHECK(NormalUnseenPotential()==30); /* actual observed two actors do not forgive30 pending */
    game_state=HF_STATE_SHIP;HfKillEvent k={0};k.info.size=sizeof k;k.info.kind=HF_ON_KILL;k.victim=210001;OnOwnedAliasKill(self,(const HfEventInfo*)&k,NULL);
    CHECK(CdAliasKnown(&g_owned_alias,0)==1 && g_owned_alias.pending[0]==30);game_state=HF_STATE_MISSION;
    printf("LIFECYCLE35_DELAY old_pending30=retained late_old_birth_consumes_current_proxy=heuristic later_new_birth=1 faction_commitment32=blocked census_not_retirement=1\n");
    memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
    CdAliasPool p={0};p.enabled=1;p.issued=1;for(uint32_t e=1;e<10001;++e)CdAliasDeath(&p,e);CHECK(!p.death_count && !p.blocked);
    CHECK(CdAliasReserve(&p,0));CdAliasDeath(&p,12000);CHECK(p.death_count==1);CHECK(CdAliasBirth(&p,0,12000,1)==-1 && p.pending[0]==1);
    printf("LIFECYCLE35_TOMBSTONES unrelated10000_no_pending=ignored pending_death_before_birth=retained\n");
}
static void TestLifecycle35TwoMissions(void){
    const HfApi* saved=hf;FullAliasSetup(CHAOS_BUGS);
    for(int f=0;f<2;++f)for(int n=0;n<12;++n){CHECK(CdAliasReserve(&g_owned_alias,f));Life35Spawn(f,220000u+(unsigned)f*100u+(unsigned)n,500u+(unsigned)f*12u+(unsigned)n);}
    CHECK(CdAliasKnown(&g_owned_alias,0)==12 && CdAliasKnown(&g_owned_alias,1)==12);Life35MissionRestart();CHECK(CdAliasKnown(&g_owned_alias,0)==12 && CdAliasKnown(&g_owned_alias,1)==12);
    ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);int planned[3];CHECK(ChaosReadPlannedPopulation(planned));CHECK(planned[0]==0 && planned[1]==0 && OwnedAliasDebt(0)==12 && OwnedAliasDebt(1)==12);
    mixed_alias_count=0;memset(mixed_alias_actors,0,sizeof mixed_alias_actors);g_mock.spawn_roster_row=MixedAliasConstructor;g_mock.alive_override=MixedAliasAlive;g_prng_state=0xc0ffee;
    unsigned born=0,killed=0,tolerant=0;int first=-1;
    FixtureNormalFactories();
    for(int second=0;second<1200;++second){Tick(self,1,NULL);
        for(unsigned i=0;i<mixed_alias_count;++i){MixedAliasActor* actor=&mixed_alias_actors[i];uint8_t* rec=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+(500u+i)*UK_EM_DESCRIPTOR_STRIDE;
            if(!actor->born && clock_state.age-actor->issued>=5){actor->born=1;memcpy(rec+8,&actor->entity,4);HfSpawnEvent e={0};e.info.size=sizeof e;e.info.kind=HF_ON_SPAWN;e.entity=actor->entity;e.resource=actor->resource;e.authority=1;OnSpawn(self,(const HfEventInfo*)&e,NULL);g_em_snap.valid=0;++born;}
            if(actor->born && !actor->dead && clock_state.age-actor->issued>=185){actor->dead=1;HfKillEvent k={0};k.info.size=sizeof k;k.info.kind=HF_ON_KILL;k.victim=actor->entity;OnOwnedAliasKill(self,(const HfEventInfo*)&k,NULL);memset(rec,0,UK_EM_DESCRIPTOR_STRIDE);g_em_snap.valid=0;++killed;}
        }
        CHECK(CdAliasOutstanding(&g_owned_alias)<=64 && CdAliasKnown(&g_owned_alias,0)+g_owned_alias.pending[0]<=32 && CdAliasKnown(&g_owned_alias,1)+g_owned_alias.pending[1]<=32);
        CHECK(!g_normal_uncertain[0] && !g_normal_uncertain[1] && !g_owned_alias.ambiguous);
        ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);CHECK(ChaosReadPlannedPopulation(planned));double total=planned[0]+planned[1]+planned[2];int okay=total>0 && planned[2]/total>=.75 && planned[2]/total<=.85 && planned[0]/total>=.05 && planned[0]/total<=.15 && planned[1]/total>=.05 && planned[1]/total<=.15;
        if(okay && first<0)first=second;if(second>=600 && okay)++tolerant;
    }
    CHECK(born>48 && killed>24 && first>=0 && first<180 && tolerant==600);CHECK(CdAliasFind(&g_owned_alias,220000)>=0 && g_owned_alias.identities[CdAliasFind(&g_owned_alias,220000)].status==1);
    printf("LIFECYCLE35_TWO_MISSIONS old_known24=capacity_only retained_not_forgiven=1 secondmission_actual_tick1200s=1 births=%u kills=%u first_ratio=%d sustained=%u/600 hardcaps64_32=PASS\n",born,killed,first,tolerant);
    g_mock.spawn_roster_row=MockSpawnRosterRow;g_mock.alive_override=MockAlive;memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}
static void TestLifecycle35VariantAndPackageWait(void);
static void TestLifecycle35RealMixedFallback(void);
static void TestLifecycle35FallbackOwnershipBlock(void);
static void TestLifecycle35CombinedHardCaps(void);
static void TestLifecycle35RetainedCorpseProof(void);
static void TestLifecycle35PureHealthObservation(void);
static void TestLifecycle35KnownRespawnRetry(void);
static void TestLifecycle35(void){TestLifecycle35PlanningAndBounds();TestLifecycle35TwoMissions();TestLifecycle35VariantAndPackageWait();TestLifecycle35CombinedHardCaps();TestLifecycle35FallbackOwnershipBlock();TestLifecycle35RealMixedFallback();TestLifecycle35RetainedCorpseProof();TestLifecycle35PureHealthObservation();TestLifecycle35KnownRespawnRetry();}
static void Life35RemoveAlias(int faction,unsigned slot){
    uintptr_t desc=(uintptr_t)g_arena_game+FactionRosterRva(faction),rows=0;uint32_t count=0;CHECK(ReadPtr(desc,&rows) && ReadMem(desc+8,&count,4));uint64_t wanted=g_owned_alias.resources[slot*3u+(unsigned)faction];int found=0;
    for(uint32_t i=0;i<count;++i){uint64_t resource=0;memcpy(&resource,(void*)(rows+i*128u+8),8);if(resource!=wanted)continue;memmove((void*)(rows+i*128u),(void*)(rows+(i+1u)*128u),(size_t)(count-i-1u)*128u);--count;memcpy((void*)(desc+8),&count,4);found=1;break;}CHECK(found);
}
static void TestLifecycle35VariantAndPackageWait(void){
    const HfApi* saved=hf;FullAliasSetup(CHAOS_BUGS);uintptr_t game=(uintptr_t)g_arena_game;Life35RemoveAlias(0,11);Life35RemoveAlias(1,8);
    CHECK(!OwnedAliasRowForJob(game,0,11) && !OwnedAliasRowForJob(game,1,8));
    mixed_alias_count=0;memset(mixed_alias_actors,0,sizeof mixed_alias_actors);g_mock.spawn_roster_row=MixedAliasConstructor;ChaosSpawnQueueReset(&g_spawn_queue);
    ChaosSpawnJob job={0};job.pos[0]=250;job.pos[1]=250;
    for(int n=0;n<4;++n){job.faction=(uint32_t)(n%2);job.row_slot=job.faction?8:11;CHECK(FixturePushJob(&g_spawn_queue,&job));}
    unsigned before=g_roster_calls;DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);
    CHECK(g_roster_calls==before+4 && g_owned_alias.original_uncertain[0]==2 && g_owned_alias.original_uncertain[1]==2 && !g_normal_uncertain[0] && !g_normal_uncertain[1]);
    job.faction=0;job.row_slot=11;CHECK(FixturePushJob(&g_spawn_queue,&job));job.row_slot=1;CHECK(FixturePushJob(&g_spawn_queue,&job));DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);
    CHECK(g_roster_calls==before+5 && !g_spawn_queue.count && g_owned_alias.pending[0]==1); /* unsent exhausted job canceled, supported progresses */
    for(int f=0;f<2;++f)for(int draw=0;draw<100;++draw){uint32_t roles[6];int slots[6];PickRoleArrayAndRowsEx(f,11,4,roles,slots,1);for(int n=0;n<4;++n)CHECK(slots[n]!=(f?8:11));}
    HfSpawnEvent e={0};e.info.size=sizeof e;e.info.kind=HF_ON_SPAWN;e.entity=230001;e.resource=kCdAliasSpecs[33].base;e.authority=1;OnSpawn(self,(const HfEventInfo*)&e,NULL);CHECK(g_owned_alias.original_uncertain[0]==2);
    ResetMissionState();CHECK(g_owned_alias.original_uncertain[0]==2 && g_owned_alias.original_uncertain[1]==2 && g_owned_alias.pending[0]==1);
    g_mock.spawn_roster_row=MockSpawnRosterRow;memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();FullAliasSetup(CHAOS_BUGS);game=(uintptr_t)g_arena_game;
    int index=-1;for(int i=0;i<g_lookup_count;++i)if(g_lookup_hashes[i]==kCdAliasSpecs[6*3].base)index=i;CHECK(index>=0);uint64_t package=g_lookup_recs[index].pkg0;AddExeResidentPkg(package,1,0);
    mixed_alias_count=0;memset(mixed_alias_actors,0,sizeof mixed_alias_actors);g_mock.spawn_roster_row=MixedAliasConstructor;ChaosSpawnQueueReset(&g_spawn_queue);job.faction=0;job.row_slot=6;CHECK(FixturePushJob(&g_spawn_queue,&job));job.faction=1;job.row_slot=1;CHECK(FixturePushJob(&g_spawn_queue,&job));before=g_roster_calls;
    DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);CHECK(g_roster_calls==before+1 && g_spawn_queue.count==1 && g_owned_alias.pending[1]==1 && !g_owned_alias.pending[0]);
    AddExeResidentPkg(package,1,4);DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);CHECK(g_roster_calls==before+2 && !g_spawn_queue.count && g_owned_alias.pending[0]==1);
    printf("LIFECYCLE35_VARIANTS originals_two_each=4 permanentU=4 no_callback_release=1 exhausted_unsent_cancel=1 supported_progress=1 heavy_missing_package_wait=retained_then_drained\n");
    g_mock.spawn_roster_row=MockSpawnRosterRow;memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}
static void TestLifecycle35CombinedHardCaps(void){
    const HfApi* saved=hf;FullAliasSetup(CHAOS_BUGS);g_owned_alias.original_uncertain[0]=g_owned_alias.original_uncertain[1]=2;
    for(int f=0;f<2;++f)for(int n=0;n<28;++n)CHECK(CdAliasReserve(&g_owned_alias,f));
    CHECK(!CdAliasReserve(&g_owned_alias,0) && !CdAliasReserve(&g_owned_alias,1) && !CdAliasReserve(&g_owned_alias,2));
    ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);int planned[3];CHECK(ChaosReadPlannedPopulation(planned));ChaosEvidence owned={0},committed={0};ChaosReadNormalOwnedCommitments(&owned);ChaosConfig a=config;
    int count=NormalEscrowAdmission(1,&config,&owned,planned,CHAOS_BUGS,CHAOS_BUGS,&a,&committed);CHECK(count==0 && committed.total_live==60 && committed.live[0]==30 && committed.live[1]==30);
    CHECK(!OriginalVariantReserve(0));g_owned_alias.original_uncertain[0]=3;CHECK(!CdAliasReserve(&g_owned_alias,2) && NormalUnseenPotential()==64);g_owned_alias.original_uncertain[0]=2;
    CdAliasPool malformed={0};malformed.enabled=1;malformed.pending[0]=UINT32_MAX;CHECK(!CdAliasReserve(&malformed,1));malformed.pending[0]=0;malformed.identity_count=CD_ALIAS_IDENTITIES+1;CHECK(!CdAliasReserve(&malformed,0));
    printf("LIFECYCLE35_COMBINED_CAP alias_debt56_variantU4x2=64 primary_extra_blocked=1 malformed_refused=1\n");
    memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}
static void TestLifecycle35FallbackOwnershipBlock(void){
    const HfApi* saved=hf;FullAliasSetup(CHAOS_BUGS);Life35RemoveAlias(0,11);ChaosSpawnQueueReset(&g_spawn_queue);ChaosSpawnJob j={0};j.faction=0;j.row_slot=11;j.pos[0]=250;j.pos[1]=250;CHECK(FixturePushJob(&g_spawn_queue,&j));
    unsigned before=g_roster_calls;HandleHostMigration(1,0);HandleHostMigration(0,1);CHECK(!g_spawn_queue.count);CHECK(FixturePushJob(&g_spawn_queue,&j));DrainTheaterSpawnQueue((uintptr_t)g_arena_game,(uintptr_t)g_director_mem);CHECK(g_roster_calls==before && g_spawn_queue.count==1 && !g_owned_alias.original_uncertain[0]);
    g_normal_migration_block=0;g_owned_alias.ambiguous=0;g_owned_alias.blocked=1;DrainTheaterSpawnQueue((uintptr_t)g_arena_game,(uintptr_t)g_director_mem);CHECK(g_roster_calls==before && g_spawn_queue.count==1 && !g_owned_alias.original_uncertain[0]);
    g_owned_alias.blocked=0;g_normal_ownership_known=0;DrainTheaterSpawnQueue((uintptr_t)g_arena_game,(uintptr_t)g_director_mem);CHECK(g_roster_calls==before && g_spawn_queue.count==1 && !g_owned_alias.original_uncertain[0]);
    printf("LIFECYCLE35_FALLBACK_GUARD truehosttransition_collision_hotload=blocked nativecalls0=1 debt_not_erased=1\n");
    memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}
static void TestLifecycle35RealMixedFallback(void){
    const HfApi* saved=hf;FullAliasSetup(CHAOS_BUGS);Life35RemoveAlias(0,11);Life35RemoveAlias(1,8);mixed_alias_count=0;memset(mixed_alias_actors,0,sizeof mixed_alias_actors);g_mock.spawn_roster_row=MixedAliasConstructor;g_mock.alive_override=MixedAliasAlive;g_prng_state=0xc0ffee;
    unsigned born=0,killed=0,original=0,tolerant=0;int first=-1;
    FixtureNormalFactories();
    for(int second=0;second<1200;++second){Tick(self,1,NULL);
        for(unsigned i=0;i<mixed_alias_count;++i){MixedAliasActor* actor=&mixed_alias_actors[i];uint8_t* rec=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+(500u+i)*UK_EM_DESCRIPTOR_STRIDE;
            if(!actor->born && clock_state.age-actor->issued>=5){actor->born=1;memcpy(rec+8,&actor->entity,4);HfSpawnEvent e={0};e.info.size=sizeof e;e.info.kind=HF_ON_SPAWN;e.entity=actor->entity;e.resource=actor->resource;e.authority=1;OnSpawn(self,(const HfEventInfo*)&e,NULL);g_em_snap.valid=0;++born;
                if(CdAliasFamily(&g_owned_alias,actor->resource)<0){CHECK(actor->resource==0x20b9c7734daead65ull || actor->resource==0xbc242702fb46b7e7ull);++original;}}
            if(actor->born && !actor->dead && clock_state.age-actor->issued>=185){actor->dead=1;HfKillEvent k={0};k.info.size=sizeof k;k.info.kind=HF_ON_KILL;k.victim=actor->entity;OnOwnedAliasKill(self,(const HfEventInfo*)&k,NULL);memset(rec,0,UK_EM_DESCRIPTOR_STRIDE);g_em_snap.valid=0;++killed;}
        }
        unsigned u=g_owned_alias.original_uncertain[0]+g_owned_alias.original_uncertain[1]+g_owned_alias.original_uncertain[2];CHECK(u<=4 && CdAliasOutstanding(&g_owned_alias)+2u*u<=64);
        for(int f=0;f<2;++f)CHECK(CdAliasKnown(&g_owned_alias,f)+g_owned_alias.pending[f]+2u*g_owned_alias.original_uncertain[f]<=32);
        int planned[3];ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);CHECK(ChaosReadPlannedPopulation(planned));double total=planned[0]+planned[1]+planned[2];int okay=total>0 && planned[2]/total>=.75 && planned[2]/total<=.85 && planned[0]/total>=.05 && planned[0]/total<=.15 && planned[1]/total>=.05 && planned[1]/total<=.15;
        if(okay && first<0)first=second;if(second>=600 && okay)++tolerant;
    }
    CHECK(original==4 && g_owned_alias.original_uncertain[0]==2 && g_owned_alias.original_uncertain[1]==2 && born>48 && killed>24 && first>=0 && first<180 && tolerant==600);
    printf("LIFECYCLE35_REAL_MIXED absent_two_aliases=1 actual_weight_eligibility=1 original_variants=%u permanentU=4 doubled_safety=8 born=%u killed=%u first_ratio=%d sustained=%u/600 other34_replenish=PASS\n",original,born,killed,first,tolerant);
    g_mock.spawn_roster_row=MockSpawnRosterRow;g_mock.alive_override=MockAlive;memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}
static void TestLifecycle35RetainedCorpseProof(void){
    const HfApi* saved=hf;FullAliasSetup(CHAOS_BUGS);CHECK(CdAliasReserve(&g_owned_alias,0));Life35Spawn(0,949,500);
    int (*alive_saved)(uint32_t)=g_mock.alive_override;g_mock.alive_override=NULL;ChaosBulkAliveCtx ctx={0};ctx.gens_ok=1;ctx.ent_size=1000;ctx.gens[949]=0;
    uint32_t buckets[32][2]={{0}};uint8_t health[0x1b8]={0};uintptr_t bp=(uintptr_t)buckets;uint32_t cap=32,empty=0,mult=1,life=0;int32_t hp=125;
    buckets[949%32][0]=949;memcpy(g_hm_mem+0x1030,&bp,8);memcpy(g_hm_mem+0x1038,&cap,4);memcpy(g_hm_mem+0x103c,&empty,4);memcpy(g_hm_mem+0x1040,&mult,4);
    memcpy(health+0x14,&hp,4);memcpy(health+0x19c,&life,4);ctx.hm_ok=1;ctx.hm=(uintptr_t)g_hm_mem;ctx.hm_records=(uintptr_t)health;ctx.hm_cap=1;
    memcpy(ctx.health_header,g_hm_mem+0x1030,sizeof ctx.health_header);
    CHECK(EntityAlive(949,&ctx) && CdAliasKnown(&g_owned_alias,0)==1);hp=0;life=2;memcpy(health+0x14,&hp,4);memcpy(health+0x19c,&life,4);CHECK(!EntityAlive(949,&ctx) && CdAliasKnown(&g_owned_alias,0)==0);
    ChaosTrackerPrune(&g_tracker,EntityAlive,&ctx);CHECK(!g_tracker.total_live);g_mock.alive_override=alive_saved;
    ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);int planned[3],descriptors[3];CHECK(ChaosReadPlannedPopulation(planned) && OwnedAliasDescriptors(descriptors));CHECK(planned[0]==1 && descriptors[0]==1 && !OwnedAliasDebt(0));
    memset(g_emgr_mem+UK_EM_DESCRIPTORS_OFF+500u*UK_EM_DESCRIPTOR_STRIDE,0,UK_EM_DESCRIPTOR_STRIDE);g_em_snap.valid=0;ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);CHECK(ChaosReadPlannedPopulation(planned) && planned[0]==0);
    printf("CORPSE35_PROOF existing_validated_health_dead=1 known_credit0=1 retained_valid_EM1_counts_as_population1=1 until_descriptor_removed=1 living_balance_not_established=1\n");
    memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}
static void TestLifecycle35PureHealthObservation(void){
    const HfApi* saved=hf;FullAliasSetup(CHAOS_BUGS);for(uint32_t e=949;e<=951;++e){CHECK(CdAliasReserve(&g_owned_alias,0));Life35Spawn(0,e,500u+e-949u);}
    uint8_t manager[0x100]={0},generations[1024]={0},health[2][0x1b8]={{0}},replacement[2][0x1b8]={{0}};uint32_t buckets[32][2]={{0}};
    uintptr_t manager_ptr=(uintptr_t)manager,generations_ptr=(uintptr_t)generations,hm=(uintptr_t)g_hm_mem,records=(uintptr_t)health,buckets_ptr=(uintptr_t)buckets;uint32_t size=1024,cap=32,record_count=2,empty=0,mult=1;
    memcpy(g_arena_exe+CHAOS_EXE_ENTITIES_RVA,&manager_ptr,8);memcpy(manager+0x80,&size,4);memcpy(manager+0x88,&generations_ptr,8);memcpy(g_arena_game+CHAOS_HEALTH_RVA,&hm,8);
    memcpy(g_hm_mem+0x1020,&record_count,4);memcpy(g_hm_mem+0x1058,&records,8);memcpy(g_hm_mem+0x1030,&buckets_ptr,8);memcpy(g_hm_mem+0x1038,&cap,4);memcpy(g_hm_mem+0x103c,&empty,4);memcpy(g_hm_mem+0x1040,&mult,4);
    buckets[949%32][0]=949;buckets[949%32][1]=0;buckets[950%32][0]=950;buckets[950%32][1]=1;int32_t hp=125;uint32_t life=0;memcpy(health[0]+0x14,&hp,4);memcpy(health[0]+0x19c,&life,4);
    life=2;memcpy(health[1]+0x19c,&life,4); /* initialzero terminal-looking record remains UNKNOWN */
    CdAliasPool before=g_owned_alias;ChaosPopulationObservation view;memset(&g_alive_ctx,0,sizeof g_alive_ctx);g_alive_ctx.hm_records=1; /* stale unrelated pruning context must not be used */
    ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);CHECK(ChaosBuildPopulationObservation(&view));CHECK(view.context_generation && view.context_health && view.raw[0]==3 && view.known_live[0]==1 && view.known_dead[0]==0 && view.unknown[0]==2);
    CHECK(!memcmp(&before,&g_owned_alias,sizeof before));hp=0;life=2;memcpy(health[0]+0x14,&hp,4);memcpy(health[0]+0x19c,&life,4);
    CHECK(ChaosBuildPopulationObservation(&view));CHECK(view.raw[0]==3 && view.known_dead[0]==1 && view.unknown[0]==2 && view.possible[0]==2 && !memcmp(&before,&g_owned_alias,sizeof before));
    int raw[3],planned[3];CHECK(ChaosReadRawPlannedPopulation(raw) && ChaosReadPlannedPopulation(planned));CHECK(raw[0]==3 && planned[0]==2);
    ChaosEvidence owned={0},capacity={0};int extra[3];ChaosReadNormalOwnedCommitments(&owned);CHECK(OwnedAliasCapacity(&owned,raw,CHAOS_BUGS,&capacity,extra));CHECK(capacity.live[0]==3 && CdAliasKnown(&g_owned_alias,0)==3); /* corpse exclusion cannot freecapacity/credit */
    generations[949]=1;CHECK(ChaosBuildPopulationObservation(&view) && view.known_dead[0]==0 && view.unknown[0]==3 && view.possible[0]==3);generations[949]=0;
    memcpy(replacement,health,sizeof health);hp=50;life=0;memcpy(replacement[0]+0x14,&hp,4);memcpy(replacement[0]+0x19c,&life,4);records=(uintptr_t)replacement;memcpy(g_hm_mem+0x1058,&records,8);
    CHECK(ChaosBuildPopulationObservation(&view) && view.known_live[0]==1 && view.known_dead[0]==0); /* freshcontextsees newrecordpointer */
    g_mock_fail_read_addr=(uintptr_t)replacement[0]+0x14;g_mock_fail_read_countdown=0;CHECK(ChaosBuildPopulationObservation(&view) && view.unknown[0]==3 && !view.known_dead[0]);g_mock_fail_read_addr=0;
    CHECK(!memcmp(&before,&g_owned_alias,sizeof before));
    HfKillEvent killed={0};killed.info.size=sizeof killed;killed.info.kind=HF_ON_KILL;killed.victim=951;OnOwnedAliasKill(self,(const HfEventInfo*)&killed,NULL);before=g_owned_alias;
    CHECK(ChaosBuildPopulationObservation(&view) && view.known_live[0]==1 && view.known_dead[0]==1 && view.unknown[0]==1 && !memcmp(&before,&g_owned_alias,sizeof before));
    for(int f=0;f<3;++f)CHECK(view.raw[f]==view.known_live[f]+view.known_dead[f]+view.unknown[f] && view.possible[f]==view.known_live[f]+view.unknown[f]);
    uint32_t full_buckets[4096][2];for(unsigned i=0;i<4096;++i){full_buckets[i][0]=1000000u+i;full_buckets[i][1]=0;}uintptr_t full_ptr=(uintptr_t)full_buckets;cap=4096;memcpy(g_hm_mem+0x1030,&full_ptr,8);memcpy(g_hm_mem+0x1038,&cap,4);memset(g_population_health_history,0,sizeof g_population_health_history);
    CHECK(ChaosBuildPopulationObservation(&view) && view.hash_budget_exhausted && !view.hash_reads_remaining && !view.known_live[0] && !view.known_dead[0] && view.unknown[0]==3 && !memcmp(&before,&g_owned_alias,sizeof before));
    role=HF_SESSION_HOST;CHECK(ChaosReadPlannedPopulation(planned) && planned[0]==3);role=HF_SESSION_SOLO;g_coop_seen_in_mission=0;alias_level[CD_LG_DIFFICULTY_OFF]=6;CHECK(ChaosReadPlannedPopulation(planned) && planned[0]==3);alias_level[CD_LG_DIFFICULTY_OFF]=12;CHECK(ChaosReadPlannedPopulation(planned) && planned[0]==3);
    printf("CORPSE35_FIXED pure_observation=1 raw3_live1_dead1_unknown1=1 retainedcorpse_excluded_only_from_selection=1 initialzero_healthless_unreadable_stalegeneration=unknown freshcontext=1 ownership_ledger_byte_unchanged=1 rawcapacity3_preserved=1 hash_read_bound4096_exhaustion_unknown=1 co_op_D6_D12_raw_parity=1\n");
    memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}

static void TestLifecycle35KnownRespawnRetry(void){
    const HfApi* saved=hf;FullAliasSetup(CHAOS_BUGS);FixtureNormalFactories();uint32_t respawning=2,active=3;g_mock_alive=0;memcpy(g_pm_mem+0x2e0,&respawning,4);Seconds(110);
    CHECK(!g_roster_calls && clock_state.next-clock_state.age<=20.0 && clock_state.attempts>=3);
    unsigned before=g_roster_calls;double resumed=clock_state.age;g_mock_alive=1;memcpy(g_pm_mem+0x2e0,&active,4);Seconds(20);CHECK(g_roster_calls>before && clock_state.age-resumed<=20.0);
    before=g_roster_calls;g_mock_alive=0;g_mock_fail_read_addr=(uintptr_t)g_pm_mem+0x2e0;g_mock_fail_read_countdown=0;clock_state.next=clock_state.age;Seconds(1);CHECK(g_roster_calls==before && clock_state.next-clock_state.age>100);g_mock_fail_read_addr=0;
    memcpy(g_pm_mem+0x2e0,&respawning,4);role=HF_SESSION_HOST;clock_state.next=clock_state.age;Seconds(1);CHECK(g_roster_calls==before && clock_state.next-clock_state.age>100);role=HF_SESSION_SOLO;g_coop_seen_in_mission=0;
    g_owned_alias.blocked=1;clock_state.next=clock_state.age;Seconds(1);CHECK(g_roster_calls==before && clock_state.next-clock_state.age>100);g_owned_alias.blocked=0;
    g_normal_migration_block=1;clock_state.next=clock_state.age;Seconds(1);CHECK(g_roster_calls==before && clock_state.next-clock_state.age>100);
    printf("RESPAWN35_RETRY known_lifecycle2_dead_polls_zero_constructors=1 verified_respawn_within20s=1 unknown_read_coop_hostblock150s_preserved=1\n");
    g_mock_alive=1;memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}

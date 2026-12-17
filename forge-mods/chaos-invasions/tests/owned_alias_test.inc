/* Isolated owned-alias tests: fake SDK registration + actual existing queue/OnSpawn. */
static unsigned alias_entity_calls,alias_enemy_calls;
static int alias_fail_registration=-1;
static HfApi alias_test_api;
static uint8_t alias_rows[3][513][0x80];
static uint8_t alias_world[0xaf000],alias_level[0x3000];
static HfTag alias_test_published_tag;
static void* AliasTestRecord(HfMod* mod,HfRef entity,const char* comp,uint32_t layout,uint32_t size){
    (void)mod;
    if(CdAliasFamily(&g_owned_alias,entity)<0 || !comp || strcmp(comp,"TagComponentData")!=0 || layout!=25480438u || size!=sizeof(HfTag))return NULL;
    return &alias_test_published_tag;
}
static uint64_t AliasTestRegisterEntity(HfMod* mod,const HfEntityDef* def){
    (void)mod;int family=-1;for(int f=0;f<3;++f)if(!strcmp(def->name,kCdAliasNames[f]))family=f;
    if(family>=0){++alias_entity_calls;CHECK(def->size==sizeof *def && def->base==kCdAliasSpecs[family].base && !def->unit && !def->own_all && !def->behaviour && !def->behaviour_id && !def->model_from && def->add_tags && def->add_tags[0]==HF_TAG_NO_KILL_CREDIT && def->add_tags[1]==0);}
    return CdAliasHash(def->name);
}
static int AliasTestAddEnemy(HfMod* mod,const HfEnemy* def){
    (void)mod;int f=CdAliasFamily(&g_owned_alias,def->unit);CHECK(f>=0);++alias_enemy_calls;
    CHECK(!def->like && !strcmp(def->group,kCdAliasGroups[f]) && def->cost==6 && def->budget==1 && def->size_class==0 && def->alive_cap==4 && !def->flags && !def->packages[0] && !def->packages[1]);
    for(int d=0;d<10;++d)CHECK(def->weights[d]==(d>=6?1.0f:0.0f));
    return f==alias_fail_registration?1:0;
}
static void AliasTestPublish(int f,int duplicate){
    uintptr_t old=0;uint32_t count=0;uintptr_t descriptor=(uintptr_t)g_arena_game+FactionRosterRva(f);
    CHECK(ReadPtr(descriptor,&old) && ReadMem(descriptor+8,&count,4) && count<510);
    memcpy(alias_rows[f],(const void*)old,(size_t)count*0x80u);
    for(int n=0;n<1+duplicate;++n){uint8_t* row=alias_rows[f][count+(unsigned)n];memset(row,0,0x80);
        uint32_t group=(uint32_t)(CdAliasHash(kCdAliasGroups[f])>>32),cap=4;float cost=6,budget=1,w=1;
        memcpy(row,&group,4);memcpy(row+8,&g_owned_alias.resources[f],8);memcpy(row+0x18,&cap,4);memcpy(row+0x20,&cost,4);memcpy(row+0x24,&budget,4);
        for(unsigned at=0x48;at<=0x54;at+=4)memcpy(row+at,&w,4);
    }
    uintptr_t published=(uintptr_t)alias_rows[f];count+=(uint32_t)(1+duplicate);
    memcpy((void*)descriptor,&published,8);memcpy((void*)(descriptor+8),&count,4);
}
static void AliasTestPackages(int f){
    int base=-1;for(int i=0;i<g_lookup_count;++i)if(g_lookup_hashes[i]==kCdAliasBases[f])base=i;
    if(base<0){CHECK(g_lookup_count+2<64);base=g_lookup_count++;g_lookup_hashes[base]=kCdAliasBases[f];g_lookup_recs[base].pkg0=0xccd3300000000000ull+(unsigned)f;g_lookup_recs[base].pkg1=0;}
    uint64_t pkg=g_lookup_recs[base].pkg0;AddExeResidentPkg(pkg,1,4);CHECK(g_lookup_count<64);
    g_lookup_hashes[g_lookup_count]=g_owned_alias.resources[f];g_lookup_recs[g_lookup_count]=g_lookup_recs[base];++g_lookup_count;
}

static void AliasTestSetup(void){
    memset(&g_owned_alias,0,sizeof g_owned_alias);alias_entity_calls=alias_enemy_calls=0;alias_fail_registration=-1;
    memset(&alias_test_published_tag,0,sizeof alias_test_published_tag);alias_test_published_tag.tags[0]=HF_TAG_NO_KILL_CREDIT;
    SetupNormalCatchup(CHAOS_BUGS,11,98u);
    alias_test_api=*hf;alias_test_api.version=20;alias_test_api.register_entity=AliasTestRegisterEntity;alias_test_api.record=AliasTestRecord;alias_test_api.add_enemy=AliasTestAddEnemy;
    hf=&alias_test_api;CHECK(CdAliasRegister(&g_owned_alias,hf,self));CHECK(alias_entity_calls==3 && alias_enemy_calls==3);
    memset(alias_world,0,sizeof alias_world);memset(alias_level,0,sizeof alias_level);uintptr_t world=(uintptr_t)alias_world,level=(uintptr_t)alias_level;
    memcpy(g_arena_game+CD_LG_CONTEXT_RVA,&world,8);memcpy(alias_world+CD_LG_CONTEXT_OFF,&level,8);alias_level[CD_LG_DIFFICULTY_OFF]=11;
    g_normal_population_dispatch=1;g_normal_ownership_known=1;g_recent_frame_dt=.016f;
    AliasTestPublish(CHAOS_BOTS,0);AliasTestPackages(CHAOS_BOTS);
    CHECK(OwnedAliasRowForJob((uintptr_t)g_arena_game,CHAOS_BOTS,0)!=0);
}
static void AliasTestQueue(unsigned count){
    float anchor[3]={250,250,0},target[3]={0,0,0};CHECK(FixtureEnqueuePlatoonEx(CHAOS_BOTS,11,(int)count,0x3cu,anchor,target,1u)==(int)count);
    for(unsigned q=0;q<g_spawn_queue.count;++q)g_spawn_queue.jobs[(g_spawn_queue.head+q)%UK_SPAWN_QUEUE_CAP].row_slot=0;
}
static void AliasTestSpawn(unsigned n,uint32_t entity){
    uint8_t* row=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+(500u+n)*UK_EM_DESCRIPTOR_STRIDE;
    uint64_t resource=g_owned_alias.resources[CHAOS_BOTS];memcpy(row,&resource,8);memcpy(row+8,&entity,4);
    HfSpawnEvent e={0};e.info.size=sizeof e;e.info.kind=HF_ON_SPAWN;e.info.update=1000u+n;e.resource=resource;e.entity=entity;e.authority=1;
    OnSpawn(self,(const HfEventInfo*)&e,NULL);g_em_snap.valid=0;
}
static void TestOwnedAliasLedger(void){
    CHECK(CdAliasHash("clonedivers/chaos/v1/enemy_vulture_strafe")==0x7da414fb24e482dbull); /* existing loader golden */
    CdAliasPool p={0};HfApi api=*hf;unsigned before=alias_entity_calls;api.version=16;CHECK(!CdAliasRegister(&p,&api,self) && alias_entity_calls==before);
    memset(&p,0,sizeof p);api.version=17;api.size=offsetof(HfApi,add_enemy);CHECK(!CdAliasRegister(&p,&api,self) && alias_entity_calls==before);
    memset(&p,0,sizeof p);p.enabled=1;p.rows[0]=p.rows[1]=p.rows[2]=1;
    for(int i=0;i<4;++i)CHECK(CdAliasReserve(&p,0));CHECK(!CdAliasReserve(&p,0));
    for(int i=0;i<4;++i)CHECK(CdAliasReserve(&p,1));CHECK(!CdAliasReserve(&p,2) && CdAliasOutstanding(&p)==8);
    CHECK(CdAliasBirth(&p,0,33001,1)==1 && p.pending[0]==3 && CdAliasKnown(&p,0)==1);
    CHECK(CdAliasBirth(&p,0,33001,2)==0 && p.pending[0]==3);CdAliasDeath(&p,33001);
    CHECK(CdAliasKnown(&p,0)==0 && CdAliasBirth(&p,0,33001,3)==-1 && p.pending[0]==3);
    CdAliasBoundary(&p);CHECK(p.ambiguous && p.pending[0]==3 && !CdAliasCanReserve(&p,0));
    memset(&p,0,sizeof p);p.enabled=1;p.rows[0]=1;CHECK(CdAliasReserve(&p,0));CdAliasDeath(&p,33002);
    CHECK(CdAliasBirth(&p,0,33002,10)==-1 && p.pending[0]==1 && !CdAliasKnown(&p,0) && p.blocked);
    memset(&p,0,sizeof p);p.enabled=1;p.rows[0]=1;
    for(unsigned i=0;i<CD_ALIAS_IDENTITIES;++i){CHECK(CdAliasReserve(&p,0));CHECK(CdAliasBirth(&p,0,40000u+i,i)==1);CdAliasDeath(&p,40000u+i);}
    CHECK(!CdAliasCanReserve(&p,0) && !CdAliasOutstanding(&p));
    memset(&p,0,sizeof p);p.enabled=1;p.rows[0]=1;for(unsigned i=1;i<=CD_ALIAS_DEATH_LIMIT;++i)CdAliasDeath(&p,i);
    CHECK(p.death_count==CD_ALIAS_DEATH_LIMIT && !CdAliasCanReserve(&p,0));
}
static void TestOwnedAliasRowsAndOrders(void){
    const HfApi* saved=hf;
    AliasTestSetup();uintptr_t original=g_rosters[0][0].row_addr;
    g_mock_return_roster_entities=1;g_mock_roster_eid_variant=1;AliasTestQueue(4);
    DrainTheaterSpawnQueue((uintptr_t)g_arena_game,(uintptr_t)g_director_mem);
    CHECK(g_roster_calls<=UK_MAX_SPAWNS_PER_FRAME && g_spawn_queue.count>0);
    DrainTheaterSpawnQueue((uintptr_t)g_arena_game,(uintptr_t)g_director_mem);
    printf("ALIASDIAG pending=%u U=%d calls=%u q=%u live=%d global=%d\\n",g_owned_alias.pending[0],g_normal_uncertain[0],g_roster_calls,g_spawn_queue.count,g_tracker.total_live,NormalUnseenPotential());
    CHECK(g_owned_alias.pending[0]==4 && g_normal_uncertain[0]==0 && g_roster_calls==4 && !g_tracker.total_live);
    CHECK(g_rosters[0][0].row_addr==original && g_rosters[0][0].entity_hash==kCdAliasBases[0]);
    for(unsigned i=0;i<4;++i)AliasTestSpawn(i,90000u+i);
    CHECK(!g_owned_alias.pending[0] && CdAliasKnown(&g_owned_alias,0)==4 && g_tracker.total_live==4 && !g_normal_uncertain[0]);
    AliasTestSpawn(0,90000u);CHECK(!g_owned_alias.pending[0] && g_tracker.total_live==4);
    CHECK(!CdAliasCanReserve(&g_owned_alias,0));CdAliasDeath(&g_owned_alias,90000u);CHECK(CdAliasKnown(&g_owned_alias,0)==3);
    AliasTestSpawn(0,90000u);CHECK(CdAliasKnown(&g_owned_alias,0)==3 && !g_owned_alias.pending[0]);
    /* Return first is provisional. The later callback is the only adoption. */
    AliasTestSetup();g_mock_return_roster_entities=1;AliasTestQueue(1);DrainTheaterSpawnQueue((uintptr_t)g_arena_game,(uintptr_t)g_director_mem);
    CHECK(g_owned_alias.pending[0]==1 && !g_tracker.total_live);
    CHECK(strstr(last_trace_log,"returned_entity=80000")!=NULL);AliasTestSpawn(0,80000u);
    CHECK(!g_owned_alias.pending[0] && g_tracker.total_live==1);
    /* Synchronous reentrant callback consumes exactly the before-call credit. */
    AliasTestSetup();g_mock_return_roster_entities=1;g_mock_roster_emit_sync_callback=1;AliasTestQueue(1);
    DrainTheaterSpawnQueue((uintptr_t)g_arena_game,(uintptr_t)g_director_mem);g_mock_roster_emit_sync_callback=0;
    CHECK(!g_owned_alias.pending[0] && CdAliasKnown(&g_owned_alias,0)==1 && g_tracker.total_live==1 && !g_normal_uncertain[0]);
    /* Missing callback never expires; source reset/migration preserves debt. */
    AliasTestSetup();g_mock_return_roster_entities=1;g_mock_roster_eid_variant=1;AliasTestQueue(1);DrainTheaterSpawnQueue((uintptr_t)g_arena_game,(uintptr_t)g_director_mem);
    CHECK(g_owned_alias.pending[0]==1);ResetMissionState();CHECK(g_owned_alias.pending[0]==1 && g_owned_alias.ambiguous && NormalUnseenPotential()>=1);
    HandleHostMigration(1,0);HandleHostMigration(0,1);CHECK(g_owned_alias.pending[0]==1 && g_owned_alias.ambiguous);
    memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}
static void TestOwnedAliasRefusalAndParity(void){
    const HfApi* saved=hf;AliasTestSetup();uintptr_t game=(uintptr_t)g_arena_game,descriptor=game+FactionRosterRva(0);
    uintptr_t row=g_owned_alias.rows[0];CHECK(row);
    uint32_t count=0;memcpy(&count,(const void*)(descriptor+8),4);uint32_t too_many=513;memcpy((void*)(descriptor+8),&too_many,4);CHECK(!OwnedAliasRowForJob(game,0,0));memcpy((void*)(descriptor+8),&count,4);
    uint64_t absent=0;memcpy((void*)(row+8),&absent,8);CHECK(!OwnedAliasRowForJob(game,0,0));memcpy((void*)(row+8),&g_owned_alias.resources[0],8);
    memcpy(alias_rows[0][count],(const void*)row,0x80);uint32_t dup=count+1;memcpy((void*)(descriptor+8),&dup,4);CHECK(!OwnedAliasRowForJob(game,0,0));memcpy((void*)(descriptor+8),&count,4);
    g_mock_fail_read_addr=descriptor;g_mock_fail_read_countdown=1;CHECK(!OwnedAliasRowForJob(game,0,0));g_mock_fail_read_addr=0;
    CHECK(OwnedAliasRowForJob(game,0,0));role=HF_SESSION_HOST;CHECK(!OwnedAliasRowForJob(game,0,0));role=HF_SESSION_SOLO;g_coop_seen_in_mission=0;
    alias_level[CD_LG_DIFFICULTY_OFF]=12;CHECK(!OwnedAliasRowForJob(game,0,0));alias_level[CD_LG_DIFFICULTY_OFF]=6;CHECK(!OwnedAliasRowForJob(game,0,0));alias_level[CD_LG_DIFFICULTY_OFF]=11;
    CHECK(!OwnedAliasRowForJob(game,CHAOS_BUGS,0));g_faction_resident[0]=0;CHECK(!OwnedAliasRowForJob(game,0,0));g_faction_resident[0]=1;
    uint64_t pkg=g_lookup_recs[g_lookup_count-1].pkg0;g_lookup_recs[g_lookup_count-1].pkg0=0;CHECK(!OwnedAliasRowForJob(game,0,0));g_lookup_recs[g_lookup_count-1].pkg0=pkg;
    CHECK(OwnedAliasRowForJob(game,0,0));g_normal_ownership_known=0;CHECK(!OwnedAliasRowForJob(game,0,0));g_normal_ownership_known=1;
    /* Unsupported base does not borrow a guessed row: actual constructor is32. */
    g_rosters[0][0].entity_hash^=1;CHECK(!OwnedAliasRowForJob(game,0,0));g_rosters[0][0].entity_hash^=1;
    AliasTestSetup();g_mock_return_roster_entities=0;AliasTestQueue(1);DrainTheaterSpawnQueue((uintptr_t)g_arena_game,(uintptr_t)g_director_mem);
    CHECK(g_owned_alias.pending[0]==1 && g_normal_failed_constructor_age==clock_state.age);
    /* SDK16 registration fallback does not allocate aliases or credits. */
    memset(&g_owned_alias,0,sizeof g_owned_alias);alias_test_api.version=16;CHECK(!CdAliasRegister(&g_owned_alias,&alias_test_api,self));
    ResetMissionState();hf=saved;
}

static void TestOwnedAliasHealthEpochAndHeadroom(void){
    const HfApi* saved=hf;AliasTestSetup();uintptr_t game=(uintptr_t)g_arena_game;
    /* Partial SDK registration never enables a mixed alias cohort. */
    memset(&g_owned_alias,0,sizeof g_owned_alias);alias_entity_calls=alias_enemy_calls=0;alias_fail_registration=1;
    CHECK(!CdAliasRegister(&g_owned_alias,hf,self) && !g_owned_alias.enabled && g_owned_alias.blocked && alias_entity_calls==2 && alias_enemy_calls==2);
    alias_fail_registration=-1;AliasTestSetup();g_mock_return_roster_entities=1;g_mock_roster_eid_variant=1;AliasTestQueue(1);
    DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);CHECK(g_owned_alias.pending[0]==1);
    /* A non-alias same-faction actor cannot consume this pending credit. */
    HfSpawnEvent e={0};e.info.size=sizeof e;e.info.kind=HF_ON_SPAWN;e.entity=90909;e.resource=kCdAliasBases[0];e.authority=1;
    OnSpawn(self,(const HfEventInfo*)&e,NULL);CHECK(g_owned_alias.pending[0]==1);
    HfKillEvent dead={0};dead.info.size=sizeof dead;dead.info.kind=HF_ON_KILL;dead.victim=91000;
    OnOwnedAliasKill(self,(const HfEventInfo*)&dead,NULL);AliasTestSpawn(0,91000);
    CHECK(g_owned_alias.pending[0]==1 && !CdAliasKnown(&g_owned_alias,0) && g_owned_alias.blocked);
    /* Old epoch is not given a new credit; late observation retains ambiguity. */
    AliasTestSetup();g_mock_return_roster_entities=1;g_mock_roster_eid_variant=1;AliasTestQueue(1);DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);
    ResetMissionState();CHECK(g_owned_alias.pending[0]==1 && g_owned_alias.ambiguous);AliasTestSpawn(0,92000);
    CHECK(!g_owned_alias.pending[0] && CdAliasKnown(&g_owned_alias,0)==1 && g_owned_alias.ambiguous && !CdAliasCanReserve(&g_owned_alias,0));
    /* Generation uncertainty untracks but does NOT release owned actor debt. */
    AliasTestSetup();CHECK(CdAliasReserve(&g_owned_alias,0));CHECK(CdAliasBirth(&g_owned_alias,0,949,1)==1);
    CHECK(ChaosTrackerRecordSpawnAt(&g_tracker,0,949,0,clock_state.age));int (*alive_saved)(uint32_t)=g_mock.alive_override;g_mock.alive_override=NULL;
    ChaosBulkAliveCtx ctx={0};ctx.gens_ok=1;ctx.ent_size=1000;ctx.gens[949]=1;
    ChaosTrackerPrune(&g_tracker,EntityAlive,&ctx);CHECK(!g_tracker.total_live && CdAliasKnown(&g_owned_alias,0)==1 && OwnedAliasDebt(0)==1);
    /* Existing confirmed health read is enough to retire that exact identity. */
    uint32_t buckets[32][2]={{0}};uint8_t health[0x1b8]={0};uintptr_t bp=(uintptr_t)buckets;uint32_t cap=32,empty=0,mult=1,life=2;int32_t hp=0;
    buckets[949%32][0]=949;memcpy(g_hm_mem+0x1030,&bp,8);memcpy(g_hm_mem+0x1038,&cap,4);memcpy(g_hm_mem+0x103c,&empty,4);memcpy(g_hm_mem+0x1040,&mult,4);
    memcpy(health+0x14,&hp,4);memcpy(health+0x19c,&life,4);ctx.gens[949]=0;ctx.hm_ok=1;ctx.hm=(uintptr_t)g_hm_mem;ctx.hm_records=(uintptr_t)health;ctx.hm_cap=1;
    memcpy(ctx.health_header,g_hm_mem+0x1030,sizeof ctx.health_header);
    CHECK(!EntityAlive(949,&ctx) && CdAliasKnown(&g_owned_alias,0)==1 && OwnedAliasDebt(0)==1); /* initial zero is unknown */
    hp=100;life=1;memcpy(health+0x14,&hp,4);memcpy(health+0x19c,&life,4);CHECK(EntityAlive(949,&ctx) && CdAliasKnown(&g_owned_alias,0)==1);
    hp=0;life=2;memcpy(health+0x14,&hp,4);memcpy(health+0x19c,&life,4);CHECK(!EntityAlive(949,&ctx) && !CdAliasKnown(&g_owned_alias,0) && !OwnedAliasDebt(0));g_mock.alive_override=alive_saved;
    /* Fresh walking snapshot + unresolved alias prevents the last slot reuse. */
    AliasTestSetup();CHECK(CdAliasReserve(&g_owned_alias,0));SeedFairTiePrimaryDescriptors(CHAOS_BUGS,UK_MAX_WALKING_AI_CAP-1u);AliasTestQueue(1);
    DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);CHECK(g_roster_calls==0 && g_spawn_queue.count==1);
    uint8_t* rec=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+700u*UK_EM_DESCRIPTOR_STRIDE;uint64_t res=g_owned_alias.resources[0];uint32_t id=93000;
    memcpy(rec,&res,8);memcpy(rec+8,&id,4);g_em_snap.valid=0;DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);
    CHECK(g_roster_calls==0 && g_spawn_queue.count==1 && g_em_snap.walking_ai_slots==UK_MAX_WALKING_AI_CAP);
    /* Registered but absent rows are retried after publication, without native pool rewrite. */
    AliasTestSetup();uintptr_t descriptor=game+FactionRosterRva(0),native=(uintptr_t)g_bot_rows;uint32_t native_count=61;
    memcpy((void*)descriptor,&native,8);memcpy((void*)(descriptor+8),&native_count,4);CHECK(!OwnedAliasRowForJob(game,0,0));
    AliasTestPublish(0,0);CHECK(OwnedAliasRowForJob(game,0,0));
    uint32_t group=(uint32_t)(CdAliasHash(kCdAliasGroups[0])>>32),oldgroup=0;memcpy(&oldgroup,alias_rows[0][0],4);memcpy(alias_rows[0][0],&group,4);
    CHECK(!OwnedAliasRowForJob(game,0,0));memcpy(alias_rows[0][0],&oldgroup,4);
    uint64_t pkg=g_lookup_recs[g_lookup_count-1].pkg0;AddExeResidentPkg(pkg,1,0);CHECK(!OwnedAliasRowForJob(game,0,0));AddExeResidentPkg(pkg,1,4);CHECK(OwnedAliasRowForJob(game,0,0));
    memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}


static void TestOwnedAliasActualTickReplacement(void){
    const HfApi* saved=hf;AliasTestSetup();
    /* Explicit synthetic candidate Voteless base; runtime independently requires
     * this equality and refuses an unproven actual base. */
    memcpy(g_squid_rows[4]+8,&kCdAliasBases[1],8);g_rosters_loaded[1]=0;CHECK(ResolveCuratedRosterForFaction((uintptr_t)g_arena_game,1));
    AliasTestPublish(1,0);AliasTestPackages(1);
    for(int warm=0;warm<20 && !g_faction_resident[1];++warm)PreloadForeignFactionPackagesPaced((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,1.0f,HF_STATE_MISSION,0);
    CHECK(g_faction_resident[1]);CHECK(OwnedAliasRowForJob((uintptr_t)g_arena_game,1,0));
    for(int f=0;f<2;++f)for(int r=0;r<CHAOS_CURATED_PER_FACTION;++r)for(int d=0;d<10;++d){float w=r==0?1.0f:0.0f;memcpy(g_rosters[f][r].row_bytes+0x30u+(size_t)d*4u,&w,4);}
    g_mock_return_roster_entities=1;g_mock_roster_emit_sync_callback=1;unsigned killed=0;int elapsed=0,last_faction=-1;
    while(killed<40 && elapsed<600){Tick(self,1,NULL);++elapsed;
        CHECK(CdAliasOutstanding(&g_owned_alias)<=8 && CdAliasKnown(&g_owned_alias,0)<=4 && CdAliasKnown(&g_owned_alias,1)<=4);
        CHECK(!g_normal_uncertain[0] && !g_normal_uncertain[1]);if(clock_state.age<45)CHECK(!g_roster_calls);
        if(!g_spawn_queue.count && (CdAliasKnown(&g_owned_alias,0)==4 || CdAliasKnown(&g_owned_alias,1)==4)){
            int f=CdAliasKnown(&g_owned_alias,0)?0:1;CHECK(f!=last_faction);last_faction=f;
            for(unsigned i=0;i<g_owned_alias.identity_count;++i){CdAliasIdentity* id=&g_owned_alias.identities[i];if(id->status!=1)continue;
                HfKillEvent event={0};event.info.size=sizeof event;event.info.kind=HF_ON_KILL;event.victim=id->entity;OnOwnedAliasKill(self,(const HfEventInfo*)&event,NULL);
                CHECK(g_mock_dead_count<64);g_mock_dead_entities[g_mock_dead_count++]=id->entity;
                for(unsigned row=500;row<564;++row){uint8_t* rec=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+row*UK_EM_DESCRIPTOR_STRIDE;uint32_t eid=0;memcpy(&eid,rec+8,4);if(eid==id->entity)memset(rec,0,UK_EM_DESCRIPTOR_STRIDE);}
                ++killed;
            }
            g_em_snap.valid=0;
        }
    }
    CHECK(killed==40 && g_owned_alias.issued==40 && g_owned_alias.identity_count==40 && !CdAliasOutstanding(&g_owned_alias));
    Tick(self,1,NULL);CHECK(!g_tracker.total_live && g_tracker.mission_spawned==40 && !NormalUnseenPotential());
    CHECK(config.cooldown==150 && config.squad_size==4 && config.grace==45);
    printf("ALIAS_REPLACEMENT actual_tick=1 confirmed_births=40 confirmed_kills=40 lifetime=40 elapsed=%d pending=0 debt=0 caps=unchanged\n",elapsed);
    g_mock_roster_emit_sync_callback=0;memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}

typedef struct MixedAliasActor {uint64_t resource;uint32_t entity;double issued;int born,dead;uint8_t slot[24];} MixedAliasActor;
static MixedAliasActor mixed_alias_actors[256];static unsigned mixed_alias_count;
static void* MixedAliasConstructor(void* dir,const void* row,const float pos[3],uint32_t kind,uint32_t flags,const float target[3],const float* quat,const void* extra,float delay,uint32_t z){
    (void)dir;(void)pos;(void)flags;(void)target;(void)quat;(void)extra;(void)delay;(void)z;CHECK(kind==3 && mixed_alias_count<256);
    MixedAliasActor* a=&mixed_alias_actors[mixed_alias_count];memset(a,0,sizeof *a);memcpy(&a->resource,(const uint8_t*)row+8,8);a->entity=100000u+mixed_alias_count;a->issued=clock_state.age;
    uint8_t* rec=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+(500u+mixed_alias_count)*UK_EM_DESCRIPTOR_STRIDE;memcpy(rec,&a->resource,8);memset(rec+8,0,4);++mixed_alias_count;++g_roster_calls;return a->slot; /* actual24 EID0 shape */
}
static int MixedAliasAlive(uint32_t entity){for(unsigned i=0;i<mixed_alias_count;++i)if(mixed_alias_actors[i].entity==entity)return !mixed_alias_actors[i].dead;return 1;}
static void TestOwnedAliasMixedRosterLimit(void){
    const HfApi* saved=hf;AliasTestSetup();memcpy(g_squid_rows[4]+8,&kCdAliasBases[1],8);g_rosters_loaded[1]=0;CHECK(ResolveCuratedRosterForFaction((uintptr_t)g_arena_game,1));AliasTestPublish(1,0);AliasTestPackages(1);
    for(int warm=0;warm<20 && !g_faction_resident[1];++warm)PreloadForeignFactionPackagesPaced((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,1,HF_STATE_MISSION,0);CHECK(g_faction_resident[1]);
    /* Restore the actual deterministic mock roster's nonzero weights for every
     * curated infantry/heavy row; provide explicit resident mock heavy closure.
     * These are NOT claimed deployed native game weight/resource observations. */
    for(int f=0;f<2;++f){g_rosters_loaded[f]=0;CHECK(ResolveCuratedRosterForFaction((uintptr_t)g_arena_game,f));
        uint64_t package=g_lookup_recs[2+f].pkg0;AddExeResidentPkg(package,1,4);
        for(int row=6;row<CHAOS_CURATED_PER_FACTION;++row){CHECK(g_lookup_count<64);g_lookup_hashes[g_lookup_count]=g_rosters[f][row].entity_hash;g_lookup_recs[g_lookup_count].pkg0=package;g_lookup_recs[g_lookup_count++].pkg1=0;}
    }
    mixed_alias_count=0;memset(mixed_alias_actors,0,sizeof mixed_alias_actors);g_mock.spawn_roster_row=MixedAliasConstructor;g_mock.alive_override=MixedAliasAlive;g_prng_state=0xc0ffeeu;
    unsigned alias_births=0,other_births=0,heavy_births=0,first_block=0,tolerance_samples=0;int after_600_calls=-1;
    for(int second=0;second<1200;++second){Tick(self,1,NULL);
        for(unsigned i=0;i<mixed_alias_count;++i){MixedAliasActor* a=&mixed_alias_actors[i];
            uint8_t* rec=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+(500u+i)*UK_EM_DESCRIPTOR_STRIDE;
            if(!a->born && clock_state.age-a->issued>=5){a->born=1;memcpy(rec+8,&a->entity,4);HfSpawnEvent e={0};e.info.size=sizeof e;e.info.kind=HF_ON_SPAWN;e.info.update=(uint64_t)second;e.entity=a->entity;e.resource=a->resource;e.authority=1;OnSpawn(self,(const HfEventInfo*)&e,NULL);
                if(CdAliasFamily(&g_owned_alias,a->resource)>=0)++alias_births;else {++other_births;for(int f=0;f<2;++f)for(int r=6;r<CHAOS_CURATED_PER_FACTION;++r)if(g_rosters[f][r].entity_hash==a->resource)++heavy_births;}
                g_em_snap.valid=0;
            }
            if(a->born && !a->dead && clock_state.age-a->issued>=35){a->dead=1;HfKillEvent k={0};k.info.size=sizeof k;k.info.kind=HF_ON_KILL;k.victim=a->entity;OnOwnedAliasKill(self,(const HfEventInfo*)&k,NULL);memset(rec,0,UK_EM_DESCRIPTOR_STRIDE);g_em_snap.valid=0;}
        }
        CHECK(g_normal_uncertain[0]+g_normal_uncertain[1]<=32 && CdAliasOutstanding(&g_owned_alias)<=8);
        CHECK(CdAliasKnown(&g_owned_alias,0)<=4 && CdAliasKnown(&g_owned_alias,1)<=4);
        if(g_normal_uncertain[0]+g_normal_uncertain[1]==32 && !first_block)first_block=(unsigned)second;
        int planned[3];ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);CHECK(ChaosReadPlannedPopulation(planned));
        double total=(double)planned[0]+planned[1]+planned[2];if(total>0 && planned[2]/total>=.75 && planned[2]/total<=.85 && planned[0]/total>=.05 && planned[1]/total>=.05)++tolerance_samples;
        if(second==600)after_600_calls=(int)g_roster_calls;
    }
    CHECK(alias_births>0 && other_births>0 && heavy_births>0 && first_block>0);
    CHECK(g_normal_uncertain[0]+g_normal_uncertain[1]==32 && !CdAliasOutstanding(&g_owned_alias));
    CHECK((int)g_roster_calls==after_600_calls && g_tracker.total_live==0);
    printf("ALIAS_MIXED actual_tick=1 seed=c0ffee seconds=1200 alias_births=%u nonalias_births=%u heavies=%u permanent32U=32 saturated_at=%u tolerance_samples=%u/1200 final_foreign=0 sustained_ratio=FAIL_limited_provenance_only\n",alias_births,other_births,heavy_births,first_block,tolerance_samples);
    g_mock.spawn_roster_row=MockSpawnRosterRow;g_mock.alive_override=MockAlive;memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}
static void TestOwnedAliasActualInitialization(void){
    const HfApi* saved=hf;HfMod* saved_self=self;alias_test_api=*saved;alias_test_api.version=20;alias_test_api.register_entity=AliasTestRegisterEntity;alias_test_api.record=AliasTestRecord;alias_test_api.add_enemy=AliasTestAddEnemy;
    memset(&g_owned_alias,0,sizeof g_owned_alias);alias_entity_calls=alias_enemy_calls=0;alias_fail_registration=-1;subscriptions=ticks=fail_subscription=0;g_mock_on_alias_kill=NULL;
    role=HF_SESSION_SOLO;game_state=HF_STATE_SHIP;CHECK(hellforge_mod_init(&alias_test_api,saved_self)==0);
    CHECK(g_owned_alias.enabled && alias_entity_calls==3 && alias_enemy_calls==3 && g_mock_on_alias_kill==OnOwnedAliasKill && ticks==1);
    memset(&g_owned_alias,0,sizeof g_owned_alias);alias_entity_calls=alias_enemy_calls=0;subscriptions=ticks=0;fail_subscription=1;
    CHECK(hellforge_mod_init(&alias_test_api,saved_self)==0 && !g_owned_alias.enabled && g_owned_alias.blocked && ticks==1);
    fail_subscription=0;memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;self=saved_self;ResetMissionState();
}
static void TestOwnedAliasExperiment(void){TestOwnedAliasLedger();TestOwnedAliasRowsAndOrders();TestOwnedAliasRefusalAndParity();TestOwnedAliasHealthEpochAndHeadroom();TestOwnedAliasActualTickReplacement();TestOwnedAliasMixedRosterLimit();TestOwnedAliasActualInitialization();}

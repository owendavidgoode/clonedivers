/* Actual recycler calls with full identity/health fixtures, no native world. */
static unsigned recycler_positions;
static int RecyclerPositionRead(uintptr_t address,void* buffer,size_t size)
{
    if(address==(uintptr_t)g_tm_data[1]+0x2e0)++recycler_positions;
    return MockRead(address,buffer,size);
}
static void TestEmergencyRecyclerRotation(void)
{
    const HfApi* saved=hf;
    for(unsigned tracked=0;tracked<=129;tracked+=129){
        D12Setup38(0);ChaosTrackerReset(&g_tracker);landed=1;g_pins_ok=1;
        uintptr_t game=(uintptr_t)g_arena_game;
        float farpos[3]={700,200,10},players[1][3]={{100,200,10}};
        static KV32 positions[1024];
        memset(positions,0xff,sizeof positions);
        memcpy(g_tm_mem+0x40,&(uintptr_t){(uintptr_t)positions},8);
        memcpy(g_tm_mem+0x48,&(uint32_t){1024},4);
        memcpy(g_tm_data[1]+0x2e0,farpos,12);
        uint8_t* rows=g_emgr_mem+UK_EM_DESCRIPTORS_OFF;
        memset(rows,0,(size_t)UK_EM_MAX_DESCRIPTOR_CAP*UK_EM_DESCRIPTOR_STRIDE);
        for(unsigned i=0;i<700;++i){
            uint32_t eid=100000u+i;
            uint8_t* row=rows+i*UK_EM_DESCRIPTOR_STRIDE;
            memcpy(row,&(uint64_t){0x0002ba767df856f3ull},8);memcpy(row+8,&eid,4);row[0x14]=1;
            positions[eid%1024]=(KV32){eid,1};
            if(i<tracked)CHECK(ChaosTrackerRecordSpawnAt(&g_tracker,CHAOS_BUGS,eid,0,0));
        }
        g_em_snap.valid=0;ChaosRefreshEmSnapshot(game,200);
        CHECK(g_em_snap.valid && g_em_snap.walking_ai_slots==700);
        /* Each populated source starts with 128 living actors, then a witnessed death. */
        for(unsigned i=128;i<=128+tracked;i+=129){
            ChaosRecycleObserveKill(100000u+i);CHECK(g_recycle_history[i].killed);
            memcpy(d12_health38[400+i]+0x14,&(int32_t){0},4);
            memcpy(d12_health38[400+i]+0x19c,&(uint32_t){2},4);
        }
        HfApi hook=*hf;hook.read=RecyclerPositionRead;hf=&hook;
        unsigned before=g_remove_entity_calls,max_positions=0;
        int dead=g_mock_dead_count;
        for(unsigned tick=0;tick<4;++tick){
            recycler_positions=0;
            RecycleFarEnemyStragglers(game,players,1,200+tick*.016,.016f);
            if(!tick)CHECK(g_remove_entity_calls==before);
            if(max_positions<recycler_positions)max_positions=recycler_positions;
        }
        printf("RECYCLER_FAIR tracked=%u removals=%u max_positions=%u\n",tracked,g_remove_entity_calls-before,max_positions);
        CHECK(g_remove_entity_calls==before+1u+(tracked!=0) && max_positions<=128);
        CHECK(g_mock_dead_entities[dead]==100128u);
        if(tracked)CHECK(g_mock_dead_entities[dead+1]==100257u && !ChaosTrackerHasEntity(&g_tracker,100128u));
        CHECK(g_recycle_cursor.untracked && (!tracked || g_recycle_cursor.tracked));
        if(tracked){
            /* Force a capture from a different manager without resetting the mission. */
            g_em_snap.em_root=(uintptr_t)rows;
            g_em_snap.valid=0;ChaosRefreshEmSnapshot(game,201);
            CHECK(g_em_snap.valid && g_em_snap.em_root==(uintptr_t)g_emgr_mem);
            CHECK(!g_recycle_cursor.tracked && !g_recycle_cursor.untracked && !g_recycle_cursor.untracked_due);
        }
        hf=saved;ResetMissionState();
        CHECK(!g_recycle_cursor.tracked && !g_recycle_cursor.untracked && !g_recycle_cursor.untracked_due);
    }
}
/* Inject changes at the independent poll and the removal return. */
static unsigned final_trial,final_reads;
static uint8_t *final_hp,*final_row;
static uintptr_t final_life;
static int FinalPollRead(uintptr_t address,void* buffer,size_t size)
{
    if(address==final_life && ++final_reads==2){
        if(final_trial==8)final_row[12]^=1;
        if(final_trial==9)++g_mission_epoch;
        if(final_trial==10)role=HF_SESSION_JOINER;
    }
    if(final_trial==6 && address==(uintptr_t)final_hp+0x14 && final_reads==1){
        int32_t hp=125;uint32_t life=0;memcpy(final_hp+0x14,&hp,4);memcpy(final_hp+0x19c,&life,4);
    }
    return MockRead(address,buffer,size);
}
static void FinalPollSession(HfMod* m,HfSession* s)
{
    if(final_trial==7 && final_reads==1)g_tracker.units[0].entity=810044u;
    Session(m,s);
}
static void FinalPollRemove(void* em,uint32_t entity)
{
    MockRemoveEntity(em,entity);
    if(final_trial==11)g_tracker.units[0].entity=810044u;
    if(final_trial==12)++g_mission_epoch;
}
static void TestDeadOnlyRecycler40(void){
 const HfApi* saved=hf;FullAliasSetup(CHAOS_BUGS);ChaosTrackerReset(&g_tracker);
 memset(g_emgr_mem+UK_EM_DESCRIPTORS_OFF,0,(size_t)UK_EM_MAX_DESCRIPTOR_CAP*UK_EM_DESCRIPTOR_STRIDE);
 memset(g_recycle_history,0,sizeof g_recycle_history);
 uint8_t manager[0x100]={0},generations[1024]={0},health[0x1b8]={0};uint32_t buckets[32][2]={{0}};
 uintptr_t manager_ptr=(uintptr_t)manager,gens=(uintptr_t)generations,hm=(uintptr_t)g_hm_mem,records=(uintptr_t)health,bp=(uintptr_t)buckets;uint32_t size=1024,cap=32,count=1,empty=0,mult=1;
 memcpy(g_arena_exe+CHAOS_EXE_ENTITIES_RVA,&manager_ptr,8);memcpy(manager+0x80,&size,4);memcpy(manager+0x88,&gens,8);memcpy(g_arena_game+CHAOS_HEALTH_RVA,&hm,8);
 memcpy(g_hm_mem+0x1020,&count,4);memcpy(g_hm_mem+0x1058,&records,8);memcpy(g_hm_mem+0x1030,&bp,8);memcpy(g_hm_mem+0x1038,&cap,4);memcpy(g_hm_mem+0x103c,&empty,4);memcpy(g_hm_mem+0x1040,&mult,4);
 uint32_t eid=949;uint64_t resource=0x0002ba767df856f3ull;uint8_t* row=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+500u*UK_EM_DESCRIPTOR_STRIDE;memcpy(row,&resource,8);memcpy(row+8,&eid,4);row[0x14]=1;
 buckets[eid%32][0]=eid;buckets[eid%32][1]=0;g_tm_buckets[eid%32].k=eid;g_tm_buckets[eid%32].v=eid%32;float farpos[3]={700,200,10},players[1][3]={{100,200,10}};memcpy(g_tm_data[eid%32]+0x2e0,farpos,12);
 CHECK(ChaosTrackerRecordSpawnAt(&g_tracker,CHAOS_BUGS,eid,0,0));landed=1;g_pins_ok=1;g_straggler_recycle_s=1;int32_t hp=125;uint32_t life=0;memcpy(health+0x14,&hp,4);memcpy(health+0x19c,&life,4);g_em_snap.valid=0;
 unsigned before=g_remove_entity_calls;CdAliasPool debt=g_owned_alias;
 RecycleFarEnemyStragglers((uintptr_t)g_arena_game,players,1,200,1);CHECK(g_remove_entity_calls==before && g_recycle_history[500].positive);
 hp=0;life=2;memcpy(health+0x14,&hp,4);memcpy(health+0x19c,&life,4);
 RecycleFarEnemyStragglers((uintptr_t)g_arena_game,players,1,201,1);CHECK(g_remove_entity_calls==before+1 && !memcmp(&debt,&g_owned_alias,sizeof debt));
 /* Fresh initial-zero and stale generation retain current actor despite emergency pressure. */
 ChaosTrackerReset(&g_tracker);memset(g_recycle_history,0,sizeof g_recycle_history);
 for(uint32_t i=0;i<700;++i){uint8_t* r=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+(size_t)i*UK_EM_DESCRIPTOR_STRIDE;uint32_t e=10000+i;memcpy(r,&resource,8);memcpy(r+8,&e,4);r[0x14]=1;}memcpy(row+8,&eid,4);g_em_snap.valid=0;
 before=g_remove_entity_calls;RecycleFarEnemyStragglers((uintptr_t)g_arena_game,players,1,202,.016f);CHECK(g_remove_entity_calls==before && g_em_snap.walking_ai_slots==700 && g_em_snap.valid);
 /* Positive kill witness still needs current full generation and descriptor identity. */
 ChaosRecycleObserveKill(eid);generations[eid]=1;RecycleFarEnemyStragglers((uintptr_t)g_arena_game,players,1,203,.016f);CHECK(g_remove_entity_calls==before);
 generations[eid]=0;g_mock_fail_read_addr=gens+eid;g_mock_fail_read_countdown=0;RecycleFarEnemyStragglers((uintptr_t)g_arena_game,players,1,204,.016f);CHECK(g_remove_entity_calls==before);g_mock_fail_read_addr=0;
 uint32_t reused=eid|(1u<<22);memcpy(row+8,&reused,4);g_em_snap.valid=0;g_tm_buckets[eid%32].k=reused;RecycleFarEnemyStragglers((uintptr_t)g_arena_game,players,1,205,.016f);CHECK(g_remove_entity_calls==before && !g_recycle_history[500].killed);
 /* Cached snapshot is insufficient if current descriptor unit/flags/resource changes. */
 memcpy(row+8,&eid,4);g_tm_buckets[eid%32].k=eid;g_em_snap.valid=0;ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,205.1);ChaosRecycleObserveKill(eid);
 ChaosRecycleDeathPass changed;ChaosPrepareRecycleDeathPass(&changed,(uintptr_t)g_arena_game);row[12]^=1;CHECK(!ChaosRecyclePositiveDeath(&changed,eid));row[12]^=1;
 uint64_t different=resource^1u;memcpy(row,&different,8);ChaosPrepareRecycleDeathPass(&changed,(uintptr_t)g_arena_game);CHECK(!ChaosRecyclePositiveDeath(&changed,eid));memcpy(row,&resource,8);
 /* Current healthy record overrides historical kill, without ownership side effects. */
 hp=125;life=0;memcpy(health+0x14,&hp,4);memcpy(health+0x19c,&life,4);ChaosPrepareRecycleDeathPass(&changed,(uintptr_t)g_arena_game);CHECK(!ChaosRecyclePositiveDeath(&changed,eid));hp=0;life=2;memcpy(health+0x14,&hp,4);memcpy(health+0x19c,&life,4);
 /* Restore exact killed identity: emergency may remove positive-dead, never the live/unknown fillers. */
 memcpy(row+8,&eid,4);g_tm_buckets[eid%32].k=eid;g_em_snap.valid=0;ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,206);ChaosRecycleObserveKill(eid);RecycleFarEnemyStragglers((uintptr_t)g_arena_game,players,1,206,.016f);CHECK(g_remove_entity_calls==before+1);
 /* Explicit candidate/hash exhaustion refuses; no ownership/capacity credit. */
 memset(row,0,UK_EM_DESCRIPTOR_STRIDE);memcpy(row,&resource,8);memcpy(row+8,&eid,4);row[0x14]=1; /* new retained descriptor fixture after mock native removal */
 ChaosRecycleDeathPass pass;g_em_snap.valid=0;ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,207);ChaosPrepareRecycleDeathPass(&pass,(uintptr_t)g_arena_game);pass.checks=128;CHECK(!ChaosRecyclePositiveDeath(&pass,eid));
 g_recycle_history[500].killed=0;g_recycle_history[500].positive=1;ChaosPrepareRecycleDeathPass(&pass,(uintptr_t)g_arena_game);pass.hash_budget=0;CHECK(!ChaosRecyclePositiveDeath(&pass,eid));CHECK(!memcmp(&debt,&g_owned_alias,sizeof debt));
 /* Historical kill cannot bypass zero/exhausted hash budget or failed CURRENT health read. */
 ChaosRecycleObserveKill(eid);CHECK(g_recycle_history[500].killed);
 ChaosPrepareRecycleDeathPass(&pass,(uintptr_t)g_arena_game);pass.hash_budget=0;CHECK(!ChaosRecyclePositiveDeath(&pass,eid));
 ChaosPrepareRecycleDeathPass(&pass,(uintptr_t)g_arena_game);pass.hash_budget=1;CHECK(!ChaosRecyclePositiveDeath(&pass,eid) && pass.hash_budget==0);
 ChaosPrepareRecycleDeathPass(&pass,(uintptr_t)g_arena_game);g_mock_fail_read_addr=(uintptr_t)health+0x14;g_mock_fail_read_countdown=0;CHECK(!ChaosRecyclePositiveDeath(&pass,eid));g_mock_fail_read_addr=0;
 hp=125;life=0;memcpy(health+0x14,&hp,4);memcpy(health+0x19c,&life,4);ChaosPrepareRecycleDeathPass(&pass,(uintptr_t)g_arena_game);CHECK(!ChaosRecyclePositiveDeath(&pass,eid) && !g_recycle_history[500].killed);
 /* Unit changes between captures invalidate earlier positive and killed history even if EID/resource match. */
 hp=0;life=2;memcpy(health+0x14,&hp,4);memcpy(health+0x19c,&life,4);g_recycle_history[500].killed=1;row[12]^=1;g_em_snap.valid=0;ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,208);ChaosPrepareRecycleDeathPass(&pass,(uintptr_t)g_arena_game);CHECK(!ChaosRecyclePositiveDeath(&pass,eid) && !g_recycle_history[500].positive && !g_recycle_history[500].killed);
 CHECK(!memcmp(&debt,&g_owned_alias,sizeof debt));
 /* A tracked alias can die between two 250ms tracker polls. The emergency
  * pass removes it before the next poll. Exercise real independent health,
  * including refusal when only the recycler saw the terminal record. */
 alias_level[CD_LG_DIFFICULTY_OFF]=12;ChaosSyncLiveDifficultyConfig((uintptr_t)g_arena_game);
 CHECK(D12OwnedScope((uintptr_t)g_arena_game));g_d12_owned_ever=1;
 int (*saved_alive)(uint32_t)=g_mock.alive_override;g_mock.alive_override=NULL;
 CHECK(CdAliasReserve(&g_owned_alias,1)); /* unrelated pending obligation */
 for(unsigned n=0;n<14;++n){
    unsigned trial=(n+7)%14;
    ChaosTrackerReset(&g_tracker);
    uint32_t id=eid|((trial+1)<<22);generations[eid]=(uint8_t)(trial+1);
    buckets[eid%32][0]=id;g_tm_buckets[eid%32].k=id;
    memset(row,0,UK_EM_DESCRIPTOR_STRIDE);memcpy(row,g_owned_alias.resources+(trial==4?1:2),8);memcpy(row+8,&id,4);row[0x14]=1;
    CHECK(CdAliasReserve(&g_owned_alias,2) && CdAliasBirth(&g_owned_alias,2,id,1)==1);
    CHECK(ChaosTrackerRecordSpawnAt(&g_tracker,CHAOS_BUGS,id,0,0));
    for(uint32_t i=0;i<32;++i)ChaosTrackerRecordSpawnAt(&g_tracker,CHAOS_BUGS,10000+i,0,0);
    CHECK(g_tracker.total_live==33);
    hp=125;life=0;memcpy(health+0x14,&hp,4);memcpy(health+0x19c,&life,4);
    if(trial!=0)CHECK(EntityAlive(id,NULL) && g_owned_alias.identities[CdAliasFind(&g_owned_alias,id)].seen_alive);
    g_em_snap.valid=0;
    before=g_remove_entity_calls;
    RecycleFarEnemyStragglers((uintptr_t)g_arena_game,players,1,210+trial,.016f);
    CHECK(g_em_snap.walking_ai_slots==700 && g_remove_entity_calls==before && g_recycle_history[500].positive);
    hp=0;life=2;memcpy(health+0x14,&hp,4);memcpy(health+0x19c,&life,4);
    unsigned known=CdAliasKnown(&g_owned_alias,2);
    HfApi hooked=*hf;const HfApi* original_api=hf;
    hooked.read=FinalPollRead;hooked.session=FinalPollSession;hf=&hooked;
    final_trial=trial;final_reads=0;final_hp=health;final_row=row;final_life=(uintptr_t)health+0x19c;
    g_mock.remove_entity=FinalPollRemove;
    if(trial==1){g_mock_fail_read_addr=(uintptr_t)health+0x14;g_mock_fail_read_countdown=1;}
    if(trial==2)g_owned_alias.ambiguous=1;
    if(trial==3){g_mock_fail_read_addr=(uintptr_t)generations+eid;g_mock_fail_read_countdown=2;}
    if(trial==5)CdAliasBoundary(&g_owned_alias);
    RecycleFarEnemyStragglers((uintptr_t)g_arena_game,players,1,210.016+trial,.016f);
    g_mock.remove_entity=MockRemoveEntity;hf=original_api;role=HF_SESSION_SOLO;
    g_mock_fail_read_addr=0;g_mock_fail_read_countdown=-1;g_owned_alias.ambiguous=0;
    int veto=trial==1 || trial==3 || (trial>=6 && trial<=10);
    if(trial==7 || trial==6 || trial==11 || trial==12)
        printf("TRACKER_FINAL trial=%u requested=%u removals=%u last=%u slot=%u active=%u\n",
            trial,id,g_remove_entity_calls-before,g_last_removed_entity,g_tracker.units[0].entity,g_tracker.units[0].active);
    CHECK(g_remove_entity_calls==before+!veto);
    if(trial==7 || trial==11)CHECK(g_tracker.units[0].active && g_tracker.units[0].entity==810044u);
    else if(trial==12)CHECK(g_tracker.units[0].active && g_tracker.units[0].entity==id);
    else CHECK(ChaosTrackerHasEntity(&g_tracker,id)==veto);
    if(trial==0 || trial==2 || trial==4 || trial==5)CHECK(final_reads==1);
    if(trial>=6 && trial!=7)CHECK(final_reads==2);
    CHECK(CdAliasKnown(&g_owned_alias,2)==known-(trial>=11));
    CHECK(CdAliasDeathSeen(&g_owned_alias,id)==(trial>=11));
 }
 CHECK(g_owned_alias.pending[1]==1 && g_owned_alias.death_count==3);
 g_mock.alive_override=saved_alive;
 printf("RECYCLE40 actual_ordinary_live_preserved=1 prior_positive_terminal_removed=1 emergency700_initialzero_unknown_preserved=1 kill_full_generation_required=1 unreadable_reuse_blocked=1 saturation_no_credit=1 bounded_reads=1\n");hf=saved;ResetMissionState();
}



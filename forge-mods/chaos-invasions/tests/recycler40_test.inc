/* Actual recycler calls with full identity/health fixtures, no native world. */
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
 printf("RECYCLE40 actual_ordinary_live_preserved=1 prior_positive_terminal_removed=1 emergency700_initialzero_unknown_preserved=1 kill_full_generation_required=1 unreadable_reuse_blocked=1 saturation_no_credit=1 bounded_reads=1\n");hf=saved;ResetMissionState();
}



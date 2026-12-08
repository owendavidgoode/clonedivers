/*36 actual D12 selectors; no ownership extension or living-capacity retirement. */
static void TestD12Observation36(void){
 const HfApi* saved=hf;FullAliasSetup(CHAOS_BUGS);static HfApi api36;api36=*hf;api36.version=17;hf=&api36;alias_level[CD_LG_DIFFICULTY_OFF]=12;
 CHECK(ChaosD12HealthSelection((uintptr_t)g_arena_game) && !OwnedAliasLane((uintptr_t)g_arena_game,0));
 uint8_t manager[0x100]={0},generations[1024]={0},health[20][0x1b8]={{0}};uint32_t buckets[64][2]={{0}};
 uintptr_t manager_ptr=(uintptr_t)manager,generations_ptr=(uintptr_t)generations,hm=(uintptr_t)g_hm_mem,records=(uintptr_t)health,buckets_ptr=(uintptr_t)buckets;uint32_t size=1024,cap=64,count=20,empty=0,mult=1;
 memcpy(g_arena_exe+CHAOS_EXE_ENTITIES_RVA,&manager_ptr,8);memcpy(manager+0x80,&size,4);memcpy(manager+0x88,&generations_ptr,8);memcpy(g_arena_game+CHAOS_HEALTH_RVA,&hm,8);
 memcpy(g_hm_mem+0x1020,&count,4);memcpy(g_hm_mem+0x1058,&records,8);memcpy(g_hm_mem+0x1030,&buckets_ptr,8);memcpy(g_hm_mem+0x1038,&cap,4);memcpy(g_hm_mem+0x103c,&empty,4);memcpy(g_hm_mem+0x1040,&mult,4);
 for(unsigned i=0;i<20;++i){unsigned entity=900u+i;uint8_t* row=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+(500u+i)*UK_EM_DESCRIPTOR_STRIDE;uint64_t resource=g_rosters[0][0].entity_hash;memcpy(row,&resource,8);memcpy(row+8,&entity,4);buckets[entity%64][0]=entity;buckets[entity%64][1]=i;int32_t hp=100;memcpy(health[i]+0x14,&hp,4);}
 g_em_snap.valid=0;ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);ChaosPopulationObservation view;CHECK(ChaosReadD12Observation(&view) && view.known_live[0]==20);CdAliasPool ledger=g_owned_alias;ChaosTracker tracker=g_tracker;ChaosSpawnQueue queue=g_spawn_queue;
 uint64_t builds=g_d12_observation_cache.builds;unsigned reads=trace_read_calls;for(int i=0;i<100;++i)CHECK(ChaosReadD12Observation(&view));CHECK(trace_read_calls==reads && g_d12_observation_cache.builds==builds && g_d12_observation_cache.hits>=100);
 /* Health/kill changes inside the same capture retain declared sample-time view. */
 for(unsigned i=0;i<20;++i){int32_t hp=0;uint32_t life=2;memcpy(health[i]+0x14,&hp,4);memcpy(health[i]+0x19c,&life,4);}ChaosPopulationObserveKill(900);
 CHECK(ChaosReadD12Observation(&view) && view.known_live[0]==20 && g_d12_observation_cache.builds==builds);
 double captured=g_em_snap.captured_age;uint64_t serial=g_em_capture_serial;g_em_snap.valid=0;ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,captured);CHECK(g_em_capture_serial!=serial);CHECK(ChaosReadD12Observation(&view) && view.known_dead[0]==20 && !view.possible[0] && g_d12_observation_cache.builds==builds+1);
 int raw[3],planned[3];CHECK(ChaosReadRawPlannedPopulation(raw) && ChaosReadPlannedPopulation(planned));CHECK(raw[0]==20 && planned[0]==0 && raw[2]==98 && planned[2]==98);
 g_last_foreign_faction=1;int raw_pick=ChaosChoosePopulationTargetFair(CHAOS_BUGS,raw,24,7u,1);CHECK(raw_pick==CHAOS_BUGS);CHECK(ChooseTheaterPopulationFaction((uintptr_t)g_arena_game,CHAOS_BUGS,11,24)!=CHAOS_BUGS); /* actual12/director11 */
 CHECK(ChooseTheaterPopulationFaction((uintptr_t)g_arena_game,CHAOS_BUGS,12,20)==ChaosChoosePopulationTargetFair(CHAOS_BUGS,planned,20,7u,1));
 /* Deferred commitments are appended fresh to the cached base, never cached. */
 g_tracker.reserved[1]=3;CHECK(ChaosReadPlannedPopulation(planned) && planned[1]==3);g_tracker.reserved[1]=1;CHECK(ChaosReadPlannedPopulation(planned) && planned[1]==1);g_tracker.reserved[1]=0;
 CHECK(!memcmp(&ledger,&g_owned_alias,sizeof ledger) && !memcmp(&tracker,&g_tracker,sizeof tracker) && !memcmp(&queue,&g_spawn_queue,sizeof queue));CHECK(g_em_snap.live_slots>=118);
 role=HF_SESSION_HOST;CHECK(!ChaosD12HealthSelection((uintptr_t)g_arena_game) && ChaosReadPlannedPopulation(planned) && planned[0]==20);role=HF_SESSION_SOLO;g_coop_seen_in_mission=0;api36.version=16;CHECK(!ChaosD12HealthSelection((uintptr_t)g_arena_game) && ChaosReadPlannedPopulation(planned) && planned[0]==20);api36.version=17;
 alias_level[CD_LG_DIFFICULTY_OFF]=11;CHECK(!ChaosD12HealthSelection((uintptr_t)g_arena_game));alias_level[CD_LG_DIFFICULTY_OFF]=12;
 /* Generation mismatch/initial zero cannot be promoted to known-dead. */
 memset(g_population_health_history,0,sizeof g_population_health_history);g_em_snap.valid=0;ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,captured);CHECK(ChaosReadD12Observation(&view) && !view.known_dead[0] && view.unknown[0]==20);
 generations[900]=1;g_em_snap.valid=0;ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,captured);CHECK(ChaosReadD12Observation(&view) && !view.known_dead[0] && view.unknown[0]==20);
 /* Healthless and budget exhaustion remain possible, without extra cache work. */
 uint32_t full[4096][2];for(unsigned i=0;i<4096;++i){full[i][0]=1000000u+i;full[i][1]=0;}uintptr_t full_ptr=(uintptr_t)full;cap=4096;memcpy(g_hm_mem+0x1030,&full_ptr,8);memcpy(g_hm_mem+0x1038,&cap,4);
 g_em_snap.valid=0;ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,captured);CHECK(ChaosReadD12Observation(&view) && view.hash_budget_exhausted && !view.hash_reads_remaining && view.unknown[0]==20 && !view.known_dead[0]);builds=g_d12_observation_cache.builds;reads=trace_read_calls;CHECK(ChaosReadD12Observation(&view) && trace_read_calls==reads && g_d12_observation_cache.builds==builds);
 g_tracker.reserved[1]=2;g_ultrakill.battalions[0].active=1;g_ultrakill.battalions[0].faction=1;g_ultrakill.battalions[0].unit_count=7;CHECK(ChaosReadPlannedPopulation(planned) && planned[1]==9);g_ultrakill.battalions[0].unit_count=3;CHECK(ChaosReadPlannedPopulation(planned) && planned[1]==5);g_tracker.reserved[1]=0;memset(g_ultrakill.battalions,0,sizeof g_ultrakill.battalions);
 /* Reverse retained-primary case: raw60 favors foreign, possible40 favors primary. */
 memset(g_emgr_mem+UK_EM_DESCRIPTORS_OFF,0,(size_t)UK_EM_MAX_DESCRIPTOR_CAP*UK_EM_DESCRIPTOR_STRIDE);memset(g_population_health_history,0,sizeof g_population_health_history);memset(buckets,0,sizeof buckets);cap=64;memcpy(g_hm_mem+0x1030,&buckets_ptr,8);memcpy(g_hm_mem+0x1038,&cap,4);generations[900]=0;
 uint64_t bug_resource=g_rosters[CHAOS_BUGS][0].entity_hash;
 for(unsigned i=0;i<40;++i){uint8_t* row=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+i*UK_EM_DESCRIPTOR_STRIDE;uint32_t entity=5000u+i;memcpy(row,&bug_resource,8);memcpy(row+8,&entity,4);}
 for(unsigned i=0;i<20;++i){uint8_t* row=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+(500u+i)*UK_EM_DESCRIPTOR_STRIDE;uint32_t entity=900u+i;memcpy(row,&bug_resource,8);memcpy(row+8,&entity,4);buckets[entity%64][0]=entity;buckets[entity%64][1]=i;int32_t hp=100;uint32_t life=0;memcpy(health[i]+0x14,&hp,4);memcpy(health[i]+0x19c,&life,4);}
 g_em_snap.valid=0;ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,captured);CHECK(ChaosReadD12Observation(&view) && view.known_live[2]==20);
 for(unsigned i=0;i<20;++i){int32_t hp=0;uint32_t life=2;memcpy(health[i]+0x14,&hp,4);memcpy(health[i]+0x19c,&life,4);}
 g_em_snap.valid=0;ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,captured);CHECK(ChaosReadRawPlannedPopulation(raw) && ChaosReadPlannedPopulation(planned) && raw[2]==60 && planned[2]==40);
 for(int batch=20;batch<=24;batch+=4){CHECK(ChaosChoosePopulationTargetFair(CHAOS_BUGS,raw,batch,7u,1)!=CHAOS_BUGS);CHECK(ChooseTheaterPopulationFaction((uintptr_t)g_arena_game,CHAOS_BUGS,12,batch)==CHAOS_BUGS);}
 CHECK(!memcmp(&ledger,&g_owned_alias,sizeof ledger) && g_em_snap.live_slots==60);
 g_em_snap.valid=0;CHECK(!ChaosReadD12Observation(&view) && !g_d12_observation_cache.valid);
 ResetMissionState();CHECK(!g_d12_observation_cache.valid && !g_d12_observation_cache.builds);memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
 printf("D12_OBSERVATION36 actual_selectors_batch24_promotion20=PASS live12_director11=PASS raw_capacity_and_debt_unchanged=1 repeated100_cached_no_reads=1 reused_capture_age_new_serial=1 deferred_fresh=1 initialzero_generation_unknown=1 outside_scope_raw=1 mission_reset=1\n");
}

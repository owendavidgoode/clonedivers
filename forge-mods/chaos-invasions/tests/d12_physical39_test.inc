/*39 authoritative co-op physical denominator only; no private ownership/wire extension. */
static void TestD12PhysicalHost39(void){
 const HfApi* saved=hf;FullAliasSetup(CHAOS_BUGS);uintptr_t game=(uintptr_t)g_arena_game;alias_level[CD_LG_DIFFICULTY_OFF]=12;ChaosSyncLiveDifficultyConfig(game);role=HF_SESSION_HOST;g_last_foreign_faction=1;
 ChaosRefreshEmSnapshot(game,clock_state.age);for(int i=0;i<3;++i){g_ultrakill.battalions[i].active=1;g_ultrakill.battalions[i].faction=CHAOS_BOTS;g_ultrakill.battalions[i].unit_count=200;}
 CHECK(ChaosD12PhysicalSelection(game) && !ChaosD12HealthSelection(game) && !D12OwnedScope(game) && !OwnedAliasLane(game,0));
 CdAliasPool debt=g_owned_alias;ChaosTracker tracked=g_tracker;uint32_t walking=g_em_snap.walking_ai_slots,free=g_em_snap.free_slots;unsigned calls=g_roster_calls;unsigned sends=g_mock_send_calls;
 for(int batch=20;batch<=24;batch+=4){CHECK(ChooseTheaterPopulationFaction(game,CHAOS_BUGS,11,batch)==CHAOS_BUGS);CHECK(ChoosePhysicalTheaterPopulationFaction(game,CHAOS_BUGS,11,batch)==CHAOS_BOTS);}
 ChaosSpawnJob job={0};job.faction=0;for(int i=0;i<20;++i)CHECK(ChaosSpawnQueuePush(&g_spawn_queue,&job));CHECK(ChoosePhysicalTheaterPopulationFaction(game,CHAOS_BUGS,12,24)!=CHAOS_BOTS);ChaosSpawnQueueReset(&g_spawn_queue);
 g_tracker.reserved[0]=20;CHECK(ChoosePhysicalTheaterPopulationFaction(game,CHAOS_BUGS,12,24)!=CHAOS_BOTS);g_tracker.reserved[0]=0;
 /* Fresh reservations and virtual changes affect their own denominator only. */
 g_ultrakill.battalions[0].faction=CHAOS_SQUIDS;CHECK(ChoosePhysicalTheaterPopulationFaction(game,CHAOS_BUGS,12,24)==CHAOS_BOTS);
 CHECK(!memcmp(&debt,&g_owned_alias,sizeof debt) && !memcmp(&tracked,&g_tracker,sizeof tracked) && walking==g_em_snap.walking_ai_slots && free==g_em_snap.free_slots && calls==g_roster_calls && sends==g_mock_send_calls);
 alias_test_api.version=16;CHECK(ChaosD12PhysicalSelection(game) && !D12OwnedScope(game));CHECK(ChoosePhysicalTheaterPopulationFaction(game,CHAOS_BUGS,12,24)==CHAOS_BOTS);
 role=HF_SESSION_JOINER;CHECK(!ChaosD12PhysicalSelection(game));CHECK(ChoosePhysicalTheaterPopulationFaction(game,CHAOS_BUGS,12,24)==ChooseTheaterPopulationFaction(game,CHAOS_BUGS,12,24));Tick(self,.016f,NULL);CHECK(g_roster_calls==calls);
 role=UINT32_MAX;CHECK(!ChaosD12PhysicalSelection(game));role=HF_SESSION_SOLO;CHECK(!ChaosD12PhysicalSelection(game));alias_test_api.version=17;CHECK(ChaosD12PhysicalSelection(game));
 role=HF_SESSION_HOST;for(int d=1;d<=11;++d){alias_level[CD_LG_DIFFICULTY_OFF]=(uint8_t)d;CHECK(!ChaosD12PhysicalSelection(game));}alias_level[CD_LG_DIFFICULTY_OFF]=12;
 game_state=HF_STATE_SHIP;CHECK(!ChaosD12PhysicalSelection(game));game_state=HF_STATE_MISSION;config.enabled=0;CHECK(!ChaosD12PhysicalSelection(game));config.enabled=1;
 HandleHostMigration(1,0);role=HF_SESSION_JOINER;CHECK(!ChaosD12PhysicalSelection(game));HandleHostMigration(0,1);role=HF_SESSION_HOST;CHECK(ChaosD12PhysicalSelection(game) && !D12OwnedScope(game));
 ResetMissionState();CHECK(ChaosD12PhysicalSelection(game));g_em_snap.valid=0;ChaosRefreshEmSnapshot(game,clock_state.age);CHECK(ChoosePhysicalTheaterPopulationFaction(game,CHAOS_BUGS,12,24)==ChooseTheaterPopulationFaction(game,CHAOS_BUGS,12,24));
 printf("D12_HOST_PHYSICAL39 actual_host_raw98_virtual600_excluded=1 batch20_24=1 live12_director11=1 fresh_queue_and_reserved=1 SDK16_host_supported_solo16_unchanged=1 joiner_zero_constructor=1 role_unknown_no_scope=1 D1_11_ship_disabled_parity=1 migration_reset_no_cached_denominator=1 ledger_raw_capacity_wire_unchanged=1\n");
 memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}
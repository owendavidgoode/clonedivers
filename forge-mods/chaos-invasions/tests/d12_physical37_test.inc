static void TestD12PhysicalAndGrace37(void){
 const HfApi* saved=hf;FullAliasSetup(CHAOS_BUGS);static HfApi api37;api37=*hf;api37.version=20;hf=&api37;uintptr_t game=(uintptr_t)g_arena_game;alias_level[CD_LG_DIFFICULTY_OFF]=12;D12HealthMap38();g_last_foreign_faction=1;
 ChaosRefreshEmSnapshot(game,clock_state.age);int planned[3];CHECK(ChaosReadRawPlannedPopulation(planned) && planned[2]==98);
 for(int i=0;i<3;++i){g_ultrakill.battalions[i].active=1;g_ultrakill.battalions[i].faction=0;g_ultrakill.battalions[i].unit_count=200;}
 CdAliasPool ledger=g_owned_alias;uint32_t free_before=g_em_snap.free_slots,walking=g_em_snap.walking_ai_slots;
 CHECK(ChooseTheaterPopulationFaction(game,CHAOS_BUGS,12,24)==CHAOS_BUGS);CHECK(ChoosePhysicalTheaterPopulationFaction(game,CHAOS_BUGS,12,24)==CHAOS_BOTS);CHECK(ChoosePhysicalTheaterPopulationFaction(game,CHAOS_BUGS,11,20)==CHAOS_BOTS);
 ChaosSpawnJob job={0};job.faction=0;job.row_slot=0;job.pos[0]=250;job.pos[1]=250;for(int i=0;i<20;++i)CHECK(FixturePushJob(&g_spawn_queue,&job));
 CHECK(ChoosePhysicalTheaterPopulationFaction(game,CHAOS_BUGS,12,24)!=CHAOS_BOTS);ChaosSpawnQueueReset(&g_spawn_queue);
 CHECK(!memcmp(&ledger,&g_owned_alias,sizeof ledger) && free_before==g_em_snap.free_slots && walking==g_em_snap.walking_ai_slots);
 role=HF_SESSION_HOST;CHECK(ChoosePhysicalTheaterPopulationFaction(game,CHAOS_BUGS,12,24)==CHAOS_BOTS); /*39 authoritative physical denominator*/role=HF_SESSION_SOLO;g_coop_seen_in_mission=0;api37.version=16;CHECK(ChoosePhysicalTheaterPopulationFaction(game,CHAOS_BUGS,12,24)==ChooseTheaterPopulationFaction(game,CHAOS_BUGS,12,24));api37.version=20;
 alias_level[CD_LG_DIFFICULTY_OFF]=11;CHECK(ChoosePhysicalTheaterPopulationFaction(game,CHAOS_BUGS,11,4)==ChooseTheaterPopulationFaction(game,CHAOS_BUGS,11,4));alias_level[CD_LG_DIFFICULTY_OFF]=12;
 memset(&g_ultrakill,0,sizeof g_ultrakill);clock_state.age=100;clock_state.next=101;config.grace=7;uint32_t avatar=77;
 ChaosUpdateD12GroundGrace(game,&avatar,1);CHECK(g_d12_ground_grace.until==130 && clock_state.next==130 && ChaosD12GroundGraceActive(game));
 for(int i=0;i<20;++i){clock_state.age=100+i;ChaosUpdateD12GroundGrace(game,&avatar,1);CHECK(g_d12_ground_grace.until==130);}
 clock_state.age=129.999;CHECK(ChaosD12GroundGraceActive(game));clock_state.age=130;CHECK(!ChaosD12GroundGraceActive(game));
 ChaosUpdateD12GroundGrace(game,NULL,0);CHECK(ChaosD12GroundGraceActive(game) && g_d12_ground_grace.until==130 && g_d12_ground_grace.avatar==77);clock_state.age=200;ChaosUpdateD12GroundGrace(game,&avatar,1);CHECK(!ChaosD12GroundGraceActive(game) && g_d12_ground_grace.until==130);
 alias_level[CD_LG_DIFFICULTY_OFF]=0;CHECK(ChaosD12GroundGraceActive(game) && g_d12_ground_grace.until==130);alias_level[CD_LG_DIFFICULTY_OFF]=12;
 avatar=77u+(1u<<22);ChaosUpdateD12GroundGrace(game,&avatar,1);CHECK(g_d12_ground_grace.until==230 && ChaosD12GroundGraceActive(game));
 /* Real queue drain cannot bypass renewed grace or erase accepted jobs/debt. */
 for(int i=0;i<4;++i)CHECK(FixturePushJob(&g_spawn_queue,&job));unsigned requests=g_roster_calls;ChaosSpawnQueue before=g_spawn_queue;ledger=g_owned_alias;
 DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);CHECK(g_roster_calls==requests && !memcmp(&before,&g_spawn_queue,sizeof before) && !memcmp(&ledger,&g_owned_alias,sizeof ledger));
 float player[4][3]={{100,100,20}};config.mission_budget=25000;g_ultrakill.surge_accum_s=2;ServiceUltrakillTheater(game,(uintptr_t)g_director_mem,CHAOS_BUGS,12,player,1,.016f);CHECK(g_roster_calls==requests && g_spawn_queue.count==4);
 clock_state.age=230;CHECK(!ChaosD12GroundGraceActive(game));DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);CHECK(g_roster_calls>requests && g_roster_calls-requests<=UK_MAX_SPAWNS_PER_FRAME && g_spawn_queue.count<4);
 role=HF_SESSION_HOST;g_d12_ground_grace.ready=0;CHECK(!ChaosD12GroundGraceActive(game));role=HF_SESSION_SOLO;g_coop_seen_in_mission=0;api37.version=16;CHECK(!ChaosD12GroundGraceActive(game));api37.version=20;alias_level[CD_LG_DIFFICULTY_OFF]=11;CHECK(!ChaosD12GroundGraceActive(game));alias_level[CD_LG_DIFFICULTY_OFF]=12;
 CHECK(!g_normal_uncertain[0] && !g_normal_uncertain[1]);ResetMissionState();CHECK(!g_d12_ground_grace.ready && !g_d12_ground_grace.avatar && g_d12_ground_grace.until==0);memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
 printf("D12_PHYSICAL37 actual_selector_virtual600_not_real_population=1 real_queue_fresh=1 batch20_24=unchanged grace30_fullavatar_sameid_noreset_generation_renews=1 unknown_no_credit=1 actual_queue_drain_zero_then_release=1 caps_debt_authority_unchanged=1\n");
}

static void TestD12GraceActualTick37(void){
 const HfApi* saved=hf;FullAliasSetup(CHAOS_BUGS);alias_level[CD_LG_DIFFICULTY_OFF]=12;uintptr_t game=(uintptr_t)g_arena_game;ChaosSyncLiveDifficultyConfig(game);config.grace=7;D12HealthMap38();landed=0;clock_state.age=0;clock_state.next=7;g_roster_calls=0;
 Tick(self,.1f,NULL);CHECK(landed && g_d12_ground_grace.avatar && g_d12_ground_grace.ready && g_d12_ground_grace.until==30 && !g_roster_calls);uint32_t avatar=g_d12_ground_grace.avatar;
 for(int i=0;i<200;++i){Tick(self,.1f,NULL);CHECK(!g_roster_calls && g_d12_ground_grace.avatar==avatar && g_d12_ground_grace.until==30);}
 clock_state.age=29.999;Tick(self,0,NULL);CHECK(!g_roster_calls && g_d12_ground_grace.until==30);
 clock_state.age=30;Tick(self,0,NULL);CHECK(g_transport_calls>0 && !g_roster_calls);clock_state.age=34.5;Tick(self,1.2f,NULL);clock_state.age=39.5;Tick(self,0,NULL);CHECK(g_roster_calls>0 && !OwnedAliasLane(game,0));
 /* A missing director must not hide a no-player transition. Keep a
  * live player's lease during an unrelated temporary context gap. */
 uint32_t tech=0, prior_tech=0, life=2;
 memcpy(&prior_tech,g_director_mem+0x518C4u,4);
 memcpy(g_director_mem+0x518C4u,&tech,4);
 CHECK(!ReadDirectorContext(game,NULL,NULL,NULL));
 config.air_runs_enabled=1;
 g_air_runs.sortie_ring_count=1;
 g_air_runs.sortie_ring[0].seq=771;
 g_air_runs.sortie_ring[0].kind=CHAOS_SORTIE_VULTURE;
 g_air_runs.marker_serial=g_air_runs.strafe_seq=771;
 g_air_runs.strafe_burst_rem=2;
 CHECK(AirVisualStart(game,771));
 g_skybox_orbitals.rounds[0].active=1;
 unsigned beacons=g_mock_beacon_calls, calls=g_roster_calls;
 Tick(self,0,NULL);
 CHECK(g_d12_ground_grace.ready && g_air_runs.strafe_burst_rem==2 && ChaosCheckAirMarker(771,0));
 CHECK(g_skybox_orbitals.rounds[0].active);
 memcpy(g_pm_mem+0x2E0u,&life,4);
 Tick(self,0,NULL);
 CHECK(!g_d12_ground_grace.ready);
 printf("LIFECYCLE77 director=0 ready=0 air=%u marker=%d pending=%u\n",
        g_air_runs.strafe_burst_rem,ChaosCheckAirMarker(771,0),g_skybox_orbitals.rounds[0].active);
 CHECK(!g_air_runs.strafe_burst_rem && !g_air_runs.strafe_seq && !ChaosCheckAirMarker(771,0));
 CHECK(g_air_runs.sortie_ring[0].kind==CHAOS_SORTIE_NONE && !g_skybox_orbitals.rounds[0].active);
 Tick(self,0,NULL);
 uint32_t next=avatar+(1u<<22);
 life=3;
 memcpy(g_pm_mem+0x2E0u,&life,4);
 memcpy(g_emgr_mem+0xF32F20u,&next,4);
 g_avatar_controller_buckets[next%32u].k=next;
 g_tm_buckets[next%32u].k=next;
 memcpy(g_director_mem+0x518C4u,&prior_tech,4);
 CHECK(ReadDirectorContext(game,NULL,NULL,NULL));
 Tick(self,0,NULL);
 CHECK(g_d12_ground_grace.ready && g_d12_ground_grace.avatar==next && ChaosD12GroundGraceActive(game));
 CHECK(!g_air_runs.strafe_seq && !g_skybox_orbitals.rounds[0].active);
 CHECK(g_mock_beacon_calls==beacons && g_roster_calls==calls);
 memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();printf("D12_GRACE37 actual_Tick_collect_living_ready=1 landingreset_preserves30s=1 repeated200sameavatar_noextension=1 boundary30_constructorprogress=1\n");
}

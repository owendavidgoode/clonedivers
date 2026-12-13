static void D12HealthMap38(void);
static void D12Setup38(unsigned native_count){
 FullAliasSetup(CHAOS_BUGS);alias_level[CD_LG_DIFFICULTY_OFF]=12;ChaosSyncLiveDifficultyConfig((uintptr_t)g_arena_game);config.air_runs_enabled=0;config.atte_walker_support=0;config.grace=7;clock_state.age=100;uint32_t avatar=77;ChaosUpdateD12GroundGrace((uintptr_t)g_arena_game,&avatar,1);clock_state.age=131;SeedFairTiePrimaryDescriptors(CHAOS_BUGS,native_count);D12HealthMap38();g_em_snap.valid=0;ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);g_recent_frame_dt=.016f;
}
static void TestD12CapacityDelayed38(void){
 const HfApi* saved=hf;D12Setup38(500);uintptr_t game=(uintptr_t)g_arena_game;g_roster_calls=0;g_mock_return_roster_entities=0;
 for(unsigned frame=0;frame<31;++frame){clock_state.age+=.25;g_em_snap.valid=0;ChaosRefreshEmSnapshot(game,clock_state.age);
  if(!g_spawn_queue.count){float a[3]={250,250,20},t[3]={100,100,20};(void)FixtureEnqueuePlatoon(0,12,32,0x3cu,a,t);}
  unsigned before=g_roster_calls;DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);CHECK(g_roster_calls-before<=2 && 500u+CdAliasOutstanding(&g_owned_alias)<=560u);
 }
 CHECK(g_roster_calls>0 && g_roster_calls<=46 && g_owned_alias.pending[0]==g_roster_calls && !CdAliasKnown(&g_owned_alias,0));unsigned issued=g_roster_calls;CHECK(g_d12_mission_issued==issued);
 /* A native/original same-faction birth cannot release private pending. */
 HfSpawnEvent e={0};e.info.size=sizeof e;e.entity=222222;e.resource=g_rosters[0][0].entity_hash;e.authority=1;OnSpawn(self,(const HfEventInfo*)&e,NULL);CHECK(g_owned_alias.pending[0]==issued);
 SeedFairTiePrimaryDescriptors(CHAOS_BUGS,550);clock_state.age+=1;g_em_snap.valid=0;ChaosRefreshEmSnapshot(game,clock_state.age);DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);CHECK(g_roster_calls==issued && g_owned_alias.pending[0]==issued);
 SeedFairTiePrimaryDescriptors(CHAOS_BUGS,400);clock_state.age+=1;g_em_snap.valid=0;ChaosRefreshEmSnapshot(game,clock_state.age);DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);CHECK(g_roster_calls>issued);issued=g_roster_calls;
 /* Unique private births transfer aggregate credit even before descriptor publication. */
 e.entity=333333;e.resource=g_owned_alias.resources[0];OnSpawn(self,(const HfEventInfo*)&e,NULL);unsigned pending=g_owned_alias.pending[0];CHECK(pending==issued-1 && CdAliasKnown(&g_owned_alias,0)==1);OnSpawn(self,(const HfEventInfo*)&e,NULL);CHECK(g_owned_alias.pending[0]==pending && CdAliasKnown(&g_owned_alias,0)==1);
 CdAliasHealth(&g_owned_alias,e.entity,0,0);CHECK(CdAliasKnown(&g_owned_alias,0)==1);CdAliasHealth(&g_owned_alias,e.entity,100,0);CdAliasHealth(&g_owned_alias,e.entity,0,2);CHECK(!CdAliasKnown(&g_owned_alias,0));
 HfKillEvent k={0};k.info.size=sizeof k;k.victim=444444;OnOwnedAliasKill(self,(const HfEventInfo*)&k,NULL);e.entity=k.victim;OnSpawn(self,(const HfEventInfo*)&e,NULL);CHECK(g_owned_alias.pending[0]==pending);
 unsigned old_pending=g_owned_alias.pending[0];g_d12_cargo_calls[0]=2;g_d12_cargo_troops[0]=12;ResetMissionState();CHECK(g_owned_alias.pending[0]==old_pending && g_d12_cargo_troops[0]==12 && g_d12_cargo_calls[0]==2 && !g_d12_mission_issued && !g_d12_owned_ever);
 /* Cross-mission Co-op after Solo D12 latches g_coop_seen_in_mission without permanently poisoning g_owned_alias.ambiguous; mid-mission Solo->Co-op DOES latch ambiguous. */
 role=HF_SESSION_HOST;game_state=HF_STATE_MISSION;Tick(self,.01f,NULL);CHECK(!g_owned_alias.ambiguous && g_coop_seen_in_mission);role=HF_SESSION_SOLO;CHECK(!OwnedAliasRowForJob(game,0,0));
 g_d12_owned_ever=1;role=HF_SESSION_HOST;Tick(self,.01f,NULL);CHECK(g_owned_alias.ambiguous);role=HF_SESSION_SOLO;CHECK(!OwnedAliasRowForJob(game,0,0));
 printf("D12_CAPACITY38 raw500 delayed_EID0_requests=%u late_potential_within560=1 nativegrowth_stops=1 unrelatedbirth_no_credit=1 privateunique_duplicate_initialzero_deathbeforebirth=PASS reset_carries_cargo_and_pending=1 migrationblocks=1\n",issued);
 memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}
static void TestD12CargoAndRefusal38(void){
 /*197known native licenses24total:12cargo+12queue;98 now licenses12 only. */
 const HfApi* saved=hf;D12Setup38(197);uintptr_t game=(uintptr_t)g_arena_game;float a[3]={250,250,20},t[3]={100,100,20};g_transport_calls=0;DispatchChaosWave(game,(uintptr_t)g_director_mem,0,12,24,a,t);CHECK(g_transport_calls==2 && g_d12_cargo_calls[0]==2 && g_d12_cargo_troops[0]==12 && g_spawn_queue.count==12);
 unsigned ships=g_transport_calls;DispatchChaosWave(game,(uintptr_t)g_director_mem,0,12,24,a,t);CHECK(g_transport_calls==ships && g_spawn_queue.count==12);CHECK(g_d12_cargo_troops[0]==12);
 unsigned debt=g_d12_cargo_troops[0];HfSpawnEvent e={0};e.info.size=sizeof e;e.entity=777777;e.resource=g_rosters[0][0].entity_hash;e.authority=1;OnSpawn(self,(const HfEventInfo*)&e,NULL);ResetMissionState();CHECK(g_d12_cargo_troops[0]==debt);
 memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();D12Setup38(98);ChaosSpawnQueueReset(&g_spawn_queue);
 /* Missing supported alias waits; another ready species progresses. */
 Life35RemoveAlias(0,0);ChaosSpawnJob job={0};job.faction=0;job.row_slot=0;job.pos[0]=250;job.pos[1]=250;CHECK(FixturePushJob(&g_spawn_queue,&job));job.row_slot=1;CHECK(FixturePushJob(&g_spawn_queue,&job));unsigned calls=g_roster_calls;DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);CHECK(g_roster_calls==calls+1 && g_spawn_queue.count==1);
 printf("D12_CARGO38 original_ships_max2_per_faction=1 permanent_cargo_beforecall_no_birth_timeout_reset_release=1 exhausted_routes_owned_queue=1 missing_supported_row_wait_other_progress=1\n");
 memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}

static MixedAliasActor d12_actors38[1536];static unsigned d12_actor_count38;
static uint8_t d12_manager38[256],d12_generations38[200000],d12_health38[1936][0x1b8];
static uint32_t d12_buckets38[8192][2];
static void* D12Constructor38(void* dir,const void* row,const float pos[3],uint32_t kind,uint32_t flags,const float target[3],const float* quat,const void* extra,float delay,uint32_t z){
 (void)dir;(void)pos;(void)flags;(void)target;(void)quat;(void)extra;(void)delay;(void)z;CHECK(kind==3 && d12_actor_count38<1536);
 MixedAliasActor* a=&d12_actors38[d12_actor_count38];memset(a,0,sizeof *a);memcpy(&a->resource,(const uint8_t*)row+8,8);a->entity=100000u+d12_actor_count38;a->issued=clock_state.age;
 uint8_t* rec=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+(500u+d12_actor_count38)*UK_EM_DESCRIPTOR_STRIDE;memcpy(rec,&a->resource,8);memset(rec+8,0,4);++d12_actor_count38;++g_roster_calls;return a->slot;
}
static void D12HealthMap38(void){
 memset(d12_manager38,0,sizeof d12_manager38);memset(d12_generations38,0,sizeof d12_generations38);memset(d12_health38,0,sizeof d12_health38);memset(d12_buckets38,0,sizeof d12_buckets38);
 uintptr_t m=(uintptr_t)d12_manager38,g=(uintptr_t)d12_generations38,h=(uintptr_t)g_hm_mem,r=(uintptr_t)d12_health38,b=(uintptr_t)d12_buckets38;uint32_t size=200000,cap=8192,count=1936,empty=0,mult=1;
 memcpy(g_arena_exe+CHAOS_EXE_ENTITIES_RVA,&m,8);memcpy(d12_manager38+0x80,&size,4);memcpy(d12_manager38+0x88,&g,8);memcpy(g_arena_game+CHAOS_HEALTH_RVA,&h,8);memcpy(g_hm_mem+0x1020,&count,4);memcpy(g_hm_mem+0x1058,&r,8);memcpy(g_hm_mem+0x1030,&b,8);memcpy(g_hm_mem+0x1038,&cap,4);memcpy(g_hm_mem+0x103c,&empty,4);memcpy(g_hm_mem+0x1040,&mult,4);
 for(unsigned i=0;i<1936;++i){uint32_t eid=i<400?74001u+i:100000u+i-400;CHECK(!d12_buckets38[eid%8192][0]);d12_buckets38[eid%8192][0]=eid;d12_buckets38[eid%8192][1]=i;int32_t hp=100;memcpy(d12_health38[i]+0x14,&hp,4);}
}
static void TestD12Mixed38(int cargo_debt){
 const HfApi* saved=hf;D12Setup38(400);uintptr_t game=(uintptr_t)g_arena_game;Life35RemoveAlias(0,11);Life35RemoveAlias(1,8);D12HealthMap38();if(cargo_debt){g_d12_owned_ever=1;g_d12_cargo_calls[0]=g_d12_cargo_calls[1]=2;g_d12_cargo_troops[0]=g_d12_cargo_troops[1]=12;}d12_actor_count38=0;memset(d12_actors38,0,sizeof d12_actors38);g_mock.spawn_roster_row=D12Constructor38;g_prng_state=0xc0ffee;
 unsigned born=0,killed=0,heavy=0,slots=0,qualifying=0,measured=0;int first=-1;float a[3]={250,250,20},t[3]={100,100,20};
 for(unsigned second=0;second<1200;++second){
  clock_state.age+=1;g_em_snap.valid=0;ChaosRefreshEmSnapshot(game,clock_state.age);
  /* Exercise the actual physical selector/batch24 and real queue/drain. The native Director is external, held at400 here. */
  if(second%8u==0){int f=ChoosePhysicalTheaterPopulationFaction(game,CHAOS_BUGS,12,24);if(f>=0){int n=FixtureEnqueuePlatoon(f,12,24,0x3cu,a,t);if(n>0)g_last_foreign_faction=f;}}
  DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);
  for(unsigned i=0;i<d12_actor_count38;++i){MixedAliasActor* actor=&d12_actors38[i];uint8_t* rec=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+(500u+i)*UK_EM_DESCRIPTOR_STRIDE;
   if(!actor->born && clock_state.age-actor->issued>=5){actor->born=1;memcpy(rec+8,&actor->entity,4);HfSpawnEvent e={0};e.info.size=sizeof e;e.info.kind=HF_ON_SPAWN;e.entity=actor->entity;e.resource=actor->resource;e.authority=1;OnSpawn(self,(const HfEventInfo*)&e,NULL);++born;for(int r=0;r<36;++r)if(g_owned_alias.resources[r]==actor->resource){slots|=1u<<(r/3);if(r/3>=6)++heavy;}g_em_snap.valid=0;}
   if(actor->born && !actor->dead && clock_state.age-actor->issued>=305){actor->dead=1;int32_t hp=0;uint32_t life=2;memcpy(d12_health38[400u+i]+0x14,&hp,4);memcpy(d12_health38[400u+i]+0x19c,&life,4);HfKillEvent k={0};k.info.size=sizeof k;k.victim=actor->entity;OnOwnedAliasKill(self,(const HfEventInfo*)&k,NULL);memset(rec,0,UK_EM_DESCRIPTOR_STRIDE);g_em_snap.valid=0;++killed;}
  }
  ChaosRefreshEmSnapshot(game,clock_state.age);ChaosPopulationObservation view;CHECK(ChaosReadD12Observation(&view));double total=view.known_live[0]+view.known_live[1]+view.known_live[2];int okay=total>=100 && !view.unknown[0] && !view.unknown[1] && !view.unknown[2] && view.known_live[2]/total>=.70 && view.known_live[2]/total<=.85 && view.known_live[0]/total>=.05 && view.known_live[0]/total<=.18 && view.known_live[1]/total>=.05 && view.known_live[1]/total<=.18;
  if(okay && first<0)first=(int)second;if(second>=600){++measured;if(okay)++qualifying;}
  CHECK(g_em_snap.walking_ai_slots+(unsigned)D12UnseenPotential(0)<=560u);CHECK(g_owned_alias.original_uncertain[0]<=2 && g_owned_alias.original_uncertain[1]<=2);
 }
 printf("D12_MIXED38 cargo_debt=%d selector_batch24_queue_drain=actual native400_fixed_external=1 delay5s_lifetime300s born=%u killed=%u heavy=%u slotmask=%x first_ratio=%d known_living_qualifying=%u/%u issued=%u debt=%u rawwalking=%u\n",cargo_debt,born,killed,heavy,slots,first,qualifying,measured,g_d12_mission_issued,CdAliasOutstanding(&g_owned_alias),g_em_snap.walking_ai_slots);
 CHECK(born>150 && killed>80 && heavy>0 && first>=0 && first<180 && qualifying*100u>=80u*measured);if(cargo_debt){
  /* Capacity cargo debt (12/faction) stays permanent for <=560 safety, while ratio-lock debt decays after 50s so steady-state reaches 50. */
  CHECK(g_d12_cargo_troops[0]==12 && g_d12_cargo_troops[1]==12);
  CHECK(CdAliasKnown(&g_owned_alias,0)+g_owned_alias.pending[0]>38 && CdAliasKnown(&g_owned_alias,0)+g_owned_alias.pending[0]<=50 && CdAliasKnown(&g_owned_alias,1)+g_owned_alias.pending[1]>38 && CdAliasKnown(&g_owned_alias,1)+g_owned_alias.pending[1]<=50);
 }
 g_mock.spawn_roster_row=MockSpawnRosterRow;memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}
static void TestD12ScopeAndTick38(void){
 const HfApi* saved=hf;D12Setup38(98);uintptr_t game=(uintptr_t)g_arena_game;
 CHECK(D12OwnedScope(game));role=HF_SESSION_HOST;CHECK(!D12OwnedScope(game) && !OwnedAliasLane(game,0));role=HF_SESSION_JOINER;CHECK(!D12OwnedScope(game));role=HF_SESSION_SOLO;g_coop_seen_in_mission=0;
 alias_test_api.version=16;CHECK(!D12OwnedScope(game));alias_test_api.version=20;
 for(int diff=1;diff<=11;++diff){alias_level[CD_LG_DIFFICULTY_OFF]=(uint8_t)diff;CHECK(!D12OwnedScope(game));CHECK(OwnedAliasLane(game,0)==(diff>=7));}alias_level[CD_LG_DIFFICULTY_OFF]=12;
 g_d12_mission_issued=(unsigned)config.mission_budget;float a[3]={250,250,20},t[3]={100,100,20};CHECK(!FixtureEnqueuePlatoon(0,12,24,0x3cu,a,t));g_d12_mission_issued=0;
 ChaosSpawnJob job={0};job.faction=0;job.pos[0]=250;job.pos[1]=250;CHECK(FixturePushJob(&g_spawn_queue,&job));g_normal_ownership_known=0;unsigned before=g_roster_calls;DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);CHECK(g_roster_calls==before && g_spawn_queue.count==1);g_normal_ownership_known=1;
 /* Actual Tick reaches the same guarded queue, not only a stand-alone reservation helper. */
 g_mock_return_roster_entities=0;g_mock_roster_eid_variant=1;for(int step=0;step<32;++step)Tick(self,1,NULL);CHECK(g_roster_calls>before && g_owned_alias.pending[0]>0 && g_d12_owned_ever && g_d12_mission_issued>0);
 unsigned held=g_owned_alias.pending[0];ResetMissionState();CHECK(g_owned_alias.pending[0]==held);g_normal_ownership_known=1;g_em_snap.valid=0;ChaosRefreshEmSnapshot(game,clock_state.age);CHECK(D12UnseenPotential(0)>0);
 printf("D12_SCOPE38 solo_actual12_SDK17_only=1 D1_11_coop_oldSDK_baseline_lane=1 finite_mission_budget=1 unknownownership_zero_calls=1 actualTick_private_pending=1 processcarry=1\n");
 memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}
static void CheckD12WalkingSnapshot38(uintptr_t game){
 int direct[3]={0};
 CHECK(g_em_snap.valid && g_em_snap.walking_family_valid);
 for(uint32_t i=0;i<g_em_snap.em_cap;i++){
    const uint8_t* row=g_em_snap.raw+(size_t)i*UK_EM_DESCRIPTOR_STRIDE;
    uint32_t eid=0;uint64_t res=0;
    memcpy(&eid,row+8,4);memcpy(&res,row,8);
    int f=ChaosEnemyFamilyEx(res);
    if(eid && eid!=UINT32_MAX && eid!=g_em_snap.invalid_entity && f>=0 &&
       !ChaosIsProvenNonWalkingResource(res))++direct[f];
 }
 CHECK(!memcmp(g_em_snap.walking_family,direct,sizeof direct));
 for(int f=0;f<3;++f){
    CdObservedRoom fast={0},fallback={0};
    int a=D12MeasuredRoom(game,(uintptr_t)g_director_mem,f,&fast);
    g_em_snap.walking_family_valid=0;
    int b=D12MeasuredRoom(game,(uintptr_t)g_director_mem,f,&fallback);
    g_em_snap.walking_family_valid=1;
    CHECK(a==b && fast.status==CD_P_COMPLETE && !memcmp(&fast,&fallback,sizeof fast));
 }
}
static void TestD12AliasSnapshot38(void){
 const HfApi* saved=hf;D12Setup38(98);
 uintptr_t game=(uintptr_t)g_arena_game;
 uint8_t* first=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+500u*UK_EM_DESCRIPTOR_STRIDE;
 unsigned ids[]={771u,772u,773u,771u+(1u<<22),0u,UINT32_MAX,774u};
 uint32_t previous=0;
 memcpy(&previous,g_arena_game+UK_INVALID_ENTITY_RVA,4);
 memcpy(g_arena_game+UK_INVALID_ENTITY_RVA,&ids[6],4);
 for(unsigned i=0;i<7;++i){
    uint8_t* row=first+i*UK_EM_DESCRIPTOR_STRIDE;
    memcpy(row,&g_owned_alias.resources[i],8);memcpy(row+8,&ids[i],4);
 }
 int seen[3];
 g_em_snap.valid=0;ChaosRefreshEmSnapshot(game,clock_state.age);
 CHECK(OwnedAliasDescriptors(seen) && seen[0]==2 && seen[1]==1 && seen[2]==1);
 uint64_t serial=g_em_capture_serial;
 CheckD12WalkingSnapshot38(game);
 int debt=D12UnseenPotential(0);
 for(int i=0;i<3;i++)CHECK(CdAliasReserveD12(&g_owned_alias,0,560,420));
 CHECK(D12UnseenPotential(0)==debt+1 && serial==g_em_capture_serial);
 CheckD12WalkingSnapshot38(game);
 memset(first,0,7u*UK_EM_DESCRIPTOR_STRIDE);
 ChaosRefreshEmSnapshot(game,clock_state.age);
 CHECK(OwnedAliasDescriptors(seen) && seen[0]==2 && seen[1]==1 && seen[2]==1);
 g_em_snap.valid=0;
 CHECK(!OwnedAliasDescriptors(seen) && !seen[0] && !seen[1] && !seen[2]);
 ChaosRefreshEmSnapshot(game,clock_state.age);
 CHECK(g_em_capture_serial!=serial && OwnedAliasDescriptors(seen) && !seen[0] && !seen[1] && !seen[2]);
 CheckD12WalkingSnapshot38(game);
 CHECK(D12UnseenPotential(0)==debt+3);
 memcpy(g_arena_game+UK_INVALID_ENTITY_RVA,&previous,4);
 memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}
static void TestD12CommitmentCounts38(void){
 static CdAliasPool p;
 memset(&p,0,sizeof p);p.enabled=1;
 CHECK(CdAliasReserveD12(&p,0,4,2));
 CHECK(CdAliasBirth(&p,0,23451,1)==1);
 CHECK(CdAliasReserveD12(&p,1,4,2));
 CHECK(CdAliasBirth(&p,1,23452,2)==1);
 CHECK(CdAliasReserveD12(&p,1,4,2));
 CHECK(!CdAliasCanReserveD12(&p,1,4,2) && CdAliasCanReserveD12(&p,2,4,2));
 CdAliasBoundary(&p);
 CdAliasDeath(&p,23452);
 CHECK(!CdAliasCanReserveD12(&p,1,4,2) && CdAliasCanReserveD12(&p,2,4,2));
 CHECK(CdAliasReserveD12(&p,2,4,2) && !CdAliasCanReserveD12(&p,0,4,2));
 CHECK(CdAliasBirth(&p,2,23453,3)==1 && !CdAliasCanReserveD12(&p,2,4,2));
 CdAliasDeath(&p,23453);
 CHECK(CdAliasCanReserveD12(&p,0,4,2) && CdAliasOutstanding(&p)==3);
 p.identities[0].faction=3;
 CHECK(!CdAliasCanReserveD12(&p,2,4,2));
 /* Even a detached record can be malformed. Preserve exact partial
  * counts on refusal and legacy handling of out-of-range family keys. */
 unsigned known[3];
 CHECK(CdAliasKnown(&p,3)==1 && !CdAliasKnown(&p,-1) && !CdAliasKnown(&p,259));
 CHECK(CdAliasOutstanding(&p)==2 && CdAliasD12Counts(&p,known)==UINT32_MAX);
 CHECK(!known[0] && !known[1] && !known[2]);
 p.identities[0].faction=2;p.identities[1].faction=UINT8_MAX;
 CHECK(CdAliasD12Counts(&p,known)==UINT32_MAX && !known[0] && !known[1] && known[2]==1);
 CHECK(CdAliasKnown(&p,UINT8_MAX)==1 && CdAliasKnown(&p,2)==1);
 /* Exercise the largest possible single-family run and mixed tail. */
 memset(&p,0,sizeof p);
 p.identity_count=CD_ALIAS_IDENTITIES;
 for(unsigned i=0;i<p.identity_count;++i){
     p.identities[i]=(CdAliasIdentity){.entity=i+1,.status=1,.detached=1,.faction=1};
 }
 CHECK(CdAliasD12Counts(&p,known)==CD_ALIAS_IDENTITIES && !known[0] &&
       known[1]==CD_ALIAS_IDENTITIES && !known[2]);
 p.identities[0].faction=0;p.identities[1].faction=2;
 p.identities[2].status=2;p.identities[2].faction=UINT8_MAX;
 CHECK(CdAliasD12Counts(&p,known)==CD_ALIAS_IDENTITIES-1 && known[0]==1 &&
       known[1]==CD_ALIAS_IDENTITIES-3 && known[2]==1);
 CHECK(CdAliasOutstanding(&p)==CD_ALIAS_IDENTITIES-1);
 p.pending[0]=UINT32_MAX;
 CHECK(CdAliasOutstanding(&p)==UINT32_MAX && CdAliasD12Counts(&p,known)==UINT32_MAX);
 ++p.identity_count;
 CHECK(CdAliasKnown(&p,1)==UINT32_MAX && CdAliasD12Counts(&p,known)==UINT32_MAX);
 CHECK(!known[0] && !known[1] && !known[2]);
}
static void TestD12SpeciesSnapshot38(void){
 const HfApi* saved=hf;D12Setup38(98);
 uintptr_t game=(uintptr_t)g_arena_game;
 uint8_t* first=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+500u*UK_EM_DESCRIPTOR_STRIDE;
 uint32_t ids[]={10110u,10111u,0u,UINT32_MAX};
 uint64_t resources[]={kCdAliasBases[0],g_owned_alias.resources[3],kCdAliasBases[6],g_owned_alias.resources[9]};
 for(unsigned i=0;i<4;++i){
    uint8_t* row=first+i*UK_EM_DESCRIPTOR_STRIDE;
    memcpy(row,&resources[i],8);memcpy(row+8,&ids[i],4);
 }
 g_em_snap.valid=0;ChaosRefreshEmSnapshot(game,clock_state.age);
 CHECK(g_em_snap.walking_family_valid && g_em_snap.walking_family[0]==2);
 g_d12_seen_native_mask=0;
 int current=ChooseTheaterPopulationFactionInternal(game,0,12,20,0);
 CHECK(g_d12_seen_native_mask==3u);
 g_d12_seen_native_mask=0;
 /* Selector snapshots must not alias a live roster or mutable descriptors. */
 memset(first,0,4u*UK_EM_DESCRIPTOR_STRIDE);
 CHECK(ChooseTheaterPopulationFactionInternal(game,0,12,20,0)==current);
 CHECK(g_d12_seen_native_mask==3u);

 /* Simulate the first refresh after the previous roster was unloaded.
  * Even a failed reload zeroes all reused rows and invalidates counts. */
 uint8_t* ptr=g_arena_game+FactionRosterRva(0);
 uint8_t previous[12],empty[128]={0};memcpy(previous,ptr,sizeof previous);
 uintptr_t temp=(uintptr_t)empty;uint32_t count=1;
 memcpy(ptr,&temp,8);memcpy(ptr+8,&count,4);g_rosters_loaded[0]=0;
 CHECK(!ResolveCuratedRosterForFaction(game,0));
 CHECK(!g_em_snap.walking_family_valid);
 g_d12_seen_native_mask=0;
 (void)ChooseTheaterPopulationFactionInternal(game,0,12,20,0);
 CHECK(g_d12_seen_native_mask==0u);
 memcpy(ptr,previous,sizeof previous);
 CHECK(ResolveCuratedRosterForFaction(game,0));
 CHECK(!g_em_snap.walking_family_valid);
 (void)ChooseTheaterPopulationFactionInternal(game,0,12,20,0);
 CHECK(g_d12_seen_native_mask==3u);
 g_em_snap.valid=0;ChaosRefreshEmSnapshot(game,clock_state.age);
 g_d12_seen_native_mask=0;
 (void)ChooseTheaterPopulationFactionInternal(game,0,12,20,0);
 CHECK(g_em_snap.walking_family_valid && g_em_snap.walking_family[0]==0 && !g_d12_seen_native_mask);
 memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}
/* Expiry may reenter the scheduler between walking and descriptor margins.
 * The first pass skips the pending family. The second sees its release. */
static unsigned expiry_logs38;
static void ExpiryLog38(HfMod* mod,const char* format,...){
 (void)mod;
 if(strstr(format,"CHAOS_D12_CARGO_WINDOW_EXPIRED:")){
    if(++expiry_logs38==1)g_pending.active=0;
    else if(expiry_logs38==2)g_normal_uncertain[1]=3;
 }
}
static void TestMarginExpiry38(void){
 const HfApi* saved=hf;D12Setup38(60);
 HfApi api=*hf;api.log=ExpiryLog38;hf=&api;
 expiry_logs38=0;
 g_pending.active=1;g_pending.is_transport=1;g_pending.faction=0;
 for(int f=0;f<2;++f){
    g_d12_cargo_calls[f]=1;g_d12_cargo_troops[f]=6;
    g_d12_cargo_slot_troops[f][0]=6;g_d12_cargo_slot_until[f][0]=clock_state.age+1;
 }
 CdObservedRoom row={0};
 uintptr_t game=(uintptr_t)g_arena_game,director=(uintptr_t)g_director_mem;
 CHECK(D12MeasuredRoom(game,director,1,&row)>0);
 CHECK(!expiry_logs38 && row.debt.complete && row.debt.weight==24 &&
       row.descriptors==28 && row.roster==24);
 clock_state.age+=1;
 memset(&row,0,sizeof row);
 CHECK(D12MeasuredRoom(game,director,1,&row)>0);
 CHECK(expiry_logs38==2 && row.debt.complete && row.debt.weight==12 &&
       row.descriptors==3 && row.roster==3);
 g_normal_uncertain[1]=0;
 memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}
static void TestD12Capacity38(void){TestMarginExpiry38();TestD12AliasSnapshot38();TestD12SpeciesSnapshot38();TestD12CommitmentCounts38();TestD12CapacityDelayed38();TestD12CargoAndRefusal38();TestD12Mixed38(0);TestD12Mixed38(1);TestD12ScopeAndTick38();}
/*41 synthetic numerical replay + actual selector/enqueue/dispatch boundaries.
 * Cached views below are explicit fixture inputs, not a health-reader test. */
static void Ratio41View(int bots,int squids,int bugs){
 ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);
 memset(&g_d12_observation_cache.view,0,sizeof g_d12_observation_cache.view);
 int n[3]={bots,squids,bugs};for(int f=0;f<3;++f){g_d12_observation_cache.view.known_live[f]=n[f];g_d12_observation_cache.view.possible[f]=n[f];}
 g_d12_observation_cache.view.context_generation=1;g_d12_observation_cache.view.context_health=1;
 g_d12_observation_cache.capture=g_em_capture_serial;g_d12_observation_cache.valid=1;
}
static void TestD12Ratio41(void){
 int k[3]={18,14,197},p[3]={18,14,197},d[3]={0};
 CHECK(ChaosD12RatioChoose(2,k,p,d,7,0)==1 && ChaosD12RatioRoom(2,k,p,d,1)==10);
 d[2]=95;CHECK(ChaosD12RatioRoom(2,k,p,d,1)==10);d[1]=10;CHECK(!ChaosD12RatioRoom(2,k,p,d,1));
 k[2]=0;p[2]=197;CHECK(!ChaosD12RatioRoom(2,k,p,d,0) && !ChaosD12RatioRoom(2,k,p,d,1));
 for(int n=0;n<=400;++n){k[0]=k[1]=p[0]=p[1]=0;k[2]=p[2]=n;memset(d,0,sizeof d);
  for(int step=0;step<80;++step){int f=ChaosD12RatioChoose(2,k,p,d,7,1);if(f<0)break;int room=ChaosD12RatioRoom(2,k,p,d,f);int a=room<24?room:24;CHECK(a>0);p[f]+=a;k[f]+=a;}
  CHECK(k[0]==n/8 && k[1]==n/8 && k[2]==n);CHECK(ChaosD12RatioChoose(2,k,p,d,7,1)<0);
  if(n>=8){--p[0];--k[0];CHECK(ChaosD12RatioRoom(2,k,p,d,0)==1);}
 }
 k[0]=p[0]=10;k[1]=p[1]=10;k[2]=p[2]=80;memset(d,0,sizeof d);CHECK(ChaosD12RatioChoose(2,k,p,d,3,0)<0);
 k[2]=p[2]=40;CHECK(ChaosD12RatioChoose(2,k,p,d,3,0)<0);d[2]=40;CHECK(!ChaosD12RatioRoom(2,k,p,d,2));
 /* Primary deaths and delayed proven arrivals: unborn primary never funds foreign. */
 k[0]=p[0]=24;k[1]=p[1]=24;k[2]=p[2]=90;memset(d,0,sizeof d);
 for(int step=0;step<10;++step){int room=ChaosD12RatioRoom(2,k,p,d,2);if(room>0)d[2]+=room<24?room:24;CHECK(!ChaosD12RatioRoom(2,k,p,d,0) && !ChaosD12RatioRoom(2,k,p,d,1));}
 CHECK(d[2]==102 && !ChaosD12RatioRoom(2,k,p,d,2));
 for(int step=0;step<102;++step){++k[2];++p[2];--d[2];CHECK(!ChaosD12RatioRoom(2,k,p,d,2));CHECK(ChaosD12RatioRoom(2,k,p,d,0)==0);}
 CHECK(k[2]==192 && !d[2] && ChaosD12RatioChoose(2,k,p,d,7,0)<0);
 const HfApi* saved=hf;D12Setup38(197);uintptr_t game=(uintptr_t)g_arena_game;float a[3]={250,250,20},target[3]={100,100,20};
 Ratio41View(18,14,197);CHECK(ChoosePhysicalTheaterPopulationFaction(game,2,12,24)==1);
 CHECK(D12RatioAdmission(game,1,32)==10);unsigned raw=g_em_snap.walking_ai_slots;CdAliasPool debt=g_owned_alias;
 CHECK(EnqueueTheaterPlatoonEx(1,12,32,0x3c,a,target,0)==10);CHECK(g_spawn_queue.count==10 && !D12RatioAdmission(game,1,24));
 CHECK(g_em_snap.walking_ai_slots==raw && !memcmp(&debt,&g_owned_alias,sizeof debt));
 ChaosSpawnQueueReset(&g_spawn_queue);Ratio41View(0,0,40);unsigned ships=g_transport_calls;
 DispatchChaosWave(game,(uintptr_t)g_director_mem,1,12,24,a,target);CHECK(g_transport_calls==ships && g_spawn_queue.count==5); /*1..5 never becomes six cargo.*/
 ChaosSpawnQueueReset(&g_spawn_queue);memset(&g_pending,0,sizeof g_pending);Ratio41View(0,0,80);
 DispatchChaosWave(game,(uintptr_t)g_director_mem,1,12,32,a,target);CHECK(g_spawn_queue.count==4 && g_tracker.reserved[1]==6);
 CHECK(g_d12_cargo_troops[1]==6 && g_transport_calls-ships==1); /*partial10 =6cargo+4queue when available*/
 CHECK(!D12RatioAdmission(game,1,24));
 Ratio41View(0,6,80);CHECK(!D12RatioAdmission(game,1,24)); /*Late originalcargo is not a fresh quota.*/
 Ratio41View(0,0,80);
 /* Timeout/replacement cannot erase the6 issued original cargo promises. */
 ChaosTrackerReleaseUnusedReservations(&g_tracker,1);CHECK(!D12RatioAdmission(game,1,24));
 g_d12_cargo_calls[1]=2;g_d12_cargo_troops[1]=12;CHECK(!D12RatioAdmission(game,1,24));
 ChaosSpawnQueueReset(&g_spawn_queue);ChaosTrackerReleaseUnusedReservations(&g_tracker,1);memset(&g_pending,0,sizeof g_pending);
 Ratio41View(29,32,90);g_owned_alias.planned_pending[2]=143;CHECK(ChoosePhysicalTheaterPopulationFaction(game,2,12,24)<0);CHECK(!D12RatioAdmission(game,1,32));g_owned_alias.planned_pending[2]=0;
 CHECK(ChoosePhysicalTheaterPopulationFaction(game,2,12,24)==2 && D12RatioAdmission(game,2,32)==32);
 /* Complete observation failure cannot mint native catchup from unknown foreign. */
 Ratio41View(30,30,0);g_d12_observation_cache.view.context_generation=0;
 CHECK(!D12RatioAdmission(game,2,24) && ChoosePhysicalTheaterPopulationFaction(game,2,12,24)<0);
 g_d12_observation_cache.view.context_generation=1;g_d12_observation_cache.view.context_health=0;
 CHECK(!D12RatioAdmission(game,2,24) && ChoosePhysicalTheaterPopulationFaction(game,2,12,24)<0);
 /* Unavailable transport routes exact admitted10 through owned queue. */
 D12Setup38(80);Ratio41View(0,0,80);uintptr_t em=0;CHECK(ReadPtr(game+CHAOS_ENCOUNTER_RVA,&em));uint32_t oldq=0,fullq=8;CHECK(ReadMem(em+0x918,&oldq,4));memcpy((void*)(em+0x918),&fullq,4);
 unsigned unavailable_ships=g_transport_calls;DispatchChaosWave(game,(uintptr_t)g_director_mem,1,12,24,a,target);
 CHECK(g_transport_calls==unavailable_ships && g_spawn_queue.count==10 && !g_d12_cargo_troops[1]);memcpy((void*)(em+0x918),&oldq,4);
 /* Valid contexts with UNKNOWN primary still cannot license foreign actors. */
 ChaosSpawnQueueReset(&g_spawn_queue);Ratio41View(0,0,0);g_d12_observation_cache.view.possible[2]=98;g_d12_observation_cache.view.unknown[2]=98;
 CHECK(!D12RatioAdmission(game,0,24) && !D12RatioAdmission(game,1,24) && ChoosePhysicalTheaterPopulationFaction(game,2,12,24)<0);
 /* Actual surge requests random18..32, shared admission permits only2 here. */
 D12Setup38(16);ChaosSpawnQueueReset(&g_spawn_queue);memset(&g_pending,0,sizeof g_pending);memset(&g_ultrakill,0,sizeof g_ultrakill);Ratio41View(0,0,16);g_ultrakill.surge_accum_s=2;
 float players[1][3]={{100,100,20}};ServiceUltrakillTheater(game,(uintptr_t)g_director_mem,2,12,players,1,.01f);
 CHECK(g_spawn_queue.count>0 && g_spawn_queue.count<=2);
 /* Actual virtual promotion20/random reg count preserves unpromoted remainder. */
 ChaosSpawnQueueReset(&g_spawn_queue);memset(&g_ultrakill,0,sizeof g_ultrakill);Ratio41View(0,0,16);
 g_last_foreign_faction=1;g_ultrakill.battalions[0].active=1;g_ultrakill.battalions[0].faction=0;g_ultrakill.battalions[0].unit_count=24;g_ultrakill.battalions[0].ttl=100;g_ultrakill.battalions[0].pos[0]=150;g_ultrakill.battalions[0].pos[1]=150;
 ServiceVirtualBattalions(game,2,12,players,1,.01f);
 CHECK(g_spawn_queue.count==2 && g_ultrakill.promotions_total==2 && g_ultrakill.battalions[0].active && g_ultrakill.battalions[0].unit_count==22);
 role=HF_SESSION_HOST;CHECK(D12RatioAdmission(game,1,24)==2); /*42 host raw16 licenses at most2; existing queue is Bots.*/role=HF_SESSION_SOLO;alias_test_api.version=16;CHECK(D12RatioAdmission(game,1,24)==24);alias_test_api.version=20;alias_level[CD_LG_DIFFICULTY_OFF]=11;CHECK(D12RatioAdmission(game,1,24)==24);
 memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
 printf("RATIO41 variable_native0_400 pending_primary_no_foreign_credit equilibrium_no_growth unknown_primary_no_credit actual_selector_enqueue_transport_partial scope_parity PASS\n");
}

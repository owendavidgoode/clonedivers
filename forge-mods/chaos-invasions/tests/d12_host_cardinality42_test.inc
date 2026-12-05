/* HOST mechanical raw-basis tests. No claim of live census or async provenance. */
static void Host42View(int bots,int squids,int bugs){
    int counts[3]={bots,squids,bugs};unsigned slot=1;
    memset(g_emgr_mem+UK_EM_DESCRIPTORS_OFF+UK_EM_DESCRIPTOR_STRIDE,0,(2048u-1u)*UK_EM_DESCRIPTOR_STRIDE);
    const uint64_t resources[3]={0x4019623142351cb6ull,0x905809a4c28d8a45ull,0x51eea86bf6997e4eull};
    for(int f=0;f<3;++f)for(int i=0;i<counts[f];++i,++slot){
        uint8_t* row=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+slot*UK_EM_DESCRIPTOR_STRIDE;
        uint32_t eid=74000u+slot;memcpy(row,&resources[f],8);memcpy(row+8,&eid,4);
    }
    g_em_snap.valid=0;ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);
}
static void TestD12HostCardinality42(void){
    const HfApi* saved=hf;D12Setup38(197);uintptr_t game=(uintptr_t)g_arena_game;
    role=HF_SESSION_HOST;alias_test_api.version=16;Host42View(18,14,197);g_last_foreign_faction=0;
    CHECK(D12HostCardinalityScope(game) && !D12OwnedScope(game) && !ChaosD12HealthSelection(game));
    CdAliasPool debt=g_owned_alias;unsigned sends=g_mock_send_calls;
    CHECK(ChoosePhysicalTheaterPopulationFaction(game,2,12,24)==1);
    CHECK(D12RatioAdmission(game,1,32)==10);
    float a[3]={250,250,20},target[3]={100,100,20};
    CHECK(EnqueueTheaterPlatoonEx(1,12,32,0x3c,a,target,0)==10);
    CHECK(!D12RatioAdmission(game,1,24));
    CHECK(!memcmp(&debt,&g_owned_alias,sizeof debt) && sends==g_mock_send_calls);
    ChaosSpawnQueueReset(&g_spawn_queue);Host42View(18,30,85);
    ChaosSpawnJob pending={0};pending.faction=2;
    for(int i=0;i<95;++i)CHECK(ChaosSpawnQueuePush(&g_spawn_queue,&pending));
    CHECK(!D12RatioAdmission(game,0,24) && !D12RatioAdmission(game,1,24));
    ChaosSpawnQueueReset(&g_spawn_queue);Host42View(0,0,40);
    unsigned ships=g_transport_calls;DispatchChaosWave(game,(uintptr_t)g_director_mem,1,12,24,a,target);
    CHECK(g_spawn_queue.count==5 && ships==g_transport_calls && !D12OwnedScope(game));
    ChaosSpawnQueueReset(&g_spawn_queue);Host42View(0,0,80);
    g_tracker.reserved[1]=6;CHECK(D12RatioAdmission(game,1,24)==4);g_tracker.reserved[1]=0;
    g_tracker.reserved[1]=-1;CHECK(!D12RatioAdmission(game,1,24));g_tracker.reserved[1]=0;
    Host42View(10,10,80);CHECK(ChoosePhysicalTheaterPopulationFaction(game,2,12,24)<0);
    /* Virtual strength is never a foreign license or physical quantity. */
    for(int i=0;i<3;++i){g_ultrakill.battalions[i].active=1;g_ultrakill.battalions[i].faction=2;g_ultrakill.battalions[i].unit_count=200;}
    CHECK(!D12RatioAdmission(game,1,24));
    memset(&g_ultrakill,0,sizeof g_ultrakill);Host42View(0,0,16);
    g_last_foreign_faction=1;g_ultrakill.battalions[0].active=1;g_ultrakill.battalions[0].faction=0;
    g_ultrakill.battalions[0].unit_count=24;g_ultrakill.battalions[0].ttl=100;
    g_ultrakill.battalions[0].pos[0]=150;g_ultrakill.battalions[0].pos[1]=150;
    float players[1][3]={{100,100,20}};ServiceVirtualBattalions(game,2,12,players,1,.01f);
    CHECK(g_spawn_queue.count==2 && g_ultrakill.battalions[0].active && g_ultrakill.battalions[0].unit_count==22);
    /* Actual surge random18..32 is limited to raw native16/8=2 per foreign. */
    ChaosSpawnQueueReset(&g_spawn_queue);memset(&g_ultrakill,0,sizeof g_ultrakill);Host42View(0,0,16);
    g_ultrakill.surge_accum_s=2;ServiceUltrakillTheater(game,(uintptr_t)g_director_mem,2,12,players,1,.01f);
    CHECK(g_spawn_queue.count>0 && g_spawn_queue.count<=2);
    /* Real missing-peer barrier; no reassignment to another foreign share. */
    ChaosSpawnQueueReset(&g_spawn_queue);Host42View(18,14,197);
    uint64_t peers42[4]={1001ULL,2002ULL,0,0};SetMockLobbyPeers(2u,peers42);ReconcilePeers(game);
    for(int i=0;i<CHAOS_MAX_PEERS;++i)if(g_peer_sync[i].active){g_peer_sync[i].hello_seen=0;g_peer_sync[i].joined_age=clock_state.age;}
    CHECK(!PeersReadyForFaction(game,0) && !PeersReadyForFaction(game,1));
    CHECK(ChoosePhysicalTheaterPopulationFaction(game,2,12,24)<0);
    uint64_t solo42[4]={1001ULL,0,0,0};SetMockLobbyPeers(1u,solo42);ReconcilePeers(game);
    /* Native co-op transports keep existing cargo authority: exact admitted count. */
    D12Setup38(80);role=HF_SESSION_HOST;alias_test_api.version=16;
    g_native_faction=1;Host42View(12,80,13); /* primary quota20, request10 */
    ChaosSpawnQueueReset(&g_spawn_queue);memset(&g_pending,0,sizeof g_pending);
    SetMockLobbyPeers(2u,peers42);ReconcilePeers(game);uint64_t remote42[CHAOS_MAX_PEERS]={0};CHECK(IsCoopHost() && CollectRemotePeers(game,remote42)>0);unsigned native_ships=g_transport_calls;
    DispatchChaosWave(game,(uintptr_t)g_director_mem,1,12,10,a,target);
    CHECK(g_transport_calls==native_ships+1 && g_tracker.reserved[1]==6 && g_spawn_queue.count==4);
    CHECK(!g_d12_cargo_troops[1] && !D12OwnedScope(game)); /* no solo cargo debt enabled */
    ChaosSpawnQueueReset(&g_spawn_queue);ChaosTrackerReleaseUnusedReservations(&g_tracker,1);memset(&g_pending,0,sizeof g_pending);
    Host42View(20,80,20);native_ships=g_transport_calls;
    DispatchChaosWave(game,(uintptr_t)g_director_mem,1,12,24,a,target);
    CHECK(g_transport_calls==native_ships+2 && g_tracker.reserved[1]==12 && g_spawn_queue.count==12);
    SetMockLobbyPeers(1u,solo42);ReconcilePeers(game);g_native_faction=2;
    ChaosSpawnQueueReset(&g_spawn_queue);ChaosTrackerReleaseUnusedReservations(&g_tracker,1);memset(&g_pending,0,sizeof g_pending);
    /* Solo41 path remains exactly its conservative health/cargo policy. */
    role=HF_SESSION_SOLO;alias_test_api.version=17;CHECK(!D12HostCardinalityScope(game));
    ChaosPopulationObservation solo;int expected=0;if(ChaosReadD12Observation(&solo) && solo.context_generation && solo.context_health){int deferred[3];D12RatioDeferred(deferred);expected=ChaosD12RatioRoom(g_native_faction,solo.known_live,solo.possible,deferred,1);if(expected>24)expected=24;}CHECK(D12RatioAdmission(game,1,24)==expected);
    role=HF_SESSION_HOST;alias_test_api.version=15;CHECK(!D12HostCardinalityScope(game) && D12RatioAdmission(game,1,24)==24);
    alias_test_api.version=17;
    for(int diff=1;diff<=11;++diff){alias_level[CD_LG_DIFFICULTY_OFF]=(uint8_t)diff;CHECK(!D12HostCardinalityScope(game) && D12RatioAdmission(game,1,24)==24);}
    alias_level[CD_LG_DIFFICULTY_OFF]=12;role=HF_SESSION_JOINER;
    CHECK(!D12HostCardinalityScope(game) && D12RatioAdmission(game,1,24)==24);
    unsigned joiner_roster=g_roster_calls,joiner_ships=g_transport_calls;Tick(self,.016f,NULL);CHECK(g_roster_calls==joiner_roster && g_transport_calls==joiner_ships);
    role=UINT32_MAX;CHECK(!D12HostCardinalityScope(game));
    role=HF_SESSION_HOST;game_state=HF_STATE_SHIP;CHECK(!D12HostCardinalityScope(game));game_state=HF_STATE_MISSION;
    config.enabled=0;CHECK(!D12HostCardinalityScope(game));config.enabled=1;
    memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
    printf("HOST42 raw18_14_197_partial10 pending95_no_foreign_license partial5_no_cargo promotion2_keeps22 scope_no_private_wire_change PASS\n");
}

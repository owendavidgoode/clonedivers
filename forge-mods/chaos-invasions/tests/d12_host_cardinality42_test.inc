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
 const HfApi* saved=hf;D12Setup38(80);uintptr_t game=(uintptr_t)g_arena_game;
 role=HF_SESSION_HOST;alias_test_api.version=16;Host42View(0,0,80);
 CHECK(D12HostCardinalityScope(game) && !D12OwnedScope(game));
 CdAliasPool debt=g_owned_alias;unsigned sends=g_mock_send_calls;
 CHECK(D12RatioAdmission(game,1,32)==32);
 float a[3]={250,250,20},target[3]={100,100,20};
 CHECK(EnqueueTheaterPlatoonEx(1,12,32,0x3c,a,target,0)==32);
 CHECK(D12RatioAdmission(game,1,24)==8);
 CHECK(!memcmp(&debt,&g_owned_alias,sizeof debt) && sends==g_mock_send_calls);
 ChaosSpawnQueueReset(&g_spawn_queue);Host42View(40,40,80);
 CHECK(ChoosePhysicalTheaterPopulationFaction(game,2,12,24)<0);
 Host42View(0,0,80);g_tracker.reserved[1]=6;CHECK(D12RatioAdmission(game,1,40)==34);
 g_tracker.reserved[1]=-1;CHECK(!D12RatioAdmission(game,1,24));g_tracker.reserved[1]=0;
 Host42View(40,40,80);
 for(int i=0;i<3;++i){g_ultrakill.battalions[i].active=1;g_ultrakill.battalions[i].faction=2;g_ultrakill.battalions[i].unit_count=200;}
 CHECK(!D12RatioAdmission(game,1,24));memset(&g_ultrakill,0,sizeof g_ultrakill);
 Host42View(18,14,197);uint64_t peers[4]={1001,2002,0,0};SetMockLobbyPeers(2,peers);ReconcilePeers(game);
 for(int i=0;i<CHAOS_MAX_PEERS;++i)if(g_peer_sync[i].active){g_peer_sync[i].hello_seen=0;g_peer_sync[i].joined_age=clock_state.age;}
 CHECK(!PeersReadyForFaction(game,0) && !PeersReadyForFaction(game,1));
 CHECK(ChoosePhysicalTheaterPopulationFaction(game,2,12,24)<0);
 uint64_t solo[4]={1001,0,0,0};SetMockLobbyPeers(1,solo);ReconcilePeers(game);
 role=HF_SESSION_HOST;alias_test_api.version=15;CHECK(!D12HostCardinalityScope(game) && D12RatioAdmission(game,1,24)==24);
 alias_test_api.version=17;
 for(int diff=1;diff<=11;++diff){alias_level[CD_LG_DIFFICULTY_OFF]=(uint8_t)diff;CHECK(!D12HostCardinalityScope(game) && D12RatioAdmission(game,1,24)==24);}
 alias_level[CD_LG_DIFFICULTY_OFF]=12;role=HF_SESSION_JOINER;CHECK(!D12HostCardinalityScope(game));
 unsigned roster=g_roster_calls,ships=g_transport_calls;Tick(self,.016f,NULL);CHECK(g_roster_calls==roster && g_transport_calls==ships);
 role=UINT32_MAX;CHECK(!D12HostCardinalityScope(game));role=HF_SESSION_HOST;game_state=HF_STATE_SHIP;CHECK(!D12HostCardinalityScope(game));game_state=HF_STATE_MISSION;
 config.enabled=0;CHECK(!D12HostCardinalityScope(game));config.enabled=1;
 memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
 printf("HOST42 unified_50_25_25_raw_basis_pending_capacity_peer_barrier_scopes PASS\n");
}
static uint8_t c51_meta[16],c51_mount[48],c51_pc[0x60],c51_desc[24],c51_cargo[0x54],c51_seats[0x3D8];
static uint32_t c51_wire_faction,c51_wire_seats[17];
static uintptr_t c51_descs[1];
static int c51_meta_missing,c51_mount_missing,c51_init_calls,c51_attach_calls;
static const uint8_t* __fastcall C51Meta(uint64_t hash) { return hash && !c51_meta_missing?c51_meta:NULL; }
static const uint8_t* __fastcall C51Mount(uint64_t hash) { return hash && !c51_mount_missing?c51_mount:NULL; }
static void __fastcall C51Init(void* unused,void* desc,void* creation,ChaosNetPropInitDesc* props,uint32_t* count,void* scratch)
{
    CHECK(unused==(void*)1 && desc==c51_desc && scratch==(void*)2); ++c51_init_calls;
    uintptr_t ctx=0;CHECK(ReadPtr((uintptr_t)creation+0x48,&ctx));
    c51_wire_faction=ReadU32(ctx+0x628,0);CHECK(c51_wire_faction==g_tls_transport_init.cargo_faction);
    props[(*count)++]=(ChaosNetPropInitDesc){0x4AB07FFC,1,&c51_wire_faction};
    memset(c51_wire_seats,0xFF,sizeof c51_wire_seats);
    props[(*count)++]=(ChaosNetPropInitDesc){0x916A6887,1,c51_wire_seats};
}
static void __fastcall C51Attach(void* comp,uint32_t slot) { CHECK(comp==c51_pc && slot==0);++c51_attach_calls; }
static void CarbonAbiTests51(HfApi* api)
{
    uintptr_t gb=(uintptr_t)g_arena_game;
    uint32_t kind=7,mismatch=8;memcpy(c51_meta+8,&kind,4);
    g_test_ship_meta=C51Meta;g_test_mount_table=C51Mount;
    CHECK(!ChaosUnitCanMountTransport(0,1,1) && !ChaosUnitCanMountTransport(gb,0,1) && !ChaosUnitCanMountTransport(gb,1,0));
    memset(c51_mount,0,sizeof c51_mount);CHECK(!ChaosUnitCanMountTransport(gb,1,1));
    memcpy(c51_mount,&kind,4);CHECK(ChaosUnitCanMountTransport(gb,1,1));
    memcpy(c51_mount,&mismatch,4);memcpy(c51_mount+0x18,&kind,4);CHECK(ChaosUnitCanMountTransport(gb,1,1));
    c51_meta_missing=1;CHECK(!ChaosUnitCanMountTransport(gb,1,1));c51_meta_missing=0;
    c51_mount_missing=1;CHECK(!ChaosUnitCanMountTransport(gb,1,1));c51_mount_missing=0;
    /* Validate pin comparisons, including every byte of the RIP-free hook prefixes. */
    const uint8_t* pins[]={kCarbonStickPin,kCarbonShipPin,kCarbonMountPin,kCarbonInitPin,kCarbonAttachPin};
    uint32_t rvas[]={0x6A2A30,0x4FB680,0x4FE170,0x687E40,0x6846C0};size_t lens[]={16,16,16,24,20};
    for(unsigned p=0;p<5;++p){memcpy(g_arena_game+rvas[p],pins[p],lens[p]);CHECK(ChaosCarbonPin(gb,rvas[p],pins[p],lens[p]));
        for(unsigned b=0;b<lens[p];++b){g_arena_game[rvas[p]+b]^=1;CHECK(!ChaosCarbonPin(gb,rvas[p],pins[p],lens[p]));g_arena_game[rvas[p]+b]^=1;}}
    /* Host initial packet and local cargo must contain identical curated indexes. */
    uintptr_t pc=(uintptr_t)c51_pc,descarray=(uintptr_t)c51_descs,cargo=(uintptr_t)c51_cargo,seats=(uintptr_t)c51_seats;
    c51_descs[0]=(uintptr_t)c51_desc;uint32_t active=1,eid=12345;
    memcpy(g_arena_game+CHAOS_PASSENGER_RVA,&pc,8);memcpy(c51_pc+0x10,&active,4);
    memcpy(c51_pc+0x38,&descarray,8);memcpy(c51_pc+0x50,&cargo,8);memcpy(c51_pc+0x48,&seats,8);
    memcpy(c51_desc+8,&eid,4);g_orig_passenger_init=C51Init;g_orig_passenger_attach=C51Attach;
    for(unsigned cf=3;cf<=4;++cf){
        uint8_t creation[0x58]={0},ctx[0x700]={0};uintptr_t context=(uintptr_t)ctx;memcpy(creation+0x48,&context,8);
        ChaosNetPropInitDesc props[4]={{0}};uint32_t n=1;uint32_t untouched=42;props[0]=(ChaosNetPropInitDesc){0x916A6887,1,&untouched};
        g_tls_transport_init=(ChaosTransportInit){.active=1,.cargo_faction=cf,.curated_ridx={2,4,6},.curated_count=3};
        ChaosHookPassengerInitSlot((void*)1,c51_desc,creation,props,&n,(void*)2);
        CHECK(n==3 && untouched==42 && c51_wire_faction==cf && c51_wire_seats[0]==3);
        CHECK(ReadU32(cargo,0)==cf && ReadU32(cargo+4,0)==3);
        for(unsigned i=0;i<16;++i)CHECK(c51_wire_seats[i+1]==ReadU32(cargo+8+i*4,UINT32_MAX));
        CHECK(c51_wire_seats[1]==2 && c51_wire_seats[2]==4 && c51_wire_seats[3]==6);
        uint64_t ship=cf==3?CHAOS_ENTITY_DROPSHIP:CHAOS_ENTITY_WARPSHIP;memcpy(c51_desc,&ship,8);
        WriteU32(cargo,0);WriteU32(seats+0x3CC,40);
        for(unsigned i=0;i<16;++i)WriteU32(seats+0x80+i*4,UINT32_MAX);
        ChaosHookPassengerSeatAttach(c51_pc,0);
        CHECK(ReadU32(cargo,0)==cf && ReadU32(seats+0x3CC,0)==16);
        for(unsigned i=0;i<16;++i)CHECK(ReadU32(seats+0x80+i*4,UINT32_MAX)!=UINT32_MAX);
        c51_mount_missing=1;ChaosHookPassengerSeatAttach(c51_pc,0);CHECK(ReadU32(seats+0x3CC,1)==0);c51_mount_missing=0;
        WriteU32(cargo,99);WriteU32(seats+0x3CC,1);ChaosHookPassengerSeatAttach(c51_pc,0);CHECK(ReadU32(seats+0x3CC,1)==0);

    }
    CHECK(c51_init_calls==2 && c51_attach_calls==6);memset(&g_tls_transport_init,0,sizeof g_tls_transport_init);
    /* Strict remote gate never inherits the foreign preloader's timed fail-open grace. */
    api->send=MockSend;role=HF_SESSION_HOST;g_native_faction=CHAOS_BUGS;
    uint64_t peers[4]={1001,2002,0,0};SetMockLobbyPeers(2,peers);ReconcilePeers(gb);
    clock_state.age=1000;g_passenger_hooks_ready=1;
    for(int i=0;i<CHAOS_MAX_PEERS;++i)if(g_peer_sync[i].active){g_peer_sync[i].joined_age=0;g_peer_sync[i].hello_seen=0;g_peer_sync[i].resident_mask=0;}
    CHECK(!ChaosCargoSafeForPeers(gb,CHAOS_BOTS,1) && !ChaosCargoSafeForPeers(gb,CHAOS_SQUIDS,1));
    for(int i=0;i<CHAOS_MAX_PEERS;++i)if(g_peer_sync[i].active){g_peer_sync[i].hello_seen=1;g_peer_sync[i].in_mission=1;g_peer_sync[i].resident_mask=7;}
    CHECK(ChaosCargoSafeForPeers(gb,CHAOS_BOTS,1) && ChaosCargoSafeForPeers(gb,CHAOS_SQUIDS,1));
    config=ChaosDefaults();g_host_opts=cd_host_options_defaults();g_d12_config_active=0;
    g_detected_mods_mode=CD_MODE_AUTO;float drop[3]={250,250,10},target[3]={100,200,10};
    for(int f=CHAOS_BOTS;f<=CHAOS_SQUIDS;++f){
        CHECK(ResolveCuratedRosterForFaction(gb,f));g_faction_resident[f]=1;
        unsigned ships=g_transport_calls;g_last_chaos_transport_age=-1000;
        DispatchChaosWave(gb,(uintptr_t)g_director_mem,f,5,6,drop,target);
        CHECK(g_transport_calls==ships+1 && g_last_ship==(f==CHAOS_BOTS?CHAOS_ENTITY_DROPSHIP:CHAOS_ENTITY_WARPSHIP));
        CHECK(!g_tls_transport_init.active);
        c51_mount_missing=1;ships=g_transport_calls;
        DispatchChaosWave(gb,(uintptr_t)g_director_mem,f,5,6,drop,target);
        CHECK(g_transport_calls==ships);c51_mount_missing=0;
    }
    g_passenger_hooks_ready=0;CHECK(!ChaosCargoSafeForPeers(gb,CHAOS_BOTS,1));
    CHECK(ChaosCargoSafeForPeers(gb,CHAOS_BUGS,1));
    peers[1]=0;SetMockLobbyPeers(1,peers);ReconcilePeers(gb);role=HF_SESSION_SOLO;
    g_test_ship_meta=TestDefaultShipMeta;g_test_mount_table=TestDefaultMountTable;
    /* Exact child identity only, including repeated calls and unreadable manager IDs. */
    api->hook_function=MockHookFunction;CHECK(ChaosInitNativeBeaconHook(api,self));
    g_pins_ok=1;ChaosRefreshEmSnapshot(gb,clock_state.age);float pos[3]={250,250,10};
    CHECK(ChaosSpawnNativeBeacon(gb,1,pos,100));CHECK(ChaosSpawnNativeBeacon(gb,0,pos,100));
    CHECK(CHAOS_BALL_NET_STRIDE==40 && g_last_spawned_resource==CHAOS_ENTITY_STRATAGEM_BALL);
    uint8_t mgr[0x80]={0},desc[24]={0};uintptr_t dp=(uintptr_t)desc,ds=(uintptr_t)&dp;
    uint32_t count=1,child=g_chaos_beacons.slots[0].beacon_entity;
    CHECK(child!=g_chaos_beacons.slots[0].ball_entity);memcpy(mgr+0x38,&count,4);memcpy(mgr+0x60,&ds,8);memcpy(desc+8,&child,4);
    unsigned originals=g_mock_orig_activate_calls;
    for(int i=0;i<2;++i)CHECK(!ChaosHookActivateStratagemBeacon(mgr,0,0,pos,NULL,g_chaos_beacons.slots[0].strat_type,0,0,0,0));
    CHECK(g_mock_orig_activate_calls==originals);
    ++child;memcpy(desc+8,&child,4);
    CHECK(ChaosHookActivateStratagemBeacon(mgr,0,0,pos,NULL,0x3E,0,0,0,0)==0xCAFEBABE12345678ULL);
    CHECK(ChaosHookActivateStratagemBeacon(mgr,1,0,pos,NULL,0x3E,0,0,0,0)==0xCAFEBABE12345678ULL);
    CHECK(ChaosHookActivateStratagemBeacon(mgr,0,0,pos,NULL,HF_STRATAGEM_REINFORCEMENT_BEACON,0,0,0,0)==0xCAFEBABE12345678ULL);
    unsigned removed=g_remove_entity_calls;ChaosServiceNativeBeacons(gb,101,1);CHECK(g_remove_entity_calls==removed+4);
    CHECK(!g_chaos_beacons.slots[0].active && !g_chaos_beacons.slots[1].active);
}
static void CarbonPolicyTests51(void)
{
    for(int session=0;session<2;++session) for(int diff=1;diff<=12;++diff){
        InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT,(uint32_t)diff);ResetMockCountersAndModState();
        role=session?HF_SESSION_JOINER:HF_SESSION_SOLO;game_state=HF_STATE_MISSION;
        g_host_opts=cd_host_options_defaults();config=ChaosDefaults();CHECK(ProveChaosRuntime());
        PreloadForeignFactionPackagesPaced((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,.1f,HF_STATE_MISSION,0);
        CHECK(g_rosters_loaded[CHAOS_BUGS] && g_faction_resident[CHAOS_BUGS] && g_preload_built[CHAOS_BUGS]);
        CHECK(g_preload_count[CHAOS_BUGS]==0 && g_native_breach_resident);
        {
            role=session?HF_SESSION_HOST:HF_SESSION_SOLO;
            float anchor[3]={250,250,10},target[3]={100,200,10};ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);
            CHECK(OpenChaosBugBreach((uintptr_t)g_arena_game,diff,3,anchor,target,1)==3);
            ServiceChaosBugBreaches((uintptr_t)g_arena_game,1);
        }
        CHECK((CurrentForeignResidentMask() & (1u<<CHAOS_BUGS)) && (ChaosRequiredClientMask(CHAOS_BUGS)&(1u<<CHAOS_BUGS)));
    }
    role=HF_SESSION_SOLO;config=ChaosDefaults();
    for(int mode=CD_MODE_CLONES;mode<=CD_MODE_EMPIRE;++mode)for(int loaded=0;loaded<=1;++loaded){
        g_host_opts=cd_host_options_defaults();g_host_opts.loaded_from_file=loaded;g_detected_mods_mode=mode;g_d12_config_active=1;
        CHECK(ChaosCloneWarsD12Active());int known[3]={100,50,50},zero[3]={0};
        for(int f=0;f<3;++f)CHECK(D12EffectiveRatioRoom(0,known,known,zero,f)==0);
        if(loaded){g_host_opts.chaos_intensity=CD_CHAOS_OFF;CHECK(!ChaosCloneWarsD12Active());}
    }
    ChaosSpawnQueue q={0};ChaosSpawnJob future={0},ready={0},out={0};future.breach_id=1;future.not_before=6.8;
    ready.faction=CHAOS_BOTS;ready.is_wave_overflow=1;CHECK(ChaosSpawnQueuePush(&q,&future));CHECK(ChaosSpawnQueuePush(&q,&future));CHECK(ChaosSpawnQueuePush(&q,&ready));
    CHECK(ChaosSpawnQueuePopEligible(&q,1,1.0,&out) && !out.breach_id && q.count==2);
    CHECK(!ChaosSpawnQueuePopEligible(&q,1,6.79,&out));CHECK(ChaosSpawnQueuePopEligible(&q,1,6.8,&out));
    const HfApi* saved=hf;D12Setup38(80);CHECK(ProveChaosRuntime());uintptr_t gb=(uintptr_t)g_arena_game;float players[1][3]={{100,200,10}};
    landed=1;g_d12_variety_next_age=45;g_d12_variety_total=0;g_d12_seen_native_mask=0;g_d12_variety_queued_mask=0;
    unsigned constructors=g_roster_calls;
    for(int step=0;step<4;++step){
        clock_state.age=131+35*step;
        ServiceD12NativeVarietyPlatoon(gb,(uintptr_t)g_director_mem,CHAOS_BUGS,12,players,1);
        for(unsigned i=0;i<g_spawn_queue.count;++i){ChaosSpawnJob* j=&g_spawn_queue.jobs[(g_spawn_queue.head+i)%UK_SPAWN_QUEUE_CAP];CHECK(j->native_variety && j->faction==CHAOS_BUGS && j->row_slot<12 && j->breach_id!=0);}
        clock_state.age+=1.0;ServiceChaosBugBreaches(gb,0);
        for(unsigned frame=0;frame<3;++frame)DrainTheaterSpawnQueue(gb,(uintptr_t)g_director_mem);
    }
    CHECK(g_d12_variety_total==11 && (g_d12_seen_native_mask|g_d12_variety_queued_mask)==0xFFF);
    unsigned previous=g_d12_variety_total;
    CHECK(g_roster_calls==constructors+11 && !g_spawn_queue.count);
    clock_state.age+=100;ServiceD12NativeVarietyPlatoon(gb,(uintptr_t)g_director_mem,CHAOS_BUGS,12,players,1);CHECK(g_d12_variety_total==previous);
    g_em_snap.walking_ai_slots=480;g_d12_variety_next_age=0;ServiceD12NativeVarietyPlatoon(gb,(uintptr_t)g_director_mem,CHAOS_BUGS,12,players,1);CHECK(g_d12_variety_total==previous);
    ResetMissionState();CHECK(!g_d12_seen_native_mask && !g_d12_variety_total && g_d12_variety_next_age==45);
    for(int native=0;native<2;++native){
        FullAliasSetup(native);alias_level[CD_LG_DIFFICULTY_OFF]=12;ChaosSyncLiveDifficultyConfig(gb);CHECK(ProveChaosRuntime());
        uint32_t avatar=77;clock_state.age=100;ChaosUpdateD12GroundGrace(gb,&avatar,1);clock_state.age=131;landed=1;
        ChaosRefreshEmSnapshot(gb,clock_state.age);unsigned missing=native==CHAOS_BOTS?11u:8u;
        CHECK(OriginalVariantKnown(native,missing));Life35RemoveAlias(native,missing);
        g_d12_seen_native_mask=(uint16_t)(0xFFFu & ~(1u<<missing));g_d12_variety_queued_mask=0;g_d12_variety_total=0;g_d12_variety_next_age=45;
        ServiceD12NativeVarietyPlatoon(gb,(uintptr_t)g_director_mem,native,12,players,1);
        CHECK(g_d12_variety_total==1 && g_spawn_queue.count==1 && g_spawn_queue.jobs[g_spawn_queue.head].row_slot==missing);
        CHECK(g_spawn_queue.jobs[g_spawn_queue.head].drop_zone_id!=0);
        clock_state.age+=5.0;
        unsigned before=g_roster_calls;DrainTheaterSpawnQueue(gb,(uintptr_t)g_director_mem);
        CHECK(g_roster_calls==before+1 && g_owned_alias.original_uncertain[native]==1);
        ResetMissionState();
    }
    memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;
}

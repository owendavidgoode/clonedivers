/*41 synthetic numerical replay + actual selector/enqueue/dispatch boundaries.
 * Cached views below are explicit fixture inputs, not a health-reader test. */
static void Ratio41View(int bots,int squids,int bugs){
 ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);
 memset(&g_d12_observation_cache.view,0,sizeof g_d12_observation_cache.view);
 int n[3]={bots,squids,bugs};for(int f=0;f<3;++f){g_d12_observation_cache.view.known_live[f]=n[f];g_d12_observation_cache.view.possible[f]=n[f];}
 g_d12_observation_cache.view.context_generation=1;g_d12_observation_cache.view.context_health=1;
 g_d12_observation_cache.capture=g_em_capture_serial;g_d12_observation_cache.valid=1;
}
/* Sampled D12 Bot-world choices in Clones and Empire. Use the real
 * physical selector. The foreign deficit is at most three in each row. */
static void TestLivingBotChoices(void)
{
    const HfApi* saved=hf;
    const CdActiveMode saved_mode=g_detected_mods_mode;
    static const struct {int live[3], possible[3], due[3], expected;} cases[]={
        {{60,17,18},{68,18,22},{1,13,10},-1},
        {{56, 8,17},{57,17,19},{6, 9, 9},CHAOS_SQUIDS},
        {{47,15,16},{54,16,16},{6,10, 4},CHAOS_BUGS},
        {{68,23,14},{70,30,23},{1,12, 9},CHAOS_BUGS},
        {{18, 6, 6},{18, 6, 6},{0,14,14},-1}, /* exactly 60%, 30 living */
        {{18, 5, 6},{18, 5, 6},{0,15,14},CHAOS_BOTS}, /* low population */
        {{59,22,19},{59,22,19},{0,10,11},CHAOS_BOTS}  /* below the ceiling */
    };
    /* Forced ULTRAKILL uses the larger foreign floor even without a target. */
    static const int forced[]={CHAOS_SQUIDS,CHAOS_SQUIDS,CHAOS_BUGS,CHAOS_BUGS,
                               CHAOS_SQUIDS,CHAOS_SQUIDS,CHAOS_BUGS};
    unsigned excess=0,wrong=0,controls=0,choices=0;
    for (unsigned i=0;i<sizeof cases/sizeof *cases;++i) for(int mode=0;mode<2;++mode)
    for(int tech=11;tech<=12;++tech) for(int c=0;c<=5;++c) {
        D12Setup38(0);
        g_native_faction=CHAOS_BOTS;
        g_detected_mods_mode=CD_MODE_AUTO;
        g_host_opts.active_mode=c==2 ? CD_MODE_REGULAR : mode ? CD_MODE_EMPIRE : CD_MODE_CLONES;
        g_host_opts.loaded_from_file=c!=3;
        g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
        g_host_opts.theater_preset=c==4 ? CD_THEATER_LEVEL12_ULTRAKILL : CD_THEATER_CLONE_WARS;
        clock_state.age=c==1 ? 59.99 : 220.0;
        Ratio41View(cases[i].live[0],cases[i].live[1],cases[i].live[2]);
        for(int f=0;f<3;++f) {
            g_d12_observation_cache.view.possible[f]=cases[i].possible[f];
            g_tracker.reserved[f]=cases[i].due[f];
            g_rosters_loaded[f]=1;
            g_faction_resident[f]=c!=5 || f!=CHAOS_SQUIDS;
        }
        unsigned before=CdAliasOutstanding(&g_owned_alias);
        int chosen=ChoosePhysicalTheaterPopulationFaction((uintptr_t)g_arena_game,CHAOS_BOTS,tech,24);
        int expected=c==0 ? cases[i].expected : c==4 ? forced[i] : CHAOS_BOTS;
        if (chosen!=expected) {
            if (c || i>4) ++controls;
            else if (chosen==CHAOS_BOTS) ++excess;
            else ++wrong;
            if(choices<12) printf("BOT_PICK i=%u mode=%d tech=%d c=%d got=%d want=%d\n",i,mode,tech,c,chosen,expected);
        }
        ++choices;
        CHECK(CdAliasOutstanding(&g_owned_alias)==before && !g_spawn_queue.count);
        for(int f=0;f<3;++f) CHECK(g_tracker.reserved[f]==cases[i].due[f]);
    }
    printf("BOT_CHOICE choices=%u excess=%u wrong=%u controls=%u\n",choices,excess,wrong,controls);
    CHECK(!excess && !wrong && !controls);
    g_detected_mods_mode=saved_mode;
    memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}
static void TestD12Ratio41(void){
 TestLivingBotChoices();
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
 /* 0.5.51 integration: unified D12 quota, real queue and unavailable transport. */
 const HfApi* saved=hf;D12Setup38(80);uintptr_t game=(uintptr_t)g_arena_game;
 float a[3]={250,250,20},target[3]={100,100,20};
 Ratio41View(0,0,80); CHECK(ChaosCloneWarsD12Active());
 CHECK(D12RatioAdmission(game,1,32)==32);
 CdAliasPool debt=g_owned_alias; unsigned raw=g_em_snap.walking_ai_slots;
 CHECK(FixtureEnqueuePlatoonEx(1,12,32,0x3c,a,target,0)==32);
 CHECK(D12RatioAdmission(game,1,24)==8);
 CHECK(g_em_snap.walking_ai_slots==raw && !memcmp(&debt,&g_owned_alias,sizeof debt));
 CHECK(FixtureEnqueuePlatoonEx(1,12,24,0x3c,a,target,0)==8);
 CHECK(!D12RatioAdmission(game,1,24));
 ChaosSpawnQueueReset(&g_spawn_queue);Ratio41View(40,40,80);
 CHECK(ChoosePhysicalTheaterPopulationFaction(game,2,12,24)<0);
 Ratio41View(40,40,40);CHECK(D12RatioAdmission(game,2,32)==32);
 g_owned_alias.planned_pending[2]=40;CHECK(!D12RatioAdmission(game,2,32));g_owned_alias.planned_pending[2]=0;
 Ratio41View(30,30,0);g_d12_observation_cache.view.context_generation=0;
 CHECK(!D12RatioAdmission(game,2,24) && ChoosePhysicalTheaterPopulationFaction(game,2,12,24)<0);
 g_d12_observation_cache.view.context_generation=1;g_d12_observation_cache.view.context_health=0;
 CHECK(!D12RatioAdmission(game,2,24));
 D12Setup38(80);Ratio41View(0,0,80);uintptr_t em=0;CHECK(ReadPtr(game+CHAOS_ENCOUNTER_RVA,&em));
 WriteU32(em+0x918,8);unsigned ships=g_transport_calls;
 DispatchChaosWave(game,(uintptr_t)g_director_mem,1,12,24,a,target);
 CHECK(g_transport_calls==ships && g_spawn_queue.count==0 && !g_d12_cargo_troops[1]);
 ChaosSpawnQueueReset(&g_spawn_queue);Ratio41View(0,0,0);
 g_d12_observation_cache.view.possible[2]=98;g_d12_observation_cache.view.unknown[2]=98;
 CHECK(!D12RatioAdmission(game,0,24) && !D12RatioAdmission(game,1,24));
 alias_test_api.version=16;CHECK(D12RatioAdmission(game,1,24)==24);
 alias_test_api.version=20;alias_level[CD_LG_DIFFICULTY_OFF]=11;CHECK(D12RatioAdmission(game,1,24)==24);
 memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
 printf("RATIO41 legacy_math_and_unified_D12_actual_admission_queue_capacity_unknown_context PASS\n");
}
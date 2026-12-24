static int PortalUnavailable64(uint32_t eid){(void)eid;return 0;}
/* Project mock adapter. Use the real .63 open, attach, drain, source check and hard-debt helpers. */
static void TestPortalPressureFor(int native, unsigned retained)
{
    uintptr_t game=(uintptr_t)g_arena_game, director=(uintptr_t)g_director_mem;
    FullAliasSetup(native);
    alias_level[CD_LG_DIFFICULTY_OFF]=12;
    g_host_opts=cd_host_options_defaults();g_host_opts.loaded_from_file=1;
    g_host_opts.active_mode=CD_MODE_EMPIRE;g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
    ChaosSyncLiveDifficultyConfig(game);CHECK(ProveChaosRuntime());
    clock_state.age=100;uint32_t avatar=77;
    ChaosUpdateD12GroundGrace(game,&avatar,1);clock_state.age=131;landed=1;
    SeedFairTiePrimaryDescriptors(native,80);D12HealthMap38();g_em_snap.valid=0;
    ChaosRefreshEmSnapshot(game,clock_state.age);g_recent_frame_dt=.016f;Ratio41View(native==CHAOS_BOTS?80:0,native==CHAOS_SQUIDS?80:0,0);
    float a[3]={250,250,20},t[3]={100,100,20},remote[3]={460,250,20};
    CHECK(D12OwnedScope(game) && ChaosCloneWarsD12Active());
    CHECK(ChaosBugBreachChannelReady(game,8));
    {
        unsigned prev_epoch=g_mission_epoch, saved_count=g_breach_geometry_count, saved_epoch=g_breach_geometry_epoch;
        unsigned events=geometry_calls;
        ChaosActiveBugBreach empty={0};
        empty.portal=123;empty.requested=8;empty.id=97531u;
        char epoch_tag[48];
        snprintf(epoch_tag,sizeof epoch_tag," epoch=%u ",g_mission_epoch);
        g_breach_geometry_count=0;
        float known[3]={247,246,32}, zero[3]={0}, bad[3]={NAN,1,2}, huge[3]={0,1,1e30f};
        ChaosLogBreachOpen(&empty,a,known,"direct");
        CHECK(strstr(geometry_open,"geo=1 horizontal_m=5.0 dz_m=-12.0 sample=1"));
        CHECK(!strstr(geometry_open,"247") && !strstr(geometry_open,"246"));
        const float* unknown[4]={NULL,zero,bad,huge};
        for(unsigned i=0;i<4;++i){
            ChaosLogBreachOpen(&empty,a,unknown[i],"direct");
            CHECK(strstr(geometry_open,"geo=0 horizontal_m=-1.0 dz_m=0.0"));
        }
        for(unsigned i=6;i<=130;++i){
            ChaosLogBreachOpen(&empty,a,known,"direct");
            CHECK((strstr(geometry_open,"sample=")!=NULL)==(i<=128));
            CHECK(strstr(geometry_open,epoch_tag) && strstr(geometry_open," breach=97531"));
            CHECK((strstr(geometry_open,"route=")!=NULL)==(i<=128));
            CHECK((strstr(geometry_open,"geo=")!=NULL)==(i<=128));
            CHECK(g_breach_geometry_count==(i<=128 ? i:128u));
        }
        CHECK(geometry_calls==events+130);
        ++g_mission_epoch;
        ChaosLogBreachOpen(&empty,a,known,"direct");
        CHECK(strstr(geometry_open,"sample=1") && geometry_calls==events+131);
        snprintf(epoch_tag,sizeof epoch_tag," epoch=%u ",g_mission_epoch);
        CHECK(strstr(geometry_open,epoch_tag) && strstr(geometry_open," breach=97531"));
        CHECK(g_breach_geometry_count==1u);
        empty.id=UINT32_MAX-1u;empty.portal=UINT32_MAX-2u;
        g_mission_epoch=UINT32_MAX-3u;
        ChaosActiveBugBreach unchanged;memcpy(&unchanged,&empty,sizeof empty);
        ChaosLogBreachOpen(&empty,a,known,"normal_projected");
        CHECK(strstr(geometry_open,"epoch=4294967292 route=normal_projected"));
        CHECK(strstr(geometry_open,"sample=1 breach=4294967294"));
        g_breach_geometry_count=128u;
        ChaosLogBreachOpen(&empty,a,NULL,"normal_projected");
        CHECK(!strcmp(geometry_open,"CHAOS_BREACH_OPEN: portal=4294967293 sq=8 subwaves=3 anchor=(250.0,250.0,20.0) epoch=4294967292 breach=4294967294"));
        CHECK(g_breach_geometry_count==128u && geometry_calls==events+133);
        CHECK(!memcmp(&empty,&unchanged,sizeof empty));
        g_mission_epoch=prev_epoch;
        g_breach_geometry_count=saved_count;
        g_breach_geometry_epoch=saved_epoch;
    }
    unsigned before=g_roster_calls, closed=g_delivery_stats.queue_cancelled;
    CHECK(OpenChaosBugBreach(game,12,8,a,t,0)==8);
    CHECK(strstr(geometry_open,"route=direct geo=1 horizontal_m=212.1 dz_m=0.0"));
    printf("PASS geometry one-line cap, reset, unknown targets and real opening\n");
    ChaosActiveBugBreach* b=&g_bug_breaches[0];
    CHECK(b->id && b->requested==8 && b->portal);
    char source_suffix[40];
    snprintf(source_suffix,sizeof source_suffix," breach=%u",b->id);
    CHECK(strstr(geometry_open,source_suffix)!=NULL);
    FixtureTransform(b->portal,a);
    g_mock_null_roster_remaining=1000;g_mock_return_roster_entities=0;
    unsigned old=b->id;
    int added=0;
    for(int j=1;j<=160;j++){
        clock_state.age=131.+j*.1;
        ServiceChaosBugBreaches(game,0);
        ChaosRefreshEmSnapshot(game,clock_state.age);Ratio41View(native==CHAOS_BOTS?80:0,native==CHAOS_SQUIDS?80:0,0);
        if(j==12){
            CHECK(g_owned_alias.pending[CHAOS_BUGS]>0);
            CHECK(AttachToActiveChaosBugBreach(game,12,8,remote,t,0)==0);
            added=AttachToActiveChaosBugBreach(game,12,8,a,t,0);
            CHECK(added==8 && b->requested==16);
        }
        if(j==65)CHECK(AttachToActiveChaosBugBreach(game,12,8,a,t,0)==0);
        DrainTheaterSpawnQueue(game,director);
        CHECK(g_owned_alias.pending[CHAOS_BUGS]==g_roster_calls-before);
        CHECK(g_owned_alias.pending[CHAOS_BUGS]+g_spawn_queue.count<=8u+(unsigned)added);
    }
    printf("PORTAL_SCOPE initial8 added=%d calls=%u hard=%u queue=%u aged=%u\n",added,g_roster_calls-before,g_owned_alias.pending[CHAOS_BUGS],g_spawn_queue.count,D12AgedNullPlan(CHAOS_BUGS));
    CHECK(g_roster_calls-before==retained && g_delivery_stats.queue_cancelled-closed==16u-retained);
    CHECK(!ChaosFindBreach(old) && !g_spawn_queue.count && g_owned_alias.pending[CHAOS_BUGS]==retained);
    CHECK(g_owned_alias.planned_pending[CHAOS_BUGS]==retained && !D12AgedNullPlan(CHAOS_BUGS));
    int estimate[3]={0};D12RatioDeferred(estimate);CHECK((unsigned)estimate[CHAOS_BUGS]==retained);
    clock_state.age=204;ChaosRefreshEmSnapshot(game,clock_state.age);Ratio41View(native==CHAOS_BOTS?80:0,native==CHAOS_SQUIDS?80:0,0);
    CHECK(D12AgedNullPlan(CHAOS_BUGS)==retained);D12RatioDeferred(estimate);
    CHECK(estimate[CHAOS_BUGS]==0 && g_owned_alias.pending[CHAOS_BUGS]==retained && CdAliasOutstanding(&g_owned_alias)==retained);
    CHECK(OpenChaosBugBreach(game,12,8,remote,t,0)==8);
    CHECK(b->id && b->id!=old && b->portal);FixtureTransform(b->portal,remote);
    g_mock_null_roster_remaining=0;g_mock_return_roster_entities=1;g_mock_roster_emit_sync_callback=1;
    for(int j=1;j<=160;j++){
        clock_state.age=204.+j*.1;
        ServiceChaosBugBreaches(game,0);
        ChaosRefreshEmSnapshot(game,clock_state.age);Ratio41View(native==CHAOS_BOTS?80:0,native==CHAOS_SQUIDS?80:0,0);
        DrainTheaterSpawnQueue(game,director);
    }
    printf("PORTAL_RECOVERY second8 calls=%u hard=%u known=%u queue=%u\n",g_roster_calls-before,g_owned_alias.pending[CHAOS_BUGS],CdAliasKnown(&g_owned_alias,CHAOS_BUGS),g_spawn_queue.count);
    CHECK(g_roster_calls-before==retained+8u && !g_spawn_queue.count);
    CHECK(g_owned_alias.pending[CHAOS_BUGS]==retained && CdAliasKnown(&g_owned_alias,CHAOS_BUGS)==8);
    float off[3]={267,250,20}, alternate[3]={273,250,20};
    for(int mode=0;mode<3;mode++){
        ServiceChaosBugBreaches(game,1);
        clock_state.age+=15;ChaosRefreshEmSnapshot(game,clock_state.age);Ratio41View(native==CHAOS_BOTS?80:0,native==CHAOS_SQUIDS?80:0,0);
        unsigned counts=g_roster_calls, denied=g_delivery_stats.blocked_no_source;
        CHECK(OpenChaosBugBreach(game,12,8,a,t,0)==8);
        CHECK(b->id && b->portal);
        unsigned primary=b->portal;
        FixtureTransform(primary,a);
        if(mode==2){
            CHECK(OpenChaosBugBreach(game,12,8,alternate,t,0)==8);
            CHECK(g_bug_breaches[1].id && g_bug_breaches[1].portal!=primary);
            FixtureTransform(g_bug_breaches[1].portal,alternate);
        }
        FixtureTransform(primary,mode==1?a:off);
        int (*prev)(uint32_t)=g_mock.alive_override;
        if(mode==1)g_mock.alive_override=PortalUnavailable64;
        unsigned proof=attach_skip64;
        int incoming=AttachToActiveChaosBugBreach(game,12,6,a,t,0);
        printf("STALE mode=%d added=%d first=%d alternate=%d\n",mode,incoming,b->requested,g_bug_breaches[1].requested);
        CHECK(attach_skip64==proof+1 && b->attachment_skip_logged);
        CHECK(incoming==(mode==2?6:0) && b->requested==8);
        if(mode==2)CHECK(g_bug_breaches[1].requested==14);
        else CHECK(!AttachToActiveChaosBugBreach(game,12,6,a,t,0));
        CHECK(attach_skip64==proof+1);
        double began=clock_state.age;
        for(int j=1;j<=160;j++){
            clock_state.age=began+.1*j;
            ServiceChaosBugBreaches(game,0);
            ChaosRefreshEmSnapshot(game,clock_state.age);Ratio41View(native==CHAOS_BOTS?80:0,native==CHAOS_SQUIDS?80:0,0);
            DrainTheaterSpawnQueue(game,director);
        }
        g_mock.alive_override=prev;
        printf("DRAIN mode=%d calls=%u blocked=%u pending=%u queue=%u\n",mode,g_roster_calls-counts,g_delivery_stats.blocked_no_source-denied,g_owned_alias.pending[CHAOS_BUGS],g_spawn_queue.count);
        CHECK(!g_spawn_queue.count && g_owned_alias.pending[CHAOS_BUGS]==retained);
        CHECK(g_delivery_stats.blocked_no_source-denied==8 && g_roster_calls-counts==(mode==2?14u:0u));
    }
    puts("PASS isolated stale and alternate-source controls");

    puts("PASS existing portal pressure, no remote attachment, hard debt retained, separate verified portal recovery");
}

static void TestPortalPressure(void)
{
    /* Refusals on a non-Bot world still enter all 16 requests. On Bot
     * worlds, the first three and two retries retain their hard debt. */
    TestPortalPressureFor(CHAOS_BOTS,5u);
    TestPortalPressureFor(CHAOS_SQUIDS,16u);
}

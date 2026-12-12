/* Recorded opening state of the Empire D12 mission pair. Callbacks are
 * synthetic negative controls, not a claim that these caused the crash. */
static void TestAliasWorldBoundary57(void)
{
    const HfApi* saved=hf;
    FullAliasSetup(CHAOS_BOTS);
    const unsigned base[3]={100000,110000,120000}, known[3]={12,7,93};
    for(int f=0;f<3;++f)for(unsigned n=0;n<known[f];++n){
        CHECK(CdAliasReserveD12(&g_owned_alias,f,560,420));
        CHECK(CdAliasBirth(&g_owned_alias,f,base[f]+n,1)==1);
        CdAliasHealth(&g_owned_alias,base[f]+n,100,0);
    }
    for(int n=0;n<79;++n)CHECK(CdAliasReserveD12(&g_owned_alias,CHAOS_BUGS,560,420));
    CHECK(CdAliasOutstanding(&g_owned_alias)==191);
    g_auto_sources[1]=(CaSourceCache){base[0],987,9};
    g_air_sources[1]=(CaSourceCache){base[0],987,9};
    g_air_sources[0]=(CaSourceCache){base[1],654,8};
    g_auto_sources[0]=(CaSourceCache){base[1],654,8};
    float anchor[3]={110,115,8};
    CHECK(ChaosOpenDropZone(CHAOS_BOTS,710,1,anchor,anchor));
    ChaosTrackerReserveWave(&g_tracker,CHAOS_BOTS,1);
    unsigned before=journal_rows;
    Life35MissionRestart();
    CHECK(journal_rows>before && !g_journal.count && !g_journal.seen);
    CHECK(!g_owned_alias.planned_pending[2] && !g_tracker.total_live);
    HfSpawnEvent e={0};
    e.info.size=sizeof e;e.info.kind=HF_ON_SPAWN;e.info.update=987;
    e.entity=base[2];e.resource=g_owned_alias.resources[2];e.authority=1;
    OnSpawn(self,(const HfEventInfo*)&e,NULL);
    CdAliasHealth(&g_owned_alias,base[2]+1,0,2);
    CdAliasDeath(&g_owned_alias,base[2]+2);
    printf("WORLD57 duplicate_tracked=%u old_known=%u pending=%u stale_source=%u,%u retained=%u\n",
           (unsigned)g_tracker.total_live,CdAliasKnown(&g_owned_alias,2),g_owned_alias.pending[2],
           g_auto_sources[0].entity,g_auto_sources[1].entity,CdAliasOutstanding(&g_owned_alias));
    CHECK(g_owned_alias.stale_births==1 && g_owned_alias.stale_kills==1 && g_owned_alias.stale_health==1);
    CHECK(!g_tracker.total_live && CdAliasKnown(&g_owned_alias,2)==93);
    CHECK(!g_auto_sources[0].entity && !g_auto_sources[1].entity);
    CHECK(!g_auto_sources[0].cursor && !g_auto_sources[1].cursor);
    CHECK(!g_air_sources[0].entity && !g_air_sources[1].entity);
    CHECK(!g_air_sources[0].cursor && !g_air_sources[1].cursor);
    CHECK(CdAliasOutstanding(&g_owned_alias)==191);
    /* Keep the exact issued and adopted counts observed on M2. */
    for(unsigned n=0;n<24;++n){
        CHECK(CdAliasReserveD12(&g_owned_alias,2,560,420));
        e.entity=base[2]+(1u<<22)+n;
        OnSpawn(self,(const HfEventInfo*)&e,NULL);
    }
    CHECK(CdAliasKnown(&g_owned_alias,2)==117 && g_owned_alias.pending[2]==79);
    CHECK(g_tracker.total_live==24 && CdAliasOutstanding(&g_owned_alias)==215);
    CHECK(!g_owned_alias.blocked && !g_owned_alias.ambiguous);
    CdAliasHealth(&g_owned_alias,e.entity,100,0);
    CdAliasHealth(&g_owned_alias,e.entity,0,2);
    CHECK(CdAliasKnown(&g_owned_alias,2)==116);
    CdAliasDeath(&g_owned_alias,e.entity-1);
    CHECK(CdAliasKnown(&g_owned_alias,2)==115);
    g_auto_sources[0]=(CaSourceCache){base[1],123,8};
    role=HF_SESSION_JOINER;
    HandleHostMigration(1,0);
    CHECK(!g_auto_sources[0].entity && !g_auto_sources[0].cursor);
    CHECK(g_owned_alias.ambiguous && CdAliasOutstanding(&g_owned_alias)==213);
    memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;role=HF_SESSION_SOLO;ResetMissionState();
}

/* Actual quiet30 native36 metadata, synthetic delayed lifecycle; no live game. */
static uint64_t FullAliasRegisterEntity(HfMod* mod,const HfEntityDef* e){
    (void)mod;int found=-1;for(int i=0;i<36;++i)if(!strcmp(e->name,kCdAliasNames[i]))found=i;
    if(found<0)return CdAliasHash(e->name);CHECK(e->size==sizeof *e && e->base==kCdAliasSpecs[found].base && !e->unit && !e->own_all && !e->behaviour && !e->behaviour_id && !e->model_from && e->add_tags && e->add_tags[0]==HF_TAG_NO_KILL_CREDIT && e->add_tags[1]==0);++alias_entity_calls;return CdAliasHash(e->name);
}
static int FullAliasAddEnemy(HfMod* mod,const HfEnemy* e){
    (void)mod;int found=-1;for(int i=0;i<36;++i)if(e->unit==g_owned_alias.resources[i])found=i;
    CHECK(found>=0);const CdAliasSpec* s=&kCdAliasSpecs[found];++alias_enemy_calls;
    CHECK(!e->like && !strcmp(e->group,kCdAliasGroups[found%3]) && e->cost==s->cost && e->budget==s->budget && e->size_class==s->size && e->alive_cap==s->cap);
    CHECK(!memcmp(e->weights,s->weights,10*sizeof(float)) && e->flags==(s->always_loaded?HF_ENEMY_ALWAYS_LOADED:0));
    for(int t=0;t<4;++t)CHECK((!s->tags[t] && !e->with_tags[t]) || !strcmp(s->tags[t],e->with_tags[t]));return 0;
}
static void FullAliasRow(uint8_t row[128],int index,int alias){
    const CdAliasSpec* s=&kCdAliasSpecs[index];memset(row,0,128);uint32_t group=alias?(uint32_t)(CdAliasHash(kCdAliasGroups[index%3])>>32):0x88880000u+(unsigned)index;
    uint64_t resource=alias?g_owned_alias.resources[index]:s->base;uint32_t mark=alias?0:s->mark;
    memcpy(row,&group,4);memcpy(row+8,&resource,8);memcpy(row+0x10,&s->size,4);memcpy(row+0x14,&mark,4);memcpy(row+0x18,&s->cap,4);memcpy(row+0x20,&s->cost,4);memcpy(row+0x24,&s->budget,4);
    memcpy(row+0x2c,s->weights,44);memcpy(row+0x58,s->tag_hashes,16);row[0x78]=(uint8_t)s->always_loaded;
}
static void FullAliasSetup(int native){
    memset(&g_owned_alias,0,sizeof g_owned_alias);SetupNormalBase(native,11,98);alias_entity_calls=alias_enemy_calls=0;
    memset(&alias_test_published_tag,0,sizeof alias_test_published_tag);alias_test_published_tag.tags[0]=HF_TAG_NO_KILL_CREDIT;
    alias_test_api=*hf;alias_test_api.version=20;alias_test_api.register_entity=FullAliasRegisterEntity;alias_test_api.record=AliasTestRecord;alias_test_api.add_enemy=FullAliasAddEnemy;hf=&alias_test_api;
    CHECK(CdAliasRegister(&g_owned_alias,hf,self) && alias_entity_calls==36 && alias_enemy_calls==36);
    memset(alias_world,0,sizeof alias_world);memset(alias_level,0,sizeof alias_level);uintptr_t world=(uintptr_t)alias_world,level=(uintptr_t)alias_level;
    memcpy(g_arena_game+CD_LG_CONTEXT_RVA,&world,8);memcpy(alias_world+CD_LG_CONTEXT_OFF,&level,8);alias_level[CD_LG_DIFFICULTY_OFF]=11;g_normal_ownership_known=1;g_normal_population_dispatch=1;
    for(int f=0;f<3;++f){uintptr_t desc=(uintptr_t)g_arena_game+FactionRosterRva(f),old=0;uint32_t count=0;CHECK(ReadPtr(desc,&old) && ReadMem(desc+8,&count,4));
        memcpy(alias_rows[f],(void*)old,(size_t)count*128);
        for(int r=0;r<12;++r){int i=r*3+f;FullAliasRow(alias_rows[f][kCdAliasSpecs[i].row],i,0);FullAliasRow(alias_rows[f][count+r],i,1);}
        uintptr_t rows=(uintptr_t)alias_rows[f];uint32_t expanded=count+12;memcpy((void*)desc,&rows,8);memcpy((void*)(desc+8),&expanded,4);g_rosters_loaded[f]=0;CHECK(ResolveCuratedRosterForFaction((uintptr_t)g_arena_game,f));

        uint64_t pkg=0xccdd000000000000ull+(unsigned)f;AddExeResidentPkg(pkg,1,4);
        for(int r=0;r<12;++r){int i=r*3+f;CHECK(g_lookup_count+2<=128);int existing=-1;for(int j=0;j<g_lookup_count;++j)if(g_lookup_hashes[j]==kCdAliasSpecs[i].base)existing=j;
            if(existing>=0){g_lookup_recs[existing].pkg0=pkg;g_lookup_recs[existing].pkg1=0;}else{g_lookup_hashes[g_lookup_count]=kCdAliasSpecs[i].base;g_lookup_recs[g_lookup_count].pkg0=pkg;g_lookup_recs[g_lookup_count++].pkg1=0;}
            g_lookup_hashes[g_lookup_count]=g_owned_alias.resources[i];g_lookup_recs[g_lookup_count].pkg0=pkg;g_lookup_recs[g_lookup_count++].pkg1=0;}
        g_faction_resident[f]=1;g_preload_built[f]=1;
    }
    g_native_breach_resident=1;
    g_recent_frame_dt=.016f;g_em_snap.valid=0;
}
static void TestFullAliasMixed34(int native){
    const HfApi* saved=hf;FullAliasSetup(native);CHECK(CD_ALIAS_TOTAL==64 && CD_ALIAS_PER_FACTION==32);
    for(int f=0;f<3;++f)for(int r=0;r<12;++r){uintptr_t found=OwnedAliasRowForJob((uintptr_t)g_arena_game,f,(unsigned)r);if(!found)printf("UNREADY f=%d r=%d\n",f,r);CHECK(found);}
    /* Reuse actual callback/death conservatism cases, independent of roster weights. */
    CdAliasPool p={0};p.enabled=1;CHECK(CdAliasReserve(&p,0));CHECK(CdAliasBirth(&p,0,765432,1)==1);CdAliasHealth(&p,765432,0,0);CHECK(CdAliasKnown(&p,0)==1);
    CdAliasHealth(&p,765432,125,0);CdAliasHealth(&p,765432,0,0);CHECK(!CdAliasKnown(&p,0));CHECK(CdAliasBirth(&p,0,765432,2)==-1);
    CHECK(CdAliasReserve(&p,1));CdAliasDeath(&p,999999);CHECK(CdAliasBirth(&p,1,999999,3)==-1 && p.pending[1]==1);CdAliasBoundary(&p);CHECK(!p.ambiguous && p.pending[1]==1 && !p.planned_pending[1]);
    mixed_alias_count=0;memset(mixed_alias_actors,0,sizeof mixed_alias_actors);g_mock.spawn_roster_row=MixedAliasConstructor;g_mock.alive_override=MixedAliasAlive;g_prng_state=0xc0ffee;
    unsigned births=0,kills=0,heavy=0,tolerant=0,measured=0,slots=0;int first=-1;
    FixtureNormalFactories();
    for(int second=0;second<1200;++second){Tick(self,1,NULL);
        for(unsigned i=0;i<mixed_alias_count;++i){MixedAliasActor* a=&mixed_alias_actors[i];uint8_t* rec=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+(500u+i)*UK_EM_DESCRIPTOR_STRIDE;
            if(!a->born && clock_state.age-a->issued>=5){a->born=1;memcpy(rec+8,&a->entity,4);HfSpawnEvent e={0};e.info.size=sizeof e;e.info.kind=HF_ON_SPAWN;e.info.update=(uint64_t)second;e.entity=a->entity;e.resource=a->resource;e.authority=1;OnSpawn(self,(const HfEventInfo*)&e,NULL);++births;
                if(CdAliasFamily(&g_owned_alias,a->resource)<0)printf("NONALIAS resource=%llx age=%f native=%d normaldispatch=%d\n",(unsigned long long)a->resource,clock_state.age,g_native_faction,g_normal_population_dispatch);CHECK(CdAliasFamily(&g_owned_alias,a->resource)>=0);for(int n=0;n<36;++n)if(g_owned_alias.resources[n]==a->resource){slots|=1u<<(n/3);if(n/3>=6)++heavy;}
                g_em_snap.valid=0;
            }
            if(a->born && !a->dead && clock_state.age-a->issued>=185){a->dead=1;HfKillEvent k={0};k.info.size=sizeof k;k.info.kind=HF_ON_KILL;k.victim=a->entity;OnOwnedAliasKill(self,(const HfEventInfo*)&k,NULL);memset(rec,0,UK_EM_DESCRIPTOR_STRIDE);g_em_snap.valid=0;++kills;}
        }
        CHECK(!g_normal_uncertain[0] && !g_normal_uncertain[1] && !g_normal_uncertain[2] && CdAliasOutstanding(&g_owned_alias)<=64 && CdAliasKnown(&g_owned_alias,0)+g_owned_alias.pending[0]<=32 && CdAliasKnown(&g_owned_alias,1)+g_owned_alias.pending[1]<=32);
        int counts[3];ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);CHECK(ChaosReadPlannedPopulation(counts));double total=counts[0]+counts[1]+counts[2];
        int okay=total>0;for(int f=0;f<3;++f){double ratio=counts[f]/total;if(f==native)okay=okay && ratio>=.75 && ratio<=.85;else okay=okay && ratio>=.05 && ratio<=.15;}
        if(okay && first<0)first=second;if(second>=600){++measured;if(okay)++tolerant;}
    }
    CHECK(births>48 && kills>24 && heavy>0 && first>=0 && first<180 && tolerant==measured);
    printf("FULL_ALIAS_MIXED actual_tick=1 native=%d native98=1 real_weight_eligibility=1 delay5s=1 life180s=1 seconds1200 births=%u kills=%u heavy=%u eligible_slot_mask=%x first_ratio=%d sustained=%u/%u U=0 caps64_32=PASS\n",native,births,kills,heavy,slots,first,tolerant,measured);
    g_mock.spawn_roster_row=MockSpawnRosterRow;g_mock.alive_override=MockAlive;memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}

static uintptr_t test_roster_start, test_roster_end, test_roster_fault;
static unsigned test_roster_calls, test_roster_bytes, test_roster_largest, test_roster_overread;
static int TestRosterRead(uintptr_t address,void* data,size_t bytes)
{
    if (address>=test_roster_start && address<test_roster_end) {
        ++test_roster_calls;
        test_roster_bytes+=(unsigned)bytes;
        if (bytes>test_roster_largest) test_roster_largest=(unsigned)bytes;
        if (bytes>test_roster_end-address) { ++test_roster_overread; return -1; }
        if (test_roster_fault && address<=test_roster_fault && bytes>test_roster_fault-address) return -1;
    }
    return MockRead(address,data,bytes);
}

static void TestFullAliasReadBudget(void)
{
    /* Existing roster, one-row tail and the supported ceiling. No
     * independent base or identity check may be skipped. */
    const uintptr_t game=(uintptr_t)g_arena_game;
    unsigned actual=0, limit=0, old=0, worst=0, bad=0;
    test_roster_largest=test_roster_overread=0;
    alias_test_api.read=TestRosterRead;
    for(int f=0; f<3; ++f) {
        const uintptr_t descriptor=game+FactionRosterRva(f);
        test_roster_start=(uintptr_t)alias_rows[f];
        uint32_t original=0;
        memcpy(&original,(const void*)(descriptor+8),4);
        CHECK(original>=12 && original<496);
        memset(alias_rows[f][original],0,(512u-original)*CHAOS_ROSTER_ROW_STRIDE);
        uint32_t sizes[]={original,(original+15u)/16u*16u+1u,512u};
        for (unsigned k=0; k<3; ++k) {
            uint32_t count=sizes[k];
            memcpy((void*)(descriptor+8),&count,4);
            test_roster_end=test_roster_start+count*CHAOS_ROSTER_ROW_STRIDE;
            for (unsigned row=0; row<12; ++row) {
                test_roster_calls=test_roster_bytes=0;
                uintptr_t expected=(uintptr_t)alias_rows[f][original-12u+row];
                uintptr_t at=OwnedAliasRowForJob(game,f,row);
                if (at!=expected || test_roster_bytes!=(count+1u)*CHAOS_ROSTER_ROW_STRIDE) ++bad;
                if (k==0) {actual+=test_roster_calls;old+=count+1u;limit+=1u+(count+15u)/16u;}
                if (test_roster_calls>worst) worst=test_roster_calls;
            }
            if (k==2) {
                for (unsigned step=0;step<3;++step) {
                    test_roster_fault=step==0?test_roster_start:step==1?test_roster_start+269u*128u+81u:test_roster_end-1u;
                    CHECK(!OwnedAliasRowForJob(game,f,0) && !g_owned_alias.rows[f]);
                }
                test_roster_fault=0;
                memcpy(alias_rows[f][511],alias_rows[f][original-12u],128);
                CHECK(!OwnedAliasRowForJob(game,f,0));
                memset(alias_rows[f][511]+8,0,8);
                CHECK(!OwnedAliasRowForJob(game,f,0));
                memset(alias_rows[f][511],0,128);
                CHECK(OwnedAliasRowForJob(game,f,0)==(uintptr_t)alias_rows[f][original-12u]);
            }
        }
        memcpy((void*)(descriptor+8),&original,4);
    }
    alias_test_api.read=MockRead;
    test_roster_start=test_roster_end=0;
    printf("ROSTER_READ ordinary=%u prior=%u bound=%u max=%u bytes_max=%u overread=%u wrong=%u\n",
        actual,old,limit,worst,test_roster_largest,test_roster_overread,bad);
    CHECK(!test_roster_overread && !bad && test_roster_largest<=2048u);
    CHECK(actual<=limit && worst<=33u);
}

/* A loader query can observe a changed roster before the pending actor
 * enters a constructor. The caller must get no row for that request. */
static const uint8_t* (*test_held_lookup)(uint64_t);
static uintptr_t test_held_descriptor;
static unsigned test_held_count, test_held_calls, test_held_fault;
static const uint8_t* TestAliasHandoffLookup(uint64_t entity)
{
    const uint8_t* answer=test_held_lookup(entity);
    ++test_held_calls;
    if (test_held_fault==12 && answer) {
        /* A borrowed lookup record is overwritten by the following query. */
        static uint8_t transit[24];
        memcpy(transit,answer,sizeof transit);
        if (test_held_calls==1u) transit[8]^=1;
        return transit;
    }
    if (test_held_calls!=1u) return answer;
    uint8_t* candidate=alias_rows[0][test_held_count-12u];
    switch (test_held_fault) {
        case 1: ++g_mission_epoch; break;
        case 2: g_phase=PHASE_ENDED; break;
        case 3: {
            uintptr_t other=(uintptr_t)alias_rows[1];
            memcpy((void*)test_held_descriptor,&other,sizeof other);
            break;
        }
        case 4: {
            uint32_t smaller=test_held_count-1u;
            memcpy((void*)(test_held_descriptor+8),&smaller,4);
            break;
        }
        case 5: candidate[8]^=1;break;
        case 6: memcpy(alias_rows[0][test_held_count-1u],candidate,128);break;
        case 7: alias_rows[0][kCdAliasSpecs[0].row][0x20]^=1;break;
        case 8: g_normal_ownership_known=0;break;
        case 9: g_faction_resident[0]=0;break;
        case 10: g_normal_population_dispatch=0;break;
        case 11: alias_level[CD_LG_DIFFICULTY_OFF]=6;break;
        case 13: ++g_owned_alias.resources[0];break;
        case 14: role=HF_SESSION_JOINER;break;
        case 15: role=HF_SESSION_HOST;break;
    }
    return answer;
}

static int TestFullAliasHandoff(void)
{
    uintptr_t game=(uintptr_t)g_arena_game, rows=(uintptr_t)alias_rows[0];
    test_held_descriptor=game+FactionRosterRva(0);
    test_held_count=0;
    memcpy(&test_held_count,(const void*)(test_held_descriptor+8),4);
    CHECK(test_held_count>=12u && test_held_count<=512u && g_mock.lookup_entity_pkgs);
    uint8_t saved[3][128];
    uint8_t* targets[]={alias_rows[0][test_held_count-12u],alias_rows[0][test_held_count-1u],
                        alias_rows[0][kCdAliasSpecs[0].row]};
    for (int i=0;i<3;++i) memcpy(saved[i],targets[i],128);
    const uint32_t epoch=g_mission_epoch;
    const LONG phase=g_phase;
    const uint64_t resource=g_owned_alias.resources[0];
    unsigned wrong=0, extra=0, changed=0, controls=0;
    test_held_lookup=g_mock.lookup_entity_pkgs;
    for (test_held_fault=0; test_held_fault<=13; ++test_held_fault) {
        unsigned hard=CdAliasOutstanding(&g_owned_alias);
        g_mock.lookup_entity_pkgs=TestAliasHandoffLookup;
        test_held_calls=0;
        uintptr_t at=OwnedAliasRowForJob(game,0,0);
        g_mock.lookup_entity_pkgs=test_held_lookup;
        if (test_held_fault==0) {
            if (at!=(uintptr_t)targets[0] || test_held_calls!=2u) ++controls;
        } else {
            if (at || g_owned_alias.rows[0]) ++wrong;
            if (test_held_fault<=2u && test_held_calls>1u) ++extra;
        }
        if (!test_held_calls || CdAliasOutstanding(&g_owned_alias)!=hard) ++changed;
        memcpy((void*)test_held_descriptor,&rows,8);
        memcpy((void*)(test_held_descriptor+8),&test_held_count,4);
        for (int i=0;i<3;++i) memcpy(targets[i],saved[i],128);
        g_mission_epoch=epoch;g_phase=phase;
        g_normal_ownership_known=1;g_faction_resident[0]=1;
        g_owned_alias.resources[0]=resource;
        g_normal_population_dispatch=1;alias_level[CD_LG_DIFFICULTY_OFF]=11;
        if (OwnedAliasRowForJob(game,0,0)!=(uintptr_t)targets[0]) ++controls;
    }
    printf("ROW_HANDOFF stale=%u extra=%u missed=%u controls=%u\n",wrong,extra,changed,controls);
    return !wrong && !extra && !changed && !controls;
}

static int TestFullAliasInterruptedLookup(void)
{
    unsigned stale=0,missed=0,healthy=0;
    const HfApi* saved=hf;
    const unsigned changes[]={0,1,2,10,11,14,15};
    const unsigned cases=sizeof changes/sizeof changes[0];
    for (unsigned k=0; k<cases*2; ++k) {
        hf=saved;
        FullAliasSetup(CHAOS_BUGS);
        const uintptr_t game=(uintptr_t)g_arena_game;
        ChaosSpawnQueueReset(&g_spawn_queue);
        ChaosSpawnJob item={0};
        item.faction=CHAOS_BOTS;
        item.row_slot=k>=cases?7:0;
        item.pos[0]=250;item.pos[1]=250;
        CHECK(FixturePushJob(&g_spawn_queue,&item));
        mixed_alias_count=0;
        memset(mixed_alias_actors,0,sizeof mixed_alias_actors);
        g_mock.spawn_roster_row=MixedAliasConstructor;
        const uint32_t epoch=g_mission_epoch;
        const LONG phase=g_phase;
        const unsigned before=g_roster_calls;
        test_held_descriptor=game+FactionRosterRva(0);
        memcpy(&test_held_count,(const void*)(test_held_descriptor+8),4);
        test_held_fault=changes[k%cases];
        test_held_lookup=g_mock.lookup_entity_pkgs;
        g_mock.lookup_entity_pkgs=TestAliasHandoffLookup;
        test_held_calls=0;
        DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);
        g_mock.lookup_entity_pkgs=test_held_lookup;
        if (!test_held_calls) ++missed;
        if (test_held_fault) {
            if (g_roster_calls!=before || g_spawn_queue.count || CdAliasOutstanding(&g_owned_alias) ||
                ((test_held_fault<=2 || k>=cases) && test_held_calls!=1)) ++stale;
        } else if (g_roster_calls==before+1 && !g_spawn_queue.count &&
                   CdAliasOutstanding(&g_owned_alias)==1) ++healthy;
        printf("ROW_QUEUE heavy=%d fault=%u lookups=%u constructors=%u pending=%u holds=%u\n",
               k>=cases,test_held_fault,test_held_calls,(unsigned)g_roster_calls-before,
               g_spawn_queue.count,CdAliasOutstanding(&g_owned_alias));
        role=HF_SESSION_SOLO;
        g_mission_epoch=epoch;g_phase=phase;
        g_mock.spawn_roster_row=MockSpawnRosterRow;
        memset(&g_owned_alias,0,sizeof g_owned_alias);
        hf=saved;ResetMissionState();
    }
    printf("ROW_QUEUE stale=%u missed=%u healthy=%u\n",stale,missed,healthy);
    return !stale && !missed && healthy==2;
}

static void TestFullAliasGuards34(void){
    int steady=TestFullAliasInterruptedLookup();
    const HfApi* saved=hf;FullAliasSetup(CHAOS_BUGS);uintptr_t game=(uintptr_t)g_arena_game;
    TestFullAliasReadBudget();
    int current=TestFullAliasHandoff();
    CHECK(steady && current);
    /* Base metadata/layout changes fail closed, even with a cached curated hash. */
    uint8_t* base=(uint8_t*)g_rosters[0][0].row_addr;uint8_t original[128];memcpy(original,base,128);
    float changed=99;memcpy(base+0x20,&changed,4);CHECK(!OwnedAliasRowForJob(game,0,0));memcpy(base,original,128);
    memmove(base+0x30,base+0x2c,40);CHECK(!OwnedAliasRowForJob(game,0,0));memcpy(base,original,128);
    CHECK(OwnedAliasRowForJob(game,0,0));
    /* D7/8/9 use the actual level's captured positive eligibility, not shifted0x30. */
    for(int d=7;d<=9;++d){alias_level[CD_LG_DIFFICULTY_OFF]=(uint8_t)d;
        for(int f=0;f<3;++f)for(int draw=0;draw<100;++draw){uint32_t roles[6];int slots[6];PickRoleArrayAndRowsEx(f,d,4,roles,slots,1);
            int heavy=0;for(int n=0;n<4;++n){CHECK(kCdAliasSpecs[slots[n]*3+f].weights[d-1]>0);if(slots[n]>=6)++heavy;}CHECK(heavy<=1);}}
    alias_level[CD_LG_DIFFICULTY_OFF]=11;
    /* One unready species keeps its promise but does not starve another ready one. */
    ChaosSpawnQueueReset(&g_spawn_queue);ChaosSpawnJob a={0};a.faction=0;a.row_slot=0;a.pos[0]=250;a.pos[1]=250;
    CHECK(FixturePushJob(&g_spawn_queue,&a));a.row_slot=1;CHECK(FixturePushJob(&g_spawn_queue,&a));
    memcpy(base+0x20,&changed,4);mixed_alias_count=0;memset(mixed_alias_actors,0,sizeof mixed_alias_actors);g_mock.spawn_roster_row=MixedAliasConstructor;
    unsigned before=g_roster_calls;DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);CHECK(g_roster_calls==before+1 && g_spawn_queue.count==1 && g_owned_alias.pending[0]==1);
    memcpy(base,original,128);DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);CHECK(g_roster_calls==before+2 && !g_spawn_queue.count && g_owned_alias.pending[0]==2);
    CdAliasBoundary(&g_owned_alias);CHECK(!g_owned_alias.ambiguous && g_owned_alias.pending[0]==2 && !g_owned_alias.planned_pending[0] && OwnedAliasRowForJob(game,0,0));
    /* Missing births keep finite debt; unrelated actors cannot release it. */
    CdAliasPool p={0};p.enabled=1;for(int n=0;n<32;++n)CHECK(CdAliasReserve(&p,0));CHECK(!CdAliasReserve(&p,0));
    for(int n=0;n<32;++n)CHECK(CdAliasReserve(&p,1));CHECK(!CdAliasReserve(&p,2) && CdAliasOutstanding(&p)==64);
    CdAliasBoundary(&p);CHECK(p.pending[0]==32 && p.pending[1]==32 && !p.ambiguous && !p.planned_pending[0] && !p.planned_pending[1]);
    g_mock.spawn_roster_row=MockSpawnRosterRow;memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}
static void TestFullAliasLifecycle34(void){
    const HfApi* saved=hf;FullAliasSetup(CHAOS_BUGS);uintptr_t game=(uintptr_t)g_arena_game;
    /* Same-family native producer cannot settle private pending ownership. */
    CHECK(CdAliasReserve(&g_owned_alias,0));HfSpawnEvent e={0};e.info.size=sizeof e;e.info.kind=HF_ON_SPAWN;e.entity=90909;e.resource=kCdAliasSpecs[0].base;e.authority=1;
    OnSpawn(self,(const HfEventInfo*)&e,NULL);CHECK(g_owned_alias.pending[0]==1);
    e.entity=91000;e.resource=g_owned_alias.resources[0];OnSpawn(self,(const HfEventInfo*)&e,NULL);CHECK(!g_owned_alias.pending[0] && CdAliasKnown(&g_owned_alias,0)==1);
    OnSpawn(self,(const HfEventInfo*)&e,NULL);CHECK(CdAliasKnown(&g_owned_alias,0)==1);
    /* Generation mismatch untracks but never retires private ownership. */
    int (*alive_saved)(uint32_t)=g_mock.alive_override;g_mock.alive_override=NULL;ChaosBulkAliveCtx ctx={0};ctx.gens_ok=1;ctx.ent_size=1000;ctx.gens[91000&0xffffu]=1;
    ChaosTrackerPrune(&g_tracker,EntityAlive,&ctx);CHECK(CdAliasKnown(&g_owned_alias,0)==1 && OwnedAliasDebt(0)==1);g_mock.alive_override=alive_saved;
    memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();FullAliasSetup(CHAOS_BUGS);
    /* Synchronous callback before returned slot cannot consume another promise. */
    g_mock_return_roster_entities=1;g_mock_roster_emit_sync_callback=1;ChaosSpawnQueueReset(&g_spawn_queue);ChaosSpawnJob a={0};a.faction=0;a.row_slot=1;a.pos[0]=250;a.pos[1]=250;CHECK(FixturePushJob(&g_spawn_queue,&a));
    DrainTheaterSpawnQueue(game,(uintptr_t)g_director_mem);CHECK(!g_owned_alias.pending[0] && CdAliasKnown(&g_owned_alias,0)==1 && !g_normal_uncertain[0]);g_mock_roster_emit_sync_callback=0;
    HandleHostMigration(1,0);HandleHostMigration(0,1);CHECK(g_owned_alias.ambiguous && !OwnedAliasRowForJob(game,0,1));
    memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();FullAliasSetup(CHAOS_BUGS);role=HF_SESSION_HOST;CHECK(!OwnedAliasLane(game,0));role=HF_SESSION_SOLO;g_coop_seen_in_mission=0;alias_level[CD_LG_DIFFICULTY_OFF]=6;CHECK(!OwnedAliasLane(game,0));alias_level[CD_LG_DIFFICULTY_OFF]=12;CHECK(!OwnedAliasLane(game,0));
    memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
    /* Actual initialization and old SDK refusal; no invented private aliases. */
    HfMod* saved_self=self;alias_test_api=*saved;alias_test_api.version=20;alias_test_api.register_entity=FullAliasRegisterEntity;alias_test_api.record=AliasTestRecord;alias_test_api.add_enemy=FullAliasAddEnemy;
    alias_entity_calls=alias_enemy_calls=0;subscriptions=ticks=fail_subscription=0;role=HF_SESSION_SOLO;game_state=HF_STATE_SHIP;
    CHECK(hellforge_mod_init(&alias_test_api,saved_self)==0 && g_owned_alias.enabled && alias_entity_calls==36 && alias_enemy_calls==36 && ticks==1);
    memset(&g_owned_alias,0,sizeof g_owned_alias);alias_test_api.version=19;alias_entity_calls=alias_enemy_calls=0;subscriptions=ticks=0;
    CHECK(hellforge_mod_init(&alias_test_api,saved_self)==1 && !g_owned_alias.enabled && !alias_entity_calls && !alias_enemy_calls && !ticks);
    memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;self=saved_self;ResetMissionState();
}
static void TestFullAliasMissingCallback34(void){
    const HfApi* saved=hf;FullAliasSetup(CHAOS_BUGS);mixed_alias_count=0;memset(mixed_alias_actors,0,sizeof mixed_alias_actors);g_mock.spawn_roster_row=MixedAliasConstructor;
    FixtureNormalFactories();
    for(int second=0;second<400;++second)Tick(self,1,NULL);
    CHECK(g_owned_alias.pending[0]>0 && g_owned_alias.pending[1]>0 && !CdAliasKnown(&g_owned_alias,0) && !CdAliasKnown(&g_owned_alias,1));
    CHECK(!g_normal_uncertain[0] && !g_normal_uncertain[1] && CdAliasOutstanding(&g_owned_alias)<=64);
    unsigned requested=mixed_alias_count;for(int second=0;second<200;++second)Tick(self,1,NULL);CHECK(mixed_alias_count==requested);
    CHECK(!g_tracker.total_live);printf("FULL_ALIAS_MISSING actual_tick=1 requested=%u known=0 pending_bots=%u pending_squids=%u no_time_forgiveness=1 observed_ratio=NOT_ESTABLISHED\n",requested,g_owned_alias.pending[0],g_owned_alias.pending[1]);
    ResetMissionState();CHECK(!g_owned_alias.ambiguous && CdAliasOutstanding(&g_owned_alias)==requested && !g_owned_alias.planned_pending[0] && !g_owned_alias.planned_pending[1]);
    g_mock.spawn_roster_row=MockSpawnRosterRow;memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}
static void TestFullAlias34(void){TestFullAliasLifecycle34();TestFullAliasGuards34();TestFullAliasMissingCallback34();for(int native=0;native<3;++native)TestFullAliasMixed34(native);}


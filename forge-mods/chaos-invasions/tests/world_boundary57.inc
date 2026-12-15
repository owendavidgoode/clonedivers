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
    /* Both exact deaths remain witnessed across the ownership handoff.
     * No pending or detached actor is released, even by late callbacks. */
    CdAliasPool* p=&g_owned_alias;
    CHECK(p->identity_count==134 && p->pending[2]==79 && p->death_count==2);
    for(unsigned i=0;i<2;++i){
        uint32_t retired=e.entity-i;
        unsigned at=CdAliasDeathSlot(p,retired);
        CHECK(at<CD_ALIAS_DEATH_SLOTS && p->deaths[at]==retired && p->terminal_family[at]==3);
        CHECK(CdAliasBirth(p,2,retired,99)==-1 && !p->blocked);
        CdAliasDeath(p,retired);
    }
    CdAliasBoundary(p);
    CHECK(p->pending[2]==79 && CdAliasOutstanding(p)==213 && p->death_count==2);
    CHECK(CdAliasBirth(p,1,e.entity,100)==-1 && p->blocked);

    /* A mixed small ledger keeps the order and generations of surviving
     * obligations. Missing or disagreeing evidence must never compact. */
    memset(p,0,sizeof *p);p->enabled=1;
    for(unsigned i=0;i<5;++i){
        CHECK(CdAliasReserveD12(p,2,560,420));
        CHECK(CdAliasBirth(p,2,77u+(i<<22),i+1)==1);
    }
    CdAliasDeath(p,77u);CdAliasDeath(p,77u+(2u<<22));CdAliasDeath(p,77u+(3u<<22));
    p->terminal_family[CdAliasDeathSlot(p,77u+(2u<<22))]=1;
    p->deaths[CdAliasDeathSlot(p,77u+(3u<<22))]=0;
    CHECK(CdAliasReserveD12(p,2,560,420));
    CdAliasBoundary(p);
    CHECK(p->identity_count==4 && CdAliasOutstanding(p)==3 && p->pending[2]==1);
    for(unsigned i=0;i<4;++i){
        const CdAliasIdentity* id=&p->identities[i];
        CHECK(id->entity==77u+((i+1)<<22) && id->update==i+2);
        CHECK((i==0 || i==3) ? id->status==1 && id->detached : id->status==2);
    }
    CdAliasDeath(p,77u+(4u<<22));
    CHECK(p->stale_kills==1 && CdAliasOutstanding(p)==3);
    CHECK(CdAliasBirth(p,2,77u+(5u<<22),6)==1 && CdAliasOutstanding(p)==3);
    memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;role=HF_SESSION_SOLO;ResetMissionState();
}

static uint8_t* g_test_destroy_gens;
static uintptr_t g_test_destroy_dbase;
static unsigned g_test_destroy_mode;
static unsigned g_test_destroy_orig_calls;
static void MockOwnedAliasDestroyOrig(void* world, void* record, uint8_t forced)
{
    (void)world; (void)forced;
    ++g_test_destroy_orig_calls;
    if (!record || !g_test_destroy_gens || !g_test_destroy_dbase) return;
    uintptr_t rec_ptr = (uintptr_t)record;
    size_t rel = rec_ptr - g_test_destroy_dbase;
    uintptr_t desc = g_test_destroy_dbase + (rel - (rel % CD_EM_RECORD_STRIDE));
    uint32_t eid = 0u;
    memcpy(&eid, (const void*)(desc + 8u), 4);
    uint32_t idx = eid & 0x3FFFFFu;
    uint32_t inv = 0xFFFFFFFFu;
    switch (g_test_destroy_mode) {
        case 0: /* normal engine destruction: clear descriptor EID + increment generation */
            memcpy((void*)(desc + 8u), &inv, 4);
            ++g_test_destroy_gens[idx];
            break;
        case 1: /* refused forced==0 ownership check: no-op */
            break;
        case 2: /* partial: descriptor cleared, generation unchanged */
            memcpy((void*)(desc + 8u), &inv, 4);
            break;
        case 3: /* partial: generation incremented, descriptor EID unchanged */
            ++g_test_destroy_gens[idx];
            break;
        case 4: /* mid-call mission epoch advance */
            memcpy((void*)(desc + 8u), &inv, 4);
            ++g_test_destroy_gens[idx];
            ++g_mission_epoch;
            break;
        case 5: /* mid-call co-op latch */
            memcpy((void*)(desc + 8u), &inv, 4);
            ++g_test_destroy_gens[idx];
            g_coop_seen_in_mission = 1;
            break;
    }
}

static void TestOwnedAliasSameMissionDestroyRetire(void)
{
    const HfApi* saved = hf;
    uint8_t saved_exe_em[8];
    memcpy(saved_exe_em, g_arena_exe + CHAOS_EXE_ENTITIES_RVA, 8);

    FullAliasSetup(CHAOS_BOTS);
    role = HF_SESSION_SOLO;
    game_state = HF_STATE_MISSION;
    g_coop_seen_in_mission = 0;
    InterlockedExchange(&g_game_thread_id, (LONG)GetCurrentThreadId());

    uint8_t manager[0x100] = {0}, generations[2048] = {0};
    uintptr_t manager_ptr = (uintptr_t)manager, gens_ptr = (uintptr_t)generations;
    uint32_t ent_size = 2048u;
    memcpy(g_arena_exe + CHAOS_EXE_ENTITIES_RVA, &manager_ptr, 8);
    memcpy(manager + 0x80u, &ent_size, 4);
    memcpy(manager + 0x88u, &gens_ptr, 8);
    g_test_destroy_gens = generations;
    g_test_destroy_dbase = (uintptr_t)g_emgr_mem + UK_EM_DESCRIPTORS_OFF;
    g_test_destroy_orig_calls = 0u;

    /* 1) Positive control (rem == 0, descriptor pointer) + Negative controls (refused, partial, off-thread, mid-call epoch/co-op) */
    uint32_t bug_eid = (3u << 22) | 501u;
    generations[501u] = 3u;
    uint8_t* row501 = g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 501u * UK_EM_DESCRIPTOR_STRIDE;
    memset(row501, 0, UK_EM_DESCRIPTOR_STRIDE);
    memcpy(row501 + 0u, &g_owned_alias.resources[2], 8); /* owned_bugs_0 */
    memcpy(row501 + 8u, &bug_eid, 4);
    row501[0x14u] = 1u;
    CHECK(CdAliasReserveD12(&g_owned_alias, CHAOS_BUGS, 560, 420));
    CHECK(CdAliasBirth(&g_owned_alias, CHAOS_BUGS, bug_eid, 11u) == 1);
    CHECK(CdAliasKnown(&g_owned_alias, CHAOS_BUGS) == 1u);

    /* Refused DestroyEntity (forced == 0 ownership refusal -> no generation/descriptor mutation) MUST NOT retire */
    g_test_destroy_mode = 1u;
    ChaosHandleOwnedAliasDestroy(MockOwnedAliasDestroyOrig, g_emgr_mem, row501, 0u);
    CHECK(g_test_destroy_orig_calls == 1u && CdAliasKnown(&g_owned_alias, CHAOS_BUGS) == 1u && !CdAliasDeathSeen(&g_owned_alias, bug_eid));

    /* Partial mutation (descriptor cleared without generation advance) MUST NOT retire */
    g_test_destroy_mode = 2u;
    ChaosHandleOwnedAliasDestroy(MockOwnedAliasDestroyOrig, g_emgr_mem, row501, 0u);
    CHECK(CdAliasKnown(&g_owned_alias, CHAOS_BUGS) == 1u && !CdAliasDeathSeen(&g_owned_alias, bug_eid));
    memcpy(row501 + 8u, &bug_eid, 4);

    /* Partial mutation (generation advanced without descriptor clear) MUST NOT retire */
    g_test_destroy_mode = 3u;
    ChaosHandleOwnedAliasDestroy(MockOwnedAliasDestroyOrig, g_emgr_mem, row501, 0u);
    CHECK(CdAliasKnown(&g_owned_alias, CHAOS_BUGS) == 1u && !CdAliasDeathSeen(&g_owned_alias, bug_eid));
    generations[501u] = 3u;

    /* Unaligned pointer (rem == 4) MUST NOT retire */
    g_test_destroy_mode = 1u;
    ChaosHandleOwnedAliasDestroy(MockOwnedAliasDestroyOrig, g_emgr_mem, row501 + 4u, 0u);
    CHECK(CdAliasKnown(&g_owned_alias, CHAOS_BUGS) == 1u);

    /* Non-alias resource colliding on same EID MUST NOT retire */
    uint64_t vanilla_bug = kCdAliasSpecs[2].base;
    memcpy(row501 + 0u, &vanilla_bug, 8);
    g_test_destroy_mode = 0u;
    ChaosHandleOwnedAliasDestroy(MockOwnedAliasDestroyOrig, g_emgr_mem, row501, 0u);
    CHECK(CdAliasKnown(&g_owned_alias, CHAOS_BUGS) == 1u && !CdAliasDeathSeen(&g_owned_alias, bug_eid));
    memcpy(row501 + 0u, &g_owned_alias.resources[2], 8);
    memcpy(row501 + 8u, &bug_eid, 4);
    generations[501u] = 3u;

    /* Off-game-thread DestroyEntity call MUST NOT touch g_owned_alias */
    LONG real_gt = InterlockedExchange(&g_game_thread_id, (LONG)(GetCurrentThreadId() ^ 0x55AAu));
    ChaosHandleOwnedAliasDestroy(MockOwnedAliasDestroyOrig, g_emgr_mem, row501, 0u);
    InterlockedExchange(&g_game_thread_id, real_gt);
    CHECK(CdAliasKnown(&g_owned_alias, CHAOS_BUGS) == 1u && !CdAliasDeathSeen(&g_owned_alias, bug_eid));
    memcpy(row501 + 8u, &bug_eid, 4);
    generations[501u] = 3u;

    /* Mid-call epoch advance MUST NOT retire */
    uint32_t saved_ep = g_mission_epoch;
    g_test_destroy_mode = 4u;
    ChaosHandleOwnedAliasDestroy(MockOwnedAliasDestroyOrig, g_emgr_mem, row501, 0u);
    g_mission_epoch = saved_ep;
    CHECK(CdAliasKnown(&g_owned_alias, CHAOS_BUGS) == 1u && !CdAliasDeathSeen(&g_owned_alias, bug_eid));
    memcpy(row501 + 8u, &bug_eid, 4);
    generations[501u] = 3u;

    /* Mid-call co-op latch MUST NOT retire */
    g_test_destroy_mode = 5u;
    ChaosHandleOwnedAliasDestroy(MockOwnedAliasDestroyOrig, g_emgr_mem, row501, 0u);
    g_coop_seen_in_mission = 0;
    CHECK(CdAliasKnown(&g_owned_alias, CHAOS_BUGS) == 1u && !CdAliasDeathSeen(&g_owned_alias, bug_eid));
    memcpy(row501 + 8u, &bug_eid, 4);
    generations[501u] = 3u;

    /* Authoritative same-mission DestroyEntity (rem == 0) -> retires immediately and records permanent tombstone! */
    g_test_destroy_mode = 0u;
    ChaosHandleOwnedAliasDestroy(MockOwnedAliasDestroyOrig, g_emgr_mem, row501, 0u);
    CHECK(CdAliasKnown(&g_owned_alias, CHAOS_BUGS) == 0u && CdAliasDeathSeen(&g_owned_alias, bug_eid));
    CHECK(g_owned_alias_destroy_retired == 1u);
    CHECK(CdAliasBirth(&g_owned_alias, CHAOS_BUGS, bug_eid, 12u) == -1 && !g_owned_alias.blocked);

    /* 2) Positive control (rem == 8, network-object pointer row + 8) */
    uint32_t bot_eid = (5u << 22) | 502u;
    generations[502u] = 5u;
    uint8_t* row502 = g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 502u * UK_EM_DESCRIPTOR_STRIDE;
    memset(row502, 0, UK_EM_DESCRIPTOR_STRIDE);
    memcpy(row502 + 0u, &g_owned_alias.resources[0], 8); /* owned_bots_0 */
    memcpy(row502 + 8u, &bot_eid, 4);
    row502[0x14u] = 1u;
    CHECK(CdAliasReserveD12(&g_owned_alias, CHAOS_BOTS, 560, 420));
    CHECK(CdAliasBirth(&g_owned_alias, CHAOS_BOTS, bot_eid, 13u) == 1);
    CHECK(CdAliasKnown(&g_owned_alias, CHAOS_BOTS) == 1u);
    ChaosHandleOwnedAliasDestroy(MockOwnedAliasDestroyOrig, g_emgr_mem, row502 + CD_EM_NET_ENTITY_FIELD, 0u);
    CHECK(CdAliasKnown(&g_owned_alias, CHAOS_BOTS) == 0u && CdAliasDeathSeen(&g_owned_alias, bot_eid));
    CHECK(g_owned_alias_destroy_retired == 2u);

    /* 3) Already retired via HF_ON_KILL before corpse DestroyEntity 20s later -> no double retirement */
    uint32_t sqd_eid = (2u << 22) | 503u;
    generations[503u] = 2u;
    uint8_t* row503 = g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 503u * UK_EM_DESCRIPTOR_STRIDE;
    memset(row503, 0, UK_EM_DESCRIPTOR_STRIDE);
    memcpy(row503 + 0u, &g_owned_alias.resources[1], 8); /* owned_squids_0 */
    memcpy(row503 + 8u, &sqd_eid, 4);
    CHECK(CdAliasReserveD12(&g_owned_alias, CHAOS_SQUIDS, 560, 420));
    CHECK(CdAliasBirth(&g_owned_alias, CHAOS_SQUIDS, sqd_eid, 14u) == 1);
    unsigned deaths_before = g_owned_alias.death_count;
    HfKillEvent kev = {0}; kev.info.size = sizeof kev; kev.info.kind = HF_ON_KILL; kev.victim = sqd_eid;
    OnOwnedAliasKill(self, (const HfEventInfo*)&kev, NULL);
    CHECK(CdAliasKnown(&g_owned_alias, CHAOS_SQUIDS) == 0u && g_owned_alias.death_count == deaths_before + 1u);
    ChaosHandleOwnedAliasDestroy(MockOwnedAliasDestroyOrig, g_emgr_mem, row503, 0u);
    CHECK(g_owned_alias.death_count == deaths_before + 1u && g_owned_alias_destroy_retired == 2u);

    /* 4) HARD INVARIANT: Prior-mission detached==1 reservation MUST NEVER be retired by a later world's DestroyEntity */
    uint32_t prior_eid = (7u << 22) | 504u;
    generations[504u] = 7u;
    uint8_t* row504 = g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 504u * UK_EM_DESCRIPTOR_STRIDE;
    memset(row504, 0, UK_EM_DESCRIPTOR_STRIDE);
    memcpy(row504 + 0u, &g_owned_alias.resources[2], 8);
    memcpy(row504 + 8u, &prior_eid, 4);
    CHECK(CdAliasReserveD12(&g_owned_alias, CHAOS_BUGS, 560, 420));
    CHECK(CdAliasBirth(&g_owned_alias, CHAOS_BUGS, prior_eid, 15u) == 1);
    CHECK(CdAliasKnown(&g_owned_alias, CHAOS_BUGS) == 1u);
    CdAliasBoundary(&g_owned_alias); /* crosses mission boundary -> detached = 1 */
    ChaosHandleOwnedAliasDestroy(MockOwnedAliasDestroyOrig, g_emgr_mem, row504, 0u);
    CHECK(CdAliasKnown(&g_owned_alias, CHAOS_BUGS) == 1u && !CdAliasDeathSeen(&g_owned_alias, prior_eid));
    CHECK(g_owned_alias_destroy_retired == 2u);

    g_test_destroy_gens = NULL;
    g_test_destroy_dbase = 0u;
    memcpy(g_arena_exe + CHAOS_EXE_ENTITIES_RVA, saved_exe_em, 8);
    memset(&g_owned_alias, 0, sizeof g_owned_alias);
    hf = saved;
    role = HF_SESSION_SOLO;
    ResetMissionState();
}

/* Exercise real callbacks and ownership transitions, with local SDK mocks only. */
static void TestGroundHandoff54(void)
{
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 11u);
    role = HF_SESSION_HOST;
    game_state = HF_STATE_MISSION;
    ResetMockCountersAndModState();
    config = ChaosDefaults();
    config.enabled=1;
    g_native_faction=CHAOS_BUGS;
    uint64_t peers[4]={1001,2002,0,0};
    SetMockLobbyPeers(2u,peers);
    uintptr_t game=(uintptr_t)g_arena_game;
    clock_state.age=40;
    ReconcilePeers(game);
    CHECK(g_peer_sync[0].active && !g_peer_sync[0].hello_seen);
    HfMessageEvent ev={0};
    ev.info.size=sizeof ev;
    ev.info.kind=HF_ON_MESSAGE;
    ev.from=2002;
    ChaosPeerMsg packet={CHAOS_SYNC_MAGIC,CHAOS_SYNC_VERSION,CHAOS_MSG_PEER_STATUS,
                         7u,1u,{0},g_mission_epoch-1};
    ev.bytes=sizeof packet;
    memcpy(ev.data,&packet,sizeof packet);
    OnMessage(self,(const HfEventInfo*)&ev,NULL);
    clock_state.age+=11.0;
    CHECK(!PeersReadyForFaction(game,CHAOS_BOTS) && !g_peer_sync[0].resident_mask);
    packet.epoch=g_mission_epoch;
    memcpy(ev.data,&packet,sizeof packet);
    OnMessage(self,(const HfEventInfo*)&ev,NULL);
    CHECK(PeersReadyForFaction(game,CHAOS_BOTS));
    float anchor[3]={120,120,8}, remote[3]={245,120,8};
    ChaosActiveDropZone* a=ChaosOpenDropZone(CHAOS_BOTS,710,1,anchor,anchor);
    ChaosActiveDropZone* b=ChaosOpenDropZone(CHAOS_BOTS,711,1,remote,anchor);
    CHECK(a && b);
    ChaosTrackerReserveWave(&g_tracker,CHAOS_BOTS,2);
    g_pending.active=g_pending.is_transport=1;
    g_pending.faction=CHAOS_BOTS;g_pending.squad_size=2;
    g_pending.drop_zone_ids[0]=a->id;g_pending.drop_zone_ids[1]=b->id;
    unsigned head=g_journal.count;
    CHECK(!ChaosPassengerEstimate(CHAOS_BOTS,941) && g_delivery_stats.carrier_ambiguous==1);
    CHECK(g_journal.rows[head].tag=='A' && g_journal.rows[head].a==a->id && g_journal.rows[head].b==b->id);
    FixtureTransform(941,remote);
    CHECK(ChaosPassengerEstimate(CHAOS_BOTS,941)==b);
    CHECK(g_journal.rows[head+1].tag=='C' && g_journal.rows[head+1].a==b->id && g_journal.rows[head+1].c);
    float wrong[3]={700,700,7};
    FixtureTransform(941,wrong);
    CHECK(!ChaosPassengerEstimate(CHAOS_BOTS,941) && g_delivery_stats.carrier_rejected);
    CHECK(g_journal.rows[head+2].tag=='X' && g_journal.rows[head+2].b==2u);
    g_mock_dead_entities[g_mock_dead_count++]=710;
    ServiceChaosDropZones(game,0);
    CHECK(g_pending.active && g_tracker.reserved[CHAOS_BOTS]==1);
    g_mock_dead_entities[g_mock_dead_count++]=711;
    ServiceChaosDropZones(game,0);
    ServiceChaosDropZones(game,0);
    CHECK(!g_pending.active && !g_tracker.reserved[CHAOS_BOTS] && g_delivery_stats.seats_cancelled==2);
    g_mock_dead_count=0;
    ChaosSpawnJob queued={0};
    queued.delivery_kind=CHAOS_DELIVERY_OUTPOST;
    queued.faction=CHAOS_BOTS;queued.outpost_eid=2500;
    memcpy(queued.pos,anchor,sizeof anchor);
    FixtureTransform(queued.outpost_eid,anchor);
    ChaosStampPassenger(&queued);
    CHECK(ChaosJobHasPhysicalSource(game,&queued));
    /* .62 regression. Reproduce the 28+21 lost passenger ends in the retained
     * two-mission sample. Close only the expiring breach and never double-end
     * a surviving factory order. No queue or population budget changes. */
    {
        static const unsigned ids[] = {28,29,30,31,46,47,51,52,68,73};
        static const unsigned sizes[] = {2,3,6,8,2,7,7,5,2,7};
        const unsigned start_cancelled=g_delivery_stats.queue_cancelled;
        const unsigned start_issued=g_delivery_stats.direct_issued;
        const unsigned start_calls=g_req_entity_spawn_calls;
        CHECK(!g_spawn_queue.count);
        for (unsigned k=0;k<10;++k) {
            unsigned passenger[8]={0};
            ChaosActiveBugBreach* b=&g_bug_breaches[0];
            CHECK(!b->id);
            b->id=ids[k];b->portal=2510+k;b->opened=clock_state.age-14.1;
            b->requested=(int)sizes[k];
            for(unsigned i=0;i<sizes[k];++i){
                if(i==1)CHECK(ChaosSpawnQueuePush(&g_spawn_queue,&queued));
                ChaosSpawnJob bug={0};
                bug.delivery_kind=CHAOS_DELIVERY_BREACH;
                bug.faction=CHAOS_BUGS;bug.breach_id=b->id;
                ChaosStampPassenger(&bug);
                passenger[i]=bug.passenger_id;
                CHECK(ChaosSpawnQueuePush(&g_spawn_queue,&bug));
                ChaosPassengerRecord(&bug,0);
            }
            unsigned prev=g_delivery_stats.queue_cancelled;
            unsigned idx=(g_journal.head+g_journal.count)%CHAOS_JOURNAL_CAP;
            ServiceChaosBugBreaches(game,k==5 || k==9);
            ServiceChaosBugBreaches(game,1);
            CHECK(!b->id && g_spawn_queue.count==1);
            CHECK(g_delivery_stats.queue_cancelled==prev+sizes[k]);
            for(unsigned i=0;i<sizes[k];++i){
                ChaosJournalRow row=g_journal.rows[(idx+i)%CHAOS_JOURNAL_CAP];
                CHECK(row.tag=='D' && row.epoch==g_mission_epoch && row.entity==passenger[i]);
                CHECK(row.a==END_BREACH && row.b==CHAOS_DELIVERY_BREACH && row.c==ids[k]);
            }
            ChaosSpawnJob survivor={0};
            CHECK(ChaosSpawnQueuePop(&g_spawn_queue,&survivor));
            CHECK(survivor.passenger_id==queued.passenger_id && survivor.outpost_eid==queued.outpost_eid);
        }
        CHECK(g_delivery_stats.queue_cancelled==start_cancelled+49);
        CHECK(g_delivery_stats.direct_issued==start_issued && g_req_entity_spawn_calls==start_calls);
        printf("BREACH62 28+21 closes, repeat and mixed queue PASS\n");
    }
    CHECK(ChaosSpawnQueuePush(&g_spawn_queue,&queued));
    unsigned cancelled_before=g_delivery_stats.queue_cancelled;
    unsigned admission=(g_journal.head+g_journal.count)%CHAOS_JOURNAL_CAP;
    ChaosPassengerRecord(&queued,0);
    CHECK(g_journal.rows[admission].tag=='V' && g_journal.rows[admission].entity==queued.passenger_id &&
          g_journal.rows[admission].c==queued.outpost_eid);
    g_bug_breaches[0].id=19;g_bug_breaches[0].portal=2510;
    unsigned old_epoch=g_mission_epoch, removed=g_remove_entity_calls;
    role=HF_SESSION_JOINER;
    HandleHostMigration(1,0);
    CHECK(!g_spawn_queue.count && !g_bug_breaches[0].id && removed==g_remove_entity_calls);
    CHECK(g_delivery_stats.queue_cancelled==cancelled_before+1);
    ChaosJournalRow cleared=g_journal.rows[(admission+1)%CHAOS_JOURNAL_CAP];
    CHECK(cleared.tag=='W' && cleared.epoch==old_epoch && cleared.a==END_HANDOFF && cleared.b==1);
    ChaosCancelQueuedPassengers(END_DISABLED);
    CHECK(g_delivery_stats.queue_cancelled==cancelled_before+1);
    CHECK(g_mission_epoch!=old_epoch && !ChaosJobHasPhysicalSource(game,&queued));
    CHECK(!g_em_snap.valid && !g_d12_observation_cache.valid && !g_peer_sync[0].active);
    uint32_t demoted=g_mission_epoch;
    HandleHostMigration(0,0);
    CHECK(g_mission_epoch==demoted);
    ChaosSharedState state_row={0};
    state_row.magic=CHAOS_SYNC_MAGIC;state_row.version=CHAOS_SYNC_VERSION;
    state_row.epoch=demoted+3;state_row.host_peer=1001;
    state_row.landed=1;state_row.cooldown_rem_ms=13000;
    ApplySharedState(&state_row);
    CHECK(g_mission_epoch==state_row.epoch && g_shared_applied);
    double first_deadline=clock_state.next;
    clock_state.age+=4.0;
    ApplySharedState(&state_row);
    CHECK(clock_state.next==first_deadline);
    role=HF_SESSION_HOST;
    HandleHostMigration(0,1);
    CHECK(!ChaosJobHasPhysicalSource(game,&queued) && !g_owned_alias.ambiguous);
    OnMessage(self,(const HfEventInfo*)&ev,NULL);
    CHECK(!PeersReadyForFaction(game,CHAOS_BOTS));
    packet.epoch=g_mission_epoch;
    memcpy(ev.data,&packet,sizeof packet);
    OnMessage(self,(const HfEventInfo*)&ev,NULL);
    CHECK(PeersReadyForFaction(game,CHAOS_BOTS));
    ChaosStampPassenger(&queued);
    CHECK(ChaosJobHasPhysicalSource(game,&queued));
    role=HF_SESSION_JOINER;
    HandleHostMigration(1,0);
    CHECK(!ChaosJobHasPhysicalSource(game,&queued));
    role=HF_SESSION_HOST;
    HandleHostMigration(0,1);
    CHECK(!g_spawn_queue.count && !g_tracker.reserved[CHAOS_BOTS] && g_normal_migration_block);
    ResetMissionState();
    CHECK(!g_normal_migration_block && !g_owned_alias.ambiguous);
    printf("PASS stale residency, overlapping losses, duplicate share, two handoffs and reset\n");
}

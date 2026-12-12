/* No interception requirement. A warning is only a visual lease, never a native call. */
{
    uintptr_t gb=(uintptr_t)g_arena_game;
    hf=&api;
    api.send=MockSend;
    state=game_state=HF_STATE_MISSION;g_mission_epoch=81;
    role=HF_SESSION_HOST;g_air_notice_screen=1;
    uint64_t roster[4]={1001,2002,3003,0};
    SetMockLobbyPeers(2,roster);
    g_air_runs.eagle_pkg_resident=1;
    g_air_runs.sortie_ring_count=0;
    float pos[3]={448,-336.2f,62.7f},dir[2]={0,1};
    float ground[3]={448,-336.2f,62.7f},person[1][3]={{443,-400,67}};
    g_force_anchor_missing=1;
    CHECK(!AirVisualGround(gb,ground,person,1,36));
    g_force_anchor_missing=0;
    CHECK(!AirVisualGround(gb,ground,person,1,90));
    CHECK(AirVisualGround(gb,ground,person,1,36));
    CHECK(fabsf(ground[2]-64.7f)<0.001f);
    unsigned calls=g_req_entity_spawn_calls,manual=g_mock_beacon_calls;
    for(int i=1;i<=5;i++){
        CHECK(ChaosDispatchLuaAirSortie(i,pos,dir,NULL,NULL,NULL));
        CHECK(AirVisualStart(gb,g_air_sortie_seq));
        CHECK(!AirVisualPeersReady(gb,g_air_sortie_seq));
        CHECK(g_mock_last_send_to==HF_TO_ALL && g_mock_last_send_bytes==sizeof(AirVisualPacket));
        AirVisualPacket packet;
        memcpy(&packet,g_mock_last_send_buf,sizeof packet);
        CHECK(AirVisualValid(&packet) && packet.cmd.kind==i && packet.cmd.seq==g_air_sortie_seq);
        CHECK(packet.cmd.pm[0]==pos[0] && packet.cmd.pm[1]==pos[1]);
        CHECK(fabsf(packet.cmd.pm[2]-pos[2]-(i==3?34:36))<0.002f);
    }
    CHECK(calls==g_req_entity_spawn_calls && manual==g_mock_beacon_calls && g_mock_installed_beacon_detour==NULL);
    unsigned seq=g_air_sortie_seq;
    AirVisualPacket begin;
    memcpy(&begin,g_mock_last_send_buf,sizeof begin);
    AirVisualPacket v=begin;
    HfMessageEvent e={0};e.info.size=sizeof e;e.bytes=sizeof v;e.from=2002;
    v.op=AIR_VIS_READY;
#define TEST_VIS_RX() (memcpy(e.data,&v,sizeof v),AirVisualReceive(&e))
    v.epoch--;CHECK(TEST_VIS_RX() && !AirVisualPeersReady(gb,seq));v.epoch++;
    v.sequence--;CHECK(TEST_VIS_RX() && !AirVisualPeersReady(gb,seq));v.sequence++;
    e.from=3003;CHECK(TEST_VIS_RX() && !AirVisualPeersReady(gb,seq));
    e.from=2002;CHECK(TEST_VIS_RX() && AirVisualPeersReady(gb,seq));
    SetMockLobbyPeers(3,roster);CHECK(!AirVisualPeersReady(gb,seq));
    SetMockLobbyPeers(2,roster);
    g_air_visual.peers[0].seen=GetTickCount64()-551;CHECK(!AirVisualPeersReady(gb,seq));
    CHECK(TEST_VIS_RX() && AirVisualPeersReady(gb,seq));
    v.op=AIR_VIS_LOST;CHECK(TEST_VIS_RX() && !AirVisualPeersReady(gb,seq));
    v.op=AIR_VIS_READY;CHECK(TEST_VIS_RX() && !AirVisualPeersReady(gb,seq));
    CHECK(!ChaosCheckAirMarker(seq,1) && !ChaosCheckAirMarker(seq,0));
    AirVisualReset();role=HF_SESSION_JOINER;
    g_air_notice_state_host=1001;g_air_notice_state_epoch=81;
    CHECK(ChaosAirNoticeHostPeer(hf,self)==1001);
    v=begin;CHECK(TEST_VIS_RX() && !g_air_visual.active);
    e.from=1001;v.cmd.pm[2]=NAN;CHECK(TEST_VIS_RX() && !g_air_visual.active);
    v=begin;v.cmd.kind=77;CHECK(TEST_VIS_RX() && !g_air_visual.active);
    v=begin;v.cmd.dur_s=99;CHECK(TEST_VIS_RX() && !g_air_visual.active);
    v=begin;CHECK(TEST_VIS_RX() && g_air_visual.active==seq);
    CHECK(g_air_visual.local>seq && g_air_runs.sortie_ring_count==1);
    uint32_t local=g_air_visual.local;
    CHECK(TEST_VIS_RX() && g_air_visual.local==local);
    AirVisualClientTick();CHECK(g_air_visual.ready && g_mock_last_send_to==HF_TO_HOST);
    AirVisualPacket ack;
    memcpy(&ack,g_mock_last_send_buf,sizeof ack);CHECK(ack.op==AIR_VIS_READY && ack.sequence==seq);
    v.op=AIR_VIS_STOP;v.sequence--;CHECK(TEST_VIS_RX() && g_air_visual.active==seq);
    v.sequence++;CHECK(TEST_VIS_RX() && !g_air_visual.active && g_air_runs.sortie_ring_count==1);
    CHECK(g_air_runs.sortie_ring[0].seq==local && g_air_runs.sortie_ring[0].kind==CHAOS_SORTIE_NONE);
    v=begin;CHECK(TEST_VIS_RX() && !g_air_visual.active);
    ++v.sequence;v.cmd.seq=v.sequence;CHECK(TEST_VIS_RX() && g_air_visual.active);
    v.op=AIR_VIS_DONE;CHECK(TEST_VIS_RX() && !g_air_visual.active && g_air_runs.sortie_ring_count==2);
    ++v.sequence;v.cmd.seq=v.sequence;v.op=AIR_VIS_BEGIN;CHECK(TEST_VIS_RX() && g_air_visual.active);
    g_mission_epoch++;AirVisualClientTick();CHECK(!g_air_visual.active);
    CHECK(g_air_runs.sortie_ring_count==3 && g_air_runs.sortie_ring[1].kind!=CHAOS_SORTIE_NONE &&
          g_air_runs.sortie_ring[2].kind==CHAOS_SORTIE_NONE);
    CHECK(!ChaosCancelLocalVisual(0) && !ChaosCancelLocalVisual(UINT32_MAX));
    CHECK(calls==g_req_entity_spawn_calls && manual==g_mock_beacon_calls && !beacon_spawn_logs);
    role=HF_SESSION_SOLO;SetMockLobbyPeers(1,roster);AirVisualReset();
    printf("VISUAL60 five_kinds_no_items host_receiver epoch wrong_peer lost_lease late_join malformed duplicate stop reset PASS\n");
#undef TEST_VIS_RX
}

#include "hellforge_mod.h"
#include <windows.h>
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include "../src/air_notifications.h"
#include <stdlib.h>
static unsigned checks;
#define assert(x) do { ++checks; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static HfScreen registered;
static int shows, texts, backplates, measurements;
static float measure=360.0f;
static float CaptionWidth(const char* utf8, float size, uint32_t face)
{
    ++measurements;
    assert(utf8 && *utf8 && size==20.0f && face==HF_FACE_BODY);
    return measure;
}
static void Backplate(float x0, float y0, float x1, float y1,
                      HfColour fill, HfColour edge, float thickness)
{
    /* Both rows stay centered. A dark surround must precede each label,
     * cover its measured width, and never reach the neighboring line. */
    float center=190.0f+30.0f*backplates;
    assert(texts==backplates && x0+x1==1920.0f && x1-x0>=measure+16.0f);
    assert(y0>=center-14.5f && y1<=center+14.5f && y1-y0>=26.0f);
    assert((fill>>24)>=240 && (fill&255u)<32 && ((fill>>8)&255u)<32 &&
           ((fill>>16)&255u)<32 && !edge && !thickness);
    ++backplates;
}
static char rendered[2][128];
static uint32_t role = HF_SESSION_HOST, state = HF_STATE_MISSION;
static HfLocalUser local_user;
static HfLocalUser* local_user_ptr = &local_user;
static ChaosAirNoticePacket sent;
static unsigned sends, successes, refuse;
static void Session(HfMod* mod, HfSession* s) { (void)mod; s->role = role; }
static uint32_t State(HfMod* mod) { (void)mod; return state; }
static int Read(uintptr_t at, void* out, size_t n) { memcpy(out, (void*)at, n); return 0; }
static uintptr_t Global(HfMod* mod, const char* name) { (void)mod; return strcmp(name, "LocalUser") ? 0 : (uintptr_t)&local_user_ptr; }
static int Send(HfMod* mod, uint64_t to, const void* p, uint32_t n) {
    (void)mod; assert(to == HF_TO_ALL && n == sizeof sent); ++sends;
    if (refuse) { --refuse; return 1; }
    memcpy(&sent, p, n); ++successes; return 0;
}
static int Add(HfMod* mod, const HfScreen* screen) { (void)mod; registered = *screen; return 5; }
static void Show(HfMod* mod, int id, int open) { (void)mod; assert(id == 5 && open == 1); ++shows; }
static float Text(float x, float y, const char* text, float size, uint32_t face, uint32_t align, HfColour colour)
{
    (void)x; (void)y; (void)size; (void)face; (void)align; (void)colour;
    assert(texts < 2); snprintf(rendered[texts++], 128, "%s", text); return 1;
}
int main(void)
{
    unsigned seen = 0u, heavy = 0u;
    for (unsigned run = 0; run < 16u; ++run) {
        int profile = ChaosAirProfileForRun(run);
        seen |= 1u << profile;
        if (profile == 6) ++heavy;
    }
    assert(seen == 255u && heavy == 1u);
    HfApi api = {0}; api.size = sizeof api; api.version = 16;
    ChaosAirNoticeInit(&api, NULL); assert(g_air_notice_screen == 0);
    api.version = 17; api.add_screen = Add; api.screen_show = Show;
    ChaosAirNoticeInit(&api, NULL);
    assert(g_air_notice_screen == 5 && registered.flags == 0 && registered.key == 0);
    ChaosAirNotice(&api, NULL, 0, ChaosAirProfileName(6));
    ChaosAirNotice(&api, NULL, 1, "Orbital barrage");
    HfDraw d = {0}; d.size = sizeof d; d.width = 1920; d.text = Text;
    d.rect=Backplate;
    d.text_width=CaptionWidth;
    HfInput input = {0};
    assert(registered.draw(NULL, &d, &input, 0.016f) == 1);
    assert(shows == 1 && texts == 2); /* Persistent, silent HUD */
    assert(measurements==2 && backplates==2);
    assert(strcmp(rendered[0], "STRATAGEM INBOUND: Eagle 500kg Bomb") == 0);
    assert(strcmp(rendered[1], "ENEMY STRATAGEM INBOUND: Orbital barrage") == 0);
    for (int i=0;i<5;++i) {
        HfDraw partial=d;
        texts=measurements=backplates=0;
        if (i==0) partial.size=offsetof(HfDraw,text_width);
        if (i==1) partial.rect=NULL;
        if (i==2) partial.text_width=NULL;
        if (i==3) measure=0.0f;
        if (i==4) measure=2000.0f;
        assert(registered.draw(NULL,&partial,&input,.016f) && texts==2 && !backplates);
        assert(measurements==(i<3?0:2));
    }
    measure=360.0f;
    texts=measurements=backplates=0;
    ChaosAirNoticeClear();
    assert(registered.draw(NULL, &d, &input, 0.016f) == 1 && texts == 0);
    assert(!backplates && !measurements);
    api.session = Session; api.game_state = State; api.read = Read; api.global = Global; api.send = Send;
    ChaosAirNoticeReplicated(&api, NULL, 1, "Orbital barrage", 77u);
    assert(sends == 1 && sent.magic == 0x43414E31u && sent.kind == 9u && sent.enemy == 1u && sent.epoch == 77u);
    HfMessageEvent event = {0}; event.bytes = sizeof sent; event.from = 123u; memcpy(event.data, &sent, sizeof sent);
    role = HF_SESSION_JOINER; local_user.host_peer = 123u;
    ChaosAirNoticeClear();
    uint32_t local_epoch = 999u;
    assert(ChaosAirNoticeAdoptHostEpoch(&api, NULL, 123u, 77u, &local_epoch) && local_epoch == 77u);
    assert(ChaosAirNoticeReceive(&api, NULL, &event, 77u) == 1 && g_air_notice_recv_sequence == 1u);
    assert(!strcmp(g_air_notice_text[1], "ENEMY STRATAGEM INBOUND: Orbital barrage"));
    int show_before = shows;
    assert(shows==1);
    g_air_notice_until[1]=0; /* rejected packets cannot refresh the caption */
    assert(ChaosAirNoticeReceive(&api, NULL, &event, 77u) == 1 && shows == show_before && !g_air_notice_until[1]); /* duplicate */
    event.from = 999u; sent.sequence = 2u; memcpy(event.data, &sent, sizeof sent);
    assert(ChaosAirNoticeReceive(&api, NULL, &event, 77u) == 1 && shows == show_before && !g_air_notice_until[1]); /* forged sender */
    event.from = 123u;
    assert(ChaosAirNoticeReceive(&api, NULL, &event, 78u) == 1 && shows == show_before && !g_air_notice_until[1]); /* stale mission */
    sent.ttl_ms = 2501u; memcpy(event.data, &sent, sizeof sent);
    assert(ChaosAirNoticeReceive(&api, NULL, &event, 77u) == 1 && shows == show_before && !g_air_notice_until[1]);
    sent.ttl_ms = 2500u; sent.kind = 255u; memcpy(event.data, &sent, sizeof sent);
    assert(ChaosAirNoticeReceive(&api, NULL, &event, 77u) == 1 && shows == show_before && !g_air_notice_until[1]);
    sent.kind = 0u; sent.sequence = 1u; sent.epoch = 2u; local_user.host_peer = event.from = 456u;
    local_epoch = 1000u; /* Divergent local migration counter exceeds the new host's epoch. */
    assert(!ChaosAirNoticeAdoptHostEpoch(&api, NULL, 123u, 78u, &local_epoch) && local_epoch == 1000u);
    assert(ChaosAirNoticeAdoptHostEpoch(&api, NULL, 456u, 2u, &local_epoch) && local_epoch == 2u);
    assert(!ChaosAirNoticeAdoptHostEpoch(&api, NULL, 456u, 1u, &local_epoch) && local_epoch == 2u);
    memcpy(event.data, &sent, sizeof sent);
    assert(ChaosAirNoticeReceive(&api, NULL, &event, local_epoch) == 1 && shows == show_before && g_air_notice_recv_host == 456u && g_air_notice_recv_sequence==1u && g_air_notice_until[1]>0);
    role=HF_SESSION_HOST;
    ChaosAirNoticeCancel(&api,NULL,1,1,2);
    assert(sent.kind==10 && sent.sequence==1 && sent.ttl_ms==0);
    role=HF_SESSION_JOINER;
    memcpy(event.data,&sent,sizeof sent);
    assert(ChaosAirNoticeReceive(&api,NULL,&event,2) && g_air_notice_until[1]==0);
    assert(g_air_notice_recv_sequence==1 && g_air_notice_state_epoch==2);
    sent.kind=8; sent.ttl_ms=2500; sent.sequence=2;
    memcpy(event.data,&sent,sizeof sent);
    assert(ChaosAirNoticeReceive(&api,NULL,&event,2) && g_air_notice_until[1]);
    sent.kind=10; sent.ttl_ms=0; sent.sequence=1;
    memcpy(event.data,&sent,sizeof sent);
    assert(ChaosAirNoticeReceive(&api,NULL,&event,2) && g_air_notice_until[1]);
    role = HF_SESSION_HOST; ChaosAirNoticeClear(); sends = 0;
    for (int i = 0; i < 25; ++i) ChaosAirNoticeReplicated(&api, NULL, 0, ChaosAirProfileName(0), 79u);
    assert(sends == 16u);
    role = HF_SESSION_JOINER; ChaosAirNoticeReplicated(&api, NULL, 0, ChaosAirProfileName(0), 79u);
    assert(sends == 16u); /* joiners never forward notices */
    ChaosAirNoticeClear(); assert(g_air_notice_recv_host == 0 && g_air_notice_recv_sequence == 0);
    role=HF_SESSION_SOLO;
    assert(ChaosAirNoticeReplicated(&api,NULL,0,ChaosAirProfileName(0),99));
    uint32_t canceled=g_air_notice_current[0];
    assert(canceled!=0 && ChaosAirNoticeReplicated(&api,NULL,0,"Orbital barrage",99));
    assert(canceled!=g_air_notice_current[0]);
    ChaosAirNoticeCancel(&api,NULL,0,canceled,99);
    assert(g_air_notice_until[0] && sends==16u);
    ChaosAirNoticeCancel(&api,NULL,0,g_air_notice_current[0],99);
    assert(!g_air_notice_until[0]);
    // A refused terminal broadcast must never leave an old HUD entry alive for
    // its full TTL once a later tick has spare capacity.
    role = HF_SESSION_HOST;
    ChaosAirNoticeClear();
    sends = successes = 0;
    assert(ChaosAirNoticeReplicated(&api, NULL, 1, "Fighter strafing run", 80u));
    unsigned original = g_air_notice_current[1];
    refuse = 1;
    ChaosAirNoticeCancel(&api, NULL, 1u, original, 80u);
    assert(!g_air_notice_until[1] && sends == 2u && successes == 1u);
    assert(ChaosAirTerminalPending());
    ULONGLONG retry = g_air_end[AIR_END_NOTICE].next;
    ChaosAirTerminalTick(&api, NULL, 80u, retry - 1);
    assert(sends == 2u);
    ChaosAirTerminalTick(&api, NULL, 80u, retry);
    assert(!ChaosAirTerminalPending());
    assert(sends == 3u && successes == 2u && sent.kind == 10u && sent.sequence == original &&
           sent.epoch == 80u && sent.enemy == 1u && sent.ttl_ms == 0u);
    ChaosAirTerminalTick(&api, NULL, 80u, retry + 1);
    assert(sends == 3u);
    // A later friendly orbital must survive a delayed cancellation of the earlier friendly pass.
    ChaosAirNoticeClear();
    assert(ChaosAirNoticeReplicated(&api, NULL, 0, ChaosAirProfileName(6), 81u));
    original = g_air_notice_current[0];
    refuse = 1;
    ChaosAirNoticeCancel(&api, NULL, 0, original, 81u);
    assert(ChaosAirTerminalPending());
    assert(ChaosAirNoticeReplicated(&api, NULL, 0, "Orbital barrage", 81u));
    unsigned orbital = g_air_notice_current[0];
    assert(orbital != original);
    ChaosAirTerminalTick(&api, NULL, 81u, g_air_end[AIR_END_NOTICE].next);
    assert(!ChaosAirTerminalPending() && sent.kind == 10u && sent.sequence == original);
    assert(g_air_notice_current[0] == orbital && g_air_notice_until[0]);
    // Failure for an opening notice does not become permission for a late warning.
    refuse = 1;
    assert(!ChaosAirNoticeReplicated(&api, NULL, 1, "Fighter strafing run", 81u));
    assert(!ChaosAirTerminalPending() && !g_air_notice_until[1]);
    // An SDK refusal can last the full one-second budget interval.
    for (unsigned failures = 1; failures <= AIR_END_ATTEMPTS + 2; ++failures) {
        ChaosAirNoticeClear();
        role = HF_SESSION_HOST;
        sends = successes = 0;
        refuse = failures;
        ChaosAirNoticeCancel(&api, NULL, 0, 70u, 93u);
        ULONGLONG first = g_air_end[AIR_END_NOTICE].start;
        for (unsigned ms = 0; ms <= 1600u; ++ms) {
            ChaosAirTerminalTick(&api, NULL, 93u, first + ms);
            assert(sends <= 1u + ms / AIR_END_INTERVAL_MS);
        }
        assert(!ChaosAirTerminalPending());
        assert(successes == (unsigned)(failures <= AIR_END_ATTEMPTS));
        assert(sends == (failures > AIR_END_ATTEMPTS ? AIR_END_ATTEMPTS + 1u : failures + 1u));
        if (successes) assert(sent.kind == 10u && sent.sequence == 70u && sent.epoch == 93u);
    }
    // Never carry an old command through a boundary, blocked callback, clock reset or long stall.
    for (int i = 0; i < 8; ++i) {
        role = HF_SESSION_HOST;
        state = HF_STATE_MISSION;
        api.send = Send;
        refuse = 1;
        sends = successes = 0;
        ChaosAirNoticeCancel(&api, NULL, 0, 78u, 94u);
        assert(ChaosAirTerminalPending());
        ULONGLONG when = g_air_end[AIR_END_NOTICE].next;
        unsigned current = 94u;
        switch (i) {
        case 0: role = HF_SESSION_JOINER; break;
        case 1: role = HF_SESSION_SOLO; break;
        case 2: state = HF_STATE_SHIP; break;
        case 3: ++current; break;
        case 4: ChaosAirNoticeClear(); break;
        case 5: when += 2000; break;
        case 6: api.send = NULL; break;
        default: when = 0; break;
        }
        ChaosAirTerminalTick(&api, NULL, current, when);
        assert(!ChaosAirTerminalPending() && successes == 0u && sends == 1u);
    }
    api.send = Send;
    /* Verify v2.8.0 co-op kind=11 skybox capital-ship takedown broadcast, 3-reason preservation,
     * and monotonic joiner adoption even after a newer ordinary air notification. */
    ChaosAirNoticeClear();
    ChaosTacticalRadioResetMission();
    role = HF_SESSION_HOST;
    sends = successes = 0;
    refuse = 0;
    assert(ChaosAirNoticeSendTakedown(&api, NULL, 1u, CHAOS_TAKEDOWN_REASON_ESCALATION, 95u) == 1);
    assert(sends == 1u && sent.kind == 11u && (sent.ttl_ms & 0x0Fu) == 1u &&
           ((sent.ttl_ms >> 4) & 0x0Fu) == CHAOS_TAKEDOWN_REASON_ESCALATION &&
           sent.enemy == 0u && sent.epoch == 95u);
    ChaosAirNoticePacket delayed_td = sent;

    /* Newer ordinary air notice arrives first on joiner (advancing g_air_notice_recv_sequence) */
    role = HF_SESSION_HOST;
    assert(ChaosAirNoticeReplicated(&api, NULL, 0, ChaosAirNoticeKindName(0), 95u) == 1);
    ChaosAirNoticePacket newer_air = sent;

    role = HF_SESSION_JOINER;
    local_user.host_peer = event.from = 789u;
    local_epoch = 95u;
    ChaosAirNoticeClear();
    ChaosTacticalRadioResetMission();
    assert(ChaosAirNoticeAdoptHostEpoch(&api, NULL, 789u, 95u, &local_epoch));
    memcpy(event.data, &newer_air, sizeof newer_air);
    assert(ChaosAirNoticeReceive(&api, NULL, &event, 95u) == 1);
    assert(g_air_notice_recv_sequence == newer_air.sequence);

    /* Delayed takedown packet arrives after newer_air -> must still adopt seq=1 and preserve ESCALATION reason */
    memcpy(event.data, &delayed_td, sizeof delayed_td);
    assert(ChaosAirNoticeReceive(&api, NULL, &event, 95u) == 1);
    assert(g_capital_takedown_seq == 1u &&
           g_capital_takedown_reason == CHAOS_TAKEDOWN_REASON_ESCALATION &&
           g_capital_takedown_remote_dirty == 1L &&
           g_tac_pending_shock_seq == 1u &&
           g_tac_pending_shock_reason == CHAOS_TAKEDOWN_REASON_ESCALATION);

    /* Out-of-range takedown seq > 3 rejected cleanly */
    delayed_td.sequence = newer_air.sequence + 1u;
    delayed_td.ttl_ms = (uint16_t)(4u | (CHAOS_TAKEDOWN_REASON_OUTPOST << 4));
    memcpy(event.data, &delayed_td, sizeof delayed_td);
    assert(ChaosAirNoticeReceive(&api, NULL, &event, 95u) == 1 && g_capital_takedown_seq == 1u);

    input.closing = 1; assert(registered.draw(NULL, &d, &input, 0.016f) == 0);
    puts("PASS air notifications: all8 profiles, SDK guards, overlay, host broadcast, authoritative sender, duplicate/stale/TTL/malformed rejection, migration, rate cap, reset, close");
    printf("PASS %u air-notification checks\n",checks);
    return 0;
}

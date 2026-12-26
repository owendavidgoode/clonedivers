/* SDK overlay only: no native UI hooks and no input capture. */
#pragma once
#include "tactical_radio.h"
static SRWLOCK g_air_notice_lock = SRWLOCK_INIT;
static char g_air_notice_text[2][128];
static ULONGLONG g_air_notice_until[2];
static int g_air_notice_screen;
/* 0 = regular/vanilla, 1 = Republic/Clones, 2 = Galactic Empire */
static volatile LONG g_air_notice_theme_mode;
typedef struct ChaosAirNoticePacket {
    uint32_t magic, epoch, sequence;
    uint16_t ttl_ms;
    uint8_t version, kind, enemy, reserved[3];
} ChaosAirNoticePacket;
_Static_assert(sizeof(ChaosAirNoticePacket) == 20, "bounded notice wire packet");
static uint32_t g_air_notice_send_sequence, g_air_notice_recv_sequence;
static uint32_t g_air_notice_current[2];
static uint64_t g_air_notice_recv_host;
static uint32_t g_air_notice_recv_epoch;
static uint64_t g_air_notice_state_host;
static uint32_t g_air_notice_state_epoch;
static ULONGLONG g_air_notice_rate_start;
static unsigned g_air_notice_rate_count;
/* The SDK queues in sender order but can refuse an individual message.
 * Only retry a refused closure, never a flight, payload or opening notice.
 * There is one flight at a time. Hold admission until its terminal visual
 * and optional HUD cancellation have either queued or reached their TTL. */
enum { AIR_END_VISUAL, AIR_END_NOTICE, AIR_END_COUNT };
enum { AIR_END_INTERVAL_MS = 125, AIR_END_ATTEMPTS = 10 };
typedef struct {
    uint32_t epoch, sequence, bytes;
    unsigned retries;
    ULONGLONG start, next;
    unsigned char data[64];
} ChaosAirTerminal;
static ChaosAirTerminal g_air_end[AIR_END_COUNT];

static int ChaosAirTerminalPending(void)
{
    return g_air_end[AIR_END_VISUAL].bytes || g_air_end[AIR_END_NOTICE].bytes;
}
static void ChaosAirTerminalClear(void)
{
    memset(g_air_end, 0, sizeof g_air_end);
}
static void ChaosAirTerminalLog(const HfApi* api, HfMod* mod, unsigned channel, const char* outcome)
{
    const ChaosAirTerminal* t = &g_air_end[channel];
    if (api && api->log)
        api->log(mod, "CHAOS_AIR_RETIRE: epoch=%u seq=%u channel=%s retries=%u status=%s",
            t->epoch, t->sequence, channel == AIR_END_VISUAL ? "visual" : "hud", t->retries, outcome);
}
/* Both callers verify SDK, host role and mission context before first send. */
static int ChaosAirTerminalSend(const HfApi* api, HfMod* mod, unsigned channel,
                                uint32_t epoch, uint32_t serial, const void* payload, uint32_t bytes)
{
    if (channel >= AIR_END_COUNT || !epoch || !serial || !payload || !bytes ||
        bytes > sizeof g_air_end[0].data || !api || !api->send) return 0;
    ChaosAirTerminal* t = &g_air_end[channel];
    if (t->bytes) return 0;
    if (api->send(mod, HF_TO_ALL, payload, bytes) == 0) return 1;
    t->epoch = epoch;
    t->sequence = serial;
    t->bytes = bytes;
    t->retries = 0;
    t->start = GetTickCount64();
    t->next = t->start + AIR_END_INTERVAL_MS;
    memcpy(t->data, payload, bytes);
    ChaosAirTerminalLog(api, mod, channel, "refused");
    return 0;
}
static void ChaosAirTerminalTick(const HfApi* api, HfMod* mod, uint32_t epoch, ULONGLONG now)
{
    if (!ChaosAirTerminalPending()) return;
    HfSession session = {0};
    session.role = UINT32_MAX;
    if (api && api->size >= offsetof(HfApi, send) + sizeof api->send && api->send && api->session)
        api->session(mod, &session);
    if (session.role != HF_SESSION_HOST || !epoch || !api || !api->game_state ||
        api->game_state(mod) != HF_STATE_MISSION) {
        ChaosAirTerminalClear();
        return;
    }
    for (unsigned channel = 0; channel < AIR_END_COUNT; ++channel) {
        ChaosAirTerminal* t = &g_air_end[channel];
        if (!t->bytes) continue;
        if (t->epoch != epoch) {
            memset(t, 0, sizeof *t);
            continue;
        }
        if (now < t->start || now - t->start > AIR_END_INTERVAL_MS * AIR_END_ATTEMPTS) {
            ChaosAirTerminalLog(api, mod, channel, "expired");
        } else if (now < t->next) {
            continue;
        } else {
            ++t->retries;
            if (api->send(mod, HF_TO_ALL, t->data, t->bytes) == 0) {
                ChaosAirTerminalLog(api, mod, channel, "queued");
            } else if (t->retries < AIR_END_ATTEMPTS) {
                t->next = now + AIR_END_INTERVAL_MS;
                continue;
            } else {
                ChaosAirTerminalLog(api, mod, channel, "unavailable");
            }
        }
        memset(t, 0, sizeof *t);
    }
}
static int ChaosAirProfileForRun(uint32_t run)
{
    /* All payloads occur, with the 500kg pass only once per 16 runs. */
    static const unsigned char cycle[16] = {0,1,2,3,4,5,0,1,7,0,5,4,2,1,3,6};
    return cycle[run % 16u];
}
static const char* ChaosAirProfileName(int profile)
{
    static const char* names[8] = {"Eagle Strafing Run", "Eagle Airstrike", "Eagle Cluster Bomb",
        "Eagle Napalm Airstrike", "Eagle Smoke Strike", "Eagle 110mm Rocket Pods",
        "Eagle 500kg Bomb", "Eagle Gas Airstrike"};
    return names[(profile >= 0 && profile < 8) ? profile : 0];
}
static void ChaosAirNotice(const HfApi* api, HfMod* mod, int enemy, const char* name)
{
    int side = enemy ? 1 : 0;
    AcquireSRWLockExclusive(&g_air_notice_lock);
    snprintf(g_air_notice_text[side], sizeof g_air_notice_text[side], "%s INBOUND: %s",
             enemy ? "ENEMY STRATAGEM" : "STRATAGEM", name);
    g_air_notice_until[side] = GetTickCount64() + 2500u;
    ReleaseSRWLockExclusive(&g_air_notice_lock);
    (void)api; (void)mod; /* Text update only. No UI-open or audio event per inbound. */
}
/* Keep the receipt sequence across a wipe so a delayed BEGIN cannot
 * resurrect the warning after a player reinforces. */
static void ChaosAirNoticeHide(void)
{
    AcquireSRWLockExclusive(&g_air_notice_lock);
    memset(g_air_notice_until, 0, sizeof g_air_notice_until);
    memset(g_air_notice_current, 0, sizeof g_air_notice_current);
    ReleaseSRWLockExclusive(&g_air_notice_lock);
    ChaosTacticalRadioHide();
}
static void ChaosAirNoticeClear(void)
{
    ChaosAirTerminalClear();
    ChaosAirNoticeHide();
    g_air_notice_send_sequence = g_air_notice_recv_sequence = 0;
    g_air_notice_recv_host = 0;
    g_air_notice_recv_epoch = 0;
    g_air_notice_state_host = 0;
    g_air_notice_state_epoch = 0;
    g_air_notice_rate_start = 0;
    g_air_notice_rate_count = 0;
}
static const char* ChaosAirNoticeKindName(unsigned kind)
{
    return kind < 8u ? ChaosAirProfileName((int)kind) : kind == 8u ? "Fighter strafing run" : "Orbital barrage";
}
static const char* ChaosAirNoticeDisplayName(unsigned kind)
{
    static const char* const kClonesNames[10] = {
        "ARC-170 Strafing Run", "Y-Wing Airstrike", "Y-Wing Cluster Bomb",
        "LAAT/i Napalm Airstrike", "LAAT/i Smoke Strike", "ARC-170 110mm Rocket Pods",
        "Y-Wing 500kg Bomb", "LAAT/i Gas Strike", "Vulture Droid Strafing Run", "Orbital barrage"
    };
    static const char* const kEmpireNames[10] = {
        "TIE Strafing Run", "TIE Airstrike", "TIE Cluster Bomb",
        "TIE Napalm Airstrike", "TIE Smoke Strike", "TIE 110mm Rocket Pods",
        "TIE 500kg Bomb", "TIE Dioxis Gas Strike", "TIE Fighter Strafing Run", "Orbital barrage"
    };
    if (kind >= 10u) return "Orbital barrage";
    LONG theme = InterlockedCompareExchange(&g_air_notice_theme_mode, 0L, 0L);
    if (theme == 2L) return kEmpireNames[kind];
    if (theme == 1L) return kClonesNames[kind];
    return ChaosAirNoticeKindName(kind);
}
static uint64_t ChaosAirNoticeHostPeer(const HfApi* api, HfMod* mod)
{
    if (!api || !api->read || api->size < offsetof(HfApi, global) + sizeof api->global || !api->global) return 0;
    uintptr_t cell = api->global(mod, "LocalUser"), object = 0;
    uint64_t host = 0;
    if (!cell || api->read(cell, &object, sizeof object) || !object ||
        api->read(object + offsetof(HfLocalUser, host_peer), &host, sizeof host)) return 0;
    return host;
}
static int ChaosAirNoticeAdoptHostEpoch(const HfApi* api, HfMod* mod, uint64_t stamped_host,
                                      uint32_t stamped_epoch, uint32_t* local_epoch)
{
    uint64_t host = ChaosAirNoticeHostPeer(api, mod);
    if (!host || stamped_host != host || !stamped_epoch || !local_epoch) return 0;
    if (g_air_notice_state_host == host && stamped_epoch < g_air_notice_state_epoch) return 0;
    if (g_air_notice_state_host != host || g_air_notice_state_epoch != stamped_epoch) {
        ChaosAirTerminalClear();
        AcquireSRWLockExclusive(&g_air_notice_lock);
        memset(g_air_notice_until, 0, sizeof g_air_notice_until);
    memset(g_air_notice_current, 0, sizeof g_air_notice_current);
        ReleaseSRWLockExclusive(&g_air_notice_lock);
        g_air_notice_recv_sequence = 0;
        g_air_notice_recv_host = host;
        g_air_notice_recv_epoch = stamped_epoch;
    }
    g_air_notice_state_host = host;
    g_air_notice_state_epoch = stamped_epoch;
    /* Host generations are authoritative, not comparable to a joiner's locally
     * incremented mission/migration counter. A new host may legitimately be lower. */
    *local_epoch = stamped_epoch;
    return 1;
}
static int ChaosAirNoticeReplicated(const HfApi* api, HfMod* mod, int enemy, const char* name, uint32_t epoch)
{
    if (!api || !api->session || g_air_notice_screen<=0) return 0;
    HfSession session={0}; session.role=UINT32_MAX; api->session(mod,&session);
    if (session.role!=HF_SESSION_SOLO && session.role!=HF_SESSION_HOST) return 0;
    unsigned kind;
    for (kind=0;kind<10u;++kind) if(!strcmp(name,ChaosAirNoticeKindName(kind))) break;
    if(kind==10u)return 0;
    ChaosAirNoticePacket packet={0};
    packet.magic=0x43414E31u; packet.version=1u; packet.epoch=epoch;
    packet.sequence=++g_air_notice_send_sequence;
    if(!packet.sequence)packet.sequence=++g_air_notice_send_sequence;
    packet.ttl_ms=2500u;packet.kind=(uint8_t)kind;packet.enemy=enemy?1u:0u;
    if(session.role==HF_SESSION_HOST){
        if(!epoch || api->size<offsetof(HfApi,send)+sizeof api->send || !api->send)return 0;
        ULONGLONG now=GetTickCount64();
        if(now-g_air_notice_rate_start>=1000u){g_air_notice_rate_start=now;g_air_notice_rate_count=0;}
        if(g_air_notice_rate_count>=16u)return 0;
        ++g_air_notice_rate_count;
        if(api->send(mod,HF_TO_ALL,&packet,sizeof packet)!=0)return 0;
    }
    ChaosAirNotice(api,mod,enemy,ChaosAirNoticeDisplayName(kind));
    g_air_notice_current[packet.enemy]=packet.sequence;
    return 1;
}
/* Exact warning serial, never a blanket reset of host/epoch or later orbital notices. */
static void ChaosAirNoticeRetire(unsigned side, uint32_t serial)
{
    AcquireSRWLockExclusive(&g_air_notice_lock);
    if (g_air_notice_current[side] == serial) g_air_notice_until[side] = 0;
    ReleaseSRWLockExclusive(&g_air_notice_lock);
}
static void ChaosAirNoticeCancel(const HfApi* api, HfMod* mod, unsigned side, uint32_t serial, uint32_t epoch)
{
    if(!serial || side > 1u)return;
    ChaosAirNoticeRetire(side,serial);
    if (!serial || !epoch || !api || !api->session || api->size < offsetof(HfApi,send)+sizeof api->send || !api->send) return;
    HfSession session = {0}; session.role = UINT32_MAX; api->session(mod,&session);
    if(session.role != HF_SESSION_HOST) return;
    ChaosAirNoticePacket packet = {0};
    packet.magic = 0x43414E31u; packet.version=1; packet.epoch=epoch;
    packet.sequence=serial; packet.kind=10; packet.enemy=(uint8_t)side;
    (void)ChaosAirTerminalSend(api, mod, AIR_END_NOTICE, epoch, serial, &packet, sizeof packet);
}
static int ChaosAirNoticeSendTakedown(const HfApi* api, HfMod* mod, uint32_t takedown_seq, uint32_t reason, uint32_t epoch)
{
    if (!api || !api->session || !takedown_seq || takedown_seq > 3u) return 0;
    HfSession session = {0}; session.role = UINT32_MAX; api->session(mod, &session);
    if (session.role != HF_SESSION_HOST || !epoch ||
        api->size < offsetof(HfApi, send) + sizeof api->send || !api->send) return 0;
    uint32_t r = (reason >= 1u && reason <= 3u) ? reason : CHAOS_TAKEDOWN_REASON_OUTPOST;
    ChaosAirNoticePacket packet = {0};
    packet.magic = 0x43414E31u; packet.version = 1u; packet.epoch = epoch;
    packet.sequence = ++g_air_notice_send_sequence;
    if (!packet.sequence) packet.sequence = ++g_air_notice_send_sequence;
    packet.ttl_ms = (uint16_t)((takedown_seq & 0x0Fu) | ((r & 0x0Fu) << 4));
    packet.kind = 11u;
    packet.enemy = (r == CHAOS_TAKEDOWN_REASON_EXTRACTION) ? 1u : 0u;
    return api->send(mod, HF_TO_ALL, &packet, sizeof packet) == 0 ? 1 : 0;
}
static int ChaosAirNoticeReceive(const HfApi* api, HfMod* mod, const HfMessageEvent* event, uint32_t epoch)
{
    if (!event || event->bytes != sizeof(ChaosAirNoticePacket)) return 0;
    ChaosAirNoticePacket packet; memcpy(&packet, event->data, sizeof packet);
    if (packet.magic != 0x43414E31u) return 0;
    if (!api || !api->session || !api->game_state || !api->read ||
        api->size < offsetof(HfApi, global) + sizeof api->global || !api->global) return 1;
    HfSession session = {0}; session.role = UINT32_MAX; api->session(mod, &session);
    if (session.role != HF_SESSION_JOINER || api->game_state(mod) != HF_STATE_MISSION ||
        packet.version != 1u || packet.kind > 11u || packet.enemy > 1u ||
        packet.reserved[0] || packet.reserved[1] || packet.reserved[2] ||
        !epoch || packet.epoch != epoch || !packet.sequence || ((packet.kind==10u) != (!packet.ttl_ms)) || packet.ttl_ms > 2500u) return 1;
    uint64_t host = ChaosAirNoticeHostPeer(api, mod);
    if (!host || event->from != host || g_air_notice_state_host != host || g_air_notice_state_epoch != epoch) return 1;
    if (host != g_air_notice_recv_host || epoch != g_air_notice_recv_epoch) {
        g_air_notice_recv_host = host; g_air_notice_recv_epoch = epoch; g_air_notice_recv_sequence = 0;
    }
    if (packet.kind == 10u) {
        ChaosAirNoticeRetire(packet.enemy,packet.sequence);
        if (packet.sequence > g_air_notice_recv_sequence) g_air_notice_recv_sequence=packet.sequence;
        return 1;
    }
    if (packet.kind == 11u) {
        uint32_t td_seq = (uint32_t)(packet.ttl_ms & 0x0Fu);
        uint32_t td_reason = (uint32_t)((packet.ttl_ms >> 4) & 0x0Fu);
        if (td_seq < 1u || td_seq > 3u) return 1;
        if (td_reason < 1u || td_reason > 3u) {
            td_reason = packet.enemy ? CHAOS_TAKEDOWN_REASON_EXTRACTION : CHAOS_TAKEDOWN_REASON_OUTPOST;
        }
        if (packet.sequence > g_air_notice_recv_sequence) g_air_notice_recv_sequence = packet.sequence;
        /* Monotonic takedown sequence: never discard a delayed takedown behind an ordinary air notice. */
        if (td_seq > g_capital_takedown_seq) {
            ULONGLONG now = GetTickCount64();
            g_capital_takedown_seq = td_seq;
            g_capital_takedown_reason = td_reason;
            g_last_capital_takedown_ms = now;
            ChaosTacticalRadioNoteRemoteTakedownAge();
            g_capital_takedown_publish_until = now + 15000ULL;
            InterlockedExchange(&g_capital_takedown_remote_dirty, 1L);
            ChaosTacticalRadioScheduleTakedown(g_capital_takedown_seq, g_capital_takedown_reason, now);
        }
        return 1;
    }
    if (packet.sequence <= g_air_notice_recv_sequence) return 1;
    g_air_notice_recv_sequence = packet.sequence;
    ChaosAirNotice(api, mod, packet.enemy, ChaosAirNoticeDisplayName(packet.kind));
    AcquireSRWLockExclusive(&g_air_notice_lock);
    g_air_notice_current[packet.enemy] = packet.sequence;
    g_air_notice_until[packet.enemy] = GetTickCount64() + packet.ttl_ms;
    ReleaseSRWLockExclusive(&g_air_notice_lock);
    return 1;
}
static int ChaosAirNoticeDraw(void* user, const HfDraw* d, const HfInput* input, float dt)
{
    (void)user; (void)dt;
    if (input && input->closing) return 0;
    if (!d || d->size < offsetof(HfDraw, text) + sizeof d->text || !d->text) return 1;
    char text[2][128]; ULONGLONG until[2];
    AcquireSRWLockShared(&g_air_notice_lock);
    memcpy(text, g_air_notice_text, sizeof text);
    memcpy(until, g_air_notice_until, sizeof until);
    ReleaseSRWLockShared(&g_air_notice_lock);
    ULONGLONG now = GetTickCount64();
    for (int i = 0; i < 2; ++i) if (now < until[i]) {
        const float x = d->width * 0.5f, y = 190.0f + 30.0f * i;
        /* Keep the thin orange and blue captions legible across bright sky,
         * dust and flashes. Draw nothing extra on older text-only renderers. */
        if (d->rect && d->size >= offsetof(HfDraw, text_width) + sizeof d->text_width && d->text_width) {
            float width = d->text_width(text[i], 20.0f, HF_FACE_BODY);
            if (width > 0.0f && width <= d->width - 20.0f) {
                const float half = width * 0.5f + 10.0f;
                d->rect(x-half, y-14.0f, x+half, y+14.0f, HF_RGBA(12,16,20,248), 0, 0.0f);
            }
        }
        d->text(x, y, text[i], 20.0f, HF_FACE_BODY, HF_ALIGN_CENTRE,
                i ? HF_RGBA(255,140,100,255) : HF_RGBA(150,220,255,255));
    }
    ChaosTacticalRadioDraw(d, now);
    return 1;
}
static void ChaosAirNoticeInit(const HfApi* api, HfMod* mod)
{
    g_air_notice_screen = 0;
    ChaosAirNoticeClear();
    ChaosTacticalRadioResetMission();
    if (api->version < 17 || api->size < offsetof(HfApi, screen_show) + sizeof api->screen_show ||
        !api->add_screen || !api->screen_show) return;
    HfScreen s = {0}; s.size = sizeof s; s.name = "Chaos stratagem inbound"; s.draw = ChaosAirNoticeDraw;
    g_air_notice_screen = api->add_screen(mod, &s);
    if (g_air_notice_screen>0) api->screen_show(mod,g_air_notice_screen,1);
}

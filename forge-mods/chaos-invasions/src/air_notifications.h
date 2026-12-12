/* SDK overlay only: no native UI hooks and no input capture. */
#pragma once
static SRWLOCK g_air_notice_lock = SRWLOCK_INIT;
static char g_air_notice_text[2][128];
static ULONGLONG g_air_notice_until[2];
static int g_air_notice_screen;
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
    if (g_air_notice_screen > 0 && api && api->screen_show) api->screen_show(mod, g_air_notice_screen, 1);
}
static void ChaosAirNoticeClear(void)
{
    AcquireSRWLockExclusive(&g_air_notice_lock);
    memset(g_air_notice_until, 0, sizeof g_air_notice_until);
    memset(g_air_notice_current, 0, sizeof g_air_notice_current);
    ReleaseSRWLockExclusive(&g_air_notice_lock);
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
    ChaosAirNotice(api,mod,enemy,name);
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
    if(!serial)return;
    ChaosAirNoticeRetire(side,serial);
    if (!serial || !epoch || !api || !api->session || api->size < offsetof(HfApi,send)+sizeof api->send || !api->send) return;
    HfSession session = {0}; session.role = UINT32_MAX; api->session(mod,&session);
    if(session.role != HF_SESSION_HOST) return;
    ChaosAirNoticePacket packet = {0};
    packet.magic = 0x43414E31u; packet.version=1; packet.epoch=epoch;
    packet.sequence=serial; packet.kind=10; packet.enemy=(uint8_t)side;
    (void)api->send(mod, HF_TO_ALL, &packet, sizeof packet);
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
        packet.version != 1u || packet.kind > 10u || packet.enemy > 1u ||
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
    if (packet.sequence <= g_air_notice_recv_sequence) return 1;
    g_air_notice_recv_sequence = packet.sequence;
    ChaosAirNotice(api, mod, packet.enemy, ChaosAirNoticeKindName(packet.kind));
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
    for (int i = 0; i < 2; ++i) if (now < until[i])
        d->text(d->width * 0.5f, 190.0f + 30.0f * i, text[i], 20.0f,
                HF_FACE_BODY, HF_ALIGN_CENTRE, i ? HF_RGBA(255,140,100,255) : HF_RGBA(150,220,255,255));
    return 1;
}
static void ChaosAirNoticeInit(const HfApi* api, HfMod* mod)
{
    g_air_notice_screen = 0;
    ChaosAirNoticeClear();
    if (api->version < 17 || api->size < offsetof(HfApi, screen_show) + sizeof api->screen_show ||
        !api->add_screen || !api->screen_show) return;
    HfScreen s = {0}; s.size = sizeof s; s.name = "Chaos stratagem inbound"; s.draw = ChaosAirNoticeDraw;
    g_air_notice_screen = api->add_screen(mod, &s);
}

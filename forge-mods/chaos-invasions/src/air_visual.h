/* Visual-only aircraft and ground warnings. No gameplay entities or stratagem events.
 * All state is on the mod's game thread. Never trust a peer's local file sequence. */
#pragma once
enum { AIR_VIS_BEGIN=1, AIR_VIS_READY=2, AIR_VIS_STOP=3, AIR_VIS_LOST=4, AIR_VIS_DONE=5 };
typedef struct {
    uint32_t magic,epoch,sequence,op;
    ChaosAirSortieCmd cmd;
} AirVisualPacket;
_Static_assert(sizeof(AirVisualPacket)==64,"fixed air visual protocol");
typedef struct {
    uint64_t id;
    ULONGLONG seen;
} AirVisualPeer;
static struct {
    uint64_t host;
    uint32_t epoch,last,active,local;
    ULONGLONG started,poll;
    int kind,ready;
    AirVisualPeer peers[CHAOS_MAX_PEERS];
} g_air_visual;
static void AirVisualReset(void)
{
    memset(&g_air_visual,0,sizeof g_air_visual);
}
static int AirVisualSend(uint32_t op,uint32_t seq,const ChaosAirSortieCmd *cmd)
{
    if(!HasChannelSend() || !seq || !g_mission_epoch)return 0;
    /* Retiring a visual is valid during a wipe. Never start or renew one. */
    if((op==AIR_VIS_BEGIN || op==AIR_VIS_READY) && !ChaosWorkOpen())return 0;
    AirVisualPacket p={0};
    p.magic=0x32564941u;p.epoch=g_mission_epoch;p.sequence=seq;p.op=op;
    if(cmd)p.cmd=*cmd;
    if(op==AIR_VIS_STOP || op==AIR_VIS_DONE)
        return ChaosAirTerminalSend(hf,self,AIR_END_VISUAL,p.epoch,p.sequence,&p,sizeof p);
    return hf->send(self,op==AIR_VIS_BEGIN?HF_TO_ALL:HF_TO_HOST,&p,sizeof p)==0;
}
static int AirVisualStart(uintptr_t gbase,uint32_t seq)
{
    AirVisualReset();
    if(!ChaosWorkOpen() || !seq || !g_air_runs.sortie_ring_count)return 0;
    g_air_visual.active=seq;
    g_air_visual.epoch=g_mission_epoch;
    if(!IsCoopHost())return Host();
    uint64_t ids[CHAOS_MAX_PEERS]={0};
    int count=CollectRemotePeers(gbase,ids);
    if(count<0 || count>CHAOS_MAX_PEERS)return 0;
    if(!count)return 1;
    for(int i=0;i<count;i++)g_air_visual.peers[i].id=ids[i];
    const ChaosAirSortieCmd *cmd=&g_air_runs.sortie_ring[g_air_runs.sortie_ring_count-1];
    return cmd->seq==seq && AirVisualSend(AIR_VIS_BEGIN,seq,cmd);
}
static int AirVisualPeersReady(uintptr_t gbase,uint32_t seq)
{
    if(!seq || seq!=g_air_visual.active || g_air_visual.epoch!=g_mission_epoch)return 0;
    if(!IsCoopHost())return Host();
    uint64_t ids[CHAOS_MAX_PEERS]={0};
    int count=CollectRemotePeers(gbase,ids);
    if(count<0 || count>CHAOS_MAX_PEERS)return 0;
    ULONGLONG now=GetTickCount64();
    for(int i=0;i<count;i++){
        int ok=0;
        for(int j=0;j<CHAOS_MAX_PEERS;j++){
            AirVisualPeer p=g_air_visual.peers[j];
            if(ids[i] && ids[i]==p.id && p.seen && now-p.seen<=550u)ok=1;
        }
        if(!ok)return 0;
    }
    return 1;
}
static int ChaosCheckAirMarker(unsigned serial,int cancel)
{
    if(!serial || serial!=g_air_visual.active || g_air_visual.epoch!=g_mission_epoch)return 0;
    if(cancel){
        if(IsCoopHost())(void)AirVisualSend(AIR_VIS_STOP,serial,NULL);
        g_air_visual.active=0;
        return 0;
    }
    return 1;
}
static int AirVisualValid(const AirVisualPacket *p)
{
    const ChaosAirSortieCmd *c=&p->cmd;
    if(!p->sequence || c->seq!=p->sequence || c->kind<CHAOS_SORTIE_ARC170 ||
       c->kind>CHAOS_SORTIE_TIE_BOMBER || c->dur_s!=ChaosSortieDuration(c->kind))return 0;
    for(int j=0;j<3;j++)
        if(!isfinite(c->p0[j]) || !isfinite(c->p1[j]) || !isfinite(c->pm[j]) ||
           fabsf(c->p0[j])>16384 || fabsf(c->p1[j])>16384 || fabsf(c->pm[j])>16384)return 0;
    return 1;
}
static void AirVisualStopClient(void)
{
    if(g_air_visual.active)(void)ChaosCancelLocalVisual(g_air_visual.local);
    g_air_visual.active=0;
}
static int AirVisualReceive(const HfMessageEvent *m)
{
    if(!m || m->bytes!=sizeof(AirVisualPacket))return 0;
    AirVisualPacket p;
    memcpy(&p,m->data,sizeof p);
    if(p.magic!=0x32564941u)return 0;
    if(!m->from || !p.epoch || p.epoch!=g_mission_epoch || !p.sequence || state!=HF_STATE_MISSION)return 1;
    if(Host()){
        if(!IsCoopHost() || p.sequence!=g_air_visual.active || p.epoch!=g_air_visual.epoch)return 1;
        for(int i=0;i<CHAOS_MAX_PEERS;i++){
            AirVisualPeer *v=&g_air_visual.peers[i];
            if(v->id!=m->from)continue;
            if(p.op==AIR_VIS_READY)v->seen=GetTickCount64();
            if(p.op==AIR_VIS_LOST){v->id=0;v->seen=0;}
        }
        return 1;
    }
    HfSession session={0};session.role=UINT32_MAX;
    if(!hf || !hf->session)return 1;
    hf->session(self,&session);
    if(session.role!=HF_SESSION_JOINER || m->from!=g_air_notice_state_host || m->from!=ChaosAirNoticeHostPeer(hf,self) ||
       p.epoch!=g_air_notice_state_epoch)return 1;
    if(g_air_visual.host!=m->from || g_air_visual.epoch!=p.epoch){
        g_air_runs.sortie_ring_count=0;g_air_cancel_retries=0;
        ChaosWriteAirSortiesState(0u);AirVisualReset();
        g_air_visual.host=m->from;g_air_visual.epoch=p.epoch;
    }
    if(p.op==AIR_VIS_DONE){
        /* A completed pass no longer needs ACKs. Keep the aircraft climbing. */
        if(p.sequence==g_air_visual.active)g_air_visual.active=0;
        if(p.sequence>g_air_visual.last)g_air_visual.last=p.sequence;
        return 1;
    }
    if(p.op==AIR_VIS_STOP){
        if(p.sequence==g_air_visual.active)AirVisualStopClient();
        if(p.sequence>g_air_visual.last)g_air_visual.last=p.sequence;
        return 1;
    }
    if(!ChaosWorkOpen() || p.op!=AIR_VIS_BEGIN || p.sequence<=g_air_visual.last || !AirVisualValid(&p))return 1;
    g_air_visual.last=p.sequence;
    if(g_air_visual.active)AirVisualStopClient();
    if(g_air_notice_screen<=0 || !g_air_runs.eagle_pkg_resident)return 1;
    g_air_visual.started=GetTickCount64();
    g_air_runs.strafe_started=ChaosHullFileTime();
    g_air_visual.poll=0;g_air_visual.ready=0;
    g_air_visual.kind=p.cmd.kind;
    p.cmd.seq=++g_air_sortie_seq;
    if(!p.cmd.seq)p.cmd.seq=++g_air_sortie_seq;
    g_air_visual.local=p.cmd.seq;
    if(g_air_runs.sortie_ring_count>=CHAOS_SORTIE_RING_CAP){
        memmove(g_air_runs.sortie_ring,g_air_runs.sortie_ring+1,(CHAOS_SORTIE_RING_CAP-1)*sizeof p.cmd);
        g_air_runs.sortie_ring_count--;
    }
    g_air_runs.sortie_ring[g_air_runs.sortie_ring_count++]=p.cmd;
    if(ChaosWriteAirSortiesState(HF_STATE_MISSION))g_air_visual.active=p.sequence;
    else g_air_runs.sortie_ring_count--;
    return 1;
}
static void AirVisualClientTick(void)
{
    uint32_t seq=g_air_visual.active;
    ULONGLONG now=GetTickCount64();
    if(!ChaosWorkOpen() || !seq || now<g_air_visual.poll)return;
    g_air_visual.poll=now+150u;
    if(g_air_visual.host!=ChaosAirNoticeHostPeer(hf,self) || g_air_visual.epoch!=g_mission_epoch ||
       now-g_air_visual.started>5500u || !g_air_runs.eagle_pkg_resident){
        AirVisualStopClient();return;
    }
    if(ChaosAirActorPresent(g_air_visual.local,g_air_visual.kind)){
        g_air_visual.ready=1;
        (void)AirVisualSend(AIR_VIS_READY,seq,NULL);
    }else if(g_air_visual.ready || now-g_air_visual.started>1450u){
        (void)AirVisualSend(AIR_VIS_LOST,seq,NULL);
        AirVisualStopClient();
    }
}

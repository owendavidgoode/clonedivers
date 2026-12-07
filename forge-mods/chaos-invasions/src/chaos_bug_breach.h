/* Passive native portals; all walking actors still pass through the shared queue governor. */
#ifndef CHAOS_BUG_BREACH_H
#define CHAOS_BUG_BREACH_H
typedef struct ChaosActiveBugBreach {
    uint32_t id, portal;
    double opened, completed;
    unsigned bursts, issued;
    int requested;
    float anchor[3];
    uint8_t creation[0x58];
} ChaosActiveBugBreach;
static ChaosActiveBugBreach g_bug_breaches[2];
static ChaosActiveBugBreach* g_breach_enqueue;
static uint32_t g_breach_sequence;

static ChaosActiveBugBreach* ChaosFindBreach(uint32_t id)
{
    for (unsigned i=0;i<2;++i) if (id && g_bug_breaches[i].id==id) return &g_bug_breaches[i];
    return NULL;
}

static void ChaosBreachBurst(uintptr_t gbase, const float anchor[3])
{
    uintptr_t queue=0;
    if (!ReadPtr(gbase+CHAOS_FX_QUEUE_RVA,&queue)) return;
    uint32_t invalid=ReadU32(gbase+CHAOS_INVALID_SPAWN_RVA,UINT32_MAX);
    CallTriggerParticleFx(gbase,(void*)queue,anchor,0x7Bu,invalid);
    CallTriggerBreachBurst(gbase,(void*)queue,anchor,0x7Bu,invalid);
}

static void ServiceChaosBugBreaches(uintptr_t gbase, int reset)
{
    static const double times[3]={0.0,3.2,6.4};
    for (unsigned i=0;i<2;++i) {
        ChaosActiveBugBreach* b=&g_bug_breaches[i];
        if (!b->id) continue;
        double elapsed=clock_state.age-b->opened;
        if (!reset && elapsed>=0.0 && elapsed<14.0) {
            while (b->bursts<3 && elapsed>=times[b->bursts]) {
                ChaosBreachBurst(gbase,b->anchor); ++b->bursts;
            }
            unsigned remaining=0;
            for (unsigned q=0;q<g_spawn_queue.count;++q)
                if (g_spawn_queue.jobs[(g_spawn_queue.head+q)%UK_SPAWN_QUEUE_CAP].breach_id==b->id) ++remaining;
            if (!remaining && b->bursts==3 && b->completed<0.0) b->completed=clock_state.age;
            if (b->completed<0.0 || clock_state.age-b->completed<2.5) continue;
        }
        uintptr_t em=0;
        if (gbase && ReadPtr(gbase+CHAOS_ENTITIES_RVA,&em)) CallRemoveEntity(gbase,(void*)em,b->portal);
        hf->log(self,"CHAOS_BREACH_CLOSE: portal=%u issued=%u/%d elapsed=%.1fs reset=%d",b->portal,b->issued,b->requested,elapsed,reset);
        if (!reset && !D12OwnedScope(gbase))
            hf->log(self,"CHAOS_WAVE_COMPLETE: faction=bugs event=bug_breach breach=%u issued=%u requested=%d",b->id,b->issued,b->requested);
        /* Cancel only unsent jobs belonging to this portal; preserve other queue promises. */
        unsigned count=g_spawn_queue.count;
        for (unsigned q=0;q<count;++q) {
            ChaosSpawnJob job;
            if (!ChaosSpawnQueuePop(&g_spawn_queue,&job)) break;
            if (job.breach_id!=b->id) (void)ChaosSpawnQueuePush(&g_spawn_queue,&job);
        }
        memset(b,0,sizeof *b);
    }
}

static int OpenChaosBugBreach(uintptr_t gbase,int diff,int count,const float anchor[3],const float target[3],uint8_t overflow)
{
    uint32_t reserve=g_em_snap.gwnav_reserve?g_em_snap.gwnav_reserve:UK_EM_RESERVE_SLOTS;
    if (!Host() || !g_pins_ok || !g_em_snap.valid || count<=0 ||
        g_em_snap.free_slots<reserve+12u || !g_faction_resident[CHAOS_BUGS] ||
        !g_preload_built[CHAOS_BUGS] ||
        (g_native_faction==CHAOS_BUGS && !g_native_breach_resident) ||
        !PeersReadyForAuxMask(gbase,(uint8_t)(1u<<CHAOS_BUGS))) return 0;
    ChaosActiveBugBreach* b=NULL;
    for (unsigned i=0;i<2;++i) if (!g_bug_breaches[i].id) { b=&g_bug_breaches[i]; break; }
    if (!b) return -1; /* Resident, capacity-safe ground-cluster fallback. */
    if (D12HostCardinalityScope(gbase)) count=D12HostRatioAdmission(gbase,CHAOS_BUGS,count);
    if (D12OwnedScope(gbase)) {
        count=D12RatioAdmission(gbase,CHAOS_BUGS,count);
        uintptr_t director=0;
        if (!ReadDirectorContext(gbase,&director,NULL,NULL)) return 0;
        int room=D12OwnedGlobalRoom(gbase,director,CHAOS_BUGS);
        if (count>room) count=room;
    }
    if (count<=0) return 0;
    memset(b,0,sizeof *b);
    b->creation[0]=1;
    uint32_t sentinel=0x7FFFu;
    float transform[16]={1,0,0,0,0,1,0,0,0,0,1,0,anchor[0],anchor[1],anchor[2],1};
    memcpy(b->creation+4,&sentinel,4); memcpy(b->creation+8,transform,sizeof transform);
    CallRequestEntitySpawn(gbase,&b->portal,CHAOS_ENTITY_BUG_BREACH,b->creation);
    if (!b->portal || b->portal==UINT32_MAX) { memset(b,0,sizeof *b); return 0; }
    if (++g_breach_sequence==0) ++g_breach_sequence;
    b->id=g_breach_sequence; b->opened=clock_state.age; b->completed=-1.0;
    memcpy(b->anchor,anchor,12);
    g_breach_enqueue=b;
    b->requested=EnqueueTheaterPlatoonEx(CHAOS_BUGS,diff,count,0x24u,anchor,target,overflow);
    g_breach_enqueue=NULL;
    if (b->requested<=0) {
        uintptr_t em=0;
        if (ReadPtr(gbase+CHAOS_ENTITIES_RVA,&em)) CallRemoveEntity(gbase,(void*)em,b->portal);
        memset(b,0,sizeof *b);
        return 0;
    }
    --g_em_snap.free_slots; ++g_em_snap.live_slots;
    ServiceChaosBugBreaches(gbase,0);
    hf->log(self,"CHAOS_BREACH_OPEN: portal=%u sq=%d subwaves=3 anchor=(%.1f,%.1f,%.1f)",b->portal,b->requested,anchor[0],anchor[1],anchor[2]);
    return b->requested;
}
#endif

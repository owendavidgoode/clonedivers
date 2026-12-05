/* Diagnostic-only: existing callback/queue values and cached snapshots, no reads. */
#pragma once
#define CHAOS_TRACE_LIMIT 96u
static struct { unsigned emitted[4], suppressed[4]; uint32_t job_seq, active_job; int pruning; } g_trace;
static int ChaosTraceTake(unsigned kind)
{
    if (kind >= 4u || !hf || !hf->log) return 0;
    unsigned limit = kind == 3u ? 32u : CHAOS_TRACE_LIMIT;
    if (g_trace.emitted[kind] < limit) { ++g_trace.emitted[kind]; return 1; }
    if (++g_trace.suppressed[kind] == 1u)
        hf->log(self,"CHAOS_TRACE_OVERFLOW: kind=%u limit=%u further_events_suppressed=1",kind,limit);
    return 0;
}
static void ChaosTraceBirth(int faction,uint32_t entity,uint64_t resource)
{
    if (ChaosTraceTake(0u)) hf->log(self,"CHAOS_TRACE_BIRTH: entity=%u resource=%016llx faction=%d queue_job=%u age=%.3f ownership=tracked_callback",
        entity,(unsigned long long)resource,faction,g_trace.active_job,clock_state.age);
}
static void ChaosTraceQueue(uint32_t job,int faction,unsigned row,uint64_t resource,uint32_t entity,int returned)
{
    if (ChaosTraceTake(1u)) hf->log(self,"CHAOS_TRACE_QUEUE: job=%u faction=%d row_slot=%u resource=%016llx returned_entity=%u returned_slot=%d age=%.3f meaning=constructor_return_not_survival",
        job,faction,row,(unsigned long long)resource,entity,returned,clock_state.age);
}
static void ChaosTracePrune(uint32_t entity,const char* reason,int health_known,int hp,unsigned life)
{
    if (!g_trace.pruning || !ChaosTraceTake(2u)) return;
    int present=-1; uint64_t resource=0u;
    if (g_em_snap.valid) {
        present=0;
        for(uint32_t i=0;i<g_em_snap.em_cap;++i) {
            const uint8_t* row=g_em_snap.raw+(size_t)i*UK_EM_DESCRIPTOR_STRIDE;
            uint32_t eid=0;memcpy(&eid,row+8u,4u);
            if(eid==entity){present=1;memcpy(&resource,row,8u);break;}
        }
    }
    hf->log(self,"CHAOS_TRACE_PRUNE: entity=%u reason=%s action=untrack health_known=%d hp=%d life=%u cached_em_present=%d cached_resource=%016llx cached_snapshot_age=%.3f age=%.3f",
        entity,reason,health_known,hp,life,present,(unsigned long long)resource,
        g_em_snap.valid ? clock_state.age-g_em_snap.captured_age : -1.0,clock_state.age);
}
static void ChaosTraceRemoval(uint32_t entity,const char* reason,float distance,double age)
{
    if(ChaosTraceTake(3u)) hf->log(self,"CHAOS_TRACE_REMOVE: entity=%u reason=%s action=remove_requested distance=%.1f actor_age=%.3f age=%.3f",
        entity,reason,(double)distance,age,clock_state.age);
}
static void ChaosTraceReset(void)
{
    if(hf && hf->log && (g_trace.emitted[0] || g_trace.emitted[1] || g_trace.emitted[2] || g_trace.emitted[3]))
        hf->log(self,"CHAOS_TRACE_SUMMARY: birth=%u queue=%u prune=%u suppressed_birth=%u suppressed_queue=%u suppressed_prune=%u remove=%u suppressed_remove=%u",
            g_trace.emitted[0],g_trace.emitted[1],g_trace.emitted[2],g_trace.suppressed[0],g_trace.suppressed[1],g_trace.suppressed[2],g_trace.emitted[3],g_trace.suppressed[3]);
    memset(&g_trace,0,sizeof g_trace);
}

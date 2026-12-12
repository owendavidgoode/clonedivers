/* Diagnostic-only: existing callback/queue values and cached snapshots, no reads. */
#pragma once
#define CHAOS_TRACE_LIMIT 96u
static struct { unsigned emitted[4], suppressed[4]; uint32_t active_job; int pruning; } g_trace;
static int ChaosTraceTake(unsigned kind)
{
    if (kind >= 4u || !hf || !hf->log) return 0;
    unsigned limit = kind == 3u ? 32u : CHAOS_TRACE_LIMIT;
    if (g_trace.emitted[kind] < limit) { ++g_trace.emitted[kind]; return 1; }
    if (++g_trace.suppressed[kind] == 1u)
        hf->log(self,"CHAOS_TRACE_OVERFLOW: kind=%u limit=%u further_events_suppressed=1",kind,limit);
    return 0;
}
/* Detail logging stays capped for frame cost. A separate bounded read-free
 * journal preserves typed source and callback identities beyond that cap.
 * Never use this diagnostic stream to authorize a birth or retire a seat. */
#define CHAOS_JOURNAL_CAP 512u
#define CHAOS_JOURNAL_BATCH 8u
typedef struct ChaosJournalRow {
    char tag;
    uint32_t ms,epoch,entity,family,a,b,c;
    uint64_t resource;
} ChaosJournalRow;
static struct {
    ChaosJournalRow rows[CHAOS_JOURNAL_CAP];
    uint32_t head,count,seen,sent,dropped,highwater;
    double next_batch,next_sample;
    uint64_t last_capture;
    uint32_t births[3],callbacks[4],nulls[3];
} g_journal;

static void ChaosJournalAdd(char tag,unsigned family,uint32_t entity,uint64_t resource,
                            uint32_t a,uint32_t b,uint32_t c)
{
    if(!hf || !hf->log) return;
    ++g_journal.seen;
    if(g_journal.count==CHAOS_JOURNAL_CAP){++g_journal.dropped;return;}
    unsigned index=(g_journal.head+g_journal.count)%CHAOS_JOURNAL_CAP;
    uint32_t ms=clock_state.age>=0 && clock_state.age<4294967.0 ?
        (uint32_t)(clock_state.age*1000.0):UINT32_MAX;
    g_journal.rows[index]=(ChaosJournalRow){tag,ms,g_mission_epoch,entity,family,a,b,c,resource};
    ++g_journal.count;
    if(g_journal.count>g_journal.highwater)g_journal.highwater=g_journal.count;
}
static void ChaosJournalPump(int final)
{
    if(!g_journal.count || !hf || !hf->log)return;
    if(!final && (!isfinite(clock_state.age) || clock_state.age<g_journal.next_batch))return;
    g_journal.next_batch=clock_state.age+0.125;
    /* One line per 125ms in play, a maximum of eight lines on teardown. */
    for(unsigned batch=0; batch<(final?8u:1u) && g_journal.count; ++batch){
        char data[420];
        size_t used=0;
        unsigned take=0;
        for(;take<CHAOS_JOURNAL_BATCH && take<g_journal.count;++take){
            ChaosJournalRow r=g_journal.rows[(g_journal.head+take)%CHAOS_JOURNAL_CAP];
            int n=snprintf(data+used,sizeof data-used,"%c,%u,%u,%u,%u,%llx,%u,%u,%u|",
                r.tag,r.ms,r.epoch,r.family,r.entity,(unsigned long long)r.resource,r.a,r.b,r.c);
            if(n<0 || (size_t)n>=sizeof data-used)break;
            used+=(size_t)n;
        }
        if(!take)return;
        data[used]=0;
        hf->log(self,"CHAOS_LEDGER: start=%u count=%u dropped=%u rows=%s",
                g_journal.sent,take,g_journal.dropped,data);
        g_journal.sent+=take;
        g_journal.count-=take;
        g_journal.head=(g_journal.head+take)%CHAOS_JOURNAL_CAP;
    }
}
static void ChaosJournalSummary(const char* reason)
{
    if(!g_journal.seen || !hf || !hf->log)return;
    hf->log(self,"CHAOS_LEDGER_TOTAL: reason=%s seen=%u sent=%u queued=%u dropped=%u highwater=%u births=%u,%u,%u null_returns=%u,%u,%u alias=%u near=%u unlocated=%u unrelated_or_late=%u passengers=%u entered=%u cancelled=%u open=%u ledger_version=2",
        reason,g_journal.seen,g_journal.sent,g_journal.count,g_journal.dropped,g_journal.highwater,
        g_journal.births[0],g_journal.births[1],g_journal.births[2],
        g_journal.nulls[0],g_journal.nulls[1],g_journal.nulls[2],
        g_journal.callbacks[0],g_journal.callbacks[1],g_journal.callbacks[2],g_journal.callbacks[3],
        g_delivery_stats.direct_requested,g_delivery_stats.direct_issued,g_delivery_stats.queue_cancelled,g_spawn_queue.count);
}

static void ChaosTraceBirthSource(int faction,uint32_t entity,uint64_t resource,
                                  unsigned origin,uint32_t zone)
{
    if((unsigned)faction<3u)++g_journal.births[faction];
    if(origin<4u)++g_journal.callbacks[origin];
    ChaosJournalAdd('B',(unsigned)faction,entity,resource,g_trace.active_job,origin,zone);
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
    if (!g_trace.pruning) return;
    ChaosJournalAdd('P',0,entity,0,(unsigned)health_known,(unsigned)hp,life);
    if (!ChaosTraceTake(2u)) return;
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
    ChaosJournalAdd('R',0,entity,0,0,0,0);
    if(ChaosTraceTake(3u)) hf->log(self,"CHAOS_TRACE_REMOVE: entity=%u reason=%s action=remove_requested distance=%.1f actor_age=%.3f age=%.3f",
        entity,reason,(double)distance,age,clock_state.age);
}
static void ChaosTraceReset(void)
{
    ChaosJournalPump(1);
    ChaosJournalSummary("reset");
    memset(&g_journal,0,sizeof g_journal);
    if(hf && hf->log && (g_trace.emitted[0] || g_trace.emitted[1] || g_trace.emitted[2] || g_trace.emitted[3]))
        hf->log(self,"CHAOS_TRACE_SUMMARY: birth=%u queue=%u prune=%u suppressed_birth=%u suppressed_queue=%u suppressed_prune=%u remove=%u suppressed_remove=%u",
            g_trace.emitted[0],g_trace.emitted[1],g_trace.emitted[2],g_trace.suppressed[0],g_trace.suppressed[1],g_trace.suppressed[2],g_trace.emitted[3],g_trace.suppressed[3]);
    memset(&g_trace,0,sizeof g_trace);
}

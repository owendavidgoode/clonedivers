/* Observations only. Entries are copied from the existing game-thread scan.
 * No reads, native calls, pointers or timer changes in the event writer.
 * This is evidence of queue membership, never renderer disappearance. */
#ifndef CC_QUEUE_JOURNAL_H
#define CC_QUEUE_JOURNAL_H

#define CC_JOURNAL_LIMIT 512u
typedef struct CcJournalRow {
    uint64_t resource;
    uint32_t entity,unit,stamp_ms,age_ms,delay_ms;
    uint8_t event,phase,tier,flags;
} CcJournalRow;

static struct {
    CcJournalRow rows[CC_JOURNAL_LIMIT];
    uint32_t head,count,seen,sent,dropped,peak,requests,unseen,early_unseen;
    double due;
} cc_journal;
static uint32_t cc_journal_epoch=1;

static uint32_t cc_journal_ms(double seconds)
{
    return seconds>=0 && seconds<4294967.0 ? (uint32_t)(seconds*1000.) : UINT32_MAX;
}

static void cc_journal_add(char event,uint32_t entity,uint32_t unit,uint64_t resource,
                           unsigned phase,float age,unsigned flags)
{
    if(!hf || !hf->log)return;
    ++cc_journal.seen;
    if(event=='R')++cc_journal.requests;
    if(event=='U'){
        ++cc_journal.unseen;
        if(!(flags&1u) && age<s_effective_delay_s)++cc_journal.early_unseen;
    }
    if(cc_journal.count>=CC_JOURNAL_LIMIT){++cc_journal.dropped;return;}
    unsigned i=(cc_journal.head+cc_journal.count)%CC_JOURNAL_LIMIT;
    cc_journal.rows[i]=(CcJournalRow){resource,entity,unit,cc_journal_ms(factory_time),
        cc_journal_ms(age),cc_journal_ms(s_effective_delay_s),(uint8_t)event,
        (uint8_t)phase,(uint8_t)s_active_reaper_tier,(uint8_t)flags};
    if(++cc_journal.count>cc_journal.peak)cc_journal.peak=cc_journal.count;
}

/* At most one 512-byte line per 125 ms of simulated queue time.
 * Teardown is bounded even if a pressure burst overwhelms the ring. */
static void cc_journal_pump(int closing)
{
    if(!cc_journal.count || !hf || !hf->log || (!closing && factory_time<cc_journal.due))return;
    cc_journal.due=factory_time+.125;
    for(unsigned n=0;n<(closing?8u:1u) && cc_journal.count;++n){
        char data[400];
        size_t used=0;
        unsigned take=0;
        for(;take<6u && take<cc_journal.count;++take){
            CcJournalRow r=cc_journal.rows[(cc_journal.head+take)%CC_JOURNAL_LIMIT];
            int size=snprintf(data+used,sizeof data-used,"%c,%u,%u,%u,%llx,%u,%u,%u,%u,%u|",
                r.event,r.stamp_ms,r.entity,r.unit,(unsigned long long)r.resource,
                r.phase,r.age_ms,r.delay_ms,r.tier,r.flags);
            if(size<0 || (size_t)size>=sizeof data-used)break;
            used+=(size_t)size;
        }
        if(!take)return;
        data[used]=0;
        hf->log(self,"CC_LEDGER: epoch=%u start=%u count=%u dropped=%u rows=%s",
            cc_journal_epoch,cc_journal.sent,take,cc_journal.dropped,data);
        cc_journal.sent+=take;
        cc_journal.count-=take;
        cc_journal.head=(cc_journal.head+take)%CC_JOURNAL_LIMIT;
    }
}

static void cc_journal_report(int closing)
{
    if(!cc_journal.seen)return;
    if(hf && hf->log && !cc_stopped()){
        if(closing)cc_journal_pump(1);
        hf->log(self,"CC_LEDGER_TOTAL: epoch=%u closed=%d seen=%u sent=%u pending=%u dropped=%u peak=%u requests=%u unseen=%u early_unseen_unrequested=%u renderer=unknown",
            cc_journal_epoch,closing,cc_journal.seen,cc_journal.sent,cc_journal.count,
            cc_journal.dropped,cc_journal.peak,cc_journal.requests,cc_journal.unseen,cc_journal.early_unseen);
    }
    if(closing){
        memset(&cc_journal,0,sizeof cc_journal);
        if(++cc_journal_epoch==0)++cc_journal_epoch;
    }
}
#endif

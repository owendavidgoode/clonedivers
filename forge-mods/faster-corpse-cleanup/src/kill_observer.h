/* Optional bounded HF_ON_KILL observer. Never controls cleanup decisions. */
#ifndef CC_KILL_OBSERVER_H
#define CC_KILL_OBSERVER_H
#define CC_KILL_SLOTS 8192u
#define CC_KILL_LIMIT 4096u
static uint32_t cc_kill_ids[CC_KILL_SLOTS];
static volatile LONG cc_kill_active,cc_kill_lock,cc_kill_count,cc_kill_saturated,cc_kill_dropped;
typedef struct CcKillSnapshot {int active,matched,saturated,dropped,busy,invalid;} CcKillSnapshot;
static void cc_kill_note(uint32_t entity){
    if(!entity || entity==UINT32_MAX || !InterlockedCompareExchange(&cc_kill_active,0,0))return;
    if(InterlockedCompareExchange(&cc_kill_lock,1,0)){InterlockedExchange(&cc_kill_dropped,1);return;}
    unsigned at=(entity*2654435761u)&(CC_KILL_SLOTS-1u);
    for(unsigned n=0;n<CC_KILL_SLOTS;++n){
        uint32_t* slot=&cc_kill_ids[(at+n)&(CC_KILL_SLOTS-1u)];
        if(*slot==entity)break;
        if(!*slot){
            if(cc_kill_count>=(LONG)CC_KILL_LIMIT)cc_kill_saturated=1;
            else{*slot=entity;++cc_kill_count;}
            break;
        }
    }
    InterlockedExchange(&cc_kill_lock,0);
}
static CcKillSnapshot cc_kill_snapshot(uint32_t entity){
    CcKillSnapshot s={0};s.active=InterlockedCompareExchange(&cc_kill_active,0,0)!=0;
    if(!entity || entity==UINT32_MAX){s.invalid=1;return s;}
    if(!s.active)return s;
    if(InterlockedCompareExchange(&cc_kill_lock,1,0)){s.busy=1;return s;}
    s.saturated=cc_kill_saturated!=0;s.dropped=InterlockedCompareExchange(&cc_kill_dropped,0,0);
    unsigned at=(entity*2654435761u)&(CC_KILL_SLOTS-1u);
    for(unsigned n=0;n<CC_KILL_SLOTS;++n){uint32_t slot=cc_kill_ids[(at+n)&(CC_KILL_SLOTS-1u)];if(slot==entity){s.matched=1;break;}if(!slot)break;}
    InterlockedExchange(&cc_kill_lock,0);return s;
}
static const char* cc_kill_status(CcKillSnapshot s){
    if(s.invalid)return "invalid_entity_unknown";if(!s.active)return "inactive";if(s.busy)return "busy_unknown";if(s.matched)return "observed_exact_victim";
    if(s.saturated)return "saturated_unknown";if(s.dropped)return "dropped_unknown";return "no_observed_event_not_alive_proof";
}
static void cc_kill_event(HfMod* mod,const HfEventInfo* info,void* user){
    (void)mod;(void)user;if(!cc_stopped()&&info)cc_kill_note(((const HfKillEvent*)info)->victim);
}
static void cc_kill_observer_start(const HfApi* api,HfMod* mod){
    /* Optional subscription failure is diagnostic only; never return init failure. */
    if(api && api->size>=offsetof(HfApi,subscribe)+sizeof api->subscribe && api->subscribe &&
       api->subscribe(mod,HF_ON_KILL,cc_kill_event,NULL,0))InterlockedExchange(&cc_kill_active,1);
    api->log(mod,"CC_KILL_OBSERVER: optional=1 active=%ld capacity=%u full_entity_id=1 missing_event_not_alive_proof=1",InterlockedCompareExchange(&cc_kill_active,0,0),CC_KILL_LIMIT);
}
#endif

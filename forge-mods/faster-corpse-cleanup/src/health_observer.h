/* Bounded health observation and fail-closed phase-2 removal evidence. */
#ifndef CC_HEALTH_OBSERVER_H
#define CC_HEALTH_OBSERVER_H
#define CC_HEALTH_OPS_PER_UPDATE 256u
#define CC_HEALTH_ATTEMPTS_PER_UPDATE 12u
#define CC_HEALTH_ATTEMPTS_LIFETIME 256u
#define CC_HEALTH_HASH_PROBES 32u
typedef struct CcHealthSnapshot {
    const char* status;const char* reason;
    int32_t current,maximum;uint32_t life,index;
    unsigned current_valid,maximum_valid,life_valid,identity_valid,absent_valid,recovered,ops;
    uint8_t generation_first,generation_last;
    uint64_t sample_tick_ms,finish_tick_ms;
} CcHealthSnapshot;
static unsigned cc_health_ops_left,cc_health_attempts_update,cc_health_attempts_total;
static void cc_health_begin_update(void){cc_health_ops_left=CC_HEALTH_OPS_PER_UPDATE;cc_health_attempts_update=0;}
static CcHealthSnapshot cc_health_unknown(const char* reason){
    CcHealthSnapshot s={0};s.status="unknown";s.reason=reason;s.current=s.maximum=-1;s.life=UINT32_MAX;return s;
}
static int cc_health_charge(CcHealthSnapshot* s){
    if(!cc_health_ops_left){s->reason="update_op_budget";return 0;}
    --cc_health_ops_left;++s->ops;return 1;
}
static int cc_health_read(const HfApi* api,uintptr_t at,void* out,size_t n,CcHealthSnapshot* s){
    if(!n||n>24u||at<0x10000u||at>=UINT64_C(0x800000000000)||n>UINT64_C(0x800000000000)-at){s->reason="invalid_read_address";return 0;}
    if(!cc_health_charge(s))return 0;
    if(api->read(at,out,n)){s->reason="read_failed";return 0;}return 1;
}
static int cc_health_global(const HfApi* api,HfMod* mod,const char* name,uintptr_t* cell,uintptr_t* object,CcHealthSnapshot* s){
    if(!cc_health_charge(s))return 0;*cell=api->global(mod,name);
    if(!*cell){s->reason="named_global_unavailable";return 0;}
    if(!cc_health_read(api,*cell,object,8,s))return 0;
    if(*object<0x10000u||*object>=UINT64_C(0x800000000000)){s->reason="manager_unavailable";return 0;}return 1;
}
static int cc_health_index(const HfApi* api,uintptr_t manager,uint32_t entity,uint32_t* out,CcHealthSnapshot* s){
    uint8_t header[20];uint64_t buckets=0;uint32_t cap=0,empty=0,mult=0;
    if(!cc_health_read(api,manager+0x1030u,header,sizeof header,s))return 0;
    memcpy(&buckets,header,8);memcpy(&cap,header+8,4);memcpy(&empty,header+12,4);memcpy(&mult,header+16,4);
    if(!cap||cap>1048576u||buckets<0x10000u){s->reason="invalid_health_map";return 0;}
    uint32_t start=entity*mult,limit=cap<CC_HEALTH_HASH_PROBES?cap:CC_HEALTH_HASH_PROBES;
    for(uint32_t i=0;i<limit;++i){uint32_t pair[2];
        if(!cc_health_read(api,(uintptr_t)(buckets+(uint64_t)((start+i)%cap)*8u),pair,sizeof pair,s))return 0;
        if(pair[0]==entity){if(pair[1]==UINT32_MAX){s->reason="health_index_unavailable";return 0;}*out=pair[1];return 1;}
        if(pair[0]==empty){s->reason="no_health_record";return 0;}
    }s->reason="hash_probe_limit";return 0;
}
static CcHealthSnapshot cc_health_snapshot_impl(const HfApi* api,HfMod* mod,uint32_t entity,const uint8_t expected_identity[24],int log_available,int policy){
    CcHealthSnapshot s=cc_health_unknown("not_sampled");
    if(!log_available){s.reason="removal_log_cap";return s;}
    if(!entity||entity==UINT32_MAX||!expected_identity){s.reason="invalid_entity";return s;}
    if(cc_health_attempts_update>=CC_HEALTH_ATTEMPTS_PER_UPDATE){s.reason="update_attempt_cap";return s;}
    if(!policy&&cc_health_attempts_total>=CC_HEALTH_ATTEMPTS_LIFETIME){s.reason="lifetime_attempt_cap";return s;}
    ++cc_health_attempts_update;if(!policy)++cc_health_attempts_total;s.sample_tick_ms=GetTickCount64();
    if(!api||api->size<offsetof(HfApi,global)+sizeof api->global||!api->global||!api->read){s.reason="sdk_reader_unavailable";return s;}
    uintptr_t engine_cell=0,engine=0,health_cell=0,health=0,generations=0,descriptors=0,records=0,ext=0,descriptor=0;
    uint32_t size=0,count=0,index=entity&0x3fffffu;uint8_t first[24],last[24];uint8_t generation=(uint8_t)((entity>>22)&255u);
    if(!cc_health_global(api,mod,"EngineEntityIndex",&engine_cell,&engine,&s)||
       !cc_health_global(api,mod,"HealthManager",&health_cell,&health,&s))return s;
    if(!cc_health_read(api,engine+offsetof(HfEngineEntityIndex,size),&size,4,&s)||
       !cc_health_read(api,engine+offsetof(HfEngineEntityIndex,generations),&generations,8,&s))return s;
    if(!size||size>0x400000u||index>=size){s.reason="generation_index_out_of_bounds";return s;}
    if(!cc_health_read(api,generations+index,&s.generation_first,1,&s))return s;
    if(s.generation_first!=generation){s.reason="generation_mismatch_before";return s;}
    if(!cc_health_read(api,health+offsetof(HfHealthManager,count),&count,4,&s)||
       !cc_health_read(api,health+offsetof(HfHealthManager,descriptors),&descriptors,8,&s)||
       !cc_health_read(api,health+offsetof(HfHealthManager,records),&records,8,&s)||
       !cc_health_read(api,health+offsetof(HfHealthManager,ext),&ext,8,&s))return s;
    if(count>1048576u){s.reason="health_count_out_of_bounds";return s;}
    uint8_t map_before[20],map_after[20];
    if(!cc_health_read(api,health+0x1030u,map_before,sizeof map_before,&s))return s;
    if(!cc_health_index(api,health,entity,&s.index,&s)){
        if(strcmp(s.reason,"no_health_record"))return s;
        /* Only an empty terminator is absence. Repeat the lookup, bracket it by
         * the full map header and manager/generation checks. This is a bounded
         * stability sandwich, not a lock on engine writers. The caller also
         * rechecks the live EM descriptor and exact native phase-2 queue row. */
        uintptr_t engine_after=0,health_after=0,gens_after=0;
        uint32_t size_after=0,count_after=0,unused=0;
        if(cc_health_index(api,health,entity,&unused,&s)){
            s.reason="health_record_appeared";return s;
        }
        if(strcmp(s.reason,"no_health_record"))return s;
        if(!cc_health_read(api,health+0x1030u,map_after,sizeof map_after,&s)||
           !cc_health_read(api,engine_cell,&engine_after,8,&s)||
           !cc_health_read(api,health_cell,&health_after,8,&s)||
           !cc_health_read(api,engine+offsetof(HfEngineEntityIndex,generations),&gens_after,8,&s)||
           !cc_health_read(api,engine+offsetof(HfEngineEntityIndex,size),&size_after,4,&s)||
           !cc_health_read(api,health+offsetof(HfHealthManager,count),&count_after,4,&s)||
           !cc_health_read(api,generations+index,&s.generation_last,1,&s))return s;
        if(engine_after!=engine||health_after!=health||gens_after!=generations||
           size_after!=size||count_after!=count||memcmp(map_before,map_after,sizeof map_before)){
            s.reason="manager_changed";return s;
        }
        if(s.generation_last!=generation){s.reason="generation_mismatch_after";return s;}
        s.identity_valid=1;s.absent_valid=1;s.status="observed_absent_record";
        s.reason="validated_no_health_record";s.finish_tick_ms=GetTickCount64();return s;
    }
    if(s.index>=count){s.reason="health_index_out_of_bounds";return s;}
    if(!cc_health_read(api,descriptors+(uintptr_t)s.index*8u,&descriptor,8,&s)||
       !cc_health_read(api,descriptor,first,sizeof first,&s))return s;
    uint32_t descriptor_entity=0;memcpy(&descriptor_entity,first+8,4);
    if(descriptor_entity!=entity||memcmp(first,expected_identity,16)){s.reason="health_descriptor_mismatch_before";return s;}
    if(!cc_health_read(api,records+(uintptr_t)s.index*0x1b8u+0x14u,&s.current,4,&s))return s;s.current_valid=1;
    if(!cc_health_read(api,records+(uintptr_t)s.index*0x1b8u+0x19cu,&s.life,4,&s))return s;s.life_valid=1;
    if(!cc_health_read(api,ext+(uintptr_t)s.index*0x1cu+0x14u,&s.maximum,4,&s))return s;s.maximum_valid=1;
    /* No manager/descriptor pointer or health result survives this sample. */
    uintptr_t engine_after=0,health_after=0,gens_after=0,records_after=0,descriptors_after=0,descriptor_after=0,ext_after=0;
    uint32_t size_after=0,count_after=0;
    if(!cc_health_read(api,engine_cell,&engine_after,8,&s)||!cc_health_read(api,health_cell,&health_after,8,&s)||
       !cc_health_read(api,engine+offsetof(HfEngineEntityIndex,generations),&gens_after,8,&s)||
       !cc_health_read(api,engine+offsetof(HfEngineEntityIndex,size),&size_after,4,&s)||
       !cc_health_read(api,health+offsetof(HfHealthManager,records),&records_after,8,&s)||
       !cc_health_read(api,health+offsetof(HfHealthManager,descriptors),&descriptors_after,8,&s)||
       !cc_health_read(api,health+offsetof(HfHealthManager,ext),&ext_after,8,&s)||
       !cc_health_read(api,health+offsetof(HfHealthManager,count),&count_after,4,&s)||
       !cc_health_read(api,descriptors+(uintptr_t)s.index*8u,&descriptor_after,8,&s)||
       !cc_health_read(api,descriptor,last,sizeof last,&s)||!cc_health_read(api,generations+index,&s.generation_last,1,&s))return s;
    if(engine_after!=engine||health_after!=health||gens_after!=generations||size_after!=size||records_after!=records||
       descriptors_after!=descriptors||descriptor_after!=descriptor||ext_after!=ext||count_after!=count){s.reason="manager_changed";return s;}
    if(s.generation_last!=generation){s.reason="generation_mismatch_after";return s;}
    if(memcmp(first,last,sizeof first)||memcmp(last,expected_identity,16)){s.reason="health_descriptor_mismatch_after";return s;}
    /* A unit can recover without changing its descriptor or generation. */
    if(s.current<=0 && s.life>=2u){
        uintptr_t record=records+(uintptr_t)s.index*0x1b8u;
        int32_t current;
        uint32_t life;
        if(!cc_health_read(api,record+0x19cu,&life,4,&s))return s;
        s.recovered=life<2u;
        if(!cc_health_read(api,record+0x14u,&current,4,&s))return s;
        if(life!=s.life||current!=s.current){
            if(current>0)s.recovered=1;
            s.reason="health_changed";
            return s;
        }
    }
    s.identity_valid=1;s.finish_tick_ms=GetTickCount64();
    if(s.current>0&&s.life<2u){s.status="observed_live";s.reason="validated_positive_health";}
    else if(s.life>=2u){s.status="observed_terminal";s.reason="validated_native_terminal_state";}
    else s.reason="initialzero_or_nonterminal_unknown";
    return s;
}
/* Removal policy is not disabled by process diagnostic/log saturation. It shares
 * the original per-update SDK-op/attempt budget, and never invents dead on failure. */
static inline CcHealthSnapshot cc_health_snapshot(const HfApi* a,HfMod* m,uint32_t e,const uint8_t d[24],int log_available)
{return cc_health_snapshot_impl(a,m,e,d,log_available,0);}
static CcHealthSnapshot cc_health_removal_snapshot(const HfApi* a,HfMod* m,uint32_t e,const uint8_t d[24])
{return cc_health_snapshot_impl(a,m,e,d,1,1);}
#endif

#ifndef CLONEDIVERS_AUTONOMOUS_EMITTERS_H
#define CLONEDIVERS_AUTONOMOUS_EMITTERS_H
#include "hellforge_components.h"
#include "autonomous_attribution.h"

typedef struct CaSourceCache {uint32_t entity,cursor;uint64_t resource;} CaSourceCache;
typedef int (*CaSourceAllowed)(uint32_t entity,uint64_t resource,int friendly,void* user);
/* Actual native SEAF resources observed in the completed owned mission; no player,
 * turret, stratagem owner, or arbitrary faction-only match is admitted here. */
static inline int CaSeafResource(uint64_t r)
{
    static const uint64_t values[]={0x75F7E96AF7DCD303ULL,0x6B22AE8E5F669D4FULL,
      0xA00331F24DEEF2EEULL,0x548136F66F5C9B5CULL,0xBCFC57848F206106ULL,
      0x78DABC7344E50234ULL,0x14453B8FCB040099ULL,0x6FB1E73E00A84329ULL,
      0xC47287D738BE91C3ULL,0xBFB5C88D557595D8ULL,0xA6DCC225E1263606ULL};
    for(unsigned i=0;i<sizeof values/sizeof values[0];++i)if(values[i]==r)return 1;
    return 0;
}
static int CaChooseSource(const CaContext* base,CaSourceCache* cache,CaSourceAllowed allowed,
                          int friendly,uint32_t preferred,uint64_t preferred_resource,
                          CaContext* selected,uint32_t* entity)
{
    CaContext c=*base;c.resource=1;*entity=0;
    CaPhase(&c,"selection");CaStage(&c,"selection_mission_or_policy");
    if(!allowed || !CaMission(&c))return 0;
    if(preferred){
        c.resource=preferred_resource;
        CaStage(&c,"source_policy");if(!allowed(preferred,preferred_resource,friendly,c.user))return 0;
        if(!CaEmitter(&c,preferred,friendly))return 0;
        *selected=c;*entity=preferred;return 1;
    }
    if(cache->entity){
        c.resource=cache->resource;
        CaStage(&c,"source_policy");
        if(allowed(cache->entity,c.resource,friendly,c.user) && CaEmitter(&c,cache->entity,friendly)){
            *selected=c;*entity=cache->entity;return 1;
        }
        CaCandidateFailed(&c);cache->entity=0;cache->resource=0;
    }
    HfHealthManager* hm=hf_global_HealthManager(c.mod);uint32_t count=0;uintptr_t descriptors=0;
    CaStage(&c,"selection_health_descriptors");
    if(!hm || !CaRead(&c,(uintptr_t)hm+offsetof(HfHealthManager,count),&count,4) ||
       !count || count>4096u || !CaRead(&c,(uintptr_t)hm+offsetof(HfHealthManager,descriptors),&descriptors,8))return 0;
    /* Cache ONLY full entity/resource identity, never health/authority/credit.
     * At most64 descriptor candidates scanned per payload, no new test/input loop. */
    for(unsigned n=0;n<count && n<64u;++n){
        uint32_t index=cache->cursor++%count,e=0;uintptr_t descriptor=0;uint64_t resource=0;
        CaStage(&c,"selection_descriptor_or_policy");
        if(!CaRead(&c,descriptors+(uintptr_t)index*8u,&descriptor,8) ||
           !CaRead(&c,descriptor,&resource,8) || !CaRead(&c,descriptor+8u,&e,4) ||
           !allowed(e,resource,friendly,c.user))continue;
        c.resource=resource;
        if(CaEmitter(&c,e,friendly)){
            cache->entity=e;cache->resource=resource;*selected=c;*entity=e;return 1;
        }
        CaCandidateFailed(&c);
    }CaStage(&c,"selection_candidates_exhausted");return 0;
}
static void CaReport(const CaContext* c,const char* consumer,uint32_t entity,uint64_t resource,
                     int friendly,int rc,unsigned* refusals,unsigned* accepted)
{
    static struct {const char* name;unsigned accepted,refused;} classes[16];
    unsigned* total=rc==HF_ACT_REQUESTED?accepted:refusals;++*total;
    unsigned slot=0;for(;slot<16u;++slot)if(!classes[slot].name || !strcmp(classes[slot].name,consumer))break;
    if(slot==16u)return; /* finite declared consumer set; no dynamic allocation */
    if(!classes[slot].name)classes[slot].name=consumer;
    unsigned n=rc==HF_ACT_REQUESTED?++classes[slot].accepted:++classes[slot].refused;
    if(c->api && c->api->log && (n<=8u || (n&(n-1u))==0u))
        c->api->log(c->mod,"AUTO_ATTRIBUTION: consumer=%s side=%s entity=%u resource=%016llx rc=%d native_creditor_zero_required=1 native_creditor_zero_validated=%d local_avatar_fallback=0 damage_skipped=%d count=%u failure_phase=%s failure_stage=%s last_candidate_stage=%s creditor_observation=%d",
            consumer,friendly?"friendly":"enemy",entity,(unsigned long long)resource,rc,
            rc==HF_ACT_REQUESTED,rc!=HF_ACT_REQUESTED,n,
            c->diagnostic?c->diagnostic->phase:"unavailable",c->diagnostic?c->diagnostic->stage:"unavailable",
            c->diagnostic?c->diagnostic->last_candidate:"none",c->diagnostic?c->diagnostic->creditor_observation:-1);
}
#endif

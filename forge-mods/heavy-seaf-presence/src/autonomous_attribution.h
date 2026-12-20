#ifndef CHAOS_AUTONOMOUS_ATTRIBUTION_H
#define CHAOS_AUTONOMOUS_ATTRIBUTION_H
/* SDK20 existing reads only. Diagnostic context is private to one payload call;
 * it cannot grant eligibility and is not shared across reentrant consumers. */
typedef struct CaPayload { uint32_t kind,type,count; uint64_t packages[2]; } CaPayload;
#include "autonomous_payloads.h"
#define CA_DIAGNOSTIC_CONTEXT 1
typedef struct CaDiagnostic { const char* stage; const char* phase; const char* last_candidate; int creditor_observation; } CaDiagnostic;
static void CaDiagnosticInit(CaDiagnostic* d){d->stage="begin";d->phase="selection";d->last_candidate="none";d->creditor_observation=-1;}
/* Game-thread use only. HellForge keeps resident packages for the session.
 * Remember completed rows only for the current module and mission. */
typedef struct CaPackageScope {
    uint64_t (*current_epoch)(void);
    uint64_t epoch;
    const HfApi* api;
    HfMod* mod;
    uint32_t resident;
} CaPackageScope;
typedef struct CaContext {
    const HfApi* api; HfMod* mod;
    int (*alive)(uint32_t entity,void* user); void* user; uint64_t resource;
    CaDiagnostic* diagnostic;
    CaPackageScope* packages;
    uint64_t epoch;
} CaContext;
static void CaStage(const CaContext* c,const char* stage){if(c && c->diagnostic)c->diagnostic->stage=stage;}
static void CaPhase(const CaContext* c,const char* phase){if(c && c->diagnostic)c->diagnostic->phase=phase;}
static void CaCandidateFailed(const CaContext* c){if(c && c->diagnostic)c->diagnostic->last_candidate=c->diagnostic->stage;}
static int CaRead(const CaContext* c,uintptr_t at,void* out,size_t size)
{ return at>=0x10000u && c->api->read(at,out,size)==0; }
/* -1 unreadable/probe exhausted; 0 definitively absent; 1 found. */
static int CaHashQuery(const CaContext* c,uintptr_t at,uint32_t entity,uint32_t* index)
{
    uint8_t h[20];uint64_t buckets=0;uint32_t cap=0,empty=0,mult=0;
    if(!CaRead(c,at,h,sizeof h))return -1;
    memcpy(&buckets,h,8);memcpy(&cap,h+8,4);memcpy(&empty,h+12,4);memcpy(&mult,h+16,4);
    if(buckets<0x10000u || !cap || cap>1048576u)return -1;
    uint32_t start=entity*mult,limit=cap<128u?cap:128u;
    for(uint32_t n=0;n<limit;++n){uint32_t pair[2];
        if(!CaRead(c,(uintptr_t)buckets+(uintptr_t)((start+n)%cap)*8u,pair,8))return -1;
        if(pair[0]==entity){if(pair[1]==UINT32_MAX)return -1;*index=pair[1];return 1;}
        if(pair[0]==empty)return 0;
    }return -1;
}
static int CaHash(const CaContext* c,uintptr_t at,uint32_t entity,uint32_t* index)
{return CaHashQuery(c,at,entity,index)==1;}
static int CaAvailable(const CaContext* c)
{
    return c && c->api && c->api->version>=20u && c->mod && HF_API(c->mod)==c->api && c->alive &&
      c->api->size>=offsetof(HfApi,entity_of_network)+sizeof(c->api->entity_of_network) &&
      c->api->read && c->api->game_state && c->api->session && c->api->build_id &&
      c->api->global && c->api->function && c->api->get_live && c->api->load_package &&
      c->api->is_authority && c->api->entity_of_network && c->resource;
}
static int CaMission(const CaContext* c)
{
    if(!CaAvailable(c) || strcmp(c->api->build_id(),"25480438") || c->api->game_state(c->mod)!=HF_STATE_MISSION)return 0;
    HfSession s={0};s.role=UINT32_MAX;c->api->session(c->mod,&s);
    return s.role==HF_SESSION_SOLO || s.role==HF_SESSION_HOST;
}
static int CaCurrentGeneration(const CaContext* c,uint32_t entity)
{
    HfEngineEntityIndex* engine=hf_global_EngineEntityIndex(c->mod);
    uint32_t size=0,index=entity&0x3fffffu;uintptr_t generations=0;uint8_t generation=0;
    return engine && CaRead(c,(uintptr_t)engine+offsetof(HfEngineEntityIndex,size),&size,4) &&
        size>0u && size<=0x400000u && index<size &&
        CaRead(c,(uintptr_t)engine+offsetof(HfEngineEntityIndex,generations),&generations,8) &&
        CaRead(c,generations+index,&generation,1) && generation==(uint8_t)((entity>>22)&0xffu);
}
static int CaEmitter(const CaContext* c,uint32_t entity,int friendly)
{
    if(c && c->diagnostic)c->diagnostic->creditor_observation=-1;
    CaStage(c,"mission_or_api");if(!CaMission(c))return 0;
    CaStage(c,"source_invalid_entity");if(!entity || entity==UINT32_MAX || entity==0x7fffu)return 0;
    CaStage(c,"source_generation");if(!CaCurrentGeneration(c,entity))return 0;
    CaStage(c,"source_alive");if(!c->alive(entity,c->user))return 0;
    CaStage(c,"source_authority");if(c->api->is_authority(c->mod,entity)!=1)return 0;
    HfPlayerManager* players=hf_global_PlayerManager(c->mod);uint32_t count=0;
    CaStage(c,"player_table");
    if(!players || !CaRead(c,(uintptr_t)players+offsetof(HfPlayerManager,count),&count,4) || !count || count>4u)return 0;
    /* Slots can move during a leave. Require the full advertised count of
     * resolved avatars and exclude the source from every occupied slot. */
    uint32_t verified=0;
    for(uint32_t i=0;i<4;++i){uint32_t network=0,player_life=0;
        CaStage(c,"player_lifecycle_or_network");
        if(!CaRead(c,(uintptr_t)players+0x2e0u+0x38u*i,&player_life,4))return 0;
        if(player_life!=3u)continue;
        if(!CaRead(c,(uintptr_t)players+0x3a8u+0x20u*i,&network,4) ||
           network==0x7fffu || network==UINT32_MAX)return 0;
        uint32_t avatar=c->api->entity_of_network(c->mod,network);
        CaStage(c,"player_avatar_unresolved_or_source");if(!avatar || avatar==UINT32_MAX || avatar==entity)return 0;
        ++verified;
    }
    CaStage(c,"player_lifecycle_or_network");if(verified<count)return 0;
    HfHealthManager* hm=hf_global_HealthManager(c->mod);uint32_t hi=0,hcount=0;
    uintptr_t descriptors=0,descriptor=0,records=0;uint8_t d[24];uint32_t named=0,life=0;int32_t health=0;uint64_t resource=0;
    CaStage(c,"health_descriptor_read");
    if(!hm || !CaHash(c,(uintptr_t)hm+0x1030u,entity,&hi) ||
       !CaRead(c,(uintptr_t)hm+offsetof(HfHealthManager,count),&hcount,4) || hi>=hcount || hcount>1048576u ||
       !CaRead(c,(uintptr_t)hm+offsetof(HfHealthManager,descriptors),&descriptors,8) ||
       !CaRead(c,descriptors+(uintptr_t)hi*8u,&descriptor,8) || !CaRead(c,descriptor,d,24) ||
       !CaRead(c,(uintptr_t)hm+offsetof(HfHealthManager,records),&records,8))return 0;
    memcpy(&resource,d,8);memcpy(&named,d+8,4);
    CaStage(c,"health_descriptor_identity");
    if(named!=entity || resource!=c->resource || resource==0x4d1c334d294dfa97ULL || !(d[20]&1u))return 0;
    CaStage(c,"health_values_read");
    if(!CaRead(c,records+(uintptr_t)hi*0x1b8u+0x14u,&health,4) ||
       !CaRead(c,records+(uintptr_t)hi*0x1b8u+0x19cu,&life,4))return 0;
    CaStage(c,"source_health_or_life");if(health<=0 || life!=0u)return 0;
    HfWieldableManager* wm=hf_global_WieldableManager(c->mod);HfTagManager* tm=hf_global_TagManager(c->mod);HfFactionManager* fm=hf_global_FactionManager(c->mod);
    uint32_t wi=0,ti=0,fi=0,wielder=0,mask=0;uintptr_t wielders=0,tags=0,masks=0;uint64_t tag=0;
    CaStage(c,"ownership_managers");if(!wm || !tm || !fm)return 0;
    int wieldable=CaHashQuery(c,(uintptr_t)wm+0x18u,entity,&wi);
    CaStage(c,"wieldable_map");if(wieldable<0 || wi>=1048576u)return 0;
    CaStage(c,"wielder_ancestry_or_read");
    if(wieldable==1 && (!CaRead(c,(uintptr_t)wm+offsetof(HfWieldableManager,wielders),&wielders,8) ||
       !CaRead(c,wielders+(uintptr_t)wi*4u,&wielder,4) || (wielder!=0u && wielder!=entity)))return 0;
    CaStage(c,"tag_or_faction_map");
    if(!CaHash(c,(uintptr_t)tm+0x18u,entity,&ti) || ti>=1048576u ||
       !CaRead(c,(uintptr_t)tm+offsetof(HfTagManager,tags),&tags,8) ||
       !CaRead(c,tags+(uintptr_t)ti*8u,&tag,8) ||
       !CaHash(c,(uintptr_t)fm+0x12050u,entity,&fi) || fi>=1048576u ||
       !CaRead(c,(uintptr_t)fm+offsetof(HfFactionManager,masks),&masks,8) ||
       !CaRead(c,masks+(uintptr_t)fi*4u,&mask,4))return 0;
    int faction_ok = friendly
        ? (((mask & 1u) != 0u || (mask == 0u && c->resource == 0xc2d449ecf7facab1ULL)) && (mask & 0xeu) == 0u)
        : ((mask & 1u) == 0u && (mask & 0xeu) != 0u);
    CaStage(c,"source_faction");if(!faction_ok)return 0;
    HfFn_CreditorOf creditor=hf_fn_CreditorOf(c->mod);
    CaStage(c,"creditor_function");if(!creditor)return 0;
    uint64_t observed_creditor=creditor(NULL,entity);
    if(c->diagnostic)c->diagnostic->creditor_observation=observed_creditor==0u?1:0;
    CaStage(c,"source_native_creditor");if(observed_creditor!=0u)return 0;
    (void)tag;
    CaStage(c,"source_generation");if(!CaCurrentGeneration(c,entity))return 0;
    CaStage(c,"source_alive");if(!c->alive(entity,c->user))return 0;
    CaStage(c,"source_authority");if(c->api->is_authority(c->mod,entity)!=1)return 0;
    CaStage(c,"emitter_validated");return 1;
}
static int CaPosition(const float* p)
{if(!p)return 0;for(int i=0;i<3;++i)if(!isfinite(p[i]) || fabsf(p[i])>100000.0f)return 0;return 1;}
static int CaCurrent(const CaContext* c)
{
    if (!c->packages || (c->packages->current_epoch && c->packages->current_epoch() == c->epoch))
        return 1;
    CaStage(c, "retired_mission");
    return 0;
}
static int CaReady(const CaContext* c,uint32_t kind,uint32_t type)
{
    if (!CaCurrent(c)) return 0;
    const CaPayload* payload=NULL;
    unsigned index;
    for(index=0;index<sizeof ca_payloads/sizeof ca_payloads[0];++index)
        if(ca_payloads[index].kind==kind && ca_payloads[index].type==type){payload=&ca_payloads[index];break;}
    /* Keep a separate residency bit for each registered row after the vanilla table. */
    if(kind==1u && type>=351u && type<=1374u){
        if(type==ca_imperial_bolt.type)payload=&ca_imperial_bolt;
        else if(type==ca_republic_bolt.type){payload=&ca_republic_bolt;++index;}
    }
    CaStage(c,"payload_not_whitelisted");if(!payload)return 0;
    HfLiveValue v;memset(&v,0,sizeof v);
    const HfField projectile=HF_FIELD(ProjectileSettings,type);
    const HfField explosion=HF_FIELD(ExplosionSettings,damage);
    CaStage(c,"payload_live_row");
    if(!c->api->get_live(c->mod,type,kind==1u?&projectile:&explosion,&v) ||
       v.now.type!=HF_TYPE_U32 || !isfinite(v.now.number) || v.now.number<0 || v.now.number>4294967295.0 ||
       (kind==1u && v.now.number!=(double)type))return 0;
    if (!CaCurrent(c)) return 0;
    CaPackageScope* scope = c->packages;
    uint32_t bit = index < 32 && payload->count ? 1u << index : 0u;
    if (scope && (scope->api != c->api || scope->mod != c->mod || scope->epoch != c->epoch)) {
        scope->api = c->api;
        scope->mod = c->mod;
        scope->epoch = c->epoch;
        scope->resident = 0;
    }
    int waiting = 0;
    if (!scope || !(scope->resident & bit)) {
        for (uint32_t i = 0; i < payload->count; ++i) {
            int state = c->api->load_package(c->mod, payload->packages[i]);
            if (!CaCurrent(c)) return 0;
            CaStage(c, "payload_package_refused");
            if (!state) return 0;
            if (state != HF_PACKAGE_RESIDENT) waiting = 1;
        }
        if (!waiting && scope && scope->api == c->api && scope->mod == c->mod &&
            scope->epoch == c->epoch) scope->resident |= bit;
    }
    CaStage(c,waiting?"payload_package_waiting":"payload_ready");return waiting?HF_ACT_WAITING:HF_ACT_DONE;
}
typedef int (*CaLineCheck)(void* shot);
static int CaCheckedProjectile(const CaContext* c,uint32_t entity,int friendly,uint32_t type,const float* p,
                               const float* direction,CaLineCheck clear,void* shot)
{
    CaPhase(c,"arguments");CaStage(c,"payload_position_or_direction");if(!CaPosition(p) || !direction)return 0;
    CaPhase(c,"initial_emitter");if(!CaEmitter(c,entity,friendly))return 0;
    CaPhase(c,"arguments");CaStage(c,"payload_direction");
    float d[3],len=0;for(int i=0;i<3;++i){if(!isfinite(direction[i]))return 0;len+=direction[i]*direction[i];}
    len=sqrtf(len);if(!isfinite(len) || len<1e-6f)return 0;for(int i=0;i<3;++i)d[i]=direction[i]/len;
    CaPhase(c,"payload_ready");int ready=CaReady(c,1u,type);if(ready!=HF_ACT_DONE)return ready;
    HfFn_FireProjectile fn=hf_fn_FireProjectile(c->mod);HfProjectileSystem* system=hf_global_ProjectileSystem(c->mod);uint8_t running=0;
    CaPhase(c,"native_dispatch");CaStage(c,"projectile_function_or_system");if(!fn || !system)return 0;
    CaStage(c,"projectile_system_running");if(!CaRead(c,(uintptr_t)system+offsetof(HfProjectileSystem,running),&running,1) || running!=1u)return 0;
    CaPhase(c,"final_emitter");if(!CaEmitter(c,entity,friendly))return 0;
    if (!CaCurrent(c)) return 0;
    /* Loading a package or resolving credit can synchronously change the
     * mission, a target or a friendly's position. Recheck before dispatch. */
    if(clear && (!clear(shot) || !CaCurrent(c)))return 0;
    fn(system,type,p,d,entity,0,0);CaPhase(c,"complete");CaStage(c,"requested");return HF_ACT_REQUESTED;
}
static inline int CaProjectile(const CaContext* c,uint32_t entity,int friendly,uint32_t type,const float* p,const float* direction)
{
    return CaCheckedProjectile(c,entity,friendly,type,p,direction,NULL,NULL);
}
static int CaExplosion(const CaContext* c,uint32_t entity,int friendly,uint32_t type,const float* p)
{
    CaPhase(c,"arguments");CaStage(c,"payload_position");if(!CaPosition(p))return 0;
    CaPhase(c,"initial_emitter");if(!CaEmitter(c,entity,friendly))return 0;
    CaPhase(c,"payload_ready");int ready=CaReady(c,2u,type);if(ready!=HF_ACT_DONE)return ready;
    HfFn_RequestExplosion fn=hf_fn_RequestExplosion(c->mod);HfExplosionQueue* queue=hf_global_ExplosionQueue(c->mod);uint32_t count=256;
    CaPhase(c,"native_dispatch");CaStage(c,"explosion_function_or_queue");if(!fn || !queue)return 0;
    CaStage(c,"explosion_queue_capacity");if(!CaRead(c,(uintptr_t)queue+offsetof(HfExplosionQueue,count),&count,4) || count>=256u)return 0;
    CaPhase(c,"final_emitter");if(!CaEmitter(c,entity,friendly))return 0;
    if (!CaCurrent(c)) return 0;
    (void)fn(queue,p,type,entity,entity,0,0,0,1,0,0,0,0,0,0);CaPhase(c,"complete");CaStage(c,"requested");return HF_ACT_REQUESTED;
}
#endif

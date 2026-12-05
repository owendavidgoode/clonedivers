#ifndef CHAOS_AUTONOMOUS_ATTRIBUTION_H
#define CHAOS_AUTONOMOUS_ATTRIBUTION_H
/* SDK20 named/pinned functions and globals; no new native offsets, hooks or tag writes.
 * Call only from the existing game-thread Tick. Legacy player actions are never called. */
typedef struct CaPayload { uint32_t kind,type,count; uint64_t packages[2]; } CaPayload;
#include "autonomous_payloads.h"
typedef struct CaContext {
    const HfApi* api; HfMod* mod;
    int (*alive)(uint32_t entity,void* user); void* user; uint64_t resource;
} CaContext;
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
/* SDK20's authoritative engine handle index, independently of possibly stale
 * HealthManager rows. This is the named global, not a guessed native offset. */
static int CaCurrentGeneration(const CaContext* c,uint32_t entity)
{
    HfEngineEntityIndex* engine=hf_global_EngineEntityIndex(c->mod);
    uint32_t size=0,index=entity&0x3fffffu;uintptr_t generations=0;uint8_t generation=0;
    return engine && CaRead(c,(uintptr_t)engine+offsetof(HfEngineEntityIndex,size),&size,4) &&
        size>0u && size<=0x400000u && index<size &&
        CaRead(c,(uintptr_t)engine+offsetof(HfEngineEntityIndex,generations),&generations,8) &&
        CaRead(c,generations+index,&generation,1) && generation==(uint8_t)((entity>>22)&0xffu);
}
/* Every payload uses an explicitly selected real actor root, never a weapon chain.
 * Existing live inventory proves NPC roots may have NO Wieldable row or wielder0.
 * Definite absence/zero/self is accepted only after fresh complete descriptor,
 * authority/player/faction checks and the documented native CreditorOf returns0.
 * Unknown maps, inherited wielders and nonzero credit always refuse. */
static int CaEmitter(const CaContext* c,uint32_t entity,int friendly)
{
    if(!CaMission(c) || !entity || entity==UINT32_MAX || entity==0x7fffu ||
       !CaCurrentGeneration(c,entity) || !c->alive(entity,c->user) || c->api->is_authority(c->mod,entity)!=1)return 0;
    HfPlayerManager* players=hf_global_PlayerManager(c->mod);uint32_t count=0;
    if(!players || !CaRead(c,(uintptr_t)players+offsetof(HfPlayerManager,count),&count,4) || !count || count>4u)return 0;
    for(uint32_t i=0;i<count;++i){uint32_t network=0;
        /* SDK PlayerManager documents each Helldiver network id at +3A8+20*i. */
        uint32_t player_life=0;
        if(!CaRead(c,(uintptr_t)players+0x2e0u+0x38u*i,&player_life,4) || player_life!=3u ||
           !CaRead(c,(uintptr_t)players+0x3a8u+0x20u*i,&network,4) || network==0x7fffu)return 0;
        uint32_t avatar=c->api->entity_of_network(c->mod,network);
        if(!avatar || avatar==UINT32_MAX || avatar==entity)return 0;
    }
    HfHealthManager* hm=hf_global_HealthManager(c->mod);uint32_t hi=0,hcount=0;
    uintptr_t descriptors=0,descriptor=0,records=0;uint8_t d[24];uint32_t named=0,life=0;int32_t health=0;uint64_t resource=0;
    if(!hm || !CaHash(c,(uintptr_t)hm+0x1030u,entity,&hi) ||
       !CaRead(c,(uintptr_t)hm+offsetof(HfHealthManager,count),&hcount,4) || hi>=hcount || hcount>1048576u ||
       !CaRead(c,(uintptr_t)hm+offsetof(HfHealthManager,descriptors),&descriptors,8) ||
       !CaRead(c,descriptors+(uintptr_t)hi*8u,&descriptor,8) || !CaRead(c,descriptor,d,24) ||
       !CaRead(c,(uintptr_t)hm+offsetof(HfHealthManager,records),&records,8))return 0;
    memcpy(&resource,d,8);memcpy(&named,d+8,4);
    if(named!=entity || resource!=c->resource || resource==0x4d1c334d294dfa97ULL || !(d[20]&1u) ||
       !CaRead(c,records+(uintptr_t)hi*0x1b8u+0x14u,&health,4) ||
       !CaRead(c,records+(uintptr_t)hi*0x1b8u+0x19cu,&life,4) || health<=0 || life!=0u)return 0;
    HfWieldableManager* wm=hf_global_WieldableManager(c->mod);HfTagManager* tm=hf_global_TagManager(c->mod);HfFactionManager* fm=hf_global_FactionManager(c->mod);
    uint32_t wi=0,ti=0,fi=0,wielder=0,mask=0;uintptr_t wielders=0,tags=0,masks=0;uint64_t tag=0;
    if(!wm || !tm || !fm)return 0;
    int wieldable=CaHashQuery(c,(uintptr_t)wm+0x18u,entity,&wi);
    if(wieldable<0 || wi>=1048576u)return 0;
    if(wieldable==1 && (!CaRead(c,(uintptr_t)wm+offsetof(HfWieldableManager,wielders),&wielders,8) ||
       !CaRead(c,wielders+(uintptr_t)wi*4u,&wielder,4) || (wielder!=0u && wielder!=entity)))return 0;
    if(!CaHash(c,(uintptr_t)tm+0x18u,entity,&ti) || ti>=1048576u ||
       !CaRead(c,(uintptr_t)tm+offsetof(HfTagManager,tags),&tags,8) ||
       !CaRead(c,tags+(uintptr_t)ti*8u,&tag,8) ||
       !CaHash(c,(uintptr_t)fm+0x12050u,entity,&fi) || fi>=1048576u ||
       !CaRead(c,(uintptr_t)fm+offsetof(HfFactionManager,masks),&masks,8) ||
       !CaRead(c,masks+(uintptr_t)fi*4u,&mask,4))return 0;
    if(friendly ? !(mask&1u) : ((mask&1u) || !(mask&0xeu)))return 0;
    HfFn_CreditorOf creditor=hf_fn_CreditorOf(c->mod);
    if(!creditor || creditor(NULL,entity)!=0u)return 0;
    /* Tag is observed, not manufactured. Native zero credit is mandatory even
     * for an actor with NO_KILL_CREDIT; never infer peer credit from faction. */
    (void)tag;
    return CaCurrentGeneration(c,entity) && c->alive(entity,c->user) && c->api->is_authority(c->mod,entity)==1;
}
static int CaPosition(const float* p)
{if(!p)return 0;for(int i=0;i<3;++i)if(!isfinite(p[i]) || fabsf(p[i])>100000.0f)return 0;return 1;}
static int CaReady(const CaContext* c,uint32_t kind,uint32_t type)
{
    const CaPayload* payload=NULL;
    for(unsigned i=0;i<sizeof ca_payloads/sizeof ca_payloads[0];++i)
        if(ca_payloads[i].kind==kind && ca_payloads[i].type==type){payload=&ca_payloads[i];break;}
    if(!payload)return 0;
    HfLiveValue v;memset(&v,0,sizeof v);
    const HfField projectile=HF_FIELD(ProjectileSettings,type);
    const HfField explosion=HF_FIELD(ExplosionSettings,damage);
    /* get_live resolves the requested vanilla row by identity; added-row getters do not. */
    if(!c->api->get_live(c->mod,type,kind==1u?&projectile:&explosion,&v) ||
       v.now.type!=HF_TYPE_U32 || !isfinite(v.now.number) || v.now.number<0 || v.now.number>4294967295.0 ||
       (kind==1u && v.now.number!=(double)type))return 0;
    int waiting=0;
    for(uint32_t i=0;i<payload->count;++i){int state=c->api->load_package(c->mod,payload->packages[i]);
        if(state==0)return 0;if(state!=HF_PACKAGE_RESIDENT)waiting=1;
    }return waiting?HF_ACT_WAITING:HF_ACT_DONE;
}
static int CaProjectile(const CaContext* c,uint32_t entity,int friendly,uint32_t type,const float* p,const float* direction)
{
    if(!CaPosition(p) || !direction || !CaEmitter(c,entity,friendly))return 0;
    float d[3],len=0;for(int i=0;i<3;++i){if(!isfinite(direction[i]))return 0;len+=direction[i]*direction[i];}
    len=sqrtf(len);if(!isfinite(len) || len<1e-6f)return 0;for(int i=0;i<3;++i)d[i]=direction[i]/len;
    int ready=CaReady(c,1u,type);if(ready!=HF_ACT_DONE)return ready;
    HfFn_FireProjectile fn=hf_fn_FireProjectile(c->mod);HfProjectileSystem* system=hf_global_ProjectileSystem(c->mod);uint8_t running=0;
    if(!fn || !system || !CaRead(c,(uintptr_t)system+offsetof(HfProjectileSystem,running),&running,1) || running!=1u || !CaEmitter(c,entity,friendly))return 0;
    fn(system,type,p,d,entity,0,0);return HF_ACT_REQUESTED;
}
static int CaExplosion(const CaContext* c,uint32_t entity,int friendly,uint32_t type,const float* p)
{
    if(!CaPosition(p) || !CaEmitter(c,entity,friendly))return 0;
    int ready=CaReady(c,2u,type);if(ready!=HF_ACT_DONE)return ready;
    HfFn_RequestExplosion fn=hf_fn_RequestExplosion(c->mod);HfExplosionQueue* queue=hf_global_ExplosionQueue(c->mod);uint32_t count=256;
    if(!fn || !queue || !CaRead(c,(uintptr_t)queue+offsetof(HfExplosionQueue,count),&count,4) || count>=256u || !CaEmitter(c,entity,friendly))return 0;
    /* Zero is the documented 'no creditor peer'; the two entity arguments are REAL,
     * freshly validated and NEVER zero/invalid/local-avatar fallback. */
    (void)fn(queue,p,type,entity,entity,0,0,0,1,0,0,0,0,0,0);return HF_ACT_REQUESTED;
}
#endif

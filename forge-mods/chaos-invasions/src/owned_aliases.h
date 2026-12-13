/* Experimental SDK17 aliases, bounded process-lifetime identity/accounting.
 * No native offsets/calls. Native appended-row lookup lives in the existing C reader. */
#ifndef CD_OWNED_ALIASES_H
#define CD_OWNED_ALIASES_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "hellforge_content.h"
#define CD_ALIAS_N 36
#define CD_ALIAS_PER_FACTION 32
#define CD_ALIAS_TOTAL 64
#define CD_ALIAS_IDENTITIES 4096
/* One 25k-issue D12 mission plus unrelated prebirth deaths must fit.
 * No growth, reuse or hash-only matching. Saturation still closes admission. */
#define CD_ALIAS_DEATH_SLOTS 65536u
#define CD_ALIAS_DEATH_LIMIT 49152u
#define CD_ALIAS_COMPACT_AT 768u
typedef struct CdAliasIdentity {uint32_t entity;uint8_t faction,status,seen_alive,detached;uint64_t update;} CdAliasIdentity;
typedef struct CdAliasPool {
    int initialized,enabled,blocked,ambiguous;
    uint64_t resources[CD_ALIAS_N];
    uintptr_t rows[CD_ALIAS_N];
    /* Definition pointers must survive for the loader process lifetime. */
    HfEntityDef no_credit_definitions[CD_ALIAS_N];
    unsigned pending[3],planned_pending[3],original_uncertain[3],issued,identity_count,death_count;
    unsigned stale_births,stale_health,stale_kills;
    uint32_t deaths[CD_ALIAS_DEATH_SLOTS];
    uint8_t terminal_family[CD_ALIAS_DEATH_SLOTS]; /* 0 unknown, else faction + 1 */
    CdAliasIdentity identities[CD_ALIAS_IDENTITIES];
} CdAliasPool;
#include "owned_alias_specs.h"
static const char* const kCdAliasGroups[3]={"clonedivers/chaos/v34/private_bots","clonedivers/chaos/v34/private_squids","clonedivers/chaos/v34/private_bugs"};
/* Supported fields only; native mark1 and0 are both non-2 under reviewed readers.
 * The actual live base row must still match this capture before ownership use. */
static inline int CdAliasRowMatches(const uint8_t row[128],const CdAliasSpec* spec,int alias){
    uint64_t resource=0;unsigned size=0,mark=0,cap=0,death0=0,death1=0;float cost=0,budget=0;
    memcpy(&resource,row+8,8);memcpy(&size,row+0x10,4);memcpy(&mark,row+0x14,4);memcpy(&cap,row+0x18,4);
    memcpy(&death0,row+0x1c,4);memcpy(&death1,row+0x28,4);memcpy(&cost,row+0x20,4);memcpy(&budget,row+0x24,4);
    if((!alias && resource!=spec->base) || size!=spec->size || mark!=(alias?0u:spec->mark) || cap!=spec->cap || death0 || death1 ||
       cost!=spec->cost || budget!=spec->budget || memcmp(row+0x2c,spec->weights,44) ||
       memcmp(row+0x58,spec->tag_hashes,16) || row[0x78]!=spec->always_loaded)return 0;
    for(unsigned at=0x68;at<0x78;at+=4){uint32_t tag=0;memcpy(&tag,row+at,4);if(tag)return 0;}return 1;
}
/* Same published loader Murmur64A identity algorithm; pure bytes, no game access. */
static inline uint64_t CdAliasHash(const char* key){
    size_t n=strlen(key),whole=n/8*8;const uint64_t m=0xc6a4a7935bd1e995ull;uint64_t h=n*m;
    for(size_t i=0;i<whole;i+=8){uint64_t k;memcpy(&k,key+i,8);k*=m;k^=k>>47;h=(h^(k*m))*m;}
    if(whole!=n){uint64_t tail=0;for(size_t i=n;i>whole;--i)tail=(tail<<8)|(uint8_t)key[i-1];h=(h^tail)*m;}
    h^=h>>47;h*=m;return h^(h>>47);
}
static inline int CdAliasFamily(const CdAliasPool* p,uint64_t resource){
    if(!resource)return -1;for(int i=0;i<CD_ALIAS_N;++i)if(p->resources[i] && p->resources[i]==resource)return i%3;return -1;
}
static inline int CdAliasFind(const CdAliasPool* p,uint32_t entity){
    if(p->identity_count>CD_ALIAS_IDENTITIES)return -1;
    for(unsigned i=0;i<p->identity_count;++i)if(p->identities[i].entity==entity)return (int)i;return -1;
}
static inline unsigned CdAliasKnown(const CdAliasPool* p,int faction){
    if(p->identity_count>CD_ALIAS_IDENTITIES)return UINT32_MAX;
    /* Compare status and family together. Detached rows are still charged
     * and all bytes are read from the current pool on every decision. */
    if(faction<0 || faction>UINT8_MAX)return 0;
    const unsigned wanted=(1u<<8)|(unsigned)faction;
    unsigned n=0;
    for(unsigned i=0;i<p->identity_count;++i){
        const CdAliasIdentity* e=&p->identities[i];
        unsigned key=((unsigned)e->status<<8)|e->faction;
        n+=(key==wanted);
    }
    return n;
}
static inline unsigned CdAliasOutstanding(const CdAliasPool* p){
    if(p->identity_count>CD_ALIAS_IDENTITIES)return UINT32_MAX;
    /* One pass instead of three. Match the legacy sum of families 0..2,
     * including its treatment of invalid family values. */
    unsigned live=0;
    for(unsigned i=0;i<p->identity_count;++i){
        const CdAliasIdentity* e=&p->identities[i];
        live+=(e->status==1) & (e->faction<3);
    }
    uint64_t n=(uint64_t)live+p->pending[0]+p->pending[1]+p->pending[2];
    return n>UINT32_MAX?UINT32_MAX:(unsigned)n;
}
/* Fold the generation into the starting bucket. Always compare the full EID. */
static inline unsigned CdAliasDeathSlot(const CdAliasPool* p,uint32_t entity){
    unsigned at=((entity^(entity>>16))*2654435761u)&(CD_ALIAS_DEATH_SLOTS-1u);
    for(unsigned i=0;i<CD_ALIAS_DEATH_SLOTS;++i){
        unsigned slot=(at+i)&(CD_ALIAS_DEATH_SLOTS-1u);
        if(!p->deaths[slot] || p->deaths[slot]==entity)return slot;
    }
    return CD_ALIAS_DEATH_SLOTS;
}
static inline int CdAliasDeathSeen(const CdAliasPool* p,uint32_t entity){
    unsigned slot=CdAliasDeathSlot(p,entity);
    return slot==CD_ALIAS_DEATH_SLOTS || p->deaths[slot]==entity;
}
/* Reduce the hot identity scan only after an authoritative death. The exact
 * retired ID and its family remain searchable for the process lifetime. */
static inline void CdAliasCompactTerminal(CdAliasPool* p,int boundary){
    if((!boundary && p->identity_count<CD_ALIAS_COMPACT_AT) || p->identity_count>CD_ALIAS_IDENTITIES)return;
    unsigned kept=0;
    for(unsigned i=0;i<p->identity_count;++i){
        CdAliasIdentity* id=&p->identities[i];
        /* Reuse the boundary walk. Only discard redundant terminal rows,
         * never detached commitments or incomplete identity evidence. */
        if(boundary && id->status==1){id->detached=1;id->seen_alive=0;}
        if(id->status==2 && !id->detached && id->faction<3 && id->entity && id->entity!=UINT32_MAX){
            unsigned slot=CdAliasDeathSlot(p,id->entity);
            if(slot<CD_ALIAS_DEATH_SLOTS && p->deaths[slot]==id->entity &&
               p->terminal_family[slot]==id->faction+1)continue;
        }
        if(kept!=i)p->identities[kept]=*id;
        ++kept;
    }
    p->identity_count=kept;
}
static inline void CdAliasDeath(CdAliasPool* p,uint32_t entity){
    if(!entity || entity==UINT32_MAX || (!p->enabled && !p->issued))return;
    int found=CdAliasFind(p,entity);
    /* The SDK kill contains no originating mission. Never use a later
     * world's event to discharge an earlier world's capacity. */
    if(found>=0 && p->identities[found].detached){++p->stale_kills;return;}
    if(found<0 && !p->pending[0] && !p->pending[1] && !p->pending[2])return;
    unsigned slot=CdAliasDeathSlot(p,entity);
    if(slot==CD_ALIAS_DEATH_SLOTS){p->blocked=1;return;}
    if(p->deaths[slot]==entity)return;
    if(p->death_count>=CD_ALIAS_DEATH_LIMIT){p->blocked=1;return;}
    p->deaths[slot]=entity;
    ++p->death_count;
    if(found>=0){
        p->identities[found].status=2;
        p->terminal_family[slot]=(uint8_t)(p->identities[found].faction+1);
        CdAliasCompactTerminal(p,0);
    }
}
/* A zero/uninitialized first health record is not terminal evidence. */
static inline void CdAliasHealth(CdAliasPool* p,uint32_t entity,int32_t hp,uint32_t life){
    int found=CdAliasFind(p,entity);if(found<0 || p->identities[found].status!=1)return;
    if(p->identities[found].detached){++p->stale_health;return;}
    if(hp>0 && life<2u)p->identities[found].seen_alive=1;
    else if(p->identities[found].seen_alive)CdAliasDeath(p,entity);
}
static inline void CdAliasBoundary(CdAliasPool* p){
    /* Ordinary state boundary is not cancellation: all process debt stays.
     * Only current-observation planned promises reset, never safety commitments. */
    if(p->identity_count>CD_ALIAS_IDENTITIES)p->blocked=1;
    else CdAliasCompactTerminal(p,1);
    memset(p->planned_pending,0,sizeof p->planned_pending);
    memset(p->rows,0,sizeof p->rows);
}
static inline int CdAliasCanReserve(const CdAliasPool* p,int f){
    for(int i=0;i<3;++i)if(p->pending[i]>CD_ALIAS_TOTAL || p->planned_pending[i]>p->pending[i] || p->original_uncertain[i]>2u)return 0;
    if(p->original_uncertain[0]+p->original_uncertain[1]+p->original_uncertain[2]>4u)return 0;
    return f>=0 && f<3 && p->enabled && !p->blocked && !p->ambiguous &&
        p->identity_count<CD_ALIAS_IDENTITIES && p->death_count<CD_ALIAS_DEATH_LIMIT &&
        p->pending[f]+CdAliasKnown(p,f)+2u*p->original_uncertain[f]<CD_ALIAS_PER_FACTION &&
        CdAliasOutstanding(p)+2u*(p->original_uncertain[0]+p->original_uncertain[1]+p->original_uncertain[2])<CD_ALIAS_TOTAL;
}
static inline int CdAliasReserve(CdAliasPool* p,int f){
    if(!CdAliasCanReserve(p,f))return 0;++p->pending[f];++p->planned_pending[f];++p->issued;return 1;
}
/* Proof-limited rollback: only the exact untouched reservation whose wrapper
 * reports native constructor NOT entered. Never use after native NULL/timeout. */
typedef struct CdAliasUnissuedCheckpoint {unsigned pending,planned,issued,identities,deaths;} CdAliasUnissuedCheckpoint;
static inline CdAliasUnissuedCheckpoint CdAliasCheckpoint(const CdAliasPool* p,int f){
    CdAliasUnissuedCheckpoint c={p->pending[f],p->planned_pending[f],p->issued,p->identity_count,p->death_count};return c;
}
static inline int CdAliasCancelUnissued(CdAliasPool* p,int f,CdAliasUnissuedCheckpoint c,int entered){
    if(entered || f<0 || f>=3 || p->pending[f]!=c.pending+1 ||
       p->planned_pending[f]!=c.planned+1 || p->issued!=c.issued+1 ||
       p->identity_count!=c.identities || p->death_count!=c.deaths)return 0;
    --p->pending[f];--p->planned_pending[f];--p->issued;return 1;
}
/* D12 reuses the same producer identities with its existing560/420 policy,
 * never changing the normal64/32 admission function above. */
/* A D12 decision uses every faction. Take one local count of the exact
 * process commitments, including detached actors. Never carry it past a
 * call that could deliver a birth, death or owner change. */
static inline unsigned CdAliasD12Counts(const CdAliasPool* p,unsigned known[3]){
    known[0]=known[1]=known[2]=0;
    if(p->identity_count>CD_ALIAS_IDENTITIES)return UINT32_MAX;
    /* One reduction with independent 16-bit family lanes. Even a full
     * 4096-row pool cannot overflow into a neighbouring count. */
    _Static_assert(CD_ALIAS_IDENTITIES<=UINT16_MAX,"family count overflow");
    static const uint64_t weight[3]={1u,UINT64_C(1)<<16,UINT64_C(1)<<32};
    uint64_t lanes=0;int invalid=0;
    for(unsigned i=0;i<p->identity_count;++i){
        const CdAliasIdentity* e=&p->identities[i];
        if(e->status!=1)continue;
        if(e->faction>=3){invalid=1;break;}
        lanes+=weight[e->faction];
    }
    known[0]=(uint16_t)lanes;known[1]=(uint16_t)(lanes>>16);known[2]=(uint16_t)(lanes>>32);
    if(invalid)return UINT32_MAX;
    uint64_t n=0;
    for(int f=0;f<3;++f)n+=(uint64_t)p->pending[f]+known[f];
    return n>UINT32_MAX?UINT32_MAX:(unsigned)n;
}
static inline int CdAliasCanReserveD12(const CdAliasPool* p,int f,unsigned total,unsigned faction){
    if(!total || total>560u || !faction || faction>420u || f<0 || f>=3)return 0;
    for(int i=0;i<3;++i)if(p->pending[i]>total || p->planned_pending[i]>p->pending[i] || p->original_uncertain[i]>2u)return 0;
    unsigned variants=p->original_uncertain[0]+p->original_uncertain[1]+p->original_uncertain[2];
    if(variants>4u || !p->enabled || p->blocked || p->ambiguous ||
       p->identity_count>=CD_ALIAS_IDENTITIES || p->death_count>=CD_ALIAS_DEATH_LIMIT)return 0;
    unsigned known[3],outstanding=CdAliasD12Counts(p,known);
    return (uint64_t)outstanding+2u*variants<total &&
        (uint64_t)p->pending[f]+known[f]+2u*p->original_uncertain[f]<faction;
}
static inline int CdAliasReserveD12(CdAliasPool* p,int f,unsigned total,unsigned faction){
    if(!CdAliasCanReserveD12(p,f,total,faction))return 0;++p->pending[f];++p->planned_pending[f];++p->issued;return 1;
}
/* Only a first authoritative known-alias birth enters here. Full EID tombstones
 * never expire or overwrite; late/dead/reused identities do not release credit. */
static inline int CdAliasBirth(CdAliasPool* p,int f,uint32_t entity,uint64_t update){
    if(f<0 || f>=3 || !entity || entity==UINT32_MAX)return -1;
    int old=CdAliasFind(p,entity);
    if(old>=0){
        if((int)p->identities[old].faction!=f){p->blocked=1;return -1;}
        if(p->identities[old].detached){++p->stale_births;return -1;}
        return p->identities[old].status==1?0:-1;
    }
    unsigned slot=CdAliasDeathSlot(p,entity);
    if(slot==CD_ALIAS_DEATH_SLOTS){p->blocked=1;return -1;}
    if(p->deaths[slot]){
        if(p->terminal_family[slot]!=f+1)p->blocked=1;
        return -1;
    }
    if(p->identity_count>=CD_ALIAS_IDENTITIES){p->blocked=1;return -1;}
    CdAliasIdentity* e=&p->identities[p->identity_count++];memset(e,0,sizeof *e);e->entity=entity;e->faction=(uint8_t)f;e->status=1;e->update=update;
    if(p->pending[f]){--p->pending[f];if(p->planned_pending[f])--p->planned_pending[f];}else p->blocked=1; /* unexpected actor still counts */
    return 1;
}
static inline int CdAliasRegister(CdAliasPool* p,const HfApi* api,HfMod* mod){
    if(p->initialized){if(p->issued)p->ambiguous=1;return p->enabled && !p->ambiguous;}
    p->initialized=1;
    if(!api || api->version<17 || api->size<offsetof(HfApi,add_enemy)+sizeof api->add_enemy || !api->register_entity || !api->add_enemy)return 0;
    const uint32_t factions[3]={HF_ENEMY_AUTOMATONS,HF_ENEMY_ILLUMINATE,HF_ENEMY_TERMINIDS};
    for(int i=0;i<CD_ALIAS_N;++i){
        int f=i%3;const CdAliasSpec* spec=&kCdAliasSpecs[i];
        /* These existing private actor aliases are never player call-in bases.
         * register_entity owns TagComponentData before adding the tag. */
        static const uint64_t no_credit[]={HF_TAG_NO_KILL_CREDIT,0};
        HfEntityDef* entity=&p->no_credit_definitions[i];
        memset(entity,0,sizeof *entity);entity->size=sizeof *entity;
        entity->base=spec->base;entity->name=kCdAliasNames[i];entity->add_tags=no_credit;
        p->resources[i]=api->register_entity(mod,entity);
        if(!p->resources[i] || p->resources[i]!=CdAliasHash(kCdAliasNames[i])){p->blocked=1;return 0;}
        HfEnemy enemy;memset(&enemy,0,sizeof enemy);enemy.size=sizeof enemy;enemy.name=kCdAliasNames[i];enemy.unit=p->resources[i];enemy.factions=factions[f];enemy.group=kCdAliasGroups[f];
        for(int d=0;d<HF_ENEMY_LEVELS;++d)enemy.weights[d]=spec->weights[d];
        enemy.cost=spec->cost;enemy.budget=spec->budget;enemy.size_class=spec->size;enemy.alive_cap=spec->cap;
        enemy.flags=spec->always_loaded?HF_ENEMY_ALWAYS_LOADED:0u;
        for(int t=0;t<4;++t)enemy.with_tags[t]=spec->tags[t];
        if(api->add_enemy(mod,&enemy)!=0){p->blocked=1;return 0;}
    }
    p->enabled=1;return 1;
}
#endif

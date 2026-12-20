#include <math.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hellforge_mod.h"
#include "hellforge_components.h"
#include "../src/autonomous_emitters.h"
static unsigned checks,projectiles,explosions,legacy_calls,loads;
static unsigned trace_hash=2166136261u,trace_reads,trace_case;
static void trace_event(unsigned kind,unsigned value){trace_hash=(trace_hash^kind)*16777619u;trace_hash=(trace_hash^value)*16777619u;}
static void trace_name(unsigned kind,const char* name){while(*name)trace_event(kind,(unsigned char)*name++);}
static void trace_dump(void){printf("TRACE case=%u reads=%u hash=%08x nativeP=%u nativeE=%u legacy=%u loads=%u\n",trace_case,trace_reads,trace_hash,projectiles,explosions,legacy_calls,loads);}

static uint64_t creditor_peer; static int missing_creditor;
#define CHECK(x) do{++checks;if(!(x)){printf("FAIL %d %s\n",__LINE__,#x);exit(1);}}while(0)
static HfApi api;
static struct {const HfApi* api;} mod={&api};
#define MOD ((HfMod*)&mod)
static const uint32_t eid=0x400023u;
static HfHealthManager health;
static HfEngineEntityIndex engine_index;static uint8_t generations[64];
static HfWieldableManager wieldable;
static HfTagManager tags;
static HfFactionManager faction;
static HfExplosionQueue queue;
static HfProjectileSystem system_object;
static uint8_t players[0x500],record[0x1b8],descriptor[24];
static uintptr_t descriptors[1];
static uint32_t h_buckets[8][2],w_buckets[8][2],t_buckets[8][2],f_buckets[8][2];
static uint32_t wielder,mask,role,state,authority,player_entity;
static uint64_t tag;
static int alive,package_state,missing_function,missing_global,read_failure,wrong_row,mutate_lookup;
static uintptr_t cells[8];
static struct {uint32_t source,owner,type;uint64_t creditor;float direction[3];} last;
static void put(void* p,size_t at,const void* v,size_t n){memcpy((uint8_t*)p+at,v,n);}
static int rd(uintptr_t at,void* out,size_t n){trace_event(1,(unsigned)n);++trace_reads;if(read_failure)return 1;memcpy(out,(void*)at,n);return 0;}
static const char* build(void){trace_event(2,0);return "25480438";}
static uint32_t game_state(HfMod* m){(void)m;trace_event(3,state);return state;}
static void session(HfMod* m,HfSession* s){(void)m;trace_event(4,role);s->role=role;}
static int auth(HfMod* m,uint32_t entity){(void)m;trace_event(5,entity);return entity==eid?(int)authority:-1;}
static uint32_t from_network(HfMod* m,uint32_t net){(void)m;trace_event(6,net);return player_entity;}
static int generation(uint32_t entity,void* user){(void)user;trace_event(7,entity);return alive&&entity==eid;}
static int load(HfMod* m,uint64_t pkg){(void)m;trace_event(8,(unsigned)pkg);CHECK(pkg!=0);++loads;return package_state;}
static int ship_package_state, imperial_load;
static int ship_load(HfMod* m, uint64_t pkg)
{
    CHECK(pkg == ((imperial_load && (loads & 1u)) ? CA_GREEN_PACKAGE : CA_SAI_PACKAGE));
    int result = load(m, pkg);
    return pkg == CA_GREEN_PACKAGE ? ship_package_state : result;
}
static int get_live(HfMod* m,HfRef target,const HfField* field,HfLiveValue* v){
    (void)m;trace_event(9,(unsigned)target);v->now.type=HF_TYPE_U32;v->now.number=wrong_row?999.0:(strcmp(field->component,"ProjectileSettings")==0?(double)target:450.0);return wrong_row?0:HF_APPLIES_NOW;
}
static uintptr_t global(HfMod* m,const char* name){
    (void)m;trace_name(10,name);if(missing_global)return 0;
    const char* names[]={"PlayerManager","HealthManager","WieldableManager","TagManager","FactionManager","ExplosionQueue","ProjectileSystem","EngineEntityIndex"};
    for(unsigned i=0;i<8;++i)if(!strcmp(name,names[i]))return (uintptr_t)&cells[i];return 0;
}
static void fire(void* sys,uint32_t type,const float* p,const float* d,uint32_t entity,uint32_t zero,uint64_t zero2){
    CHECK(sys==&system_object);CHECK(p!=NULL&&zero==0&&zero2==0);++projectiles;last.source=entity;last.type=type;memcpy(last.direction,d,12);
}
static uint64_t blast(void* q,const float* p,uint32_t type,uint32_t source,uint32_t owner,uint64_t creditor,uint64_t a7,uint64_t a8,uint64_t a9,uint64_t a10,uint64_t a11,uint64_t a12,uint64_t a13,uint64_t a14,uint64_t a15){
    CHECK(q==&queue&&p);CHECK(a7==0&&a8==0&&a9==1&&a10==0&&a11==0&&a12==0&&a13==0&&a14==0&&a15==0);++explosions;last.source=source;last.owner=owner;last.creditor=creditor;last.type=type;return 1;
}
static uint64_t credit(void* unused,uint32_t owner){trace_event(12,owner);CHECK(unused==NULL&&owner==eid);return creditor_peer;}
static uintptr_t function(HfMod* m,const char* name){
    (void)m;trace_name(11,name);if(missing_function)return 0;if(mutate_lookup && strcmp(name,"CreditorOf")){if(mutate_lookup==1)creditor_peer=1;else if(mutate_lookup==2){uint64_t changed=0xdeadbeef;put(descriptor,0,&changed,8);}else if(mutate_lookup==3)player_entity=eid;else generations[eid&0x3fffff]=2;}
    if(!strcmp(name,"CreditorOf"))return missing_creditor?0:(uintptr_t)credit;
    if(!strcmp(name,"FireProjectile"))return (uintptr_t)fire;
    if(!strcmp(name,"RequestExplosion"))return (uintptr_t)blast;return 0;
}
static int legacy_projectile(HfMod* m,uint32_t type,const float* p,const float* d){(void)m;(void)type;(void)p;(void)d;++legacy_calls;return HF_ACT_REQUESTED;}
static int legacy_explosion(HfMod* m,uint32_t type,const float* p){(void)m;(void)type;(void)p;++legacy_calls;return HF_ACT_REQUESTED;}
static void hash(void* manager,size_t offset,uint32_t buckets[8][2]){
    memset(buckets,0,sizeof(uint32_t)*16);buckets[eid%8][0]=eid;buckets[eid%8][1]=0;
    uintptr_t address=(uintptr_t)buckets;uint32_t cap=8,empty=0,mult=1;
    put(manager,offset,&address,8);put(manager,offset+8,&cap,4);put(manager,offset+12,&empty,4);put(manager,offset+16,&mult,4);
}
static CaContext reset(void){
    if(trace_case)trace_dump();++trace_case;trace_hash=2166136261u;trace_reads=0;
    memset(&health,0,sizeof health);memset(&wieldable,0,sizeof wieldable);memset(&tags,0,sizeof tags);memset(&faction,0,sizeof faction);memset(players,0,sizeof players);memset(record,0,sizeof record);memset(descriptor,0,sizeof descriptor);memset(&last,0,sizeof last);
    uint32_t one=1,net=42,live=3;put(players,offsetof(HfPlayerManager,count),&one,4);put(players,0x3a8,&net,4);put(players,0x2e0,&live,4);
    uint64_t resource=0x12345678;put(descriptor,0,&resource,8);put(descriptor,8,&eid,4);descriptor[20]=1;int32_t hp=100;put(record,0x14,&hp,4);
    descriptors[0]=(uintptr_t)descriptor;health.count=1;health.descriptors=descriptors;health.records=record;hash(&health,0x1030,h_buckets);
    wielder=eid;wieldable.wielders=&wielder;hash(&wieldable,0x18,w_buckets);
    tag=HF_TAG_NO_KILL_CREDIT;tags.tags=&tag;hash(&tags,0x18,t_buckets);
    mask=1;faction.masks=&mask;hash(&faction,0x12050,f_buckets);
    cells[0]=(uintptr_t)players;cells[1]=(uintptr_t)&health;cells[2]=(uintptr_t)&wieldable;cells[3]=(uintptr_t)&tags;cells[4]=(uintptr_t)&faction;cells[5]=(uintptr_t)&queue;cells[6]=(uintptr_t)&system_object;cells[7]=(uintptr_t)&engine_index;
    memset(&engine_index,0,sizeof engine_index);memset(generations,0,sizeof generations);engine_index.size=64;engine_index.generations=generations;generations[eid&0x3fffff]=(uint8_t)(eid>>22);
    memset(&queue,0,sizeof queue);memset(&system_object,0,sizeof system_object);system_object.running=1;
    role=HF_SESSION_SOLO;state=HF_STATE_MISSION;authority=1;player_entity=999;alive=1;creditor_peer=0;missing_creditor=0;package_state=HF_PACKAGE_RESIDENT;missing_function=missing_global=read_failure=wrong_row=mutate_lookup=0;
    api=(HfApi){0};api.size=sizeof api;api.version=20;api.read=rd;api.build_id=build;api.game_state=game_state;api.session=session;api.is_authority=auth;api.entity_of_network=from_network;api.load_package=load;api.get_live=get_live;api.global=global;api.function=function;api.spawn_projectile=legacy_projectile;api.spawn_explosion=legacy_explosion;
    projectiles=explosions=legacy_calls=loads=0;
#ifdef CA_DIAGNOSTIC_CONTEXT
    return (CaContext){&api,MOD,generation,NULL,0x12345678ULL,NULL,NULL,0};
#else
    return (CaContext){&api,MOD,generation,NULL,0x12345678ULL};
#endif
}
static int admitted(uint32_t entity,uint64_t resource,int friendly,void* user){(void)friendly;(void)user;return entity==eid&&resource==0x12345678ULL;}
static uint64_t mission_epoch;
static uint64_t current_mission(void) { return mission_epoch; }
static int retire_on_load(HfMod* m, uint64_t id)
{
    ++mission_epoch;
    return load(m, id);
}

static void test_resident_packages(void)
{
    const float p[3] = {1,2,3}, d[3] = {0,3,4};
    CaPackageScope scope = {current_mission,0,NULL,NULL,0};
    CaContext c = reset();
    c.packages = &scope;
    c.epoch = ++mission_epoch;
    api.load_package = retire_on_load;
    int late_fire = CaProjectile(&c, eid, 1, 236, p, d);
    c.epoch = mission_epoch;
    int late_fx = CaExplosion(&c, eid, 1, 43, p);
    unsigned stale = projectiles + explosions;

    c = reset();
    c.packages = &scope;
    c.epoch = ++mission_epoch;
    unsigned accepted = 0;
    for (unsigned i = 0; i < 128; ++i)
        accepted += CaProjectile(&c, eid, 1, 236, p, d) == HF_ACT_REQUESTED;
    printf("RESIDENCY retired=%u accepted=%u loads=%u\n", stale, accepted, loads);
    CHECK(!late_fire && !late_fx && !stale);
    CHECK(accepted == 128 && projectiles == 128 && loads == 1);
    /* Only successful package loads are remembered. Live settings and
     * source ownership still have to agree on every single request. */
    wrong_row = 1;
    CHECK(!CaProjectile(&c, eid, 1, 236, p, d));
    wrong_row = 0;
    creditor_peer = 1;
    CHECK(!CaProjectile(&c, eid, 1, 236, p, d));
    creditor_peer = 0;
    CHECK(projectiles == 128 && loads == 1);
    CHECK(CaExplosion(&c, eid, 1, 43, p) == HF_ACT_REQUESTED && loads == 2);
    ++mission_epoch;
    CHECK(!CaProjectile(&c, eid, 1, 236, p, d) && loads == 2);
    c.epoch = mission_epoch;
    package_state = 0;
    CHECK(!CaProjectile(&c, eid, 1, 236, p, d) && loads == 3);
    package_state = HF_PACKAGE_LOADING;
    CHECK(CaProjectile(&c, eid, 1, 236, p, d) == HF_ACT_WAITING && loads == 4);
    package_state = HF_PACKAGE_RESIDENT;
    CHECK(CaProjectile(&c, eid, 1, 236, p, d) == HF_ACT_REQUESTED && loads == 5);
    CHECK(CaProjectile(&c, eid, 1, 236, p, d) == HF_ACT_REQUESTED && loads == 5);
    CHECK(projectiles == 130 && explosions == 1 && !legacy_calls);
}
static void test_ship_packages(void)
{
    const float p[3]={1,2,3},d[3]={0,3,4};
    CaPackageScope scope={current_mission,0,NULL,NULL,0};
    CaContext c=reset();
    c.packages=&scope;
    c.epoch=++mission_epoch;
    api.load_package=ship_load;
    ca_imperial_bolt.type=412;
    ca_republic_bolt.type=413;
    CHECK(!CaProjectile(&c,eid,1,414,p,d) && !CaExplosion(&c,eid,1,413,p) && !loads);
    imperial_load=1;
    ship_package_state=HF_PACKAGE_LOADING;
    CHECK(CaProjectile(&c,eid,1,412,p,d)==HF_ACT_WAITING && loads==2 && !projectiles);
    ship_package_state=0;
    CHECK(!CaProjectile(&c,eid,1,412,p,d) && loads==4 && !projectiles);
    ship_package_state=HF_PACKAGE_RESIDENT;
    CHECK(CaProjectile(&c,eid,1,412,p,d)==HF_ACT_REQUESTED && loads==6 && last.type==412);
    imperial_load=0;
    ship_package_state=0; /* The Republic must be independent of the E-Web loadout. */
    package_state=HF_PACKAGE_LOADING;
    CHECK(CaProjectile(&c,eid,1,413,p,d)==HF_ACT_WAITING && loads==7 && projectiles==1);
    package_state=0;
    CHECK(!CaProjectile(&c,eid,1,413,p,d) && loads==8 && projectiles==1);
    package_state=HF_PACKAGE_RESIDENT;
    CHECK(CaProjectile(&c,eid,1,413,p,d)==HF_ACT_REQUESTED && loads==9 &&
          last.type==413 && last.source==eid && projectiles==2);
    CHECK(CaProjectile(&c,eid,1,413,p,d)==HF_ACT_REQUESTED && loads==9);
    CHECK(CaProjectile(&c,eid,1,412,p,d)==HF_ACT_REQUESTED && loads==9);
    mutate_lookup=3;
    CHECK(!CaProjectile(&c,eid,1,413,p,d) && projectiles==4 && !legacy_calls);
    ca_republic_bolt.type=ca_imperial_bolt.type=0;
}
int main(void){
    const float p[3]={1,2,3},d[3]={0,3,4};CaContext c=reset();
    CHECK(CaProjectile(&c,eid,1,HF_PROJECTILE_LAS12_SAI,p,d)==HF_ACT_REQUESTED);CHECK(projectiles==1&&last.source==eid&&legacy_calls==0);CHECK(fabsf(last.direction[1]-.6f)<1e-6f&&fabsf(last.direction[2]-.8f)<1e-6f);
    c=reset();CHECK(CaExplosion(&c,eid,1,HF_EXPLOSION_EAGLE_AIRSTRIKE_PAYLOAD_IMPACT,p)==HF_ACT_REQUESTED);CHECK(explosions==1&&last.source==eid&&last.owner==eid&&last.creditor==0&&legacy_calls==0);
    c=reset();mask=2;role=HF_SESSION_HOST;CHECK(CaProjectile(&c,eid,0,HF_PROJECTILE_LAS58_TALON,p,d)==HF_ACT_REQUESTED);CHECK(CaProjectile(&c,eid,1,HF_PROJECTILE_LAS58_TALON,p,d)==0);
    for(unsigned test=0;test<16;++test){c=reset();
        switch(test){case 0:alive=0;break;case 1:authority=0;break;case 2:creditor_peer=1;break;case 3:wielder=99;break;case 4:mask=2;break;case 5:role=HF_SESSION_JOINER;break;case 6:state=HF_STATE_SHIP;break;case 7:read_failure=1;break;case 8:missing_global=1;break;case 9:descriptor[20]=0;break;case 10:{uint64_t r=0x4d1c334d294dfa97ULL;put(descriptor,0,&r,8);break;}case 11:{int32_t hp=0;put(record,0x14,&hp,4);break;}case 12:{uint32_t life=1;put(record,0x19c,&life,4);break;}case 13:{uint32_t net=42;put(players,0x3a8,&net,4);player_entity=eid;break;}case 14:api.size=offsetof(HfApi,entity_of_network);break;case 15:{uint32_t stale=eid+1;put(descriptor,8,&stale,4);break;}}
        CHECK(CaProjectile(&c,eid,1,HF_PROJECTILE_LAS12_SAI,p,d)==0);CHECK(projectiles==0&&legacy_calls==0);
    }
    c=reset();CHECK(CaProjectile(&c,0,1,HF_PROJECTILE_LAS12_SAI,p,d)==0);CHECK(CaExplosion(&c,UINT32_MAX,1,194,p)==0);CHECK(CaExplosion(&c,0x7fff,1,194,p)==0);
    c=reset();package_state=HF_PACKAGE_LOADING;CHECK(CaProjectile(&c,eid,1,HF_PROJECTILE_LAS12_SAI,p,d)==HF_ACT_WAITING);CHECK(!projectiles&&!legacy_calls&&loads>0);
    c=reset();package_state=0;CHECK(CaExplosion(&c,eid,1,194,p)==0);CHECK(!explosions&&!legacy_calls);
    c=reset();CHECK(CaExplosion(&c,eid,1,UINT32_MAX,p)==0);CHECK(!loads&&!explosions&&!legacy_calls);
    c=reset();wrong_row=1;CHECK(CaProjectile(&c,eid,1,HF_PROJECTILE_LAS12_SAI,p,d)==0);CHECK(!loads&&!projectiles);
    c=reset();queue.count=256;CHECK(CaExplosion(&c,eid,1,194,p)==0);CHECK(!explosions);
    c=reset();system_object.running=0;CHECK(CaProjectile(&c,eid,1,HF_PROJECTILE_LAS12_SAI,p,d)==0);CHECK(!projectiles);
    c=reset();missing_function=1;CHECK(CaProjectile(&c,eid,1,HF_PROJECTILE_LAS12_SAI,p,d)==0);CHECK(!projectiles&&!legacy_calls);
    c=reset();mutate_lookup=1;CHECK(CaExplosion(&c,eid,1,194,p)==0);CHECK(!explosions&&!legacy_calls);
    c=reset();float bad[3]={NAN,0,0},zero[3]={0};CHECK(CaProjectile(&c,eid,1,236,bad,d)==0);CHECK(CaProjectile(&c,eid,1,236,p,zero)==0);CHECK(!projectiles&&!legacy_calls);
    /* Real inventory shapes: NPC no-row, HMP wielder0/no NO_KILL_CREDIT. */
    c=reset();w_buckets[eid%8][0]=0;CHECK(CaProjectile(&c,eid,1,236,p,d)==HF_ACT_REQUESTED);CHECK(projectiles==1&&legacy_calls==0);
    c=reset();wielder=0;tag=0x10000;mask=8;CHECK(CaProjectile(&c,eid,0,144,p,d)==HF_ACT_REQUESTED);CHECK(projectiles==1&&legacy_calls==0);
    c=reset();tag=HF_TAG_NO_KILL_CREDIT;creditor_peer=1;CHECK(CaExplosion(&c,eid,1,194,p)==0);CHECK(!explosions);
    c=reset();missing_creditor=1;CHECK(CaProjectile(&c,eid,1,236,p,d)==0);CHECK(!projectiles&&!legacy_calls);
    c=reset();c.resource=0xdeadbeef;CHECK(CaExplosion(&c,eid,1,194,p)==0);CHECK(!explosions);
    c=reset();{uint32_t dead=1;put(players,0x2e0,&dead,4);}CHECK(CaProjectile(&c,eid,1,236,p,d)==0);CHECK(!projectiles&&!legacy_calls);
    c=reset();{uint32_t none=0x7fff;put(players,0x3a8,&none,4);}CHECK(CaProjectile(&c,eid,1,236,p,d)==0);
    c=reset();{
        uint32_t empty=0,live=3,net=0;
        put(players,0x2e0,&empty,4);
        put(players,0x2e0+3*0x38,&live,4);
        put(players,0x3a8+3*0x20,&net,4);
        CHECK(CaProjectile(&c,eid,1,236,p,d)==HF_ACT_REQUESTED);
        CHECK(projectiles==1 && legacy_calls==0);
        player_entity=eid;
        CHECK(!CaProjectile(&c,eid,1,236,p,d) && projectiles==1);
    }
    c=reset();{
        uint32_t count=2;
        put(players,offsetof(HfPlayerManager,count),&count,4);
        CHECK(!CaProjectile(&c,eid,1,236,p,d) && !projectiles);
    }
    c=reset();{int32_t hp=1;put(record,0x14,&hp,4);}CHECK(CaExplosion(&c,eid,1,194,p)==HF_ACT_REQUESTED);CHECK(last.source==eid&&last.owner==eid&&!last.creditor);
    c=reset();{uint32_t full[8][2];for(unsigned i=0;i<8;i++){full[i][0]=i+1000;full[i][1]=0;}memcpy(w_buckets,full,sizeof full);}CHECK(CaProjectile(&c,eid,1,236,p,d)==0);CHECK(!projectiles);
    c=reset();{CaSourceCache cache={0};CaContext selected={0};uint32_t chosen=0;
        CHECK(CaChooseSource(&c,&cache,admitted,1,0,0,&selected,&chosen)==1);CHECK(chosen==eid&&selected.resource==0x12345678ULL);
        creditor_peer=1;CHECK(CaChooseSource(&c,&cache,admitted,1,0,0,&selected,&chosen)==0);CHECK(chosen==0&&cache.entity==0);
        creditor_peer=0;CHECK(CaChooseSource(&c,&cache,admitted,1,999,0x12345678ULL,&selected,&chosen)==0);CHECK(chosen==0);
    }
    c=reset();{const uint32_t types[]={39,43,81,133,153};for(unsigned i=0;i<5;i++)CHECK(CaExplosion(&c,eid,1,types[i],p)==HF_ACT_REQUESTED);CHECK(explosions==5&&last.owner==eid&&!last.creditor);}
    c=reset();mutate_lookup=2;CHECK(CaExplosion(&c,eid,1,194,p)==0);CHECK(!explosions&&!legacy_calls);
    c=reset();mutate_lookup=3;CHECK(CaExplosion(&c,eid,1,194,p)==0);CHECK(!explosions&&!legacy_calls);
    c=reset();api.version=19;CHECK(CaProjectile(&c,eid,1,236,p,d)==0);CHECK(!projectiles&&!legacy_calls);
    c=reset();generations[eid&0x3fffff]=2;CHECK(CaProjectile(&c,eid,1,236,p,d)==0);CHECK(!projectiles&&!legacy_calls);
    c=reset();mutate_lookup=4;CHECK(CaExplosion(&c,eid,1,194,p)==0);CHECK(!explosions&&!legacy_calls);
    /* Unoccupied EXO-49 / AT-TE hull (mask=0) is admitted for friendly autonomous fire, refused when enemy-masked (mask=2), while non-AT-TE mask=0 still refuses. */
    c=reset();mask=0;CHECK(CaProjectile(&c,eid,1,236,p,d)==0);
    c=reset();{uint64_t atte=0xc2d449ecf7facab1ULL;put(descriptor,0,&atte,8);c.resource=atte;mask=0;CHECK(CaProjectile(&c,eid,1,236,p,d)==HF_ACT_REQUESTED);mask=2;CHECK(CaProjectile(&c,eid,1,236,p,d)==0);}
    /* No interception/global rewrite exists: a normal player's existing path remains callable. */
    c=reset();CHECK(api.spawn_projectile(MOD,236,p,d)==HF_ACT_REQUESTED&&legacy_calls==1);CHECK(api.spawn_explosion(MOD,194,p)==HF_ACT_REQUESTED&&legacy_calls==2);
    test_resident_packages();
    test_ship_packages();
    trace_dump();printf("PASS %u actual SDK adapter attribution/lineage/readiness/native-argument checks; no game launched\n",checks);return 0;
}

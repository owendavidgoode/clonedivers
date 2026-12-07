#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hellforge_mod.h"
#include "../src/owned_aliases.h"
static unsigned checks,registered,enemies,unexpected;
static int fail_at=-1,wrong_hash;
static const HfEntityDef* seen[37];
#define CHECK(x) do{checks++;if(!(x)){printf("FAIL line%d %s\n",__LINE__,#x);exit(1);}}while(0)
static uint64_t Register(HfMod* mod,const HfEntityDef* d)
{
    (void)mod;unsigned n=registered++;CHECK(n<37);seen[n]=d;
    CHECK(d->size==sizeof *d && d->name && d->base);
    CHECK(d->add_tags && d->add_tags[0]==HF_TAG_NO_KILL_CREDIT && d->add_tags[1]==0);
    CHECK(!d->remove_tags && !d->set && !d->copy && !d->mount && !d->unit && !d->own_all);
    if((int)n==fail_at)return 0;
    return CdAliasHash(d->name)+(wrong_hash?1u:0u);
}
static int Enemy(HfMod* m,const HfEnemy* d)
{
    (void)m;unsigned n=enemies++;CHECK(n<36);
    const CdAliasSpec* s=&kCdAliasSpecs[n];
    CHECK(d->unit==CdAliasHash(kCdAliasNames[n]));
    CHECK(d->cost==s->cost && d->budget==s->budget && d->alive_cap==s->cap && d->size_class==s->size);
    CHECK(!memcmp(d->weights,s->weights,sizeof d->weights));
    CHECK(d->factions==(n%3==0?HF_ENEMY_AUTOMATONS:n%3==1?HF_ENEMY_ILLUMINATE:HF_ENEMY_TERMINIDS));
    return 0;
}
static uint64_t OldAdd(HfMod* m,const HfEntity* d){(void)m;(void)d;unexpected++;return 0;}
static int SharedTag(HfMod* m,HfRef e,uint64_t t,int p){(void)m;(void)e;(void)t;(void)p;unexpected++;return 1;}
int main(void)
{
    HfApi api;memset(&api,0,sizeof api);api.version=20;api.size=sizeof api;
    api.register_entity=Register;api.add_enemy=Enemy;api.add_entity=OldAdd;api.set_tag=SharedTag;
    static CdAliasPool pool;
    CHECK(CdAliasRegister(&pool,&api,NULL));CHECK(registered==36 && enemies==36 && !unexpected);
    for(unsigned i=0;i<36;i++){
        CHECK(seen[i]==&pool.no_credit_definitions[i]);
        CHECK(seen[i]->base==kCdAliasSpecs[i].base && seen[i]->name==kCdAliasNames[i]);
        CHECK(pool.resources[i]!=kCdAliasSpecs[i].base);
    }
    CHECK(CdAliasRegister(&pool,&api,NULL) && registered==36);
    /* Rejected registration has no native/player fallback or enemy row publication. */
    registered=enemies=0;memset(&pool,0,sizeof pool);fail_at=7;
    CHECK(!CdAliasRegister(&pool,&api,NULL) && pool.blocked && !pool.enabled);
    CHECK(registered==8 && enemies==7 && !unexpected);
    registered=enemies=0;memset(&pool,0,sizeof pool);fail_at=-1;wrong_hash=1;
    CHECK(!CdAliasRegister(&pool,&api,NULL) && pool.blocked && registered==1 && !enemies);
    wrong_hash=0;api.register_entity=NULL;registered=0;memset(&pool,0,sizeof pool);
    CHECK(!CdAliasRegister(&pool,&api,NULL) && !registered);
    printf("ENEMY_EXCLUSIVE_ALIASES_V2_PASS %u checks; no game calls\n",checks);return 0;
}

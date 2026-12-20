/* SDK20 native ownership fixtures derived from this suite's existing world,
 * not a production bypass. Existing native payload capture arrays remain used. */
static HfEngineEntityIndex own_engine;
static uint8_t own_generations[65536];
static HfHealthManager own_health;
static uintptr_t own_descriptors[128];
static HfWieldableManager own_wield;
static HfTagManager own_tags;
static HfFactionManager own_factions;
static HfExplosionQueue own_queue;
static HfProjectileSystem own_projectiles;
static HfProjectileSettings own_green, own_republic;
static uint32_t own_enemy_mask = 2;
static uint32_t own_bad_credit;
static uint8_t own_players[0x600];
static uint32_t own_empty[8*2],own_tag_map[512*2],own_faction_map[512*2];
static uint64_t own_tag_values[512];
static uint32_t own_faction_values[512];
static uintptr_t own_cells[8];

static const uint8_t* OwnershipDescriptor(uint32_t entity)
{
    for(unsigned i=0;i<2048u;++i){
        const uint8_t* d=g_factory_obj+0xF32F18u+i*24u;uint32_t id=0;uint64_t r=0;
        memcpy(&r,d,8);memcpy(&id,d+8,4);if(r&&id==entity)return d;
    }return NULL;
}
static void OwnershipBuild()
{
    memset(&own_engine,0,sizeof own_engine);own_engine.size=65536;own_engine.generations=own_generations;
    memset(own_generations,0,sizeof own_generations);
    memcpy(&own_health,g_health_mgr,sizeof own_health);own_health.descriptors=own_descriptors;
    memset(own_descriptors,0,sizeof own_descriptors);
    memset(&own_wield,0,sizeof own_wield);mock_map_clear(own_empty,8);
    uintptr_t p=(uintptr_t)own_empty;uint32_t map8[3]={8,0xFFFFFFFFu,1};
    memcpy((uint8_t*)&own_wield+0x18,&p,8);memcpy((uint8_t*)&own_wield+0x20,map8,12);
    mock_map_clear(own_tag_map,512);mock_map_clear(own_faction_map,512);
    memset(&own_tags,0,sizeof own_tags);memset(&own_factions,0,sizeof own_factions);
    uint32_t map512[3]={512,0xFFFFFFFFu,1};p=(uintptr_t)own_tag_map;
    memcpy((uint8_t*)&own_tags+0x18,&p,8);memcpy((uint8_t*)&own_tags+0x20,map512,12);
    own_tags.tags=own_tag_values;p=(uintptr_t)own_faction_map;
    memcpy((uint8_t*)&own_factions+0x12050,&p,8);memcpy((uint8_t*)&own_factions+0x12058,map512,12);
    own_factions.masks=own_faction_values;
    unsigned found=0;
    for(unsigned i=0;i<2048u && found<512u;++i){
        const uint8_t* d=g_factory_obj+0xF32F18u+i*24u;uint32_t e=0;uint64_t r=0;
        memcpy(&r,d,8);memcpy(&e,d+8,4);if(!r||!e||e==UINT32_MAX)continue;
        unsigned index=e&0x3fffffu;if(index<sizeof own_generations)own_generations[index]=(uint8_t)(e>>22);
        for(unsigned probe=0;probe<256u;++probe){unsigned slot=(e+probe)%256u;
            if(g_health_buckets[slot*2]==e){unsigned hi=g_health_buckets[slot*2+1];if(hi<128u)own_descriptors[hi]=(uintptr_t)d;break;}
            if(g_health_buckets[slot*2]==UINT32_MAX)break;
        }
        mock_map_put(own_tag_map,512,e,found);mock_map_put(own_faction_map,512,e,found);
        own_tag_values[found]=0;own_faction_values[found]=HeavyIsKnownEnemyResource(r)?own_enemy_mask:1u;++found;
    }
    memcpy(own_players,g_players_obj,sizeof own_players);
    /* Original suite intentionally has three slots with local player at slot2.
     * Populate the two remote peers too, rather than hiding them from lineage. */
    for(unsigned i=0;i<3u;++i){uint32_t life=i==2?g_mock_player_life:3u,net=0x31u+i;
        memcpy(own_players+0x2e0+i*0x38,&life,4);memcpy(own_players+0x3a8+i*0x20,&net,4);
    }
    own_projectiles.running=1;own_queue.count=0;
    own_cells[0]=(uintptr_t)&own_engine;own_cells[1]=(uintptr_t)&own_health;
    own_cells[2]=(uintptr_t)&own_wield;own_cells[3]=(uintptr_t)&own_tags;
    own_cells[4]=(uintptr_t)&own_factions;own_cells[5]=(uintptr_t)own_players;
    own_cells[6]=(uintptr_t)&own_queue;own_cells[7]=(uintptr_t)&own_projectiles;
}
static int OwnershipRead(uintptr_t at,void* out,size_t size)
{
    struct R {uintptr_t at;size_t size;};
    const R regions[]={
      {(uintptr_t)&own_engine,sizeof own_engine},{(uintptr_t)own_generations,sizeof own_generations},
      {(uintptr_t)&own_health,sizeof own_health},{(uintptr_t)own_descriptors,sizeof own_descriptors},
      {(uintptr_t)&own_wield,sizeof own_wield},{(uintptr_t)&own_tags,sizeof own_tags},
      {(uintptr_t)&own_factions,sizeof own_factions},{(uintptr_t)&own_queue,sizeof own_queue},
      {(uintptr_t)&own_green,sizeof own_green},{(uintptr_t)&own_republic,sizeof own_republic},
      {(uintptr_t)&own_projectiles,sizeof own_projectiles},{(uintptr_t)own_players,sizeof own_players},
      {(uintptr_t)own_empty,sizeof own_empty},{(uintptr_t)own_tag_map,sizeof own_tag_map},
      {(uintptr_t)own_faction_map,sizeof own_faction_map},{(uintptr_t)own_tag_values,sizeof own_tag_values},
      {(uintptr_t)own_faction_values,sizeof own_faction_values},{(uintptr_t)own_cells,sizeof own_cells}};
    for(const auto& r:regions)if(at>=r.at&&at-r.at<=r.size&&size<=r.size-(at-r.at)){memcpy(out,(void*)at,size);return 1;}
    return 0;
}
static uintptr_t OwnershipGlobal(HfMod*,const char* name)
{
    if(!strcmp(name,"EngineEntityIndex") || !strcmp(name,"FactionManager"))OwnershipBuild();
    const char* names[]={"EngineEntityIndex","HealthManager","WieldableManager","TagManager","FactionManager","PlayerManager","ExplosionQueue","ProjectileSystem"};
    for(unsigned i=0;i<8;i++)if(!strcmp(name,names[i]))return(uintptr_t)&own_cells[i];
    return 0;
}
static int OwnershipAuthority(HfMod*,uint32_t e){auto d=OwnershipDescriptor(e);return d&&(d[20]&1u)?1:0;}
static uint32_t OwnershipFromNetwork(HfMod*,uint32_t n){return n==0x33?0x555u:(n==0x31?0x556u:(n==0x32?0x557u:UINT32_MAX));}
static int OwnershipLoad(HfMod*,uint64_t p){CHECK(p!=0,"native payload package identity");return HF_PACKAGE_RESIDENT;}
static int OwnershipLive(HfMod*,HfRef target,const HfField* field,HfLiveValue* v)
{
    v->now.type=field->type;
    if(strcmp(field->component,"ProjectileSettings"))v->now.number=450.;
    else switch(field->offset) {
        case 0: v->now.number=(double)target; break;
        case 0x1c: v->now.number=1; break;
        case 0x20: v->now.number=100; break;
        case 0x34: v->now.number=6; break;
        default: v->now.number=0; break;
    }
    return HF_APPLIES_NOW;
}
static uint64_t OwnershipCredit(void* unused,uint32_t e)
{CHECK(!unused&&e!=0x555u&&OwnershipDescriptor(e),"native creditor receives current nonplayer actor");return e == own_bad_credit ? 99 : 0;}
static void OwnershipFire(void*,uint32_t type,const float* pos,const float* dir,uint32_t e,uint32_t zero,uint64_t zero2)
{CHECK(e!=0x555u&&OwnershipDescriptor(e)&&zero==0&&zero2==0,"native projectile carries real NPC, not local avatar");(void)mock_spawn_projectile(NULL,type,pos,dir);}
static uint64_t OwnershipBlast(void*,const float* pos,uint32_t type,uint32_t source,uint32_t owner,uint64_t credit,uint64_t a7,uint64_t a8,uint64_t a9,uint64_t a10,uint64_t a11,uint64_t a12,uint64_t a13,uint64_t a14,uint64_t a15)
{CHECK(source==owner&&source!=0x555u&&OwnershipDescriptor(source)&&!credit&&!a7&&!a8&&a9==1&&!a10&&!a11&&!a12&&!a13&&!a14&&!a15,"native hull explosion actor/no creditor/reserved ABI");(void)mock_spawn_explosion(NULL,type,pos);return 1;}
static uintptr_t OwnershipFunction(HfMod*,const char* name)
{if(!strcmp(name,"CreditorOf"))return(uintptr_t)OwnershipCredit;if(!strcmp(name,"FireProjectile"))return(uintptr_t)OwnershipFire;if(!strcmp(name,"RequestExplosion"))return(uintptr_t)OwnershipBlast;return 0;}

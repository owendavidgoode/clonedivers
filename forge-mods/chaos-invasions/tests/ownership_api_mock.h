/* SDK20 fixture NPC roots, explicit native ABI capture. Not production bypasses. */
static HfEngineEntityIndex own_engine;
static uint8_t own_generations[0x400000];
static HfHealthManager own_health;
static uint8_t own_records[3][0x1b8],own_desc[3][24];
static uintptr_t own_descs[3],own_cells[8];
static uint32_t own_hmap[16][2],own_empty[8][2],own_tmap[16][2],own_fmap[16][2];
static HfWieldableManager own_wield;
static HfTagManager own_tags;
static HfFactionManager own_factions;
static uint64_t own_tag_values[3];static uint32_t own_masks[3];
static HfProjectileSystem own_projectiles;static HfExplosionQueue own_explosions;
static int own_refuse_queue,own_zero_damage;
static void OwnMap(uint32_t map[][2],unsigned cap,uint32_t e,uint32_t v){unsigned k=e%cap;while(map[k][0]!=UINT32_MAX)k=(k+1)%cap;map[k][0]=e;map[k][1]=v;}
static void OwnHeader(void* obj,size_t offset,void* buckets,uint32_t cap){uint32_t rest[3]={cap,UINT32_MAX,1};memcpy((uint8_t*)obj+offset,&buckets,8);memcpy((uint8_t*)obj+offset+8,rest,12);}
static void OwnershipBuild(void){
 memset(&own_engine,0,sizeof own_engine);own_engine.size=sizeof own_generations;own_engine.generations=own_generations;
 memset(&own_health,0,sizeof own_health);memset(own_hmap,0xff,sizeof own_hmap);memset(own_empty,0xff,sizeof own_empty);memset(own_tmap,0xff,sizeof own_tmap);memset(own_fmap,0xff,sizeof own_fmap);
 memset(&own_wield,0,sizeof own_wield);memset(&own_tags,0,sizeof own_tags);memset(&own_factions,0,sizeof own_factions);
 OwnHeader(&own_health,0x1030,own_hmap,16);own_health.count=3;own_health.descriptors=own_descs;own_health.records=own_records;
 OwnHeader(&own_wield,0x18,own_empty,8);OwnHeader(&own_tags,0x18,own_tmap,16);own_tags.tags=own_tag_values;OwnHeader(&own_factions,0x12050,own_fmap,16);own_factions.masks=own_masks;
 uint32_t ids[3]={60000,60001,g_atte.entity?g_atte.entity:60002};uint64_t resources[3]={0x75f7e96af7dcd303ULL,kCdAliasSpecs[0].base,CHAOS_ENTITY_EXO49_ATTE};
 for(unsigned i=0;i<3;i++){uint32_t e=ids[i];memset(own_desc[i],0,24);memcpy(own_desc[i],&resources[i],8);memcpy(own_desc[i]+8,&e,4);own_desc[i][20]=1;own_descs[i]=(uintptr_t)own_desc[i];memset(own_records[i],0,sizeof own_records[i]);int32_t hp=100;memcpy(own_records[i]+0x14,&hp,4);OwnMap(own_hmap,16,e,i);OwnMap(own_tmap,16,e,i);OwnMap(own_fmap,16,e,i);own_masks[i]=i==1?2u:1u;own_generations[e&0x3fffffu]=(uint8_t)(e>>22);}
 own_projectiles.running=1;own_explosions.count=0;
 own_cells[0]=(uintptr_t)&own_engine;own_cells[1]=(uintptr_t)&own_health;own_cells[2]=(uintptr_t)&own_wield;own_cells[3]=(uintptr_t)&own_tags;own_cells[4]=(uintptr_t)&own_factions;own_cells[5]=(uintptr_t)g_pm_mem;own_cells[6]=(uintptr_t)&own_projectiles;own_cells[7]=(uintptr_t)&own_explosions;
}
static uintptr_t MockGlobal(HfMod* mod,const char* name){(void)mod;if(!strcmp(name,"LocalUser"))return g_arena_game?(uintptr_t)(g_arena_game+CHAOS_LOCAL_USER_RVA):0;if(!strcmp(name,"EngineEntityIndex")||!strcmp(name,"HealthManager"))OwnershipBuild();const char* names[]={"EngineEntityIndex","HealthManager","WieldableManager","TagManager","FactionManager","PlayerManager","ProjectileSystem","ExplosionQueue"};for(unsigned i=0;i<8;i++)if(!strcmp(name,names[i]))return(uintptr_t)&own_cells[i];return 0;}
static int OwnershipLive(HfMod* m,HfRef target,const HfField* field,HfLiveValue* v){(void)m;v->now.type=HF_TYPE_U32;v->now.number=!strcmp(field->component,"ProjectileSettings")?(double)target:own_zero_damage?0.:450.;return HF_APPLIES_NOW;}
/* HellForge holds a confirmed package for the session. A simulated
 * loading or failed package is a new cold scenario, independent of the
 * preceding positive case. Leave the checks and the provider intact. */
static void OwnershipColdPackages(void) { g_auto_packages.resident = 0; }
static int OwnershipLoadPackage(HfMod* m,uint64_t pkg){if(pkg==CHAOS_PKG_G3_SMOKE)return MockLoadPackage(m,pkg);for(unsigned i=0;i<sizeof ca_payloads/sizeof ca_payloads[0];i++)for(unsigned j=0;j<ca_payloads[i].count;j++)if(ca_payloads[i].packages[j]==pkg){if(ca_payloads[i].kind==1){if(g_mock_proj_result==0)return 0;if(g_mock_proj_result==HF_ACT_WAITING||g_mock_proj_result==HF_ACT_QUEUED)return HF_PACKAGE_LOADING;}else if(g_mock_explosion_waits){if(g_mock_explosion_waits>0)--g_mock_explosion_waits;return HF_PACKAGE_LOADING;}}return HF_PACKAGE_RESIDENT;}
static uint64_t OwnershipCredit(void* unused,uint32_t e){CHECK(!unused&&e&&e!=UINT32_MAX);return 0;}
static void OwnershipFire(void* sys,uint32_t type,const float* p,const float* d,uint32_t e,uint32_t z,uint64_t z2){CHECK(sys==&own_projectiles&&e&&e!=UINT32_MAX&&!z&&!z2);(void)MockSpawnProjectile(NULL,type,p,d);}
static uint64_t OwnershipBlast(void* q,const float* p,uint32_t type,uint32_t source,uint32_t owner,uint64_t c,uint64_t a7,uint64_t a8,uint64_t a9,uint64_t a10,uint64_t a11,uint64_t a12,uint64_t a13,uint64_t a14,uint64_t a15){CHECK(q==&own_explosions&&source==owner&&source&&!c&&!a7&&!a8&&a9==1&&!a10&&!a11&&!a12&&!a13&&!a14&&!a15);if(!own_refuse_queue && own_explosions.count<256)++own_explosions.count;(void)MockSpawnExplosion(NULL,type,p);return 1;}
static uintptr_t OwnershipFunction(HfMod* m,const char* name){(void)m;if(!strcmp(name,"CreditorOf"))return(uintptr_t)OwnershipCredit;if(!strcmp(name,"FireProjectile"))return(uintptr_t)OwnershipFire;if(!strcmp(name,"RequestExplosion"))return(uintptr_t)OwnershipBlast;return 0;}

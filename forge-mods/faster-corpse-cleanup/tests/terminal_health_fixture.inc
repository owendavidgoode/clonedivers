/* Explicit native-terminal HealthManager precondition for legacy corpse fixtures.
 * All raw identity still comes from their actual EM rows; no production bypass. */
static HfEngineEntityIndex h8_engine;static HfHealthManager h8_health;
static uintptr_t h8_ec,h8_hc,h8_ptrs[4096];static uint8_t h8_gens[0x400000],h8_records[4096][0x1b8],h8_ext[4096][0x1c];
static uint32_t h8_buckets[8192][2];
static uintptr_t h8_global(HfMod* mod,const char* name){(void)mod;
 if(!strcmp(name,"EngineEntityIndex")){
  uintptr_t root=g_fake_registry_override?g_fake_registry_override:(uintptr_t)g_fake_registry;
  size_t bytes=g_fake_registry_override?g_fake_registry_override_size:sizeof g_fake_registry;
  size_t offset=g_mock_reloc_em_enabled?(size_t)g_mock_reloc_em_offset:0xF32F18u;
  uint32_t cap=g_mock_reloc_em_enabled?g_mock_reloc_em_cap:2048u;if(cap>4096u)cap=4096u;
  memset(&h8_engine,0,sizeof h8_engine);memset(&h8_health,0,sizeof h8_health);memset(h8_gens,0,sizeof h8_gens);
  for(unsigned i=0;i<8192u;++i){h8_buckets[i][0]=UINT32_MAX;h8_buckets[i][1]=UINT32_MAX;}
  for(unsigned i=0;i<cap;++i){h8_ptrs[i]=0;if(offset+24u*(i+1)>bytes)break;uint8_t* d=(uint8_t*)(root+offset+24u*i);uint32_t e=0,u=0;memcpy(&e,d+8,4);memcpy(&u,d+12,4);if(!e||!u)continue;
   h8_ptrs[i]=(uintptr_t)d;h8_gens[e&0x3fffffu]=(uint8_t)(e>>22);unsigned slot=e%8192u;while(h8_buckets[slot][0]!=UINT32_MAX)slot=(slot+1u)%8192u;h8_buckets[slot][0]=e;h8_buckets[slot][1]=i;
   memset(h8_records[i],0,sizeof h8_records[i]);uint32_t dead=2;memcpy(h8_records[i]+0x19c,&dead,4);int32_t maximum=100;memcpy(h8_ext[i]+0x14,&maximum,4);
  }
  h8_engine.size=sizeof h8_gens;h8_engine.generations=h8_gens;h8_health.count=cap;h8_health.descriptors=h8_ptrs;h8_health.records=h8_records;h8_health.ext=h8_ext;
  uintptr_t buckets=(uintptr_t)h8_buckets;uint32_t count=8192,empty=UINT32_MAX,mult=1;memcpy((uint8_t*)&h8_health+0x1030,&buckets,8);memcpy((uint8_t*)&h8_health+0x1038,&count,4);memcpy((uint8_t*)&h8_health+0x103c,&empty,4);memcpy((uint8_t*)&h8_health+0x1040,&mult,4);
  h8_ec=(uintptr_t)&h8_engine;h8_hc=(uintptr_t)&h8_health;return(uintptr_t)&h8_ec;
 }return !strcmp(name,"HealthManager")?(uintptr_t)&h8_hc:0;
}
static int h8_read(uintptr_t at,void* out,size_t n){
 const void* bases[]={&h8_engine,&h8_health,&h8_ec,&h8_hc,h8_ptrs,h8_gens,h8_records,h8_ext,h8_buckets};
 const size_t sizes[]={sizeof h8_engine,sizeof h8_health,sizeof h8_ec,sizeof h8_hc,sizeof h8_ptrs,sizeof h8_gens,sizeof h8_records,sizeof h8_ext,sizeof h8_buckets};
 for(unsigned i=0;i<CC_COUNT(bases);++i)if(h7_region(at,n,bases[i],sizes[i])){memcpy(out,(const void*)at,n);return 0;}return mock_read(at,out,n);
}

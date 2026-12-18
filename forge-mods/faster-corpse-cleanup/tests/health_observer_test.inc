static HfEngineEntityIndex h7_engine;
static HfHealthManager h7_manager;
static uintptr_t h7_engine_cell,h7_manager_cell,h7_desc_ptrs[1];
static uint8_t h7_gens[1024],h7_desc[24],h7_record[0x1b8],h7_ext[0x1c];
static uint32_t h7_buckets[64][2];
static unsigned h7_api_ops,h7_gen_reads,h7_desc_reads,h7_manager_reads;
static int h7_mode;
static unsigned h9_reads,h9_fail_read,h9_map_reads,h9_bucket_reads;
static uintptr_t h7_global(HfMod* mod,const char* name){
    (void)mod;++h7_api_ops;
    if(h7_mode==1)return 0;
    return strcmp(name,"EngineEntityIndex")==0?(uintptr_t)&h7_engine_cell:
           strcmp(name,"HealthManager")==0?(uintptr_t)&h7_manager_cell:0;
}
static int h7_region(uintptr_t at,size_t n,const void* base,size_t size){return at>=(uintptr_t)base&&at-(uintptr_t)base<=size&&n<=size-(at-(uintptr_t)base);}
static int h7_read(uintptr_t at,void* out,size_t n){
    ++h7_api_ops;
    if(++h9_reads==h9_fail_read)return 1;
    if(at==(uintptr_t)&h7_manager+0x1030u&&++h9_map_reads==4u&&h7_mode==7){
        memcpy(out,(void*)at,n);((uint8_t*)out)[8]^=1;return 0;
    }
    if(at==(uintptr_t)h7_buckets+8u*(0x202u%64u)&&++h9_bucket_reads==2u&&h7_mode==8){
        h7_buckets[0x202u%64u][0]=0x202u;h7_buckets[0x202u%64u][1]=0;
    }
    if(at==(uintptr_t)&h7_manager_cell&&++h7_manager_reads==2u&&h7_mode==6){uintptr_t moved=h7_manager_cell+8u;memcpy(out,&moved,8);return 0;}
    if(at==(uintptr_t)(h7_gens+0x202u)&&++h7_gen_reads==2u&&h7_mode==3)h7_gens[0x202u]=1;
    if(at==(uintptr_t)h7_desc&&++h7_desc_reads==2u&&h7_mode==4)h7_desc[12]^=1;
    if(at==(uintptr_t)(h7_ext+0x14u)&&h7_mode==5)return 1;
    /* The same actor recovers while its manager and descriptor stay put. */
    if(at==(uintptr_t)(h7_ext+0x14u)&&h7_mode==9){
        int32_t hp=100;
        uint32_t alive=0;
        memcpy(h7_record+0x14,&hp,4);
        memcpy(h7_record+0x19c,&alive,4);
    }
    const void* bases[]={&h7_engine,&h7_manager,&h7_engine_cell,&h7_manager_cell,h7_desc_ptrs,h7_gens,h7_desc,h7_record,h7_ext,h7_buckets};
    const size_t sizes[]={sizeof h7_engine,sizeof h7_manager,sizeof h7_engine_cell,sizeof h7_manager_cell,sizeof h7_desc_ptrs,sizeof h7_gens,sizeof h7_desc,sizeof h7_record,sizeof h7_ext,sizeof h7_buckets};
    for(unsigned i=0;i<CC_COUNT(bases);++i)if(h7_region(at,n,bases[i],sizes[i])){if(h7_mode==2)return 1;memcpy(out,(const void*)at,n);return 0;}
    return mock_read(at,out,n);
}
static void h7_setup(void){
    memset(&h7_engine,0,sizeof h7_engine);memset(&h7_manager,0,sizeof h7_manager);memset(h7_gens,0,sizeof h7_gens);
    memset(h7_desc,0,sizeof h7_desc);memset(h7_record,0,sizeof h7_record);memset(h7_ext,0,sizeof h7_ext);
    h7_engine_cell=(uintptr_t)&h7_engine;h7_manager_cell=(uintptr_t)&h7_manager;h7_engine.size=sizeof h7_gens;h7_engine.generations=h7_gens;
    h7_manager.count=1;h7_manager.descriptors=h7_desc_ptrs;h7_manager.records=h7_record;h7_manager.ext=h7_ext;h7_desc_ptrs[0]=(uintptr_t)h7_desc;
    for(unsigned i=0;i<64;++i){h7_buckets[i][0]=UINT32_MAX;h7_buckets[i][1]=UINT32_MAX;}
    uintptr_t buckets=(uintptr_t)h7_buckets;uint32_t cap=64,empty=UINT32_MAX,mult=1;
    memcpy((uint8_t*)&h7_manager+0x1030u,&buckets,8);memcpy((uint8_t*)&h7_manager+0x1038u,&cap,4);memcpy((uint8_t*)&h7_manager+0x103cu,&empty,4);memcpy((uint8_t*)&h7_manager+0x1040u,&mult,4);
    h7_buckets[0x202u%64u][0]=0x202u;h7_buckets[0x202u%64u][1]=0;
    uint64_t resource=cc_targets[0].resource;uint32_t entity=0x202u,unit=0x101u;memcpy(h7_desc,&resource,8);memcpy(h7_desc+8,&entity,4);memcpy(h7_desc+12,&unit,4);h7_desc[20]=1;
    int32_t hp=100;memcpy(h7_record+0x14,&hp,4);memcpy(h7_ext+0x14,&hp,4);
    h9_reads=h9_fail_read=h9_map_reads=h9_bucket_reads=0;
    h7_mode=0;h7_api_ops=h7_gen_reads=h7_desc_reads=h7_manager_reads=0;cc_health_attempts_total=0;cc_health_begin_update();
}
static CcHealthSnapshot h7_sample(const HfApi* api){return cc_health_snapshot(api,self,0x202u,h7_desc,1);}
static void h7_remove_mutates_health(void){int32_t hp=0;uint32_t life=2;memcpy(h7_record+0x14,&hp,4);memcpy(h7_record+0x19c,&life,4);}
static void TestHealthObserver7(const HfApi* original){
    HfApi api=*original;api.global=h7_global;api.read=h7_read;CcHealthSnapshot s;
    h7_setup();s=h7_sample(&api);CHECK(strcmp(s.status,"observed_live")==0&&s.identity_valid&&s.current==100&&s.maximum==100&&s.life==0,"health7 verified positive fullEID health");CHECK(s.ops==h7_api_ops&&s.ops<=64&&s.finish_tick_ms>=s.sample_tick_ms,"health7 counts ALL SDK ops including globals and timestamps");
    h7_setup();int32_t zero=0;uint32_t dead=2;memcpy(h7_record+0x14,&zero,4);memcpy(h7_record+0x19c,&dead,4);s=h7_sample(&api);CHECK(strcmp(s.status,"observed_terminal")==0&&s.identity_valid,"health7 terminal means validated native life state, not phase2 inference");
    h7_setup();memcpy(h7_record+0x14,&zero,4);s=h7_sample(&api);CHECK(strcmp(s.status,"unknown")==0&&s.identity_valid&&!strcmp(s.reason,"initialzero_or_nonterminal_unknown"),"health7 initialzero/nonterminal remains unknown");
    for(int mode=1;mode<=6;++mode){h7_setup();h7_mode=mode;s=h7_sample(&api);CHECK(!strcmp(s.status,"unknown")&&!s.identity_valid,"health7 missing global/read/gen-after/descriptor-after/max failure remain unknown");}
    h7_setup();h7_gens[0x202u]=1;s=h7_sample(&api);CHECK(!strcmp(s.reason,"generation_mismatch_before")&&!s.identity_valid,"health7 full generation checked before reads");
    h7_setup();uint8_t expected[24];memcpy(expected,h7_desc,24);h7_desc[8]^=1;s=cc_health_snapshot(&api,self,0x202u,expected,1);CHECK(!strcmp(s.reason,"health_descriptor_mismatch_before"),"health7 descriptor fullEID mismatch rejected");
    h7_setup();for(unsigned i=0;i<64;++i){h7_buckets[i][0]=100000u+i;h7_buckets[i][1]=0;}s=h7_sample(&api);CHECK(!strcmp(s.reason,"hash_probe_limit")&&s.ops<=64,"health7 adversarial map bounded to32probes");
    h7_setup();for(unsigned i=0;i<CC_HEALTH_ATTEMPTS_PER_UPDATE;++i)(void)h7_sample(&api);unsigned ops=h7_api_ops;s=h7_sample(&api);CHECK(ops<=CC_HEALTH_OPS_PER_UPDATE&&h7_api_ops==ops&&!strcmp(s.reason,"update_attempt_cap")&&cc_health_attempts_update==CC_HEALTH_ATTEMPTS_PER_UPDATE,"health9 TOTAL update256ops/twelveattempts, never per sample reset");
    h7_setup();cc_health_ops_left=0;s=h7_sample(&api);CHECK(!s.ops&&!h7_api_ops&&!strcmp(s.reason,"update_op_budget"),"health7 exhausted read budget sends no SDK ops");
    h7_setup();cc_health_attempts_total=256;s=h7_sample(&api);CHECK(!s.ops&&!h7_api_ops&&!strcmp(s.reason,"lifetime_attempt_cap"),"health7 process256attempt cap");cc_clear_factory_lives();CHECK(cc_health_attempts_total==256,"health7 mission factory cleanup never renews lifetime budget");
    h7_setup();s=cc_health_snapshot(&api,self,0x202u,h7_desc,0);CHECK(!h7_api_ops&&!cc_health_attempts_total&&!strcmp(s.reason,"removal_log_cap"),"health7 after120log cap does no health work");
    h7_setup();HfApi short_api=api;short_api.size=offsetof(HfApi,global);s=h7_sample(&short_api);CHECK(!h7_api_ops&&!strcmp(s.reason,"sdk_reader_unavailable"),"health7 optional SDK failure never dereferences mod or calls global");
    /* Actual protected factory path: only validated terminal samples permit removal. */
    const HfApi* saved=hf;
    for(int mode=0;mode<6;++mode){
        h7_setup();g_mock_reloc_em_enabled=0;g_fake_registry_override=0;g_mock_fail_em_bulk_snapshot=0;g_mock_role=HF_SESSION_HOST;g_mock_state=HF_STATE_MISSION;
        config.enabled=1;config.extra_cleanup=1;config.seconds=5;g_corpse_explicit_delay=5;g_session_menu_edit_mtime=0;g_last_host_opts=cd_host_options_defaults();g_last_host_opts_init=1;
        setup_corpse_in_queue(0x101u,0x202u,2u,1u);cc_clear_factory_lives();factory_registry=0;factory_game=g_fake_game_base;s_em_desc_base=0;factory_time=0;factory_credit=0;factory_stamp=0;
        InterlockedExchange(&stopped,0);InterlockedExchange(&factory_thread,(LONG)GetCurrentThreadId());factory_in_mission=1;factory_observing=0;original_queue_update=noop_queue_update;
        cc_removal_diagnostic_count=0;g_mock_remove_calls=0;g_last_removed_entity=0;g_removal_logs=0;g_first_removal_log[0]=0;g_remove_side_effect=mode==5?h7_remove_mutates_health:NULL;native_remove_entity=mock_remove_entity;g_remove_emits_kill=0;
        HfApi live=api;if(mode==0)live.global=NULL;else if(mode==2){memcpy(h7_record+0x14,&zero,4);memcpy(h7_record+0x19c,&dead,4);}else if(mode==3)h7_mode=2;else if(mode==4)h7_gens[0x202u]=1;hf=&live;
        for(unsigned frame=0;frame<48;++frame){unsigned before=g_mock_remove_calls;cc_factory_update((uintptr_t)g_fake_queue,.25f);unsigned called=g_mock_remove_calls-before;
            if(!mode)CHECK(!called,"missing SDK health remains unknown and preserves actor");
            else if(mode!=2)CHECK(!called,"live or unknown factory candidates never request removal");
        }
        if(mode==1||mode==5)CHECK(!g_mock_remove_calls,"positive health prevents native remove and its health-changing side effect");
        if(mode==2)CHECK(strstr(g_first_removal_log,"health=observed_terminal")!=NULL,"health7 terminal logged from same actual removal path");
        if(mode==2)CHECK(g_mock_remove_calls>0&&g_last_removed_entity==0x202u,"terminal fixture exercises actual removal");else CHECK(!g_mock_remove_calls,"unknown or live fixture cannot infer death from phase2");
    }g_remove_side_effect=NULL;hf=saved;
}

#define main original_cleanup_main
#include "corpse_cleanup_test.c"
#undef main
static int demote_during_confirmation(uintptr_t at,void* out,size_t n){
 int result=h7_read(at,out,n);
 if(h7_manager_reads==4 && at==(uintptr_t)(h7_record+0x14u))g_mock_role=HF_SESSION_JOINER;
 return result;
}
static unsigned demote_after_sample,confirmed,late_reads;
static int read_clone_wars(uintptr_t at,void* out,size_t n){
 int result=h7_read(at,out,n);
 if(!g_mock_remove_calls){
  if(confirmed)++late_reads;
  if(!result && h7_manager_reads==4 && at==(uintptr_t)(h7_record+0x14u))confirmed=1;
  if(!result && at==g_fake_lg_ptr+CD_LG_DIFFICULTY_OFF && h7_manager_reads==demote_after_sample)
   g_mock_role=HF_SESSION_JOINER;
 }
 return result;
}
static int recovered;
/* Recover after the first health snapshot and descriptor checks, before final confirmation. */
static void recover_at_authority_check(HfMod* mod,HfSession* session){
 mock_session(mod,session);
 if(recovered||h7_manager_reads!=2)return;
 int32_t hp=100;
 uint32_t alive=0;
 h7_buckets[0x202u%64u][0]=0x202u;
 memcpy(h7_record+0x14,&hp,4);
 memcpy(h7_record+0x19c,&alive,4);
 recovered=1;
}

int main(void){
 HfApi api={0};api.size=sizeof api;api.version=16;api.global=h7_global;api.read=h7_read;api.build_id=mock_build_id;api.mod_id=mock_mod_id;api.mod_folder=mock_mod_folder;api.mods=mock_mods;api.component_record=mock_component_record;api.write=mock_write;api.on=mock_on;api.on_game_thread=mock_on_game_thread;api.hook=mock_hook;api.code_matches=mock_code_matches;api.module_base=mock_module_base;const HfApi* ap=&api;self=(HfMod*)&ap;
 /* Actual factory removal path, original native phase2, authority and age gates. */
 static uint8_t context[0xAF000],level[0x200];
 for(int mode=0;mode<27;++mode){
  h7_setup();g_mock_reloc_em_enabled=0;g_fake_registry_override=0;g_mock_fail_em_bulk_snapshot=0;g_mock_role=HF_SESSION_HOST;g_mock_state=HF_STATE_MISSION;
  config.enabled=1;config.extra_cleanup=1;config.seconds=5;g_corpse_explicit_delay=5;g_session_menu_edit_mtime=0;g_last_host_opts=cd_host_options_defaults();g_last_host_opts_init=1;
  setup_corpse_in_queue(0x101u,0x202u,2u,1u);cc_clear_factory_lives();factory_registry=0;factory_game=g_fake_game_base;s_em_desc_base=0;factory_time=0;factory_credit=0;factory_stamp=0;
  InterlockedExchange(&stopped,0);InterlockedExchange(&factory_thread,(LONG)GetCurrentThreadId());factory_in_mission=1;factory_observing=0;original_queue_update=noop_queue_update;
  cc_removal_diagnostic_count=120;cc_health_attempts_total=256;g_mock_remove_calls=0;g_last_removed_entity=0;native_remove_entity=mock_remove_entity;g_remove_emits_kill=0;
  api.game_state=mock_game_state;api.session=mock_session;api.log=mock_log;hf=&api;
  int32_t zero=0;uint32_t terminal=2;
  recovered=0;
  if(mode==22||mode==23)api.session=recover_at_authority_check;
  if(mode==24)api.read=demote_during_confirmation;
  if(mode>=25){
   g_last_host_opts.theater_preset=CD_THEATER_CLONE_WARS;
   g_last_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
   g_fake_context_ptr=(uintptr_t)context;
   g_fake_lg_ptr=(uintptr_t)level;
   memcpy(context+CD_LG_CONTEXT_OFF,&g_fake_lg_ptr,sizeof g_fake_lg_ptr);
   level[CD_LG_DIFFICULTY_OFF]=12;
   api.read=read_clone_wars;
   confirmed=late_reads=0;
   demote_after_sample=mode==25?2u:4u;
  }
  if(mode==1||mode>=21){memcpy(h7_record+0x14,&zero,4);memcpy(h7_record+0x19c,&terminal,4);}
  if(mode==2)memcpy(h7_record+0x14,&zero,4);
  if(mode==3)h7_mode=2;
  if(mode==4)h7_gens[0x202u]=1;
  if(mode==5)memcpy(h7_record+0x19c,&terminal,4); /* positive overrides contradictory terminal */
  if(mode==6)h7_mode=4;
  if(mode==21)h7_mode=9;
  if((mode>=8&&mode<=20)||mode==23){h7_buckets[0x202u%64u][0]=UINT32_MAX;}
  if(mode==9)h7_mode=3;
  if(mode==10)h7_mode=6;
  if(mode==11)h7_mode=7;
  if(mode==12)h7_mode=8;
  if(mode==13)h7_mode=2;
  if(mode==14){uint32_t phase=1;memcpy(g_fake_queue+0x18+8,&phase,4);memcpy(g_fake_queue+0x820+8,&phase,4);}
  /* A reused unit handle must not give a different owner a mature queue age.
   * An unresolved new row must never authorize eviction of the old entity. */
  if(mode==16||mode==17||mode==19||mode==20)
   setup_corpse_in_queue(0x101u,0x203u,(mode==17||mode==19)?1u:2u,1u);
  if(mode==18){
   memcpy(g_fake_queue+0x58,g_fake_queue+0x18,64);
   uint32_t competing=0x203u;memcpy(g_fake_queue+0x58+4,&competing,4);
  }
  for(unsigned frame=0;frame<(mode==20?42u:((mode==17||mode==19)?27u:(mode>=15?25u:320u)));++frame){
   if(frame==16&&mode==15){uint32_t unresolved=0x203u;memcpy(g_fake_queue+0x18+4,&unresolved,4);}
   if(frame==16&&(mode==16||mode==17||mode==19||mode==20)){
    setup_corpse_in_queue(0x101u,0x202u,2u,1u);
    if(mode==19){
     memcpy(g_fake_queue+0x58,g_fake_queue+0x18,64);
     uint32_t prior=0x203u,phase=1u;
     memcpy(g_fake_queue+0x58+4,&prior,4);
     memcpy(g_fake_queue+0x58+8,&phase,4);
    }
    if(mode==17||mode==19){
     uint64_t wrapper=UINT64_C(0x62928899DAC02979);
     memcpy(g_fake_registry+0xF32F18u+24u*3u,&wrapper,8);
    }
   }
   if(mode==9)h7_gen_reads=0;
   if(mode==10)h7_manager_reads=0;
   if(mode==11)h9_map_reads=0;
   if(mode==12){h9_bucket_reads=0;h7_buckets[0x202u%64u][0]=UINT32_MAX;}
   cc_factory_update((uintptr_t)g_fake_queue,.25f);
   if(mode==21 && h7_mode==9 && h7_manager_reads>=2){
    h7_mode=0;
    recovered=1;
   }
   if(recovered==1){
    CHECK(!g_mock_remove_calls,"recovery before removal prevents the request");
    CHECK(cc_next_life(0)==CC_MAX_LIVES,"recovery clears the settled queue entry");
    /* A second death cannot borrow the previous corpse's queue age. */
    memcpy(h7_record+0x14,&zero,4);
    memcpy(h7_record+0x19c,&terminal,4);
    recovered=2;
   }
   if((mode==17||mode==19)&&frame==25)
    CHECK(!g_mock_remove_calls,"wrapper still protected 2.25s after handoff");
  }
  if(mode==25)CHECK(g_mock_role==HF_SESSION_JOINER&&h7_manager_reads==2&&!g_mock_remove_calls,
                    "difficulty read demotion blocks authorization before final health confirmation");
  if(mode==26)CHECK(g_mock_remove_calls&&confirmed&&!late_reads,
                    "no game reads between final health confirmation and removal");
  if(mode==24)CHECK(g_mock_role==HF_SESSION_JOINER&&!g_mock_remove_calls,"demotion during final health confirmation blocks removal");
  if(mode>=21&&mode<=23)CHECK(recovered==2&&!g_mock_remove_calls,"new terminal state requires fresh settling");
  if(mode==21){
   CHECK(h7_manager_reads>=2&&!g_mock_remove_calls,"recovery during terminal sample cancels removal");
   unsigned fresh=cc_next_life(0);
   CHECK(fresh<CC_MAX_LIVES&&factory_lives[fresh].entity==0x202u&&factory_lives[fresh].elapsed<5.f,
         "second death starts a fresh queue timer");
  }
  printf("mode%d calls%u ops%u\n",mode,g_mock_remove_calls,cc_health_ops_left);CHECK((mode==1||mode==8||mode==17||mode==19||mode==20||mode==26)?g_mock_remove_calls>0:g_mock_remove_calls==0,"phase2 removes terminal or verified absent only; positive/nonterminal/mutation/error/phase1 refused");
  CHECK(cc_health_attempts_total==256,"functional policy never renews/consumes process diagnostic allowance");
 }
 h7_setup();cc_health_ops_left=0;CcHealthSnapshot s=cc_health_removal_snapshot(&api,self,0x202u,h7_desc);CHECK(!s.identity_valid&&!h7_api_ops,"exhausted shared budget fails closed without reads");
 /* A failed terminal confirmation cannot authorize removal. */
 h7_setup();
 memset(h7_record+0x14,0,4);
 uint32_t dead=2;
 memcpy(h7_record+0x19c,&dead,4);
 s=cc_health_removal_snapshot(&api,self,0x202u,h7_desc);
 CHECK(s.identity_valid&&s.current==0&&s.life==2,"stable terminal sample");
 unsigned terminal_reads=h9_reads;
 for(unsigned n=1;n<=terminal_reads;++n){
  h7_setup();
  memset(h7_record+0x14,0,4);
  memcpy(h7_record+0x19c,&dead,4);
  h9_fail_read=n;
  s=cc_health_removal_snapshot(&api,self,0x202u,h7_desc);
  CHECK(!s.identity_valid,"each terminal-path read failure refuses removal");
 }
 /* Every individual absent-path read failure and operation budget fails closed. */
 h7_setup();h7_buckets[0x202u%64u][0]=UINT32_MAX;
 s=cc_health_removal_snapshot(&api,self,0x202u,h7_desc);
 CHECK(s.absent_valid&&s.identity_valid&&!s.current_valid&&!s.life_valid,"verified absent snapshot is explicit, never fabricated zero health");
 unsigned reads=h9_reads,ops=s.ops;
 for(unsigned n=1;n<=reads;++n){h7_setup();h7_buckets[0x202u%64u][0]=UINT32_MAX;h9_fail_read=n;
  s=cc_health_removal_snapshot(&api,self,0x202u,h7_desc);CHECK(!s.absent_valid&&!s.identity_valid,"each absent-path read failure refuses removal");}
 for(unsigned n=0;n<ops;++n){h7_setup();h7_buckets[0x202u%64u][0]=UINT32_MAX;cc_health_ops_left=n;
  s=cc_health_removal_snapshot(&api,self,0x202u,h7_desc);CHECK(!s.absent_valid&&!s.identity_valid,"every insufficient absent-path op budget refuses removal");}
 h7_setup();h7_manager.count=0;h7_buckets[0x202u%64u][0]=UINT32_MAX;
 s=cc_health_removal_snapshot(&api,self,0x202u,h7_desc);CHECK(s.absent_valid,"empty HealthManager supports validated teardown absence");
 printf("live_protection_test: %u checks, %u failed\n",g_checks,g_failed);return g_failed?1:0;
}

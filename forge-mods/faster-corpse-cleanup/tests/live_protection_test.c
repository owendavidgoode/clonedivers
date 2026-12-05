#define main original_cleanup_main
#include "corpse_cleanup_test.c"
#undef main
int main(void){
 HfApi api={0};api.size=sizeof api;api.version=16;api.global=h7_global;api.read=h7_read;api.build_id=mock_build_id;api.mod_id=mock_mod_id;api.mod_folder=mock_mod_folder;api.mods=mock_mods;api.component_record=mock_component_record;api.write=mock_write;api.on=mock_on;api.on_game_thread=mock_on_game_thread;api.hook=mock_hook;api.code_matches=mock_code_matches;api.module_base=mock_module_base;const HfApi* ap=&api;self=(HfMod*)&ap;
 /* Actual factory removal path, original native phase2, authority and age gates. */
 for(int mode=0;mode<8;++mode){
  h7_setup();g_mock_reloc_em_enabled=0;g_fake_registry_override=0;g_mock_fail_em_bulk_snapshot=0;g_mock_role=HF_SESSION_HOST;g_mock_state=HF_STATE_MISSION;
  config.enabled=1;config.extra_cleanup=1;config.seconds=5;g_corpse_explicit_delay=5;g_session_menu_edit_mtime=0;g_last_host_opts=cd_host_options_defaults();g_last_host_opts_init=1;
  setup_corpse_in_queue(0x101u,0x202u,2u,1u);cc_clear_factory_lives();factory_registry=0;factory_game=g_fake_game_base;s_em_desc_base=0;factory_time=0;factory_credit=0;factory_stamp=0;
  InterlockedExchange(&stopped,0);InterlockedExchange(&factory_thread,(LONG)GetCurrentThreadId());factory_in_mission=1;factory_observing=0;original_queue_update=noop_queue_update;
  cc_removal_diagnostic_count=120;cc_health_attempts_total=256;g_mock_remove_calls=0;g_last_removed_entity=0;native_remove_entity=mock_remove_entity;g_remove_emits_kill=0;
  api.game_state=mock_game_state;api.session=mock_session;api.log=mock_log;hf=&api;
  int32_t zero=0;uint32_t terminal=2;
  if(mode==1){memcpy(h7_record+0x14,&zero,4);memcpy(h7_record+0x19c,&terminal,4);}
  if(mode==2)memcpy(h7_record+0x14,&zero,4);
  if(mode==3)h7_mode=2;
  if(mode==4)h7_gens[0x202u]=1;
  if(mode==5)memcpy(h7_record+0x19c,&terminal,4); /* positive overrides contradictory terminal */
  if(mode==6)h7_mode=4;
  for(unsigned frame=0;frame<320;++frame){cc_factory_update((uintptr_t)g_fake_queue,.25f);}
  printf("mode%d calls%u ops%u\n",mode,g_mock_remove_calls,cc_health_ops_left);CHECK(mode==1?g_mock_remove_calls>0:g_mock_remove_calls==0,"actual phase2 removal requires current terminal nonpositive health; caps do not disable protection");
  CHECK(cc_health_attempts_total==256,"functional policy never renews/consumes process diagnostic allowance");
 }
 h7_setup();cc_health_ops_left=0;CcHealthSnapshot s=cc_health_removal_snapshot(&api,self,0x202u,h7_desc);CHECK(!s.identity_valid&&!h7_api_ops,"exhausted shared budget fails closed without reads");
 printf("live_protection_test: %u checks, %u failed\n",g_checks,g_failed);return g_failed?1:0;
}

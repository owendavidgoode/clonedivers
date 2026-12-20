#define main original_attribution_suite_main
#include "attribution_test.c"
#undef main
#include <stdarg.h>
static unsigned diagnostic_logs;
static char diagnostic_log[2048];
static void DiagnosticLog(HfMod* m,const char* format,...){(void)m;va_list a;va_start(a,format);vsnprintf(diagnostic_log,sizeof diagnostic_log,format,a);va_end(a);++diagnostic_logs;}
static CaContext diagnostic_reset(CaDiagnostic* d){CaContext c=reset();CaDiagnosticInit(d);c.diagnostic=d;return c;}
int main(void){
 const float p[3]={1,2,3},dir[3]={0,3,4};CaDiagnostic d;CaContext c;
 const char* expected[]={"source_alive","source_authority","source_native_creditor","wielder_ancestry_or_read","source_faction","mission_or_api","mission_or_api","source_generation","source_generation","health_descriptor_identity","health_descriptor_identity","source_health_or_life","source_health_or_life","player_avatar_unresolved_or_source","mission_or_api","health_descriptor_identity"};
 for(unsigned test=0;test<16;++test){c=diagnostic_reset(&d);
  switch(test){case 0:alive=0;break;case 1:authority=0;break;case 2:creditor_peer=1;break;case 3:wielder=99;break;case 4:mask=2;break;case 5:role=HF_SESSION_JOINER;break;case 6:state=HF_STATE_SHIP;break;case 7:read_failure=1;break;case 8:missing_global=1;break;case 9:descriptor[20]=0;break;case 10:{uint64_t r=0x4d1c334d294dfa97ULL;put(descriptor,0,&r,8);break;}case 11:{int32_t hp=0;put(record,0x14,&hp,4);break;}case 12:{uint32_t life=1;put(record,0x19c,&life,4);break;}case 13:player_entity=eid;break;case 14:api.size=offsetof(HfApi,entity_of_network);break;case 15:{uint32_t stale=eid+1;put(descriptor,8,&stale,4);break;}}
  CHECK(CaProjectile(&c,eid,1,236,p,dir)==0);CHECK(!projectiles&&!explosions&&!legacy_calls);CHECK(!strcmp(d.stage,expected[test]));CHECK(!strcmp(d.phase,"initial_emitter"));
  CHECK(d.creditor_observation==(test==2?0:-1));
 }
 c=diagnostic_reset(&d);package_state=HF_PACKAGE_LOADING;CHECK(CaProjectile(&c,eid,1,236,p,dir)==HF_ACT_WAITING);CHECK(!strcmp(d.stage,"payload_package_waiting")&&d.creditor_observation==1&&!projectiles);
 c=diagnostic_reset(&d);
 ca_republic_bolt.type=352;
 api.load_package=ship_load;
 ship_package_state=HF_PACKAGE_LOADING;
 CHECK(CaProjectile(&c,eid,1,352,p,dir)==HF_ACT_WAITING && loads==2 && !projectiles);
 CHECK(!strcmp(d.stage,"payload_package_waiting") && !strcmp(d.phase,"payload_ready"));
 ship_package_state=0;
 CHECK(!CaProjectile(&c,eid,1,352,p,dir) && loads==4 && !projectiles);
 CHECK(!strcmp(d.stage,"payload_package_refused") && d.creditor_observation==1);
 ship_package_state=HF_PACKAGE_RESIDENT;
 mutate_lookup=1;
 CHECK(!CaProjectile(&c,eid,1,352,p,dir) && !projectiles && !legacy_calls);
 CHECK(!strcmp(d.stage,"source_native_creditor") && !strcmp(d.phase,"final_emitter"));
 ca_republic_bolt.type=0;
 c=diagnostic_reset(&d);
 CHECK(!CaProjectile(&c,eid,1,352,p,dir) && !strcmp(d.stage,"payload_not_whitelisted") && !loads);
 c=diagnostic_reset(&d);package_state=0;CHECK(!CaExplosion(&c,eid,1,194,p));CHECK(!strcmp(d.stage,"payload_package_refused")&&d.creditor_observation==1);
 c=diagnostic_reset(&d);wrong_row=1;CHECK(!CaProjectile(&c,eid,1,236,p,dir));CHECK(!strcmp(d.stage,"payload_live_row"));
 c=diagnostic_reset(&d);CHECK(!CaExplosion(&c,eid,1,UINT32_MAX,p));CHECK(!strcmp(d.stage,"payload_not_whitelisted"));
 c=diagnostic_reset(&d);queue.count=256;CHECK(!CaExplosion(&c,eid,1,194,p));CHECK(!strcmp(d.stage,"explosion_queue_capacity"));
 c=diagnostic_reset(&d);system_object.running=0;CHECK(!CaProjectile(&c,eid,1,236,p,dir));CHECK(!strcmp(d.stage,"projectile_system_running"));
 c=diagnostic_reset(&d);missing_creditor=1;CHECK(!CaProjectile(&c,eid,1,236,p,dir));CHECK(!strcmp(d.stage,"creditor_function")&&d.creditor_observation==-1);
 c=diagnostic_reset(&d);mutate_lookup=1;CHECK(!CaExplosion(&c,eid,1,194,p));CHECK(!strcmp(d.stage,"source_native_creditor")&&!strcmp(d.phase,"final_emitter")&&d.creditor_observation==0);
 c=diagnostic_reset(&d);mutate_lookup=4;CHECK(!CaExplosion(&c,eid,1,194,p));CHECK(!strcmp(d.stage,"source_generation")&&!strcmp(d.phase,"final_emitter")&&d.creditor_observation==-1);
 c=diagnostic_reset(&d);{CaSourceCache cache={0};CaContext selected={0};uint32_t picked=0;CHECK(!CaChooseSource(&c,&cache,admitted,1,999,0x12345678ULL,&selected,&picked));CHECK(!strcmp(d.stage,"source_policy")&&d.creditor_observation==-1);}
 c=diagnostic_reset(&d);{CaSourceCache cache={0};CaContext selected={0};uint32_t picked=0;creditor_peer=1;CHECK(!CaChooseSource(&c,&cache,admitted,1,0,0,&selected,&picked));CHECK(!strcmp(d.stage,"selection_candidates_exhausted")&&!strcmp(d.last_candidate,"source_native_creditor"));}
 c=diagnostic_reset(&d);CHECK(CaProjectile(&c,eid,1,236,p,dir)==HF_ACT_REQUESTED);CHECK(!strcmp(d.stage,"requested")&&!strcmp(d.phase,"complete")&&d.creditor_observation==1);
 c=diagnostic_reset(&d);{
    /* A search cap is a per-attempt miss. The next scheduled payload
     * continues at the same cursor, and even cached sources are rechecked. */
    CaSourceCache cache={0};CaContext selected={0};uint32_t picked=0;
    uint8_t denied[32]={0};
    uintptr_t rows[65];rows[0]=(uintptr_t)descriptor;
    for(unsigned i=1;i<65;++i)rows[i]=(uintptr_t)denied;
    health.descriptors=rows;health.count=65;cache.cursor=1;
    CHECK(!CaChooseSource(&c,&cache,admitted,1,0,0,&selected,&picked));
    CHECK(cache.cursor==65&&!cache.entity&&!picked&&!projectiles&&!explosions&&!legacy_calls);
    CHECK(!strcmp(d.stage,"selection_candidates_exhausted")&&!strcmp(d.last_candidate,"none"));
    CHECK(CaChooseSource(&c,&cache,admitted,1,0,0,&selected,&picked));
    CHECK(cache.cursor==66&&cache.entity==eid&&picked==eid);
    creditor_peer=1;
    CHECK(!CaChooseSource(&c,&cache,admitted,1,0,0,&selected,&picked));
    CHECK(cache.cursor==130&&!cache.entity&&!picked&&!projectiles&&!explosions&&!legacy_calls);
    CHECK(!strcmp(d.stage,"selection_candidates_exhausted")&&!strcmp(d.last_candidate,"source_native_creditor"));
 }
 c=diagnostic_reset(&d);CHECK(CaProjectile(&c,eid,1,236,p,dir)==HF_ACT_REQUESTED);
 /* A second/reentrant consumer's distinct diagnostic cannot overwrite the first. */
 CaDiagnostic first=d,other;CaContext nested=diagnostic_reset(&other);creditor_peer=1;CHECK(!CaExplosion(&nested,eid,1,194,p));CHECK(d.stage==first.stage && d.phase==first.phase && d.last_candidate==first.last_candidate && d.creditor_observation==first.creditor_observation);CHECK(!strcmp(other.stage,"source_native_creditor"));
 c=diagnostic_reset(&d);package_state=HF_PACKAGE_LOADING;int rc=CaProjectile(&c,eid,1,236,p,dir);api.log=DiagnosticLog;unsigned refused=0,accepted=0;diagnostic_logs=0;unsigned reads=trace_reads,hash_before=trace_hash;
 for(unsigned i=0;i<40;++i)CaReport(&c,"diagnostic-fixture",eid,c.resource,1,rc,&refused,&accepted);
 CHECK(diagnostic_logs==10&&refused==40&&!accepted);CHECK(trace_reads==reads&&trace_hash==hash_before);CHECK(strstr(diagnostic_log,"failure_stage=payload_package_waiting")&&strstr(diagnostic_log,"creditor_observation=1"));
 for(unsigned i=0;i<20;++i)CaReport(&c,"diagnostic-success-fixture",eid,c.resource,1,HF_ACT_REQUESTED,&refused,&accepted);
 CHECK(diagnostic_logs==19&&refused==40&&accepted==20);CHECK(trace_reads==reads&&trace_hash==hash_before);
 printf("PASS %u diagnostic reason/phase/credit observation/independent context/bounded read-free log checks; no game launched\n",checks);return 0;
}

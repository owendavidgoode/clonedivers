#define main ChaosBaselineMain
#include "chaos_test.c"
#undef main

#include "carbon51_extended.inc"

static int audio_ready, audio_result, audio_calls;
static bool AudioReady51(void) { return audio_ready != 0; }
static int AudioSet51(unsigned short voices) { CHECK(voices==512); ++audio_calls; return audio_result; }

int main(void)
{
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    HfApi api={0}; api.version=20; api.size=sizeof api;
    api.log=Log; api.session=Session; api.game_state=GameState;
    api.read=MockRead; api.write=MockWrite; api.module_base=MockModuleBase;
    api.read_code=MockReadCode; api.global=MockGlobal;
    hf=&api; ownership_test_api=&api; self=(HfMod*)&ownership_test_api;
    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT,5);
    ResetMockCountersAndModState();
    role=HF_SESSION_SOLO; game_state=HF_STATE_MISSION;
    config=ChaosDefaults(); g_native_faction=CHAOS_BOTS; g_pins_ok=1;
    BuildPreloadList((uintptr_t)g_arena_game,CHAOS_BUGS);
    g_faction_resident[CHAOS_BUGS]=1;
    ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);
    CHECK(g_preload_built[CHAOS_BUGS]);
    CHECK(ChaosIsProvenNonWalkingResource(CHAOS_ENTITY_BUG_BREACH));
    float anchor[3]={250,250,10},target[3]={100,200,10};
    clock_state.age=100;
    CHECK(OpenChaosBugBreach((uintptr_t)g_arena_game,5,9,anchor,target,1)==9);
    CHECK(g_last_spawned_resource==CHAOS_ENTITY_BUG_BREACH);
    CHECK(g_req_entity_spawn_calls==1 && g_roster_calls==0 && g_fx_calls==1);
    CHECK(g_bug_breaches[0].bursts==1);
    clock_state.age=103.19;ServiceChaosBugBreaches((uintptr_t)g_arena_game,0);CHECK(g_fx_calls==1);
    clock_state.age=103.2;ServiceChaosBugBreaches((uintptr_t)g_arena_game,0);CHECK(g_fx_calls==2);
    clock_state.age=106.39;ServiceChaosBugBreaches((uintptr_t)g_arena_game,0);CHECK(g_fx_calls==2);
    clock_state.age=106.4;ServiceChaosBugBreaches((uintptr_t)g_arena_game,0);CHECK(g_fx_calls==3);
    clock_state.age=100;
    unsigned phases[3]={0};
    for (unsigned q=0;q<g_spawn_queue.count;++q) {
        ChaosSpawnJob* job=&g_spawn_queue.jobs[(g_spawn_queue.head+q)%UK_SPAWN_QUEUE_CAP];
        double radius=hypot(job->pos[0]-anchor[0],job->pos[1]-anchor[1]);
        CHECK(radius>=1.499 && radius<=4.801 && job->flags==0x24u);
        unsigned phase=(unsigned)((job->not_before-100.4+0.01)/3.2);
        CHECK(phase<3); ++phases[phase];
    }
    CHECK(phases[0]==3 && phases[1]==3 && phases[2]==3);
    for (unsigned frame=0;frame<110;++frame) {
        clock_state.age=100.0+frame*0.1;
        ServiceChaosBugBreaches((uintptr_t)g_arena_game,0);
        unsigned before=g_roster_calls;
        DrainTheaterSpawnQueue((uintptr_t)g_arena_game,(uintptr_t)g_director_mem);
        CHECK(g_roster_calls-before<=2);
        if (frame<4) CHECK(g_roster_calls==0);
    }
    CHECK(g_roster_calls==9 && g_fx_calls==3 && g_burst_calls==3);
    CHECK(g_remove_entity_calls==1 && !g_bug_breaches[0].id && !g_spawn_queue.count);
    CHECK(OpenChaosBugBreach((uintptr_t)g_arena_game,5,6,anchor,target,1)==6);
    ChaosSpawnJob other={0}; other.faction=CHAOS_SQUIDS;
    CHECK(ChaosSpawnQueuePush(&g_spawn_queue,&other));
    clock_state.age+=14;
    ServiceChaosBugBreaches((uintptr_t)g_arena_game,0);
    CHECK(g_remove_entity_calls==2 && g_spawn_queue.count==1);
    CHECK(g_spawn_queue.jobs[g_spawn_queue.head].faction==CHAOS_SQUIDS);
    ChaosSpawnQueueReset(&g_spawn_queue);
    CHECK(OpenChaosBugBreach((uintptr_t)g_arena_game,5,6,anchor,target,1)==6);
    ServiceChaosBugBreaches((uintptr_t)g_arena_game,1);
    CHECK(g_remove_entity_calls==3 && !g_spawn_queue.count);

    /* 0.5.53: 4-portal pool coalesces nearby (<65 m, <6.0 s) top-ups and defers (0 bare-ground jobs) when all 4 busy! */
    CHECK(OpenChaosBugBreach((uintptr_t)g_arena_game,5,3,anchor,target,1)==3);
    CHECK(OpenChaosBugBreach((uintptr_t)g_arena_game,5,3,anchor,target,1)==3);
    unsigned spawns=g_req_entity_spawn_calls;
    CHECK(EnqueueTheaterPlatoonEx(CHAOS_BUGS,5,3,0x24,anchor,target,1)==3);
    CHECK(g_req_entity_spawn_calls==spawns && g_spawn_queue.count==9);
    unsigned ground_jobs=0;for(unsigned i=0;i<g_spawn_queue.count;++i)if(!g_spawn_queue.jobs[(g_spawn_queue.head+i)%UK_SPAWN_QUEUE_CAP].breach_id)++ground_jobs;
    CHECK(ground_jobs==0);
    float anchor3[3]={400,250,10},anchor4[3]={550,250,10},anchor5[3]={700,250,10};
    CHECK(OpenChaosBugBreach((uintptr_t)g_arena_game,5,3,anchor3,target,1)==3);
    CHECK(OpenChaosBugBreach((uintptr_t)g_arena_game,5,3,anchor4,target,1)==3);
    CHECK(EnqueueTheaterPlatoonEx(CHAOS_BUGS,5,3,0x24,anchor5,target,1)==0);
    for(unsigned i=0;i<g_spawn_queue.count;++i)CHECK(g_spawn_queue.jobs[(g_spawn_queue.head+i)%UK_SPAWN_QUEUE_CAP].breach_id!=0);
    ServiceChaosBugBreaches((uintptr_t)g_arena_game,1);ChaosSpawnQueueReset(&g_spawn_queue);
    ChaosSpawnJob filler={0};while(g_spawn_queue.count<UK_SPAWN_QUEUE_CAP)CHECK(ChaosSpawnQueuePush(&g_spawn_queue,&filler));
    unsigned removals=g_remove_entity_calls;
    CHECK(!OpenChaosBugBreach((uintptr_t)g_arena_game,5,3,anchor,target,1));
    CHECK(g_remove_entity_calls==removals+1 && !g_bug_breaches[0].id);
    ChaosSpawnQueueReset(&g_spawn_queue);
    int known[3]={100,50,50},zero[3]={0};
    for(int f=0;f<3;++f) CHECK(ChaosD12CloneWarsRatioRoom(0,known,known,zero,f,200)==0);
    known[1]=0; CHECK(ChaosD12CloneWarsRatioRoom(0,known,known,zero,1,150)==50);
    CHECK(ChaosD12CloneWarsRatioChoose(0,known,known,zero,7,2,150)==1);
    g_ultrakill.voices_raised=0;
    CHECK(ChaosApplyWwiseVoiceLimit(NULL,AudioReady51)==-1);
    CHECK(ChaosApplyWwiseVoiceLimit(AudioSet51,AudioReady51)==0 && audio_calls==0);
    audio_ready=1; audio_result=2;
    CHECK(ChaosApplyWwiseVoiceLimit(AudioSet51,AudioReady51)==-2 && !g_ultrakill.voices_raised);
    audio_result=1;
    CHECK(ChaosApplyWwiseVoiceLimit(AudioSet51,AudioReady51)==1 && g_ultrakill.voices_raised);
    CHECK(ChaosApplyWwiseVoiceLimit(AudioSet51,AudioReady51)==1 && audio_calls==2);
    CarbonAbiTests51(&api);
    CarbonPolicyTests51();
    printf("PASS %u Carbon 0.5.51 portal, quota and audio checks\n",checks);
    return 0;
}

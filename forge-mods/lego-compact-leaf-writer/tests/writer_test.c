/* Replay writer lifetime and fault cases with the current leaf dispatch fixture. */
#define main inherited_leaf_main
#include "leaf_test.c"
#undef main

static volatile LONG capturing, recurse;

static void serialized_capture(const se_observe_context *ctx, se_observation_result *result, const void *user)
{
    CHECK(InterlockedIncrement(&capturing)==1);
    capture(ctx,result,user);
    Sleep(1);
    InterlockedDecrement(&capturing);
}

static uint32_t recursive_outer(void *m,void *p,void *g)
{
    if (InterlockedExchange(&recurse,0)) {
        invoke();
        _mm_setcsr(entry_csr);
        SetLastError(entry_error);
    }
    return fake_outer(m,p,g);
}

static void parallel_calls(unsigned count)
{
    HANDLE threads[GW_SLOTS];
    setup(0,1);
    state.capture=serialized_capture;
    block=1;
    resume_event=CreateEventW(NULL,TRUE,FALSE,NULL);
    CHECK(resume_event);
    for(unsigned i=0;i<count;i++) {
        threads[i]=CreateThread(NULL,0,worker,NULL,0,NULL);
        CHECK(threads[i]);
    }
    for(unsigned i=0;i<10000 && blocked!=(LONG)count;i++) Sleep(1);
    CHECK(blocked==(LONG)count && state.inflight==count && !state.fatal);
    block=0;
    if(count==GW_SLOTS) {
        invoke();
        CHECK(state.fatal==GW_CAPACITY && state.failed==1 && state.inflight==GW_SLOTS);
    }
    SetEvent(resume_event);
    CHECK(WaitForMultipleObjects(count,threads,TRUE,10000)==WAIT_OBJECT_0);
    for(unsigned i=0;i<count;i++) CloseHandle(threads[i]);
    CloseHandle(resume_event);
    CHECK(state.corrected==count && !state.inflight && !capturing);
    if(count==GW_SLOTS) {
        invoke();
        CHECK(state.corrected==count+1 && state.fatal==GW_CAPACITY && !state.inflight);
    } else CHECK(!state.failed && !state.fatal);
}

int main(int argc,char **argv)
{
    CHECK(argc==2);
    for(unsigned i=0;i<37;i++) {
        char path[2048];
        snprintf(path,sizeof path,"%s/skin-invocation-%06u.bin",argv[1],i+1);
        FILE *f=fopen(path,"rb");
        CHECK(f && fread(files[i],1,sizeof files[i],f)==sizeof files[i] && fgetc(f)==EOF);
        fclose(f);
        setup(i,1);
        invoke();
        CHECK(state.corrected==1 && done==1 && !state.fatal && last.replaced==last.expected);
    }
    setup(0,1);
    for(unsigned i=0;i<37;i++) invoke();
    state.diagnostics_closed=state.teardown=1;
    se_stop(&binding);
    for(unsigned i=0;i<200;i++) invoke();
    CHECK(state.corrected==237 && !state.failed && !state.fatal);

    setup(0,1);
    state.approved_next=*se_next_slot(&binding)=(void*)recursive_outer;
    recurse=1;
    invoke();
    CHECK(state.corrected==2 && state.peak==2 && !state.fatal);
    parallel_calls(13);
    parallel_calls(GW_SLOTS);

    setup(0,1);
    refuse_capture=1;
    invoke();
    CHECK(state.fatal==GW_CAPTURE && state.failed==1);
    refuse_capture=0;
    invoke();
    CHECK(state.corrected==1 && state.fatal==GW_CAPTURE);
    setup(0,1);
    state.ready=0;
    invoke();
    CHECK(state.warmup==1 && !state.matched && !state.fatal);
    setup(0,1);
    *se_next_slot(&binding)=(void*)recursive_outer;
    invoke();
    CHECK(state.fatal==GW_CHAIN && state.failed==1);
    *se_next_slot(&binding)=(void*)fake_outer;
    invoke();
    CHECK(state.corrected==1 && state.fatal==GW_CHAIN);
    printf("PASS %ld writer checks: retained37/74,237continuous,13parallel,32capacity,recursion,fatalcontinuation,environment\n",checks);
    return 0;
}

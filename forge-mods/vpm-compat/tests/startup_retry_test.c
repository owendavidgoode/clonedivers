/* Exercise the bootstrap gate only. No vendor mapping, module access or writes. */
#include "layout_patch.h"
static unsigned event_at_call;
static int fail_instruction_read;
static int unavailable(uintptr_t at,void *out,size_t length)
{
    (void)at;(void)out;(void)length;
    return 1;
}
static unsigned probes, patches, colors, starts, logs, calls;
static int layout_status, patch_status, colors_status, vendor_status, absent, wrong;
static int fake_layout(CompatRead read, uintptr_t base, int32_t *offset, uint32_t *capacity)
{
    (void)read;(void)base;
    ++probes;*offset=32;*capacity=4096;
    return layout_status;
}
static int fake_patch(CompatRead read, CompatWrite write, uintptr_t image, size_t size, int32_t offset)
{
    (void)read;(void)write;(void)image;(void)size;(void)offset;
    ++patches;
    if (fail_instruction_read) return compat_patch(unavailable,write,image,size,offset);
    return patch_status;
}
static int fake_colors(CompatRead read, CompatWrite write, uintptr_t image, size_t size)
{
    (void)read;(void)write;(void)image;(void)size;
    ++colors;return colors_status;
}
#define compat_layout fake_layout
#define compat_patch fake_patch
#define compat_disable_colors fake_colors
#include "../src/vpm_compat.c"

#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"FAIL at %d: %s\n",__LINE__,#x);return 1; } } while(0)
static int fake_start(const HfApi *api,HfMod *mod)
{
    (void)api;(void)mod;
    ++starts;return vendor_status;
}
static uintptr_t fake_base(const char *name,size_t *size)
{
    ++calls;*size=0x1000000u;
    if (calls==event_at_call) {
        EntitiesReady(NULL,HF_EVENT_ENTITIES_READY,NULL);
        EntitiesReady(NULL,HF_EVENT_ENTITIES_READY,NULL);
    }
    if (!strcmp(name,"game.dll")) return absent?0u:1u;
    return wrong?3u:2u;
}
static void fake_log(HfMod *mod,const char *text,...)
{
    (void)mod;(void)text;++logs;
}
static void event(void)
{
    EntitiesReady(NULL,HF_EVENT_ENTITIES_READY,NULL);
}
int main(void)
{
    unsigned checks=0;
    HfApi api={0};
    api.module_base=fake_base;api.log=fake_log;
    hf=&api;vendor=(HMODULE)(uintptr_t)2;vendor_init=fake_start;
    Probe(NULL,0);
    CHECK(!calls);
    absent=1;event();Probe(NULL,0);
    CHECK(calls==2 && logs==1 && !attempted && !probes);
    event();Probe(NULL,100);
    CHECK(calls==2 && !attempted);
    absent=0;layout_status=COMPAT_NOT_READABLE;
    for (unsigned i=1;i<WAIT_LIMIT;++i) Probe(NULL,i*WAIT_INTERVAL_MS);
    CHECK(!ready && !attempted && logs==2 && probes==WAIT_LIMIT-1);
    CHECK(!colors && !patches && !starts);
    Probe(NULL,3000);
    CHECK(calls==2*WAIT_LIMIT);
    event();layout_status=0;Probe(NULL,3100);
    CHECK(attempted && starts==1 && colors==1 && patches==1);
    event();Probe(NULL,5000);
    CHECK(starts==1 && colors==1 && patches==1);
    /* Deterministic interleaving. A new loader event arrives after the
     * game thread claims its final read but before failure is reported. */
    attempted=0;wait_count=0;next_check=0;calls=patches=starts=colors=logs=0;
    event_at_call=WAIT_LIMIT*2u-1u;layout_status=COMPAT_NOT_READABLE;
    event();
    for (unsigned i=0;i<WAIT_LIMIT;++i) Probe(NULL,i*WAIT_INTERVAL_MS);
    CHECK(ready && !attempted && wait_count==0 && calls==WAIT_LIMIT*2u);
    CHECK(!starts && !colors && !patches);
    layout_status=0;
    Probe(NULL,WAIT_LIMIT*WAIT_INTERVAL_MS-1);
    CHECK(!attempted && !starts && calls==WAIT_LIMIT*2u);
    Probe(NULL,WAIT_LIMIT*WAIT_INTERVAL_MS);
    CHECK(attempted && starts==1 && colors==1 && patches==1);
    event();Probe(NULL,5000);
    CHECK(starts==1 && colors==1 && patches==1);
    /* Repeated events earn one bounded new window if still unreadable. */
    attempted=0;wait_count=0;next_check=0;calls=patches=starts=colors=logs=0;
    layout_status=COMPAT_NOT_READABLE;event();
    for (unsigned i=0;i<3*WAIT_LIMIT;++i) Probe(NULL,i*WAIT_INTERVAL_MS);
    CHECK(!attempted && !ready && calls==4u*WAIT_LIMIT);
    CHECK(!starts && !colors && !patches && wait_count==0);
    event_at_call=0;
    for (unsigned mode=0;mode<5;++mode) {
        wrong=mode==0;layout_status=mode==1;patch_status=mode==2;
        colors_status=mode==3;vendor_status=mode==4;
        attempted=0;patches=colors=starts=logs=0;
        event();Probe(NULL,6000);event();Probe(NULL,8000);
        CHECK(attempted && logs);
        CHECK(patches==(mode>=2));
        CHECK(colors==(mode>=3));
        CHECK(starts==(mode==4));
    }
    /* A transient instruction read shares the layout budget. Recheck all
     * witnesses on retry and never retry any possible write failure. */
    wrong=0;layout_status=colors_status=vendor_status=0;
    attempted=0;wait_count=0;next_check=0;calls=patches=starts=colors=logs=probes=0;
    fail_instruction_read=1;
    event();Probe(NULL,0);
    CHECK(!attempted && patches==1 && !colors && !starts && wait_count==1);
    fail_instruction_read=0;event();Probe(NULL,WAIT_INTERVAL_MS-1);
    CHECK(!attempted && patches==1 && !colors && !starts);
    Probe(NULL,WAIT_INTERVAL_MS);event();Probe(NULL,2u*WAIT_INTERVAL_MS);
    CHECK(attempted && probes==2 && patches==2 && colors==1 && starts==1);
    attempted=0;wait_count=0;next_check=0;calls=patches=starts=colors=logs=probes=0;
    layout_status=COMPAT_NOT_READABLE;event();Probe(NULL,0);
    layout_status=0;fail_instruction_read=1;
    for (unsigned i=1;i<=WAIT_LIMIT;++i) Probe(NULL,i*WAIT_INTERVAL_MS);
    CHECK(!ready && !attempted && !wait_count && patches==WAIT_LIMIT-1 && !colors && !starts);
    event();fail_instruction_read=0;layout_status=1;Probe(NULL,5000);
    CHECK(attempted && patches==WAIT_LIMIT-1 && !colors && !starts);
    for (int failure=1;failure<=3;++failure) {
        attempted=0;wait_count=0;next_check=0;patches=starts=colors=0;
        layout_status=0;patch_status=failure;
        event();Probe(NULL,0);patch_status=0;event();Probe(NULL,5000);
        CHECK(attempted && patches==1 && !colors && !starts);
    }
    /* Replayed load notifications after a successful bind must stay inert. */
    attempted=0;wait_count=0;next_check=0;patches=starts=colors=0;
    for(unsigned i=0;i<64;++i){
        event();
        Probe(NULL,5000u+i*WAIT_INTERVAL_MS);
        CHECK(attempted && patches==1 && colors==1 && starts==1);
    }
    printf("startup_retry_test: %u checks, 0 failed\n",checks);
    return 0;
}

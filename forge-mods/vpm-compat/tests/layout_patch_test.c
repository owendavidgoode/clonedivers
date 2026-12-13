#include <windows.h>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "layout_patch.h"

#define SIZE 0x1000000u
static uint8_t image[SIZE],game[SIZE],original[SIZE];
static unsigned writes,fail_at,reads,fail_read;
static int Read(uintptr_t at,void* out,size_t size)
{
    if (++reads==fail_read) return 1;
    memcpy(out,(void*)at,size);return 0;
}
static int Write(uintptr_t at,const void* data,size_t size)
{
    writes++;
    if (writes==fail_at) { memcpy((void*)at,data,size/2); return 1; }
    memcpy((void*)at,data,size);return 0;
}
static void Reset(void)
{
    memset(image,0xCC,sizeof image);
    for (unsigned i=0;i<12;i++) memcpy(image+compat_sites[i].rva,compat_sites[i].bytes,compat_sites[i].size);
    memcpy(original,image,sizeof image);
    writes=fail_at=reads=fail_read=0;
}
static void Witness(int32_t offset,uint32_t count)
{
    const unsigned rvas[]={0xFD9DDB,0x6F41F4,0xFDA1C2,0xFDC06C};
    const uint8_t prefix[4][3]={{0x48,0x8d,0x80},{0x49,0x8d,0x85},{0x8b,0xd0,0xba},{0xf3,0,0x3d}};
    int32_t values[]={offset/8,offset,(int32_t)count,(int32_t)count};
    for (unsigned i=0;i<4;i++) {memcpy(game+rvas[i],prefix[i],3);memcpy(game+rvas[i]+3,&values[i],4);}
}
static unsigned checks;
#undef assert
#define assert(x) do { ++checks; if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);ExitProcess(1);} } while(0)
int main(void)
{
    int32_t offset;uint32_t count;
    Witness(0xF32F18,2048);
    assert(!compat_layout(Read,(uintptr_t)game,&offset,&count));
    assert(offset==0xF32F18 && count==2048);
    Witness(-0x1800000,4096);
    assert(!compat_layout(Read,(uintptr_t)game,&offset,&count));
    assert(offset==-0x1800000 && count==4096);
    game[0x6F41F7]^=8; assert(compat_layout(Read,(uintptr_t)game,&offset,&count));
    Witness(-0x1800000,4096);game[0xFDA1C5]^=1;
    assert(compat_layout(Read,(uintptr_t)game,&offset,&count));
    Witness(0xF32F18,8192);assert(compat_layout(Read,(uintptr_t)game,&offset,&count));
    Witness(0,2048);assert(compat_layout(Read,(uintptr_t)game,&offset,&count));
    for (unsigned i=0;i<4;i++) {
        const unsigned rvas[]={0xFD9DDB,0x6F41F4,0xFDA1C2,0xFDC06C};
        Witness(-0x1800000,4096);game[rvas[i]]^=1;
        assert(compat_layout(Read,(uintptr_t)game,&offset,&count));
    }
    Reset();offset=-0x1800000;
    assert(!compat_patch(Read,Write,(uintptr_t)image,SIZE,offset));
    assert(writes==12);
    for(unsigned i=0;i<12;i++) {
        const CompatSite* s=&compat_sites[i];
        int32_t actual;memcpy(&actual,image+s->rva+s->size-4,4);assert(actual==offset);
        memcpy(image+s->rva,s->bytes,s->size);
    }
    assert(!memcmp(image,original,SIZE)); /* Every other byte stayed untouched. */
    for(unsigned i=0;i<12;i++) {
        Reset();image[compat_sites[i].rva]^=1;
        assert(compat_patch(Read,Write,(uintptr_t)image,SIZE,offset)==1 && !writes);
    }
    for(unsigned i=1;i<=12;i++) {
        Reset();fail_read=i;
        assert(compat_patch(Read,Write,(uintptr_t)image,SIZE,offset)==COMPAT_NOT_READABLE && !writes);
        assert(!memcmp(image,original,SIZE));
        assert(!compat_patch(Read,Write,(uintptr_t)image,SIZE,offset) && writes==12);
        Reset();fail_read=12+i; /* A readback failure follows a write and is terminal. */
        assert(compat_patch(Read,Write,(uintptr_t)image,SIZE,offset)==2 && writes>0);
        assert(!memcmp(image,original,SIZE));
        Reset();fail_at=i;
        assert(compat_patch(Read,Write,(uintptr_t)image,SIZE,offset)==2);
        assert(!memcmp(image,original,SIZE)); /* Includes partially failed writes. */
    }
    Reset();assert(compat_patch(Read,Write,(uintptr_t)image,0xC5AF0,offset)==1 && !writes);
    puts("layout compatibility: witnesses, exact footprint, 12 refusal sites, 12 partial-write rollbacks passed");
    printf("layout_patch_test: %u checks, 0 failed\n",checks);
    return 0;
}

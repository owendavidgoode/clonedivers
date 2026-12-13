#include "layout_patch.h"
#include <string.h>

const CompatSite compat_sites[12] = {
    {0x20d7a,8,{0x4d,0x8d,0xac,0xc5,0x18,0x2f,0xf3,0}},
    {0x28423,7,{0x48,0x81,0xc2,0x18,0x2f,0xf3,0}},
    {0x2a41e,7,{0x48,0x81,0xc1,0x18,0x2f,0xf3,0}},
    {0x3bc46,7,{0x48,0x81,0xc1,0x18,0x2f,0xf3,0}},
    {0x3c376,7,{0x48,0x81,0xc1,0x18,0x2f,0xf3,0}},
    {0x548cf,7,{0x48,0x81,0xc1,0x18,0x2f,0xf3,0}},
    {0x8d46e,7,{0x48,0x81,0xc1,0x18,0x2f,0xf3,0}},
    {0x8d763,7,{0x48,0x81,0xc3,0x18,0x2f,0xf3,0}},
    {0xab9dd,7,{0x48,0x81,0xc1,0x18,0x2f,0xf3,0}},
    {0xb4f9c,7,{0x49,0x81,0xc7,0x18,0x2f,0xf3,0}},
    {0xb9d96,7,{0x48,0x81,0xc1,0x18,0x2f,0xf3,0}},
    {0xc5aef,8,{0x48,0x8d,0x0c,0xcd,0x18,0x2f,0xf3,0}},
};

int compat_layout(CompatRead read, uintptr_t game, int32_t* offset, uint32_t* capacity)
{
    const uint32_t rvas[] = {0xFD9DDB,0x6F41F4,0xFDA1C2,0xFDC06C};
    const uint8_t prefixes[4][3] = {{0x48,0x8d,0x80},{0x49,0x8d,0x85},
                                  {0x8b,0xd0,0xba},{0xf3,0,0x3d}};
    uint8_t rows[4][7]; int32_t scaled, direct; uint32_t a,b;
    for (unsigned i=0;i<4;i++) {
        if (read(game+rvas[i],rows[i],7)) return COMPAT_NOT_READABLE;
        if (memcmp(rows[i],prefixes[i],3)) return 1;
    }
    memcpy(&scaled,rows[0]+3,4); memcpy(&direct,rows[1]+3,4);
    memcpy(&a,rows[2]+3,4); memcpy(&b,rows[3]+3,4);
    if ((int64_t)scaled*8 != direct || !direct || direct < -0x40000000 || direct > 0x40000000 ||
        a!=b || (a!=2048 && a!=4096)) return 1;
    *offset=direct; *capacity=a;
    return 0;
}

int compat_patch(CompatRead read, CompatWrite write, uintptr_t module, size_t size, int32_t offset)
{
    uint8_t before[8];
    if (!offset || offset < -0x40000000 || offset > 0x40000000) return 1;
    for (unsigned i=0;i<12;i++) {
        const CompatSite* s=&compat_sites[i];
        if (s->rva>size || s->size>size-s->rva) return 1;
        if (read(module+s->rva,before,s->size)) return COMPAT_NOT_READABLE;
        if (memcmp(before,s->bytes,s->size)) return 1;
    }
    for (unsigned i=0;i<12;i++) {
        const CompatSite* s=&compat_sites[i];
        uintptr_t at=module+s->rva+s->size-4;
        int32_t observed=0;
        if (write(at,&offset,4) || read(at,&observed,4) || observed!=offset) {
            int rollback_failed=0;
            for (unsigned j=0;j<=i;j++) {
                const CompatSite* old=&compat_sites[j];
                uintptr_t target=module+old->rva+old->size-4;
                if (write(target,old->bytes+old->size-4,4)) rollback_failed=1;
                if (read(module+old->rva,before,old->size) || memcmp(before,old->bytes,old->size))
                    rollback_failed=1;
            }
            return rollback_failed ? 3 : 2;
        }
    }
    return 0;
}

/* SHA-pinned upstream 0.2.1: descriptor +0x20 is the init callback.
 * Core thunk 0xBFB24 calls it; 0xBDEB9 tests its result. Nonzero takes
 * the native component failure/cleanup path and never marks it running.
 * Refuse at entry: no options, ticks, workers, textures or hooks registered.
 * Retained across settings reloads/re-enable attempts. No vendor disk edits. */
int compat_disable_colors(CompatRead read, CompatWrite write, uintptr_t module, size_t size)
{
    static const uint8_t before[]={0x55,0x41,0x57,0x41,0x56,0x41,0x55};
    static const uint8_t disabled[]={0xb8,1,0,0,0,0xc3,0x90}; /* mov eax,1; ret; nop */
    static const char identity[]="match_your_colors\0Match Your Colors\0" "1.5";
    uint8_t actual[sizeof before];char name[sizeof identity];uintptr_t init=0;
    if(size<0xF8500u||read(module+0xF8440u,name,sizeof name)||memcmp(name,identity,sizeof name)||
       read(module+0xF84E0u,&init,sizeof init)||init!=module+0x4AC90u||
       read(module+0x4AC90u,actual,sizeof actual)||memcmp(actual,before,sizeof before))return 1;
    if(write(module+0x4AC90u,disabled,sizeof disabled)||
       read(module+0x4AC90u,actual,sizeof actual)||memcmp(actual,disabled,sizeof disabled)){
        int failed=write(module+0x4AC90u,before,sizeof before);
        if(read(module+0x4AC90u,actual,sizeof actual)||memcmp(actual,before,sizeof before))failed=1;
        return failed?3:2;
    }
    return 0;
}

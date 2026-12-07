#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "layout_patch.h"

static unsigned checks,writes,reads,fail_write,fail_read;
static int corrupt_write,fail_rollback;
#define CHECK(x) do { ++checks; if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);exit(1);} } while(0)
static int Read(uintptr_t at,void* out,size_t n){if(++reads==fail_read)return 1;memcpy(out,(void*)at,n);return 0;}
static int Write(uintptr_t at,const void* data,size_t n){
    ++writes;
    if(writes==fail_write){memcpy((void*)at,data,n/2);return 1;}
    if(fail_rollback&&writes>1)return 1;
    memcpy((void*)at,data,n);
    if(corrupt_write&&writes==1)((uint8_t*)at)[0]^=1;
    return 0;
}
int main(int argc,char** argv){
    CHECK(argc==2);
    FILE* f=fopen(argv[1],"rb");CHECK(f!=NULL);
    CHECK(!fseek(f,0,SEEK_END));long length=ftell(f);CHECK(length>0);rewind(f);
    uint8_t* raw=malloc((size_t)length);CHECK(raw!=NULL);
    CHECK(fread(raw,1,(size_t)length,f)==(size_t)length);fclose(f);
    IMAGE_DOS_HEADER* dos=(void*)raw;CHECK(dos->e_magic==IMAGE_DOS_SIGNATURE);
    IMAGE_NT_HEADERS64* nt=(void*)(raw+dos->e_lfanew);CHECK(nt->Signature==IMAGE_NT_SIGNATURE);
    size_t size=nt->OptionalHeader.SizeOfImage;
    uint8_t* image=VirtualAlloc(NULL,size,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);CHECK(image!=NULL);
    memcpy(image,raw,nt->OptionalHeader.SizeOfHeaders);
    IMAGE_SECTION_HEADER* sections=IMAGE_FIRST_SECTION(nt);
    for(unsigned i=0;i<nt->FileHeader.NumberOfSections;++i)
        memcpy(image+sections[i].VirtualAddress,raw+sections[i].PointerToRawData,sections[i].SizeOfRawData);
    /* Apply only PE base relocations, never load/execute the vendor DllMain. */
    IMAGE_DATA_DIRECTORY reloc=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
    for(uint32_t off=0;off<reloc.Size;){
        IMAGE_BASE_RELOCATION* block=(void*)(image+reloc.VirtualAddress+off);
        CHECK(block->SizeOfBlock>=sizeof *block);
        uint16_t* entries=(void*)(block+1);
        for(unsigned i=0;i<(block->SizeOfBlock-sizeof *block)/2;++i){
            if((entries[i]>>12)==IMAGE_REL_BASED_DIR64){
                uint64_t* value=(void*)(image+block->VirtualAddress+(entries[i]&4095));
                *value+=(uintptr_t)image-nt->OptionalHeader.ImageBase;
            }else CHECK((entries[i]>>12)==IMAGE_REL_BASED_ABSOLUTE);
        }
        off+=block->SizeOfBlock;
    }
    uint8_t* saved=malloc(size);CHECK(saved!=NULL);memcpy(saved,image,size);
#define RESET() do { memcpy(image,saved,size);writes=reads=fail_write=fail_read=0;corrupt_write=fail_rollback=0; } while(0)
    CHECK(!compat_disable_colors(Read,Write,(uintptr_t)image,size));CHECK(writes==1);
    CHECK(!memcmp(image,saved,0x4AC90));
    CHECK(!memcmp(image+0x4AC97,saved+0x4AC97,size-0x4AC97));
    /* Execute the actual upstream init-dispatch thunk with only MYC's init
     * patched. A poison component context must remain completely unchanged. */
    DWORD old;CHECK(VirtualProtect(image+0x4A000,0x2000,PAGE_EXECUTE_READWRITE,&old));
    CHECK(VirtualProtect(image+0xBF000,0x1000,PAGE_EXECUTE_READWRITE,&old));
    CHECK(FlushInstructionCache(GetCurrentProcess(),image,size));
    uint8_t context[0x1e8],before[sizeof context];memset(context,0xA5,sizeof context);
    uintptr_t descriptor=(uintptr_t)image+0xF84C0;memcpy(context,&descriptor,8);memcpy(before,context,sizeof before);
    struct {void* context;int result;} call={context,0};
    void (*thunk)(void*)=(void(*)(void*))(void*)(image+0xBFB10);thunk(&call);
    CHECK(call.result==1);CHECK(!memcmp(context,before,sizeof context));
    void (*stop)(void*)=(void(*)(void*))(void*)(image+0x4B730);stop(context);
    CHECK(!memcmp(context,before,sizeof context));
    CHECK(!memcmp(image,saved,0x4AC90));
    CHECK(!memcmp(image+0x4AC97,saved+0x4AC97,size-0x4AC97));
    /* All 25 descriptors (24 other components, including the 21 previously
     * running ones), their code and the component table remain byte-identical. */
    for(unsigned i=0;i<7;++i){RESET();image[0x4AC90+i]^=1;CHECK(compat_disable_colors(Read,Write,(uintptr_t)image,size)==1&&!writes);}
    RESET();image[0xF8440]^=1;CHECK(compat_disable_colors(Read,Write,(uintptr_t)image,size)==1&&!writes);
    RESET();image[0xF84E0]^=1;CHECK(compat_disable_colors(Read,Write,(uintptr_t)image,size)==1&&!writes);
    RESET();CHECK(compat_disable_colors(Read,Write,(uintptr_t)image,0xF84FF)==1&&!writes);
    for(unsigned i=1;i<=3;++i){RESET();fail_read=i;CHECK(compat_disable_colors(Read,Write,(uintptr_t)image,size)==1&&!writes);}
    RESET();fail_write=1;CHECK(compat_disable_colors(Read,Write,(uintptr_t)image,size)==2);CHECK(!memcmp(image,saved,size));
    RESET();fail_read=4;CHECK(compat_disable_colors(Read,Write,(uintptr_t)image,size)==2);CHECK(!memcmp(image,saved,size));
    RESET();corrupt_write=1;CHECK(compat_disable_colors(Read,Write,(uintptr_t)image,size)==2);CHECK(!memcmp(image,saved,size));
    RESET();fail_write=1;fail_rollback=1;CHECK(compat_disable_colors(Read,Write,(uintptr_t)image,size)==3);
    RESET();CHECK(!compat_disable_colors(Read,Write,(uintptr_t)image,size));writes=0;
    CHECK(compat_disable_colors(Read,Write,(uintptr_t)image,size)==1&&!writes);
    free(saved);free(raw);VirtualFree(image,0,MEM_RELEASE);
    printf("colors_disable_test: %u checks, 0 failed\n",checks);return 0;
}

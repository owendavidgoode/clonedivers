/* Compatibility bootstrap for the exact upstream 0.2.1 binary. Match Your Colors initialization is refused; and no patched vendor binary is written to disk. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include "hellforge_mod.h"
#include "layout_patch.h"

static const HfApi* hf;
static HMODULE vendor;
static int (*vendor_init)(const HfApi*,HfMod*);
static volatile LONG ready;
static int attempted;
static unsigned wait_count;
static ULONGLONG next_check;
#define WAIT_LIMIT 8u
#define WAIT_INTERVAL_MS 250u

static int VerifyFile(HANDLE file)
{
    static const char expected[]="420d881fd496acbc6fa630b9d8af6b3e8ee1bc2d5f2c9ee7fab0066892024e1b";
    BCRYPT_ALG_HANDLE alg=NULL; BCRYPT_HASH_HANDLE hash=NULL;
    uint8_t buffer[16384],digest[32]; char actual[65]; DWORD got=0;
    int result=1;
    if (BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,NULL,0)<0 ||
        BCryptCreateHash(alg,&hash,NULL,0,NULL,0,0)<0) goto done;
    for (;;) {
        if (!ReadFile(file,buffer,sizeof buffer,&got,NULL)) goto done;
        if (!got) break;
        if (BCryptHashData(hash,buffer,got,0)<0) goto done;
    }
    if (BCryptFinishHash(hash,digest,sizeof digest,0)<0) goto done;
    for (unsigned i=0;i<32;i++) snprintf(actual+2*i,3,"%02x",digest[i]);
    result=strcmp(actual,expected)!=0;
done:
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg,0);
    return result;
}

static void EntitiesReady(HfMod* mod,HfEvent event,void* user)
{
    (void)mod;(void)event;(void)user;
    InterlockedExchange(&ready,1);
}

/* Only the game thread advances retry state. An entity-ready event can
 * rearm a timed-out read probe, never the vendor initialization itself. */
static void Probe(HfMod* mod,ULONGLONG now)
{
    if (attempted || now<next_check) return;
    /* Claim the final try before the read. A new load notification on the
     * watch thread during that read then belongs to the next retry window. */
    LONG keep=(wait_count+1u<WAIT_LIMIT)?1:0;
    if (InterlockedCompareExchange(&ready,keep,1)!=1) return;
    size_t game_size=0,image_size=0;
    uintptr_t game=hf->module_base("game.dll",&game_size);
    uintptr_t image=hf->module_base("vanilla_plus_megapack.dll",&image_size);
    int32_t offset=0; uint32_t capacity=0;
    if ((game && game_size && game_size<0xFDC073) || (image && image!=(uintptr_t)vendor)) {
        attempted=1;
        hf->log(mod,"VPM compatibility refused: module identity or size mismatch");
        return;
    }
    int layout=(!game || !game_size || !image || !image_size)
        ? COMPAT_NOT_READABLE : compat_layout(hf->read,game,&offset,&capacity);
    /* Claim before patching. Only a read failure before any write is retryable. */
    attempted=1;
    int result=layout ? 0 : compat_patch(hf->read,hf->write,image,image_size,offset);
    if (layout==COMPAT_NOT_READABLE || result==COMPAT_NOT_READABLE) {
        attempted=0;
        next_check=now+WAIT_INTERVAL_MS;
        if (++wait_count==1u)
            hf->log(mod,"VPM compatibility pending: module, layout or instruction read unavailable, bounded read retry");
        if (wait_count>=WAIT_LIMIT) {
            wait_count=0;
            hf->log(mod,"VPM compatibility pending: read retry limit reached; another entities-ready event permits retry");
        }
        return;
    }
    if (layout) {
        hf->log(mod,"VPM compatibility refused: entity layout witnesses disagree; vendor not initialized");
        return;
    }
    if (result) {
        hf->log(mod,"VPM compatibility refused: instruction patch result %d; vendor not initialized",result);
        return;
    }
    result=compat_disable_colors(hf->read,hf->write,image,image_size);
    if(result){
        hf->log(mod,"VPM compatibility refused: Match Your Colors disable result %d; vendor not initialized",result);
        return;
    }
    hf->log(mod,"VPM compatibility 0.2.1-clonedivers.5: Match Your Colors v1.5 disabled before initialization; other components retained");
    hf->log(mod,"VPM compatibility: verified upstream 0.2.1 / 6b59e34; patched 12 operands to %d, capacity %u",offset,capacity);
    result=vendor_init(hf,mod);
    hf->log(mod,"VPM compatibility: upstream initialization %s (%d)",result ? "FAILED" : "complete",result);
}

static void Tick(HfMod* mod,float dt,void* user)
{
    (void)dt;(void)user;
    if (!attempted) Probe(mod,GetTickCount64());
}

HF_MOD_EXPORT int hellforge_mod_init(const HfApi* api,HfMod* mod)
{
    if (!api || api->version<20 || api->size<offsetof(HfApi,on_game_thread)+sizeof api->on_game_thread ||
        !api->build_id || !api->build_id() || strcmp(api->build_id(),"25480438") ||
        !api->log || !api->mod_folder || !api->read || !api->write || !api->module_base || !api->on || !api->on_game_thread ||
        GetModuleHandleW(L"vanilla_plus_megapack.dll")) return 1;
    hf=api;
    const char* folder=api->mod_folder(mod);
    wchar_t path[32768];
    int n=folder ? MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,folder,-1,path,32700) : 0;
    if (!n) return 1;
    wcscat(path,L"\\vendor\\vanilla_plus_megapack.dll");
    /* Keep write/delete sharing denied between hashing and mapping the file. */
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if (file==INVALID_HANDLE_VALUE) return 1;
    int invalid=VerifyFile(file);
    if (!invalid) vendor=LoadLibraryExW(path,NULL,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    CloseHandle(file);
    if (invalid || !vendor) {
        api->log(mod,"VPM compatibility refused: missing, changed, or unloadable upstream binary");
        return 1;
    }
    *(FARPROC*)(void*)&vendor_init=GetProcAddress(vendor,"hellforge_mod_init");
    if (!vendor_init || api->on(mod,HF_EVENT_ENTITIES_READY,EntitiesReady,NULL) ||
        !api->on_game_thread(mod,Tick,NULL)) return 1;
    api->log(mod,"VPM compatibility waiting for entity tables; upstream initialization deferred to game thread");
    return 0;
}

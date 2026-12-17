/* Fake game/bridge memory, real archive parser and Windows hashing. No game process is opened. */
#include <windows.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#undef NDEBUG
#include <assert.h>

static wchar_t testExePath[1024];
static ULONGLONG testClockMs = 1000;
#define GetTickCount64() testClockMs
static HMODULE testLoaderHandle = (HMODULE)(uintptr_t)0x12345678u;
static FARPROC testBridgeInfoFn, testBridgeRegisterFn, testBridgeSetFn, testBridgeClearFn, testBridgeGetFn;

static HMODULE TestGetModuleHandleW(LPCWSTR name)
{
    if (name && !wcscmp(name, L"hellforge_modloader.dll")) return testLoaderHandle;
    return GetModuleHandleW(name);
}
static FARPROC TestGetProcAddress(HMODULE module, LPCSTR name)
{
    if (module == testLoaderHandle && name)
    {
        if (!strcmp(name, "hellforge_lua_info")) return testBridgeInfoFn;
        if (!strcmp(name, "hellforge_lua_mod")) return testBridgeRegisterFn;
        if (!strcmp(name, "hellforge_lua_set")) return testBridgeSetFn;
        if (!strcmp(name, "hellforge_lua_clear")) return testBridgeClearFn;
        if (!strcmp(name, "hellforge_lua_get")) return testBridgeGetFn;
        return NULL;
    }
    return GetProcAddress(module, name);
}
static DWORD TestGetModuleFileNameW(HMODULE module, LPWSTR buffer, DWORD size)
{
    if (!module && testExePath[0])
    {
        size_t len = wcslen(testExePath);
        if (len >= size) return 0;
        wcscpy(buffer, testExePath);
        return (DWORD)len;
    }
    return GetModuleFileNameW(module, buffer, size);
}
#define GetModuleHandleW TestGetModuleHandleW
#define GetProcAddress TestGetProcAddress
#define GetModuleFileNameW TestGetModuleFileNameW
static unsigned fileOpens;
static HANDLE WINAPI CountOpen(LPCWSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security,
                               DWORD disposition, DWORD flags, HANDLE templateFile)
{
    ++fileOpens;
    return CreateFileW(path, access, share, security, disposition, flags, templateFile);
}
#define CreateFileW CountOpen
#include "../src/empire_tie_switch.c"
#undef CreateFileW
#undef GetModuleHandleW
#undef GetProcAddress
#undef GetModuleFileNameW

struct HfMod { const HfApi* api; };
static HfApi api;
static struct HfMod mod, luaBridgeMod;
static unsigned char unitData[DELIVERY_COUNT][136], eagleData[DELIVERY_COUNT][152];
static uint64_t originals[DELIVERY_COUNT];
static int owned[DELIVERY_COUNT], setCalls, clearCalls, badSet = -1, shared = -1, badStride, clobber, checks;
static int packageState, fakeModCount = 2, registerCalls, failRegister;
static int onReadyCalls, onTickCalls, onSpawnCalls, onStratagemCalls;
static HfEventCallback registeredReady;
static void* registeredReadyUser;
static HfTickCallback registeredTick;
static void* registeredTickUser;
static char lastLogLine[512], lastStatusLine[256];

/* Fake memory/module harness for build-25480438 direct package pins. */
#define FAKE_GAME_BASE ((uintptr_t)0x7FF000000000ull)
#define FAKE_EXE_BASE  ((uintptr_t)0x7FF100000000ull)
static int useFakeModules, badPinIndex = -1, directReqCalls, directRelCalls, fakeIdleState = 1;
static uint64_t lastDirectReqPkg, lastDirectRelPkg;
static uint32_t fakeMapCapActive = 16u;
static int recordCalls, findCalls, readCalls;
static unsigned char fakePkgSys[32], fakeEngine[0x410], fakeManager[0x220], fakeResources[0x98], fakePkgObj[0x30], fakePartObj[0x30];
static uintptr_t fakePkgList[4], fakePartPtrs[2];
static uint8_t fakeMapEntries[64 * 16];

#define CHECK(x) do { assert(x); checks++; } while (0)
static void Put32Mem(void* p, size_t at, uint32_t v) { memcpy((char*)p + at, &v, 4); }
static void Put64Mem(void* p, size_t at, uint64_t v) { memcpy((char*)p + at, &v, 8); }
static int optionalPresent = 1;
static int Index(uint64_t id)
{ for (size_t i = 0; i < DELIVERY_COUNT; i++) if (deliveries[i].entity == id) return (int)i; return -1; }
static uint64_t FakeFind(uint32_t kind, const char* name)
{
    findCalls++;
    if (kind == HF_KIND_ENTITY && name && !strcmp(name, ENEMY_VULTURE_STRAFE_NAME))
        return optionalPresent ? ENEMY_VULTURE_STRAFE_ENTITY : 0;
    return 0;
}
static uintptr_t Record(const char* component, uint64_t entity, uint32_t* stride)
{
    recordCalls++;
    int i = Index(entity);
    if (i < 0 || shared == i) return 0;
    if (deliveries[i].modEntityName && !optionalPresent) return 0;
    int unit = !strcmp(component, UNIT);
    *stride = badStride ? 1 : unit ? 136 : 152;
    return (uintptr_t)(unit ? unitData[i] : eagleData[i]);
}
static uintptr_t FakeModuleBase(const char* name, size_t* size)
{
    if (!useFakeModules) { if (size) *size = 0; return 0; }
    if (!strcmp(name, "game.dll")) { if (size) *size = TIE_GAME_MIN_IMAGE_SIZE; return FAKE_GAME_BASE; }
    if (!strcmp(name, "helldivers2.exe")) { if (size) *size = TIE_EXE_MIN_IMAGE_SIZE; return FAKE_EXE_BASE; }
    return 0;
}
static int FakeReadCode(uintptr_t p, void* out, size_t size)
{
    if (!useFakeModules) return 1;
    const uint8_t* expect = NULL;
    int idx = -1;
    if (p == FAKE_GAME_BASE + TIE_PKG_REQUEST_RVA && size == 32) { expect = kTiePkgRequestPin; idx = 0; }
    else if (p == FAKE_GAME_BASE + TIE_PKG_RELEASE_RVA && size == 32) { expect = kTiePkgReleasePin; idx = 1; }
    else if (p == FAKE_GAME_BASE + TIE_PKG_IDLE_RVA && size == 32) { expect = kTiePkgIdlePin; idx = 2; }
    else if (p == FAKE_EXE_BASE + TIE_EXE_HAS_LOADED_RVA && size == 32) { expect = kTieExeHasLoadedPin; idx = 3; }
    else if (p == FAKE_EXE_BASE + TIE_EXE_FIND_RVA && size == 32) { expect = kTieExeFindPin; idx = 4; }
    if (!expect) return 1;
    memcpy(out, expect, 32);
    if (badPinIndex == idx) ((uint8_t*)out)[0] ^= 0xFFu;
    return 0;
}
static int Read(uintptr_t p, void* out, size_t size)
{
    readCalls++;
    if (useFakeModules && p == FAKE_GAME_BASE + TIE_PKG_SYSTEM_RVA && size == 8)
    {
        uintptr_t v = (uintptr_t)fakePkgSys;
        memcpy(out, &v, 8);
        return 0;
    }
    if (useFakeModules && p == FAKE_EXE_BASE + TIE_EXE_ENGINE_RVA && size == 8)
    {
        uintptr_t v = (uintptr_t)fakeEngine;
        memcpy(out, &v, 8);
        return 0;
    }
    if (p < 65536) return 1;
    memcpy(out, (void*)p, size);
    return 0;
}
static uint64_t FakeMapGetRef(uint64_t pkgId)
{
    for (uint32_t i = 0; i < fakeMapCapActive; i++)
    {
        uint64_t k = 0, rc = 0;
        memcpy(&k, fakeMapEntries + (size_t)i * 16u, 8);
        if (k == pkgId)
        {
            memcpy(&rc, fakeMapEntries + (size_t)i * 16u + 8u, 8);
            return rc;
        }
    }
    return 0ULL;
}
static void FakeDirectReq(void* sys, const uint64_t* ids, uint32_t count)
{
    CHECK(sys == (void*)fakePkgSys && ids != NULL && count == 1);
    directReqCalls++;
    lastDirectReqPkg = ids[0];
    uint64_t emptyKey = 0xFFFFFFFFFFFFFFFFull;
    int emptySlot = -1;
    for (uint32_t i = 0; i < fakeMapCapActive; i++)
    {
        uint64_t k = 0;
        memcpy(&k, fakeMapEntries + (size_t)i * 16u, 8);
        if (k == ids[0])
        {
            uint64_t rc = 0;
            memcpy(&rc, fakeMapEntries + (size_t)i * 16u + 8u, 8);
            rc++;
            Put64Mem(fakeMapEntries, (size_t)i * 16u + 8u, rc);
            return;
        }
        if (k == emptyKey && emptySlot < 0) emptySlot = (int)i;
    }
    CHECK(emptySlot >= 0);
    Put64Mem(fakeMapEntries, (size_t)emptySlot * 16u, ids[0]);
    Put64Mem(fakeMapEntries, (size_t)emptySlot * 16u + 8u, 1ULL);
}
static void FakeMapReleaseOne(uint64_t pkgId, int unloadWhenZero)
{
    uint64_t emptyKey = 0xFFFFFFFFFFFFFFFFull;
    for (uint32_t i = 0; i < fakeMapCapActive; i++)
    {
        uint64_t k = 0;
        memcpy(&k, fakeMapEntries + (size_t)i * 16u, 8);
        if (k == pkgId)
        {
            uint64_t rc = 0;
            memcpy(&rc, fakeMapEntries + (size_t)i * 16u + 8u, 8);
            CHECK(rc >= 1ULL);
            rc--;
            if (rc == 0ULL)
            {
                Put64Mem(fakeMapEntries, (size_t)i * 16u, emptyKey);
                Put64Mem(fakeMapEntries, (size_t)i * 16u + 8u, 0ULL);
                if (unloadWhenZero && pkgId == EAGLE_PACKAGE) Put32Mem(fakePartObj, 0x1Cu, 0u);
            }
            else
            {
                Put64Mem(fakeMapEntries, (size_t)i * 16u + 8u, rc);
            }
            return;
        }
    }
    CHECK(0 && "FakeMapReleaseOne called on absent package");
}
static void FakeDirectRel(void* sys, const uint64_t* ids, uint32_t count)
{
    CHECK(sys == (void*)fakePkgSys && ids != NULL && count == 1);
    directRelCalls++;
    lastDirectRelPkg = ids[0];
    FakeMapReleaseOne(ids[0], 1);
}
static uint8_t FakeDirectIdle(void* unused) { (void)unused; return (uint8_t)fakeIdleState; }
static void Log(HfMod* m, const char* format, ...)
{
    (void)m;
    va_list args;
    va_start(args, format);
    vsnprintf(lastLogLine, sizeof lastLogLine, format, args);
    va_end(args);
}
static void Status(HfMod* m, const char* value)
{
    (void)m;
    snprintf(lastStatusLine, sizeof lastStatusLine, "%s", value ? value : "");
}
static const char* FakeBuildId(void) { return "25480438"; }
static int FakeOn(HfMod* m, HfEvent event, HfEventCallback callback, void* user)
{
    (void)m;
    if (event == HF_EVENT_ENTITIES_READY) { registeredReady = callback; registeredReadyUser = user; onReadyCalls++; }
    return 0;
}
static int FakeOnGameThread(HfMod* m, HfTickCallback callback, void* user)
{
    (void)m;
    registeredTick = callback; registeredTickUser = user; onTickCalls++;
    return 1;
}
static int FakeSubscribe(HfMod* m, uint32_t kind, HfListener listener, void* user, int32_t priority)
{
    (void)m; (void)listener; (void)user; (void)priority;
    if (kind == HF_ON_SPAWN) onSpawnCalls++;
    else if (kind == HF_ON_STRATAGEM) onStratagemCalls++;
    return 1;
}
static int FakeBridgeInfo(HfLuaInfo* info)
{
    if (!info || info->size < sizeof *info) return 0;
    info->bridge = 3; info->sdk = 16; info->build = "25480438";
    return 1;
}
static HfMod* FakeBridgeRegister(const char* name)
{
    CHECK(name && !strcmp(name, "clonedivers.empire-tie-switch"));
    registerCalls++;
    if (failRegister) return NULL;
    fakeModCount++;
    return (HfMod*)&luaBridgeMod;
}
static int Package(HfMod* m, uint64_t id) { (void)m; CHECK(id == EAGLE_PACKAGE); return packageState; }
static uint64_t editDuringFailure;
static int Set(HfMod* m, const char* component, uint64_t entity, uint32_t offset, uint32_t type, double number, uint64_t value, uint32_t flags)
{
    (void)number; CHECK(m != NULL && m == bridgeMod && !strcmp(component, UNIT) && !offset && type == HF_TYPE_U64 && !flags);
    int i = Index(entity); setCalls++;
    if (badSet == i) {
        if (editDuringFailure) memcpy(unitData[0], &editDuringFailure, 8);
        return 0;
    }
    if (!owned[i]) memcpy(&originals[i], unitData[i], 8);
    owned[i] = 1; memcpy(unitData[i], &value, 8);
    if (clobber && i == (int)DELIVERY_COUNT-1) eagleData[0][20] ^= 1;
    return HF_APPLIES_RESPAWN;
}
static int refuseClear = -1;
static int Clear(HfMod* m, const char* component, uint64_t entity, uint32_t offset, uint32_t type)
{
    (void)component; (void)offset; (void)type;
    CHECK(m != NULL && m == bridgeMod);
    int i = Index(entity); clearCalls++;
    if (i == refuseClear) { refuseClear = -1; return 0; }
    if (owned[i]) memcpy(unitData[i], &originals[i], 8);
    owned[i] = 0;
    return HF_APPLIES_RESPAWN;
}
static int Get(HfMod* m, const char* component, uint64_t entity, uint32_t offset, uint32_t type, HfLuaValue* value)
{
    (void)component; (void)offset; (void)type;
    CHECK(m != NULL && m == bridgeMod);
    int i = Index(entity); memcpy(&value->now_u64, unitData[i], 8); return HF_APPLIES_RESPAWN;
}
static void ResetFakePackageMemory(uint32_t mapCap, uint32_t usedCount, int includeEagle, uint32_t partState)
{
    memset(fakePkgSys, 0, sizeof fakePkgSys);
    memset(fakeEngine, 0, sizeof fakeEngine);
    memset(fakeManager, 0, sizeof fakeManager);
    memset(fakeResources, 0, sizeof fakeResources);
    memset(fakePkgObj, 0, sizeof fakePkgObj);
    memset(fakePartObj, 0, sizeof fakePartObj);
    memset(fakeMapEntries, 0, sizeof fakeMapEntries);

    fakeMapCapActive = mapCap;
    uint64_t emptyKey = 0xFFFFFFFFFFFFFFFFull;
    for (uint32_t i = 0; i < mapCap; i++) Put64Mem(fakeMapEntries, (size_t)i * 16u, emptyKey);
    for (uint32_t i = 0; i < usedCount; i++)
    {
        uint64_t k = (includeEagle && i == 0) ? EAGLE_PACKAGE : (0x1000000000000000ull + i);
        Put64Mem(fakeMapEntries, (size_t)i * 16u, k);
        Put64Mem(fakeMapEntries, (size_t)i * 16u + 8u, 1ULL);
    }
    Put64Mem(fakePkgSys, 0x00u, (uintptr_t)fakeMapEntries);
    Put32Mem(fakePkgSys, 0x08u, mapCap);
    Put64Mem(fakePkgSys, 0x10u, emptyKey);

    Put64Mem(fakeEngine, 0x400u, (uintptr_t)fakeManager);
    Put64Mem(fakeManager, 0x208u, (uintptr_t)fakeResources);
    fakePkgList[0] = (uintptr_t)fakePkgObj;
    Put32Mem(fakeResources, 0x80u, 1u);
    Put64Mem(fakeResources, 0x88u, (uintptr_t)fakePkgList);
    Put64Mem(fakePkgObj, 0x10u, EAGLE_PACKAGE);
    Put32Mem(fakePkgObj, 0x18u, 1u);
    fakePartPtrs[0] = (uintptr_t)fakePartObj;
    Put64Mem(fakePkgObj, 0x20u, (uintptr_t)fakePartPtrs);
    Put64Mem(fakePartObj, 0x10u, EAGLE_PACKAGE);
    Put32Mem(fakePartObj, 0x1Cu, partState);
}

static void ResetDataAndFlags(void)
{
    for (size_t i = 0; i < DELIVERY_COUNT; i++)
    {
        memset(unitData[i], (int)i+1, 136); memset(eagleData[i], (int)i+30, 152);
        uint64_t model = FLIGHT; memcpy(unitData[i], &model, 8);
    }
    memset(owned, 0, sizeof owned); setCalls = clearCalls = badStride = clobber = 0;
    editDuringFailure = 0;
    shared = badSet = -1; applied = failed = 0; SetArmed(0);
    optionalPresent = 1;
    g_presentDeliveriesMask = g_ownedDeliveriesMask = 0;
    InterlockedExchange(&verifiedMask, 0);
    InterlockedExchange(&entitiesReady, 0L); lastCheck = 0; SetLastPackage(-1); packageState = HF_PACKAGE_LOADING;
    lastLogLine[0] = 0; lastStatusLine[0] = 0;
    testClockMs = 1000;
    directPkgMode = directPinsChecked = directPinsOk = directRequested = directRefHeld = directResident = directRecheckPending = 0;
    directRefPkgSys = 0;
    directStartMs = 0;
    directReqCalls = 0; directRelCalls = 0; lastDirectReqPkg = 0; lastDirectRelPkg = 0;
    fakeIdleState = 1; badPinIndex = -1;
    recordCalls = findCalls = readCalls = 0;
    directReqOverride = FakeDirectReq;
    directRelOverride = FakeDirectRel;
    directIdleOverride = FakeDirectIdle;
    ResetFakePackageMemory(16u, 4u, 0, 0u);
}
static void Reset(void)
{
    ResetDataAndFlags();
    memset(&api, 0, sizeof api);
    api.version = HF_MOD_SDK_VERSION; api.size = sizeof api;
    api.build_id = FakeBuildId; api.on = FakeOn; api.on_game_thread = FakeOnGameThread; api.subscribe = FakeSubscribe;
    api.component_record = Record; api.find = FakeFind;
    api.read = Read; api.read_code = FakeReadCode; api.module_base = FakeModuleBase;
    api.log = Log; api.set_status = Status; api.load_package = Package;
    mod.api = hf = &api; bridgeMod = (HfMod*)&luaBridgeMod;
    bridgeInfo = FakeBridgeInfo; bridgeRegister = FakeBridgeRegister; bridgeSet = Set; bridgeClear = Clear; bridgeGet = Get;
    registerCalls = 0; failRegister = 0; fakeModCount = 2;
    useFakeModules = 1;
    onReadyCalls = onTickCalls = onSpawnCalls = onStratagemCalls = 0;
    registeredReady = NULL; registeredReadyUser = NULL; registeredTick = NULL; registeredTickUser = NULL;
}
static void CopyFileChecked(const wchar_t* from, const wchar_t* to) { CHECK(CopyFileW(from, to, FALSE)); }
static void LinkArchives(const wchar_t* source, const wchar_t* dest, int includePatch2000)
{
    wchar_t pattern[1200]; WIN32_FIND_DATAW entry;
    swprintf(pattern, 1200, L"%ls\\*.patch_*", source);
    HANDLE scan = FindFirstFileW(pattern, &entry); CHECK(scan != INVALID_HANDLE_VALUE);
    do
    {
        if ((!includePatch2000 && wcsstr(entry.cFileName, L".patch_2000")) || entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        wchar_t from[1200], to[1200];
        swprintf(from, 1200, L"%ls\\%ls", source, entry.cFileName);
        swprintf(to, 1200, L"%ls\\%ls", dest, entry.cFileName);
        CHECK(CreateHardLinkW(to, from, NULL) || CopyFileW(from, to, FALSE));
    } while (FindNextFileW(scan, &entry));
    FindClose(scan);
}
static void SeedFixture(const wchar_t* source, const wchar_t* fixture) { LinkArchives(source, fixture, 0); }
static void CheckAllEightDeliveries(const Snapshot all[DELIVERY_COUNT])
{
    static const struct { const char* name; uint64_t entity, model; } expected[DELIVERY_COUNT] = {
        {"strafe", 0x23a60681dd4383ecull, TIE_FIGHTER},
        {"airstrike", 0x2ea01cb1676aca29ull, TIE_BOMBER},
        {"smoke", 0x1b3bcadabc7ef8d6ull, TIE_BOMBER},
        {"500kg", 0xe44b691dc039a505ull, TIE_BOMBER},
        {"cluster", 0x9d4f7cb4eb34515dull, TIE_BOMBER},
        {"gas", 0xdbb286ad7ed9df96ull, TIE_BOMBER},
        {"napalm", 0x27bb558c893383ccull, TIE_BOMBER},
        {"110mm", 0x397792815583da29ull, TIE_FIGHTER},
        {"eagle_storm", 0x0bd0f9d59048e9d1ull, TIE_FIGHTER},
        {"enemy_vulture_strafe", 0x7da414fb24e482dbull, TIE_FIGHTER},
    };
    CHECK(DELIVERY_COUNT == 10 && REQUIRED_DELIVERY_COUNT == 9u);
    CHECK(ModelsCorrect(all));
    for (size_t i = 0; i < DELIVERY_COUNT; i++)
    {
        CHECK(!strcmp(deliveries[i].name, expected[i].name));
        CHECK(deliveries[i].entity == expected[i].entity);
        CHECK(deliveries[i].model == expected[i].model);
        CHECK(all[i].present && Model(&all[i]) == expected[i].model);
    }
}
static void TestInitAndLazyBridgeRegistration(const wchar_t* stagedData, const wchar_t* fixtureRoot)
{
    wchar_t initRoot[1200], initBin[1200], initData[1200];
    swprintf(initRoot, 1200, L"%ls\\init_root", fixtureRoot);
    swprintf(initBin, 1200, L"%ls\\bin", initRoot);
    swprintf(initData, 1200, L"%ls\\data", initRoot);
    CHECK(CreateDirectoryW(initRoot, NULL));
    CHECK(CreateDirectoryW(initBin, NULL));
    CHECK(CreateDirectoryW(initData, NULL));
    LinkArchives(stagedData, initData, 1);
    CHECK(swprintf(testExePath, 1024, L"%ls\\helldivers2.exe", initBin) > 0);

    testBridgeInfoFn = (FARPROC)(uintptr_t)FakeBridgeInfo;
    testBridgeRegisterFn = (FARPROC)(uintptr_t)FakeBridgeRegister;
    testBridgeSetFn = (FARPROC)(uintptr_t)Set;
    testBridgeClearFn = (FARPROC)(uintptr_t)Clear;
    testBridgeGetFn = (FARPROC)(uintptr_t)Get;

    /* 1. ClearAll/Fail before bridgeMod registration must safely return 1 without calling bridgeClear(NULL, ...). */
    Reset();
    bridgeMod = NULL;
    CHECK(ClearAll((HfMod*)&mod) == 1 && clearCalls == 0);
    Fail((HfMod*)&mod, "pre-bridge failure");
    CHECK(failed && !armed && clearCalls == 0 && !strcmp(lastStatusLine, "pre-bridge failure"));

    /* 2. hellforge_mod_init() must succeed with 0 bridgeRegister calls (g_modCount unchanged during init). */
    Reset();
    bridgeMod = NULL; bridgeInfo = NULL; bridgeRegister = NULL; bridgeSet = NULL; bridgeClear = NULL; bridgeGet = NULL;
    fakeModCount = 2;
    CHECK(hellforge_mod_init(&api, (HfMod*)&mod) == 0);
    CHECK(registerCalls == 0 && fakeModCount == 2 && bridgeMod == NULL);
    CHECK(onReadyCalls == 1 && onTickCalls == 1 && onSpawnCalls == 1 && onStratagemCalls == 0);
    CHECK(registeredReady != NULL && registeredTick != NULL);
    const char* expected = activeAssets != assets ? "qualified staged closure parts=174" :
                                                           "qualified staged closure parts=135";
    CHECK(strstr(lastLogLine, expected) != NULL && strstr(lastLogLine, "(v0.4.9)") != NULL);

    /* 3. Tick() before Ready() must not register bridgeMod. */
    registeredTick((HfMod*)&mod, 0.016f, registeredTickUser);
    CHECK(registerCalls == 0 && fakeModCount == 2 && bridgeMod == NULL && !setCalls && lastPackage == -1);

    /* 4. Ready() enables Tick(), which registers bridgeMod exactly once. */
    registeredReady((HfMod*)&mod, HF_EVENT_ENTITIES_READY, registeredReadyUser);
    CHECK(entitiesReady == 1 && registerCalls == 0 && fakeModCount == 2 && bridgeMod == NULL);
    registeredTick((HfMod*)&mod, 0.016f, registeredTickUser);
    CHECK(registerCalls == 1 && fakeModCount == 3 && bridgeMod == (HfMod*)&luaBridgeMod);
    CHECK(lastPackage == HF_PACKAGE_LOADING && !setCalls);

    /* 5. Repeated Tick() within 1000 ms and once Eagle package becomes resident never re-registers bridgeMod. */
    registeredTick((HfMod*)&mod, 0.016f, registeredTickUser);
    CHECK(registerCalls == 1 && fakeModCount == 3 && !setCalls);
    lastCheck = 0; packageState = HF_PACKAGE_RESIDENT;
    registeredTick((HfMod*)&mod, 0.016f, registeredTickUser);
    CHECK(registerCalls == 1 && fakeModCount == 3 && armed && applied && !failed && setCalls == DELIVERY_COUNT);
    Snapshot after[DELIVERY_COUNT];
    CHECK(SnapshotAll(after));
    CheckAllEightDeliveries(after);
    lastCheck = 0;
    registeredTick((HfMod*)&mod, 0.016f, registeredTickUser);
    CHECK(registerCalls == 1 && fakeModCount == 3 && armed && !failed && setCalls == DELIVERY_COUNT);

    /* 6. Lazy bridgeRegister failure in Tick() calls Fail without calling bridgeClear(NULL, ...) or retrying. */
    Reset();
    bridgeMod = NULL; entitiesReady = 1; failRegister = 1;
    Tick((HfMod*)&mod, 0.016f, NULL);
    CHECK(registerCalls == 1 && fakeModCount == 2 && bridgeMod == NULL && failed && !armed && clearCalls == 0);
    CHECK(!strcmp(lastStatusLine, "lua bridge registration failed"));
    Tick((HfMod*)&mod, 0.016f, NULL);
    CHECK(registerCalls == 1 && clearCalls == 0);

    testExePath[0] = 0;
}

static void HexDigest(const void* data, uint32_t size, char out[65])
{
    unsigned char digest[32];
    static const unsigned char empty = 0;
    const unsigned char* input = size ? (const unsigned char*)data : &empty;
    CHECK(hashBytes(sha, NULL, 0, (PUCHAR)input, size, digest, sizeof digest) >= 0);
    for (int i = 0; i < 32; i++) snprintf(out + i * 2, 3, "%02x", digest[i]);
}

static void WriteAllChecked(HANDLE h, const void* buf, DWORD sz)
{
    DWORD wrote = 0;
    if (sz == 0) return;
    CHECK(WriteFile(h, buf, sz, &wrote, NULL) && wrote == sz);
}

/* Build a standalone single-archive Stingray bundle (patch_0 + .stream + .gpu_resources) containing
 * the exact resolved closure resources/parts from sourceDir so every part can be mutated 1 byte in isolation. */
static void BuildCompactClosureBundle(const wchar_t* sourceDir, const wchar_t* outDir)
{
    const wchar_t* suffixes[] = {L"", L".stream", L".gpu_resources"};
    CHECK(ScanAssets(sourceDir));
    CreateDirectoryW(outDir, NULL);

    typedef struct UniqueRes {
        uint64_t name, type;
        int assetIdx[3];
    } UniqueRes;
    UniqueRes uniq[MAX_ASSET_COUNT];
    size_t uniqCount = 0;

    for (size_t i = 0; i < activeAssetCount; i++)
    {
        size_t found = uniqCount;
        for (size_t u = 0; u < uniqCount; u++)
        {
            if (uniq[u].name == activeAssets[i].name && uniq[u].type == activeAssets[i].type) { found = u; break; }
        }
        if (found == uniqCount)
        {
            uniq[uniqCount].name = activeAssets[i].name;
            uniq[uniqCount].type = activeAssets[i].type;
            uniq[uniqCount].assetIdx[0] = uniq[uniqCount].assetIdx[1] = uniq[uniqCount].assetIdx[2] = -1;
            uniqCount++;
        }
        CHECK(activeAssets[i].part < 3u);
        uniq[found].assetIdx[activeAssets[i].part] = (int)i;
    }

    wchar_t outPaths[3][1200];
    HANDLE outFiles[3];
    for (int p = 0; p < 3; p++)
    {
        CHECK(swprintf(outPaths[p], 1200, L"%ls\\9ba626afa44a3aa3.patch_0%ls", outDir, suffixes[p]) > 0);
        outFiles[p] = CreateFileW(outPaths[p], GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        CHECK(outFiles[p] != INVALID_HANDLE_VALUE);
    }

    unsigned char hdr[72];
    memset(hdr, 0, sizeof hdr);
    Put32Mem(hdr, 0, 0xF0000011u);
    Put32Mem(hdr, 4, 0u);
    Put32Mem(hdr, 8, (uint32_t)uniqCount);
    WriteAllChecked(outFiles[0], hdr, sizeof hdr);

    ArchiveRow* rows = (ArchiveRow*)calloc(uniqCount, sizeof(ArchiveRow));
    CHECK(rows != NULL);
    /* Reserve directory table space in patch_0 */
    WriteAllChecked(outFiles[0], rows, (DWORD)(uniqCount * sizeof(ArchiveRow)));

    uint64_t cursors[3] = {72ull + 80ull * uniqCount, 0ull, 0ull};
    for (size_t u = 0; u < uniqCount; u++)
    {
        rows[u].q[0] = uniq[u].name;
        rows[u].q[1] = uniq[u].type;
        for (int p = 0; p < 3; p++)
        {
            int ai = uniq[u].assetIdx[p];
            if (ai < 0) continue;
            uint32_t sz = proofs[ai].row.d[p];
            uint64_t off = proofs[ai].row.q[2 + p];
            rows[u].q[2 + p] = cursors[p];
            rows[u].d[p] = sz;
            if (sz > 0)
            {
                wchar_t srcPath[1200];
                CHECK(swprintf(srcPath, 1200, L"%ls%ls", proofs[ai].path, suffixes[p]) > 0);
                HANDLE sf = OpenRead(srcPath);
                CHECK(sf != INVALID_HANDLE_VALUE);
                void* buf = malloc(sz);
                CHECK(buf != NULL && ReadAt(sf, off, buf, sz));
                CloseHandle(sf);
                WriteAllChecked(outFiles[p], buf, sz);
                free(buf);
                cursors[p] += sz;
            }
        }
    }

    LARGE_INTEGER dirPos;
    dirPos.QuadPart = 72;
    CHECK(SetFilePointerEx(outFiles[0], dirPos, NULL, FILE_BEGIN));
    WriteAllChecked(outFiles[0], rows, (DWORD)(uniqCount * sizeof(ArchiveRow)));
    free(rows);

    for (int p = 0; p < 3; p++) CloseHandle(outFiles[p]);
    CHECK(ScanAssets(outDir));
}

static void VerifySingleByteMutationFailsAllParts(const wchar_t* compactDir)
{
    const wchar_t* suffixes[] = {L"", L".stream", L".gpu_resources"};
    CHECK(ScanAssets(compactDir));
    fileOpens = 0;
    CHECK(AssetsUnchanged() && fileOpens == 3u);
    const Asset* targetSet = activeAssets;
    size_t targetCount = activeAssetCount;

    for (size_t i = 0; i < targetCount; i++)
    {
        unsigned part = targetSet[i].part;
        uint32_t sz = proofs[i].row.d[part];
        uint64_t off = proofs[i].row.q[2 + part];
        wchar_t partPath[1200], mainPath[1200];
        CHECK(swprintf(partPath, 1200, L"%ls\\9ba626afa44a3aa3.patch_0%ls", compactDir, suffixes[part]) > 0);
        CHECK(swprintf(mainPath, 1200, L"%ls\\9ba626afa44a3aa3.patch_0", compactDir) > 0);

        char expectTag[64];
        snprintf(expectTag, sizeof expectTag, "resource=%016llx type=%016llx part=%u",
            (unsigned long long)targetSet[i].name, (unsigned long long)targetSet[i].type, part);

        if (sz > 0)
        {
            HANDLE f = CreateFileW(partPath, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
            CHECK(f != INVALID_HANDLE_VALUE);
            unsigned char orig = 0, flipped = 0;
            CHECK(ReadAt(f, off, &orig, 1));
            flipped = (unsigned char)(orig ^ 0x01u);
            LARGE_INTEGER pos;
            pos.QuadPart = (LONGLONG)off;
            CHECK(SetFilePointerEx(f, pos, NULL, FILE_BEGIN));
            WriteAllChecked(f, &flipped, 1);
            CloseHandle(f);

            CHECK(!ScanAssets(compactDir));
            CHECK(strstr(assetError, "hash mismatch") != NULL && strstr(assetError, expectTag) != NULL);

            f = CreateFileW(partPath, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
            CHECK(f != INVALID_HANDLE_VALUE);
            CHECK(SetFilePointerEx(f, pos, NULL, FILE_BEGIN));
            WriteAllChecked(f, &orig, 1);
            CloseHandle(f);
        }
        else
        {
            /* Empty (0-byte) part: append 1 byte and bump row size to 1, verify fail-closed, then restore. */
            HANDLE mf = CreateFileW(mainPath, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
            CHECK(mf != INVALID_HANDLE_VALUE);
            uint32_t head[3];
            CHECK(ReadAt(mf, 0, head, sizeof head));
            uint64_t rowOff = 0;
            ArchiveRow origRow;
            int foundRow = 0;
            for (uint32_t r = 0; r < head[2]; r++)
            {
                uint64_t ro = 72ull + 32ull * head[1] + 80ull * r;
                CHECK(ReadAt(mf, ro, &origRow, sizeof origRow));
                if (origRow.q[0] == targetSet[i].name && origRow.q[1] == targetSet[i].type)
                {
                    rowOff = ro;
                    foundRow = 1;
                    break;
                }
            }
            CHECK(foundRow);

            HANDLE pf = CreateFileW(partPath, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
            CHECK(pf != INVALID_HANDLE_VALUE);
            LARGE_INTEGER endPos;
            CHECK(GetFileSizeEx(pf, &endPos));
            CHECK(SetFilePointerEx(pf, endPos, NULL, FILE_BEGIN));
            unsigned char badByte = 0x5Au;
            WriteAllChecked(pf, &badByte, 1);
            CloseHandle(pf);

            ArchiveRow mutRow = origRow;
            mutRow.q[2 + part] = (uint64_t)endPos.QuadPart;
            mutRow.d[part] = 1u;
            LARGE_INTEGER rPos;
            rPos.QuadPart = (LONGLONG)rowOff;
            CHECK(SetFilePointerEx(mf, rPos, NULL, FILE_BEGIN));
            WriteAllChecked(mf, &mutRow, sizeof mutRow);
            CloseHandle(mf);

            CHECK(!ScanAssets(compactDir));
            CHECK(strstr(assetError, "hash mismatch") != NULL && strstr(assetError, expectTag) != NULL);

            mf = CreateFileW(mainPath, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
            CHECK(mf != INVALID_HANDLE_VALUE);
            CHECK(SetFilePointerEx(mf, rPos, NULL, FILE_BEGIN));
            WriteAllChecked(mf, &origRow, sizeof origRow);
            CloseHandle(mf);

            pf = CreateFileW(partPath, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
            CHECK(pf != INVALID_HANDLE_VALUE);
            CHECK(SetFilePointerEx(pf, endPos, NULL, FILE_BEGIN));
            CHECK(SetEndOfFile(pf));
            CloseHandle(pf);
        }
        CHECK(ScanAssets(compactDir));
    }
}

static void VerifyGpuSpliceRejected(const wchar_t* fullDir, const wchar_t* reducedDir,
                                    const wchar_t* mixedDir, uint64_t targetName)
{
    const uint64_t targetType = 0xcd4238c6a0c69e32ull;

    CHECK(ScanAssets(reducedDir));
    int gpuIdx = -1;
    for (size_t i = 0; i < ASSET_COUNT; i++)
    {
        if (assets[i].name == targetName && assets[i].type == targetType && assets[i].part == 2u)
        {
            gpuIdx = (int)i;
            break;
        }
    }
    CHECK(gpuIdx >= 0);
    uint32_t redSz = proofs[gpuIdx].row.d[2];
    uint64_t redOff = proofs[gpuIdx].row.q[4];
    CHECK(redSz > 0);

    wchar_t redGpuPath[1200];
    CHECK(swprintf(redGpuPath, 1200, L"%ls.gpu_resources", proofs[gpuIdx].path) > 0);
    HANDLE rf = OpenRead(redGpuPath);
    CHECK(rf != INVALID_HANDLE_VALUE);
    void* redBuf = malloc(redSz);
    CHECK(redBuf != NULL && ReadAt(rf, redOff, redBuf, redSz));
    CloseHandle(rf);

    BuildCompactClosureBundle(fullDir, mixedDir);

    wchar_t mixMain[1200], mixGpu[1200];
    CHECK(swprintf(mixMain, 1200, L"%ls\\9ba626afa44a3aa3.patch_0", mixedDir) > 0);
    CHECK(swprintf(mixGpu, 1200, L"%ls\\9ba626afa44a3aa3.patch_0.gpu_resources", mixedDir) > 0);

    HANDLE gf = CreateFileW(mixGpu, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(gf != INVALID_HANDLE_VALUE);
    LARGE_INTEGER gpuEnd;
    CHECK(GetFileSizeEx(gf, &gpuEnd));
    CHECK(SetFilePointerEx(gf, gpuEnd, NULL, FILE_BEGIN));
    WriteAllChecked(gf, redBuf, redSz);
    CloseHandle(gf);
    free(redBuf);

    HANDLE mf = CreateFileW(mixMain, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(mf != INVALID_HANDLE_VALUE);
    uint32_t head[3];
    CHECK(ReadAt(mf, 0, head, sizeof head));
    int patchedRow = 0;
    for (uint32_t r = 0; r < head[2]; r++)
    {
        uint64_t ro = 72ull + 32ull * head[1] + 80ull * r;
        ArchiveRow row;
        CHECK(ReadAt(mf, ro, &row, sizeof row));
        if (row.q[0] == targetName && row.q[1] == targetType)
        {
            row.q[4] = (uint64_t)gpuEnd.QuadPart;
            row.d[2] = redSz;
            LARGE_INTEGER rPos;
            rPos.QuadPart = (LONGLONG)ro;
            CHECK(SetFilePointerEx(mf, rPos, NULL, FILE_BEGIN));
            WriteAllChecked(mf, &row, sizeof row);
            patchedRow = 1;
            break;
        }
    }
    CloseHandle(mf);
    CHECK(patchedRow == 1);

    CHECK(!ScanAssets(mixedDir));
}

static void VerifyMixedTierPartFailsClosed(const wchar_t* fullDir, const wchar_t* reducedDir, const wchar_t* mixedDir)
{
    VerifyGpuSpliceRejected(fullDir, reducedDir, mixedDir, 0x047636f1b28544e4ull);
    CHECK(strstr(assetError, "inconsistent texture tier across staged closure") != NULL);
    CHECK(strstr(assetError, "resource=047636f1b28544e4 type=cd4238c6a0c69e32 part=2") != NULL);
}

static void TestMultiTierClosureAndSingleByteMutations(const wchar_t* stagedData, const wchar_t* fixtureRoot)
{
    /* 1. Multi-tier Hash() contract: [0]=full, [1]=lighter, [2]=reduced1024, [3]=reduced512, [4]=potato256. */
    unsigned char bFull[16] = "full-tier-bytes";
    unsigned char bLighter[19] = "lighter-tier-bytes";
    unsigned char bRed1024[23] = "reduced1024-tier-bytes";
    unsigned char bRed512[22] = "reduced512-tier-bytes";
    unsigned char bPotato[21] = "potato256-tier-bytes";
    char hFull[65], hLighter[65], hRed1024[65], hRed512[65], hPotato[65], hEmpty[65];
    HexDigest(bFull, sizeof bFull, hFull);
    HexDigest(bLighter, sizeof bLighter, hLighter);
    HexDigest(bRed1024, sizeof bRed1024, hRed1024);
    HexDigest(bRed512, sizeof bRed512, hRed512);
    HexDigest(bPotato, sizeof bPotato, hPotato);
    HexDigest(NULL, 0, hEmpty);

    const char* tieredList[TIE_TIER_COUNT] = {hFull, hLighter, hRed1024, hRed512, hPotato};
    const char* invariantList[TIE_TIER_COUNT] = {hFull, hFull, hFull, hFull, hFull};
    const char* emptyAllowedList[TIE_TIER_COUNT] = {hFull, hLighter, hRed1024, hRed512, hEmpty};

    CHECK(Hash(bFull, sizeof bFull, tieredList) == 0x01u);
    CHECK(Hash(bLighter, sizeof bLighter, tieredList) == 0x02u);
    CHECK(Hash(bRed1024, sizeof bRed1024, tieredList) == 0x04u);
    CHECK(Hash(bRed512, sizeof bRed512, tieredList) == 0x08u);
    CHECK(Hash(bPotato, sizeof bPotato, tieredList) == 0x10u);
    CHECK(Hash(bFull, sizeof bFull, invariantList) == TIE_ALL_TIERS_MASK && TIE_ALL_TIERS_MASK == 0x1Fu);
    CHECK(!Hash(NULL, 0, tieredList));
    CHECK(Hash(NULL, 0, emptyAllowedList) == 0x10u);

    /* AssetError formats all 5 distinct SHA-256 digests without buffer truncation. */
    Asset fiveDistinct = {0x047636f1b28544e4ull, 0xcd4238c6a0c69e32ull, 0u, {hFull, hLighter, hRed1024, hRed512, hPotato}};
    CHECK(!AssetError("hash mismatch", &fiveDistinct, L"test.patch_0"));
    CHECK(strstr(assetError, hFull) != NULL && strstr(assetError, hLighter) != NULL &&
          strstr(assetError, hRed1024) != NULL && strstr(assetError, hRed512) != NULL &&
          strstr(assetError, hPotato) != NULL && strstr(assetError, "file=test.patch_0") != NULL);

    bFull[0] ^= 0x01u;
    bLighter[5] ^= 0x01u;
    bRed1024[7] ^= 0x01u;
    bRed512[9] ^= 0x01u;
    bPotato[11] ^= 0x01u;
    CHECK(!Hash(bFull, sizeof bFull, tieredList));
    CHECK(!Hash(bLighter, sizeof bLighter, tieredList));
    CHECK(!Hash(bRed1024, sizeof bRed1024, tieredList));
    CHECK(!Hash(bRed512, sizeof bRed512, tieredList));
    CHECK(!Hash(bPotato, sizeof bPotato, tieredList));
    bFull[0] ^= 0x01u;
    CHECK(Hash(bFull, sizeof bFull, invariantList));
    CHECK(!Hash(bLighter, sizeof bLighter, invariantList));

    /* 2. Mutate every part in the selected profile, including empty streams. */
    wchar_t compactFull[1200];
    CHECK(swprintf(compactFull, 1200, L"%ls\\compact_full", fixtureRoot) > 0);
    BuildCompactClosureBundle(stagedData, compactFull);
    const Asset* selected = activeAssets;
    CHECK(STREAMED_COUNT == 174u);
    for (size_t i = 0; i < ASSET_COUNT; ++i)
        CHECK(assets[i].name == streamedAssets[i].name && assets[i].type == streamedAssets[i].type &&
              assets[i].part == streamedAssets[i].part);
    for (size_t i = ASSET_COUNT; i < STREAMED_COUNT; ++i)
    {
        CHECK(streamedAssets[i].part == 1);
        CHECK(Hash(NULL, 0, streamedAssets[i].hashes) & 1u);
        CHECK(!!(Hash(NULL, 0, streamedAssets[i].hashes) & 2u) == (i >= ASSET_COUNT + 30u));
        for (size_t j = 0; j < i; ++j)
            CHECK(streamedAssets[i].name != streamedAssets[j].name || streamedAssets[i].type != streamedAssets[j].type ||
                  streamedAssets[j].part != 1);
    }
    VerifySingleByteMutationFailsAllParts(compactFull);

    /* 2b. Unconditional deterministic 5-tier table, AssetError non-truncation, and cross-tier mask splice checks. */
    CHECK(ASSET_COUNT == 135u);
    for (size_t i = 0; i < ASSET_COUNT; i++)
    {
        AssetError("tier_table_check", &assets[i], L"C:\\fixture\\9ba626afa44a3aa3.patch_1000");
        for (unsigned t = 0; t < TIE_TIER_COUNT; t++)
        {
            CHECK(assets[i].hashes[t] != NULL && strlen(assets[i].hashes[t]) == 64u);
            CHECK(strstr(assetError, assets[i].hashes[t]) != NULL);
        }
    }
    {
        unsigned char synthPayloads[TIE_TIER_COUNT][8];
        char synthHex[TIE_TIER_COUNT][65];
        const char* synthPtrs[TIE_TIER_COUNT];
        for (unsigned t = 0; t < TIE_TIER_COUNT; t++)
        {
            for (unsigned b = 0; b < 8u; b++) synthPayloads[t][b] = (unsigned char)(0xA0u + t * 17u + b);
            unsigned char d[32];
            CHECK(hashBytes(sha, NULL, 0, synthPayloads[t], 8, d, sizeof d) >= 0);
            for (int k = 0; k < 32; k++) snprintf(synthHex[t] + k * 2, 3, "%02x", d[k]);
            synthPtrs[t] = synthHex[t];
        }
        for (unsigned t = 0; t < TIE_TIER_COUNT; t++)
        {
            CHECK(Hash(synthPayloads[t], 8, synthPtrs) == (uint8_t)(1u << t));
            unsigned char mutated[8];
            memcpy(mutated, synthPayloads[t], 8);
            mutated[0] ^= 0x01u;
            CHECK(Hash(mutated, 8, synthPtrs) == 0u);
            for (unsigned u = t + 1u; u < TIE_TIER_COUNT; u++)
                CHECK((Hash(synthPayloads[t], 8, synthPtrs) & Hash(synthPayloads[u], 8, synthPtrs)) == 0u);
        }
    }

    /* 3. Real EmpireDivers r52 5-tier selection verification + mixed-tier rejection + tiered 1-byte mutation checks. */
    const wchar_t* r52Tiers[TIE_TIER_COUNT] = {
        L"D:\\ClaudeWork\\cache\\tmp\\tie-r52-tiers\\full",
        L"D:\\ClaudeWork\\cache\\tmp\\tie-r52-tiers\\lighter",
        L"D:\\ClaudeWork\\cache\\tmp\\tie-r52-tiers\\reduced1024",
        L"D:\\ClaudeWork\\cache\\tmp\\tie-r52-tiers\\reduced512",
        L"D:\\ClaudeWork\\cache\\tmp\\tie-r52-tiers\\potato256"
    };
    const wchar_t* r23ClonesNonTie =
        L"D:\\ClaudeWork\\cache\\tmp\\tie-r52-tiers\\clones-r23-full";
    const wchar_t* r52TierNames[TIE_TIER_COUNT] = {L"full", L"lighter", L"reduced1024", L"reduced512", L"potato256"};
    int allFiveTiersPresent = 1;
    for (unsigned t = 0; t < TIE_TIER_COUNT; t++)
    {
        DWORD attr = GetFileAttributesW(r52Tiers[t]);
        if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) allFiveTiersPresent = 0;
    }
    if (allFiveTiersPresent)
    {
        for (unsigned t = 0; t < TIE_TIER_COUNT; t++)
        {
            CHECK(ScanAssets(r52Tiers[t]));
            CHECK(AssetsUnchanged());
            if (t > 0)
            {
                wchar_t compactTier[1200];
                CHECK(swprintf(compactTier, 1200, L"%ls\\compact_%ls", fixtureRoot, r52TierNames[t]) > 0);
                BuildCompactClosureBundle(r52Tiers[t], compactTier);
                VerifySingleByteMutationFailsAllParts(compactTier);
            }
        }
        static const struct { unsigned a, b; const wchar_t* label; } mixedPairs[] = {
            {0u, 2u, L"mixed_full_and_1024"},
            {0u, 3u, L"mixed_full_and_512"},
            {0u, 4u, L"mixed_full_and_256"},
            {2u, 4u, L"mixed_1024_and_256"}
        };
        for (size_t m = 0; m < sizeof mixedPairs / sizeof mixedPairs[0]; m++)
        {
            wchar_t mixedTierDir[1200];
            CHECK(swprintf(mixedTierDir, 1200, L"%ls\\%ls", fixtureRoot, mixedPairs[m].label) > 0);
            VerifyMixedTierPartFailsClosed(r52Tiers[mixedPairs[m].a], r52Tiers[mixedPairs[m].b], mixedTierDir);
        }

        DWORD clonesAttr = GetFileAttributesW(r23ClonesNonTie);
        if (clonesAttr != INVALID_FILE_ATTRIBUTES && (clonesAttr & FILE_ATTRIBUTE_DIRECTORY))
        {
            CHECK(!ScanAssets(r23ClonesNonTie));
        }
    }
    else
    {
        printf("note: optional hydrated r52 5-tier directories not present; synthetic 5-tier table & splice checks ran above\n");
    }

    /* 4. Clonedivers r26 Republic air wing 5-tier closure + 8-delivery routing + 1-byte mutation fail-closed proof. */
    for (size_t i = 0; i < CLONE_ASSET_COUNT; i++)
    {
        AssetError("clone_tier_table_check", &cloneAssets[i], L"C:\\fixture\\9ba626afa44a3aa3.patch_44");
        for (unsigned t = 0; t < TIE_TIER_COUNT; t++)
        {
            CHECK(cloneAssets[i].hashes[t] != NULL && strlen(cloneAssets[i].hashes[t]) == 64u);
            CHECK(strstr(assetError, cloneAssets[i].hashes[t]) != NULL);
        }
    }
    const wchar_t* clonesR28Dirs[] = {
        L"D:\\ClaudeWork\\swarm-packs\\clones-r28-fixes-01\\patch40-staged-view\\full",
        L"D:\\ClaudeWork\\swarm-packs\\clones-r28-fixes-01\\patch40-staged-view\\lighter",
        L"D:\\ClaudeWork\\swarm-packs\\clones-r28-fixes-01\\patch40-staged-view\\reduced1024",
        L"D:\\ClaudeWork\\swarm-packs\\clones-r28-fixes-01\\patch40-staged-view\\reduced512",
        L"D:\\ClaudeWork\\swarm-packs\\clones-r28-fixes-01\\patch40-staged-view\\potato256"
    };
    int clonesR28Present = 1;
    for (size_t c = 0; c < sizeof clonesR28Dirs / sizeof clonesR28Dirs[0]; c++)
    {
        DWORD attr = GetFileAttributesW(clonesR28Dirs[c]);
        if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) clonesR28Present = 0;
    }
    if (clonesR28Present)
    {
        for (size_t c = 0; c < sizeof clonesR28Dirs / sizeof clonesR28Dirs[0]; c++)
        {
            CHECK(ScanAssets(clonesR28Dirs[c]));
            CHECK(g_activePack == TIE_PACK_CLONES && activeAssetCount == CLONE_ASSET_COUNT);
            CHECK(AssetsUnchanged());
        }
        /* Old pre-0.4.2 clones-r26 (LODStep[0].vmax=1.0f) must fail closed if still present on disk. */
        DWORD oldAttr = GetFileAttributesW(L"D:\\ClaudeWork\\swarm-packs\\clones-r26\\staged\\all-droids\\full");
        if (oldAttr != INVALID_FILE_ATTRIBUTES && (oldAttr & FILE_ATTRIBUTE_DIRECTORY))
        {
            CHECK(!ScanAssets(L"D:\\ClaudeWork\\swarm-packs\\clones-r26\\staged\\all-droids\\full"));
        }

        /* Verify all 10 Clones delivery model assignments (ARC-170 incl. DSS eagle_storm, Y-Wing, LAAT/i, CIS Vulture Droid). */
        Reset();
        g_activePack = TIE_PACK_CLONES;
        activeAssets = cloneAssets;
        activeAssetCount = CLONE_ASSET_COUNT;
        Snapshot clnAfter[DELIVERY_COUNT];
        CHECK(Apply((HfMod*)&mod) && armed && !failed);
        CHECK(SnapshotAll(clnAfter) && ModelsCorrect(clnAfter));
        static const uint64_t expectedClones[DELIVERY_COUNT] = {
            CLONE_FIGHTER, /* strafe */
            CLONE_BOMBER,  /* airstrike */
            CLONE_GUNSHIP, /* smoke */
            CLONE_BOMBER,  /* 500kg */
            CLONE_BOMBER,  /* cluster */
            CLONE_GUNSHIP, /* gas */
            CLONE_GUNSHIP, /* napalm */
            CLONE_FIGHTER, /* 110mm */
            CLONE_FIGHTER, /* eagle_storm (DSS EagleStrafe) */
            CIS_FIGHTER    /* enemy_vulture_strafe (CIS Vulture Droid) */
        };
        for (size_t i = 0; i < DELIVERY_COUNT; i++) CHECK(clnAfter[i].present && Model(&clnAfter[i]) == expectedClones[i]);
        CHECK(!strcmp(lastStatusLine, "ARC-170 strafe/110mm, Y-Wing bombing, LAAT/i support; package resident"));

        /* Exhaustive 1-byte mutation fail-closed proof across every Clones closure part. */
        wchar_t compactClones[1200];
        CHECK(swprintf(compactClones, 1200, L"%ls\\compact_clones_r26", fixtureRoot) > 0);
        BuildCompactClosureBundle(clonesR28Dirs[0], compactClones);
        CHECK(g_activePack == TIE_PACK_CLONES && activeAssetCount == CLONE_ASSET_COUNT);
        VerifySingleByteMutationFailsAllParts(compactClones);
    }

    /* Verify standalone mode when chaos-invasions is not loaded (optionalPresent=0 -> 9 required deliveries arm cleanly,
     * then live appearance of enemy_vulture_strafe upgrades to 10 deliveries and logs spawns). */
    Reset();
    g_activePack = TIE_PACK_CLONES;
    optionalPresent = 0;
    entitiesReady = 1;
    packageState = HF_PACKAGE_RESIDENT;
    Tick((HfMod*)&mod, 0.016f, NULL);
    CHECK(armed && applied && !failed && setCalls == (int)REQUIRED_DELIVERY_COUNT);
    Snapshot optAbsent[DELIVERY_COUNT];
    CHECK(SnapshotAll(optAbsent) && ModelsCorrect(optAbsent));
    CHECK(optAbsent[8].present && Model(&optAbsent[8]) == CLONE_FIGHTER);
    CHECK(!optAbsent[9].present);
    optionalPresent = 1;
    testClockMs += 1000;
    Tick((HfMod*)&mod, 0.016f, NULL);
    CHECK(armed && !failed);
    Snapshot optNowPresent[DELIVERY_COUNT];
    CHECK(SnapshotAll(optNowPresent) && ModelsCorrect(optNowPresent));
    CHECK(optNowPresent[9].present && Model(&optNowPresent[9]) == CIS_FIGHTER);
    optionalPresent = 0;
    testClockMs += 1000;
    Tick((HfMod*)&mod, 0.016f, NULL);
    CHECK(armed && !failed && !(verifiedMask & (1u << 9)) && (g_ownedDeliveriesMask & (1u << 9)));
    uint64_t stock = FLIGHT;
    memcpy(unitData[9], &stock, sizeof stock);
    optionalPresent = 1;
    testClockMs += 1000;
    Tick((HfMod*)&mod, 0.016f, NULL);
    CHECK(armed && !failed && (verifiedMask & (1u << 9)));
    CHECK(SnapshotAll(optNowPresent) && Model(&optNowPresent[9]) == CIS_FIGHTER);
    {
        HfSpawnEvent sevDss = {{sizeof sevDss, HF_ON_SPAWN, 20u}, 9100u, 820u, EAGLE_STORM_ENTITY, 1u};
        HfSpawnEvent sevCis = {{sizeof sevCis, HF_ON_SPAWN, 21u}, 9101u, 821u, ENEMY_VULTURE_STRAFE_ENTITY, 1u};
        Spawn((HfMod*)&mod, &sevDss, NULL);
        CHECK(strstr(lastLogLine, "spawn delivery=eagle_storm ") != NULL);
        Spawn((HfMod*)&mod, &sevCis, NULL);
        CHECK(strstr(lastLogLine, "spawn delivery=enemy_vulture_strafe ") != NULL);
    }
    CHECK(ClearAll((HfMod*)&mod));
    CHECK(!owned[8] && !owned[9]);

    CHECK(ScanAssets(stagedData));
    CHECK(g_activePack == TIE_PACK_EMPIRE && activeAssets == selected);
    CHECK(activeAssetCount == (selected == assets ? ASSET_COUNT : STREAMED_COUNT));
}
static uint64_t fx[2], previous;
static unsigned fxSets, fxClears, fxMode;
static int FxInfo(HfLuaInfo* info) { info->ready = 4; return 1; }
static int FxGet(HfMod* m, const char* table, uint64_t id, uint32_t offset, uint32_t type, HfLuaValue* value)
{
    if (!offset) {
        CHECK(m == bridgeMod && !strcmp(table, EWEB_TABLE) && id == 83 && type == HF_TYPE_U32);
        value->now = fxMode == 5 ? 84 : 83;
        return 1;
    }
    CHECK(m == bridgeMod && !strcmp(table, EWEB_TABLE) && id == 83 && type == HF_TYPE_U64);
    CHECK(offset == 0x48 || offset == 0x70);
    value->now_u64 = fx[offset == 0x70];
    if (fxMode == 4) value->holder = "other";
    return fxMode != 1 && !(fxMode == 3 && fxSets);
}
static int FxSet(HfMod* m, const char* table, uint64_t id, uint32_t offset, uint32_t type, double number, uint64_t value, uint32_t flags)
{
    CHECK(m == bridgeMod && !strcmp(table, EWEB_TABLE) && id == 83 && type == HF_TYPE_U64);
    CHECK(!flags && !number && value == EWEB_RED && (offset == 0x48 || offset == 0x70));
    if (fxMode == 2) return 0;
    previous = fx[offset == 0x70];
    CHECK(previous == EWEB_GREEN);
    fx[offset == 0x70] = value; fxSets++;
    return 1;
}
static int FxClear(HfMod* m, const char* table, uint64_t id, uint32_t offset, uint32_t type)
{
    CHECK(m == bridgeMod && !strcmp(table, EWEB_TABLE) && id == 83 && type == HF_TYPE_U64);
    CHECK(offset == ewebOwned && offset);
    if (fx[offset == 0x70] == EWEB_RED) fx[offset == 0x70] = previous;
    fxClears++;
    return 1;
}
static void TestEweb(void)
{
    Reset();
    HfMod* m = (HfMod*)&mod;
    bridgeInfo = FxInfo; bridgeGet = FxGet; bridgeSet = FxSet; bridgeClear = FxClear;
    for (int test = 0; test < 15; test++)
    {
        fx[0] = EWEB_GREEN; fx[1] = 0;
        fxSets = fxClears = 0; fxMode = 0;
        ewebVerified = test != 0;
        g_activePack = test == 1 ? TIE_PACK_CLONES : TIE_PACK_EMPIRE;
        if (test == 2) fx[0] = 5;
        if (test == 3) fx[1] = EWEB_GREEN;
        if (test == 4) fx[1] = EWEB_RED;
        if (test >= 5 && test <= 8) fxMode = test-4;
        if (test == 13) fxMode = 5;
        if (test == 14) { fx[0] = 0; fx[1] = EWEB_GREEN; }
        uint64_t before[2]; memcpy(before, fx, sizeof fx);
        UpdateEweb(m, test != 9);
        if (test < 10 || test >= 13)
        {
            CHECK(!ewebOwned && !memcmp(before, fx, sizeof fx));
            CHECK(fxSets == (test == 7) && fxSets == fxClears);
            continue;
        }
        CHECK(ewebOwned == 0x48);
        CHECK(fx[0] == EWEB_RED && !fx[1]);
        UpdateEweb(m, 1);
        CHECK(fxSets == 1);
        if (test == 10) CHECK(ClearEweb(m));
        else if (test == 11) UpdateEweb(m, 0);
        else { fx[0] = before[0] = 99; UpdateEweb(m, 1); }
        CHECK(!ewebOwned && fxClears == 1 && !memcmp(before, fx, sizeof fx));
    }
    CHECK(ewebLogCount <= 8);
    ewebVerified = 0; ewebLogCount = 0;
    Reset();
}

/* The renderer can still list a package while the transition's ownership
 * table is unavailable. Exercise recovery with and without the prior hold. */
static void TestDeferredPackageRecheck(void)
{
    for (unsigned mode = 0; mode < 3; ++mode) {
        Reset();
        ResetFakePackageMemory(16u, 4u, 0, 4u);
        directPkgMode = 1;
        CHECK(AcquireEagleDirect(&mod, testClockMs) == HF_PACKAGE_RESIDENT);
        CHECK(directReqCalls == 1 && FakeMapGetRef(EAGLE_PACKAGE) == 1);
        HfStateEvent leave = {{sizeof leave, HF_ON_STATE, 30u}, HF_STATE_MISSION, HF_STATE_SHIP};
        StateChange(&mod, &leave, NULL);
        if (mode == 1) FakeMapReleaseOne(EAGLE_PACKAGE, 0);
        Put32Mem(fakePkgSys, 0x08u, 0u); /* temporarily unavailable */
        CHECK(AcquireEagleDirect(&mod, testClockMs) == HF_PACKAGE_LOADING);
        testClockMs += 1000;
        CHECK(AcquireEagleDirect(&mod, testClockMs) == HF_PACKAGE_LOADING);
        CHECK(!failed && directReqCalls == 1 && !directRelCalls);
        if (mode == 2) {
            testClockMs += TIE_PKG_TIMEOUT_MS;
            CHECK(!AcquireEagleDirect(&mod, testClockMs) && failed);
        }
        Put32Mem(fakePkgSys, 0x08u, 16u);
        if (mode != 2) {
            fakeIdleState = mode == 1;
            CHECK(AcquireEagleDirect(&mod, testClockMs) == HF_PACKAGE_RESIDENT);
            CHECK(!directStartMs && !directRecheckPending && directReqCalls == 1 + (int)mode);
            CHECK(FakeMapGetRef(EAGLE_PACKAGE) == 1);
        }
        ReleaseEagleDirect(&mod);
        CHECK(directRelCalls == 1 && !FakeMapGetRef(EAGLE_PACKAGE));
    }
}

static void TestResidencySoak(void)
{
    int clones = activeAssets == cloneAssets;
    CHECK(activeAssetCount == (clones ? 101u : 174u));
    size_t missing = 0;
    if (clones) {
        while (missing < activeAssetCount && cloneAssets[missing].name != 0xf8c9065c6516ca4full) ++missing;
        CHECK(missing < activeAssetCount);
    }
    Reset();
    entitiesReady = 1;
    packageState = 0;
    for (unsigned cycle = 0; cycle < 64; ++cycle) {
        testClockMs += 1000;
        Tick(&mod, 0.016f, NULL);
        CHECK(!failed && !IsArmed() && lastPackage == HF_PACKAGE_LOADING);
        CHECK(!g_ownedDeliveriesMask && FakeMapGetRef(EAGLE_PACKAGE) == 1);
        Put32Mem(fakePartObj, 0x1Cu, 4u);
        testClockMs += 1000;
        Tick(&mod, 0.016f, NULL);
        Snapshot rows[DELIVERY_COUNT];
        CHECK(IsArmed() && lastPackage == HF_PACKAGE_RESIDENT && SnapshotAll(rows));
        if (clones) {
            CHECK(ModelsCorrect(rows) && Model(&rows[0]) == CLONE_FIGHTER &&
                  Model(&rows[2]) == CLONE_GUNSHIP && Model(&rows[9]) == CIS_FIGHTER);
        } else CheckAllEightDeliveries(rows);
        CHECK(directReqCalls == (int)cycle + 1);
        FakeMapReleaseOne(EAGLE_PACKAGE, 1);
        if (cycle & 1u) {
            HfStateEvent leave = {{sizeof leave, HF_ON_STATE, cycle}, HF_STATE_MISSION, HF_STATE_SHIP};
            StateChange(&mod, &leave, NULL);
            CHECK(!IsArmed() && !g_ownedDeliveriesMask && !applied);
        }
    }
    testClockMs += 1000;
    Tick(&mod, 0.016f, NULL);
    CHECK(!IsArmed() && !g_ownedDeliveriesMask);
    int previous = setCalls;
    proofs[missing].found = 0;
    Put32Mem(fakePartObj, 0x1Cu, 4u);
    testClockMs += 1000;
    Tick(&mod, 0.016f, NULL);
    CHECK(failed && !IsArmed() && !g_ownedDeliveriesMask && setCalls == previous);
    ReleaseEagleDirect(&mod);
    CHECK(!FakeMapGetRef(EAGLE_PACKAGE));
}

static void TestRepairedTable(void)
{
    CHECK(REPAIRED_STREAMED_COUNT == 174 && STREAMED_COUNT == REPAIRED_STREAMED_COUNT);
    for (size_t i = 0; i < STREAMED_COUNT; ++i)
    {
        const Asset* base = &streamedAssets[i];
        const Asset* repaired = &repairedStreamedAssets[i];
        CHECK(base->name == repaired->name && base->type == repaired->type && base->part == repaired->part);
        for (unsigned t = 0; t < TIE_TIER_COUNT; ++t)
        {
            CHECK(repaired->hashes[t] && strlen(repaired->hashes[t]) == 64);
            for (unsigned u = 0; u < t; ++u)
                CHECK((!strcmp(base->hashes[t], base->hashes[u])) ==
                      (!strcmp(repaired->hashes[t], repaired->hashes[u])));
        }
    }
}

int wmain(int argc, wchar_t** argv)
{
    TestRepairedTable();
    /* --profiles base[5] republic[5] legacy[2] scratch [repaired[5]] in manifest tier order. */
    int profiles = (argc == 15 || argc == 20) && !wcscmp(argv[1], L"--profiles");
    int soak = argc == 3 && !wcscmp(argv[1], L"--soak");
    if (profiles || soak || (argc == 3 && !wcscmp(argv[1], L"--scan")))
    {
        HMODULE bcrypt = LoadLibraryW(L"bcrypt.dll");
        openHash = bcrypt ? (void*)GetProcAddress(bcrypt, "BCryptOpenAlgorithmProvider") : NULL;
        hashBytes = bcrypt ? (void*)GetProcAddress(bcrypt, "BCryptHash") : NULL;
        closeHash = bcrypt ? (void*)GetProcAddress(bcrypt, "BCryptCloseAlgorithmProvider") : NULL;
        CHECK(openHash && hashBytes && closeHash && openHash(&sha, BCRYPT_SHA256_ALGORITHM, NULL, 0) >= 0);
        if (profiles)
        {
            const Asset* sets[] = {streamedAssets, cloneAssets, repairedStreamedAssets};
            const unsigned first[] = {2, 7, 15};
            for (int pack = 0; pack < (argc == 20 ? 3 : 2); ++pack)
            for (unsigned tier = 0; tier < TIE_TIER_COUNT; ++tier)
            {
                CHECK(ScanAssets(argv[first[pack] + tier]));
                CHECK(activeAssets == sets[pack]);
                CHECK(activeAssetCount == (pack == 1 ? 101u : 174u));
                if (pack == 2)
                {
                    unsigned overlay = 0;
                    for (size_t i = 0; i < activeAssetCount; ++i)
                        if (proofs[i].index == 1066) ++overlay;
                    CHECK(overlay == 15);
                }
                CHECK(AssetsUnchanged());
                uint8_t mask = TIE_ALL_TIERS_MASK;
                for (size_t i = 0; i < activeAssetCount; ++i)
                    CHECK(Part(&proofs[i], &activeAssets[i], &mask));
                CHECK(mask == (1u << tier));
            }
            for (int i = 12; i <= 13; ++i)
            {
                CHECK(ScanAssets(argv[i]));
                CHECK(activeAssets == assets && activeAssetCount == ASSET_COUNT);
                CHECK(AssetsUnchanged());
            }
            CHECK(CreateDirectoryW(argv[14], NULL));
            VerifyMixedTierPartFailsClosed(argv[2], argv[5], argv[14]);
            if (argc == 20)
            {
                VerifyMixedTierPartFailsClosed(argv[15], argv[18], argv[14]);
                /* One repaired full-tier GPU payload in an otherwise base profile. */
                VerifyGpuSpliceRejected(argv[2], argv[15], argv[14], 0x1de459c393c03c23ull);
            }
            CloseHashProvider();
            printf("%d profile checks passed\n", checks);
            return 0;
        }
        int ok = ScanAssets(argv[2]);
        if (ok && soak) {
            TestResidencySoak();
            printf("Residency soak: %d checks\n", checks);
        }
        CloseHashProvider();
        if (ok) printf("qualified staged closure parts=%zu pack=%s eweb=%d\n", activeAssetCount, g_activePack == TIE_PACK_CLONES ? "clones" : "empire", ewebVerified);
        else printf("off: %s\n", assetError);
        return ok ? 0 : 1;
    }
    CHECK(argc == 3);
    {
        Proof unpinned = {0};
        unpinned.found = 1;
        unpinned.row.d[1] = 1;
        CHECK(MatchedParts(&unpinned, streamedAssets, 1) == 0);
        CHECK(strstr(assetError, "unverified texture stream") != NULL);
    }
    TestEweb();
    TestDeferredPackageRecheck();
    Reset(); Snapshot before[DELIVERY_COUNT], after[DELIVERY_COUNT];
    CHECK(SnapshotAll(before)); CHECK(Apply((HfMod*)&mod)); CHECK(armed && applied && !failed);
    CHECK(SnapshotAll(after));
    CheckAllEightDeliveries(after);
    for (size_t i = 0; i < DELIVERY_COUNT; i++)
    { CHECK(!memcmp(before[i].unit+8, after[i].unit+8, 128)); CHECK(!memcmp(before[i].eagle, after[i].eagle, 152)); }
    CHECK(Apply((HfMod*)&mod)); CHECK(!failed); /* idempotent and reload-replayed values */
    for (size_t i = 0; i < DELIVERY_COUNT; i++) memcpy(unitData[i], &originals[i], 8);
    CHECK(Apply((HfMod*)&mod)); CHECK(SnapshotAll(after));
    CheckAllEightDeliveries(after);
    CHECK(ClearAll((HfMod*)&mod)); CHECK(SnapshotAll(after));
    for (size_t i = 0; i < DELIVERY_COUNT; i++) CHECK(Model(&after[i]) == FLIGHT);
    for (int at = 0; at < (int)DELIVERY_COUNT; at++)
    {
        Reset(); badSet = at; CHECK(!Apply((HfMod*)&mod)); CHECK(failed && !armed && clearCalls == at);
        CHECK(SnapshotAll(after));
        for (size_t i = 0; i < DELIVERY_COUNT; i++) CHECK(Model(&after[i]) == FLIGHT && !owned[i]);
        Reset(); shared = at; CHECK(!Apply((HfMod*)&mod)); CHECK(!setCalls && !armed);
    }
    Reset(); uint64_t conflict = 0x1122334455667788ull; memcpy(unitData[3], &conflict, 8);
    CHECK(!Apply((HfMod*)&mod)); CHECK(failed && !setCalls); CHECK(!memcmp(unitData[3], &conflict, 8));
    Reset(); badSet = 3; editDuringFailure = conflict;
    CHECK(!Apply((HfMod*)&mod) && failed && !armed);
    CHECK(!memcmp(unitData[0], &conflict, 8) && g_ownedDeliveriesMask == 1 && clearCalls == 2);
    Reset(); CHECK(Apply((HfMod*)&mod));
    memcpy(unitData[3], &conflict, 8);
    DisarmForPackageReload((HfMod*)&mod, "external edit");
    CHECK(!memcmp(unitData[3], &conflict, 8) && g_ownedDeliveriesMask == (1u << 3));
    CHECK(!armed && clearCalls == DELIVERY_COUNT - 1);
    Reset(); CHECK(Apply((HfMod*)&mod));
    memcpy(unitData[3], &conflict, 8);
    CHECK(!hellforge_mod_unload(&api, (HfMod*)&mod, HF_UNLOAD_REMOVE));
    CHECK(!memcmp(unitData[3], &conflict, 8) && clearCalls == DELIVERY_COUNT - 1);
    Reset(); badStride = 1; CHECK(!Apply((HfMod*)&mod)); CHECK(!setCalls);
    Reset(); clobber = 1; CHECK(!Apply((HfMod*)&mod)); CHECK(failed && !armed);
    unsigned index;
    CHECK(PatchName(L"9ba626afa44a3aa3.patch_10", &index) && index == 10);
    CHECK(!PatchName(L"9ba626afa44a3aa3.patch_0.stream", &index));
    CHECK(!PatchName(L"9ba626afa44a3aa3.patch_", &index));
    HMODULE bcrypt = LoadLibraryW(L"bcrypt.dll"); CHECK(bcrypt != NULL);
    openHash = (void*)GetProcAddress(bcrypt, "BCryptOpenAlgorithmProvider");
    hashBytes = (void*)GetProcAddress(bcrypt, "BCryptHash");
    closeHash = (void*)GetProcAddress(bcrypt, "BCryptCloseAlgorithmProvider");
    CHECK(openHash && hashBytes && closeHash && openHash(&sha, BCRYPT_SHA256_ALGORITHM, NULL, 0) >= 0);
    CHECK(ScanAssets(argv[1])); CHECK(AssetsUnchanged());
    Reset(); Tick((HfMod*)&mod, 0, NULL); CHECK(!setCalls && lastPackage == -1);
    Ready((HfMod*)&mod, HF_EVENT_ENTITIES_READY, NULL);
    Tick((HfMod*)&mod, 0, NULL); CHECK(!setCalls && lastPackage == HF_PACKAGE_LOADING);
    lastCheck = 0; packageState = HF_PACKAGE_RESIDENT;
    Tick((HfMod*)&mod, 0, NULL); CHECK(armed && setCalls == DELIVERY_COUNT);
    lastCheck = 0; Tick((HfMod*)&mod, 0, NULL); CHECK(setCalls == DELIVERY_COUNT && armed);
    memcpy(unitData[3], &conflict, 8); lastCheck = 0;
    Tick((HfMod*)&mod, 0, NULL); CHECK(failed && !armed);

    CHECK(!memcmp(unitData[3], &conflict, 8) && g_ownedDeliveriesMask == (1u << 3));

    /* 0.3.0: stock 0.4.0-beta kRefPackages miss (load_package == 0) with mismatched pin fails closed safely. */
    Reset(); entitiesReady = 1; packageState = 0; badPinIndex = 0;
    Tick((HfMod*)&mod, 0, NULL); CHECK(failed && !setCalls && !directReqCalls);

    CHECK(CreateDirectoryW(argv[2], NULL));
    TestInitAndLazyBridgeRegistration(argv[1], argv[2]);
    TestMultiTierClosureAndSingleByteMutations(argv[1], argv[2]);
    Reset(); entitiesReady = 1; packageState = HF_PACKAGE_RESIDENT;
    Tick((HfMod*)&mod, 0, NULL); CHECK(armed);
    SeedFixture(argv[1], argv[2]);
    CHECK(!ScanAssets(argv[2])); /* old base alone cannot qualify */
    CHECK(strstr(assetError, "resource=") && strstr(assetError, "type=") && strstr(assetError, "part=") && strstr(assetError, "expected_sha256="));
    const wchar_t* suffixes[] = {L"", L".stream", L".gpu_resources"}; wchar_t from[1200], to[1200];
    for (int i = 0; i < 3; i++)
    {
        swprintf(from, 1200, L"%ls\\9ba626afa44a3aa3.patch_2000%ls", argv[1], suffixes[i]);
        swprintf(to, 1200, L"%ls\\9ba626afa44a3aa3.patch_2009%ls", argv[2], suffixes[i]); CopyFileChecked(from, to);
    }
    CHECK(ScanAssets(argv[2])); /* staging renumber is accepted */
    CHECK(!assetError[0]);
    swprintf(to, 1200, L"%ls\\9ba626afa44a3aa3.patch_2009", argv[2]);
    HANDLE missing = CreateFileW(to, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(missing != INVALID_HANDLE_VALUE);
    uint32_t head[3]; CHECK(ReadAt(missing, 0, head, sizeof head)); int removed = 0;
    for (uint32_t r = 0; r < head[2]; r++)
    {
        uint64_t offset = 72ull+32ull*head[1]+80ull*r; ArchiveRow row;
        CHECK(ReadAt(missing, offset, &row, sizeof row));
        if (row.q[0] != TIE_BOMBER || row.q[1] != 0xe0a48d0be9a7453full) continue;
        LARGE_INTEGER at; at.QuadPart = (LONGLONG)offset; DWORD wrote; uint64_t other = 0x1122334455667788ull;
        CHECK(SetFilePointerEx(missing, at, NULL, FILE_BEGIN));
        CHECK(WriteFile(missing, &other, 8, &wrote, NULL) && wrote == 8); removed++;
    }
    CloseHandle(missing); CHECK(removed == 1); CHECK(!ScanAssets(argv[2]));
    CHECK(strstr(assetError, "missing staged resource resource=81787742b65c43f4 type=e0a48d0be9a7453f part=0"));
    swprintf(from, 1200, L"%ls\\9ba626afa44a3aa3.patch_2000", argv[1]); CopyFileChecked(from, to);
    CHECK(ScanAssets(argv[2]));
    swprintf(to, 1200, L"%ls\\9ba626afa44a3aa3.patch_2009.gpu_resources", argv[2]);
    CHECK(DeleteFileW(to)); CHECK(!ScanAssets(argv[2]));
    CHECK(strstr(assetError, "payload file missing or unreadable") && strstr(assetError, "part=2") && strstr(assetError, ".gpu_resources"));
    swprintf(from, 1200, L"%ls\\9ba626afa44a3aa3.patch_2000.gpu_resources", argv[1]); CopyFileChecked(from, to);
    CHECK(ScanAssets(argv[2]));
    swprintf(from, 1200, L"%ls\\9ba626afa44a3aa3.patch_2009", argv[2]);
    swprintf(to, 1200, L"%ls\\9ba626afa44a3aa3.patch_2010", argv[2]); CopyFileChecked(from, to);
    for (int i = 1; i < 3; i++)
    {
        swprintf(from, 1200, L"%ls\\9ba626afa44a3aa3.patch_2009%ls", argv[2], suffixes[i]);
        swprintf(to, 1200, L"%ls\\9ba626afa44a3aa3.patch_2010%ls", argv[2], suffixes[i]); CopyFileChecked(from, to);
    }
    CHECK(ScanAssets(argv[2]));
    swprintf(to, 1200, L"%ls\\9ba626afa44a3aa3.patch_2010.gpu_resources", argv[2]);
    HANDLE file = CreateFileW(to, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL); CHECK(file != INVALID_HANDLE_VALUE);
    LARGE_INTEGER at; at.QuadPart = 1000; CHECK(SetFilePointerEx(file, at, NULL, FILE_BEGIN));
    DWORD wrote; CHECK(WriteFile(file, "bad!", 4, &wrote, NULL) && wrote == 4); CloseHandle(file);
    CHECK(!AssetsUnchanged());
    CHECK(strstr(assetError, "staged payload file missing or changed") && strstr(assetError, "part=2"));
    CHECK(!ScanAssets(argv[2])); /* higher patch's changed GPU wins */
    CHECK(strstr(assetError, "hash mismatch") && strstr(assetError, "part=2") && strstr(assetError, "patch_2010.gpu_resources"));
    lastCheck = 0; Tick((HfMod*)&mod, 0, NULL); CHECK(failed && !armed && clearCalls == DELIVERY_COUNT);
    swprintf(from, 1200, L"%ls\\9ba626afa44a3aa3.patch_2009", argv[2]);
    swprintf(to, 1200, L"%ls\\aaaaaaaaaaaaaaaa.patch_0", argv[2]); CopyFileChecked(from, to);
    CHECK(!ScanAssets(argv[2])); /* cross-family ownership ambiguous */
    CHECK(strstr(assetError, "ambiguous archive provider") && strstr(assetError, "resource="));
    /* 0.3.0 Direct eagle_base (0x2C26BC4C6592FA14) residency fallback tests */
    /* A. Happy path: stock hf->load_package returns 0, pins match, refmap has headroom (<75%), direct load completes. */
    CHECK(ScanAssets(argv[1]));
    Reset();
    entitiesReady = 1; packageState = 0;
    Tick((HfMod*)&mod, 0.016f, NULL);
    CHECK(!failed && directPkgMode == 1 && directPinsOk == 1 && directReqCalls == 1);
    CHECK(lastDirectReqPkg == EAGLE_PACKAGE && lastPackage == HF_PACKAGE_LOADING && !armed && !setCalls);
    /* Second tick while part state != 4 stays loading without duplicate directReq calls. */
    testClockMs += 1000;
    Tick((HfMod*)&mod, 0.016f, NULL);
    CHECK(!failed && directReqCalls == 1 && lastPackage == HF_PACKAGE_LOADING && !armed);
    /* Engine marks eagle_base part state=4 & idle=1 -> residency proven -> delivers 8 TIE model switches. */
    Put32Mem(fakePartObj, 0x1Cu, 4u);
    testClockMs += 1000;
    Tick((HfMod*)&mod, 0.016f, NULL);
    CHECK(!failed && directResident == 1 && lastPackage == HF_PACKAGE_RESIDENT && armed && setCalls == DELIVERY_COUNT);

    /* B. All 5 build-25480438 pins (including RefcountedPackageRelease) fail closed with zero crash and zero directReq calls. */
    for (int p = 0; p < 5; p++)
    {
        Reset();
        entitiesReady = 1; packageState = 0; badPinIndex = p;
        Tick((HfMod*)&mod, 0.016f, NULL);
        CHECK(failed && !armed && directPkgMode == -1 && directReqCalls == 0);
        CHECK(strstr(lastStatusLine, "pin mismatch") != NULL);
    }

    /* C. Refmap >= 75% full (12/16 slots occupied without eagle_base) refuses direct request safely. */
    Reset();
    ResetFakePackageMemory(16u, 12u, 0, 0u);
    entitiesReady = 1; packageState = 0;
    Tick((HfMod*)&mod, 0.016f, NULL);
    CHECK(failed && !armed && directReqCalls == 0 && strstr(lastStatusLine, "75%") != NULL);

    /* D. If eagle_base is already in the 12/16 map, acquire our own +1 refcount (0 new hash slots) and complete without double-requesting. */
    Reset();
    ResetFakePackageMemory(16u, 12u, 1, 4u);
    entitiesReady = 1; packageState = 0;
    Tick((HfMod*)&mod, 0.016f, NULL);
    CHECK(!failed && IsArmed() && directResident == 1 && directRefHeld == 1 && directReqCalls == 1 && FakeMapGetRef(EAGLE_PACKAGE) == 2ULL);
    testClockMs += 1000;
    Tick((HfMod*)&mod, 0.016f, NULL);
    CHECK(!failed && IsArmed() && directResident == 1 && directRefHeld == 1 && directReqCalls == 1 && FakeMapGetRef(EAGLE_PACKAGE) == 2ULL);

    /* G. Multi-mission RefcountedPackageSystem lifecycle (P1-4.1):
     *    G1: External Mission-1 holder releases refcount (2 -> 1); our +1 keeps eagle_base resident across StateChange.
     *    G2: Forced unload between Mission 1 and Mission 2 immediately disarms on StateChange, clears directResident,
     *        re-requests +1 refcount on next Tick, and re-arms once resident again.
     *    G3: Silent unload without StateChange is caught by steady-state Tick re-check, disarms, re-requests, and re-arms.
     *    G4: Unload releases our +1 refcount via pinned RefcountedPackageRelease and closes BCrypt handle. */
    {
        Reset();
        ResetFakePackageMemory(16u, 4u, 1, 4u); /* Mission 1 already has eagle_base resident with external refcount 1 */
        entitiesReady = 1; packageState = 0;
        Tick((HfMod*)&mod, 0.016f, NULL);
        CHECK(!failed && IsArmed() && directResident == 1 && directRefHeld == 1 && directReqCalls == 1 && FakeMapGetRef(EAGLE_PACKAGE) == 2ULL);

        /* G1: Mission 1 exits -> external holder drops 2 -> 1, eagle_base remains resident even while unrelated scene packages stream (idle=0). */
        FakeMapReleaseOne(EAGLE_PACKAGE, 1);
        CHECK(FakeMapGetRef(EAGLE_PACKAGE) == 1ULL);
        fakeIdleState = 0;
        HfStateEvent leaveM1 = {{sizeof leaveM1, HF_ON_STATE, 30u}, HF_STATE_MISSION, HF_STATE_SHIP};
        StateChange((HfMod*)&mod, &leaveM1, NULL);
        CHECK(directResident == 1 && directRecheckPending == 1 && IsArmed() && directRefHeld == 1 && directStartMs == 0);
        Tick((HfMod*)&mod, 0.016f, NULL);
        CHECK(!failed && IsArmed() && directResident == 1 && directRecheckPending == 0 && directRefHeld == 1);
        CHECK(directReqCalls == 1 && setCalls == DELIVERY_COUNT && FakeMapGetRef(EAGLE_PACKAGE) == 1ULL);
        fakeIdleState = 1;

        /* G1b: Exact live-QA regression (>95s..270s Mission 1 + non-idle scene transitions TITLE->SHIP->PREPARE->MISSION->SHIP->MISSION 2).
         * Must NEVER spuriously disarm/re-arm while eagle_base stays resident, and must NEVER trip 90s timeout after >95s. */
        {
            HfStateEvent toPrep = {{sizeof toPrep, HF_ON_STATE, 301u}, HF_STATE_SHIP, HF_STATE_PREPARE_MISSION};
            HfStateEvent toM2 = {{sizeof toM2, HF_ON_STATE, 302u}, HF_STATE_PREPARE_MISSION, HF_STATE_MISSION};
            fakeIdleState = 0;
            testClockMs += 5000ull;
            StateChange((HfMod*)&mod, &toPrep, NULL);
            Tick((HfMod*)&mod, 0.016f, NULL);
            CHECK(!failed && IsArmed() && directResident == 1 && directReqCalls == 1 && setCalls == DELIVERY_COUNT);
            testClockMs += 5000ull;
            StateChange((HfMod*)&mod, &toM2, NULL);
            Tick((HfMod*)&mod, 0.016f, NULL);
            CHECK(!failed && IsArmed() && directResident == 1 && directReqCalls == 1 && setCalls == DELIVERY_COUNT);
            /* Advance well past 90s (270s in Mission), then exit to ship while ship packages stream (idle=0). */
            testClockMs += 270000ull;
            StateChange((HfMod*)&mod, &leaveM1, NULL);
            Tick((HfMod*)&mod, 0.016f, NULL);
            CHECK(!failed && IsArmed() && directResident == 1 && directStartMs == 0 && directReqCalls == 1 && setCalls == DELIVERY_COUNT);
            /* Also verify a fresh unload AFTER >95s elapsed gets a fresh 90s timer rather than timing out immediately. */
            testClockMs += 100000ull;
            FakeMapReleaseOne(EAGLE_PACKAGE, 1); /* refcnt 1 -> 0, key removed, partState -> 0 */
            CHECK(FakeMapGetRef(EAGLE_PACKAGE) == 0ULL);
            StateChange((HfMod*)&mod, &toM2, NULL);
            CHECK(!failed && !IsArmed() && !applied && directResident == 0 && directStartMs == testClockMs);
            Tick((HfMod*)&mod, 0.016f, NULL);
            CHECK(!failed && !IsArmed() && directRefHeld == 1 && directReqCalls == 2 && GetLastPackage() == HF_PACKAGE_LOADING);
            testClockMs += 30000ull;
            Tick((HfMod*)&mod, 0.016f, NULL);
            CHECK(!failed && !IsArmed() && directReqCalls == 2 && GetLastPackage() == HF_PACKAGE_LOADING);
            Put32Mem(fakePartObj, 0x1Cu, 4u);
            fakeIdleState = 1;
            testClockMs += 1000ull;
            Tick((HfMod*)&mod, 0.016f, NULL);
            CHECK(!failed && IsArmed() && applied && directResident == 1 && directStartMs == 0 && directReqCalls == 2);
            CHECK(setCalls == 2 * (int)DELIVERY_COUNT);
        }

        /* G2: External teardown forces eagle_base unload before Mission 2 entry -> StateChange disarms, Tick re-acquires & re-arms. */
        FakeMapReleaseOne(EAGLE_PACKAGE, 1); /* refcount 1 -> 0, key removed, partState -> 0 */
        CHECK(FakeMapGetRef(EAGLE_PACKAGE) == 0ULL);
        refuseClear = 0;
        HfStateEvent enterM2 = {{sizeof enterM2, HF_ON_STATE, 31u}, HF_STATE_SHIP, HF_STATE_MISSION};
        StateChange((HfMod*)&mod, &enterM2, NULL);
        CHECK(!IsArmed() && !applied && directResident == 0 && GetLastPackage() == HF_PACKAGE_LOADING);
        Snapshot disarmedSnap[DELIVERY_COUNT];
        CHECK(SnapshotAll(disarmedSnap));
        CHECK(owned[0] && g_ownedDeliveriesMask == 1 && Model(&disarmedSnap[0]) == DeliveryModel(0));
        for (size_t i = 1; i < DELIVERY_COUNT; i++) CHECK(Model(&disarmedSnap[i]) == FLIGHT);

        uint64_t foreignModel = 0x12345678u, expectedModel = DeliveryModel(0);
        memcpy(unitData[0], &foreignModel, 8);
        testClockMs += 1000;
        Tick((HfMod*)&mod, 0.016f, NULL);
        CHECK(owned[0] && !IsArmed() && !memcmp(unitData[0], &foreignModel, 8));
        memcpy(unitData[0], &expectedModel, 8);

        /* Still streaming, clear only the remaining owned row. */
        testClockMs += 1000;
        Tick((HfMod*)&mod, 0.016f, NULL);
        CHECK(!failed && !IsArmed() && directRefHeld == 1 && directReqCalls == 3 && FakeMapGetRef(EAGLE_PACKAGE) == 1ULL);
        CHECK(GetLastPackage() == HF_PACKAGE_LOADING);
        CHECK(!owned[0] && !g_ownedDeliveriesMask && SnapshotAll(disarmedSnap) && Model(&disarmedSnap[0]) == FLIGHT);
        /* Engine completes streaming -> next Tick verifies residency and re-arms cleanly for Mission 2. */
        Put32Mem(fakePartObj, 0x1Cu, 4u);
        testClockMs += 1000;
        Tick((HfMod*)&mod, 0.016f, NULL);
        CHECK(!failed && IsArmed() && applied && directResident == 1 && directStartMs == 0 && directReqCalls == 3 && GetLastPackage() == HF_PACKAGE_RESIDENT);
        Snapshot rearmedSnap[DELIVERY_COUNT];
        CHECK(SnapshotAll(rearmedSnap) && ModelsCorrect(rearmedSnap));

        /* G3: Silent unload on steady-state Tick without StateChange is caught and recovered cleanly. */
        FakeMapReleaseOne(EAGLE_PACKAGE, 1);
        CHECK(FakeMapGetRef(EAGLE_PACKAGE) == 0ULL);
        testClockMs += 1000;
        Tick((HfMod*)&mod, 0.016f, NULL);
        CHECK(!failed && !IsArmed() && directResident == 0 && directRefHeld == 1 && directReqCalls == 4 && FakeMapGetRef(EAGLE_PACKAGE) == 1ULL);
        Put32Mem(fakePartObj, 0x1Cu, 4u);
        testClockMs += 1000;
        Tick((HfMod*)&mod, 0.016f, NULL);
        CHECK(!failed && IsArmed() && directResident == 1 && directStartMs == 0 && directReqCalls == 4);

        /* G4: Unload releases our +1 refcount via pinned RefcountedPackageRelease and closes BCrypt handle. */
        CHECK(sha != NULL);
        CHECK(hellforge_mod_unload(&api, (HfMod*)&mod, HF_UNLOAD_REMOVE) == 0);
        CHECK(directRelCalls == 1 && lastDirectRelPkg == EAGLE_PACKAGE && directRefHeld == 0 && FakeMapGetRef(EAGLE_PACKAGE) == 0ULL);
        CHECK(!IsArmed() && !applied && GetLastPackage() == -1 && sha == NULL);
        /* Re-open sha for subsequent tests in wmain. */
        CHECK(openHash(&sha, BCRYPT_SHA256_ALGORITHM, NULL, 0) >= 0 && sha != NULL);
    }

    /* I. Worker-thread Spawn() safety and atomic armed/lastPackage visibility (P1-4.2):
     *    Spawn() must NEVER call SnapshotAll / hf->component_record / hf->find / hf->read on the worker thread. */
    {
        Reset();
        ResetFakePackageMemory(16u, 4u, 0, 4u);
        entitiesReady = 1; packageState = HF_PACKAGE_RESIDENT;
        Tick((HfMod*)&mod, 0.016f, NULL);
        CHECK(IsArmed() && GetLastPackage() == HF_PACKAGE_RESIDENT);

        int recBefore = recordCalls, findBefore = findCalls, readBefore = readCalls;
        HfSpawnEvent sevArmed = {{sizeof sevArmed, HF_ON_SPAWN, 50u}, 9300u, 860u, deliveries[3].entity, 1u};
        Spawn((HfMod*)&mod, &sevArmed, NULL);
        CHECK(recordCalls == recBefore && findCalls == findBefore && readCalls == readBefore);
        CHECK(strstr(lastLogLine, "definition_verified=1") != NULL && strstr(lastLogLine, "package_state=2") != NULL);
        CHECK(strstr(lastLogLine, "spawn delivery=500kg ") && !strstr(lastLogLine, "slot="));

        /* After disarming and dropping package state, Spawn() logs definition_verified=0 and atomic package_state=1 with 0 SDK reads. */
        SetArmed(0);
        SetLastPackage(HF_PACKAGE_LOADING);
        InterlockedExchange(&verifiedMask, 0);
        recBefore = recordCalls; findBefore = findCalls; readBefore = readCalls;
        HfSpawnEvent sevDisarmed = {{sizeof sevDisarmed, HF_ON_SPAWN, 51u}, 9301u, 861u, deliveries[0].entity, 1u};
        Spawn((HfMod*)&mod, &sevDisarmed, NULL);
        CHECK(recordCalls == recBefore && findCalls == findBefore && readCalls == readBefore);
        CHECK(strstr(lastLogLine, "definition_verified=0") != NULL && strstr(lastLogLine, "package_state=1") != NULL);
    }

    /* E. Direct load 90s timeout fails cleanly without hanging. */
    Reset();
    entitiesReady = 1; packageState = 0;
    Tick((HfMod*)&mod, 0.016f, NULL);
    CHECK(!failed && directRequested == 1 && !directResident);
    testClockMs += TIE_PKG_TIMEOUT_MS + 1000ull;
    Tick((HfMod*)&mod, 0.016f, NULL);
    CHECK(failed && !armed && strstr(lastStatusLine, "timed out") != NULL);

    /* Unload clears all bridge edits. */
    Reset();
    ResetFakePackageMemory(16u, 4u, 0, 4u);
    entitiesReady = 1; packageState = HF_PACKAGE_RESIDENT;
    Tick((HfMod*)&mod, 0.016f, NULL);
    CHECK(armed && !failed);
    {
        HfStateEvent leaveMission = {{sizeof leaveMission, HF_ON_STATE, 11u}, HF_STATE_MISSION, HF_STATE_SHIP};
        StateChange((HfMod*)&mod, &leaveMission, NULL);
        CHECK(hellforge_mod_unload(&api, (HfMod*)&mod, HF_UNLOAD_REMOVE) == 0);
        CHECK(!IsArmed() && !applied && sha == NULL);
        Snapshot cleared[DELIVERY_COUNT];
        CHECK(SnapshotAll(cleared));
        for (size_t i = 0; i < DELIVERY_COUNT; i++) CHECK(Model(&cleared[i]) == FLIGHT);
    }

    printf("%d checks passed\n", checks);
    return 0;
}

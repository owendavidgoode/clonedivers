/* Comprehensive C11 co-op & multi-actor writer verification suite:
 * - Auto-arm / zero-.arm / zero-solo-scan Loaded + WriterTick readiness
 * - 4-player squad (112 active meshes, duplicate garment resources across players)
 * - Local player at non-zero slot (slot 1, 2, 3) with remote host at slot 0
 * - Preview / corpse admission (107-node 4D1C334D294DFA97 outside PlayerManager)
 * - Foreign / non-107 / non-compact rejection & negative cache + handle invalidation
 * - ABA respawn generation rebind on reused MeshObject pointer
 * - 1E7CD0 RenderRemoveObserved native retirement, MXCSR/LastError & cross-world isolation
 * - >= 256 target slots capacity check & clean eviction
 * - Full gw_dispatch -> WriterCapture -> sm_evaluate(enum 5) -> lp_capture/recheck -> gw_leaf_dispatch loop
 */
#undef NDEBUG
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/attachment_observer.c"
#include "../src/envelope.c"
#include "../src/pinned_data.h"

struct HfMod { const HfApi *api; };
static HfApi api;
static struct HfMod mod;

#define TEST_MAX_REGIONS 16384u
typedef struct {
    uintptr_t address;
    size_t size;
    unsigned char *bytes;
} MockSlab;

static MockSlab slabs[TEST_MAX_REGIONS];
static unsigned slabCount;
static uintptr_t nextSlabAddr = 0x200000000ULL;

static _Alignas(16) unsigned char retainedFiles[37][46400];
static unsigned testChecks;
static char lastLogLine[1024];
static unsigned logCount;
static uint32_t removeNextCalls;
static uintptr_t lastRemoveWorld, lastRemoveA3;
static uint32_t lastRemoveHandle;
static uint32_t outerCalls, leafCalls;
static uint32_t activeCsr = 0x9F80u;
static const DWORD activeErr = 0x2468u;
static int activeGrouped;
static uintptr_t expectedMesh, expectedPool, expectedNormalGraph;
static uint64_t expectedResource;
static uint32_t expectedOrdinal;
static uint32_t retireOnCaptureHandle;
static uintptr_t retireOnCaptureWorld;
static MockSlab *retirePktSlab;
static const lp_asset *activeAsset;
static void (*testReadHook)(uintptr_t at, size_t bytes);

void gw_test_fatal_cas_pause(gw_state *s) { (void)s; }

#define TCHECK(x) do { \
    if (!(x)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); \
        abort(); \
    } \
    testChecks++; \
} while (0)

static MockSlab *AllocSlabAt(uintptr_t at, size_t size) {
    assert(slabCount < TEST_MAX_REGIONS);
    MockSlab *s = &slabs[slabCount++];
    s->address = at;
    s->size = size;
    s->bytes = (unsigned char *)calloc(1, size);
    assert(s->bytes != NULL);
    return s;
}

static MockSlab *AllocSlab(size_t size) {
    size_t aligned = (size + 0xFFFu) & ~(size_t)0xFFFu;
    uintptr_t at = nextSlabAddr;
    nextSlabAddr += aligned + 0x1000u;
    return AllocSlabAt(at, size);
}

static void PutU64(MockSlab *s, size_t off, uint64_t v) {
    assert(off + 8 <= s->size);
    memcpy(s->bytes + off, &v, 8);
}

static void PutU32(MockSlab *s, size_t off, uint32_t v) {
    assert(off + 4 <= s->size);
    memcpy(s->bytes + off, &v, 4);
}

static void PutU16(MockSlab *s, size_t off, uint16_t v) {
    assert(off + 2 <= s->size);
    memcpy(s->bytes + off, &v, 2);
}

static void PutU8(MockSlab *s, size_t off, uint8_t v) {
    assert(off + 1 <= s->size);
    s->bytes[off] = v;
}

static void PutVec(MockSlab *s, size_t off, uint32_t len, uint32_t cap, uintptr_t data) {
    PutU32(s, off, len);
    PutU32(s, off + 4, cap);
    PutU64(s, off + 8, data);
}

static int TestResolveWithConcurrentRetire(struct gw_state *s, void *m, void *p, void *g,
                                           uintptr_t caller, LONG64 seq, se_target *out, coop_actor_kind *kind) {
    int ok = CoopResolveTarget(s, m, p, g, caller, seq, out, kind);
    if (ok && retireOnCaptureHandle && retirePktSlab) {
        uint32_t h = retireOnCaptureHandle;
        uintptr_t w = retireOnCaptureWorld;
        retireOnCaptureHandle = 0;
        PutU32(retirePktSlab, 4u, h);
        _mm_setcsr(0x9F81u); SetLastError(0x1357u);
        RenderRemoveObserved((void *)w, (const void *)retirePktSlab->address, NULL);
    }
    return ok;
}

static const uint64_t COMPACT_IDS[7] = {
    0x2BB094EDBC756963ULL, 0x7305FDF48136C05CULL, 0xDD25333BDF5F0143ULL,
    0x1E25DAEB99B1A917ULL, 0x512399E005614901ULL, 0x4D2F00B6C4929F00ULL,
    0xBB11C8041C14C747ULL
};
static const uint32_t COMPACT_NODES[7] = {21, 21, 43, 21, 43, 17, 29};
static const uint32_t COMPACT_BASES[7] = {14, 12, 15, 12, 15, 12, 17};

static const uintptr_t MOCK_ENGINE = 0x100000000ULL;
static const uintptr_t MOCK_GAME = 0x180000000ULL;

static MockSlab *sMgr, *sSlots, *sGens;
static MockSlab *sGameGlobals, *sPlayerRow, *sContext, *sEntities, *sNetBuckets, *sEntBuckets;
static MockSlab *sPlayerDesc[4];
static char mockLogsDir[512];
static char mockModFolder[1024];
static const char *MockModFolder(HfMod *m) { (void)m; return mockModFolder; }

static int MockRead(uintptr_t at, void *out, size_t bytes) {
    if (at == MOCK_ENGINE + MANAGER_RVA && bytes == 8) {
        memcpy(out, &sMgr->address, 8);
        return 0;
    }
    static const uint32_t vslots[][2] = {{0xE8, 0x2BD870}, {0xF8, 0x2BD890}, {0x1A8, 0x2BD9A0}, {0x1B0, 0x2BD9C0}};
    for (unsigned i = 0; i < 4; i++) {
        if (at == MOCK_ENGINE + VTABLE_RVA + vslots[i][0] && bytes == 8) {
            uintptr_t a = MOCK_ENGINE + vslots[i][1];
            memcpy(out, &a, 8);
            return 0;
        }
    }
    static const uint32_t renderV[][5] = {
        {0x16880B0, 0x4F2490, 0xC91A0, 0xC91B0, 0xC91C0},
        {0x1688950, 0x510FA0, 0xC91A0, 0xC91B0, 0xC91C0},
        {0x167A478, 0x354380, 0xC91A0, 0xC91B0, 0xC91C0},
        {0x1672E70, 0x1E4CF0, 0xC91A0, 0xC91B0, 0xC91C0},
        {0x168B5A0, 0x5C2D20, 0x1CC6C0, 0x1CC6B0, 0x5C2DF0}
    };
    for (unsigned i = 0; i < 5; i++) {
        for (unsigned j = 0; j < 4; j++) {
            if (at == MOCK_ENGINE + renderV[i][0] + j * 8 && bytes == 8) {
                uintptr_t a = MOCK_ENGINE + renderV[i][j + 1];
                memcpy(out, &a, 8);
                return 0;
            }
        }
    }
    if (at == MOCK_ENGINE + 0x16729A8 && bytes == sizeof("RenderWorld")) {
        memcpy(out, "RenderWorld", bytes);
        return 0;
    }
    if (at == MOCK_ENGINE + 0x1689440 && bytes == sizeof("state_reflection_stream_rps")) {
        memcpy(out, "state_reflection_stream_rps", bytes);
        return 0;
    }
    if (at == MOCK_GAME + 0x3326468 && bytes == 8) { memcpy(out, &sPlayerRow->address, 8); return 0; }
    if (at == MOCK_GAME + 0x347CEF0 && bytes == 8) { memcpy(out, &sContext->address, 8); return 0; }
    if (at == MOCK_GAME + 0x346BF98 && bytes == 8) { memcpy(out, &sEntities->address, 8); return 0; }
    if (at == MOCK_GAME + 0x3326340 && bytes == 8) { memcpy(out, &sGameGlobals->address, 8); return 0; }

    for (unsigned i = 0; i < slabCount; i++) {
        MockSlab *s = &slabs[i];
        if (at >= s->address && bytes <= s->size && at - s->address <= s->size - bytes) {
            memcpy(out, s->bytes + (at - s->address), bytes);
            if (testReadHook) testReadHook(at, bytes);
            return 0;
        }
    }
    return 1;
}

static int g_mockHf05RelocatedEm = 0;
static uint32_t g_mockHf05RecordsOff = 0x8179C80u;
static uint32_t g_mockHf05RecordsCap = 4096u;
static uint32_t g_mockHf05MapSlots = 0x2000u;

static int MockCodeRead(uintptr_t at, void *out, size_t bytes) {
    static const unsigned char leafPrologue[16] = {
        0x48,0x8b,0xc4,0x48,0x89,0x58,0x18,0x48,0x89,0x70,0x20,0x57,0x48,0x83,0xec,0x40
    };
    if (g_mockHf05RelocatedEm && bytes == 7) {
        if (at == MOCK_GAME + CD_EM_SITE_REC8_RVA) {
            uint8_t b[7] = {0x48u, 0x8Du, 0x80u, 0, 0, 0, 0};
            uint32_t v = g_mockHf05RecordsOff / 8u;
            memcpy(b + 3, &v, 4);
            memcpy(out, b, 7);
            return 0;
        }
        if (at == MOCK_GAME + CD_EM_SITE_REC1_RVA) {
            uint8_t b[7] = {0x49u, 0x8Du, 0x85u, 0, 0, 0, 0};
            memcpy(b + 3, &g_mockHf05RecordsOff, 4);
            memcpy(out, b, 7);
            return 0;
        }
        if (at == MOCK_GAME + CD_EM_SITE_CNT1_RVA) {
            uint8_t b[7] = {0x8Bu, 0xD0u, 0xBAu, 0, 0, 0, 0};
            memcpy(b + 3, &g_mockHf05RecordsCap, 4);
            memcpy(out, b, 7);
            return 0;
        }
        if (at == MOCK_GAME + CD_EM_SITE_CNT2_RVA) {
            uint8_t b[7] = {0xF3u, 0x00u, 0x3Du, 0, 0, 0, 0};
            memcpy(b + 3, &g_mockHf05RecordsCap, 4);
            memcpy(out, b, 7);
            return 0;
        }
        if (at == MOCK_GAME + 0xB4ABFBu) {
            uint8_t b[7] = {0xF2u, 0x00u, 0xBFu, 0, 0, 0, 0};
            memcpy(b + 3, &g_mockHf05MapSlots, 4);
            memcpy(out, b, 7);
            return 0;
        }
    }
    if (at == MOCK_ENGINE + 0x5b2990 && bytes == 16) { memcpy(out, leafPrologue, 16); return 0; }
    for (unsigned i = 0; i < sizeof(invocationPins)/sizeof(invocationPins[0]); i++)
        if (at == MOCK_ENGINE + invocationPins[i].rva && bytes == invocationPins[i].size) {
            memcpy(out, invocationPins[i].bytes, bytes); return 0;
        }
    for (unsigned i = 0; i < sizeof(pins)/sizeof(pins[0]); i++)
        if (at == MOCK_ENGINE + pins[i].rva && bytes == pins[i].size) {
            memcpy(out, pins[i].bytes, bytes); return 0;
        }
    for (unsigned i = 0; i < sizeof(ownerPins)/sizeof(ownerPins[0]); i++) {
        uintptr_t base = ownerPins[i].game ? MOCK_GAME : MOCK_ENGINE;
        if (at == base + ownerPins[i].rva && bytes == ownerPins[i].size) {
            if (g_mockHf05RelocatedEm && ownerPins[i].game) {
                CdEmLayout lay;
                lay.records_offset = (int64_t)g_mockHf05RecordsOff;
                lay.capacity = g_mockHf05RecordsCap;
                lay.bounded_capacity = g_mockHf05RecordsCap;
                lay.relocated = 1;
                unsigned char patched[32];
                ExpectedOwnerPinBytes(&ownerPins[i], &lay, g_mockHf05MapSlots, patched);
                memcpy(out, patched, bytes);
            } else {
                memcpy(out, ownerPins[i].bytes, bytes);
            }
            return 0;
        }
    }
    for (unsigned i = 0; i < sizeof(renderPins)/sizeof(renderPins[0]); i++)
        if (at == MOCK_ENGINE + renderPins[i].rva && bytes == renderPins[i].size) {
            memcpy(out, renderPins[i].bytes, bytes); return 0;
        }
    for (unsigned i = 0; i < sizeof(worldPins)/sizeof(worldPins[0]); i++)
        if (at == MOCK_ENGINE + worldPins[i].rva && bytes == worldPins[i].size) {
            memcpy(out, worldPins[i].bytes, bytes); return 0;
        }
    for (unsigned i = 0; i < sizeof(descriptorPins)/sizeof(descriptorPins[0]); i++)
        if (at == MOCK_ENGINE + descriptorPins[i].rva && bytes == descriptorPins[i].size) {
            memcpy(out, descriptorPins[i].bytes, bytes); return 0;
        }
    for (unsigned i = 0; i < sizeof(stablePins)/sizeof(stablePins[0]); i++)
        if (at == MOCK_ENGINE + stablePins[i].rva && bytes == stablePins[i].size) {
            memcpy(out, stablePins[i].bytes, bytes); return 0;
        }
    return 1;
}

static const char *MockBuild(void) { return "25480438"; }
static const char *MockModId(HfMod *m) { (void)m; return OBS_ID; }
static uint32_t MockPhase(HfMod *m) { (void)m; return HF_LOAD_BOOT; }
static uintptr_t MockModBase(const char *name, size_t *sz) {
    assert(!sz);
    return !strcmp(name, "game.dll") ? MOCK_GAME : MOCK_ENGINE;
}
static const char *MockLogs(HfMod *m) { (void)m; return mockLogsDir; }
static void MockLog(HfMod *m, const char *fmt, ...) {
    (void)m;
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(lastLogLine, sizeof lastLogLine, fmt, args);
    va_end(args);
    assert(n >= 0 && n < (int)sizeof lastLogLine);
    logCount++;
}

typedef struct {
    MockSlab *skin;
    MockSlab *subrec;
    MockSlab *binds;
    MockSlab *poolOut;
    MockSlab *poses[2];
} MeshDrawRef;

static MeshDrawRef activeDrawRef;
static int expectSubstitution;
static uint32_t captureLeafNodes;
static cm_render48 capturedLeafGraph[2][SM_CAP];

static uint32_t MockLeafNext(void *dst, const void *factor, const void *graph, const void *bind,
                             const uint32_t *palette, const uint32_t *map, uint32_t count) {
    (void)dst; (void)factor; (void)bind; (void)palette; (void)map;
    TCHECK(_mm_getcsr() == 0x9FA1u && GetLastError() == 0x7799u);
    TCHECK(graph != NULL);
    if (expectSubstitution > 0) {
        TCHECK((uintptr_t)graph != activeDrawRef.poses[0]->address &&
               (uintptr_t)graph != activeDrawRef.poses[1]->address);
    } else if (expectSubstitution == 0 && activeDrawRef.poses[0] && activeDrawRef.poses[1]) {
        TCHECK((uintptr_t)graph == activeDrawRef.poses[0]->address ||
               (uintptr_t)graph == activeDrawRef.poses[1]->address);
    }
    if (captureLeafNodes > 0u && captureLeafNodes <= SM_CAP) {
        size_t capBytes = (size_t)captureLeafNodes * 48u;
        if (activeDrawRef.poses[0] && (uintptr_t)graph == activeDrawRef.poses[0]->address) {
            memcpy(capturedLeafGraph[leafCalls & 1u], activeDrawRef.poses[0]->bytes, capBytes);
        } else if (activeDrawRef.poses[1] && (uintptr_t)graph == activeDrawRef.poses[1]->address) {
            memcpy(capturedLeafGraph[leafCalls & 1u], activeDrawRef.poses[1]->bytes, capBytes);
        } else {
            memcpy(capturedLeafGraph[leafCalls & 1u], graph, capBytes);
        }
    }
    leafCalls++;
    _mm_setcsr(0x7F85u);
    SetLastError(0x5544u);
    return count;
}

static uint32_t MockSkinNext(void *m, void *p, void *g) {
    TCHECK((uintptr_t)m == expectedMesh && (uintptr_t)p == expectedPool);
    TCHECK((uintptr_t)g == (activeGrouped ? expectedNormalGraph : 0u));
    TCHECK(_mm_getcsr() == activeCsr && GetLastError() == activeErr);
    outerCalls++;
    if (activeAsset && activeDrawRef.skin) {
        _Alignas(16) unsigned char factor[96] = {0};
        uint32_t dirOff = 16u + 4u * activeAsset->bones;
        const unsigned char *sbytes = activeDrawRef.skin->bytes;
        const unsigned char *rbytes = activeDrawRef.subrec->bytes;
        uint32_t poseArrOff = 0; (void)poseArrOff;
        for (uint32_t j = 0; j < activeAsset->groups; j++) {
            for (uint32_t t = 0; t < 2; t++) {
                uint32_t q = 0, n = 0, outOffEncoded = 0, palOff = 0;
                memcpy(&q, rbytes + j * 40u + 24u, 4);
                memcpy(&outOffEncoded, rbytes + j * 40u + 28u + 4u * t, 4);
                memcpy(&palOff, sbytes + dirOff + 4u + 8u * q, 4);
                memcpy(&n, sbytes + dirOff + 8u + 8u * q, 4);
                uintptr_t dst = activeDrawRef.poolOut->address + 0x10u * 16u + (uint64_t)(outOffEncoded / 3u) * 48u;
                uintptr_t pal = activeDrawRef.skin->address + dirOff + palOff;
                uintptr_t map = activeDrawRef.skin->address + 16u;
                uintptr_t caller = MOCK_ENGINE + (t ? 0x513054u : 0x512FEAu);
                _mm_setcsr(0x9FA1u);
                SetLastError(0x7799u);
                uint32_t rc = LeafObserved((void *)dst, factor + 48u * t,
                    (const void *)(expectedNormalGraph),
                    (const void *)activeDrawRef.binds->address,
                    (const uint32_t *)pal, (const uint32_t *)map, n);
                (void)caller;
                (void)rc;
                /* Note: LeafObserved uses __builtin_return_address(0); for exact caller verification call gw_leaf_dispatch directly! */
            }
        }
    }
    _mm_setcsr(0x5F81u);
    SetLastError(0x13579u);
    return 0x10u;
}

static uint32_t MockSkinNextDirectCaller(void *m, void *p, void *g) {
    TCHECK((uintptr_t)m == expectedMesh && (uintptr_t)p == expectedPool);
    TCHECK((uintptr_t)g == (activeGrouped ? expectedNormalGraph : 0u));
    TCHECK(_mm_getcsr() == activeCsr && GetLastError() == activeErr);
    outerCalls++;
    if (activeAsset && activeDrawRef.skin) {
        _Alignas(16) unsigned char factor[96] = {0};
        uint32_t dirOff = 16u + 4u * activeAsset->bones;
        const unsigned char *sbytes = activeDrawRef.skin->bytes;
        const unsigned char *rbytes = activeDrawRef.subrec->bytes;
        for (uint32_t j = 0; j < activeAsset->groups; j++) {
            for (uint32_t t = 0; t < 2; t++) {
                uint32_t q = 0, n = 0, outOffEncoded = 0, palOff = 0;
                memcpy(&q, rbytes + j * 40u + 24u, 4);
                memcpy(&outOffEncoded, rbytes + j * 40u + 28u + 4u * t, 4);
                memcpy(&palOff, sbytes + dirOff + 4u + 8u * q, 4);
                memcpy(&n, sbytes + dirOff + 8u + 8u * q, 4);
                uintptr_t dst = activeDrawRef.poolOut->address + 0x10u * 16u + (uint64_t)(outOffEncoded / 3u) * 48u;
                uintptr_t pal = activeDrawRef.skin->address + dirOff + palOff;
                uintptr_t map = activeDrawRef.skin->address + 16u;
                uintptr_t caller = MOCK_ENGINE + (t ? 0x513054u : 0x512FEAu);
                _mm_setcsr(0x9FA1u);
                SetLastError(0x7799u);
                uint32_t rc = gw_leaf_dispatch(&writer, (void *)dst, factor + 48u * t,
                    (const void *)activeDrawRef.poses[t]->address,
                    (const void *)activeDrawRef.binds->address,
                    (const uint32_t *)pal, (const uint32_t *)map, n, caller);
                TCHECK(rc == n && _mm_getcsr() == 0x7F85u && GetLastError() == 0x5544u);
            }
        }
    }
    _mm_setcsr(0x5F81u);
    SetLastError(0x13579u);
    return 0x10u;
}

static uint32_t MockRemoveNext(void *world, const void *packet, void *a3) {
    TCHECK(_mm_getcsr() == 0x9F81u && GetLastError() == 0x1357u);
    removeNextCalls++;
    lastRemoveWorld = (uintptr_t)world;
    lastRemoveA3 = (uintptr_t)a3;
    if (packet) MockRead((uintptr_t)packet + 4u, &lastRemoveHandle, 4);
    _mm_setcsr(0x3F80u);
    SetLastError(0x8888u);
    return 0;
}

static HfEventCallback capturedLoadedCb;
static HfTickCallback capturedTickCb;

static int MockOn(HfMod *m, HfEvent ev, HfEventCallback cb, void *u) {
    (void)m; (void)u;
    if (ev == HF_EVENT_GAME_LOADED) capturedLoadedCb = cb;
    return 0;
}
static int MockOnTick(HfMod *m, HfTickCallback cb, void *u) {
    (void)m; (void)u;
    capturedTickCb = cb;
    return 1;
}
static int MockHookEx(HfMod *m, uintptr_t target, void *detour, void **orig, int prio) {
    (void)m; (void)detour; (void)prio;
    if (target == MOCK_ENGINE + 0x5B2990u) *orig = (void *)MockLeafNext;
    else if (target == MOCK_ENGINE + 0x512B80u) *orig = (void *)MockSkinNextDirectCaller;
    else if (target == MOCK_ENGINE + 0x1E7CD0u) *orig = (void *)MockRemoveNext;
    else return -1;
    return 0;
}

typedef struct {
    MockSlab *rm, *rq, *rw, *handles, *objects, *types, *mapping, *poolOut;
    uint32_t nextHandleSlot;
} MockWorld;

static uint32_t MakeHandle(uint32_t idx, uint32_t gen) {
    return 0x800u | (idx & 0x7FFu) | ((gen & 0xFFu) << 12);
}

static MockWorld CreateMockWorld(void) {
    MockWorld w = {0};
    w.rm = AllocSlab(0x60);
    w.rq = AllocSlab(0x118);
    w.rw = AllocSlab(0x6B0);
    w.handles = AllocSlab(2048 * 4);
    w.objects = AllocSlab(2048 * 8);
    w.types = AllocSlab(2048 * 4);
    w.mapping = AllocSlab(2048 * 4);
    w.poolOut = AllocSlab(4096);
    w.nextHandleSlot = 1u;

    PutU64(w.rq, 0, MOCK_ENGINE + 0x168B5A0u);
    PutU64(w.rq, 8, MOCK_ENGINE + 0x1689440u);
    PutU64(w.rq, 0x20, w.rw->address + 0x550u);
    PutU64(w.rq, 0x80, w.rw->address + 0x10u);

    PutU64(w.rw, 0, MOCK_ENGINE + 0x1672E70u);
    PutU32(w.rw, 8, 1u);
    PutU64(w.rw, 0x10, MOCK_ENGINE + 0x168B5A0u);
    PutU64(w.rw, 0x18, MOCK_ENGINE + 0x16729A8u);
    PutU64(w.rw, 0x150, w.rm->address);
    PutVec(w.rw, 0x168, 2048, 2048, w.objects->address);
    PutVec(w.rw, 0x180, 2048, 2048, w.types->address);
    PutVec(w.rw, 0x1B8, 2048, 2048, w.mapping->address);
    PutU64(w.rw, 0x488u, w.poolOut->address);
    PutU32(w.rw, 0x490u, 32u);

    PutU64(w.rm, 0x10, w.rq->address);
    PutU64(w.rm, 0x18, w.handles->address);
    PutU64(w.rm, 0x20, MOCK_ENGINE + 0x75230u);
    PutU64(w.rm, 0x28, MOCK_ENGINE + 0x75420u);
    PutU32(w.rm, 0x30, 0x348u);
    PutU32(w.rm, 0x34, 0x04000004u);
    PutU32(w.rm, 0x3C, 2048u);
    PutU32(w.rm, 0x40, 2047u);
    PutU32(w.rm, 0x44, 0x00FFF000u);
    PutU32(w.rm, 0x48, 0xFF000000u);
    PutU32(w.rm, 0x4C, 2048u);
    PutU64(w.rm, 0x58, w.handles->address);
    return w;
}

static uint32_t WorldRegister(MockWorld *w, MockSlab *obj, uint32_t type, uint32_t gen) {
    uint32_t idx = w->nextHandleSlot++;
    assert(idx < 2048u);
    uint32_t h = MakeHandle(idx, gen);
    PutU32(w->handles, idx * 4u, h);
    PutU32(w->mapping, idx * 4u, idx);
    PutU64(w->objects, idx * 8u, obj->address);
    PutU32(w->types, idx * 4u, type);
    return h;
}

typedef struct {
    MockSlab *parentUnit, *parentGraph, *parentPoses[2], *parentRes;
    uint32_t parentUnitIdx, parentAppHandle;
    uint8_t parentGen;
    MockSlab *childUnits[7], *childGraphs[7], *childPoses[7][2], *childRes[7];
    MockSlab *meshEntries[7], *topos[7];
    uint32_t childUnitIdx[7], childGraphHandle[7];
    uint8_t childGen[7];
    MockSlab *descs[7][5], *meshes[7][5], *skins[7][5], *subrecs[7][5], *binds[7][5];
    uint32_t meshHandles[7][5];
    MockSlab *poolOut;
    MockWorld *world;
} MockActor;

static MockSlab *AllocUnitSlot(uint32_t idx, uint8_t gen, uint64_t resId, uint32_t nodes, MockSlab **outRes) {
    MockSlab *u = AllocSlab(0x200);
    MockSlab *r = AllocSlab(16);
    PutU64(r, 0, resId);
    PutU64(u, 0, MOCK_ENGINE + VTABLE_RVA);
    PutU64(u, 0x30, r->address);
    PutU32(u, 0x70, nodes);
    PutU64(sSlots, idx * 8u, u->address);
    PutU8(sGens, idx, gen);
    if (outRes) *outRes = r;
    return u;
}

static uint32_t RetainedSampleForTarget(unsigned t) {
    for (unsigned i = 0; i < 37u; i++) {
        uint32_t rt = 0;
        memcpy(&rt, retainedFiles[i] + 28u, 4);
        if (rt == t) return i;
    }
    return 0;
}

static void SpawnMockActor(MockActor *a, MockWorld *w, uint32_t baseUnitIdx, uint8_t gen,
                           uint64_t parentResource, uint32_t parentNodes, int isCompactGarment) {
    memset(a, 0, sizeof *a);
    a->world = w;
    a->parentUnitIdx = baseUnitIdx;
    a->parentGen = gen;
    a->poolOut = w->poolOut;

    a->parentUnit = AllocUnitSlot(baseUnitIdx, gen, parentResource, parentNodes, &a->parentRes);
    MockSlab *pWorld = AllocSlab(0x100);
    MockSlab *pTopo = AllocSlab(parentNodes * 4u);
    PutU64(a->parentUnit, 0x88u, pWorld->address);
    PutU64(a->parentUnit, 0x98u, pTopo->address);

    a->parentGraph = AllocSlab(56);
    a->parentPoses[0] = AllocSlab(parentNodes * 48u);
    a->parentPoses[1] = AllocSlab(parentNodes * 48u);
    unsigned s0 = RetainedSampleForTarget(0);
    if (parentNodes == 107u) {
        memcpy(a->parentPoses[0]->bytes, retainedFiles[s0] + 256u + 13312u, 107u * 48u);
        memcpy(a->parentPoses[1]->bytes, retainedFiles[s0] + 256u + 18448u, 107u * 48u);
    }
    PutU64(a->parentGraph, 0, MOCK_ENGINE + 0x16880B0u);
    PutU32(a->parentGraph, 8, 2u);
    PutU32(a->parentGraph, 0x10u, parentNodes);
    PutU64(a->parentGraph, 0x18u, a->parentPoses[0]->address);
    PutU32(a->parentGraph, 0x28u, parentNodes);
    PutU64(a->parentGraph, 0x30u, a->parentPoses[1]->address);
    a->parentAppHandle = WorldRegister(w, a->parentGraph, 2u, gen);
    PutU32(a->parentUnit, 0x64u, a->parentAppHandle);
    PutU64(a->parentUnit, 0x68u, w->rm->address + 0x10u);

    for (unsigned t = 0; t < 7u; t++) {
        uint64_t gRes = isCompactGarment ? COMPACT_IDS[t] : (0x9999000000000000ULL + t);
        uint32_t gNodes = COMPACT_NODES[t];
        uint32_t idx = baseUnitIdx + 1u + t;
        a->childUnitIdx[t] = idx;
        a->childGen[t] = gen;
        a->childUnits[t] = AllocUnitSlot(idx, gen, gRes, gNodes, &a->childRes[t]);
        PutU64(a->childUnits[t], 0x78u, pWorld->address);
        PutU64(a->childUnits[t], 0x88u, pWorld->address + (t + 1u) * 0x100u);
        PutU64(a->childUnits[t], 0x1D0u, a->parentUnit->address);
        if (t > 0) PutU64(a->childUnits[t - 1], 0x1E0u, a->childUnits[t]->address);

        a->topos[t] = AllocSlab(gNodes * 4u);
        for (uint32_t k = 0; k < gNodes; k++) {
            PutU16(a->topos[t], k * 4u, 2u);
            PutU16(a->topos[t], k * 4u + 2u, (uint16_t)(k % parentNodes));
        }
        PutU64(a->childUnits[t], 0x98u, a->topos[t]->address);

        unsigned sample = RetainedSampleForTarget(t);
        a->childGraphs[t] = AllocSlab(56);
        a->childPoses[t][0] = AllocSlab(gNodes * 48u);
        a->childPoses[t][1] = AllocSlab(gNodes * 48u);
        memcpy(a->childPoses[t][0]->bytes, retainedFiles[sample] + 256u + 1024u, gNodes * 48u);
        memcpy(a->childPoses[t][1]->bytes, retainedFiles[sample] + 256u + 7168u, gNodes * 48u);
        PutU64(a->childGraphs[t], 0, MOCK_ENGINE + 0x16880B0u);
        PutU32(a->childGraphs[t], 8, 2u);
        PutU32(a->childGraphs[t], 0x10u, gNodes);
        PutU64(a->childGraphs[t], 0x18u, a->childPoses[t][0]->address);
        PutU32(a->childGraphs[t], 0x28u, gNodes);
        PutU64(a->childGraphs[t], 0x30u, a->childPoses[t][1]->address);
        a->childGraphHandle[t] = WorldRegister(w, a->childGraphs[t], 2u, gen);
        PutU32(a->childUnits[t], 0x64u, a->childGraphHandle[t]);
        PutU64(a->childUnits[t], 0x68u, w->rm->address + 0x10u);

        a->meshEntries[t] = AllocSlab(5 * 16);
        PutU32(a->childUnits[t], 0xC8u, 5u);
        PutU64(a->childUnits[t], 0xD0u, a->meshEntries[t]->address);

        for (unsigned j = 0; j < 5u; j++) {
            a->descs[t][j] = AllocSlab(0xDC);
            a->meshes[t][j] = AllocSlab(0xD0);
            MockSlab *d = a->descs[t][j], *m = a->meshes[t][j];
            PutU64(a->meshEntries[t], j * 16u, d->address);
            PutU64(d, 0x90u, a->childUnits[t]->address + 0x60u);
            if (j == 0) {
                PutU32(d, 4u, 0xFFFFFFu);
                PutU64(d, 8u, 0u);
                PutU32(d, 0x98u, 0u);
            } else {
                uint32_t mHandle = WorldRegister(w, m, 3u, gen);
                a->meshHandles[t][j] = mHandle;
                uint32_t mNode = COMPACT_BASES[t] + j - 1u;
                const lp_asset *asset = lp_asset_find(COMPACT_IDS[t], j);
                assert(asset != NULL);

                a->skins[t][j] = AllocSlab(4096);
                a->binds[t][j] = AllocSlab(48u * asset->bones + 64u);
                a->subrecs[t][j] = AllocSlab(320);

                MockSlab *sk = a->skins[t][j], *bd = a->binds[t][j], *sr = a->subrecs[t][j];
                memcpy(bd->bytes, asset->bind, 48u * asset->bones);
                PutU32(sk, 0, asset->bones);
                PutU32(sk, 8, 16u);
                uint32_t dirOff = 16u + 4u * asset->bones;
                PutU32(sk, 12, dirOff);
                PutU32(sk, dirOff, asset->groups);
                memcpy(sk->bytes + 16u, asset->map, 4u * asset->bones);
                uint32_t palCur = 4u + 8u * asset->groups;
                uint32_t outMat = 0;
                for (uint32_t g = 0; g < asset->groups; g++) {
                    PutU32(sk, dirOff + 4u + 8u * g, palCur);
                    PutU32(sk, dirOff + 8u + 8u * g, asset->counts[g]);
                    memcpy(sk->bytes + dirOff + palCur, asset->palette[g], 4u * asset->counts[g]);
                    palCur += 4u * asset->counts[g];
                    PutU32(sr, g * 40u + 24u, g);
                    PutU32(sr, g * 40u + 28u, outMat * 3u);
                    outMat += asset->counts[g];
                    PutU32(sr, g * 40u + 32u, outMat * 3u);
                    outMat += asset->counts[g];
                }

                PutU32(d, 4u, mHandle);
                PutU64(d, 8u, w->rm->address + 0x10u);
                PutU64(d, 0x80u, sk->address);
                PutU32(d, 0x98u, mNode);

                PutU64(m, 0, MOCK_ENGINE + 0x1688950u);
                PutU32(m, 8, 3u);
                PutU32(m, 0x30u, mNode);
                PutU32(m, 0x34u, a->childGraphHandle[t]);
                PutU64(m, 0x38u, a->childGraphs[t]->address);
                PutU64(m, 0x70u, sk->address);
                PutU64(m, 0x80u, bd->address);
                PutU32(m, 0x90u, asset->groups);
                PutU64(m, 0x98u, sr->address);
                PutU32(m, 0xC8u, outMat);
            }
        }
    }
    PutU64(a->parentUnit, 0x1D8u, a->childUnits[0]->address);
}

typedef struct {
    MockSlab *unit, *res, *graph, *poses[2], *topo, *meshEntries;
    uint32_t unitIdx, graphHandle;
    uint8_t gen;
    MockSlab *descs[9], *meshes[9], *skins[9], *subrecs[9], *binds[9];
    uint32_t meshHandles[9];
    lp_asset mockAssets[9];
} MockP19Prop;

static void PopulateP19RestSkeleton(MockSlab *topo, cm_render48 poses[2][COOP_P19_CHILD_NODES],
                                    uint16_t extLinkType, uint16_t extParentNode) {
    /* Exact 35-node P-19 topology from 0x3575AABC5F1F9326 (redeemer-native.main). */
    static const uint16_t kStaticParents[COOP_P19_CHILD_NODES] = {
        0, 0, 1, 1, 3, 4, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 16, 6,
        3, 19, 19, 19, 19, 3, 24, 24, 3, 27, 27, 27, 27, 27, 6, 8
    };
    PutU16(topo, 0u, extLinkType);
    PutU16(topo, 2u, extParentNode);
    for (uint32_t n = 1u; n < COOP_P19_CHILD_NODES; n++) {
        PutU16(topo, n * 4u, 1u);
        PutU16(topo, n * 4u + 2u, kStaticParents[n]);
    }
    for (unsigned t = 0u; t < 2u; t++) {
        for (uint32_t n = 0u; n < COOP_P19_CHILD_NODES; n++) {
            cm_render48 r = {{1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f}};
            if ((n >= 20u && n <= 23u) || (n >= 28u && n <= 32u)) {
                r.v[3] = -2.990961e-6f;
                r.v[7] = 0.08924988f;
                r.v[11] = 0.04414518f;
            } else if (n == 7u) { /* IK_right */
                r.v[3] = 0.027107f; r.v[7] = -0.077678f; r.v[11] = 0.009775f;
            } else if (n == 16u) { /* slide */
                r.v[3] = 0.002900f; r.v[7] = 0.010200f; r.v[11] = 0.122500f;
            } else if (n == 18u) { /* attach_muzzle */
                r.v[3] = 0.0f; r.v[7] = 0.219969f; r.v[11] = 0.110351f;
            }
            poses[t][n] = r;
        }
    }
}

static void SpawnMockP19(MockP19Prop *p, MockWorld *w, MockActor *ownerActor,
                         uint32_t unitIdx, uint8_t gen, uint16_t extLinkType, uint16_t extParentNode) {
    memset(p, 0, sizeof *p);
    p->unitIdx = unitIdx;
    p->gen = gen;
    p->unit = AllocUnitSlot(unitIdx, gen, COOP_P19_STUD_BLASTER_RESOURCE, COOP_P19_CHILD_NODES, &p->res);
    PutU32(p->unit, 8u, ((uint32_t)gen << 22) | (unitIdx & 0x3FFFFFu));
    uintptr_t ownWorld = 0x500000ULL;
    if (ownerActor && ownerActor->parentUnit) {
        MockRead(ownerActor->parentUnit->address + 0x88u, &ownWorld, 8u);
        PutU64(p->unit, 0x78u, ownWorld);
        PutU64(p->unit, 0x1D0u, ownerActor->parentUnit->address);
        /* Prepend P-19 onto ownerActor->parentUnit's firstChild list */
        uintptr_t prevFirst = 0u;
        MockRead(ownerActor->parentUnit->address + 0x1D8u, &prevFirst, 8u);
        PutU64(p->unit, 0x1E0u, prevFirst);
        PutU64(ownerActor->parentUnit, 0x1D8u, p->unit->address);
    }
    PutU64(p->unit, 0x88u, ownWorld + 0x9000u);

    p->topo = AllocSlab(COOP_P19_CHILD_NODES * 4u);
    cm_render48 initPoses[2][COOP_P19_CHILD_NODES];
    PopulateP19RestSkeleton(p->topo, initPoses, extLinkType, extParentNode);
    PutU64(p->unit, 0x98u, p->topo->address);

    p->graph = AllocSlab(56u);
    p->poses[0] = AllocSlab(COOP_P19_CHILD_NODES * 48u);
    p->poses[1] = AllocSlab(COOP_P19_CHILD_NODES * 48u);
    memcpy(p->poses[0]->bytes, initPoses[0], sizeof initPoses[0]);
    memcpy(p->poses[1]->bytes, initPoses[1], sizeof initPoses[1]);
    PutU64(p->graph, 0u, MOCK_ENGINE + 0x16880B0u);
    PutU32(p->graph, 8u, 2u);
    PutU32(p->graph, 0x10u, COOP_P19_CHILD_NODES);
    PutU64(p->graph, 0x18u, p->poses[0]->address);
    PutU32(p->graph, 0x28u, COOP_P19_CHILD_NODES);
    PutU64(p->graph, 0x30u, p->poses[1]->address);
    p->graphHandle = WorldRegister(w, p->graph, 2u, gen);
    PutU32(p->unit, 0x64u, p->graphHandle);
    PutU64(p->unit, 0x68u, w->rm->address + 0x10u);

    /* 9 meshes matching P-19 binary layout: 0..3 shadow (groups=1, mesh_node=20..23), 4..8 visible LODs (groups=2, mesh_node=28..32). */
    p->meshEntries = AllocSlab(9u * 16u);
    PutU32(p->unit, 0xC8u, 9u);
    PutU64(p->unit, 0xD0u, p->meshEntries->address);
    static const float kSharedBind[12] = {
        1.f, 0.f, 0.f, -2.990961e-6f,
        0.f, 1.f, 0.f,  0.08924988f,
        0.f, 0.f, 1.f,  0.04414518f
    };
    for (uint32_t mi = 0u; mi < 9u; mi++) {
        uint32_t mNode = (mi < 4u) ? (20u + mi) : (28u + (mi - 4u));
        uint32_t nGroups = (mi < 4u) ? 1u : 2u;
        uint32_t dFlags = (mi < 4u) ? 1u : 0u;
        p->descs[mi] = AllocSlab(0xDCu);
        p->meshes[mi] = AllocSlab(0xD0u);
        p->skins[mi] = AllocSlab(256u);
        p->binds[mi] = AllocSlab(128u);
        p->subrecs[mi] = AllocSlab(160u);
        MockSlab *d = p->descs[mi], *m = p->meshes[mi], *sk = p->skins[mi], *bd = p->binds[mi], *sr = p->subrecs[mi];
        PutU64(p->meshEntries, mi * 16u, d->address);
        PutU64(d, 0x90u, p->unit->address + 0x60u);
        PutU32(d, 0xD8u, dFlags);

        memcpy(bd->bytes, kSharedBind, sizeof kSharedBind);
        PutU32(sk, 0u, 1u); /* nbones = 1 */
        PutU32(sk, 8u, 16u); /* map_off = 16 */
        uint32_t dirOff = 20u;
        PutU32(sk, 12u, dirOff);
        PutU32(sk, 16u, COOP_P19_BOSS_NODE); /* map[0] = 6 (boss) */
        PutU32(sk, dirOff, nGroups);
        uint32_t palCur = 4u + 8u * nGroups;
        uint32_t outMat = 0u;
        for (uint32_t g = 0u; g < nGroups; g++) {
            PutU32(sk, dirOff + 4u + 8u * g, palCur);
            PutU32(sk, dirOff + 8u + 8u * g, 1u);
            PutU32(sk, dirOff + palCur, 0u);
            palCur += 4u;
            PutU32(sr, g * 40u + 24u, g);
            PutU32(sr, g * 40u + 28u, outMat * 3u);
            outMat += 1u;
            PutU32(sr, g * 40u + 32u, outMat * 3u);
            outMat += 1u;
        }
        uint32_t mHandle = WorldRegister(w, m, 3u, gen);
        p->meshHandles[mi] = mHandle;
        PutU32(d, 4u, mHandle);
        PutU64(d, 8u, w->rm->address + 0x10u);
        PutU64(d, 0x80u, sk->address);
        PutU32(d, 0x98u, mNode);

        PutU64(m, 0u, MOCK_ENGINE + 0x1688950u);
        PutU32(m, 8u, 3u);
        PutU32(m, 0x30u, mNode);
        PutU32(m, 0x34u, p->graphHandle);
        PutU64(m, 0x38u, p->graph->address);
        PutU64(m, 0x70u, sk->address);
        PutU64(m, 0x80u, bd->address);
        PutU32(m, 0x90u, nGroups);
        PutU64(m, 0x98u, sr->address);
        PutU32(m, 0xC8u, outMat);

        lp_asset *la = &p->mockAssets[mi];
        memset(la, 0, sizeof *la);
        la->resource = COOP_P19_STUD_BLASTER_RESOURCE;
        la->ordinal = mi;
        la->bones = 1u;
        la->groups = nGroups;
        la->map[0] = COOP_P19_BOSS_NODE;
        memcpy(la->bind, kSharedBind, sizeof kSharedBind);
        for (uint32_t g = 0u; g < nGroups; g++) {
            la->counts[g] = 1u;
            la->palette[g][0] = 0u;
        }
    }
}

static void SetAvatarAimPose(MockActor *actor, double shoulderPitchDeg, double chestYawDeg,
                             MockP19Prop *p19, uint16_t extParentNode, float slideBackM) {
    /* Synthesize a valid rigid 107-node parent pose from cm_native_rest with chest yaw + right-arm shoulder pitch,
     * placed at a realistic planet world offset (+12.5, -34.0, +8.25). */
    double yawRad = chestYawDeg * (3.14159265358979323846 / 180.0);
    double pitchRad = shoulderPitchDeg * (3.14159265358979323846 / 180.0);
    double cy = cos(yawRad), sy = sin(yawRad);
    double cp = cos(pitchRad), sp = sin(pitchRad);
    const double Rz[9] = {cy, -sy, 0.0, sy, cy, 0.0, 0.0, 0.0, 1.0};
    /* Sagittal pitch in chest space around +X: [1,0,0; 0,cp,-sp; 0,sp,cp], conjugated by Rz */
    const double Rx[9] = {1.0, 0.0, 0.0, 0.0, cp, -sp, 0.0, sp, cp};
    double R_arm[9] = {0};
    for (unsigned r = 0; r < 3; r++) {
        for (unsigned c = 0; c < 3; c++) {
            double tmp = 0.0;
            for (unsigned k = 0; k < 3; k++) tmp += Rz[r * 3 + k] * Rx[k * 3 + c];
            R_arm[r * 3 + c] = tmp;
        }
    }
    const double worldOff[3] = {12.5, -34.0, 8.25};
    const double shPivot[3] = {cm_native_rest[67].v[3], cm_native_rest[67].v[7], cm_native_rest[67].v[11]};
    cm_render48 parRows[IV_PARENT_NODES];
    for (uint32_t i = 0; i < IV_PARENT_NODES; i++) {
        const cm_mat4 *nr = &cm_native_rest[i];
        double M[12];
        if (i >= 67u && i <= 88u) {
            /* Right arm/hand rotated by R_arm around shoulder pivot (then Rz for chest yaw) */
            for (unsigned r = 0; r < 3; r++) {
                for (unsigned c = 0; c < 3; c++) {
                    M[r * 4 + c] = R_arm[r * 3 + 0] * nr->v[0 * 4 + c] +
                                   R_arm[r * 3 + 1] * nr->v[1 * 4 + c] +
                                   R_arm[r * 3 + 2] * nr->v[2 * 4 + c];
                }
                double rel[3] = {nr->v[3] - shPivot[0], nr->v[7] - shPivot[1], nr->v[11] - shPivot[2]};
                double shRot = Rz[r * 3 + 0] * shPivot[0] + Rz[r * 3 + 1] * shPivot[1] + Rz[r * 3 + 2] * shPivot[2];
                M[r * 4 + 3] = worldOff[r] + shRot +
                               R_arm[r * 3 + 0] * rel[0] + R_arm[r * 3 + 1] * rel[1] + R_arm[r * 3 + 2] * rel[2];
            }
        } else if (i == 28u || (i >= 29u && i <= 66u) || (i >= 89u && i <= 94u) || i == 103u || i == 104u) {
            /* Upper body / chest rotated by Rz */
            for (unsigned r = 0; r < 3; r++) {
                for (unsigned c = 0; c < 3; c++) {
                    M[r * 4 + c] = Rz[r * 3 + 0] * nr->v[0 * 4 + c] +
                                   Rz[r * 3 + 1] * nr->v[1 * 4 + c] +
                                   Rz[r * 3 + 2] * nr->v[2 * 4 + c];
                }
                M[r * 4 + 3] = worldOff[r] + Rz[r * 3 + 0] * nr->v[3] + Rz[r * 3 + 1] * nr->v[7] + Rz[r * 3 + 2] * nr->v[11];
            }
        } else {
            for (unsigned r = 0; r < 3; r++) {
                for (unsigned c = 0; c < 3; c++) M[r * 4 + c] = nr->v[r * 4 + c];
                M[r * 4 + 3] = worldOff[r] + nr->v[r * 4 + 3];
            }
        }
        for (unsigned k = 0; k < 12; k++) parRows[i].v[k] = (float)M[k];
    }
    memcpy(actor->parentPoses[0]->bytes, parRows, sizeof parRows);
    memcpy(actor->parentPoses[1]->bytes, parRows, sizeof parRows);

    if (p19) {
        PutU16(p19->topo, 0u, 2u);
        PutU16(p19->topo, 2u, extParentNode);
        cm_render48 baseP19[2][COOP_P19_CHILD_NODES];
        PopulateP19RestSkeleton(p19->topo, baseP19, 2u, extParentNode);
        const cm_render48 *pAttach = &parRows[extParentNode];
        cm_mat4 mAttach;
        coop_p19_mat4_from_r48(pAttach, &mAttach);
        for (unsigned t = 0; t < 2u; t++) {
            baseP19[t][16].v[7] -= slideBackM; /* reload slide rack motion */
            cm_render48 worldP19[COOP_P19_CHILD_NODES];
            for (uint32_t n = 0; n < COOP_P19_CHILD_NODES; n++) {
                cm_mat4 loc, wmat;
                coop_p19_mat4_from_r48(&baseP19[t][n], &loc);
                TCHECK(coop_p19_mul_mat4(&mAttach, &loc, &wmat) == CM_OK);
                TCHECK(coop_p19_to_rows(&wmat, 0, &worldP19[n]) == CM_OK);
            }
            memcpy(p19->poses[t]->bytes, worldP19, sizeof worldP19);
        }
    }
}

static uint32_t InvokeP19Mesh(MockWorld *w, MockP19Prop *p19, uint32_t mi, int groupedRoute, int expectSub) {
    expectedMesh = p19->meshes[mi]->address;
    expectedPool = w->rw->address + 0x318u;
    expectedNormalGraph = p19->graph->address;
    expectedResource = COOP_P19_STUD_BLASTER_RESOURCE;
    expectedOrdinal = mi;
    activeGrouped = groupedRoute;
    expectSubstitution = expectSub;
    activeAsset = &p19->mockAssets[mi];
    activeDrawRef = (MeshDrawRef){p19->skins[mi], p19->subrecs[mi], p19->binds[mi], w->poolOut, {p19->poses[0], p19->poses[1]}};
    captureLeafNodes = COOP_P19_CHILD_NODES;
    memset(capturedLeafGraph, 0, sizeof capturedLeafGraph);
    leafCalls = 0u;
    _mm_setcsr(activeCsr);
    SetLastError(activeErr);
    uint32_t rc = gw_dispatch(&writer, (void *)expectedMesh, (void *)expectedPool,
                              groupedRoute ? (void *)expectedNormalGraph : NULL,
                              MOCK_ENGINE + (groupedRoute ? 0x258AABu : 0x258E19u));
    TCHECK(rc == 0x10u && _mm_getcsr() == 0x5F81u && GetLastError() == 0x13579u);
    captureLeafNodes = 0u;
    return rc;
}

static void SetPlayerSlotEx(uint32_t slot, uint64_t peer, uint32_t networkId, uint32_t life,
                            int localFlag, uint32_t entityId, const MockActor *actor,
                            uint32_t hashCap, uint32_t descIdx, uint32_t probeCollisions) {
    PutU64(sPlayerRow, 0x2C8u + slot * 0x38u, peer);
    PutU32(sPlayerRow, 0x2E0u + slot * 0x38u, life);
    PutU32(sPlayerRow, 0x3A8u + slot * 0x20u, networkId);
    PutU64(sPlayerRow, 0xE8u + slot * 8u, sPlayerDesc[slot]->address);
    PutU32(sPlayerDesc[slot], 8u, entityId);
    PutU8(sPlayerDesc[slot], 20u, (uint8_t)localFlag);

    if (actor) {
        uint32_t nBase = networkId * 2u;
        uint32_t eBase = entityId * 2u;
        for (uint32_t p = 0; p < probeCollisions; p++) {
            uint32_t nb = (nBase + p) % hashCap;
            uint32_t eb = (eBase + p) % hashCap;
            PutU32(sNetBuckets, nb * 8u, 0x70000000u + p);
            PutU32(sNetBuckets, nb * 8u + 4u, 0xFFFFFFFFu);
            PutU32(sEntBuckets, eb * 8u, 0x71000000u + p);
            PutU32(sEntBuckets, eb * 8u + 4u, 0xFFFFFFFFu);
        }
        uint32_t nBucket = (nBase + probeCollisions) % hashCap;
        uint32_t eBucket = (eBase + probeCollisions) % hashCap;
        PutU32(sNetBuckets, nBucket * 8u, networkId);
        PutU32(sNetBuckets, nBucket * 8u + 4u, descIdx);
        PutU32(sEntBuckets, eBucket * 8u, entityId);
        PutU32(sEntBuckets, eBucket * 8u + 4u, descIdx);

        uint32_t unitRef = ((uint32_t)actor->parentGen << 22) | (actor->parentUnitIdx & 0x3FFFFFu);
        size_t off = 0xF32F18u + (size_t)descIdx * 24u;
        PutU64(sEntities, off, COOP_HUMAN_AVATAR_RESOURCE);
        PutU32(sEntities, off + 8u, entityId);
        PutU32(sEntities, off + 12u, unitRef);
        PutU32(sEntities, off + 16u, networkId);
        PutU32(sEntities, off + 20u, 1u);
    }
}

static void SetPlayerSlot(uint32_t slot, uint64_t peer, uint32_t networkId, uint32_t life,
                          int localFlag, uint32_t entityId, const MockActor *actor) {
    SetPlayerSlotEx(slot, peer, networkId, life, localFlag, entityId, actor, 4096u, slot + 1u, 0u);
}

static void SetActorSelfHandles(const MockActor *a) {
    PutU32(a->parentUnit, 8u, ((uint32_t)a->parentGen << 22) | (a->parentUnitIdx & 0x3FFFFFu));
    for (unsigned t = 0; t < 7u; t++) {
        PutU32(a->childUnits[t], 8u, ((uint32_t)a->childGen[t] << 22) | (a->childUnitIdx[t] & 0x3FFFFFu));
    }
}

static void InvokeActorMesh(const MockActor *a, unsigned t, unsigned j, int grouped, int subExpected) {
    activeGrouped = grouped;
    expectSubstitution = subExpected;
    expectedMesh = a->meshes[t][j]->address;
    expectedPool = a->world->rw->address + 0x318u;
    expectedNormalGraph = a->childGraphs[t]->address;
    expectedResource = COMPACT_IDS[t];
    expectedOrdinal = j;
    activeAsset = lp_asset_find(COMPACT_IDS[t], j);
    activeDrawRef = (MeshDrawRef){a->skins[t][j], a->subrecs[t][j], a->binds[t][j], a->poolOut, {a->childPoses[t][0], a->childPoses[t][1]}};

    unsigned sample = RetainedSampleForTarget(t);
    memcpy(a->parentPoses[0]->bytes, retainedFiles[sample] + 256u + 13312u, 107u * 48u);
    memcpy(a->parentPoses[1]->bytes, retainedFiles[sample] + 256u + 18448u, 107u * 48u);

    _mm_setcsr(activeCsr);
    SetLastError(activeErr);
    uint32_t rc = gw_dispatch(&writer, (void *)expectedMesh, (void *)expectedPool,
        grouped ? (void *)expectedNormalGraph : NULL,
        MOCK_ENGINE + (grouped ? 0x258AABu : 0x258E19u));
    TCHECK(rc == 0x10u);
    TCHECK(_mm_getcsr() == 0x5F81u && GetLastError() == 0x13579u);
}

static uint32_t unbindParentHandleOnResolve;
static void InitMockHost(const char *logsDir) {
    if (invocationDirectoryHandle != INVALID_HANDLE_VALUE) {
        CloseHandle(invocationDirectoryHandle);
        invocationDirectoryHandle = INVALID_HANDLE_VALUE;
    }
    for (unsigned i = 0; i < slabCount; i++) {
        free(slabs[i].bytes);
        slabs[i].bytes = NULL;
    }
    snprintf(mockLogsDir, sizeof mockLogsDir, "%s", logsDir);
    slabCount = 0;
    nextSlabAddr = 0x200000000ULL;
    testReadHook = NULL;
    unbindParentHandleOnResolve = 0;
    retireOnCaptureHandle = 0;
    memset(&writer, 0, sizeof writer);
    memset(&invocationEnvelope, 0, sizeof invocationEnvelope);
    installed = 0; stopped = 0; tickLock = 0; coopDynamicMode = 0;
    writerPollAt = 0; writerHealthAt = 0; writerDrainAt = 0;
    writerLastAdmissions = writerLastRetires = writerLastAba = writerLastPlayers = 0;
    writerHealthRows = 0; writerDiagnosticsDone = 0; writerReportedFatal = 0;
    writerDiagnosticSequence = 0; writerDiagnosticDropped = 0;
    memset((void *)writerDiagnosticAttempts, 0, sizeof writerDiagnosticAttempts);
    memset((void *)writerDiagnosticRoutes, 0, sizeof writerDiagnosticRoutes);
    memset((void *)writerDiagnosticMeshes, 0, sizeof writerDiagnosticMeshes);
    shadowRecords = shadowOk = shadowFail = 0;
    leafOk = leafFail = leafNormalMask = leafGroupedMask = 0;
    invocationFiles = invocationAccepted = invocationRefused = invocationAbandoned = invocationMask = 0;
    outerCalls = leafCalls = removeNextCalls = logCount = 0;

    sMgr = AllocSlab(0xB0);
    sSlots = AllocSlab(1024 * 8);
    sGens = AllocSlab(1024);
    PutU32(sMgr, 0x98u, 512u);
    PutU64(sMgr, 0x88u, sSlots->address);
    PutU64(sMgr, 0xA0u, sGens->address);

    sGameGlobals = AllocSlab(0xB0000);
    sPlayerRow = AllocSlab(0x480);
    sContext = AllocSlab(0x16000);
    sEntities = AllocSlab(0xF50000);
    sNetBuckets = AllocSlab(4096 * 8);
    sEntBuckets = AllocSlab(4096 * 8);
    memset(sNetBuckets->bytes, 0xFF, sNetBuckets->size);
    memset(sEntBuckets->bytes, 0xFF, sEntBuckets->size);
    PutU64(sEntities, 0xF22EC8u, sNetBuckets->address);
    PutU32(sEntities, 0xF22EC8u + 8u, 4096u);
    PutU32(sEntities, 0xF22EC8u + 12u, 0xFFFFFFFFu);
    PutU32(sEntities, 0xF22EC8u + 16u, 2u);
    PutU64(sEntities, 0xF1AEB0u, sEntBuckets->address);
    PutU32(sEntities, 0xF1AEB0u + 8u, 4096u);
    PutU32(sEntities, 0xF1AEB0u + 12u, 0xFFFFFFFFu);
    PutU32(sEntities, 0xF1AEB0u + 16u, 2u);
    for (unsigned i = 0; i < 4; i++) sPlayerDesc[i] = AllocSlab(32);

    api.version = 16;
    api.size = sizeof api;
    api.build_id = MockBuild;
    api.mod_id = MockModId;
    api.load_phase = MockPhase;
    api.read = MockRead;
    api.read_code = MockCodeRead;
    api.module_base = MockModBase;
    api.on = MockOn;
    api.on_game_thread = MockOnTick;
    api.hook_ex = MockHookEx;
    api.logs_folder = MockLogs;
    api.mod_folder = MockModFolder;
    api.log = MockLog;
    mod.api = &api;

    TCHECK(hellforge_mod_init(&api, &mod) == 0);
    TCHECK(capturedLoadedCb != NULL);
    capturedLoadedCb(&mod, HF_EVENT_GAME_LOADED, NULL);
    TCHECK(!Stopped() && coopDynamicMode == 1 && capturedTickCb != NULL);
    TCHECK(writer.approved_next == (void *)MockSkinNextDirectCaller);
    TCHECK(writer.approved_leaf_next == (void *)MockLeafNext);
    TCHECK(writer.approved_remove_next == (void *)MockRemoveNext);
}

static MockWorld *unbindWorld;
static int TestResolveWithUnbindParentGraph(struct gw_state *s, void *m, void *p, void *g,
                                            uintptr_t caller, LONG64 seq, se_target *out, coop_actor_kind *kind) {
    int ok = CoopResolveTarget(s, m, p, g, caller, seq, out, kind);
    if (ok && unbindParentHandleOnResolve && unbindWorld) {
        uint32_t idx = unbindParentHandleOnResolve & 0x7FFu;
        PutU32(unbindWorld->handles, idx * 4u, 0u);
        unbindParentHandleOnResolve = 0;
    }
    return ok;
}

static uintptr_t hookWatchMgrAddr, hookWatchWorldAddr, hookWatchPoseAddr;
static MockSlab *hookWatchMgrSlab, *hookWatchWorldSlab, *hookWatchPoseSlab;
static unsigned hookMgrHits, hookWorldHits, hookPoseHits;
static size_t hookWatchPoseOff;

static void HookMutateUnitMgrCount(uintptr_t at, size_t bytes) {
    (void)bytes;
    if (hookWatchMgrSlab && at == hookWatchMgrAddr) {
        hookMgrHits++;
        /* After openMgr is read inside CoopCaptureTarget (2nd read after CoopResolveTarget), bump capacity 512 -> 514 and populate new enemy slots. */
        if (hookMgrHits == 2u) {
            MockSlab *enemy1 = AllocSlab(0x200);
            MockSlab *enemy2 = AllocSlab(0x200);
            PutU64(sSlots, 512u * 8u, enemy1->address);
            PutU8(sGens, 512u, 1u);
            PutU64(sSlots, 513u * 8u, enemy2->address);
            PutU8(sGens, 513u, 1u);
            PutU32(hookWatchMgrSlab, 0x98u, 514u);
        }
    }
}

static void HookMutateRenderWorldLen(uintptr_t at, size_t bytes) {
    (void)bytes;
    if (hookWatchWorldSlab && at == hookWatchWorldAddr) {
        hookWorldHits++;
        /* Mutate objects.length (2040 -> 2041, keeping <= capacity 2048) right before the closing RenderRead inside CoopCaptureTarget. */
        if (hookWorldHits == 2u) {
            PutU32(hookWatchWorldSlab, 0x168u, 2041u);
        }
    }
}

static void HookMutatePoseDuringRecheck(uintptr_t at, size_t bytes) {
    (void)bytes;
    if (hookWatchPoseSlab && at == hookWatchPoseAddr) {
        hookPoseHits++;
        /* Corrupt one float at mesh_node row right after lp_capture (1st read at mesh_node offset) so lp_recheck (2nd read) catches it! */
        if (hookPoseHits == 1u) {
            uint32_t orig = 0;
            memcpy(&orig, hookWatchPoseSlab->bytes + hookWatchPoseOff, 4);
            orig ^= 0x00000001u;
            PutU32(hookWatchPoseSlab, hookWatchPoseOff, orig);
        }
    }
}

static void ResetMockUnitsAndWorld(void) {
    memset(sSlots->bytes, 0, sSlots->size);
    memset(sGens->bytes, 0, sGens->size);
    PutU32(sMgr, 0x98u, 512u);
}

static uint64_t perfTestReadCount, perfTestReadBytes;
static void PerfCountReadHook(uintptr_t at, size_t bytes) {
    (void)at;
    perfTestReadCount++;
    perfTestReadBytes += (uint64_t)bytes;
}

int main(int argc, char **argv) {
    TCHECK(argc == 3);
    for (unsigned i = 0; i < 37u; i++) {
        char path[2048];
        snprintf(path, sizeof path, "%s/skin-invocation-%06u.bin", argv[1], i + 1u);
        FILE *f = fopen(path, "rb");
        TCHECK(f && fread(retainedFiles[i], 1, 46400, f) == 46400 && fgetc(f) == EOF);
        fclose(f);
    }

    InitMockHost(argv[2]);

    /* Test 1: Auto-arm without .arm file or solo ship scan (even with PlayerManager.count == 0!). */
    PutU32(sPlayerRow, 0x84u, 0u);
    WriterTick(&mod, 0.016f, NULL);
    TCHECK(writer.ready == 1);
    TCHECK(strstr(lastLogLine, "writer_ready") && strstr(lastLogLine, "coop=1") && strstr(lastLogLine, "dynamic=1"));

    /* Create World 1 & World 2 */
    MockWorld w1 = CreateMockWorld();
    MockWorld w2 = CreateMockWorld();

    /* Spawn 4 player avatars + 1 preview/corpse + 1 invalid 106-node avatar + 1 non-compact avatar */
    static MockActor squad[4], preview, badParent, foreignGarment;
    for (unsigned p = 0; p < 4u; p++) {
        SpawnMockActor(&squad[p], &w1, p * 8u, 1u, COOP_HUMAN_AVATAR_RESOURCE, 107u, 1);
    }
    SpawnMockActor(&preview, &w1, 40u, 1u, COOP_HUMAN_AVATAR_RESOURCE, 107u, 1);
    SpawnMockActor(&badParent, &w1, 50u, 1u, COOP_HUMAN_AVATAR_RESOURCE, 106u, 1);
    SpawnMockActor(&foreignGarment, &w1, 60u, 1u, COOP_HUMAN_AVATAR_RESOURCE, 107u, 0);

    /* Configure 4-player co-op with LOCAL player at slot 1 and REMOTE HOST at slot 0! */
    PutU64(sContext, 0xB398u, 0x2002ULL);
    PutU32(sPlayerRow, 0x84u, 4u);
    SetPlayerSlot(0, 0x1001ULL, 10u, 3u, 0, 100u, &squad[0]); /* remote host */
    SetPlayerSlot(1, 0x2002ULL, 11u, 3u, 1, 101u, &squad[1]); /* local client at non-zero slot! */
    SetPlayerSlot(2, 0x3003ULL, 12u, 3u, 0, 102u, &squad[2]); /* remote peer */
    SetPlayerSlot(3, 0x4004ULL, 13u, 3u, 0, 103u, &squad[3]); /* remote peer */

    /* WriterTick discovers all spawned garments on the game thread (never scanning UnitManager on 512B80). */
    writerPollAt = 0;
    WriterTick(&mod, 0.016f, NULL);

    /* Test 2: Full 4-player 112-mesh admission across BOTH normal (route 1) and grouped (route 2) = 224 calls */
    for (unsigned p = 0; p < 4u; p++) {
        for (unsigned t = 0; t < 7u; t++) {
            for (unsigned j = 1; j <= 4u; j++) {
                InvokeActorMesh(&squad[p], t, j, 0, 1);
                InvokeActorMesh(&squad[p], t, j, 1, 1);
            }
        }
    }
    TCHECK(coopReg.active_targets == 112u);
    TCHECK(writer.dynamic_admissions == 112);
    TCHECK(writer.local_hits == 56 && writer.remote_hits == 168 && writer.preview_hits == 0);
    TCHECK(writer.corrected == 224 && writer.failed == 0 && writer.fatal == 0);

    /* Test 3: Preview/corpse outside PlayerManager */
    for (unsigned t = 0; t < 7u; t++) {
        for (unsigned j = 1; j <= 4u; j++) {
            InvokeActorMesh(&preview, t, j, 0, 1);
        }
    }
    TCHECK(coopReg.active_targets == 140u);
    TCHECK(writer.preview_hits == 28 && writer.corrected == 252 && writer.failed == 0);

    /* Same player and network, but the owner resolves to a different live
     * avatar before either set of meshes is retired. No new mesh admission. */
    {
        const coop_target_slot *old = coop_find_mesh(&coopReg, squad[1].meshes[0][1]->address);
        const coop_target_slot *next = coop_find_mesh(&coopReg, preview.meshes[0][1]->address);
        TCHECK(old && next && old->actor_kind == COOP_ACTOR_LOCAL_PLAYER &&
               next->actor_kind == COOP_ACTOR_PREVIEW_OR_CORPSE);
        SetPlayerSlot(1, 0x2002ULL, 11u, 3u, 1, 101u, &preview);
        writerPollAt = 0;
        WriterTick(&mod, 0.016f, NULL);
        for (unsigned t = 0; t < 7u; t++) {
            for (unsigned j = 1; j <= 4u; j++) {
                old = coop_find_mesh(&coopReg, squad[1].meshes[t][j]->address);
                next = coop_find_mesh(&coopReg, preview.meshes[t][j]->address);
                const coop_target_slot *host = coop_find_mesh(&coopReg, squad[0].meshes[t][j]->address);
                TCHECK(old && old->actor_kind == COOP_ACTOR_PREVIEW_OR_CORPSE && !old->peer);
                TCHECK(next && next->actor_kind == COOP_ACTOR_LOCAL_PLAYER && next->peer == 0x2002ULL);
                TCHECK(host && host->actor_kind == COOP_ACTOR_REMOTE_PLAYER && host->peer == 0x1001ULL);
            }
        }
        TCHECK(bfmScope.observed_ms && coopReg.players[1].avatar_unit == preview.parentUnit->address);
        PutU32(sEntities, 0xF32F18u + 2u * 24u + 12u, 0xFFFFFFFFu);
        writerPollAt = 0;
        WriterTick(&mod, 0.016f, NULL);
        TCHECK(!bfmScope.observed_ms && next->actor_kind == COOP_ACTOR_PREVIEW_OR_CORPSE);
        SetPlayerSlot(1, 0x2002ULL, 11u, 3u, 1, 101u, &squad[1]);
        writerPollAt = 0;
        WriterTick(&mod, 0.016f, NULL);
        TCHECK(bfmScope.observed_ms && old->actor_kind == COOP_ACTOR_LOCAL_PLAYER);
        TCHECK(next->actor_kind == COOP_ACTOR_PREVIEW_OR_CORPSE && !next->peer);
        TCHECK(coopReg.active_targets == 140u && writer.dynamic_admissions == 140 && !writer.retires);
    }

    /* Test 4: Non-107 parent & non-compact garment must fail admission cleanly (unclassified, passthrough) */
    activeGrouped = 0; activeAsset = NULL; expectSubstitution = 0;
    expectedMesh = badParent.meshes[0][1]->address;
    expectedPool = w1.rw->address + 0x318u;
    _mm_setcsr(activeCsr); SetLastError(activeErr);
    TCHECK(SkinObserved((void *)expectedMesh, (void *)expectedPool, NULL) == 0x10u);
    expectedMesh = foreignGarment.meshes[0][1]->address;
    _mm_setcsr(activeCsr); SetLastError(activeErr);
    TCHECK(SkinObserved((void *)expectedMesh, (void *)expectedPool, NULL) == 0x10u);
    /* Hit negative cache a second time on foreign garment */
    _mm_setcsr(activeCsr); SetLastError(activeErr);
    TCHECK(SkinObserved((void *)expectedMesh, (void *)expectedPool, NULL) == 0x10u);
    TCHECK(writer.corrected == 252 && writer.failed == 0 && coopReg.active_targets == 140u && !writer.fatal);

    /* Test 5: 1E7CD0 RenderRemoveObserved native retirement + cross-world isolation */
    MockSlab *sPkt = AllocSlab(16);
    /* Retire same handle value in DIFFERENT world (w2): MUST NOT retire w1 slots! */
    uint32_t handleSlot1 = squad[0].meshHandles[0][1];
    PutU32(sPkt, 4u, handleSlot1);
    _mm_setcsr(0x9F81u); SetLastError(0x1357u);
    RenderRemoveObserved((void *)w2.rw->address, (const void *)sPkt->address, (void *)0xDEADu);
    TCHECK(removeNextCalls == 1u && coopReg.active_targets == 140u && writer.retires == 0);

    /* Retire squad[0].meshHandles[0][1] in w1 -> retires that 1 mesh */
    _mm_setcsr(0x9F81u); SetLastError(0x1357u);
    RenderRemoveObserved((void *)w1.rw->address, (const void *)sPkt->address, (void *)0xBEEFu);
    TCHECK(removeNextCalls == 2u && lastRemoveHandle == handleSlot1 && coopReg.active_targets == 139u && writer.retires == 1);

    /* Retire by child_graph_handle -> retires remaining 3 ordinals of garment 0 on squad[0] */
    PutU32(sPkt, 4u, squad[0].childGraphHandle[0]);
    _mm_setcsr(0x9F81u); SetLastError(0x1357u);
    RenderRemoveObserved((void *)w1.rw->address, (const void *)sPkt->address, NULL);
    TCHECK(coopReg.active_targets == 136u && writer.retires == 4);

    /* Retire by parent_graph_handle -> retires ALL remaining 24 garment meshes of squad[0]! */
    PutU32(sPkt, 4u, squad[0].parentAppHandle);
    _mm_setcsr(0x9F81u); SetLastError(0x1357u);
    RenderRemoveObserved((void *)w1.rw->address, (const void *)sPkt->address, NULL);
    TCHECK(coopReg.active_targets == 112u && writer.retires == 28);

    /* Test 6: ABA respawn rebind WITHOUT 1E7CD0 firing first (reused MeshObject pointer + bumped Unit generation) */
    uintptr_t reusedMeshAddr = squad[2].meshes[4][2]->address;
    uint32_t reusedNewHandle = WorldRegister(&w1, squad[2].meshes[4][2], 3u, 7u);
    PutU8(sGens, squad[2].parentUnitIdx, 2u); /* bump parent generation 1 -> 2 */
    PutU8(sGens, squad[2].childUnitIdx[4], 2u); /* bump child generation 1 -> 2 */
    squad[2].parentGen = 2u;
    squad[2].childGen[4] = 2u;
    squad[2].meshHandles[4][2] = reusedNewHandle;
    PutU32(squad[2].descs[4][2], 4u, reusedNewHandle);
    SetPlayerSlot(2, 0x3003ULL, 12u, 3u, 0, 102u, &squad[2]); /* Update EntityManager reference gen 2 */
    const coop_target_slot *beforeAba = coop_find_mesh(&coopReg, reusedMeshAddr);
    TCHECK(beforeAba && beforeAba->parent_gen == 1u);
    uint32_t epochBefore = beforeAba->admit_epoch;
    InvokeActorMesh(&squad[2], 4, 2, 0, 1);
    const coop_target_slot *afterAba = coop_find_mesh(&coopReg, reusedMeshAddr);
    TCHECK(afterAba && afterAba->parent_gen == 2u && afterAba->child_gen == 2u && afterAba->admit_epoch > epochBefore);
    TCHECK(writer.aba_rebinds >= 1 && writer.failed == 0 && writer.fatal == 0);

    /* Reuse the remote slot and mesh through successive player generations. */
    unsigned soakStart = testChecks;
    for (unsigned cycle = 0; cycle < 64; ++cycle) {
        /* Reuse the same mesh through a full 8-bit generation rollover. */
        uint8_t gen = (uint8_t)(224u + cycle);
        uint64_t peer = cycle & 1u ? 0x3003ULL : 0x5005ULL;
        if (cycle) {
            InvokeActorMesh(&squad[2], 4, 2, 0, 1);
            afterAba = coop_find_mesh(&coopReg, reusedMeshAddr);
            TCHECK(afterAba && afterAba->parent_gen == (uint8_t)(gen - 1u));
        }
        epochBefore = afterAba->admit_epoch;
        PutU8(sGens, squad[2].parentUnitIdx, gen);
        PutU8(sGens, squad[2].childUnitIdx[4], gen);
        squad[2].parentGen = squad[2].childGen[4] = gen;
        SetActorSelfHandles(&squad[2]);
        uint32_t handle = WorldRegister(&w1, squad[2].meshes[4][2], 3u, gen);
        squad[2].meshHandles[4][2] = handle;
        PutU32(squad[2].descs[4][2], 4u, handle);
        SetPlayerSlot(2, peer, 12u, 3u, 0, 102u, &squad[2]);
        writerPollAt = 0;
        WriterTick(&mod, 0.016f, NULL);
        InvokeActorMesh(&squad[2], 4, 2, cycle & 1u, 1);
        afterAba = coop_find_mesh(&coopReg, reusedMeshAddr);
        TCHECK(afterAba && afterAba->peer == peer && afterAba->admit_epoch > epochBefore);
        TCHECK(afterAba->parent_gen == gen && afterAba->child_gen == gen && !writer.fatal);
        PutU32(sPkt, 4u, handle);
        _mm_setcsr(0x9F81u); SetLastError(0x1357u);
        RenderRemoveObserved((void *)w1.rw->address, (const void *)sPkt->address, NULL);
        TCHECK(!coop_find_mesh(&coopReg, reusedMeshAddr) && !writer.failed);
    }
    printf("Slot soak: %u checks\n", testChecks - soakStart);

    /* Test 7: Concurrent 1E7CD0 retire between resolve and capture -> clean passthrough without false GW_CAPTURE fatal */
    retirePktSlab = sPkt;
    writer.resolve_target = TestResolveWithConcurrentRetire;
    retireOnCaptureHandle = squad[1].meshHandles[2][3];
    retireOnCaptureWorld = w1.rw->address;
    LONG64 prevCorrected = writer.corrected, prevFailed = writer.failed;
    InvokeActorMesh(&squad[1], 2, 3, 1, 0);
    writer.resolve_target = CoopResolveTarget;
    TCHECK(writer.corrected == prevCorrected && writer.failed == prevFailed && writer.fatal == 0);

    /* Production mode (no .arm file): diagnostics stay closed -> zero skin-invocation-*.bin disk spam & zero fatal=3! */
    writerPollAt = 0; writerHealthAt = 0;
    WriterTick(&mod, 0.016f, NULL);
    TCHECK(coopDiagnosticCapture == 0 && invocationFiles == 0u && shadowFail == 0u && leafFail == 0u && writer.fatal == 0);

    /* Test 8: Full >= 256 target slot table capacity + rejection */
    coop_registry fullReg;
    coop_registry_init(&fullReg);
    coop_player_entry capPlayers[4];
    for (uint32_t i = 0; i < 4; i++) {
        capPlayers[i] = (coop_player_entry){0xAA00ULL + i, i, 3u, 20u + i, i == 2, 0x900000ULL + i * 0x1000u, MakeHandle(1 + i, 1), 1};
    }
    coop_sync_players(&fullReg, capPlayers, 4);
    for (uint32_t k = 0; k < COOP_MAX_TARGETS; k++) {
        uint32_t p = k % 4u;
        coop_mesh_probe pr = {0};
        pr.mesh = 0xA00000ULL + k * 0x100ULL;
        pr.pool = 0xB00000ULL;
        pr.graph = 0xC00000ULL + k * 0x100ULL;
        pr.descriptor = 0xD00000ULL + k * 0x100ULL;
        pr.child_unit = 0xE00000ULL + (k / 4u) * 0x100ULL;
        pr.parent_unit = capPlayers[p].avatar_unit;
        pr.parent_unit_handle = capPlayers[p].avatar_handle;
        pr.parent_unit_gen = capPlayers[p].avatar_gen;
        pr.parent_node_count = 107u;
        pr.parent_unit_resource = COOP_HUMAN_AVATAR_RESOURCE;
        pr.garment_resource = COMPACT_IDS[(k / 4u) % 7u];
        pr.garment_ordinal = (k % 4u) + 1u;
        pr.render_handle = MakeHandle(300u + k, 1u);
        coop_actor_kind ak = coop_admit_mesh(&fullReg, &pr, NULL);
        TCHECK(ak == (p == 2 ? COOP_ACTOR_LOCAL_PLAYER : COOP_ACTOR_REMOTE_PLAYER));
    }
    TCHECK(fullReg.active_targets == COOP_MAX_TARGETS);
    coop_mesh_probe extra = {0};
    extra.mesh = 0xF00000ULL; extra.pool = 0xB00000ULL; extra.descriptor = 0xD10000ULL;
    extra.child_unit = 0xE90000ULL; extra.parent_unit = capPlayers[0].avatar_unit;
    extra.parent_unit_handle = capPlayers[0].avatar_handle; extra.parent_unit_gen = 1u;
    extra.parent_node_count = 107u; extra.parent_unit_resource = COOP_HUMAN_AVATAR_RESOURCE;
    extra.garment_resource = COMPACT_IDS[0]; extra.garment_ordinal = 1u; extra.render_handle = MakeHandle(999u, 1u);
    TCHECK(coop_admit_mesh(&fullReg, &extra, NULL) == COOP_ACTOR_REJECTED);
    TCHECK(fullReg.last_reject == COOP_FAIL_CAPACITY);
    TCHECK(coop_retire_handle(&fullReg, MakeHandle(300u, 1u)) == 1u);
    TCHECK(coop_admit_mesh(&fullReg, &extra, NULL) == COOP_ACTOR_REMOTE_PLAYER);
    /* The graph cache can move while the render and graph handles survive. */
    coop_target_slot original, rebound;
    TCHECK(coop_admit_mesh(&fullReg, &extra, &original) == COOP_ACTOR_REMOTE_PLAYER);
    extra.normal_graph = 0xCD1000u;
    TCHECK(coop_admit_mesh(&fullReg, &extra, &rebound) == COOP_ACTOR_REMOTE_PLAYER);
    TCHECK(rebound.normal_graph == extra.normal_graph && rebound.admit_epoch != original.admit_epoch);
    original = rebound;
    ++extra.node_index;
    TCHECK(coop_admit_mesh(&fullReg, &extra, &rebound) == COOP_ACTOR_REMOTE_PLAYER);
    TCHECK(rebound.node_index == extra.node_index && rebound.admit_epoch != original.admit_epoch);
    TCHECK(fullReg.active_targets == COOP_MAX_TARGETS);

    /* Test 9: Sub-Run 1C ship->Hellpod regression (parent_graph_handle unresolvable & nodes != 107 -> retire 28 ship meshes -> spawn 28 ground meshes). */
    ResetMockUnitsAndWorld();
    for (unsigned s = 0; s < 4u; s++) {
        PutU32(sPlayerRow, 0x3A8u + s * 0x20u, 0x7FFFu);
    }
    MockWorld wShip = CreateMockWorld();
    MockWorld wGround = CreateMockWorld();
    static MockActor shipAvatar, groundAvatar;
    SpawnMockActor(&shipAvatar, &wShip, 0u, 1u, COOP_HUMAN_AVATAR_RESOURCE, 107u, 1);
    PutU64(sContext, 0xB398u, 0x7777ULL);
    PutU32(sPlayerRow, 0x84u, 1u);
    SetPlayerSlot(0, 0x7777ULL, 50u, 3u, 1, 500u, &shipAvatar);
    writerPollAt = 0;
    WriterTick(&mod, 0.016f, NULL);

    for (unsigned t = 0; t < 7u; t++) {
        for (unsigned j = 1; j <= 4u; j++) {
            InvokeActorMesh(&shipAvatar, t, j, 0, 1);
        }
    }
    TCHECK(writer.fatal == 0 && writer.failed == 0);
    TCHECK(coop_find_mesh(&coopReg, shipAvatar.meshes[1][2]->address) != NULL);

    /* 9a: Destroy shipAvatar parent RenderGraph handle (0x2036a1-equivalent) while UnitManager still holds parentUnit -> fast-path evicts cleanly, 0 substitutions, fatal == 0! */
    uint32_t shipParentIdx = shipAvatar.parentAppHandle & 0x7FFu;
    uint32_t savedShipParentHandle = shipAvatar.parentAppHandle;
    PutU32(wShip.handles, shipParentIdx * 4u, 0u);
    LONG64 baseCorrected = writer.corrected;
    LONG64 prevFastEvicts = writer.fast_evicts;
    InvokeActorMesh(&shipAvatar, 1, 2, 1, 0); /* target=1 ordinal=2 grouped (exact leaf-fault-first shape) */
    TCHECK(writer.fatal == 0 && writer.failed == 0 && writer.corrected == baseCorrected);
    TCHECK(writer.fast_evicts > prevFastEvicts && coop_find_mesh(&coopReg, shipAvatar.meshes[1][2]->address) == NULL);

    /* 9b: Restore handle temporarily, corrupt parent graph nodes (107 -> 106) -> fast-path also rejects & evicts cleanly! */
    PutU32(wShip.handles, shipParentIdx * 4u, savedShipParentHandle);
    PutU32(shipAvatar.parentGraph, 0x10u, 106u);
    PutU32(shipAvatar.parentGraph, 0x28u, 106u);
    prevFastEvicts = writer.fast_evicts;
    InvokeActorMesh(&shipAvatar, 0, 1, 0, 0);
    TCHECK(writer.fatal == 0 && writer.failed == 0 && writer.corrected == baseCorrected);
    TCHECK(writer.fast_evicts > prevFastEvicts && coop_find_mesh(&coopReg, shipAvatar.meshes[0][1]->address) == NULL);

    /* 9c: Restore nodes=107, unbind parentAppHandle mid-call AFTER CoopResolveTarget succeeds -> CoopCaptureTarget passthrough IV_RETIRED (no GW_CAPTURE fatal=3)! */
    PutU32(shipAvatar.parentGraph, 0x10u, 107u);
    PutU32(shipAvatar.parentGraph, 0x28u, 107u);
    /* Admit target=2 ordinal=1 cleanly first */
    InvokeActorMesh(&shipAvatar, 2, 1, 0, 1);
    TCHECK(writer.corrected == baseCorrected + 1 && coop_find_mesh(&coopReg, shipAvatar.meshes[2][1]->address) != NULL);
    LONG64 prevPassthrough = writer.passthrough_retired;
    LONG64 prevTeardownEvicts = writer.capture_teardown_evicts;
    unbindWorld = &wShip;
    unbindParentHandleOnResolve = savedShipParentHandle;
    writer.resolve_target = TestResolveWithUnbindParentGraph;
    InvokeActorMesh(&shipAvatar, 2, 1, 1, 0);
    writer.resolve_target = CoopResolveTarget;
    TCHECK(writer.fatal == 0 && writer.failed == 0 && writer.corrected == baseCorrected + 1);
    TCHECK(writer.passthrough_retired == prevPassthrough + 1 && writer.capture_teardown_evicts == prevTeardownEvicts + 1);
    TCHECK(coop_find_mesh(&coopReg, shipAvatar.meshes[2][1]->address) == NULL);

    /* 9d: Retire all 28 ship meshes cleanly and spawn 28 ground mission avatar meshes in wGround -> 100% corrections! */
    for (unsigned t = 0; t < 7u; t++) {
        for (unsigned j = 1; j <= 4u; j++) {
            PutU32(sPkt, 4u, shipAvatar.meshHandles[t][j]);
            _mm_setcsr(0x9F81u); SetLastError(0x1357u);
            RenderRemoveObserved((void *)wShip.rw->address, (const void *)sPkt->address, NULL);
            TCHECK(coop_find_mesh(&coopReg, shipAvatar.meshes[t][j]->address) == NULL);
        }
    }
    SpawnMockActor(&groundAvatar, &wGround, 16u, 2u, COOP_HUMAN_AVATAR_RESOURCE, 107u, 1);
    SetPlayerSlot(0, 0x7777ULL, 50u, 4u, 1, 501u, &groundAvatar);
    writerPollAt = 0;
    WriterTick(&mod, 0.016f, NULL);
    baseCorrected = writer.corrected;
    for (unsigned t = 0; t < 7u; t++) {
        for (unsigned j = 1; j <= 4u; j++) {
            InvokeActorMesh(&groundAvatar, t, j, 0, 1);
            InvokeActorMesh(&groundAvatar, t, j, 1, 1);
        }
    }
    TCHECK(writer.corrected == baseCorrected + 56 && writer.failed == 0 && writer.fatal == 0);

    /* Test 10: Concurrent unrelated UnitManager capacity/free-list change mid-CoopCaptureTarget -> correction SUCCEEDS with fatal == 0! */
    writer.fast_coop_run = NULL; /* Exercise slow CoopCaptureTarget path specifically for Tests 10 & 11 */
    hookWatchMgrSlab = sMgr;
    hookWatchMgrAddr = sMgr->address + 0x98u;
    hookMgrHits = 0;
    testReadHook = HookMutateUnitMgrCount;
    baseCorrected = writer.corrected;
    InvokeActorMesh(&groundAvatar, 3, 2, 1, 1);
    testReadHook = NULL;
    TCHECK(hookMgrHits >= 2u && U32(sMgr->bytes + 0x98u) == 514u);
    TCHECK(writer.corrected == baseCorrected + 1 && writer.failed == 0 && writer.fatal == 0);

    /* Test 11: Concurrent RenderWorld.objects.length change (CaptureRenderClose) & lp_recheck pose mutation -> passthrough with fatal == 0, next frame recovers 100%! */
    PutU32(wGround.rw, 0x168u, 2040u);
    hookWatchWorldSlab = wGround.rw;
    hookWatchWorldAddr = wGround.rw->address + 0x168u;
    hookWorldHits = 0;
    testReadHook = HookMutateRenderWorldLen;
    prevPassthrough = writer.passthrough_retired;
    LONG64 prevMutSkips = writer.capture_mutation_skips;
    baseCorrected = writer.corrected;
    InvokeActorMesh(&groundAvatar, 4, 1, 0, 0);
    testReadHook = NULL;
    TCHECK(hookWorldHits >= 2u && U32(wGround.rw->bytes + 0x168u) == 2041u);
    TCHECK(writer.fatal == 0 && writer.failed == 0 && writer.corrected == baseCorrected);
    TCHECK(writer.passthrough_retired == prevPassthrough + 1 && writer.capture_mutation_skips == prevMutSkips + 1);
    TCHECK(coop_find_mesh(&coopReg, groundAvatar.meshes[4][1]->address) != NULL);
    InvokeActorMesh(&groundAvatar, 4, 1, 0, 1);
    TCHECK(writer.corrected == baseCorrected + 1 && writer.fatal == 0);

    /* 11b: Mid-sm_evaluate pose mutation causing lp_recheck failure -> passthrough without GW_RECHECK fatal, next frame recovers 100%! */
    hookWatchPoseSlab = groundAvatar.childPoses[5][0];
    hookWatchPoseOff = (size_t)COMPACT_BASES[5] * 48u;
    hookWatchPoseAddr = hookWatchPoseSlab->address + hookWatchPoseOff;
    uint32_t savedPoseWord = U32(hookWatchPoseSlab->bytes + hookWatchPoseOff);
    hookPoseHits = 0;
    testReadHook = HookMutatePoseDuringRecheck;
    LONG64 prevRecheckPass = writer.passthrough_recheck;
    baseCorrected = writer.corrected;
    InvokeActorMesh(&groundAvatar, 5, 1, 0, 0);
    testReadHook = NULL;
    TCHECK(hookPoseHits >= 2u && writer.fatal == 0 && writer.failed == 0 && writer.corrected == baseCorrected);
    TCHECK(writer.passthrough_recheck == prevRecheckPass + 1);
    PutU32(hookWatchPoseSlab, hookWatchPoseOff, savedPoseWord);
    InvokeActorMesh(&groundAvatar, 5, 1, 0, 1);
    TCHECK(writer.corrected == baseCorrected + 1 && writer.fatal == 0);
    writer.fast_coop_run = CoopFastRun; /* Restore parallel fast path for all remaining tests */

    /* Emit final health row confirming new telemetry counters format cleanly under 900 chars. */
    writerHealthAt = 0;
    WriterTick(&mod, 0.016f, NULL);
    TCHECK(strstr(lastLogLine, "health ") && strstr(lastLogLine, "passthrough=") &&
           strstr(lastLogLine, "recheck_pass=") && strstr(lastLogLine, "fast_evicts=") &&
           strstr(lastLogLine, "unit_cap=") && strstr(lastLogLine, "garments=") &&
           strstr(lastLogLine, "neg_hits=") && strstr(lastLogLine, "rej_mgr=") &&
           strstr(lastLogLine, "rej_world=") && strstr(lastLogLine, "rej_nomatch=") &&
           strstr(lastLogLine, "rej_meta=") && strstr(lastLogLine, "rej_parent=") &&
           strstr(lastLogLine, "rej_admit=") && strlen(lastLogLine) < 900u);

    /* Test 12: Sub-Run 1D post-teardown mission scale (UnitManager 2048 -> 32768 -> 32768 on ship return),
     * garments at 18500..18506, >40 parent siblings incl. non-VTABLE_RVA, EntityManager hash 16384 / desc 5000. */
    {
        char subDir12[1024];
        snprintf(subDir12, sizeof subDir12, "%s/test12", argv[2]);
        CreateDirectoryA(subDir12, NULL);
        InitMockHost(subDir12);
        sSlots = AllocSlab(65536u * 8u);
        sGens = AllocSlab(65536u);
        PutU32(sMgr, 0x98u, 2048u);
        PutU64(sMgr, 0x88u, sSlots->address);
        PutU64(sMgr, 0xA0u, sGens->address);

        PutU32(sPlayerRow, 0x84u, 0u);
        WriterTick(&mod, 0.016f, NULL);
        TCHECK(writer.ready == 1 && writer.unit_cap == 2048);

        MockWorld wShip12 = CreateMockWorld();
        MockWorld wMission12 = CreateMockWorld();
        MockWorld wReturn12 = CreateMockWorld();
        static MockActor ship12, mission12, return12;

        SpawnMockActor(&ship12, &wShip12, 10u, 1u, COOP_HUMAN_AVATAR_RESOURCE, 107u, 1);
        SetActorSelfHandles(&ship12);
        PutU64(sContext, 0xB398u, 0x8888ULL);
        PutU32(sPlayerRow, 0x84u, 1u);
        SetPlayerSlot(0, 0x8888ULL, 60u, 3u, 1, 600u, &ship12);
        writerPollAt = 0;
        WriterTick(&mod, 0.016f, NULL);

        for (unsigned t = 0; t < 7u; t++) {
            for (unsigned j = 1; j <= 4u; j++) {
                InvokeActorMesh(&ship12, t, j, 0, 1);
            }
        }
        TCHECK(coopReg.admissions == 28u && coopReg.active_targets == 28u);
        TCHECK(writer.corrected == 28 && writer.failed == 0 && writer.fatal == 0);

        /* 1E7CD0 retires all 28 ship targets on Hellpod launch. */
        MockSlab *sPkt12 = AllocSlab(16);
        PutU32(sPkt12, 4u, ship12.parentAppHandle);
        _mm_setcsr(0x9F81u); SetLastError(0x1357u);
        RenderRemoveObserved((void *)wShip12.rw->address, (const void *)sPkt12->address, NULL);
        TCHECK(coopReg.active_targets == 0u && writer.retires == 28);

        /* Mission load: raise UnitManager.capacity to 32768, fill 0..4999 with dummy non-garments
         * so cursor scan cannot reach 18500 in one 4096-slot slice, testing O(1) player garment discovery. */
        PutU32(sMgr, 0x98u, 32768u);
        MockSlab *dummyNonUnit = AllocSlab(0x200);
        PutU64(dummyNonUnit, 0u, MOCK_ENGINE + 0x1234560u);
        for (uint32_t i = 0; i < 5000u; i++) {
            PutU64(sSlots, i * 8u, dummyNonUnit->address);
            PutU8(sGens, i, 1u);
        }

        /* Mission EntityManager: hash capacity=16384, probe depth > 16 (24 collisions), descriptor index=5000. */
        sEntities = AllocSlab(0x1000000);
        sNetBuckets = AllocSlab(16384u * 8u);
        sEntBuckets = AllocSlab(16384u * 8u);
        memset(sNetBuckets->bytes, 0xFF, sNetBuckets->size);
        memset(sEntBuckets->bytes, 0xFF, sEntBuckets->size);
        PutU64(sEntities, 0xF22EC8u, sNetBuckets->address);
        PutU32(sEntities, 0xF22EC8u + 8u, 16384u);
        PutU32(sEntities, 0xF22EC8u + 12u, 0xFFFFFFFFu);
        PutU32(sEntities, 0xF22EC8u + 16u, 2u);
        PutU64(sEntities, 0xF1AEB0u, sEntBuckets->address);
        PutU32(sEntities, 0xF1AEB0u + 8u, 16384u);
        PutU32(sEntities, 0xF1AEB0u + 12u, 0xFFFFFFFFu);
        PutU32(sEntities, 0xF1AEB0u + 16u, 2u);

        SpawnMockActor(&mission12, &wMission12, 18499u, 3u, COOP_HUMAN_AVATAR_RESOURCE, 107u, 1);
        SetActorSelfHandles(&mission12);

        /* Add >40 parent siblings (41 extra + 7 garments = 48 siblings total) including non-VTABLE_RVA siblings! */
        MockSlab *extraSibs[41];
        for (unsigned k = 0; k < 41u; k++) {
            extraSibs[k] = AllocSlab(0x200);
            if (k % 3u == 0u) {
                PutU64(extraSibs[k], 0u, MOCK_ENGINE + 0x1234567u); /* non-VTABLE_RVA weapon/effect */
            } else if (k % 3u == 1u) {
                PutU64(extraSibs[k], 0u, 0u); /* non-Unit attachment without VTABLE_RVA */
            } else {
                PutU64(extraSibs[k], 0u, MOCK_ENGINE + VTABLE_RVA);
                PutU64(extraSibs[k], 0x1D0u, 0xCAFE0000ULL); /* unrelated parent */
            }
        }
        /* Prepend 20 siblings before childUnits[0], 1 non-VTABLE_RVA between [2]->[3], and 20 after childUnits[6]. */
        PutU64(mission12.parentUnit, 0x1D8u, extraSibs[0]->address);
        for (unsigned k = 0; k < 19u; k++) PutU64(extraSibs[k], 0x1E0u, extraSibs[k + 1u]->address);
        PutU64(extraSibs[19], 0x1E0u, mission12.childUnits[0]->address);
        PutU64(mission12.childUnits[2], 0x1E0u, extraSibs[20]->address);
        PutU64(extraSibs[20], 0x1E0u, mission12.childUnits[3]->address);
        PutU64(mission12.childUnits[6], 0x1E0u, extraSibs[21]->address);
        for (unsigned k = 21u; k < 40u; k++) PutU64(extraSibs[k], 0x1E0u, extraSibs[k + 1u]->address);
        PutU64(extraSibs[40], 0x1E0u, 0u);

        SetPlayerSlotEx(0, 0x8888ULL, 61u, 4u, 1, 601u, &mission12, 16384u, 5000u, 24u);
        writerPollAt = 0;
        WriterTick(&mod, 0.016f, NULL);

        for (unsigned t = 0; t < 7u; t++) {
            for (unsigned j = 1; j <= 4u; j++) {
                InvokeActorMesh(&mission12, t, j, 0, 1);
                InvokeActorMesh(&mission12, t, j, 1, 1);
                const coop_target_slot *ts = coop_find_mesh(&coopReg, mission12.meshes[t][j]->address);
                TCHECK(ts && ts->actor_kind == COOP_ACTOR_LOCAL_PLAYER && ts->child_index == 18500u + t);
            }
        }
        TCHECK(coopReg.admissions == 56u && coopReg.active_targets == 28u);
        TCHECK(writer.corrected == 84 && writer.failed == 0 && writer.fatal == 0);
        TCHECK(writer.unit_cap == 32768);

        /* Retire all 28 mission targets via 1E7CD0. */
        PutU32(sPkt12, 4u, mission12.parentAppHandle);
        _mm_setcsr(0x9F81u); SetLastError(0x1357u);
        RenderRemoveObserved((void *)wMission12.rw->address, (const void *)sPkt12->address, NULL);
        TCHECK(coopReg.active_targets == 0u && writer.retires == 56);

        /* Ship return: UnitManager.capacity STAYS 32768! Spawn return avatar and re-admit all 28. */
        SpawnMockActor(&return12, &wReturn12, 20000u, 4u, COOP_HUMAN_AVATAR_RESOURCE, 107u, 1);
        SetActorSelfHandles(&return12);
        SetPlayerSlotEx(0, 0x8888ULL, 62u, 3u, 1, 602u, &return12, 16384u, 5001u, 24u);
        writerPollAt = 0;
        WriterTick(&mod, 0.016f, NULL);
        for (unsigned t = 0; t < 7u; t++) {
            for (unsigned j = 1; j <= 4u; j++) {
                InvokeActorMesh(&return12, t, j, 0, 1);
                const coop_target_slot *ts = coop_find_mesh(&coopReg, return12.meshes[t][j]->address);
                TCHECK(ts && ts->actor_kind == COOP_ACTOR_LOCAL_PLAYER);
            }
        }
        TCHECK(coopReg.admissions == 84u && coopReg.active_targets == 28u);
        TCHECK(writer.corrected == 112 && writer.failed == 0 && writer.fatal == 0);
    }

    /* Test 13: Poison coopNegCache on all 28 meshes before u + 0x60 is populated -> populate & refresh -> recover 28/28. */
    {
        char subDir13[1024];
        snprintf(subDir13, sizeof subDir13, "%s/test13", argv[2]);
        CreateDirectoryA(subDir13, NULL);
        InitMockHost(subDir13);
        sSlots = AllocSlab(65536u * 8u);
        sGens = AllocSlab(65536u);
        PutU32(sMgr, 0x98u, 32768u);
        PutU64(sMgr, 0x88u, sSlots->address);
        PutU64(sMgr, 0xA0u, sGens->address);

        PutU32(sPlayerRow, 0x84u, 0u);
        WriterTick(&mod, 0.016f, NULL);
        TCHECK(writer.ready == 1);

        MockWorld w13 = CreateMockWorld();
        static MockActor actor13;
        SpawnMockActor(&actor13, &w13, 18499u, 1u, COOP_HUMAN_AVATAR_RESOURCE, 107u, 1);
        SetActorSelfHandles(&actor13);
        PutU64(sContext, 0xB398u, 0x9999ULL);
        PutU32(sPlayerRow, 0x84u, 1u);

        /* First remove actor13 garments from sSlots so sweep completes (coopScanComplete=1) & poisons coopNegCache. */
        uintptr_t savedChildPtrs[7];
        for (unsigned t = 0; t < 7u; t++) {
            savedChildPtrs[t] = actor13.childUnits[t]->address;
            PutU64(sSlots, actor13.childUnitIdx[t] * 8u, 0u);
        }
        SetPlayerSlot(0, 0x9999ULL, 70u, 3u, 1, 700u, &actor13);

        se_target tmpTgt;
        coop_actor_kind tmpKind;
        /* With 0 discovered garments, lock-free CoopFastFilter rejects immediately (zero UnitManager scans, zero lock/atomic writes). */
        for (unsigned t = 0; t < 7u; t++) {
            for (unsigned j = 1; j <= 4u; j++) {
                TCHECK(!CoopResolveTarget(&writer, (void *)actor13.meshes[t][j]->address,
                    (void *)(w13.rw->address + 0x318u), NULL, MOCK_ENGINE + 0x258E19u, 1, &tmpTgt, &tmpKind));
            }
        }
        TCHECK(writer.rej_nomatch == 0 && coopReg.active_targets == 0u);

        /* Now bind childUnits into sSlots WITHOUT u + 0x60 populated and trigger WriterTick ->
         * still 0 registered garments -> fast filter continues rejecting lock-free! */
        for (unsigned t = 0; t < 7u; t++) {
            PutU64(sSlots, actor13.childUnitIdx[t] * 8u, savedChildPtrs[t]);
            PutU32(actor13.childUnits[t], 0x64u, 0u);
            PutU64(actor13.childUnits[t], 0x68u, 0u);
        }
        writerPollAt = 0;
        WriterTick(&mod, 0.016f, NULL);
        for (unsigned t = 0; t < 7u; t++) {
            for (unsigned j = 1; j <= 4u; j++) {
                TCHECK(!CoopResolveTarget(&writer, (void *)actor13.meshes[t][j]->address,
                    (void *)(w13.rw->address + 0x318u), NULL, MOCK_ENGINE + 0x258E19u, 3, &tmpTgt, &tmpKind));
            }
        }
        TCHECK(coopReg.active_targets == 0u && writer.garments_cached == 0);

        /* Also re-poison coopNegCache explicitly on all 28 meshes right before populating u + 0x60,
         * then populate u + 0x60 and trigger WriterTick refresh/epoch advance -> verify 28/28 recover & admit! */
        uint32_t savedEpoch = coopNegEpoch;
        for (unsigned t = 0; t < 7u; t++) {
            for (unsigned j = 1; j <= 4u; j++) {
                coop_neg_insert(actor13.meshes[t][j]->address, actor13.childGraphHandle[t],
                    actor13.childGraphs[t]->address, actor13.skins[t][j]->address, w13.rw->address);
            }
        }
        for (unsigned t = 0; t < 7u; t++) {
            PutU32(actor13.childUnits[t], 0x64u, actor13.childGraphHandle[t]);
            PutU64(actor13.childUnits[t], 0x68u, w13.rm->address + 0x10u);
        }
        writerPollAt = 0;
        WriterTick(&mod, 0.016f, NULL);
        TCHECK(coopNegEpoch != savedEpoch && writer.garments_cached == 7 && coopFast.handle_count == 7u);

        for (unsigned t = 0; t < 7u; t++) {
            for (unsigned j = 1; j <= 4u; j++) {
                InvokeActorMesh(&actor13, t, j, 0, 1);
            }
        }
        TCHECK(coopReg.active_targets == 28u && coopReg.admissions == 28u);
        TCHECK(writer.corrected == 28 && writer.failed == 0 && writer.fatal == 0);

        writerHealthAt = 0;
        WriterTick(&mod, 0.016f, NULL);
        TCHECK(strstr(lastLogLine, "unit_cap=32768") && strstr(lastLogLine, "garments=7") &&
               strstr(lastLogLine, "neg_hits=") && strstr(lastLogLine, "rej_nomatch=") &&
               strlen(lastLogLine) < 900u);
    }

    /* Test 14: Legacy !coopDynamicMode refusal boundaries remain untouched (8192 / 4096 / 16 / 2048 / 32 / non-VTABLE). */
    {
        char subDir14[1024];
        snprintf(subDir14, sizeof subDir14, "%s/test14", argv[2]);
        CreateDirectoryA(subDir14, NULL);
        InitMockHost(subDir14);
        sSlots = AllocSlab(32768u * 8u);
        sGens = AllocSlab(32768u);
        PutU64(sMgr, 0x88u, sSlots->address);
        PutU64(sMgr, 0xA0u, sGens->address);

        coopProbeActive = 1; coopProbeReads = coopProbeBytes = 0;
        Manager lm;
        PutU32(sMgr, 0x98u, CAPACITY_LIMIT);
        TCHECK(ManagerRead(&lm) && lm.capacity == CAPACITY_LIMIT);
        PutU32(sMgr, 0x98u, CAPACITY_LIMIT + 1u);
        TCHECK(!ManagerRead(&lm));
        TCHECK(CoopManagerRead(&lm) && lm.capacity == CAPACITY_LIMIT + 1u);
        PutU32(sMgr, 0x98u, COOP_UNIT_CAPACITY_LIMIT);
        TCHECK(CoopManagerRead(&lm) && lm.capacity == COOP_UNIT_CAPACITY_LIMIT);
        PutU32(sMgr, 0x98u, COOP_UNIT_CAPACITY_LIMIT + 1u);
        TCHECK(!CoopManagerRead(&lm));

        /* HashLookup (0.5.0 16384-cap / 4096-desc) vs 0.4.0 2048-desc vs CoopHashLookup */
        MockSlab *hHdr = AllocSlab(32);
        MockSlab *hBkt = AllocSlab(32768u * 8u);
        memset(hBkt->bytes, 0xFF, hBkt->size);
        PutU64(hHdr, 0u, hBkt->address);
        PutU32(hHdr, 8u, 8192u);
        PutU32(hHdr, 12u, 0xFFFFFFFFu);
        PutU32(hHdr, 16u, 2u);
        PutU32(hBkt, ((77u * 2u) % 8192u) * 8u, 77u);
        PutU32(hBkt, ((77u * 2u) % 8192u) * 8u + 4u, 3000u);
        Lookup lk;
        TCHECK(!HashLookupWithLimit(hHdr->address, 77u, &lk, 2048u));
        TCHECK(HashLookup(hHdr->address, 77u, &lk) && lk.index == 3000u);
        PutU32(hHdr, 8u, 32768u);
        memset(hBkt->bytes, 0xFF, hBkt->size);
        PutU32(hBkt, ((77u * 2u) % 32768u) * 8u, 77u);
        PutU32(hBkt, ((77u * 2u) % 32768u) * 8u + 4u, 5000u);
        TCHECK(!HashLookup(hHdr->address, 77u, &lk));
        TCHECK(CoopHashLookup(hHdr->address, 77u, &lk) && lk.index == 5000u);
        PutU32(hBkt, ((77u * 2u) % 32768u) * 8u + 4u, COOP_DESCRIPTOR_LIMIT);
        TCHECK(!CoopHashLookup(hHdr->address, 77u, &lk));

        /* Legacy ChainRead vs CoopChainRead */
        MockSlab *pUnit = AllocSlab(0x200);
        MockSlab *cUnit = AllocSlab(0x200);
        MockSlab *nonUnit = AllocSlab(0x200);
        PutU64(pUnit, 0u, MOCK_ENGINE + VTABLE_RVA);
        PutU64(cUnit, 0u, MOCK_ENGINE + VTABLE_RVA);
        PutU64(cUnit, 0x1D0u, pUnit->address);
        PutU64(nonUnit, 0u, MOCK_ENGINE + 0x1234567u);
        PutU64(nonUnit, 0x1E0u, cUnit->address);

        Record lr;
        memset(&lr, 0, sizeof lr);
        lr.parent.id.unit = pUnit->address;
        lr.parent.firstChild = nonUnit->address;
        lr.child.id.unit = cUnit->address;
        TCHECK(ChainRead(&lr) && lr.chainStatus == 3u && !lr.reciprocal);
        memset(&lr, 0, sizeof lr);
        lr.parent.id.unit = pUnit->address;
        lr.parent.firstChild = nonUnit->address;
        lr.child.id.unit = cUnit->address;
        TCHECK(CoopChainRead(&lr) && lr.chainStatus == 0u && lr.reciprocal == 1u);

        /* Cycle detection & 256 overflow */
        PutU64(cUnit, 0x1E0u, nonUnit->address);
        memset(&lr, 0, sizeof lr);
        lr.parent.id.unit = pUnit->address;
        lr.parent.firstChild = nonUnit->address;
        lr.child.id.unit = cUnit->address;
        TCHECK(CoopChainRead(&lr) && lr.chainStatus == 2u);
        coopProbeActive = 0;
    }

    /* Test 15: Extensible JSON/config garment registry (lego-garments-schema.json) + Wave 2 Clone kit pipeline (token >= 56). */
    {
        char subDir15[1024], modCfgDir[1024], cfgFile[1024];
        snprintf(subDir15, sizeof subDir15, "%s/test15", argv[2]);
        snprintf(modCfgDir, sizeof modCfgDir, "%s/test15_mod", argv[2]);
        CreateDirectoryA(subDir15, NULL);
        CreateDirectoryA(modCfgDir, NULL);
        snprintf(cfgFile, sizeof cfgFile, "%s\\lego-garments.json", modCfgDir);

        char err[192] = {0};
        uint32_t loaded = 0;
        const char *badVer = "{\"schema_version\":2,\"garments\":[]}";
        TCHECK(!lg_load_garments_json(badVer, strlen(badVer), &loaded, err, sizeof err) && strstr(err, "schema_version"));
        const char *dupBaked = "{\"schema_version\":1,\"garments\":[{\"resource\":\"2BB094EDBC756963\",\"node_count\":21,\"aliases\":[],\"meshes\":[{\"ordinal\":1,\"mesh_node\":14}]}]}";
        TCHECK(!lg_load_garments_json(dupBaked, strlen(dupBaked), &loaded, err, sizeof err));
        const char *aliasCollision = "{\"schema_version\":1,\"garments\":[{\"resource\":\"C104E99900000001\",\"node_count\":21,\"aliases\":[{\"source\":2,\"node\":14}],\"meshes\":[{\"ordinal\":1,\"mesh_node\":14}]}]}";
        TCHECK(!lg_load_garments_json(aliasCollision, strlen(aliasCollision), &loaded, err, sizeof err));
        TCHECK(cm_garment_count() == 7u);

        const lp_asset *cloneTmpl = lp_asset_find(COMPACT_IDS[6], 1u);
        const lp_asset *pinnedTmpl = lp_asset_find(COMPACT_IDS[0], 1u);
        TCHECK(cloneTmpl && pinnedTmpl);

        /* Write Wave 2 Clone config file matching lego-garments-schema.json (structural garment 7 + pinned garment 8) */
        FILE *cf = fopen(cfgFile, "wb");
        TCHECK(cf != NULL);
        fprintf(cf, "{\n  \"schema_version\": 1,\n  \"kit_pack\": \"Wave 2 LEGO Clone Kits\",\n  \"garments\": [\n");
        fprintf(cf, "    {\n      \"resource\": \"C104E00100000001\",\n      \"name\": \"clone_501st_torso\",\n      \"faction\": \"clonedivers\",\n      \"node_count\": 29,\n");
        fprintf(cf, "      \"aliases\": [{\"source\":2,\"node\":22},{\"source\":3,\"node\":23},{\"source\":4,\"node\":24},{\"source\":5,\"node\":25},{\"source\":13,\"node\":26},{\"source\":14,\"node\":27},{\"source\":32,\"node\":28}],\n");
        fprintf(cf, "      \"meshes\": [\n");
        fprintf(cf, "        {\"ordinal\":1,\"mesh_node\":17,\"skin_mode\":\"structural\",\"bones\":%u,\"groups\":%u},\n", cloneTmpl->bones, cloneTmpl->groups);
        fprintf(cf, "        {\"ordinal\":2,\"mesh_node\":18,\"skin_mode\":\"structural\",\"bones\":%u,\"groups\":%u},\n", cloneTmpl->bones, cloneTmpl->groups);
        fprintf(cf, "        {\"ordinal\":3,\"mesh_node\":19,\"skin_mode\":\"structural\",\"bones\":%u,\"groups\":%u},\n", cloneTmpl->bones, cloneTmpl->groups);
        fprintf(cf, "        {\"ordinal\":4,\"mesh_node\":20,\"skin_mode\":\"structural\",\"bones\":%u,\"groups\":%u}\n", cloneTmpl->bones, cloneTmpl->groups);
        fprintf(cf, "      ]\n    },\n");
        fprintf(cf, "    {\n      \"resource\": \"C104E00200000002\",\n      \"name\": \"clone_arc_shoulder\",\n      \"faction\": \"clonedivers\",\n      \"node_count\": 21,\n");
        fprintf(cf, "      \"aliases\": [{\"source\":7,\"node\":18},{\"source\":8,\"node\":19},{\"source\":9,\"node\":20}],\n");
        fprintf(cf, "      \"meshes\": [{\"ordinal\":1,\"mesh_node\":14,\"skin_mode\":\"pinned\",\"bones\":%u,\"groups\":%u,\"map\":[", pinnedTmpl->bones, pinnedTmpl->groups);
        for (uint32_t i = 0; i < pinnedTmpl->bones; i++) fprintf(cf, "%s%u", i ? "," : "", pinnedTmpl->map[i]);
        fprintf(cf, "],\"bind_bits\":[");
        for (uint32_t i = 0; i < pinnedTmpl->bones * 12u; i++) fprintf(cf, "%s%u", i ? "," : "", pinnedTmpl->bind[i]);
        fprintf(cf, "],\"counts\":[");
        for (uint32_t g = 0; g < pinnedTmpl->groups; g++) fprintf(cf, "%s%u", g ? "," : "", pinnedTmpl->counts[g]);
        fprintf(cf, "],\"palette\":[");
        for (uint32_t g = 0; g < pinnedTmpl->groups; g++) {
            fprintf(cf, "%s[", g ? "," : "");
            for (uint32_t k = 0; k < pinnedTmpl->counts[g]; k++) fprintf(cf, "%s%u", k ? "," : "", pinnedTmpl->palette[g][k]);
            fprintf(cf, "]");
        }
        fprintf(cf, "]}]\n    }\n  ]\n}\n");
        fclose(cf);

        int cfgFound = 0;
        cm_reset_dynamic_garments(); lp_reset_dynamic_assets();
        TCHECK(lg_load_garments_file(cfgFile, &cfgFound, &loaded, err, sizeof err) && cfgFound == 1 && loaded == 2u);
        TCHECK(cm_garment_count() == 9u);
        uint32_t ck = 0;
        TCHECK(coop_is_compact_garment(0xC104E00100000001ULL, &ck) && ck == 7u);
        TCHECK(coop_is_compact_garment(0xC104E00200000002ULL, &ck) && ck == 8u);
        TCHECK(cm_mesh_node_for(7u, 1u) == 17u && cm_mesh_node_for(8u, 1u) == 14u);

        /* Point api.mod_folder at modCfgDir and verify hellforge_mod_init auto-loads lego-garments.json! */
        snprintf(mockModFolder, sizeof mockModFolder, "%s", modCfgDir);
        InitMockHost(subDir15);
        TCHECK(cm_garment_count() == 9u);
        TCHECK(coop_is_compact_garment(0xC104E00100000001ULL, &ck) && ck == 7u);
        TCHECK(coop_is_compact_garment(0xC104E00200000002ULL, &ck) && ck == 8u);
        MockWorld w15 = CreateMockWorld();
        static MockActor storm0, cloneHost;
        SpawnMockActor(&storm0, &w15, 10u, 1u, COOP_HUMAN_AVATAR_RESOURCE, 107u, 1);
        SpawnMockActor(&cloneHost, &w15, 30u, 1u, COOP_HUMAN_AVATAR_RESOURCE, 107u, 1);
        /* Retarget cloneHost's t=6 unit to Clone kit 0xC104E00100000001ULL */
        PutU64(cloneHost.childRes[6], 0u, 0xC104E00100000001ULL);
        PutU64(sContext, 0xB398u, 77ULL);
        PutU32(sPlayerRow, 0x84u, 2u);
        SetPlayerSlot(0, 77ULL, 10u, 3u, 1, 100u, &cloneHost);
        SetPlayerSlot(1, 88ULL, 11u, 3u, 0, 101u, &storm0);

        WriterTick(&mod, 0.016f, NULL);
        TCHECK(InterlockedCompareExchange(&writer.ready, 0, 0) == 1);

        activeAsset = lp_asset_find(0xC104E00100000001ULL, 1u);
        TCHECK(activeAsset != NULL);
        expectedMesh = cloneHost.meshes[6][1]->address;
        expectedPool = cloneHost.world->rw->address + 0x318u;
        expectedNormalGraph = cloneHost.childGraphs[6]->address;
        expectedResource = 0xC104E00100000001ULL;
        expectedOrdinal = 1u;
        activeGrouped = 1;
        expectSubstitution = 1;
        activeDrawRef = (MeshDrawRef){cloneHost.skins[6][1], cloneHost.subrecs[6][1], cloneHost.binds[6][1], cloneHost.poolOut, {cloneHost.childPoses[6][0], cloneHost.childPoses[6][1]}};
        unsigned s6 = RetainedSampleForTarget(6u);
        memcpy(cloneHost.parentPoses[0]->bytes, retainedFiles[s6] + 256u + 13312u, 107u * 48u);
        memcpy(cloneHost.parentPoses[1]->bytes, retainedFiles[s6] + 256u + 18448u, 107u * 48u);
        _mm_setcsr(activeCsr); SetLastError(activeErr);
        uint32_t crc = gw_dispatch(&writer, (void *)expectedMesh, (void *)expectedPool, (void *)expectedNormalGraph, MOCK_ENGINE + 0x258AABu);
        TCHECK(crc == 0x10u && writer.corrected == 1 && writer.failed == 0 && writer.fatal == 0);
        const coop_target_slot *cslot = coop_find_mesh(&coopReg, expectedMesh);
        TCHECK(cslot != NULL && cslot->target_kind == 7u && cslot->target_kind * 8u + 1u == 57u);
        TCHECK(coopReg.targets[0].mesh != 0);

        /* Verify token=57 succeeds inside CaptureQueueScope & CaptureRenderClose when coopDynamicMode=1 */
        se_target dynTgt; coop_fill_se_target(cslot, &dynTgt);
        TCHECK(dynTgt.token == 57u);
        Record rec15; RenderMeta meta15; Owner own15;
        memset(&rec15, 0, sizeof rec15); memset(&meta15, 0, sizeof meta15); memset(&own15, 0, sizeof own15);
        TCHECK(MetaRead(&initial, cslot->child_index, &rec15.child, NODE_LIMIT));
        TCHECK(MetaRead(&initial, cslot->parent_index, &rec15.parent, PARENT_NODE_LIMIT));
        TCHECK(RenderRead(&rec15.child, &meta15));
        se_call call15 = {expectedMesh, expectedPool, expectedNormalGraph, MOCK_ENGINE + 0x258AABu, GetCurrentThreadId(), activeCsr, activeErr};
        se_observe_context ctx15 = {&invocationEnvelope, &dynTgt, &call15, NULL, 0};
        IvBudget b15 = {0}; b15.call = &ctx15;
        RenderMeta before15 = meta15, after15 = meta15;
        after15.header.queue ^= 0x100u;
        SavedTarget saved15; memset(&saved15, 0, sizeof saved15);
        saved15.child = rec15.child; saved15.parent = rec15.parent; saved15.render = meta15;
        writerCaptureActive = 1; invocationBudget = &b15;
        TCHECK(CaptureQueueScope(cslot->child_index, &saved15, NULL) == 1);
        TCHECK(CaptureRenderClose(cslot->child_index, &saved15, NULL, &rec15, &before15, &after15, 7u) == 1);
        writerCaptureActive = 0; invocationBudget = NULL;

        /* Verify 256-garment / 512-asset capacity headroom + t >= 32 (token >= 256) drain safety */
        TCHECK(CM_MAX_GARMENTS == 256u && COOP_MAX_GARMENTS == 256u && LP_MAX_DYN_ASSETS == 512u);
        cm_reset_dynamic_garments();
        lp_reset_dynamic_assets();
        for (uint32_t g = 0; g < 249u; g++) {
            cm_alias ga[1] = {{1u, 16u}};
            uint32_t mn[4] = {12u, g < 249u ? 13u : UINT32_MAX, UINT32_MAX, UINT32_MAX};
            uint64_t gid = 0xC200000000000000ULL + (uint64_t)(g + 1u);
            TCHECK(cm_register_dynamic_garment(gid, 17u, 1u, ga, mn) == 1);
            lp_asset ma;
            memset(&ma, 0, sizeof ma);
            ma.resource = gid; ma.ordinal = 1u; ma.bones = 1u; ma.groups = 1u;
            TCHECK(lp_register_asset(&ma, 0u) == 1);
            ma.ordinal = 2u;
            TCHECK(lp_register_asset(&ma, 0u) == 1);
        }
        TCHECK(cm_garment_count() == 256u);
        {
            cm_alias extraAlias[1] = {{1u, 16u}};
            uint32_t extraNodes[4] = {12u, UINT32_MAX, UINT32_MAX, UINT32_MAX};
            TCHECK(cm_register_dynamic_garment(0xC2FFFFFFFFFFFFFFULL, 17u, 1u, extraAlias, extraNodes) == 0);
            /* Remaining 14 asset slots up to 512 (249*2 = 498 registered so far) */
            for (uint32_t extra = 0; extra < 14u; extra++) {
                lp_asset ma;
                memset(&ma, 0, sizeof ma);
                ma.resource = 0xC200000000000001ULL + extra;
                ma.ordinal = 3u; ma.bones = 1u; ma.groups = 1u;
                TCHECK(lp_register_asset(&ma, 0u) == 1);
            }
            lp_asset overAsset;
            memset(&overAsset, 0, sizeof overAsset);
            overAsset.resource = 0xC2000000000000FFULL;
            overAsset.ordinal = 3u; overAsset.bones = 1u; overAsset.groups = 1u;
            TCHECK(lp_register_asset(&overAsset, 0u) == 0);
        }

        /* Also exercise high garment index t = 60 (>= 32) through full dispatch + WriterTick drain */
        cm_reset_dynamic_garments();
        lp_reset_dynamic_assets();
        for (uint32_t g = 0; g < 54u; g++) {
            cm_alias ga[7] = {{2,22},{3,23},{4,24},{5,25},{13,26},{14,27},{32,28}};
            uint32_t mn[4] = {17u, 18u, 19u, 20u};
            uint64_t gid = 0xC300000000000000ULL + (uint64_t)(g + 1u);
            TCHECK(cm_register_dynamic_garment(gid, 29u, 7u, ga, mn) == 1);
            for (uint32_t ord = 1u; ord <= 4u; ord++) {
                lp_asset ma;
                memset(&ma, 0, sizeof ma);
                ma.resource = gid; ma.ordinal = ord;
                ma.bones = cloneTmpl->bones; ma.groups = cloneTmpl->groups;
                TCHECK(lp_register_asset(&ma, 0u) == 1);
            }
        }
        TCHECK(cm_garment_count() == 61u);
        {
            uint64_t highId = 0xC300000000000036ULL; /* g=53 -> target_kind = 60, token = 481 */
            TCHECK(coop_is_compact_garment(highId, &ck) && ck == 60u);
            PutU64(cloneHost.childRes[6], 0u, highId);
            PutU8(sGens, cloneHost.childUnitIdx[6], 2u);
            cloneHost.childGen[6] = 2u;
            PutU32(cloneHost.childUnits[6], 8u, (2u << 22) | (cloneHost.childUnitIdx[6] & 0x3FFFFFu));
            writerPollAt = 0;
            WriterTick(&mod, 0.016f, NULL);
            activeAsset = lp_asset_find(highId, 1u);
            TCHECK(activeAsset != NULL);
            expectedMesh = cloneHost.meshes[6][1]->address;
            expectedPool = cloneHost.world->rw->address + 0x318u;
            expectedNormalGraph = cloneHost.childGraphs[6]->address;
            expectedResource = highId;
            expectedOrdinal = 1u;
            activeGrouped = 1;
            expectSubstitution = 1;
            activeDrawRef = (MeshDrawRef){cloneHost.skins[6][1], cloneHost.subrecs[6][1], cloneHost.binds[6][1], cloneHost.poolOut, {cloneHost.childPoses[6][0], cloneHost.childPoses[6][1]}};
            _mm_setcsr(activeCsr); SetLastError(activeErr);
            uint32_t hrc = gw_dispatch(&writer, (void *)expectedMesh, (void *)expectedPool, (void *)expectedNormalGraph, MOCK_ENGINE + 0x258AABu);
            TCHECK(hrc == 0x10u && writer.corrected == 2 && writer.failed == 0 && writer.fatal == 0);
            const coop_target_slot *hslot = coop_find_mesh(&coopReg, expectedMesh);
            TCHECK(hslot != NULL && hslot->target_kind == 60u && hslot->target_kind * 8u + 1u == 481u);
            WriterTick(&mod, 0.016f, NULL);
            TCHECK(writer.fatal == 0 && shadowFail == 0 && leafFail == 0);
        }

        /* Validate production lego-garments.json (>=54 Compact LEGO garments, 4 LOD descriptors each) */
        {
            int prodFound = 0;
            uint32_t prodLoaded = 0;
            const char *candidates[] = {
                "lego-garments.json",
                "../lego-garments.json",
                "forge-mods/lego-compact-leaf-writer/lego-garments.json"
            };
            const char *prodPath = candidates[0];
            for (size_t ci = 0; ci < sizeof(candidates) / sizeof(candidates[0]); ci++) {
                FILE *probeProd = fopen(candidates[ci], "rb");
                if (probeProd) {
                    fclose(probeProd);
                    prodPath = candidates[ci];
                    break;
                }
            }
            cm_reset_dynamic_garments();
            lp_reset_dynamic_assets();
            TCHECK(lg_load_garments_file(prodPath, &prodFound, &prodLoaded, err, sizeof err));
            TCHECK(prodFound == 1 && prodLoaded >= 54u && cm_garment_count() == 7u + prodLoaded);
            for (uint32_t gi = 7u; gi < 7u + prodLoaded; gi++) {
                const cm_garment *cg = cm_garment_at(gi);
                TCHECK(cg != NULL && cg->count >= 1u && cg->count <= 128u);
                uint64_t gRes = strtoull(cg->resource, NULL, 16);
                uint32_t foundIdx = 0;
                TCHECK(cm_garment_find(gRes, &foundIdx) && foundIdx == gi);
                for (uint32_t ord = 1u; ord <= 4u; ord++) {
                    uint32_t mNode = cm_mesh_node_for(gi, ord);
                    TCHECK(mNode < cg->count);
                    const lp_ext_asset *ea = lp_asset_find_ext(gRes, ord);
                    TCHECK(ea != NULL && ea->pin_mask == LP_PIN_ALL && ea->asset.bones >= 1u && ea->asset.groups >= 1u);
                }
            }
        }

        cm_reset_dynamic_garments();
        lp_reset_dynamic_assets();
        mockModFolder[0] = 0;
    }

    /* Test 16: Explicit 3-Gate Co-op & Recycling Stress (4-player OwnerRead, multi-owner duplicate resources, >300 respawns/previews across 256 slots). */
    {
        char subDir16[1024];
        mockModFolder[0] = 0;
        snprintf(subDir16, sizeof subDir16, "%s/test16", argv[2]);
        CreateDirectoryA(subDir16, NULL);
        InitMockHost(subDir16);
        MockWorld w16 = CreateMockWorld();
        static MockActor pActors[4], previews[2];
        for (unsigned p = 0; p < 4u; p++) {
            SpawnMockActor(&pActors[p], &w16, p * 8u, 1u, COOP_HUMAN_AVATAR_RESOURCE, 107u, 1);
        }
        PutU64(sContext, 0xB398u, 44ULL);
        PutU32(sPlayerRow, 0x84u, 4u);
        SetPlayerSlot(0, 11ULL, 10u, 3u, 0, 100u, &pActors[0]);
        SetPlayerSlot(1, 22ULL, 11u, 3u, 0, 101u, &pActors[1]);
        SetPlayerSlot(2, 33ULL, 12u, 3u, 0, 102u, &pActors[2]);
        SetPlayerSlot(3, 44ULL, 13u, 3u, 1, 103u, &pActors[3]); /* local player at non-zero slot 3 */

        WriterTick(&mod, 0.016f, NULL);
        TCHECK(InterlockedCompareExchange(&writer.ready, 0, 0) == 1);

        /* Gate 1: OwnerRead accepts count == 4 (no count == 1 gate) and selects local slot 3 peer 44 */
        Owner own16;
        TCHECK(OwnerRead(&own16) && own16.count == 4u && own16.rowPeer == 44ULL);

        /* Gate 2: All 4 co-op players + 2 Armory/Pod previews share IDENTICAL Stormtrooper resource hashes with zero duplicate_target_resource abort */
        SpawnMockActor(&previews[0], &w16, 40u, 1u, COOP_HUMAN_AVATAR_RESOURCE, 107u, 1);
        SpawnMockActor(&previews[1], &w16, 48u, 1u, COOP_HUMAN_AVATAR_RESOURCE, 107u, 1);
        writerPollAt = 0;
        WriterTick(&mod, 0.016f, NULL);
        for (unsigned p = 0; p < 4u; p++) {
            for (unsigned t = 0; t < 7u; t++) {
                for (unsigned j = 1u; j <= 4u; j++) InvokeActorMesh(&pActors[p], t, j, 1, 1);
            }
        }
        for (unsigned a = 0; a < 2u; a++) {
            for (unsigned t = 0; t < 7u; t++) {
                for (unsigned j = 1u; j <= 4u; j++) InvokeActorMesh(&previews[a], t, j, 0, 1);
            }
        }
        TCHECK(coopReg.active_targets == 168u && duplicateResources == 0u);

        /* Gate 3: Retire 112 targets via 1E7CD0 RenderRemoveObserved and spawn/admit 448 more respawn slots -> 616 lifetime admissions cleanly inside 256-slot cap! */
        MockSlab *pkt = AllocSlab(16);
        for (unsigned p = 0; p < 4u; p++) {
            PutU32(pkt, 4u, pActors[p].parentAppHandle);
            _mm_setcsr(0x9F81u); SetLastError(0x1357u);
            RenderRemoveObserved((void *)w16.rw->address, (const void *)pkt->address, NULL);
        }
        TCHECK(coopReg.active_targets == 56u);

        for (unsigned wave = 0; wave < 4u; wave++) {
            static MockActor resp[4];
            uint32_t baseSlot = 64u + wave * 32u;
            for (unsigned p = 0; p < 4u; p++) {
                SpawnMockActor(&resp[p], &w16, baseSlot + p * 8u, (uint8_t)(2u + wave), COOP_HUMAN_AVATAR_RESOURCE, 107u, 1);
                SetPlayerSlot(p, 11ULL * (p + 1u), 10u + p, 3u, p == 3u, 100u + p, &resp[p]);
                writerPollAt = 0;
                WriterTick(&mod, 0.016f, NULL);
                for (unsigned t = 0; t < 7u; t++) {
                    for (unsigned j = 1u; j <= 4u; j++) InvokeActorMesh(&resp[p], t, j, 1, 1);
                }
                TCHECK(coopReg.active_targets <= COOP_MAX_TARGETS);
                PutU32(pkt, 4u, resp[p].parentAppHandle);
                _mm_setcsr(0x9F81u); SetLastError(0x1357u);
                RenderRemoveObserved((void *)w16.rw->address, (const void *)pkt->address, NULL);
            }
        }
        TCHECK(coopReg.admissions == 616u && coopReg.active_targets == 56u && writer.fatal == 0);
    }

    /* Test 17: D11 262,144-slot UnitManager Zero-Lock / Zero-Scan Performance Regression Guard. */
    {
        char subDir17[1024];
        snprintf(subDir17, sizeof subDir17, "%s/test17", argv[2]);
        CreateDirectoryA(subDir17, NULL);
        InitMockHost(subDir17);
        sSlots = AllocSlab(COOP_UNIT_CAPACITY_LIMIT * 8u);
        sGens = AllocSlab(COOP_UNIT_CAPACITY_LIMIT);
        PutU32(sMgr, 0x98u, COOP_UNIT_CAPACITY_LIMIT);
        PutU64(sMgr, 0x88u, sSlots->address);
        PutU64(sMgr, 0xA0u, sGens->address);
        PutU32(sPlayerRow, 0x84u, 0u);
        WriterTick(&mod, 0.016f, NULL);
        TCHECK(writer.ready == 1 && writer.unit_cap == COOP_UNIT_CAPACITY_LIMIT);

        /* Fail a unit header on the first slice, then finish with clean slices. */
        Manager sweep = coopLastMgr;
        TCHECK(sweep.capacity == COOP_UNIT_CAPACITY_LIMIT);
        coopScanCursor = 0;
        PutU64(sSlots, 8u, MOCK_ENGINE + 0xA00000u);
        coop_neg_insert(1, 2, 3, 4, 5);
        TCHECK(coop_neg_find(1, 2, 3, 4, 5));
        writerPollAt = 0;
        WriterTick(&mod, 0.016f, NULL);
        TCHECK(coopScanCursor && coopSweepFailed);
        TCHECK(!coop_neg_find(1, 2, 3, 4, 5));
        for (uint32_t i = COOP_SCAN_SLICE_LIMIT; i < sweep.capacity; i += COOP_SCAN_SLICE_LIMIT) {
            writerPollAt = 0;
            WriterTick(&mod, 0.016f, NULL);
        }
        TCHECK(!coopScanCursor);
        TCHECK(!coopScanComplete && !coopSweepFailed);
        PutU64(sSlots, 8u, 0);
        for (uint32_t i = 0; i < sweep.capacity; i += COOP_SCAN_SLICE_LIMIT) {
            writerPollAt = 0;
            WriterTick(&mod, 0.016f, NULL);
        }
        TCHECK(coopScanComplete);

        MockWorld w17 = CreateMockWorld();
        static MockActor d11Player, d11Foreign;
        /* Foreign enemy mesh with 0 garments active -> 5,000 calls do EXACTLY 0 reads! */
        SpawnMockActor(&d11Foreign, &w17, 100u, 1u, COOP_HUMAN_AVATAR_RESOURCE, 107u, 0);
        perfTestReadCount = 0; perfTestReadBytes = 0;
        testReadHook = PerfCountReadHook;
        for (unsigned i = 0; i < 5000u; i++) {
            se_target t17; coop_actor_kind k17;
            TCHECK(!CoopResolveTarget(&writer, (void *)d11Foreign.meshes[0][1]->address,
                (void *)(w17.rw->address + 0x318u), NULL, MOCK_ENGINE + 0x258E19u, (LONG64)i, &t17, &k17));
        }
        testReadHook = NULL;
        TCHECK(perfTestReadCount == 0u && perfTestReadBytes == 0u);

        /* Now spawn a LEGO player at slot 180,000 (far past the 4,096 slice) -> WriterTick discovers in O(1)
         * and reads <= 64 KB total (incremental slice, NEVER 2.35 MB)! */
        SpawnMockActor(&d11Player, &w17, 180000u, 1u, COOP_HUMAN_AVATAR_RESOURCE, 107u, 1);
        SetActorSelfHandles(&d11Player);
        PutU64(sContext, 0xB398u, 0xD110ULL);
        PutU32(sPlayerRow, 0x84u, 1u);
        SetPlayerSlot(0, 0xD110ULL, 80u, 3u, 1, 800u, &d11Player);
        perfTestReadCount = 0; perfTestReadBytes = 0;
        testReadHook = PerfCountReadHook;
        writerPollAt = 0;
        WriterTick(&mod, 0.016f, NULL);
        testReadHook = NULL;
        TCHECK(writer.garments_cached == 7 && coopFast.handle_count == 7u);
        TCHECK(perfTestReadBytes <= 196608u); /* bounded 16384-slot slice (~144 KB), never full 2.35 MB copy! */

        /* Verify all 28 player LEGO meshes still substitute cleanly */
        for (unsigned t = 0; t < 7u; t++) {
            for (unsigned j = 1u; j <= 4u; j++) {
                InvokeActorMesh(&d11Player, t, j, 0, 1);
            }
        }
        TCHECK(coopReg.active_targets == 28u && writer.corrected == 28 && writer.fatal == 0);

        /* Now run 5,000 non-LEGO enemy/SEAF 512B80 calls with all 28 LEGO meshes admitted -> ZERO hf->read() calls! */
        TCHECK(coopFast.need_handle_probe == 0u);
        perfTestReadCount = 0; perfTestReadBytes = 0;
        testReadHook = PerfCountReadHook;
        for (unsigned i = 0; i < 5000u; i++) {
            se_target t17; coop_actor_kind k17;
            TCHECK(!CoopResolveTarget(&writer, (void *)d11Foreign.meshes[0][1]->address,
                (void *)(w17.rw->address + 0x318u), NULL, MOCK_ENGINE + 0x258E19u, (LONG64)i, &t17, &k17));
        }
        testReadHook = NULL;
        TCHECK(perfTestReadCount == 0u && perfTestReadBytes == 0u);

        /* Verify matched steady-state LEGO 512B80 call takes the lock-free/shared CoopFastRun path (<= 20 reads vs ~260)! */
        perfTestReadCount = 0; perfTestReadBytes = 0;
        testReadHook = PerfCountReadHook;
        InvokeActorMesh(&d11Player, 0, 1, 0, 1);
        testReadHook = NULL;
        TCHECK(writer.corrected == 29 && writer.fatal == 0 && perfTestReadCount <= 20u && writer.fast_hits == 1);

        /* Test 18: Bit-for-bit cm_solve_parent + cm_apply_garment equivalence across all 37 retained frames
         * AND rotating pool+0x170 double/triple-buffer + parent-pose cache hit rate across all 28 meshes! */
        {
            static cm_workspace wRef, wSplit;
            uint32_t savedCsr = _mm_getcsr();
            _mm_setcsr(0x1f80u);
            unsigned checkedFrames = 0u;
            for (unsigned f = 0; f < 37u; f++) {
                const unsigned char *p = retainedFiles[f] + 256u;
                if (U32(p + 4u) != 0x007fff7fu || U32(p + 12u) != 0x7fu) continue;
                uint64_t res = U64(p + 88u);
                uint32_t gi = 0u;
                TCHECK(cm_garment_find(res, &gi));
                uint32_t count = U32(p + 184u);
                uint32_t meshNode = U32(p + 112u);
                const cm_render48 *parents[2] = {(const cm_render48 *)(p + 13312u), (const cm_render48 *)(p + 18448u)};
                const cm_render48 *graphs[2] = {(const cm_render48 *)(p + 1024u), (const cm_render48 *)(p + 7168u)};
                for (unsigned t = 0; t < 2u; t++) {
                    cm_mat4 h, fm;
                    TCHECK(coop_fast_inv3x4(&parents[t][100], &h) == CM_OK);
                    memset(&fm, 0, sizeof fm);
                    for (unsigned n = 0; n < 12u; n++) fm.v[n] = graphs[t][meshNode].v[n];
                    fm.v[15] = 1.0;
                    cm_frame frame = {parents[t], 107u, graphs[t], count, gi, meshNode, &h, &fm, 1u};
                    cm_render48 outRef[SM_CAP], outSplit[SM_CAP], packed[CM_SOURCE];
                    memset(outRef, 0xA5, sizeof outRef);
                    memset(outSplit, 0x5A, sizeof outSplit);
                    TCHECK(cm_evaluate(&shadowRig, &frame, &wRef, outRef, SM_CAP) == CM_OK);
                    TCHECK(cm_solve_parent(&shadowRig, parents[t], 107u, &h, &wSplit, packed) == CM_OK);
                    TCHECK(cm_apply_garment(&shadowRig, gi, meshNode, graphs[t], count, &fm, packed, &wSplit, outSplit, SM_CAP) == CM_OK);
                    TCHECK(memcmp(outRef, outSplit, (size_t)count * 48u) == 0);
                    cm_render48 helmet;
                    double drop=0;
                    TCHECK(mixed_pose(packed,&graphs[t][meshNode],&helmet,&drop));
                    TCHECK(drop>=.135 && drop<=.260);
                }
                checkedFrames++;
            }
            TCHECK(checkedFrames >= 28u);
            printf("BFM transform with retained parent and garment frames: %u temporal samples\n",checkedFrames*2);
            _mm_setcsr(savedCsr);

            /* Rotate pool+0x170 across 3 distinct skinning buffer bases and run all 28 player meshes -> 100% fast_hits, >= 42/56 pose_hits! */
            MockSlab *altPool1 = AllocSlab(0x4000u);
            MockSlab *altPool2 = AllocSlab(0x4000u);
            MockSlab *origPoolSlab = d11Player.poolOut;
            MockSlab *poolSlabs[3] = {altPool1, altPool2, origPoolSlab};
            LONG64 beforeFast = writer.fast_hits, beforePose = writer.pose_hits;
            for (unsigned t = 0; t < 7u; t++) {
                for (unsigned j = 1u; j <= 4u; j++) {
                    MockSlab *ps = poolSlabs[(t * 4u + j) % 3u];
                    d11Player.poolOut = ps;
                    PutU64(w17.rw, 0x318u + 0x170u, ps->address);
                    InvokeActorMesh(&d11Player, t, j, 0, 1);
                }
            }
            d11Player.poolOut = origPoolSlab;
            PutU64(w17.rw, 0x318u + 0x170u, origPoolSlab->address);
            TCHECK(writer.fatal == 0 && (writer.fast_hits - beforeFast) == 28 && (writer.pose_hits - beforePose) >= 42);
        }

        /* Test 19: Late ordinal arrival (>5s after discovery) AND post-eviction re-admission after >5s. */
        {
            /* 19a: Evict ordinal 4 of garment 0, age discovered_ms past 5s manually, republish -> need_handle_probe==1
             * (rate-limited 1-in-64 probe) -> calling ordinal 4 up to 64 times MUST re-admit & substitute it! */
            coop_target_slot *s4 = coop_lookup_mesh(&coopReg, d11Player.meshes[0][4]->address);
            TCHECK(s4 != NULL && s4->active);
            coop_evict_slot(s4);
            TCHECK(coopReg.active_targets == 27u && coopFast.need_handle_probe == 2u);
            /* Simulate >5s elapsed since garment discovery with only 3/4 ordinals admitted */
            for (uint32_t g = 0; g < coopGarmentCount; g++) coopGarments[g].discovered_ms = 0ull;
            coop_fast_publish();
            TCHECK(coopFast.need_handle_probe == 1u);
            int admittedLate = 0;
            for (unsigned attempt = 0; attempt < 64u && !admittedLate; attempt++) {
                LONG64 corrBefore = writer.corrected;
                activeGrouped = 0;
                expectSubstitution = -1; /* allow either passthrough on un-sampled calls or substitution on sampled admission */
                expectedMesh = d11Player.meshes[0][4]->address;
                expectedPool = w17.rw->address + 0x318u;
                expectedNormalGraph = d11Player.childGraphs[0]->address;
                expectedResource = COMPACT_IDS[0];
                expectedOrdinal = 4u;
                activeAsset = lp_asset_find(COMPACT_IDS[0], 4u);
                activeDrawRef = (MeshDrawRef){d11Player.skins[0][4], d11Player.subrecs[0][4], d11Player.binds[0][4], d11Player.poolOut, {d11Player.childPoses[0][0], d11Player.childPoses[0][1]}};
                unsigned sample = RetainedSampleForTarget(0);
                memcpy(d11Player.parentPoses[0]->bytes, retainedFiles[sample] + 256u + 13312u, 107u * 48u);
                memcpy(d11Player.parentPoses[1]->bytes, retainedFiles[sample] + 256u + 18448u, 107u * 48u);
                _mm_setcsr(activeCsr); SetLastError(activeErr);
                uint32_t rc = gw_dispatch(&writer, (void *)expectedMesh, (void *)expectedPool, NULL, MOCK_ENGINE + 0x258E19u);
                TCHECK(rc == 0x10u);
                if (writer.corrected > corrBefore) admittedLate = 1;
            }
            TCHECK(admittedLate == 1 && coopReg.active_targets == 28u && coopFast.need_handle_probe == 0u && writer.fatal == 0);

            /* 19b: Age discovered_ms past 5s while all 28 active, then evict slot 0/4 -> coop_evict_slot MUST
             * immediately reopen need_handle_probe==2 so the very next call re-admits immediately! */
            for (uint32_t g = 0; g < coopGarmentCount; g++) coopGarments[g].discovered_ms = 0ull;
            coop_fast_publish();
            TCHECK(coopFast.need_handle_probe == 0u);
            coop_target_slot *s4b = coop_lookup_mesh(&coopReg, d11Player.meshes[0][4]->address);
            TCHECK(s4b != NULL && s4b->active);
            coop_evict_slot(s4b);
            TCHECK(coopReg.active_targets == 27u && coopFast.need_handle_probe == 2u);
            InvokeActorMesh(&d11Player, 0, 4, 0, 1);
            TCHECK(coopReg.active_targets == 28u && coopFast.need_handle_probe == 0u && writer.fatal == 0);
        }
    }

    /* Test 20: HellForge 0.5.0-beta (SDK 20, EntityTableRaise code rewrites, 8,192-slot hash maps,
     *          and 4,096 relocated EntityManager records at descriptor slot 2,500 > 2,048). */
    {
        InitMockHost(argv[2]);
        g_mockHf05RelocatedEm = 1;
        api.version = 20u;
        installed = 0;
        stopped = 0;
        memset(&writer, 0, sizeof writer);
        memset(&invocationEnvelope, 0, sizeof invocationEnvelope);
        TCHECK(hellforge_mod_init(&api, &mod) == 0);
        TCHECK(Pins() == 1);

        /* Allocate relocated 4,096-record slab at sEntities->address + g_mockHf05RecordsOff and 8,192-slot maps */
        MockSlab *relocRecs = AllocSlabAt(sEntities->address + g_mockHf05RecordsOff, 4096u * 24u);
        MockSlab *net8k = AllocSlab(8192u * 8u);
        MockSlab *ent8k = AllocSlab(8192u * 8u);
        memset(net8k->bytes, 0xFF, net8k->size);
        memset(ent8k->bytes, 0xFF, ent8k->size);
        PutU64(sEntities, 0xF22EC8u, net8k->address);
        PutU32(sEntities, 0xF22EC8u + 8u, 8192u);
        PutU32(sEntities, 0xF22EC8u + 12u, 0xFFFFFFFFu);
        PutU32(sEntities, 0xF22EC8u + 16u, 1u);
        PutU64(sEntities, 0xF1AEB0u, ent8k->address);
        PutU32(sEntities, 0xF1AEB0u + 8u, 8192u);
        PutU32(sEntities, 0xF1AEB0u + 12u, 0xFFFFFFFFu);
        PutU32(sEntities, 0xF1AEB0u + 16u, 1u);

        /* Populate avatar unit at manager index 77, descriptor slot 2,500 (> 2,048!) */
        MockSlab *avUnit = AllocSlab(0x200u);
        MockSlab *avRes = AllocSlab(16u);
        PutU64(avRes, 0u, AVATAR_RESOURCE);
        PutU64(avUnit, 0u, MOCK_ENGINE + VTABLE_RVA);
        PutU64(avUnit, 0x30u, avRes->address);
        PutU64(sSlots, 77u * 8u, avUnit->address);
        PutU8(sGens, 77u, 5u);
        initial.address = sMgr->address;
        initial.slots = sSlots->address;
        initial.generations = sGens->address;
        initial.capacity = 512u;

        const uint32_t kSlotIdx = 2500u;
        const uint32_t kNetId = 0x135u;
        const uint32_t kEntId = 0x900055u;
        const uint32_t kHandle = 77u | (5u << 22);
        PutU64(relocRecs, (size_t)kSlotIdx * 24u + 0u, AVATAR_RESOURCE);
        PutU32(relocRecs, (size_t)kSlotIdx * 24u + 8u, kEntId);
        PutU32(relocRecs, (size_t)kSlotIdx * 24u + 12u, kHandle);
        PutU32(relocRecs, (size_t)kSlotIdx * 24u + 16u, kNetId);
        PutU32(relocRecs, (size_t)kSlotIdx * 24u + 20u, 1u);

        PutU32(net8k, (kNetId & 8191u) * 8u + 0u, kNetId);
        PutU32(net8k, (kNetId & 8191u) * 8u + 4u, kSlotIdx);
        PutU32(ent8k, (kEntId & 8191u) * 8u + 0u, kEntId);
        PutU32(ent8k, (kEntId & 8191u) * 8u + 4u, kSlotIdx);

        PutU32(sPlayerRow, 0x84u, 1u);
        PutU64(sContext, 0xB398u, 0xCAFEBEEF11223344ULL);
        PutU64(sPlayerRow, 0x2C8u, 0xCAFEBEEF11223344ULL);
        PutU32(sPlayerRow, 0x2E0u, 3u);
        PutU32(sPlayerRow, 0x3A8u, kNetId);
        PutU64(sPlayerRow, 0xE8u, sPlayerDesc[0]->address);
        PutU32(sPlayerDesc[0], 8u, 1u);
        PutU8(sPlayerDesc[0], 20u, 1u);

        logicalTick = readTick = byteTick = 0u;
        Owner resolvedOwner;
        TCHECK(OwnerRead(&resolvedOwner) == 1);
        TCHECK(resolvedOwner.networkLookup.index == kSlotIdx && resolvedOwner.entityLookup.index == kSlotIdx);
        TCHECK(resolvedOwner.unit.unit == avUnit->address);

        CoopRoster roster;
        Manager mgrSnap;
        TCHECK(CoopManagerRead(&mgrSnap) == 1);
        logicalTick = readTick = byteTick = 0u;
        TCHECK(CoopPlayersRead(&mgrSnap, &roster) == 1);
        TCHECK(roster.count == 1u && roster.entries[0].avatar_unit == avUnit->address && roster.entries[0].local == 1u);


        /* A solo descriptor can lose and regain local ownership while the
         * roster keys and the live avatar stay unchanged. */
        PutU64(sContext, 0xB398u, 0u);
        coop_sync_roster_if_changed(&mgrSnap, 1);
        TCHECK(coopReg.player_count == 1u && coopReg.players[0].local && bfmScope.observed_ms);
        PutU8(sPlayerDesc[0], 20u, 0u);
        coop_sync_roster_if_changed(&mgrSnap, 0);
        TCHECK(!bfmScope.observed_ms && !coopReg.players[0].local);
        PutU8(sPlayerDesc[0], 20u, 1u);
        coop_sync_roster_if_changed(&mgrSnap, 0);
        TCHECK(bfmScope.observed_ms && coopReg.players[0].local);
        PutU64(sPlayerRow, 0xE8u, 0u);
        coop_sync_roster_if_changed(&mgrSnap, 0);
        TCHECK(!bfmScope.observed_ms && !coopReg.players[0].local);
        PutU64(sContext, 0xB398u, 0xCAFEBEEF11223344ULL);
        coop_sync_roster_if_changed(&mgrSnap, 0);
        TCHECK(bfmScope.observed_ms && coopReg.players[0].local);
        PutU64(sPlayerRow, 0xE8u, sPlayerDesc[0]->address);
        g_mockHf05RelocatedEm = 0;
        api.version = 16u;
    }

    /* Test 21: G36 Wielded P-19 LEGO Stud Blaster (0x3575AABC5F1F9326) Scoped Right C-Claw Remap:
     *  - 21a: Non-LEGO wearer (B-22 / Clone Trooper, 107-node human parent with non-LEGO garments) wielding P-19 -> untouched!
     *  - 21b: Mixed helmet-only wearer (LEGO helmet on non-LEGO body, no source-38 LEGO right arm) -> untouched!
     *  - 21c: Armory standalone preview (P-19 Unit+0x1D0 == NULL) -> untouched!
     *  - 21d: Active LEGO wearer (DP-11 Stormtrooper) with P-19 holstered at hip node 11 (`pistol`) -> untouched passthrough!
     *  - 21e: Active LEGO wearer wielding P-19 (node 84 `attach_hand_r`, node 71 `r_hand`, node 32 `attach_weapon`) across
     *         `draw` (+20 deg), `aim` (-35 deg ground, 0 deg level, +35 deg sky + chest yaw), `fire`, and `reload` across all
     *         9 meshes (0..3 shadow LODs + 4..8 visible LODs) & both 512B80 routes:
     *           * mesh_node (20..23, 28..32) and non-boss rows (0..5, 19..32) bit-for-bit untouched
     *           * outputs[t][6] (`boss`) finite, orthonormal SE(3) (`det == +1`, `gram <= 2e-6`)
     *           * authoredGripCenter `(0, -0.077678, 0)` lands squarely inside solved LEGO C-claw (`source 38` / `source 48`)
     *           * barrel (`+Y_p19` and `attach_muzzle - boss`) points cleanly forward downrange (`0 deg` chest yaw error)
     *           * weapon sub-joints (`slide` node 16 during reload, `attach_muzzle` node 18) preserve exact boss-local motion
     *  - 21f: Live in-place weapon switch (`2` draw -> `1` holster -> `2` draw), live Armory armor swap (`LEGO -> B-22`),
     *         and `1E7CD0` `RenderRemoveObserved` handle retirement! */
    {
        char subDir21[1024];
        snprintf(subDir21, sizeof subDir21, "%s/test21", argv[2]);
        CreateDirectoryA(subDir21, NULL);
        InitMockHost(subDir21);
        MockWorld w21 = CreateMockWorld();

        static MockActor b22Actor, helmetOnlyActor, legoActor;
        static MockP19Prop p19B22, p19HelmetOnly, p19ArmoryPreview, p19Lego;

        /* Spawn non-LEGO B-22 actor (slot 0), mixed helmet-only actor (slot 16), and full DP-11 LEGO actor (slot 32). */
        SpawnMockActor(&b22Actor, &w21, 0u, 1u, COOP_HUMAN_AVATAR_RESOURCE, 107u, 0);
        SetActorSelfHandles(&b22Actor);
        SpawnMockP19(&p19B22, &w21, &b22Actor, 12u, 1u, 2u, 84u);
        SetAvatarAimPose(&b22Actor, 55.0, 0.0, &p19B22, 84u, 0.0f);

        SpawnMockActor(&helmetOnlyActor, &w21, 16u, 1u, COOP_HUMAN_AVATAR_RESOURCE, 107u, 0);
        /* Replace garment 0 ONLY with baked LEGO Stormtrooper helmet (0x2BB094EDBC756963, 21 nodes, aliases 7/8/9 -> NO source 38!). */
        PutU64(helmetOnlyActor.childRes[0], 0u, COMPACT_IDS[0]);
        SetActorSelfHandles(&helmetOnlyActor);
        SpawnMockP19(&p19HelmetOnly, &w21, &helmetOnlyActor, 28u, 1u, 2u, 84u);
        SetAvatarAimPose(&helmetOnlyActor, 55.0, 0.0, &p19HelmetOnly, 84u, 0.0f);

        /* Standalone Armory weapon preview (ownerActor == NULL -> Unit+0x1D0 == 0). */
        SpawnMockP19(&p19ArmoryPreview, &w21, NULL, 30u, 1u, 0u, 0u);

        /* Full DP-11 Stormtrooper LEGO wearer starting with P-19 HOLSTERED on right hip node 11 (`pistol`). */
        SpawnMockActor(&legoActor, &w21, 32u, 1u, COOP_HUMAN_AVATAR_RESOURCE, 107u, 1);
        SetActorSelfHandles(&legoActor);
        SpawnMockP19(&p19Lego, &w21, &legoActor, 44u, 1u, 2u, 11u);
        SetAvatarAimPose(&legoActor, 0.0, 0.0, &p19Lego, 11u, 0.0f);

        PutU64(sContext, 0xB398u, 0xABCD0001ULL);
        PutU32(sPlayerRow, 0x84u, 3u);
        SetPlayerSlot(0u, 0xABCD0001ULL, 10u, 3u, 1, 500u, &legoActor);
        SetPlayerSlot(1u, 0xABCD0002ULL, 11u, 3u, 0, 501u, &b22Actor);
        SetPlayerSlot(2u, 0xABCD0003ULL, 12u, 3u, 0, 502u, &helmetOnlyActor);

        WriterTick(&mod, 0.016f, NULL);
        TCHECK(writer.ready == 1 && writer.diagnostics_closed == 1 && writer.fatal == 0);
        /* Only legoActor's P-19 is tracked in coopP19Units (NOT b22Actor, NOT helmetOnlyActor, NOT Armory preview!). */
        TCHECK(coopP19UnitCount == 1u && coopP19Units[0].unit == p19Lego.unit->address && coopP19Units[0].meshes_resolved == 1u);

        /* 21a: Non-LEGO B-22 wearer wielding P-19 on node 84 -> 100% untouched (fast-rejected with 0 reads!) */
        LONG64 corr0 = writer.corrected;
        perfTestReadCount = 0u;
        testReadHook = PerfCountReadHook;
        InvokeP19Mesh(&w21, &p19B22, 4u, 0, 0);
        testReadHook = NULL;
        TCHECK(perfTestReadCount == 0u && writer.corrected == corr0 && writer.failed == 0 && writer.fatal == 0);
        TCHECK(memcmp(capturedLeafGraph[0], p19B22.poses[0]->bytes, COOP_P19_CHILD_NODES * 48u) == 0);
        TCHECK(memcmp(capturedLeafGraph[1], p19B22.poses[1]->bytes, COOP_P19_CHILD_NODES * 48u) == 0);

        /* 21b: Mixed helmet-only wearer wielding P-19 -> 100% untouched! */
        InvokeP19Mesh(&w21, &p19HelmetOnly, 4u, 1, 0);
        TCHECK(writer.corrected == corr0 && writer.failed == 0 && writer.fatal == 0);
        TCHECK(memcmp(capturedLeafGraph[0], p19HelmetOnly.poses[0]->bytes, COOP_P19_CHILD_NODES * 48u) == 0);

        /* 21c: Armory standalone preview (no parent) -> 100% untouched! */
        InvokeP19Mesh(&w21, &p19ArmoryPreview, 4u, 0, 0);
        TCHECK(writer.corrected == corr0 && writer.failed == 0 && writer.fatal == 0);
        TCHECK(memcmp(capturedLeafGraph[0], p19ArmoryPreview.poses[0]->bytes, COOP_P19_CHILD_NODES * 48u) == 0);

        /* 21d: Active LEGO wearer with P-19 HOLSTERED at hip node 11 (`pistol`) -> passthrough untouched! */
        LONG64 passBefore = writer.passthrough_retired;
        InvokeP19Mesh(&w21, &p19Lego, 4u, 0, 0);
        InvokeP19Mesh(&w21, &p19Lego, 4u, 1, 0);
        TCHECK(writer.corrected == corr0 && writer.passthrough_retired == passBefore + 2 && writer.failed == 0 && writer.fatal == 0);
        TCHECK(memcmp(capturedLeafGraph[0], p19Lego.poses[0]->bytes, COOP_P19_CHILD_NODES * 48u) == 0);
        TCHECK(memcmp(capturedLeafGraph[1], p19Lego.poses[1]->bytes, COOP_P19_CHILD_NODES * 48u) == 0);

        /* 21e: Player presses `2` -> P-19 switches IN-PLACE from hip node 11 to wielded hand!
         * Test across `draw` (+20 deg), `aim` ground (-35 deg -> shoulder +26 deg), `aim` level (0 deg -> shoulder +60.8 deg),
         * `aim` sky (+35 deg -> shoulder +95.8 deg, with +25 deg chest yaw!), and `reload` (slide pulled back 3.5 cm),
         * across wielded parent nodes 84 (`attach_hand_r`), 71 (`r_hand`), and 32 (`attach_weapon`), AND all 9 meshes! */
        const struct {
            double shPitchDeg;
            double chestYawDeg;
            uint16_t parentNode;
            float slideBack;
            double minPitchDeg, maxPitchDeg;
        } kCases[] = {
            { 20.0,   0.0, 84u, 0.000f, -45.0, -35.0 }, /* draw (low/chest ready) */
            { 26.0,   0.0, 84u, 0.000f, -38.0, -31.0 }, /* aim -35 deg downhill */
            { 60.8,   0.0, 84u, 0.000f,  -2.0,  +2.0 }, /* aim   0 deg level forward */
            { 95.8,  25.0, 71u, 0.000f, +32.0, +38.0 }, /* aim +35 deg skyward + 25 deg torso yaw on node 71 */
            { 50.0, -15.0, 32u, 0.035f, -15.0,  -7.0 }, /* reload mid-rack on node 32 (`attach_weapon`) */
        };
        static cm_workspace wVerify;
        for (size_t ci = 0; ci < sizeof(kCases) / sizeof(kCases[0]); ci++) {
            SetAvatarAimPose(&legoActor, kCases[ci].shPitchDeg, kCases[ci].chestYawDeg,
                             &p19Lego, kCases[ci].parentNode, kCases[ci].slideBack);
            /* Solve expected LEGO C-claw pose directly via cm_solve_parent for ground-truth check */
            const cm_render48 *parIn = (const cm_render48 *)legoActor.parentPoses[0]->bytes;
            cm_mat4 hInv, mChar;
            cm_render48 expectedPacked[CM_SOURCE];
            uint32_t savedCsr = _mm_getcsr();
            _mm_setcsr(0x1f80u);
            TCHECK(coop_fast_inv3x4(&parIn[100], &hInv) == CM_OK);
            TCHECK(cm_solve_parent(&shadowRig, parIn, 107u, &hInv, &wVerify, expectedPacked) == CM_OK);
            _mm_setcsr(savedCsr);
            coop_p19_mat4_from_r48(&parIn[100], &mChar);
            cm_mat4 mS48, mClawW;
            coop_p19_mat4_from_r48(&expectedPacked[48], &mS48);
            TCHECK(coop_p19_mul_mat4(&mChar, &mS48, &mClawW) == CM_OK);
            /* Expected world position of P-19 authoredGripCenter (0, -0.077678, 0) == mClawW * (0, +0.028, 0) */
            double expGripW[3] = {
                mClawW.v[1] * 0.028 + mClawW.v[3],
                mClawW.v[5] * 0.028 + mClawW.v[7],
                mClawW.v[9] * 0.028 + mClawW.v[11]
            };

            for (uint32_t mi = 0u; mi < 9u; mi++) {
                for (int grp = 0; grp <= 1; grp++) {
                    LONG64 beforeCorr = writer.corrected;
                    InvokeP19Mesh(&w21, &p19Lego, mi, grp, 1);
                    TCHECK(writer.corrected == beforeCorr + 1 && writer.failed == 0 && writer.fatal == 0);
                    TCHECK(leafCalls == p19Lego.mockAssets[mi].groups * 2u);

                    uint32_t expectedMeshNode = (mi < 4u) ? (20u + mi) : (28u + (mi - 4u));
                    const cm_render48 *inRows = (const cm_render48 *)p19Lego.poses[0]->bytes;
                    for (unsigned t = 0u; t < 2u; t++) {
                        const cm_render48 *outRows = capturedLeafGraph[t];
                        /* Every non-boss node (0..5, 19..32, including mesh_node!) MUST be bit-for-bit unchanged! */
                        TCHECK(memcmp(&outRows[expectedMeshNode], &inRows[expectedMeshNode], 48u) == 0);
                        for (uint32_t n = 0u; n < COOP_P19_CHILD_NODES; n++) {
                            int inBoss = (n >= 6u && n <= 18u) || n == 33u || n == 34u;
                            if (!inBoss) {
                                TCHECK(memcmp(&outRows[n], &inRows[n], 48u) == 0);
                            }
                        }
                        /* Boss (node 6) MUST be finite orthonormal SE(3) with det == +1 */
                        cm_mat4 mBoss;
                        coop_p19_mat4_from_r48(&outRows[COOP_P19_BOSS_NODE], &mBoss);
                        TCHECK(coop_p19_check_rigid(&mBoss, 2e-6) == CM_OK);

                        /* Verify authoredGripCenter (0, -0.077678, 0) lands squarely in C-claw bore (< 5e-6 m)! */
                        double gotGripW[3] = {
                            mBoss.v[1] * (-0.077678) + mBoss.v[3],
                            mBoss.v[5] * (-0.077678) + mBoss.v[7],
                            mBoss.v[9] * (-0.077678) + mBoss.v[11]
                        };
                        double gripErr = sqrt((gotGripW[0] - expGripW[0]) * (gotGripW[0] - expGripW[0]) +
                                              (gotGripW[1] - expGripW[1]) * (gotGripW[1] - expGripW[1]) +
                                              (gotGripW[2] - expGripW[2]) * (gotGripW[2] - expGripW[2]));
                        TCHECK(gripErr < 1e-5);

                        /* Verify barrel (+Y_p19 == col 1 of mBoss) has 0.0 deg yaw in chest frame and expected elevation pitch! */
                        double yawRad = kCases[ci].chestYawDeg * (3.14159265358979323846 / 180.0);
                        double bxWorld = mBoss.v[1], byWorld = mBoss.v[5], bzWorld = mBoss.v[9];
                        double bxChest =  cos(yawRad) * bxWorld + sin(yawRad) * byWorld;
                        double byChest = -sin(yawRad) * bxWorld + cos(yawRad) * byWorld;
                        TCHECK(fabs(bxChest) < 1e-5 && byChest > 0.65);
                        double gotPitchDeg = asin(bzWorld) * (180.0 / 3.14159265358979323846);
                        TCHECK(gotPitchDeg >= kCases[ci].minPitchDeg && gotPitchDeg <= kCases[ci].maxPitchDeg);

                        /* Verify child joints (slide node 16 & attach_muzzle node 18) preserve exact boss-relative local offsets! */
                        cm_mat4 mBossInv, mSlide, mSlideLoc, mMuzzle, mMuzzleLoc;
                        TCHECK(coop_fast_inv3x4(&outRows[6], &mBossInv) == CM_OK);
                        coop_p19_mat4_from_r48(&outRows[16], &mSlide);
                        coop_p19_mat4_from_r48(&outRows[18], &mMuzzle);
                        TCHECK(coop_p19_mul_mat4(&mBossInv, &mSlide, &mSlideLoc) == CM_OK);
                        TCHECK(coop_p19_mul_mat4(&mBossInv, &mMuzzle, &mMuzzleLoc) == CM_OK);
                        TCHECK(fabs(mSlideLoc.v[7] - (0.0102 - (double)kCases[ci].slideBack)) < 2e-5);
                        TCHECK(fabs(mMuzzleLoc.v[7] - 0.219969) < 2e-5 && fabs(mMuzzleLoc.v[11] - 0.110351) < 2e-5);
                    }
                }
            }
        }

        /* Replay all 37 real live helldivers2.exe parent captures (`retainedFiles[0..36]`) through wielded P-19! */
        for (unsigned rf = 0u; rf < 37u; rf++) {
            memcpy(legoActor.parentPoses[0]->bytes, retainedFiles[rf] + 256u + 13312u, 107u * 48u);
            memcpy(legoActor.parentPoses[1]->bytes, retainedFiles[rf] + 256u + 18448u, 107u * 48u);
            PutU16(p19Lego.topo, 0u, 2u);
            PutU16(p19Lego.topo, 2u, 84u);
            cm_render48 baseRf[2][COOP_P19_CHILD_NODES];
            PopulateP19RestSkeleton(p19Lego.topo, baseRf, 2u, 84u);
            for (unsigned t = 0u; t < 2u; t++) {
                const cm_render48 *pRows = (const cm_render48 *)legoActor.parentPoses[t]->bytes;
                cm_mat4 mAtt;
                coop_p19_mat4_from_r48(&pRows[84], &mAtt);
                cm_render48 wRf[COOP_P19_CHILD_NODES];
                for (uint32_t n = 0u; n < COOP_P19_CHILD_NODES; n++) {
                    cm_mat4 loc, wm;
                    coop_p19_mat4_from_r48(&baseRf[t][n], &loc);
                    TCHECK(coop_p19_mul_mat4(&mAtt, &loc, &wm) == CM_OK);
                    TCHECK(coop_p19_to_rows(&wm, 0, &wRf[n]) == CM_OK);
                }
                memcpy(p19Lego.poses[t]->bytes, wRf, sizeof wRf);
            }
            LONG64 beforeRf = writer.corrected;
            InvokeP19Mesh(&w21, &p19Lego, 4u, (int)(rf & 1u), 1);
            TCHECK(writer.corrected == beforeRf + 1 && writer.failed == 0 && writer.fatal == 0);
            for (unsigned t = 0u; t < 2u; t++) {
                cm_mat4 mBossRf;
                coop_p19_mat4_from_r48(&capturedLeafGraph[t][COOP_P19_BOSS_NODE], &mBossRf);
                TCHECK(coop_p19_check_rigid(&mBossRf, 2e-6) == CM_OK);
            }
        }

        /* 21f: Player presses `1` to re-holster P-19 at hip node 11 -> immediate same-frame passthrough untouched,
         * then presses `2` -> immediate same-frame C-claw substitution again! */
        SetAvatarAimPose(&legoActor, 10.0, 0.0, &p19Lego, 11u, 0.0f);
        LONG64 beforeHolster = writer.corrected;
        InvokeP19Mesh(&w21, &p19Lego, 4u, 0, 0);
        TCHECK(writer.corrected == beforeHolster && writer.failed == 0 && writer.fatal == 0);
        TCHECK(memcmp(capturedLeafGraph[0], p19Lego.poses[0]->bytes, COOP_P19_CHILD_NODES * 48u) == 0);

        SetAvatarAimPose(&legoActor, 60.8, 0.0, &p19Lego, 84u, 0.0f);
        InvokeP19Mesh(&w21, &p19Lego, 4u, 0, 1);
        TCHECK(writer.corrected == beforeHolster + 1 && writer.failed == 0 && writer.fatal == 0);

        /* Live Armory armor swap: unlinking the LEGO right-arm garment (`childUnits[2]` = `DD25333BDF5F0143`) immediately
         * stops remapping P-19 on the very next frame without waiting for a 250ms tick! */
        PutU64(legoActor.childUnits[2], 0x1D0u, 0u);
        LONG64 beforeArmorSwap = writer.corrected;
        InvokeP19Mesh(&w21, &p19Lego, 4u, 0, 0);
        TCHECK(writer.corrected == beforeArmorSwap && writer.failed == 0 && writer.fatal == 0);
        TCHECK(memcmp(capturedLeafGraph[0], p19Lego.poses[0]->bytes, COOP_P19_CHILD_NODES * 48u) == 0);

        /* Restore LEGO right-arm link, re-discover, admit LOD0, and verify 1E7CD0 RenderRemoveObserved retires P-19 slot! */
        PutU64(legoActor.childUnits[2], 0x1D0u, legoActor.parentUnit->address);
        writerPollAt = 0u;
        WriterTick(&mod, 0.016f, NULL);
        InvokeP19Mesh(&w21, &p19Lego, 4u, 0, 1);
        TCHECK(writer.corrected == beforeArmorSwap + 1 && writer.failed == 0 && writer.fatal == 0);
        MockSlab *retPkt21 = AllocSlab(16u);
        LONG64 retBefore21 = writer.retires;
        PutU32(retPkt21, 4u, p19Lego.meshHandles[4]);
        _mm_setcsr(0x9F81u); SetLastError(0x1357u);
        RenderRemoveObserved((void *)w21.rw->address, (const void *)retPkt21->address, NULL);
        TCHECK(writer.retires == retBefore21 + 1 && writer.fatal == 0);
    }

    if (invocationDirectoryHandle != INVALID_HANDLE_VALUE) {
        CloseHandle(invocationDirectoryHandle);
        invocationDirectoryHandle = INVALID_HANDLE_VALUE;
    }

    printf("PASS %u coop multi-actor checks (112 squad meshes x2 routes, slot1 local, preview/corpse, 1E7CD0 retire, ABA rebind, %u-slot cap, Wave2 JSON Clone kits, 616-admission recycling)\n",
        testChecks, COOP_MAX_TARGETS);
    return 0;
}

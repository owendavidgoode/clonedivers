/* SDK 16 native driver using the exported bridge's raw-field ownership/replay layer.
 * 0.4.5: Retries a pending ownership check after a temporary lookup failure.
 * 0.4.4: Qualifies a private Empire-only E-Web effect independently of aircraft.
 * 0.4.2: Updates Clonedivers r28 patch_40 Republic/CIS air-wing UNIT pins (LODStep[0].visible_height_max=100.0f).
 * 0.4.0: Adds Clonedivers r26 Republic air wing closure support (ARC-170 strafe/110mm, BTL-B Y-Wing
 * airstrike/500kg/cluster, LAAT/i Gunship smoke/gas/napalm) alongside EmpireDivers r52 TIE Fighter/Bomber.
 * 0.3.1: Expands staged-closure verification across all 5 texture tiers ([0]=full, [1]=lighter,
 * [2]=reduced1024, [3]=reduced512, [4]=potato256) with cross-part tier coherence.
 * 0.3.0: Acquires/holds 0x2C26BC4C6592FA14 (eagle_base) residency via SDK load_package() first, falling back to
 * build-25480438 pinned game.dll RefcountedPackageSystem when kRefPackages omits eagle_base
 * (fail-closed if pins mismatch), plus 4-player concurrent Eagle sortie tracking. */
#include "hellforge_mod.h"
#include "hellforge_content.h"
#include "hellforge_lua.h"
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "assets.h"
#include "clone_eagle_assets.h"
#include "asset_gate.h"
#include "package_pin.h"

#define FLIGHT 0x4e401cc877093220ull
#define EAGLE_PACKAGE 0x2c26bc4c6592fa14ull
#define EAGLE_STORM_ENTITY 0x0bd0f9d59048e9d1ull
#define ENEMY_VULTURE_STRAFE_NAME "clonedivers/chaos/v1/enemy_vulture_strafe"
#define ENEMY_VULTURE_STRAFE_ENTITY 0x7da414fb24e482dbull
#define UNIT "UnitComponentData"
#define EAGLE "EagleComponentData"

typedef struct Delivery {
    const char* name;
    const char* modEntityName;
    uint64_t entity, model, cloneModel;
    uint32_t stratagem; /* zero for autonomous deliveries */
} Delivery;
static const Delivery deliveries[] = {
    {"strafe",               NULL,                      0x23a60681dd4383ecull, TIE_FIGHTER, CLONE_FIGHTER, HF_STRATAGEM_EAGLE_STRAFING_RUN},
    {"airstrike",            NULL,                      0x2ea01cb1676aca29ull, TIE_BOMBER,  CLONE_BOMBER, HF_STRATAGEM_EAGLE_AIRSTRIKE},
    {"smoke",                NULL,                      0x1b3bcadabc7ef8d6ull, TIE_BOMBER,  CLONE_GUNSHIP, HF_STRATAGEM_EAGLE_SMOKE_STRIKE},
    {"500kg",                NULL,                      0xe44b691dc039a505ull, TIE_BOMBER,  CLONE_BOMBER, HF_STRATAGEM_EAGLE_500KG_BOMB},
    {"cluster",              NULL,                      0x9d4f7cb4eb34515dull, TIE_BOMBER,  CLONE_BOMBER, HF_STRATAGEM_EAGLE_CLUSTER_BOMB},
    {"gas",                  NULL,                      0xdbb286ad7ed9df96ull, TIE_BOMBER,  CLONE_GUNSHIP, HF_STRATAGEM_EAGLE_GAS_AIRSTRIKE},
    {"napalm",               NULL,                      0x27bb558c893383ccull, TIE_BOMBER,  CLONE_GUNSHIP, HF_STRATAGEM_EAGLE_NAPALM_AIRSTRIKE},
    {"110mm",                NULL,                      0x397792815583da29ull, TIE_FIGHTER, CLONE_FIGHTER, HF_STRATAGEM_EAGLE_110MM_ROCKET_PODS},
    {"eagle_storm",          NULL,                      EAGLE_STORM_ENTITY,    TIE_FIGHTER, CLONE_FIGHTER, 0},
    {"enemy_vulture_strafe", ENEMY_VULTURE_STRAFE_NAME, ENEMY_VULTURE_STRAFE_ENTITY, TIE_FIGHTER, CIS_FIGHTER, 0}
};
#define DELIVERY_COUNT (sizeof deliveries / sizeof deliveries[0])
#define REQUIRED_DELIVERY_COUNT 9u

static uint64_t DeliveryModel(size_t i)
{
    return (g_activePack == TIE_PACK_CLONES) ? deliveries[i].cloneModel : deliveries[i].model;
}

static const char* IdleReadyStatus(void)
{
    return (g_activePack == TIE_PACK_CLONES)
        ? "ARC-170 strafe/110mm, Y-Wing bombing, LAAT/i support; package resident"
        : "Fighter strafe/110mm, Bomber bombing; package resident";
}

typedef struct Snapshot { int present; uintptr_t unitAt, eagleAt; unsigned char unit[136], eagle[152]; } Snapshot;

typedef struct TieSortie {
    int active;
    uint32_t sortieId;
    uint32_t entity;
    uint32_t network;
    uint32_t authority;
    int deliveryIdx;
    int playerSlot;
    uint64_t resource;
    uint64_t model;
    uint64_t startedMs;
} TieSortie;

typedef struct TieBeacon {
    int active;
    uint32_t type;
    uint32_t thrower;
    int playerSlot;
    float position[3];
    uint64_t timestampMs;
} TieBeacon;

static const HfApi* hf;
static HfMod* bridgeMod;
static int (*bridgeInfo)(HfLuaInfo*);
static HfMod* (*bridgeRegister)(const char*);
static int (*bridgeSet)(HfMod*, const char*, uint64_t, uint32_t, uint32_t, double, uint64_t, uint32_t);
static int (*bridgeClear)(HfMod*, const char*, uint64_t, uint32_t, uint32_t);
static int (*bridgeGet)(HfMod*, const char*, uint64_t, uint32_t, uint32_t, HfLuaValue*);
static volatile LONG entitiesReady;
static volatile LONG armed;
static volatile LONG lastPackage = -1L;
static int failed, applied;
static uint64_t lastCheck;

static int IsArmed(void) { return InterlockedCompareExchange(&armed, 0L, 0L) != 0L; }
static void SetArmed(int value) { InterlockedExchange(&armed, value ? 1L : 0L); }
static int GetLastPackage(void) { return (int)InterlockedCompareExchange(&lastPackage, 0L, 0L); }
static void SetLastPackage(int value) { InterlockedExchange(&lastPackage, (LONG)value); }

/* Build-25480438 direct RefcountedPackageSystem fallback state (only when hf->load_package lacks eagle_base). */
static int directPkgMode;      /* 0=try SDK load_package, 1=pinned direct RefcountedPackageSystem, -1=refused */
static int directPinsChecked;
static int directPinsOk;
static int directRequested;
static int directRefHeld;      /* 1 when empire-tie-switch holds its own +1 RefcountedPackageRequest refcount */
static uintptr_t directRefPkgSys;
static int directResident;
static int directRecheckPending;
static uint64_t directStartMs;
static void (*directReqOverride)(void*, const uint64_t*, uint32_t);
static void (*directRelOverride)(void*, const uint64_t*, uint32_t);
static uint8_t (*directIdleOverride)(void*);

/* 4-player concurrent Eagle sortie tracker (synchronized across worker hf_on_spawn and game thread). */
static SRWLOCK g_tie_lock = SRWLOCK_INIT;
static volatile LONG g_sortie_status_dirty;
static TieSortie g_sorties[TIE_MAX_SORTIES];
static TieBeacon g_beacons[TIE_MAX_BEACONS];
static uint32_t g_nextSortieId = 1u;
static unsigned g_beaconCursor;
static unsigned g_activeSortieCount;
static unsigned g_peakConcurrentSorties;

static uint32_t g_presentDeliveriesMask;
static uint32_t g_verifiedDeliveriesMask;
static uint64_t g_verifiedDeliveryModels[DELIVERY_COUNT];

static void PublishVerifiedDeliveries(uint32_t presentMask)
{
    uint64_t models[DELIVERY_COUNT];
    for (size_t i = 0; i < DELIVERY_COUNT; i++) models[i] = DeliveryModel(i);
    AcquireSRWLockExclusive(&g_tie_lock);
    g_verifiedDeliveriesMask = presentMask;
    memcpy(g_verifiedDeliveryModels, models, sizeof g_verifiedDeliveryModels);
    ReleaseSRWLockExclusive(&g_tie_lock);
}

static void ClearVerifiedDeliveries(void)
{
    AcquireSRWLockExclusive(&g_tie_lock);
    g_verifiedDeliveriesMask = 0u;
    memset(g_verifiedDeliveryModels, 0, sizeof g_verifiedDeliveryModels);
    ReleaseSRWLockExclusive(&g_tie_lock);
}

static int IsModDeliveryExpected(size_t i)
{
    if (!deliveries[i].modEntityName) return 1;
    if (hf && hf->size >= offsetof(HfApi, find) + sizeof hf->find && hf->find)
        return hf->find(HF_KIND_ENTITY, deliveries[i].modEntityName) == deliveries[i].entity;
    return 0;
}

static int SnapshotAll(Snapshot out[DELIVERY_COUNT])
{
    for (size_t i = 0; i < DELIVERY_COUNT; i++)
    {
        uint32_t unitStride = 0, eagleStride = 0;
        memset(&out[i], 0, sizeof out[i]);
        out[i].unitAt = hf->component_record(UNIT, deliveries[i].entity, &unitStride);
        out[i].eagleAt = hf->component_record(EAGLE, deliveries[i].entity, &eagleStride);
        if (deliveries[i].modEntityName && !IsModDeliveryExpected(i) && !out[i].unitAt && !out[i].eagleAt)
        {
            out[i].present = 0;
            continue;
        }
        /* component_record refuses shared records. Also require disjoint delivery storage. */
        if (!out[i].unitAt || !out[i].eagleAt || unitStride != 136 || eagleStride != 152 ||
            hf->read(out[i].unitAt, out[i].unit, 136) || hf->read(out[i].eagleAt, out[i].eagle, 152)) return 0;
        for (size_t j = 0; j < i; j++)
            if (out[j].present && (out[i].unitAt == out[j].unitAt || out[i].eagleAt == out[j].eagleAt)) return 0;
        out[i].present = 1;
    }
    return 1;
}

static uint64_t Model(const Snapshot* s) { uint64_t value; memcpy(&value, s->unit, 8); return value; }
static int ModelsCorrect(const Snapshot all[DELIVERY_COUNT])
{
    for (size_t i = 0; i < DELIVERY_COUNT; i++) if (all[i].present && Model(&all[i]) != DeliveryModel(i)) return 0;
    return 1;
}

/* Build 25480438 references.json lists only the E/MG-101 for visual row 83.
 * Only an exact original effect in a single visual slot can be substituted.
 * The bridge owns the edit and removes its own value on clear or unload. */
#define EWEB_TABLE "ProjectileSettings"
#define EWEB_ROW 83u
static uint32_t ewebOwned;
static unsigned ewebLogCount;

static int ClearEweb(HfMod* mod)
{
    if (!ewebOwned) return 1;
    int ok = bridgeMod && bridgeClear && bridgeClear(bridgeMod, EWEB_TABLE, EWEB_ROW, ewebOwned, HF_TYPE_U64);
    if (ewebLogCount < 8)
    {
        hf->log(mod, "E-Web private effect released=%d", ok);
        ++ewebLogCount;
    }
    if (ok) ewebOwned = 0;
    return ok;
}

static void StopEweb(HfMod* mod, const char* reason)
{
    ewebVerified = 0;
    ClearEweb(mod);
    if (ewebLogCount < 8)
    {
        hf->log(mod, "E-Web private effect off: %s", reason);
        ++ewebLogCount;
    }
}

static void UpdateEweb(HfMod* mod, int assetsIntact)
{
    if (!ewebVerified || g_activePack != TIE_PACK_EMPIRE || !assetsIntact)
    {
        if (ewebOwned || ewebVerified) StopEweb(mod, "asset or mode changed");
        return;
    }
    HfLuaInfo info = {0};
    info.size = sizeof info;
    if (!bridgeInfo(&info) || !(info.ready & 4u)) return;
    HfLuaValue a = {0}, b = {0}, id = {0};
    if (!bridgeGet(bridgeMod, EWEB_TABLE, EWEB_ROW, 0, HF_TYPE_U32, &id) || id.now != EWEB_ROW ||
        !bridgeGet(bridgeMod, EWEB_TABLE, EWEB_ROW, 0x48, HF_TYPE_U64, &a) ||
        !bridgeGet(bridgeMod, EWEB_TABLE, EWEB_ROW, 0x70, HF_TYPE_U64, &b))
    { StopEweb(mod, "effect fields unavailable"); return; }
    if (ewebOwned)
    {
        if (a.now_u64 != EWEB_RED || b.now_u64 != 0)
            StopEweb(mod, "bridge ownership lost");
        return;
    }
    if (a.now_u64 != EWEB_GREEN || b.now_u64 != 0 || a.holder || b.holder)
    { StopEweb(mod, "unexpected effect pair"); return; }
    const uint32_t offset = 0x48u;
    if (!bridgeSet(bridgeMod, EWEB_TABLE, EWEB_ROW, offset, HF_TYPE_U64, 0, EWEB_RED, 0))
    { StopEweb(mod, "visual edit refused"); return; }
    ewebOwned = offset;
    HfLuaValue readback = {0};
    if (!bridgeGet(bridgeMod, EWEB_TABLE, EWEB_ROW, offset, HF_TYPE_U64, &readback) || readback.now_u64 != EWEB_RED)
    { StopEweb(mod, "visual edit readback failed"); return; }
    if (ewebLogCount < 8)
    {
        hf->log(mod, "E-Web private red effect verified row=%u offset=%u", EWEB_ROW, offset);
        ++ewebLogCount;
    }
}

static int ClearAll(HfMod* mod)
{
    ClearVerifiedDeliveries();
    if (!bridgeMod || !bridgeClear) return 1;
    int ok = ClearEweb(mod);
    for (size_t i = 0; i < DELIVERY_COUNT; i++)
    {
        if (deliveries[i].modEntityName && !(g_presentDeliveriesMask & (1u << i)) && !IsModDeliveryExpected(i))
        {
            uint32_t dummy = 0;
            if (!hf || !hf->component_record || !hf->component_record(UNIT, deliveries[i].entity, &dummy))
                continue;
        }
        if (!bridgeClear(bridgeMod, UNIT, deliveries[i].entity, 0, HF_TYPE_U64)) ok = 0;
    }
    g_presentDeliveriesMask = 0;
    hf->log(mod, "cleared bridge model edits result=%d", ok);
    return ok;
}

static void ClearSorties(void)
{
    AcquireSRWLockExclusive(&g_tie_lock);
    memset(g_sorties, 0, sizeof g_sorties);
    memset(g_beacons, 0, sizeof g_beacons);
    g_beaconCursor = 0;
    g_activeSortieCount = 0;
    ReleaseSRWLockExclusive(&g_tie_lock);
    InterlockedExchange(&g_sortie_status_dirty, 0L);
}

static void RefreshSortieCountLocked(void)
{
    unsigned count = 0;
    for (unsigned i = 0; i < TIE_MAX_SORTIES; i++) if (g_sorties[i].active) count++;
    g_activeSortieCount = count;
    if (count > g_peakConcurrentSorties) g_peakConcurrentSorties = count;
}

static void UpdateActiveSortieStatus(HfMod* mod)
{
    if (!IsArmed() || failed || !hf || !hf->set_status) return;
    AcquireSRWLockShared(&g_tie_lock);
    unsigned active = g_activeSortieCount;
    unsigned peak = g_peakConcurrentSorties;
    ReleaseSRWLockShared(&g_tie_lock);
    if (active > 0)
    {
        char status[128];
        snprintf(status, sizeof status, "%s active sorties=%u (peak=%u); package resident",
                 g_activePack == TIE_PACK_CLONES ? "Republic air wing" : "TIE",
                 active, peak);
        hf->set_status(mod, status);
    }
    else hf->set_status(mod, IdleReadyStatus());
}

static void PruneExpiredSorties(HfMod* mod, uint64_t now, int on_main_thread)
{
    typedef struct ExpiredLog { uint32_t id; int deliveryIdx; uint32_t entity; } ExpiredLog;
    ExpiredLog expired[TIE_MAX_SORTIES];
    unsigned n_expired = 0;
    AcquireSRWLockExclusive(&g_tie_lock);
    for (unsigned i = 0; i < TIE_MAX_SORTIES; i++)
    {
        if (!g_sorties[i].active) continue;
        if (now >= g_sorties[i].startedMs && (now - g_sorties[i].startedMs) >= TIE_SORTIE_TTL_MS)
        {
            expired[n_expired].id = g_sorties[i].sortieId;
            expired[n_expired].deliveryIdx = g_sorties[i].deliveryIdx;
            expired[n_expired].entity = g_sorties[i].entity;
            n_expired++;
            memset(&g_sorties[i], 0, sizeof g_sorties[i]);
        }
    }
    if (n_expired > 0) RefreshSortieCountLocked();
    ReleaseSRWLockExclusive(&g_tie_lock);
    for (unsigned k = 0; k < n_expired; k++)
    {
        hf->log(mod, "sortie end id=%u delivery=%s entity=%u reason=ttl_expired",
            expired[k].id, deliveries[expired[k].deliveryIdx].name, expired[k].entity);
    }
    if (n_expired > 0)
    {
        if (on_main_thread) UpdateActiveSortieStatus(mod);
        else InterlockedExchange(&g_sortie_status_dirty, 1L);
    }
}

static int ResolvePlayerSlot(HfMod* mod, uint32_t entity)
{
    if (!hf || !hf->read || !hf->global || !hf->entity_of_network ||
        !entity || entity == UINT32_MAX) return -1;
    uintptr_t pm = (uintptr_t)hf_global_PlayerManager(mod);
    if (pm < 65536) return -1;
    uint32_t count = 0;
    if (hf->read(pm + 0x84u, &count, 4) != 0 || count == 0 || count > 4u) return -1;
    for (uint32_t i = 0; i < count; i++)
    {
        uint32_t net = 0;
        if (hf->read(pm + 0x3A8u + 0x20u * i, &net, 4) != 0 || net == 0x7FFFu) continue;
        if (hf->entity_of_network(mod, net) == entity) return (int)i;
    }
    return -1;
}

static void Fail(HfMod* mod, const char* why)
{
    failed = 1; SetArmed(0);
    ClearAll(mod);
    ClearSorties();
    hf->log(mod, "off: %s", why);
    hf->set_status(mod, why);
}

static void DisarmForPackageReload(HfMod* mod, const char* why)
{
    if (IsArmed())
    {
        SetArmed(0);
        applied = 0;
        ClearAll(mod);
        if (hf && hf->log) hf->log(mod, "disarmed delivery switches: %s", why);
        if (!failed && hf && hf->set_status) hf->set_status(mod, "Waiting for Eagle package residency");
    }
    else
    {
        ClearVerifiedDeliveries();
    }
}

static int Apply(HfMod* mod)
{
    Snapshot before[DELIVERY_COUNT], after[DELIVERY_COUNT];
    if (!SnapshotAll(before))
    { Fail(mod, "delivery records absent, shared or wrong stride"); return 0; }
    uint32_t presentMask = 0;
    for (size_t i = 0; i < DELIVERY_COUNT; i++)
    {
        if (!before[i].present) continue;
        presentMask |= (uint32_t)(1u << i);
        uint64_t target = DeliveryModel(i);
        uint64_t current = Model(&before[i]);
        HfLuaValue live;
        memset(&live, 0, sizeof live);
        if (!bridgeGet(bridgeMod, UNIT, deliveries[i].entity, 0, HF_TYPE_U64, &live) || live.now_u64 != current ||
            (current != FLIGHT && !((applied || deliveries[i].modEntityName) && current == target)))
        { Fail(mod, "delivery model conflict or unreadable bridge field"); return 0; }
    }
    g_presentDeliveriesMask = presentMask;
    for (size_t i = 0; i < DELIVERY_COUNT; i++)
    {
        if (!before[i].present) continue;
        uint64_t target = DeliveryModel(i);
        if (!bridgeSet(bridgeMod, UNIT, deliveries[i].entity, 0, HF_TYPE_U64, 0, target, 0))
        { Fail(mod, "model assignment refused, rollback requested"); return 0; }
    }
    if (!SnapshotAll(after) || !ModelsCorrect(after))
    { Fail(mod, "model readback failed, rollback requested"); return 0; }
    for (size_t i = 0; i < DELIVERY_COUNT; i++)
    {
        if (!before[i].present)
        {
            if (after[i].present) { Fail(mod, "delivery presence changed mid-apply"); return 0; }
            continue;
        }
        uint64_t target = DeliveryModel(i);
        if (!after[i].present || after[i].unitAt != before[i].unitAt || after[i].eagleAt != before[i].eagleAt ||
            memcmp(after[i].unit+8, before[i].unit+8, 128) || memcmp(after[i].eagle, before[i].eagle, 152))
        { Fail(mod, "delivery storage or non-model controls changed"); return 0; }
        hf->log(mod, "assigned delivery=%s entity=%016llx model=%016llx unit=%p eagle=%p controls=exact package=resident",
            deliveries[i].name, (unsigned long long)deliveries[i].entity, (unsigned long long)target,
            (void*)after[i].unitAt, (void*)after[i].eagleAt);
    }
    PublishVerifiedDeliveries(presentMask);
    applied = 1;
    SetArmed(1);
    hf->set_status(mod, IdleReadyStatus());
    return 1;
}

static void CallPkgRequest(uintptr_t gbase, void* sys, const uint64_t* ids, uint32_t count)
{
    if (directReqOverride) { directReqOverride(sys, ids, count); return; }
    typedef void (*PkgReqFn)(void*, const uint64_t*, uint32_t);
    ((PkgReqFn)(gbase + TIE_PKG_REQUEST_RVA))(sys, ids, count);
}

static void CallPkgRelease(uintptr_t gbase, void* sys, const uint64_t* ids, uint32_t count)
{
    if (directRelOverride) { directRelOverride(sys, ids, count); return; }
    typedef void (*PkgRelFn)(void*, const uint64_t*, uint32_t);
    ((PkgRelFn)(gbase + TIE_PKG_RELEASE_RVA))(sys, ids, count);
}

static int CallPkgsIdle(uintptr_t gbase)
{
    if (directIdleOverride) return (int)directIdleOverride(NULL);
    typedef uint8_t (*PkgIdleFn)(void*);
    return (int)(((PkgIdleFn)(gbase + TIE_PKG_IDLE_RVA))(NULL));
}

/* Returns: 1 = map inspected ok, 0 = pkgSys transiently unavailable, -1 = mapEntries unreadable or OOM. */
static int InspectEagleRefMap(uintptr_t gbase, uintptr_t* pkgSysOut, uint32_t* mapCapOut,
                              uint32_t* usedOut, int* alreadyPresentOut, uint64_t* refCountOut, int* headroomOut)
{
    uintptr_t pkgSys = 0, mapEntries = 0;
    uint32_t mapCap = 0;
    uint64_t emptyKey = 0;
    if (!TieReadPtr(hf->read, gbase + TIE_PKG_SYSTEM_RVA, &pkgSys) ||
        !TieReadPtr(hf->read, pkgSys + 0x00u, &mapEntries) ||
        hf->read(pkgSys + 0x08u, &mapCap, 4) != 0 ||
        hf->read(pkgSys + 0x10u, &emptyKey, 8) != 0 ||
        mapCap < 16u || mapCap > 65536u || (mapCap & (mapCap - 1u)) != 0u)
    {
        return 0;
    }

    uint8_t* mapBuf = (uint8_t*)malloc((size_t)mapCap * 16u);
    if (!mapBuf || hf->read(mapEntries, mapBuf, (size_t)mapCap * 16u) != 0)
    {
        free(mapBuf);
        return -1;
    }

    uint32_t used = 0;
    int alreadyPresent = 0;
    uint64_t refcnt = 0;
    int headroom = TieRefMapInspect(mapBuf, mapCap, emptyKey, EAGLE_PACKAGE, &used, &alreadyPresent, &refcnt);
    free(mapBuf);

    if (pkgSysOut) *pkgSysOut = pkgSys;
    if (mapCapOut) *mapCapOut = mapCap;
    if (usedOut) *usedOut = used;
    if (alreadyPresentOut) *alreadyPresentOut = alreadyPresent;
    if (refCountOut) *refCountOut = refcnt;
    if (headroomOut) *headroomOut = headroom;
    return 1;
}

static void ReleaseEagleDirect(HfMod* mod)
{
    if (!directRefHeld)
    {
        directRefPkgSys = 0;
        directRequested = 0;
        directResident = 0;
        directRecheckPending = 0;
        directStartMs = 0;
        return;
    }
    if (directPinsOk && hf && hf->read && hf->module_base)
    {
        size_t gsize = 0;
        uintptr_t gbase = hf->module_base("game.dll", &gsize);
        if (gbase && gsize >= TIE_GAME_MIN_IMAGE_SIZE)
        {
            uintptr_t pkgSys = 0;
            int alreadyPresent = 0;
            uint64_t refcnt = 0;
            if (InspectEagleRefMap(gbase, &pkgSys, NULL, NULL, &alreadyPresent, &refcnt, NULL) == 1 &&
                pkgSys == directRefPkgSys && alreadyPresent && refcnt >= 1ULL)
            {
                uint64_t pkgId = EAGLE_PACKAGE;
                CallPkgRelease(gbase, (void*)pkgSys, &pkgId, 1u);
                if (hf->log)
                    hf->log(mod, "released direct RefcountedPackageRelease(%016llx) on unload (prev_refcnt=%llu)",
                        (unsigned long long)EAGLE_PACKAGE, (unsigned long long)refcnt);
            }
        }
    }
    directRefHeld = 0;
    directRefPkgSys = 0;
    directRequested = 0;
    directResident = 0;
    directRecheckPending = 0;
    directStartMs = 0;
}

/* Acquire/hold 0x2C26BC4C6592FA14 via build-25480438 pinned RefcountedPackageSystem when hf->load_package lacks it. */
static int AcquireEagleDirect(HfMod* mod, uint64_t now)
{
    if (directPkgMode < 0) return 0;

    if (!hf || !hf->read || !hf->read_code || !hf->module_base) {
        directPkgMode = -1;
        Fail(mod, "missing SDK read_code/module_base for direct eagle_base package pins");
        return 0;
    }

    size_t gsize = 0, esize = 0;
    uintptr_t gbase = hf->module_base("game.dll", &gsize);
    uintptr_t ebase = hf->module_base("helldivers2.exe", &esize);

    if (!directPinsChecked) {
        char err[192];
        err[0] = 0;
        directPinsChecked = 1;
        directPinsOk = TieVerifyPackagePins(hf->read_code, gbase, gsize, ebase, esize, err, sizeof err);
        if (!directPinsOk) {
            directPkgMode = -1;
            Fail(mod, err[0] ? err : "build 25480438 package pins mismatch; safe fallback disabled");
            return 0;
        }
        hf->log(mod, "verified build 25480438 RefcountedPackageSystem pins (game+0x%X, game+0x%X, game+0x%X, exe+0x%X, exe+0x%X)",
            TIE_PKG_REQUEST_RVA, TIE_PKG_RELEASE_RVA, TIE_PKG_IDLE_RVA, TIE_EXE_HAS_LOADED_RVA, TIE_EXE_FIND_RVA);
    }
    if (!directPinsOk) { directPkgMode = -1; return 0; }

    /* Steady-state residency re-verification: never trust directResident if engine unloaded eagle_base.
     * When directRecheckPending is set (after StateChange), always inspect the refmap too. */
    if (directResident && directRefHeld && !directRecheckPending) {
        if (TiePackageResidentExe(hf->read, ebase, esize, EAGLE_PACKAGE))
            return HF_PACKAGE_RESIDENT;
        hf->log(mod, "direct Eagle package=%016llx no longer resident in engine list; re-acquiring",
            (unsigned long long)EAGLE_PACKAGE);
        directResident = 0;
        directRequested = 0;
        directStartMs = now;
    } else if (directResident && !directRefHeld) {
        directResident = 0;
        if (directStartMs == 0) directStartMs = now;
    }

    int recheck = directRecheckPending;
    directRecheckPending = 0;

    uintptr_t pkgSys = 0;
    uint32_t mapCap = 0, used = 0;
    int alreadyPresent = 0, headroom = 0;
    uint64_t refcnt = 0;
    int mapRes = InspectEagleRefMap(gbase, &pkgSys, &mapCap, &used, &alreadyPresent, &refcnt, &headroom);
    if (mapRes == 0) {
        /* Renderer residency alone cannot complete a transition check.
         * Keep the ownership check due until the table can be inspected. */
        if (recheck) directRecheckPending = 1;
        if (directStartMs == 0) directStartMs = now;
        if (now >= directStartMs && (now - directStartMs) > TIE_PKG_TIMEOUT_MS) {
            directPkgMode = -1;
            Fail(mod, "RefcountedPackageSystem unavailable for direct eagle_base load (timeout)");
            return 0;
        }
        return HF_PACKAGE_LOADING;
    }
    if (mapRes < 0) {
        directPkgMode = -1;
        Fail(mod, "unable to inspect game package reference map");
        return 0;
    }

    /* If pkgSys changed or an external teardown removed eagle_base from the refmap, drop directRefHeld and re-acquire. */
    if (directRefHeld && (pkgSys != directRefPkgSys || !alreadyPresent || refcnt == 0ULL)) {
        hf->log(mod, "direct Eagle package=%016llx refmap hold lost (present=%d refcnt=%llu); re-requesting",
            (unsigned long long)EAGLE_PACKAGE, alreadyPresent, (unsigned long long)refcnt);
        directRefHeld = 0;
        directRefPkgSys = 0;
        directRequested = 0;
        directResident = 0;
        directStartMs = now;
    }

    if (!directRefHeld) {
        if (!headroom) {
            directPkgMode = -1;
            char msg[160];
            snprintf(msg, sizeof msg, "Eagle package refmap >= 75%% full (%u/%u); refusing direct request", used, mapCap);
            Fail(mod, msg);
            return 0;
        }

        /* Acquire our own +1 session refcount even when alreadyPresent==1 (incrementing an existing key uses
         * 0 new hash slots and survives mission-exit RefcountedPackageRelease by external holders). */
        uint64_t pkgId = EAGLE_PACKAGE;
        CallPkgRequest(gbase, (void*)pkgSys, &pkgId, 1u);
        directRefHeld = 1;
        directRefPkgSys = pkgSys;
        directRequested = 1;
        directStartMs = now;
        hf->log(mod, "direct RefcountedPackageRequest(%016llx) issued (already_present=%d prev_refcnt=%llu map used=%u/%u)",
            (unsigned long long)EAGLE_PACKAGE, alreadyPresent, (unsigned long long)refcnt, used, mapCap);
    }

    /* Post-StateChange re-verification while already resident & ref-held: do NOT require global CallPkgsIdle
     * because unrelated ship/mission packages stream during scene transitions while eagle_base stays resident. */
    if (directResident && directRefHeld) {
        if (TiePackageResidentExe(hf->read, ebase, esize, EAGLE_PACKAGE)) {
            directStartMs = 0;
            return HF_PACKAGE_RESIDENT;
        }
        hf->log(mod, "direct Eagle package=%016llx no longer resident%s; re-acquiring",
            (unsigned long long)EAGLE_PACKAGE, recheck ? " on state recheck" : "");
        directResident = 0;
        directRequested = 0;
        directStartMs = now;
    }

    if (TiePackageResidentExe(hf->read, ebase, esize, EAGLE_PACKAGE) && CallPkgsIdle(gbase)) {
        directResident = 1;
        directStartMs = 0;
        hf->log(mod, "direct Eagle package=%016llx verified resident in engine list (ref_held=%d)",
            (unsigned long long)EAGLE_PACKAGE, directRefHeld);
        return HF_PACKAGE_RESIDENT;
    }

    if (directStartMs == 0) directStartMs = now;
    if (now >= directStartMs && (now - directStartMs) > TIE_PKG_TIMEOUT_MS) {
        directPkgMode = -1;
        Fail(mod, "direct eagle_base package load timed out after 90s");
        return 0;
    }
    return HF_PACKAGE_LOADING;
}

static void Ready(HfMod* mod, HfEvent event, void* user)
{
    (void)event; (void)user;
    hf->log(mod, "entity data ready; pending definition/replay verification");
    InterlockedExchange(&entitiesReady, 1);
}

static void StateChange(HfMod* mod, const HfStateEvent* event, void* user)
{
    (void)user;
    if (!event) return;

    unsigned active = 0;
    if (event->to != HF_STATE_MISSION)
    {
        AcquireSRWLockShared(&g_tie_lock);
        active = g_activeSortieCount;
        ReleaseSRWLockShared(&g_tie_lock);
        /* Always wipe sorties AND stale g_beacons[] on mission exit even when active == 0. */
        ClearSorties();
        if (active > 0 && hf && hf->log)
            hf->log(mod, "cleared %u active Eagle sorties on mission exit (to=%u)", active, event->to);
    }

    if (directPkgMode == 1)
    {
        directRecheckPending = 1;
        lastCheck = 0;
        if (directPinsOk && hf && hf->read && hf->module_base)
        {
            size_t esize = 0;
            uintptr_t ebase = hf->module_base("helldivers2.exe", &esize);
            if (!TiePackageResidentExe(hf->read, ebase, esize, EAGLE_PACKAGE))
            {
                if (directResident || directStartMs == 0) directStartMs = GetTickCount64();
                directResident = 0;
                directRequested = 0;
                SetLastPackage(HF_PACKAGE_LOADING);
                DisarmForPackageReload(mod, "Eagle package not resident on state transition");
            }
        }
    }

    if (event->to != HF_STATE_MISSION && active > 0 && IsArmed() && !failed && hf && hf->set_status)
        hf->set_status(mod, IdleReadyStatus());
}

static void Tick(HfMod* mod, float dt, void* user)
{
    (void)dt; (void)user;
    if (failed || InterlockedCompareExchange(&entitiesReady, 0L, 0L) == 0L) return;
    if (!bridgeMod)
    {
        bridgeMod = bridgeRegister("clonedivers.empire-tie-switch");
        if (!bridgeMod) { Fail(mod, "lua bridge registration failed"); return; }
    }
    uint64_t now = GetTickCount64();
    PruneExpiredSorties(mod, now, 1);
    if (InterlockedExchange(&g_sortie_status_dirty, 0L) != 0L)
        UpdateActiveSortieStatus(mod);
    if (now - lastCheck < 1000) return;
    lastCheck = now;

    int package = 0;
    if (directPkgMode == 0)
    {
        package = hf->load_package ? hf->load_package(mod, EAGLE_PACKAGE) : 0;
        if (package == 0)
        {
            hf->log(mod, "hf->load_package(%016llx) returned 0 (kRefPackages miss); trying build 25480438 direct package fallback",
                (unsigned long long)EAGLE_PACKAGE);
            directPkgMode = 1;
            directStartMs = now;
            package = AcquireEagleDirect(mod, now);
            if (failed) return;
        }
    }
    else if (directPkgMode == 1)
    {
        package = AcquireEagleDirect(mod, now);
        if (failed) return;
    }

    if (package != GetLastPackage())
    {
        hf->log(mod, "Eagle package=%016llx state=%d direct=%d closure_parts=%zu",
            (unsigned long long)EAGLE_PACKAGE, package, directPkgMode, activeAssetCount);
        SetLastPackage(package);
    }
    if (!package) { Fail(mod, "Eagle package request failed"); return; }
    if (package != HF_PACKAGE_RESIDENT)
    {
        DisarmForPackageReload(mod, "Eagle package not resident");
        return;
    }
    int currentlyArmed = IsArmed();
    int inMission = currentlyArmed && hf->size >= offsetof(HfApi, game_state) + sizeof hf->game_state &&
                    hf->game_state && hf->game_state(mod) == HF_STATE_MISSION;
    if (!inMission && !AssetsUnchanged()) { Fail(mod, assetError); return; }
    if (ewebVerified || ewebOwned)
        UpdateEweb(mod, inMission || ProofsUnchanged(ewebAssets, ewebProofs, EWEB_COUNT));
    if (!currentlyArmed) { Apply(mod); return; }
    Snapshot current[DELIVERY_COUNT];
    if (!SnapshotAll(current)) { Fail(mod, "delivery model ownership lost"); return; }
    for (size_t i = 0; i < DELIVERY_COUNT; i++)
    {
        if (deliveries[i].modEntityName && current[i].present && !(g_presentDeliveriesMask & (1u << i)))
        { Apply(mod); return; }
    }
    if (!ModelsCorrect(current)) Fail(mod, "delivery model ownership lost");
}

static void Spawn(HfMod* mod, const HfSpawnEvent* event, void* user)
{
    (void)user;
    if (!event) return;
    /* Fast filter before touching shared sortie state or worker-thread locks. */
    int matchedDelivery = -1;
    for (size_t i = 0; i < DELIVERY_COUNT; i++)
    {
        if (event->resource == deliveries[i].entity) { matchedDelivery = (int)i; break; }
    }
    if (matchedDelivery < 0) return;

    uint64_t now = GetTickCount64();
    PruneExpiredSorties(mod, now, 0);

    size_t i = (size_t)matchedDelivery;
    int isArmed = IsArmed();
    int pkgState = GetLastPackage();
    int correct = 0;
    uint64_t expectedModel = 0;

    int matchedSlot = -1;
    uint32_t sortieId = 0;
    unsigned activeCount = 0;

    AcquireSRWLockExclusive(&g_tie_lock);
    correct = isArmed && ((g_verifiedDeliveriesMask & (1u << i)) != 0u);
    expectedModel = g_verifiedDeliveryModels[i] ? g_verifiedDeliveryModels[i] : DeliveryModel(i);
    int bestBeacon = -1;
    uint64_t bestTime = 0;
    for (unsigned b = 0; b < TIE_MAX_BEACONS; b++)
    {
        if (!g_beacons[b].active || g_beacons[b].type != deliveries[i].stratagem) continue;
        if (now >= g_beacons[b].timestampMs && (now - g_beacons[b].timestampMs) <= 10000ull &&
            g_beacons[b].timestampMs >= bestTime)
        {
            bestBeacon = (int)b;
            bestTime = g_beacons[b].timestampMs;
        }
    }
    if (bestBeacon >= 0)
    {
        matchedSlot = g_beacons[bestBeacon].playerSlot;
        g_beacons[bestBeacon].active = 0;
    }

    int slotIdx = -1;
    int oldestIdx = 0;
    for (unsigned s = 0; s < TIE_MAX_SORTIES; s++)
    {
        if (g_sorties[s].active && g_sorties[s].entity == event->entity) { slotIdx = (int)s; break; }
        if (!g_sorties[s].active && slotIdx < 0) slotIdx = (int)s;
        if (g_sorties[s].startedMs < g_sorties[oldestIdx].startedMs) oldestIdx = (int)s;
    }
    if (slotIdx < 0) slotIdx = oldestIdx;

    TieSortie* slot = &g_sorties[slotIdx];
    slot->active = 1;
    slot->sortieId = g_nextSortieId++;
    slot->entity = event->entity;
    slot->network = event->network;
    slot->authority = event->authority;
    slot->deliveryIdx = (int)i;
    slot->playerSlot = matchedSlot;
    slot->resource = event->resource;
    slot->model = expectedModel;
    slot->startedMs = now;
    RefreshSortieCountLocked();
    sortieId = slot->sortieId;
    activeCount = g_activeSortieCount;
    ReleaseSRWLockExclusive(&g_tie_lock);

    InterlockedExchange(&g_sortie_status_dirty, 1L);
    hf->log(mod, "spawn delivery=%s resource=%016llx entity=%u network=%u authority=%u slot=%d expected_model=%016llx definition_verified=%d package_state=%d sortie_id=%u active_sorties=%u",
        deliveries[i].name, (unsigned long long)event->resource, event->entity, event->network,
        event->authority, matchedSlot, (unsigned long long)expectedModel, correct, pkgState,
        sortieId, activeCount);
}

static void Stratagem(HfMod* mod, const HfStratagemEvent* event, void* user)
{
    (void)user;
    if (!event || !event->type) return;
    /* Keep unrelated calls out of the finite attribution ring. */
    size_t i = 0;
    while (i < DELIVERY_COUNT && deliveries[i].stratagem != event->type) ++i;
    if (i == DELIVERY_COUNT) return;
    uint64_t now = GetTickCount64();
    int pslot = ResolvePlayerSlot(mod, event->thrower);
    AcquireSRWLockExclusive(&g_tie_lock);
    TieBeacon* b = &g_beacons[g_beaconCursor % TIE_MAX_BEACONS];
    g_beaconCursor++;
    b->active = 1;
    b->type = event->type;
    b->thrower = event->thrower;
    b->playerSlot = pslot;
    memcpy(b->position, event->position, sizeof b->position);
    b->timestampMs = now;
    unsigned activeCount = g_activeSortieCount;
    ReleaseSRWLockExclusive(&g_tie_lock);
    hf->log(mod, "beacon type=%u thrower=%u slot=%d armed=%d package_state=%d active_sorties=%u",
        event->type, event->thrower, pslot, IsArmed(), GetLastPackage(), activeCount);
}

HF_MOD_EXPORT int hellforge_mod_unload(const HfApi* api, HfMod* mod, uint32_t reason)
{
    (void)api; (void)reason;
    if (bridgeMod) ClearAll(mod);
    else ClearVerifiedDeliveries();
    ClearSorties();
    ReleaseEagleDirect(mod);
    SetArmed(0);
    applied = 0;
    SetLastPackage(-1);
    CloseHashProvider();
    return 0;
}

HF_MOD_EXPORT int hellforge_mod_init(const HfApi* api, HfMod* mod)
{
    hf = api;
    if (api->version < 16 || api->size < offsetof(HfApi, entity_of_network)+sizeof api->entity_of_network ||
        strcmp(api->build_id(), "25480438")) return 1;
    HMODULE loader = GetModuleHandleW(L"hellforge_modloader.dll");
#define BIND(v, name) v = (void*)(loader ? GetProcAddress(loader, name) : NULL)
    BIND(bridgeInfo, "hellforge_lua_info"); BIND(bridgeRegister, "hellforge_lua_mod");
    BIND(bridgeSet, "hellforge_lua_set"); BIND(bridgeClear, "hellforge_lua_clear"); BIND(bridgeGet, "hellforge_lua_get");
#undef BIND
    HfLuaInfo info;
    memset(&info, 0, sizeof info);
    info.size = sizeof info;
    if (!bridgeInfo || !bridgeRegister || !bridgeSet || !bridgeClear || !bridgeGet || !bridgeInfo(&info) ||
        info.sdk < 16 || info.bridge != 3 || !info.build || strcmp(info.build, "25480438")) return 1;
    HMODULE bcrypt = LoadLibraryW(L"bcrypt.dll");
    openHash = bcrypt ? (void*)GetProcAddress(bcrypt, "BCryptOpenAlgorithmProvider") : NULL;
    hashBytes = bcrypt ? (void*)GetProcAddress(bcrypt, "BCryptHash") : NULL;
    closeHash = bcrypt ? (void*)GetProcAddress(bcrypt, "BCryptCloseAlgorithmProvider") : NULL;
    CloseHashProvider();
    if (!openHash || !hashBytes || !closeHash || openHash(&sha, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0) return 1;
    wchar_t executable[1024], directory[1100]; DWORD length = GetModuleFileNameW(NULL, executable, 1024);
    wchar_t* slash = wcsrchr(executable, L'\\');
    if (!length || length >= 1024 || !slash) { CloseHashProvider(); return 1; }
    *slash = 0;
    if (swprintf(directory, 1100, L"%ls\\..\\data", executable) < 0) { CloseHashProvider(); return 1; }
    if (!ScanAssets(directory))
    { hf->log(mod, "off: %s", assetError); hf->set_status(mod, assetError); CloseHashProvider(); return 0; }
    if (hf_on_entities_ready(mod, Ready, NULL) || hf_on_game_thread(mod, Tick, NULL) ||
        hf_on_spawn(mod, Spawn, NULL, 0) || hf_on_stratagem(mod, Stratagem, NULL, 0))
    { CloseHashProvider(); return 1; }
    hf_on_state(mod, StateChange, NULL, 0);
    ewebLogCount = 0;
    hf->log(mod, "E-Web private effect qualified=%d", ewebVerified);
    hf->log(mod, "qualified staged closure parts=%zu pack=%s; waiting for Eagle package residency (v0.4.5)",
        activeAssetCount, g_activePack == TIE_PACK_CLONES ? "clones" : "empire");
    return 0;
}

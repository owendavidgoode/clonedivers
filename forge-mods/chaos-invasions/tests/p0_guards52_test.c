#define main ChaosBaselineMain
#include "chaos_test.c"
#undef main

static unsigned g_log_wound_no_base;
static unsigned g_log_wound_no_hook;
static unsigned g_log_wound_installed;
static unsigned g_log_pass_no_hook;
static unsigned g_log_pass_no_base;
static unsigned g_log_pass_pin_mismatch;
static unsigned g_log_pass_init_fail;
static unsigned g_log_pass_attach_fail;
static unsigned g_log_pass_installed;
static unsigned g_log_coop_latch;

static void CaptureLog52(HfMod* m, const char* fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (strstr(buf, "CHAOS_WOUND_POOL_GUARD: installed=0 reason=no_game_base")) ++g_log_wound_no_base;
    if (strstr(buf, "CHAOS_WOUND_POOL_GUARD: installed=0 reason=no_hook_api")) ++g_log_wound_no_hook;
    if (strstr(buf, "CHAOS_WOUND_POOL_GUARD: installed=1")) ++g_log_wound_installed;
    if (strstr(buf, "CHAOS_PASSENGER_HOOKS: installed=0 reason=no_hook_api")) ++g_log_pass_no_hook;
    if (strstr(buf, "CHAOS_PASSENGER_HOOKS: installed=0 reason=no_game_base")) ++g_log_pass_no_base;
    if (strstr(buf, "CHAOS_PASSENGER_HOOKS: installed=0 reason=pin_mismatch")) ++g_log_pass_pin_mismatch;
    if (strstr(buf, "CHAOS_PASSENGER_HOOKS: installed=0 reason=hook_init_failed")) ++g_log_pass_init_fail;
    if (strstr(buf, "CHAOS_PASSENGER_HOOKS: installed=0 reason=hook_attach_failed")) ++g_log_pass_attach_fail;
    if (strstr(buf, "CHAOS_PASSENGER_HOOKS: installed=1")) ++g_log_pass_installed;
    if (strstr(buf, "CHAOS_COOP_MISSION_LATCH:")) ++g_log_coop_latch;
    Log(m, "%s", buf);
}

static unsigned g_mock_hook_calls_52;
static unsigned g_mock_unhook_calls_52;
static int g_mock_hook_fail_on_call_52;

static int MockHook52(HfMod* m, uintptr_t target, void* detour, void** orig)
{
    (void)m; (void)target; (void)detour;
    ++g_mock_hook_calls_52;
    if (g_mock_hook_fail_on_call_52 > 0 && (int)g_mock_hook_calls_52 == g_mock_hook_fail_on_call_52) {
        return -1;
    }
    if (orig) *orig = (void*)(uintptr_t)0x12345678u;
    return 0;
}

static int MockUnhook52(HfMod* m, uintptr_t target)
{
    (void)m; (void)target;
    ++g_mock_unhook_calls_52;
    return 0;
}

static uint8_t g_test_ship_meta_buf[16];
static uint8_t g_test_mount_table_buf[0x24];
static const uint8_t* MockShipMeta52(uint64_t ship)
{
    (void)ship;
    return g_test_ship_meta_buf;
}
static const uint8_t* MockMountTable52(uint64_t unit)
{
    (void)unit;
    return g_test_mount_table_buf;
}

static unsigned g_test_refuse_after_issued_52;
static int RefuseRosterAfterMissionIssued52(uintptr_t address, void* buffer, size_t size)
{
    if (address == (uintptr_t)g_director_mem + CHAOS_DIRECTOR_ROSTER_OFFSET &&
        g_d12_mission_issued > g_test_refuse_after_issued_52) {
        return 1;
    }
    return MockRead(address, buffer, size);
}

static uint8_t g_test_wound_pool_mem[CHAOS_WOUND_BUCKET_STRIDE * 2u];
static uint8_t g_test_wound_mgr_mem[0x800u];
static uint32_t g_test_wound_ht[128u * 2u];
static uintptr_t g_test_wound_descs_ptr[64u];
static uint8_t g_test_wound_descs_mem[64u][0x20u];
static uint8_t g_test_wound_entries_mem[64u * CHAOS_WOUND_ENTRY_STRIDE];

static unsigned g_wound_free_calls;
static uint16_t g_wound_last_free_slot;
static uint32_t g_wound_last_free_bucket;
static unsigned g_wound_clear_calls;
static uint32_t g_wound_last_clear_eid;
static unsigned g_wound_orig_calls;
static int g_wound_orig_saw_free_slot;

static void __fastcall MockWoundFree(void* unused, uint16_t slot, uint32_t bucket)
{
    (void)unused;
    ++g_wound_free_calls;
    g_wound_last_free_slot = slot;
    g_wound_last_free_bucket = bucket;
    uint16_t sentinel = CHAOS_WOUND_SENTINEL;
    uintptr_t bptr = (uintptr_t)g_test_wound_pool_mem + (uintptr_t)bucket * CHAOS_WOUND_BUCKET_STRIDE;
    memcpy((void*)(bptr + 8u + (uintptr_t)slot * 2u), &sentinel, sizeof sentinel);
}

static void __fastcall MockWoundClear(void* mgr, uint32_t eid)
{
    (void)mgr;
    ++g_wound_clear_calls;
    g_wound_last_clear_eid = eid;
}

static uint64_t __fastcall MockWoundAllocOrig(void* mgr, uint32_t eid)
{
    (void)mgr; (void)eid;
    ++g_wound_orig_calls;
    g_wound_orig_saw_free_slot = 0;
    const uint16_t* slots = (const uint16_t*)(g_test_wound_pool_mem + 8u);
    for (unsigned s = 0u; s < 32u; ++s) {
        if (slots[s] == CHAOS_WOUND_SENTINEL) {
            g_wound_orig_saw_free_slot = 1;
            break;
        }
    }
    return 1ULL;
}

static void ResetWoundFixture(uint32_t entry_count, uint32_t cap0, uint32_t cap1)
{
    memset(g_test_wound_pool_mem, 0, sizeof g_test_wound_pool_mem);
    memset(g_test_wound_mgr_mem, 0, sizeof g_test_wound_mgr_mem);
    memset(g_test_wound_ht, 0xFF, sizeof g_test_wound_ht);
    memset(g_test_wound_descs_ptr, 0, sizeof g_test_wound_descs_ptr);
    memset(g_test_wound_descs_mem, 0, sizeof g_test_wound_descs_mem);
    memset(g_test_wound_entries_mem, 0, sizeof g_test_wound_entries_mem);
    if (g_wound_pool_guard.cs_init) DeleteCriticalSection(&g_wound_pool_guard.cs);
    memset(&g_wound_pool_guard, 0, sizeof g_wound_pool_guard);
    ChaosWoundGuardEnsureCs();
    g_wound_free_calls = 0u;
    g_wound_last_free_slot = CHAOS_WOUND_SENTINEL;
    g_wound_last_free_bucket = 99u;
    g_wound_clear_calls = 0u;
    g_wound_last_clear_eid = 0u;
    g_wound_orig_calls = 0u;
    g_wound_orig_saw_free_slot = 0;

    g_test_wound_pool_ptr = (uintptr_t)g_test_wound_pool_mem;
    g_test_wound_invalid_ent = 0xFFFFFFFFu;
    g_test_wound_free_fn = MockWoundFree;
    g_test_wound_clear_fn = MockWoundClear;

    memcpy(g_test_wound_pool_mem + 0x8254u, &cap0, 4u);
    memcpy(g_test_wound_pool_mem + CHAOS_WOUND_BUCKET_STRIDE + 0x8254u, &cap1, 4u);
    for (unsigned b = 0u; b < 2u; ++b) {
        uint16_t* st = (uint16_t*)(g_test_wound_pool_mem + b * CHAOS_WOUND_BUCKET_STRIDE + 8u);
        for (unsigned s = 0u; s < 64u; ++s) st[s] = CHAOS_WOUND_SENTINEL;
    }

    uint32_t ht_cap = 128u, ht_empty = 0xFFFFFFFFu, ht_mult = 1u;
    uintptr_t ht_ptr = (uintptr_t)g_test_wound_ht;
    uintptr_t descs = (uintptr_t)g_test_wound_descs_ptr;
    uintptr_t ents = (uintptr_t)g_test_wound_entries_mem;
    memcpy(g_test_wound_mgr_mem + 0x6C8u, &entry_count, 4u);
    memcpy(g_test_wound_mgr_mem + 0x6D8u, &ht_ptr, 8u);
    memcpy(g_test_wound_mgr_mem + 0x6E0u, &ht_cap, 4u);
    memcpy(g_test_wound_mgr_mem + 0x6E4u, &ht_empty, 4u);
    memcpy(g_test_wound_mgr_mem + 0x6E8u, &ht_mult, 4u);
    memcpy(g_test_wound_mgr_mem + 0x6F0u, &descs, 8u);
    memcpy(g_test_wound_mgr_mem + 0x6F8u, &ents, 8u);
}

static void SetWoundEntry(uint32_t idx, uint32_t eid, uint32_t unit_h, uint16_t slot, uint64_t type_id, float age)
{
    g_test_wound_descs_ptr[idx] = (uintptr_t)g_test_wound_descs_mem[idx];
    memcpy(g_test_wound_descs_mem[idx] + 0x08u, &eid, 4u);
    memcpy(g_test_wound_descs_mem[idx] + 0x0Cu, &unit_h, 4u);
    uint8_t* ent = g_test_wound_entries_mem + (size_t)idx * CHAOS_WOUND_ENTRY_STRIDE;
    memcpy(ent + 0x000u, &slot, 2u);
    memcpy(ent + 0x108u, &age, 4u);
    memcpy(ent + 0x110u, &type_id, 8u);

    uint32_t pos = eid & 127u;
    while (g_test_wound_ht[pos * 2u] != 0xFFFFFFFFu && g_test_wound_ht[pos * 2u] != eid) {
        pos = (pos + 1u) & 127u;
    }
    g_test_wound_ht[pos * 2u] = eid;
    g_test_wound_ht[pos * 2u + 1u] = idx;
}

static void FillWoundBucket(uint32_t bucket, uint32_t cap)
{
    uint16_t* st = (uint16_t*)(g_test_wound_pool_mem + (size_t)bucket * CHAOS_WOUND_BUCKET_STRIDE + 8u);
    for (uint32_t s = 0u; s < cap; ++s) st[s] = (uint16_t)(s + 1u);
}

static void TestWoundPoolGuard52(void)
{
    uint32_t bucket = 99u, cap = 0u;
    uint16_t freed = CHAOS_WOUND_SENTINEL;

    /* 1. Fast path: 31/32 occupied -> 0 rescues, 0 frees. */
    ResetWoundFixture(2u, 32u, 32u);
    FillWoundBucket(0u, 31u);
    SetWoundEntry(0u, 1001u, 501u, CHAOS_WOUND_SENTINEL, 0x10ULL, 1.0f);
    SetWoundEntry(1u, 1002u, 502u, 0u, 0x10ULL, 5.0f);
    CHECK(ChaosWoundEnsureFreeSlot(0u, g_test_wound_mgr_mem, 1001u, &bucket, &cap, &freed) == 0);
    CHECK(g_wound_free_calls == 0u && g_wound_clear_calls == 0u);

    /* 2. Orphaned/leaked pool slot (0x7A3421 bug): 32/32 full, slot 17 owned by nobody -> reclaim slot 17. */
    ResetWoundFixture(32u, 32u, 32u);
    FillWoundBucket(0u, 32u);
    SetWoundEntry(0u, 2000u, 900u, CHAOS_WOUND_SENTINEL, 0x10ULL, 0.0f);
    for (uint32_t i = 1u; i < 32u; ++i) {
        uint16_t s = (i < 18u) ? (uint16_t)(i - 1u) : (uint16_t)i;
        SetWoundEntry(i, 2000u + i, 900u + i, s, 0x10ULL, (float)i);
    }
    CHECK(ChaosWoundEnsureFreeSlot(0u, g_test_wound_mgr_mem, 2000u, &bucket, &cap, &freed) == 1);
    CHECK(bucket == 0u && cap == 32u && freed == 17u);
    CHECK(g_wound_free_calls == 1u && g_wound_last_free_slot == 17u && g_wound_last_free_bucket == 0u);
    CHECK(g_wound_clear_calls == 0u && g_wound_pool_guard.orphans_reclaimed == 1L);

    /* 3. Culled/dead joiner zombie ([desc+0x0C] == 0): all 32 slots owned, entry 6 has unit_h=0 -> reclaim slot 5. */
    ResetWoundFixture(33u, 32u, 32u);
    FillWoundBucket(0u, 32u);
    SetWoundEntry(0u, 3000u, 800u, CHAOS_WOUND_SENTINEL, 0x10ULL, 0.0f);
    for (uint32_t i = 0u; i < 32u; ++i) {
        uint32_t uh = (i == 5u) ? 0u : (801u + i);
        SetWoundEntry(i + 1u, 3001u + i, uh, (uint16_t)i, 0x10ULL, (float)i);
    }
    CHECK(ChaosWoundEnsureFreeSlot(0u, g_test_wound_mgr_mem, 3000u, &bucket, &cap, &freed) == 2);
    CHECK(bucket == 0u && freed == 5u);
    CHECK(g_wound_free_calls == 1u && g_wound_last_free_slot == 5u && g_wound_clear_calls == 0u);
    uint16_t z_after = 0u;
    memcpy(&z_after, g_test_wound_entries_mem + 6u * CHAOS_WOUND_ENTRY_STRIDE, 2u);
    CHECK(z_after == CHAOS_WOUND_SENTINEL && g_wound_pool_guard.zombies_reclaimed == 1L);

    /* 4. Negative/NaN ages (native loop exits ESI=-1!): evict oldest finite negative age, clear unit via 0x7A2E40. */
    ResetWoundFixture(33u, 32u, 32u);
    FillWoundBucket(0u, 32u);
    SetWoundEntry(0u, 4000u, 700u, CHAOS_WOUND_SENTINEL, 0x20ULL, 0.0f);
    for (uint32_t i = 0u; i < 32u; ++i) {
        float neg_age = (i == 12u) ? -0.5f : (-10.0f - (float)i);
        SetWoundEntry(i + 1u, 4001u + i, 701u + i, (uint16_t)i, 0x20ULL, neg_age);
    }
    CHECK(ChaosWoundEnsureFreeSlot(0u, g_test_wound_mgr_mem, 4000u, &bucket, &cap, &freed) == 3);
    CHECK(freed == 12u && g_wound_free_calls == 1u && g_wound_last_free_slot == 12u);
    CHECK(g_wound_clear_calls == 1u && g_wound_last_clear_eid == 4013u);
    uint16_t e_after = 0u;
    memcpy(&e_after, g_test_wound_entries_mem + 13u * CHAOS_WOUND_ENTRY_STRIDE, 2u);
    CHECK(e_after == CHAOS_WOUND_SENTINEL && g_wound_pool_guard.oldest_evicted == 1L);

    /* 5. Bucket 1 (type > 0x29) isolation: Bucket 0 full does NOT affect Bucket 1 when Bucket 1 has free slots. */
    ResetWoundFixture(2u, 32u, 32u);
    FillWoundBucket(0u, 32u);
    SetWoundEntry(0u, 5000u, 600u, CHAOS_WOUND_SENTINEL, 0x30ULL, 0.0f);
    SetWoundEntry(1u, 5001u, 601u, 0u, 0x10ULL, 9.0f);
    CHECK(ChaosWoundEnsureFreeSlot(0u, g_test_wound_mgr_mem, 5000u, &bucket, &cap, &freed) == 0);
    FillWoundBucket(1u, 32u);
    CHECK(ChaosWoundEnsureFreeSlot(0u, g_test_wound_mgr_mem, 5000u, &bucket, &cap, &freed) == 1);
    CHECK(bucket == 1u && g_wound_last_free_bucket == 1u && g_wound_free_calls == 1u);

    /* 6. Full detour ChaosHookWoundDecalAlloc guarantees orig observes a free 0x3FF slot. */
    ResetWoundFixture(33u, 32u, 32u);
    FillWoundBucket(0u, 32u);
    SetWoundEntry(0u, 6000u, 500u, CHAOS_WOUND_SENTINEL, 0x10ULL, 0.0f);
    for (uint32_t i = 0u; i < 32u; ++i) {
        SetWoundEntry(i + 1u, 6001u + i, 0u, (uint16_t)i, 0x10ULL, 0.0f);
    }
    InterlockedExchange(&g_phase, PHASE_ACTIVE);
    g_wound_alloc_orig = MockWoundAllocOrig;
    CHECK(ChaosHookWoundDecalAlloc(g_test_wound_mgr_mem, 6000u) == 1ULL);
    CHECK(g_wound_orig_calls == 1u && g_wound_orig_saw_free_slot == 1 && g_wound_pool_guard.zombies_reclaimed == 1L);
    g_wound_alloc_orig = NULL;

    /* 7. All-NaN ages (any_idx fallback) and Priority 4 emergency slot-0 reclamation. */
    ResetWoundFixture(33u, 32u, 32u);
    FillWoundBucket(0u, 32u);
    SetWoundEntry(0u, 7000u, 400u, CHAOS_WOUND_SENTINEL, 0x10ULL, 0.0f);
    for (uint32_t i = 0u; i < 32u; ++i) {
        SetWoundEntry(i + 1u, 7001u + i, 401u + i, (uint16_t)i, 0x10ULL, NAN);
    }
    CHECK(ChaosWoundEnsureFreeSlot(0u, g_test_wound_mgr_mem, 7000u, &bucket, &cap, &freed) == 3);
    CHECK(freed == 0u && g_wound_free_calls == 1u && g_wound_clear_calls == 1u && g_wound_last_clear_eid == 7001u);

    ResetWoundFixture(1u, 1u, 1u);
    FillWoundBucket(0u, 1u);
    SetWoundEntry(0u, 8000u, 300u, 0u, 0x10ULL, 0.0f);
    CHECK(ChaosWoundEnsureFreeSlot(0u, g_test_wound_mgr_mem, 8000u, &bucket, &cap, &freed) == 4);
    CHECK(freed == 0u && g_wound_free_calls == 1u && g_wound_pool_guard.emergency_reclaimed == 1L);
    uint16_t s0_after = 0u;
    memcpy(&s0_after, g_test_wound_entries_mem, 2u);
    CHECK(s0_after == CHAOS_WOUND_SENTINEL);

    /* 8. P2-1.1: Priority 3 skips ChaosWoundCallClear (0x7A2E40) when evict_eid is missing from mgr+0x6D8 hash table
     *    so native 0x7A2EB9 can NEVER dereference [desc_ptrs + 0xFFFFFFFF*8]. */
    ResetWoundFixture(33u, 32u, 32u);
    FillWoundBucket(0u, 32u);
    SetWoundEntry(0u, 9000u, 400u, CHAOS_WOUND_SENTINEL, 0x20ULL, 0.0f);
    for (uint32_t i = 0u; i < 32u; ++i) {
        float age = (i == 7u) ? 99.0f : (1.0f + (float)i * 0.1f);
        SetWoundEntry(i + 1u, 9001u + i, 401u + i, (uint16_t)i, 0x20ULL, age);
    }
    /* Remove oldest evict_eid (9008) from mgr's hash table while keeping its descriptor/entry intact (partial teardown). */
    for (uint32_t pos = 0u; pos < 128u; ++pos) {
        if (g_test_wound_ht[pos * 2u] == 9008u) {
            g_test_wound_ht[pos * 2u] = 0xFFFFFFFFu;
            g_test_wound_ht[pos * 2u + 1u] = 0xFFFFFFFFu;
        }
    }
    CHECK(ChaosWoundEnsureFreeSlot(0u, g_test_wound_mgr_mem, 9000u, &bucket, &cap, &freed) == 3);
    CHECK(freed == 7u && g_wound_free_calls == 1u && g_wound_clear_calls == 0u);
    uint16_t miss_after = 0u;
    memcpy(&miss_after, g_test_wound_entries_mem + 8u * CHAOS_WOUND_ENTRY_STRIDE, 2u);
    CHECK(miss_after == CHAOS_WOUND_SENTINEL && g_wound_pool_guard.oldest_evicted == 1L);
}

static void TestInstallLoggingAndCarbonPin52(void)
{
    const HfApi* saved = hf;
    HfApi api = *hf;
    api.log = CaptureLog52;
    api.hook = NULL;
    api.unhook = NULL;
    hf = &api;

    uintptr_t game = (uintptr_t)g_arena_game;
    size_t saved_gsize = g_mock.game_size;

    /* 1. P2-1.2: ChaosCarbonPin gsize bounds check rejects out-of-bounds and gsize==0 cleanly. */
    uint8_t test_pin[4] = {0xAA, 0xBB, 0xCC, 0xDD};
    memcpy(g_arena_game + 0x1000u, test_pin, sizeof test_pin);
    CHECK(ChaosCarbonPin(game, 0x1000u, test_pin, sizeof test_pin) == 1);
    g_mock.game_size = 0x1002u; /* pin crosses end of module */
    CHECK(ChaosCarbonPin(game, 0x1000u, test_pin, sizeof test_pin) == 0);
    g_mock.game_size = 0u; /* unknown/zero size fails closed */
    CHECK(ChaosCarbonPin(game, 0x1000u, test_pin, sizeof test_pin) == 0);
    g_mock.game_size = saved_gsize;
    CHECK(ChaosCarbonPin(game, (uint32_t)saved_gsize, test_pin, sizeof test_pin) == 0);

    /* 2. P2-1.2: ChaosInstallWoundPoolGuard logs explicit reasons on !hf->hook and gbase==0, then succeeds on OnEntitiesReady retry. */
    if (g_wound_pool_guard.cs_init) DeleteCriticalSection(&g_wound_pool_guard.cs);
    memset(&g_wound_pool_guard, 0, sizeof g_wound_pool_guard);
    g_wound_alloc_orig = NULL;
    g_log_wound_no_base = g_log_wound_no_hook = g_log_wound_installed = 0u;
    ChaosInstallWoundPoolGuard(game);
    CHECK(!g_wound_pool_guard.installed && g_log_wound_no_hook == 1u);

    api.hook = MockHook52;
    api.unhook = MockUnhook52;
    ChaosInstallWoundPoolGuard(0u);
    CHECK(!g_wound_pool_guard.installed && g_log_wound_no_base == 1u);

    /* Seed exact wound pool guard pins into mock game.dll arena, then verify OnEntitiesReady retries and installs! */
    memcpy(g_arena_game + CHAOS_WOUND_ALLOC_RVA, kWoundAllocPin, sizeof kWoundAllocPin);
    memcpy(g_arena_game + CHAOS_WOUND_ALLOC_RVA + 0x19u, kWoundInvalidLoadPin, sizeof kWoundInvalidLoadPin);
    memcpy(g_arena_game + CHAOS_WOUND_CLEAR_RVA, kWoundClearPin, sizeof kWoundClearPin);
    memcpy(g_arena_game + CHAOS_WOUND_FREE_RVA, kWoundFreePin, sizeof kWoundFreePin);
    memcpy(g_arena_game + CHAOS_WOUND_POOL_LOAD_RVA, kWoundPoolLoadPin, sizeof kWoundPoolLoadPin);
    g_mock_hook_calls_52 = 0u;
    g_mock_hook_fail_on_call_52 = 0;
    OnEntitiesReady(self, HF_EVENT_ENTITIES_READY, NULL);
    CHECK(g_wound_pool_guard.installed == 1 && g_wound_pool_guard.pins_ok == 1 && g_log_wound_installed == 1u);

    /* 3. P2-1.2: ChaosInstallPassengerHooks logs explicit failure reasons without spamming on repeated calls. */
    g_passenger_hooks_ready = 0;
    g_passenger_hooks_fail_mask = 0u;
    g_orig_passenger_init = NULL;
    g_orig_passenger_attach = NULL;
    g_log_pass_no_hook = g_log_pass_no_base = g_log_pass_pin_mismatch = 0u;
    g_log_pass_init_fail = g_log_pass_attach_fail = g_log_pass_installed = 0u;

    api.hook = NULL;
    ChaosInstallPassengerHooks(game);
    ChaosInstallPassengerHooks(game);
    CHECK(!g_passenger_hooks_ready && g_log_pass_no_hook == 1u);

    api.hook = MockHook52;
    ChaosInstallPassengerHooks(0u);
    ChaosInstallPassengerHooks(0u);
    CHECK(!g_passenger_hooks_ready && g_log_pass_no_base == 1u);

    memset(g_arena_game + 0x687E40u, 0, sizeof kCarbonInitPin);
    ChaosInstallPassengerHooks(game);
    ChaosInstallPassengerHooks(game);
    CHECK(!g_passenger_hooks_ready && g_log_pass_pin_mismatch == 1u);

    /* Seed passenger hook pins and test init failure, attach failure (+ unhook), and clean install. */
    memcpy(g_arena_game + 0x687E40u, kCarbonInitPin, sizeof kCarbonInitPin);
    memcpy(g_arena_game + 0x6846C0u, kCarbonAttachPin, sizeof kCarbonAttachPin);
    memcpy(g_arena_game + 0x4FB680u, kCarbonShipPin, sizeof kCarbonShipPin);
    memcpy(g_arena_game + 0x4FE170u, kCarbonMountPin, sizeof kCarbonMountPin);

    g_mock_hook_calls_52 = 0u;
    g_mock_unhook_calls_52 = 0u;
    g_mock_hook_fail_on_call_52 = 1;
    ChaosInstallPassengerHooks(game);
    CHECK(!g_passenger_hooks_ready && g_log_pass_init_fail == 1u && g_mock_unhook_calls_52 == 0u);

    g_mock_hook_calls_52 = 0u;
    g_mock_unhook_calls_52 = 0u;
    g_mock_hook_fail_on_call_52 = 2;
    ChaosInstallPassengerHooks(game);
    CHECK(!g_passenger_hooks_ready && g_log_pass_attach_fail == 1u && g_mock_unhook_calls_52 == 1u);

    g_mock_hook_calls_52 = 0u;
    g_mock_hook_fail_on_call_52 = 0;
    ChaosInstallPassengerHooks(game);
    CHECK(g_passenger_hooks_ready == 1 && g_log_pass_installed == 1u);

    /* Clean up. */
    g_passenger_hooks_ready = 0;
    g_passenger_hooks_fail_mask = 0u;
    g_orig_passenger_init = NULL;
    g_orig_passenger_attach = NULL;
    g_wound_pool_guard.installed = 0;
    g_wound_alloc_orig = NULL;
    g_mock.game_size = saved_gsize;
    hf = saved;
}

static void TestCoopLatchAndEnemyCache64(void)
{
    /* 1. Pure Solo D12 enables D12OwnedScope; Co-op HOST latches g_coop_seen_in_mission so dropping
     *    to HF_SESSION_SOLO mid-mission NEVER turns D12OwnedScope / OwnedAliasLane / GroundGrace ON! */
    const HfApi* saved = hf;
    FullAliasSetup(CHAOS_BUGS);
    uintptr_t game = (uintptr_t)g_arena_game;
    alias_level[CD_LG_DIFFICULTY_OFF] = 12;
    ChaosSyncLiveDifficultyConfig(game);
    role = HF_SESSION_SOLO;
    game_state = HF_STATE_MISSION;
    g_owned_alias.enabled = 1;
    g_normal_population_dispatch = 1;
    CHECK(g_coop_seen_in_mission == 0);
    CHECK(ChaosD12HealthSelection(game) == 1);
    CHECK(D12OwnedScope(game) == 1);

    /* Now start a co-op mission (HF_SESSION_HOST) and simulate peer drop to HF_SESSION_SOLO! */
    ResetMissionState();
    alias_level[CD_LG_DIFFICULTY_OFF] = 12;
    ChaosSyncLiveDifficultyConfig(game);
    CHECK(g_coop_seen_in_mission == 0);
    role = HF_SESSION_HOST;
    CHECK(ChaosD12HealthSelection(game) == 0);
    CHECK(g_coop_seen_in_mission == 1);
    /* Peer crashes -> HellForge flips role from HOST to SOLO mid-mission! */
    role = HF_SESSION_SOLO;
    CHECK(ChaosD12HealthSelection(game) == 0);
    CHECK(D12OwnedScope(game) == 0);
    CHECK(ChaosD12PhysicalSelection(game) == 1);
    CHECK(D12HostCardinalityScope(game) == 1);
    CHECK(OwnedAliasLane(game, CHAOS_BUGS) == 0);
    CHECK(OwnedAliasAccountingActive() == 0);
    CHECK(ChaosD12GroundGraceActive(game) == 0);
    /* Mission boundary resets latch cleanly. */
    ResetMissionState();
    alias_level[CD_LG_DIFFICULTY_OFF] = 12;
    ChaosSyncLiveDifficultyConfig(game);
    CHECK(g_coop_seen_in_mission == 0);
    CHECK(ChaosD12HealthSelection(game) == 1);

    /* 2. 64-slot enemy cache occupancy guard (game.dll+0x901630..0x9017EB) — updated 44/56 caps + in-flight TOCTOU tracker (P1-2.2). */
    uint64_t mock_cache[64];
    memset(mock_cache, 0, sizeof mock_cache);
    g_test_enemy_cache64 = mock_cache;
    g_test_enemy_cache64_pin_fail = 0;
    ChaosEnemyCache64ClearInflight();
    clock_state.age = 100.0;

    /* At 43/64: 1st uncached alias allowed & recorded in-flight; 2nd DISTINCT uncached alias blocked on same frame! */
    for (uint32_t i = 0u; i < 43u; ++i) mock_cache[i] = 0x1000ULL + i;
    uint32_t occ = 0u;
    CHECK(ChaosEnemyCache64Allows(0u, 0x9991ULL, 1, &occ) == 1 && occ == 43u);
    CHECK(ChaosEnemyCache64Allows(0u, 0x9992ULL, 1, &occ) == 0 && occ == 44u);
    /* Same in-flight hash 0x9991 costs 0 extra slots -> still allowed on same frame. */
    CHECK(ChaosEnemyCache64Allows(0u, 0x9991ULL, 1, &occ) == 1 && occ == 43u);
    /* Uncached native still allowed at 44/64 effective (< 56). */
    CHECK(ChaosEnemyCache64Allows(0u, 0xBBBBULL, 0, &occ) == 1 && occ == 44u);

    /* Materializing 0x9991 in [0x33264D0] prunes it from inflight (no double-counting). */
    mock_cache[43] = 0x9991ULL;
    CHECK(ChaosEnemyCache64Allows(0u, 0x9991ULL, 1, &occ) == 1 && occ == 44u);
    CHECK(ChaosEnemyCache64Allows(0u, 0x9992ULL, 1, &occ) == 0 && occ == 45u); /* 44 materialized + 1 inflight (0xBBBB) */

    /* TTL expiry (2.5s): 0xBBBB expires at age=102.5. */
    clock_state.age = 102.4;
    CHECK(ChaosEnemyCache64Allows(0u, 0x9993ULL, 1, &occ) == 0 && occ == 45u);
    clock_state.age = 102.5;
    CHECK(ChaosEnemyCache64Allows(0u, 0x9993ULL, 1, &occ) == 0 && occ == 44u); /* 0xBBBB pruned, 44 materialized */

    /* At 55/64: 1st uncached native allowed & tracked; 2nd distinct uncached native immediately blocked at 56/64 (8 reserved slots). */
    ChaosEnemyCache64ClearInflight();
    for (uint32_t i = 44u; i < 55u; ++i) mock_cache[i] = 0x2000ULL + i;
    clock_state.age = 110.0;
    CHECK(ChaosEnemyCache64Allows(0u, 0xCCC1ULL, 0, &occ) == 1 && occ == 55u);
    CHECK(ChaosEnemyCache64Allows(0u, 0xCCC2ULL, 0, &occ) == 0 && occ == 56u);
    CHECK(ChaosEnemyCache64Allows(0u, 0xCCC1ULL, 0, &occ) == 1 && occ == 55u);
    /* ResetMissionState() clears in-flight tracker immediately. */
    ResetMissionState();
    clock_state.age = 110.0;
    CHECK(ChaosEnemyCache64Allows(0u, 0xCCC2ULL, 0, &occ) == 1 && occ == 55u);
    /* At 56/64 materialized: already-cached native allowed; uncached native blocked. */
    ChaosEnemyCache64ClearInflight();
    mock_cache[55] = 0x2037ULL;
    CHECK(ChaosEnemyCache64Allows(0u, 0x2037ULL, 0, &occ) == 1 && occ == 56u);
    CHECK(ChaosEnemyCache64Allows(0u, 0xCCCCULL, 0, &occ) == 0 && occ == 56u);

    /* Pin failure fails closed for duplicate owned_* aliases. */
    g_test_enemy_cache64_pin_fail = 1;
    CHECK(ChaosEnemyCache64Allows(0u, 0x9991ULL, 1, &occ) == 0);
    CHECK(ChaosEnemyCache64Allows(0u, 0xCCCCULL, 0, &occ) == 1);

    /* 3. DrainTheaterSpawnQueue integration:
     *    (a) At 56/64 full, uncached native_variety job is skipped BEFORE OriginalVariantReserve (0 leak)
     *        AND P2-2.3 clears its bit in g_d12_variety_queued_mask + decrements g_d12_variety_total so it can retry! */
    FullAliasSetup(CHAOS_BUGS);
    alias_level[CD_LG_DIFFICULTY_OFF] = 12;
    ChaosSyncLiveDifficultyConfig(game);
    g_test_enemy_cache64_pin_fail = 0;
    g_test_enemy_cache64 = mock_cache;
    ChaosEnemyCache64ClearInflight();
    g_enemy_cache64.native_skips = 0u;
    g_d12_ground_grace.ready = 1;
    g_d12_ground_grace.until = -1.0;
    clock_state.age = 200.0;
    g_pins_ok = 1;
    g_faction_resident[CHAOS_BOTS] = 1;
    g_rosters_loaded[CHAOS_BOTS] = 1;
    g_rosters[CHAOS_BOTS][0].valid = 1;
    g_rosters[CHAOS_BOTS][0].entity_hash = 0x20b9c7734daead65ULL; /* OriginalVariantKnown base hash */
    g_rosters[CHAOS_BOTS][0].row_addr = (uintptr_t)g_rosters[CHAOS_BOTS][0].row_bytes;
    ChaosRefreshEmSnapshot(game, clock_state.age);
    ChaosSpawnQueueReset(&g_spawn_queue);
    g_d12_variety_queued_mask = (1u << 0);
    g_d12_variety_total = 1u;
    ChaosSpawnJob skip_job = {0};
    skip_job.faction = CHAOS_BOTS;
    skip_job.row_slot = 0u;
    skip_job.flags = 0x3Cu;
    skip_job.native_variety = 1u;
    CHECK(ChaosSpawnQueuePush(&g_spawn_queue, &skip_job));
    unsigned before_roster = g_roster_calls;
    unsigned before_uncertain = g_owned_alias.original_uncertain[CHAOS_BOTS];
    DrainTheaterSpawnQueue(game, (uintptr_t)g_director_mem);
    CHECK(g_roster_calls == before_roster);
    CHECK(g_enemy_cache64.native_skips == 1u);
    CHECK(g_owned_alias.original_uncertain[CHAOS_BOTS] == before_uncertain);
    CHECK((g_d12_variety_queued_mask & (1u << 0)) == 0u && g_d12_variety_total == 0u);

    /* (b) P1-2.2 same-frame DrainTheaterSpawnQueue burst at 55/64: 2 distinct uncached native jobs pushed ->
     *     only 1st spawns (reserving slot 56 in-flight), 2nd is skipped cleanly (zero overshoot past 56)! */
    mock_cache[55] = 0ULL; /* back to 55/64 */
    ChaosEnemyCache64ClearInflight();
    role = HF_SESSION_HOST; /* non-alias native lane */
    g_rosters[CHAOS_BOTS][0].entity_hash = 0xD001ULL;
    g_rosters[CHAOS_BOTS][1].valid = 1;
    g_rosters[CHAOS_BOTS][1].entity_hash = 0xD002ULL;
    g_rosters[CHAOS_BOTS][1].row_addr = (uintptr_t)g_rosters[CHAOS_BOTS][1].row_bytes;
    g_recent_frame_dt = 0.016f;
    ChaosSpawnQueueReset(&g_spawn_queue);
    ChaosSpawnJob bjob0 = {0}, bjob1 = {0};
    bjob0.faction = CHAOS_BOTS; bjob0.row_slot = 0u; bjob0.flags = 0x3Cu;
    bjob1.faction = CHAOS_BOTS; bjob1.row_slot = 1u; bjob1.flags = 0x3Cu;
    CHECK(ChaosSpawnQueuePush(&g_spawn_queue, &bjob0));
    CHECK(ChaosSpawnQueuePush(&g_spawn_queue, &bjob1));
    before_roster = g_roster_calls;
    unsigned before_skips = g_enemy_cache64.native_skips;
    DrainTheaterSpawnQueue(game, (uintptr_t)g_director_mem);
    CHECK(g_roster_calls == before_roster + 1u);
    CHECK(g_enemy_cache64.native_skips == before_skips + 1u);

    /* Clean up mock pointers. */
    g_test_enemy_cache64_pin_fail = 0;
    g_test_enemy_cache64 = NULL;
    ChaosEnemyCache64ClearInflight();
    memset(&g_owned_alias, 0, sizeof g_owned_alias);
    hf = saved;
    ResetMissionState();
}

static void TestUnguardedSpawnPathsAndQuirks52(void)
{
    const HfApi* saved = hf;
    FullAliasSetup(CHAOS_BUGS);
    uintptr_t game = (uintptr_t)g_arena_game;
    uintptr_t director = (uintptr_t)g_director_mem;
    alias_level[CD_LG_DIFFICULTY_OFF] = 12;
    ChaosSyncLiveDifficultyConfig(game);

    uint64_t mock_cache[64];
    memset(mock_cache, 0, sizeof mock_cache);
    for (uint32_t i = 0u; i < 56u; ++i) mock_cache[i] = 0x3000ULL + i;
    g_test_enemy_cache64 = mock_cache;
    g_test_enemy_cache64_pin_fail = 0;
    ChaosEnemyCache64ClearInflight();
    clock_state.age = 200.0;
    g_pins_ok = 1;
    g_d12_ground_grace.ready = 1;
    g_d12_ground_grace.until = -1.0;

    /* 1. P1-2.1: DispatchStaggeredRoster at 56/64 skips uncached units when none are cached,
     *    and substitutes an already-cached same-faction unit when one IS cached! */
    role = HF_SESSION_HOST;
    g_faction_resident[CHAOS_BOTS] = 1;
    g_rosters_loaded[CHAOS_BOTS] = 1;
    for (int r = 0; r < 6; ++r) {
        g_rosters[CHAOS_BOTS][r].valid = 1;
        g_rosters[CHAOS_BOTS][r].entity_hash = 0xE100ULL + (uint64_t)r;
        g_rosters[CHAOS_BOTS][r].row_addr = (uintptr_t)g_rosters[CHAOS_BOTS][r].row_bytes;
        uint32_t rid = (uint32_t)(100 + r);
        memcpy(g_rosters[CHAOS_BOTS][r].row_bytes, &rid, 4u);
    }
    float anchor[3] = {200.0f, 200.0f, 10.0f}, target[3] = {100.0f, 100.0f, 10.0f};
    unsigned before_roster = g_roster_calls;
    unsigned before_skips = g_enemy_cache64.native_skips;
    DispatchStaggeredRoster(game, director, CHAOS_BOTS, 10, 4, 0x3Cu, anchor, target, 1.0f);
    CHECK(g_roster_calls == before_roster);
    CHECK(g_enemy_cache64.native_skips == before_skips + 4u);

    /* Now cache Bot row 0 in mock_cache[55]: DispatchStaggeredRoster substitutes row 0 and dispatches all 4! */
    mock_cache[55] = g_rosters[CHAOS_BOTS][0].entity_hash;
    before_roster = g_roster_calls;
    before_skips = g_enemy_cache64.native_skips;
    DispatchStaggeredRoster(game, director, CHAOS_BOTS, 10, 4, 0x3Cu, anchor, target, 1.0f);
    CHECK(g_roster_calls == before_roster + 4u);
    CHECK(g_enemy_cache64.native_skips == before_skips);

    /* At 55/64 with 0 cached Bot units: 1st uncached unit is allowed (recorded in-flight), remaining 3 reuse it (0 overshoot). */
    mock_cache[55] = 0ULL;
    ChaosEnemyCache64ClearInflight();
    before_roster = g_roster_calls;
    before_skips = g_enemy_cache64.native_skips;
    DispatchStaggeredRoster(game, director, CHAOS_BOTS, 10, 4, 0x3Cu, anchor, target, 1.0f);
    CHECK(g_roster_calls == before_roster + 4u);
    CHECK(g_enemy_cache64.native_skips == before_skips);
    /* Verify at most 1 distinct in-flight hash was added! */
    unsigned inflight_cnt = 0u;
    for (uint32_t j = 0u; j < CHAOS_ENEMY_CACHE64_INFLIGHT_CAP; ++j) {
        if (g_enemy_cache64.inflight[j].hash != 0ULL) ++inflight_cnt;
    }
    CHECK(inflight_cnt == 1u);

    /* 2. P1-2.1: DispatchChaosWave / CallSpawnTransport checks ship hash AND passenger hashes (prefers cached near cap). */
    memset(g_test_ship_meta_buf, 0, sizeof g_test_ship_meta_buf);
    memset(g_test_mount_table_buf, 0, sizeof g_test_mount_table_buf);
    uint32_t kind = 7u;
    memcpy(g_test_ship_meta_buf + 8u, &kind, 4u);
    memcpy(g_test_mount_table_buf + 0u, &kind, 4u);
    g_test_ship_meta = MockShipMeta52;
    g_test_mount_table = MockMountTable52;
    role = HF_SESSION_SOLO;
    g_coop_seen_in_mission = 0;
    g_native_faction = CHAOS_BOTS;
    alias_level[CD_LG_DIFFICULTY_OFF] = 10; /* non-D12 so transport path doesn't hit D12 ratio caps */
    ChaosSyncLiveDifficultyConfig(game);
    g_last_chaos_transport_age = -1000.0;
    /* Set 56/64 full with uncached dropship -> CallSpawnTransport MUST NOT be called! */
    mock_cache[55] = 0x3037ULL;
    ChaosEnemyCache64ClearInflight();
    unsigned before_tr = g_transport_calls;
    before_skips = g_enemy_cache64.native_skips;
    DispatchChaosWave(game, director, CHAOS_BOTS, 10, 6, anchor, target);
    CHECK(g_transport_calls == before_tr);
    CHECK(g_enemy_cache64.native_skips > before_skips);

    /* At 55/64 with uncached dropship AND NO cached Bot passenger -> ship+passenger would hit 57 -> transport refused! */
    mock_cache[55] = 0ULL;
    ChaosEnemyCache64ClearInflight();
    before_tr = g_transport_calls;
    DispatchChaosWave(game, director, CHAOS_BOTS, 10, 6, anchor, target);
    CHECK(g_transport_calls == before_tr);

    /* At 53/64 (near cap >= 52) with dropship cached AND Bot row 0 cached (rows 1..5 uncached):
     * CallSpawnTransport succeeds AND prefers already-cached Bot row 0 for ALL 6 passengers (0 new uncached hashes added)! */
    mock_cache[53] = 0ULL;
    mock_cache[54] = 0ULL;
    mock_cache[55] = 0ULL;
    mock_cache[51] = CHAOS_ENTITY_DROPSHIP;
    mock_cache[52] = g_rosters[CHAOS_BOTS][0].entity_hash;
    ChaosEnemyCache64ClearInflight();
    g_last_chaos_transport_age = -1000.0;
    before_tr = g_transport_calls;
    DispatchChaosWave(game, director, CHAOS_BOTS, 10, 6, anchor, target);
    CHECK(g_transport_calls == before_tr + 1u);
    inflight_cnt = 0u;
    for (uint32_t j = 0u; j < CHAOS_ENEMY_CACHE64_INFLIGHT_CAP; ++j) {
        if (g_enemy_cache64.inflight[j].hash != 0ULL) ++inflight_cnt;
    }
    CHECK(inflight_cnt == 0u);
    g_test_ship_meta = NULL;
    g_test_mount_table = NULL;

    /* 3. P1-2.1: SpawnEntityHullAtPose (Gunship & AT-TE) blocked at 56/64 if uncached, allowed if already cached! */
    for (uint32_t i = 0u; i < 56u; ++i) mock_cache[i] = 0x3000ULL + i;
    ChaosEnemyCache64ClearInflight();
    ChaosRefreshEmSnapshot(game, clock_state.age);
    uint32_t hull_eid = 0u;
    unsigned before_req = g_req_entity_spawn_calls;
    before_skips = g_enemy_cache64.native_skips;
    CHECK(SpawnEntityHullAtPose(game, CHAOS_ENTITY_GUNSHIP, anchor, 0.0f, &hull_eid) == 0);
    CHECK(SpawnEntityHullAtPose(game, CHAOS_ENTITY_EXO49_ATTE, anchor, 0.0f, &hull_eid) == 0);
    CHECK(g_req_entity_spawn_calls == before_req);
    CHECK(g_enemy_cache64.native_skips == before_skips + 2u);
    /* Cached Gunship at 56/64 IS allowed! */
    mock_cache[55] = CHAOS_ENTITY_GUNSHIP;
    CHECK(SpawnEntityHullAtPose(game, CHAOS_ENTITY_GUNSHIP, anchor, 0.0f, &hull_eid) == 1);
    CHECK(g_req_entity_spawn_calls == before_req + 1u);

    /* 4. P2-2.3 (a): Solo D12 cache64_fallback_native + !constructor_entered refunds g_d12_mission_issued cleanly! */
    D12Setup38(80);
    Ratio41View(0, 0, 80);
    memset(mock_cache, 0, sizeof mock_cache);
    for (uint32_t i = 0u; i < 44u; ++i) mock_cache[i] = 0x4000ULL + i; /* 44/64 -> alias falls back to native! */
    g_test_enemy_cache64 = mock_cache;
    ChaosEnemyCache64ClearInflight();
    /* Force CallSpawnRosterRowTracked to refuse before entering constructor right after ++g_d12_mission_issued. */
    HfApi refuse_api = *hf;
    const HfApi* pre_refuse_hf = hf;
    refuse_api.read = RefuseRosterAfterMissionIssued52;
    hf = &refuse_api;
    ChaosSpawnQueueReset(&g_spawn_queue);
    ChaosSpawnJob fb_job = {0};
    fb_job.faction = CHAOS_BOTS;
    fb_job.row_slot = 0u;
    fb_job.flags = 0x3Cu;
    CHECK(ChaosSpawnQueuePush(&g_spawn_queue, &fb_job));
    unsigned before_issued = g_d12_mission_issued;
    g_test_refuse_after_issued_52 = before_issued;
    unsigned before_fb = g_enemy_cache64.alias_fallbacks;
    before_roster = g_roster_calls;
    DrainTheaterSpawnQueue(game, director);
    hf = pre_refuse_hf;
    CHECK(g_enemy_cache64.alias_fallbacks == before_fb + 1u);
    CHECK(g_roster_calls == before_roster);
    CHECK(g_d12_mission_issued == before_issued);

    /* 5. P2-2.3 (b): Solo Normal Clone Wars D10 cache64_fallback_native + NULL/deferred slot does NOT leak g_normal_uncertain! */
    FullAliasSetup(CHAOS_BUGS);
    alias_level[CD_LG_DIFFICULTY_OFF] = 10;
    ChaosSyncLiveDifficultyConfig(game);
    g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
    g_normal_population_dispatch = 1;
    g_normal_ownership_known = 1;
    role = HF_SESSION_SOLO;
    game_state = HF_STATE_MISSION;
    g_coop_seen_in_mission = 0;
    g_d12_ground_grace.ready = 1;
    g_d12_ground_grace.until = -1.0;
    clock_state.age = 260.0;
    ChaosRefreshEmSnapshot(game, clock_state.age);
    CHECK(OwnedAliasLane(game, CHAOS_BOTS) == 1 && !ChaosIsUltrakillActiveInMission(game));
    ChaosEnemyCache64ClearInflight();
    g_mock_return_roster_entities = 0; /* simulate deferred NULL slot */
    ChaosSpawnQueueReset(&g_spawn_queue);
    CHECK(ChaosSpawnQueuePush(&g_spawn_queue, &fb_job));
    int before_norm_unc = g_normal_uncertain[CHAOS_BOTS];
    before_fb = g_enemy_cache64.alias_fallbacks;
    DrainTheaterSpawnQueue(game, director);
    CHECK(g_enemy_cache64.alias_fallbacks == before_fb + 1u);
    CHECK(g_normal_uncertain[CHAOS_BOTS] == before_norm_unc);

    /* 6. P2-3.1: Direct HF_STATE_SHIP -> HF_STATE_MISSION co-op transition latches ONCE after ResetMissionState() (no wipe/double-log)! */
    g_test_enemy_cache64 = NULL;
    ChaosEnemyCache64ClearInflight();
    HfApi cap_api = *hf;
    cap_api.log = CaptureLog52;
    hf = &cap_api;
    g_log_coop_latch = 0u;
    InterlockedExchange(&g_phase, PHASE_ACTIVE);
    state = HF_STATE_SHIP;
    previous_role = 1u;
    role = HF_SESSION_HOST;
    game_state = HF_STATE_MISSION;
    g_coop_seen_in_mission = 0;
    g_coop_latch_logged = 0;
    Tick(self, 0.016f, NULL);
    CHECK(g_coop_seen_in_mission == 1 && g_coop_latch_logged == 1 && g_log_coop_latch == 1u);
    /* Second tick does NOT re-log CHAOS_COOP_MISSION_LATCH! */
    Tick(self, 0.016f, NULL);
    CHECK(g_coop_seen_in_mission == 1 && g_log_coop_latch == 1u);

    /* 7. P2-3.2: Solo D12 M1 -> Ship -> Co-op M2 -> Ship -> Solo D12 M3 does NOT permanently latch g_owned_alias.ambiguous! */
    FullAliasSetup(CHAOS_BUGS);
    alias_level[CD_LG_DIFFICULTY_OFF] = 12;
    ChaosSyncLiveDifficultyConfig(game);
    InterlockedExchange(&g_phase, PHASE_ACTIVE);
    /* Mission 1: Solo D12 sets g_d12_owned_ever = 1 */
    role = HF_SESSION_SOLO;
    state = HF_STATE_MISSION;
    game_state = HF_STATE_MISSION;
    g_d12_owned_ever = 1;
    g_owned_alias.ambiguous = 0;
    /* Return to Ship -> ResetMissionState() resets g_d12_owned_ever = 0 */
    game_state = HF_STATE_SHIP;
    Tick(self, 0.016f, NULL);
    CHECK(g_d12_owned_ever == 0 && g_owned_alias.ambiguous == 0);
    /* Mission 2: Co-op HOST -> latches g_coop_seen_in_mission=1, MUST NOT set g_owned_alias.ambiguous=1! */
    role = HF_SESSION_HOST;
    game_state = HF_STATE_MISSION;
    Tick(self, 0.016f, NULL);
    CHECK(g_coop_seen_in_mission == 1 && g_owned_alias.ambiguous == 0);
    /* Return to Ship -> ResetMissionState() clears g_coop_seen_in_mission=0 */
    game_state = HF_STATE_SHIP;
    Tick(self, 0.016f, NULL);
    CHECK(g_coop_seen_in_mission == 0 && g_owned_alias.ambiguous == 0);
    /* Mission 3: Solo D12 runs cleanly with D12OwnedScope=1 and OwnedAliasRowForJob != 0! */
    role = HF_SESSION_SOLO;
    game_state = HF_STATE_MISSION;
    alias_level[CD_LG_DIFFICULTY_OFF] = 12;
    Tick(self, 0.016f, NULL);
    ChaosSyncLiveDifficultyConfig(game);
    g_rosters_loaded[CHAOS_BOTS] = 1;
    g_faction_resident[CHAOS_BOTS] = 1;
    g_rosters[CHAOS_BOTS][0].entity_hash = kCdAliasSpecs[0].base;
    CHECK(g_owned_alias.ambiguous == 0 && g_coop_seen_in_mission == 0);
    CHECK(D12OwnedScope(game) == 1);
    CHECK(OwnedAliasRowForJob(game, CHAOS_BOTS, 0u) != 0u);

    /* Clean up. */
    g_test_enemy_cache64 = NULL;
    ChaosEnemyCache64ClearInflight();
    memset(&g_owned_alias, 0, sizeof g_owned_alias);
    hf = saved;
    ResetMissionState();
}

int main(void)
{
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    HfApi api = {0};
    api.version = 20;
    api.size = sizeof api;
    api.log = Log;
    api.session = Session;
    api.game_state = GameState;
    api.read = MockRead;
    api.write = MockWrite;
    api.module_base = MockModuleBase;
    api.read_code = MockReadCode;
    api.global = MockGlobal;
    hf = &api;
    ownership_test_api = &api;
    self = (HfMod*)&ownership_test_api;

    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT, 12);
    ResetMockCountersAndModState();
    TestWoundPoolGuard52();
    TestInstallLoggingAndCarbonPin52();
    TestCoopLatchAndEnemyCache64();
    TestUnguardedSpawnPathsAndQuirks52();
    printf("PASS %u P0 0.5.52 wound-pool and enemy-cache64 guard checks\n", checks);
    return 0;
}

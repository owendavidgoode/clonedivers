#define main ChaosBaselineMain
#include "chaos_test.c"
#undef main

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

    /* 2. 64-slot enemy cache occupancy guard (game.dll+0x901640..0x9017EB). */
    uint64_t mock_cache[64];
    memset(mock_cache, 0, sizeof mock_cache);
    g_test_enemy_cache64 = mock_cache;
    g_test_enemy_cache64_pin_fail = 0;

    for (uint32_t i = 0u; i < 47u; ++i) mock_cache[i] = 0x1000ULL + i;
    uint32_t occ = 0u;
    CHECK(ChaosEnemyCache64Allows(0u, 0x9999ULL, 1, &occ) == 1 && occ == 47u);

    /* At 48/64: already-cached alias allowed; uncached alias blocked; uncached native still allowed. */
    mock_cache[47] = 0xAAAAULL;
    CHECK(ChaosEnemyCache64Allows(0u, 0xAAAAULL, 1, &occ) == 1 && occ == 48u);
    CHECK(ChaosEnemyCache64Allows(0u, 0xBBBBULL, 1, &occ) == 0 && occ == 48u);
    CHECK(ChaosEnemyCache64Allows(0u, 0xBBBBULL, 0, &occ) == 1 && occ == 48u);

    /* At 60/64: already-cached native allowed; uncached native blocked (reserves 4 engine slots). */
    for (uint32_t i = 48u; i < 60u; ++i) mock_cache[i] = 0x2000ULL + i;
    CHECK(ChaosEnemyCache64Allows(0u, 0x2030ULL, 0, &occ) == 1 && occ == 60u);
    CHECK(ChaosEnemyCache64Allows(0u, 0xCCCCULL, 0, &occ) == 0 && occ == 60u);

    /* Pin failure fails closed for duplicate owned_* aliases. */
    g_test_enemy_cache64_pin_fail = 1;
    CHECK(ChaosEnemyCache64Allows(0u, 0xAAAAULL, 1, &occ) == 0);
    CHECK(ChaosEnemyCache64Allows(0u, 0xCCCCULL, 0, &occ) == 1);

    /* 3. DrainTheaterSpawnQueue integration: at 60/64 full, uncached native/original variant is skipped
     *    BEFORE OriginalVariantReserve so g_owned_alias.original_uncertain NEVER leaks (P1-1 fix). */
    g_test_enemy_cache64_pin_fail = 0;
    g_test_enemy_cache64 = mock_cache;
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

    /* Clean up mock pointers. */
    g_test_enemy_cache64_pin_fail = 0;
    g_test_enemy_cache64 = NULL;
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
    TestCoopLatchAndEnemyCache64();
    printf("PASS %u P0 0.5.52 wound-pool and enemy-cache64 guard checks\n", checks);
    return 0;
}

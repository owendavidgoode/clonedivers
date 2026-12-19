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

static int original_fault;
static unsigned g_test_refuse_after_issued_52, g_test_refusal_count_77;
static int RefuseRosterAfterMissionIssued52(uintptr_t address, void* buffer, size_t size)
{
    if (address == (uintptr_t)g_director_mem + CHAOS_DIRECTOR_ROSTER_OFFSET &&
        g_d12_mission_issued > g_test_refuse_after_issued_52) {
        ++g_test_refusal_count_77;
        if (original_fault==2) ++g_owned_alias.original_uncertain[0];
        if (original_fault==3) ++g_d12_mission_issued;
        if (original_fault==4) ++g_mission_epoch;
        if (original_fault==5) role=HF_SESSION_HOST;
        if (original_fault==6) g_owned_alias.ambiguous=1;
        if (original_fault==7) {
            /* A different, readable director with the same faction/difficulty. */
            uintptr_t other=(uintptr_t)g_director_mem+0x100u;
            memcpy((void*)(other+0x518BCu),g_director_mem+0x518BCu,12);
            memcpy(g_arena_game+CHAOS_DIRECTOR_RVA,&other,sizeof other);
        }
        if (original_fault==8) ++g_owned_alias.issued;
        if (original_fault==9) g_normal_migration_block=1;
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

static uint16_t WoundSlot52(uint32_t i)
{
    uint16_t slot;
    memcpy(&slot, g_test_wound_entries_mem + i * CHAOS_WOUND_ENTRY_STRIDE, sizeof slot);
    return slot;
}

static uint32_t WoundBucket52(uint32_t i)
{
    uint64_t type;
    memcpy(&type, g_test_wound_entries_mem + i * CHAOS_WOUND_ENTRY_STRIDE + 0x110u, sizeof type);
    return type > 0x29ULL;
}

static unsigned WoundOwners52(uint32_t bucket, uint16_t slot)
{
    uint32_t count;
    memcpy(&count, g_test_wound_mgr_mem + 0x6C8u, sizeof count);
    unsigned owners = 0;
    for (uint32_t i = 0; i < count; ++i)
        owners += WoundSlot52(i) == slot && WoundBucket52(i) == bucket;
    return owners;
}

static void __fastcall MockWoundFree(void* unused, uint16_t slot, uint32_t bucket)
{
    (void)unused;
    CHECK(WoundOwners52(bucket, slot) == 0);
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
    uint32_t idx, cap;
    CHECK(ChaosWoundLookupIndex((uintptr_t)mgr, eid, UINT32_MAX, &idx));
    ++g_wound_orig_calls;
    g_wound_orig_saw_free_slot = 0;
    uint32_t bucket = WoundBucket52(idx);
    uint8_t* base = g_test_wound_pool_mem + bucket * CHAOS_WOUND_BUCKET_STRIDE;
    memcpy(&cap, base + 0x8254u, sizeof cap);
    if (WoundSlot52(idx) < cap) return 1ULL;
    uint16_t* slots = (uint16_t*)(base + 8u);
    for (uint16_t s = 0; s < cap; ++s) {
        if (slots[s] == CHAOS_WOUND_SENTINEL) {
            CHECK(WoundOwners52(bucket, s) == 0);
            g_wound_orig_saw_free_slot = 1;
            slots[s] = (uint16_t)(s + 1u);
            memcpy(g_test_wound_entries_mem + idx * CHAOS_WOUND_ENTRY_STRIDE, &s, sizeof s);
            break;
        }
    }
    CHECK(g_wound_orig_saw_free_slot);
    return 1ULL;
}

/* Simulate the five unchecked callers: consume the actual entry word,
 * regardless of the allocator return register. All fixtures put self at 0. */
static uint16_t ConsumeWoundSlot52(uint32_t eid)
{
    (void)ChaosHookWoundDecalAlloc(g_test_wound_mgr_mem, eid);
    uint16_t slot = WoundSlot52(0);
    uint32_t bucket = WoundBucket52(0), cap;
    uint8_t* base = g_test_wound_pool_mem + bucket * CHAOS_WOUND_BUCKET_STRIDE;
    memcpy(&cap, base + 0x8254u, sizeof cap);
    CHECK(slot < cap);
    CHECK(((uint16_t*)(base + 8u))[slot] != CHAOS_WOUND_SENTINEL);
    return slot;
}

static uint16_t ConsumeWound52(uint32_t eid)
{
    uint16_t slot = ConsumeWoundSlot52(eid);
    CHECK(WoundOwners52(WoundBucket52(0), slot) == 1);
    return slot;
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

static void AllocateDuringRelease(void* sys, const uint64_t* ids, uint32_t count)
{
    CHECK(g_resetting == 1 && !stopped && g_phase == PHASE_ACTIVE && !ReadyPhase());
    CHECK(ConsumeWound52(6000u) == 0u);
    CHECK(g_wound_orig_saw_free_slot && g_wound_free_calls == 1u);
    /* Reuse at capacity must not retire self or evict another unit. */
    CHECK(ConsumeWound52(6000u) == 0u);
    CHECK(!g_wound_orig_saw_free_slot && g_wound_free_calls == 1u);
    SetWoundEntry(0u, 6000u, 500u, CHAOS_WOUND_SENTINEL, 0x10ULL, 0.0f);
    uint16_t empty = CHAOS_WOUND_SENTINEL;
    memcpy(g_test_wound_pool_mem + 8u, &empty, sizeof empty);
    CHECK(ConsumeWound52(6000u) == 0u);
    CHECK(g_wound_orig_saw_free_slot && g_wound_orig_calls == 3u && g_wound_free_calls == 1u);

    SetWoundEntry(0u, 6000u, 500u, CHAOS_WOUND_SENTINEL, 0x10ULL, 0.0f);
    SetWoundEntry(1u, 6001u, 0u, 0u, 0x10ULL, 0.0f);
    g_mock_fail_read_addr = (uintptr_t)g_test_wound_mgr_mem + 0x6C8u;
    g_mock_fail_read_countdown = 1; /* persistent unreadable manager, no safe destination */
    CHECK(ChaosHookWoundDecalAlloc(g_test_wound_mgr_mem, 6000u) == 0ULL);
    g_mock_fail_read_addr = 0;
    g_mock_fail_read_countdown = -1;
    CHECK(WoundSlot52(1) == 0 && WoundSlot52(0) == CHAOS_WOUND_SENTINEL);
    g_test_wound_free_fn = NULL; /* native free refused */
    CHECK(ConsumeWound52(6000u) == 0u);
    CHECK(WoundSlot52(1) == CHAOS_WOUND_SENTINEL && g_wound_pool_guard.total_rescues == 2);
    CHECK(g_wound_pool_guard.emergency_reclaimed == 1 && !g_wound_clear_calls);
    g_test_wound_free_fn = MockWoundFree;
    /* Later destruction must not release another unit's slot. */
    SetWoundEntry(0u, 6000u, 500u, CHAOS_WOUND_SENTINEL, 0x10ULL, 0.0f);
    MockWoundFree(NULL, 0u, 0u);
    CHECK(WoundOwners52(0u, 0u) == 0 && WoundSlot52(2) == 1u);
    FillWoundBucket(0u, 32u);
    memset(g_test_wound_descs_mem[0] + 8u, 0, 4u);
    CHECK(ChaosHookWoundDecalAlloc(g_test_wound_mgr_mem, 6000u) == 0ULL);
    memset(g_test_wound_mgr_mem + 0x6C8u, 0, 4u);
    CHECK(ChaosHookWoundDecalAlloc(g_test_wound_mgr_mem, 6000u) == 0ULL);
    CHECK(g_wound_free_calls == 2u && g_wound_orig_calls == 3u && WoundSlot52(0) == CHAOS_WOUND_SENTINEL);
    MockPkgRelease(sys, ids, count);
}

static unsigned count_reads52;
static int ChurnCount52(uintptr_t address, void* out, size_t size)
{
    if (address == (uintptr_t)g_test_wound_mgr_mem + 0x6C8u) {
        uint32_t count = 2 + (++count_reads52 & 1);
        memcpy(g_test_wound_mgr_mem + 0x6C8u, &count, sizeof count);
    }
    return MockRead(address, out, size);
}

static int CompactOnce52(uintptr_t address, void* out, size_t size)
{
    if (address == (uintptr_t)g_test_wound_mgr_mem + 0x6C8u && ++count_reads52 == 2) {
        /* Add an owner to the apparent orphan just before commit. */
        uint32_t count = 3;
        SetWoundEntry(2, 8202, 77, 1, 0x10, 0);
        memcpy(g_test_wound_mgr_mem + 0x6C8u, &count, sizeof count);
    }
    return MockRead(address, out, size);
}

static int swapped52;
static int SwapOwnersOnce52(uintptr_t address, void* out, size_t size)
{
    /* Move A to the next row just before the scan reads B. */
    if (!swapped52 && address == (uintptr_t)g_test_wound_entries_mem + 2 * CHAOS_WOUND_ENTRY_STRIDE) {
        SetWoundEntry(1, 8252, 77, 1, 0x10, 1);
        SetWoundEntry(2, 8251, 0, 0, 0x10, 0);
        swapped52 = 1;
    }
    return MockRead(address, out, size);
}

static int SwapAliasOnce52(uintptr_t address, void* out, size_t size)
{
    /* Owners [0, 1, 0] become [0, 0, 1] after the middle row was read. */
    if (!swapped52 && address == (uintptr_t)g_test_wound_entries_mem + 3 * CHAOS_WOUND_ENTRY_STRIDE) {
        SetWoundEntry(2, 8353, 9, 0, 0x10, 1);
        SetWoundEntry(3, 8352, 8, 1, 0x10, 2);
        swapped52 = 1;
    }
    return MockRead(address, out, size);
}

static unsigned manager_failures52;
static int FailManagerReads52(uintptr_t address, void* out, size_t size)
{
    if (address == (uintptr_t)g_test_wound_mgr_mem + 0x6C8u && ++count_reads52 <= manager_failures52) return 1;
    return MockRead(address, out, size);
}

static unsigned denied52, deny_through52;
static int IgnoreRetirement52(uintptr_t address, const void* data, size_t size)
{
    uintptr_t base = (uintptr_t)g_test_wound_entries_mem;
    if (address > base && address <= base + deny_through52 * CHAOS_WOUND_ENTRY_STRIDE) {
        ++denied52;
        return 0; /* apparent success without changing the owner */
    }
    return MockWrite(address, data, size);
}

static int fallback_change52;
static int ChangeBeforeShare52(uintptr_t address, void* out, size_t size)
{
    if (denied52 != 4 || address != (uintptr_t)g_test_wound_mgr_mem + 0x6C8u)
        return MockRead(address, out, size);
    ++count_reads52;
    if (fallback_change52 >= 4) {
        /* The preferred cell changes as an unrelated row comes and goes. */
        uint32_t count = 3 + (count_reads52 & 1);
        memcpy(g_test_wound_mgr_mem + 0x6C8u, &count, sizeof count);
        uint16_t tag = (uint16_t)count;
        if (fallback_change52 == 5 && count_reads52 >= 2) {
            tag = CHAOS_WOUND_SENTINEL;
            SetWoundEntry(1, 8451, 11, CHAOS_WOUND_SENTINEL, 0x10, 5);
        }
        memcpy(g_test_wound_pool_mem + 8u, &tag, sizeof tag);
    } else if (fallback_change52 == 3 && count_reads52 == 2) {
        uint16_t tag = 42;
        memcpy(g_test_wound_pool_mem + 8u, &tag, sizeof tag);
    } else if (fallback_change52 == 2 && count_reads52 == 1) {
        SetWoundEntry(1, 8453, 13, 0, 0x10, 5);
    } else if (fallback_change52 < 2 && count_reads52 == 1) {
        SetWoundEntry(2, 8452, 12, CHAOS_WOUND_SENTINEL, 0x10, 2);
        if (fallback_change52 == 1) {
            SetWoundEntry(0, 8450, 1, 1, 0x10, 0);
        } else {
            uint16_t empty = CHAOS_WOUND_SENTINEL;
            memcpy(g_test_wound_pool_mem + 10u, &empty, sizeof empty);
        }
    }
    return MockRead(address, out, size);
}

static void TestWoundFaults52(void)
{
    const HfApi* saved = hf;
    HfApi api = *hf;
    hf = &api;
    g_wound_alloc_orig = MockWoundAllocOrig;
    for (int mode = 0; mode < 5; ++mode) {
        /* Zombie, oldest, emergency transfer, false success, and mission end. */
        ResetWoundFixture(3, 2, 2);
        FillWoundBucket(1, 2);
        SetWoundEntry(0, 8100, 1, CHAOS_WOUND_SENTINEL, 0x30, 0);
        SetWoundEntry(1, 8101, mode == 1 ? 11 : 0, 0, 0x30, 99);
        SetWoundEntry(2, 8102, mode == 1 ? 12 : 0, 1, 0x30, 2);
        stopped = mode == 2;
        g_phase = mode == 4 ? PHASE_ENDED : PHASE_ACTIVE;
        denied52 = 0;
        deny_through52 = 1;
        if (mode == 3) api.write = IgnoreRetirement52;
        else g_mock_fail_write_countdown = 0;
        CHECK(ConsumeWound52(8100) == 1);
        CHECK(WoundSlot52(1) == 0 && WoundSlot52(2) == CHAOS_WOUND_SENTINEL);
        CHECK(g_wound_pool_guard.total_rescues == 1);
        CHECK(mode == 3 ? denied52 == 1 : g_mock_fail_write_countdown == -1);
        if (mode == 2 || mode == 4) {
            CHECK(!g_wound_free_calls && !g_wound_orig_calls && !g_wound_clear_calls);
            CHECK(g_wound_pool_guard.emergency_reclaimed == 1);
        } else {
            CHECK(g_wound_free_calls == 1 && g_wound_last_free_slot == 1 && g_wound_last_free_bucket == 1);
            CHECK(g_wound_orig_calls == 1 && g_wound_clear_calls == (mode == 1));
            if (mode == 1) CHECK(g_wound_last_clear_eid == 8102);
        }
        api.write = MockWrite;
        stopped = 0;
        g_phase = PHASE_ACTIVE;
    }

    /* An unrelated row changes on every manager read. Never evict from a stale scan. */
    api.read = ChurnCount52;
    for (int full = 0; full <= 1; ++full) {
        ResetWoundFixture(2, full ? 1 : 2, 1);
        FillWoundBucket(0, 1);
        SetWoundEntry(0, 8150, 1, CHAOS_WOUND_SENTINEL, 0x10, 0);
        SetWoundEntry(1, 8151, 11, 0, 0x10, 5);
        SetWoundEntry(2, 8152, 12, CHAOS_WOUND_SENTINEL, 0x10, 1);
        count_reads52 = 0;
        if (full) {
            CHECK(ConsumeWoundSlot52(8150) == 0);
            CHECK(!g_wound_orig_calls && WoundOwners52(0, 0) == 2);
        } else {
            CHECK(ConsumeWound52(8150) == 1);
            CHECK(count_reads52 == 2 && g_wound_orig_calls == 1 && g_wound_orig_saw_free_slot);
            /* Leave the occupied cell unowned. Fallback can reuse it without freeing it. */
            SetWoundEntry(0, 8150, 1, CHAOS_WOUND_SENTINEL, 0x10, 0);
            CHECK(ConsumeWound52(8150) == 1);
            CHECK(g_wound_orig_calls == 1);
        }
        CHECK(count_reads52 >= 2 && !g_wound_free_calls && WoundSlot52(1) == 0);
    }
    api.read = MockRead;

    /* Retry a one-shot retirement failure before sharing the only slot. */
    ResetWoundFixture(2, 1, 1);
    FillWoundBucket(0, 1);
    SetWoundEntry(0, 8160, 1, CHAOS_WOUND_SENTINEL, 0x10, 0);
    SetWoundEntry(1, 8161, 11, 0, 0x10, 5);
    g_mock_fail_write_countdown = 0;
    CHECK(ConsumeWound52(8160) == 0);
    CHECK(g_mock_fail_write_countdown == -1 && WoundSlot52(1) == CHAOS_WOUND_SENTINEL);
    CHECK(g_wound_free_calls == 1 && g_wound_orig_calls == 1);

    ResetWoundFixture(2, 2, 2);
    FillWoundBucket(0, 2);
    SetWoundEntry(0, 8200, 1, CHAOS_WOUND_SENTINEL, 0x10, 0);
    SetWoundEntry(1, 8201, 0, 0, 0x10, 1);
    count_reads52 = 0;
    api.read = CompactOnce52;
    CHECK(ConsumeWound52(8200) == 0);
    CHECK(count_reads52 >= 4 && WoundSlot52(2) == 1 && g_wound_free_calls == 1);
    api.read = MockRead;

    /* A repeated row can hide B's slot without changing the entry count. */
    ResetWoundFixture(3, 2, 2);
    FillWoundBucket(0, 2);
    SetWoundEntry(0, 8250, 1, CHAOS_WOUND_SENTINEL, 0x10, 0);
    SetWoundEntry(1, 8251, 0, 0, 0x10, 0);
    SetWoundEntry(2, 8252, 77, 1, 0x10, 1);
    swapped52 = 0;
    api.read = SwapOwnersOnce52;
    CHECK(ConsumeWound52(8250) == 0);
    api.read = MockRead;
    CHECK(swapped52 && WoundSlot52(1) == 1 && WoundSlot52(2) == CHAOS_WOUND_SENTINEL);
    CHECK(g_wound_free_calls == 1 && g_wound_last_free_slot == 0);
    CHECK(!g_wound_pool_guard.orphans_reclaimed && WoundOwners52(0, 1) == 1);

    /* A multiply-owned slot must never be freed through either alias. */
    ResetWoundFixture(4, 2, 2);
    FillWoundBucket(0, 2);
    SetWoundEntry(0, 8300, 1, CHAOS_WOUND_SENTINEL, 0x10, 0);
    SetWoundEntry(1, 8301, 0, 0, 0x10, 0);
    SetWoundEntry(2, 8302, 8, 0, 0x10, 2);
    SetWoundEntry(3, 8303, 9, 1, 0x10, 1);
    CHECK(ConsumeWound52(8300) == 1);
    CHECK(WoundSlot52(1) == 0 && WoundSlot52(2) == 0 && g_wound_last_free_slot == 1);

    ResetWoundFixture(4, 2, 2);
    FillWoundBucket(0, 2);
    SetWoundEntry(0, 8350, 1, CHAOS_WOUND_SENTINEL, 0x10, 0);
    SetWoundEntry(1, 8351, 0, 0, 0x10, 0);
    SetWoundEntry(2, 8352, 8, 1, 0x10, 2);
    SetWoundEntry(3, 8353, 9, 0, 0x10, 1);
    swapped52 = 0;
    api.read = SwapAliasOnce52;
    CHECK(ConsumeWound52(8350) == 1);
    api.read = MockRead;
    CHECK(swapped52 && WoundSlot52(1) == 0 && WoundSlot52(2) == 0);
    CHECK(WoundSlot52(3) == CHAOS_WOUND_SENTINEL && WoundOwners52(0, 0) == 2);
    CHECK(g_wound_free_calls == 1 && g_wound_last_free_slot == 1);

    /* Recover in one call with either free space or a retirable owner. */
    api.read = FailManagerReads52;
    for (unsigned full = 0; full <= 1; ++full) {
        unsigned limit = full ? 7 : 8;
        for (manager_failures52 = 1; manager_failures52 <= limit; ++manager_failures52) {
            ResetWoundFixture(2, full ? 1 : 2, 1);
            FillWoundBucket(0, 1);
            SetWoundEntry(0, 8370, 1, CHAOS_WOUND_SENTINEL, 0x10, 0);
            SetWoundEntry(1, 8371, 11, 0, 0x10, 5);
            count_reads52 = 0;
            CHECK(ConsumeWound52(8370) == (full ? 0 : 1));
            CHECK(count_reads52 > manager_failures52 && g_wound_orig_calls == 1);
            CHECK(g_wound_orig_saw_free_slot && g_wound_free_calls == full);
            CHECK(WoundSlot52(1) == (full ? CHAOS_WOUND_SENTINEL : 0));
        }
    }
    api.read = MockRead;

    /* A persistently unreadable owner cannot block an in-range assignment. */
    ResetWoundFixture(2, 1, 1);
    FillWoundBucket(1, 1);
    SetWoundEntry(0, 8375, 1, CHAOS_WOUND_SENTINEL, 0x30, 0);
    SetWoundEntry(1, 8376, 11, 0, 0x30, 5);
    g_mock_fail_read_addr = (uintptr_t)g_test_wound_entries_mem + CHAOS_WOUND_ENTRY_STRIDE;
    g_mock_fail_read_countdown = 0;
    unsigned failures = ref_failures;
    CHECK(ConsumeWoundSlot52(8375) == 0);
    CHECK(ref_failures - failures > 8 && WoundOwners52(1, 0) == 2);
    CHECK(!g_wound_orig_calls && !g_wound_free_calls && !g_wound_clear_calls);

    /* The guard cannot assign an unreadable, missing or unwritable self entry. */
    SetWoundEntry(0, 8375, 1, CHAOS_WOUND_SENTINEL, 0x30, 0);
    g_mock_fail_read_addr = (uintptr_t)g_test_wound_mgr_mem + 0x6C8u;
    CHECK(!ChaosHookWoundDecalAlloc(g_test_wound_mgr_mem, 8375));
    CHECK(WoundSlot52(0) == CHAOS_WOUND_SENTINEL);
    g_mock_fail_read_addr = (uintptr_t)g_test_wound_entries_mem;
    CHECK(!ChaosHookWoundDecalAlloc(g_test_wound_mgr_mem, 8375));
    CHECK(WoundSlot52(0) == CHAOS_WOUND_SENTINEL);
    g_mock_fail_read_addr = 0;
    g_mock_fail_read_countdown = -1;
    CHECK(!ChaosHookWoundDecalAlloc(g_test_wound_mgr_mem, 8377));
    CHECK(WoundSlot52(0) == CHAOS_WOUND_SENTINEL);
    unsigned writes = g_mock_write_calls_seen;
    g_mock_writing_active = -1;
    CHECK(!ChaosHookWoundDecalAlloc(g_test_wound_mgr_mem, 8375));
    g_mock_writing_active = 0;
    CHECK(g_mock_write_calls_seen - writes == 4); /* Two retirements and two self writes. */
    CHECK(WoundSlot52(0) == CHAOS_WOUND_SENTINEL && WoundSlot52(1) == 0);
    CHECK(!g_wound_orig_calls && !g_wound_free_calls && !g_wound_clear_calls);

    /* A failed readback can follow a successful retirement write. */
    ResetWoundFixture(2, 1, 1);
    FillWoundBucket(0, 1);
    SetWoundEntry(0, 8380, 1, CHAOS_WOUND_SENTINEL, 0x10, 0);
    SetWoundEntry(1, 8381, 11, 0, 0x10, 5);
    g_mock_corrupt_readback_addr = (uintptr_t)g_test_wound_entries_mem + CHAOS_WOUND_ENTRY_STRIDE;
    g_mock_corrupt_readback_once = 2;
    ChaosWoundScan scan;
    CHECK(ChaosWoundEnsureFreeSlot(0, g_test_wound_mgr_mem, 8380, &scan) == -1);
    CHECK(!g_mock_corrupt_readback_once && WoundSlot52(1) == 0 && !g_wound_free_calls);
    g_mock_corrupt_readback_addr = 0;

    /* No owner can retire. Prefer a culled unit, then the oldest unit. */
    api.write = IgnoreRetirement52;
    for (uint32_t cap = 1; cap <= 3; ++cap) {
        ResetWoundFixture(cap + 1, cap, 1);
        FillWoundBucket(0, cap);
        SetWoundEntry(0, 8400, 1, CHAOS_WOUND_SENTINEL, 0x10, 0);
        SetWoundEntry(1, 8401, cap == 1 ? 0 : 11, 0, 0x10, 5);
        if (cap >= 2) SetWoundEntry(2, 8402, cap == 2 ? 0 : 12, 1, 0x10, 2);
        if (cap == 3) SetWoundEntry(3, 8403, 13, 2, 0x10, 9);
        deny_through52 = cap;
        denied52 = 0;
        CHECK(!ChaosHookWoundDecalAlloc(g_test_wound_mgr_mem, 8400));
        uint16_t slot = WoundSlot52(0);
        uint16_t* pool = (uint16_t*)(g_test_wound_pool_mem + 8u);
        CHECK(slot < cap && pool[slot] != CHAOS_WOUND_SENTINEL);
        CHECK(slot == cap - 1);
        CHECK(denied52 == 2 * cap && !g_wound_free_calls && !g_wound_orig_calls);
        CHECK(!g_wound_pool_guard.total_rescues && !g_wound_clear_calls);
        for (uint32_t i = 1; i <= cap; ++i) CHECK(WoundSlot52(i) == i - 1);
    }

    /* Capacity and ownership can change after the last candidate refuses. */
    api.read = ChangeBeforeShare52;
    for (fallback_change52 = 0; fallback_change52 < 6; ++fallback_change52) {
        ResetWoundFixture(3, 2, 1);
        FillWoundBucket(0, 2);
        SetWoundEntry(0, 8450, 1, CHAOS_WOUND_SENTINEL, 0x10, 0);
        SetWoundEntry(1, 8451, 11, 0, 0x10, 5);
        SetWoundEntry(2, 8452, 12, 1, 0x10, 2);
        if (fallback_change52 >= 4) SetWoundEntry(3, 8454, 14, CHAOS_WOUND_SENTINEL, 0x10, 0);
        deny_through52 = 2;
        denied52 = count_reads52 = 0;
        if (fallback_change52 == 5) {
            CHECK(ConsumeWound52(8450) == 0);
            CHECK(g_wound_orig_calls == 1 && g_wound_orig_saw_free_slot);
        } else if (fallback_change52 >= 2) {
            if (fallback_change52 == 4) g_mock_fail_write_countdown = 0;
            uint16_t slot = ConsumeWoundSlot52(8450);
            CHECK(!g_wound_orig_calls && WoundOwners52(0, slot) == 2);
            CHECK(WoundSlot52(1) == 0 && WoundSlot52(2) == 1);
            if (fallback_change52 == 3) CHECK(count_reads52 == 4);
            if (fallback_change52 == 4) CHECK(g_mock_fail_write_countdown == -1);
        } else {
            CHECK(ConsumeWound52(8450) == 1);
            CHECK(g_wound_orig_calls == 1 && g_wound_orig_saw_free_slot == (fallback_change52 == 0));
            CHECK(WoundOwners52(0, 0) == 1);
        }
        CHECK(count_reads52 && denied52 == 4 && !g_wound_free_calls);
    }
    hf = saved;
    g_wound_alloc_orig = NULL;
}

static void TestWoundPoolGuard52(void)
{
    ChaosWoundScan scan = {0};

    stopped = 0;
    InterlockedExchange(&g_phase, PHASE_ACTIVE);
    /* 1. Fast path: 31/32 occupied -> 0 rescues, 0 frees. */
    ResetWoundFixture(2u, 32u, 32u);
    FillWoundBucket(0u, 31u);
    SetWoundEntry(0u, 1001u, 501u, CHAOS_WOUND_SENTINEL, 0x10ULL, 1.0f);
    SetWoundEntry(1u, 1002u, 502u, 0u, 0x10ULL, 5.0f);
    CHECK(ChaosWoundEnsureFreeSlot(0u, g_test_wound_mgr_mem, 1001u, &scan) == 0);
    CHECK(g_wound_free_calls == 0u && g_wound_clear_calls == 0u);

    /* 2. Orphaned/leaked pool slot (0x7A3421 bug): 32/32 full, slot 17 owned by nobody -> reclaim slot 17. */
    ResetWoundFixture(32u, 32u, 32u);
    FillWoundBucket(0u, 32u);
    SetWoundEntry(0u, 2000u, 900u, CHAOS_WOUND_SENTINEL, 0x10ULL, 0.0f);
    for (uint32_t i = 1u; i < 32u; ++i) {
        uint16_t s = (i < 18u) ? (uint16_t)(i - 1u) : (uint16_t)i;
        SetWoundEntry(i, 2000u + i, 900u + i, s, 0x10ULL, (float)i);
    }
    CHECK(ChaosWoundEnsureFreeSlot(0u, g_test_wound_mgr_mem, 2000u, &scan) == 1);
    CHECK(scan.view.bucket == 0u && scan.view.cap == 32u && scan.freed == 17u);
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
    CHECK(ChaosWoundEnsureFreeSlot(0u, g_test_wound_mgr_mem, 3000u, &scan) == 2);
    CHECK(scan.view.bucket == 0u && scan.freed == 5u);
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
    CHECK(ChaosWoundEnsureFreeSlot(0u, g_test_wound_mgr_mem, 4000u, &scan) == 3);
    CHECK(scan.freed == 12u && g_wound_free_calls == 1u && g_wound_last_free_slot == 12u);
    CHECK(g_wound_clear_calls == 1u && g_wound_last_clear_eid == 4013u);
    uint16_t e_after = 0u;
    memcpy(&e_after, g_test_wound_entries_mem + 13u * CHAOS_WOUND_ENTRY_STRIDE, 2u);
    CHECK(e_after == CHAOS_WOUND_SENTINEL && g_wound_pool_guard.oldest_evicted == 1L);

    /* 5. Bucket 1 (type > 0x29) isolation: Bucket 0 full does NOT affect Bucket 1 when Bucket 1 has free slots. */
    ResetWoundFixture(2u, 32u, 32u);
    FillWoundBucket(0u, 32u);
    SetWoundEntry(0u, 5000u, 600u, CHAOS_WOUND_SENTINEL, 0x30ULL, 0.0f);
    SetWoundEntry(1u, 5001u, 601u, 0u, 0x10ULL, 9.0f);
    CHECK(ChaosWoundEnsureFreeSlot(0u, g_test_wound_mgr_mem, 5000u, &scan) == 0);
    FillWoundBucket(1u, 32u);
    CHECK(ChaosWoundEnsureFreeSlot(0u, g_test_wound_mgr_mem, 5000u, &scan) == 1);
    CHECK(scan.view.bucket == 1u && g_wound_last_free_bucket == 1u && g_wound_free_calls == 1u);

    /* 6. Full detour ChaosHookWoundDecalAlloc guarantees orig observes a free 0x3FF slot. */
    for (int drain = 0; drain <= 1; ++drain) {
        ResetWoundFixture(33u, 32u, 32u);
        FillWoundBucket(0u, 32u);
        SetWoundEntry(0u, 6000u, 500u, CHAOS_WOUND_SENTINEL, 0x10ULL, 0.0f);
        for (uint32_t i = 0u; i < 32u; ++i) {
            SetWoundEntry(i + 1u, 6001u + i, 0u, (uint16_t)i, 0x10ULL, 0.0f);
        }
        InterlockedExchange(&g_phase, PHASE_ACTIVE);
        g_wound_alloc_orig = MockWoundAllocOrig;
        if (drain) {
            stopped = 0;
            g_pins_ok = 1;
            g_chaos_owned_pkgs[0] = 0x5211ULL;
            g_chaos_owned_pkg_count = g_ship_release_retries = 1;
            g_ship_release_delay = 0;
            MockPkgRequest(NULL, g_chaos_owned_pkgs, 1);
            g_mock.pkg_release = AllocateDuringRelease;
            ChaosDrainRetiredClaims(0.016f);
            g_mock.pkg_release = MockPkgRelease;
            CHECK(!g_resetting && !g_chaos_owned_pkg_count && g_wound_orig_calls == 3u);
            g_pins_ok = 0;
        } else {
            CHECK(ChaosHookWoundDecalAlloc(g_test_wound_mgr_mem, 6000u) == 1ULL);
        }
        CHECK(g_wound_orig_calls == (drain ? 3u : 1u) && g_wound_orig_saw_free_slot == 1 && g_wound_pool_guard.zombies_reclaimed == 1L);
        g_wound_alloc_orig = NULL;
    }

    /* 7. All-NaN ages (any_idx fallback) and self reuse at capacity. */
    ResetWoundFixture(33u, 32u, 32u);
    FillWoundBucket(0u, 32u);
    SetWoundEntry(0u, 7000u, 400u, CHAOS_WOUND_SENTINEL, 0x10ULL, 0.0f);
    for (uint32_t i = 0u; i < 32u; ++i) {
        SetWoundEntry(i + 1u, 7001u + i, 401u + i, (uint16_t)i, 0x10ULL, NAN);
    }
    CHECK(ChaosWoundEnsureFreeSlot(0u, g_test_wound_mgr_mem, 7000u, &scan) == 3);
    CHECK(scan.freed == 0u && g_wound_free_calls == 1u && g_wound_clear_calls == 1u && g_wound_last_clear_eid == 7001u);

    ResetWoundFixture(1u, 1u, 1u);
    FillWoundBucket(0u, 1u);
    SetWoundEntry(0u, 8000u, 300u, 0u, 0x10ULL, 0.0f);
    g_wound_alloc_orig = MockWoundAllocOrig;
    CHECK(ConsumeWound52(8000) == 0 && g_wound_orig_calls == 1);
    CHECK(!g_wound_free_calls && !g_wound_pool_guard.total_rescues);
    g_wound_alloc_orig = NULL;
    TestWoundFaults52();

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
    CHECK(ChaosWoundEnsureFreeSlot(0u, g_test_wound_mgr_mem, 9000u, &scan) == 3);
    CHECK(scan.freed == 7u && g_wound_free_calls == 1u && g_wound_clear_calls == 0u);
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
    CHECK(FixturePushJob(&g_spawn_queue, &skip_job));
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
    CHECK(FixturePushJob(&g_spawn_queue, &bjob0));
    CHECK(FixturePushJob(&g_spawn_queue, &bjob1));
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
        /* Populate the actual backing roster, not just the cached copy.
         * The carrier re-reads role, hash and level weight at submission. */
        ChaosRosterUnit *u=&g_rosters[CHAOS_BOTS][r];
        u->role_id=(uint32_t)(100+r);
        memcpy(u->row_bytes,&u->role_id,4);
        memcpy(u->row_bytes+8,&u->entity_hash,8);
        float w=1.f;
        memcpy(u->row_bytes+ChaosWeightOffset(game,10),&w,4);
        memcpy((void*)u->row_addr,u->row_bytes,sizeof u->row_bytes);
        CHECK(ChaosTransportRole(game,CHAOS_BOTS,r,ChaosWeightOffset(game,10)));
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

    /* 4. Keep the pre-entry rollback test on the reachable cached alias
     * path. A blocked private job now ends before any call (covered below). */
    D12Setup38(80);
    Ratio41View(0, 0, 80);
    memset(mock_cache, 0, sizeof mock_cache);
    for (uint32_t i = 0u; i < 44u; ++i) mock_cache[i] = 0x4000ULL + i;
    mock_cache[0]=g_owned_alias.resources[0];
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
    CHECK(FixturePushJob(&g_spawn_queue, &fb_job));
    unsigned before_issued = g_d12_mission_issued;
    g_test_refuse_after_issued_52 = before_issued;
    unsigned before_fb = g_enemy_cache64.alias_fallbacks;
    before_roster = g_roster_calls;
    DrainTheaterSpawnQueue(game, director);
    hf = pre_refuse_hf;
    CHECK(g_test_refusal_count_77 > 0);
    CHECK(g_enemy_cache64.alias_fallbacks == before_fb);
    CHECK(!g_owned_alias.pending[0] && !g_owned_alias.planned_pending[0]);
    CHECK(g_roster_calls == before_roster);
    mock_cache[0]=0x4000ULL;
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
    CHECK(FixturePushJob(&g_spawn_queue, &fb_job));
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

/* Cache pressure may change an ordinary draw, never a stamped job. */
static void TestOwnedCachePressure77(void)
{
    const HfApi* saved=hf;
    D12Setup38(80);
    uintptr_t game=(uintptr_t)g_arena_game, director=(uintptr_t)g_director_mem;
    uint64_t table[64]={0};
    g_test_enemy_cache64=table;
    g_test_enemy_cache64_pin_fail=0;
    ChaosEnemyCache64ClearInflight();
    clock_state.age=300;
    Ratio41View(0,0,80);
    CHECK(D12OwnedScope(game));
    for(unsigned i=0;i<44;++i)table[i]=0x10000u+i;
    const unsigned mask=(1u<<0)|(1u<<1)|(1u<<3)|(1u<<6)|(1u<<9);
    for(unsigned f=0;f<3;++f)
        for(unsigned r=0;r<12;++r)if(mask&(1u<<r))table[12*f+r]=g_owned_alias.resources[3*r+f];
    table[43]=0;
    CHECK(!ChaosD12AvailableRows(0,12));
    ChaosEnemyCache64RecordInflight(g_owned_alias.resources[6],clock_state.age);
    CHECK(ChaosD12AvailableRows(0,12)==(mask|(1u<<2)) && !ChaosD12AvailableRows(0,11));
    clock_state.age+=CHAOS_ENEMY_CACHE64_INFLIGHT_TTL_S;
    CHECK(!ChaosD12AvailableRows(0,12) && g_enemy_cache64.inflight[0].hash);
    ChaosEnemyCache64ClearInflight();
    table[43]=0x1002b;
    unsigned missed=0, coverage[3]={0}, original_unavailable=0, named=0;
    int rows[32]={0};
    g_prng_state=21000;
    for(int f=0;f<3;++f)for(int batch=0;batch<64;++batch) {
        int raw[32], expected[6];
        uint32_t roles[6], seed=g_prng_state;
        PickRoleArrayAndRows(f,12,6,roles,expected);
        uint32_t end=g_prng_state;
        g_prng_state=seed;
        CHECK(ChaosPickPlatoonCandidates(f,12,6,rows,raw)==6);
        CHECK(g_prng_state==end && !memcmp(raw,expected,sizeof expected));
        unsigned heavy=0;
        for(int i=0;i<6;++i) {
            CHECK(rows[i]>=0 && rows[i]<12);
            if(mask&(1u<<raw[i])) CHECK(raw[i]==rows[i]);
            else ++original_unavailable;
            CHECK((raw[i]>=6)==(rows[i]>=6));
            CHECK(OriginalVariantKnown(f,rows[i])==OriginalVariantKnown(f,raw[i]));
            if(OriginalVariantKnown(f,raw[i])) { CHECK(rows[i]==raw[i]); ++named; }
            coverage[f]|=1u<<rows[i];
            if(!(mask&(1u<<rows[i])))++missed;
            if(rows[i]>=6)++heavy;
        }
        CHECK(heavy<=1);
    }
    /* Evict one selected resource after registration. The cached base
     * is no substitute for ownership. The rest of the group survives. */
    unsigned before=g_roster_calls, issued=g_d12_mission_issued;
    unsigned cancelled=g_delivery_stats.queue_cancelled;
    ChaosSpawnJob job={0};
    job.faction=CHAOS_BOTS;
    job.flags=0x3Cu;
    job.row_slot=0;
    CHECK(FixturePushJob(&g_spawn_queue,&job));
    const uint32_t id=g_spawn_queue.jobs[g_spawn_queue.head].passenger_id;
    job.row_slot=1;
    CHECK(FixturePushJob(&g_spawn_queue,&job));
    table[0]=kCdAliasBases[0];
    g_mock_return_roster_entities=1;
    g_mock_roster_emit_sync_callback=1;
    unsigned journal=g_journal.count;
    DrainTheaterSpawnQueue(game,director);
    unsigned ended=0;
    for(unsigned i=journal;i<g_journal.count;++i) {
        const ChaosJournalRow* r=&g_journal.rows[(g_journal.head+i)%CHAOS_JOURNAL_CAP];
        if(r->tag=='D' && r->epoch==g_mission_epoch && r->entity==id && r->a==END_CACHE)++ended;
    }
    printf("OWNED77 draws=1152 raw_unavailable=%u unavailable=%u named=%u coverage=%03x,%03x,%03x issued=%u known=%u denied=%u\n",
           original_unavailable,missed,named,coverage[0],coverage[1],coverage[2],g_roster_calls-before,
           CdAliasKnown(&g_owned_alias,0),ended);
    CHECK(original_unavailable>0);
    CHECK(named>0 && missed==named && missed<original_unavailable);
    CHECK(coverage[0]==(mask|(1u<<11)) && coverage[1]==(mask|(1u<<8)) && coverage[2]==mask);
    CHECK(ended==1 && g_delivery_stats.queue_cancelled==cancelled+1);
    CHECK(!g_spawn_queue.count && g_roster_calls==before+1 && g_d12_mission_issued==issued+1);
    CHECK(CdAliasKnown(&g_owned_alias,0)==1 && !g_owned_alias.pending[0] &&
          !g_owned_alias.original_uncertain[0] && !g_normal_uncertain[0]);

    CHECK(g_enemy_cache64.owned_refusals==1);
    HfSpawnEvent e={0};
    e.info.size=sizeof e;e.info.kind=HF_ON_SPAWN;e.entity=109101;e.authority=1;
    e.resource=kCdAliasBases[0];
    OnSpawn(self,(const HfEventInfo*)&e,NULL);
    CHECK(CdAliasKnown(&g_owned_alias,0)==1 && !g_owned_alias.pending[0]);

    /* No other private ticket available. Do not recruit a different
     * faction, burn named escrow or modify a committed passenger. */
    for(int r=1;r<12;++r)table[r]=0x10000u+r;
    CHECK(!ChaosD12AvailableRows(0,12));
    CHECK(ChaosPickPlatoonRows(0,12,6,rows)==6);
    job.row_slot=0;
    CHECK(FixturePushJob(&g_spawn_queue,&job));
    DrainTheaterSpawnQueue(game,director);
    CHECK(!g_spawn_queue.count && g_enemy_cache64.owned_refusals==2 && g_roster_calls==before+1);
    CHECK(!g_owned_alias.original_uncertain[0] && !g_owned_alias.pending[0]);
    for(int r=1;r<12;++r)if(mask&(1u<<r))table[r]=g_owned_alias.resources[3*r];

    /* An old queued miss does not become an order in the next mission.
     * Preserve the hard census and retain dispatch checks at 64 of 64. */
    unsigned epoch=g_mission_epoch, hard=CdAliasOutstanding(&g_owned_alias);
    job.row_slot=0;
    CHECK(FixturePushJob(&g_spawn_queue,&job));
    Life35MissionRestart();
    CHECK(g_mission_epoch!=epoch && !g_spawn_queue.count && !g_enemy_cache64.owned_refusals);
    CHECK(CdAliasOutstanding(&g_owned_alias)==hard && !g_d12_mission_issued);
    uint32_t avatar=78;
    clock_state.age=150;
    ChaosUpdateD12GroundGrace(game,&avatar,1);
    clock_state.age=200;
    g_recent_frame_dt=.016f;
    Ratio41View(0,0,80);
    for(unsigned i=44;i<64;++i)table[i]=0x10000u+i;
    CHECK(ChaosD12AvailableRows(0,12)==(mask&~1u));
    before=g_roster_calls;
    CHECK(FixturePushJob(&g_spawn_queue,&job));
    job.row_slot=1;
    CHECK(FixturePushJob(&g_spawn_queue,&job));
    DrainTheaterSpawnQueue(game,director);
    printf("M2 queue=%u refused=%u calls=%u issued=%u hard=%u pending=%u cancelled=%u blocked=%u\n",g_spawn_queue.count,g_enemy_cache64.owned_refusals,g_roster_calls-before,g_d12_mission_issued,CdAliasOutstanding(&g_owned_alias),g_owned_alias.pending[0],g_delivery_stats.queue_cancelled,g_delivery_stats.blocked_no_source);
    CHECK(!g_spawn_queue.count && g_enemy_cache64.owned_refusals==1 && g_roster_calls==before+1);
    CHECK(g_d12_mission_issued==1 && CdAliasOutstanding(&g_owned_alias)==hard+1);
    CHECK(!g_owned_alias.pending[0] && !g_owned_alias.original_uncertain[0]);

    /* A genuine named original still takes exactly its own escrow
     * when the private row is absent and the base is cached. */
    Life35RemoveAlias(0,11);
    table[63]=kCdAliasSpecs[33].base;
    job.row_slot=11;
    CHECK(FixturePushJob(&g_spawn_queue,&job));
    DrainTheaterSpawnQueue(game,director);
    CHECK(!g_spawn_queue.count && g_roster_calls==before+2 && g_owned_alias.original_uncertain[0]==1);
    CHECK(g_enemy_cache64.owned_refusals==1 && !g_owned_alias.pending[0]);
    job.row_slot=1;
    /* Host mode still selects and checks raw rows. Cache hit on row 0,
     * native miss on row 1. Neither takes ownership of a solo alias. */
    Life35MissionRestart();
    role=HF_SESSION_HOST;
    g_recent_frame_dt=.016f;
    clock_state.age=200;
    Host42View(0,0,80);
    CHECK(!ChaosD12AvailableRows(0,12) && D12HostCardinalityScope(game));
    before=g_roster_calls;
    hard=CdAliasOutstanding(&g_owned_alias);
    unsigned skipped=g_enemy_cache64.native_skips;
    CHECK(FixturePushJob(&g_spawn_queue,&job));
    job.row_slot=0;
    CHECK(FixturePushJob(&g_spawn_queue,&job));
    DrainTheaterSpawnQueue(game,director);
    CHECK(!g_spawn_queue.count && g_roster_calls==before+1);
    CHECK(!g_enemy_cache64.owned_refusals && g_enemy_cache64.native_skips==skipped+1);
    CHECK(CdAliasOutstanding(&g_owned_alias)==hard);
    role=HF_SESSION_SOLO;
    g_mock_return_roster_entities=g_mock_roster_emit_sync_callback=0;
    g_test_enemy_cache64=NULL;
    ChaosEnemyCache64ClearInflight();
    memset(&g_owned_alias,0,sizeof g_owned_alias);
    hf=saved;
    ResetMissionState();
}

/* A direct original is budgeted before entry. Only a proved local refusal
 * with unchanged ownership and accounting may restore that exact attempt. */
static void TestUnenteredOriginal(void)
{
    const HfApi* saved=hf;
    unsigned failures=0;
    for (int c=0;c<=9;++c) {
        D12Setup38(80);
        uintptr_t game=(uintptr_t)g_arena_game, director=(uintptr_t)g_director_mem;
        int f=c==1?CHAOS_SQUIDS:CHAOS_BOTS;
        ChaosSpawnJob job={0};
        job.faction=(uint8_t)f;
        job.row_slot=f==CHAOS_SQUIDS?8u:11u;
        job.flags=0x3cu;
        Life35RemoveAlias(f,job.row_slot);
        CHECK(OriginalVariantRow(game,f,job.row_slot) && !OwnedAliasRowForJob(game,f,job.row_slot));
        unsigned prior=g_owned_alias.original_uncertain[f]=(c==1);
        g_test_refuse_after_issued_52=g_d12_mission_issued=7;
        unsigned before=g_roster_calls,refused=g_test_refusal_count_77;
        HfApi reject=*hf;
        reject.read=RefuseRosterAfterMissionIssued52;
        original_fault=c;
        g_recent_frame_dt=0.024f;
        CHECK(FixturePushJob(&g_spawn_queue,&job));
        Ratio41View(0,0,80);
        const HfApi* active=hf;
        hf=&reject;
        DrainTheaterSpawnQueue(game,director);
        hf=active;
        CHECK(g_test_refusal_count_77==refused+1 && g_roster_calls==before && !g_spawn_queue.count);
        unsigned kept=g_owned_alias.original_uncertain[f], charged=g_d12_mission_issued;
        failures+=kept!=prior+(c>=2)+(c==2) || charged!=7u+(c>=2)+(c==3);
        if (c<2) {
            /* A later real entry stays charged even on NULL. Two lifetime
             * attempts, including any old one, remain the hard stop. */
            g_mock_null_roster_remaining=1;
            g_mock_return_roster_entities=1;
            for (int n=0;n<3;++n) {
                CHECK(FixturePushJob(&g_spawn_queue,&job));
                Ratio41View(0,0,80);
                DrainTheaterSpawnQueue(game,director);
                if (!n && g_roster_calls>before)
                    CHECK(!g_mock_null_roster_remaining && g_owned_alias.original_uncertain[f]==kept+1u);
            }
            failures+=g_roster_calls-before!=2u-prior || g_owned_alias.original_uncertain[f]!=2 ||
                      g_d12_mission_issued!=7u+2u-prior;
        }
        printf("unentered case=%d prior=%u kept=%u charged=%u later=%u final=%u\n",
               c,prior,kept,charged,g_roster_calls-before,g_owned_alias.original_uncertain[f]);
        if (c==7) memcpy(g_arena_game+CHAOS_DIRECTOR_RVA,&director,sizeof director);
        role=HF_SESSION_SOLO;
        g_mock_null_roster_remaining=g_mock_return_roster_entities=0;
        hf=saved;
        ResetMissionState();
    }
    CHECK(!failures);
}

/* Solo D12 can still publish director tech 11. Compare to both the
 * unmodified raw draw and the existing full-cache private selector, same seed. */
static void TestPrivateTier11(void)
{
    const HfApi* saved=hf;
    CdActiveMode old_mode=g_detected_mods_mode;
    CdHostOptions old_opts=g_host_opts;
    unsigned rare=0, missing=0, raw_missing=0, escorts=0, raw_escorts=0;
    unsigned cold[2]={0}, hot[2]={0}, differences=0, ordinary_changed=0, controls=0;
    for (int mode=0; mode<2; ++mode) for (int c=0;c<=13;++c) {
        hf=saved;
        D12Setup38(80);
        g_native_faction=CHAOS_BOTS;
        g_detected_mods_mode=mode ? CD_MODE_EMPIRE : CD_MODE_AUTO;
        g_host_opts.active_mode=c==1 ? CD_MODE_REGULAR : CD_MODE_CLONES;
        if (c==1) g_detected_mods_mode=CD_MODE_AUTO;
        g_host_opts.loaded_from_file=c!=2;
        g_host_opts.theater_preset=c==3 ? CD_THEATER_LEVEL12_ULTRAKILL : CD_THEATER_CLONE_WARS;
        g_host_opts.chaos_intensity=c==4 ? CD_CHAOS_OFF : c==3 ? CD_CHAOS_ULTRAKILL : CD_CHAOS_CLONE_WARS;
        if(c==5) alias_level[CD_LG_DIFFICULTY_OFF]=11;
        if(c==6) role=HF_SESSION_HOST;
        if(c==7) g_coop_seen_in_mission=1;
        if(c==8) g_owned_alias.blocked=1;
        if(c==9) g_native_faction=CHAOS_BUGS;
        if(c==10) g_normal_migration_block=1;
        if(c==11) config.bugs_weight=config.squids_weight=0;
        if(c==12) g_owned_alias.ambiguous=1;
        uint64_t table[64]={0};
        g_test_enemy_cache64=table;
        g_test_enemy_cache64_pin_fail=c==13;
        ChaosEnemyCache64ClearInflight();
        unsigned mask=(1u<<1)|(1u<<2)|(1u<<7);
        if(!c)CHECK(D12OwnedScope((uintptr_t)g_arena_game));
        float pos[3]={120,40,5};
        ChaosActiveBugBreach owner={.id=19,.opened=30};
        unsigned hard=CdAliasOutstanding(&g_owned_alias);
        for(int full=0;full<=1;++full) {
            if (full) {
                for(unsigned i=0;i<44;++i)table[i]=0x8000u+i;
                for(unsigned f=1;f<=2;++f)for(unsigned r=0;r<12;++r)
                    if(mask&(1u<<r))table[f*12+r]=g_owned_alias.resources[3*r+f];
                if(!c)CHECK(ChaosD12AvailableRows(CHAOS_BUGS,12)==mask && ChaosD12AvailableRows(CHAOS_SQUIDS,12)==mask);
            }
            for(unsigned seed=21000;seed<(c?21004u:21064u);++seed){
                int raw[6], expected[6], rows[32], cargo[32], original[6];
                uint32_t roles[6];
                /* Forced ULTRAKILL draws four then two, with one heavy per group. */
                int group=c==3 ? 4 : 6;
                g_prng_state=seed;
                PickRoleArrayAndRows(CHAOS_BUGS,11,group,roles,raw);
                if(group<6) PickRoleArrayAndRows(CHAOS_BUGS,11,6-group,roles,raw+group);
                uint32_t end=g_prng_state;
                g_prng_state=seed;
                PickRoleArrayAndRowsMasked(CHAOS_BUGS,11,6,roles,expected,1,1,!c&&full?mask:0,NULL);
                g_prng_state=seed;
                g_breach_enqueue=&owner;
                CHECK(EnqueueTheaterPlatoonEx(CHAOS_BUGS,11,6,0x24u,pos,pos,0)==6);
                g_breach_enqueue=NULL;
                CHECK(g_prng_state==end);
                unsigned heavy=0;
                for(int i=0;i<6;++i){
                    ChaosSpawnJob job;
                    CHECK(ChaosSpawnQueuePop(&g_spawn_queue,&job));
                    CHECK(job.breach_id==19 && job.delivery_kind==CHAOS_DELIVERY_BREACH && job.faction==CHAOS_BUGS);
                    unsigned r=job.row_slot;
                    CHECK(r<12);
                    if(i==group) {CHECK(heavy<=1);heavy=0;}
                    heavy+=r>=6;
                    if(c) {CHECK(r==(unsigned)raw[i]);++controls;}
                    else if(!full || (mask&(1u<<raw[i]))) CHECK(r==(unsigned)raw[i]);
                    if(!c) {
                        if(full) {
                            hot[mode]|=1u<<r;
                            missing+=!(mask&(1u<<r));
                            raw_missing+=!(mask&(1u<<raw[i]));
                        } else {
                            cold[mode]|=1u<<r;
                            rare+=kCdAliasSpecs[3*r+CHAOS_BUGS].weights[10]==0;
                        }
                        differences+=r!=(unsigned)expected[i];
                    }
                }
                CHECK(heavy<=1 && !g_spawn_queue.count);
                g_prng_state=seed;
                PickRoleArrayAndRows(CHAOS_SQUIDS,11,group,roles,original);
                if(group<6) PickRoleArrayAndRows(CHAOS_SQUIDS,11,6-group,roles,original+group);
                end=g_prng_state;
                g_prng_state=seed;
                CHECK(ChaosPickPlatoonCandidates(CHAOS_SQUIDS,11,6,rows,cargo)==6);
                CHECK(g_prng_state==end);
                for(int i=0;i<6;++i) {
                    ordinary_changed+=cargo[i]!=original[i];
                    if(c || !full || (mask&(1u<<original[i])) || OriginalVariantKnown(CHAOS_SQUIDS,cargo[i])) CHECK(rows[i]==original[i]);
                    else {
                        raw_escorts+=!(mask&(1u<<cargo[i]));
                        escorts+=!(mask&(1u<<rows[i]));
                    }
                }
            }
        }
        CHECK(hard==CdAliasOutstanding(&g_owned_alias));
        g_test_enemy_cache64=NULL;
        role=HF_SESSION_SOLO;
        g_coop_seen_in_mission=0;
        g_owned_alias.blocked=g_owned_alias.ambiguous=0;
        g_test_enemy_cache64_pin_fail=0;
        g_normal_migration_block=0;
        g_host_opts=old_opts;g_detected_mods_mode=old_mode;
    }
    printf("TECH11 bugs_open=%x,%x rare=%u saturated=%x,%x misses=%u raw=%u escorts=%u raw_escorts=%u changed_cargo=%u controls=%u mask_diff=%u\n",
           cold[0],cold[1],rare,hot[0],hot[1],missing,raw_missing,escorts,raw_escorts,ordinary_changed,controls,differences);
    CHECK(!ordinary_changed && raw_escorts && !escorts);
    CHECK(!rare && cold[0]==0xfa6 && cold[1]==0xfa6);
    CHECK(raw_missing && !missing && !differences);
    memset(&g_owned_alias,0,sizeof g_owned_alias);
    hf=saved;ResetMissionState();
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
    TestOwnedCachePressure77();
    TestUnenteredOriginal();
    TestPrivateTier11();
    printf("PASS %u P0 0.5.52 wound-pool and enemy-cache64 guard checks\n", checks);
    return 0;
}

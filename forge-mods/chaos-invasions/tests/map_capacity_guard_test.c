#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/map_capacity_guard.h"

static unsigned g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

/* Mock game.dll image, EntityManager state, entity_map, and Destructibles manager. */
static uint8_t g_fake_game[0x3400000];
static uint8_t g_fake_state[0xF20000];
static uint8_t g_fake_entity_map[CD_MCG_ENTITY_MAP_SLOTS * 32u];
static uint8_t g_fake_destr_mgr[0x100];

static uint16_t g_prop_comps[4]  = { 12u, 88u, 197u, 284u }; /* 197 = destructible */
static uint16_t g_enemy_comps[3] = { 12u, 88u, 284u };       /* no destructible */
static uint16_t g_hole_comps[3]  = { 88u, 197u, 234u };      /* bug hole + destructible */

static const uint64_t RES_PROP  = 0xAAAABBBBCCCC1111ULL;
static const uint64_t RES_ENEMY = 0x2222333344445555ULL;
static const uint64_t RES_HOLE  = 0x095686275A113614ULL; /* kEvpHoles[0] */
static const uint64_t RES_RELAY = 0x9999888877776666ULL; /* post-landing calldown */

static uint32_t g_real_stamp_slot = 0u;
static int g_stamp_full = 0;

static int mock_read(uintptr_t address, void* out, size_t bytes)
{
    if (address < 0x10000u) return 1;
    memcpy(out, (const void*)address, bytes);
    return 0;
}

static uint32_t* mock_stamp_insert(void* index, float x0, float y0, float x1, float y1, uint64_t* slot)
{
    (void)index; (void)x0; (void)y0; (void)x1; (void)y1;
    if (g_stamp_full) {
        if (slot) *slot = 0xDEADBEEF12345678ULL; /* verify guard zeroes *slot even if caller left garbage */
        return NULL;
    }
    if (slot) *slot = 0x000000030000000FULL;
    return &g_real_stamp_slot;
}

static void insert_entity_row(uint64_t resource, const uint16_t* comps, uint64_t count)
{
    uint32_t start = (uint32_t)(resource & (CD_MCG_ENTITY_MAP_SLOTS - 1u));
    for (uint32_t step = 0u; step < CD_MCG_ENTITY_MAP_SLOTS; ++step) {
        uint32_t idx = (start + step) & (CD_MCG_ENTITY_MAP_SLOTS - 1u);
        uint8_t* row = g_fake_entity_map + (size_t)idx * 32u;
        uint64_t cur = 0ULL;
        memcpy(&cur, row, 8);
        if (cur == 0ULL) {
            uintptr_t p = (uintptr_t)comps;
            memcpy(row + 0u, &resource, 8);
            memcpy(row + 8u, &p, 8);
            memcpy(row + 16u, &count, 8);
            return;
        }
    }
    CHECK(0 && "entity map full");
}

static void set_destr_counts(uint32_t high, uint32_t count, uint32_t next)
{
    memcpy(g_fake_destr_mgr + 0x08u, &high, 4);
    memcpy(g_fake_destr_mgr + 0x0Cu, &count, 4);
    memcpy(g_fake_destr_mgr + 0x10u, &next, 4);
}

int main(void)
{
    memset(g_fake_game, 0, sizeof g_fake_game);
    memset(g_fake_state, 0, sizeof g_fake_state);
    memset(g_fake_entity_map, 0, sizeof g_fake_entity_map);
    memset(g_fake_destr_mgr, 0, sizeof g_fake_destr_mgr);

    uintptr_t game_base = (uintptr_t)g_fake_game;
    uintptr_t state_base = (uintptr_t)g_fake_state;
    uintptr_t map_ptr = (uintptr_t)g_fake_entity_map;
    uintptr_t destr_ptr = (uintptr_t)g_fake_destr_mgr;

    /* 1. Populate verified prologues at 0x526640 & 0x5266A0 and global at 0x3326550. */
    memcpy(g_fake_game + CD_MCG_DESTR_ADD_A_RVA, kCdMcgDestrAddAPin, sizeof kCdMcgDestrAddAPin);
    memcpy(g_fake_game + CD_MCG_DESTR_ADD_B_RVA, kCdMcgDestrAddBPin, sizeof kCdMcgDestrAddBPin);
    memcpy(g_fake_game + CD_MCG_DESTRUCTIBLES_RVA, &destr_ptr, sizeof destr_ptr);

    /* 2. Populate EntityManager kind-1 callback for component 197 -> game_base + 0x5266A0. */
    uintptr_t add_b_addr = game_base + CD_MCG_DESTR_ADD_B_RVA;
    memcpy(g_fake_state + CD_MCG_COMP_KIND1_OFF + 197u * 8u, &add_b_addr, 8);
    memcpy(g_fake_state + CD_MCG_ENTITY_MAP_OFF, &map_ptr, 8);

    insert_entity_row(RES_PROP, g_prop_comps, 4);
    insert_entity_row(RES_ENEMY, g_enemy_comps, 3);
    insert_entity_row(RES_HOLE, g_hole_comps, 3);
    insert_entity_row(RES_RELAY, g_prop_comps, 4);

    CdMapCapacityGuard guard;
    CdMcgInit(&guard);
    CHECK(guard.first_comp_index == -1);

    /* 3. Verify pin proof rejects corrupted bytes and accepts exact build 25480438 bytes. */
    g_fake_game[CD_MCG_DESTR_ADD_B_RVA] ^= 0xFFu;
    CHECK(!CdMcgProveDestructiblePins(&guard, game_base, sizeof g_fake_game, mock_read));
    CHECK(guard.destr_pins_ok == 0);
    g_fake_game[CD_MCG_DESTR_ADD_B_RVA] ^= 0xFFu;
    CHECK(CdMcgProveDestructiblePins(&guard, game_base, sizeof g_fake_game, mock_read));
    CHECK(guard.destr_pins_ok == 1);

    /* 4. Verify StampIndexInsert pass-through vs saturated 16,383-slot fallback sink. */
    uint64_t cell_mask = 99ULL;
    LONG ovf_seq = -1L;
    g_stamp_full = 0;
    uint32_t* s_ok = CdMcgHandleStampInsert(&guard, mock_stamp_insert, (void*)0x1234, 1.0f, 2.0f, 3.0f, 4.0f, &cell_mask, &ovf_seq);
    CHECK(s_ok == &g_real_stamp_slot);
    CHECK(cell_mask == 0x000000030000000FULL);
    CHECK(ovf_seq == 0L);
    CHECK(guard.stamp_overflow_count == 0L);

    g_stamp_full = 1;
    for (unsigned i = 1; i <= 70u; ++i) {
        cell_mask = 0xCAFEBABEULL;
        uint32_t* sink = CdMcgHandleStampInsert(&guard, mock_stamp_insert, (void*)0x1234, 10.0f, 20.0f, 30.0f, 40.0f, &cell_mask, &ovf_seq);
        CHECK(sink != NULL);
        CHECK(sink != &g_real_stamp_slot);
        CHECK(cell_mask == 0ULL);
        CHECK((unsigned)ovf_seq == i);
        *sink = 0x1BA6u + i; /* Exact MOV [RAX], ECX write from game.dll+0xF3516C! */
        CHECK(*sink == 0x1BA6u + i);
    }
    CHECK(guard.stamp_overflow_count == 70L);

    /* 5. Verify Destructibles boundary behavior across 1015 -> 1016..1023 -> 1024 -> 1025. */
    uint32_t used = 0u;
    int reason = -1;

    /* At 1015: below preload cap, fast-path allows without resolving components yet. */
    set_destr_counts(1015u, 1015u, 1015u);
    CHECK(CdMcgShouldAllowSpawn(&guard, state_base, game_base, RES_PROP, 0, mock_read, &used, &reason) == 1);
    CHECK(used == 1015u && reason == CD_MCG_ALLOW);
    CHECK(guard.comp_mask_ready == 0);

    /* At 1016 during preload (post_landing == 0):
     * - Prop destructible is soft-refused to preserve 8-slot gameplay reserve.
     * - Non-destructible enemy is ALLOWED.
     * - Priority bug-hole spawner is ALLOWED. */
    set_destr_counts(1016u, 1016u, 1016u);
    CHECK(CdMcgShouldAllowSpawn(&guard, state_base, game_base, RES_PROP, 0, mock_read, &used, &reason) == 0);
    CHECK(used == 1016u && reason == CD_MCG_REFUSE_SOFT_RESERVE);
    CHECK(guard.comp_mask_ready == 1 && guard.first_comp_index == 197 && guard.matched_comp_count == 1u);
    CHECK(guard.destr_soft_refused == 1L);

    CHECK(CdMcgShouldAllowSpawn(&guard, state_base, game_base, RES_ENEMY, 0, mock_read, &used, &reason) == 1);
    CHECK(reason == CD_MCG_ALLOW);

    CHECK(CdMcgShouldAllowSpawn(&guard, state_base, game_base, RES_HOLE, 0, mock_read, &used, &reason) == 1);
    CHECK(reason == CD_MCG_ALLOW);

    /* At 1023 post-landing (post_landing == 1): FX-12 / Hellbomb / Sentry calldown is ALLOWED! */
    set_destr_counts(1023u, 1023u, 1023u);
    CHECK(CdMcgShouldAllowSpawn(&guard, state_base, game_base, RES_RELAY, 1, mock_read, &used, &reason) == 1);
    CHECK(used == 1023u && reason == CD_MCG_ALLOW);

    /* At 1024 (exact captured state before 0x5266B7 MOV [0],0 fault!):
     * - ALL destructible-component entities (prop, relay, hole) are hard-refused.
     * - Non-destructible enemy/avatar/projectile STILL spawns freely! */
    set_destr_counts(1024u, 1024u, 1024u);
    CHECK(CdMcgShouldAllowSpawn(&guard, state_base, game_base, RES_PROP, 0, mock_read, &used, &reason) == 0);
    CHECK(reason == CD_MCG_REFUSE_HARD_CAP);
    CHECK(CdMcgShouldAllowSpawn(&guard, state_base, game_base, RES_RELAY, 1, mock_read, &used, &reason) == 0);
    CHECK(reason == CD_MCG_REFUSE_HARD_CAP);
    CHECK(CdMcgShouldAllowSpawn(&guard, state_base, game_base, RES_HOLE, 1, mock_read, &used, &reason) == 0);
    CHECK(reason == CD_MCG_REFUSE_HARD_CAP);
    CHECK(CdMcgShouldAllowSpawn(&guard, state_base, game_base, RES_ENEMY, 1, mock_read, &used, &reason) == 1);
    CHECK(reason == CD_MCG_ALLOW);
    CHECK(guard.destr_hard_refused == 3L);

    /* Verify next_slot (+0x10) >= 1024 is also caught even if count (+0x0C) were 1023. */
    set_destr_counts(1024u, 1023u, 1024u);
    CHECK(CdMcgShouldAllowSpawn(&guard, state_base, game_base, RES_RELAY, 1, mock_read, &used, &reason) == 0);
    CHECK(used == 1024u && reason == CD_MCG_REFUSE_HARD_CAP);

    /* Verify mission reset clears per-mission counters while keeping resolved component mask. */
    CdMcgMissionReset(&guard);
    CHECK(guard.stamp_overflow_count == 0L);
    CHECK(guard.destr_soft_refused == 0L);
    CHECK(guard.destr_hard_refused == 0L);
    CHECK(guard.comp_mask_ready == 1);

    /* 6. Verify default difficulty env var helper respects explicit user overrides. */
    SetEnvironmentVariableW(L"HELLFORGE_D11_TOWN_BORDER", NULL);
    SetEnvironmentVariableW(L"HELLFORGE_D11_STREET_PROPS", L"1");
    CdMcgApplyDefaultDifficultyEnv(&guard);
    wchar_t vbuf[8] = {0};
    CHECK(GetEnvironmentVariableW(L"HELLFORGE_D11_TOWN_BORDER", vbuf, 8) == 1 && vbuf[0] == L'0');
    CHECK(guard.town_border_env_set == 1);
    CHECK(GetEnvironmentVariableW(L"HELLFORGE_D11_STREET_PROPS", vbuf, 8) == 1 && vbuf[0] == L'1');
    CHECK(guard.street_props_env_set == 0);

    printf("PASS %u map_capacity_guard checks\n", g_checks);
    return 0;
}

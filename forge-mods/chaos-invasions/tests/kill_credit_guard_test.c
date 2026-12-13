#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hellforge_mod.h"
#include "hellforge_components.h"
#include "../src/kill_credit_guard.h"

static unsigned checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

static HfApi g_api;
static struct { const HfApi* api; } g_mod_obj = { &g_api };
#define MOD ((HfMod*)&g_mod_obj)

#define MAX_ENT 32
static uint32_t g_eids[MAX_ENT];
static uint64_t g_resources[MAX_ENT];
static uint32_t g_wielders[MAX_ENT];
static uint8_t  g_has_wieldable[MAX_ENT];
static uint32_t g_masks[MAX_ENT];
static uint64_t g_tags[MAX_ENT];
static int g_ent_count = 0;

static HfHealthManager g_hm;
static uintptr_t g_hm_descs[MAX_ENT];
static uint8_t g_hm_desc_bytes[MAX_ENT][24];
static uint32_t g_hm_buckets[64][2];

static HfWieldableManager g_wm;
static uint32_t g_wm_buckets[64][2];

static HfFactionManager g_fm;
static uint32_t g_fm_buckets[64][2];

static HfTagManager g_tm;
static uint32_t g_tm_buckets[64][2];

static uint8_t g_pm[0x500];
static uint8_t g_player_slot_obj[32];
static uintptr_t g_cells[8];

static uint32_t g_state = HF_STATE_MISSION;
static uint32_t g_role = HF_SESSION_SOLO;
static uint32_t g_player_avatar = 0x00400010u;
static uint32_t g_player_ent = 0x00400011u;

static void put(void* p, size_t off, const void* src, size_t n) { memcpy((uint8_t*)p + off, src, n); }

static int mock_read(uintptr_t at, void* out, size_t n)
{
    if (at < 0x10000u) return 1;
    memcpy(out, (const void*)at, n);
    return 0;
}

static uint32_t mock_state(HfMod* m) { (void)m; return g_state; }
static void mock_session(HfMod* m, HfSession* s) { (void)m; s->role = g_role; }
static uint32_t mock_net_to_ent(HfMod* m, uint32_t net)
{
    (void)m;
    if (net == 42u) return g_player_avatar;
    return 0xFFFFFFFFu;
}

static uintptr_t mock_global(HfMod* m, const char* name)
{
    (void)m;
    if (!strcmp(name, "PlayerManager")) return (uintptr_t)&g_cells[0];
    if (!strcmp(name, "HealthManager")) return (uintptr_t)&g_cells[1];
    if (!strcmp(name, "WieldableManager")) return (uintptr_t)&g_cells[2];
    if (!strcmp(name, "FactionManager")) return (uintptr_t)&g_cells[3];
    if (!strcmp(name, "TagManager")) return (uintptr_t)&g_cells[4];
    return 0;
}

static int mock_is_enemy(uint64_t r)
{
    return r == 0x137988CEA16458F7ULL || r == 0x29F970914108302DULL;
}

static void rebuild_tables(void)
{
    memset(g_hm_buckets, 0, sizeof g_hm_buckets);
    memset(g_wm_buckets, 0, sizeof g_wm_buckets);
    memset(g_fm_buckets, 0, sizeof g_fm_buckets);
    memset(g_tm_buckets, 0, sizeof g_tm_buckets);

    for (int i = 0; i < g_ent_count; ++i) {
        uint32_t eid = g_eids[i];
        put(g_hm_desc_bytes[i], 0, &g_resources[i], 8);
        put(g_hm_desc_bytes[i], 8, &eid, 4);
        g_hm_desc_bytes[i][20] = 1;
        g_hm_descs[i] = (uintptr_t)g_hm_desc_bytes[i];

        for (unsigned n = 0; n < 64u; ++n) {
            unsigned s = (eid + n) % 64u;
            if (!g_hm_buckets[s][0]) { g_hm_buckets[s][0] = eid; g_hm_buckets[s][1] = (uint32_t)i; break; }
        }
        if (g_has_wieldable[i]) {
            for (unsigned n = 0; n < 64u; ++n) {
                unsigned s = (eid + n) % 64u;
                if (!g_wm_buckets[s][0]) { g_wm_buckets[s][0] = eid; g_wm_buckets[s][1] = (uint32_t)i; break; }
            }
        }
        for (unsigned n = 0; n < 64u; ++n) {
            unsigned s = (eid + n) % 64u;
            if (!g_fm_buckets[s][0]) { g_fm_buckets[s][0] = eid; g_fm_buckets[s][1] = (uint32_t)i; break; }
        }
        for (unsigned n = 0; n < 64u; ++n) {
            unsigned s = (eid + n) % 64u;
            if (!g_tm_buckets[s][0]) { g_tm_buckets[s][0] = eid; g_tm_buckets[s][1] = (uint32_t)i; break; }
        }
    }

    uint32_t cap = 64u, empty = 0u, mult = 1u;
    uintptr_t hb = (uintptr_t)g_hm_buckets, wb = (uintptr_t)g_wm_buckets, fb = (uintptr_t)g_fm_buckets, tb = (uintptr_t)g_tm_buckets;

    memset(&g_hm, 0, sizeof g_hm);
    g_hm.count = (uint32_t)g_ent_count;
    g_hm.descriptors = g_hm_descs;
    put(&g_hm, 0x1030, &hb, 8); put(&g_hm, 0x1038, &cap, 4); put(&g_hm, 0x103C, &empty, 4); put(&g_hm, 0x1040, &mult, 4);

    memset(&g_wm, 0, sizeof g_wm);
    g_wm.wielders = g_wielders;
    put(&g_wm, 0x18, &wb, 8); put(&g_wm, 0x20, &cap, 4); put(&g_wm, 0x24, &empty, 4); put(&g_wm, 0x28, &mult, 4);

    memset(&g_fm, 0, sizeof g_fm);
    g_fm.masks = g_masks;
    put(&g_fm, 0x12050, &fb, 8); put(&g_fm, 0x12058, &cap, 4); put(&g_fm, 0x1205C, &empty, 4); put(&g_fm, 0x12060, &mult, 4);

    memset(&g_tm, 0, sizeof g_tm);
    g_tm.tags = g_tags;
    put(&g_tm, 0x18, &tb, 8); put(&g_tm, 0x20, &cap, 4); put(&g_tm, 0x24, &empty, 4); put(&g_tm, 0x28, &mult, 4);
}

static int add_ent(uint32_t eid, uint64_t res, int wieldable, uint32_t wielder, uint32_t mask, uint64_t tag)
{
    int idx = g_ent_count++;
    g_eids[idx] = eid;
    g_resources[idx] = res;
    g_has_wieldable[idx] = (uint8_t)wieldable;
    g_wielders[idx] = wielder;
    g_masks[idx] = mask;
    g_tags[idx] = tag;
    return idx;
}

int main(void)
{
    memset(&g_api, 0, sizeof g_api);
    g_api.version = 20;
    g_api.size = sizeof g_api;
    g_api.read = mock_read;
    g_api.game_state = mock_state;
    g_api.session = mock_session;
    g_api.entity_of_network = mock_net_to_ent;
    g_api.global = mock_global;

    memset(g_pm, 0, sizeof g_pm);
    uint32_t one = 1u, net = 42u, life = 3u;
    uintptr_t slot_ptr = (uintptr_t)g_player_slot_obj;
    put(g_player_slot_obj, 8, &g_player_ent, 4);
    put(g_pm, offsetof(HfPlayerManager, count), &one, 4);
    put(g_pm, 0xE8, &slot_ptr, 8);
    put(g_pm, 0x2E0, &life, 4);
    put(g_pm, 0x3A8, &net, 4);

    g_cells[0] = (uintptr_t)g_pm;
    g_cells[1] = (uintptr_t)&g_hm;
    g_cells[2] = (uintptr_t)&g_wm;
    g_cells[3] = (uintptr_t)&g_fm;
    g_cells[4] = (uintptr_t)&g_tm;

    const uint64_t peer = 0x0110000104043926ULL;
    const uint32_t seaf_a = 1080u;
    const uint32_t seaf_b = 1096u;
    const uint32_t seaf_gun = 2080u;
    const uint32_t player_gun = 3010u;
    const uint32_t sentry = 4010u;
    const uint32_t auto_atte = 5010u;
    const uint32_t player_atte = 5020u;
    const uint32_t enemy_bot = 1224u;
    const uint32_t enemy_hulk = 1371u;
    const uint32_t alias_bug = 6010u;

    add_ent(g_player_avatar, 0x4D1C334D294DFA97ULL, 0, 0, 1u, 0);
    add_ent(seaf_a, 0x75F7E96AF7DCD303ULL, 0, 0, 1u, 0);
    add_ent(seaf_b, 0x6B22AE8E5F669D4FULL, 0, 0, 1u, 0);
    int seaf_gun_idx = add_ent(seaf_gun, 0xABCDEF0011223344ULL, 1, seaf_a, 1u, 0);
    int player_gun_idx = add_ent(player_gun, 0x1122334455667788ULL, 1, g_player_avatar, 1u, 0);
    add_ent(sentry, 0x9988776655443322ULL, 0, 0, 1u, 0);
    add_ent(auto_atte, 0xC2D449ECF7FACAB1ULL, 0, 0, 0u, 0);
    add_ent(player_atte, 0xC2D449ECF7FACAB1ULL, 0, 0, 1u, 0);
    add_ent(enemy_bot, 0x29F970914108302DULL, 0, 0, 2u, 0);
    add_ent(enemy_hulk, 0x137988CEA16458F7ULL, 0, 0, 2u, 0);
    add_ent(alias_bug, 0xCAFEBABE12345678ULL, 0, 0, 4u, HF_TAG_NO_KILL_CREDIT);
    rebuild_tables();

    CdKillCreditGuard g;
    CdKcReset(&g);
    for (int i = 0; i < g_ent_count; ++i) {
        CdKcOnSpawn(&g, &g_api, MOD, g_eids[i], g_resources[i], mock_is_enemy);
    }

    /* 1. Exact C3 Award #1: SEAF 1080 Fire DoT on enemy 1224 -> stripped! */
    CHECK(CdKcShouldStripDamage(&g, &g_api, MOD, enemy_bot, 2u, 1u, seaf_a, seaf_a, peer, auto_atte, 10.0, mock_is_enemy) == 1);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_bot, seaf_a, 2u, 1u, peer, auto_atte, 10.1, mock_is_enemy) == 1);

    /* 2. Exact C3 Traitor Bug (Events 3..8 & 15): Autonomous napalm from SEAF 1080 killing friendly SEAF 1096 -> stripped! */
    CHECK(CdKcShouldStripDamage(&g, &g_api, MOD, seaf_b, 2u, 1u, seaf_a, seaf_a, peer, auto_atte, 12.0, mock_is_enemy) == 1);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, seaf_b, seaf_a, 2u, 1u, peer, auto_atte, 12.2, mock_is_enemy) == 1);

    /* 3. SEAF child weapon while SEAF alive AND after SEAF dies (wielder -> 0) -> stripped! */
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_bot, seaf_gun, 0u, 0u, peer, auto_atte, 15.0, mock_is_enemy) == 1);
    g_wielders[seaf_gun_idx] = 0u;
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_bot, seaf_gun, 0u, 0u, peer, auto_atte, 16.0, mock_is_enemy) == 1);

    /* 4. Player scavenges that dropped SEAF weapon -> preserved, even if later holstered/dropped! */
    g_wielders[seaf_gun_idx] = g_player_avatar;
    CHECK(CdKcShouldStripDamage(&g, &g_api, MOD, enemy_bot, 0u, 0u, seaf_gun, g_player_avatar, peer, auto_atte, 18.0, mock_is_enemy) == 0);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_bot, seaf_gun, 0u, 0u, peer, auto_atte, 18.1, mock_is_enemy) == 0);
    g_wielders[seaf_gun_idx] = 0u;
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_bot, seaf_gun, 0u, 0u, peer, auto_atte, 18.5, mock_is_enemy) == 0);

    /* 5. Enemy crossfire & NO_KILL_CREDIT alias kills -> stripped! */
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_bot, alias_bug, 0u, 0u, peer, auto_atte, 20.0, mock_is_enemy) == 1);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, seaf_b, enemy_hulk, 0u, 0u, peer, auto_atte, 20.5, mock_is_enemy) == 1);

    /* 6. Unoccupied autonomous AT-TE -> stripped; player-boarded AT-TE or player-called AT-TE -> preserved! */
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_hulk, auto_atte, 0u, 0u, peer, auto_atte, 22.0, mock_is_enemy) == 1);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_hulk, auto_atte, 0u, 0u, peer, 0u, 22.5, mock_is_enemy) == 0);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_hulk, player_atte, 0u, 0u, peer, auto_atte, 23.0, mock_is_enemy) == 0);

    /* 7. Exact C3 Award #2: Hulk Bruiser bleed-out (dealer=0/UINT32_MAX, kind=2, element=4) WITHOUT player damage -> stripped! */
    CHECK(CdKcShouldStripDamage(&g, &g_api, MOD, enemy_hulk, 2u, 4u, 0u, 0u, peer, auto_atte, 30.0, mock_is_enemy) == 1);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_hulk, UINT32_MAX, 2u, 4u, peer, auto_atte, 31.0, mock_is_enemy) == 1);

    /* 8. Player shoots Hulk Bruiser -> subsequent bleed-out (dealer=UINT32_MAX, kind=2, element=4) within 60s -> preserved! */
    CHECK(CdKcShouldStripDamage(&g, &g_api, MOD, enemy_hulk, 0u, 0u, player_gun, g_player_avatar, peer, auto_atte, 40.0, mock_is_enemy) == 0);
    CHECK(CdKcShouldStripDamage(&g, &g_api, MOD, enemy_hulk, 2u, 4u, 0u, 0u, peer, auto_atte, 45.0, mock_is_enemy) == 0);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_hulk, UINT32_MAX, 2u, 4u, peer, auto_atte, 50.0, mock_is_enemy) == 0);
    /* After > 60s without player hits, stale bleed-out no longer attributes to player */
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_hulk, UINT32_MAX, 2u, 4u, peer, auto_atte, 110.0, mock_is_enemy) == 1);

    /* 9. Empty-ground player incendiary grenade (CdKcObserveExplosion) vs autonomous SEAF explosion */
    CdKcObserveExplosion(&g, &g_api, MOD, seaf_a, seaf_a, peer, auto_atte, 120.0, mock_is_enemy);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, alias_bug, UINT32_MAX, 2u, 1u, peer, auto_atte, 122.0, mock_is_enemy) == 1);
    CdKcObserveExplosion(&g, &g_api, MOD, sentry, g_player_avatar, peer, auto_atte, 125.0, mock_is_enemy);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, alias_bug, UINT32_MAX, 2u, 1u, peer, auto_atte, 130.0, mock_is_enemy) == 0);

    /* 10. Player sentry, player primary, player melee, player victim death, and non-authority roles */
    (void)player_gun_idx;
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, alias_bug, sentry, 0u, 0u, peer, auto_atte, 135.0, mock_is_enemy) == 0);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, alias_bug, g_player_avatar, 6u, 0u, peer, auto_atte, 136.0, mock_is_enemy) == 0);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, g_player_avatar, seaf_a, 2u, 1u, peer, auto_atte, 137.0, mock_is_enemy) == 0);
    g_role = HF_SESSION_JOINER;
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_bot, seaf_a, 2u, 1u, peer, auto_atte, 138.0, mock_is_enemy) == 0);

    /* 11. A sentry hit supports later actorless status damage, but those ticks
     * cannot renew their own evidence. The 60 s boundary is inclusive. */
    g_role = HF_SESSION_HOST;
    CdKcReset(&g);
    CHECK(CdKcShouldStripDamage(&g, &g_api, MOD, enemy_bot, 0u, 0u, sentry, g_player_avatar, peer, auto_atte, 140.0, mock_is_enemy) == 0);
    CHECK(CdKcShouldStripDamage(&g, &g_api, MOD, enemy_bot, 2u, 4u, 0u, UINT32_MAX, peer, auto_atte, 170.0, mock_is_enemy) == 0);
    CHECK(CdKcShouldStripDamage(&g, &g_api, MOD, enemy_bot, 2u, 4u, 0x7FFFu, 0u, peer, auto_atte, 200.0, mock_is_enemy) == 0);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_bot, UINT32_MAX, 2u, 4u, peer, auto_atte, 200.0, mock_is_enemy) == 0);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_bot, UINT32_MAX, 2u, 4u, peer, auto_atte, 200.125, mock_is_enemy) == 1);
    CHECK(CdKcShouldStripDamage(&g, &g_api, MOD, enemy_bot, 2u, 4u, 0u, 0u, peer, auto_atte, 201.0, mock_is_enemy) == 1);
    CHECK(CdKcShouldStripDamage(&g, &g_api, MOD, enemy_bot, 0u, 0u, sentry, 0u, peer, auto_atte, 202.0, mock_is_enemy) == 0);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_bot, UINT32_MAX, 2u, 4u, peer, auto_atte, 250.0, mock_is_enemy) == 0);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_bot, seaf_a, 2u, 4u, peer, auto_atte, 251.0, mock_is_enemy) == 1);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_bot, sentry, 0u, 0u, peer, auto_atte, 300.0, mock_is_enemy) == 0);

    /* 12. A matching hazard within 25 s still establishes per-target credit.
     * Ticks after that window alone cannot extend it or credit a different target. */
    CdKcObserveExplosion(&g, &g_api, MOD, sentry, g_player_avatar, peer, auto_atte, 301.0, mock_is_enemy);
    CHECK(CdKcShouldStripDamage(&g, &g_api, MOD, enemy_hulk, 2u, 1u, 0u, 0u, peer, auto_atte, 326.0, mock_is_enemy) == 0);
    CHECK(CdKcShouldStripDamage(&g, &g_api, MOD, enemy_bot, 2u, 1u, 0u, 0u, peer, auto_atte, 326.125, mock_is_enemy) == 1);
    CHECK(CdKcShouldStripDamage(&g, &g_api, MOD, enemy_hulk, 2u, 1u, 0u, 0u, peer, auto_atte, 360.0, mock_is_enemy) == 0);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_hulk, 0u, 2u, 1u, peer, auto_atte, 386.0, mock_is_enemy) == 0);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, enemy_hulk, 0u, 2u, 1u, peer, auto_atte, 386.125, mock_is_enemy) == 1);

    /* 13. A different resource reusing a known ID must not inherit credit.
     * Duplicate and incomplete spawn notifications are not proof of reuse. */
    CdKcReset(&g);
    int target_slot = add_ent(7001u, 0x29F970914108302DULL, 0, 0, 2u, 0);
    int source_slot = add_ent(7002u, 0x75F7E96AF7DCD303ULL, 0, 0, 1u, 0);
    rebuild_tables();
    CdKcOnSpawn(&g, &g_api, MOD, 7001u, g_resources[target_slot], mock_is_enemy);
    CdKcOnSpawn(&g, &g_api, MOD, 7002u, g_resources[source_slot], mock_is_enemy);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, 7001u, 7002u, 0u, 0u, peer, auto_atte, 400.0, mock_is_enemy) == 1);
    CHECK(CdKcShouldStripDamage(&g, &g_api, MOD, 7001u, 0u, 0u, sentry, g_player_avatar, peer, auto_atte, 400.0, mock_is_enemy) == 0);
    CdKcRecordPlayerHit(&g, enemy_bot, 400.0);
    CdKcOnSpawn(&g, &g_api, MOD, 7001u, g_resources[target_slot], mock_is_enemy);
    CdKcOnSpawn(&g, &g_api, MOD, 7001u, 0ULL, mock_is_enemy);
    CHECK(CdKcTargetPlayerDamaged(&g, 7001u, 401.0));
    g_resources[target_slot] = 0x137988CEA16458F7ULL;
    g_resources[source_slot] = 0x9988776655443322ULL;
    rebuild_tables();
    CdKcOnSpawn(&g, &g_api, MOD, 7001u, g_resources[target_slot], mock_is_enemy);
    CdKcOnSpawn(&g, &g_api, MOD, 7002u, g_resources[source_slot], mock_is_enemy);
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, 7001u, 0u, 2u, 4u, peer, auto_atte, 402.0, mock_is_enemy) == 1);
    CHECK(CdKcTargetPlayerDamaged(&g, enemy_bot, 402.0));
    CHECK(CdKcShouldStripKill(&g, &g_api, MOD, 7001u, 7002u, 0u, 0u, peer, auto_atte, 402.0, mock_is_enemy) == 0);
    CHECK(CdKcResolveResource(&g, &g_api, MOD, 7002u) == g_resources[source_slot]);
    CHECK(CdKcResolveResource(&g, &g_api, MOD, 7001u) == g_resources[target_slot]);
    g_wielders[player_gun_idx] = g_player_avatar;
    CdKcOnSpawn(&g, &g_api, MOD, player_gun, g_resources[player_gun_idx], mock_is_enemy);
    CHECK(CdKcClassifyEntity(&g, &g_api, MOD, player_gun, auto_atte, mock_is_enemy) == 1);
    g_wielders[player_gun_idx] = 0u;
    CdKcOnSpawn(&g, &g_api, MOD, player_gun, g_resources[player_gun_idx], mock_is_enemy);
    CHECK(CdKcClassifyEntity(&g, &g_api, MOD, player_gun, auto_atte, mock_is_enemy) == 1);
    g_resources[player_gun_idx] = 0x9988776655443322ULL;
    rebuild_tables();
    CdKcOnSpawn(&g, &g_api, MOD, player_gun, g_resources[player_gun_idx], mock_is_enemy);
    CHECK(CdKcClassifyEntity(&g, &g_api, MOD, player_gun, auto_atte, mock_is_enemy) == 0);

    printf("KILL_CREDIT_GUARD_PASS %u checks; SEAF/Traitor/DoT/ATTE/Player-retention verified\n", checks);
    return 0;
}

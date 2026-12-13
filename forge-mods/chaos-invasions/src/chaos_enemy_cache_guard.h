/* Build 25480438 64-entry enemy resource hash cache guard (game.dll+0x901640..0x9017EB).
 *
 * Root cause (disassembly-verified from 2/2 host crashes):
 *   [game.dll+0x33264D0] holds a fixed 64-entry (0x40) table of 0x5410-byte structs keyed
 *   by 64-bit entity resource hash at [entry + 0]. When all 64 slots are full, the empty-slot
 *   scan (0x901779..0x901795) exits with R12 = 0 and immediately dereferences [R12 + 0x5408]
 *   at 0x9017EB -> instant 0xC0000005 crash.
 *
 *   Two triggers:
 *     1. Co-op -> solo mid-mission peer disconnect flipped D12OwnedScope / OwnedAliasLane ON
 *        mid-mission on a table already holding ~46 native enemy hashes, adding 18-20 duplicate
 *        clonedivers/chaos/v34/owned_* hashes -> slot 65/64 -> crash.
 *     2. Even in pure Solo D12, 3 factions of native hashes + up to 36 owned_* alias hashes
 *        can exceed 64 total distinct hashes.
 *
 * Guard contract:
 *   - Already-cached hashes cost 0 new slots and are always allowed.
 *   - New uncached owned_* aliases are blocked once effective_used >= 44 (reserving 20 slots for
 *     unseen native enemies/bosses/objectives) and fall back cleanly to native base rows.
 *   - New uncached Chaos native spawns are blocked once effective_used >= 56 (reserving 8 full
 *     slots for vanilla Director/boss/objective bursts).
 *   - An in-flight uncached hash tracker (32 slots, 2.5s TTL) eliminates delayed-spawn TOCTOU
 *     overshoot across same-frame and multi-frame spawn bursts. */
#ifndef CHAOS_ENEMY_CACHE_GUARD_H
#define CHAOS_ENEMY_CACHE_GUARD_H

#include <math.h>
#include <stdint.h>
#include <string.h>

#define CHAOS_ENEMY_CACHE64_RVA             0x33264D0u
#define CHAOS_ENEMY_CACHE64_LOAD_RVA        0x090164Eu
#define CHAOS_ENEMY_CACHE64_CAP_RVA         0x0901739u
#define CHAOS_ENEMY_CACHE64_CAP             64u
#define CHAOS_ENEMY_CACHE64_STRIDE          0x5410u
#define CHAOS_ENEMY_CACHE64_ALIAS_SOFT_CAP  44u
#define CHAOS_ENEMY_CACHE64_NATIVE_SOFT_CAP 56u
#define CHAOS_ENEMY_CACHE64_INFLIGHT_CAP    32u
#define CHAOS_ENEMY_CACHE64_INFLIGHT_TTL_S  2.5

static const uint8_t kEnemyCache64LoadPin[10] = {
    0x48, 0x8B, 0x35, 0x7B, 0x4E, 0xA2, 0x02, 0x4C, 0x8B, 0xEA
};
static const uint8_t kEnemyCache64CapPin[10] = {
    0x48, 0x81, 0xC2, 0x10, 0x54, 0x00, 0x00, 0x83, 0xF9, 0x40
};

typedef struct ChaosEnemyCache64Inflight {
    uint64_t hash;
    double expires_age;
} ChaosEnemyCache64Inflight;

typedef struct ChaosEnemyCacheGuardState {
    int pins_checked;
    int pins_ok;
    int pin_warned;
    uint32_t peak_occupied;
    uint32_t alias_fallbacks;
    uint32_t owned_refusals;
    uint32_t native_skips;
    double last_fallback_log_age;
    double last_skip_log_age;
    ChaosEnemyCache64Inflight inflight[CHAOS_ENEMY_CACHE64_INFLIGHT_CAP];
} ChaosEnemyCacheGuardState;

static ChaosEnemyCacheGuardState g_enemy_cache64;

#ifdef CHAOS_UNIT_TEST
static const uint64_t* g_test_enemy_cache64 = NULL;
static int g_test_enemy_cache64_pin_fail = 0;
#endif

static void ChaosEnemyCache64ClearInflight(void)
{
    memset(g_enemy_cache64.inflight, 0, sizeof g_enemy_cache64.inflight);
}

static inline double ChaosEnemyCache64NowAge(void)
{
    return isfinite(clock_state.age) ? clock_state.age : 0.0;
}

static int ChaosEnemyCache64PinsVerified(uintptr_t gbase)
{
#ifdef CHAOS_UNIT_TEST
    (void)gbase;
    return !g_test_enemy_cache64_pin_fail;
#else
    if (!g_enemy_cache64.pins_checked && gbase) {
        g_enemy_cache64.pins_checked = 1;
        g_enemy_cache64.pins_ok =
            ChaosCarbonPin(gbase, CHAOS_ENEMY_CACHE64_LOAD_RVA, kEnemyCache64LoadPin, sizeof kEnemyCache64LoadPin) &&
            ChaosCarbonPin(gbase, CHAOS_ENEMY_CACHE64_CAP_RVA, kEnemyCache64CapPin, sizeof kEnemyCache64CapPin);
        if (!g_enemy_cache64.pins_ok && !g_enemy_cache64.pin_warned && hf && hf->log && self) {
            g_enemy_cache64.pin_warned = 1;
            hf->log(self, "CHAOS_ENEMY_CACHE64_GUARD: pins_ok=0 action=block_new_aliases_fail_closed");
        }
    }
    return g_enemy_cache64.pins_ok;
#endif
}

static int ChaosEnemyCache64ReadTable(uintptr_t gbase, uint64_t out_hashes[CHAOS_ENEMY_CACHE64_CAP],
                                      uint32_t* out_occupied)
{
    uint32_t occupied = 0u;
#ifdef CHAOS_UNIT_TEST
    (void)gbase;
    if (!g_test_enemy_cache64) return 0;
    for (uint32_t i = 0u; i < CHAOS_ENEMY_CACHE64_CAP; ++i) {
        uint64_t h = g_test_enemy_cache64[i];
        out_hashes[i] = h;
        if (h != 0ULL) ++occupied;
    }
#else
    if (!gbase || !ChaosEnemyCache64PinsVerified(gbase)) return 0;
    uintptr_t table = 0u;
    if (!ReadPtr(gbase + CHAOS_ENEMY_CACHE64_RVA, &table)) return 0;
    for (uint32_t i = 0u; i < CHAOS_ENEMY_CACHE64_CAP; ++i) {
        uint64_t h = 0ULL;
        if (!ReadMem(table + (uintptr_t)i * CHAOS_ENEMY_CACHE64_STRIDE, &h, sizeof h)) return 0;
        out_hashes[i] = h;
        if (h != 0ULL) ++occupied;
    }
#endif
    if (occupied > g_enemy_cache64.peak_occupied) g_enemy_cache64.peak_occupied = occupied;
    if (out_occupied) *out_occupied = occupied;
    return 1;
}

static int ChaosEnemyCache64TableContains(const uint64_t hashes[CHAOS_ENEMY_CACHE64_CAP], uint64_t resource_hash)
{
    if (!resource_hash) return 0;
    for (uint32_t i = 0u; i < CHAOS_ENEMY_CACHE64_CAP; ++i) {
        if (hashes[i] == resource_hash) return 1;
    }
    return 0;
}

static void ChaosEnemyCache64PruneInflight(const uint64_t hashes[CHAOS_ENEMY_CACHE64_CAP], double now_age)
{
    for (uint32_t j = 0u; j < CHAOS_ENEMY_CACHE64_INFLIGHT_CAP; ++j) {
        uint64_t ih = g_enemy_cache64.inflight[j].hash;
        if (ih == 0ULL) continue;
        double exp = g_enemy_cache64.inflight[j].expires_age;
        if (!isfinite(exp) || now_age >= exp ||
            (exp - now_age) > (CHAOS_ENEMY_CACHE64_INFLIGHT_TTL_S + 1.0) ||
            (hashes && ChaosEnemyCache64TableContains(hashes, ih))) {
            g_enemy_cache64.inflight[j].hash = 0ULL;
            g_enemy_cache64.inflight[j].expires_age = 0.0;
        }
    }
}

static void ChaosEnemyCache64RecordInflight(uint64_t resource_hash, double now_age)
{
    if (!resource_hash) return;
    double exp = now_age + CHAOS_ENEMY_CACHE64_INFLIGHT_TTL_S;
    int free_idx = -1;
    int oldest_idx = 0;
    double oldest_exp = g_enemy_cache64.inflight[0].expires_age;
    for (uint32_t j = 0u; j < CHAOS_ENEMY_CACHE64_INFLIGHT_CAP; ++j) {
        if (g_enemy_cache64.inflight[j].hash == resource_hash) {
            g_enemy_cache64.inflight[j].expires_age = exp;
            return;
        }
        if (g_enemy_cache64.inflight[j].hash == 0ULL) {
            if (free_idx < 0) free_idx = (int)j;
        } else if (g_enemy_cache64.inflight[j].expires_age < oldest_exp) {
            oldest_exp = g_enemy_cache64.inflight[j].expires_age;
            oldest_idx = (int)j;
        }
    }
    int slot = (free_idx >= 0) ? free_idx : oldest_idx;
    g_enemy_cache64.inflight[slot].hash = resource_hash;
    g_enemy_cache64.inflight[slot].expires_age = exp;
}

/* Inspects the 64-entry [game.dll+0x33264D0] table. Returns 1 if inspected, 0 if unavailable. */
static inline int ChaosEnemyCache64Inspect(uintptr_t gbase, uint64_t resource_hash,
                                           uint32_t* out_occupied, int* out_cached)
{
    uint64_t table_hashes[CHAOS_ENEMY_CACHE64_CAP];
    uint32_t occupied = 0u;
    if (!ChaosEnemyCache64ReadTable(gbase, table_hashes, &occupied)) return 0;
    int cached = ChaosEnemyCache64TableContains(table_hashes, resource_hash);
    if (out_occupied) *out_occupied = occupied;
    if (out_cached) *out_cached = cached;
    return 1;
}

static int ChaosEnemyCache64Eval(uintptr_t gbase, uint64_t resource_hash, int is_alias,
                                 int record_inflight, uint32_t* out_occupied,
                                 int* out_cached_or_inflight)
{
    if (out_occupied) *out_occupied = 0u;
    if (out_cached_or_inflight) *out_cached_or_inflight = 0;
    if (!resource_hash) return 0;
    if (!ChaosEnemyCache64PinsVerified(gbase)) {
        /* Fail closed for duplicate owned_* aliases if pins fail on an unrecognized binary. */
        return is_alias ? 0 : 1;
    }
    uint64_t table_hashes[CHAOS_ENEMY_CACHE64_CAP];
    uint32_t occupied = 0u;
    if (!ChaosEnemyCache64ReadTable(gbase, table_hashes, &occupied)) {
        return 1;
    }
    double now_age = ChaosEnemyCache64NowAge();
    ChaosEnemyCache64PruneInflight(table_hashes, now_age);

    if (ChaosEnemyCache64TableContains(table_hashes, resource_hash)) {
        if (out_occupied) *out_occupied = occupied;
        if (out_cached_or_inflight) *out_cached_or_inflight = 1;
        return 1;
    }

    uint32_t inflight_other = 0u;
    int candidate_inflight = 0;
    for (uint32_t j = 0u; j < CHAOS_ENEMY_CACHE64_INFLIGHT_CAP; ++j) {
        uint64_t ih = g_enemy_cache64.inflight[j].hash;
        if (ih == 0ULL) continue;
        if (ih == resource_hash) {
            candidate_inflight = 1;
        } else {
            ++inflight_other;
        }
    }

    uint32_t effective_used = occupied + inflight_other;
    if (effective_used > g_enemy_cache64.peak_occupied) {
        g_enemy_cache64.peak_occupied = effective_used;
    }
    if (out_occupied) *out_occupied = effective_used;
    if (out_cached_or_inflight) *out_cached_or_inflight = candidate_inflight;

    uint32_t limit = is_alias ? CHAOS_ENEMY_CACHE64_ALIAS_SOFT_CAP : CHAOS_ENEMY_CACHE64_NATIVE_SOFT_CAP;
    int allowed = candidate_inflight ? 1 : (effective_used < limit);
    if (allowed && record_inflight) {
        ChaosEnemyCache64RecordInflight(resource_hash, now_age);
    }
    return allowed;
}

static int ChaosEnemyCache64IsCached(uintptr_t gbase, uint64_t resource_hash)
{
    if (!resource_hash || !ChaosEnemyCache64PinsVerified(gbase)) return 0;
    uint64_t table_hashes[CHAOS_ENEMY_CACHE64_CAP];
    uint32_t occupied = 0u;
    if (!ChaosEnemyCache64ReadTable(gbase, table_hashes, &occupied)) return 0;
    double now_age = ChaosEnemyCache64NowAge();
    ChaosEnemyCache64PruneInflight(table_hashes, now_age);
    if (ChaosEnemyCache64TableContains(table_hashes, resource_hash)) return 1;
    for (uint32_t j = 0u; j < CHAOS_ENEMY_CACHE64_INFLIGHT_CAP; ++j) {
        if (g_enemy_cache64.inflight[j].hash == resource_hash) return 1;
    }
    return 0;
}

static int ChaosEnemyCache64Allows(uintptr_t gbase, uint64_t resource_hash, int is_alias, uint32_t* out_occupied)
{
    return ChaosEnemyCache64Eval(gbase, resource_hash, is_alias, 1, out_occupied, NULL);
}

static void ChaosLogAndResetEnemyCache64Summary(void)
{
    if ((g_enemy_cache64.alias_fallbacks || g_enemy_cache64.native_skips ||
         g_enemy_cache64.peak_occupied >= CHAOS_ENEMY_CACHE64_ALIAS_SOFT_CAP) && hf && hf->log && self) {
        hf->log(self, "CHAOS_ENEMY_CACHE64_SUMMARY: peak=%u/64 alias_fallbacks=%u native_skips=%u",
                g_enemy_cache64.peak_occupied, g_enemy_cache64.alias_fallbacks, g_enemy_cache64.native_skips);
    }
    if (g_enemy_cache64.owned_refusals && hf && hf->log && self)
        hf->log(self, "CHAOS_OWNED_CACHE_REFUSAL: count=%u reason=END_CACHE constructor_sent=0",
                g_enemy_cache64.owned_refusals);
    g_enemy_cache64.owned_refusals = 0u;
    g_enemy_cache64.peak_occupied = 0u;
    g_enemy_cache64.alias_fallbacks = 0u;
    g_enemy_cache64.native_skips = 0u;
    g_enemy_cache64.last_fallback_log_age = -100.0;
    g_enemy_cache64.last_skip_log_age = -100.0;
    ChaosEnemyCache64ClearInflight();
}
#endif

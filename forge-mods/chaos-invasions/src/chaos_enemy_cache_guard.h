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
 *   - New uncached owned_* aliases are blocked once occupied >= 48 (reserving 16 slots for
 *     unseen native enemies/bosses/objectives) and fall back cleanly to native base rows.
 *   - New uncached Chaos native spawns are blocked once occupied >= 60 (reserving 4 emergency
 *     engine slots). */
#ifndef CHAOS_ENEMY_CACHE_GUARD_H
#define CHAOS_ENEMY_CACHE_GUARD_H

#include <stdint.h>
#include <string.h>

#define CHAOS_ENEMY_CACHE64_RVA             0x33264D0u
#define CHAOS_ENEMY_CACHE64_LOAD_RVA        0x090164Eu
#define CHAOS_ENEMY_CACHE64_CAP_RVA         0x0901739u
#define CHAOS_ENEMY_CACHE64_CAP             64u
#define CHAOS_ENEMY_CACHE64_STRIDE          0x5410u
#define CHAOS_ENEMY_CACHE64_ALIAS_SOFT_CAP  48u
#define CHAOS_ENEMY_CACHE64_NATIVE_SOFT_CAP 60u

static const uint8_t kEnemyCache64LoadPin[10] = {
    0x48, 0x8B, 0x35, 0x7B, 0x4E, 0xA2, 0x02, 0x4C, 0x8B, 0xEA
};
static const uint8_t kEnemyCache64CapPin[10] = {
    0x48, 0x81, 0xC2, 0x10, 0x54, 0x00, 0x00, 0x83, 0xF9, 0x40
};

typedef struct ChaosEnemyCacheGuardState {
    int pins_checked;
    int pins_ok;
    int pin_warned;
    uint32_t peak_occupied;
    uint32_t alias_fallbacks;
    uint32_t native_skips;
    double last_fallback_log_age;
    double last_skip_log_age;
} ChaosEnemyCacheGuardState;

static ChaosEnemyCacheGuardState g_enemy_cache64;

#ifdef CHAOS_UNIT_TEST
static const uint64_t* g_test_enemy_cache64 = NULL;
static int g_test_enemy_cache64_pin_fail = 0;
#endif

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

/* Inspects the 64-entry [game.dll+0x33264D0] table. Returns 1 if inspected, 0 if unavailable. */
static int ChaosEnemyCache64Inspect(uintptr_t gbase, uint64_t resource_hash,
                                    uint32_t* out_occupied, int* out_cached)
{
    uint32_t occupied = 0u;
    int cached = 0;
#ifdef CHAOS_UNIT_TEST
    (void)gbase;
    if (!g_test_enemy_cache64) return 0;
    for (uint32_t i = 0u; i < CHAOS_ENEMY_CACHE64_CAP; ++i) {
        uint64_t h = g_test_enemy_cache64[i];
        if (h != 0ULL) {
            ++occupied;
            if (h == resource_hash) cached = 1;
        }
    }
#else
    if (!gbase || !ChaosEnemyCache64PinsVerified(gbase)) return 0;
    uintptr_t table = 0u;
    if (!ReadPtr(gbase + CHAOS_ENEMY_CACHE64_RVA, &table)) return 0;
    for (uint32_t i = 0u; i < CHAOS_ENEMY_CACHE64_CAP; ++i) {
        uint64_t h = 0ULL;
        if (!ReadMem(table + (uintptr_t)i * CHAOS_ENEMY_CACHE64_STRIDE, &h, sizeof h)) return 0;
        if (h != 0ULL) {
            ++occupied;
            if (h == resource_hash) cached = 1;
        }
    }
#endif
    if (occupied > g_enemy_cache64.peak_occupied) g_enemy_cache64.peak_occupied = occupied;
    if (out_occupied) *out_occupied = occupied;
    if (out_cached) *out_cached = cached;
    return 1;
}

static int ChaosEnemyCache64Allows(uintptr_t gbase, uint64_t resource_hash, int is_alias, uint32_t* out_occupied)
{
    if (out_occupied) *out_occupied = 0u;
    if (!resource_hash) return 0;
    if (!ChaosEnemyCache64PinsVerified(gbase)) {
        /* Fail closed for duplicate owned_* aliases if pins fail on an unrecognized binary. */
        return is_alias ? 0 : 1;
    }
    uint32_t occupied = 0u;
    int cached = 0;
    if (!ChaosEnemyCache64Inspect(gbase, resource_hash, &occupied, &cached)) {
        return 1;
    }
    if (out_occupied) *out_occupied = occupied;
    if (cached) return 1;
    uint32_t limit = is_alias ? CHAOS_ENEMY_CACHE64_ALIAS_SOFT_CAP : CHAOS_ENEMY_CACHE64_NATIVE_SOFT_CAP;
    return occupied < limit;
}

static void ChaosLogAndResetEnemyCache64Summary(void)
{
    if ((g_enemy_cache64.alias_fallbacks || g_enemy_cache64.native_skips ||
         g_enemy_cache64.peak_occupied >= 48u) && hf && hf->log && self) {
        hf->log(self, "CHAOS_ENEMY_CACHE64_SUMMARY: peak=%u/64 alias_fallbacks=%u native_skips=%u",
                g_enemy_cache64.peak_occupied, g_enemy_cache64.alias_fallbacks, g_enemy_cache64.native_skips);
    }
    g_enemy_cache64.peak_occupied = 0u;
    g_enemy_cache64.alias_fallbacks = 0u;
    g_enemy_cache64.native_skips = 0u;
    g_enemy_cache64.last_fallback_log_age = -100.0;
    g_enemy_cache64.last_skip_log_age = -100.0;
}
#endif

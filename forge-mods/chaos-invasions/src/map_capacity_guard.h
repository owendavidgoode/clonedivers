/* Build 25480438 2.0x larger-map capacity guards (Planet 205 D12 city+wilderness):
 *   1. Producer pressure control: default HELLFORGE_D11_TOWN_BORDER=0 and
 *      HELLFORGE_D11_STREET_PROPS=0 when unset in the parent environment before
 *      HellForge's InstallTowns/InstallStreets run, keeping playable-radius towns
 *      and streets intact while trimming unreachable Traitor-border stamps/props.
 *   2. StampIndexInsert (0xC04EF0) saturation guard: when all 16,383 14-bit spatial
 *      overlap slots are occupied, native StampIndexInsert sets *slot=0 and returns
 *      NULL, causing PlaceStampWithWeightRule (0xF3516C) and other unchecked callers
 *      to fault on MOV [RAX], ECX. Return a zeroed scratch slot so *slot remains 0
 *      (unlinked from cells) and the 32-bit stamp ID write succeeds harmlessly.
 *   3. Destructibles manager ([game.dll+0x3326550]) 1,024-entry trap guard:
 *      0x526640 and 0x5266A0 execute MOV DWORD PTR [0], 0 when count + 1 > 1024.
 *      Before SpawnEntity (0xFDC140) allocates an entity or runs component callbacks,
 *      reserve slots 1016..1023 for live gameplay / priority spawners during initial
 *      world load and hard-refuse destructible-component spawns at 1024/1024. */
#ifndef CHAOS_MAP_CAPACITY_GUARD_H
#define CHAOS_MAP_CAPACITY_GUARD_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <windows.h>

typedef int (*CdMcgReadFn)(uintptr_t address, void* out, size_t bytes);

#define CD_MCG_DESTRUCTIBLES_RVA 0x3326550u
#define CD_MCG_DESTR_ADD_A_RVA   0x526640u
#define CD_MCG_DESTR_ADD_B_RVA   0x5266A0u
#define CD_MCG_ENTITY_MAP_OFF    0xF12EA0u
#define CD_MCG_ENTITY_MAP_SLOTS  4096u
#define CD_MCG_COMP_KIND1_OFF    0xF0C150u /* EntityManager + 0x40 + 0xF0C110 */
#define CD_MCG_COMP_SLOTS        324u
#define CD_MCG_MAX_ENTITY_PARTS  128u

#define CD_MCG_DESTR_PRELOAD_CAP 1016u
#define CD_MCG_DESTR_HARD_CAP    1024u
#define CD_MCG_STAMP_SINK_RING   64u

enum {
    CD_MCG_ALLOW = 0,
    CD_MCG_REFUSE_SOFT_RESERVE = 1,
    CD_MCG_REFUSE_HARD_CAP = 2
};

/* Verified decoded prologues from build 25480438 crash-268040.dmp and event_polls.c. */
static const uint8_t kCdMcgDestrAddAPin[24] = {
    0x40, 0x53, 0x48, 0x83, 0xEC, 0x20,                         /* push rbx; sub rsp, 0x20 */
    0x48, 0x8B, 0x1D, 0x03, 0xFF, 0xDF, 0x02,                   /* mov rbx, [game+0x3326550] */
    0x48, 0x8B, 0xD1,                                           /* mov rdx, rcx */
    0x44, 0x8B, 0x43, 0x0C,                                     /* mov r8d, [rbx+0x0c] */
    0x41, 0x8D, 0x40, 0x01                                      /* lea eax, [r8+1] */
};

static const uint8_t kCdMcgDestrAddBPin[23] = {
    0x4C, 0x8B, 0x0D, 0xA9, 0xFE, 0xDF, 0x02,                   /* mov r9, [game+0x3326550] */
    0x4C, 0x8B, 0xD1,                                           /* mov r10, rcx */
    0x41, 0x8B, 0x41, 0x0C,                                     /* mov eax, [r9+0x0c] */
    0xFF, 0xC0,                                                 /* inc eax */
    0x3D, 0x00, 0x04, 0x00, 0x00,                               /* cmp eax, 0x400 */
    0x76, 0x0B                                                  /* jbe +0x0b */
};

/* Bug hole spawners (event_polls.c kEvpHoles) + essential combat/player vehicles/transports. */
static const uint64_t kCdMcgPriorityResources[] = {
    0x095686275A113614ULL, 0x0DF874E208040D2FULL, 0x36CC8EAD2BB18D78ULL,
    0x3A2CEF12ED32A088ULL, 0x4776A1CF3F19A13BULL, 0x7E4C6B45BCC45C3FULL,
    0x8901F188DB366B4BULL, 0x8C31B749759CBD61ULL, 0x97DD3178E9F0AB70ULL,
    0x9B58C95349D051F9ULL, 0x9D8632A79C2D9789ULL, 0xB6A181ADCF547AEBULL,
    0xBC2AF8548C6D5E06ULL, 0xD666AA61D804D311ULL, 0xF78BF0FF5C62140DULL,
    0x4D1C334D294DFA97ULL, /* Helldiver avatar */
    0xC2D449ECF7FACAB1ULL, /* EXO-49 / AT-TE / AT-ST walker */
    0xDB90077E76FAA025ULL, /* Bot dropship */
    0x74E2285C01DA4F71ULL, /* Squid warpship */
    0x282EB766C1FFA6A1ULL  /* Gunship */
};

typedef struct CdMapCapacityGuard {
    int destr_pins_ok;
    int town_border_env_set;
    int street_props_env_set;
    int mission_enter_logged;
    uintptr_t cached_state;
    uintptr_t cached_game_base;
    int comp_mask_ready;
    int first_comp_index;
    uint32_t matched_comp_count;
    uint64_t comp_mask[6]; /* 384 bits covering component indices 0..323 */
    volatile LONG stamp_overflow_count;
    volatile LONG destr_soft_refused;
    volatile LONG destr_hard_refused;
    uint32_t peak_destr_used;
    uint32_t stamp_sink[CD_MCG_STAMP_SINK_RING * 4u];
} CdMapCapacityGuard;

static inline void CdMcgInit(CdMapCapacityGuard* g)
{
    if (!g) return;
    memset(g, 0, sizeof(*g));
    g->first_comp_index = -1;
}

static inline void CdMcgMissionReset(CdMapCapacityGuard* g)
{
    if (!g) return;
    g->mission_enter_logged = 0;
    g->peak_destr_used = 0u;
    InterlockedExchange(&g->stamp_overflow_count, 0L);
    InterlockedExchange(&g->destr_soft_refused, 0L);
    InterlockedExchange(&g->destr_hard_refused, 0L);
}

static inline void CdMcgApplyDefaultDifficultyEnv(CdMapCapacityGuard* g)
{
    wchar_t buf[8];
    DWORD n_border = GetEnvironmentVariableW(L"HELLFORGE_D11_TOWN_BORDER", buf, 8);
    if (n_border == 0 && GetLastError() == ERROR_ENVVAR_NOT_FOUND) {
        if (SetEnvironmentVariableW(L"HELLFORGE_D11_TOWN_BORDER", L"0") && g) {
            g->town_border_env_set = 1;
        }
    }
    DWORD n_props = GetEnvironmentVariableW(L"HELLFORGE_D11_STREET_PROPS", buf, 8);
    if (n_props == 0 && GetLastError() == ERROR_ENVVAR_NOT_FOUND) {
        if (SetEnvironmentVariableW(L"HELLFORGE_D11_STREET_PROPS", L"0") && g) {
            g->street_props_env_set = 1;
        }
    }
}

static inline int CdMcgProveDestructiblePins(CdMapCapacityGuard* g, uintptr_t game_base,
                                             size_t game_size, CdMcgReadFn read_code_fn)
{
    uint8_t a[sizeof kCdMcgDestrAddAPin];
    uint8_t b[sizeof kCdMcgDestrAddBPin];
    int ok = 0;
    if (game_base && read_code_fn &&
        game_size >= CD_MCG_DESTR_ADD_B_RVA + sizeof b &&
        read_code_fn(game_base + CD_MCG_DESTR_ADD_A_RVA, a, sizeof a) == 0 &&
        memcmp(a, kCdMcgDestrAddAPin, sizeof a) == 0 &&
        read_code_fn(game_base + CD_MCG_DESTR_ADD_B_RVA, b, sizeof b) == 0 &&
        memcmp(b, kCdMcgDestrAddBPin, sizeof b) == 0) {
        ok = 1;
    }
    if (g) g->destr_pins_ok = ok;
    return ok;
}

static inline int CdMcgIsPriorityDestructible(uint64_t resource)
{
    if (resource == 0ULL) return 0;
    for (size_t i = 0; i < sizeof(kCdMcgPriorityResources) / sizeof(kCdMcgPriorityResources[0]); ++i) {
        if (kCdMcgPriorityResources[i] == resource) return 1;
    }
    return 0;
}

typedef uint32_t* (*CdMcgStampInsertFn)(void* index, float x0, float y0, float x1, float y1, uint64_t* slot);

static inline uint32_t* CdMcgHandleStampInsert(CdMapCapacityGuard* g, CdMcgStampInsertFn orig,
                                               void* index, float x0, float y0, float x1, float y1,
                                               uint64_t* slot, LONG* out_overflow_seq)
{
    if (out_overflow_seq) *out_overflow_seq = 0L;
    uint32_t* rec = orig ? orig(index, x0, y0, x1, y1, slot) : NULL;
    if (rec != NULL || !g) return rec;
    if (slot != NULL) *slot = 0ULL;
    LONG seq = InterlockedIncrement(&g->stamp_overflow_count);
    if (out_overflow_seq) *out_overflow_seq = seq;
    uint32_t ring_idx = ((uint32_t)seq - 1u) & (CD_MCG_STAMP_SINK_RING - 1u);
    uint32_t* sink = &g->stamp_sink[ring_idx * 4u];
    sink[0] = 0u;
    sink[1] = 0u;
    sink[2] = 0u;
    sink[3] = 0u;
    return sink;
}

static inline int CdMcgReadDestructibleUsage(uintptr_t game_base, CdMcgReadFn read_fn,
                                             uint32_t* out_high, uint32_t* out_count, uint32_t* out_next)
{
    if (out_high) *out_high = 0u;
    if (out_count) *out_count = 0u;
    if (out_next) *out_next = 0u;
    if (!game_base || !read_fn) return 0;
    uintptr_t mgr = 0;
    if (read_fn(game_base + CD_MCG_DESTRUCTIBLES_RVA, &mgr, sizeof mgr) != 0 || mgr < 0x10000u) {
        return 0;
    }
    uint32_t fields[3] = {0u, 0u, 0u};
    if (read_fn(mgr + 0x08u, fields, sizeof fields) != 0) return 0;
    if (out_high) *out_high = fields[0];
    if (out_count) *out_count = fields[1];
    if (out_next) *out_next = fields[2];
    return 1;
}

static inline int CdMcgResolveDestructibleComponents(CdMapCapacityGuard* g, uintptr_t state,
                                                     uintptr_t game_base, CdMcgReadFn read_fn)
{
    if (!g || !state || !game_base || !read_fn) return 0;
    if (g->comp_mask_ready && g->cached_state == state && g->cached_game_base == game_base) {
        return 1;
    }
    uintptr_t callbacks[CD_MCG_COMP_SLOTS];
    if (read_fn(state + CD_MCG_COMP_KIND1_OFF, callbacks, sizeof callbacks) != 0) {
        return 0;
    }
    uint64_t mask[6] = {0};
    int first = -1;
    uint32_t matched = 0u;
    uintptr_t target_a = game_base + CD_MCG_DESTR_ADD_A_RVA;
    uintptr_t target_b = game_base + CD_MCG_DESTR_ADD_B_RVA;
    for (uint32_t c = 0u; c < CD_MCG_COMP_SLOTS; ++c) {
        if (callbacks[c] == target_a || callbacks[c] == target_b) {
            mask[c / 64u] |= (1ULL << (c % 64u));
            if (first < 0) first = (int)c;
            ++matched;
        }
    }
    if (matched == 0u) return 0;
    memcpy(g->comp_mask, mask, sizeof mask);
    g->first_comp_index = first;
    g->matched_comp_count = matched;
    g->cached_state = state;
    g->cached_game_base = game_base;
    g->comp_mask_ready = 1;
    return 1;
}

static inline int CdMcgEntityHasDestructible(CdMapCapacityGuard* g, uintptr_t state,
                                             uintptr_t game_base, uint64_t resource,
                                             CdMcgReadFn read_fn)
{
    if (!g || !state || !game_base || !resource || !read_fn) return 0;
    if (!CdMcgResolveDestructibleComponents(g, state, game_base, read_fn)) return 0;
    uintptr_t map_base = 0;
    if (read_fn(state + CD_MCG_ENTITY_MAP_OFF, &map_base, sizeof map_base) != 0 || map_base < 0x10000u) {
        return 0;
    }
    uint32_t start = (uint32_t)(resource & (CD_MCG_ENTITY_MAP_SLOTS - 1u));
    for (uint32_t step = 0u; step < CD_MCG_ENTITY_MAP_SLOTS; ++step) {
        uint32_t slot = (start + step) & (CD_MCG_ENTITY_MAP_SLOTS - 1u);
        uint8_t row[32];
        if (read_fn(map_base + (uintptr_t)slot * 32u, row, sizeof row) != 0) return 0;
        uint64_t key = 0ULL;
        memcpy(&key, row + 0u, 8);
        if (key == 0ULL) return 0;
        if (key != resource) continue;
        uintptr_t comps_ptr = 0;
        uint64_t comp_count = 0ULL;
        memcpy(&comps_ptr, row + 8u, 8);
        memcpy(&comp_count, row + 16u, 8);
        if (comp_count == 0ULL || comps_ptr < 0x10000u) return 0;
        if (comp_count > CD_MCG_MAX_ENTITY_PARTS) comp_count = CD_MCG_MAX_ENTITY_PARTS;
        uint16_t comps[CD_MCG_MAX_ENTITY_PARTS];
        if (read_fn(comps_ptr, comps, (size_t)comp_count * sizeof(uint16_t)) != 0) return 0;
        for (uint64_t k = 0ULL; k < comp_count; ++k) {
            uint16_t c = comps[k];
            if (c < CD_MCG_COMP_SLOTS && ((g->comp_mask[c / 64u] >> (c % 64u)) & 1ULL) != 0ULL) {
                return 1;
            }
        }
        return 0;
    }
    return 0;
}

static inline int CdMcgShouldAllowSpawn(CdMapCapacityGuard* g, uintptr_t state,
                                        uintptr_t game_base, uint64_t resource,
                                        int post_landing, CdMcgReadFn read_fn,
                                        uint32_t* out_used, int* out_reason)
{
    if (out_used) *out_used = 0u;
    if (out_reason) *out_reason = CD_MCG_ALLOW;
    if (!g || !g->destr_pins_ok || !state || !game_base || !read_fn) return 1;

    uint32_t high = 0u, count = 0u, next = 0u;
    if (!CdMcgReadDestructibleUsage(game_base, read_fn, &high, &count, &next)) return 1;
    uint32_t used = count > next ? count : next;
    if (used > g->peak_destr_used) g->peak_destr_used = used;
    if (out_used) *out_used = used;

    /* Fast path: below 1016/1024, allow immediately with zero entity-map lookups. */
    if (used < CD_MCG_DESTR_PRELOAD_CAP) return 1;

    /* Only entities carrying the Destructible component touch [game+0x3326550]. */
    if (!CdMcgEntityHasDestructible(g, state, game_base, resource, read_fn)) return 1;

    /* Hard ceiling: slot 1024+ triggers native MOV DWORD PTR [0], 0 at 0x5266B7 / 0x52665F. */
    if (used >= CD_MCG_DESTR_HARD_CAP) {
        InterlockedIncrement(&g->destr_hard_refused);
        if (out_reason) *out_reason = CD_MCG_REFUSE_HARD_CAP;
        return 0;
    }

    /* Soft preload reserve (1016..1023): keep 8 slots free during world load for
     * priority spawners and post-landing player stratagems / Hellbombs / FX-12. */
    if (post_landing || CdMcgIsPriorityDestructible(resource)) {
        return 1;
    }
    InterlockedIncrement(&g->destr_soft_refused);
    if (out_reason) *out_reason = CD_MCG_REFUSE_SOFT_RESERVE;
    return 0;
}

#endif

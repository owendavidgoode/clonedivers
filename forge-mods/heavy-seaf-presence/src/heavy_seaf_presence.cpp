/* Heavy SEAF Presence Everywhere, for HellForge build 25480438.
 *
 * The game spawns SEAF squads on a mission when that planet's record carries modifier 1401
 * (Heavy SEAF Presence). This mod writes 1401 into the first free modifier slot of every planet
 * record, and writes it again when the game rebuilds the table. Modifiers a planet already has
 * stay in place. A full record loses one low-priority marker id (1311, then 1308, 1318, 1309)
 * to make a slot, and only then.
 *
 * The planet table on this build is the one Second Galactic War's probe described: records of
 * 0x130 bytes, eight modifier ids at +0x00, the used-slot count at +0x80, a few copies, each
 * copy's first record at one of 0xFB20 / 0xDF40 / 0x0F58 inside a 64 KB heap block. A candidate
 * is used only when it contains a known modifier pair in slots 0 and 1 (so a shifted look-alike
 * is never written).
 *
 * EXTRA_SQUADS raises the live-SEAF cap by that many squads of 6. 0 leaves the game's numbers
 * (12 and 18 per drop, admission at 10 and 18) untouched. 5 is the highest step (about 48 SEAF).
 * The four numbers are changed only when exactly one SEAF template is found and those numbers
 * are still the defaults.
 */
#include "hellforge_mod.h"
#include "hellforge_content.h"
#include "options_menu.h"
#include "heavy_gate_and_pacing.h"
#include "heavy_landing_work.h"
#include "seaf_squads/flight.h"
#include "tm_tick.h"

#include <atomic>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#define MODIFIER 1401u
#define MARKER 1400u /* the galactic-map tag "Heavy SEAF Presence"; 1401 is the mission modifier */
#define EXTRA_SQUADS 0
/* Constant drops stop adding waves while this many SEAF are alive. The game's own
 * drops keep arriving, so the field can pass it; the timer waits for casualties. */
#define WAVE_CEILING 24

/* The war-status parser, the galactic-effect catalog parser, and the game's allocator.
 * Confirmed on build 25480438. The catalog parser is the one HellForge's backend names for
 * /WarSeason/GalacticWarEffects. That reply is an empty list, so a mission never learns that
 * modifier 1401 means SEAF Pelicans. */
#define STATUS_RVA 0x1071a10u
#define EFFECTS_RVA 0x1081ba0u
#define ALLOC_RVA 0x173b8d0u
#define ALLOCATOR_RVA 0x33262f0u
static const unsigned char STATUS_PROLOGUE[32] = {
    0x48, 0x89, 0x5c, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x48, 0x89, 0x4c, 0x24, 0x08, 0x55,
    0x57, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8b, 0xec, 0x48, 0x83, 0xec, 0x50, 0x41, 0x8b
};
typedef uintptr_t (*ParserFn)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t);
typedef void* (*AllocFn)(uintptr_t object, size_t size, size_t align);
static ParserFn g_status;
static ParserFn g_effects;
static char* g_fx_json;
static uint64_t g_fx_len;

#define REC 0x130u
#define REC_WORDS 76u
#define MAX_RANGES 8
#define MAX_RECORDS 1500u
#define MIN_RECORDS 100u

static const HfApi* g_api;
static HfMod* g_mod;
static CRITICAL_SECTION g_lock;
static int g_on_game;
static uint32_t g_rng = 0x9e3779b9u;
#define CUSTOM_SQUAD_BASE 0xF0000000u
#define CUSTOM_SQUAD_WAIT 0xFFFFFFFEu
static const char* const SUPPORT_MOD_ID = "local.mod-9fd7880666f6";
static const char* const SUPPORT_NAMES[4] = {
    "local/seaf_squads/patrol", "local/seaf_squads/stealth",
    "local/seaf_squads/riot", "local/seaf_squads/tank"
};
static uint32_t g_support_count;
static uint32_t g_support_types[4];
static int g_support_scanned;
extern "C" int heavy_seaf_squads_init(const HfApi* hf, HfMod* owner);
extern "C" int heavy_squad_pool_init(const HfApi* hf, HfMod* owner);
extern "C" void heavy_seaf_squads_exit(void);
extern "C" void heavy_squad_pool_exit(void);
extern "C" void heavy_squad_pool_enter(void);
extern "C" int heavy_delivery_role(uint32_t);
extern "C" int heavy_pool_role(uint32_t);
extern "C" int heavy_seaf_squads_ready(void);
extern "C" int heavy_seaf_squads_can_spawn(void);
extern "C" int heavy_seaf_spawn_squad(unsigned squad, const float* position, uint64_t reservation);
extern "C" int heavy_seaf_support_call(unsigned squad, unsigned type, const float* dispatched);
/* squad_pool.cpp: living SEAF troopers the spawn hook has seen, 0 outside a mission. */
extern "C" int heavy_seaf_live_troops(void);
static int g_custom_cap_waiting;
static volatile LONG g_worker_stop, g_unload_packages_released;
static HANDLE g_worker_thread;
static HANDLE g_worker_stop_event;
static DWORD g_worker_unload_wait_ms = 10000u;
static int g_squads_tick_joined;
static int WorkerStopped(void);

/* ---- Shared 1-unit/tick equip pacing & lock-free QPC state breadcrumbs (zero FlushFileBuffers) ---- */
static unsigned g_equip_budget_remaining = HEAVY_MAX_EQUIPS_PER_TICK;
static HeavyBreadcrumb g_breadcrumbs[64];
static unsigned g_breadcrumb_head;
static unsigned g_breadcrumb_count;
static uint64_t g_qpc_freq;

extern "C" void HeavyEquipBeginFrame(void)
{
    g_equip_budget_remaining = HEAVY_MAX_EQUIPS_PER_TICK;
}

extern "C" int HeavyEquipConsumeOne(void)
{
    if (g_equip_budget_remaining == 0u) return 0;
    --g_equip_budget_remaining;
    return 1;
}

static uint64_t HeavyNowQpc(void)
{
    LARGE_INTEGER li;
    if (g_qpc_freq == 0ULL) {
        LARGE_INTEGER f;
        if (QueryPerformanceFrequency(&f) && f.QuadPart > 0) g_qpc_freq = (uint64_t)f.QuadPart;
        else g_qpc_freq = 10000000ULL;
    }
    if (!QueryPerformanceCounter(&li)) return 0ULL;
    return (uint64_t)li.QuadPart;
}

extern "C" unsigned HeavyBreadcrumbEnter(uint32_t kind, uint32_t shuttle, uint32_t soldier, uint32_t slot)
{
    unsigned idx = g_breadcrumb_head & 63u;
    g_breadcrumb_head = (g_breadcrumb_head + 1u) & 63u;
    if (g_breadcrumb_count < 64u) ++g_breadcrumb_count;
    HeavyBreadcrumb* b = &g_breadcrumbs[idx];
    b->kind = kind;
    b->shuttle = shuttle;
    b->soldier = soldier;
    b->slot = slot;
    b->enter_qpc = HeavyNowQpc();
    b->leave_qpc = 0ULL;
    b->status = 0;
    return idx;
}

extern "C" double HeavyBreadcrumbLeave(unsigned idx, int32_t status)
{
    HeavyBreadcrumb* b = &g_breadcrumbs[idx & 63u];
    b->leave_qpc = HeavyNowQpc();
    b->status = status;
    if (b->leave_qpc <= b->enter_qpc || g_qpc_freq == 0ULL) return 0.0;
    return (double)(b->leave_qpc - b->enter_qpc) * 1000.0 / (double)g_qpc_freq;
}

extern "C" const HeavyBreadcrumb* HeavyBreadcrumbRing(unsigned* count_out, unsigned* head_out)
{
    if (count_out) *count_out = g_breadcrumb_count;
    if (head_out) *head_out = g_breadcrumb_head;
    return g_breadcrumbs;
}

#ifdef HEAVY_SEAF_UNIT_TEST
typedef unsigned char (*HeavyTestSearchFn)(void*, uint32_t, const void*, float*, int);
typedef void (*HeavyTestRemoveEntityFn)(void*, uint32_t);
static HeavyTestSearchFn g_test_search_override;
static HfFn_ActivateStratagemBeacon g_test_activate_override;
static HeavyTestRemoveEntityFn g_test_remove_entity_override;
static ULONGLONG g_test_now_ms_override;
#endif

static ULONGLONG HeavyNowMs(void)
{
#ifdef HEAVY_SEAF_UNIT_TEST
    if (g_test_now_ms_override) return g_test_now_ms_override;
#endif
    return GetTickCount64();
}

/* 0 keeps the game's cap (and is enforced whenever Constant drops owns wave pacing).
 * 1..5 adds that many squads of 6 when Constant drops is off. */
static int SquadStep(void)
{
    if (OptionsConstant()) return 0;
    int step = OptionsExtraSquads();
    const int max_step = 5;
    if (step < EXTRA_SQUADS) step = EXTRA_SQUADS;
    if (step < 0) return 0;
    if (step > max_step) return max_step;
    return step;
}

static int SquadStepForDifficulty(int live_diff)
{
    int eff_con = 0;
    OptionsResolveForDifficulty(live_diff, NULL, &eff_con, NULL, NULL, NULL);
    if (eff_con) return 0;
    int step = OptionsEffectiveExtraSquads(live_diff);
    const int max_step = 5;
    if (step < EXTRA_SQUADS) step = EXTRA_SQUADS;
    if (step < 0) return 0;
    if (step > max_step) return max_step;
    return step;
}

static int HeavyIsHostOrSolo(void);

static int HeavyShouldPauseWorkerScans(void)
{
    if (g_api == NULL || g_mod == NULL || g_api->game_state == NULL) return 0;
    uint32_t st = g_api->game_state(g_mod);
    return st == HF_STATE_MISSION || st == HF_STATE_PREPARE_MISSION || st == HF_STATE_PREPARE_SHIP;
}

static void Log(const char* fmt, ...)
{
    char buf[480];
    va_list ap;
    if (g_api == NULL || g_mod == NULL) return;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    g_api->log(g_mod, "%s", buf);
}

static int Rd(uintptr_t address, void* buffer, size_t size)
{
    SIZE_T got = 0;
    if (address < 0x10000) return 0;
    if (!ReadProcessMemory(GetCurrentProcess(), (void*)address, buffer, size, &got)) return 0;
    return got == size;
}

static int ApiRd(uintptr_t address, void* buffer, size_t size)
{
    if (g_api == NULL || address < 0x10000) return 0;
    return g_api->read(address, buffer, size) == 0;
}

static int ApiWr(uintptr_t address, const void* data, size_t size)
{
    if (g_api == NULL || address < 0x10000) return 0;
    return g_api->write(address, data, size) == 0;
}

/* Slots 0 and 1 of a sub-faction planet: main modifier, then its marker. */
static const uint32_t PAIRS[][2] = {
    {1248u, 1249u}, {1377u, 1378u}, {1303u, 1310u}, {1244u, 1386u}, {1243u, 1245u}, {1306u, 1309u},
    {1307u, 1308u}, {1202u, 1203u}, {1360u, 1361u}, {1402u, 1403u}, {1401u, 1400u},
};

static const uint32_t DROP_IDS[] = {1311u, 1308u, 1318u, 1309u};

static int IsPair(uint32_t a, uint32_t b)
{
    size_t i;
    for (i = 0; i < sizeof PAIRS / sizeof PAIRS[0]; i++) {
        if (a == PAIRS[i][0] && b == PAIRS[i][1]) return 1;
    }
    return 0;
}

/* tail: some word after the count must be nonzero (all-zero memory is not a record).
 * wide: the id array may run past 8 entries; the count at +0x80 still names how many are used. */
static int RecOk(const uint32_t* w, int tail, int wide)
{
    uint32_t limit = wide ? 32u : 8u;
    uint32_t used = 0;
    uint32_t k;
    int any = 0;
    if (w[32] > limit) return 0;
    for (k = 0; k < limit; k++) {
        if (w[k] > 3000u) return 0;
        if (w[k] != 0) used++;
    }
    if (w[32] != used) return 0;
    if (!tail) return 1;
    for (k = 33; k < REC_WORDS; k++) {
        if (w[k] != 0) { any = 1; break; }
    }
    return any;
}

static int RecOkAt(uintptr_t address, int tail, int wide)
{
    uint32_t w[REC_WORDS];
    if (!Rd(address, w, REC)) return 0;
    return RecOk(w, tail, wide);
}

typedef struct Range {
    uintptr_t start;
    uint32_t count;
} Range;

static Range g_ranges[MAX_RANGES];
static int g_range_count;
static int g_tail;
static int g_rescan;
static uintptr_t g_tpl;
static int g_squad; /* 0 searching, 1 address ready, 2 applied, 3 gave up (RestoreNativeTemplate puts the native caps back) */
static int g_squad_tries;
static int g_removed;
static ULONGLONG g_next_squad;

static uint8_t g_verify[400u * REC];

static int VerifyStart(uintptr_t start, uintptr_t region_end, int tail)
{
    uint32_t n;
    uint32_t i;
    uint32_t valid = 0;
    int anchor = 0;
    if (region_end <= start) return 0;
    n = (uint32_t)((region_end - start) / REC);
    if (n > 400u) n = 400u;
    if (n < MIN_RECORDS) return 0;
    if (!Rd(start, g_verify, (size_t)n * REC)) return 0;
    for (i = 0; i < n; i++) {
        const uint32_t* w = (const uint32_t*)(g_verify + (size_t)i * REC);
        if (!RecOk(w, tail, 0)) continue;
        valid++;
        if (!anchor && w[0] != 0 && w[32] >= 2u && IsPair(w[0], w[1])) anchor = 1;
    }
    return anchor && valid >= MIN_RECORDS;
}

static uintptr_t Extend(uintptr_t address, int dir, int tail)
{
    uintptr_t best = address;
    int bad = 0;
    int step;
    for (step = 0; step < 1200; step++) {
        if (dir < 0 && address < REC) break;
        address = (uintptr_t)((intptr_t)address + dir * (intptr_t)REC);
        if (RecOkAt(address, tail, 0)) {
            best = address;
            bad = 0;
        } else if (++bad > 6) {
            break;
        }
    }
    return best;
}

static const uint32_t HINTS[] = {0xFB20u, 0xDF40u, 0x0F58u};

static int SearchTables(Range* out, int cap, int* tail_used)
{
    MEMORY_BASIC_INFORMATION mbi;
    uintptr_t addr = 0x10000;
    int found = 0;
    int pass;
    *tail_used = 1;
    for (pass = 0; pass < 2 && found == 0 && !WorkerStopped(); pass++) {
        int tail = pass == 0;
        addr = 0x10000;
        while (!WorkerStopped() && addr < 0x7ffffffe0000ULL && VirtualQuery((void*)addr, &mbi, sizeof mbi) == sizeof mbi) {
            uintptr_t base = (uintptr_t)mbi.BaseAddress;
            uintptr_t end = base + mbi.RegionSize;
            if (mbi.RegionSize == 0 || end <= addr) {
                addr += 0x10000;
                continue;
            }
            if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && mbi.Protect == PAGE_READWRITE && mbi.RegionSize >= 0x14000) {
                uintptr_t blk;
                for (blk = base & ~(uintptr_t)0xFFFF; blk < end && found < cap && !WorkerStopped(); blk += 0x10000) {
                    size_t h;
                    for (h = 0; h < sizeof HINTS / sizeof HINTS[0] && found < cap; h++) {
                        uintptr_t c = blk + HINTS[h];
                        uintptr_t s;
                        uintptr_t e;
                        uint32_t n;
                        int dup;
                        int r;
                        if (c < base || c + (uintptr_t)MIN_RECORDS * REC > end) continue;
                        if (!RecOkAt(c, tail, 0) || !RecOkAt(c + REC, tail, 0)) continue;
                        if (c >= base + REC && RecOkAt(c - REC, tail, 0)) continue;
                        if (!VerifyStart(c, end, tail)) continue;
                        s = Extend(c, -1, tail);
                        e = Extend(c, 1, tail);
                        if (e < s) continue;
                        n = (uint32_t)((e - s) / REC) + 1u;
                        if (n < MIN_RECORDS || n > MAX_RECORDS) continue;
                        dup = 0;
                        for (r = 0; r < found; r++) {
                            if (s >= out[r].start && s < out[r].start + (uintptr_t)out[r].count * REC) dup = 1;
                        }
                        if (dup) continue;
                        out[found].start = s;
                        out[found].count = n;
                        found++;
                        *tail_used = tail;
                    }
                }
            }
            addr = end;
        }
    }
    return found;
}

static int HasId(const uint32_t* w, uint32_t id, uint32_t limit)
{
    uint32_t k;
    if (limit > 32u) limit = 32u;
    for (k = 0; k < limit; k++) {
        if (w[k] == id) return 1;
    }
    return 0;
}

static int Contiguous(const uint32_t* w, uint32_t count)
{
    uint32_t k;
    if (count > 32u) return 0;
    for (k = 0; k < count; k++) {
        if (w[k] == 0) return 0;
    }
    for (k = count; k < 32u; k++) {
        if (w[k] != 0) return 0;
    }
    return 1;
}

static void Publish(const Range* ranges, int count, int tail)
{
    EnterCriticalSection(&g_lock);
    if (count > MAX_RANGES) count = MAX_RANGES;
    memcpy(g_ranges, ranges, (size_t)count * sizeof(Range));
    g_range_count = count;
    g_tail = tail;
    if (count > 0) g_rescan = 0;
    LeaveCriticalSection(&g_lock);
}

static void RequestRescan(void)
{
    EnterCriticalSection(&g_lock);
    g_range_count = 0;
    g_rescan = 1;
    LeaveCriticalSection(&g_lock);
}

static int CopyRanges(Range* out, int* tail)
{
    int n;
    EnterCriticalSection(&g_lock);
    n = g_range_count;
    if (n > MAX_RANGES) n = MAX_RANGES;
    memcpy(out, g_ranges, (size_t)n * sizeof(Range));
    *tail = g_tail;
    LeaveCriticalSection(&g_lock);
    return n;
}

/* Puts 1401 and the map tag 1400 into the record. Drops one low-priority marker per missing slot when the record is full. */
static int WriteModifier(uintptr_t at, const uint32_t* w, uint32_t cap)
{
    uint32_t count = w[32];
    uint32_t want[2];
    uint32_t nwant = 0;
    uint32_t ids[32];
    uint32_t n;
    uint32_t span;
    uint32_t out[32];
    if (count > 32u || cap > 32u || cap == 0) return 0;
    if (!HasId(w, MODIFIER, count)) want[nwant++] = MODIFIER;
    if (!HasId(w, MARKER, count)) want[nwant++] = MARKER;
    if (nwant == 0) return 0;
    if (count > 0 && !Contiguous(w, count)) return 0;
    n = count;
    memcpy(ids, w, (size_t)count * 4u);
    while (n + nwant > cap) {
        int slot = -1;
        size_t d;
        uint32_t k;
        uint32_t drop = 0;
        for (d = 0; d < sizeof DROP_IDS / sizeof DROP_IDS[0] && slot < 0; d++) {
            for (k = 0; k < n; k++) {
                if (ids[k] == DROP_IDS[d]) { slot = (int)k; drop = DROP_IDS[d]; break; }
            }
        }
        if (slot < 0) return 0;
        memmove(ids + slot, ids + slot + 1, (size_t)(n - (uint32_t)slot - 1u) * 4u);
        n--;
        g_removed++;
        if (g_removed <= 8) Log("planet at %llx: removed %u to make room for the SEAF tag", (unsigned long long)at, drop);
    }
    memcpy(ids + n, want, (size_t)nwant * 4u);
    n += nwant;
    memset(out, 0, sizeof out);
    memcpy(out, ids, (size_t)n * 4u);
    span = n > count ? n : count;
    if (!ApiWr(at, out, (size_t)span * 4u)) return 0;
    if (!ApiWr(at + 0x80, &n, 4u)) return 0;
    return 1;
}

static void ApplyRanges(void)
{
    Range ranges[MAX_RANGES];
    int tail = 1;
    int n;
    int ri;
    int wrote = 0;
    int alive = 0;
    int beyond = 0;
    static ULONGLONG last_wrote_log;
    static ULONGLONG last_status;
    ULONGLONG now;
    n = CopyRanges(ranges, &tail);
    if (n <= 0) return;

    /* Eight modifier slots is the layout this build's probe confirmed. A few planets already
     * carry a 9th id; that space is not written. Room is made by dropping a marker id instead. */
    for (uint32_t i = 0; i < ranges[0].count; i++) {
        uint32_t w[REC_WORDS];
        if (!ApiRd(ranges[0].start + (uintptr_t)i * REC, w, REC)) continue;
        if (RecOk(w, tail, 1) && w[32] > 8u) beyond++;
    }
    {
        static int said_beyond;
        if (beyond > 0 && !said_beyond) {
            said_beyond = 1;
            Log("%d planet record(s) already have more than 8 modifiers; those are left as they are", beyond);
        }
    }

    for (ri = 0; ri < n; ri++) {
        uint32_t i;
        uint32_t valid = 0;
        uint32_t have = 0;
        int anchor = 0;
        const int wide = 0;
        for (i = 0; i < ranges[ri].count; i++) {
            uint32_t w[REC_WORDS];
            uintptr_t at = ranges[ri].start + (uintptr_t)i * REC;
            if (!ApiRd(at, w, REC) || !RecOk(w, tail, wide)) continue;
            valid++;
            if (HasId(w, MODIFIER, w[32]) && HasId(w, MARKER, w[32])) have++;
            if (!anchor && w[0] != 0 && w[32] >= 2u && IsPair(w[0], w[1])) anchor = 1;
        }
        if (!anchor || valid < MIN_RECORDS) {
            Log("planet table at %llx no longer checks out (%u of %u records, anchor %s): searching again",
                (unsigned long long)ranges[ri].start, valid, ranges[ri].count, anchor ? "present" : "missing");
            RequestRescan();
            return;
        }
        alive++;
        if (have >= valid) continue;
        for (i = 0; i < ranges[ri].count; i++) {
            uint32_t w[REC_WORDS];
            uintptr_t at = ranges[ri].start + (uintptr_t)i * REC;
            if (!ApiRd(at, w, REC) || !RecOk(w, tail, wide)) continue;
            if (w[32] > 8u) continue;
            if (HasId(w, MODIFIER, w[32]) && HasId(w, MARKER, w[32])) continue;
            wrote += WriteModifier(at, w, 8u);
        }
    }

    now = GetTickCount64();
    if (wrote > 0 && (last_wrote_log == 0 || now - last_wrote_log > 10000)) {
        last_wrote_log = now;
        Log("modifier %u and map tag %u written into %d planet record(s) across %d table copy(ies)", MODIFIER, MARKER, wrote, alive);
    }
    if (alive > 0 && (last_status == 0 || now - last_status > 120000)) {
        last_status = now;
        Log("status: %d planet table copy(ies), 8 modifier slots, %d id(s) removed to make room", alive, g_removed);
    }
}

/* SEAF template: 6,6,6, then 12,18, then difficulty factors 0.25,0.25,0.5,1,1, admission 10,18,
 * and 1.6 four times at +80. The four written numbers are the 12, the 18, the 10 and the 18. */
static uint8_t g_head[40];
static uint8_t g_tailb[16];
static int g_sig;

static void InitSig(void)
{
    uint32_t u[5] = {6u, 6u, 6u, 12u, 18u};
    float f[5] = {0.25f, 0.25f, 0.5f, 1.0f, 1.0f};
    float b[4] = {1.6f, 1.6f, 1.6f, 1.6f};
    memcpy(g_head, u, 20);
    memcpy(g_head + 20, f, 20);
    memcpy(g_tailb, b, 16);
    g_sig = 1;
}

static int TemplateAt(const uint8_t* p)
{
    uint32_t a;
    uint32_t b;
    if (!g_sig) InitSig();
    if (memcmp(p, g_head, 40) != 0) return 0;
    if (memcmp(p + 80, g_tailb, 16) != 0) return 0;
    memcpy(&a, p + 40, 4);
    memcpy(&b, p + 44, 4);
    return a == 10u && b == 18u;
}

static uint8_t g_chunk[0x40000 + 96];

static int ScanProtect(DWORD protect, uintptr_t* hits, int max_hits)
{
    MEMORY_BASIC_INFORMATION mbi;
    uintptr_t addr = 0x10000;
    int n = 0;
    while (!WorkerStopped() && n < max_hits && addr < 0x7ffffffe0000ULL && VirtualQuery((void*)addr, &mbi, sizeof mbi) == sizeof mbi) {
        uintptr_t base = (uintptr_t)mbi.BaseAddress;
        uintptr_t end = base + mbi.RegionSize;
        DWORD p = mbi.Protect;
        if (mbi.RegionSize == 0 || end <= addr) {
            addr += 0x10000;
            continue;
        }
            if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && !(p & PAGE_GUARD) && (p & 0xFFu) == protect &&
            mbi.RegionSize >= 96 && mbi.RegionSize <= 0x8000000ULL) {
            uintptr_t pos = base;
            while (!WorkerStopped() && pos < end && n < max_hits) {
                size_t room = (size_t)(end - pos);
                size_t take = room > 0x40000 ? (size_t)0x40000 : room;
                size_t extra = 0;
                size_t gotn;
                size_t i;
                if (room > take) {
                    extra = room - take;
                    if (extra > 96) extra = 96;
                }
                gotn = take + extra;
                if (gotn < 96) break;
                if (!Rd(pos, g_chunk, gotn)) break;
                for (i = 0; i + 96 <= gotn && i < take && n < max_hits; i += 4) {
                    if (TemplateAt(g_chunk + i)) hits[n++] = pos + i;
                }
                if (take >= room) break;
                pos += take;
            }
        }
        addr = end;
    }
    return n;
}

static uintptr_t FindTemplate(int allow_write)
{
    uintptr_t hits[2];
    int n = ScanProtect(PAGE_READONLY, hits, 2);
    if (n == 1) return hits[0];
    if (n > 1) return 1; /* more than one: caller treats any value below 0x10000 except 0 as "refuse" */
    if (!allow_write) return 0;
    n = ScanProtect(PAGE_READWRITE, hits, 2);
    if (n == 1) return hits[0];
    if (n > 1) return 1;
    return 0;
}

static int g_applied_step = 0;
static int g_applied_gate_closed = 0;
static uint32_t g_applied_vals[4] = {12u, 18u, 10u, 18u};

static void HeavyResetTemplateState(void)
{
    g_applied_step = 0;
    g_applied_gate_closed = 0;
    g_applied_vals[0] = 12u;
    g_applied_vals[1] = 18u;
    g_applied_vals[2] = 10u;
    g_applied_vals[3] = 18u;
}

static int TemplateFramingMatches(const uint8_t* p)
{
    if (!g_sig) InitSig();
    if (memcmp(p, g_head, 12) != 0) return 0;
    if (memcmp(p + 20, g_head + 20, 20) != 0) return 0;
    if (memcmp(p + 80, g_tailb, 16) != 0) return 0;
    return 1;
}

/* Giving up on the template (g_squad 3) must not leave this mod's numbers in it: a gate left at 0/0, 0/0 would keep
 * the game's own SEAF drops off until the game is restarted. Every field still holding the number this mod last
 * wrote goes back to the native 12/18, 10/18 by compare-and-swap; a number this mod did not write is never replaced.
 * Called before g_squad latches to 3, and again (retry, at most every 2 s) from the ship and on losing the host role
 * for as long as one of this mod's numbers is still there. Returns 1 once none is. */
static int RestoreNativeTemplate(uintptr_t at, int retry)
{
    static const uint32_t expect[4] = {12u, 18u, 10u, 18u};
    static const uintptr_t OFFS[4] = {12u, 16u, 40u, 44u};
    static ULONGLONG next_try;
    uint8_t raw[96];
    uint32_t ours[4];
    int i, wrote = 0, left = 0;

    EnterCriticalSection(&g_lock);
    memcpy(ours, g_applied_vals, sizeof ours);
    LeaveCriticalSection(&g_lock);
    if (memcmp(ours, expect, sizeof ours) == 0) return 1;
    if (retry) {
        ULONGLONG now = HeavyNowMs();
        if (now < next_try) return 0;
        next_try = now + 2000u;
    }
    if (!ApiRd(at, raw, 96) || !TemplateFramingMatches(raw)) return 0;
    for (i = 0; i < 4; i++) {
        uint32_t held;
        memcpy(&held, raw + OFFS[i], 4);
        if (held == expect[i] || held != ours[i]) continue; /* native already, or not this mod's number */
        if (g_api->write_u32_if != NULL && g_api->write_u32_if(g_mod, at + OFFS[i], held, expect[i]) == 0) wrote++;
        else left++;
    }
    if (!left) {
        EnterCriticalSection(&g_lock);
        HeavyResetTemplateState();
        LeaveCriticalSection(&g_lock);
    }
    if (wrote && !left) {
        Log("SEAF cap given up: native defaults 12/18, admission 10/18 put back (template %llx)", (unsigned long long)at);
    } else if (!retry && left) {
        Log("SEAF cap given up: %d of this mod's number(s) could not be put back yet (template %llx); retried from the ship",
            left, (unsigned long long)at);
    }
    return !left;
}

static void SyncTemplateState(uintptr_t at, int want_step, int block_native, int cap_single_shuttle)
{
    uint8_t raw[96];
    uint32_t want_add;
    static const uint32_t expect[4] = {12u, 18u, 10u, 18u};
    uint32_t want_vals[4];
    uint32_t prev_vals[4];
    uint32_t gotv[4];
    static const uintptr_t OFFS[4] = {12u, 16u, 40u, 44u};
    int i;
    int matches_prev = 1;
    int matches_want = 1;
    int is_stock_want;

    if (want_step < 0) want_step = 0;
    if (want_step > 5) want_step = 5;
    block_native = block_native ? 1 : 0;
    cap_single_shuttle = cap_single_shuttle ? 1 : 0;

    want_add = (uint32_t)want_step * 6u;
    if (block_native) {
        /* Zero BOTH per_drop OFFS[0..1] and admission OFFS[2..3] whenever gated OR Constant drops is active
         * so native modifier 1401 can never queue a multi-Pelican wave burst! */
        want_vals[0] = 0u;
        want_vals[1] = 0u;
        want_vals[2] = 0u;
        want_vals[3] = 0u;
    } else if (cap_single_shuttle || want_step > 0) {
        /* Cap native per_drop OFFS[0..1] to <= 6/6 (1 shuttle per native wave) while scaling admission. */
        want_vals[0] = 6u;
        want_vals[1] = 6u;
        want_vals[2] = expect[2] + want_add;
        want_vals[3] = expect[3] + want_add;
    } else {
        want_vals[0] = expect[0];
        want_vals[1] = expect[1];
        want_vals[2] = expect[2];
        want_vals[3] = expect[3];
    }
    is_stock_want = (memcmp(want_vals, expect, sizeof expect) == 0);

    EnterCriticalSection(&g_lock);
    memcpy(prev_vals, g_applied_vals, sizeof prev_vals);
    int cur_squad = g_squad;
    LeaveCriticalSection(&g_lock);

    if (memcmp(want_vals, prev_vals, sizeof want_vals) == 0 &&
        ((is_stock_want && cur_squad == 1) || (!is_stock_want && cur_squad == 2)))
        return;

    int rd_ok = ApiRd(at, raw, 96);
    if (!rd_ok || !TemplateFramingMatches(raw)) {
        Log(!rd_ok
                ? "SEAF cap not changed: the template at %llx could not be read"
                : "SEAF cap not changed: the template at %llx does not match the game's framing bytes",
            (unsigned long long)at);
        EnterCriticalSection(&g_lock);
        g_squad = 3;
        if (!rd_ok) {
            if (g_tpl != at || memcmp(g_applied_vals, expect, sizeof expect) == 0) {
                g_tpl = 0;
                HeavyResetTemplateState();
            }
        } else {
            g_tpl = 0;
            if (memcmp(g_applied_vals, expect, sizeof expect) == 0) {
                HeavyResetTemplateState();
            }
        }
        LeaveCriticalSection(&g_lock);
        return;
    }

    for (i = 0; i < 4; i++) {
        memcpy(&gotv[i], raw + OFFS[i], 4);
        if (gotv[i] != prev_vals[i]) matches_prev = 0;
        if (gotv[i] != want_vals[i]) matches_want = 0;
    }

    if (matches_want) {
        EnterCriticalSection(&g_lock);
        g_applied_step = want_step;
        g_applied_gate_closed = block_native;
        memcpy(g_applied_vals, want_vals, sizeof g_applied_vals);
        g_squad = is_stock_want ? 1 : 2;
        LeaveCriticalSection(&g_lock);
        return;
    }

    if (!matches_prev) {
        Log("SEAF cap left alone: template %llx holds %u,%u / %u,%u, not expected %u,%u / %u,%u",
            (unsigned long long)at, gotv[0], gotv[1], gotv[2], gotv[3],
            prev_vals[0], prev_vals[1], prev_vals[2], prev_vals[3]);
        RestoreNativeTemplate(at, 0);
        EnterCriticalSection(&g_lock);
        g_squad = 3;
        LeaveCriticalSection(&g_lock);
        return;
    }

    for (i = 0; i < 4; i++) {
        if (gotv[i] == want_vals[i]) continue;
        if (g_api->write_u32_if == NULL ||
            g_api->write_u32_if(g_mod, at + OFFS[i], gotv[i], want_vals[i]) != 0) {
            int j;
            Log("SEAF cap: write %u at template+%u did not apply", want_vals[i], (unsigned)OFFS[i]);
            /* The fields written so far are this mod's as much as the earlier ones: all of them go back to the
             * native numbers (not to the earlier ones, which may be a closed gate) before giving up. */
            EnterCriticalSection(&g_lock);
            for (j = 0; j < i; j++) g_applied_vals[j] = want_vals[j];
            LeaveCriticalSection(&g_lock);
            RestoreNativeTemplate(at, 0);
            EnterCriticalSection(&g_lock);
            g_squad = 3;
            LeaveCriticalSection(&g_lock);
            return;
        }
    }

    EnterCriticalSection(&g_lock);
    g_applied_step = want_step;
    g_applied_gate_closed = block_native;
    memcpy(g_applied_vals, want_vals, sizeof g_applied_vals);
    g_squad = is_stock_want ? 1 : 2;
    LeaveCriticalSection(&g_lock);

    if (is_stock_want) {
        Log("SEAF cap restored to native defaults 12/18, admission 10/18 (template %llx)", (unsigned long long)at);
    } else if (block_native) {
        Log("SEAF native template gated to per_drop 0/0, admission 0/0 (template %llx) to protect <1,024 GwNav::Bot pool",
            (unsigned long long)at);
    } else {
        Log("SEAF cap configured (step=%d): per drop %u/%u (1-shuttle cap), admission %u/%u (template %llx)",
            want_step, want_vals[0], want_vals[1], want_vals[2], want_vals[3], (unsigned long long)at);
    }
}

static void SyncTemplateForStep(uintptr_t at, int want_step)
{
    SyncTemplateState(at, want_step, 0, want_step > 0 ? 1 : 0);
}

static int WorkerStopped(void)
{
    return InterlockedCompareExchange(&g_worker_stop, 0, 0) != 0;
}

static void SignalWorkerStop(void)
{
    InterlockedExchange(&g_worker_stop, 1);
    HANDLE ev = (HANDLE)InterlockedCompareExchangePointer(&g_worker_stop_event, NULL, NULL);
    if (ev != NULL) {
        SetEvent(ev);
    }
}

static int SleepWorkerMs(DWORD total_ms)
{
    if (WorkerStopped()) return 1;
    HANDLE ev = (HANDLE)InterlockedCompareExchangePointer(&g_worker_stop_event, NULL, NULL);
    if (ev != NULL) {
        DWORD rc = WaitForSingleObject(ev, total_ms);
        return (rc == WAIT_OBJECT_0) || WorkerStopped();
    }
    DWORD waited = 0;
    while (waited < total_ms) {
        if (WorkerStopped()) return 1;
        DWORD slice = (total_ms - waited > 100u) ? 100u : (total_ms - waited);
        Sleep(slice);
        waited += slice;
    }
    return WorkerStopped();
}

#ifdef HEAVY_SEAF_UNIT_TEST
static unsigned g_test_worker_table_scans = 0u;
static unsigned g_test_worker_template_scans = 0u;
#endif

/* Runs a single non-sleeping iteration of Worker's scan/apply logic.
 * Returns: 0 = paused (mission flow / HF_STATE_PREPARE_SHIP), 1 = idle (already resolved), 2 = table miss backoff, 3 = worked. */
static int HeavyWorkerStepOnce(int* io_misses)
{
    int need;
    int squad;
    int tries;
    int range_count;
    uintptr_t tpl;
    if (WorkerStopped() || HeavyShouldPauseWorkerScans()) {
        return 0;
    }
    EnterCriticalSection(&g_lock);
    range_count = g_range_count;
    need = g_rescan || range_count == 0;
    squad = g_squad;
    tries = g_squad_tries;
    tpl = g_tpl;
    LeaveCriticalSection(&g_lock);

    /* H6.2: Once both planet table ranges and SEAF template are resolved (!need && range_count > 0 && tpl != 0),
     * never perform background VirtualQuery/ReadProcessMemory heap sweeps again. */
    if (!need && range_count > 0 && tpl != 0) {
        if (!g_on_game && !WorkerStopped()) {
            ApplyRanges();
            if (!WorkerStopped() && (squad == 1 || squad == 2) && tpl > 0x10000) {
                SyncTemplateForStep(tpl, HeavyIsHostOrSolo() ? SquadStepForDifficulty(0) : 0);
            }
        }
        return 1;
    }

    if (need) {
        Range found[MAX_RANGES];
        int tail = 1;
#ifdef HEAVY_SEAF_UNIT_TEST
        ++g_test_worker_table_scans;
#endif
        int n = SearchTables(found, MAX_RANGES, &tail);
        if (WorkerStopped()) return 0;
        if (n > 0) {
            int i;
            if (io_misses) *io_misses = 0;
            Publish(found, n, tail);
            Log("planet table: %d copy(ies), record check %s", n, tail ? "strict" : "without the trailing-data requirement");
            for (i = 0; i < n; i++) {
                Log("  copy %d at %llx, %u records", i + 1, (unsigned long long)found[i].start, found[i].count);
            }
        } else {
            int m = io_misses ? ++(*io_misses) : 1;
            if (m == 1 || (m % 4) == 0) {
                Log("planet table not found yet (try %d). Nothing is written until a table checks out.", m);
            }
            return 2;
        }
    }

    if (WorkerStopped()) return 0;
    if (!g_on_game) ApplyRanges();
    if (WorkerStopped()) return 0;

    if (squad == 0 && tpl == 0 && GetTickCount64() >= g_next_squad) {
        int late = tries >= 4;
#ifdef HEAVY_SEAF_UNIT_TEST
        ++g_test_worker_template_scans;
#endif
        uintptr_t at = FindTemplate(late);
        if (WorkerStopped()) return 0;
        g_next_squad = GetTickCount64() + 15000;
        EnterCriticalSection(&g_lock);
        if (g_squad == 0 && g_tpl == 0) {
            if (at > 0x10000) {
                g_tpl = at;
                g_squad = 1;
                HeavyResetTemplateState();
                Log("SEAF template found at %llx", (unsigned long long)at);
            } else if (at == 1) {
                g_squad = 3;
                Log("SEAF cap not changed: more than one SEAF template was found");
            } else {
                g_squad_tries++;
                if (g_squad_tries == 1 || g_squad_tries == 4) {
                    Log("SEAF template not found yet (try %d)", g_squad_tries);
                }
                if (g_squad_tries >= 12) {
                    g_squad = 3;
                    Log("SEAF cap not changed: the SEAF template was not found");
                }
            }
        }
        LeaveCriticalSection(&g_lock);
    } else if ((squad == 1 || squad == 2) && tpl > 0x10000 && g_on_game == 0) {
        SyncTemplateForStep(tpl, HeavyIsHostOrSolo() ? SquadStepForDifficulty(0) : 0);
    }
    return 3;
}

static DWORD WINAPI Worker(LPVOID unused)
{
    int misses = 0;
    (void)unused;
    if (SleepWorkerMs(5000)) return 0;
    while (!WorkerStopped()) {
        int step = HeavyWorkerStepOnce(&misses);
        if (step == 0) {
            /* Pause VirtualQuery/ReadProcessMemory heap scans during mission flow & HF_STATE_PREPARE_SHIP. */
            if (SleepWorkerMs(2000)) return 0;
            continue;
        }
        if (step == 2) {
            if (SleepWorkerMs(13000)) return 0;
        }
        if (SleepWorkerMs(2000)) return 0;
    }
    return 0;
}

/* The mission director on this build (game.dll+0x3326d10). Its tag list is what starts the SEAF
 * logic; the roster at +0x4fd78 is the squad that logic spawns. HellForge never fills either,
 * because it has no effect definition at mission setup. The squad definition and role table are
 * the game's own, checked before anything is written. */
#define DIRECTOR_RVA 0x3326d10u
#define SEAF_TAG 0xba586f51u
#define SEAF_DEF_RVA 0x32d4d10u
#define SEAF_ROLE_RVA 0x32d4e40u

static int SquadEntry(uintptr_t game, unsigned char* entry)
{
    unsigned char def[0x118];
    uint32_t rows = 0;
    uint32_t mark = 0;
    uintptr_t at = game + SEAF_DEF_RVA;
    float one = 1.0f;
    int i;
    if (!ApiRd(at, def, sizeof def)) return 0;
    memcpy(&mark, def + 0x60, 4);
    if (mark != SEAF_TAG) return 0;
    for (i = 0; i < 8; i++) {
        uint32_t role = 0;
        uint32_t troopers = 0;
        int found = 0;
        int r;
        memcpy(&role, def + i * 12, 4);
        memcpy(&troopers, def + i * 12 + 4, 4);
        if (role == 0) continue;
        if (troopers == 0 || troopers > 12) return 0;
        for (r = 0; r < 24 && !found; r++) {
            uint32_t rrole = 0;
            uint32_t rtag = 0;
            if (!ApiRd(game + SEAF_ROLE_RVA + (uintptr_t)r * 128u, &rrole, 4)) continue;
            if (!ApiRd(game + SEAF_ROLE_RVA + (uintptr_t)r * 128u + 0x58u, &rtag, 4)) continue;
            if (rrole == role && rtag == SEAF_TAG) found = 1;
        }
        if (!found) return 0;
        rows++;
    }
    if (rows == 0) return 0;
    memset(entry, 0, 0xd8);
    memcpy(entry, def, 0x60);
    memcpy(entry + 0x60, &rows, 4);
    memcpy(entry + 0xa8, &at, 8);
    memcpy(entry + 0xb0, def + 0x100, 8);
    memcpy(entry + 0xb8, def + 0xfc, 4);
    memcpy(entry + 0xc0, &one, 4);
    memcpy(entry + 0xc4, def + 0x108, 12);
    return 1;
}

static int ArmMission(void)
{
    uintptr_t game;
    uintptr_t ai = 0;
    uint32_t count = 0;
    uint32_t tcount = 0;
    uint32_t tags[16];
    uint32_t i;
    int have = 0;
    unsigned char entry[0xd8];
    game = g_api->module_base("game.dll", NULL);
    if (game == 0 || !ApiRd(game + DIRECTOR_RVA, &ai, 8) || ai < 0x10000) {
        Log("mission: the director is not ready yet");
        return 0;
    }
    if (!ApiRd(ai + 0x518acu, &count, 4) || count > 32u || !ApiRd(ai + 0x51914u, &tcount, 4) || tcount > 16u || !ApiRd(ai + 0x518d4u, tags, sizeof tags)) {
        Log("mission: the director at %llx does not have the expected roster", (unsigned long long)ai);
        return 1;
    }
    for (i = 0; i < tcount; i++) if (tags[i] == SEAF_TAG) have = 1;
    Log("mission: director %llx, %u tag(s), SEAF tag %s, squad roster %u", (unsigned long long)ai, tcount, have ? "present" : "absent", count);
    if (count == 0) {
        if (!SquadEntry(game, entry)) {
            Log("mission: the game's SEAF squad definition did not check out; the roster was left empty");
            return 1;
        }
        count = 1;
        if (!ApiWr(ai + 0x4fd78u, entry, sizeof entry) || !ApiWr(ai + 0x518acu, &count, 4)) {
            Log("mission: could not fill the SEAF roster");
            return 1;
        }
        Log("mission: SEAF squad roster filled from the game's own definition");
    }
    if (!have) {
        uint32_t tag = SEAF_TAG;
        uint32_t n = tcount + 1u;
        if (tcount >= 16u) { Log("mission: the tag list is full; the SEAF tag was not added"); return 1; }
        if (!ApiWr(ai + 0x518d4u + tcount * 4u, &tag, 4) || !ApiWr(ai + 0x51914u, &n, 4)) {
            Log("mission: could not add the SEAF tag");
            return 1;
        }
        Log("mission: SEAF tag added to the director");
    }
    return 1;
}

/* One SEAF shuttle beside the local player, through the game's own SEAF delivery (stratagem 116).
 * The route is the one checked on this build: site search game.dll+0x6a8f00, dispatcher game.dll+0x6abdb0.
 * Both are checked by their first bytes, and the call is refused when the squad roster is empty. */
static int CodeIs(uintptr_t at, const unsigned char* expect, size_t n)
{
    unsigned char b[64];
    return n <= sizeof b && ApiRd(at, b, n) && memcmp(b, expect, n) == 0;
}

static int MapFind(uintptr_t table, uint32_t buckets, uint32_t empty, uint32_t mult, uint32_t key, uint32_t* index)
{
    uint32_t n;
    if (table == 0 || buckets == 0 || buckets > 65536u || (buckets & (buckets - 1u)) != 0) return 0;
    for (n = 0; n < buckets; n++) {
        uint32_t pair[2];
        if (!ApiRd(table + (uintptr_t)((key * mult + n) & (buckets - 1u)) * 8u, pair, 8)) return 0;
        if (pair[0] == key) { *index = pair[1]; return pair[1] != 0xffffffffu; }
        if (pair[0] == empty) return 0;
    }
    return 0;
}

static int Finite3(const float* p)
{
    int i;
    for (i = 0; i < 3; i++) if (p[i] != p[i] || p[i] > 99900.0f || p[i] < -99900.0f) return 0;
    return 1;
}

/* The source mod registers the four squad call-ins but cannot deliver them on this build (its
 * game-thread subscription is refused), so its stratagem types are captured here and the
 * delivery is done by this mod. */
static void FindSupportSquads(HfMod* mod)
{
    uint32_t i;
    if (g_support_scanned || g_api->version < 7 || g_api->content == NULL) return;
    g_support_scanned = 1;
    for (i = 0; i < 4096; i++) {
        HfContent item;
        uint32_t n;
        memset(&item, 0, sizeof item);
        item.size = (uint32_t)sizeof item;
        if (!g_api->content(mod, i, &item)) break;
        if (item.kind != HF_KIND_STRATAGEM || item.mod == NULL || item.name == NULL || strcmp(item.mod, SUPPORT_MOD_ID) != 0) continue;
        for (n = 0; n < 4; n++) {
            if (strcmp(item.name, SUPPORT_NAMES[n]) != 0) continue;
            if (g_support_types[n] == 0) {
                if (item.id == 0 || item.id > 0xffffffffull) break;
                g_support_types[n] = (uint32_t)item.id;
                g_support_count++;
            }
            break;
        }
    }
    g_rng ^= (uint32_t)GetTickCount64();
    if (g_rng == 0) g_rng = 0x6d2b79f5u;
    Log("Optional squad beacon registrations: %s (%u of 4 squad call-ins detected)", g_support_count == 4 ? "loaded" : "missing or incomplete", g_support_count);
}


/* Independent ordinals for the current automatic squad and accepted manual
 * follow-up. Service is serialized. A manual search that used its allowance
 * owns the entire turn, even when it found no legal site. */
static HeavySiteCursor g_wave_plan;
static HeavySiteCursor g_manual_plan;

// One scheduling hint for the next automatic leader only. No terrain,
// coordinates or engine objects survive. All candidate points remain available.
struct HeavyLeadTiming {
    uint32_t owner, character;
    unsigned ordinal;
};
static HeavyLeadTiming g_lead_timing;

// Only the immediately following two-shuttle wave may use this hint.
// No position or terrain result survives. A leader never changes order.
struct HeavyFollowTiming {
    uint32_t owner, character;
    bool learned, led;
};
static HeavyFollowTiming g_follow_timing;

static void HeavyForgetFollowTiming()
{
    g_follow_timing = {};
    g_wave_plan.follow_prefix = false;
    // Do not undo an order change after the neighbour was visited.
    if (g_wave_plan.early_follow_base && g_wave_plan.next == 1u) {
        g_wave_plan.early_follow_base = false;
        g_wave_plan.regular_at = 0;
    }
}

static void HeavyResetWaveSearch()
{
    g_wave_plan.Clear();
    g_lead_timing = {};
    g_follow_timing = {};
}

// MoveObject can observe a mission boundary from outside the game thread.
static std::atomic<uint64_t> g_wave_epoch{0};
static bool HeavySiteCanContinue(bool manual, int squad);
static bool HeavySiteSearchBusy;

static uint32_t WaveCallTypeFor(int support_squads, uint32_t pending_type = 0u)
{
    if (!support_squads) return 116u;
    if (!heavy_seaf_squads_ready()) return 116u;
    if (!heavy_seaf_squads_can_spawn()) {
        if (!g_custom_cap_waiting) { g_custom_cap_waiting = 1; Log("custom SEAF limit reached, wave waiting for six of 18 troop slots"); }
        return CUSTOM_SQUAD_WAIT;
    }
    g_custom_cap_waiting = 0;
    if (pending_type >= CUSTOM_SQUAD_BASE && pending_type < CUSTOM_SQUAD_BASE + 4u) return pending_type;
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return CUSTOM_SQUAD_BASE + (g_rng % 4u);
}

static float g_wave_site[6][3];
static int g_wave_sites;
/* A synchronous throw sees the usual occupied slot while its caller's
 * custom queue admission is in progress. No site is committed yet. */
static bool g_custom_site_pending;

/* The shared site list is bounded and rotates with automatic waves.
 * A manual wave has two follow-ups. Keep its beacon and the first
 * accepted follow-up protected even if its shared entries rotate out. */
static float g_manual_landing[3];
static bool g_manual_landing_valid;

static int FarFromWave(const float* g, const float* beacon, const float* host)
{
    // A valid site can put the shuttle hull between the stationary host and
    // camera. Check the returned site, not the (possibly offset) search ring.
    const float hx = g[0] - host[0], hy = g[1] - host[1];
    if (hx * hx + hy * hy < HeavyLandingRadius * HeavyLandingRadius) return 0;
    if (beacon) {
        const float dx = g[0] - beacon[0], dy = g[1] - beacon[1];
        if (dx * dx + dy * dy < 400.0f) return 0;
        if (g_manual_landing_valid) {
            const float x = g[0] - g_manual_landing[0], y = g[1] - g_manual_landing[1];
            if (x * x + y * y < 400.0f) return 0;
        }
    }
    int i;
    for (i = 0; i < g_wave_sites; i++) {
        float dx = g[0] - g_wave_site[i][0];
        float dy = g[1] - g_wave_site[i][1];
        if (dx * dx + dy * dy < 400.0f) return 0;
    }
    return 1;
}

#include "clonedivers_em_layout.h"
#include "steer/core.h"

static steer::Engine brain;
static bool steering_busy;
static uint64_t steering_epoch;

static double SteeringClock() {
    const auto ticks = HeavyNowQpc();
    return ticks ? double(ticks) / g_qpc_freq : 0;
}

static bool SteeringWrite(uintptr_t at, const void* data, size_t size) {
    uint64_t check = 0;
    MEMORY_BASIC_INFORMATION region{};
    return !WorkerStopped() && steering_epoch == g_wave_epoch && size <= sizeof check &&
        VirtualQuery((void*)at, &region, sizeof region) == sizeof region &&
        region.Type == MEM_PRIVATE && region.State == MEM_COMMIT && region.Protect == PAGE_READWRITE &&
        region.RegionSize - (at - (uintptr_t)region.BaseAddress) >= size &&
        ApiWr(at, data, size) && ApiRd(at, &check, size) && !memcmp(data, &check, size);
}

static void SteeringInit(uintptr_t game) {
    using namespace steer::layout;
    uintptr_t exe = g_api->module_base("helldivers2.exe", nullptr);
    auto matches = [](uintptr_t base, uint32_t stamp, uint32_t image) {
        uint32_t pe = 0, head[21]{};
        return base && ApiRd(base + 60, &pe, 4) && pe < 4096 && ApiRd(base + pe, head, sizeof head) &&
               head[0] == 0x4550 && head[2] == stamp && head[20] == image;
    };
    if (!matches(game, game_stamp, game_image) || !matches(exe, exe_stamp, exe_image)) {
        Log("STEER: module stamps differ from 25480438, disabled");
        return;
    }
    auto em = cd_em_resolve_hf(game, g_api->read);
    brain.start({
        [](uintptr_t at, void* out, size_t n) { return ApiRd(at, out, n) != 0; },
        SteeringWrite, [](const char* message) { Log("%s", message); },
        [](uint32_t id) { int role = heavy_pool_role(id); return role ? role : heavy_delivery_role(id); },
        SteeringClock
    }, {game, exe, em.records_offset, em.bounded_capacity});
    Log("STEER: build 25480438, %u entity rows", em.bounded_capacity);
}

static void SteeringTick(bool active) {
    if (!brain.cfg.game || steering_busy || WorkerStopped()) return;
    steering_busy = true;
    try {
        // Never follow a saved address into a different mission, even on same-frame re-entry.
        if (steering_epoch != g_wave_epoch) brain.leave(false);
        steering_epoch = g_wave_epoch;
        bool smart = OptionsSmarterSeaf() != 0, hunters = OptionsTankHunters() != 0;
        if (smart != brain.cfg.smart || hunters != brain.cfg.hunters) {
            if (brain.in_mission) brain.leave(true);
            brain.cfg.smart = smart;
            brain.cfg.hunters = hunters;
        }
        brain.update(SteeringClock(), active);
    } catch (...) {
        brain.leave(true);
        brain.cfg.game = 0;
        Log("STEER: disabled after update failure");
    }
    steering_busy = false;
}

/* Stingray MurmurHash64A (seed 0) so SEAF soldier entity hashes resolve offline & at runtime. */
static uint64_t HeavyMurmur64A(const char* text)
{
    const uint64_t mult = 0xc6a4a7935bd1e995ULL;
    const unsigned shift = 47u;
    const uint8_t* data = (const uint8_t*)text;
    size_t len = text ? strlen(text) : 0u;
    uint64_t h = (uint64_t)len * mult;
    size_t nblocks = len / 8u;
    for (size_t i = 0; i < nblocks; ++i) {
        uint64_t k = 0ULL;
        memcpy(&k, data + i * 8u, 8u);
        k *= mult;
        k ^= k >> shift;
        k *= mult;
        h = (h ^ k) * mult;
    }
    const uint8_t* tail = data + nblocks * 8u;
    uint64_t rem = 0ULL;
    for (size_t r = len & 7u; r > 0u; --r) {
        rem = (rem << 8u) | (uint64_t)tail[r - 1u];
    }
    if ((len & 7u) != 0u) {
        h = (h ^ rem) * mult;
    }
    h ^= h >> shift;
    h *= mult;
    h ^= h >> shift;
    return h;
}

static uint64_t g_seaf_soldier_hashes[11];
static int g_seaf_soldier_hashes_ready;

static void HeavyEnsureSeafSoldierHashes(void)
{
    static const char* const kPaths[11] = {
        "content/fac_super_earth/cha_seaf/cha_battlefront_seaf",
        "content/fac_super_earth/cha_seaf/cha_battlefront_seaf_2",
        "content/fac_super_earth/cha_seaf/cha_battlefront_seaf_3",
        "content/fac_super_earth/cha_seaf/cha_battlefront_seaf_4",
        "content/fac_super_earth/cha_seaf/cha_battlefront_seaf_leader",
        "content/fac_super_earth/cha_seaf/cha_battlefront_seaf_leader_2",
        "content/fac_super_earth/cha_seaf/cha_battlefront_seaf_medic",
        "content/fac_super_earth/cha_seaf/cha_battlefront_seaf_medic_2",
        "content/fac_super_earth/cha_seaf/cha_battlefront_seaf_medic_3",
        "content/fac_super_earth/cha_seaf/cha_battlefront_seaf_specialist",
        "content/fac_super_earth/cha_seaf/cha_battlefront_seaf_specialist_2",
    };
    if (g_seaf_soldier_hashes_ready) return;
    for (int i = 0; i < 11; ++i) {
        uint64_t h = (g_api && g_api->size >= offsetof(HfApi, resource_hash) + sizeof(g_api->resource_hash) &&
                      g_api->resource_hash != NULL)
                     ? g_api->resource_hash(kPaths[i])
                     : 0ULL;
        g_seaf_soldier_hashes[i] = h ? h : HeavyMurmur64A(kPaths[i]);
    }
    g_seaf_soldier_hashes_ready = 1;
}

static int HeavyIsSeafSoldierResource(uint64_t res)
{
    if (!res) return 0;
    if (!g_seaf_soldier_hashes_ready) HeavyEnsureSeafSoldierHashes();
    for (int i = 0; i < 11; ++i) {
        if (res == g_seaf_soldier_hashes[i]) return 1;
    }
    return 0;
}

/* Sorted known enemy unit resource hashes (matches chaos-invasions policy.h kChaosEnemies[157])
 * so Heavy SEAF counts TRUE walking AI (enemies + SEAF troopers) and never miscounts 700-850 static
 * map props/fabricators/terminals/pickups in EntityManager as GwNav::Bot walking AI. */
static const uint64_t kHeavyEnemyHashes[] = {
    0x0002ba767df856f3ULL, 0x089833d2880d9e06ULL, 0x08e6ffc2474287bdULL, 0x09dfb04b2e578bc3ULL,
    0x09fe0be51a23396cULL, 0x0ab7b92b131c228cULL, 0x0adc9f9173ad8e1dULL, 0x10081acef6163ef6ULL,
    0x137988cea16458f7ULL, 0x16023e554fee830eULL, 0x1897bdd32105d2dcULL, 0x19e18b46ec55d94aULL,
    0x1a7fcdff98c664b0ULL, 0x1b5b9ac4f96b36e5ULL, 0x1e66ee1f6f7fd00eULL, 0x1f0a91729c0004e0ULL,
    0x20b9c7734daead65ULL, 0x215ce160a17be4cdULL, 0x257d805caa7e10c0ULL, 0x262351741c53ff0cULL,
    0x282eb766c1ffa6a1ULL, 0x2a12104f2853ae16ULL, 0x2cf3488c4845f8bdULL, 0x30cf04b2ec8c9bd4ULL,
    0x30f2dee2333f227aULL, 0x31bae74d2f064d8dULL, 0x32541fc4ec7c9cdcULL, 0x32cdeada234fb8dfULL,
    0x33b3e0ce8d179eecULL, 0x36aa99cce5e60146ULL, 0x3aff5fd7d5450b99ULL, 0x3d0e03e2d574e1caULL,
    0x3e0537d606438feaULL, 0x4019623142351cb6ULL, 0x44458a2c52b002fbULL, 0x453fe22c634eb30fULL,
    0x49674794a165eda8ULL, 0x4e342031a9d5c4f9ULL, 0x4e97fb073bdc7a4bULL, 0x51eea86bf6997e4eULL,
    0x52018deb9ab6827eULL, 0x53d8919d7b8abd67ULL, 0x54e107dacf6929cbULL, 0x57eed0eac346cd9dULL,
    0x58b2b86c11369241ULL, 0x5ca832447445c0baULL, 0x5d142c3a73ebc634ULL, 0x6021e22338333d88ULL,
    0x604a794ec45bb820ULL, 0x611ba777783b08a2ULL, 0x63df3d07b7424588ULL, 0x64090088502435ddULL,
    0x64ba5f030b114ec1ULL, 0x672f7da17f3ba34aULL, 0x67dc32dca4f02d33ULL, 0x6b202392f4ab605eULL,
    0x6dab2eadf5d8b692ULL, 0x728421351d440ebcULL, 0x72a83e49ced6db3dULL, 0x746a7f3beda32699ULL,
    0x74e2285c01da4f71ULL, 0x78e1497571012c47ULL, 0x7acb4bd753b71de0ULL, 0x7b48cacdbacb3881ULL,
    0x7ece5304f868f6b3ULL, 0x82a87ad8d595b2baULL, 0x843d18d4b5512b63ULL, 0x856e9710e45e760fULL,
    0x883401af2a98a5f6ULL, 0x8fb47dd28b398cf7ULL, 0x8fc2784308e9ba99ULL, 0x8ff0a839830a7692ULL,
    0x905809a4c28d8a45ULL, 0x9076eeed17fcee35ULL, 0x91ebd77931110afcULL, 0x960b48a421a3faaaULL,
    0x96110f9d6b010e02ULL, 0x9647b00cc3a9d36fULL, 0x965eae5a51acdd4aULL, 0x96ba14c9ebb49ce1ULL,
    0x9926876b2375a1bbULL, 0x9a8a3aae287b230cULL, 0x9d8827fed763650eULL, 0x9e2e17f2ccccafddULL,
    0x9f57782f00e6ed20ULL, 0xa05bd1ec67b3ac4cULL, 0xa1f37bf2a40fbde4ULL, 0xa35207c6f2150806ULL,
    0xa381a11c07d3eb94ULL, 0xa4552f97033392f4ULL, 0xa6a68d8af177f3a1ULL, 0xa71aafd82c6ebc92ULL,
    0xaab438596f5e8fd9ULL, 0xabdb2e2a0479d8caULL, 0xac60e78435098c9dULL, 0xae57fcdb49f74e98ULL,
    0xae63e525853d7044ULL, 0xaeaef7a1851e6c9dULL, 0xaf0f9b3a163787a5ULL, 0xaf8529d541954e88ULL,
    0xb056f8fc74aba02dULL, 0xb2a6fa1e4284c7e6ULL, 0xb4ed319b39f5457bULL, 0xb5dbc0c240c921adULL,
    0xb8580cac32214fc0ULL, 0xb92435fbf60f0748ULL, 0xb940c889d77f8219ULL, 0xbc242702fb46b7e7ULL,
    0xbe39e313a1e46bb9ULL, 0xbe743b2faa3a6e26ULL, 0xc0df2a134bd15ad5ULL, 0xc2b9eb21b06f8378ULL,
    0xc626d2bb495a202dULL, 0xc6449ffd9ea3779cULL, 0xc9bcccb0a54a82a4ULL, 0xcbb1ba3366009c3aULL,
    0xcc188f0c80505c6cULL, 0xcc7022fdd172089bULL, 0xccae5264acd591b7ULL, 0xcd28a27a79be53d5ULL,
    0xd1e990baf22d5a52ULL, 0xd37e8d120d2836e3ULL, 0xd465d9c7f77a07cbULL, 0xd522fd4748d443a5ULL,
    0xd5792f6856b06ba4ULL, 0xd63fcbff0851b7afULL, 0xd8cbc4a807a6d035ULL, 0xd9511e9f6bd62e3fULL,
    0xda40bb347c7447f2ULL, 0xdac7d53fe0749f5fULL, 0xdb90077e76faa025ULL, 0xdb964631be1cf501ULL,
    0xdcf8e74212fbee3bULL, 0xdfbacbd977a948dcULL, 0xe0353177f1329573ULL, 0xe2e62fdd39407fe3ULL,
    0xe44ec9f9b3fe1d2aULL, 0xe683d2ca5618d74aULL, 0xe8f19a0aa958e46dULL, 0xeacee39fa017b495ULL,
    0xef04cb84d097a497ULL, 0xef570293245a17c2ULL, 0xf0b26fa9258128d3ULL, 0xf1610ac48cdc5240ULL,
    0xf196069e7e14c497ULL, 0xf22d027b37bef107ULL, 0xf540ca9d9d4a422eULL, 0xf66d0bad8693779aULL,
    0xf79cd8bb654397dfULL, 0xf8131632aa867107ULL, 0xf8b5a81a86d5d4ebULL, 0xf96257fcae258caaULL,
    0xfb9937035d652c43ULL, 0xfc8dec78be8ab47dULL, 0xfd5247653c897803ULL, 0xfeb484ee972469f7ULL,
    0xff5cc825b9571052ULL
};

static int HeavyIsKnownEnemyResource(uint64_t res)
{
    size_t lo = 0u, hi = sizeof kHeavyEnemyHashes / sizeof kHeavyEnemyHashes[0];
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if (kHeavyEnemyHashes[mid] < res) lo = mid + 1u;
        else hi = mid;
    }
    return (lo < sizeof kHeavyEnemyHashes / sizeof kHeavyEnemyHashes[0] && kHeavyEnemyHashes[lo] == res) ? 1 : 0;
}

/* Proven non-GwNav::Bot resources (corpse wrappers, dismembered limbs, dropships/shuttles, Exosuits, player avatar). */
static int HeavyIsProvenNonWalkingResource(uint64_t res)
{
    switch (res) {
        case 0x62928899DAC02979ULL: /* corpse wrapper A */
        case 0xC6D5AF4610B26661ULL: /* corpse wrapper B */
        case 0x9C311C48F9609212ULL: /* corpse wrapper C */
        case 0xB971B1141E1CBFACULL: /* dismembered part */
        case 0x49674794A165EDA8ULL: /* dismembered part */
        case 0x8FB47DD28B398CF7ULL: /* dismembered part */
        case 0xB8580CAC32214FC0ULL: /* dismembered part */
        case 0x3EC790806D0B0540ULL: /* SEAF Pelican shuttle */
        case 0xA56F9F7E8CD25D04ULL: /* Native modifier-1401 shuttle_dropship_seaf */
        case 0xDB90077E76FAA025ULL: /* Automaton dropship */
        case 0xD84FFC32A6E640A8ULL: /* Automaton dropship alt */
        case 0x74E2285C01DA4F71ULL: /* Illuminate dropship */
        case 0x2AD2E055DAD21F6EULL: /* Illuminate invasion ship */
        case 0xC2D449ECF7FACAB1ULL: /* EXO-49 Emancipator Exosuit (AT-TE vehicle) */
        case 0x79E4B3D2DA5E45E3ULL: /* EXO-45 Patriot Exosuit */
        case 0x058E6DC1D55C0720ULL: /* EXO-45 Patriot Exosuit alt */
        case 0x4D1C334D294DFA97ULL: /* Player avatar */
            return 1;
        default:
            return 0;
    }
}

// Chaos v34 owned_alias_specs.h, in registration order. Resolve for the
// population census only. Combat still requires a known native target.
static uint64_t HeavyWalkingBase(uint64_t res)
{
    switch (res) {
        case 0x00c3ef3a07ff260bULL: return 0x4019623142351cb6ULL; // owned_bots_0
        case 0x1b842496c28542e1ULL: return 0x78e1497571012c47ULL; // owned_squids_0
        case 0x536c147cff9f09e9ULL: return 0x51eea86bf6997e4eULL; // owned_bugs_0
        case 0x455c1fab9b97b7a9ULL: return 0xd8cbc4a807a6d035ULL; // owned_bots_1
        case 0x5cdc279800556284ULL: return 0x0adc9f9173ad8e1dULL; // owned_squids_1
        case 0x096285ed1a0327c7ULL: return 0x72a83e49ced6db3dULL; // owned_bugs_1
        case 0xfcbcbb88efd56aefULL: return 0x2a12104f2853ae16ULL; // owned_bots_2
        case 0x592b5071570df8efULL: return 0x44458a2c52b002fbULL; // owned_squids_2
        case 0x14765c8f42e37dd0ULL: return 0xaab438596f5e8fd9ULL; // owned_bugs_2
        case 0x2d94783eef340833ULL: return 0xa71aafd82c6ebc92ULL; // owned_bots_3
        case 0x37432411764a3727ULL: return 0xda40bb347c7447f2ULL; // owned_squids_3
        case 0x3d32afe2418300a9ULL: return 0xbe39e313a1e46bb9ULL; // owned_bugs_3
        case 0xd0bddb38ddb80d2bULL: return 0xa6a68d8af177f3a1ULL; // owned_bots_4
        case 0x0f457f9704edbd08ULL: return 0x604a794ec45bb820ULL; // owned_squids_4
        case 0x50266045fe378dcaULL: return 0x3d0e03e2d574e1caULL; // owned_bugs_4
        case 0xe35557312e70617fULL: return 0xae63e525853d7044ULL; // owned_bots_5
        case 0xf386801c512958c7ULL: return 0xe8f19a0aa958e46dULL; // owned_squids_5
        case 0x2017c59865c37a84ULL: return 0xa1f37bf2a40fbde4ULL; // owned_bugs_5
        case 0x2f54a057d228eb46ULL: return 0x3e0537d606438feaULL; // owned_bots_6
        case 0x8afbccf6a5001950ULL: return 0x965eae5a51acdd4aULL; // owned_squids_6
        case 0xdad7717f15bcb3aeULL: return 0x1a7fcdff98c664b0ULL; // owned_bugs_6
        case 0x7c42af4f903979a5ULL: return 0x53d8919d7b8abd67ULL; // owned_bots_7
        case 0x51c20abf89e4071eULL: return 0x67dc32dca4f02d33ULL; // owned_squids_7
        case 0x887d4a39cf1efedfULL: return 0xa05bd1ec67b3ac4cULL; // owned_bugs_7
        case 0xa1ff97634889be06ULL: return 0x63df3d07b7424588ULL; // owned_bots_8
        case 0x75c2b774ba531d3bULL: return 0x20b9c7734daead65ULL; // owned_squids_8
        case 0x29f970914108302dULL: return 0x9e2e17f2ccccafddULL; // owned_bugs_8
        case 0x43e16349762ae8e8ULL: return 0xd37e8d120d2836e3ULL; // owned_bots_9
        case 0x237c8d903b4d3344ULL: return 0x453fe22c634eb30fULL; // owned_squids_9
        case 0x4d75dd6332704884ULL: return 0xdcf8e74212fbee3bULL; // owned_bugs_9
        case 0x2a100f2155bd5297ULL: return 0xef570293245a17c2ULL; // owned_bots_10
        case 0xa22c3497e5c1944bULL: return 0x905809a4c28d8a45ULL; // owned_squids_10
        case 0xc464945b941cdea7ULL: return 0xf79cd8bb654397dfULL; // owned_bugs_10
        case 0x6f1f242b8d812964ULL: return 0xbc242702fb46b7e7ULL; // owned_bots_11
        case 0x9b9f34a7d441eee1ULL: return 0xcc188f0c80505c6cULL; // owned_squids_11
        case 0xd8217967af040989ULL: return 0x6b202392f4ab605eULL; // owned_bugs_11
        default: return res;
    }
}

static int HeavyIsWalkingAiResource(uint64_t res)
{
    res = HeavyWalkingBase(res);
    if (!res || HeavyIsProvenNonWalkingResource(res)) return 0;
    return HeavyIsSeafSoldierResource(res) || HeavyIsKnownEnemyResource(res);
}

static inline int HeavyIsShootableSeafLaatResource(uint64_t res);
static uint32_t HeavyCensusHullBit(uint32_t entity, uint64_t resource);

static int HeavyInspectEmAndWalkingAi(uintptr_t game, CdEmLayout* out_layout, uint32_t* out_free_slots,
                                      uint32_t* out_live_em, uint32_t* out_walking_ai, int* out_em_seaf,
                                      uint32_t* out_present_hulls = nullptr)
{
    static uint8_t s_em_desc_buf[CD_EM_MAX_CAPACITY * CD_EM_RECORD_STRIDE];
    uintptr_t factory = 0, desc_base = 0;
    uint32_t invalid = 0xffffffffu;
    uint32_t free_slots = 0u, live_em = 0u, walking_ai = 0u;
    int em_seaf = 0;

    if (out_free_slots) *out_free_slots = 0u;
    if (out_live_em) *out_live_em = 0u;
    if (out_walking_ai) *out_walking_ai = 0u;
    if (out_em_seaf) *out_em_seaf = 0;
    if (out_present_hulls) *out_present_hulls = 0u;

    if (game == 0 || !g_api || !ApiRd(game + 0x346bf98u, &factory, 8) || factory < 0x10000u) return 0;
    if (!ApiRd(game + 0x348456cu, &invalid, 4)) return 0;
    CdEmLayout layout = cd_em_resolve_hf(game, g_api->read);
    desc_base = cd_em_records_base(factory, layout.records_offset);
    if (!desc_base || !ApiRd(desc_base, s_em_desc_buf, (size_t)layout.bounded_capacity * CD_EM_RECORD_STRIDE)) return 0;

    HeavyEnsureSeafSoldierHashes();
    for (uint32_t i = 0; i < layout.bounded_capacity; i++) {
        uint64_t res = 0;
        uint32_t eid = 0;
        const uint8_t* slot = s_em_desc_buf + (size_t)i * CD_EM_RECORD_STRIDE;
        memcpy(&res, slot + 0u, 8);
        memcpy(&eid, slot + 8u, 4);
        if (res == 0ULL || eid == 0u || eid == 0xffffffffu || eid == invalid) {
            ++free_slots;
            continue;
        }
        ++live_em;
        if (out_present_hulls && HeavyIsShootableSeafLaatResource(res))
            *out_present_hulls |= HeavyCensusHullBit(eid, res);
        if (HeavyIsWalkingAiResource(res)) {
            ++walking_ai;
        }
        if (HeavyIsSeafSoldierResource(res)) {
            ++em_seaf;
        }
    }
    if (out_layout) *out_layout = layout;
    if (out_free_slots) *out_free_slots = free_slots;
    if (out_live_em) *out_live_em = live_em;
    if (out_walking_ai) *out_walking_ai = walking_ai;
    if (out_em_seaf) *out_em_seaf = em_seaf;
    return 1;
}

#define HEAVY_PELICAN_CARGO_TROOPS   6
#define HEAVY_PELICAN_INFLIGHT_MS    25000ULL
#define HEAVY_MAX_INFLIGHT_SHUTTLES  16

struct HeavyInflightShuttle {
    uint64_t reservation;
    ULONGLONG admitted_ms;
    ULONGLONG expires_ms;
    uint64_t expected_resource;
    uint32_t bound_entity;
    ULONGLONG bound_spawn_ms;
    int have_expected_anchor;
    int require_admitted_scope;
    float expected_anchor[3];
    int remaining_troops;
};

static HeavyInflightShuttle g_inflight_shuttles[HEAVY_MAX_INFLIGHT_SHUTTLES];
static uint32_t g_inflight_hull_seen_mask = 0u;
static uint32_t g_inflight_seated_seen_mask = 0u;
// Only a bound, matching hull in this census already occupies a descriptor.
static uint32_t HeavyCensusHullBit(uint32_t entity, uint64_t resource)
{
    static_assert(HEAVY_MAX_INFLIGHT_SHUTTLES <= 32);
    for (int i = 0; i < HEAVY_MAX_INFLIGHT_SHUTTLES; ++i) {
        const auto& s = g_inflight_shuttles[i];
        if (s.bound_entity == entity && s.expected_resource == resource) return 1u << i;
    }
    return 0;
}

static int g_inflight_last_living = -1;
static volatile LONG g_in_admitted_1401_spawn_scope = 0;
static float g_last_seaf_landing[3];
static int g_have_last_seaf_landing = 0;

static void HeavyResetStragglers();

static void HeavyClearInflightSeaf(void)
{
    HeavyResetStragglers();
    memset(g_inflight_shuttles, 0, sizeof g_inflight_shuttles);
    g_inflight_hull_seen_mask = 0u;
    g_inflight_seated_seen_mask = 0u;
    g_inflight_last_living = -1;
}

static void HeavyReleaseInflightShuttleForEntity(uint32_t entity, uint64_t resource, ULONGLONG spawn_ms);

static int HeavyLookupHashIndex(uintptr_t table, uint32_t cap, uint32_t empty_key, uint32_t mult,
                                uint32_t key, uint32_t* out_idx)
{
    if (table < 0x10000u || cap == 0u || cap > 1048576u || (cap & (cap - 1u)) != 0u || key == empty_key) return -1;
    uint32_t max_probes = cap < 4096u ? cap : 4096u;
    for (uint32_t p = 0u; p < max_probes; ++p) {
        uint32_t slot = (key * mult + p) & (cap - 1u);
        uint32_t pair[2] = {0u, 0u};
        if (!ApiRd(table + (size_t)slot * 8u, pair, sizeof pair)) return -1;
        if (pair[0] == key) {
            if (pair[1] == 0xFFFFFFFFu) return 0;
            if (out_idx) *out_idx = pair[1];
            return 1;
        }
        if (pair[0] == empty_key) return 0;
    }
    return 0;
}

/* Inspects PassengerComponent (game+0x3326CC0) and RideManager (game+0x3326A88) for `shuttle_eid`.
 * Returns 1 when inspection succeeded (even if 0 passengers are currently in the row), 0 on unreadable pointers. */
static int HeavyInspectBoundShuttleSeats(uintptr_t game, uint32_t shuttle_eid,
                                         unsigned* out_total_seen, unsigned* out_still_seated)
{
    if (out_total_seen) *out_total_seen = 0u;
    if (out_still_seated) *out_still_seated = 0u;
    if (game == 0u || shuttle_eid == 0u || shuttle_eid == 0xFFFFFFFFu || !g_api) return 0;

    uintptr_t pm = 0u, ptable = 0u, pdescs = 0u, pseats = 0u;
    uint32_t pmap[3] = {0u, 0u, 0u}, pidx = 0u;
    if (!ApiRd(game + 0x3326CC0u, &pm, 8u) || pm < 0x10000u ||
        !ApiRd(pm + 0x20u, &ptable, 8u) || !ApiRd(pm + 0x28u, pmap, 12u) ||
        !ApiRd(pm + 0x48u, &pseats, 8u) || pseats < 0x10000u) {
        return 0;
    }
    int plookup = HeavyLookupHashIndex(ptable, pmap[0], pmap[1], pmap[2], shuttle_eid, &pidx);
    if (plookup < 0) return 0;
    if (plookup == 0) return 1;
    if (pidx >= 65536u) return 0;

    if (!ApiRd(pm + 0x38u, &pdescs, 8u) || (pdescs && pdescs < 0x10000u)) return 0;
    if (pdescs) {
        uintptr_t dptr = 0u;
        uint32_t deid = 0u;
        if (!ApiRd(pdescs + (size_t)pidx * 8u, &dptr, 8u) || dptr < 0x10000u ||
            !ApiRd(dptr + 8u, &deid, 4u) || deid != shuttle_eid) {
            return 0;
        }
    }

    uint32_t invalid = 0xFFFFFFFFu;
    if (!ApiRd(game + 0x348456Cu, &invalid, 4u)) return 0;

    uintptr_t rm = 0u, rtable = 0u, rdescs = 0u, rrows = 0u;
    uint32_t rmap[3] = {0u, 0u, 0u};
    int have_ride_mgr = ApiRd(game + 0x3326A88u, &rm, 8u) && rm >= 0x10000u &&
                        ApiRd(rm + 0x18u, &rtable, 8u) && ApiRd(rm + 0x20u, rmap, 12u) &&
                        ApiRd(rm + 0x38u, &rrows, 8u) && rrows >= 0x10000u &&
                        ApiRd(rm + 0x30u, &rdescs, 8u) && (!rdescs || rdescs >= 0x10000u);

    uintptr_t seat_row = pseats + (size_t)pidx * 0x3D8u;
    uint32_t seen[16] = {0u};
    unsigned seen_n = 0u, seated = 0u;
    for (unsigned k = 0u; k < 16u; ++k) {
        uint32_t peid = 0u;
        if (!ApiRd(seat_row + 0x280u + (size_t)k * 4u, &peid, 4u)) return 0;
        if (peid == 0u || peid == 0xFFFFFFFFu || peid == invalid) continue;
        int dup = 0;
        for (unsigned j = 0u; j < seen_n; ++j) {
            if (seen[j] == peid) { dup = 1; break; }
        }
        if (dup) continue;
        seen[seen_n++] = peid;

        if (!have_ride_mgr) return 0;
        uint32_t ridx = 0u;
        int rlookup = HeavyLookupHashIndex(rtable, rmap[0], rmap[1], rmap[2], peid, &ridx);
        if (rlookup < 0) return 0;
        if (rlookup == 1) {
            if (ridx >= 65536u) return 0;
            if (rdescs) {
                uintptr_t rdptr = 0u;
                uint32_t rdeid = 0u;
                if (!ApiRd(rdescs + (size_t)ridx * 8u, &rdptr, 8u) || rdptr < 0x10000u ||
                    !ApiRd(rdptr + 8u, &rdeid, 4u) || rdeid != peid) {
                    return 0;
                }
            }
            uint32_t ride_val = 0x7FFFu;
            if (!ApiRd(rrows + (size_t)ridx * 8u, &ride_val, 4u)) return 0;
            if (ride_val != 0x7FFFu) ++seated;
        }
    }
    if (out_total_seen) *out_total_seen = seen_n;
    if (out_still_seated) *out_still_seated = seated;
    return 1;
}

static int HeavyReconcileInflightSeaf(ULONGLONG now_ms, int current_living,
                                      uintptr_t game = 0u, int have_census = 0, uint32_t present_hulls = 0u)
{
    int newly_spawned = (g_inflight_last_living >= 0 && current_living > g_inflight_last_living)
                        ? (current_living - g_inflight_last_living) : 0;
    g_inflight_last_living = current_living;

    /* Pass 1 (H7.3): Reconcile bound shuttles directly against EntityManager despawn & PassengerComponent (0x3326CC0)
     * unload so concurrent SEAF deaths on the battlefield never leave phantom inflight seats booked for 25s. */
    for (int i = 0; i < HEAVY_MAX_INFLIGHT_SHUTTLES; ++i) {
        HeavyInflightShuttle& s = g_inflight_shuttles[i];
        const uint32_t bit = 1u << i;
        if (s.remaining_troops <= 0) continue;
        if (now_ms >= s.expires_ms || now_ms < s.admitted_ms) {
            memset(&s, 0, sizeof s);
            g_inflight_hull_seen_mask &= ~bit;
            g_inflight_seated_seen_mask &= ~bit;
            continue;
        }
        if (s.bound_entity == 0u) continue;
        if (have_census) {
            if ((present_hulls & bit) != 0u) {
                g_inflight_hull_seen_mask |= bit;
            } else if ((g_inflight_hull_seen_mask & bit) != 0u) {
                int rel = s.remaining_troops;
                if (newly_spawned > 0) newly_spawned = (newly_spawned > rel) ? (newly_spawned - rel) : 0;
                HeavyReleaseInflightShuttleForEntity(s.bound_entity, s.expected_resource, s.bound_spawn_ms);
                continue;
            }
        }
        if (game != 0u) {
            unsigned seen_total = 0u, seated_now = 0u;
            if (HeavyInspectBoundShuttleSeats(game, s.bound_entity, &seen_total, &seated_now)) {
                if (seen_total > 0u && seated_now > 0u) g_inflight_seated_seen_mask |= bit;
                if ((g_inflight_seated_seen_mask & bit) != 0u) {
                    if (seated_now == 0u) {
                        int rel = s.remaining_troops;
                        if (newly_spawned > 0) newly_spawned = (newly_spawned > rel) ? (newly_spawned - rel) : 0;
                        HeavyReleaseInflightShuttleForEntity(s.bound_entity, s.expected_resource, s.bound_spawn_ms);
                        continue;
                    }
                    if ((int)seated_now < s.remaining_troops) {
                        int unloaded = s.remaining_troops - (int)seated_now;
                        s.remaining_troops = (int)seated_now;
                        if (newly_spawned > 0) newly_spawned = (newly_spawned > unloaded) ? (newly_spawned - unloaded) : 0;
                    }
                }
            }
        }
    }

    /* Pass 2: Aggregate newly_spawned delta fallback for unbound reservations (or hulls without PassengerComponent). */
    int total_inflight = 0;
    for (int i = 0; i < HEAVY_MAX_INFLIGHT_SHUTTLES; ++i) {
        HeavyInflightShuttle& s = g_inflight_shuttles[i];
        const uint32_t bit = 1u << i;
        if (s.remaining_troops <= 0) continue;
        if ((g_inflight_seated_seen_mask & bit) == 0u && newly_spawned > 0) {
            int take = (newly_spawned < s.remaining_troops) ? newly_spawned : s.remaining_troops;
            s.remaining_troops -= take;
            newly_spawned -= take;
            if (s.remaining_troops <= 0) {
                memset(&s, 0, sizeof s);
                g_inflight_hull_seen_mask &= ~bit;
                g_inflight_seated_seen_mask &= ~bit;
                continue;
            }
        }
        total_inflight += s.remaining_troops;
    }
    return total_inflight;
}

static uint64_t HeavyRecordAdmittedSeafShuttle(ULONGLONG now_ms, int current_living,
                                           uint64_t expected_resource = 0x3EC790806D0B0540ULL,
                                           const float* expected_anchor = NULL,
                                           int require_admitted_scope = 0)
{
    if (g_inflight_last_living < 0) g_inflight_last_living = current_living;
    int victim = 0;
    ULONGLONG earliest = ~0ULL;
    for (int i = 0; i < HEAVY_MAX_INFLIGHT_SHUTTLES; ++i) {
        if (g_inflight_shuttles[i].remaining_troops <= 0) {
            victim = i;
            break;
        }
        if (g_inflight_shuttles[i].expires_ms < earliest) {
            earliest = g_inflight_shuttles[i].expires_ms;
            victim = i;
        }
    }
    HeavyInflightShuttle& dst = g_inflight_shuttles[victim];
    memset(&dst, 0, sizeof dst);
    g_inflight_hull_seen_mask &= ~(1u << victim);
    g_inflight_seated_seen_mask &= ~(1u << victim);
    dst.admitted_ms = now_ms;
    dst.expires_ms = now_ms + HEAVY_PELICAN_INFLIGHT_MS;
    dst.expected_resource = expected_resource;
    dst.require_admitted_scope = require_admitted_scope ? 1 : 0;
    if (expected_anchor != NULL && Finite3(expected_anchor)) {
        memcpy(dst.expected_anchor, expected_anchor, 12u);
        dst.have_expected_anchor = 1;
    }
    dst.remaining_troops = HEAVY_PELICAN_CARGO_TROOPS;
    static uint64_t next_reservation;
    dst.reservation = ++next_reservation;
    return dst.reservation;
}

// Several flights can share a landing point and timestamp. A nested spawn
// can also reuse an expired slot before the constructor returns.
extern "C" void heavy_seaf_cancel_support(uint64_t reservation)
{
    for (int i = 0; i < HEAVY_MAX_INFLIGHT_SHUTTLES; ++i) {
        if (g_inflight_shuttles[i].reservation == reservation) {
            g_inflight_shuttles[i] = {};
            g_inflight_hull_seen_mask &= ~(1u << i);
            g_inflight_seated_seen_mask &= ~(1u << i);
            return;
        }
    }
}

extern "C" void heavy_seaf_bind_support(uint64_t reservation, uint32_t entity)
{
    if (!reservation || entity == 0u || entity == 0xFFFFFFFFu) return;
    ULONGLONG now = HeavyNowMs();
    for (auto& s : g_inflight_shuttles) {
        if (s.remaining_troops > 0 && s.reservation == reservation) {
            s.bound_entity = entity;
            s.bound_spawn_ms = (now < s.admitted_ms) ? s.admitted_ms : ((now > s.expires_ms) ? s.expires_ms : now);
            return;
        }
    }
}

/* Returns 1 when `entity` is already bound or uniquely bound to an admitted reservation,
 * or 0 when unbound / ambiguous (leaving any ambiguous reservation conservatively intact). */
static int HeavyBindInflightShuttleEntity(uint32_t entity, uint64_t resource,
                                          int from_spawn_event, ULONGLONG spawn_ms,
                                          int in_admitted_scope, int have_anchor,
                                          const float* anchor_pos, int ambiguous_same_res_spawns)
{
    if (entity == 0u || entity == 0xFFFFFFFFu || resource == 0ULL) return 0;
    for (int i = 0; i < HEAVY_MAX_INFLIGHT_SHUTTLES; ++i) {
        if (g_inflight_shuttles[i].remaining_troops > 0 &&
            g_inflight_shuttles[i].bound_entity == entity) {
            const HeavyInflightShuttle& held = g_inflight_shuttles[i];
            return from_spawn_event && held.expected_resource == resource && held.bound_spawn_ms == spawn_ms &&
                spawn_ms >= held.admitted_ms && spawn_ms <= held.expires_ms &&
                (!held.require_admitted_scope || in_admitted_scope);
        }
    }
    /* Periodic EM sweep discoveries (from_spawn_event == 0) never bind reservations */
    if (!from_spawn_event) return 0;

    int matches[HEAVY_MAX_INFLIGHT_SHUTTLES];
    int match_count = 0;
    for (int i = 0; i < HEAVY_MAX_INFLIGHT_SHUTTLES; ++i) {
        const HeavyInflightShuttle& s = g_inflight_shuttles[i];
        if (s.remaining_troops <= 0 || s.bound_entity != 0u) continue;
        if (s.expected_resource != resource) continue;
        if (spawn_ms < s.admitted_ms || spawn_ms > s.expires_ms) continue;
        if (s.require_admitted_scope && !in_admitted_scope) continue;
        if (s.have_expected_anchor) {
            if (!have_anchor || anchor_pos == NULL || !Finite3(anchor_pos)) continue;
            float dx = anchor_pos[0] - s.expected_anchor[0];
            float dy = anchor_pos[1] - s.expected_anchor[1];
            if ((dx * dx + dy * dy) > 6.0f * 6.0f) continue;
        } else if (ambiguous_same_res_spawns && !in_admitted_scope) {
            /* Multiple concurrent same-resource spawns without anchor/scope correlation -> leave unbound conservatively */
            continue;
        }
        matches[match_count++] = i;
    }
    if (match_count != 1) {
        /* Zero matches (unreserved) or >1 indistinguishable reservations -> leave conservatively unbound */
        return 0;
    }
    g_inflight_shuttles[matches[0]].bound_entity = entity;
    g_inflight_shuttles[matches[0]].bound_spawn_ms = spawn_ms;
    return 1;
}

static void HeavyReleaseInflightShuttleForEntity(uint32_t entity, uint64_t resource, ULONGLONG spawn_ms)
{
    if (entity == 0u || entity == 0xFFFFFFFFu) return;
    for (int i = 0; i < HEAVY_MAX_INFLIGHT_SHUTTLES; ++i) {
        if (g_inflight_shuttles[i].remaining_troops > 0 &&
            g_inflight_shuttles[i].bound_entity == entity &&
            g_inflight_shuttles[i].expected_resource == resource &&
            g_inflight_shuttles[i].bound_spawn_ms == spawn_ms &&
            spawn_ms >= g_inflight_shuttles[i].admitted_ms && spawn_ms <= g_inflight_shuttles[i].expires_ms) {
            memset(&g_inflight_shuttles[i], 0, sizeof g_inflight_shuttles[i]);
            g_inflight_hull_seen_mask &= ~(1u << i);
            g_inflight_seated_seen_mask &= ~(1u << i);
            return;
        }
    }
}

static int HeavyReinforcementCeiling(int cap)
{
    return brain.cfg.game && OptionsSmarterSeaf() && cap > steer::max_soldiers ? steer::max_soldiers : cap;
}

static int HeavyCanAdmitSeafSpawn(uintptr_t game, int eff_ceiling, int* out_living_seaf,
                                  uint32_t* out_walking_ai, uint32_t* out_live_em)
{
    CdEmLayout layout;
    uint32_t free_slots = 0u, live_em = 0u, walking_ai = 0u;
    int em_seaf = 0;
    int cap = (eff_ceiling > 0 && eff_ceiling <= HEAVY_MAX_BOT_SAFE_SEAF_CEILING)
              ? eff_ceiling : HEAVY_MAX_BOT_SAFE_SEAF_CEILING;
    cap = HeavyReinforcementCeiling(cap);
    uint32_t present_hulls = 0;
    if (!HeavyInspectEmAndWalkingAi(game, &layout, &free_slots, &live_em, &walking_ai, &em_seaf, &present_hulls)) {
        if (out_living_seaf) *out_living_seaf = cap;
        if (out_walking_ai) *out_walking_ai = HEAVY_MAX_WALKING_AI_GATE;
        if (out_live_em) *out_live_em = HEAVY_MAX_LIVE_EM_GATE;
        return 0;
    }
    int pool_seaf = heavy_seaf_live_troops();
    int living = (em_seaf > pool_seaf) ? em_seaf : pool_seaf;
    int inflight = HeavyReconcileInflightSeaf(HeavyNowMs(), living, game, 1, present_hulls);
    int committed = living + inflight;
    if (out_living_seaf) *out_living_seaf = committed;
    if (out_walking_ai) *out_walking_ai = walking_ai;
    if (out_live_em) *out_live_em = live_em;

    if (committed + HEAVY_PELICAN_CARGO_TROOPS > cap) return 0;
    const uint32_t passengers = (uint32_t)inflight + HEAVY_PELICAN_CARGO_TROOPS;
    if (walking_ai + passengers > HEAVY_MAX_WALKING_AI_GATE) return 0;
    uint32_t hulls = 1; // Proposed flight, plus booked hulls not yet in the census.
    for (int i = 0; i < HEAVY_MAX_INFLIGHT_SHUTTLES; ++i)
        if (g_inflight_shuttles[i].remaining_troops > 0 && !(present_hulls & (1u << i))) ++hulls;
    if (free_slots < HEAVY_EM_FREE_RESERVE_SLOTS + passengers + hulls) return 0;
    return 1;
}

/* Verified RemoveEntity (game.dll+0xFDC310, build 25480438) + game-thread SEAF excess/burst culler (#82).
 * Whenever living_seaf > eff_ceiling OR walking_ai >= 680u, immediately culls excess SEAF soldiers
 * on the game thread so runaway native unloads can NEVER push GwNav::Bot past 1,024! */
#define HEAVY_REMOVE_ENTITY_RVA 0x0fdc310u
static const unsigned char HEAVY_REMOVE_ENTITY_PROLOGUE[32] = {
    0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x30, 0x3b, 0x15, 0x4c, 0x82, 0x4a, 0x02,
    0x8b, 0xda, 0x48, 0x8b, 0xf9, 0x0f, 0x84, 0xd4, 0x00, 0x00, 0x00, 0x8b, 0xca, 0xe8, 0xbe, 0xd7
};
static int g_remove_entity_pin_state; /* 0 = unchecked, 1 = verified, -1 = mismatch */
static uint32_t g_recent_seaf_spawns[64];
static unsigned g_recent_seaf_count;
static volatile LONG g_seaf_cull_urgent;
static unsigned g_seaf_culled_total;
static bool g_seaf_cull_callback; // serialized game thread only
static ULONGLONG g_seaf_cull_last_log_ms;

static int HeavyVerifyRemoveEntityPin(uintptr_t game)
{
#ifdef HEAVY_SEAF_UNIT_TEST
    if (g_test_remove_entity_override) return 1;
#endif
    if (g_remove_entity_pin_state != 0) return g_remove_entity_pin_state == 1;
    if (game == 0 || !g_api) return 0;
    unsigned char got[sizeof HEAVY_REMOVE_ENTITY_PROLOGUE];
    int (*rd_code)(uintptr_t, void*, size_t) =
        (g_api->size >= offsetof(HfApi, read_code) + sizeof(g_api->read_code) && g_api->read_code != NULL)
        ? g_api->read_code : g_api->read;
    if (rd_code != NULL &&
        rd_code(game + HEAVY_REMOVE_ENTITY_RVA, got, sizeof got) == 0 &&
        memcmp(got, HEAVY_REMOVE_ENTITY_PROLOGUE, sizeof got) == 0) {
        g_remove_entity_pin_state = 1;
        return 1;
    }
    g_remove_entity_pin_state = -1;
    Log("HEAVY_SEAF_CULL: RemoveEntity pin at game.dll+0x%x did not match; excess SEAF culling disabled", HEAVY_REMOVE_ENTITY_RVA);
    return 0;
}

static void HeavyCallRemoveEntity(uintptr_t game, void* em_root, uint32_t entity)
{
#ifdef HEAVY_SEAF_UNIT_TEST
    if (g_test_remove_entity_override) { g_test_remove_entity_override(em_root, entity); return; }
#endif
    typedef void (*RemoveEntityFn)(void*, uint32_t);
    ((RemoveEntityFn)(game + HEAVY_REMOVE_ENTITY_RVA))(em_root, entity);
}

static void HeavyClearRecentSeafSpawns(void)
{
    EnterCriticalSection(&g_lock);
    g_recent_seaf_count = 0u;
    LeaveCriticalSection(&g_lock);
    InterlockedExchange(&g_seaf_cull_urgent, 0);
}

static inline void HeavyLaatNotifySpawn(uint32_t entity, uint64_t resource);
static inline void HeavyLaatMissionBoundary(bool entering);
static bool HeavyVehicle(uint64_t type);
static volatile LONG g_protection_revision;

static void OnSeafSpawnWatch(HfMod* mod, const HfEventInfo* event, void* user)
{
    (void)mod; (void)user;
    if (!g_api || !g_mod || !g_api->game_state || g_api->game_state(g_mod) != HF_STATE_MISSION) return;
    if (event == NULL || event->size < sizeof(HfSpawnEvent) || event->kind != HF_ON_SPAWN) return;
    const HfSpawnEvent* sp = (const HfSpawnEvent*)event;
    if (!sp->entity || sp->entity == 0xffffffffu) return;
    // A relay can appear between two ticks. Close the old lane immediately
    // on every peer, without walking the engine tables inside a constructor.
    if (sp->resource == steer::avatar_type || sp->resource == HF_ENTITY_SH32_SHIELD_GENERATOR_PACK ||
        steer::sentry_of(sp->resource) || HeavyVehicle(sp->resource))
        InterlockedIncrement(&g_protection_revision);
    if (!HeavyIsHostOrSolo()) return;
    if (sp->authority != 0 && HeavyIsShootableSeafLaatResource(sp->resource)) {
        HeavyLaatNotifySpawn(sp->entity, sp->resource);
        return;
    }
    if (!HeavyIsSeafSoldierResource(sp->resource)) return;
    EnterCriticalSection(&g_lock);
    if (g_recent_seaf_count >= 64u) {
        memmove(g_recent_seaf_spawns, g_recent_seaf_spawns + 1, 63u * sizeof(uint32_t));
        g_recent_seaf_count = 63u;
    }
    g_recent_seaf_spawns[g_recent_seaf_count++] = sp->entity;
    LeaveCriticalSection(&g_lock);
    InterlockedExchange(&g_seaf_cull_urgent, 1);
}

struct HeavyActor {
    uint64_t type;
    uint32_t id, unit, network, flags;
};
static_assert(sizeof(HeavyActor) == CD_EM_RECORD_STRIDE, "25480438 entity descriptor");

static int HeavyStraggler(uintptr_t game, uintptr_t factory, uint32_t invalid, uint32_t capacity,
                          const HeavyActor* actors, const uint32_t* slots, int count, int cap);

static volatile LONG g_last_confirmed_mission_diff;

static void HeavyResetConfirmedDifficulty(void)
{
    InterlockedExchange(&g_last_confirmed_mission_diff, 0);
}

static int HeavyReadMissionDifficulty(uintptr_t game, int* out_live_diff = NULL)
{
    int live = (game != 0 && g_api != NULL) ? cd_read_live_mission_difficulty(g_api->read, game) : 0;
    if (out_live_diff) *out_live_diff = live;
    if (live >= 1) {
        InterlockedExchange(&g_last_confirmed_mission_diff, live);
        return live;
    }
    return (int)InterlockedCompareExchange(&g_last_confirmed_mission_diff, 0, 0);
}

static int HeavyCullExcessSeafOnGameThread(uintptr_t game, int eff_ceiling, bool survey = false)
{
    static HeavyActor actors[CD_EM_MAX_CAPACITY];
    // Negative result retires the caller's service as well as this snapshot.
    if (g_seaf_cull_callback) return -1;
    static uint32_t s_seaf_slots[512];
    uintptr_t factory = 0, desc_base = 0;
    uint32_t invalid = 0xffffffffu;
    uint32_t walking_ai = 0u;
    int seaf_count = 0;
    int cap = (eff_ceiling <= 0) ? 0
              : (eff_ceiling <= HEAVY_MAX_BOT_SAFE_SEAF_CEILING) ? eff_ceiling
              : HEAVY_MAX_BOT_SAFE_SEAF_CEILING;

    if (game == 0 || !g_api || !ApiRd(game + 0x346bf98u, &factory, 8) || factory < 0x10000u) return 0;
    if (!ApiRd(game + 0x348456cu, &invalid, 4)) return 0;
    CdEmLayout layout = cd_em_resolve_hf(game, g_api->read);
    desc_base = cd_em_records_base(factory, layout.records_offset);
    if (!desc_base || !ApiRd(desc_base, actors, (size_t)layout.bounded_capacity * sizeof *actors)) return 0;

    HeavyEnsureSeafSoldierHashes();
    for (uint32_t i = 0; i < layout.bounded_capacity; i++) {
        const uint64_t res = actors[i].type;
        const uint32_t eid = actors[i].id, flags = actors[i].flags;
        if (res == 0ULL || eid == 0u || eid == 0xffffffffu || eid == invalid) continue;
        if (HeavyIsWalkingAiResource(res)) ++walking_ai;
        if ((flags & 2u) == 0u && HeavyIsSeafSoldierResource(res)) {
            if (seaf_count < 512) s_seaf_slots[seaf_count] = i;
            ++seaf_count;
        }
    }

    int excess_cap = (cap > 0 && seaf_count > cap) ? (seaf_count - cap) : 0;
    int excess_walk = (walking_ai >= HEAVY_EMERGENCY_CULL_WALKING_AI)
                      ? (int)(walking_ai - (HEAVY_EMERGENCY_CULL_WALKING_AI - 12u)) : 0;
    int need = (excess_cap > excess_walk) ? excess_cap : excess_walk;
    const uint64_t epoch = g_wave_epoch;
    int avail_list = (seaf_count < 512) ? seaf_count : 512;
    // Only the regular director service ages sightlines. The urgent spawn
    // callback retains its separate hard overflow and walking-AI limits.
    const int wave_cap = HeavyReinforcementCeiling(cap);
    const int distant = wave_cap > 0 && survey && layout.capacity == layout.bounded_capacity ?
        HeavyStraggler(game, factory, invalid, layout.capacity, actors, s_seaf_slots, avail_list, wave_cap) : -1;
    if (epoch != g_wave_epoch) return -1;
    if (distant >= 0 && !need) need = 1;
    if (need <= 0 || seaf_count <= 0) return 0;
    if (need > avail_list) need = avail_list;
    if (need > 32) need = 32;
    if (!HeavyVerifyRemoveEntityPin(game)) return 0;

    uint32_t recent_snap[64];
    unsigned recent_n = 0u;
    EnterCriticalSection(&g_lock);
    recent_n = g_recent_seaf_count;
    if (recent_n > 64u) recent_n = 64u;
    if (recent_n > 0u) memcpy(recent_snap, g_recent_seaf_spawns, recent_n * sizeof(uint32_t));
    g_recent_seaf_count = 0u;
    LeaveCriticalSection(&g_lock);

    int culled = 0;
    const auto id_at = [&](int k) -> uint32_t {
        if (s_seaf_slots[k] == UINT32_MAX) return 0;
        return actors[s_seaf_slots[k]].id;
    };
    const auto remove_one = [&](int k, uint32_t eid) {
        if (culled || k == distant) {
            // A physics query or preceding callback may have changed the actors.
            // On compaction or reuse defer to a fresh census, never chase IDs.
            const CdEmLayout current = cd_em_resolve_hf(game, g_api->read);
            const uint32_t slot = s_seaf_slots[k];
            const size_t offset = (size_t)slot * CD_EM_RECORD_STRIDE;
            uint8_t row[CD_EM_RECORD_STRIDE];
            if (current.records_offset != layout.records_offset || slot >= current.bounded_capacity ||
                !ApiRd(desc_base + offset, row, sizeof row) ||
                memcmp(row, &actors[slot], 0x15u) != 0) return false;
        }
        s_seaf_slots[k] = UINT32_MAX;
        g_seaf_cull_callback = true;
        HeavyCallRemoveEntity(game, (void*)factory, eid);
        g_seaf_cull_callback = false;
        ++culled;
        ++g_seaf_culled_total;
        // Even the last removal can retire its enclosing director service.
        uintptr_t live = 0;
        return epoch == g_wave_epoch && g_api && g_mod && g_api->game_state &&
               g_api->game_state(g_mod) == HF_STATE_MISSION && HeavyIsHostOrSolo() &&
               ApiRd(game + 0x346bf98u, &live, sizeof live) && live == factory;
    };
    if (distant >= 0) {
        const uint32_t id = id_at(distant);
        uintptr_t live;
        if (!g_api->game_state || g_api->game_state(g_mod) != HF_STATE_MISSION || !HeavyIsHostOrSolo() ||
            !ApiRd(game + 0x346bf98u, &live, sizeof live) || live != factory || !remove_one(distant, id)) return -1;
        Log("HEAVY_SEAF_RETIRE: entity=%u living=%d ceiling=%d distance_m>220 hidden_ms>=25000", id, seaf_count, wave_cap);
    }
    /* Emergency overflow only. A normal replenishment retires at most one. */
    for (int r = (int)recent_n - 1; r >= 0 && culled < need; --r) {
        uint32_t reid = recent_snap[r];
        for (int k = 0; k < avail_list; ++k) {
            if (reid != 0u && id_at(k) == reid) {
                if (!remove_one(k, reid)) return -1;
                break;
            }
        }
    }
    /* 2. Cull any remaining excess SEAF troopers from highest descriptor slots */
    for (int k = avail_list - 1; k >= 0 && culled < need; --k) {
        const uint32_t eid = id_at(k);
        if (eid && !remove_one(k, eid)) return -1;
    }

    if (culled > (distant >= 0)) {
        ULONGLONG now = HeavyNowMs();
        if (g_seaf_cull_last_log_ms == 0ULL || now - g_seaf_cull_last_log_ms >= 5000ULL) {
            g_seaf_cull_last_log_ms = now;
            Log("HEAVY_SEAF_CULL: culled=%d excess SEAF trooper(s) (seaf_before=%d/%d walking_ai_before=%u total_culled=%u)",
                culled, seaf_count, cap, walking_ai, g_seaf_culled_total);
        }
    }
    return culled;
}

/* Native modifier-1401 SEAF Pelican spawner (game.dll+0x94DC20, build 25480438).
 * Synchronously blocks native Pelican drops whenever living SEAF >= ceiling or walking AI >= 510
 * so unloading troopers can NEVER overflow the fixed 1,024-slot GwNav::Bot pool (helldivers2.exe+0x801b03). */
#define NATIVE_1401_SPAWN_RVA 0x94dc20u
static const unsigned char NATIVE_1401_PROLOGUE[33] = {
    0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x7c, 0x24, 0x18, 0x55, 0x48, 0x8d, 0xac, 0x24, 0x70,
    0xf7, 0xff, 0xff, 0x48, 0x81, 0xec, 0x90, 0x09, 0x00, 0x00, 0x48, 0x8b, 0x05, 0xcf, 0xe3, 0xce,
    0x01
};
typedef void (*Native1401SpawnFn)(uintptr_t, uintptr_t, uintptr_t, uintptr_t);
static Native1401SpawnFn g_native_1401_spawn;
static unsigned g_native_1401_blocked_drops;
static unsigned g_native_1401_allowed_drops;
static ULONGLONG g_native_1401_last_log_ms;

static void Native1401SpawnDetour(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d)
{
    if (g_api && g_mod && g_api->game_state && g_api->game_state(g_mod) == HF_STATE_MISSION && HeavyIsHostOrSolo()) {
        if (OptionsDirectorMode() == CD_DIRECTOR_BEHIND_ENEMY_LINES) {
            ++g_native_1401_blocked_drops;
            return;
        }
        uintptr_t game = g_api->module_base ? g_api->module_base("game.dll", NULL) : 0u;
        int eff_diff = HeavyReadMissionDifficulty(game);
        int eff_cw = 0, eff_con = 0, eff_sq = 1, eff_iv = 120000, eff_ceiling = 24;
        OptionsResolveForDifficulty(eff_diff, &eff_cw, &eff_con, &eff_sq, &eff_iv, &eff_ceiling);
        int living = 0;
        uint32_t walking_ai = 0u, live_em = 0u;
        if (!HeavyCanAdmitSeafSpawn(game, eff_ceiling, &living, &walking_ai, &live_em)) {
            ++g_native_1401_blocked_drops;
            ULONGLONG now = HeavyNowMs();
            if (g_native_1401_last_log_ms == 0ULL || now - g_native_1401_last_log_ms >= 15000ULL) {
                g_native_1401_last_log_ms = now;
                Log("NATIVE_1401_GATE: blocked native SEAF Pelican drop (living_seaf=%d/%d walking_ai=%u/%u live_em=%u/%u blocked=%u)",
                    living, eff_ceiling, walking_ai, (unsigned)HEAVY_MAX_WALKING_AI_GATE,
                    live_em, (unsigned)HEAVY_MAX_LIVE_EM_GATE, g_native_1401_blocked_drops);
            }
            return;
        }
        HeavyRecordAdmittedSeafShuttle(
            HeavyNowMs(),
            g_inflight_last_living >= 0 ? g_inflight_last_living : 0,
            0xA56F9F7E8CD25D04ULL,
            NULL,
            1);
        ++g_native_1401_allowed_drops;
        InterlockedIncrement(&g_in_admitted_1401_spawn_scope);
        // 1401 constructs its own pose internally. These are opaque native
        // arguments, so only steer the verified airborne hull after enrollment.
        if (g_native_1401_spawn) g_native_1401_spawn(a, b, c, d);
        InterlockedDecrement(&g_in_admitted_1401_spawn_scope);
        return;
    }
    if (g_native_1401_spawn) g_native_1401_spawn(a, b, c, d);
}

static int ResolveLivingHostMissionGround(uintptr_t game, uint32_t* out_owner, uint32_t* out_character, float out_origin[3])
{
    uintptr_t context = 0, settings = 0, section = 0, players = 0, player = 0, factory = 0, table = 0, source = 0, rows = 0;
    uint32_t mode = 0, invalid = 0, pcount = 0, local = 0, s = 0, map[3], at = 0;
    uint64_t local_peer = 0, user_ptr = 0;
    uint32_t owner = 0, character = 0;
    float origin[3];
    int picked = 0;

    if (game == 0) return 0;
    if (!ApiRd(game + 0x3326340u, &context, 8) || context == 0 || !ApiRd(context + 0xae288u, &settings, 8) || settings == 0 ||
        !ApiRd(settings + 0x1e4u, &mode, 4) || mode != 3u || !ApiRd(settings + 0x2c8u, &section, 8) || section == 0)
        return 0;
    if (!ApiRd(game + 0x3483c34u, &invalid, 4)) return 0;
    if (!ApiRd(game + 0x3326468u, &players, 8) || players == 0 || !ApiRd(players + 0x84u, &pcount, 4) ||
        pcount == 0 || pcount > 4u || !ApiRd(players + 0x88u, &local, 4) || local == 0 || local > 4u ||
        !ApiRd(game + 0x346bf98u, &factory, 8) || factory == 0 ||
        !ApiRd(factory + 0xf22ec8u, &table, 8) || !ApiRd(factory + 0xf22ed0u, map, 12))
        return 0;
    if (ApiRd(game + 0x347cef0u, &user_ptr, 8) && user_ptr >= 0x10000u)
        ApiRd((uintptr_t)user_ptr + 0xb398u, &local_peer, 8);
    CdEmLayout em_layout = cd_em_resolve_hf(game, g_api ? g_api->read : NULL);
    for (s = 0; s < pcount && !picked; s++) {
        uint64_t speer = 0;
        uint32_t slife = 0, snet = 0, sowner = 0, sidx = 0, ptable_idx = 0;
        uintptr_t ptable = 0, drec = 0;
        uint32_t pmap[3];
        uint32_t char_id = 0, chk = 0;
        if (!ApiRd(players + 0x2c8u + (uintptr_t)s * 0x38u, &speer, 8)) continue;
        if (local_peer != 0 && speer != local_peer) continue;
        if (!ApiRd(players + 0x2e0u + (uintptr_t)s * 0x38u, &slife, 4) || slife != 3u) continue;
        if (!ApiRd(players + 0x3a8u + (uintptr_t)s * 0x20u, &snet, 4) || snet == 0x7fffu) continue;
        if (!ApiRd(players + 0xe8u + (uintptr_t)s * 8u, &player, 8) || player == 0 || !ApiRd(player + 8u, &sowner, 4)) continue;
        if (!ApiRd(players + 0xd0u, &ptable, 8) || !ApiRd(players + 0xd8u, pmap, 12) ||
            !MapFind(ptable, pmap[0], pmap[1], pmap[2], sowner, &ptable_idx) || ptable_idx >= 4u) continue;
        if (!MapFind(table, map[0], map[1], map[2], snet, &sidx) || sidx >= em_layout.capacity) continue;
        drec = cd_em_record_at(factory, em_layout.records_offset, sidx);
        if (!drec || !ApiRd(drec + 8u, &char_id, 4) || !ApiRd(drec + 16u, &chk, 4) ||
            chk != snet || char_id == 0xffffffffu || char_id == invalid) continue;
        owner = sowner;
        character = char_id;
        picked = 1;
    }
    if (!picked) return 0;
    if (!ApiRd(game + 0x3326558u, &source, 8) || source == 0 || !ApiRd(source + 0x48a0u, &table, 8) || !ApiRd(source + 0x48a8u, map, 12) ||
        !MapFind(table, map[0], map[1], map[2], character, &at) || at >= 65536u || !ApiRd(source + 0x48d0u, &rows, 8) || rows == 0 ||
        !ApiRd(rows + (uintptr_t)at * 0xa4u, origin, 12) || !Finite3(origin))
        return 0;

    /* If HealthManager is populated for this character entity, confirm hp > 0 and life < 2 */
    {
        uintptr_t hm = 0, htable = 0, hrows = 0;
        uint32_t hmap[3], hidx = 0, hcap = 0;
        if (ApiRd(game + 0x3326688u, &hm, 8) && hm >= 0x10000u &&
            ApiRd(hm + 0x1020u, &hcap, 4) && hcap > 0 && hcap <= 65536u &&
            ApiRd(hm + 0x1030u, &htable, 8) && ApiRd(hm + 0x1038u, hmap, 12) &&
            MapFind(htable, hmap[0], hmap[1], hmap[2], character, &hidx) && hidx < hcap &&
            ApiRd(hm + 0x1058u, &hrows, 8) && hrows >= 0x10000u) {
            int32_t hp = 0;
            uint32_t hlife = 0;
            if (ApiRd(hrows + (uintptr_t)hidx * 0x1b8u + 0x14u, &hp, 4) &&
                ApiRd(hrows + (uintptr_t)hidx * 0x1b8u + 0x19cu, &hlife, 4)) {
                if (hp <= 0 || hlife >= 2u) return 0;
            }
        }
    }

    if (out_owner) *out_owner = owner;
    if (out_character) *out_character = character;
    if (out_origin) memcpy(out_origin, origin, 12);
    return 1;
}

/* The legacy breadcrumb clock can use a nominal fallback. A placement
 * sample requires an observed frequency, even when that fallback was used. */
#ifdef HEAVY_SEAF_UNIT_TEST
static uint64_t g_test_site_clock_us;
#endif

static uint64_t HeavySiteClock()
{
#ifdef HEAVY_SEAF_UNIT_TEST
    if (g_test_site_clock_us) return g_test_site_clock_us;
#endif
    return HeavyNowQpc();
}

static uint64_t HeavySiteFrequency()
{
#ifdef HEAVY_SEAF_UNIT_TEST
    if (g_test_site_clock_us) return 1000000ULL;
#endif
    static const uint64_t measured = []() -> uint64_t {
        LARGE_INTEGER f;
        if (!QueryPerformanceFrequency(&f) || f.QuadPart <= 0) return 0;
        return (uint64_t)f.QuadPart;
    }();
    return measured;
}

// Same build-25480438 closest-hit damage_los_query as the walker camera.
using HeavyRay = uint32_t (*)(uint32_t, const float*, const float*, float, uint32_t, void*, uint32_t);
static HeavyRay HeavyTerrainRay(uintptr_t game)
{
    if (!g_api || !g_api->module_base || g_api->size < offsetof(HfApi, code_matches) + sizeof g_api->code_matches ||
        !g_api->code_matches) return nullptr;
    const uintptr_t exe = g_api->module_base("helldivers2.exe", nullptr);
    uintptr_t physics, slot;
    uint32_t hash;
    if (!exe || !ApiRd(game + 0x3326328, &physics, 8) || physics < 0x10000 ||
        !ApiRd(physics + 0x68, &slot, 8) || slot != exe + 0x77DEC0 ||
        !g_api->code_matches(slot, "48 8B C4 48 89 58 10 48 89 70 18 57 48 83 EC 70 8B D9") ||
        !ApiRd(exe + 0x27B9440 + 4*20 + 12, &hash, 4) || hash != 0x2315515D) return nullptr;
    return (HeavyRay)slot;
}

static bool HeavySurface(HeavyRay ray, const float* point, float& z)
{
    const float from[3] = {point[0], point[1], point[2] + 64.f};
    const float down[3] = {0, 0, -1};
    alignas(16) float hit[16] = {};
    if (!ray || !Finite3(from) || ray(0x80000004u, from, down, 160.f, 0, hit, 1) != 1 ||
        !Finite3(hit) || fabsf(hit[0]-from[0]) > .1f || fabsf(hit[1]-from[1]) > .1f ||
        hit[2] > from[2] || hit[2] < from[2]-160.f) return false;
    z = hit[2];
    return true;
}

// Check the returned touchdown footprint, even if native search moved it.
static bool HeavyOuterPad(HeavyRay ray, const float* ground, const float* host)
{
    const float dx = ground[0]-host[0], dy = ground[1]-host[1], d2 = dx*dx + dy*dy;
    if (d2 < 45*45 || d2 > 115*115) return false;
    static const float offsets[][2] = {{0,0}, {6,0}, {-6,0}, {0,6}, {0,-6}};
    for (const auto& offset : offsets) {
        const float p[3] = {ground[0]+offset[0], ground[1]+offset[1], ground[2]};
        float z;
        if (!HeavySurface(ray, p, z) || fabsf(z-ground[2]) > 1.5f) return false;
    }
    return true;
}

static bool HeavyCollectProtection(uintptr_t game, HeavyProtection& scene, bool posts_only = false);
static bool HeavyClearOfFlights(const float* p, uint32_t self);
static bool HeavyFireProtectionReady(uintptr_t game, uintptr_t factory);

/* One native type-116 search, shared by the director, delayed custom
 * deliveries and in-flight diversions. Own the scratch controller until
 * dispatch. A nested call must never overwrite another flight's front. */
struct HeavyTerrain {
    alignas(16) unsigned char controller[0x8e8], mgr_copy[128];
    uintptr_t manager;

    bool Open(uintptr_t game) {
        uintptr_t record, world;
        unsigned char def[0x130];
        uint32_t u;
        static const unsigned char SEARCH[] = { 0x40,0x55,0x53,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x48,0x8d,0x6c,0x24,0x80,0x48,0x81,0xec,0x80,0x01,0x00,0x00,0x48,0x8b,0x05,0xf2,0x30,0xf9,0x01 };
        static const unsigned char QUERY[] = { 0x48,0x8b,0xc4,0x48,0x89,0x58,0x20,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8d,0xa8,0x48,0xfe,0xff,0xff };
        if (!CodeIs(game + 0x6a8f00u, SEARCH, sizeof SEARCH) || !CodeIs(game + 0x13caa80u, QUERY, sizeof QUERY)) return false;
        if (!ApiRd(game + 0x37cb600u + 116u * 8u, &record, 8) || record == 0 || !ApiRd(record, def, sizeof def)) return false;
        memcpy(&u, def + 0, 4); if (u != 116u) return false;
        memcpy(&u, def + 0x3c, 4); if (u != 6u) return false;
        memcpy(&u, def + 0x78, 4); if (u != 0xc0u) return false;
        memcpy(&u, def + 0x12c, 4); if (u != 0) return false;
        if (!ApiRd(game + 0x33266b0u, &manager, 8) || manager == 0 || !ApiRd(manager, mgr_copy, 128)) return false;
        memcpy(&world, mgr_copy + 8, 8);
        if (world == 0) return false;
        return true;
    }

    bool Search(uintptr_t game, uint32_t invalid, uint32_t character, const float* o, float* approach) {
        unsigned char src[60];
        const uint32_t type = 116;
        typedef unsigned char (*SearchFn)(void*, uint32_t, const void*, float*, int);
        SearchFn search_fn = (SearchFn)(game + 0x6a8f00u);
#ifdef HEAVY_SEAF_UNIT_TEST
        if (g_test_search_override) search_fn = g_test_search_override;
#endif
        memset(controller, 0, sizeof controller);
        if (!ApiRd(manager, mgr_copy, 128)) return false;
        uintptr_t ctl = (uintptr_t)controller;
        memcpy(mgr_copy + 0x68, &ctl, 8);
        memcpy(controller + 0x30, o, 12);
        memset(src, 0, sizeof src);
        memcpy(src, &type, 4);
        memcpy(src + 8, &invalid, 4);
        memcpy(src + 12, &character, 4);
        memcpy(src + 16, o, 12);
        memcpy(src + 28, &invalid, 4);
        memcpy(approach, o, 12);
        return search_fn(mgr_copy, 0, src, approach, 1) != 0;
    }
};

/* 0 sent, 1 waiting, 2 unsupported, 3 exhausted. Only a normal service
 * can dispatch. Deferred and provisional results consume no reservations. */
static int CallSeaf(uintptr_t game, int squad, uint32_t call_type, const float* beacon, HeavySiteSample& sample, bool survey = false)
{
    static const unsigned char DISPATCH[] = { 0x48,0x89,0x5c,0x24,0x18,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8d,0xac,0x24,0xb0,0xfc,0xff,0xff,0x48,0x81,0xec,0x50,0x04,00,0x00,0x48,0x8b,0x05,0x3a,0x02,0xf9,0x01 };
    static const char DISPATCH_PAT[] = "48 89 5C 24 18 55 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 B0 FC FF FF 48 81 EC 50 04 00 00 48 8B 05 3A 02 F9 01";
    alignas(16) unsigned char front[0x8a0];
    unsigned char d[38];
    uintptr_t ai = 0;
    uint32_t owner = 0, character = 0, invalid = 0, roster = 0;
    float origin[3], approach[3];
    int ok = 0;
    int ring, ang, hz;
    if (call_type == CUSTOM_SQUAD_WAIT) return 1;
    if (call_type != 116u && (call_type < CUSTOM_SQUAD_BASE || call_type >= CUSTOM_SQUAD_BASE + 4u)) return 2;
    HeavyTerrain terrain;
    if (!terrain.Open(game)) return 2;
    {
        int dispatch_ok = (g_api->size >= offsetof(HfApi, code_matches) + sizeof g_api->code_matches &&
                           g_api->code_matches != NULL && g_api->code_matches(game + 0x6abdb0u, DISPATCH_PAT));
        if (!dispatch_ok) {
            if (!ApiRd(game + 0x6abdb0u, d, sizeof d) ||
                (memcmp(d, DISPATCH, sizeof d) != 0 && !(d[0] == 0xE9 && memcmp(d + 5, DISPATCH + 5, sizeof d - 5) == 0)))
                return 2;
        }
    }
    if (call_type == 116u && (!ApiRd(game + DIRECTOR_RVA, &ai, 8) || ai < 0x10000 || !ApiRd(ai + 0x518acu, &roster, 4) || roster == 0)) return 1;
    if (!ApiRd(game + 0x3483c34u, &invalid, 4)) return 2;
    if (!ResolveLivingHostMissionGround(game, &owner, &character, origin)) return 1;
    const float host_xy[2] = {origin[0], origin[1]};
    if (beacon != NULL && Finite3(beacon)) memcpy(origin, beacon, 12);
    if (squad > 0 || !beacon) {
        int live_diff_cw = HeavyReadMissionDifficulty(game);
        int cw = (beacon == NULL && OptionsEffectiveCloneWars(live_diff_cw));
        float spread = cw ? 58.0f : 44.0f;
        float step_ang = cw ? 1.5707963f : 2.0944f;
        origin[0] += spread * cosf((float)squad * step_ang);
        origin[1] += spread * sinf((float)squad * step_ang);
    }
    {
        static const float dz[5] = { 0.0f, 3.0f, -3.0f, 6.0f, -6.0f };
        static const float ringd_std[3] = { 0.0f, 15.0f, 30.0f };
        static const float ringd_cw[5] = { 0.0f, 20.0f, 45.0f, 80.0f, 120.0f };
        int live_diff_rings = HeavyReadMissionDifficulty(game);
        int cw_rings = (beacon == NULL && OptionsEffectiveCloneWars(live_diff_rings));
        const float* ringd = cw_rings ? ringd_cw : ringd_std;
        HeavySiteCursor& plan = beacon ? g_manual_plan : g_wave_plan;
        if (!HeavySiteCanContinue(beacon != NULL, squad)) return HEAVY_SITE_INVALIDATED;
        const ULONGLONG started = HeavyNowMs();
        if (survey && (!plan.CanSurvey() || started < plan.last ||
                       !plan.Same(owner, character, squad, call_type, cw_rings != 0)))
            return HEAVY_SITE_INVALIDATED;
        plan.BeginTurn(started, owner, character, squad, call_type, cw_rings != 0);
        if (!beacon && !squad && plan.turns == 1u) {
            if (cw_rings && call_type == 116u &&
                g_lead_timing.owner == owner && g_lead_timing.character == character)
                plan.regular_at = g_lead_timing.ordinal;
            g_lead_timing = {};
        }
        const uint64_t version = plan.generation;
        sample.first = plan.next;
        sample.turn = plan.turns;
        sample.age = plan.last - plan.started;
        sample.generation = version;
        HeavyProtection scene;
        bool captured = false;
        const HeavyRay ray = plan.Outer() ? HeavyTerrainRay(game) : nullptr;
        if (plan.Outer() && !ray) return 3;
        while (plan.Pending() && !ok) {
            float o[3];
            const uint64_t before = HeavySiteClock();
            bool projected = true;
            if (plan.Outer()) {
                // The primary rings are centred on a squad offset (+58 m).
                // Re-centre on the live host and find the actual mesa floor.
                static const float radii[] = {45, 68, 92, 115};
                const unsigned i = plan.next - HeavyWideProbes;
                const float angle = (i % 8 + .5f + .25f*(i/8) + squad*2) * .7853982f;
                o[0] = host_xy[0] + radii[i/8] * cosf(angle);
                o[1] = host_xy[1] + radii[i/8] * sinf(angle);
                o[2] = origin[2];
                projected = HeavySurface(ray, o, o[2]);
                ++sample.outer;
            } else {
                const HeavySitePoint candidate = HeavySiteAt(plan.Ordinal());
                ring = (int)candidate.ring;
                ang = (int)candidate.angle;
                hz = (int)candidate.height;
                o[0] = origin[0] + ringd[ring] * cosf((float)ang * 0.7853982f);
                o[1] = origin[1] + ringd[ring] * sinf((float)ang * 0.7853982f);
                o[2] = origin[2] + dz[hz];
            }
            const bool found = projected && terrain.Search(game, invalid, character, o, approach);
            const uint64_t after = HeavySiteClock();
            const bool finite = found && Finite3(approach) && Finite3((const float*)(terrain.controller + 0x650));
            const auto* ground = (const float*)(terrain.controller + 0x650);
            if (finite && !captured) {
                if (plan.generation != version || !HeavyCollectProtection(game, scene)) {
                    sample.Probe(before, after, found, finite, false);
                    return HEAVY_SITE_INVALIDATED;
                }
                captured = true;
            }
            const bool separate = finite && FarFromWave(ground, beacon, host_xy) &&
                HeavyClearOfFlights(ground, 0) && scene.Clear(ground) &&
                (!plan.Outer() || HeavyOuterPad(ray, ground, host_xy));
            sample.Probe(before, after, found, finite, separate);
            if (plan.generation != version || !HeavySiteCanContinue(beacon != NULL, squad))
                return HEAVY_SITE_INVALIDATED;
            plan.terrain_seen |= found;
            if (survey && separate) {
                // Only the ordinal is retained. Re-test with a fresh origin
                // and the normal service's full checks before any action.
                plan.provisional_used = true;
                plan.wait_for_service = true;
                sample.recheck = 1;
                return HEAVY_SITE_RECHECK;
            }
            ++plan.next;
            if (plan.next == HeavyWideProbes && !plan.terrain_seen && cw_rings && call_type == 116u &&
                HeavyTerrainRay(game)) {
                // Start on a fresh turn, preserving the primary budget and cursor.
                plan.limit += HeavyOuterProbes;
                return HEAVY_SITE_DEFER;
            }
            if (!separate && !plan.Outer() && cw_rings && !beacon && !sample.invalid && HeavySiteFrequency()) {
                const uint64_t elapsed_us = HeavySiteUs(after - before, HeavySiteFrequency());
                if (squad > 0) plan.MissedFollowup(elapsed_us, !found);
                else if (!found) plan.MissedLeadSite(elapsed_us);
            }
            if (survey && (plan.next + 1u >= plan.limit || plan.next == plan.regular_at)) return HEAVY_SITE_DEFER;
            if (separate) ok = 1;
            else if (plan.Pending() && HeavySiteBudgetSpent(sample, HeavySiteFrequency(), HeavySiteClock()))
                return HEAVY_SITE_DEFER;
        }
        if (ok) {
            uint32_t host_now = 0, actor_now = 0;
            float fresh_host[3];
            if (!ResolveLivingHostMissionGround(game, &host_now, &actor_now, fresh_host) ||
                host_now != owner || actor_now != character || plan.generation != version ||
                (sample.outer && !HeavyOuterPad(ray, (const float*)(terrain.controller + 0x650), fresh_host)) ||
                !HeavyCollectProtection(game, scene) || !scene.Clear((const float*)(terrain.controller + 0x650)) ||
                !HeavyClearOfFlights((const float*)(terrain.controller + 0x650), 0) ||
                plan.generation != version || !HeavySiteCanContinue(beacon != NULL, squad))
                return HEAVY_SITE_INVALIDATED;
        }
    }
    if (survey) return HEAVY_SITE_INVALIDATED;
    if (!ok) return 3;
    const bool custom = call_type >= CUSTOM_SQUAD_BASE;
    const auto commit_site = [&]() {
        memcpy(g_last_seaf_landing, terrain.controller + 0x650, 12);
        g_have_last_seaf_landing = 1;
        if (g_wave_sites < 6) memcpy(g_wave_site[g_wave_sites++], terrain.controller + 0x650, 12);
    };
    memcpy(front, terrain.controller + 0x40, sizeof front);
    memcpy(front + 0x3a4, &character, 4);
    memcpy(front + 0x3b4, &invalid, 4);
    memcpy(front + 0x3f8, &invalid, 4);
    sample.dispatch_begin = HeavySiteClock();
    if (custom) {
        // Site search is serialized. A refused enqueue must leave its
        // landing available on the next turn, even for the same beacon.
        const uint64_t epoch = g_wave_epoch;
        const float* landing = (const float*)(terrain.controller + 0x650);
        const uint64_t reservation = HeavyRecordAdmittedSeafShuttle(
            HeavyNowMs(), g_inflight_last_living >= 0 ? g_inflight_last_living : 0, seaf::shuttle_resource, landing);
        g_custom_site_pending = true;
        const int queued = heavy_seaf_spawn_squad(call_type - CUSTOM_SQUAD_BASE, landing, reservation);
        g_custom_site_pending = false;
        if (!queued) { heavy_seaf_cancel_support(reservation); return 1; }
        if (epoch == g_wave_epoch) commit_site();
    } else {
        // On 25480438 the dispatcher uses argument 4 for the airborne
        // origin (+0x6AD645). Its default yaw points at the caller. Set
        // the explicit forward vector (+0x6ACFDA), leaving the native
        // ground result at front+0x610 and the roster untouched.
        uintptr_t row, payload;
        uint32_t count;
        uint64_t pair[2];
        float transform[16];
        if (!ApiRd(game + 0x37cb600u + 116u * 8u, &row, 8) || row < 0x10000 ||
            !ApiRd(row + 0xA0, &count, 4) || count != 2 ||
            !ApiRd(row + 0x98, &payload, 8) || payload < 0x10000 ||
            !ApiRd(payload, pair, sizeof pair) || pair[0] != seaf::cargo_resource ||
            pair[1] != seaf::shuttle_resource ||
            !seaf::next_approach((const float*)(terrain.controller + 0x650), transform)) return 2;
        memcpy(approach, transform + 12, 12);
        front[0x3BD] = 1;
        memcpy(front + 0x3C0, transform + 4, 12);
        commit_site();
        /* Disassembled game.dll+0x6ABDB0 (1,564 instructions) + SDK 16 ActivateDetour:
         * Must pass full 10-argument HfFn_ActivateStratagemBeacon signature so [rsp+0x38..0x50]
         * (s7..s10) are deterministically zeroed across all hooked detours. */
        HfFn_ActivateStratagemBeacon dispatch_fn =
            (g_api->size >= offsetof(HfApi, hook_function) + sizeof(void*) && g_api->function != NULL)
                ? hf_fn_ActivateStratagemBeacon(g_mod)
                : NULL;
        if (dispatch_fn == NULL) dispatch_fn = (HfFn_ActivateStratagemBeacon)(game + 0x6abdb0u);
#ifdef HEAVY_SEAF_UNIT_TEST
        if (g_test_activate_override) dispatch_fn = g_test_activate_override;
#endif
        unsigned bc = HeavyBreadcrumbEnter(HEAVY_BC_CALL_SEAF, 0u, character, call_type);
        (void)dispatch_fn((void*)terrain.manager, -1, owner, approach, front, call_type, 0ULL, 0ULL, 0ULL, 0ULL);
        HeavyBreadcrumbLeave(bc, 1);
    }
    return 0;
}

/* Called at most once per turn. Healthy calls stop producing routine timing
 * samples after the first 64 on a mission. Retain individual slow reports. */
static unsigned g_site_reports;
#ifdef HEAVY_SEAF_UNIT_TEST
static HeavySiteSample g_last_site_sample;
#endif

static void ReportHeavySite(const HeavySiteSample& sample, int squad, int rc,
                            int manual, ULONGLONG elapsed)
{
#ifdef HEAVY_SEAF_UNIT_TEST
    g_last_site_sample = sample;
#endif
    if (!sample.checks && elapsed < 200) return;
    const uint64_t freq = HeavySiteFrequency();
    const bool valid = !sample.invalid && freq != 0;
    const auto micros = [freq](uint64_t ticks) { return (unsigned long long)HeavySiteUs(ticks, freq); };
    const unsigned long long total_us = micros(sample.Wall());
    // The first blocked site can consume all 64 normal reports. Preserve
    // later turns over one 60 Hz frame budget or the coarse 50 ms fallback.
    if (g_site_reports >= 64 && elapsed < 50 && (!valid || total_us < 16667ULL)) return;
    if (g_site_reports < 64) ++g_site_reports;
    Log("SEAF_SITE: lane=%s squad=%d rc=%d valid=%d probes=%u miss=%u bad=%u near=%u hit=%u "
        "total_us=%llu search_us=%llu probe_us=%llu worst_us=%llu worst_at=%u dispatch_us=%llu other_us=%llu "
        "first=%u turn=%u age_ms=%llu version=%llu outer=%u",
        manual ? "manual" : "wave", squad + 1, rc, valid ? 1 : 0, sample.checks,
        sample.misses, sample.nonfinite, sample.nearby, sample.accepted, total_us,
        micros(sample.Search()), micros(sample.native), micros(sample.longest), sample.peak_index,
        micros(sample.Dispatch()), micros(sample.Outside()), sample.first, sample.turn,
        (unsigned long long)sample.age, (unsigned long long)sample.generation, sample.outer);
}

static void HeavyObserveFollowTiming(const HeavySiteSample& sample, int squad, int rc, bool survey)
{
    HeavySiteCursor& plan = g_wave_plan;
    HeavyFollowTiming& hint = g_follow_timing;
    if (sample.invalid || !sample.checks || plan.generation != sample.generation ||
        plan.type != 116u || plan.limit != 165u || squad > 1 ||
        (rc && rc != HEAVY_SITE_DEFER && rc != HEAVY_SITE_RECHECK) ||
        (hint.learned && (hint.owner != plan.owner || hint.character != plan.character))) {
        HeavyForgetFollowTiming();
        return;
    }
    if (!squad) {
        if (hint.led) hint = {}; // another leader without the expected follower
        else if (!rc && hint.learned) hint.led = true;
        return;
    }
    // Learn only the first six complete automatic follower turns.
    // A skipped, multi-probe or nonempty turn breaks the prefix permanently.
    if (squad == 1 && sample.turn <= 6u && sample.turn == plan.slow_follow_prefix + 1u &&
        plan.next == sample.turn && rc == HEAVY_SITE_DEFER && !plan.spread_from && !plan.provisional_used &&
        sample.checks == 1u && sample.misses == 1u) {
        const uint64_t us = HeavySiteUs(sample.native, HeavySiteFrequency());
        if (us >= HEAVY_SITE_TURN_US && us < 16667u) ++plan.slow_follow_prefix;
    }
    if (sample.turn == 1u) {
        // The center already consumed the turn. Keep cheap work, nearby
        // rejections and the existing slow-center spread policy unchanged.
        plan.follow_prefix = rc == HEAVY_SITE_DEFER && sample.checks == 1u && sample.misses &&
                             !plan.spread_from && HeavySiteUs(sample.native, HeavySiteFrequency()) >= HEAVY_SITE_TURN_US;
        if (hint.led && plan.follow_prefix) {
            plan.early_follow_base = true;
            plan.regular_at = 1u; // no speculative hit and mandatory duplicate query
            plan.follow_prefix = false;
        }
        hint = {};
    } else if (sample.turn == 2u) {
        plan.follow_prefix = plan.follow_prefix && survey && sample.first == 1u &&
                             sample.checks == 1u && sample.misses && plan.spread_from == 2u;
    } else if (sample.turn == 3u && plan.follow_prefix && !rc && !survey &&
               sample.first == 2u && sample.checks == 1u && sample.accepted &&
               HeavySiteUs(sample.native, HeavySiteFrequency()) < 16667u) {
        // A full-budget center, then a >=16.667 ms empty +3 m point,
        // then regular success under one frame at the first 20 m base.
        hint = {plan.owner, plan.character, true, false};
    }
}

/* Logs a call-in that held the game thread long enough to be felt as a hitch. */
static int TimedCallSeaf(uintptr_t game, int squad, uint32_t call_type, const float* beacon, int* used = NULL, bool survey = false)
{
    if (used) *used = 0;
    if (HeavySiteSearchBusy) return HEAVY_SITE_DEFER;
    HeavySiteSearchBusy = true;
    ULONGLONG at = GetTickCount64();
    HeavySiteSample sample = {};
    sample.invalid = HeavySiteFrequency() == 0;
    sample.begin = HeavySiteClock();
    const int rc = CallSeaf(game, squad, call_type, beacon, sample, survey);
    sample.Finish(HeavySiteClock());
    if (used) *used = sample.checks > 0;
    if (!beacon && (squad || g_follow_timing.learned))
        HeavyObserveFollowTiming(sample, squad, rc, survey);
    HeavySiteCursor& plan = beacon ? g_manual_plan : g_wave_plan;
    // A slow miss already ends this turn. Avoid immediately stacking a
    // fresh optional leader search on the next frame. Never defer a regular
    // service or the final survey opportunity.
    if (rc == HEAVY_SITE_DEFER && !beacon && !squad && plan.type == 116u && plan.limit == 165u &&
        plan.generation == sample.generation && !sample.invalid && sample.misses == sample.checks &&
        plan.next + 2u < plan.limit && plan.next + 1u != plan.regular_at &&
        HeavySiteUs(sample.longest, HeavySiteFrequency()) >= 16667u)
        plan.recover_frame = true;
    // A provisional hit would force the regular service to repeat this
    // query. If the last leader paid a frame for it, leave that one point
    // to the regular service next time. A changed result resumes the sweep.
    if (!rc && !beacon && !squad && plan.type == 116u && plan.limit == 165u &&
        plan.generation == sample.generation && !sample.invalid && sample.accepted &&
        sample.checks == 1u && sample.first && HeavySiteUs(sample.native, HeavySiteFrequency()) >= 16667u)
        g_lead_timing = {plan.owner, plan.character, plan.LeadOrdinal(sample.first)};
    if (rc != HEAVY_SITE_DEFER && rc != HEAVY_SITE_RECHECK && (rc != 1 || sample.checks)) plan.Clear();
    HeavySiteSearchBusy = false;
    ULONGLONG took = GetTickCount64() - at;
    ReportHeavySite(sample, squad, rc, beacon != NULL, took);
    if (took >= 200)
        Log("SEAF call-in: squad %d took %llu ms (%s)", squad + 1, (unsigned long long)took,
            rc == 0 ? "sent" : rc == 1 ? "not on the ground yet" : rc == 2 ? "call-in code mismatch" :
            rc == HEAVY_SITE_DEFER ? "search pending" :
            rc == HEAVY_SITE_RECHECK ? "site to recheck" :
            rc == HEAVY_SITE_INVALIDATED ? "inactive request" : "no landing site");
    return rc;
}

static uint32_t g_call_type;
static int g_call_ready;

static void RegisterCallIn(void)
{
    HfStratagem call;
    memset(&call, 0, sizeof call);
    call.size = (uint32_t)sizeof call;
    call.base = HF_STRATAGEM_AMG43_MACHINE_GUN_SENTRY;
    call.name = "local/heavy_seaf_presence/reinforcement";
    // Use the same verified pack order as the shuttle guns, even on joiners.
    if (OptionsVerifiedEmpirePack()) {
        call.title = "Imperial Squad Reinforcement";
        call.description = "The local Imperial garrison sends a stormtrooper squad to the beacon. Host and solo calls can receive two additional squads if capacity allows.";
    } else if (OptionsVerifiedClonesPack()) {
        call.title = "Republic Clone Squad";
        call.description = "The Grand Army of the Republic deploys a clone trooper squad to the beacon. Host and solo calls can receive two additional squads if capacity allows.";
    } else {
        call.title = "SEAF Reinforcement";
        call.description = "Heavy SEAF Presence sends a squad to the beacon. Host and solo calls can receive two additional squads if capacity allows.";
    }
    call.code = "LRLRUD";
    call.cooldown = 90.0f;
    call.uses = -1;
    call.category = HF_CATEGORY_SUPPLY;
    call.beam = HF_BEAM_BLUE;
    g_call_type = g_api->add_stratagem(g_mod, &call);
    if (g_call_type == 0) Log("%s stratagem was refused", call.title);
    else Log("%s stratagem registered, code LRLRUD, type %u", call.title, g_call_type);
}

/* A private copy of the SEAF squad's payload, so this row does not share the vanilla stratagem's pointer. */
static uint64_t g_seaf_payload[8];

/* The stratagem is a normal supply stratagem. A few delivery fields are pointed at the game's SEAF drop,
 * and the icon is the SOS beacon's. The rest of the row, including HellForge's own bookkeeping, stays put. */
static void PrepareCallIn(void)
{
    uintptr_t game;
    uintptr_t from = 0;
    uintptr_t to;
    uintptr_t sos = 0;
    unsigned char donor[400];
    uint64_t payload = 0;
    uint64_t package = 0;
    uint64_t icon = 0;
    uint64_t ours = 0;
    uint32_t delivery = 0;
    uint32_t count = 0;
    uint32_t waves = 0;
    uint32_t mark = 0;
    uint32_t type = 0;
    uint8_t stick = 0;
    if (g_call_type == 0) return;
    game = g_api->module_base("game.dll", NULL);
    if (game == 0) return;
    to = g_api->stratagem_row(g_call_type);
    if (to == 0 || !ApiRd(to + 0x3c, &delivery, 4) || !ApiRd(to + 0x98, &ours, 8)) return;
    if (delivery == 6u && ours == (uint64_t)(uintptr_t)g_seaf_payload) {
        if (!g_call_ready) {
            g_call_ready = 1;
            Log("SEAF Reinforcement ready. Host and solo calls can receive up to two extra squads. Constant drops are %s.", OptionsConstant() ? "on" : "off");
        }
        return;
    }
    if (!ApiRd(game + 0x37cb600u + 116u * 8u, &from, 8) || from == 0 || !ApiRd(from, donor, sizeof donor)) return;
    memcpy(&type, donor + 0, 4);
    memcpy(&delivery, donor + 0x3c, 4);
    memcpy(&waves, donor + 0x12c, 4);
    memcpy(&payload, donor + 0x98, 8);
    memcpy(&count, donor + 0xA0, 4);
    memcpy(&package, donor + 0xA8, 8);
    memcpy(&mark, donor + 0x78, 4);
    if (type != 116u || delivery != 6u || waves != 0 || mark != 0xc0u || payload == 0 || count < 1u || count > 8u) {
        static int said;
        if (!said) { said = 1; Log("SEAF Reinforcement: this build's SEAF stratagem does not match, so the call-in was left unchanged"); }
        return;
    }
    if (!ApiRd((uintptr_t)payload, g_seaf_payload, (size_t)count * 8u)) return;
    payload = (uint64_t)(uintptr_t)g_seaf_payload;
    delivery = 6u;
    waves = 0;
    stick = donor[0x170];
    if (!ApiWr(to + 0x3c, &delivery, 4) || !ApiWr(to + 0x54, donor + 0x54, 16) || !ApiWr(to + 0x70, donor + 0x70, 12) ||
        !ApiWr(to + 0x98, &payload, 8) || !ApiWr(to + 0xA0, &count, 4) || !ApiWr(to + 0xA8, &package, 8) ||
        !ApiWr(to + 0x12c, &waves, 4) || !ApiWr(to + 0x170, &stick, 1)) {
        static int said;
        if (!said) { said = 1; Log("SEAF Reinforcement: could not turn the stratagem into a SEAF drop"); }
        return;
    }
    if (ApiRd(game + 0x37cb600u + (uintptr_t)HF_STRATAGEM_SOSBEACON * 8u, &sos, 8) && sos != 0 && ApiRd(sos + 0xb0, &icon, 8) && icon != 0)
        ApiWr(to + 0xb0, &icon, 8);
}

/* The native throw requests one squad. Only host and solo throws can queue follow-ups. */
static int g_call_left;
static int g_call_k;
static float g_beacon[3];
static int g_have_beacon;
/* The SDK stamps updates monotonically for a session. Remember all identities
 * on one update, not just the last support callback. The four support types
 * and the registered Heavy beacon each permit up to four local throwers. */
struct HeavyCallSeen {
    uint64_t update;
    uint32_t type[20], thrower[20];
    unsigned count;
};
static HeavyCallSeen g_call_seen;
static uint64_t g_call_floor;
static int g_call_exited;
static uint32_t g_call_thrower;
struct HeavyQueuedCall {
    uint64_t stamp;
    ULONGLONG started;
    uint32_t thrower;
    float beacon[3];
};
static HeavyQueuedCall g_call_wait[3]; /* One active and at most three other owners. */
static unsigned g_call_waiting;
static uint64_t g_call_event;
static ULONGLONG g_call_started;
static int g_call_dispatching;
/* The registered Heavy call has a 90 s cooldown. Never resume an old
 * follow-up when another throw can be legal. There is no ticket here. */
static const ULONGLONG kHeavyCallWindowMs = 90000ULL;

/* Initialization is once per session, before subscribing on the game thread.
 * Never reset the stamp based on an arbitrary incoming low update. */
static void HeavyResetCallSession(void)
{
    HeavyResetConfirmedDifficulty();
    HeavyResetWaveSearch();
    g_manual_plan.Clear();
    g_manual_landing_valid=false;
    g_call_seen=HeavyCallSeen{};
    g_call_floor=g_call_event=g_call_started=0;
    g_call_thrower=g_call_waiting=0;
    g_call_dispatching=g_have_beacon=g_call_left=g_call_k=g_call_exited=0;
    memset(g_beacon,0,sizeof g_beacon);
    memset(g_call_wait,0,sizeof g_call_wait);
}

static void HeavyBeginCall(const HeavyQueuedCall& call)
{
    g_manual_plan.Clear();
    g_manual_landing_valid=false;
    g_call_started=call.started;
    g_call_event=call.stamp;
    g_call_thrower=call.thrower;
    memcpy(g_beacon,call.beacon,sizeof g_beacon);
    g_have_beacon=g_call_k=1;
    g_call_left=2;
    if (g_wave_sites+g_custom_site_pending<3) memcpy(g_wave_site[g_wave_sites++],g_beacon,sizeof g_beacon);
}

static void HeavyEndCall(const char* reason)
{
    g_manual_plan.Clear();
    if (g_have_beacon && g_call_left && reason)
        Log("SEAF Reinforcement: %s; abandoning %d unissued follow-up(s)",reason,g_call_left);
    g_manual_landing_valid=false;
    g_have_beacon = g_call_left = g_call_k = 0;
    g_call_started = g_call_event = 0;
    g_call_thrower=0;
    memset(g_beacon,0,sizeof g_beacon);
    if (g_call_waiting) {
        HeavyBeginCall(g_call_wait[0]);
        --g_call_waiting;
        memmove(g_call_wait,g_call_wait+1,g_call_waiting*sizeof g_call_wait[0]);
        g_call_wait[g_call_waiting]=HeavyQueuedCall{};
    }
}

static void HeavyAbandonCalls(const char* reason)
{
    if (g_call_waiting) Log("SEAF Reinforcement: %s; abandoning %u queued request(s)",reason,g_call_waiting);
    g_call_waiting=0;
    memset(g_call_wait,0,sizeof g_call_wait);
    HeavyEndCall(reason);
}

static void HeavyExpireCall(ULONGLONG now)
{
    if (g_have_beacon && (now<g_call_started || (g_call_waiting && now<g_call_wait[g_call_waiting-1].started)))
        HeavyAbandonCalls("clock reset");
    while (g_have_beacon && now-g_call_started>=kHeavyCallWindowMs)
        HeavyEndCall("expired");
}

static int HeavyFirstCall(const HfStratagemEvent* call)
{
    const uint64_t stamp=call->info.update;
    if (stamp<g_call_floor || (stamp==g_call_floor && g_call_exited) || stamp<g_call_seen.update) return 0;
    if (stamp!=g_call_seen.update) {
        g_call_seen.update=stamp;
        g_call_seen.count=0;
    }
    for (unsigned i=0;i<g_call_seen.count;i++)
        if (g_call_seen.type[i]==call->type && g_call_seen.thrower[i]==call->thrower) return 0;
    if (g_call_seen.count>=20u) return 0;
    const unsigned i=g_call_seen.count++;
    g_call_seen.type[i]=call->type;
    g_call_seen.thrower[i]=call->thrower;
    return 1;
}

static void HeavyProtectionEnd();
static void HeavyCallBoundary(HfMod*,const HfEventInfo* info,void*)
{
    if (!info || info->kind!=HF_ON_STATE || info->size<sizeof(HfStateEvent)) return;
    const HfStateEvent* e=(const HfStateEvent*)info;
    if (e->from==e->to || (e->from!=HF_STATE_MISSION && e->to!=HF_STATE_MISSION)) return;
    const uint64_t stamp=info->update;
    if (stamp<g_call_floor) return;
    const int entering=e->to==HF_STATE_MISSION;
    if (g_call_exited && stamp==g_call_floor) return; /* duplicate exit or same-stamp entry */
    /* Exit and re-entry can both precede the next director tick. Retire
     * outgoing admissions here, never on entry when new callbacks can
     * already have supplied their own reservations and recent IDs. */
    if (!entering) {
        HeavyProtectionEnd();
        SteeringTick(false);
        heavy_seaf_squads_exit();
        heavy_squad_pool_exit();
        HeavyClearInflightSeaf();
        HeavyClearRecentSeafSpawns();
    }
    if (!entering || stamp != g_call_floor) {
        ++g_wave_epoch;
        HeavyResetConfirmedDifficulty();
        g_custom_site_pending = false;
        HeavyLaatMissionBoundary(entering != 0);
        if (entering && HeavyIsHostOrSolo()) heavy_squad_pool_enter();
        HeavyResetWaveSearch();
        g_manual_plan.Clear();
    }
    while (g_have_beacon && (g_call_event<stamp || (!entering && g_call_event==stamp)))
        HeavyEndCall("mission changed");
    /* Endpoint is inclusive on entry and exclusive on exit, even at UINT64_MAX. */
    g_call_floor=stamp;
    g_call_exited=!entering;
    if (g_call_seen.update<g_call_floor) {
        g_call_seen.count=0;
        g_call_seen.update=g_call_floor;
    }
}

static int HeavyIsHostOrSolo(void)
{
    HfSession s;
    if (!g_api || !g_mod || !g_api->session) return 0;
    memset(&s, 0, sizeof s);
    s.role = 0xFFFFFFFFu;
    g_api->session(g_mod, &s);
    return s.role == HF_SESSION_SOLO || s.role == HF_SESSION_HOST;
}

#include "seaf_laat_combat.h"
#include "seaf_squads/friendly_fire.h"

// Direct beacons have no director reservation. Book only a cleared flight,
// before the native constructor can re-enter the host's spawn handlers.
extern "C" uint64_t heavy_seaf_admit_support(uintptr_t game, const float* landing)
{
    const uint64_t epoch = g_wave_epoch;
    if (!HeavyFlightAuthority(epoch)) return 0;
    const int difficulty = HeavyReadMissionDifficulty(game);
    if (!difficulty) return 0;
    int ceiling = 0;
    OptionsResolveForDifficulty(difficulty, nullptr, nullptr, nullptr, nullptr, &ceiling);
    if (!HeavyCanAdmitSeafSpawn(game, ceiling, nullptr, nullptr, nullptr) || !HeavyFlightAuthority(epoch)) return 0;
    return HeavyRecordAdmittedSeafShuttle(HeavyNowMs(), g_inflight_last_living, seaf::shuttle_resource, landing);
}

// Full entity identities, never engine pointers. A new avatar or an unreadable
// player restarts the observation window for the whole squad.
struct HeavySeparation {
    struct Track { uint32_t id, unit; ULONGLONG since, last; };
    Track rows[CD_EM_MAX_CAPACITY];
    uint32_t players[4];
    unsigned next;
};
static HeavySeparation g_separation;

static void HeavyResetStragglers()
{
    if (g_separation.players[0]) memset(&g_separation, 0, sizeof g_separation);
}

static bool HeavyHidden(HeavyRay ray, const float* player, const float* soldier)
{
    const float x = soldier[0]-player[0], y = soldier[1]-player[1], z = soldier[2]-player[2];
    if (x*x + y*y <= 220.f*220.f) return false;
    const float length = sqrtf(x*x + y*y + z*z);
    if (!isfinite(length) || length > 4096.f) return false;
    const float dir[3] = {x/length, y/length, z/length};
    // Require interior blockers on both sightlines. A miss, a self-hit,
    // or hitting the trooper itself is never evidence for retirement.
    for (float height : {1.3f, 2.4f}) {
        const float eye[3] = {player[0], player[1], player[2]+height};
        alignas(16) float hit[16] = {};
        if (ray(0x80000004u, eye, dir, length, 0, hit, 1) != 1 || !Finite3(hit)) return false;
        const float d = (hit[0]-eye[0])*dir[0] + (hit[1]-eye[1])*dir[1] + (hit[2]-eye[2])*dir[2];
        if (!(d > 4.f && d < length-4.f)) return false;
        for (int axis = 0; axis < 3; ++axis)
            if (fabsf(hit[axis]-eye[axis]-dir[axis]*d) > .5f) return false;
    }
    return true;
}

static int HeavyStraggler(uintptr_t game, uintptr_t factory, uint32_t invalid, uint32_t capacity,
                          const HeavyActor* actors, const uint32_t* slots, int count, int cap)
{
    // Begin observing before the last wave. Distance alone never frees a seat.
    const HeavyRay ray = count > 0 && count >= cap - 18 ? HeavyTerrainRay(game) : nullptr;
    HeavyMotionView motion;
    HeavyPlayers living{};
    uintptr_t players;
    uint32_t size;
    if (!ray || !motion.Open(game, true) ||
        !ApiRd(game + 0x3326468u, &players, 8) || players < 0x10000 ||
        !ApiRd(players + 0x84, &size, 4) || !size || size > 4 ||
        !HeavyReadPlayers(game, factory, players, invalid, capacity, actors, &motion, living) || !living.count) {
        HeavyResetStragglers();
        return -1;
    }
    auto& s = g_separation;
    if (memcmp(s.players, living.ids, sizeof s.players)) {
        HeavyResetStragglers();
        memcpy(s.players, living.ids, sizeof s.players);
    }
    const ULONGLONG now = HeavyNowMs();
    // Six quarter-second services cover the 96-troop cap. Discard stale
    // observations if the host pauses or the game misses a sweep.
    int candidate = -1;
    for (int i = 0; i < count && i < 16; ++i) {
        if (s.next >= (unsigned)count) s.next = 0;
        const unsigned k = s.next++, slot = slots[k];
        const HeavyActor& a = actors[slot];
        auto& t = s.rows[slot];
        float p[3];
        int32_t parent;
        uintptr_t health;
        uint32_t life;
        int32_t hp;
        bool hidden = motion.Read(a.id, p, nullptr, nullptr, &parent) && parent == -1 &&
                      HeavyRiding(game, a.id) == 0 && HeavyLaatAccessHealthRecord(game, a.id, &health, &hp) &&
                      hp > 0 && ApiRd(health + 0x19C, &life, 4) && life < 2;
        for (unsigned j = 0; hidden && j < living.count; ++j)
            hidden = HeavyHidden(ray, living.pos[j], p);
        if (!hidden) {
            t = {};
            continue;
        }
        if (t.id != a.id || t.unit != a.unit || now < t.last || now-t.last > 2500)
            t = {a.id, a.unit, now, now};
        t.last = now;
        if (candidate < 0 && count >= cap - HEAVY_PELICAN_CARGO_TROOPS && now-t.since >= 25000) {
            t = {};
            candidate = (int)k;
        }
    }
    return candidate;
}

static void OnCallIn(HfMod* mod, const HfEventInfo* event, void* user)
{
    const HfStratagemEvent* thrown;
    uint32_t n;
    (void)mod;
    (void)user;
    if (!HeavyIsHostOrSolo() || !g_api->game_state || g_api->game_state(mod)!=HF_STATE_MISSION) return;
    if (event == NULL || event->size < sizeof(HfStratagemEvent) || event->kind != HF_ON_STRATAGEM) return;
    thrown = (const HfStratagemEvent*)event;
    if (HeavyIsExcludedExtractionStratagem(thrown->type)) {
        extern int g_heavy_extraction_active;
        g_heavy_extraction_active = 1;
        return;
    }
    if (!Finite3(thrown->position)) return;
    for (n = 0; n < 4; n++) {
        if (g_support_types[n] == 0 || thrown->type != g_support_types[n]) continue;
        if (!HeavyFirstCall(thrown)) return;
        heavy_seaf_support_call(n, thrown->type, thrown->position);
        return;
    }
    if (!g_call_type || thrown->type != g_call_type || !HeavyFirstCall(thrown)) return;
    const ULONGLONG now=HeavyNowMs();
    HeavyExpireCall(now);
    HeavyQueuedCall request={};
    request.started=now;
    request.stamp=thrown->info.update;
    request.thrower=thrown->thrower;
    memcpy(request.beacon,thrown->position,sizeof request.beacon);
    if (g_have_beacon) {
        if (g_call_thrower==request.thrower) return;
        for (unsigned i=0;i<g_call_waiting;++i)
            if (g_call_wait[i].thrower==request.thrower) return;
        if (g_call_waiting>=3u) {
            Log("SEAF Reinforcement: follow-up queue full");
            return;
        }
        g_call_wait[g_call_waiting++]=request;
        return;
    }
    HeavyBeginCall(request);
    Log("SEAF Reinforcement: two follow-ups requested at the beacon");
}

static bool HeavySiteCanContinue(bool manual, int squad)
{
    if (!g_api || !g_api->game_state || g_api->game_state(g_mod) != HF_STATE_MISSION ||
        !HeavyIsHostOrSolo()) return false;
    if (!manual) return true;
    const ULONGLONG now = HeavyNowMs();
    return g_call_dispatching && g_have_beacon && g_call_k == squad && g_call_left > 0 &&
           now >= g_call_started && now - g_call_started < kHeavyCallWindowMs;
}

/* One original dispatch entry, one reservation. A stall before dispatch
 * consumes neither a squad nor an automatic-service opportunity. */
static int HeavyTryFollowup(ULONGLONG now,uintptr_t game,int admitted,int support)
{
    if (!g_have_beacon || g_call_left<=0 || g_call_dispatching) return 0;
    HeavyExpireCall(now);
    if (!g_have_beacon) return 0;
    if (!admitted) {
        HeavyEndCall("field ceiling or safety gate");
        return 0;
    }
    const uint32_t call_type=WaveCallTypeFor(support, g_manual_plan.type);
    const uint64_t dispatch_epoch=g_wave_epoch;
    const uint64_t update=g_call_event;
    const uint32_t thrower=g_call_thrower;
    g_have_last_seaf_landing=0;
    g_call_dispatching=1;
    int spent = 0;
    int rc=TimedCallSeaf(game,g_call_k,call_type,g_beacon,&spent);
    g_call_dispatching=0;
    if (dispatch_epoch!=g_wave_epoch) return 1;
    if (!HeavyIsHostOrSolo() || g_api->game_state(g_mod)!=HF_STATE_MISSION) {
        HeavyAbandonCalls("inactive owner");
        return 1;
    }
    /* A nested throw can expire the caller while dispatch is on the stack.
     * Charge the issued flight to this mission, never to the next caller's slots. */
    if (rc==0 && call_type==116u) { // Custom deliveries already own their reservation.
        HeavyRecordAdmittedSeafShuttle(now,g_inflight_last_living>=0?g_inflight_last_living:0,
            0x3EC790806D0B0540ULL,g_have_last_seaf_landing?g_last_seaf_landing:NULL,0);
    }
    if (!g_have_beacon || g_call_event!=update || g_call_thrower!=thrower) return 1;
    if (rc == HEAVY_SITE_DEFER) return 1;
    if (rc == HEAVY_SITE_INVALIDATED) {
        HeavyExpireCall(HeavyNowMs());
        return 1;
    }
    if (rc == 1) return spent; /* A pre-search wait leaves the service available. */
    if (rc!=0 && rc!=3) {
        HeavyAbandonCalls("unsupported call-in");
        return 0;
    }
    if (rc==0 && g_call_k==1 && g_have_last_seaf_landing) {
        memcpy(g_manual_landing,g_last_seaf_landing,sizeof g_manual_landing);
        g_manual_landing_valid=true;
    }
    ++g_call_k;
    --g_call_left;
    if (rc==0)
        Log("SEAF Reinforcement wave squad %d of 3 (%s)",g_call_k,call_type==116u?"regular SEAF":"SEAF support squad");
    else Log("SEAF Reinforcement: no landing site for squad %d",g_call_k);
    if (!g_call_left) HeavyEndCall(NULL);
    return rc==0 || spent;
}

/* Advance only the rejected part of an already started search. No
 * replenishment, capacity reconciliation or call is allowed here. The
 * regular service retains the final miss, validates capacity, picks the
 * active roster and re-queries any promising ordinal before committing. */
static void HeavySurveyPending(int remaining, int squad)
{
    if (HeavySiteSearchBusy || g_call_dispatching) return;
    const bool manual = g_have_beacon != 0;
    HeavySiteCursor& plan = manual ? g_manual_plan : g_wave_plan;
    if (!plan.CanSurvey()) return;
    if (manual ? (g_call_left <= 0 || g_call_k != plan.squad)
               : (remaining <= 0 || squad != plan.squad)) return;
    const uintptr_t game = g_api->module_base("game.dll", NULL);
    if (!game) return;
    if (!manual) {
        const int diff = HeavyReadMissionDifficulty(game);
        int cw = 0, enabled = 0, squads = 1, interval = 120000, ceiling = 24;
        OptionsResolveForDifficulty(diff, &cw, &enabled, &squads, &interval, &ceiling);
        if (!enabled) return;
    }
    const uint64_t version = plan.generation;
    if (manual) g_call_dispatching = 1;
    const int rc = TimedCallSeaf(game, plan.squad, plan.type, manual ? g_beacon : NULL, NULL, true);
    if (manual) g_call_dispatching = 0;
    if (version == plan.generation && rc != HEAVY_SITE_DEFER) plan.wait_for_service = true;
}

static HeavyLandingGate g_landing_gate;
int g_heavy_extraction_active;
static CdOperationMomentum g_heavy_momentum;
static CdAdaptiveFrontline g_heavy_adaptive;
static CdCampaignPhase g_heavy_last_arc_phase;
static int g_heavy_arc_logged;

static void HeavySampleSquadForDirector(uintptr_t game, int host_on_ground, float service_dt)
{
    int living_cnt = host_on_ground ? 1 : 0;
    HeavyPlayers living{};
    if (game != 0) {
        uintptr_t factory = 0, players = 0;
        uint32_t invalid = 0xFFFFFFFFu, size = 0;
        CdEmLayout layout = cd_em_resolve_hf(game, g_api->read);
        uintptr_t desc_base = 0;
        static HeavyActor s_dir_actors[CD_EM_MAX_CAPACITY];
        HeavyMotionView motion;
        if (ApiRd(game + 0x346bf98u, &factory, 8) && factory >= 0x10000 &&
            ApiRd(game + 0x348456cu, &invalid, 4) &&
            (desc_base = cd_em_records_base(factory, layout.records_offset)) != 0 &&
            ApiRd(desc_base, s_dir_actors, (size_t)layout.bounded_capacity * sizeof *s_dir_actors) &&
            motion.Open(game, true) &&
            ApiRd(game + 0x3326468u, &players, 8) && players >= 0x10000 &&
            ApiRd(players + 0x84, &size, 4) && size >= 1 && size <= 4 &&
            HeavyReadPlayers(game, factory, players, invalid, layout.capacity, s_dir_actors, &motion, living)) {
            living_cnt = (int)living.count;
        }
    }
    cd_adaptive_frontline_update(&g_heavy_adaptive, 0.0f,
                                 living.count >= 2 ? living.pos : nullptr, living_cnt);
    cd_operation_momentum_observe_tick(&g_heavy_momentum, living_cnt, g_heavy_extraction_active, (double)service_dt);
}

static void Tick(HfMod* mod, float dt, void* user)
{
    static float acc;
    static ULONGLONG mission_at;
    static ULONGLONG next_wave;
    static int armed;
    static int tries;
    static int wave_left;
    static int squad_k;
    static int sent;
    static int drop_stop;
    static int said_site;
    static int wave_held;
    static int waves;
    static int was_host;
    uintptr_t tpl = 0;
    uintptr_t game;
    int squad = 0;
    uint32_t state;
    ULONGLONG now;
    (void)user;
    if (g_seaf_cull_callback) return;
    if (!g_squads_tick_joined) HeavyEquipBeginFrame();
    OptionsMenuPoll(dt);
    state = g_api->game_state(mod);
    /* Authority and world boundaries cannot wait for a director interval.
     * Local queues may already exist before the first director service. */
    static int active_last_frame;
    static uint64_t current_wave_epoch;
    const uint64_t tick_epoch = g_wave_epoch;
    const int active = state == HF_STATE_MISSION && HeavyIsHostOrSolo();
    if (active && isfinite(dt) && dt >= 0.001f && dt <= 0.25f) {
        cd_adaptive_frontline_update(&g_heavy_adaptive, dt, nullptr, g_heavy_adaptive.living_players);
    }
    HeavyProtectionTick(state == HF_STATE_MISSION, active, dt);
    if (tick_epoch != g_wave_epoch) return;
    SteeringTick(active);
    if (tick_epoch != g_wave_epoch) return;
    if (g_wave_epoch != current_wave_epoch) {
        if (g_heavy_momentum.mission_landed) {
            int new_mom = cd_operation_momentum_complete_mission(&g_heavy_momentum);
            if (OptionsDirectorMode() == CD_DIRECTOR_CAMPAIGN_ARC) {
                Log("HEAVY_DIRECTOR_MOMENTUM: missions=%u score=%d", g_heavy_momentum.missions_played, new_mom);
            }
        }
        cd_adaptive_frontline_init(&g_heavy_adaptive);
        g_heavy_extraction_active = 0;
        g_heavy_arc_logged = 0;
        current_wave_epoch = g_wave_epoch;
        HeavyResetConfirmedDifficulty();
        mission_at = next_wave = 0;
        armed = tries = wave_left = wave_held = 0;
        HeavyResetWaveSearch();
        HeavyLandingGateReset(&g_landing_gate);
    }
    if (!active && (active_last_frame || was_host || g_have_beacon || g_call_left ||
                    g_inflight_last_living >= 0 || InterlockedCompareExchange(&g_seaf_cull_urgent,0,0) ||
                    InterlockedCompareExchange(&g_last_confirmed_mission_diff,0,0))) {
        const int demoted = state == HF_STATE_MISSION && was_host;
        if (!demoted && g_heavy_momentum.mission_landed) {
            int new_mom = cd_operation_momentum_complete_mission(&g_heavy_momentum);
            if (OptionsDirectorMode() == CD_DIRECTOR_CAMPAIGN_ARC) {
                Log("HEAVY_DIRECTOR_MOMENTUM: missions=%u score=%d", g_heavy_momentum.missions_played, new_mom);
            }
        } else if (demoted) {
            cd_operation_momentum_reset_session(&g_heavy_momentum);
        }
        cd_adaptive_frontline_init(&g_heavy_adaptive);
        g_heavy_extraction_active = 0;
        g_heavy_arc_logged = 0;
        HeavyResetConfirmedDifficulty();
        mission_at = next_wave = 0;
        armed = tries = wave_left = wave_held = was_host = 0;
        HeavyAbandonCalls("inactive owner");
        HeavyResetWaveSearch();
        g_wave_sites = g_have_last_seaf_landing = 0;
        HeavyLandingGateReset(&g_landing_gate);
        HeavyClearInflightSeaf();
        HeavyClearRecentSeafSpawns();
        if (demoted) {
            EnterCriticalSection(&g_lock);
            squad = g_squad;
            tpl = g_tpl;
            LeaveCriticalSection(&g_lock);
            if ((squad == 1 || squad == 2) && tpl > 0x10000) SyncTemplateState(tpl, 0, 0, 0);
            else if (squad == 3 && tpl > 0x10000) RestoreNativeTemplate(tpl, 1);
            Log("mission: host role lost; SEAF director mutations and wave spawns paused");
        }
    }
    active_last_frame = active;
    if (active && g_have_beacon) HeavyExpireCall(HeavyNowMs());
    if (active && InterlockedExchange(&g_seaf_cull_urgent, 0) != 0) {
        uintptr_t urgent_game = g_api->module_base("game.dll", NULL);
        if (urgent_game != 0) {
            int urgent_diff = HeavyReadMissionDifficulty(urgent_game);
            int u_cw = 0, u_con = 0, u_sq = 1, u_iv = 120000, u_ceil = 24;
            OptionsResolveForDifficulty(urgent_diff, &u_cw, &u_con, &u_sq, &u_iv, &u_ceil);
            if (HeavyCullExcessSeafOnGameThread(urgent_game, urgent_diff >= 1 ? u_ceil : 0) < 0) return;
        }
    }
    if (tick_epoch != g_wave_epoch) return;
    HeavyLaatCombatTick(mod, dt, state);
    if (tick_epoch != g_wave_epoch) return;
    static HeavySiteSurveyClock survey_clock;
    const bool recover = g_wave_plan.recover_frame;
    g_wave_plan.recover_frame = false;
    acc += dt;
    if (acc < (state == HF_STATE_MISSION ? 0.25f : 2.0f)) {
        if (active && armed && was_host && !drop_stop &&
            (g_have_beacon ? g_manual_plan.CanSurvey() : !recover && g_wave_plan.CanSurvey()) &&
            survey_clock.Allow(acc))
            HeavySurveyPending(wave_left, squad_k);
        return;
    }
    survey_clock.Reset();
    acc = 0.0f;
    PrepareCallIn();
    now = HeavyNowMs();
    if (state == HF_STATE_MISSION) {
        const int is_host = active && HeavyIsHostOrSolo();
        if (!is_host) return;
        if (mission_at == 0 || !was_host) {
            if (!was_host) {
                OptionsForceHostPoll();
                OptionsMenuPoll(2.0f);
            }
            mission_at = now;
            armed = 0;
            tries = 0;
            wave_left = 0;
            squad_k = 0;
            sent = 0;
            g_site_reports = 0;
            HeavyResetWaveSearch();
            drop_stop = 0;
            said_site = 0;
            wave_held = 0;
            waves = 0;
            g_wave_sites = 0;
            next_wave = 0;
            HeavyLandingGateReset(&g_landing_gate);
            /* Pre-tick callbacks belong to this newly active owner. The
             * inactive edge already detached the prior owner's queues. */
            was_host = 1;
        }
        if (!armed && tries < 8 && now >= mission_at && now - mission_at > 2000) {
            tries++;
            if (ArmMission()) armed = 1;
        }
        game = g_api->module_base("game.dll", NULL);
        {
            int raw_live_diff = 0;
            int eff_diff = HeavyReadMissionDifficulty(game, &raw_live_diff);
            int eff_clone_wars = 0, eff_constant = 0, eff_squads = 1, eff_interval_ms = 120000, eff_ceiling = 24;
            int eff_support_squads = OptionsEffectiveSupportSquads(eff_diff);
            OptionsResolveForDifficulty(eff_diff, &eff_clone_wars, &eff_constant, &eff_squads, &eff_interval_ms, &eff_ceiling);
            ULONGLONG eff_grace_ms = eff_clone_wars ? HEAVY_CLONE_WARS_LANDING_GRACE_MS : HEAVY_LANDING_GRACE_MS;
            int host_on_ground = (game != 0) ? ResolveLivingHostMissionGround(game, NULL, NULL, NULL) : 0;
            CdDirectorMode dir_mode = OptionsDirectorMode();
            int suppress_native_1401 = 0;
            if (dir_mode != CD_DIRECTOR_STANDARD) {
                HeavySampleSquadForDirector(game, host_on_ground, 0.25f);
                double mission_age_s = (g_landing_gate.landed && now >= g_landing_gate.landed_at_ms)
                    ? (double)(now - g_landing_gate.landed_at_ms) * 0.001
                    : (now >= mission_at ? (double)(now - mission_at) * 0.001 : 0.0);
                int arc_lull = 0;
                CdCampaignPhase arc_phase = cd_resolve_campaign_phase(mission_age_s, g_heavy_extraction_active, &arc_lull);
                if (dir_mode == CD_DIRECTOR_CAMPAIGN_ARC && g_landing_gate.landed &&
                    (!g_heavy_arc_logged || arc_phase != g_heavy_last_arc_phase)) {
                    g_heavy_last_arc_phase = arc_phase;
                    g_heavy_arc_logged = 1;
                    Log("HEAVY_DIRECTOR_PHASE: mode=campaign-arc phase=%s momentum=%d age=%.1f",
                        cd_campaign_phase_name(arc_phase), g_heavy_momentum.score, mission_age_s);
                }
                uint64_t grace64 = (uint64_t)eff_grace_ms;
                cd_director_apply_seaf_policy(dir_mode, arc_phase, arc_lull, g_heavy_momentum.score, &g_heavy_adaptive,
                                              &eff_constant, &eff_squads, &eff_interval_ms, NULL,
                                              &eff_ceiling, &grace64, &suppress_native_1401);
                eff_grace_ms = (ULONGLONG)grace64;
                if (!eff_constant && wave_left > 0) {
                    wave_left = 0;
                }
            }
            int gate = HeavyLandingGateStepWithGrace(&g_landing_gate, state, is_host, host_on_ground, now, eff_grace_ms);
            const bool replenish = armed && !drop_stop && eff_diff >= 1 && eff_constant && gate == 1 && host_on_ground;
            if (!replenish) HeavyResetStragglers();
            if (game && HeavyCullExcessSeafOnGameThread(game, eff_diff >= 1 ? eff_ceiling : 0, replenish) < 0) return;
            if (gate == 2) {
                Log("AUTO_WAVE_GROUND_GATE: host entity verified on mission ground; arming %llu ms post-landing grace",
                    (unsigned long long)eff_grace_ms);
            }

            int living_seaf = 0;
            uint32_t walking_ai = 0u, live_em = 0u;
            int bot_admit_ok = (game != 0) ? HeavyCanAdmitSeafSpawn(game, eff_ceiling, &living_seaf, &walking_ai, &live_em) : 0;

            if (raw_live_diff >= 1) {
                int eff_step = suppress_native_1401 ? 0 : SquadStepForDifficulty(raw_live_diff);
                int block_native = (!bot_admit_ok || eff_constant != 0 || suppress_native_1401 != 0) ? 1 : 0;
                int cap_single = (raw_live_diff >= 12 || eff_step > 0) ? 1 : 0;
                EnterCriticalSection(&g_lock);
                squad = g_squad;
                tpl = g_tpl;
                LeaveCriticalSection(&g_lock);
                if ((squad == 1 || squad == 2) && tpl > 0x10000) {
                    SyncTemplateState(tpl, eff_step, block_native, cap_single);
                }
            }

            /* Prefer an already thrown Heavy call when precisely one flight fits.
             * A committed follow-up defers the automatic wave one service tick.
             * Its deadline, requested squad count, landing gate and caps stay intact. */
            if (g_have_beacon && (drop_stop || (!armed && tries>=8))) HeavyAbandonCalls("service unavailable");
            if (!eff_constant || drop_stop || !armed || gate != 1) HeavyResetWaveSearch();
            else if (eff_squads != 2 || (!eff_clone_wars &&
                     !(eff_diff == 11 && eff_interval_ms == 54000 && eff_ceiling == 36))) HeavyForgetFollowTiming();
            const int used_turn=armed && !drop_stop && game!=0 &&
                HeavyTryFollowup(now,game,bot_admit_ok,eff_support_squads);
            if (!used_turn && armed && !drop_stop && game != 0 && eff_constant && gate == 1) {
                int rc;
                if (wave_left == 0 && next_wave > now + (ULONGLONG)eff_interval_ms) {
                    next_wave = now + (ULONGLONG)eff_interval_ms;
                }
                if (wave_left == 0 && now >= next_wave) {
                    if (!bot_admit_ok) {
                        if (!wave_held) {
                            wave_held = 1;
                            Log("SEAF field holds %d/%d living troops (walking_ai=%u/%u live_em=%u/%u); the next wave waits for casualties",
                                living_seaf, eff_ceiling, walking_ai, (unsigned)HEAVY_MAX_WALKING_AI_GATE,
                                live_em, (unsigned)HEAVY_MAX_LIVE_EM_GATE);
                        }
                    } else {
                        if (wave_held) {
                            wave_held = 0;
                            Log("SEAF field down to %d/%d living troops (walking_ai=%u); waves resume",
                                living_seaf, eff_ceiling, walking_ai);
                        }
                        g_wave_plan.Clear();
                        wave_left = eff_squads;
                        waves++;
                        squad_k = 0;
                        g_wave_sites = 0;
                    }
                }
                if (wave_left > 0) {
                    if (!bot_admit_ok) {
                        wave_left = 0;
                        HeavyResetWaveSearch();
                        next_wave = now + 4000ULL;
                    } else {
                        uint32_t call_type = eff_clone_wars ? 116u :
                            WaveCallTypeFor(eff_support_squads, g_wave_plan.type);
                        g_have_last_seaf_landing = 0;
                        const uint64_t dispatch_epoch = g_wave_epoch;
                        rc = TimedCallSeaf(game, squad_k, call_type, NULL);
                        /* A synchronous state callback can end this wave while
                         * dispatch is still on the stack. Never publish its
                         * reservation or advance the next mission's cursor. */
                        if (dispatch_epoch != g_wave_epoch) return;
                        if (rc == 0) {
                            if (call_type == 116u)
                                HeavyRecordAdmittedSeafShuttle(now, g_inflight_last_living >= 0 ? g_inflight_last_living : 0,
                                    0x3EC790806D0B0540ULL, g_have_last_seaf_landing ? g_last_seaf_landing : NULL, 0);
                            sent++;
                            squad_k++;
                            wave_left--;
                            Log("%s %d called in%s", call_type == 116u ? "SEAF shuttle" : "SEAF support squad", sent, waves == 1 ? " after ground grace" : "");
                            if (wave_left == 0) next_wave = now + (ULONGLONG)eff_interval_ms;
                        } else if (rc == 2) {
                            drop_stop = 1;
                            Log("SEAF shuttles stopped: this build's call-in code does not match");
                        } else if (rc == 3) {
                            squad_k++;
                            wave_left--;
                            if (!said_site) { said_site = 1; Log("SEAF shuttle: no landing site near the player this time"); }
                            if (wave_left == 0) next_wave = now + (ULONGLONG)eff_interval_ms;
                        }
                    }
                }
            }
        }
        return;
    }
    if (state == HF_STATE_PREPARE_MISSION) return;
    ApplyRanges();
    EnterCriticalSection(&g_lock);
    squad = g_squad;
    tpl = g_tpl;
    LeaveCriticalSection(&g_lock);
    if ((squad == 1 || squad == 2) && tpl > 0x10000) {
        SyncTemplateState(tpl, 0, 0, 0);
    } else if (squad == 3 && tpl > 0x10000) {
        RestoreNativeTemplate(tpl, 1);
    }
}

/* The galaxy map reads planetActiveEffects from the parsed war status, not the planet table.
 * Official Heavy SEAF Presence planets carry both 1400 (the tag) and 1401 (the mission modifier). */
static int EffectHas(const uint32_t* fx, uint32_t n, uint32_t planet, uint32_t id)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        if (fx[i * 2u] == planet && fx[i * 2u + 1u] == id) return 1;
    }
    return 0;
}

static void StampEffects(uintptr_t out)
{
    uintptr_t game = g_api->module_base("game.dll", NULL);
    unsigned char hdr[0x78];
    uintptr_t planets = 0;
    uintptr_t effects = 0;
    uint32_t pc = 0;
    uint32_t fc = 0;
    uint32_t* idx;
    uint32_t* fx;
    uint32_t* neu;
    uint32_t i;
    uint32_t added = 0;
    uint32_t planets_hit = 0;
    unsigned char* mem;
    if (game == 0 || !ApiRd(out, hdr, sizeof hdr)) return;
    memcpy(&planets, hdr + 0x18, 8);
    memcpy(&pc, hdr + 0x20, 4);
    memcpy(&effects, hdr + 0x68, 8);
    memcpy(&fc, hdr + 0x70, 4);
    if (planets == 0 || pc == 0 || pc > 512u || fc > 8192u || (fc != 0 && effects == 0)) {
        Log("war status was not a planet list (planets %u, effects %u): map tag not added", pc, fc);
        return;
    }
    idx = (uint32_t*)malloc((size_t)pc * 4u);
    fx = (uint32_t*)malloc((size_t)(fc + pc * 2u) * 8u);
    if (idx == NULL || fx == NULL) { free(idx); free(fx); return; }
    for (i = 0; i < pc; i++) {
        if (!ApiRd(planets + (uintptr_t)i * 32u, &idx[i], 4u)) { free(idx); free(fx); return; }
    }
    if (fc != 0 && !ApiRd(effects, fx, (size_t)fc * 8u)) { free(idx); free(fx); return; }
    neu = fx + (size_t)fc * 2u;
    for (i = 0; i < pc; i++) {
        int hit = 0;
        if (idx[i] > 512u) continue;
        if (!EffectHas(fx, fc, idx[i], MARKER)) { neu[added * 2u] = idx[i]; neu[added * 2u + 1u] = MARKER; added++; hit = 1; }
        if (!EffectHas(fx, fc, idx[i], MODIFIER)) { neu[added * 2u] = idx[i]; neu[added * 2u + 1u] = MODIFIER; added++; hit = 1; }
        if (hit) planets_hit++;
    }
    if (added == 0) {
        static int said;
        if (!said) { said = 1; Log("galactic map: every planet already has Heavy SEAF Presence"); }
        free(idx);
        free(fx);
        return;
    }
    mem = (unsigned char*)((AllocFn)(game + ALLOC_RVA))(game + ALLOCATOR_RVA, (size_t)(fc + added) * 8u, 8u);
    if (mem == NULL) {
        Log("galactic map: the game allocator returned nothing; the tag was not added");
        free(idx);
        free(fx);
        return;
    }
    if (fc != 0) memcpy(mem, fx, (size_t)fc * 8u);
    memcpy(mem + (size_t)fc * 8u, neu, (size_t)added * 8u);
    {
        uintptr_t ptr = (uintptr_t)mem;
        uint32_t total = fc + added;
        if (!ApiWr(out + 0x68, &ptr, 8u) || !ApiWr(out + 0x70, &total, 4u)) {
            Log("galactic map: could not publish the effect list");
            free(idx);
            free(fx);
            return;
        }
    }
    Log("galactic map: Heavy SEAF Presence added to %u planet(s) (tag %u, modifier %u, %u new effect row(s))", planets_hit, MARKER, MODIFIER, added);
    free(idx);
    free(fx);
}

static uintptr_t StatusDetour(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d, uintptr_t e, uintptr_t f, uintptr_t g, uintptr_t h)
{
    uintptr_t result = g_status(a, b, c, d, e, f, g, h);
    if (result != 0 && b != 0) StampEffects(b);
    return result;
}

/* The live game's /WarSeason/GalacticWarEffects body. HellForge serves [] for that path. */
static int LoadEffectCatalog(void)
{
    const char* folder;
    char path[520];
    FILE* f;
    long n;
    char* buf;
    if (g_fx_json != NULL) return 1;
    folder = g_api->mod_folder(g_mod);
    if (folder == NULL) return 0;
    snprintf(path, sizeof path, "%s\\galactic-war-effects.json", folder);
    f = fopen(path, "rb");
    if (f == NULL) { Log("effect catalog missing at %s", path); return 0; }
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return 0; }
    n = ftell(f);
    if (n < 32 || n > 2 * 1024 * 1024) { fclose(f); Log("effect catalog size %ld is not usable", n); return 0; }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return 0; }
    buf = (char*)malloc((size_t)n + 1u);
    if (buf == NULL || fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return 0; }
    fclose(f);
    buf[n] = 0;
    if (buf[0] != '[') { free(buf); Log("effect catalog is not a JSON array"); return 0; }
    g_fx_json = buf;
    g_fx_len = (uint64_t)n;
    return 1;
}

static int EmptyArray(uintptr_t start, uint64_t len)
{
    unsigned char b[64];
    uint64_t i;
    int open = 0;
    int close = 0;
    if (len == 0 || len > sizeof b) return 0;
    if (!ApiRd(start, b, (size_t)len)) return 0;
    for (i = 0; i < len; i++) {
        if (b[i] == ' ' || b[i] == '\t' || b[i] == '\r' || b[i] == '\n') continue;
        if (b[i] == '[') { open++; continue; }
        if (b[i] == ']') { close++; continue; }
        return 0;
    }
    return open == 1 && close == 1;
}

/* Status replies on this build keep the body pointer at +0x10 and the length at +0x20.
 * The effect catalog uses the same request object. Only an empty array is replaced. */
static int ReplaceEmptyCatalog(uintptr_t obj)
{
    uintptr_t start = 0;
    uint64_t wide = 0;
    uint64_t again = 0;
    uint64_t len;
    int use32 = 0;
    if (g_fx_json == NULL) return 0;
    if (!ApiRd(obj + 0x10, &start, 8) || !ApiRd(obj + 0x20, &wide, 8)) return 0;
    if (wide <= 64) len = wide;
    else {
        use32 = 1;
        len = (uint32_t)wide;
    }
    if (start < 0x10000 || len == 0 || len > 64 || !EmptyArray(start, len)) return 0;
    start = (uintptr_t)g_fx_json;
    if (!ApiWr(obj + 0x10, &start, 8)) return 0;
    if (use32) {
        uint32_t n = (uint32_t)g_fx_len;
        if (!ApiWr(obj + 0x20, &n, 4)) return 0;
    } else if (!ApiWr(obj + 0x20, &g_fx_len, 8)) return 0;
    if (ApiRd(obj + 0x40, &again, 8) && (again == len || again == (uint32_t)len)) {
        if (use32) {
            uint32_t n = (uint32_t)g_fx_len;
            ApiWr(obj + 0x40, &n, 4);
        } else {
            ApiWr(obj + 0x40, &g_fx_len, 8);
        }
    }
    return 1;
}

static uintptr_t EffectsDetour(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d, uintptr_t e, uintptr_t f, uintptr_t g, uintptr_t h)
{
    int replaced = a != 0 && ReplaceEmptyCatalog(a);
    uintptr_t result = g_effects(a, b, c, d, e, f, g, h);
    if (replaced) Log("effect catalog: gave the game the Heavy SEAF Presence definition (modifier %u) along with the other galactic effects", MODIFIER);
    else Log("effect catalog: not replaced (reply is not an empty list in the expected layout); existing backend definitions are preserved. Verify modifier 1401 in the local backend catalog.");
    return result;
}

static void OnGameLoaded(HfMod* mod, HfEvent event, void* user)
{
    uintptr_t game;
    uintptr_t target;
    unsigned char now[sizeof STATUS_PROLOGUE];
    int rc;
    (void)event;
    (void)user;
    HeavyEnsureSeafSoldierHashes();
    FindSupportSquads(mod);
    game = g_api->module_base("game.dll", NULL);
    if (game == 0) { Log("game.dll is not loaded; the map tag cannot be added"); return; }
    SteeringInit(game);
    if (heavy_squad_pool_init(g_api, mod) != 0) Log("the SEAF squad pool did not initialize after game load; custom roster is unavailable");

    if (g_native_1401_spawn == NULL) {
        unsigned char p1401[sizeof NATIVE_1401_PROLOGUE];
        int (*rd_code)(uintptr_t, void*, size_t) =
            (g_api->size >= offsetof(HfApi, read_code) + sizeof(g_api->read_code) && g_api->read_code != NULL)
            ? g_api->read_code : g_api->read;
        target = game + NATIVE_1401_SPAWN_RVA;
        if (rd_code != NULL && rd_code(target, p1401, sizeof p1401) == 0 &&
            memcmp(p1401, NATIVE_1401_PROLOGUE, sizeof p1401) == 0) {
            if (g_api->size >= offsetof(HfApi, hook_ex) + sizeof(g_api->hook_ex) && g_api->hook_ex != NULL) {
                rc = g_api->hook_ex(mod, target, (void*)Native1401SpawnDetour, (void**)&g_native_1401_spawn, 15u);
            } else if (g_api->hook != NULL) {
                rc = g_api->hook(mod, target, (void*)Native1401SpawnDetour, (void**)&g_native_1401_spawn);
            } else {
                rc = -1;
            }
            Log("native modifier-1401 Pelican gate hook (0x%x): %s", NATIVE_1401_SPAWN_RVA, rc == 0 ? "installed" : "failed");
        } else {
            Log("native modifier-1401 Pelican spawner at game.dll+0x%x did not match pin; relying on template admission gate",
                NATIVE_1401_SPAWN_RVA);
        }
    }

    HeavyLaatInstallHooks(mod, game);

    target = game + STATUS_RVA;
    if (g_api->read(target, now, sizeof now) != 0 || memcmp(now, STATUS_PROLOGUE, sizeof now) != 0) {
        Log("war-status parser at game.dll+0x%x does not match this build; the map tag is not hooked", STATUS_RVA);
        return;
    }
    rc = g_api->hook(mod, target, (void*)StatusDetour, (void**)&g_status);
    Log("war-status parser hook: %s", rc == 0 ? "installed" : "failed");
    if (!LoadEffectCatalog()) return;
    target = game + EFFECTS_RVA;
    if (g_api->read(target, now, 1) != 0 || (now[0] != 0x48 && now[0] != 0x40 && now[0] != 0x4c && now[0] != 0x55)) {
        Log("effect-catalog parser at game.dll+0x%x does not look like code; missions still have no SEAF definition", EFFECTS_RVA);
        return;
    }
    rc = g_api->hook(mod, target, (void*)EffectsDetour, (void**)&g_effects);
    Log("effect-catalog parser hook: %s", rc == 0 ? "installed" : "failed");
}

static void OnEntitiesReadyLaat(HfMod* mod, HfEvent event, void* user)
{
    (void)mod;
    (void)event;
    (void)user;
    if (g_api && g_mod && g_api->game_state &&
        g_api->game_state(g_mod) == HF_STATE_MISSION && HeavyIsHostOrSolo()) {
        HeavyLaatSyncHealthTemplates(1);
    }
}

extern "C" unsigned heavy_seaf_release_squad_assets(void);
#ifndef HEAVY_SEAF_UNIT_TEST
extern "C" void heavy_squad_pool_reset_assets(void);
#else
static void heavy_squad_pool_reset_assets(void) {}
#endif

extern "C" unsigned heavy_seaf_release_held_packages(void)
{
    heavy_squad_pool_reset_assets();
    return heavy_seaf_release_squad_assets();
}

static void OnSessionEnd(HfMod* mod, HfEvent event, void* user)
{
    /* SDK v20 contract (hellforge_mod.h:60-65): HF_EVENT_SESSION_END can fire under Windows
     * process-exit loader lock — never call game.dll functions here. Live teardown releases
     * held_packages cleanly via hellforge_mod_unload / heavy_seaf_release_held_packages(). */
    (void)mod;
    (void)event;
    (void)user;
#ifdef HEAVY_SEAF_UNIT_TEST
    (void)Worker;
#endif
    HeavyLaatNotifySessionEnd();
}

HF_MOD_EXPORT int hellforge_mod_unload(const HfApi* hf, HfMod* mod, uint32_t reason)
{
    (void)hf;
    (void)mod;
    SignalWorkerStop();

    HANDLE worker = (HANDLE)InterlockedExchangePointer(&g_worker_thread, NULL);
    if (worker != NULL) {
        if (GetThreadId(worker) == GetCurrentThreadId()) {
            InterlockedExchangePointer(&g_worker_thread, worker);
            return 1;
        }
        DWORD wait_rc = WaitForSingleObject(worker, g_worker_unload_wait_ms);
        if (wait_rc != WAIT_OBJECT_0) {
            /* Keep worker handle and refuse to tear down shared state while Worker is still running. */
            InterlockedExchangePointer(&g_worker_thread, worker);
            return 1;
        }
        CloseHandle(worker);
    }

    HANDLE stop_ev = (HANDLE)InterlockedExchangePointer(&g_worker_stop_event, NULL);
    if (stop_ev != NULL) {
        CloseHandle(stop_ev);
    }

    heavy_seaf_squads_exit();
    heavy_squad_pool_exit();
    if ((reason == HF_UNLOAD_REMOVE || reason == HF_UNLOAD_REPLACE) &&
        InterlockedCompareExchange(&g_unload_packages_released, 1, 0) == 0) {
        (void)heavy_seaf_release_held_packages();
    }
    HeavyLaatNotifySessionEnd();
    return 0;
}

HF_MOD_EXPORT int hellforge_mod_init(const HfApi* hf, HfMod* mod)
{
    HANDLE thread;
    const char* build;
    if (!hf || !mod || hf->version < 20 || hf->size < offsetof(HfApi, set_status) + sizeof hf->set_status ||
        !hf->build_id || !hf->session || !hf->game_state) return 1;
    build = hf->build_id();
    if (!build || strcmp(build, "25480438") != 0) return 1;
    g_api = hf;
    g_mod = mod;
    g_rescan = 1;
    InterlockedExchange(&g_worker_stop, 0);
    InterlockedExchange(&g_unload_packages_released, 0);
    cd_operation_momentum_reset_session(&g_heavy_momentum);
    cd_adaptive_frontline_init(&g_heavy_adaptive);
    g_heavy_extraction_active = 0;
    g_heavy_arc_logged = 0;
    HeavyLandingGateReset(&g_landing_gate);
    HeavyResetTemplateState();
    InitSig();
    InitializeCriticalSection(&g_lock);
    HeavyClearRecentSeafSpawns();
    OptionsMenuStart(hf, mod);
    HeavyInstallProtection(build);
    HeavyRegisterBolt();
    Log("Heavy SEAF Presence Everywhere 1.2.0-clonedivers.49: modifier %u and map tag %u on every planet, extra squads %d, constant=%d, ceiling=%d (build %s)",
        MODIFIER, MARKER, SquadStep(), OptionsConstant(), OptionsWaveCeiling(), build);
    g_squads_tick_joined = (heavy_seaf_squads_init(hf, mod) == 0) ? 1 : 0;
    if (!g_squads_tick_joined) Log("custom squad delivery did not initialize; waves will use regular SEAF");
    /* Clonedivers local repair: the pool needs decoded game.dll; initialize in OnGameLoaded. */
    HeavyResetCallSession();
    RegisterCallIn();
    if (!hf->subscribe(mod, HF_ON_STATE, HeavyCallBoundary, NULL, 0))
        Log("SEAF Reinforcement: state subscription unavailable; only tick boundaries observable");
    if (!hf->subscribe(mod, HF_ON_STRATAGEM, OnCallIn, NULL, 0)) Log("could not listen for the SEAF Reinforcement throw");
    if (!hf->subscribe(mod, HF_ON_SPAWN, OnSeafSpawnWatch, NULL, 0)) Log("could not listen for SEAF soldier spawns");
    if (hf->on(mod, HF_EVENT_GAME_LOADED, OnGameLoaded, NULL) != 0) Log("could not listen for game load");
    (void)hf->on(mod, HF_EVENT_ENTITIES_READY, OnEntitiesReadyLaat, NULL);
    (void)hf->on(mod, HF_EVENT_SESSION_END, OnSessionEnd, NULL);
    g_on_game = tm_tick_join(hf, mod, Tick, NULL, "Heavy SEAF Presence") == 1;
    if (!g_on_game) Log("game-thread update was not hooked; planet writes run from the search thread");
#ifndef HEAVY_SEAF_UNIT_TEST
    {
        HANDLE stop_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
        InterlockedExchangePointer(&g_worker_stop_event, stop_ev);
        thread = CreateThread(NULL, 0, Worker, NULL, 0, NULL);
        if (thread != NULL) {
            InterlockedExchangePointer(&g_worker_thread, thread);
        } else {
            Log("search thread did not start");
            HANDLE old_ev = (HANDLE)InterlockedExchangePointer(&g_worker_stop_event, NULL);
            if (old_ev != NULL) CloseHandle(old_ev);
        }
    }
#else
    (void)thread;
#endif
    return 0;
}

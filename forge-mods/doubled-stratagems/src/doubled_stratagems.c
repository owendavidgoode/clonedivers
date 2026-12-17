/* D11/D12 mission stratagem bonuses and two-column HUD for build 25480438.
 * Use the SDK hook chain; never replace the mission grant site shared by HellForge and Chaos. */
#include "hellforge_mod.h"
#include "hellforge_content.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#if __has_include("clonedivers_host_options.h")
#include "clonedivers_host_options.h"
#else
#include "../../shared/clonedivers_host_options.h"
#endif

enum { BUILD_LIST = 0x6AE1F0, USES = 0x879550, HUD = 0x1834A10, POSITION = 0x14476A0 };
static const struct { unsigned rva; const char* bytes; } pins[] = {
    {BUILD_LIST, "40 53 57 41 57 48 81 EC C0 02 00 00 48 8B 05 0D DE F8 01"},
    {0x6AE217, "48 8B DA"},
    {0x6AE241, "48 8B 15 F8 80 C7 02 4C 8D 3D B1 1D 95 FF 48 8B 8A 88 E2 0A 00"},
    {0x6AE38B, "8B 83 88 07 00 00 85 C0"},
    {0x6AE3A5, "48 C1 E0 04 48 8D 93 88 01 00 00"},
    {0x6AE418, "93 E8 09 00 00"},
    {0x6AE429, "E8 22 B1 1C 00"},
    {0x6AE455, "FF 83 88 07 00 00"},
    {0xB4F08E, "E8 5D F1 B5 FF"},
    {USES, "40 53 55 56 57 41 56 48 81 EC 40 0A 00 00"},
    {HUD, "40 53 55 56 57 41 56 48 81 EC C0 00 00 00"},
    {0x1834A30, "48 8B F1 44 0F 29 5C 24 60 0F 28 FB 44 0F 28 D9"},
    {0x1834D2A, "B6 10 01 00 00 41 BC 10 00 00 00"},
    {0x1834D59, "E8 B2 17 00 00"},
    {0x1834D64, "60 37 00 00"},
    {0x1834D91, "38 38 00 00"},
    {0x1834E08, "49 89 5E 18 E8 AB 2E 8D 00"},
    {0x1834E37, "49 89 46 10 74 13 49 8D 8E D8 C8 FF FF 48 8B D3 E8 54 28 C1 FF"},
    {0x1834E50, "F3 41 0F 10 86 E8 C8 FF FF F3 41 0F 59 86 F8 C8 FF FF"},
    {0x1836582, "45 8B B7 48 37 00 00 44 3B B7 88 07 00 00"},
    {0x183675E, "94 CA 88 01 00 00"},
    {0x1836767, "4C 37 00 00"},
    {0x1837558, "F3 41 0F 59 97 38 37 00 00"},
    {0x1837579, "F3 41 0F 59 87 40 37 00 00"},
    {0x6AE435, "66 C7 44 24 28 00 01"},
    {0x1834DAC, "4D 8D A5 91 01 00 00"},
    {0x1834DE6, "41 80 3F 00 74 7F"},
    {0x1834E9A, "41 80 3C 24 00 0F 85 80 00 00 00"},
    {0x1834D40, "F3 0F 11 7C 24 28"},
    {0x18374BD, "F3 0F 10 B5 78 01 00 00 F3 41 0F 11 87 34 37 00 00"},
    {0x1837545, "F3 41 0F 5F 87 34 37 00 00"},
    {0x18374D9, "F3 41 0F 10 AF FC 36 00 00"},
    {0x183759B, "E8 00 01 C1 FF"},
    {POSITION, "48 89 5C 24 18 48 89 6C 24 20 48 89 54 24 10"}
};

enum { MAX_SLOTS = 16, BUILD_CAP = 12 };
typedef struct { uint32_t type, uses; uint8_t state[40]; } Slot;
typedef struct {
    uint8_t prefix[0x188];
    Slot slots[MAX_SLOTS];
    uint8_t mid[0x788 - 0x488];
    uint32_t count;
    uint8_t tail[0x9E8 - 0x78C];
    int64_t peer;
} Loadout;
_Static_assert(sizeof(Slot) == 0x30 && offsetof(Loadout, mid) == 0x488 &&
               offsetof(Loadout, count) == 0x788 && offsetof(Loadout, peer) == 0x9E8 &&
               sizeof(Loadout) == 0x9F0, "mission loadout");

typedef uintptr_t (*BuildFn)(uintptr_t, Loadout*);
typedef uintptr_t (*HudFn)(uintptr_t, float, uint32_t, float);
typedef uint32_t (*UsesFn)(uintptr_t, int64_t, uint32_t, char);
typedef void (*PositionFn)(uintptr_t, uint64_t);
static const HfApi* api;
static HfMod* self;
static uintptr_t game;
static BuildFn buildOriginal;
static HudFn hudOriginal;
static UsesFn usesFor;
static PositionFn position;
static volatile LONG armed;
static LONG loggedBuilds, loggedHud;

static int Active(int d)
{
    return d == 11 || d == 12;
}

/* Deterministic vanilla types. Preserve the player picks and every native grant.
 * Leave 4 slots (12..15 of the 16-slot Loadout) free for post-BUILD_LIST D11/D12
 * mixed-mission objective stratagems (e.g. Prospecting Drill + Seismic Probe +
 * partner objectives) so PlayerHistory never overflows slots[16] at game.dll+0x11e83ab. */
static int Choose(const uint32_t* types, unsigned n, unsigned want, uint32_t out[4])
{
    static const uint32_t pool[] = {
        HF_STRATAGEM_ORBITAL_PRECISION_STRIKE, HF_STRATAGEM_FX12_SHIELD_GENERATOR_RELAY,
        HF_STRATAGEM_B1_SUPPLY_PACK, HF_STRATAGEM_AMG43_MACHINE_GUN_SENTRY,
        HF_STRATAGEM_ORBITAL_EMS_STRIKE, HF_STRATAGEM_LIFT850_JUMP_PACK,
        HF_STRATAGEM_ORBITAL_SMOKE_STRIKE, HF_STRATAGEM_AM23_EMS_MORTAR_SENTRY,
        HF_STRATAGEM_AG16_GATLING_SENTRY, HF_STRATAGEM_SH32_SHIELD_GENERATOR_PACK,
        HF_STRATAGEM_ORBITAL_GATLING_BARRAGE, HF_STRATAGEM_ORBITAL_AIRBURST_STRIKE,
        HF_STRATAGEM_AAC8_AUTOCANNON_SENTRY
    };
    if (n < 3 || n >= BUILD_CAP || !want || want > 4 || n + want > BUILD_CAP) return 0;
    for (unsigned i=0; i<n; ++i) if (!types[i]) return 0;
    unsigned used = 0;
    for (unsigned k = 0; k < sizeof pool / sizeof *pool && used < want; ++k)
    {
        unsigned i = 0;
        while (i < n && types[i] != pool[k]) ++i;
        if (i != n) continue;
        i = 0;
        while (i < used && out[i] != pool[k]) ++i;
        if (i == used) out[used++] = pool[k];
    }
    return used == want;
}

/* Keep the exact boundary: a pick can itself be the first item in the bonus
 * pool. Re-choosing from the HUD alone can identify two different runs.
 * No borrowed player or widget pointers survive either hook. */
typedef struct {
    unsigned start, bonus, added, count, age;
    int64_t peer;
    uint32_t types[MAX_SLOTS];
} LayoutPlan;

static SRWLOCK planLock = SRWLOCK_INIT;
static LayoutPlan plans[8];
static unsigned planClock;

/* A native list in a later mission can match an old bonus sequence exactly.
 * Retire plans on exit, since the next grant may precede mission entry. */
static void StateChanged(HfMod* mod, const HfStateEvent* event, void* user)
{
    (void)mod; (void)user;
    if (event->from != HF_STATE_MISSION) return;
    AcquireSRWLockExclusive(&planLock);
    memset(plans, 0, sizeof plans);
    planClock = 0;
    ReleaseSRWLockExclusive(&planLock);
}

/* One plan per peer: a regrant replaces that peer's entry, otherwise the
 * oldest entry goes. Teammates cannot evict the local plan by regranting. */
static void Remember(const Loadout* list, unsigned start, unsigned bonus, unsigned added)
{
    LayoutPlan plan = {.start=start, .bonus=bonus, .added=added, .count=list->count, .peer=list->peer};
    for (unsigned i=0; i<plan.count; ++i) plan.types[i] = list->slots[i].type;
    AcquireSRWLockExclusive(&planLock);
    LayoutPlan* slot = plans;
    for (unsigned k=0; k<8; ++k)
    {
        if (plans[k].count && plans[k].peer == plan.peer) { slot = &plans[k]; break; }
        if (plans[k].age < slot->age) slot = &plans[k];
    }
    plan.age = ++planClock;
    *slot = plan;
    ReleaseSRWLockExclusive(&planLock);
}

static const char* Grant(Loadout* live, Loadout* list, const Slot picks[4], unsigned before,
                         unsigned* inserted, unsigned* granted)
{
    unsigned n = list->count;
    if (before > 4) return "skip: pick count";
    if (n >= BUILD_CAP) return "skip: HUD capacity";
    if (n < 3 + before || list->slots[0].type != HF_STRATAGEM_REINFORCEMENT_BEACON ||
        list->slots[1].type != HF_STRATAGEM_SOSBEACON || list->slots[2].type != HF_STRATAGEM_RESUPPLY)
        return "skip: mission prefix";

    /* The native builder prepends its grants, then appends dependent types.
     * With no picks, treat the complete native list as the prefix. */
    unsigned start = before ? UINT32_MAX : n;
    for (unsigned i=3; before && i+before<=n; ++i)
    {
        unsigned j = 0;
        while (j < before && list->slots[i+j].type == picks[j].type) ++j;
        if (j != before) continue;
        /* Prefer the copied records when a planet grant shares a pick's ID. */
        if (!memcmp(list->slots+i, picks, before*sizeof(Slot))) { start = i; break; }
        if (start == UINT32_MAX) start = i;
    }
    if (start == UINT32_MAX) return "skip: picks missing";
    unsigned want = BUILD_CAP - n;
    if (want > 4) want = 4;
    uint32_t types[BUILD_CAP], bonus[4];
    for (unsigned i=0; i<n; ++i) types[i] = list->slots[i].type;
    if (!Choose(types, n, want, bonus)) return "skip: zero type or exhausted pool";
    uintptr_t customization;
    if (api->read(game + 0x33264F8, &customization, 8) || customization < 65536)
        return "skip: customization unavailable";

    unsigned at = start + before;
    memmove(list->slots + at + want, list->slots + at, (n - at) * sizeof(Slot));
    for (unsigned i=0; i<want; ++i)
    {
        /* game.dll+6AE435 sets +8/+9 to 00/01 for a mission grant. */
        list->slots[at+i] = (Slot){bonus[i], usesFor(customization, list->peer, bonus[i], 0), {0,1}};
    }
    if (live->count != n || live->peer != list->peer) return "skip: loadout changed";
    memcpy(live->slots + at, list->slots + at, (n + want - at) * sizeof(Slot));
    live->count = list->count = n + want;
    Remember(list, start, at, want);
    *inserted = at;
    *granted = want;
    return "granted";
}

static void LogBuild(uint32_t before, const Loadout* native, int diff, const char* reason,
                     unsigned at, unsigned granted, const Loadout* live)
{
    char types[MAX_SLOTS*11 + 1] = {0}, bonus[96] = {0};
    size_t used = 0;
    if (native)
        for (unsigned i=0; i<native->count && i<MAX_SLOTS; ++i)
            used += (size_t)snprintf(types+used, sizeof types-used, "%s%u", i ? "," : "", native->slots[i].type);
    if (granted)
    {
        size_t bu = (size_t)snprintf(bonus, sizeof bonus, " at=%u bonus=[", at);
        for (unsigned i=0; i<granted && bu < sizeof bonus; ++i)
            bu += (size_t)snprintf(bonus+bu, sizeof bonus-bu, "%s%u", i ? "," : "", live->slots[at+i].type);
        if (bu < sizeof bonus)
            snprintf(bonus+bu, sizeof bonus-bu, "] total=%u", live->count);
    }
    api->log(self, "mission build before=%lld after=%lld live_diff=%d types=[%s] %s%s",
             before == UINT32_MAX ? -1LL : (long long)before,
             native ? (long long)native->count : -1LL, diff, types, reason, bonus);
}

static uintptr_t Build(uintptr_t context, Loadout* live)
{
    if (!InterlockedCompareExchange(&armed, 0, 0)) return buildOriginal(context, live);
    int trace = InterlockedCompareExchange(&loggedBuilds, 0, 0) < 4 &&
                InterlockedIncrement(&loggedBuilds) <= 4;
    int initial = cd_read_live_mission_difficulty(api->read, game);
    /* Inactive builds may also replace a previous active peer loadout. */
    Slot picks[4];
    uint32_t before = UINT32_MAX;
    int readable = (uintptr_t)live >= 65536 &&
        !api->read((uintptr_t)&live->count, &before, sizeof before) &&
        (!before || before > 4 || !api->read((uintptr_t)live->slots, picks, before * sizeof(Slot)));
    uintptr_t result = buildOriginal(context, live);
    int diff = cd_read_live_mission_difficulty(api->read, game);
    Loadout list, native;
    int haveList = (uintptr_t)live >= 65536 && !api->read((uintptr_t)live, &list, sizeof list);
    if (trace && haveList) native = list;
    unsigned at = 0, granted = 0;
    const char* reason;
    if (!Active(diff) || initial != diff) reason = "skip: difficulty unavailable, changed or inactive";
    else if (!readable || !haveList) reason = "skip: loadout unreadable";
    else reason = Grant(live, &list, picks, before, &at, &granted);
    /* A new native prefix supersedes this peer even when no bonus fits.
     * Replaying an already expanded list must keep its plan. */
    if (!granted && readable && haveList && before <= 4 && list.count >= before + 3 &&
        list.slots[0].type == HF_STRATAGEM_REINFORCEMENT_BEACON &&
        list.slots[1].type == HF_STRATAGEM_SOSBEACON && list.slots[2].type == HF_STRATAGEM_RESUPPLY)
    {
        AcquireSRWLockExclusive(&planLock);
        for (unsigned k=0; k<8; ++k)
            if (plans[k].peer == list.peer) memset(&plans[k], 0, sizeof plans[k]);
        ReleaseSRWLockExclusive(&planLock);
    }
    if (trace) LogBuild(before, haveList ? &native : NULL, diff, reason, at, granted, live);
    return result;
}

typedef struct { float x, y; } Point;
/* 1834E08/1834E37: local x=0 is tucked, x=ceil(403) is revealed.
 * The parent offsets the whole list. Do not infer visibility from the sign. */
typedef struct { Point open, closed; } Anchors;
typedef struct {
    uint8_t visible, pad[11];
    float width;
    uint8_t reserved[0x34];
    float reveal;
    Anchors anchors;
    uint32_t slot, type;
} Entry;
_Static_assert(offsetof(Entry, width) == 0xC && offsetof(Entry, reveal) == 0x44 &&
               offsetof(Entry, anchors) == 0x48 && offsetof(Entry, slot) == 0x58, "entry +0x36f0");
enum { FIRST = 0x110, STRIDE = 0x3760, DISPLAY = 0x36F0 };
static uintptr_t Widget(uintptr_t menu, unsigned i) { return menu + FIRST + i * STRIDE; }

static int FindGrid(const Entry entries[MAX_SLOTS], unsigned count, LayoutPlan* out)
{
    if (count < 4 || count > MAX_SLOTS || !TryAcquireSRWLockShared(&planLock)) return 0;
    /* A teammate's shorter list can be an exact prefix of the local one.
     * Take the longest match, then the newest. */
    const LayoutPlan* best = NULL;
    for (unsigned k=0; k<8; ++k)
    {
        const LayoutPlan* plan = &plans[k];
        if (!plan->count || !plan->added || plan->added > 4 || plan->count > count) continue;
        unsigned j = 0;
        while (j < plan->count && entries[j].type == plan->types[j]) ++j;
        if (j != plan->count) continue;
        if (!best || plan->count > best->count || (plan->count == best->count && plan->age > best->age))
            best = plan;
    }
    if (best) *out = *best;
    ReleaseSRWLockShared(&planLock);
    return best != NULL;
}

static int ValidPoint(Point p)
{
    return isfinite(p.x) && isfinite(p.y) && fabsf(p.x) < 16384 && fabsf(p.y) < 16384;
}

static int Grid(const Entry entries[MAX_SLOTS], unsigned count, const LayoutPlan* plan, float width, float blend, Point out[MAX_SLOTS])
{
    if (!(blend >= 0 && blend <= 1 && width > 0 && width < 4096)) return 0;
    unsigned added = plan->added;
    if (count > MAX_SLOTS || !added || added > 4 || plan->bonus < plan->start ||
        plan->bonus - plan->start > 4 || plan->bonus + added > count) return 0;
    /* Native 1834DD0 skips inactive grants (e.g. SOS on a full squad). */
    unsigned prefix = 0;
    float first = 0, step = 0;
    for (unsigned i=0; i<plan->start; ++i)
    {
        const Entry* pe = &entries[i];
        if (!pe->visible) continue;
        if (!ValidPoint(pe->anchors.open) || !(pe->reveal >= 0 && pe->reveal <= 1)) return 0;
        if (!prefix) first = pe->anchors.open.y;
        if (prefix == 1) step = pe->anchors.open.y - first;
        ++prefix;
    }
    if (prefix < 2 || !(fabsf(step) > 0 && fabsf(step) < 1024)) return 0;
    float pitch = width + fabsf(step) * 0.25f;
    unsigned picks = plan->bonus - plan->start;
    unsigned col1_rows = prefix + picks;
    unsigned bonus_row0 = (col1_rows >= added) ? (col1_rows - added) : 0;
    float left = entries[plan->start].anchors.open.x;
    /* Separate revealed bonuses horizontally before their rows cross picks.
     * Reverse the same path on close. Native cooldown reveals still work at rest. */
    int separate = 0;
    for (unsigned i=plan->bonus; i<plan->bonus+added; ++i)
        if (entries[i].reveal > 0) separate = 1;
    float spread = separate ? fminf(1, 2*blend) : blend;
    float rows = separate ? fmaxf(0, 2*blend-1) : blend;
    float compact = 0;
    unsigned row = 0;
    for (unsigned i=0; i<count; ++i)
    {
        const Entry* e = &entries[i];
        if (!e->visible && (i < plan->start || i >= plan->bonus+added)) continue;
        if (!e->visible || !ValidPoint(e->anchors.open) || !ValidPoint(e->anchors.closed) ||
            !(e->reveal >= 0 && e->reveal <= 1)) return 0;
        int bonus = i >= plan->bonus && i < plan->bonus+added;
        unsigned openRow = bonus ? bonus_row0 + i - plan->bonus : row++;
        float x = bonus ? left + spread*pitch : left;
        float t = fmaxf(rows, e->reveal);
        out[i].x = t*x + (1-t)*e->anchors.closed.x;
        out[i].y = first + ((1-rows)*compact + rows*(float)openRow)*step;
        if (!ValidPoint(out[i])) return 0;
        compact += e->reveal;
    }
    return 1;
}

static void Layout(uintptr_t menu, float blend)
{
    Entry entries[MAX_SLOTS];
    unsigned count = 0;
    float width = 0;
    for (unsigned i=0; i<MAX_SLOTS; ++i)
    {
        Entry* e = &entries[i];
        if (api->read(Widget(menu,i)+DISPLAY, e, sizeof *e) || e->slot != i) return;
        if (!e->type) continue;
        count = i+1;
        if (!e->visible) continue;
        /* Same max text/arrow card width as the native parent at 1834B69.
         * +0x0C on the widget is still animating while Ctrl is changing. */
        if (!(e->width > 0 && e->width < 4096)) return;
        width = fmaxf(width, e->width);
    }
    LayoutPlan plan;
    Point grid[MAX_SLOTS];
    if (!FindGrid(entries, count, &plan) || !Grid(entries, count, &plan, width, blend, grid)) return;
    /* Change only this frame's positions. Native endpoints stay pristine for
     * subsequent updates, mission changes and any failed layout check. */
    for (unsigned i=0; i<count; ++i)
    {
        if (!entries[i].visible || (i < plan.start && blend == 1)) continue;
        uint64_t packed;
        memcpy(&packed, &grid[i], sizeof packed);
        position(Widget(menu,i), packed);
    }
    if (!InterlockedExchange(&loggedHud, 1))
    {
        float stepY = plan.added > 1 ? (grid[plan.bonus+1].y - grid[plan.bonus].y) : 0.0f;
        api->log(self, "two-column HUD first=%u bonus=%u added=%u width=%.2f step=%.2f", plan.start,
                 plan.bonus, plan.added, width, stepY);
    }
}

static uintptr_t Hud(uintptr_t menu, float dt, uint32_t player, float blend)
{
    uintptr_t result = hudOriginal(menu, dt, player, blend);
    if (menu >= 65536 && InterlockedCompareExchange(&armed, 0, 0) &&
        api->game_state(self) == HF_STATE_MISSION &&
        Active(cd_read_live_mission_difficulty(api->read, game))) Layout(menu, blend);
    return result;
}

static void Loaded(HfMod* mod, HfEvent event, void* user)
{
    (void)event; (void)user;
    size_t size = 0;
    game = api->module_base("game.dll", &size);
    if (!game || size != 0x4744000) goto off;
    for (unsigned i = 0; i < sizeof pins / sizeof *pins; ++i)
        if (!api->code_matches(game + pins[i].rva, pins[i].bytes))
        {
            api->log(mod, "off: game.dll+%X mismatch", pins[i].rva);
            goto off;
        }
    usesFor = (UsesFn)(game + USES);
    position = (PositionFn)(game + POSITION);
    if (api->hook(mod, game + HUD, Hud, (void**)&hudOriginal)) goto off;
    if (api->hook(mod, game + BUILD_LIST, Build, (void**)&buildOriginal))
    {
        api->unhook(mod, game + HUD);
        goto off;
    }
    InterlockedExchange(&armed, 1);
    api->set_status(mod, "D11/D12 mission bonuses and two-column HUD armed");
    return;
off:
    api->set_status(mod, "off: unverified code or unavailable hook");
}

HF_MOD_EXPORT int hellforge_mod_init(const HfApi* hf, HfMod* mod)
{
    if (!hf || hf->version < 20 || hf->size < offsetof(HfApi, unhook) + sizeof hf->unhook ||
        !hf->build_id || !hf->build_id() || strcmp(hf->build_id(), "25480438") ||
        !hf->read || !hf->hook || !hf->unhook || !hf->code_matches || !hf->module_base ||
        !hf->on || !hf->game_state || !hf->set_status || !hf->log) return 1;
    api = hf;
    self = mod;
    if (!hf->subscribe || hf_on_state(mod, StateChanged, NULL, 0)) return 1;
    return hf_on_game_loaded(mod, Loaded, NULL);
}

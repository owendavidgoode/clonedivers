/* D11/D12 Hellpod selections and single-column vertical HUD for build 25480438.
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

#include "build_pins.h"

/* The native scratch array is 0x600 bytes (18966DD). History, its network
 * representation and the HUD can publish only its first 16 records. */
enum {
    MAX_SLOTS = 16, NATIVE_STORAGE = 32,
    CORE_GRANTS = 3, BUILD_CAP = 12, PICK_LIMIT = BUILD_CAP - CORE_GRANTS
};
_Static_assert(MAX_SLOTS - BUILD_CAP >= 4, "leave room for four objective commands");
typedef struct { uint32_t type, uses; uint8_t state[40]; } Slot;
typedef struct {
    uint8_t prefix[0x188];
    Slot slots[NATIVE_STORAGE];
    uint32_t count;
    uint8_t tail[0x9E8 - 0x78C];
    int64_t peer;
} Loadout;
_Static_assert(sizeof(Slot) == 0x30 && offsetof(Loadout, slots[MAX_SLOTS]) == 0x488 &&
               offsetof(Loadout, count) == 0x788 && offsetof(Loadout, peer) == 0x9E8 &&
               sizeof(Loadout) == 0x9F0, "mission loadout");

typedef struct { float x, y; } Point;
typedef uintptr_t (*HudFn)(uintptr_t, float, uint32_t, float);
typedef void (*PositionFn)(uintptr_t, uint64_t);
static const HfApi* api;
static HfMod* self;
static uintptr_t game;
static void (*dispatchOriginal)(Loadout*);
static HudFn hudOriginal;
static PositionFn position;
static volatile LONG armed;
static LONG loggedBuilds, loggedHud;

static int Armed(void)
{
    return InterlockedCompareExchange(&armed, 0, 0) != 0;
}

static int Active(int d)
{
    return d == 11 || d == 12;
}

#include "drop_prep.h"

/* Record the exact pick boundary. A planetary grant can share a pick's
 * type. No widget or loadout pointers are retained for the HUD. */
typedef struct {
    unsigned start, picks, count, age;
    int64_t peer;
    uint32_t types[MAX_SLOTS];
} LayoutPlan;

static SRWLOCK planLock = SRWLOCK_INIT;
static LayoutPlan plans[8];
static unsigned planClock;

/* A native list in a later mission can match an old pick sequence exactly.
 * Retire plans on exit, since the next grant may precede mission entry. */
static void StateChanged(HfMod* mod, const HfStateEvent* event, void* user)
{
    (void)mod; (void)user;
    if (event->from != HF_STATE_MISSION) return;
    AcquireSRWLockExclusive(&planLock);
    memset(plans, 0, sizeof plans);
    planClock = 0;
    InterlockedExchange(&loggedHud, 0);
    ReleaseSRWLockExclusive(&planLock);
}

/* One plan per peer: a regrant replaces that peer's entry, otherwise the
 * oldest entry goes. Teammates cannot evict the local plan by regranting. */
static void Remember(const Loadout* list, unsigned start, unsigned picks)
{
    LayoutPlan plan = {.start=start, .picks=picks, .count=list->count, .peer=list->peer};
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

static unsigned FindPicks(const Loadout* list, const Loadout* before)
{
    if (!before->count || before->count > PICK_LIMIT || list->count > NATIVE_STORAGE ||
        list->count < CORE_GRANTS + before->count ||
        list->slots[0].type != HF_STRATAGEM_REINFORCEMENT_BEACON ||
        list->slots[1].type != HF_STRATAGEM_SOSBEACON ||
        list->slots[2].type != HF_STRATAGEM_RESUPPLY) return 0;
    for (unsigned i=0; i<list->count; ++i) if (!list->slots[i].type) return 0;
    unsigned match = 0;
    for (unsigned i=CORE_GRANTS; i+before->count<=list->count; ++i)
    {
        unsigned j=0;
        while (j < before->count && list->slots[i+j].type == before->slots[j].type) ++j;
        if (j != before->count) continue;
        if (!memcmp(list->slots+i, before->slots, before->count*sizeof(Slot))) return i;
        if (!match) match = i;
    }
    return match;
}

/* BUILD_CAP reserves the first three grants and up to nine picks. Let
 * optional grants use any spare space after all providers finish. In a
 * 19-record Survey the fourth objective outranks manual Eagle Rearm. */
static unsigned Fit(Loadout* list, unsigned start, unsigned picks)
{
    if (!start)
    {
        if (list->count > MAX_SLOTS) list->count = MAX_SLOTS;
        return 0;
    }
    while (list->count > MAX_SLOTS)
    {
        unsigned drop = 0, best = 100;
        for (unsigned i=CORE_GRANTS; i<list->count; ++i)
        {
            if (i >= start && i < start+picks) continue;
            uint32_t type = list->slots[i].type;
            unsigned rank = type == HF_STRATAGEM_EAGLE_REARM ? 4 : 5;
            if (i < start)
            {
                rank = type == HF_STRATAGEM_M102_GUNNER_FRV ? 1 :
                       type == HF_STRATAGEM_UPLOAD_DISCOVERY ? 2 : 3;
                /* An objective may share a type with a pick. Only a
                 * prefix grant is eligible for duplicate removal. */
                for (unsigned j=start; j<start+picks; ++j)
                    if (list->slots[j].type == type) rank = 0;
            }
            if (rank < best) { best = rank; drop = i; }
        }
        if (drop < start) --start;
        --list->count;
        memmove(list->slots+drop, list->slots+drop+1, (list->count-drop)*sizeof(Slot));
        memset(list->slots+list->count, 0, sizeof(Slot));
    }
    return start;
}

static void LogBuild(uint32_t before, unsigned native, const Loadout* list, int diff, unsigned start)
{
    char types[MAX_SLOTS*11+1] = {0};
    size_t used = 0;
    if (list)
        for (unsigned i=0; i<list->count && i<MAX_SLOTS; ++i)
            used += (size_t)snprintf(types+used, sizeof types-used, "%s%u", i ? "," : "", list->slots[i].type);
    api->log(self, "mission build before=%lld native=%u after=%lld live_diff=%d first=%u types=[%s]",
             before == UINT32_MAX ? -1LL : (long long)before, native,
             list ? (long long)list->count : -1LL, diff, start, types);
}

/* B4EEC0 is the sole caller of BUILD_LIST (B4F08E). Stage its entire
 * provider pass, including 5DBCC0 and the booster/planet grants. Guessing
 * four spare slots at BUILD_LIST alone loses picks or objective commands.
 * The original function only mutates the slot array and its count. */
static void Build(Loadout* live)
{
    if (!Armed()) { dispatchOriginal(live); return; }
    int trace = InterlockedCompareExchange(&loggedBuilds, 0, 0) < 4 &&
                InterlockedIncrement(&loggedBuilds) <= 4;
    int raw = cd_read_live_mission_difficulty(api->read, game);
    int diff = raw;
    Loadout before, list;
    if ((uintptr_t)live < 65536 || api->read((uintptr_t)live, &before, sizeof before))
    {
        dispatchOriginal(live);
        if (trace) LogBuild(UINT32_MAX, 0, NULL, diff, 0);
        return;
    }
    if (before.count > PICK_LIMIT)
    {
        dispatchOriginal(live);
        if (trace) LogBuild(before.count, live->count, live, diff, 0);
        return;
    }
    /* An expanded panel can launch while the level generator still
     * reports the preceding mission. Use the selected operation then. */
    if (!diff || (before.count > COLUMNS && !Active(diff))) diff = PrepDifficulty();
    unsigned start = 0, native;
    if (Active(diff))
    {
        list = before;
        dispatchOriginal(&list);
        native = list.count;
        start = Fit(&list, FindPicks(&list, &before), before.count);
        if (live->count != before.count || live->peer != before.peer || list.peer != before.peer ||
            memcmp(live->slots, before.slots, before.count*sizeof(Slot)))
        {
            if (trace) LogBuild(before.count, native, live, diff, 0);
            return;
        }
        memcpy(live->slots, list.slots, MAX_SLOTS*sizeof(Slot));
        live->count = list.count;
        int after = cd_read_live_mission_difficulty(api->read, game);
        if (after && after != diff && after != raw) start = 0;
    }
    else
    {
        dispatchOriginal(live);
        native = live->count;
    }
    if (start) Remember(live, start, before.count);
    else if (live->count >= before.count+CORE_GRANTS)
    {
        AcquireSRWLockExclusive(&planLock);
        for (unsigned k=0; k<8; ++k)
            if (plans[k].peer == live->peer) memset(&plans[k], 0, sizeof plans[k]);
        ReleaseSRWLockExclusive(&planLock);
    }
    if (trace) LogBuild(before.count, native, live, diff, start);
}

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
        if (!plan->count || !plan->picks || plan->picks > PICK_LIMIT || plan->count > count) continue;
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

static int Grid(const Entry entries[MAX_SLOTS], unsigned count, const LayoutPlan* plan, float blend, Point out[MAX_SLOTS])
{
    if (!(blend >= 0 && blend <= 1)) return 0;
    if (count > MAX_SLOTS || !plan->picks || plan->picks > PICK_LIMIT ||
        plan->start > count || plan->picks > count-plan->start) return 0;
    /* Native 1834DD0 skips inactive grants (e.g. SOS on a full squad). */
    unsigned prefix = 0;
    float first = 0, step = 0, left = 0;
    for (unsigned i=0; i<plan->start; ++i)
    {
        const Entry* pe = &entries[i];
        if (!pe->visible) continue;
        if (!ValidPoint(pe->anchors.open) || !(pe->reveal >= 0 && pe->reveal <= 1)) return 0;
        if (!prefix) { first = pe->anchors.open.y; left = pe->anchors.open.x; }
        if (prefix == 1) step = pe->anchors.open.y - first;
        ++prefix;
    }
    if (prefix < 2 || !(fabsf(step) > 0 && fabsf(step) < 1024)) return 0;
    float compact = 0;
    unsigned row = 0;
    for (unsigned i=0; i<count; ++i)
    {
        const Entry* e = &entries[i];
        if (!e->visible && (i < plan->start || i >= plan->start+plan->picks)) continue;
        if (!e->visible || !ValidPoint(e->anchors.open) || !ValidPoint(e->anchors.closed) ||
            !(e->reveal >= 0 && e->reveal <= 1)) return 0;
        unsigned openRow = row++;
        float t = fmaxf(blend, e->reveal);
        out[i].x = t*left + (1-t)*e->anchors.closed.x;
        out[i].y = first + ((1-blend)*compact + blend*(float)openRow)*step;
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
    if (!FindGrid(entries, count, &plan) || !Grid(entries, count, &plan, blend, grid)) return;
    /* Change only this frame's positions. Native endpoints stay pristine for
     * subsequent updates, mission changes and any failed layout check. */
    for (unsigned i=0; i<count; ++i)
    {
        if (!entries[i].visible || (i < plan.start && blend == 1)) continue;
        position(Widget(menu,i), XY(grid[i].x, grid[i].y));
    }
    if (blend == 1 && !InterlockedExchange(&loggedHud, 1))
    {
        float stepY = plan.picks > 1 ? (grid[plan.start+1].y - grid[plan.start].y) : 0.0f;
        api->log(self, "vertical HUD first=%u picks=%u total=%u width=%.2f step=%.2f",
                 plan.start, plan.picks, count, width, stepY);
    }
}

static uintptr_t Hud(uintptr_t menu, float dt, uint32_t player, float blend)
{
    uintptr_t result = hudOriginal(menu, dt, player, blend);
    if (menu >= 65536 && Armed() &&
        api->game_state(self) == HF_STATE_MISSION &&
        Active(cd_read_live_mission_difficulty(api->read, game))) Layout(menu, blend);
    return result;
}

static const struct { unsigned rva; void* detour; void** original; } hooks[] = {
    {HUD, Hud, (void**)&hudOriginal},
    {DISPATCH, Build, (void**)&dispatchOriginal},
    {TEARDOWN, Teardown, (void**)&teardownOriginal},
    {PACK, Pack, (void**)&packOriginal},
    {COMMIT, Commit, (void**)&commitOriginal},
    {READY, Ready, (void**)&readyOriginal},
    {NAV, Navigate, (void**)&navOriginal},
    {TICK, Tick, (void**)&tickOriginal},
    {BIND, Bind, (void**)&bindOriginal}
};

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
    position = (PositionFn)(game + POSITION);
    ui.make = (void*)(game + MAKE_CARD);
    ui.drop = (void*)(game + DROP_CARD);
    ui.size = (PositionFn)(game + RESIZE);
    ui.anchor = (PositionFn)(game + ANCHOR);
    ui.pivot = (PositionFn)(game + PIVOT);
    ui.attach = (void*)(game + ATTACH);
    ui.set = (void*)(game + SET_TYPE);
    ui.refresh = (void*)(game + REFRESH);
    ui.hit = (void*)(game + HIT);
    ui.focus = (void*)(game + FOCUS);
    ui.direction = (void*)(game + DIRECTION);
    ui.sound = (void*)(game + NAV_SOUND);
    ui.resolve = (void*)(game + STABLE_TYPE);
    ui.info = (void*)(game + TYPE_INFO);
    for (unsigned i=0; i<sizeof hooks / sizeof *hooks; ++i)
    {
        if (!api->hook(mod, game+hooks[i].rva, hooks[i].detour, hooks[i].original)) continue;
        api->log(mod, "off: hook failed game.dll+%X", hooks[i].rva);
        while (i) api->unhook(mod, game+hooks[--i].rva);
        goto off;
    }
    InterlockedExchange(&armed, 1);
    api->set_status(mod, "D11/D12 5+4 Drop Prep and vertical HUD armed");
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

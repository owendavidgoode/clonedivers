/* Offline experiment for the decoded build 25480438. Use the SDK hook chain,
 * never replace the mission grant site shared by HellForge and Chaos. */
#include "hellforge_mod.h"
#include "hellforge_content.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#if __has_include("clonedivers_host_options.h")
#include "clonedivers_host_options.h"
#else
#include "../../chaos-invasions/src/clonedivers_host_options.h"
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
    {POSITION, "48 89 5C 24 18 48 89 6C 24 20 48 89 54 24 10"}
};

typedef struct { uint32_t type, uses; uint8_t state[40]; } Slot;
typedef struct {
    uint8_t prefix[0x188];
    Slot slots[32];
    uint32_t count;
    uint8_t tail[0x9E8 - 0x78C];
    int64_t peer;
} Loadout;
_Static_assert(sizeof(Slot) == 0x30 && offsetof(Loadout, count) == 0x788 &&
               offsetof(Loadout, peer) == 0x9E8 && sizeof(Loadout) == 0x9F0, "mission loadout");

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
static LONG loggedGrant, loggedHud;

static int Active(void)
{
    if (!InterlockedCompareExchange(&armed, 0, 0)) return 0;
    int d = cd_read_live_mission_difficulty(api->read, game);
    return d == 11 || d == 12;
}

/* Deterministic vanilla types. Preserve the four player picks and every native grant.
 * No duplicate codes, Eagle rearm slots, profile changes or extra picker slots. */
static int Choose(const uint32_t* types, unsigned n, uint32_t out[4])
{
    static const uint32_t pool[] = {
        HF_STRATAGEM_ORBITAL_PRECISION_STRIKE, HF_STRATAGEM_FX12_SHIELD_GENERATOR_RELAY,
        HF_STRATAGEM_B1_SUPPLY_PACK, HF_STRATAGEM_AMG43_MACHINE_GUN_SENTRY,
        HF_STRATAGEM_ORBITAL_EMS_STRIKE, HF_STRATAGEM_LIFT850_JUMP_PACK,
        HF_STRATAGEM_ORBITAL_SMOKE_STRIKE, HF_STRATAGEM_AM23_EMS_MORTAR_SENTRY,
        HF_STRATAGEM_AG16_GATLING_SENTRY, HF_STRATAGEM_SH32_SHIELD_GENERATOR_PACK,
        HF_STRATAGEM_ORBITAL_GATLING_BARRAGE, HF_STRATAGEM_ORBITAL_AIRBURST_STRIKE
    };
    if (n < 4 || n > 12) return 0;
    for (unsigned i = 0; i < n; ++i)
    {
        if (!types[i] || types[i] >= 150) return 0;
        for (unsigned j = 0; j < i; ++j) if (types[i] == types[j]) return 0;
    }
    unsigned used = 0;
    for (unsigned k = 0; k < sizeof pool / sizeof *pool && used < 4; ++k)
    {
        unsigned i = 0;
        while (i < n && types[i] != pool[k]) ++i;
        if (i == n) out[used++] = pool[k];
    }
    return used == 4;
}

static uintptr_t Build(uintptr_t context, Loadout* live)
{
    Slot picks[4];
    uint32_t before;
    int candidate = Active() && (uintptr_t)live >= 65536 &&
        !api->read((uintptr_t)&live->count, &before, sizeof before) && before == 4 &&
        !api->read((uintptr_t)live->slots, picks, sizeof picks);
    uintptr_t result = buildOriginal(context, live);
    if (!candidate || !Active()) return result;
    Loadout list;
    uintptr_t customization;
    if (api->read((uintptr_t)live, &list, sizeof list) || list.count < 7 || list.count > 12 ||
        list.slots[0].type != HF_STRATAGEM_REINFORCEMENT_BEACON ||
        list.slots[1].type != HF_STRATAGEM_SOSBEACON || list.slots[2].type != HF_STRATAGEM_RESUPPLY ||
        api->read(game + 0x33264F8, &customization, 8) || customization < 65536) return result;
    unsigned n = list.count, start = 3;
    for (; start + 4 <= n; ++start)
    {
        unsigned j = 0;
        while (j < 4 && list.slots[start+j].type == picks[j].type) ++j;
        if (j == 4) break;
    }
    if (start + 4 > n) return result;
    uint32_t types[12], bonus[4];
    for (unsigned i = 0; i < n; ++i) types[i] = list.slots[i].type;
    if (!Choose(types, n, bonus)) return result;
    /* Native grants have initialized timers and flags. Use the same initial state
     * and ask the game's uses(customization, peer, type, 0) for each bonus. */
    memmove(list.slots + start + 8, list.slots + start + 4, (n - start - 4) * sizeof(Slot));
    for (unsigned i = 0; i < 4; ++i)
    {
        Slot* s = &list.slots[start+4+i];
        *s = list.slots[0];
        s->type = bonus[i];
        s->uses = usesFor(customization, list.peer, bonus[i], 0);
    }
    /* This is the caller-owned mission scratch record. Publish the count last. */
    if (live->count != n || live->peer != list.peer) return result;
    memcpy(live->slots + start + 4, list.slots + start + 4, (n - start) * sizeof(Slot));
    live->count = n + 4;
    if (!InterlockedExchange(&loggedGrant, 1))
        api->log(self, "mission picks=%u..%u bonus=%u,%u,%u,%u total=%u", start, start+3,
                 bonus[0], bonus[1], bonus[2], bonus[3], n+4);
    return result;
}


typedef struct { float x, y; } Point;
typedef struct { Point closed, open; } Anchors;
typedef struct {
    uint8_t visible, pad[0x47];
    Anchors anchors;
    uint32_t slot, type;
} Entry;
_Static_assert(offsetof(Entry, slot) == 0x58, "entry +0x36f0 to +0x3748");
enum { FIRST = 0x110, STRIDE = 0x3760, DISPLAY = 0x36F0, ANCHORS = 0x3738 };

static uintptr_t Widget(uintptr_t menu, unsigned i) { return menu + FIRST + i * STRIDE; }

/* Identify the exact four bonuses without keeping pointers to prior players or
 * carrying layout decisions over to another mission. Never move utilities. */
static int FindGrid(const Entry entries[16], unsigned count)
{
    if (count < 11 || count > 16 || entries[0].type != HF_STRATAGEM_REINFORCEMENT_BEACON ||
        entries[1].type != HF_STRATAGEM_SOSBEACON || entries[2].type != HF_STRATAGEM_RESUPPLY) return -1;
    int found = -1;
    for (unsigned start = 3; start+8 <= count; ++start)
    {
        uint32_t types[12], bonus[4];
        unsigned n = 0;
        for (unsigned j = 0; j < count; ++j)
            if (j < start+4 || j >= start+8) types[n++] = entries[j].type;
        if (!Choose(types, n, bonus)) continue;
        unsigned k = 0;
        while (k < 4 && entries[start+4+k].type == bonus[k]) ++k;
        if (k != 4) continue;
        if (found >= 0) return -1;
        found = (int)start;
    }
    return found;
}

static int ValidPoint(Point p)
{
    return isfinite(p.x) && isfinite(p.y) && fabsf(p.x) < 16384 && fabsf(p.y) < 16384;
}

static int Grid(Anchors origin, float width, float height, Anchors out[8])
{
    if (!ValidPoint(origin.open) || !ValidPoint(origin.closed) ||
        !(width > 0 && width < 4096 && height > 0 && height < 1024)) return 0;
    for (unsigned i = 0; i < 8; ++i)
    {
        float dx = (i % 4) * (width + height * 0.25f);
        float dy = -(float)(i / 4) * height * 1.125f;
        out[i] = (Anchors){{origin.closed.x + dx, origin.closed.y + dy},
                           {origin.open.x + dx, origin.open.y + dy}};
        if (!ValidPoint(out[i].closed) || !ValidPoint(out[i].open)) return 0;
    }
    return 1;
}

static void Layout(uintptr_t menu)
{
    Entry entries[16];
    unsigned count = 0;
    for (unsigned i = 0; i < 16; ++i)
    {
        Entry* e = entries+i;
        if (api->read(Widget(menu,i)+DISPLAY, e, sizeof *e) || e->slot != i) return;
        if (e->type) count = i+1;
    }
    int start = FindGrid(entries, count);
    if (start < 0) return;
    float width = 0, height = 0;
    for (unsigned i = 0; i < 8; ++i)
    {
        const Entry* e = entries + start+i;
        float rect[6]; /* +0x0c size.xy, +0x1c scale.xy */
        if (!e->visible || !ValidPoint(e->anchors.open) || !ValidPoint(e->anchors.closed) ||
            api->read(Widget(menu,start+i)+12, rect, sizeof rect)) return;
        float w = rect[0]*rect[4], h = rect[1]*rect[5];
        if (!(w > 0 && h > 0)) return;
        width = fmaxf(width, w);
        height = fmaxf(height, h);
    }
    Anchors grid[8];
    Point current;
    if (!Grid(entries[start].anchors, width, height, grid) ||
        api->read(Widget(menu,start)+4, &current, sizeof current) || !ValidPoint(current)) return;
    /* Native layout writes both animation endpoints. Keep the first cell fixed
     * and derive all others from it on every pass, never from a previous delta. */
    for (unsigned i = 1; i < 8; ++i)
    {
        uintptr_t widget = Widget(menu,start+i);
        if (!memcmp(&entries[start+i].anchors, &grid[i], sizeof grid[i])) continue;
        memcpy((void*)(widget + ANCHORS), grid+i, sizeof grid[i]);
        Point pos = {current.x + (grid[i].open.x - grid[0].open.x),
                     current.y + (grid[i].open.y - grid[0].open.y)};
        uint64_t packed;
        memcpy(&packed, &pos, sizeof packed);
        position(widget, packed);
    }
    if (!InterlockedExchange(&loggedHud, 1))
        api->log(self, "two-row HUD first=%d width=%.2f height=%.2f", start, width, height);
}

static uintptr_t Hud(uintptr_t menu, float dt, uint32_t player, float blend)
{
    uintptr_t result = hudOriginal(menu, dt, player, blend);
    if (menu >= 65536 && Active() && api->game_state(self) == HF_STATE_MISSION) Layout(menu);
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
    api->set_status(mod, "D11/D12 mission bonuses and two-row HUD armed");
    return;
off:
    api->set_status(mod, "off: unverified code or unavailable hook");
}

static int Enabled(const char* folder)
{
    wchar_t dir[1024], path[1100], value[16];
    if (!folder || !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, folder, -1, dir, 1024) ||
        swprintf(path, 1100, L"%ls\\options.ini", dir) < 0) return 0;
    return GetPrivateProfileStringW(L"doubled-stratagems", L"enabled", L"", value, 16, path) == 1 &&
        value[0] == L'1';
}

HF_MOD_EXPORT int hellforge_mod_init(const HfApi* hf, HfMod* mod)
{
    if (!hf || hf->version < 20 || hf->size < offsetof(HfApi, unhook) + sizeof hf->unhook ||
        !hf->build_id || !hf->build_id() || strcmp(hf->build_id(), "25480438") ||
        !hf->read || !hf->hook || !hf->unhook || !hf->code_matches || !hf->module_base ||
        !hf->on || !hf->game_state || !hf->mod_folder || !hf->set_status || !hf->log) return 1;
    api = hf;
    self = mod;
    if (!Enabled(api->mod_folder(mod)))
    {
        api->set_status(mod, "off: opt in with enabled=1 in options.ini");
        return 0;
    }
    return hf_on_game_loaded(mod, Loaded, NULL);
}

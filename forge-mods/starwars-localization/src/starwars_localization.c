/* Star Wars Localization Bridge 0.2.26 (clonedivers.starwars-localization)
 * Target: Helldivers 2 Steam build 25480438, HellForge Mod SDK 16-20.
 *
 * Restores pack text when the Forge Credits patch wins. In either load order
 * the same per-mode overrides supply equipment, station and caption strings
 * while the original provider retains all Forge Credits labels. */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hellforge_mod.h"
#include "loc_table.h"

/* Reviewed build 25480438 game.dll engine API pointer offset (HellForge registry.c:83). */
#define SW_LOC_TARGET_BUILD "25480438"
#define SW_LOC_REG_ENGINE_API_RVA 0x3326308u
#define SW_LOC_ENGINE_API_TABLE_OFF 0x10u
#define SW_LOC_ENGINE_TEXT_SLOT_OFF 1000u

typedef const char* (*SwEngineTextFn)(uint32_t id, void* a, void* b, void* c);

static const HfApi* g_api;
static HfMod* g_mod;
static SwLocTable* volatile g_active_table;
static void* g_orig_text_slot;
static uintptr_t g_hooked_target;
static volatile LONG g_hook_state; /* 0 = pending, 1 = installing, 2 = hooked, -1 = failed, -2 = disarmed */
static volatile LONG64 g_hits;
static volatile LONG64 g_misses;
static volatile LONG g_tick_attempts;
static volatile LONG g_logged_first_hit;
static uint32_t g_first_hit_id;
static const char* g_first_hit_text;
static float g_stats_elapsed;
static LONG64 g_last_logged_hits;

/* Always invoke directly through HellForge's managed *original slot without copying to a local
 * function-pointer variable (hellforge_mod.h:1317-1318): HellForge rewrites g_orig_text_slot
 * when another hook joins or leaves the chain. */
#define SW_CALL_ORIG_TEXT(id, a, b, c) \
    ((*(SwEngineTextFn volatile*)&g_orig_text_slot) != NULL \
        ? (*(SwEngineTextFn volatile*)&g_orig_text_slot)((id), (a), (b), (c)) \
        : "")

static const char* SwTextDetour(uint32_t id, void* a, void* b, void* c) {
    if (InterlockedCompareExchange(&g_hook_state, 0, 0) != 2) {
        return SW_CALL_ORIG_TEXT(id, a, b, c);
    }
    const SwLocTable* tbl = (const SwLocTable*)InterlockedCompareExchangePointer(
        (PVOID volatile*)&g_active_table, NULL, NULL);
    /* IDs are unique across the 18 US tables, including those absent from the pack. */
    const char* hit = tbl != NULL ? SwLocLookup(tbl, id) : NULL;
    if (hit != NULL) {
        if (InterlockedCompareExchange(&g_logged_first_hit, 1, 0) == 0) {
            g_first_hit_id = id;
            g_first_hit_text = hit;
            MemoryBarrier();
            InterlockedExchange(&g_logged_first_hit, 2);
        }
        InterlockedIncrement64(&g_hits);
        return hit;
    }
    InterlockedIncrement64(&g_misses);
    return SW_CALL_ORIG_TEXT(id, a, b, c);
}

static int ResolveDataDirFromExe(char* out, size_t out_size) {
    char exe_path[MAX_PATH];
    DWORD len = GetModuleFileNameA(NULL, exe_path, (DWORD)(sizeof exe_path));
    if (len == 0 || len >= sizeof exe_path) return 0;

    /* Strip \helldivers2.exe -> <game>\bin */
    char* slash1 = strrchr(exe_path, '\\');
    if (slash1 == NULL) slash1 = strrchr(exe_path, '/');
    if (slash1 == NULL) return 0;
    *slash1 = '\0';

    /* Strip \bin -> <game> */
    char* slash2 = strrchr(exe_path, '\\');
    if (slash2 == NULL) slash2 = strrchr(exe_path, '/');
    if (slash2 == NULL) return 0;
    *slash2 = '\0';

    int n = snprintf(out, out_size, "%s\\data", exe_path);
    return n > 0 && (size_t)n < out_size;
}

static void TryInstallTextHook(const char* where) {
    const SwLocTable* tbl = (const SwLocTable*)InterlockedCompareExchangePointer(
        (PVOID volatile*)&g_active_table, NULL, NULL);
    if (tbl == NULL || tbl->count == 0 || g_api == NULL || g_mod == NULL) return;
    if (InterlockedCompareExchange(&g_hook_state, 0, 0) != 0) return;

    size_t game_size = 0;
    uintptr_t game = g_api->module_base("game.dll", &game_size);
    if (game == 0 || game_size <= SW_LOC_REG_ENGINE_API_RVA + 8u) return;

    uintptr_t api_ptr = 0;
    uintptr_t table_ptr = 0;
    uintptr_t text_fn = 0;
    if (g_api->read(game + SW_LOC_REG_ENGINE_API_RVA, &api_ptr, sizeof api_ptr) != 0 || api_ptr == 0) return;
    if (g_api->read(api_ptr + SW_LOC_ENGINE_API_TABLE_OFF, &table_ptr, sizeof table_ptr) != 0 || table_ptr == 0) return;
    if (g_api->read(table_ptr + SW_LOC_ENGINE_TEXT_SLOT_OFF, &text_fn, sizeof text_fn) != 0 || text_fn == 0) return;

    if (InterlockedCompareExchange(&g_hook_state, 1, 0) != 0) return;

    /* Verify text_fn is in readable executable code (helldivers2.exe or HellForge's TextDetour). */
    uint8_t probe[4] = {0, 0, 0, 0};
    if (g_api->read(text_fn, probe, sizeof probe) != 0) {
        InterlockedCompareExchange(&g_hook_state, 0, 1);
        return;
    }

    int rc = g_api->hook_ex(g_mod, text_fn, (void*)SwTextDetour, &g_orig_text_slot, 0);
    if (rc != 0) {
        InterlockedCompareExchange(&g_hook_state, -1, 1);
        g_api->log(g_mod, "starwars-localization: hook_ex failed at 0x%llx (%s); staying fail-closed",
            (unsigned long long)text_fn, where);
        return;
    }

    g_hooked_target = text_fn;
    MemoryBarrier();
    if (InterlockedCompareExchange(&g_hook_state, 2, 1) != 1) {
        /* Lost race to disarm (-2) during hook_ex: undo hook immediately. */
        g_hooked_target = 0;
        if (g_api->size >= offsetof(HfApi, unhook) + sizeof(g_api->unhook) && g_api->unhook != NULL) {
            g_api->unhook(g_mod, text_fn);
        }
        return;
    }

    const char* owner = "unknown";
    uintptr_t owner_base = 0;
    HMODULE mod_handle = NULL;
    char mod_name[MAX_PATH];
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            (LPCSTR)text_fn, &mod_handle) && mod_handle != NULL) {
        owner_base = (uintptr_t)mod_handle;
        DWORD n = GetModuleFileNameA(mod_handle, mod_name, (DWORD)(sizeof mod_name));
        if (n > 0 && n < sizeof mod_name) {
            const char* slash = strrchr(mod_name, '\\');
            owner = slash != NULL ? slash + 1 : mod_name;
        }
    }
    g_api->log(g_mod,
        "starwars-localization: hooked engine text lookup at 0x%llx (%s+0x%llx) on %s — serving %u Star Wars overrides",
        (unsigned long long)text_fn,
        owner,
        owner_base != 0 && text_fn >= owner_base ? (unsigned long long)(text_fn - owner_base) : 0ULL,
        where,
        tbl->count);
}

static void OnEvent(HfMod* mod, HfEvent event, void* user) {
    (void)mod;
    (void)user;
    if (event == HF_EVENT_GAME_LOADED) {
        TryInstallTextHook("HF_EVENT_GAME_LOADED");
    } else if (event == HF_EVENT_ENTITIES_READY) {
        TryInstallTextHook("HF_EVENT_ENTITIES_READY");
    } else if (event == HF_EVENT_SESSION_END) {
        InterlockedExchange(&g_hook_state, -2);
        if (g_api != NULL && g_mod != NULL) {
            const SwLocTable* tbl = (const SwLocTable*)InterlockedCompareExchangePointer(
                (PVOID volatile*)&g_active_table, NULL, NULL);
            g_api->log(g_mod, "starwars-localization: session end stats hits=%lld misses=%lld overrides=%u",
                (long long)InterlockedCompareExchange64(&g_hits, 0, 0),
                (long long)InterlockedCompareExchange64(&g_misses, 0, 0),
                tbl != NULL ? tbl->count : 0u);
        }
    }
}

static void OnGameThread(HfMod* mod, float dt, void* user) {
    (void)mod;
    (void)user;
    if (InterlockedCompareExchange(&g_hook_state, 0, 0) == 0) {
        LONG attempt = InterlockedIncrement(&g_tick_attempts);
        if (attempt <= 600) {
            TryInstallTextHook("on_game_thread");
        }
        return;
    }
    if (InterlockedCompareExchange(&g_logged_first_hit, 3, 2) == 2 && g_api != NULL && g_mod != NULL) {
        g_api->log(g_mod, "starwars-localization: first live override id=0x%08x -> \"%.64s\"",
            g_first_hit_id, g_first_hit_text != NULL ? g_first_hit_text : "");
    }
    if (dt > 0.0f && dt < 5.0f) {
        g_stats_elapsed += dt;
        if (g_stats_elapsed >= 30.0f) {
            g_stats_elapsed = 0.0f;
            LONG64 hits = InterlockedCompareExchange64(&g_hits, 0, 0);
            if (hits != g_last_logged_hits && g_api != NULL && g_mod != NULL) {
                const SwLocTable* tbl = (const SwLocTable*)InterlockedCompareExchangePointer(
                    (PVOID volatile*)&g_active_table, NULL, NULL);
                g_last_logged_hits = hits;
                g_api->log(g_mod, "starwars-localization: health hits=%lld misses=%lld overrides=%u",
                    (long long)hits,
                    (long long)InterlockedCompareExchange64(&g_misses, 0, 0),
                    tbl != NULL ? tbl->count : 0u);
            }
        }
    }
}

HF_MOD_EXPORT int hellforge_mod_init(const HfApi* api, HfMod* mod) {
    if (api == NULL || mod == NULL) return 1;
    if (api->version < 16u || api->size < offsetof(HfApi, hook_ex) + sizeof(api->hook_ex) || api->log == NULL) {
        return 1;
    }
    if (api->on == NULL || api->on_game_thread == NULL || api->module_base == NULL ||
        api->read == NULL || api->hook_ex == NULL || api->build_id == NULL) {
        api->log(mod, "starwars-localization: missing required SDK 16+ API pointers; staying inactive");
        return 0;
    }

    const char* build_id = api->build_id();
    if (build_id == NULL || strcmp(build_id, SW_LOC_TARGET_BUILD) != 0) {
        api->log(mod, "starwars-localization: unsupported game build '%s' (expected %s); staying inactive",
            build_id != NULL ? build_id : "<null>", SW_LOC_TARGET_BUILD);
        return 0;
    }

    char data_dir[MAX_PATH];
    if (!ResolveDataDirFromExe(data_dir, sizeof data_dir)) {
        api->log(mod, "starwars-localization: could not resolve game data directory; staying inactive");
        return 0;
    }

    SwLocTable* next_table = (SwLocTable*)calloc(1, sizeof(SwLocTable));
    if (next_table == NULL) {
        api->log(mod, "starwars-localization: allocation failed; staying inactive");
        return 0;
    }

    SwLocLoadReport report;
    if (SwLocLoadFromDataDir(data_dir, next_table, &report) != 0) {
        SwLocFreeTable(next_table);
        free(next_table);
        api->log(mod, "starwars-localization: scan failed for %s; staying inactive", data_dir);
        return 0;
    }

    switch (report.status) {
        case SW_LOC_NO_PATCHES:
            SwLocFreeTable(next_table);
            free(next_table);
            api->log(mod, "starwars-localization: no US TEXT patches found in %s (%d archive(s) scanned); inactive",
                data_dir, report.scanned_patches);
            return 0;
        case SW_LOC_ALREADY_TOPMOST:
            SwLocFreeTable(next_table);
            free(next_table);
            api->log(mod, "starwars-localization: pack TEXT patch_%d is already topmost (%u strings, mode=%s); no hook needed",
                report.base_patch_index, report.base_string_count, SwLocModeName(report.mode));
            return 0;
        case SW_LOC_VANILLA_ONLY:
            SwLocFreeTable(next_table);
            free(next_table);
            api->log(mod, "starwars-localization: forge-credits patch_%d has no Star Wars TEXT beneath it; inactive",
                report.base_patch_index);
            return 0;
        case SW_LOC_CURATED_LOADED:
            api->log(mod,
                "starwars-localization: pack TEXT patch_%d is topmost (%s mode, %u strings); serving %u curated overrides",
                report.base_patch_index,
                SwLocModeName(report.mode),
                report.base_string_count,
                report.curated_applied);
            break;
        case SW_LOC_DIFF_LOADED:
            api->log(mod,
                "starwars-localization: loaded %u overrides (%u curated, mode=%s) from patch_%d (%u strings) beneath forge-credits patch_%d (%u strings; %u Forge Credits labels preserved)",
                report.diff_count,
                report.curated_applied,
                SwLocModeName(report.mode),
                report.pack_patch_index,
                report.pack_string_count,
                report.base_patch_index,
                report.base_string_count,
                report.preserved_forge_credits);
            break;
        default:
            SwLocFreeTable(next_table);
            free(next_table);
            api->log(mod, "starwars-localization: unexpected status %d; staying inactive", (int)report.status);
            return 0;
    }

    g_api = api;
    g_mod = mod;
    g_hooked_target = 0;
    InterlockedExchange64(&g_hits, 0);
    InterlockedExchange64(&g_misses, 0);
    InterlockedExchange(&g_tick_attempts, 0);
    InterlockedExchange(&g_logged_first_hit, 0);
    g_stats_elapsed = 0.0f;
    g_last_logged_hits = 0;
    /* Publish immutable table for process lifetime; never free previously published storage. */
    InterlockedExchangePointer((PVOID volatile*)&g_active_table, next_table);
    InterlockedExchange(&g_hook_state, 0);

    api->on(mod, HF_EVENT_GAME_LOADED, OnEvent, NULL);
    api->on(mod, HF_EVENT_ENTITIES_READY, OnEvent, NULL);
    if (api->version >= 16u) {
        api->on(mod, HF_EVENT_SESSION_END, OnEvent, NULL);
    }
    api->on_game_thread(mod, OnGameThread, NULL);
    TryInstallTextHook("init");
    return 0;
}

HF_MOD_EXPORT int hellforge_mod_unload(const HfApi* api, HfMod* mod, uint32_t reason) {
    (void)reason;
    /* Disarm detour (-2 blocks SwTextDetour, OnGameThread re-hooks, and racing TryInstallTextHook). */
    LONG prev_state = InterlockedExchange(&g_hook_state, -2);
    MemoryBarrier();
    if (prev_state == 2 && api != NULL &&
        api->size >= offsetof(HfApi, unhook) + sizeof(api->unhook) && api->unhook != NULL) {
        uintptr_t target = g_hooked_target;
        if (target != 0 && api->unhook(mod, target) == 0) {
            g_hooked_target = 0;
        }
    }
    /* Published immutable table storage and g_orig_text_slot stay alive for the process
     * lifetime (hellforge_mod.h:26-27, 1317-1318, 1629-1631) so in-flight detours and engine
     * callers holding returned pool pointers never read reclaimed memory. */
    return 0;
}

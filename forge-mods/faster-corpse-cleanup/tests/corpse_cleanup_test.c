/* Host/joiner authority gate + clonedivers-host-options.json unit tests for
 * Faster Corpse Cleanup 1.0.6-clonedivers.1 (SDK 16, build 25480438). */
#define CC_UNIT_TEST 1
#define C6_NATIVE_EXPERIMENTAL_ENABLED 0
#include "../src/corpse_cleanup.c"
#include <stdarg.h>

static unsigned g_checks = 0;
static unsigned g_failed = 0;

#define CHECK(cond, msg) do { \
    ++g_checks; \
    if (!(cond)) { \
        ++g_failed; \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
    } \
} while (0)

/* ---- Synthetic memory & HfApi mock ---- */
static uint32_t g_mock_role = HF_SESSION_SOLO;
static uint32_t g_mock_state = HF_STATE_MISSION;
static char g_mock_folder[512];
static unsigned g_mock_write_calls = 0;
static unsigned g_mock_remove_calls = 0;
static int g_remove_emits_kill;
static void (*g_remove_side_effect)(void);
static char g_first_removal_log[4096];
static unsigned g_removal_logs=0;
static char g_last_removal_log[4096];
static uint32_t g_last_removed_entity = 0;

/* Mock HealthComponentData record for cc_targets[0] */
static uint8_t g_health_record[CC_STRIDE];

/* Mock game.dll / entity-registry / death-queue arena */
static uintptr_t g_fake_game_base = 0x0000018000000000ULL;
static uintptr_t g_fake_context_ptr = 0;
static uintptr_t g_fake_lg_ptr = 0;
static uint8_t g_fake_registry[0xF40000];
static uint8_t g_fake_buckets[64 * 8];
static uint32_t g_fake_pending_rows[64];
static uint8_t g_fake_queue[0x22000];

static void mock_log(HfMod* m, const char* fmt, ...)
{
    (void)m;
    if(strncmp(fmt,"CC_REMOVE_REQUEST:",18)==0){
        va_list ap;va_start(ap,fmt);vsnprintf(g_last_removal_log,sizeof g_last_removal_log,fmt,ap);va_end(ap);if(!g_removal_logs)memcpy(g_first_removal_log,g_last_removal_log,sizeof g_first_removal_log);++g_removal_logs;
    }
}

static const char* mock_build_id(void)
{
    return "25480438";
}

static const char* mock_mod_folder(HfMod* m)
{
    (void)m;
    return g_mock_folder;
}

static const char* mock_mod_id(HfMod* m)
{
    (void)m;
    return "local.faster-corpse-cleanup";
}

static int mock_mods(HfMod* m, uint32_t index, HfModInfo* out)
{
    (void)m;
    if (!out || out->size != sizeof *out) return 0;
    if (index == 0u) {
        memset(out, 0, sizeof *out);
        out->size = sizeof *out;
        out->id = "local.faster-corpse-cleanup";
        out->kind = HF_MOD_CODE;
        out->loaded = 1u;
        return 1;
    }
    return 0;
}

static uintptr_t mock_component_record(const char* comp, uint64_t res, uint32_t* stride_out)
{
    if (strcmp(comp, "HealthComponentData") == 0 && res == cc_targets[0].resource) {
        if (stride_out) *stride_out = CC_STRIDE;
        return (uintptr_t)g_health_record;
    }
    return 0;
}

static int g_mock_reloc_em_enabled = 0;
static int g_mock_fail_em_bulk_snapshot = 0;
static int32_t g_mock_reloc_em_offset = 0;
static uint32_t g_mock_reloc_em_cap = 4096u;
static uintptr_t g_fake_registry_override = 0u;
static size_t g_fake_registry_override_size = 0u;

static int mock_read(uintptr_t at, void* out, size_t n)
{
    if (g_mock_fail_em_bulk_snapshot && (n == 2048u * 24u || n == 4096u * 24u)) {
        return 1;
    }
    if (g_mock_reloc_em_enabled && n == 7u) {
        if (at == g_fake_game_base + CD_EM_SITE_REC8_RVA) {
            uint8_t b[7] = {0x48u, 0x8Du, 0x80u, 0, 0, 0, 0};
            int32_t v = g_mock_reloc_em_offset / 8;
            memcpy(b + 3u, &v, 4u);
            memcpy(out, b, 7u);
            return 0;
        }
        if (at == g_fake_game_base + CD_EM_SITE_REC1_RVA) {
            uint8_t b[7] = {0x49u, 0x8Du, 0x85u, 0, 0, 0, 0};
            memcpy(b + 3u, &g_mock_reloc_em_offset, 4u);
            memcpy(out, b, 7u);
            return 0;
        }
        if (at == g_fake_game_base + CD_EM_SITE_CNT1_RVA) {
            uint8_t b[7] = {0x8Bu, 0xD0u, 0xBAu, 0, 0, 0, 0};
            memcpy(b + 3u, &g_mock_reloc_em_cap, 4u);
            memcpy(out, b, 7u);
            return 0;
        }
        if (at == g_fake_game_base + CD_EM_SITE_CNT2_RVA) {
            uint8_t b[7] = {0xF3u, 0x00u, 0x3Du, 0, 0, 0, 0};
            memcpy(b + 3u, &g_mock_reloc_em_cap, 4u);
            memcpy(out, b, 7u);
            return 0;
        }
    }
    if (g_fake_registry_override != 0u &&
        at >= g_fake_registry_override &&
        at + n <= g_fake_registry_override + g_fake_registry_override_size) {
        memcpy(out, (const void*)at, n);
        return 0;
    }
    if (at >= (uintptr_t)g_health_record && at + n <= (uintptr_t)g_health_record + sizeof g_health_record) {
        memcpy(out, (const void*)at, n);
        return 0;
    }
    if (at == g_fake_game_base + 0x346BF98u && n == 8) {
        uintptr_t p = g_fake_registry_override ? g_fake_registry_override : (uintptr_t)g_fake_registry;
        memcpy(out, &p, 8);
        return 0;
    }
    if (at == g_fake_game_base + 0x346D500u && n == 8) {
        uintptr_t p = (uintptr_t)g_fake_queue;
        memcpy(out, &p, 8);
        return 0;
    }
    if (at >= (uintptr_t)g_fake_registry && at + n <= (uintptr_t)g_fake_registry + sizeof g_fake_registry) {
        memcpy(out, (const void*)at, n);
        return 0;
    }
    if (at >= (uintptr_t)g_fake_buckets && at + n <= (uintptr_t)g_fake_buckets + sizeof g_fake_buckets) {
        memcpy(out, (const void*)at, n);
        return 0;
    }
    if (at >= (uintptr_t)g_fake_pending_rows && at + n <= (uintptr_t)g_fake_pending_rows + sizeof g_fake_pending_rows) {
        memcpy(out, (const void*)at, n);
        return 0;
    }
    if (at >= (uintptr_t)g_fake_queue && at + n <= (uintptr_t)g_fake_queue + sizeof g_fake_queue) {
        memcpy(out, (const void*)at, n);
        return 0;
    }
    if (at == g_fake_game_base + CD_LG_CONTEXT_RVA && n == 8) {
        memcpy(out, &g_fake_context_ptr, 8);
        return 0;
    }
    if (g_fake_context_ptr != 0 && at >= g_fake_context_ptr && at + n <= g_fake_context_ptr + 0xAF000u) {
        memcpy(out, (const void*)at, n);
        return 0;
    }
    if (g_fake_lg_ptr != 0 && at >= g_fake_lg_ptr && at + n <= g_fake_lg_ptr + 0x200u) {
        memcpy(out, (const void*)at, n);
        return 0;
    }
    return 1;
}

static int mock_write(uintptr_t at, const void* src, size_t n)
{
    if (at >= (uintptr_t)g_health_record && at + n <= (uintptr_t)g_health_record + sizeof g_health_record) {
        ++g_mock_write_calls;
        memcpy((void*)at, src, n);
        return 0;
    }
    return 1;
}

static void mock_session(HfMod* m, HfSession* out)
{
    (void)m;
    memset(out, 0, sizeof *out);
    out->role = g_mock_role;
    out->version = 1u;
}

static uint32_t mock_game_state(HfMod* m)
{
    (void)m;
    return g_mock_state;
}

static uintptr_t mock_module_base(const char* name, size_t* size_out)
{
    if (strcmp(name, "game.dll") == 0) {
        if (size_out) *size_out = 74727424u;
        return g_fake_game_base;
    }
    return 0;
}

static int mock_code_matches(uintptr_t addr, const char* pattern)
{
    (void)addr; (void)pattern;
    return 1;
}

static void noop_queue_update(uintptr_t q, float dt)
{
    (void)q; (void)dt;
}

static int mock_hook(HfMod* m, uintptr_t target, void* detour, void** orig)
{
    (void)m; (void)target; (void)detour;
    *orig = (void*)noop_queue_update;
    return 0;
}

static HfEventCallback g_on_loaded_cb = NULL;
static HfEventCallback g_on_session_end_cb = NULL;
static int mock_on(HfMod* m, HfEvent ev, HfEventCallback cb, void* user)
{
    (void)m; (void)user;
    if (ev == HF_EVENT_GAME_LOADED) g_on_loaded_cb = cb;
    if (ev == HF_EVENT_SESSION_END) g_on_session_end_cb = cb;
    return 0;
}

static HfTickCallback g_game_tick_cb = NULL;
static void* g_game_tick_user = NULL;
static int mock_on_game_thread(HfMod* m, HfTickCallback cb, void* user)
{
    (void)m;
    g_game_tick_cb = cb;
    g_game_tick_user = user;
    return 1;
}

static void mock_remove_entity(uintptr_t root, uint32_t entity)
{
    (void)root;
    ++g_mock_remove_calls;
    if(g_remove_emits_kill)cc_kill_note(entity);
    if(g_remove_side_effect)g_remove_side_effect();
    g_last_removed_entity = entity;
}

static void setup_corpse_in_queue(uint32_t unit_id, uint32_t entity_id, uint32_t kind, uint8_t auth_flags)
{
    memset(g_fake_registry, 0, sizeof g_fake_registry);
    memset(g_fake_buckets, 0, sizeof g_fake_buckets);
    memset(g_fake_pending_rows, 0, sizeof g_fake_pending_rows);
    memset(g_fake_queue, 0, sizeof g_fake_queue);

    /* Entity map at root + 0xF1AEB0: { entries, count=64, empty=0xFFFFFFFF, mult=1 } */
    uintptr_t entries = (uintptr_t)g_fake_buckets;
    uint32_t count = 64u, empty = 0xFFFFFFFFu, mult = 1u;
    memcpy(g_fake_registry + 0xF1AEB0u, &entries, 8);
    memcpy(g_fake_registry + 0xF1AEB8u, &count, 4);
    memcpy(g_fake_registry + 0xF1AEBCu, &empty, 4);
    memcpy(g_fake_registry + 0xF1AEC0u, &mult, 4);

    for (uint32_t i = 0; i < count; ++i) {
        memcpy(g_fake_buckets + i * 8u, &empty, 4);
    }
    uint32_t slot = (entity_id * mult) & (count - 1u);
    uint32_t desc_idx = 3u;
    memcpy(g_fake_buckets + slot * 8u, &entity_id, 4);
    memcpy(g_fake_buckets + slot * 8u + 4u, &desc_idx, 4);

    /* Descriptor at root + 0xF32F18 + 24*desc_idx:
     * +0: u64 resource, +8: u32 entity, +12: u32 unit, +20: u8 authority bit */
    uint8_t* desc = g_fake_registry + 0xF32F18u + 24u * desc_idx;
    uint64_t res = cc_targets[0].resource;
    memcpy(desc + 0, &res, 8);
    memcpy(desc + 8, &entity_id, 4);
    memcpy(desc + 12, &unit_id, 4);
    desc[20] = auth_flags;

    /* Pending removal list at root + 0xF3EF18 (count=0) and +0xF3EF20 (ptr) */
    uint32_t pcount = 0u;
    uintptr_t plist = (uintptr_t)g_fake_pending_rows;
    memcpy(g_fake_registry + 0xF3EF18u, &pcount, 4);
    memcpy(g_fake_registry + 0xF3EF20u, &plist, 8);

    /* Queue row 0 at queue + 0x18: { unit, entity, kind, remaining=30.0f } */
    uint32_t extra_count = 0u;
    memcpy(g_fake_queue + 0x818u, &extra_count, 4);
    float rem = 30.0f;
    memcpy(g_fake_queue + 0x18u + 0u, &unit_id, 4);
    memcpy(g_fake_queue + 0x18u + 4u, &entity_id, 4);
    memcpy(g_fake_queue + 0x18u + 8u, &kind, 4);
    memcpy(g_fake_queue + 0x18u + 12u, &rem, 4);
}

static int write_text_with_mtime(const char* path, const char* text, uint64_t mtime_100ns)
{
    FILE* f = fopen(path, "wb");
    if (!f) return 0;
    size_t n = strlen(text);
    size_t wr = fwrite(text, 1, n, f);
    fclose(f);
    if (wr != n) return 0;
    HANDLE h = CreateFileA(path, FILE_WRITE_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    FILETIME ft;
    ft.dwLowDateTime = (DWORD)(mtime_100ns & 0xFFFFFFFFULL);
    ft.dwHighDateTime = (DWORD)(mtime_100ns >> 32);
    BOOL ok = SetFileTime(h, NULL, NULL, &ft);
    CloseHandle(h);
    return ok != 0;
}

static void run_all_target_sweeps(int frames)
{
    for (int f = 0; f < frames; ++f) {
        next_pass = 0;
        cc_tick(self, 0.016f, NULL);
    }
}

#include "health_observer_test.inc"

#include "terminal_health_fixture.inc"
int main(int argc, char** argv)
{
    const char* root = (argc > 1) ? argv[1] : "D:\\ClaudeWork\\workstreams-v21\\code-mods\\faster-corpse-cleanup\\build\\fixture";
    char mods_dir[512], unpacked_pkg[512], unpacked_mod[512], host_json[512];
    snprintf(mods_dir, sizeof mods_dir, "%s\\mods", root);
    snprintf(unpacked_pkg, sizeof unpacked_pkg, "%s\\mods\\.unpacked\\pkg999", root);
    snprintf(unpacked_mod, sizeof unpacked_mod, "%s\\mods\\.unpacked\\pkg999\\faster-corpse-cleanup", root);
    snprintf(host_json, sizeof host_json, "%s\\mods\\clonedivers-host-options.json", root);

    CreateDirectoryA(root, NULL);
    CreateDirectoryA(mods_dir, NULL);
    {
        char up_base[512];
        snprintf(up_base, sizeof up_base, "%s\\mods\\.unpacked", root);
        CreateDirectoryA(up_base, NULL);
    }
    CreateDirectoryA(unpacked_pkg, NULL);
    CreateDirectoryA(unpacked_mod, NULL);
    DeleteFileA(host_json);

    snprintf(g_mock_folder, sizeof g_mock_folder, "%s", unpacked_mod);
    memcpy(g_health_record + CC_DECAY_OFFSET, &cc_targets[0].native, sizeof(CcDecay));
    cc_test_remove_entity_override = mock_remove_entity;

    HfApi api;
    memset(&api, 0, sizeof api);
    api.size = sizeof api;
    api.version = 16;
    api.log = mock_log;
    api.build_id = mock_build_id;
    api.mod_id = mock_mod_id;
    api.mod_folder = mock_mod_folder;
    api.mods = mock_mods;
    api.component_record = mock_component_record;
    api.read = h8_read;
    api.global = h8_global;
    api.write = mock_write;
    api.on = mock_on;
    api.on_game_thread = mock_on_game_thread;
    api.hook = mock_hook;
    api.code_matches = mock_code_matches;
    api.module_base = mock_module_base;
    api.game_state = mock_game_state;
    api.session = mock_session;

    const HfApi* api_ptr = &api;
    HfMod* fake_mod = (HfMod*)&api_ptr;

    /* 1. Reject SDK < 16 or missing api->session */
    api.version = 15;
    CHECK(hellforge_mod_init(&api, fake_mod) == 1, "refuse SDK < 16");
    api.version = 16;
    api.session = NULL;
    CHECK(hellforge_mod_init(&api, fake_mod) == 1, "refuse missing api->session");
    api.session = mock_session;

    /* 2. Init on HF_SESSION_JOINER with clonedivers-host-options.json enabled -> strict NO-OP! */
    const uint64_t t_base = 134100000000000000ULL;
    CHECK(write_text_with_mtime(
              host_json,
              "{\"format\":1,\"chaosIntensity\":\"standard\",\"heavySeaf\":\"standard\",\"fasterCorpseCleanup\":true}",
              t_base),
          "write initial host options JSON");

    g_mock_role = HF_SESSION_JOINER;
    g_mock_state = HF_STATE_MISSION;
    CHECK(hellforge_mod_init(&api, fake_mod) == 0, "init succeeds on SDK 16");
    CHECK(g_on_loaded_cb != NULL && g_on_session_end_cb != NULL, "GAME_LOADED & SESSION_END registered");
    g_on_loaded_cb(fake_mod, HF_EVENT_GAME_LOADED, NULL);
    CHECK(original_queue_update != NULL, "factory lifecycle hook installed");

    InterlockedExchange(&cc_kill_active,1);g_remove_emits_kill=1;
    setup_corpse_in_queue(0x101u, 0x202u, 2u, 1u);
    run_all_target_sweeps(160);
    for (int i = 0; i < 40; ++i) {
        cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
    }
    CHECK(g_mock_write_calls == 0, "HF_SESSION_JOINER performs ZERO HealthComponentData decay writes");
    CHECK(g_mock_remove_calls == 0, "HF_SESSION_JOINER performs ZERO native_remove_entity calls");

    /* 3. Unknown / uninitialized session role (0xFFFFFFFFu / 3u) also strictly NO-OP */
    g_mock_role = 0xFFFFFFFFu;
    run_all_target_sweeps(160);
    for (int i = 0; i < 40; ++i) {
        cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
    }
    CHECK(g_mock_write_calls == 0, "unknown session role performs ZERO decay writes");
    CHECK(g_mock_remove_calls == 0, "unknown session role performs ZERO native_remove_entity calls");

    /* 4. Promote to HF_SESSION_HOST -> applies HealthComponentData write AND phase-2 entity removal! */
    g_mock_role = HF_SESSION_HOST;
    run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    CcDecay current_decay;
    memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
    CHECK(g_mock_write_calls == 1, "HF_SESSION_HOST writes HealthComponentData decay timer");
    CHECK(current_decay.minimum == 5.0f && current_decay.maximum == 5.0f, "decay clamped to 5.0s");
    CHECK(edits[0].held == 1, "edit[0] marked held on host");

    setup_corpse_in_queue(0x101u, 0x202u, 1u, 1u);
    for (int i = 0; i < 120; ++i) cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
    CHECK(g_mock_remove_calls == 0, "aged phase-1 entity is never removed even with host authority and cleanup enabled");
    setup_corpse_in_queue(0x101u, 0x202u, 2u, 1u);
    for (int i = 0; i < 30; ++i) {
        cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
    }
    CHECK(g_mock_remove_calls >= 1 && g_last_removed_entity == 0x202u,
          "HF_SESSION_HOST invokes native_remove_entity on aged phase-2 corpse");

    CHECK(strstr(g_first_removal_log,"kill_event_seen_before_request=0")!=NULL && cc_kill_snapshot(0x202u).matched,
          "native removal emits kill but saved PRE-call evidence remains false");
    g_remove_emits_kill=0;
    /* 5. Demote HOST -> JOINER -> immediately restores native decay timer and stops removals! */
    unsigned prev_removes = g_mock_remove_calls;
    g_mock_role = HF_SESSION_JOINER;
    cc_tick(self, 0.016f, NULL);
    memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
    CHECK(memcmp(&current_decay, &cc_targets[0].native, sizeof current_decay) == 0,
          "HOST->JOINER demotion immediately restores native HealthComponentData decay");
    CHECK(edits[0].held == 0, "edit[0] no longer held after demotion");
    for (int i = 0; i < 30; ++i) {
        cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
    }
    CHECK(g_mock_remove_calls == prev_removes, "no further removals after demotion to JOINER");

    /* 6. HF_SESSION_SOLO + clonedivers-host-options.json live toggle & mtime precedence */
    g_mock_role = HF_SESSION_SOLO;
    run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    CHECK(edits[0].held == 1, "HF_SESSION_SOLO applies decay timer");

    /* Launcher writes fasterCorpseCleanup=false with newer mtime */
    CHECK(write_text_with_mtime(
              host_json,
              "{\"format\":1,\"chaosIntensity\":\"standard\",\"heavySeaf\":\"standard\",\"fasterCorpseCleanup\":false}",
              t_base + 10000000ULL),
          "write fasterCorpseCleanup=false");
    g_next_host_opts_poll = 0;
    run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    CHECK(config.enabled == 0, "fasterCorpseCleanup=false disables config.enabled");
    memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
    CHECK(memcmp(&current_decay, &cc_targets[0].native, sizeof current_decay) == 0,
          "fasterCorpseCleanup=false restores native decay");

    /* Player re-enables in-game via Mod Options Menu at t_base + 20s */
    cc_test_now_filetime_override = t_base + 200000000ULL;
    cc_menu_changed(enabled_id, 1.0, NULL);
    CHECK(config.enabled == 1, "in-game Mod Options Menu toggle enables cleanup");

    /* Stale/older host options write (t_base + 15s < t_base + 20s) does NOT clobber newer session edit */
    CHECK(write_text_with_mtime(
              host_json,
              "{\"format\":1,\"chaosIntensity\":\"standard\",\"heavySeaf\":\"standard\",\"fasterCorpseCleanup\":false}",
              t_base + 150000000ULL),
          "write older host options mtime");
    g_next_host_opts_poll = 0;
    cc_tick(self, 0.016f, NULL);
    CHECK(config.enabled == 1, "newer in-game Mod Options edit wins over older host options file");

    /* Newer Launcher Apply (t_base + 30s > t_base + 20s) overrides session edit */
    CHECK(write_text_with_mtime(
              host_json,
              "{\"format\":1,\"chaosIntensity\":\"standard\",\"heavySeaf\":\"standard\",\"fasterCorpseCleanup\":false}",
              t_base + 300000000ULL),
          "write newer Launcher Apply host options mtime");
    g_next_host_opts_poll = 0;
    cc_tick(self, 0.016f, NULL);
    CHECK(config.enabled == 0, "newer Launcher Apply mtime overrides earlier session edit");

    /* 7. Natural >=15s (22.0s) theater persistence under healthy headroom + >128 wreck-row cliff fix under critical exhaustion */
    CHECK(write_text_with_mtime(
              host_json,
              "{\"format\":1,\"chaosIntensity\":\"total-war\",\"heavySeaf\":\"constant\",\"theaterPreset\":\"level12-ultrakill\",\"fasterCorpseCleanup\":true}",
              t_base + 400000000ULL),
          "write level12-ultrakill host options");
    g_next_host_opts_poll = 0;
    run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    CHECK(config.enabled == 1 && g_corpse_turbo_reaper == 1, "level12-ultrakill enables theater reaper");
    memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
    CHECK(current_decay.minimum >= 15.0f && fabsf(current_decay.minimum - CC_THEATER_NATURAL_DECAY_S) < 1e-4f &&
          fabsf(current_decay.maximum - CC_THEATER_NATURAL_DECAY_S) < 1e-4f,
          "theater preset sets natural 22.0s (>=15s) HealthComponentData corpse persistence");

    /* Populate 300 wrecks (> old 128 cliff!) under healthy headroom (em_free > 1400, wrecks < 320): must NOT frame-0 pop out! */
    setup_corpse_in_queue(0x101u, 0x202u, 2u, 1u);
    memset(g_fake_queue + 0x18u, 0, 32u * 64u);
    uint32_t big_count = 300u;
    memcpy(g_fake_queue + 0x818u, &big_count, 4);
    for (uint32_t k = 0; k < 4u; ++k) {
        uint32_t uid = 0x500u + k;
        uint32_t eid = 0x900u + k;
        uint32_t kind = 2u;
        float rem = 45.0f;
        uint32_t didx = 10u + k;
        uint8_t* desc = g_fake_registry + 0xF32F18u + 24u * didx;
        uint64_t res = cc_targets[0].resource;
        memcpy(desc + 0, &res, 8);
        memcpy(desc + 8, &eid, 4);
        memcpy(desc + 12, &uid, 4);
        desc[20] = 1u;
        uint8_t* row = g_fake_queue + 0x820u + (size_t)(250u + k) * 64u;
        memcpy(row + 0, &uid, 4);
        memcpy(row + 4, &eid, 4);
        memcpy(row + 8, &kind, 4);
        memcpy(row + 12, &rem, 4);
    }
    unsigned before_turbo_removes = g_mock_remove_calls;
    cc_factory_update((uintptr_t)g_fake_queue, 0.016f);
    CHECK(s_active_reaper_tier == 0u && s_effective_delay_s == 2.5f && g_mock_remove_calls == before_turbo_removes,
          "healthy headroom (em_free > 1400, wrecks=300 < 320) preserves corpses (zero frame-0 pop-out!)");

    /* Fill EM so em_free < 350 (critical exhaustion: 1800 occupied of 2048 -> em_free = 244 < 350) -> reaps indices 250..253 at 0.0s! */
    for (uint32_t ei = 20u; ei < 1820u; ++ei) {
        uint8_t* d = g_fake_registry + 0xF32F18u + 24u * ei;
        uint64_t res = cc_targets[0].resource;
        uint32_t eid = 0x40000u + ei;
        memcpy(d + 0, &res, 8);
        memcpy(d + 8, &eid, 4);
    }
    cc_factory_update((uintptr_t)g_fake_queue, 0.016f);
    CHECK(s_active_reaper_tier == 3u && fabsf(s_effective_delay_s) < 1e-4f &&
          g_mock_remove_calls == before_turbo_removes + 4u,
          "count=300 (>128) + critical exhaustion (em_free < 350) reaps four terminal corpses within shared256op health budget");

    /* 7b. Default clone-wars preset gates on live mission difficulty >= 12 (D1..11 stay at 5.0s; D12 persists >=15s under healthy headroom!) */
    uint8_t* mock_ctx = (uint8_t*)calloc(1, 0xAF000u);
    uint8_t* mock_lg = (uint8_t*)calloc(1, 0x200u);
    void* p_lg = mock_lg;
    g_fake_context_ptr = (uintptr_t)mock_ctx;
    g_fake_lg_ptr = (uintptr_t)mock_lg;
    memcpy(mock_ctx + CD_LG_CONTEXT_OFF, &p_lg, 8);
    mock_lg[CD_LG_DIFFICULTY_OFF] = 10u; /* Super Helldive (10 < 12) */
    CHECK(write_text_with_mtime(
              host_json,
              "{\"format\":1,\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"theaterPreset\":\"clone-wars\",\"corpseTurboReaper\":false,\"fasterCorpseCleanup\":true}",
              t_base + 500000000ULL),
          "write clone-wars default host options");
    g_next_host_opts_poll = 0;
    run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
    CHECK(cc_turbo_reaper_active() == 0 && fabsf(current_decay.minimum - 5.0f) < 1e-4f,
          "clone-wars preset keeps normal 5.0s decay on Difficulty 10");

    mock_lg[CD_LG_DIFFICULTY_OFF] = 12u; /* Difficulty 12: Clone Wars! */
    run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
    CHECK(cc_turbo_reaper_active() == 0 && current_decay.minimum >= 15.0f &&
          fabsf(current_decay.minimum - CC_THEATER_NATURAL_DECAY_S) < 1e-4f,
          "clone-wars preset sets natural 22.0s (>=15s) corpse persistence on Difficulty 12");

    /* Verify Clone Wars D12 corpse survives past 15.0s under healthy headroom and reaps cleanly after 22.0s */
    {
        setup_corpse_in_queue(0x611u, 0x612u, 2u, 1u);
        unsigned before_cw = g_mock_remove_calls;
        for (int step = 0; step < 60; ++step) { /* 60 * 0.25s = 15.0s */
            cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
        }
        CHECK(s_active_reaper_tier == 0u && s_effective_delay_s >= 20.0f && g_mock_remove_calls == before_cw,
              "Clone Wars D12 corpse persists intact past 15.0s under healthy headroom");
        for (int step = 0; step < 32; ++step) { /* +8.0s -> 23.0s >= 22.0s */
            cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
        }
        CHECK(g_mock_remove_calls >= before_cw + 1u && g_last_removed_entity == 0x612u,
              "Clone Wars D12 corpse reaps cleanly after 22.0s natural persistence window");
    }

    /* .9: explicit zero, unset sentinel, turbo budget, and all owned aliases. */
    g_corpse_explicit_delay=0;g_corpse_turbo_reaper=1;
    CHECK(cc_effective_decay_seconds()==0.f&&cc_effective_reaper_base_seconds()==0.f,
          "explicit zero is earliest cleanup, never natural 22 seconds");
    setup_corpse_in_queue(0x611u,0x612u,2u,1u);
    factory_credit=8.f;cc_factory_update((uintptr_t)g_fake_queue,0.f);
    CHECK(cc_turbo_reaper_active()&&s_effective_delay_s==0.f&&removal_budget+s_removals_this_frame==8u,
          "turbo zero uses eight-request budget and zero phase2 delay");
    g_corpse_explicit_delay=-1;factory_credit=8.f;
    cc_factory_update((uintptr_t)g_fake_queue,0.f);
    CHECK(s_effective_delay_s==2.5f&&removal_budget+s_removals_this_frame==8u,
          "turbo tightens unset delay to 2.5 and increases budget");
    CHECK(CC_COUNT(cc_owned_aliases)==36u,"all 36 Chaos v34 aliases included");
    for(unsigned i=0;i<CC_COUNT(cc_owned_aliases);++i)
        CHECK(cc_factory_resource(cc_owned_aliases[i]),"owned Chaos corpse resource accepted");
    CHECK(!cc_factory_resource(UINT64_C(0x123456789abcdef0)),"unrecognized resources rejected");
    g_corpse_turbo_reaper=0;

    /* Verify smooth 4,096-slot EntityManager pressure step-down curve in Clone Wars D12 (Tier 0 -> 1 -> 2 -> 3 -> Critical) + per-tick throttle */
    {
        const size_t cw_arena_sz = 0x2000000u;
        uint8_t* cw_arena = (uint8_t*)calloc(1, cw_arena_sz);
        CHECK(cw_arena != NULL, "allocate 4,096-slot EM arena for Clone Wars tier curve test");
        g_mock_reloc_em_offset = 0x1200000;
        g_mock_reloc_em_cap = 4096u;
        g_mock_reloc_em_enabled = 1;
        g_fake_registry_override = (uintptr_t)cw_arena;
        g_fake_registry_override_size = cw_arena_sz;

        struct TierCase {
            uint32_t live_em;
            uint32_t wrecks;
            unsigned exp_tier;
            float exp_delay;
            unsigned exp_max_budget;
        };
        const struct TierCase cases[] = {
            { 1500u, 200u, 0u, CC_THEATER_NATURAL_DECAY_S, 4u  }, /* Healthy: live < 2200, em_free = 2596 > 1400, wrecks < 320 */
            { 2300u, 100u, 1u, 8.0f,                       4u  }, /* Tier 1 by live_entities >= 2200 */
            { 1200u, 350u, 1u, 8.0f,                       4u  }, /* Tier 1 by tracked_corpses >= 320 */
            { 2800u, 100u, 2u, 2.5f,                       4u  }, /* Tier 2 by live_entities >= 2700 (em_free = 1296) */
            { 1200u, 650u, 2u, 2.5f,                       4u  }, /* Tier 2 by tracked_corpses >= 600 */
            { 3450u, 100u, 3u, 0.35f,                      10u }, /* Tier 3 emergency (em_free = 646 <= 700): 0.35s, NEVER 0.00s! */
            { 1200u, 950u, 3u, 0.35f,                      10u }, /* Tier 3 emergency by tracked_corpses >= 900: 0.35s, NEVER 0.00s! */
            { 3800u, 100u, 3u, 0.0f,                       12u }, /* Critical exhaustion (em_free = 296 < 350): 0.0s, capped at 12/tick! */
        };
        for (unsigned ci = 0; ci < sizeof(cases) / sizeof(cases[0]); ++ci) {
            setup_corpse_in_queue(0x650u + ci, 0x750u + ci, 2u, 1u);
            memcpy(g_fake_queue + 0x818u, &cases[ci].wrecks, 4u);
            memcpy(cw_arena, g_fake_registry, sizeof g_fake_registry);
            memset(cw_arena + (size_t)g_mock_reloc_em_offset, 0, 4096u * 24u);
            for (uint32_t ei = 0; ei < cases[ci].live_em; ++ei) {
                uint8_t* d = cw_arena + (size_t)g_mock_reloc_em_offset + (size_t)ei * 24u;
                uint64_t res = cc_targets[0].resource;
                uint32_t eid = 0x30000u + ei;
                memcpy(d + 0u, &res, 8u);
                memcpy(d + 8u, &eid, 4u);
            }
            factory_credit = (float)cases[ci].exp_max_budget;
            cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
            CHECK(s_active_reaper_tier == cases[ci].exp_tier &&
                  fabsf(s_effective_delay_s - cases[ci].exp_delay) < 1e-4f &&
                  removal_budget == cases[ci].exp_max_budget,
                  "Clone Wars 4,096-EM pressure curve matches expected tier, delay, and throttled per-tick budget");
        }

        /* Verify per-tick removal throttle: 16 aged corpses ready in Tier 1 removes <= 4 in one tick (never 16/tick spikes!) */
        setup_corpse_in_queue(0x680u, 0x780u, 2u, 1u);
        memset(g_fake_queue + 0x18u, 0, 32u * 64u);
        uint32_t tw = 350u;
        memcpy(g_fake_queue + 0x818u, &tw, 4u);
        memcpy(cw_arena, g_fake_registry, sizeof g_fake_registry);
        memset(cw_arena + (size_t)g_mock_reloc_em_offset, 0, 4096u * 24u);
        for (uint32_t k = 0; k < 16u; ++k) {
            uint32_t uid = 0xA00u + k;
            uint32_t eid = 0xB00u + k;
            uint32_t kind = 2u;
            float rem = 40.0f;
            uint8_t* d = cw_arena + (size_t)g_mock_reloc_em_offset + (size_t)(20u + k) * 24u;
            uint64_t res = cc_targets[0].resource;
            memcpy(d + 0u, &res, 8u);
            memcpy(d + 8u, &eid, 4u);
            memcpy(d + 12u, &uid, 4u);
            d[20] = 1u;
            uint8_t* row = g_fake_queue + 0x820u + (size_t)k * 64u;
            memcpy(row + 0u, &uid, 4u);
            memcpy(row + 4u, &eid, 4u);
            memcpy(row + 8u, &kind, 4u);
            memcpy(row + 12u, &rem, 4u);
        }
        for (int step = 0; step < 32; ++step) { /* Age 8.0s */
            factory_credit = 0.0f;
            cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
        }
        unsigned before_throttle = g_mock_remove_calls;
        factory_credit = 100.0f;
        cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
        unsigned removed_one_tick = g_mock_remove_calls - before_throttle;
        CHECK(removed_one_tick == 4u && removed_one_tick <= 4u, "Tier1 without turbo preserves hard4 cap within shared256op budget");

        g_mock_reloc_em_enabled = 0;
        g_fake_registry_override = 0u;
        g_fake_registry_override_size = 0u;
        free(cw_arena);
    }

    /* 7c. Positive corpseDelaySeconds override under clone-wars keeps normal 5.0s on D10 and applies 2.0s on D12 (both decay & reaper)! */
    CHECK(write_text_with_mtime(
              host_json,
              "{\"format\":1,\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"theaterPreset\":\"clone-wars\",\"corpseDelaySeconds\":2,\"corpseTurboReaper\":true,\"fasterCorpseCleanup\":true}",
              t_base + 600000000ULL),
          "write clone-wars positive corpseDelaySeconds=2 override");
    mock_lg[CD_LG_DIFFICULTY_OFF] = 10u;
    g_next_host_opts_poll = 0;
    run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
    CHECK(fabsf(current_decay.minimum - 5.0f) < 1e-4f && fabsf(current_decay.maximum - 5.0f) < 1e-4f,
          "clone-wars positive corpseDelaySeconds=2 preserves normal 5.0s decay on Difficulty 10");

    mock_lg[CD_LG_DIFFICULTY_OFF] = 12u;
    run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
    CHECK(fabsf(current_decay.minimum - 2.0f) < 1e-4f && fabsf(current_decay.maximum - 2.0f) < 1e-4f,
          "clone-wars positive corpseDelaySeconds=2 applies 2.0s decay on Difficulty 12");
    setup_corpse_in_queue(0x701u, 0x802u, 2u, 1u);
    cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
    CHECK(fabsf(s_effective_delay_s - 2.0f) < 1e-4f,
          "clone-wars positive corpseDelaySeconds=2 sets phase-2 turbo reaper delay to 2.0s on Difficulty 12");

    /* Also verify corpseTurboReaper=false with positive corpseDelaySeconds=2 on D12 uses 2.0s! */
    CHECK(write_text_with_mtime(
              host_json,
              "{\"format\":1,\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"theaterPreset\":\"clone-wars\",\"corpseDelaySeconds\":2,\"corpseTurboReaper\":false,\"fasterCorpseCleanup\":true}",
              t_base + 700000000ULL),
          "write clone-wars corpseDelaySeconds=2 with corpseTurboReaper=false");
    g_next_host_opts_poll = 0;
    run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
    CHECK(cc_turbo_reaper_active() == 0 && fabsf(current_decay.minimum - 2.0f) < 1e-4f,
          "clone-wars corpseDelaySeconds=2 with corpseTurboReaper=false still applies 2.0s decay on Difficulty 12");
    cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
    CHECK(s_active_reaper_tier == 0u && fabsf(s_effective_delay_s - 2.0f) < 1e-4f,
          "clone-wars corpseDelaySeconds=2 with corpseTurboReaper=false sets Tier-0 reaper delay to 2.0s on Difficulty 12");

    /* Verify corpseTurboReaper=false + corpseDelaySeconds=2 preserves 2.0s delay across ALL non-critical pressure tiers
     * (Tier 1: wrecks>=320, Tier 2: wrecks>=600, Tier 3: wrecks>=900) while retaining each tier's throttled budget! */
    {
        uint32_t tier_wrecks[3] = { 320u, 600u, 900u };
        unsigned exp_tiers[3]   = { 1u,   2u,   3u   };
        unsigned exp_budgets[3] = { 4u,   4u,   10u  };
        for (int ti = 0; ti < 3; ++ti) {
            setup_corpse_in_queue(0x710u + (uint32_t)ti, 0x810u + (uint32_t)ti, 2u, 1u);
            memcpy(g_fake_queue + 0x818u, &tier_wrecks[ti], 4u);
            factory_credit = (float)exp_budgets[ti];
            cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
            CHECK(s_active_reaper_tier == exp_tiers[ti] &&
                  fabsf(s_effective_delay_s - 2.0f) < 1e-4f &&
                  removal_budget == exp_budgets[ti],
                  "corpseTurboReaper=false + corpseDelaySeconds=2 preserves 2.0s delay and wreck-threshold tier budget");
        }
        /* Also test EM-free-based pressure tiers on 2,048-slot EM: 700 (free=1348<=1400), 1050 (free=998<=1050), 1400 (free=648<=700) */
        uint32_t zero_wrecks = 8u;
        uint32_t tier_entities[3] = { 700u, 1050u, 1400u };
        for (int ti = 0; ti < 3; ++ti) {
            setup_corpse_in_queue(0x720u + (uint32_t)ti, 0x820u + (uint32_t)ti, 2u, 1u);
            memcpy(g_fake_queue + 0x818u, &zero_wrecks, 4u);
            for (uint32_t ei = 0; ei < tier_entities[ti]; ++ei) {
                uint8_t* d = g_fake_registry + 0xF32F18u + 24u * ei;
                uint64_t res = cc_targets[0].resource;
                uint32_t eid = 0x10000u + ei;
                memcpy(d + 0, &res, 8u);
                memcpy(d + 8, &eid, 4u);
            }
            factory_credit = (float)exp_budgets[ti];
            cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
            CHECK(s_active_reaper_tier == exp_tiers[ti] &&
                  s_live_entity_count >= tier_entities[ti] &&
                  fabsf(s_effective_delay_s - 2.0f) < 1e-4f &&
                  removal_budget == exp_budgets[ti],
                  "corpseTurboReaper=false + corpseDelaySeconds=2 preserves 2.0s delay and EM-headroom tier budget");
        }

        /* 60-minute endurance simulation (14,400 updates @ 0.25s = 3,600s) with continuous unit ID churn -> 0 leaked factory_lives! */
        setup_corpse_in_queue(0x9000u, 0xA000u, 2u, 1u);
        for (uint32_t step = 0; step < 14400u; ++step) {
            uint32_t uid = 0x20000u + step;
            uint32_t eid = 0x50000u + step;
            uint32_t kind = 2u;
            float rem = 15.0f;
            memcpy(g_fake_queue + 0x18u + 0u, &uid, 4u);
            memcpy(g_fake_queue + 0x18u + 4u, &eid, 4u);
            memcpy(g_fake_queue + 0x18u + 8u, &kind, 4u);
            memcpy(g_fake_queue + 0x18u + 12u, &rem, 4u);
            cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
        }
        unsigned used_lives = 0u;
        for (unsigned li = 0; li < CC_MAX_LIVES; ++li) {
            if (factory_lives[li].used) ++used_lives;
        }
        CHECK(used_lives <= 2u, "60-minute continuous corpse churn evicts stale factory_lives with zero linear growth");
    }

    /* 7b. HellForge 0.5.0-beta relocated 4,096-record EntityManager: phase-2 corpse at slot 3,100 (> 2,048) */
    {
        const size_t arena_size = 0x2000000u;
        uint8_t* combo = (uint8_t*)calloc(1, arena_size);
        CHECK(combo != NULL, "allocate contiguous EM + relocated records arena");
        const uint32_t kSlot = 3100u;
        const uint32_t kUnit = 0x910u;
        const uint32_t kEntity = 0x920u;
        setup_corpse_in_queue(kUnit, kEntity, 2u, 1u);
        uint32_t bslot = (kEntity * 1u) & 63u;
        memcpy(g_fake_buckets + bslot * 8u, &kEntity, 4u);
        memcpy(g_fake_buckets + bslot * 8u + 4u, &kSlot, 4u);
        uint32_t eight_wrecks = 8u;
        memcpy(g_fake_queue + 0x818u, &eight_wrecks, 4u);

        memcpy(combo, g_fake_registry, sizeof g_fake_registry);
        g_mock_reloc_em_offset = 0x1200000; /* +18 MB, exact multiple of 24 & 8 */
        uint8_t* d = combo + (size_t)g_mock_reloc_em_offset + (size_t)kSlot * 24u;
        uint64_t res = cc_targets[0].resource;
        memcpy(d + 0u, &res, 8u);
        memcpy(d + 8u, &kEntity, 4u);
        memcpy(d + 12u, &kUnit, 4u);
        d[20] = 1u;

        g_fake_registry_override = (uintptr_t)combo;
        g_fake_registry_override_size = arena_size;
        g_mock_reloc_em_enabled = 1;

        unsigned prev_removed = g_mock_remove_calls;
        for (int step = 0; step < 30; ++step) {
            factory_credit = 4.0f;
            cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
        }
        CHECK(s_em_desc_cap == 4096u && g_mock_remove_calls > prev_removed && g_last_removed_entity == kEntity,
              "HellForge 0.5 relocated 4,096-slot EM reaps phase-2 corpse at descriptor slot 3,100");
        CHECK(((pending_bits[kSlot / 8u] >> (kSlot % 8u)) & 1u) == 1u,
              "pending_bits records descriptor slot 3,100 without OOB");

        g_mock_reloc_em_enabled = 0;
        g_fake_registry_override = 0u;
        g_fake_registry_override_size = 0u;
        free(combo);
    }

    /* 7d. Snapshot-failure recovery, rising-edge-only critical credit floor, and Ship state template restoration */
    {
        /* Unset delay and turbo off preserve natural Clone Wars D12 decay. */
        CHECK(write_text_with_mtime(
                  host_json,
                  "{\"format\":1,\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"theaterPreset\":\"clone-wars\",\"corpseTurboReaper\":false,\"fasterCorpseCleanup\":true}",
                  t_base + 800000000ULL),
              "write clone-wars natural 22s options for snapshot/credit/ship tests");
        mock_lg[CD_LG_DIFFICULTY_OFF] = 12u;
        g_next_host_opts_poll = 0;
        run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
        CHECK(edits[0].held == 1, "HealthComponentData decay held during HF_STATE_MISSION");

        /* Enter critical exhaustion (1800 live of 2048 -> em_free = 248 < 350) with factory_credit = 0 and dt = 0.005s:
         * rising edge seeds 4.0f ONCE; spending credit to 0 then calling dt = 0.0f must NOT refill 4.0f again! */
        setup_corpse_in_queue(0x950u, 0xA50u, 2u, 1u);
        for (uint32_t ei = 20u; ei < 1820u; ++ei) {
            uint8_t* d = g_fake_registry + 0xF32F18u + 24u * ei;
            uint64_t res = cc_targets[0].resource;
            uint32_t eid = 0x45000u + ei;
            memcpy(d + 0u, &res, 8u);
            memcpy(d + 8u, &eid, 4u);
        }
        s_was_critical_exhaustion = 0;
        factory_credit = 0.0f;
        cc_factory_update((uintptr_t)g_fake_queue, 0.005f);
        CHECK(s_was_critical_exhaustion == 1 && fabsf(s_effective_delay_s) < 1e-4f,
              "critical exhaustion enters 0.0s emergency mode on valid snapshot");
        factory_credit = 0.0f;
        cc_factory_update((uintptr_t)g_fake_queue, 0.0f);
        CHECK(fabsf(factory_credit) < 1e-4f && removal_budget == 0u,
              "subsequent dt=0 update in critical exhaustion mints ZERO burst credit (no per-frame floor!)");

        /* Simulate bulk EM snapshot failure: stale critical metrics must clear immediately (no stale 0.00s decay!) */
        g_mock_fail_em_bulk_snapshot = 1;
        cc_factory_update((uintptr_t)g_fake_queue, 0.016f);
        CHECK(s_em_bulk_valid == 0 && s_have_em_metrics == 0 && s_was_critical_exhaustion == 0 &&
              s_effective_delay_s >= 15.0f,
              "failed EM bulk snapshot clears stale critical metrics and restores natural >=15s persistence");
        g_mock_fail_em_bulk_snapshot = 0;

        /* Transition HF_STATE_MISSION -> HF_STATE_SHIP restores HealthComponentData immediately and writes nothing on ship */
        g_mock_state = HF_STATE_SHIP;
        cc_tick(self, 0.016f, NULL);
        memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
        CHECK(edits[0].held == 0 && memcmp(&current_decay, &cc_targets[0].native, sizeof current_decay) == 0,
              "HF_STATE_MISSION -> HF_STATE_SHIP immediately restores native HealthComponentData decay timers");
        unsigned writes_on_ship_before = g_mock_write_calls;
        run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
        CHECK(g_mock_write_calls == writes_on_ship_before && edits[0].held == 0,
              "HF_STATE_SHIP performs ZERO HealthComponentData template writes");
        g_mock_state = HF_STATE_MISSION;
        run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
        CHECK(edits[0].held == 1, "returning to HF_STATE_MISSION re-applies mission HealthComponentData decay");
    }

    /* 8. HF_EVENT_SESSION_END disarms cleanly */
    g_on_session_end_cb(fake_mod, HF_EVENT_SESSION_END, NULL);
    CHECK(cc_stopped() == 1, "SESSION_END stops tick & hook observation");

    CHECK(g_removal_logs == (g_mock_remove_calls<120u?g_mock_remove_calls:120u), "exactly one bounded record per actual removal, guards produce no records");
    for(unsigned i=0;i<125u;++i)cc_record_removal(77u,88u,99u,2u,5.0f,3u,1u,cc_kill_snapshot(77u),cc_health_unknown("fixture_unobserved"),0);
    CHECK(g_removal_logs==120u && cc_removal_diagnostic_count==120u, "process-lifetime diagnostic saturates at120 across churn/reset");
    CHECK(strstr(g_last_removal_log,"native_phase=2") && strstr(g_last_removal_log,"resource=") && strstr(g_last_removal_log,"entity=") && strstr(g_last_removal_log,"result=unknown health=unknown"), "diagnostic identity/native phase and unknown result/health preserved");
    unsigned removals_before_observer_tests=g_mock_remove_calls;
    memset(cc_kill_ids,0,sizeof cc_kill_ids);cc_kill_count=cc_kill_saturated=cc_kill_dropped=cc_kill_lock=0;cc_kill_active=1;
    HfKillEvent observed={0};observed.victim=123u;cc_kill_event(self,&observed.info,NULL);
    CHECK(cc_kill_snapshot(123u).matched,"documented HfKillEvent victim callback records full EID");
    memset(cc_kill_ids,0,sizeof cc_kill_ids);cc_kill_count=0;
    CHECK(!cc_kill_snapshot(0).matched && strcmp(cc_kill_status(cc_kill_snapshot(0)),"invalid_entity_unknown")==0,"zero EID cannot match empty slot");
    CHECK(!cc_kill_snapshot(UINT32_MAX).matched && strcmp(cc_kill_status(cc_kill_snapshot(UINT32_MAX)),"invalid_entity_unknown")==0,"invalid sentinel EID remains unknown");
    cc_kill_note(1u);cc_kill_note(8193u);cc_kill_note(1u);
    CHECK(cc_kill_count==2 && cc_kill_snapshot(1u).matched && cc_kill_snapshot(8193u).matched,"exact collision-resolved duplicate-deduplicated full EIDs");
    CHECK(!cc_kill_snapshot(1u+(1u<<22)).matched,"same entity slot different full generation never matches");
    CHECK(strcmp(cc_kill_status(cc_kill_snapshot(999u)),"no_observed_event_not_alive_proof")==0,"missing event remains no-observation, not alive");
    cc_kill_lock=1;cc_kill_note(77u);CHECK(cc_kill_dropped==1 && cc_kill_snapshot(77u).busy,"contention bounded nonblocking and reported unknown");cc_kill_lock=0;
    CHECK(strcmp(cc_kill_status(cc_kill_snapshot(77u)),"dropped_unknown")==0,"dropped callback never reported complete absence");
    memset(cc_kill_ids,0,sizeof cc_kill_ids);cc_kill_count=cc_kill_saturated=cc_kill_dropped=0;
    for(uint32_t i=1;i<=CC_KILL_LIMIT;++i)cc_kill_note(i);
    cc_kill_note(9000u);
    CHECK(cc_kill_count==CC_KILL_LIMIT && cc_kill_snapshot(9000u).saturated && !cc_kill_snapshot(9000u).matched,"bounded set saturation retains unknown no-event status");
    CHECK(cc_kill_snapshot(1u).matched,"saturation preserves exact previously seen kill evidence");
    cc_kill_active=0;CHECK(strcmp(cc_kill_status(cc_kill_snapshot(1u)),"inactive")==0,"inactive observation distinct from noevent");
    HfApi optional_api={0};optional_api.size=offsetof(HfApi,subscribe);optional_api.log=mock_log;cc_kill_observer_start(&optional_api,self);
    CHECK(!cc_kill_active,"optional unavailable subscription stays inactive without init failure");
    CHECK(g_mock_remove_calls==removals_before_observer_tests,"observer matching/collision/saturation/failure performs zero removal/native calls");
    TestHealthObserver7(&api);
    free(mock_ctx);
    free(mock_lg);

    DeleteFileA(host_json);
    printf("corpse_cleanup_test: %u checks, %u failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}

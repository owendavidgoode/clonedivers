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
static unsigned journal_lines,journal_rows,journal_truncated,journal_closes,journal_reads;
static unsigned g_mock_remove_calls = 0;
static unsigned g_terminal_forwards, g_terminal_hooks, g_terminal_observer_logs;
static int g_reject_terminal_event, g_end_on_register, g_replay_loaded;
static int g_remove_emits_kill;
static void (*g_remove_side_effect)(void);
static char g_first_removal_log[4096];
static unsigned g_removal_logs=0;
static char g_last_removal_log[4096];
static char g_last_host_opts_log[1024];
static uint32_t g_last_removed_entity = 0;

/* Optional mock PlayerManager + TransformManager arena for Pass 2 spatial tests */
static int g_mock_spatial_enabled = 0;
static uint8_t g_fake_player_mgr[0x500];
static uint32_t g_life=3,g_active_mode=1,g_player_count=1,g_net=123;
static int g_player_read_error;
static HfListener g_events[HF_ON_KILL+1];
static int mock_subscribe(HfMod* mod,uint32_t kind,HfListener listener,void* user,int32_t priority)
{
    (void)mod;(void)user;(void)priority;
    if(kind>HF_ON_KILL)return 0;
    g_events[kind]=listener;
    return 1;
}
static uint8_t g_fake_transform_mgr[0x100];
static uint32_t g_fake_tm_buckets[512][2];
static uint8_t g_fake_tm_records[256 * 0x308];

/* Mock HealthComponentData record for cc_targets[0] */
static uint8_t g_health_record[CC_STRIDE];

/* Mock game.dll / entity-registry / death-queue arena */
static uintptr_t g_fake_game_base = 0x0000018000000000ULL;
static uintptr_t g_fake_context_ptr = 0;
static uintptr_t g_fake_lg_ptr = 0;
static uint8_t g_fake_registry[0xF40000];
static uint8_t g_fake_buckets[64 * 8];
static uint32_t g_fake_pending_rows[64];
static int g_pending_unreadable;
static unsigned g_pending_reads;
static uint8_t g_fake_queue[0x22000];

static void mock_log(HfMod* m, const char* fmt, ...)
{
    if(strstr(fmt,"CC_KILL_OBSERVER:"))++g_terminal_observer_logs;
    (void)m;
    if(strstr(fmt,"CC_LEDGER:") || strstr(fmt,"CC_LEDGER_TOTAL:")){
        char text[512];
        va_list a;va_start(a,fmt);int len=vsnprintf(text,sizeof text,fmt,a);va_end(a);
        if(len<0 || (size_t)len>=sizeof text)++journal_truncated;
        if(strstr(text,"CC_LEDGER:")){
            ++journal_lines;
            for(char* p=text;*p;++p)if(*p=='|')++journal_rows;
        }
        if(strstr(text,"closed=1"))++journal_closes;
    }
    if(strncmp(fmt,"CC_REMOVE_REQUEST:",18)==0){
        va_list ap;va_start(ap,fmt);vsnprintf(g_last_removal_log,sizeof g_last_removal_log,fmt,ap);va_end(ap);if(!g_removal_logs)memcpy(g_first_removal_log,g_last_removal_log,sizeof g_first_removal_log);++g_removal_logs;
    } else if(strncmp(fmt,"Host options ",13)==0){
        va_list ap;va_start(ap,fmt);vsnprintf(g_last_host_opts_log,sizeof g_last_host_opts_log,fmt,ap);va_end(ap);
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

static unsigned demote_pending_read, session_calls;
static int mock_read(uintptr_t at, void* out, size_t n)
{
    ++journal_reads;
    const uintptr_t mode=0x100000u,pm=0x200000u;
    if(at==g_fake_game_base+0x33266A0u&&n==8){memcpy(out,&mode,n);return 0;}
    if(at==mode+8u&&n==4){memcpy(out,&g_active_mode,n);return 0;}
    if(at==mode+0x38u&&n==8){memcpy(out,&mode,n);return 0;}
    /* Per-slot lifecycle data is independent of any camera transform. */
    if(!g_mock_spatial_enabled){
        if(at==g_fake_game_base+CC_PLAYERS_RVA&&n==8){memcpy(out,&pm,n);return g_player_read_error;}
        if(at==pm+0x84u&&n==4){memcpy(out,&g_player_count,n);return 0;}
        if(at==pm+0x2e0u&&n==4){memcpy(out,&g_life,n);return 0;}
        if(at==pm+0x3a8u&&n==4){memcpy(out,&g_net,n);return 0;}
        if(at==pm+0x318u&&n==4){uint32_t second=3;memcpy(out,&second,n);return 0;}
        if(at==pm+0x3c8u&&n==4){uint32_t peer=321;memcpy(out,&peer,n);return 0;}
    }
    if (demote_pending_read && at == (uintptr_t)g_fake_registry + 0xF3EF20u &&
        !--demote_pending_read) g_mock_role = HF_SESSION_JOINER;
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
        ++g_pending_reads;
        if(g_pending_unreadable)return 1;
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
    if (g_mock_spatial_enabled) {
        if (at == g_fake_game_base + CC_PLAYERS_RVA && n == 8) {
            uintptr_t p = (uintptr_t)g_fake_player_mgr;
            memcpy(out, &p, 8);
            return 0;
        }
        if (at == g_fake_game_base + CC_TRANSFORM_RVA && n == 8) {
            uintptr_t p = (uintptr_t)g_fake_transform_mgr;
            memcpy(out, &p, 8);
            return 0;
        }
        if (at >= (uintptr_t)g_fake_player_mgr && at + n <= (uintptr_t)g_fake_player_mgr + sizeof g_fake_player_mgr) {
            memcpy(out, (const void*)at, n);
            return 0;
        }
        if (at >= (uintptr_t)g_fake_transform_mgr && at + n <= (uintptr_t)g_fake_transform_mgr + sizeof g_fake_transform_mgr) {
            memcpy(out, (const void*)at, n);
            return 0;
        }
        if (at >= (uintptr_t)g_fake_tm_buckets && at + n <= (uintptr_t)g_fake_tm_buckets + sizeof g_fake_tm_buckets) {
            memcpy(out, (const void*)at, n);
            return 0;
        }
        if (at >= (uintptr_t)g_fake_tm_records && at + n <= (uintptr_t)g_fake_tm_records + sizeof g_fake_tm_records) {
            memcpy(out, (const void*)at, n);
            return 0;
        }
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
    ++session_calls;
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
    ++g_terminal_forwards;
    (void)q; (void)dt;
}

static HfFn_ChangeState transition;
static int transitions;
static void enter_state(void *game,uint32_t next,void *data)
{
    CHECK(game==&g_mock_state&&next==HF_STATE_PREPARE_SHIP&&data==g_fake_queue,"ChangeState forwards arguments");
    ++transitions;
    unsigned before=g_terminal_forwards;
    CHECK(!cc_live_world(factory_game)&&cc_changing_state,"stopped before the old mission exits");
    cc_tick(self,0.25f,NULL);
    cc_factory_update((uintptr_t)g_fake_queue,.25f);
    CHECK(g_terminal_forwards==before+1&&cc_player_change&&cc_mission_ended,"only native queue callback runs");
    g_mock_state=next;
}
static int mock_mapped_hook(HfMod *mod,const char *name,void *detour,void **original,int32_t priority)
{
    (void)mod;
    if(strcmp(name,"ChangeState")||priority!=100)return 1;
    transition=(HfFn_ChangeState)detour;
    *original=(void*)enter_state;
    return 0;
}

static int mock_hook(HfMod* m, uintptr_t target, void* detour, void** orig)
{
    (void)m; (void)target; (void)detour;
    ++g_terminal_hooks;
    *orig = (void*)noop_queue_update;
    return 0;
}

static HfEventCallback g_on_loaded_cb = NULL;
static HfEventCallback g_on_session_end_cb = NULL;
static int mock_on(HfMod* m, HfEvent ev, HfEventCallback cb, void* user)
{
    (void)m; (void)user;
    if (ev == HF_EVENT_GAME_LOADED) {
        g_on_loaded_cb=cb;
        if(g_replay_loaded)cb(m,ev,user);
    }
    if (ev == HF_EVENT_SESSION_END) {
        if(g_reject_terminal_event)return 1;
        g_on_session_end_cb=cb;
        if(g_end_on_register)cb(m,ev,user);
    }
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
/* Each terminal mode is a fresh process. Never reset the resident dispatcher. */
static void terminal_during_request(void)
{
    g_remove_side_effect=NULL;
    g_on_session_end_cb(self,HF_EVENT_SESSION_END,NULL);
}
/* Model an earlier removal callback causing a different candidate to be
 * queued by the owner. The count alone cannot identify the appended slot. */
static uint32_t g_callback_slot;
static void queue_next_pending(void)
{
    g_remove_side_effect=NULL;
    g_fake_pending_rows[0]=g_callback_slot;
    uint32_t count=1u;
    memcpy(g_fake_registry+0xF3EF18u,&count,4);
}
/* A queue object may keep the bytes of a retired tail or outlive the
 * mission until the next regular game-thread tick. */
static uint32_t g_callback_rows;
static void change_wreck_count(void)
{
    g_remove_side_effect=NULL;
    memcpy(g_fake_queue+0x818u,&g_callback_rows,4);
}
static void ship_during_request(void)
{
    g_remove_side_effect=NULL;
    g_mock_state=HF_STATE_SHIP;
}
static void wipe_during_request(void)
{
    g_remove_side_effect=NULL;
    g_life=2;
    HfEventInfo down={sizeof down,HF_ON_PLAYER_DOWN,1};
    g_events[down.kind](self,&down,NULL);
}
static void join_during_request(void)
{
    g_remove_side_effect=NULL;
    g_mock_role=HF_SESSION_JOINER;
}
static void nested_queue_update(uintptr_t queue,float dt)
{
    noop_queue_update(queue,dt);
    g_fake_pending_rows[0]=11u;
}
static void reenter_queue(void)
{
    g_remove_side_effect=NULL;
    CcQueueUpdate saved=original_queue_update;
    original_queue_update=nested_queue_update;
    cc_factory_update((uintptr_t)g_fake_queue,.016f);
    original_queue_update=saved;
}
static void disable_during_request(void)
{
    g_remove_side_effect=NULL;
    CcConfig disabled=config;
    disabled.enabled=0;
    cc_accept_config(&disabled);
}
static void check_late_callbacks(void)
{
    CHECK(cc_stopped()&&cc_dispatch_publication==CC_DISPATCH_STOPPED,"publication remains terminal");
    LONG observed=cc_dispatch_business.observed;
    unsigned writes_at_stop=g_mock_write_calls,removes_at_stop=g_mock_remove_calls;
    if(g_on_session_end_cb)g_on_session_end_cb(self,HF_EVENT_SESSION_END,NULL);
    cc_dispatch_tick(self,0.25f,&cc_dispatch_business);
    CHECK(observed==cc_dispatch_business.observed&&writes_at_stop==g_mock_write_calls&&
          removes_at_stop==g_mock_remove_calls,"late dispatch performs no business");
    InterlockedExchange(&dirty,0);
    cc_entities(self,HF_EVENT_ENTITIES_READY,NULL);
    CHECK(!cc_take_reload(),"late entity callback cannot invalidate templates");
    int before=config.enabled;
    cc_menu_changed(enabled_id,before?0.0:1.0,NULL);
    CHECK(config.enabled==before&&!cc_take_reload(),"late menu callback leaves settings alone");
    memset(cc_kill_ids,0,sizeof cc_kill_ids);
    cc_kill_count=cc_kill_saturated=cc_kill_dropped=cc_kill_lock=0;
    cc_kill_active=1;
    HfKillEvent late={0};late.victim=456u;
    cc_kill_event(self,&late.info,NULL);
    CHECK(cc_kill_count==0,"late observer ignores event even if subscription remains live");
    unsigned hooks=g_terminal_hooks;
    if(g_on_loaded_cb)g_on_loaded_cb(self,HF_EVENT_GAME_LOADED,NULL);
    CHECK(g_terminal_hooks==hooks,"late loaded event cannot install work");
    if(original_queue_update){
        unsigned forwards=g_terminal_forwards;
        unsigned seen=cc_journal.seen;
        float credit=factory_credit;
        cc_factory_update((uintptr_t)g_fake_queue,0.25f);
        CHECK(g_terminal_forwards==forwards+1u&&g_mock_remove_calls==removes_at_stop,
              "stopped hook forwards the original once without removal");
        CHECK(cc_journal.seen==seen&&factory_credit==credit&&!factory_observing,
              "stopped hook leaves retained journal and credit alone");
    }
}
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
    api.hook_function = mock_mapped_hook;
    api.code_matches = mock_code_matches;
    api.module_base = mock_module_base;
    api.game_state = mock_game_state;
    api.session = mock_session;
    api.subscribe = mock_subscribe;

    const HfApi* api_ptr = &api;
    HfMod* fake_mod = (HfMod*)&api_ptr;

    g_replay_loaded=argc>2&&(!strcmp(argv[2],"replay-ok")||!strcmp(argv[2],"replay-reject"));
    g_reject_terminal_event=argc>2&&(!strcmp(argv[2],"reject-end")||!strcmp(argv[2],"replay-reject"));
    g_end_on_register=argc>2&&!strcmp(argv[2],"end-at-init");
    const int end_in_batch=argc>2&&!strcmp(argv[2],"end-in-batch");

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
    if(g_replay_loaded)CHECK(g_terminal_hooks==0,"no GAME_LOADED work while registration is incomplete");
    if(g_reject_terminal_event||g_end_on_register){
        CHECK(g_on_loaded_cb!=NULL&&original_queue_update==NULL,
              "loaded callback was registered before synthetic stop");
        CHECK(g_terminal_observer_logs==0,"partial startup never starts optional observer");
        check_late_callbacks();
        CHECK(!original_queue_update&&g_terminal_hooks==0,"no hook after failed or interrupted startup");
        DeleteFileA(host_json);
        printf("startup-stop: %u checks, %u failed\n",g_checks,g_failed);
        return g_failed?1:0;
    }
    CHECK(g_terminal_observer_logs==1,"successful startup begins observer once");
    CHECK(g_on_loaded_cb != NULL && g_on_session_end_cb != NULL, "GAME_LOADED & SESSION_END registered");
    if(g_replay_loaded){
        cc_dispatch_tick(fake_mod,0.016f,&cc_dispatch_business);
        cc_dispatch_tick(fake_mod,0.016f,&cc_dispatch_business);
        CHECK(g_terminal_hooks==1,"published replay consumed exactly once");
    }else g_on_loaded_cb(fake_mod, HF_EVENT_GAME_LOADED, NULL);
    CHECK(original_queue_update != NULL, "factory lifecycle hook installed");
    CHECK(g_events[HF_ON_PLAYER_DOWN]&&g_events[HF_ON_MISSION_END]&&g_events[HF_ON_MISSION_START],
          "lifecycle subscriptions armed");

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

    /* 4. Promote to HF_SESSION_HOST -> applies HealthComponentData write (15.0s default) AND phase-2 entity removal! */
    g_mock_role = HF_SESSION_HOST;
    g_life=2;
    run_all_target_sweeps(160);
    CHECK(!g_mock_write_calls&&!g_mock_remove_calls&&!factory_in_mission,"state 4 elimination suppresses all new writes");
    g_player_count=2;
    CHECK(cc_live_world(factory_game),"one surviving co-op player keeps cleanup available");
    g_player_count=1;g_life=3;
    g_player_read_error=1;
    CHECK(!cc_live_world(factory_game),"unknown lifecycle fails closed");
    g_player_read_error=0;g_active_mode=0;
    CHECK(!cc_live_world(factory_game),"lost mission mode stops a stale state 4");
    g_active_mode=1;g_net=0x7fffu;
    CHECK(!cc_live_world(factory_game),"no avatar during extraction");
    g_net=123;
    run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    CcDecay current_decay;
    memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
    CHECK(g_mock_write_calls == 1, "HF_SESSION_HOST writes HealthComponentData decay timer");
    CHECK(current_decay.minimum == (float)CC_DEFAULT_NATURAL_DECAY_S &&
          current_decay.maximum == (float)CC_DEFAULT_NATURAL_DECAY_S, "decay set to 15.0s natural default");
    CHECK(edits[0].held == 1, "edit[0] marked held on host");
    CHECK(transition==cc_change_state,"mapped state guard installed");
    transition(&g_mock_state,HF_STATE_PREPARE_SHIP,g_fake_queue);
    cc_tick(self,0.25f,NULL);
    CHECK(transitions==1&&!cc_changing_state&&!factory_in_mission&&edits[0].held&&
          g_mock_write_calls==1&&!g_mock_remove_calls,"no writes or removals during old state exit");
    {
        g_mock_state = HF_STATE_SHIP;
        cc_tick(self, 0.016f, NULL);
        unsigned before = g_checks;
        for (unsigned cycle = 0; cycle < 64; ++cycle) {
            unsigned prior = writes;
            g_mock_state = HF_STATE_MISSION;
            run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
            CHECK(edits[0].held && writes == prior + 1, "one template write per mission");
            unsigned epoch = cc_journal_epoch;
            for (unsigned j = 0; j < 3; ++j) {
                setup_corpse_in_queue(0x101u + j, 0x201u + j, 2u, 1u);
                cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
                cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
                unsigned k = cc_next_life(0);
                CHECK(k < CC_MAX_LIVES && factory_lives[k].entity == 0x201u + j, "current corpse tracked");
                CHECK(k < CC_MAX_LIVES && cc_next_life(k + 1) == CC_MAX_LIVES, "unseen corpse retired");
            }
            g_mock_state = HF_STATE_SHIP;
            cc_tick(self, 0.016f, NULL);
            memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
            CHECK(cc_journal_epoch == epoch + 1 && !cc_journal.count && !factory_credit &&
                  cc_next_life(0) == CC_MAX_LIVES, "ship closes the queue");
            CHECK(writes == restores && !conflicts && !cc_any_held(), "all template edits restored");
            CHECK(!memcmp(&current_decay, &cc_targets[0].native, sizeof current_decay), "native timer restored");
        }
        printf("Cleanup soak: %u checks\n", g_checks - before);
        g_mock_state = HF_STATE_MISSION;
        run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    }

    setup_corpse_in_queue(0x101u, 0x202u, 1u, 1u);
    for (int i = 0; i < 120; ++i) cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
    CHECK(g_mock_remove_calls == 0, "aged phase-1 entity is never removed even with host authority and cleanup enabled");
    setup_corpse_in_queue(0x101u, 0x202u, 2u, 1u);
    for (int i = 0; i < 10; ++i) cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
    CcFactoryLife *transition = cc_factory_life(0x101u, 0x202u);
    CHECK(transition && transition->phase2_start > 15.f && !cc_settled(transition) &&
          !g_mock_remove_calls, "old Phase 1 cannot spend the first 2.25s of Phase 2");
    s_effective_delay_s = CC_CRITICAL_MIN_SETTLE_S;
    CHECK(cc_settled(transition), "critical capacity bypasses visual settle");
    s_effective_delay_s = 15.f;
    transition->elapsed += 0.25f;
    CHECK(cc_settled(transition), "eligible exactly 2.5s after transition");
    setup_corpse_in_queue(0x103u, 0x203u, 2u, 1u);
    for (int i = 0; i < 55; ++i) { /* 13.75s < 15.0s */
        cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
    }
    CHECK(g_mock_remove_calls == 0, "standard 15.0s corpse persists intact through 13.75s");
    for (int i = 0; i < 16; ++i) { /* +4.0s -> 17.75s >= 15.0s */
        cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
    }
    CHECK(g_mock_remove_calls >= 1 && g_last_removed_entity == 0x203u,
          "HF_SESSION_HOST invokes native_remove_entity on aged (>=15.0s) phase-2 corpse");

    CHECK(strstr(g_first_removal_log,"kill_event_seen_before_request=0")!=NULL && cc_kill_snapshot(0x203u).matched,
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

    CHECK(write_text_with_mtime(host_json, "{", t_base + 300000000ULL), "write partial config");
    cc_poll_host_options();
    CHECK(g_host_opts_mtime != t_base + 300000000ULL && config.enabled == 1,
          "partial config does not consume mtime; retry repaired file at same timestamp");

    /* Newer Launcher Apply (t_base + 30s > t_base + 20s) overrides session edit */
    CHECK(write_text_with_mtime(
              host_json,
              "{\"format\":1,\"chaosIntensity\":\"standard\",\"heavySeaf\":\"standard\",\"fasterCorpseCleanup\":false}",
              t_base + 300000000ULL),
          "write newer Launcher Apply host options mtime");
    g_next_host_opts_poll = 0;
    cc_tick(self, 0.016f, NULL);
    CHECK(config.enabled == 0, "newer Launcher Apply mtime overrides earlier session edit");

    /* 7. Natural 20.0s theater persistence under healthy headroom + >128 wreck-row cliff + 1.75s critical floor */
    CHECK(write_text_with_mtime(
              host_json,
              "{\"format\":1,\"chaosIntensity\":\"total-war\",\"heavySeaf\":\"constant\",\"theaterPreset\":\"level12-ultrakill\",\"fasterCorpseCleanup\":true}",
              t_base + 400000000ULL),
          "write level12-ultrakill host options");
    g_next_host_opts_poll = 0;
    run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    CHECK(config.enabled == 1 && g_corpse_turbo_reaper == 0, "level12-ultrakill keeps turbo disabled by default");
    CHECK(strstr(g_last_host_opts_log, "effective_delay=20.00s explicit_delay=-1 standard_delay=15 turbo=0 preset=level12-ultrakill") != NULL,
          "host options reload logs true effective_delay=20.00s and explicit_delay=-1");
    memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
    CHECK(current_decay.minimum >= 15.0f && fabsf(current_decay.minimum - CC_THEATER_NATURAL_DECAY_S) < 1e-4f &&
          fabsf(current_decay.maximum - CC_THEATER_NATURAL_DECAY_S) < 1e-4f,
          "theater preset sets natural 20.0s HealthComponentData corpse persistence");

    /* Populate 300 wrecks (> old 128 cliff!) under healthy headroom (live < 75%, wrecks < 450): Tier 0 stays at 20.0s! */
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
    CHECK(s_active_reaper_tier == 0u && fabsf(s_effective_delay_s - CC_THEATER_NATURAL_DECAY_S) < 1e-4f &&
          g_mock_remove_calls == before_turbo_removes,
          "healthy headroom (wrecks=300 < 450, occupancy < 75%) preserves full 20.0s delay (zero frame-0 pop-out!)");

    /* Fill 2,048-slot EM past 93% occupancy (1940 occupied -> em_free < 143 = 7% of 2048):
     * MUST NOT pop out on frame 1 (0.032s < 1.75s), then reaps all 4 once settled >= 1.75s! */
    for (uint32_t ei = 20u; ei < 1960u; ++ei) {
        uint8_t* d = g_fake_registry + 0xF32F18u + 24u * ei;
        uint64_t res = cc_targets[0].resource;
        uint32_t eid = 0x40000u + ei;
        memcpy(d + 0, &res, 8);
        memcpy(d + 8, &eid, 4);
    }
    cc_factory_update((uintptr_t)g_fake_queue, 0.016f);
    CHECK(s_active_reaper_tier == 3u && fabsf(s_effective_delay_s - CC_CRITICAL_MIN_SETTLE_S) < 1e-4f &&
          g_mock_remove_calls == before_turbo_removes,
          "critical exhaustion (<7% free EM) enforces 1.75s ragdoll settle floor (never 0.00s frame-1 pop-out!)");
    if(end_in_batch)g_remove_side_effect=terminal_during_request;
    for (int step = 0; step < 8; ++step) { /* +2.0s -> > 1.75s */
        cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
    }
    if(end_in_batch){
        CHECK(g_mock_remove_calls==before_turbo_removes+1u,"first callback stops the remaining three");
        CHECK(!factory_observing,"outer update releases observation after interrupted batch");
        check_late_callbacks();
        DeleteFileA(host_json);
        printf("batch-stop: %u checks, %u failed\n",g_checks,g_failed);
        return g_failed?1:0;
    }
    CHECK(g_mock_remove_calls == before_turbo_removes + 4u,
          "count=300 (>128) + critical exhaustion reaps four settled (>=1.75s) terminal corpses cleanly");

    {
        const struct { uint32_t slot; int unreadable; unsigned expected; } cases[]={
            {11u,0,3u},{10u,0,4u},{UINT32_MAX,0,1u},{10u,1,1u}
        };
        for(unsigned i=0;i<CC_COUNT(cases);i++){
            unsigned before=g_mock_remove_calls;
            g_callback_slot=cases[i].slot;
            g_pending_unreadable=cases[i].unreadable;
            g_remove_side_effect=queue_next_pending;
            CcFactoryLife *second=cc_factory_life(0x501u,0x901u);
            float prior=second?second->last_request:-1.f;
            cc_factory_update((uintptr_t)g_fake_queue,1.f);
            g_pending_unreadable=0;
            CHECK(!g_remove_side_effect&&g_mock_remove_calls==before+cases[i].expected&&s_removals_this_frame==cases[i].expected,
                  "callback addition defers another pending owner, permits ordinary append, rejects invalid slot");
            CHECK(second&&(second->last_request!=prior)==(cases[i].expected==4u),
                  "newly pending and uncertain owners never receive a second request");
            CHECK((cases[i].expected==1u)?pending_state<0:g_last_removed_entity==0x903u,
                  "valid additions preserve unrelated candidates and invalid additions stop the batch");
            uint32_t count=0u;
            memcpy(g_fake_registry+0xF3EF18u,&count,4);
        }
    }

    {
        /* The original nested queue update consumes slot 40 and enqueues 11
         * without changing either the list address or its length. */
        unsigned before=g_mock_remove_calls,forwards=g_terminal_forwards;
        unsigned reads=g_pending_reads;
        uint32_t count=1u;
        memcpy(g_fake_registry+0xF3EF18u,&count,4);
        g_fake_pending_rows[0]=40u;
        g_remove_side_effect=reenter_queue;
        cc_factory_update((uintptr_t)g_fake_queue,1.f);
        CHECK(!g_remove_side_effect&&!factory_observing&&g_terminal_forwards==forwards+2u&&
              g_fake_pending_rows[0]==11u,"outer and nested queue updates each forward exactly once");
        CHECK(g_mock_remove_calls==before+1u&&g_last_removed_entity==0x900u&&s_removals_this_frame==1u,
              "reentrant original invalidates the rest of the batch");
        CHECK(g_pending_reads==reads+1u,"no speculative refresh after the interrupted request");
        before=g_mock_remove_calls;
        cc_factory_update((uintptr_t)g_fake_queue,1.f);
        CHECK(g_terminal_forwards==forwards+3u&&g_mock_remove_calls==before+3u&&
              g_last_removed_entity==0x903u,"next update resumes with a fresh pending set excluding 11");

        /* A callback may replace an entry even without a nested update. */
        before=g_mock_remove_calls;
        reads=g_pending_reads;
        g_fake_pending_rows[0]=40u;
        g_callback_slot=11u;
        g_remove_side_effect=queue_next_pending;
        cc_factory_update((uintptr_t)g_fake_queue,1.f);
        CHECK(!g_remove_side_effect&&g_mock_remove_calls==before+3u&&g_last_removed_entity==0x903u,
              "same-count pending replacement skips slot 11 and preserves independent candidates");
        CHECK(g_pending_reads==reads+3u,"one initial snapshot and two refreshes shared across four candidates");
        count=0;
        memcpy(g_fake_registry+0xF3EF18u,&count,4);

        /* Rows 250..253 are byte-for-byte intact even after a contraction.
         * Recheck the live extent, including when it stops at a row boundary. */
        const struct { uint32_t rows,calls; } queue_sizes[]={
            {251u,1u},{252u,2u},{65537u,1u},{304u,4u}
        };
        for(unsigned i=0;i<CC_COUNT(queue_sizes);++i){
            before=g_mock_remove_calls;
            g_callback_rows=queue_sizes[i].rows;
            g_remove_side_effect=change_wreck_count;
            cc_factory_update((uintptr_t)g_fake_queue,1.f);
            printf("QUEUE_EXTENT after=%u delta=%u expected=%u\n",g_callback_rows,
                   g_mock_remove_calls-before,queue_sizes[i].calls);
            CHECK(!g_remove_side_effect&&g_mock_remove_calls==before+queue_sizes[i].calls,
                  "retired tail rows cannot be requested through unchanged backing bytes");
            memcpy(g_fake_queue+0x818u,&big_count,4);
        }
        before=g_mock_remove_calls;
        g_remove_side_effect=ship_during_request;
        cc_factory_update((uintptr_t)g_fake_queue,1.f);
        printf("QUEUE_EXIT during=%u\n",g_mock_remove_calls-before);
        CHECK(!g_remove_side_effect&&g_mock_state==HF_STATE_SHIP&&g_mock_remove_calls==before+1u,
              "return to ship invalidates the rest of the current batch");
        before=g_mock_remove_calls;
        cc_factory_update((uintptr_t)g_fake_queue,1.f);
        printf("QUEUE_EXIT before_tick=%u retained=%d\n",g_mock_remove_calls-before,cc_next_life(0)!=CC_MAX_LIVES);
        CHECK(g_mock_remove_calls==before&&cc_next_life(0)==CC_MAX_LIVES,
              "queue update before the first ship tick cannot retain or request mission cleanup");
        g_mock_state=HF_STATE_MISSION;
        cc_tick(self,.016f,NULL);
        before=g_mock_remove_calls;
        cc_factory_update((uintptr_t)g_fake_queue,1.f);
        CHECK(g_mock_remove_calls==before,"a new mission cannot inherit settled cleanup time");
        cc_factory_update((uintptr_t)g_fake_queue,1.f);
        CHECK(g_mock_remove_calls==before+4u,"newly settled rows remain eligible on the next mission");

        /* Exit inside the request, with no intervening ship or joiner tick.
         * Retain the same backing rows to expose any inherited age. */
        for(int join=0;join<2;++join){
            uint32_t prior_role=g_mock_role;
            before=g_mock_remove_calls;
            g_remove_side_effect=join?join_during_request:ship_during_request;
            cc_factory_update((uintptr_t)g_fake_queue,1.f);
            CHECK(!g_remove_side_effect&&g_mock_remove_calls==before+1u,
                  "ownership loss ends the batch after its issued request");
            CHECK(cc_next_life(0)==CC_MAX_LIVES&&factory_credit==0.f,
                  "RAPID exit clears the previous cleanup owners and credit immediately");
            g_mock_state=HF_STATE_MISSION;
            g_mock_role=prior_role;
            before=g_mock_remove_calls;
            cc_factory_update((uintptr_t)g_fake_queue,1.f);
            printf("RAPID join=%d at1s=%u\n",join,g_mock_remove_calls-before);
            CHECK(g_mock_remove_calls==before,
                  "RAPID return must not inherit elapsed time for identical rows");
            cc_factory_update((uintptr_t)g_fake_queue,1.f);
            CHECK(g_mock_remove_calls==before+4u,
                  "RAPID freshly settled owners remain eligible after return");
        }

        before=g_mock_remove_calls;
        g_remove_side_effect=wipe_during_request;
        cc_factory_update((uintptr_t)g_fake_queue,1.f);
        CHECK(g_mock_remove_calls==before+1u&&cc_next_life(0)==CC_MAX_LIVES&&!factory_credit,
              "player down inside a removal discards the other three and clears ages");
        unsigned held_writes=g_mock_write_calls;
        before=g_mock_remove_calls;
        for(int i=0;i<10;i++){cc_tick(self,.1f,NULL);cc_factory_update((uintptr_t)g_fake_queue,1.f);}
        CHECK(!factory_in_mission&&g_mock_remove_calls==before&&held_writes==g_mock_write_calls,
              "wipe retains no active cleanup even while state remains mission");
        HfEventInfo boundary={sizeof boundary,HF_ON_MISSION_END,2};
        g_events[boundary.kind](self,&boundary,NULL);
        g_life=3;
        cc_tick(self,.1f,NULL);
        CHECK(!factory_in_mission,"an old avatar cannot reopen the retired epoch");
        boundary.kind=HF_ON_MISSION_START;
        g_events[boundary.kind](self,&boundary,NULL);
        cc_tick(self,.1f,NULL);
        cc_factory_update((uintptr_t)g_fake_queue,1.f);
        CHECK(factory_in_mission&&g_mock_remove_calls==before,"new mission restarts settling from zero");
        cc_factory_update((uintptr_t)g_fake_queue,1.f);
        CHECK(g_mock_remove_calls==before+4u,"newly settled rows can be reaped after a wipe");
        before=g_mock_remove_calls;
        boundary.kind=HF_ON_MISSION_END;
        g_events[boundary.kind](self,&boundary,NULL);
        boundary.kind=HF_ON_MISSION_START;
        g_events[boundary.kind](self,&boundary,NULL);
        cc_tick(self,.1f,NULL);
        CHECK(factory_in_mission&&cc_next_life(0)==CC_MAX_LIVES&&!factory_credit,
              "same-frame retry drops age, identity, and queued removal credit");
        cc_factory_update((uintptr_t)g_fake_queue,1.f);
        CHECK(g_mock_remove_calls==before,"retry cannot inherit settled corpses");
        cc_factory_update((uintptr_t)g_fake_queue,1.f);
        CHECK(g_mock_remove_calls==before+4,"retry requires two fresh observations");

        g_mock_role = HF_SESSION_HOST;
        before = g_mock_remove_calls;
        demote_pending_read = 2;
        cc_factory_update((uintptr_t)g_fake_queue, 1.f);
        CHECK(!demote_pending_read && g_mock_role == HF_SESSION_JOINER && g_mock_remove_calls == before &&
              !s_removals_this_frame && !factory_credit && cc_next_life(0) == CC_MAX_LIVES,
              "final pending-list read demotion cancels removal and clears settled batch");
        g_mock_role = HF_SESSION_SOLO;
        cc_factory_update((uintptr_t)g_fake_queue, 1.f);
        CHECK(g_mock_remove_calls == before, "re-promotion starts fresh");
        cc_factory_update((uintptr_t)g_fake_queue, 1.f);
        CHECK(g_mock_remove_calls == before + 4, "freshly settled removals resume");

        CcConfig saved=config;
        CcFactoryLife *first=cc_factory_life(0x500u,0x900u);
        before=g_mock_remove_calls;
        unsigned expired=factory_expired;
        g_remove_side_effect=disable_during_request;
        cc_factory_update((uintptr_t)g_fake_queue,1.f);
        CHECK(!g_remove_side_effect&&!config.enabled&&g_mock_remove_calls==before+1u&&
              cc_next_life(0)==CC_MAX_LIVES,"disable inside callback clears owners and stops the batch");
        CHECK(first&&!first->used&&!first->requested&&first->retry_at==0.f&&factory_expired==expired,
              "a cleared life cannot receive stale post-request accounting");
        CHECK(strstr(g_last_removal_log,"entity=2304 unit=1280 ")&&
              !strstr(g_last_removal_log,"resource=0000000000000000")&&strstr(g_last_removal_log,"identity_flags=1 "),
              "issued request retains pre-call identity after disable");
        cc_accept_config(&saved);
    }

    /* 7b. Default clone-wars preset gates on live mission difficulty >= 12 (D1..11 stay at 15.0s; D12 persists 20.0s!)
     *     AND legacy v2.2.0-v2.3.5 JSON ("corpseDelaySeconds":0,"corpseTurboReaper":true) auto-migrates to 20.0s! */
    uint8_t* mock_ctx = (uint8_t*)calloc(1, 0xAF000u);
    uint8_t* mock_lg = (uint8_t*)calloc(1, 0x200u);
    void* p_lg = mock_lg;
    g_fake_context_ptr = (uintptr_t)mock_ctx;
    g_fake_lg_ptr = (uintptr_t)mock_lg;
    memcpy(mock_ctx + CD_LG_CONTEXT_OFF, &p_lg, 8);
    mock_lg[CD_LG_DIFFICULTY_OFF] = 10u; /* Super Helldive (10 < 12) */
    CHECK(write_text_with_mtime(
              host_json,
              "{\"format\":1,\"chaosIntensity\":\"total-war\",\"heavySeaf\":\"constant\",\"fasterCorpseCleanup\":true,\"theaterPreset\":\"clone-wars\",\"activeMode\":\"empire\",\"corpseDelaySeconds\":0,\"corpseTurboReaper\":true}",
              t_base + 450000000ULL),
          "write legacy v2.2.0-v2.3.5 clone-wars JSON with corpseDelaySeconds=0 and corpseTurboReaper=true");
    g_next_host_opts_poll = 0;
    run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
    CHECK(g_corpse_explicit_delay == -1 && g_corpse_turbo_reaper == 0 && cc_turbo_reaper_active() == 0 &&
          fabsf(current_decay.minimum - (float)CC_DEFAULT_NATURAL_DECAY_S) < 1e-4f,
          "legacy v2.2.0-v2.3.5 JSON auto-normalizes corpseDelaySeconds=0+turbo=true to -1/0 (15.0s on D10)");

    mock_lg[CD_LG_DIFFICULTY_OFF] = 12u; /* Difficulty 12 with legacy v2.3.5 JSON! */
    run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
    CHECK(cc_turbo_reaper_active() == 0 &&
          fabsf(current_decay.minimum - CC_THEATER_NATURAL_DECAY_S) < 1e-4f &&
          fabsf(current_decay.maximum - CC_THEATER_NATURAL_DECAY_S) < 1e-4f,
          "legacy v2.2.0-v2.3.5 JSON auto-upgrades to natural 20.0s corpse persistence on Difficulty 12");
    {
        CdHostOptions migrated_uk;
        const char* uk_legacy_json = "{\"format\":1,\"chaosIntensity\":\"ultrakill\",\"heavySeaf\":\"constant\",\"fasterCorpseCleanup\":true,\"theaterPreset\":\"level12-ultrakill\",\"corpseDelaySeconds\":0,\"corpseTurboReaper\":true}";
        CHECK(cd_parse_host_options_json(uk_legacy_json, strlen(uk_legacy_json), &migrated_uk) == 1 &&
              migrated_uk.corpse_delay_seconds == -1 && migrated_uk.corpse_turbo_reaper == 0,
              "legacy v2.2.0-v2.3.5 level12-ultrakill JSON also normalizes corpseDelaySeconds=-1 and corpseTurboReaper=0");
    }

    /* New v2.3.6+ BuildOptions JSON (null/omitted corpseDelaySeconds & corpseTurboReaper) */
    mock_lg[CD_LG_DIFFICULTY_OFF] = 10u;
    CHECK(write_text_with_mtime(
              host_json,
              "{\"format\":1,\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"theaterPreset\":\"clone-wars\",\"fasterCorpseCleanup\":true}",
              t_base + 500000000ULL),
          "write clean v2.3.6+ clone-wars host options");
    g_next_host_opts_poll = 0;
    run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
    CHECK(cc_turbo_reaper_active() == 0 && fabsf(current_decay.minimum - 15.0f) < 1e-4f,
          "clone-wars preset keeps natural 15.0s decay on Difficulty 10");
    CHECK(strstr(g_last_host_opts_log, "effective_delay=15.00s explicit_delay=-1 standard_delay=15 turbo=0 preset=clone-wars") != NULL,
          "clone-wars host options reload on D10 logs live effective_delay=15.00s");

    mock_lg[CD_LG_DIFFICULTY_OFF] = 12u; /* Difficulty 12: Clone Wars! */
    /* Trigger a host options reload while on D12 (toggle false -> true) to verify D12 reload log */
    CHECK(write_text_with_mtime(
              host_json,
              "{\"format\":1,\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"theaterPreset\":\"clone-wars\",\"fasterCorpseCleanup\":false}",
              t_base + 505000000ULL),
          "toggle fasterCorpseCleanup=false on D12");
    g_next_host_opts_poll = 0;
    cc_tick(self, 0.016f, NULL);
    CHECK(write_text_with_mtime(
              host_json,
              "{\"format\":1,\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"theaterPreset\":\"clone-wars\",\"fasterCorpseCleanup\":true}",
              t_base + 510000000ULL),
          "re-enable fasterCorpseCleanup=true on D12");
    g_next_host_opts_poll = 0;
    run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
    CHECK(cc_turbo_reaper_active() == 0 &&
          fabsf(current_decay.minimum - CC_THEATER_NATURAL_DECAY_S) < 1e-4f,
          "clone-wars preset sets natural 20.0s corpse persistence on Difficulty 12");
    CHECK(strstr(g_last_host_opts_log, "effective_delay=20.00s explicit_delay=-1 standard_delay=15 turbo=0 preset=clone-wars") != NULL,
          "clone-wars host options reload on D12 logs accurate effective_delay=20.00s");

    /* Verify Clone Wars D12 corpse survives past 19.5s under healthy headroom and reaps cleanly after 20.0s */
    {
        setup_corpse_in_queue(0x611u, 0x612u, 2u, 1u);
        unsigned before_cw = g_mock_remove_calls;
        for (int step = 0; step < 78; ++step) { /* 78 * 0.25s = 19.5s */
            cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
        }
        CHECK(s_active_reaper_tier == 0u && fabsf(s_effective_delay_s - 20.0f) < 1e-4f && g_mock_remove_calls == before_cw,
              "Clone Wars D12 corpse persists intact through 19.5s under healthy headroom");
        for (int step = 0; step < 6; ++step) { /* +1.5s -> 21.0s >= 20.0s */
            cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
        }
        CHECK(g_mock_remove_calls >= before_cw + 1u && g_last_removed_entity == 0x612u,
              "Clone Wars D12 corpse reaps cleanly after 20.0s natural persistence window");
    }

    /* A fresh, automatic D12 host uses the ordinary 20 second timer.
     * The earlier case has a session menu edit and retains its explicit path. */
    {
        uint64_t old_edit=g_session_menu_edit_mtime;
        CdHostOptions old_host=g_last_host_opts;
        CcConfig old_config=config;
        g_session_menu_edit_mtime=0;
        config=(CcConfig){1,CC_DEFAULT_NATURAL_DECAY_S,1};
        for(unsigned role=0;role<2;role++){
            g_last_host_opts.active_mode=role?CD_MODE_CLONES:CD_MODE_EMPIRE;
            cc_clear_factory_lives();
            setup_corpse_in_queue(0x631u,0x632u,2u,1u);
            unsigned prior=g_mock_remove_calls;
            for(int step=0;step<108;step++)cc_factory_update((uintptr_t)g_fake_queue,.25f);
            CHECK(cc_default_natural_decay(12)&&s_effective_delay_s==20.f&&removal_budget==0,
                  "fresh D12 defaults keep 20 second timer with no second request budget");
            CHECK(g_mock_remove_calls==prior&&!cc_journal.requests&&!s_em_index_valid,
                  "cached healthy queue needs no lookup rebuild or duplicate removal");
            CHECK(cc_next_life(0)<CC_MAX_LIVES&&cc_next_life(cc_next_life(0)+1u)==CC_MAX_LIVES,
                  "cached queue has exactly one active life");
            CHECK(!cc_default_natural_decay(11)&&!cc_default_natural_decay(0),
                  "other or unknown difficulty retains ordinary cleanup");
            g_corpse_explicit_delay=20;
            CHECK(!cc_default_natural_decay(12),"explicit 20 seconds is still explicit");
            g_corpse_explicit_delay=-1;
            g_corpse_turbo_reaper=1;
            CHECK(!cc_default_natural_decay(12),"turbo remains available when requested");
            g_corpse_turbo_reaper=0;
            uint32_t pressure=CC_TIER1_TRACKED_CORPSES;
            memcpy(g_fake_queue+0x818,&pressure,4);
            cc_factory_update((uintptr_t)g_fake_queue,.25f);
            CHECK(s_active_reaper_tier==1&&g_mock_remove_calls==prior+1&&g_last_removed_entity==0x632u,
                  "pressure resumes the normal request path immediately");
        }
        cc_clear_factory_lives();
        CHECK(cc_next_life(0)==CC_MAX_LIVES,"clear retires all slots");
        const unsigned slots[]={0u,63u,64u,129u,CC_MAX_LIVES-1u};
        for(unsigned i=0;i<CC_COUNT(slots);i++){
            factory_free_cursor=slots[i];
            CHECK(cc_factory_life(100u+i,200u+i)==&factory_lives[slots[i]],"sparse allocation");
        }
        for(unsigned i=0;i<CC_COUNT(slots);i++){
            unsigned idx=cc_next_life(0);
            CHECK(idx==slots[i],"ascending order across bitmap words");
            if(idx<CC_MAX_LIVES)cc_release_life(&factory_lives[idx]);
        }
        s_unit_ht_dirty=1;
        cc_clear_factory_lives();
        CHECK(cc_next_life(0)==CC_MAX_LIVES&&cc_next_life(CC_MAX_LIVES)==CC_MAX_LIVES,
              "empty bitmap and end sentinel after final release");

        /* Unseen lives retire only after the whole queue has been classified.
         * A full scan must never replace an owner to make room for another. */
        unsigned filled=0,missed=0;
        for(unsigned i=0;i<CC_MAX_LIVES;++i)
            filled+=(cc_factory_life(1u+i,0x2000u+i)==&factory_lives[i]);
        CHECK(filled==CC_MAX_LIVES,"dense allocation retains stable slot order");
        factory_free_cursor=128u;
        for(unsigned i=0;i<CC_MAX_WRECK_ROWS+32u;++i)
            missed+=(cc_factory_life(0x4000u+i,0x6000u+i)==NULL);
        CHECK(s_lives_full&&missed==CC_MAX_WRECK_ROWS+32u&&factory_free_cursor==128u,
              "saturation rejects every untracked owner without moving the cursor");
        CHECK(cc_factory_life(64u,0x203fu)==&factory_lives[63]&&
              cc_factory_life(CC_MAX_LIVES,0x27ffu)==&factory_lives[CC_MAX_LIVES-1u],
              "saturation still resolves existing owners");
        for(unsigned i=0;i<CC_COUNT(slots);i++)cc_release_life(&factory_lives[slots[i]]);
        cc_rebuild_unit_ht();
        const unsigned expected[]={129u,CC_MAX_LIVES-1u,0u,63u,64u};
        for(unsigned i=0;i<CC_COUNT(expected);i++)
            CHECK(cc_factory_life(0x8000u+i,0x9000u+i)==&factory_lives[expected[i]],
                  "first circular free slot reused after retirement across word boundaries");
        CHECK(!cc_factory_life(0xa000u,0xb000u),"capacity limit reapplies after reuse");
        cc_release_life(&factory_lives[63]);
        cc_rebuild_unit_ht();
        CHECK(cc_factory_life(0xa000u,0xb000u)==&factory_lives[63],
              "single hole behind cursor found after a full wrap");
        cc_clear_factory_lives();
        CHECK(cc_factory_life(1u,2u)==factory_lives,"empty next mission starts at slot zero");
        cc_clear_factory_lives();
        g_last_host_opts=old_host;
        config=old_config;
        g_session_menu_edit_mtime=old_edit;
    }

    /* .10: Hard ragdoll settle floors (MOM slider=0 or explicit 0 -> >=4.0s template, >=3.5s Phase-2 settle),
     *      cc_turbo_reaper_active() NEVER shortens Tier 0, and all 36 owned aliases + 12 heavy wrecks recognized. */
    {
        cc_test_now_filetime_override = t_base + 520000000ULL;
        cc_menu_changed(seconds_id, 0.0, NULL);
        run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
        memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
        CHECK(config.seconds == 0 &&
              fabsf(current_decay.minimum - CC_MIN_TEMPLATE_DECAY_S) < 1e-4f &&
              fabsf(current_decay.maximum - CC_MIN_TEMPLATE_DECAY_S) < 1e-4f,
              "explicit MOM slider DelaySeconds=0 clamps HealthComponentData+0x541C to >=4.0s (never 0.0f!)");
        setup_corpse_in_queue(0x621u, 0x622u, 2u, 1u);
        unsigned before_zero_mom = g_mock_remove_calls;
        for (int step = 0; step < 13; ++step) { /* 13 * 0.25s = 3.25s < 3.5s */
            factory_credit = 4.0f;
            cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
        }
        CHECK(fabsf(s_effective_delay_s - CC_MIN_PHASE2_SETTLE_S) < 1e-4f && g_mock_remove_calls == before_zero_mom,
              "explicit MOM slider DelaySeconds=0 enforces >=3.5s Phase-2 ragdoll settle floor (0 frame-1 pop-outs)");
        for (int step = 0; step < 4; ++step) { /* +1.0s -> 4.25s >= 3.5s */
            factory_credit = 4.0f;
            cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
        }
        CHECK(g_mock_remove_calls >= before_zero_mom + 1u && g_last_removed_entity == 0x622u,
              "explicit MOM slider DelaySeconds=0 reaps cleanly after 3.5s ragdoll settle floor");
        cc_menu_changed(seconds_id, (double)CC_DEFAULT_NATURAL_DECAY_S, NULL);
        g_session_menu_edit_mtime = 0ULL;
    }

    /* Explicit turbo=true (with unset delay) NEVER shortens Tier 0 (<= 75% occupancy stays at 20.0s)! */
    g_corpse_explicit_delay = -1;
    g_corpse_turbo_reaper = 1;
    setup_corpse_in_queue(0x611u, 0x612u, 2u, 1u);
    factory_credit = 8.f;
    cc_factory_update((uintptr_t)g_fake_queue, 0.016f);
    CHECK(cc_turbo_reaper_active() == 1 && s_active_reaper_tier == 0u &&
          fabsf(s_effective_delay_s - CC_THEATER_NATURAL_DECAY_S) < 1e-4f &&
          removal_budget == 4u,
          "cc_turbo_reaper_active() NEVER shortens Tier 0 delay (remains full 20.0s at <=75% EM occupancy)");

    CHECK(CC_COUNT(cc_owned_aliases) == 36u, "all 36 Chaos v34 aliases included");
    for (unsigned i = 0; i < CC_COUNT(cc_owned_aliases); ++i)
        CHECK(cc_factory_resource(cc_owned_aliases[i]), "owned Chaos corpse resource accepted");
    CHECK(CC_COUNT(cc_supplementary_heavy_wrecks) == 12u, "all 12 missing heavy Hulk/Charger/Impaler hashes included");
    for (unsigned i = 0; i < CC_COUNT(cc_supplementary_heavy_wrecks); ++i)
        CHECK(cc_factory_resource(cc_supplementary_heavy_wrecks[i]), "supplementary heavy Hulk/Charger/Impaler resource accepted");
    CHECK(!cc_factory_resource(UINT64_C(0x123456789abcdef0)), "unrecognized resources rejected");
    /* Verify actual Phase-2 wreck reaping of an Automaton Hulk (0x96ba14c9ebb49ce1) without template ownership */
    {
        setup_corpse_in_queue(0x631u, 0x632u, 2u, 1u);
        uint64_t hulk_res = UINT64_C(0x96ba14c9ebb49ce1);
        memcpy(g_fake_registry + 0xF32F18u + 24u * 3u, &hulk_res, 8u);
        unsigned before_hulk = g_mock_remove_calls;
        for (int step = 0; step < 84; ++step) { /* 21.0s >= 20.0s */
            cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
        }
        CHECK(g_mock_remove_calls >= before_hulk + 1u && g_last_removed_entity == 0x632u,
              "Automaton Hulk (cha_lieutenant_base) Phase-2 wreck reaps symmetrically after 20.0s");
    }
    g_corpse_turbo_reaper = 0;

    /* Verify exact >75% 4,096-slot EntityManager pressure step-down curve in Clone Wars D12 (Tier 0 -> 1 -> 2 -> 3 -> Critical) + per-tick throttle */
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
            { 1500u, 200u, 0u, CC_THEATER_NATURAL_DECAY_S, 4u  }, /* Tonight's D12 co-op peak (~36.6%): Tier 0, 20.0s */
            { 3071u, 449u, 0u, CC_THEATER_NATURAL_DECAY_S, 4u  }, /* 74.98% occupancy (< 3,072/4,096) & 449 wrecks: Tier 0, 20.0s! */
            { 3072u, 100u, 1u, 10.0f,                      4u  }, /* Exact 75.00% occupancy (3,072/4,096): Tier 1, 10.0s */
            { 1200u, 450u, 1u, 10.0f,                      4u  }, /* Tier 1 by tracked_corpses >= 450: 10.0s */
            { 3357u, 100u, 1u, 10.0f,                      4u  }, /* Just below 82% (3,357/4,096): still Tier 1, 10.0s */
            { 3358u, 100u, 2u, 6.0f,                       6u  }, /* Exact 82.0% (3,358/4,096): Tier 2, 6.0s */
            { 1200u, 650u, 2u, 6.0f,                       6u  }, /* Tier 2 by tracked_corpses >= 650: 6.0s */
            { 3603u, 100u, 2u, 6.0f,                       6u  }, /* Just below 88% (3,603/4,096): still Tier 2, 6.0s */
            { 3604u, 100u, 3u, CC_MIN_PHASE2_SETTLE_S,     10u }, /* Exact 88.0% (3,604/4,096): Tier 3, 3.5s floor */
            { 1200u, 850u, 3u, CC_MIN_PHASE2_SETTLE_S,     10u }, /* Tier 3 by tracked_corpses >= 850: 3.5s floor */
            { 3810u, 100u, 3u, CC_MIN_PHASE2_SETTLE_S,     10u }, /* em_free = 286 (7.0%): still Tier 3, 3.5s */
            { 3811u, 100u, 3u, CC_CRITICAL_MIN_SETTLE_S,   12u }, /* em_free = 285 < 286 (>93%): Critical 1.75s floor, NEVER 0.0s! */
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
                  "Clone Wars 4,096-EM >75% pressure curve matches expected tier, delay, and throttled per-tick budget");
        }

        /* Also verify explicit turbo=1 assists Tier 1 (>75% occupancy: 10.0s -> 6.0s, budget 4 -> 8) without dropping below 6.0s */
        {
            g_corpse_turbo_reaper = 1;
            setup_corpse_in_queue(0x670u, 0x770u, 2u, 1u);
            uint32_t w100 = 100u;
            memcpy(g_fake_queue + 0x818u, &w100, 4u);
            memcpy(cw_arena, g_fake_registry, sizeof g_fake_registry);
            memset(cw_arena + (size_t)g_mock_reloc_em_offset, 0, 4096u * 24u);
            for (uint32_t ei = 0; ei < 3072u; ++ei) {
                uint8_t* d = cw_arena + (size_t)g_mock_reloc_em_offset + (size_t)ei * 24u;
                uint64_t res = cc_targets[0].resource;
                uint32_t eid = 0x30000u + ei;
                memcpy(d + 0u, &res, 8u);
                memcpy(d + 8u, &eid, 4u);
            }
            factory_credit = 8.0f;
            cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
            CHECK(s_active_reaper_tier == 1u && fabsf(s_effective_delay_s - 6.0f) < 1e-4f && removal_budget == 8u,
                  "explicit turbo=1 assists Tier 1 (>75% EM) to 6.0s and budget=8");
            g_corpse_turbo_reaper = 0;
        }

        /* Verify per-tick removal throttle: 16 aged corpses ready in Tier 1 removes <= 4 in one tick (never 16/tick spikes!) */
        setup_corpse_in_queue(0x680u, 0x780u, 2u, 1u);
        memset(g_fake_queue + 0x18u, 0, 32u * 64u);
        uint32_t tw = 450u;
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
        for (int step = 0; step < 42; ++step) { /* Age 10.5s >= 10.0s */
            factory_credit = 0.0f;
            cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
        }
        unsigned before_throttle = g_mock_remove_calls;
        factory_credit = 100.0f;
        cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
        unsigned removed_one_tick = g_mock_remove_calls - before_throttle;
        CHECK(removed_one_tick == 4u && removed_one_tick <= 4u, "Tier1 without turbo preserves hard4 cap within shared256op budget");

        /* Valid repeated rows must not multiply SDK authority calls. */
        for (unsigned k=1; k<2048; ++k)
            memcpy(g_fake_queue+0x820u+64u*k, g_fake_queue+0x820u, 64u);
        unsigned small_calls=0;
        for (unsigned count=32; count<=2048; count*=64) {
            session_calls=0;
            removal_budget=0;
            factory_reads_left=2048;
            ++factory_stamp;
            CHECK(cc_factory_scan((uintptr_t)g_fake_registry,(uintptr_t)g_fake_queue,count,0.f,10.f),
                  "zero-budget density scan succeeded");
            if (count==32) small_calls=session_calls;
            CHECK(session_calls==small_calls && session_calls<=1, "zero-budget authority queries independent of row count");
        }

        /* Verify Pass 1 / Pass 2 Oldest-First + Off-Screen/Far (>35m) Priority & <28m View-Cone Near-Player Shield:
         * Given a 10.5s corpse at cursor+0 (8m in front of player) and a 21.0s corpse at cursor+500 (45m behind player)
         * at Tier 1 (wrecks=560 >= 450, budget=1), the 21.0s distant corpse is reaped and the 10.5s near-player corpse is preserved! */
        {
            setup_corpse_in_queue(0x690u, 0x790u, 2u, 1u);
            memset(g_fake_queue + 0x18u, 0, 32u * 64u);
            uint32_t w560 = 560u;
            memcpy(g_fake_queue + 0x818u, &w560, 4u);
            memcpy(cw_arena, g_fake_registry, sizeof g_fake_registry);
            memset(cw_arena + (size_t)g_mock_reloc_em_offset, 0, 4096u * 24u);

            /* Avatar entity 0x777u with network ID 0x11u in EM slot 10 */
            const uint32_t kAvatarEid = 0x777u, kAvatarNet = 0x11u;
            {
                uint8_t* ad = cw_arena + (size_t)g_mock_reloc_em_offset + 10u * 24u;
                uint64_t ares = UINT64_C(0x4D1C334D294DFA97);
                uint32_t aunit = 0x700u;
                memcpy(ad + 0u, &ares, 8u);
                memcpy(ad + 8u, &kAvatarEid, 4u);
                memcpy(ad + 12u, &aunit, 4u);
                memcpy(ad + 16u, &kAvatarNet, 4u);
                ad[20] = 1u;
            }
            /* Near-player corpse at wreck row 0 (cursor+0 when factory_cursor=32): unit=0xD01, entity=0xE01 */
            const uint32_t kNearUid = 0xD01u, kNearEid = 0xE01u;
            /* Far/behind corpse at wreck row 500 (cursor+500): unit=0xD02, entity=0xE02 */
            const uint32_t kFarUid = 0xD02u, kFarEid = 0xE02u;
            /* Second far corpse (11.0s old at +50m ahead, >35m) at wreck row 520: unit=0xD03, entity=0xE03 */
            const uint32_t kFar2Uid = 0xD03u, kFar2Eid = 0xE03u;
            const uint32_t uids[3] = { kNearUid, kFarUid, kFar2Uid };
            const uint32_t eids[3] = { kNearEid, kFarEid, kFar2Eid };
            for (int c = 0; c < 3; ++c) {
                uint8_t* d = cw_arena + (size_t)g_mock_reloc_em_offset + (size_t)(30 + c) * 24u;
                uint64_t res = cc_targets[0].resource;
                memcpy(d + 0u, &res, 8u);
                memcpy(d + 8u, &eids[c], 4u);
                memcpy(d + 12u, &uids[c], 4u);
                d[20] = 1u;
            }
            /* Age corpses cleanly with native_remove_entity paused so pending_bits stays untouched until eviction test! */
            native_remove_entity = NULL;
            /* Seed kFarEid first for 10.5s so when kNearEid spawns it will be 21.5s vs 10.5s! */
            {
                uint32_t kind = 2u; float rem = 40.0f;
                uint8_t* r_far = g_fake_queue + 0x820u + 500u * 64u;
                memcpy(r_far + 0u, &kFarUid, 4u);
                memcpy(r_far + 4u, &kFarEid, 4u);
                memcpy(r_far + 8u, &kind, 4u);
                memcpy(r_far + 12u, &rem, 4u);
            }
            for (int step = 0; step < 42; ++step) { /* 10.5s head start for kFarEid */
                cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
            }
            /* Add kFar2Eid (0.5s older than kNearEid -> 11.0s) and kNearEid (10.5s) */
            {
                uint32_t kind = 2u; float rem = 40.0f;
                uint8_t* r_far2 = g_fake_queue + 0x820u + 520u * 64u;
                memcpy(r_far2 + 0u, &kFar2Uid, 4u);
                memcpy(r_far2 + 4u, &kFar2Eid, 4u);
                memcpy(r_far2 + 8u, &kind, 4u);
                memcpy(r_far2 + 12u, &rem, 4u);
                for (int step = 0; step < 2; ++step) {
                    cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
                }
                uint8_t* r_near = g_fake_queue + 0x820u + 0u * 64u;
                memcpy(r_near + 0u, &kNearUid, 4u);
                memcpy(r_near + 4u, &kNearEid, 4u);
                memcpy(r_near + 8u, &kind, 4u);
                memcpy(r_near + 12u, &rem, 4u);
                for (int step = 0; step < 42; ++step) { /* kNear=10.5s, kFar2=11.0s, kFar=21.5s */
                    cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
                }
            }
            native_remove_entity = mock_remove_entity;

            /* Populate PlayerManager (1 player at (0,0,0) looking +Y, q=(0,0,0,1)) and TransformManager */
            memset(g_fake_player_mgr, 0, sizeof g_fake_player_mgr);
            memset(g_fake_transform_mgr, 0, sizeof g_fake_transform_mgr);
            memset(g_fake_tm_records, 0, sizeof g_fake_tm_records);
            for (unsigned bi = 0; bi < 64u; ++bi) {
                g_fake_tm_buckets[bi][0] = UINT32_MAX;
                g_fake_tm_buckets[bi][1] = UINT32_MAX;
            }
            uint32_t pcount = 1u, plife = 3u;
            memcpy(g_fake_player_mgr + 0x84u, &pcount, 4u);
            memcpy(g_fake_player_mgr + 0x2E0u, &plife, 4u);
            memcpy(g_fake_player_mgr + 0x3A8u, &kAvatarNet, 4u);

            uintptr_t tm_bptr = (uintptr_t)g_fake_tm_buckets;
            uint32_t tm_cap = 16u, tm_bcap = 64u, tm_empty = UINT32_MAX, tm_mult = 1u;
            uintptr_t tm_dptr = (uintptr_t)g_fake_tm_records;
            memcpy(g_fake_transform_mgr + 0x40u, &tm_bptr, 8u);
            memcpy(g_fake_transform_mgr + 0x48u, &tm_bcap, 4u);
            memcpy(g_fake_transform_mgr + 0x4Cu, &tm_empty, 4u);
            memcpy(g_fake_transform_mgr + 0x50u, &tm_mult, 4u);
            memcpy(g_fake_transform_mgr + 0x68u, &tm_dptr, 8u);
            (void)tm_cap;

            const uint32_t tm_ents[4] = { kAvatarEid, kNearEid, kFarEid, kFar2Eid };
            const float tm_poses[4][7] = {
                { 0.f, 0.f, 0.f, 1.f,  0.f,   0.f, 0.f }, /* Player at origin looking +Y */
                { 0.f, 0.f, 0.f, 1.f,  0.f,   8.f, 0.f }, /* Near corpse: 8m in front of player (<28m cone!) */
                { 0.f, 0.f, 0.f, 1.f,  0.f, -45.f, 0.f }, /* Far corpse: 45m behind player */
                { 0.f, 0.f, 0.f, 1.f,  0.f,  50.f, 0.f }, /* Second far corpse: 50m ahead (>35m far!) */
            };
            for (uint32_t ti = 0; ti < 4u; ++ti) {
                uint32_t bs = tm_ents[ti] & 63u;
                while (g_fake_tm_buckets[bs][0] != UINT32_MAX) bs = (bs + 1u) & 63u;
                g_fake_tm_buckets[bs][0] = tm_ents[ti];
                g_fake_tm_buckets[bs][1] = ti;
                memcpy(g_fake_tm_records + (size_t)ti * 0x308u + 0x2D0u, tm_poses[ti], sizeof tm_poses[ti]);
            }
            g_mock_spatial_enabled = 1;

            /* Point factory_cursor right at wreck row 0 (kNearEid!) and restrict budget to 1 */
            factory_cursor = 32u;
            unsigned before_prio = g_mock_remove_calls;
            factory_credit = 1.0f;
            cc_factory_update((uintptr_t)g_fake_queue, 0.0f);
            CHECK(g_mock_remove_calls == before_prio + 1u && g_last_removed_entity == kFarEid,
                  "Tier 1 (budget=1) reaps 21.5s corpse 45m behind player at cursor+500 while preserving 10.5s corpse 8m in front at cursor+0");

            /* Clear reaped kFarEid row; now with budget=4, kFar2Eid (11.0s, 50m >35m) is reaped while kNearEid (10.5s, 8m <28m cone) is STILL shielded! */
            memset(g_fake_queue + 0x820u + 500u * 64u, 0, 64u);
            factory_cursor = 32u;
            factory_credit = 4.0f;
            cc_factory_update((uintptr_t)g_fake_queue, 0.0f);
            CHECK(g_mock_remove_calls == before_prio + 2u && g_last_removed_entity == kFar2Eid,
                  "Tier 1 <28m forward view-cone shield preserves 10.5s near-player corpse even with spare budget=4 while reaping 50m corpse");

            uint32_t w850 = 850u;
            memcpy(g_fake_queue + 0x818u, &w850, 4u);
            CcFactoryLife *far2 = cc_factory_life(kFar2Uid, kFar2Eid);
            far2->retry_at = 0.f;
            far2->requested = 0;
            far2->last_request = -1000.f;
            factory_credit = 4.f;
            cc_factory_update((uintptr_t)g_fake_queue, 0.f);
            CHECK(s_active_reaper_tier == 3u && g_mock_remove_calls == before_prio + 3u &&
                  g_last_removed_entity == kFar2Eid, "Tier 3 shields near corpse while a far candidate exists");
            memcpy(g_fake_queue + 0x818u, &w560, 4u);

            /* Also verify pure age-order fallback when PlayerManager/TransformManager are unavailable (g_mock_spatial_enabled = 0):
             * Re-add a 22.0s corpse at cursor+510 vs kNearEid (10.5s) at cursor+0 -> pure age order STILL reaps cursor+510 first! */
            g_mock_spatial_enabled = 0;
            {
                const uint32_t kOldUid = 0xD04u, kOldEid = 0xE04u;
                uint8_t* d = cw_arena + (size_t)g_mock_reloc_em_offset + 34u * 24u;
                uint64_t res = cc_targets[0].resource;
                memcpy(d + 0u, &res, 8u);
                memcpy(d + 8u, &kOldEid, 4u);
                memcpy(d + 12u, &kOldUid, 4u);
                d[20] = 1u;
                memset(g_fake_queue + 0x820u + 520u * 64u, 0, 64u);
                uint32_t kind = 2u; float rem = 40.0f;
                uint8_t* r_old = g_fake_queue + 0x820u + 510u * 64u;
                memcpy(r_old + 0u, &kOldUid, 4u);
                memcpy(r_old + 4u, &kOldEid, 4u);
                memcpy(r_old + 8u, &kind, 4u);
                memcpy(r_old + 12u, &rem, 4u);
                native_remove_entity = NULL;
                cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
                CcFactoryLife* old_life = cc_factory_life(kOldUid, kOldEid);
                if (old_life) old_life->elapsed = 22.0f;
                native_remove_entity = mock_remove_entity;
                factory_cursor = 32u;
                factory_credit = 1.0f;
                unsigned before_fallback = g_mock_remove_calls;
                cc_factory_update((uintptr_t)g_fake_queue, 0.0f);
                CHECK(g_mock_remove_calls == before_fallback + 1u && g_last_removed_entity == kOldEid,
                      "Pass 2 fails open cleanly to pure oldest-first eviction when PlayerManager/TransformManager are unavailable");
            }
        }

        /* Wave A Audit P2 regression: >150 simultaneous due corpses (180 due corpses: 179 near-player <28m in-cone
         * + 1 far corpse >35m behind player) must NOT exhaust CC_SPATIAL_READS_MAX (1024), must populate has_pos=1
         * across all 180 due corpses on frame 1 (cached tm+0x40 header), must preserve all 179 near-player corpses
         * despite spare budget=4, and must extend settled (>=5.0s) pos_next_read to 3.0s! */
        {
            const unsigned kNearBatch = 179u;
            const unsigned kTotalDue = kNearBatch + 1u; /* 180 > 150 due corpses */
            const uint32_t kAvatarEid2 = 0x778u, kAvatarNet2 = 0x12u;
            const uint32_t kLoneFarUid = 0x5900u, kLoneFarEid = 0x6900u;

            setup_corpse_in_queue(0x699u, 0x799u, 2u, 1u);
            cc_clear_factory_lives();
            memset(g_fake_queue + 0x18u, 0, 32u * 64u);
            memset(g_fake_queue + 0x820u, 0, 600u * 64u);
            uint32_t w560 = 560u;
            memcpy(g_fake_queue + 0x818u, &w560, 4u);
            memcpy(cw_arena, g_fake_registry, sizeof g_fake_registry);
            memset(cw_arena + (size_t)g_mock_reloc_em_offset, 0, 4096u * 24u);

            /* Avatar in EM slot 5 */
            {
                uint8_t* ad = cw_arena + (size_t)g_mock_reloc_em_offset + 5u * 24u;
                uint64_t ares = UINT64_C(0x4D1C334D294DFA97);
                uint32_t aunit = 0x701u;
                memcpy(ad + 0u, &ares, 8u);
                memcpy(ad + 8u, &kAvatarEid2, 4u);
                memcpy(ad + 12u, &aunit, 4u);
                memcpy(ad + 16u, &kAvatarNet2, 4u);
                ad[20] = 1u;
            }

            memset(g_fake_player_mgr, 0, sizeof g_fake_player_mgr);
            memset(g_fake_transform_mgr, 0, sizeof g_fake_transform_mgr);
            memset(g_fake_tm_records, 0, sizeof g_fake_tm_records);
            for (unsigned bi = 0; bi < 512u; ++bi) {
                g_fake_tm_buckets[bi][0] = UINT32_MAX;
                g_fake_tm_buckets[bi][1] = UINT32_MAX;
            }
            uint32_t pcount = 1u, plife = 3u;
            memcpy(g_fake_player_mgr + 0x84u, &pcount, 4u);
            memcpy(g_fake_player_mgr + 0x2E0u, &plife, 4u);
            memcpy(g_fake_player_mgr + 0x3A8u, &kAvatarNet2, 4u);

            uintptr_t tm_bptr = (uintptr_t)g_fake_tm_buckets;
            uint32_t tm_bcap = 512u, tm_empty = UINT32_MAX, tm_mult = 2654435761u;
            uintptr_t tm_dptr = (uintptr_t)g_fake_tm_records;
            memcpy(g_fake_transform_mgr + 0x40u, &tm_bptr, 8u);
            memcpy(g_fake_transform_mgr + 0x48u, &tm_bcap, 4u);
            memcpy(g_fake_transform_mgr + 0x4Cu, &tm_empty, 4u);
            memcpy(g_fake_transform_mgr + 0x50u, &tm_mult, 4u);
            memcpy(g_fake_transform_mgr + 0x68u, &tm_dptr, 8u);

            /* Insert avatar at tm_data[0] (origin, looking +Y) */
            {
                float apose[7] = { 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f };
                uint32_t bs = (kAvatarEid2 * tm_mult) & 511u;
                while (g_fake_tm_buckets[bs][0] != UINT32_MAX) bs = (bs + 1u) & 511u;
                g_fake_tm_buckets[bs][0] = kAvatarEid2;
                g_fake_tm_buckets[bs][1] = 0u;
                memcpy(g_fake_tm_records + 0u * 0x308u + 0x2D0u, apose, sizeof apose);
            }

            /* 179 near-player corpses (8..18m in front of player along +Y, all <28m in view cone!) */
            for (unsigned ni = 0; ni < kNearBatch; ++ni) {
                uint32_t uid = 0x5000u + ni;
                uint32_t eid = 0x6000u + ni;
                uint32_t kind = 2u;
                float rem = 40.0f;
                uint8_t* d = cw_arena + (size_t)g_mock_reloc_em_offset + (size_t)(20u + ni) * 24u;
                uint64_t res = cc_targets[0].resource;
                memcpy(d + 0u, &res, 8u);
                memcpy(d + 8u, &eid, 4u);
                memcpy(d + 12u, &uid, 4u);
                d[20] = 1u;
                uint8_t* row = g_fake_queue + 0x820u + (size_t)ni * 64u;
                memcpy(row + 0u, &uid, 4u);
                memcpy(row + 4u, &eid, 4u);
                memcpy(row + 8u, &kind, 4u);
                memcpy(row + 12u, &rem, 4u);

                float npose[7] = { 0.f, 0.f, 0.f, 1.f, 0.f, 8.0f + (float)(ni % 10u), 0.f };
                uint32_t rec_idx = 1u + ni;
                uint32_t bs = (eid * tm_mult) & 511u;
                while (g_fake_tm_buckets[bs][0] != UINT32_MAX) bs = (bs + 1u) & 511u;
                g_fake_tm_buckets[bs][0] = eid;
                g_fake_tm_buckets[bs][1] = rec_idx;
                memcpy(g_fake_tm_records + (size_t)rec_idx * 0x308u + 0x2D0u, npose, sizeof npose);
            }

            /* 1 lone far corpse at slot 179 (55m behind player along -Y) */
            {
                uint32_t kind = 2u; float rem = 40.0f;
                uint8_t* d = cw_arena + (size_t)g_mock_reloc_em_offset + (size_t)(20u + kNearBatch) * 24u;
                uint64_t res = cc_targets[0].resource;
                memcpy(d + 0u, &res, 8u);
                memcpy(d + 8u, &kLoneFarEid, 4u);
                memcpy(d + 12u, &kLoneFarUid, 4u);
                d[20] = 1u;
                uint8_t* row = g_fake_queue + 0x820u + (size_t)kNearBatch * 64u;
                memcpy(row + 0u, &kLoneFarUid, 4u);
                memcpy(row + 4u, &kLoneFarEid, 4u);
                memcpy(row + 8u, &kind, 4u);
                memcpy(row + 12u, &rem, 4u);

                float fpose[7] = { 0.f, 0.f, 0.f, 1.f, 0.f, -55.0f, 0.f };
                uint32_t rec_idx = 1u + kNearBatch;
                uint32_t bs = (kLoneFarEid * tm_mult) & 511u;
                while (g_fake_tm_buckets[bs][0] != UINT32_MAX) bs = (bs + 1u) & 511u;
                g_fake_tm_buckets[bs][0] = kLoneFarEid;
                g_fake_tm_buckets[bs][1] = rec_idx;
                memcpy(g_fake_tm_records + (size_t)rec_idx * 0x308u + 0x2D0u, fpose, sizeof fpose);
            }

            /* Age all 180 corpses to 10.5s (>= Tier 1 10.0s threshold) WITHOUT spatial enabled yet so all 180 start with has_pos=0! */
            g_mock_spatial_enabled = 0;
            native_remove_entity = NULL;
            for (int step = 0; step < 42; ++step) { /* 42 * 0.25s = 10.5s */
                cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
            }

            /* Now enable spatial reads with budget=4: all 180 due corpses must resolve has_pos=1 in ONE tick,
             * ONLY kLoneFarEid (-55m) may be reaped, and all 179 near-player (<28m) corpses stay shielded! */
            g_mock_spatial_enabled = 1;
            native_remove_entity = mock_remove_entity;
            factory_cursor = 32u;
            factory_credit = 4.0f;
            unsigned before_180 = g_mock_remove_calls;
            cc_factory_update((uintptr_t)g_fake_queue, 0.0f);

            unsigned resolved_pos_count = 0u;
            unsigned settled_3s_count = 0u;
            for (unsigned ni = 0; ni < kNearBatch; ++ni) {
                CcFactoryLife* nl = cc_factory_life(0x5000u + ni, 0x6000u + ni);
                if (nl && nl->has_pos) {
                    ++resolved_pos_count;
                    if (nl->pos_next_read >= nl->elapsed + 2.95f) ++settled_3s_count;
                }
            }
            {
                CcFactoryLife* fl = cc_factory_life(kLoneFarUid, kLoneFarEid);
                if (fl && fl->has_pos) ++resolved_pos_count;
            }
            CHECK(resolved_pos_count == kTotalDue && s_spatial_reads_left > 0u,
                  "180 (>150) simultaneous due corpses all resolve TransformManager positions in one tick without exhausting CC_SPATIAL_READS_MAX=1024");
            CHECK(g_mock_remove_calls == before_180 + 1u && g_last_removed_entity == kLoneFarEid,
                  "180 due corpses with budget=4 reaps ONLY the 1 far (-55m) corpse and preserves all 179 near-player (<28m) corpses");
            CHECK(settled_3s_count == kNearBatch,
                  "settled (>=5.0s) corpses extend pos_next_read refresh interval to 3.0s");

            /* Remove kLoneFarEid and re-add 1 new far corpse (+0.25s later -> 10.75s < 13.5s):
             * cached 3.0s settled positions mean almost zero spatial reads are spent on the 179 cached corpses! */
            {
                const uint32_t kFarNextUid = 0x5901u, kFarNextEid = 0x6901u;
                uint32_t kind = 2u; float rem = 40.0f;
                uint8_t* d = cw_arena + (size_t)g_mock_reloc_em_offset + (size_t)(20u + kNearBatch) * 24u;
                uint64_t res = cc_targets[0].resource;
                memcpy(d + 0u, &res, 8u);
                memcpy(d + 8u, &kFarNextEid, 4u);
                memcpy(d + 12u, &kFarNextUid, 4u);
                d[20] = 1u;
                uint8_t* row = g_fake_queue + 0x820u + (size_t)kNearBatch * 64u;
                memcpy(row + 0u, &kFarNextUid, 4u);
                memcpy(row + 4u, &kFarNextEid, 4u);
                memcpy(row + 8u, &kind, 4u);
                memcpy(row + 12u, &rem, 4u);
                float fpose2[7] = { 0.f, 0.f, 0.f, 1.f, 0.f, -60.0f, 0.f };
                uint32_t rec_idx = 1u + kNearBatch;
                uint32_t bs = (kFarNextEid * tm_mult) & 511u;
                while (g_fake_tm_buckets[bs][0] != UINT32_MAX) bs = (bs + 1u) & 511u;
                g_fake_tm_buckets[bs][0] = kFarNextEid;
                g_fake_tm_buckets[bs][1] = rec_idx;
                memcpy(g_fake_tm_records + (size_t)rec_idx * 0x308u + 0x2D0u, fpose2, sizeof fpose2);

                native_remove_entity = NULL;
                cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
                CcFactoryLife* fnl = cc_factory_life(kFarNextUid, kFarNextEid);
                if (fnl) fnl->elapsed = 12.0f;
                native_remove_entity = mock_remove_entity;
                factory_credit = 4.0f;
                cc_factory_update((uintptr_t)g_fake_queue, 0.0f);
                unsigned reads_used = CC_SPATIAL_READS_MAX - s_spatial_reads_left;
                CHECK(reads_used <= 24u && g_mock_remove_calls == before_180 + 2u && g_last_removed_entity == kFarNextEid,
                      "subsequent tick within 3.0s settled cache reuses 179 cached positions in <=24 spatial reads total");
            }
            g_mock_spatial_enabled = 0;
        }

        g_mock_reloc_em_enabled = 0;
        g_fake_registry_override = 0u;
        g_fake_registry_override_size = 0u;
        free(cw_arena);
    }

    /* 7c. Positive corpseDelaySeconds=5 override (>=4.0s template & >=3.5s settle floor) under clone-wars keeps normal 15.0s on D10 and applies 5.0s on D12! */
    CHECK(write_text_with_mtime(
              host_json,
              "{\"format\":1,\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"theaterPreset\":\"clone-wars\",\"corpseDelaySeconds\":5,\"corpseTurboReaper\":true,\"fasterCorpseCleanup\":true}",
              t_base + 600000000ULL),
          "write clone-wars positive corpseDelaySeconds=5 override");
    mock_lg[CD_LG_DIFFICULTY_OFF] = 10u;
    g_next_host_opts_poll = 0;
    run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
    CHECK(fabsf(current_decay.minimum - 15.0f) < 1e-4f && fabsf(current_decay.maximum - 15.0f) < 1e-4f,
          "clone-wars positive corpseDelaySeconds=5 preserves natural 15.0s decay on Difficulty 10");

    mock_lg[CD_LG_DIFFICULTY_OFF] = 12u;
    run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
    CHECK(fabsf(current_decay.minimum - 5.0f) < 1e-4f && fabsf(current_decay.maximum - 5.0f) < 1e-4f,
          "clone-wars positive corpseDelaySeconds=5 applies 5.0s decay on Difficulty 12");
    setup_corpse_in_queue(0x701u, 0x802u, 2u, 1u);
    cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
    CHECK(fabsf(s_effective_delay_s - 5.0f) < 1e-4f,
          "clone-wars positive corpseDelaySeconds=5 sets phase-2 reaper delay to 5.0s on Difficulty 12");

    /* Also verify small positive corpseDelaySeconds=2 clamps to >=4.0s template & >=3.5s Phase-2 settle floor across Tiers 0-3! */
    CHECK(write_text_with_mtime(
              host_json,
              "{\"format\":1,\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"theaterPreset\":\"clone-wars\",\"corpseDelaySeconds\":2,\"corpseTurboReaper\":false,\"fasterCorpseCleanup\":true}",
              t_base + 700000000ULL),
          "write clone-wars corpseDelaySeconds=2 with corpseTurboReaper=false");
    g_next_host_opts_poll = 0;
    run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    memcpy(&current_decay, g_health_record + CC_DECAY_OFFSET, sizeof current_decay);
    CHECK(cc_turbo_reaper_active() == 0 && fabsf(current_decay.minimum - CC_MIN_TEMPLATE_DECAY_S) < 1e-4f,
          "clone-wars corpseDelaySeconds=2 clamps HealthComponentData decay to >=4.0s floor on Difficulty 12");
    cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
    CHECK(s_active_reaper_tier == 0u && fabsf(s_effective_delay_s - CC_MIN_PHASE2_SETTLE_S) < 1e-4f,
          "clone-wars corpseDelaySeconds=2 clamps Tier-0 reaper delay to >=3.5s settle floor on Difficulty 12");

    /* Verify corpseTurboReaper=false + corpseDelaySeconds=5 preserves 5.0s delay across ALL non-critical pressure tiers
     * (Tier 1: wrecks>=450, Tier 2: wrecks>=650, Tier 3: wrecks>=850) while retaining each tier's throttled budget! */
    CHECK(write_text_with_mtime(
              host_json,
              "{\"format\":1,\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"theaterPreset\":\"clone-wars\",\"corpseDelaySeconds\":5,\"corpseTurboReaper\":false,\"fasterCorpseCleanup\":true}",
              t_base + 750000000ULL),
          "write clone-wars corpseDelaySeconds=5 with corpseTurboReaper=false");
    g_next_host_opts_poll = 0;
    run_all_target_sweeps((int)CC_COUNT(cc_targets) + 4);
    {
        uint32_t tier_wrecks[3] = { 450u, 650u, 850u };
        unsigned exp_tiers[3]   = { 1u,   2u,   3u   };
        unsigned exp_budgets[3] = { 4u,   6u,   10u  };
        for (int ti = 0; ti < 3; ++ti) {
            setup_corpse_in_queue(0x710u + (uint32_t)ti, 0x810u + (uint32_t)ti, 2u, 1u);
            memcpy(g_fake_queue + 0x818u, &tier_wrecks[ti], 4u);
            factory_credit = (float)exp_budgets[ti];
            cc_factory_update((uintptr_t)g_fake_queue, 0.25f);
            CHECK(s_active_reaper_tier == exp_tiers[ti] &&
                  fabsf(s_effective_delay_s - 5.0f) < 1e-4f &&
                  removal_budget == exp_budgets[ti],
                  "corpseTurboReaper=false + corpseDelaySeconds=5 preserves 5.0s delay and wreck-threshold tier budget");
        }
        /* Also test >75% EM-occupancy pressure tiers on 2,048-slot EM: 1536 (75%), 1680 (82%), 1803 (88%) */
        uint32_t zero_wrecks = 8u;
        uint32_t tier_entities[3] = { 1536u, 1680u, 1803u };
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
                  fabsf(s_effective_delay_s - 5.0f) < 1e-4f &&
                  removal_budget == exp_budgets[ti],
                  "corpseTurboReaper=false + corpseDelaySeconds=5 preserves 5.0s delay and >75% EM-occupancy tier budget");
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

        /* Enter critical exhaustion (1940 live of 2048 -> em_free < 143 = 7%) with factory_credit = 0 and dt = 0.005s:
         * rising edge seeds 4.0f ONCE; spending credit to 0 then calling dt = 0.0f must NOT refill 4.0f again! */
        setup_corpse_in_queue(0x950u, 0xA50u, 2u, 1u);
        for (uint32_t ei = 20u; ei < 1960u; ++ei) {
            uint8_t* d = g_fake_registry + 0xF32F18u + 24u * ei;
            uint64_t res = cc_targets[0].resource;
            uint32_t eid = 0x45000u + ei;
            memcpy(d + 0u, &res, 8u);
            memcpy(d + 8u, &eid, 4u);
        }
        s_was_critical_exhaustion = 0;
        factory_credit = 0.0f;
        cc_factory_update((uintptr_t)g_fake_queue, 0.005f);
        CHECK(s_was_critical_exhaustion == 1 && fabsf(s_effective_delay_s - CC_CRITICAL_MIN_SETTLE_S) < 1e-4f,
              "critical exhaustion enters 1.75s settle-floor emergency mode on valid snapshot (never 0.0s!)");
        factory_credit = 0.0f;
        cc_factory_update((uintptr_t)g_fake_queue, 0.0f);
        CHECK(fabsf(factory_credit) < 1e-4f && removal_budget == 0u,
              "subsequent dt=0 update in critical exhaustion mints ZERO burst credit (no per-frame floor!)");

        /* Simulate bulk EM snapshot failure: stale critical metrics must clear immediately (no stale 1.75s decay!) */
        g_mock_fail_em_bulk_snapshot = 1;
        cc_factory_update((uintptr_t)g_fake_queue, 0.016f);
        CHECK(s_em_bulk_valid == 0 && s_have_em_metrics == 0 && s_was_critical_exhaustion == 0 &&
              fabsf(s_effective_delay_s - CC_THEATER_NATURAL_DECAY_S) < 1e-4f,
              "failed EM bulk snapshot clears stale critical metrics and restores natural 20.0s persistence");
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

    {
        cc_journal_report(1);
        unsigned reads=journal_reads,writes_before=g_mock_write_calls,removes=g_mock_remove_calls;
        unsigned saved_details=cc_removal_diagnostic_count;
        unsigned saved_events=cc_queue_diagnostics,epoch=cc_journal_epoch;
        cc_removal_diagnostic_count=120u;cc_queue_diagnostics=120u;
        journal_lines=journal_rows=journal_truncated=journal_closes=0;
        CcFactoryLife life={0};life.classified=life.supported=1;life.entity=101;life.unit=201;
        life.checked_kind=1;life.elapsed=1.f;
        uint64_t res=UINT64_MAX;memcpy(life.identity,&res,sizeof res);
        CcHealthSnapshot h={0};h.absent_valid=1;
        CcKillSnapshot kill={0};kill.active=kill.matched=1;
        for(unsigned n=0;n<256u;++n){
            factory_time+=.125;
            cc_observe_queue(&life,"phase");
            cc_observe_queue(&life,"handoff");
            cc_observe_queue(&life,"wrapper");
            cc_observe_queue(&life,"unseen");
            cc_record_removal(life.entity,life.unit,res,2u,20.f,0,1,kill,h,0);
            CHECK(cc_journal.count==5 && cc_journal.rows[(cc_journal.head+4)%CC_JOURNAL_LIMIT].flags==27u,
                  "cached health and kill evidence survives detail saturation");
            cc_journal_pump(0);
            cc_journal_pump(0);
            CHECK(journal_lines==n+1,"ledger paced per update");
        }
        CHECK(journal_rows==1280 && cc_journal.requests==256 && cc_journal.early_unseen==256 &&
              cc_journal.sent==cc_journal.seen && !cc_journal.dropped,"ledger exceeds 120 detail records");
        cc_clear_factory_lives();
        CHECK(cc_journal_epoch==epoch+1 && !cc_journal.seen && journal_closes==1,"tracking reset closes ledger");
        for(unsigned n=0;n<CC_JOURNAL_LIMIT+17u;++n)
            cc_journal_add('P',UINT32_MAX,UINT32_MAX,UINT64_MAX,2,INFINITY,0);
        CHECK(cc_journal.peak==CC_JOURNAL_LIMIT && cc_journal.dropped==17,"overload counted");
        cc_journal_report(1);
        CHECK(journal_closes==2 && !journal_truncated && journal_lines<=264u,"bounded teardown, no truncated records");
        CHECK(reads==journal_reads && writes_before==g_mock_write_calls && removes==g_mock_remove_calls,
              "no game access or removal from diagnostic pumping");
        cc_removal_diagnostic_count=saved_details;cc_queue_diagnostics=saved_events;
    }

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
    CHECK(cc_kill_count==(LONG)CC_KILL_LIMIT && cc_kill_snapshot(9000u).saturated && !cc_kill_snapshot(9000u).matched,"bounded set saturation retains unknown no-event status");
    CHECK(cc_kill_snapshot(1u).matched,"saturation preserves exact previously seen kill evidence");
    cc_kill_active=0;CHECK(strcmp(cc_kill_status(cc_kill_snapshot(1u)),"inactive")==0,"inactive observation distinct from noevent");
    HfApi optional_api={0};optional_api.size=offsetof(HfApi,subscribe);optional_api.log=mock_log;cc_kill_observer_start(&optional_api,self);
    CHECK(!cc_kill_active,"optional unavailable subscription stays inactive without init failure");
    CHECK(g_mock_remove_calls==removals_before_observer_tests,"observer matching/collision/saturation/failure performs zero removal/native calls");
    TestHealthObserver7(&api);
    /* 8. HF_EVENT_SESSION_END disarms cleanly */
    g_on_session_end_cb(fake_mod, HF_EVENT_SESSION_END, NULL);
    CHECK(cc_stopped() == 1, "SESSION_END stops tick & hook observation");
    check_late_callbacks();
    free(mock_ctx);
    free(mock_lg);

    DeleteFileA(host_json);
    printf("corpse_cleanup_test: %u checks, %u failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}

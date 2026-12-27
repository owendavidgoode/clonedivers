#include <windows.h>
/* Record releases instead of freeing a foreign or repeated address. */
static void* list_allocations[48];
static unsigned list_allocated, list_released[48], list_unknown;
static int list_recording;
static void* ListFixtureAlloc(HANDLE heap, DWORD flags, SIZE_T size)
{
    if (!list_recording) return HeapAlloc(heap, flags, size);
    if (list_allocated >= sizeof list_allocations / sizeof list_allocations[0] ||
        flags != HEAP_GENERATE_EXCEPTIONS) abort();
    return list_allocations[list_allocated++] = HeapAlloc(heap, flags, size);
}
static BOOL ListFixtureFree(HANDLE heap, DWORD flags, void* block)
{
    if (!list_recording) return HeapFree(heap, flags, block);
    for (unsigned i = 0; i < list_allocated; ++i) {
        if (list_allocations[i] == block) { ++list_released[i]; return TRUE; }
    }
    ++list_unknown;
    return FALSE;
}
/* Count direct scans by the production caller without changing the pool. */
#include "hellforge_mod.h"
#include "../src/owned_aliases.h"
static unsigned full_scans38,family_scans38,descriptor_checks38;
static int DescriptorFamily38(const CdAliasPool* pool,uint64_t resource){
 ++descriptor_checks38;return CdAliasFamily(pool,resource);
}
static unsigned FullCount38(const CdAliasPool* pool,unsigned out[3]){
 ++full_scans38;return CdAliasD12Counts(pool,out);
}
static unsigned FamilyCount38(const CdAliasPool* pool,int f){
 ++family_scans38;return CdAliasKnown(pool,f);
}
#define CdAliasD12Counts FullCount38
#define CdAliasKnown FamilyCount38
#define CdAliasFamily DescriptorFamily38
#define CHAOS_LIST_FIXTURE 1
#define HeapAlloc ListFixtureAlloc
#define HeapFree ListFixtureFree
/* Every real init mixes its process token into the PRNG. Give isolated
 * fixtures a stable token, including on hot reload and co-op reinit. */
#define GetCurrentProcessId() ((DWORD)25480u)
static ULONGLONG mock_status_ms;
static ULONGLONG FixtureTickCount(void) { return mock_status_ms ? mock_status_ms : GetTickCount64(); }
#define GetTickCount64() FixtureTickCount()
#include "../src/chaos_invasions.c"
#undef GetTickCount64
#undef GetCurrentProcessId
#undef CdAliasKnown
#undef CdAliasD12Counts
#undef CdAliasFamily
#undef HeapFree
#undef HeapAlloc
#undef CHAOS_LIST_FIXTURE
#include <stdarg.h>
static const HfApi* ownership_test_api;
static void Ratio41View(int a,int b,int c);

static unsigned checks, subscriptions, ticks, fail_subscription, skipped_logs, fallback_logs, landing_logs, preload_ready_logs;
static unsigned normal_population_logs;
static unsigned journal_lines, journal_truncated, journal_total, journal_rows;
static unsigned trace_birth_logs, trace_queue_logs, trace_prune_logs, trace_overflow_logs, trace_summary_logs;
static unsigned trace_read_calls;
static char last_trace_log[768];
static unsigned preload_deferred_logs, g_pkg_request_calls, g_pkg_requested_items, g_lookup_pkg_calls;
static unsigned g_pkg_release_calls, g_pkg_released_items, g_pkg_double_free_errors;
static unsigned g_remove_entity_calls, g_req_entity_spawn_calls;
static unsigned g_load_package_calls, g_rearm_logs;
static int g_mock_fail_entity_spawn = 0;
static int g_mock_return_roster_entities = 0;
static int g_mock_null_roster_remaining = 0;
static int g_mock_roster_eid_variant = 0;
static int g_mock_roster_emit_sync_callback;
static unsigned g_mock_roster_entity_count = 0u;
static uint8_t g_mock_roster_slots[64][24];
static HfListener g_mock_on_mission_end = NULL;
static HfListener g_mock_on_alias_kill = NULL;
static uint32_t g_last_removed_entity, g_last_spawned_entity;
static uint64_t g_last_spawned_resource;
static float g_last_spawned_pose[3];
static unsigned g_atte_spawn_seen, g_gunship_spawn_seen;
static unsigned spawn_logs, spawn_summary_logs, spawn_unmapped_logs, transport_spawn_logs, wave_complete_logs, wave_timeout_logs;
static unsigned orbital_no_living_pre, orbital_no_living_post, orbital_handoff;
static unsigned air_run_logs, gunship_spawn_logs, skybox_orbital_logs;
static int VisualMockAdd(HfMod *m,const HfScreen *s){(void)m;(void)s;return 1;}
static void VisualMockShow(HfMod*m,int id,int on){(void)m;(void)id;(void)on;}
static unsigned beacon_spawn_logs, beacon_intercept_logs, beacon_refused_logs, beacon_hook_live_logs, chaos_init_0551_logs;
static unsigned g_mock_orig_activate_calls = 0u, g_mock_chained_activate_calls = 0u, g_mock_hook_install_calls = 0u;
static int g_mock_fail_hook_install = 0, g_mock_defer_hook_install = 0;
static void** g_mock_deferred_original_slot = NULL;
static HfFn_ActivateStratagemBeacon g_mock_installed_beacon_detour = NULL;
static void* g_last_activate_mgr = NULL;
static void* g_last_activate_rec = NULL;
static int32_t g_last_activate_elem = 0;
static uint32_t g_last_activate_thrower = 0u, g_last_activate_type = 0u;
static const float* g_last_activate_pos = NULL;
static uint64_t g_last_activate_s[4] = {0};
static unsigned air_payload_wait_logs, air_payload_ok_logs, air_payload_expired_logs;
static unsigned peer_observe_logs, host_migration_logs, peer_leave_logs;
static unsigned peer_channel_refusals;
static unsigned role = HF_SESSION_SOLO, game_state = HF_STATE_MISSION;
static char fixture[1800];
static uint32_t g_mock_dead_entities[64];
static int g_mock_dead_count = 0;
static int g_mock_auth_deny_entity = 0;
static uint8_t g_mock_local_user_mem[0xC000];
static uint64_t g_mock_last_send_to = 0;
static uint32_t g_mock_send_calls = 0;
static uint32_t g_mock_air_refusals;
static uint8_t g_mock_last_send_buf[256];
static uint32_t g_mock_last_send_bytes = 0;
static int g_mock_share_has_row = 0;
static uint64_t g_mock_share_key = 0;
static uint8_t g_mock_share_val[64];
static uint32_t g_mock_share_bytes = 0;

#define CHECK(x) do { ++checks; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

/* ---- Mocked SDK & Synthetic World Fixtures --------------------------------------------------------------------- */

static int g_mock_fail_em_bulk_read = 0;
static int g_mock_fail_write_countdown = -1;
static uintptr_t g_mock_corrupt_readback_addr = 0u;
static int g_mock_corrupt_readback_once = 0;
static int g_mock_fail_all_writes_after_readback = 0;
static int g_mock_writing_active = 0;
static unsigned g_mock_write_calls_seen = 0;
static char g_mock_logs_dir[1700] = {0};
static HfEventCallback g_mock_on_game_loaded = NULL;
static HfEventCallback g_mock_on_entities_ready = NULL;
static HfEventCallback g_mock_on_session_end = NULL;
static uintptr_t g_mock_fail_read_addr = 0u;
static int g_mock_fail_read_countdown = -1;
static unsigned ref_failures;

static int MockRead(uintptr_t address, void* buffer, size_t size)
{
    ++trace_read_calls;
    if (!address || !buffer) return 1;
    if (g_mock_fail_read_addr != 0u && address == g_mock_fail_read_addr && g_mock_fail_read_countdown >= 0) {
        if (g_mock_fail_read_countdown == 0) {++ref_failures;return 1;}
        --g_mock_fail_read_countdown;
    }
    if (g_mock_fail_em_bulk_read &&
        (size == UK_EM_DESCRIPTOR_CAP * UK_EM_DESCRIPTOR_STRIDE ||
         size == UK_EM_MAX_DESCRIPTOR_CAP * UK_EM_DESCRIPTOR_STRIDE)) return 1;
    memcpy(buffer, (const void*)address, size);
    if (g_mock_corrupt_readback_once == 1 && address == g_mock_corrupt_readback_addr && size > 0u) {
        ((uint8_t*)buffer)[0] ^= 0xFFu;
        g_mock_corrupt_readback_once = 0;
        if (g_mock_fail_all_writes_after_readback) g_mock_writing_active = -1;
    }
    return 0;
}

static int MockReadCode(uintptr_t address, void* buffer, size_t size)
{
    return MockRead(address, buffer, size);
}

static int MockWrite(uintptr_t address, const void* data, size_t size)
{
    if (!address || !data) return 1;
    ++g_mock_write_calls_seen;
    if (g_mock_writing_active < 0) return 1;
    if (g_mock_fail_write_countdown >= 0) {
        if (g_mock_fail_write_countdown == 0) {
            g_mock_fail_write_countdown = -1;
            return 1;
        }
        --g_mock_fail_write_countdown;
    }
    memcpy((void*)address, data, size);
    if (g_mock_corrupt_readback_addr && address == g_mock_corrupt_readback_addr && g_mock_corrupt_readback_once == 2) {
        /* Arm one-shot readback mismatch strictly AFTER bytes were mutated in memory! */
        g_mock_corrupt_readback_once = 1;
    }
    return 0;
}

static unsigned receipt_denials;
static char receipt_failure[160];
static const char* MockLogsFolder(HfMod* m)
{
    (void)m;
    return g_mock_logs_dir[0] ? g_mock_logs_dir : NULL;
}

static const char* Build(void) { return "25480438"; }
static const char* Folder(HfMod* m) { (void)m; return fixture; }
static void Session(HfMod* m, HfSession* s) { (void)m; memset(s, 0, sizeof *s); s->role = role; }
static int reenter_state, reset_gate_open;
static unsigned GameState(HfMod* m) {
    (void)m;
    if (reenter_state) {
        reenter_state=0;
        reset_gate_open=ReadyPhase();
        OnMissionEnd(self,NULL,NULL);
    }
    return game_state;
}

static char geometry_open[256];
static unsigned geometry_calls;
static unsigned attach_skip64;
static void Log(HfMod* m, const char* format, ...)
{
    (void)m;
    char buf[512];
    va_list ap;
    va_start(ap, format);
    vsnprintf(buf, sizeof buf, format, ap);
    va_end(ap);
    if (strstr(buf,"CHAOS_BREACH_OPEN:")) {
        ++geometry_calls;
        snprintf(geometry_open,sizeof geometry_open,"%s",buf);
    }
    if (strstr(buf,"CHAOS_BREACH_ATTACH_SKIP:")) ++attach_skip64;
    if (strstr(buf,"CHAOS_LEDGER:")) {
        ++journal_lines;
        if(buf[strlen(buf)-1]!='|')++journal_truncated;
        for(char* p=buf;*p;++p)if(*p=='|')++journal_rows;
    }
    if(strstr(buf,"CHAOS_LEDGER_TOTAL:"))++journal_total;
    if (strstr(buf,"CHAOS_TRACE_")) { strncpy(last_trace_log,buf,sizeof last_trace_log-1); last_trace_log[sizeof last_trace_log-1]=0; }
    if (strstr(buf,"CHAOS_TRACE_BIRTH:")) ++trace_birth_logs;
    if (strstr(buf,"CHAOS_TRACE_QUEUE:")) ++trace_queue_logs;
    if (strstr(buf,"CHAOS_TRACE_PRUNE:")) ++trace_prune_logs;
    if (strstr(buf,"CHAOS_TRACE_OVERFLOW:")) ++trace_overflow_logs;
    if (strstr(buf,"CHAOS_TRACE_SUMMARY:")) ++trace_summary_logs;
    if (strstr(buf, "CHAOS_POPULATION_TARGET:")) ++normal_population_logs;
    if (strstr(buf, "CHAOS_SKIP")) ++skipped_logs;
    if (strstr(buf, "CHAOS_TRANSPORT_FALLBACK")) ++fallback_logs;
    if (strstr(buf, "CHAOS_LANDING")) ++landing_logs;
    if (strstr(buf, "CHAOS_PRELOAD_READY")) ++preload_ready_logs;
    if (strstr(buf, "CHAOS_PRELOAD_DEFERRED")) ++preload_deferred_logs;
    if (strstr(buf, "CHAOS_PRELOAD_REARM:")) ++g_rearm_logs;
    if (strstr(buf, "CHAOS_SPAWN:")) ++spawn_logs;
    if (strstr(buf, "CHAOS_SPAWN_SUMMARY:")) ++spawn_summary_logs;
    if (strstr(buf, "CHAOS_SPAWN_UNMAPPED:")) ++spawn_unmapped_logs;
    if (strstr(buf, "CHAOS_TRANSPORT_SPAWN:")) ++transport_spawn_logs;
    if (strstr(buf, "CHAOS_AIR_RUN:")) ++air_run_logs;
    if (strstr(buf, "CHAOS_AIR_PAYLOAD:") && strstr(buf, "outcome=waiting")) ++air_payload_wait_logs;
    if (strstr(buf, "CHAOS_AIR_PAYLOAD:") && strstr(buf, "outcome=requested_not_impact_proof")) ++air_payload_ok_logs;
    if (strstr(buf, "CHAOS_AIR_PAYLOAD_EXPIRED:")) ++air_payload_expired_logs;
    if (strstr(buf, "CHAOS_GUNSHIP_SPAWN:")) ++gunship_spawn_logs;
    if (strstr(buf,"CHAOS_SKYBOX_CANCEL: generation=7 hull=1 ")) {
        if(strstr(buf,"reason=no_living_players stage=pre_fire"))++orbital_no_living_pre;
        if(strstr(buf,"reason=no_living_players stage=post_fire"))++orbital_no_living_post;
        if(strstr(buf,"reason=authority_handoff stage=pre_fire"))++orbital_handoff;
        if(strstr(buf,"reason=upstream_host_changed stage=pre_fire"))++orbital_handoff;
    }
    if (strstr(buf, "CHAOS_SKYBOX_ORBITAL:")) ++skybox_orbital_logs;
    if (strstr(buf, "CHAOS_BEACON_SPAWN:")) ++beacon_spawn_logs;
    if (strstr(buf, "CHAOS_BEACON_INTERCEPT:")) ++beacon_intercept_logs;
    if (strstr(buf, "CHAOS_BEACON_PIN_REFUSED:")) ++beacon_refused_logs;
    if (strstr(buf, "CHAOS_BEACON_HOOK: live=1")) ++beacon_hook_live_logs;
    if (strstr(buf, "CHAOS_INIT: version=0.5.108 ")) ++chaos_init_0551_logs;
    if (strstr(buf, "CHAOS_WAVE_COMPLETE:") && strstr(buf, "result=complete")) ++wave_complete_logs;
    if (strstr(buf, "CHAOS_WAVE_COMPLETE:") && strstr(buf, "result=timeout")) ++wave_timeout_logs;
    if (strstr(buf, "CHAOS_PEER_OBSERVE:")) ++peer_observe_logs;
    if (strstr(buf, "CHAOS_HOST_MIGRATION:")) ++host_migration_logs;
    if (strstr(buf, "CHAOS_RECEIPT_DENIED:")) {
        ++receipt_denials;
        snprintf(receipt_failure,sizeof receipt_failure,"%s",buf);
    }
    if (strstr(buf, "CHAOS_PEER_LEAVE:")) ++peer_leave_logs;
    if (strstr(buf, "CHAOS_PEER_CHANNEL:")) ++peer_channel_refusals;
}

static void Status(HfMod* m, const char* s) { (void)m; (void)s; }

static int Subscribe(HfMod* m, uint32_t k, HfListener cb, void* u, int32_t p)
{
    (void)m; (void)u; (void)p;
    if (k == HF_ON_MISSION_END) g_mock_on_mission_end = cb;
    if(k==HF_ON_KILL)g_mock_on_alias_kill=cb;
    ++subscriptions;
    return subscriptions == fail_subscription ? 0 : 1;
}

static int OnEvent(HfMod* m, HfEvent e, HfEventCallback cb, void* u)
{
    (void)m; (void)u;
    if (e == HF_EVENT_GAME_LOADED) g_mock_on_game_loaded = cb;
    else if (e == HF_EVENT_ENTITIES_READY) g_mock_on_entities_ready = cb;
    else if (e == HF_EVENT_SESSION_END) g_mock_on_session_end = cb;
    return 0;
}

static int OnTick(HfMod* m, HfTickCallback cb, void* u)
{
    (void)m; (void)cb; (void)u;
    ++ticks;
    return 1;
}

static int g_mock_smoke_state = 0;
static unsigned g_mock_explosion_calls = 0;
static uint32_t g_mock_explosion_type = 0;
static int g_mock_explosion_waits = 0;
static float g_mock_explosion_pos[3];

static int MockLoadPackage(HfMod* m, uint64_t pkg)
{
    (void)m;
    ++g_load_package_calls;
    if (pkg == CHAOS_PKG_G3_SMOKE) {
        g_mock_smoke_state = 1;
        return HF_PACKAGE_RESIDENT;
    }
    return 0;
}

static uintptr_t MockModuleBase(const char* name, size_t* size_out)
{
    if (name && strcmp(name, "helldivers2.exe") == 0) return ExeBase(size_out);
    return GameBase(size_out);
}

static uint64_t MockOrigActivateStratagemBeacon(void* manager, int32_t element, uint32_t thrower,
                                                const float* position, void* record, uint32_t type,
                                                uint64_t s7, uint64_t s8, uint64_t s9, uint64_t s10)
{
    g_last_activate_mgr = manager;
    g_last_activate_elem = element;
    g_last_activate_thrower = thrower;
    g_last_activate_pos = position;
    g_last_activate_rec = record;
    g_last_activate_type = type;
    g_last_activate_s[0] = s7;
    g_last_activate_s[1] = s8;
    g_last_activate_s[2] = s9;
    g_last_activate_s[3] = s10;
    ++g_mock_orig_activate_calls;
    return 0xCAFEBABE12345678ULL;
}

static uint64_t MockChainedActivateDetour(void* manager, int32_t element, uint32_t thrower,
                                          const float* position, void* record, uint32_t type,
                                          uint64_t s7, uint64_t s8, uint64_t s9, uint64_t s10)
{
    ++g_mock_chained_activate_calls;
    return MockOrigActivateStratagemBeacon(manager, element, thrower, position, record, type, s7, s8, s9, s10) ^ 0xFFULL;
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#else
__declspec(noinline)
#endif
static uint64_t StompStackFrame(int depth)
{
    volatile uint64_t scrub[32];
    for (int i = 0; i < 32; ++i) scrub[i] = 0xDEADDEADDEADDEADULL ^ (uint64_t)(depth * 37 + i);
    return depth > 0 ? (scrub[0] ^ StompStackFrame(depth - 1)) : scrub[31];
}

static HfFn_ChangeState mock_change;
static unsigned state_entries;
static void MockStateEntry(void *game,uint32_t next,void *data)
{
    CHECK(game==&game_state && data==&state_entries && !ChaosWorkOpen() && g_changing_state);
    CHECK(next==HF_STATE_MISSION || next==HF_STATE_PREPARE_MISSION);
    ++state_entries;
    unsigned epoch=g_mission_epoch;
    unsigned requests=g_pkg_request_calls;
    Tick(self,.25f,NULL);
    CHECK(!ChaosPayloadPackage(ca_payloads[0].packages[0]));
    CHECK(epoch==g_mission_epoch && requests==g_pkg_request_calls && !ChaosWorkOpen());
    game_state=next;
}

static int MockHookFunction(HfMod* m, const char* name, void* detour, void** original, int32_t priority)
{
    (void)m; (void)priority;
    ++g_mock_hook_install_calls;
    if (g_mock_fail_hook_install || !name || !detour || !original) return 1;
    if (strcmp(name, "ChangeState") == 0 && priority==100) {
        mock_change=(HfFn_ChangeState)detour;
        *original=(void*)MockStateEntry;
        return 0;
    }
    if (strcmp(name, "ActivateStratagemBeacon") == 0) {
        g_mock_installed_beacon_detour = (HfFn_ActivateStratagemBeacon)detour;
        g_mock_deferred_original_slot = original;
        if (g_mock_defer_hook_install) {
            *original = NULL;
        } else {
            *original = (void*)MockOrigActivateStratagemBeacon;
        }
        return 0;
    }
    return 1;
}

static int stale_air,nested_delay;
static void (*g_nested_payload)(void);
static void MockNestedPayload(void)
{
    if(g_nested_payload && nested_delay>0){--nested_delay;return;}
    void (*after)(void)=g_nested_payload;
    g_nested_payload=NULL;
    if(after)after();
}
static void MockRetireAir(void){ChaosAbortAirPass(0,"nested_cancel");}
static void MockRetireRound(void){ChaosClearSkyboxRounds("nested_cancel");}
static int MockSpawnExplosion(HfMod* m, uint32_t type, const float pos[3])
{
    (void)m; (void)pos;
    ++g_mock_explosion_calls;
    MockNestedPayload();
    g_mock_explosion_type = type;
    memcpy(g_mock_explosion_pos, pos, sizeof g_mock_explosion_pos);
    if (g_mock_explosion_waits != 0) {
        if (g_mock_explosion_waits > 0) --g_mock_explosion_waits;
        return HF_ACT_WAITING;
    }
    return HF_ACT_REQUESTED;
}

/* Fake game.dll & helldivers2.exe memory arenas */
static uint8_t* g_arena_game;
static uintptr_t MockGlobal(HfMod* mod, const char* name);
static uint8_t* g_arena_exe;
static const size_t kArenaGameSize = 0x4800000u;
static const size_t kArenaExeSize  = 0x1B50000u;

typedef struct TestPkgRecord {
    uint64_t id;
    uint32_t parts;
    void* part_ptrs[1050];
    struct { uint32_t pad[7]; uint32_t state; uint64_t id; } part_objs[1050];
} TestPkgRecord;

static uint8_t* g_director_mem;
static uint8_t* g_em_mem;
static uint8_t* g_exp_queue_mem;
static uint8_t* g_pm_mem;
static uint8_t* g_avatar_controller_mem;
static uint8_t* g_emgr_mem;
static uint8_t* g_tm_mem;
static uint8_t* g_hm_mem;
static uint8_t* g_fac_mgr_mem;
static uint8_t* g_perc_mgr_mem;
static uint8_t* g_pkg_sys_mem;
static uint8_t* g_pass_comp_mem;

typedef struct RefSlot { uint64_t key; uint64_t ref; } RefSlot;
static RefSlot g_ref_slots[256];
static int ref_move_request, ref_move_release;
static void MockRefChange(int* when)
{
    static RefSlot replacement[256];
    static unsigned char other[32];
    void* table=g_ref_slots;
    void* system=g_pkg_sys_mem;
    uint32_t cap=256;
    uint64_t empty=0;
    switch (*when) {
    case 1:
        memcpy(replacement,g_ref_slots,sizeof replacement);
        table=replacement;
        break;
    case 2: cap=128; break;
    case 3: empty=UINT64_MAX; break;
    case 4: memcpy(other,g_pkg_sys_mem,24);system=other;break;
    case 5: OnSessionEnd(self,HF_EVENT_SESSION_END,NULL);break;
    }
    *when=0;
    memcpy(g_pkg_sys_mem,&table,8);
    memcpy(g_pkg_sys_mem+8,&cap,4);
    memcpy(g_pkg_sys_mem+16,&empty,8);
    memcpy(g_arena_game+CHAOS_PKG_SYSTEM_RVA,&system,8);
}
static uint8_t g_bot_rows[61][0x80];
static uint8_t g_squid_rows[46][0x80];
static uint8_t g_bug_rows[45][0x80];

static struct { uint64_t tag; uint64_t pkg0; uint64_t pkg1; uint64_t pad; } g_lookup_recs[128];
static uint64_t g_lookup_hashes[128];
static int g_lookup_count = 0;

/* Engine package list */
typedef struct FakeExePart { uint64_t pad0; uint64_t pad1; uint64_t part_id; uint32_t pad3; uint32_t state; } FakeExePart;
typedef struct FakeExePkg {
    uint64_t pad0;
    uint64_t pad1;
    uint64_t id;        /* +0x10 */
    uint32_t parts;     /* +0x18 */
    uint32_t pad2;
    void** part_ptrs;   /* +0x20 */
    FakeExePart part_storage[16];
    void* ptr_storage[16];
} FakeExePkg;

static FakeExePkg g_exe_pkgs[64];
static void* g_exe_pkg_ptrs[64];
static uint32_t g_exe_pkg_count = 0;
static uint8_t g_exe_engine_mem[0x500];
static uint8_t g_exe_mgr_mem[0x300];
static uint8_t g_exe_res_mem[0x100];

/* Hash table helper storage for PM / EM / TM / Factions / Passenger */
typedef struct KV32 { uint32_t k; uint32_t v; } KV32;
static KV32 g_em_net_buckets[32];
static KV32 g_tm_buckets[32];
static KV32 g_avatar_controller_buckets[32];
static KV32 g_fac_buckets[32];
static KV32 g_pass_buckets[32];
static uint8_t g_tm_data[32][0x308];

typedef struct FacDesc { uint64_t resource; uint32_t entity; uint8_t pad[8]; uint8_t flags; } FacDesc;
static FacDesc g_fac_descs_storage[16];
static void* g_fac_desc_ptrs[16];
static uint32_t g_fac_masks[16];
static FacDesc g_perc_descs_storage[16];
static void* g_perc_desc_ptrs[16];
static uint8_t* g_perc_records_mem;
static FacDesc g_pass_descs_storage[16];
static void* g_pass_desc_ptrs[16];
static uint8_t g_pass_cargo_mem[16 * CHAOS_CARGO_STRIDE];
static uint8_t g_pass_seats_mem[16 * CHAOS_SEATS_STRIDE];

/* Mock call counters & captures */
static unsigned g_transport_calls = 0, g_roster_calls = 0, g_fx_calls = 0, g_burst_calls = 0;
static uint64_t g_last_ship = 0;
static uint32_t g_scoped_director_faction_during_transport = 0;
static uint64_t g_scoped_director_roster_during_transport = 0;
static float g_last_transport_pos[3], g_last_transport_drop[3], g_last_transport_target[3];
static int g_fire_sync_transport_onspawn = 0;
static int g_force_reject_last_role = 0;
static uint32_t g_last_roster_flags = 0, g_last_roster_kind = 0;
static float g_last_roster_delays[8];
static uint8_t g_mock_idle = 1;
static int g_mock_headroom = 1;
static int g_mock_alive = 1;
static int g_force_anchor_z_bad = 0;
static int g_force_anchor_missing = 0;

static const uint8_t* MockLookupEntityPkgs(uint64_t hash)
{
    ++g_lookup_pkg_calls;
    for (int i = 0; i < g_lookup_count; i++) {
        if (g_lookup_hashes[i] == hash) return (const uint8_t*)&g_lookup_recs[i];
    }
    return NULL;
}

static void AddExeResidentPkg(uint64_t id, uint32_t parts, uint32_t pstate)
{
    for (uint32_t i = 0; i < g_exe_pkg_count; i++) {
        if (g_exe_pkgs[i].id == id) {
            g_exe_pkgs[i].parts = parts;
            for (uint32_t p = 0; p < (parts < 16u ? parts : 16u); p++) g_exe_pkgs[i].part_storage[p].state = pstate;
            return;
        }
    }
    uint32_t idx = g_exe_pkg_count++;
    memset(&g_exe_pkgs[idx], 0, sizeof g_exe_pkgs[idx]);
    g_exe_pkgs[idx].id = id;
    g_exe_pkgs[idx].parts = parts;
    g_exe_pkgs[idx].part_ptrs = g_exe_pkgs[idx].ptr_storage;
    uint32_t alloc = parts < 16u ? parts : 16u;
    for (uint32_t p = 0; p < alloc; p++) {
        g_exe_pkgs[idx].part_storage[p].part_id = id;
        g_exe_pkgs[idx].part_storage[p].state = pstate;
        g_exe_pkgs[idx].ptr_storage[p] = &g_exe_pkgs[idx].part_storage[p];
    }
    /* When testing parts > 1024, reuse slot 0 safely */
    for (uint32_t p = alloc; p < parts && p < 16u; p++) {
        g_exe_pkgs[idx].ptr_storage[p] = &g_exe_pkgs[idx].part_storage[0];
    }
    g_exe_pkg_ptrs[idx] = &g_exe_pkgs[idx];
    memcpy(g_exe_res_mem + 0x80u, &g_exe_pkg_count, 4);
}

static int package_end_when, package_end_invalid, package_end_idle;
static void MockPkgRequest(void* sys, const uint64_t* ids, uint32_t count)
{
    int when=package_end_when;
    package_end_when=0;
    if (when==5) {
        int req=0,res=0;
        uint64_t other=0x6677889900990088ULL;
        PreloadForeignFactionPackages((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,
                                       kArenaExeSize,1.0f,HF_STATE_MISSION);
        if (ChaosEnsureOwnedAuxBundle((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,
                                      &other,1,&req,&res) || req || res || !package_request_active)
            package_end_invalid=1;
        OnMissionEnd(self,NULL,NULL);
    }
    if (when==1 || when==3) {
        unsigned releases=g_pkg_release_calls;
        OnMissionEnd(self,NULL,NULL);
        if (ReadyPhase() || releases!=g_pkg_release_calls) package_end_invalid=1;
        OnMissionEnd(self,NULL,NULL);
    }
    (void)sys;
    ++g_pkg_request_calls;
    g_pkg_requested_items += count;
    for (uint32_t k = 0; k < count; k++) {
        uint64_t pkg = ids[k];
        int found = 0;
        uint64_t new_ref = 0ULL;
        for (int i = 0; i < 256; i++) {
            if (g_ref_slots[i].key == pkg) {
                new_ref = ++g_ref_slots[i].ref;
                found = 1;
                break;
            }
        }
        if (!found) {
            for (int i = 0; i < 256; i++) {
                if (g_ref_slots[i].key == 0ULL) {
                    g_ref_slots[i].key = pkg;
                    g_ref_slots[i].ref = 1ULL;
                    new_ref = 1ULL;
                    break;
                }
            }
        }
        /* Match RefcountedPackageRequest (game.dll+0x12fe47f): PackageManager->Load() runs ONLY when ref == 1!
         * Preserve any pre-seeded in-flight/corrupt FakeExePkg fixture (state != 0) when already present. */
        if (new_ref == 1ULL) {
            int already_in_mgr = 0;
            for (uint32_t ei = 0; ei < g_exe_pkg_count; ei++) {
                if (g_exe_pkgs[ei].id == pkg && g_exe_pkgs[ei].parts > 0u &&
                    g_exe_pkgs[ei].part_storage[0].state != 0u) {
                    already_in_mgr = 1;
                    break;
                }
            }
            if (!already_in_mgr) {
                AddExeResidentPkg(pkg, 2u, 4u);
            }
        }
    }
    if (ref_move_request) MockRefChange(&ref_move_request);
    if (when==4) {g_mock_fail_read_addr=(uintptr_t)g_ref_slots;g_mock_fail_read_countdown=0;}
    if (when==2 || when==4) OnMissionEnd(self,NULL,NULL);
}

static int g_probe_nested_end, g_ready_in_release;

static void MockPkgRelease(void* sys, const uint64_t* ids, uint32_t count)
{
    (void)sys;
    if (g_probe_nested_end) {
        g_probe_nested_end = 0;
        g_ready_in_release = ReadyPhase();
        OnMissionEnd(self, NULL, NULL);
    }
    ++g_pkg_release_calls;
    g_pkg_released_items += count;
    for (uint32_t k = 0; k < count; k++) {
        uint64_t pkg = ids[k];
        int found = 0;
        for (int i = 0; i < 256; i++) {
            if (g_ref_slots[i].key == pkg) {
                found = 1;
                if (g_ref_slots[i].ref == 0ULL) {
                    ++g_pkg_double_free_errors;
                } else {
                    --g_ref_slots[i].ref;
                    if (g_ref_slots[i].ref == 0ULL) {
                        AddExeResidentPkg(pkg, 2u, 0u); /* Unloaded when ref_count reaches 0 */
                    }
                }
                break;
            }
        }
        if (!found) {
            ++g_pkg_double_free_errors;
        }
    }
    if (ref_move_release) MockRefChange(&ref_move_release);
}

static void MockRemoveEntity(void* em_root, uint32_t entity)
{
    ++g_remove_entity_calls;
    g_last_removed_entity = entity;
    if (g_mock_dead_count < 64) {
        g_mock_dead_entities[g_mock_dead_count++] = entity;
    }
    if (em_root) {
        for (uint32_t i = 0; i < 2048u; ++i) {
            uint8_t* slot = (uint8_t*)em_root + UK_EM_DESCRIPTORS_OFF + (size_t)i * 24u;
            uint32_t eid = 0u;
            memcpy(&eid, slot + 8u, 4u);
            if (eid == entity) {
                memset(slot, 0, 24u);
                break;
            }
        }
    }
}

static uint32_t* MockRequestEntitySpawn(uint32_t* out_entity, uint64_t resource, void* creation)
{
    ++g_req_entity_spawn_calls;
    g_last_spawned_resource = resource;
    if (g_mock_fail_entity_spawn) {
        g_last_spawned_entity = 0u;
        if (out_entity) *out_entity = 0u;
        return out_entity;
    }
    uint32_t bucket = 11u + ((uint32_t)g_req_entity_spawn_calls % 16u);
    uint32_t eid = 44000u + ((uint32_t)g_req_entity_spawn_calls * 32u) + bucket;
    g_last_spawned_entity = eid;
    if (resource == CHAOS_ENTITY_EXO49_ATTE) ++g_atte_spawn_seen;
    if (resource == CHAOS_ENTITY_GUNSHIP) ++g_gunship_spawn_seen;
    if (out_entity) *out_entity = eid;
    if (creation) {
        float pos[3] = {0.0f, 0.0f, 0.0f};
        memcpy(pos, (const uint8_t*)creation + 8u + 48u, 12u);
        memcpy(g_last_spawned_pose, pos, 12u);
        uint32_t tslot = eid % 32u;
        g_tm_buckets[tslot].k = eid;
        g_tm_buckets[tslot].v = tslot;
        memcpy(g_tm_data[tslot] + 0x2E0u, pos, 12u);
    }
    if (resource == CHAOS_ENTITY_GUNSHIP && g_fire_sync_transport_onspawn && hf && self) {
        HfSpawnEvent gs_ev = {0};
        gs_ev.info.size = sizeof gs_ev;
        gs_ev.info.kind = HF_ON_SPAWN;
        gs_ev.entity = eid;
        gs_ev.network = 500u + (uint32_t)g_req_entity_spawn_calls;
        gs_ev.resource = resource;
        gs_ev.authority = Host() ? 1u : 0u;
        OnSpawn(self, (const HfEventInfo*)&gs_ev, NULL);
    }
    return out_entity;
}

static uint8_t MockPkgsIdle(void* unused) {
    (void)unused;
    if (package_end_idle) {package_end_idle=0;OnMissionEnd(self,NULL,NULL);}
    return g_mock_idle;
}
static uint8_t MockHasHeadroom(void* d, uint32_t k, uint8_t b) { (void)d; (void)k; (void)b; return (uint8_t)g_mock_headroom; }
static int MockAlive(uint32_t e)
{
    if (!g_mock_alive) return 0;
    for (int i = 0; i < g_mock_dead_count; i++) {
        if (g_mock_dead_entities[i] == e) return 0;
    }
    return 1;
}

static int MockIsAuthority(HfMod* m, uint32_t entity)
{
    (void)m;
    if (g_mock_auth_deny_entity && entity == (uint32_t)g_mock_auth_deny_entity) return 0;
    return Host() ? 1 : 0;
}

static uint32_t MockEntityOfNetwork(HfMod* m, uint32_t network)
{
    (void)m;
    if (network == 0u || network == 0x7FFFu || network == 0xFFFFFFFFu) return 0xFFFFFFFFu;
    uint32_t bslot = network % 32u;
    if (g_em_net_buckets[bslot].k == network) {
        uint32_t dslot = g_em_net_buckets[bslot].v;
        if (g_emgr_mem && dslot < 2048u) {
            uint32_t eid = 0u;
            memcpy(&eid, g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)dslot * 24u + 8u, 4u);
            if (eid != 0u && eid != 0xFFFFFFFFu) return eid;
        }
    }
    return 0xFFFFFFFFu;
}

static int MockSend(HfMod* m, uint64_t to, const void* data, uint32_t bytes)
{
    (void)m;
    if (!data || bytes > sizeof g_mock_last_send_buf) return 1;
    ++g_mock_send_calls;
    if (g_mock_air_refusals && (bytes == sizeof(AirVisualPacket) || bytes == sizeof(ChaosAirNoticePacket))) {
        --g_mock_air_refusals;
        return 1;
    }
    g_mock_last_send_to = to;
    g_mock_last_send_bytes = bytes;
    memcpy(g_mock_last_send_buf, data, bytes);
    return 0;
}

static int MockShareSet(HfMod* m, uint64_t key, const void* value, uint32_t bytes)
{
    (void)m;
    if (!Host() || bytes > sizeof g_mock_share_val) return 1;
    if (bytes == 0u) {
        g_mock_share_has_row = 0;
        g_mock_share_bytes = 0;
        return 0;
    }
    g_mock_share_key = key;
    g_mock_share_bytes = bytes;
    memcpy(g_mock_share_val, value, bytes);
    g_mock_share_has_row = 1;
    return 0;
}

static uint32_t MockShareGet(HfMod* m, uint64_t key, void* value, uint32_t capacity)
{
    (void)m;
    if (!g_mock_share_has_row || key != g_mock_share_key) return 0u;
    uint32_t n = g_mock_share_bytes < capacity ? g_mock_share_bytes : capacity;
    if (value && n) memcpy(value, g_mock_share_val, n);
    return g_mock_share_bytes;
}

static int MockShareRow(HfMod* m, uint32_t index, uint64_t* key, void* value, uint32_t capacity, uint32_t* bytes)
{
    (void)m;
    if (index != 0u || !g_mock_share_has_row) return 0;
    if (key) *key = g_mock_share_key;
    uint32_t n = g_mock_share_bytes < capacity ? g_mock_share_bytes : capacity;
    if (value && n) memcpy(value, g_mock_share_val, n);
    if (bytes) *bytes = g_mock_share_bytes;
    return 1;
}

static float* MockProjectAnchor(void* em, float out[3], const float in[3], int radius)
{
    (void)em; (void)radius;
    if (g_force_anchor_missing) {
        memset(out, 0, 3u * sizeof(float));
        return out;
    }
    out[0] = in[0];
    out[1] = in[1];
    out[2] = g_force_anchor_z_bad ? (in[2] + 40.0f) : (in[2] + 2.0f);
    return out;
}

static float* MockProjectGroundBelowDrop(void* em, float out[3], const float in[3], int radius)
{
    (void)em; (void)radius;
    out[0] = in[0];
    out[1] = in[1];
    out[2] = 12.0f;
    return out;
}

#include "physical_sources.inc"

static void MockSpawnTransport(void* em, uint32_t eid, const uint32_t* roles, uint32_t count, const float pos[3],
                               float spacing, const float drop_pos[3], const float target_pos[3], uint64_t ship)
{
    (void)em; (void)eid; (void)spacing;
    ++g_transport_calls;
    g_last_ship = ship;
    if (pos) memcpy(g_last_transport_pos, pos, 12);
    if (drop_pos) memcpy(g_last_transport_drop, drop_pos, 12);
    if (target_pos) memcpy(g_last_transport_target, target_pos, 12);
    memcpy(&g_scoped_director_faction_during_transport, g_director_mem + 0x518BCu, 4);
    memcpy(&g_scoped_director_roster_during_transport, g_director_mem + 0x660u, 8);

    /* Simulate native 0xFDC140 -> 0x687E40 -> 0x683E50 -> 0x953150([director+0x660]):
     * 0x8B61F0 zeroes cargo.faction = 0, 0x683E50 resolves roles against [director+0x660]. */
    if (g_pass_comp_mem && count <= 16u) {
        uint32_t active = 0;
        memcpy(&active, g_pass_comp_mem + 0x10u, 4);
        if (active < 16u) {
            uint32_t slot = active;
            uint32_t ship_eid = 777u + (uint32_t)g_transport_calls;
            if (drop_pos) FixtureTransform(ship_eid, drop_pos);
            g_pass_descs_storage[slot].resource = ship;
            g_pass_descs_storage[slot].entity = ship_eid;
            g_pass_desc_ptrs[slot] = &g_pass_descs_storage[slot];
            g_pass_buckets[ship_eid % 32u].k = ship_eid;
            g_pass_buckets[ship_eid % 32u].v = slot;

            uint8_t* cargo = g_pass_cargo_mem + (size_t)slot * CHAOS_CARGO_STRIDE;
            uint8_t* seats = g_pass_seats_mem + (size_t)slot * CHAOS_SEATS_STRIDE;
            memset(cargo, 0, CHAOS_CARGO_STRIDE);
            memset(seats, 0, CHAOS_SEATS_STRIDE);
            uint32_t zero_fac = 0u, kind3 = 3u;
            memcpy(cargo + 0x00u, &zero_fac, 4); /* 0x8B61F0 zeroes context+0x628 */
            memcpy(cargo + 0x04u, &count, 4);
            memcpy(cargo + 0x48u, &kind3, 4);
            memcpy(seats + 0x3CCu, &count, 4);

            uintptr_t roster_ptr = (uintptr_t)g_scoped_director_roster_during_transport;
            uintptr_t rows_ptr = 0;
            uint32_t rcount = 0;
            if (roster_ptr) {
                memcpy(&rows_ptr, (const void*)roster_ptr, 8);
                memcpy(&rcount, (const void*)(roster_ptr + 8u), 4);
            }
            for (uint32_t k = 0; k < count; k++) {
                uint32_t resolved = 0xFFFFFFFFu;
                if (!(g_force_reject_last_role && k + 1u == count) && rows_ptr && rcount <= 512u) {
                    for (uint32_t r = 0; r < rcount; r++) {
                        uint32_t rr = 0;
                        memcpy(&rr, (const void*)(rows_ptr + (uintptr_t)r * 0x80u), 4);
                        if (rr == roles[k]) { resolved = r; break; }
                    }
                }
                memcpy(cargo + 0x08u + (uintptr_t)k * 4u, &resolved, 4);
                memcpy(seats + 0x80u + (uintptr_t)k * 4u, &resolved, 4);
            }
            active = slot + 1u;
            memcpy(g_pass_comp_mem + 0x10u, &active, 4);

            if (g_fire_sync_transport_onspawn) {
                HfSpawnEvent ship_ev = {0};
                ship_ev.info.size = sizeof ship_ev;
                ship_ev.info.kind = HF_ON_SPAWN;
                ship_ev.entity = ship_eid;
                ship_ev.resource = ship;
                ship_ev.authority = 1;
                OnSpawn(self, (const HfEventInfo*)&ship_ev, NULL);
            }
        }
    }
}

static void* MockSpawnRosterRow(void* dir, const void* row, const float pos[3], uint32_t kind, uint32_t flags,
                                const float target_pos[3], const float* quat4, const void* extra, float delay, uint32_t z)
{
    (void)dir; (void)row; (void)pos; (void)target_pos; (void)quat4; (void)extra; (void)z;
    if (g_roster_calls < 8u) g_last_roster_delays[g_roster_calls] = delay;
    ++g_roster_calls;
    g_last_roster_flags = flags;
    g_last_roster_kind = kind;
    if(g_mock_null_roster_remaining>0){--g_mock_null_roster_remaining;return NULL;}
    if (g_mock_return_roster_entities && g_mock_roster_entity_count < 64u) {
        unsigned n = g_mock_roster_entity_count++;
        uint32_t entity = g_mock_roster_eid_variant==1?0u:g_mock_roster_eid_variant==2?UINT32_MAX:g_mock_roster_eid_variant==3?99000u:80000u+n;
        uint64_t resource = 0u;
        memcpy(&resource, (const uint8_t*)row + 8u, 8u);
        memset(g_mock_roster_slots[n], 0, sizeof g_mock_roster_slots[n]);
        memcpy(g_mock_roster_slots[n] + 8u, &entity, 4u);
        uint8_t* descriptor = g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (500u + n) * UK_EM_DESCRIPTOR_STRIDE;
        memcpy(descriptor, &resource, 8u);
        memcpy(descriptor + 8u, &entity, 4u);
        if(g_mock_roster_emit_sync_callback){
            HfSpawnEvent e={0};e.info.size=sizeof e;e.info.kind=HF_ON_SPAWN;e.entity=entity;e.resource=resource;e.authority=1;
            OnSpawn(self,(const HfEventInfo*)&e,NULL);
        }
        return g_mock_roster_slots[n];
    }
    return NULL;
}

static void TestDirectorRosterExhaustion(void)
{
    uint8_t director[0x36c0] = {0};
    const float pos[3] = {1.0f, 2.0f, 3.0f};
    unsigned calls = g_roster_calls;
    CHECK(ChaosDirectorRosterFreeSlots((uintptr_t)director) == 512);
    for (unsigned i = 0; i < 512; ++i) director[0x6c0 + i * 24 + 0x12] = 1;
    CHECK(ChaosDirectorRosterFreeSlots((uintptr_t)director) == 0);
    CallSpawnRosterRow((uintptr_t)g_arena_game, director, g_bot_rows[3], pos, 3, 0x3c, pos, 0);
    CHECK(g_roster_calls == calls); /* Native would dereference NULL at game+0x953e44. */
    for (unsigned i = 0; i < 32; ++i) director[0x6c0 + i * 24 + 0x12] = 0;
    CallSpawnRosterRow((uintptr_t)g_arena_game, director, g_bot_rows[3], pos, 3, 0x3c, pos, 0);
    CHECK(g_roster_calls == calls); /* Reserved native capacity is never consumed. */
    director[0x6c0 + 32 * 24 + 0x12] = 0;
    CallSpawnRosterRow((uintptr_t)g_arena_game, director, NULL, pos, 3, 0x3c, pos, 0);
    CHECK(g_roster_calls == calls); /* Never enter game+953580 with no selected row. */
    CallSpawnRosterRow((uintptr_t)g_arena_game, director, g_bot_rows[3], pos, 3, 0x3c, pos, 0);
    CHECK(g_roster_calls == calls + 1);
    g_mock_fail_read_addr = (uintptr_t)director + 0x6c0;
    g_mock_fail_read_countdown = 0;
    CallSpawnRosterRow((uintptr_t)g_arena_game, director, g_bot_rows[3], pos, 3, 0x3c, pos, 0);
    CHECK(g_roster_calls == calls + 1); /* Unreadable admission state fails closed. */
    g_mock_fail_read_addr = 0;
    g_mock_fail_read_countdown = -1;
}

static void MockParticleFx(void* q, uint64_t res, const float pos[3], uint32_t fx, uint32_t se, uint32_t oe, uint64_t cr, uint32_t te)
{
    (void)q; (void)res; (void)pos; (void)fx; (void)se; (void)oe; (void)cr; (void)te;
    ++g_fx_calls;
}

static void MockBreachBurst(void* q, const float pos[3], uint32_t fx, uint32_t se, uint32_t oe, uint64_t z, uint32_t te)
{
    (void)q; (void)pos; (void)fx; (void)se; (void)oe; (void)z; (void)te;
    ++g_burst_calls;
}

#include "carbon_native_mock.h"

static void InitMockGameArenas(uint32_t native_director_mask, uint32_t difficulty)
{
    if (!g_arena_game) g_arena_game = (uint8_t*)calloc(1, kArenaGameSize);
    else memset(g_arena_game, 0, kArenaGameSize);
    g_arena_game[0x953220]=0x30; /* SelectRosterIndex, before HellForge moves the weight table. */
    if (!g_arena_exe) g_arena_exe = (uint8_t*)calloc(1, kArenaExeSize);
    else memset(g_arena_exe, 0, kArenaExeSize);

    if (!g_director_mem) g_director_mem = (uint8_t*)calloc(1, 0x60000u);
    else memset(g_director_mem, 0, 0x60000u);
    if (!g_em_mem) g_em_mem = (uint8_t*)calloc(1, 0x1000u);
    else memset(g_em_mem, 0, 0x1000u);
    if (!g_exp_queue_mem) g_exp_queue_mem = (uint8_t*)calloc(1, 0x100u);
    else memset(g_exp_queue_mem, 0, 0x100u);
    if (!g_pm_mem) g_pm_mem = (uint8_t*)calloc(1, 0x1000u);
    else memset(g_pm_mem, 0, 0x1000u);
    if (!g_avatar_controller_mem) g_avatar_controller_mem = (uint8_t*)calloc(1, 0x550000u);
    else memset(g_avatar_controller_mem, 0, 0x550000u);
    if (!g_emgr_mem) g_emgr_mem = (uint8_t*)calloc(1, 0xF50000u);
    else memset(g_emgr_mem, 0, 0xF50000u);
    if (!g_tm_mem) g_tm_mem = (uint8_t*)calloc(1, 0x200u);
    else memset(g_tm_mem, 0, 0x200u);
    if (!g_hm_mem) g_hm_mem = (uint8_t*)calloc(1, 0x2000u);
    else memset(g_hm_mem, 0, 0x2000u);
    if (!g_fac_mgr_mem) g_fac_mgr_mem = (uint8_t*)calloc(1, 0x13000u);
    else memset(g_fac_mgr_mem, 0, 0x13000u);
    if (!g_perc_mgr_mem) g_perc_mgr_mem = (uint8_t*)calloc(1, 0x200u);
    else memset(g_perc_mgr_mem, 0, 0x200u);
    if (!g_perc_records_mem) g_perc_records_mem = (uint8_t*)calloc(16, CHAOS_PERCEPTION_STRIDE);
    else memset(g_perc_records_mem, 0, 16u * CHAOS_PERCEPTION_STRIDE);
    if (!g_pkg_sys_mem) g_pkg_sys_mem = (uint8_t*)calloc(1, 0x40u);
    else memset(g_pkg_sys_mem, 0, 0x40u);
    if (!g_pass_comp_mem) g_pass_comp_mem = (uint8_t*)calloc(1, 0x100u);
    else memset(g_pass_comp_mem, 0, 0x100u);

    /* Copy all game.dll 32-byte code pins + 2 exe pins */
    for (int i = 0; i < CPIN_COUNT; i++) {
        memcpy(g_arena_game + kChaosCodePins[i].rva, kChaosCodePins[i].bytes, 32);
    }
    memcpy(g_arena_exe + CHAOS_EXE_PKG_HAS_LOADED_RVA, kExeHasLoadedPin, 32);
    memcpy(g_arena_exe + CHAOS_EXE_PKG_FIND_RVA, kExeFindPin, 32);

    /* Static rosters */
    float w1 = 1.0f;
    for (int r = 0; r < 61; r++) {
        uint32_t role_id = 0x1000u + (uint32_t)r;
        uint64_t eh = 0x4019623142351cb6ull + (uint64_t)r;
        if (r == 0) eh = 0x4019623142351cb6ull; /* Automaton known hash */
        memcpy(g_bot_rows[r], &role_id, 4);
        memcpy(g_bot_rows[r] + 8, &eh, 8);
        for (int d = 0; d < 10; d++) memcpy(g_bot_rows[r] + 0x30 + d * 4, &w1, 4);
    }
    for (int r = 0; r < 46; r++) {
        uint32_t role_id = 0x2000u + (uint32_t)r;
        uint64_t eh = 0x905809a4c28d8a45ull + (uint64_t)r;
        if (r == 4) eh = 0x905809a4c28d8a45ull; /* Voteless known hash */
        memcpy(g_squid_rows[r], &role_id, 4);
        memcpy(g_squid_rows[r] + 8, &eh, 8);
        for (int d = 0; d < 10; d++) memcpy(g_squid_rows[r] + 0x30 + d * 4, &w1, 4);
    }
    for (int r = 0; r < 45; r++) {
        uint32_t role_id = 0x3000u + (uint32_t)r;
        uint64_t eh = 0x51eea86bf6997e4eull + (uint64_t)r;
        if (r == 0) eh = 0x51eea86bf6997e4eull; /* Scavenger known hash */
        memcpy(g_bug_rows[r], &role_id, 4);
        memcpy(g_bug_rows[r] + 8, &eh, 8);
        for (int d = 0; d < 10; d++) memcpy(g_bug_rows[r] + 0x30 + d * 4, &w1, 4);
    }
    void* br = g_bot_rows; uint32_t bc = 61u;
    void* sr = g_squid_rows; uint32_t sc = 46u;
    void* ur = g_bug_rows; uint32_t uc = 45u;
    memcpy(g_arena_game + CHAOS_ROSTER_BOTS_RVA, &br, 8); memcpy(g_arena_game + CHAOS_ROSTER_BOTS_RVA + 8, &bc, 4);
    memcpy(g_arena_game + CHAOS_ROSTER_SQUIDS_RVA, &sr, 8); memcpy(g_arena_game + CHAOS_ROSTER_SQUIDS_RVA + 8, &sc, 4);
    memcpy(g_arena_game + CHAOS_ROSTER_BUGS_RVA, &ur, 8); memcpy(g_arena_game + CHAOS_ROSTER_BUGS_RVA + 8, &uc, 4);

    /* Director (+0x518BC, +0x518C4, +0x660) */
    void* p = g_director_mem;
    memcpy(g_arena_game + CHAOS_DIRECTOR_RVA, &p, 8);
    memcpy(g_director_mem + 0x518BCu, &native_director_mask, 4);
    memcpy(g_director_mem + 0x518C4u, &difficulty, 4);
    uint32_t native_rva = CHAOS_ROSTER_BUGS_RVA;
    if (native_director_mask == CHAOS_NATIVE_BOTS_BIT) native_rva = CHAOS_ROSTER_BOTS_RVA;
    else if (native_director_mask == CHAOS_NATIVE_SQUIDS_BIT) native_rva = CHAOS_ROSTER_SQUIDS_RVA;
    uint64_t dir_roster = (uint64_t)(uintptr_t)(g_arena_game + native_rva);
    memcpy(g_director_mem + 0x660u, &dir_roster, 8);

    /* PassengerComponent (game+0x3326CC0) */
    memset(g_pass_buckets, 0xFF, sizeof g_pass_buckets);
    memset(g_pass_descs_storage, 0, sizeof g_pass_descs_storage);
    memset(g_pass_desc_ptrs, 0, sizeof g_pass_desc_ptrs);
    memset(g_pass_cargo_mem, 0, sizeof g_pass_cargo_mem);
    memset(g_pass_seats_mem, 0, sizeof g_pass_seats_mem);
    uint32_t cap32 = 32u, empty32 = 0xFFFFFFFFu, mult32 = 1u;
    void* pbptr = g_pass_buckets;
    void* pdptr = g_pass_desc_ptrs;
    void* psptr = g_pass_seats_mem;
    void* pcptr = g_pass_cargo_mem;
    memcpy(g_pass_comp_mem + 0x20u + 0, &pbptr, 8);
    memcpy(g_pass_comp_mem + 0x20u + 8, &cap32, 4);
    memcpy(g_pass_comp_mem + 0x20u + 12, &empty32, 4);
    memcpy(g_pass_comp_mem + 0x20u + 16, &mult32, 4);
    memcpy(g_pass_comp_mem + 0x38u, &pdptr, 8);
    memcpy(g_pass_comp_mem + 0x48u, &psptr, 8);
    memcpy(g_pass_comp_mem + 0x50u, &pcptr, 8);
    p = g_pass_comp_mem;
    memcpy(g_arena_game + CHAOS_PASSENGER_RVA, &p, 8);

    /* Register unit package lookups */
    g_lookup_count = 0;
    uint64_t extra_pairs[][2] = {
        {CHAOS_ENTITY_BUG_BREACH, 0xCCCC000200000002ull},
        {CHAOS_ENTITY_DROPSHIP, 0xAAAA000100000001ull},
        {CHAOS_ENTITY_WARPSHIP, 0xBBBB000100000001ull},
        {0x4019623142351cb6ull, 0xAAAA000200000002ull},
        {0x905809a4c28d8a45ull, 0xBBBB000200000002ull},
        {0x51eea86bf6997e4eull, 0xCCCC000200000002ull},
    };
    for (int i = 0; i < (int)(sizeof extra_pairs / sizeof extra_pairs[0]); i++) {
        g_lookup_hashes[g_lookup_count] = extra_pairs[i][0];
        g_lookup_recs[g_lookup_count].pkg0 = extra_pairs[i][1];
        g_lookup_recs[g_lookup_count].pkg1 = 0ULL;
        ++g_lookup_count;
    }

    /* Package system (cap=256) */
    memset(g_ref_slots, 0, sizeof g_ref_slots);
    p = g_ref_slots; uint32_t pcap = 256u; uint64_t empty64 = 0ULL;
    memcpy(g_pkg_sys_mem + 0, &p, 8);
    memcpy(g_pkg_sys_mem + 8, &pcap, 4);
    memcpy(g_pkg_sys_mem + 16, &empty64, 8);
    p = g_pkg_sys_mem; memcpy(g_arena_game + CHAOS_PKG_SYSTEM_RVA, &p, 8);

    /* Exe package list */
    g_exe_pkg_count = 0;
    memset(g_exe_engine_mem, 0, sizeof g_exe_engine_mem);
    memset(g_exe_mgr_mem, 0, sizeof g_exe_mgr_mem);
    memset(g_exe_res_mem, 0, sizeof g_exe_res_mem);
    p = g_exe_engine_mem; memcpy(g_arena_exe + CHAOS_EXE_ENGINE_RVA, &p, 8);
    p = g_exe_mgr_mem; memcpy(g_exe_engine_mem + 0x400u, &p, 8);
    p = g_exe_res_mem; memcpy(g_exe_mgr_mem + 0x208u, &p, 8);
    p = g_exe_pkg_ptrs; memcpy(g_exe_res_mem + 0x88u, &p, 8);

    /* EncounterManager */
    float spacing = 4.5f; uint32_t qtr = 0u;
    memcpy(g_em_mem + 0x918u, &qtr, 4);
    memcpy(g_em_mem + 0x91Cu, &spacing, 4);
    p = g_em_mem; memcpy(g_arena_game + CHAOS_ENCOUNTER_RVA, &p, 8);

    /* FX queue & invalid sentinel */
    p = g_exp_queue_mem; memcpy(g_arena_game + CHAOS_FX_QUEUE_RVA, &p, 8);
    uint32_t inv = 0xFFFFFFFFu;
    memcpy(g_arena_game + CHAOS_INVALID_SPAWN_RVA, &inv, 4);

    /* 1 living player entity 101 at (100, 200, 10) */
    uint32_t pcount = 1u, plife = 3u, pnet = 1u, pslot = 0u, pavatar = 101u;
    memset(g_em_net_buckets, 0xFF, sizeof g_em_net_buckets);
    memset(g_tm_buckets, 0xFF, sizeof g_tm_buckets);
    /* SDK GameMode is present in the active mission fixture. */
    static HfGameMode active_mode;
    active_mode.mode=1u;active_mode.mission=g_pm_mem;
    p=&active_mode;memcpy(g_arena_game+0x33266A0u,&p,8);
    p = g_pm_mem; memcpy(g_arena_game + CHAOS_PLAYERS_RVA, &p, 8);
    memcpy(g_pm_mem + 0x84u, &pcount, 4);
    memcpy(g_pm_mem + 0x2C8u, &(uint64_t){1001}, 8); /* Single declared player is the local peer. */
    memcpy(g_pm_mem + 0x2E0u, &plife, 4);
    memcpy(g_pm_mem + 0x3A8u, &pnet, 4);
    p = g_emgr_mem; memcpy(g_arena_game + CHAOS_ENTITIES_RVA, &p, 8);
    void* nbptr = g_em_net_buckets;
    g_em_net_buckets[pnet % 32u].k = pnet; g_em_net_buckets[pnet % 32u].v = pslot;
    memcpy(g_emgr_mem + 0xF22EC8u + 0, &nbptr, 8);
    memcpy(g_emgr_mem + 0xF22EC8u + 8, &cap32, 4);
    memcpy(g_emgr_mem + 0xF22EC8u + 12, &empty32, 4);
    memcpy(g_emgr_mem + 0xF22EC8u + 16, &mult32, 4);
    memcpy(g_emgr_mem + 0xF32F20u, &pavatar, 4);

    /* Same avatar readiness source already exercised by the gameplay harness. */
    p = g_avatar_controller_mem; memcpy(g_arena_game + 0x3326D20u, &p, 8);
    memset(g_avatar_controller_buckets, 0xFF, sizeof g_avatar_controller_buckets);
    g_avatar_controller_buckets[pavatar % 32u].k = pavatar;
    g_avatar_controller_buckets[pavatar % 32u].v = 0;
    void* abptr = g_avatar_controller_buckets;
    memcpy(g_avatar_controller_mem + 0xF8u, &abptr, 8);
    memcpy(g_avatar_controller_mem + 0x100u, &cap32, 4);
    memcpy(g_avatar_controller_mem + 0x104u, &empty32, 4);
    memcpy(g_avatar_controller_mem + 0x108u, &mult32, 4);
    memcpy(g_avatar_controller_mem + 0x6Cu, &pcount, 4);

    p = g_tm_mem; memcpy(g_arena_game + CHAOS_TRANSFORM_RVA, &p, 8);
    void* tbptr = g_tm_buckets; void* tdptr = g_tm_data;
    g_tm_buckets[pavatar % 32u].k = pavatar; g_tm_buckets[pavatar % 32u].v = 0u;
    memcpy(g_tm_mem + 0x40u + 0, &tbptr, 8);
    memcpy(g_tm_mem + 0x40u + 8, &cap32, 4);
    memcpy(g_tm_mem + 0x40u + 12, &empty32, 4);
    memcpy(g_tm_mem + 0x40u + 16, &mult32, 4);
    memcpy(g_tm_mem + 0x68u, &tdptr, 8);
    float ppos[3] = {100.0f, 200.0f, 10.0f};
    memcpy(g_tm_data[0] + 0x2E0u, ppos, 12);

    /* Wire mock callbacks */
    memset(&g_mock, 0, sizeof g_mock);
    g_mock.game_base = (uintptr_t)g_arena_game;
    g_mock.game_size = kArenaGameSize;
    g_mock.exe_base = (uintptr_t)g_arena_exe;
    g_mock.exe_size = kArenaExeSize;
    g_mock.lookup_entity_pkgs = MockLookupEntityPkgs;
    g_mock.pkg_request = MockPkgRequest;
    g_auto_packages.mission_package=NULL; /* SDK provider simulation for emitter tests */
    g_mock.pkg_release = MockPkgRelease;
    g_mock.pkgs_idle = MockPkgsIdle;
    g_mock.has_headroom = MockHasHeadroom;
    g_mock.project_anchor = MockProjectAnchor;
    g_mock.spawn_transport = MockSpawnTransport;
    g_mock.spawn_roster_row = MockSpawnRosterRow;
    g_mock.particle_fx = MockParticleFx;
    g_mock.breach_burst = MockBreachBurst;
    g_mock.alive_override = MockAlive;
    g_mock.remove_entity = MockRemoveEntity;
    g_mock.request_entity_spawn = MockRequestEntitySpawn;
    InitCarbonNativeMocks();
}

static void ResetMockCountersAndModState(void)
{
    ResetMissionState();
    while(g_ship_release_retries && g_chaos_owned_pkg_count){
        unsigned before=g_chaos_owned_pkg_count;
        ReleaseChaosOwnedPackages((uintptr_t)g_arena_game);
        if(g_chaos_owned_pkg_count>=before)break;
    }
    /* This helper creates a clean owned-mission fixture. Hotload tests call the
     * real mod initializer afterward, which must erase this precondition. */
    g_normal_ownership_known=1;
    memset(g_d12_cargo_slot_until, 0, sizeof g_d12_cargo_slot_until);
    memset(g_d12_cargo_slot_troops, 0, sizeof g_d12_cargo_slot_troops);
    g_d12_owned_ever=0;memset(g_d12_cargo_calls,0,sizeof g_d12_cargo_calls);memset(g_d12_cargo_troops,0,sizeof g_d12_cargo_troops);g_d12_mission_issued=0; /* clean process fixture only */
    g_ultrakill.salvos_fired_total = 0u;
    g_ultrakill.friendly_air_runs_total = 0u;
    g_ultrakill.enemy_air_runs_total = 0u;
    g_ultrakill.enemy_gunships_spawned_total = 0u;
    g_ultrakill.friendly_orbitals_total = 0u;
    g_ultrakill.enemy_orbitals_total = 0u;
    g_ultrakill.atte_salvos_total = 0u;
    g_pins_checked = g_pins_ok = g_exe_pins_ok = 0;
    g_native_faction = -1;
    memset(g_rosters_loaded, 0, sizeof g_rosters_loaded);
    memset(g_preload_pkgs, 0, sizeof g_preload_pkgs);
    memset(g_preload_count, 0, sizeof g_preload_count);
    memset(g_preload_requested, 0, sizeof g_preload_requested);
    memset(g_preload_built, 0, sizeof g_preload_built);
    memset(g_faction_resident, 0, sizeof g_faction_resident);
    memset(g_chaos_owned_pkgs, 0, sizeof g_chaos_owned_pkgs);
    memset(g_chaos_owned_pkg_evicted, 0, sizeof g_chaos_owned_pkg_evicted);
    g_chaos_owned_pkg_count = 0u;
    g_bot_smoke_requested = 0;
    g_bot_smoke_resident = 0;
    g_mock_smoke_state = 0;
    g_load_package_calls = 0u;
    g_rearm_logs = 0u;
    g_mock_fail_entity_spawn = 0;
    g_mock_return_roster_entities = 0;g_mock_null_roster_remaining=0;g_mock_roster_eid_variant=0;
    g_mock_roster_entity_count = 0u;
    memset(g_mock_roster_slots, 0, sizeof g_mock_roster_slots);
    g_mock_explosion_calls = 0;
    g_mock_explosion_type = 0;
    g_transport_calls = g_roster_calls = g_fx_calls = g_burst_calls = 0;
    g_last_ship = 0;
    g_scoped_director_faction_during_transport = 0;
    g_scoped_director_roster_during_transport = 0;
    memset(g_last_transport_pos, 0, sizeof g_last_transport_pos);
    memset(g_last_transport_drop, 0, sizeof g_last_transport_drop);
    memset(g_last_transport_target, 0, sizeof g_last_transport_target);
    g_fire_sync_transport_onspawn = 1;
    g_force_reject_last_role = 0;
    g_mock_idle = 1;
    g_mock_headroom = 1;
    g_mock_alive = 1;
    g_force_anchor_z_bad = 0;
    skipped_logs = fallback_logs = landing_logs = preload_ready_logs = preload_deferred_logs = 0;
    g_pkg_request_calls = g_pkg_requested_items = g_lookup_pkg_calls = 0;
    g_pkg_release_calls = g_pkg_released_items = g_pkg_double_free_errors = 0;
    g_remove_entity_calls = g_req_entity_spawn_calls = 0;
    g_last_removed_entity = g_last_spawned_entity = 0u;
    g_last_spawned_resource = 0ULL;
    memset(g_last_spawned_pose, 0, sizeof g_last_spawned_pose);
    g_atte_spawn_seen = g_gunship_spawn_seen = 0u;
    spawn_logs = spawn_summary_logs = spawn_unmapped_logs = transport_spawn_logs = wave_complete_logs = wave_timeout_logs = 0;
    air_run_logs = gunship_spawn_logs = skybox_orbital_logs = 0;
    peer_observe_logs = host_migration_logs = peer_leave_logs = 0;
    g_mock_dead_count = 0;
    g_mock_auth_deny_entity = 0;
    g_mock_send_calls = 0;
    g_mock_last_send_to = 0;
    g_mock_last_send_bytes = 0;
    g_mock_share_has_row = 0;
    g_mock_share_key = 0;
    g_mock_share_bytes = 0;
    memset(g_mock_local_user_mem, 0, sizeof g_mock_local_user_mem);
    uint64_t lp = 1001ULL;
    memcpy(g_mock_local_user_mem + 0xB398u, &lp, 8);
    memcpy(g_mock_local_user_mem + offsetof(HfLocalUser, host_peer), &lp, 8);
    if (g_arena_game) {
        void* uptr = g_mock_local_user_mem;
        memcpy(g_arena_game + CHAOS_LOCAL_USER_RVA, &uptr, 8);
    }
    stopped = 0;
    g_has_session_config = 0;
    g_d12_config_active = 0;
    g_last_bridge_seen_mtime = 0ULL;
    g_last_bridge_seen_text[0] = 0;
    g_hellforge_mods_path[0] = 0;
    g_hellforge_mods_mtime = 0ULL;
    g_detected_mods_mode = CD_MODE_AUTO;
    InterlockedExchange(&g_empire_mode_active, 0L);
    g_host_opts = cd_host_options_defaults();
    g_ultrakill.d11_snapshot_valid = 0;
    g_ultrakill.d12_applied = 0;
    ResetMissionState();
    if (hf) state = hf->game_state(self);
    previous_role = (unsigned)Host();
}

static void Seconds(int n) { for (int i = 0; i < n; i++) Tick(self, 1.0f, NULL); }

/* ---- Pure Policy, Pin, RefMap, Anchor, Tracker, Perception Unit Tests ------------------------------------------ */

static void TestPolicyAndGuards(void)
{
    ChaosConfig c = ChaosDefaults();
    ChaosConfig before = c;
    CHECK(c.enabled == 1 && c.cooldown == 150 && c.grace == 45);
    CHECK(c.total_cap == 12 && c.faction_cap == 6 && c.squad_size == 4 && c.mission_budget == 36);
    CHECK(c.bots_weight == 100 && c.squids_weight == 80 && c.bugs_weight == 100);
    CHECK(c.air_runs_enabled == 1 && c.atte_walker_support == 1);

    const char* invalid[] = {
        "enabled=2", "total_cap=641", "squad_size=0", "squad_size=33", "bug_weight=-1", "squid_weight=201",
        "cooldown_seconds=9", "cooldown_seconds=901", "landing_grace_seconds=5", "landing_grace_seconds=301",
        "mission_budget=0", "mission_budget=25001", "air_runs_enabled=2", "atte_walker_support=2",
        "unknown=1", "enabled=1junk", "enabled=99999999999999999999999", "enabled=", "=1"
    };
    for (unsigned i = 0; i < sizeof invalid / sizeof *invalid; i++) {
        CHECK(!ChaosParse(&c, invalid[i]));
        CHECK(!memcmp(&c, &before, sizeof c));
    }
    CHECK(ChaosParse(&c, "cooldown_seconds=10\r\n") && c.cooldown == 10);
    CHECK(ChaosParse(&c, "landing_grace_seconds=6\n") && c.grace == 6);
    CHECK(ChaosParse(&c, "squad_size=24\n") && c.squad_size == 24);
    CHECK(ChaosParse(&c, "mission_budget=25000\n") && c.mission_budget == 25000);
    CHECK(ChaosParse(&c, "air_runs_enabled=0\n") && c.air_runs_enabled == 0);
    CHECK(ChaosParse(&c, "atte_walker_support=0\n") && c.atte_walker_support == 0);
    CHECK(ChaosParse(&c, "air_runs_enabled=1\n") && c.air_runs_enabled == 1);
    CHECK(ChaosParse(&c, "atte_walker_support=1\n") && c.atte_walker_support == 1);
    CHECK(ChaosParse(&c, "cooldown_seconds=900") && c.cooldown == 900);
    CHECK(ChaosParse(&c, "landing_grace_seconds=300") && c.grace == 300);

    for (int native = 0; native < 3; native++) {
        for (int d = 1; d <= 11; d++) {
            int chosen = ChaosChoose(&c, native, d, 12345u);
            CHECK(chosen >= 0 && chosen < 3 && chosen != native);
        }
    }
    CHECK(ChaosWeight(&c, CHAOS_SQUIDS, 3) == 56 && ChaosWeight(&c, CHAOS_SQUIDS, 5) == 80 &&
          ChaosWeight(&c, CHAOS_SQUIDS, 9) == 112);

    /* Ref-map < 75% capacity guard */
    uint8_t map[128 * 16];
    uint32_t used = 0;
    int already = 0;
    memset(map, 0, sizeof map);
    for (uint32_t i = 0; i < 94; i++) {
        uint64_t k = 0x1000ULL + i;
        memcpy(map + i * 16u, &k, 8);
    }
    CHECK(ChaosRefMapHasHeadroom(map, 128u, 0ULL, 0x9999ULL, &used, &already) == 1 && used == 94u && !already);
    CHECK(ChaosRefMapHasHeadroom(map, 128u, 0ULL, 0x1005ULL, &used, &already) == 1 && already == 1);
    /* Adding 95th entry makes post-insert 96/128 == 75.0% -> must refuse */
    uint64_t k95 = 0x2000ULL;
    memcpy(map + 94u * 16u, &k95, 8);
    CHECK(ChaosRefMapHasHeadroom(map, 128u, 0ULL, 0x9999ULL, &used, &already) == 0 && used == 95u);
    CHECK(ChaosRefMapHasHeadroom(map, 128u, 0ULL, 0x1005ULL, &used, &already) == 1);

    /* Anchor geometry check: 38..62m from target player, >=28m from all living, |dz|<=25m */
    float living[2][3] = {{100.0f, 200.0f, 10.0f}, {150.0f, 240.0f, 10.0f}};
    float good[3] = {150.0f, 200.0f, 12.0f};      /* 50m from P0, 40m from P1, dz=2 */
    float too_close_all[3] = {150.0f, 215.0f, 10.0f}; /* 52.2m from P0, 25m from P1 -> fail */
    float too_far[3] = {170.0f, 200.0f, 10.0f};   /* 70m from P0 -> fail */
    float too_near[3] = {130.0f, 200.0f, 10.0f};  /* 30m from P0 -> fail */
    float too_steep[3] = {150.0f, 200.0f, 36.0f}; /* dz=26m -> fail */
    float zero_pt[3] = {0.0f, 0.0f, 0.0f};
    CHECK(ChaosAnchorValid(good, living[0], living, 2) == 1);
    CHECK(ChaosAnchorValid(too_close_all, living[0], living, 2) == 0);
    CHECK(ChaosAnchorValid(too_far, living[0], living, 2) == 0);
    CHECK(ChaosAnchorValid(too_near, living[0], living, 2) == 0);
    CHECK(ChaosAnchorValid(too_steep, living[0], living, 2) == 0);
    CHECK(ChaosAnchorValid(zero_pt, living[0], living, 2) == 0);

    /* Population tracker & reservation */
    ChaosTracker tr;
    ChaosTrackerReset(&tr);
    ChaosTrackerReserveWave(&tr, CHAOS_BOTS, 4);
    CHECK(ChaosEffectiveLiveTotal(&tr) == 4 && tr.mission_spawned == 4);
    CHECK(ChaosTrackerRecordSpawn(&tr, CHAOS_BOTS, 1001u, 1) == 1);
    CHECK(ChaosTrackerRecordSpawn(&tr, CHAOS_BOTS, 1001u, 1) == 0); /* dedupe */
    CHECK(tr.live[CHAOS_BOTS] == 1 && tr.reserved[CHAOS_BOTS] == 3 && tr.mission_spawned == 4);
    ChaosTrackerReleaseUnusedReservations(&tr, CHAOS_BOTS);
    CHECK(tr.reserved[CHAOS_BOTS] == 0 && tr.mission_spawned == 1 && tr.live[CHAOS_BOTS] == 1);

    /* Mutual hostility ignore_mask narrowing (3/4/5-way) */
    uint32_t pmask = 0x1u, mbots = 0x2u, msquids = 0x4u, mbugs = 0x8u;
    uint32_t all_e = mbots | msquids | mbugs;
    CHECK(ChaosNarrowIgnoreMask(0x1Eu, mbots, all_e, pmask) == (0x10u | mbots));   /* ignores neutral+bots, fights bugs+squids+players */
    CHECK(ChaosNarrowIgnoreMask(0x1Eu, msquids, all_e, pmask) == (0x10u | msquids));
    CHECK(ChaosNarrowIgnoreMask(0x1Eu, mbugs, all_e, pmask) == (0x10u | mbugs));

    /* Enemy classifier checks */
    CHECK(ChaosEnemyFamily(0xDB90077E76FAA025ull) == CHAOS_BOTS && ChaosIsTransportResource(0xDB90077E76FAA025ull));
    CHECK(ChaosEnemyFamily(0x74E2285C01DA4F71ull) == CHAOS_SQUIDS && ChaosIsTransportResource(0x74E2285C01DA4F71ull));
    CHECK(ChaosEnemyFamily(0x51EEA86BF6997E4Eull) == CHAOS_BUGS && !ChaosIsTransportResource(0x51EEA86BF6997E4Eull));
    CHECK(ChaosEnemyFamily(CHAOS_ENTITY_AVATAR) == -1);
}

static void TestFailClosedPinsAndResidencyGate(void)
{
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 5u);
    ResetMockCountersAndModState();

    uint32_t bad_rva = 0;
    const char* bad_name = NULL;
    CHECK(ChaosVerifyCodePins(MockReadCode, (uintptr_t)g_arena_game, kArenaGameSize, &bad_rva, &bad_name) == 1);

    /* Flip 1 byte in each of the 10 pins and confirm fail-closed detection */
    for (int i = 0; i < CPIN_COUNT; i++) {
        g_arena_game[kChaosCodePins[i].rva + 7u] ^= 0xFFu;
        CHECK(ChaosVerifyCodePins(MockReadCode, (uintptr_t)g_arena_game, kArenaGameSize, &bad_rva, &bad_name) == 0);
        CHECK(bad_rva == kChaosCodePins[i].rva);
        g_arena_game[kChaosCodePins[i].rva + 7u] ^= 0xFFu;
    }

    /* Fail-closed Tick when pin fails: zero calls & zero writes */
    g_arena_game[kChaosCodePins[CPIN_SPAWN_TRANSPORT].rva] ^= 0x01u;
    role = HF_SESSION_HOST;
    game_state = HF_STATE_MISSION;
    Seconds(60);
    CHECK(!g_pins_ok && !g_transport_calls && !g_roster_calls && !g_fx_calls);

    /* Restore pin and verify preloader checks both ArePackagesIdle and parts <= 1024 / state == 4 */
    g_arena_game[kChaosCodePins[CPIN_SPAWN_TRANSPORT].rva] ^= 0x01u;
    ResetMockCountersAndModState();
    CHECK(ProveChaosRuntime() == 1);

    g_mock_idle = 0; /* Packages still streaming */
    PreloadForeignFactionPackages((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 1.0f, HF_STATE_MISSION);
    CHECK(!g_faction_resident[CHAOS_BOTS] && !g_faction_resident[CHAOS_SQUIDS] && preload_ready_logs == 0u);

    g_mock_idle = 1;
    PreloadForeignFactionPackages((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 1.0f, HF_STATE_MISSION);
    CHECK(g_faction_resident[CHAOS_BOTS] && g_faction_resident[CHAOS_SQUIDS] && g_preload_built[CHAOS_BUGS] &&
          preload_ready_logs == 2u);

    /* Unrelated engine streaming flips idle=0, then recovers idle=1 -> latched residency stays 1 and logs once */
    g_mock_idle = 0;
    PreloadForeignFactionPackages((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 1.0f, HF_STATE_MISSION);
    CHECK(g_faction_resident[CHAOS_BOTS] && g_faction_resident[CHAOS_SQUIDS] && preload_ready_logs == 2u);
    g_mock_idle = 1;
    PreloadForeignFactionPackages((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 1.0f, HF_STATE_MISSION);
    CHECK(g_faction_resident[CHAOS_BOTS] && g_faction_resident[CHAOS_SQUIDS] && preload_ready_logs == 2u);

    /* Clear mission state -> verify parts == 1025 and state != 4 fail residency even when idle=1 */
    ResetMissionState();
    for(int k=0;k<32 && g_ship_release_retries;k++)ReleaseChaosOwnedPackages((uintptr_t)g_arena_game);
    CHECK(!g_chaos_owned_pkg_count);
    AddExeResidentPkg(kBaseFactionPackages[CHAOS_BOTS][0], 1025u, 4u);
    PreloadForeignFactionPackages((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 1.0f, HF_STATE_MISSION);
    CHECK(!g_faction_resident[CHAOS_BOTS] && g_faction_resident[CHAOS_SQUIDS]);

    ResetMissionState();
    for(int k=0;k<32 && g_ship_release_retries;k++)ReleaseChaosOwnedPackages((uintptr_t)g_arena_game);
    AddExeResidentPkg(kBaseFactionPackages[CHAOS_BOTS][0], 4u, 3u);
    PreloadForeignFactionPackages((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 1.0f, HF_STATE_MISSION);
    CHECK(!g_faction_resident[CHAOS_BOTS]);
}

static void TestSpawnersFallbacksAndJoiner(void)
{
    /* Native = Bugs -> test Joiner preloads only, no spawns; then Host Bots Dropship + 22s fallback */
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 5u);
    ResetMockCountersAndModState();
    config = ChaosDefaults();
    config.grace = 15;
    config.cooldown = 40;
    config.squids_weight = 0; /* force Bots only */
    config.bots_weight = 100;
    Publish();
    ChaosReset(&clock_state, &config);

    role = HF_SESSION_JOINER;
    game_state = HF_STATE_MISSION;
    Seconds(20);
    CHECK(g_faction_resident[CHAOS_BOTS] && g_faction_resident[CHAOS_SQUIDS]); /* peer preloaded */
    CHECK(g_transport_calls == 0 && g_roster_calls == 0 && g_fx_calls == 0); /* never spawns as joiner */

    /* Leave mission cleanly -> fresh Host waits for living player -> latches landed on game thread without HF_ON_PLAYER_SPAWN */
    game_state = HF_STATE_SHIP;
    Seconds(1);
    role = HF_SESSION_HOST;
    game_state = HF_STATE_MISSION;
    g_mock_alive = 0;
    Seconds(2);
    CHECK(!landed && landing_logs == 0u);
    g_mock_alive = 1;
    g_fire_sync_transport_onspawn = 1;
    g_force_reject_last_role = 1; /* simulate SelectRosterIndex returning -1 on 4th slot -> Verify repair */
    Seconds(1);
    CHECK(landed == 1u && landing_logs == 1u && g_transport_calls == 0);
    Seconds(13);
    CHECK(g_transport_calls == 0);
    Seconds(1);
    CHECK(landing_logs == 1u && g_transport_calls == 1 && g_last_ship == CHAOS_ENTITY_DROPSHIP);
    CHECK(g_scoped_director_faction_during_transport == CHAOS_NATIVE_BOTS_BIT);
    CHECK(g_scoped_director_roster_during_transport == (uint64_t)(uintptr_t)(g_arena_game + CHAOS_ROSTER_BOTS_RVA));
    CHECK(ReadU32((uintptr_t)g_director_mem + 0x518BCu, 0u) == CHAOS_NATIVE_BUGS_BIT); /* restored immediately */
    uint64_t restored_roster = 0;
    memcpy(&restored_roster, g_director_mem + 0x660u, 8);
    CHECK(restored_roster == (uint64_t)(uintptr_t)(g_arena_game + CHAOS_ROSTER_BUGS_RVA));
    /* Verify arg7 = anchor (drop_pos) and arg8 = player_pos (target_pos) */
    CHECK(memcmp(g_last_transport_drop, g_last_transport_pos, 12) == 0);
    CHECK(fabsf(g_last_transport_target[0] - 100.0f) < 0.01f &&
          fabsf(g_last_transport_target[1] - 200.0f) < 0.01f &&
          fabsf(g_last_transport_target[2] - 10.0f) < 0.01f);
    CHECK(g_mock_explosion_calls == 1 && g_mock_explosion_type == CHAOS_EXPLOSION_G3_SMOKE);
    /* Verify PassengerComponent cargo slot 0 was patched to faction=3 (Bots) & rejected slot repaired */
    uint32_t pass_fac = 0, pass_cnt = 0;
    memcpy(&pass_fac, g_pass_cargo_mem + 0x00u, 4);
    memcpy(&pass_cnt, g_pass_cargo_mem + 0x04u, 4);
    CHECK(pass_fac == 3u && pass_cnt == 4u && g_pending.cargo_patched == 1);
    for (uint32_t k = 0; k < 4u; k++) {
        uint32_t cr = 0, sr = 0;
        memcpy(&cr, g_pass_cargo_mem + 0x08u + (size_t)k * 4u, 4);
        memcpy(&sr, g_pass_seats_mem + 0x80u + (size_t)k * 4u, 4);
        CHECK(cr <= 20u && sr == cr);
    }

    /* Advance 22s with 0 unloaded troops -> closes unloaded transport wave cleanly with 0 bare-ground ghost spawns */
    HfSpawnEvent ship_ev = {0};
    ship_ev.info.size = sizeof ship_ev;
    ship_ev.entity = 777u; ship_ev.resource = CHAOS_ENTITY_DROPSHIP; ship_ev.authority = 1;
    OnSpawn(self, (const HfEventInfo*)&ship_ev, NULL); /* transport hull must NOT count as unloaded troop! */
    CHECK(g_pending.ship_seen == 1 && g_pending.ship_entity != ship_ev.entity && g_pending.unloaded_count == 0 && transport_spawn_logs == 2u);
    Seconds(21);
    CHECK(g_roster_calls == 0);
    Seconds(1);
    CHECK(!g_pending.active && g_roster_calls == 0 && fallback_logs == 0u &&
          wave_timeout_logs == 1u && g_tracker.mission_spawned == 0);

    /* Squid scoped director=4 + roster=Squids + immediate restore + non-sync OnSpawn cargo patch + unload logs */
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 5u);
    ResetMockCountersAndModState();
    g_fire_sync_transport_onspawn = 0; /* exercise post-call PassengerComponent prev_active fallback */
    config = ChaosDefaults(); config.grace = 15; config.cooldown = 30;
    config.bots_weight = 0; config.squids_weight = 100;
    Publish();
    ChaosReset(&clock_state, &config);
    role = HF_SESSION_HOST;
    Seconds(15);
    CHECK(landed == 1u && landing_logs == 1u);
    CHECK(g_transport_calls == 1 && g_last_ship == CHAOS_ENTITY_WARPSHIP);
    CHECK(g_scoped_director_faction_during_transport == CHAOS_NATIVE_SQUIDS_BIT);
    CHECK(g_scoped_director_roster_during_transport == (uint64_t)(uintptr_t)(g_arena_game + CHAOS_ROSTER_SQUIDS_RVA));
    CHECK(ReadU32((uintptr_t)g_director_mem + 0x518BCu, 0u) == CHAOS_NATIVE_BUGS_BIT);
    memcpy(&restored_roster, g_director_mem + 0x660u, 8);
    CHECK(restored_roster == (uint64_t)(uintptr_t)(g_arena_game + CHAOS_ROSTER_BUGS_RVA));
    CHECK(memcmp(g_last_transport_drop, g_last_transport_pos, 12) == 0);
    CHECK(fabsf(g_last_transport_target[0] - 100.0f) < 0.01f &&
          fabsf(g_last_transport_target[1] - 200.0f) < 0.01f);
    memcpy(&pass_fac, g_pass_cargo_mem + 0x00u, 4);
    memcpy(&pass_cnt, g_pass_cargo_mem + 0x04u, 4);
    CHECK(pass_fac == 4u && pass_cnt == 4u && g_pending.cargo_patched == 1);
    for (uint32_t k = 0; k < 4u; k++) {
        uint32_t cr = 0;
        memcpy(&cr, g_pass_cargo_mem + 0x08u + (size_t)k * 4u, 4);
        CHECK(cr <= 15u);
    }

    /* Exercise OnSpawn diagnostics while active: unmapped (auth=1 & auth=0), native ignored, then 4 Squid troops complete wave */
    HfSpawnEvent bad_ev = {0};
    bad_ev.info.size = sizeof bad_ev;
    bad_ev.entity = 9001u; bad_ev.resource = 0x1122334455667788ULL; bad_ev.authority = 1;
    OnSpawn(self, (const HfEventInfo*)&bad_ev, NULL);
    bad_ev.entity = 9002u; bad_ev.resource = 0x905809a4c28d8a45ULL; bad_ev.authority = 0;
    OnSpawn(self, (const HfEventInfo*)&bad_ev, NULL);
    bad_ev.entity = 9003u; bad_ev.resource = 0x51eea86bf6997e4eULL; bad_ev.authority = 1; /* native Bug ignored */
    OnSpawn(self, (const HfEventInfo*)&bad_ev, NULL);
    CHECK(spawn_unmapped_logs == 2u && spawn_logs == 0u && g_pending.unloaded_count == 0);

    for (uint32_t s = 0; s < 4u; s++) {
        HfSpawnEvent tr_ev = {0};
        tr_ev.info.size = sizeof tr_ev;
        tr_ev.entity = 1200u + s;
        tr_ev.resource = (s == 3u) ? g_rosters[CHAOS_SQUIDS][0].entity_hash : 0x905809a4c28d8a45ULL;
        tr_ev.authority = 1;
        OnSpawn(self, (const HfEventInfo*)&tr_ev, NULL);
    }
    CHECK(spawn_logs == 0u && g_spawn_log_agg.window_total == 4u && g_spawn_log_agg.window_wave == 4u &&
          g_pending.unloaded_count == 4 && g_tracker.live[CHAOS_SQUIDS] == 4);
    Seconds(1);
    CHECK(!g_pending.active && spawn_summary_logs == 1u && g_spawn_log_agg.window_total == 0u &&
          wave_complete_logs == 1u && wave_timeout_logs == 0u && fallback_logs == 0u);

    /* Late foreign spawn aggregates cleanly without per-unit CHAOS_SPAWN disk spam */
    HfSpawnEvent late_ev = {0};
    late_ev.info.size = sizeof late_ev;
    late_ev.entity = 1300u; late_ev.resource = 0x4019623142351cb6ULL; late_ev.authority = 1;
    OnSpawn(self, (const HfEventInfo*)&late_ev, NULL);
    CHECK(spawn_logs == 0u && g_spawn_log_agg.window_total == 1u && g_spawn_log_agg.window_late == 1u &&
          g_tracker.live[CHAOS_BOTS] == 1 && g_tracker.mission_spawned == 5);

    /* Leaving mission to ship flushes mission_reset summary and resets landed + latched residency safely */
    game_state = HF_STATE_SHIP;
    Seconds(1);
    CHECK(spawn_summary_logs == 2u && g_spawn_log_agg.window_total == 0u);
    CHECK(!landed && !g_faction_resident[CHAOS_BOTS] && !g_faction_resident[CHAOS_SQUIDS]);
    game_state = HF_STATE_MISSION;

    /* Bug breach on Automaton planet -> TriggerParticleFx(0x7B) + TriggerBreachBurst(0x7B) + SpawnRosterRow(0x24, kind=3, ~3.5s) */
    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT, 5u);
    ResetMockCountersAndModState();
    config = ChaosDefaults(); config.grace = 15; config.cooldown = 30;
    config.squids_weight = 0; config.bugs_weight = 100;
    Publish();
    ChaosReset(&clock_state, &config);
    role = HF_SESSION_HOST;
    Seconds(15);
    CHECK(g_transport_calls == 0 && g_roster_calls == 0);
    Seconds(9);
    CHECK(g_fx_calls == 3 && g_burst_calls == 3);
    CHECK(g_roster_calls == 4 && g_last_roster_flags == 0x24u && g_last_roster_kind == 3u);
    CHECK(g_last_roster_delays[0] == 0.0f && g_last_roster_delays[3] == 0.0f);

    /* Busy transport queue (q >= 8) on flat unoccluded terrain with no outpost holds cleanly (0 bare-ground spawns) */
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 5u);
    ResetMockCountersAndModState();
    config = ChaosDefaults(); config.grace = 15; config.cooldown = 30;
    config.bots_weight = 100; config.squids_weight = 0;
    Publish();
    ChaosReset(&clock_state, &config);
    uint32_t busy_q = 8u;
    memcpy(g_em_mem + 0x918u, &busy_q, 4);
    role = HF_SESSION_HOST;
    Seconds(15);
    CHECK(g_transport_calls == 0 && g_roster_calls == 0 && !g_pending.active);
}

static void TestPerceptionMultiWay(void)
{
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 5u);
    ResetMockCountersAndModState();

    /* Setup BHV_FACTIONS: 0=Player, 1=Sentry(friendly), 2=Bug, 3=Bot, 4=Squid */
    void* p = g_fac_mgr_mem; memcpy(g_arena_game + CHAOS_FACTIONS_RVA, &p, 8);
    p = g_perc_mgr_mem; memcpy(g_arena_game + CHAOS_PERCEPTION_RVA, &p, 8);

    uint32_t fcount = 5u;
    uint32_t cap = 32u, empty = 0xFFFFFFFFu, mult = 1u;
    void* fdescs = g_fac_desc_ptrs;
    void* fmasks = g_fac_masks;
    void* fbptr = g_fac_buckets;
    memset(g_fac_buckets, 0xFF, sizeof g_fac_buckets);
    memcpy(g_fac_mgr_mem + 0x12040u, &fcount, 4);
    memcpy(g_fac_mgr_mem + 0x12050u + 0, &fbptr, 8);
    memcpy(g_fac_mgr_mem + 0x12050u + 8, &cap, 4);
    memcpy(g_fac_mgr_mem + 0x12050u + 12, &empty, 4);
    memcpy(g_fac_mgr_mem + 0x12050u + 16, &mult, 4);
    memcpy(g_fac_mgr_mem + 0x12068u, &fdescs, 8);
    memcpy(g_fac_mgr_mem + 0x12078u, &fmasks, 8);

    uint64_t resources[5] = {
        CHAOS_ENTITY_AVATAR,
        0x1111222233334444ull, /* Sentry / SEAF */
        0x51eea86bf6997e4eull, /* Scavenger (Bug) */
        0x4019623142351cb6ull, /* Trooper (Bot) */
        0x905809a4c28d8a45ull  /* Voteless (Squid) */
    };
    uint32_t entities[5] = {101u, 102u, 201u, 301u, 401u};
    uint32_t fmask_vals[5] = {0x1u, 0x1u, 0x2u, 0x4u, 0x8u};
    uint32_t orig_perc_ignores[5] = {0x1u, 0x1u, 0x1Eu, 0x1Eu, 0x1Eu}; /* Enemies ignore 0x2|0x4|0x8|0x10 */

    for (uint32_t i = 0; i < 5; i++) {
        memset(&g_fac_descs_storage[i], 0, sizeof g_fac_descs_storage[i]);
        g_fac_descs_storage[i].resource = resources[i];
        g_fac_descs_storage[i].entity = entities[i];
        g_fac_desc_ptrs[i] = &g_fac_descs_storage[i];
        g_fac_masks[i] = fmask_vals[i];
        uint32_t slot = entities[i] % 32u;
        g_fac_buckets[slot].k = entities[i];
        g_fac_buckets[slot].v = i;

        g_perc_descs_storage[i] = g_fac_descs_storage[i];
        g_perc_desc_ptrs[i] = &g_perc_descs_storage[i];
        uint8_t* rec = g_perc_records_mem + (size_t)i * CHAOS_PERCEPTION_STRIDE;
        uint8_t active = 1u;
        memcpy(rec + 0x13E8u, &orig_perc_ignores[i], 4);
        memcpy(rec + 0x13F0u, &active, 1);
    }

    void* pdescs = g_perc_desc_ptrs;
    void* precs = g_perc_records_mem;
    memcpy(g_perc_mgr_mem + 0x20u, &fcount, 4);
    memcpy(g_perc_mgr_mem + 0x48u, &pdescs, 8);
    memcpy(g_perc_mgr_mem + 0x50u, &precs, 8);

    UpdatePerceptionHostility((uintptr_t)g_arena_game);

    /* Verify BHV_FACTIONS completely untouched */
    for (int i = 0; i < 5; i++) CHECK(g_fac_masks[i] == fmask_vals[i]);
    /* Player and sentry stay unchanged. Enemies keep their faction and neutral bits. */
    const uint32_t expected_masks[] = {1u, 1u, 0x12u, 0x14u, 0x18u};
    for (unsigned i = 0; i < 5; ++i) {
        uint32_t mask;
        memcpy(&mask, g_perc_records_mem + i * CHAOS_PERCEPTION_STRIDE + 0x13E8u, sizeof mask);
        CHECK(mask == expected_masks[i]);
    }

    /* Perception supplements the known-resource census, including unknown AI,
     * and must clear when enemies disappear instead of starving later waves. */
    CHECK(g_last_active_perceivers == 4u);
    g_em_snap.valid = 1;
    g_em_snap.em_walking_ai_slots = 2u;
    UpdatePerceptionHostility((uintptr_t)g_arena_game);
    CHECK(g_em_snap.walking_ai_slots == 4u && g_em_snap.perc_ai_slots == 4u);
    for (int i = 2; i < 5; ++i) {
        g_fac_descs_storage[i].resource = 0x1111222233334444ull;
        g_perc_descs_storage[i].resource = 0x1111222233334444ull;
    }
    UpdatePerceptionHostility((uintptr_t)g_arena_game);
    CHECK(g_last_active_perceivers == 4u); /* Census does not depend on recognized enemy factions. */
    g_perc_descs_storage[2].entity = 0u;
    g_perc_descs_storage[3].entity = 0xFFFFFFFFu;
    UpdatePerceptionHostility((uintptr_t)g_arena_game);
    CHECK(g_last_active_perceivers == 2u);
    uint32_t zero_perceivers = 0u;
    memcpy(g_perc_mgr_mem + 0x20u, &zero_perceivers, 4u);
    UpdatePerceptionHostility((uintptr_t)g_arena_game);
    CHECK(g_last_active_perceivers == 0u && g_em_snap.perc_ai_slots == 0u);
    CHECK(g_em_snap.walking_ai_slots == 2u); /* Still retain the EM AI census. */
    g_em_snap.valid = 0;
}

static void SetMockLobbyPeers(uint32_t count, const uint64_t peers[4])
{
    memcpy(g_pm_mem + 0x84u, &count, 4);
    for (uint32_t i = 0; i < 4u; i++) {
        uint64_t p = (i < count) ? peers[i] : 0ULL;
        memcpy(g_pm_mem + 0x2C8u + (uintptr_t)i * 0x38u, &p, 8);
    }
}

static void TestIncompleteGroundRoster(void)
{
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 11u);
    role = HF_SESSION_HOST;
    game_state = HF_STATE_MISSION;
    ResetMockCountersAndModState();
    config = ChaosDefaults();
    g_native_faction = CHAOS_BUGS;
    uintptr_t game = (uintptr_t)g_arena_game, director = (uintptr_t)g_director_mem;
    CHECK(ResolveCuratedRosterForFaction(game, CHAOS_BOTS));
    g_faction_resident[CHAOS_BOTS] = 1;
    float lz[3] = {180, 200, 10}, target[3] = {100, 200, 10};
    clock_state.age = 35;
    ChaosActiveDropZone* dz = ChaosOpenDropZone(CHAOS_BOTS, 5010, 0, lz, target);
    CHECK(dz && dz->ship_bound);
    FixtureTransform(dz->ship_eid, lz);
    int row = 0;
    CHECK(ChaosEnqueueSpecificDiegeticJobs(CHAOS_BOTS, &row, 1, 0x3Cu, lz, target,
          0, 0, CHAOS_DELIVERY_DROPZONE_ESCORT, 0, dz->id, dz->touchdown_age) == 1);
    unsigned calls = g_roster_calls, held = g_delivery_stats.peer_deferrals;
    uint32_t passenger = g_spawn_queue.jobs[g_spawn_queue.head].passenger_id;

    /* A join during approach leaves one known peer and one empty slot. */
    uint64_t peers[4] = {1001, 2002, 0};
    SetMockLobbyPeers(3, peers);
    clock_state.age = 40;
    for (int i = 0; i < CHAOS_MAX_PEERS; ++i) CHECK(!g_peer_sync[i].active);
    DrainTheaterSpawnQueue(game, director);
    CHECK(g_roster_calls == calls);
    CHECK(!dz->touchdown_verified && g_spawn_queue.count == 1);
    CHECK(g_delivery_stats.peer_deferrals > held && !g_peer_sync[0].active);

    /* The ordinary hello grace starts with the first complete roster. */
    peers[2] = 3003;
    SetMockLobbyPeers(3, peers);
    clock_state.age = 41;
    DrainTheaterSpawnQueue(game, director);
    CHECK(g_peer_sync[0].peer == 2002 && g_peer_sync[0].joined_age == 41);
    clock_state.age += CHAOS_LATE_JOIN_HELLO_S - 0.1;
    DrainTheaterSpawnQueue(game, director);
    CHECK(g_roster_calls == calls && g_spawn_queue.count == 1 &&
          g_spawn_queue.jobs[g_spawn_queue.head].passenger_id == passenger);
    clock_state.age = 41 + CHAOS_LATE_JOIN_HELLO_S;
    DrainTheaterSpawnQueue(game, director);
    CHECK(g_roster_calls == calls + 1 && dz->touchdown_verified && !g_spawn_queue.count);
    ResetMissionState();
}

static void TestStrictPeerRoster(void)
{
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 5u);
    role = HF_SESSION_HOST;
    game_state = HF_STATE_MISSION;
    ResetMockCountersAndModState();
    uintptr_t game = (uintptr_t)g_arena_game;
    const uint64_t peers[4] = {1001, 2002, 3003, 4004};
    const uint64_t bad[][4] = {{1001, 0}, {1001, 1001}, {2002, 3003}, {1001, 2002, 2002}};
    SetMockLobbyPeers(2, peers);
    CHECK(!PeersReadyForAuxMask(game, CHAOS_RES_MASK_EAGLE));
    HfMessageEvent e = {0};
    e.info.size = sizeof e; e.info.kind = HF_ON_MESSAGE; e.from = peers[1];
    ChaosPeerMsg msg = {CHAOS_SYNC_MAGIC, CHAOS_SYNC_VERSION, CHAOS_MSG_PEER_STATUS,
                        CHAOS_RES_MASK_EAGLE, 1u, {0}, g_mission_epoch};
    memcpy(e.data, &msg, sizeof msg); e.bytes = sizeof msg;
    OnMessage(self, &e.info, NULL);
    CHECK(PeersReadyForAuxMask(game, CHAOS_RES_MASK_EAGLE));
    ChaosPeerSync saved[CHAOS_MAX_PEERS];
    memcpy(saved, g_peer_sync, sizeof saved);
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        SetMockLobbyPeers(i == 3 ? 3 : 2, bad[i]);
        CHECK(!PeersReadyForAuxMask(game, CHAOS_RES_MASK_EAGLE));
        ReconcilePeers(game);
        CHECK(!memcmp(saved, g_peer_sync, sizeof saved));
    }
    SetMockLobbyPeers(2, peers);
    memset(g_mock_local_user_mem + 0xB398u, 0, 8);
    CHECK(!PeersReadyForAuxMask(game, CHAOS_RES_MASK_EAGLE));
    CHECK(!memcmp(saved, g_peer_sync, sizeof saved));
    memcpy(g_mock_local_user_mem + 0xB398u, peers, 8);
    g_mock_fail_read_addr = (uintptr_t)g_pm_mem + 0x2C8u + 0x38u;
    g_mock_fail_read_countdown = 0;
    CHECK(!PeersReadyForAuxMask(game, CHAOS_RES_MASK_EAGLE));
    CHECK(!memcmp(saved, g_peer_sync, sizeof saved));
    /* A second observation would lose the peer between admission and reconciliation. */
    unsigned failures = ref_failures;
    g_mock_fail_read_countdown = 1;
    CHECK(PeersReadyForAuxMask(game, CHAOS_RES_MASK_EAGLE));
    CHECK(!g_mock_fail_read_countdown && ref_failures == failures);
    g_mock_fail_read_addr = 0;
    g_mock_fail_read_countdown = -1;
    SetMockLobbyPeers(1, peers);
    CHECK(PeersReadyForAuxMask(game, CHAOS_RES_MASK_EAGLE) && peer_leave_logs == 1);
    SetMockLobbyPeers(2, peers);
    CHECK(!PeersReadyForAuxMask(game, CHAOS_RES_MASK_EAGLE));
    OnMessage(self, &e.info, NULL);
    CHECK(PeersReadyForAuxMask(game, CHAOS_RES_MASK_EAGLE));
    role = HF_SESSION_SOLO;
    /* During handoff the session role can change before the declared roster. */
    g_native_faction = CHAOS_BUGS;
    SetMockLobbyPeers(3, (uint64_t[4]){1001, 2002, 0});
    CHECK(!PeersReadyForAuxMask(game, CHAOS_RES_MASK_EAGLE));
    CHECK(!ChaosCargoSafeForPeers(CHAOS_BOTS, ReconcilePeers(game)));
    ChaosUpdateCoopSeenInMission(game);
    CHECK(g_coop_seen_in_mission);
    SetMockLobbyPeers(1, peers);
    CHECK(PeersReadyForAuxMask(game, CHAOS_RES_MASK_EAGLE));
}

static void TestClientStatusHeartbeat(void)
{
    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT, 11u);
    game_state = HF_STATE_MISSION;
    role = HF_SESSION_JOINER;
    ResetMockCountersAndModState();
    uintptr_t game = (uintptr_t)g_arena_game;
    uint64_t peers[4] = {1001, 2002};
    SetMockLobbyPeers(2, peers);
    g_native_faction = CHAOS_BOTS;
    g_faction_resident[CHAOS_SQUIDS] = g_faction_resident[CHAOS_BUGS] = 1;
    g_air_runs.eagle_pkg_resident = g_air_runs.gunship_pkg_resident = g_atte.pkg_resident = 1;
    uint8_t required = ChaosRequiredClientMask(g_native_faction);
    CHECK((CurrentForeignResidentMask() & required) == required);
    mock_status_ms = 10000;
    SendClientStatusIfNeeded(game_state, required);
    CHECK(g_mock_send_calls == 1 && g_mock_last_send_to == HF_TO_HOST &&
          g_mock_last_send_bytes == sizeof(ChaosPeerMsg));
    HfMessageEvent e = {0};
    e.info.size = sizeof e; e.info.kind = HF_ON_MESSAGE; e.from = peers[1];
    e.bytes = g_mock_last_send_bytes;
    memcpy(e.data, g_mock_last_send_buf, e.bytes);

    role = HF_SESSION_HOST;
    HfEventInfo down = {.kind = HF_ON_PLAYER_DOWN};
    OnPlayerChange(self, &down, NULL);
    OnMessage(self, &e.info, NULL);
    g_player_down = 0;
    CHECK(!PeersReadyForAuxMask(game, required));
    role = HF_SESSION_JOINER;
    /* The landing clock stays frozen. Multiple checks on one tick must coalesce. */
    mock_status_ms += 4999;
    SendClientStatusIfNeeded(game_state, required);
    CHECK(g_mock_send_calls == 1);
    ++mock_status_ms;
    SendClientStatusIfNeeded(game_state, required);
    SendClientStatusIfNeeded(game_state, required);
    CHECK(g_mock_send_calls == 2 && !memcmp(e.data, g_mock_last_send_buf, e.bytes));
    role = HF_SESSION_HOST;
    OnMessage(self, &e.info, NULL);
    CHECK(PeersReadyForAuxMask(game, required));

    HandleHostMigration(0, 1);
    OnMessage(self, &e.info, NULL); /* Prior epoch cannot authorize the new host. */
    CHECK(!PeersReadyForAuxMask(game, required));
    role = HF_SESSION_JOINER;
    SendClientStatusIfNeeded(game_state, required);
    CHECK(g_mock_send_calls == 3 && memcmp(e.data, g_mock_last_send_buf, e.bytes));
    memcpy(e.data, g_mock_last_send_buf, e.bytes);
    role = HF_SESSION_HOST;
    peers[1] = 0;
    SetMockLobbyPeers(2, peers);
    OnMessage(self, &e.info, NULL);
    CHECK(!PeersReadyForAuxMask(game, required));
    peers[1] = e.from;
    SetMockLobbyPeers(2, peers);
    CHECK(PeersReadyForAuxMask(game, required));
    /* A complete one-player snapshot really does retire the receipt. The
     * returning peer still has the same epoch, mission state and full mask. */
    SetMockLobbyPeers(1, peers);
    CHECK(PeersReadyForAuxMask(game, required));
    SetMockLobbyPeers(2, peers);
    CHECK(!PeersReadyForAuxMask(game, required));
    role = HF_SESSION_JOINER;
    mock_status_ms += 5000;
    SendClientStatusIfNeeded(game_state, required);
    CHECK(g_mock_send_calls == 4 && !memcmp(e.data, g_mock_last_send_buf, e.bytes));
    role = HF_SESSION_HOST;
    OnMessage(self, &e.info, NULL);
    CHECK(PeersReadyForAuxMask(game, required));
    role = HF_SESSION_JOINER;
    g_air_runs.eagle_pkg_resident = 0;
    SendClientStatusIfNeeded(game_state, required);
    CHECK(g_mock_send_calls == 5);
    memcpy(e.data, g_mock_last_send_buf, e.bytes);
    role = HF_SESSION_HOST;
    OnMessage(self, &e.info, NULL);
    clock_state.age += 300;
    CHECK(!PeersReadyForAuxMask(game, required));
    mock_status_ms = 0;
    role = HF_SESSION_SOLO;
}

static void TestPeerMessageRefusal(HfApi* api)
{
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 5u);
    role = HF_SESSION_HOST;
    game_state = HF_STATE_MISSION;
    ResetMockCountersAndModState();
    subscriptions = ticks = peer_channel_refusals = 0;
    fail_subscription = 6; /* HF_ON_MESSAGE after the five required registrations. */
    CHECK(hellforge_mod_init(api, (HfMod*)&ownership_test_api) == 0 && subscriptions == 7);
    fail_subscription = 0;
    uint64_t peers[4] = {1001, 2002};
    SetMockLobbyPeers(2, peers);
    uintptr_t game = (uintptr_t)g_arena_game;
    ReconcilePeers(game);
    g_peer_sync[0].hello_seen = g_peer_sync[0].in_mission = 1;
    g_peer_sync[0].resident_mask = 0x3fu;
    CHECK(!PeersReadyForAuxMask(game, CHAOS_RES_MASK_ATTE) && peer_channel_refusals == 1);
    g_passenger_hooks_ready = 1;
    g_native_faction = CHAOS_BUGS;
    CHECK(!ChaosCargoSafeForPeers(CHAOS_BOTS, ReconcilePeers(game)));
    SetMockLobbyPeers(1, peers);
    CHECK(PeersReadyForAuxMask(game, CHAOS_RES_MASK_ATTE));
    role = HF_SESSION_SOLO;
}

static void TestHostClientSplitAndLateJoin(HfApi* channel_api)
{
    /* 1. Prepare Mission -> Mission preload gating on Client (HF_SESSION_JOINER):
     *    v0.3.2: ZERO foreign package preloads during HF_STATE_PREPARE_MISSION; preloads smoothly in HF_STATE_MISSION. */
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 5u);
    ResetMockCountersAndModState();
    config = ChaosDefaults(); config.grace = 15; config.cooldown = 30;
    config.bots_weight = 100; config.squids_weight = 0;
    Publish();

    uint64_t peers4[4] = {1001ULL, 2002ULL, 3003ULL, 4004ULL};
    SetMockLobbyPeers(4u, peers4);

    role = HF_SESSION_JOINER;
    game_state = HF_STATE_PREPARE_MISSION;
    Seconds(5);
    CHECK(g_pkg_request_calls > 0u && g_lookup_pkg_calls > 0u);
    CHECK(g_mock_send_calls >= 1u && g_mock_last_send_to == HF_TO_HOST);
    ChaosPeerMsg sent_msg;
    memcpy(&sent_msg, g_mock_last_send_buf, sizeof sent_msg);
    CHECK(ChaosPeerMsgValid(&sent_msg));
    CHECK(sent_msg.in_mission == 0u);
    CHECK(g_transport_calls == 0 && g_roster_calls == 0);

    /* Entering active mission as Joiner paces foreign package preload cleanly and reports in_mission=1 */
    game_state = HF_STATE_MISSION;
    /* Simulate Host already in mission with shared state snapshot */
    ChaosSharedState host_st = {0};
    host_st.magic = CHAOS_SYNC_MAGIC;
    host_st.host_peer = 1001ULL;
    host_st.version = CHAOS_SYNC_VERSION;
    host_st.native_faction = CHAOS_BUGS;
    host_st.landed = 1u;
    host_st.mission_spawned = 12u;
    host_st.attempts = 2u;
    host_st.epoch = 5u;
    host_st.cooldown_rem_ms = 25000;
    g_mock_share_key = CHAOS_SHARE_KEY_STATE;
    g_mock_share_bytes = sizeof host_st;
    memcpy(g_mock_share_val, &host_st, sizeof host_st);
    g_mock_share_has_row = 1;

    Seconds(1);
    CHECK(landed == 1u && g_tracker.mission_spawned == 12 && clock_state.attempts == 2u);
    CHECK(fabs((clock_state.next - clock_state.age) - 25.0) < 0.05);
    Seconds(4);
    CHECK(g_faction_resident[CHAOS_BOTS] && g_faction_resident[CHAOS_SQUIDS]);
    memcpy(&sent_msg, g_mock_last_send_buf, sizeof sent_msg);
    CHECK(sent_msg.in_mission == 1u &&
          (sent_msg.resident_mask & ((1u << CHAOS_BOTS) | (1u << CHAOS_SQUIDS))) ==
              ((1u << CHAOS_BOTS) | (1u << CHAOS_SQUIDS)));
    CHECK(g_transport_calls == 0 && g_roster_calls == 0 && g_fx_calls == 0 && g_burst_calls == 0);

    /* 2. Host + Late Joiner barrier: Host blocks spawn while late-joining peer still preloading, then unblocks */
    game_state = HF_STATE_SHIP;
    Seconds(1);
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 5u);
    ResetMockCountersAndModState();
    config = ChaosDefaults(); config.grace = 15; config.cooldown = 30;
    config.bots_weight = 100; config.squids_weight = 0;
    Publish();
    role = HF_SESSION_HOST;
    game_state = HF_STATE_MISSION;
    uint64_t host_only[4] = {1001ULL, 0ULL, 0ULL, 0ULL};
    SetMockLobbyPeers(1u, host_only);
    Seconds(10); /* Host landed at t=1, clock age ~9s */
    CHECK(landed == 1u && g_mock_share_has_row == 1);

    /* Peer 2002 joins late at t=10s and sends resident_mask=0 (still loading) */
    SetMockLobbyPeers(2u, peers4);
    Seconds(1); /* clock age ~10s, peer registered */
    HfMessageEvent join_msg = {0};
    join_msg.info.size = sizeof join_msg;
    join_msg.info.kind = HF_ON_MESSAGE;
    join_msg.from = 2002ULL;
    ChaosPeerMsg peer_loading = {CHAOS_SYNC_MAGIC, CHAOS_SYNC_VERSION, CHAOS_MSG_PEER_STATUS, 0u, 1u, {0}, g_mission_epoch};
    memcpy(join_msg.data, &peer_loading, sizeof peer_loading);
    join_msg.bytes = sizeof peer_loading;
    OnMessage(self, (const HfEventInfo*)&join_msg, NULL);

    /* Advance past grace=15s -> Host must hold off spawning (peer_and_late_join_barrier_unqualified) */
    Seconds(6);
    CHECK(skipped_logs >= 1u && g_transport_calls == 0 && g_roster_calls == 0);

    /* Peer 3003 also joins, then disconnects cleanly while 2002 finishes Bots preload */
    SetMockLobbyPeers(3u, peers4);
    Seconds(1);
    SetMockLobbyPeers(2u, peers4); /* 3003 disconnects */
    ChaosPeerMsg peer_ready = {CHAOS_SYNC_MAGIC, CHAOS_SYNC_VERSION, CHAOS_MSG_PEER_STATUS,
                               (uint8_t)(1u << CHAOS_BOTS), 1u, {0}, g_mission_epoch};
    memcpy(join_msg.data, &peer_ready, sizeof peer_ready);
    OnMessage(self, (const HfEventInfo*)&join_msg, NULL);

    /* Advance to next cooldown check -> unblocked now that 2002 ready & 3003 pruned; co-op launches real CIS Dropship! */
    g_passenger_hooks_ready = 1;
    Seconds(30);
    CHECK(peer_leave_logs >= 1u && g_transport_calls >= 1u && g_roster_calls == 0u);
    g_passenger_hooks_ready = 0;

    /* Verify is_authority=0 on an entity prevents host cargo/tracker recording */
    g_mock_auth_deny_entity = 7777;
    HfSpawnEvent spoof = {0};
    spoof.info.size = sizeof spoof;
    spoof.entity = 7777u; spoof.resource = g_rosters[CHAOS_BOTS][0].entity_hash; spoof.authority = 1u;
    OnSpawn(self, (const HfEventInfo*)&spoof, NULL);
    CHECK(!ChaosTrackerHasEntity(&g_tracker, 7777u));
    (void)channel_api;
}

static void TestMidMissionHostMigration(void)
{
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 5u);
    role = HF_SESSION_JOINER;
    game_state = HF_STATE_SHIP;
    ResetMockCountersAndModState();
    config = ChaosDefaults(); config.grace = 45; config.cooldown = 40;
    config.total_cap = 8; config.faction_cap = 4; config.squad_size = 4; config.mission_budget = 10;
    config.bots_weight = 100; config.squids_weight = 0;
    Publish();

    uint64_t peers2[4] = {1001ULL, 2002ULL, 0ULL, 0ULL};
    SetMockLobbyPeers(2u, peers2);

    /* Client enters active mission as Joiner and preloads foreign factions */
    game_state = HF_STATE_MISSION;
    Seconds(5);
    CHECK(g_faction_resident[CHAOS_BOTS] && g_faction_resident[CHAOS_SQUIDS] && landed == 1u);

    /* Host had spawned 4 Bots that died earlier + 4 live Bots now replicated (authority=0), then synced shared row mission_spawned=8 */
    for (uint32_t i = 0; i < 4u; i++) {
        HfSpawnEvent rev = {0};
        rev.info.size = sizeof rev;
        rev.entity = 5000u + i;
        rev.resource = g_rosters[CHAOS_BOTS][0].entity_hash;
        rev.authority = 0u; /* replicated from old host */
        OnSpawn(self, (const HfEventInfo*)&rev, NULL);
    }
    ChaosSharedState st = {0};
    st.magic = CHAOS_SYNC_MAGIC; st.version = CHAOS_SYNC_VERSION;
    st.host_peer = 1001ULL;
    st.native_faction = CHAOS_BUGS; st.landed = 1u;
    st.mission_spawned = 8u; st.attempts = 2u; st.epoch = 3u;
    st.cooldown_rem_ms = 12000; /* 12s remaining on cooldown */
    HfShareEvent sev = {0};
    sev.info.size = sizeof sev; sev.info.kind = HF_ON_SHARE;
    sev.key = CHAOS_SHARE_KEY_STATE; sev.bytes = sizeof st;
    memcpy(sev.value, &st, sizeof st);
    OnShare(self, (const HfEventInfo*)&sev, NULL);
    CHECK(peer_observe_logs == 4u && g_tracker.live[CHAOS_BOTS] == 4 && g_tracker.mission_spawned == 8);
    CHECK(g_transport_calls == 0 && g_roster_calls == 0);

    /* Kill one replicated enemy BEFORE migration -> verifies prune tracks live deaths */
    g_mock_dead_entities[g_mock_dead_count++] = 5003u;
    Seconds(1); /* clock_rem drops 12 -> 11s; entity 5003 pruned */
    CHECK(g_tracker.live[CHAOS_BOTS] == 3 && g_tracker.mission_spawned == 8);

    /* Old Host disconnects: Client is promoted to Host MID-MISSION! */
    uint64_t migrated_only[4] = {1001ULL, 0ULL, 0ULL, 0ULL};
    SetMockLobbyPeers(1u, migrated_only);
    role = HF_SESSION_HOST;
    Seconds(1); /* Migration occurs cleanly */
    CHECK(host_migration_logs == 1u);
    CHECK(landed == 1u && landing_logs == 0u); /* did NOT re-trigger CHAOS_LANDING or 45s grace! */
    CHECK(g_faction_resident[CHAOS_BOTS] && g_faction_resident[CHAOS_SQUIDS]);
    CHECK(g_tracker.live[CHAOS_BOTS] == 3 && g_tracker.mission_spawned == 8);

    /* Advance remaining 10s of cooldown: 9s -> nothing spawns; at +1s -> refused by inherited live[BOTS]=3 (rem=1 < min_wave=2)! */
    Seconds(9);
    CHECK(g_transport_calls == 0);
    Seconds(1);
    CHECK(g_transport_calls == 0 && skipped_logs >= 1u);

    /* Kill another inherited Bot (live=2 -> rem=2 >= min_wave=2): next cooldown fires partial 2-bot wave & hits mission_budget=10! */
    g_mock_dead_entities[g_mock_dead_count++] = 5002u;
    Seconds(40);
    CHECK(g_transport_calls == 1 && g_pending.squad_size == 2 && g_tracker.mission_spawned == 10);
    /* Complete Wave 2 dropship unload cleanly (2 Bots spawn -> live=4, mission_spawned=10) */
    for (uint32_t s = 0; s < 2u; s++) {
        HfSpawnEvent w2 = {0};
        w2.info.size = sizeof w2;
        w2.entity = 6000u + s;
        w2.resource = g_rosters[CHAOS_BOTS][0].entity_hash;
        w2.authority = 1u;
        OnSpawn(self, (const HfEventInfo*)&w2, NULL);
    }
    Seconds(1);
    CHECK(!g_pending.active && g_tracker.live[CHAOS_BOTS] == 4 && g_tracker.mission_spawned == 10);
    /* Kill all live enemies so only mission_budget=10 (NOT population_cap) blocks next wave */
    g_mock_dead_entities[g_mock_dead_count++] = 5000u;
    g_mock_dead_entities[g_mock_dead_count++] = 5001u;
    for (uint32_t s = 0; s < 2u; s++) g_mock_dead_entities[g_mock_dead_count++] = 6000u + s;
    /* Next cooldown triggers at t=96s (39 more 1s ticks) -> must refuse for mission_budget (rem=0 < 2) */
    Seconds(39);
    CHECK(g_transport_calls == 1 && skipped_logs >= 2u);

    /* Test Host -> Joiner demotion cancels pending wave safely without crashing or spawning */
    game_state = HF_STATE_SHIP;
    role = HF_SESSION_HOST;
    ResetMockCountersAndModState();
    config = ChaosDefaults(); config.grace = 10; config.cooldown = 20;
    config.bots_weight = 100; config.squids_weight = 0; Publish();
    SetMockLobbyPeers(1u, migrated_only);
    game_state = HF_STATE_MISSION;
    Seconds(10);
    CHECK(g_pending.active == 1 && g_tracker.reserved[CHAOS_BOTS] == 4);
    role = HF_SESSION_JOINER;
    Seconds(1);
    CHECK(host_migration_logs == 1u && !g_pending.active && g_tracker.reserved[CHAOS_BOTS] == 0);
}

static void TestInvasionMissionSoak(void)
{
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 5u);
    role = HF_SESSION_HOST;
    game_state = HF_STATE_SHIP;
    ResetMockCountersAndModState();
    config = ChaosDefaults();
    config.grace = 10;
    config.cooldown = 20;
    config.bugs_weight = 0;
    config.bots_weight = 100;
    config.squids_weight = 0;
    Publish();
    uint64_t peers[4] = {1001};
    SetMockLobbyPeers(1, peers);
    unsigned before = checks;
    for (unsigned i = 0; i < 64; ++i) {
        /* Reuse the ship ID and passenger slots while the mod stays loaded. */
        g_transport_calls = 0;
        int native = i & 1 ? CHAOS_SQUIDS : CHAOS_BUGS;
        uint32_t mask = ChaosDirectorMaskFromFaction(native);
        uintptr_t roster = (uintptr_t)g_arena_game + FactionRosterRva(native);
        memcpy(g_director_mem + 0x518BCu, &mask, sizeof mask);
        memcpy(g_director_mem + 0x660u, &roster, sizeof roster);
        memset(g_pass_comp_mem + 0x10u, 0, 4);
        memset(g_pass_buckets, 0xFF, sizeof g_pass_buckets);
        role = HF_SESSION_HOST;
        game_state = HF_STATE_MISSION;
        Seconds(9);
        CHECK(landed && g_native_faction == native && !g_normal_migration_block);
        CHECK(!g_transport_calls && !g_pending.active);
        Seconds(1);
        CHECK(g_transport_calls == 1 && g_pending.active && g_pending.cargo_patched);
        CHECK(g_tracker.reserved[CHAOS_BOTS] == 4 && clock_state.attempts == 1);
        HfSpawnEvent birth = {0};
        birth.info.size = sizeof birth;
        birth.info.kind = HF_ON_SPAWN;
        birth.entity = 6000;
        birth.resource = g_rosters[CHAOS_BOTS][0].entity_hash;
        birth.authority = 1;
        OnSpawn(self, &birth.info, NULL);
        CHECK(g_tracker.live[CHAOS_BOTS] == 1 && g_tracker.reserved[CHAOS_BOTS] == 3);
        if (i & 2) {
            role = HF_SESSION_JOINER;
            Tick(self, 0.016f, NULL);
            CHECK(!g_pending.active && !g_tracker.reserved[CHAOS_BOTS] && !g_spawn_queue.count);
        }
        if (i & 1) OnMissionEnd(self, NULL, NULL);
        game_state = HF_STATE_SHIP;
        Tick(self, 0.016f, NULL);
        CHECK(!landed && !g_pending.active && !g_spawn_queue.count && !g_tracker.total_live);
        CHECK(!g_tracker.mission_spawned && !g_tracker.reserved[CHAOS_BOTS] && !g_em_snap.valid);
        CHECK(!clock_state.attempts && !clock_state.age && clock_state.next == config.grace);
        CHECK(!g_pkg_double_free_errors && !g_resetting && g_native_faction == -1);
    }
    printf("Invasion soak 64 missions, %u checks\n", checks - before);
}

static int WriteTextWithMtime(const char* path, const char* content, uint64_t mtime_100ns)
{
    FILE* f = fopen(path, "wb");
    if (!f) return 0;
    size_t n = strlen(content);
    size_t wr = fwrite(content, 1, n, f);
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

/* MockProjectAnchor preserves XY. Exercise the same default and custom rings
 * used by real breaches and carriers, with the live tier independent of tech. */
static void TestLauncherRing(void)
{
    const CdHostOptions saved = g_host_opts;
    const int diff = g_last_mission_live_diff;
    const uint32_t rng = g_prng_state;
    const float players[4][3] = {{-300,-300,10}, {300,-300,10}, {-300,300,10}, {300,300,10}};
    static const struct { int tier, living, min_m, max_m, outer; } cases[] = {
        {10,2,55,365,208}, {11,2,55,365,208}, {12,1,55,365,180},
        {12,2,55,365,100}, {12,3,55,365,100}, {12,4,55,365,100},
        {12,2,90,365,208}, {12,4,55,240,240}
    };
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        g_last_mission_live_diff = cases[i].tier;
        g_host_opts.spawn_radius_min_m = cases[i].min_m;
        g_host_opts.spawn_radius_max_m = cases[i].max_m;
        for (int ship = 0; ship <= 1; ++ship) {
            float inner = fmaxf(ship ? 85.f : 75.f, (float)cases[i].min_m);
            float furthest = 0.f;
            g_prng_state = 1;
            for (int j = 0; j < 64; ++j) {
                float anchor[3], target[3];
                CHECK(FindDiegeticRingAnchor((uintptr_t)g_arena_game, players, cases[i].living,
                    ship ? 85.f : 75.f, ship ? 175.f : 150.f, ship ? 65.f : 55.f, 0, anchor, target));
                float r = hypotf(anchor[0] - target[0], anchor[1] - target[1]);
                CHECK(r >= inner - .001f && r <= cases[i].outer);
                if (r > furthest) furthest = r;
            }
            CHECK(furthest > inner + .9f * (cases[i].outer - inner));
        }
    }
    g_prng_state = rng;
    g_last_mission_live_diff = diff;
    g_host_opts = saved;
}

static void TestHostOptionsPresetsAndPrecedence(HfApi* api)
{
    char saved_fixture[1800];
    strcpy(saved_fixture, fixture);

    char mods_dir[1600], folder_mod[1650], unpacked_base[1650], unpacked_pkg[1700], unpacked_mod[1750], host_json[1700];
    snprintf(mods_dir, sizeof mods_dir, "%s\\mods", saved_fixture);
    snprintf(folder_mod, sizeof folder_mod, "%s\\mods\\chaos-invasions", saved_fixture);
    snprintf(unpacked_base, sizeof unpacked_base, "%s\\mods\\.unpacked", saved_fixture);
    snprintf(unpacked_pkg, sizeof unpacked_pkg, "%s\\mods\\.unpacked\\hash031", saved_fixture);
    snprintf(unpacked_mod, sizeof unpacked_mod, "%s\\mods\\.unpacked\\hash031\\chaos-invasions", saved_fixture);
    snprintf(host_json, sizeof host_json, "%s\\mods\\clonedivers-host-options.json", saved_fixture);

    CreateDirectoryA(mods_dir, NULL);
    CreateDirectoryA(folder_mod, NULL);
    CreateDirectoryA(unpacked_base, NULL);
    CreateDirectoryA(unpacked_pkg, NULL);
    CreateDirectoryA(unpacked_mod, NULL);

    const uint64_t t0 = 134200000000000000ULL;

    /* 1. Boot with .unpacked install and chaosIntensity = "off" -> disabled=1, zero spawns in mission! */
    CHECK(WriteTextWithMtime(
        host_json,
        "{\"format\":1,\"chaosIntensity\":\"off\",\"heavySeaf\":\"standard\",\"fasterCorpseCleanup\":true}",
        t0));
    strcpy(fixture, unpacked_mod);
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 5u);
    /* The launcher timer requires a live difficulty as well as the director tier. */
    static uint8_t world[0xAF000], level[0x3000];
    uintptr_t ctx=(uintptr_t)world, lg=(uintptr_t)level;
    memcpy(g_arena_game+CD_LG_CONTEXT_RVA,&ctx,sizeof ctx);
    memcpy(world+CD_LG_CONTEXT_OFF,&lg,sizeof lg);
    level[CD_LG_DIFFICULTY_OFF]=5;
    role = HF_SESSION_SOLO;
    game_state = HF_STATE_MISSION;
    ResetMockCountersAndModState();
    subscriptions = ticks = 0;
    CHECK(hellforge_mod_init(api, (HfMod*)&ownership_test_api) == 0);
    CHECK(config.enabled == 0 && config.cooldown == 150 && config.total_cap == 12);
    Seconds(60);
    CHECK(g_transport_calls == 0 && g_roster_calls == 0 && skipped_logs >= 1u);

    /* 2. Live switch via clonedivers-host-options.json -> "total-war" */
    CHECK(WriteTextWithMtime(
        host_json,
        "{\"format\":1,\"chaosIntensity\":\"total-war\",\"heavySeaf\":\"standard\",\"fasterCorpseCleanup\":true}",
        t0 + 10000000ULL));
    Seconds(2);
    CHECK(config.enabled == 1 && config.cooldown == 45 && config.grace == 8 &&
          config.total_cap == 64 && config.faction_cap == 40 &&
          config.squad_size == 20 && config.mission_budget == 960 &&
          config.squids_weight == 100);
    TestLauncherRing();
    /* Two full launcher ships leave no room for escorts. */
    config.bots_weight = 100; config.squids_weight = 0; Publish();
    g_bridge_user_edit_mtime = 0ULL;
    ChaosReset(&clock_state, &config);
    Seconds(8);
    CHECK(g_transport_calls == 2u && g_pending.is_transport == 1 &&
          g_pending.squad_size == 12 && (g_spawn_queue.count + g_roster_calls) == 0u);

    /* 3. Verify mtime precedence: newer in-game Mod Options Menu edit in ChaosInvasions.values wins */
    char bridge_edit[512];
    snprintf(bridge_edit, sizeof bridge_edit,
             "session=%lu\nenabled=1\ncooldown_seconds=120\nlanding_grace_seconds=45\ntotal_cap=12\n"
             "faction_cap=6\nsquad_size=4\nmission_budget=36\ndroid_weight=100\nsquid_weight=80\nbug_weight=100\n"
             "air_runs_enabled=1\natte_walker_support=1\n",
             token);
    CHECK(WriteTextWithMtime(bridge, bridge_edit, t0 + 50000000ULL));
    Seconds(2);
    CHECK(config.cooldown == 120 && config.squad_size == 4);

    /* Older host options write (t0 + 30s < t0 + 50s) does NOT overwrite session edit */
    CHECK(WriteTextWithMtime(
        host_json,
        "{\"format\":1,\"chaosIntensity\":\"off\",\"heavySeaf\":\"standard\",\"fasterCorpseCleanup\":true}",
        t0 + 30000000ULL));
    Seconds(2);
    CHECK(config.enabled == 1 && config.cooldown == 120);

    /* Newer Launcher Apply (t0 + 80s > t0 + 50s) with folder install -> "standard" overrides session edit */
    strcpy(fixture, folder_mod);
    cd_resolve_host_options_path(fixture, g_host_options_path, sizeof g_host_options_path);
    CHECK(WriteTextWithMtime(
        host_json,
        "{\"format\":1,\"chaosIntensity\":\"standard\",\"heavySeaf\":\"standard\",\"fasterCorpseCleanup\":true}",
        t0 + 80000000ULL));
    Seconds(2);
    CHECK(config.enabled == 1 && config.cooldown == 150 && config.grace == 45 &&
          config.total_cap == 12 && config.squad_size == 4 && config.mission_budget == 36);

    DeleteFileA(host_json);
    strcpy(fixture, saved_fixture);
    g_host_options_path[0] = 0;
    g_host_options_mtime = 0ULL;
    g_bridge_user_edit_mtime = 0ULL;
    Publish();
}

static void TestNormalCloneWarsNativeRosterInitialization(void)
{
    static const int difficulties[] = {1, 7, 11};
    for (int native = 0; native < CHAOS_FACTIONS; ++native) {
        for (unsigned d = 0; d < sizeof difficulties / sizeof difficulties[0]; ++d) {
            InitMockGameArenas(ChaosDirectorMaskFromFaction(native), (uint32_t)difficulties[d]);
            ResetMockCountersAndModState();
            role = HF_SESSION_SOLO;
            game_state = HF_STATE_MISSION;
            config = ChaosDefaults();
            ChaosReset(&clock_state, &config);
            g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
            CHECK(ProveChaosRuntime());
            CHECK(!g_rosters_loaded[native] && !g_faction_resident[native]);
            /* Exercise the real initialization path, not manually loaded rosters. */
            PreloadForeignFactionPackagesPaced((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe,
                kArenaExeSize, 0.1f, HF_STATE_MISSION, 0);
            CHECK(g_rosters_loaded[native] && g_rosters[native][0].valid);
            CHECK(g_faction_resident[native] && (native == CHAOS_BUGS ? (g_preload_built[native] && g_preload_count[native] == 0) : (!g_preload_built[native] && g_preload_count[native] == 0)));
            /* Native readiness remains required/verified above. Adaptive normal
             * next-unit projection at8/0/0 now correctly seeks one foreign;
             * the old full-four projection unnecessarily grew primary. */
            for (unsigned i = 1; i <= 8; ++i) {
                uint8_t* row = g_emgr_mem + UK_EM_DESCRIPTORS_OFF + i * UK_EM_DESCRIPTOR_STRIDE;
                uint64_t resource = g_rosters[native][0].entity_hash;
                uint32_t entity = 72000u + i;
                memcpy(row, &resource, 8u); memcpy(row + 8u, &entity, 4u);
            }
            g_em_snap.valid = 0;
            ChaosRefreshEmSnapshot((uintptr_t)g_arena_game, clock_state.age);
            CHECK(ChooseTheaterPopulationFaction((uintptr_t)g_arena_game, native, difficulties[d], 4) ==
                  (native == CHAOS_BOTS ? CHAOS_SQUIDS : CHAOS_BOTS));
            landed = 1u;
            unsigned logs_before = normal_population_logs;
            unsigned spawns_before = g_roster_calls + g_transport_calls;
            unsigned attempts_before = clock_state.attempts;
            double next_before = clock_state.next;
            uint32_t random_before = g_prng_state;
            clock_state.age = 15.0;
            ServiceNormalCloneWarsPopulationCensus((uintptr_t)g_arena_game, difficulties[d]);
            CHECK(normal_population_logs == logs_before + 1u);
            clock_state.age = 29.999;
            for (int tick = 0; tick < 100; ++tick)
                ServiceNormalCloneWarsPopulationCensus((uintptr_t)g_arena_game, difficulties[d]);
            CHECK(normal_population_logs == logs_before + 1u);
            clock_state.age = 30.0;
            ServiceNormalCloneWarsPopulationCensus((uintptr_t)g_arena_game, difficulties[d]);
            CHECK(normal_population_logs == logs_before + 2u);
            CHECK(g_roster_calls + g_transport_calls == spawns_before &&
                  clock_state.attempts == attempts_before && clock_state.next == next_before &&
                  g_prng_state == random_before);
            role = HF_SESSION_JOINER;
            clock_state.age = 45.0;
            ServiceNormalCloneWarsPopulationCensus((uintptr_t)g_arena_game, difficulties[d]);
            CHECK(normal_population_logs == logs_before + 2u);
            role = HF_SESSION_SOLO;
            config.enabled = 0;
            ServiceNormalCloneWarsPopulationCensus((uintptr_t)g_arena_game, difficulties[d]);
            CHECK(normal_population_logs == logs_before + 2u);
            ResetMissionState();
            CHECK(g_normal_census_next_age == 0.0);
        }
    }
    /* The old ordinary Standard preset does not opt into native population rows. */
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 11u);
    ResetMockCountersAndModState();
    role = HF_SESSION_SOLO; game_state = HF_STATE_MISSION;
    CHECK(ProveChaosRuntime());
    g_host_opts.chaos_intensity = CD_CHAOS_STANDARD;
    PreloadForeignFactionPackagesPaced((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe,
        kArenaExeSize, 0.1f, HF_STATE_MISSION, 0);
    CHECK(g_rosters_loaded[CHAOS_BUGS] && g_preload_built[CHAOS_BUGS]);
}

static void SeedFairTiePrimaryDescriptors(int native, unsigned count)
{
    static const uint64_t resources[3] = {
        0x4019623142351cb6ull, 0x905809a4c28d8a45ull, 0x51eea86bf6997e4eull
    };
    /* Preserve the actual mock player descriptor at slot zero. */
    memset(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + UK_EM_DESCRIPTOR_STRIDE, 0,
           (2048u - 1u) * UK_EM_DESCRIPTOR_STRIDE);
    for (unsigned i = 1; i <= count; ++i) {
        uint8_t* row = g_emgr_mem + UK_EM_DESCRIPTORS_OFF + i * UK_EM_DESCRIPTOR_STRIDE;
        uint32_t entity = 74000u + i;
        memcpy(row, &resources[native], 8u); memcpy(row + 8u, &entity, 4u);
    }
    g_em_snap.valid = 0;
}

static void TestNormalAdaptiveAdmissionPolicy(void)
{
    ChaosConfig c = ChaosDefaults(), local;
    ChaosEvidence e = {0}, committed;
    e.total_live = 0; e.mission_spawned = 1000000;
    for (int native = 0; native < 3; ++native) {
        int foreign = (native + 1) % 3;
        for (int n = 0; n <= 300; ++n) {
            int planned[3] = {0}; planned[native] = n;
            int expected = (n + 7) / 8; if (expected > 4) expected = 4;
            CHECK(ChaosNormalAdaptiveAdmission(&c, &e, planned, native, foreign, &local, &committed) == expected);
            if (expected) CHECK(local.total_cap == 64 && local.faction_cap == 32 && committed.mission_spawned == 0);
        }
        for (int remainder = 1; remainder <= 3; ++remainder) {
            int planned[3] = {0}; planned[native] = 100; planned[foreign] = 13 - remainder;
            CHECK(ChaosNormalAdaptiveAdmission(&c, &e, planned, native, foreign, &local, &committed) == remainder);
            CHECK(committed.live[foreign] == 13 - remainder && committed.total_live == 13 - remainder);
        }
        int planned[3] = {0}; planned[native] = 1000; planned[foreign] = 32;
        CHECK(ChaosNormalAdaptiveAdmission(&c, &e, planned, native, foreign, &local, &committed) == 0);
        planned[foreign] = 0; e.total_live = 64;
        CHECK(ChaosNormalAdaptiveAdmission(&c, &e, planned, native, foreign, &local, &committed) == 0);
        e.total_live = 0; planned[native] = INT_MAX; planned[foreign] = INT_MAX;
        CHECK(ChaosNormalAdaptiveAdmission(&c, &e, planned, native, foreign, &local, &committed) == 0);
        planned[foreign] = -1;
        CHECK(ChaosNormalAdaptiveAdmission(&c, &e, planned, native, foreign, &local, &committed) == 0);
    }
    CHECK(c.total_cap == 12 && c.faction_cap == 6 && c.mission_budget == 36);
    {
        int zero[3]={0};
        CHECK(ChaosChooseNormalPopulationTarget(CHAOS_BUGS,zero,7u,-1)==-1);
        e.mission_spawned=-1;zero[CHAOS_BUGS]=100;
        CHECK(ChaosNormalAdaptiveAdmission(&c,&e,zero,CHAOS_BUGS,CHAOS_BOTS,&local,&committed)==0);
        e.mission_spawned=1000000;
    }
    for (int native = 0; native < 3; ++native) {
        int counts[3] = {10,10,10}; counts[native] = 80;
        int chosen = ChaosChooseNormalPopulationTarget(native, counts, 7u, -1);
        CHECK(chosen == -1);
        CHECK(ChaosNormalAdaptiveAdmission(&c,&e,counts,native,chosen,&local,&committed) == 0);
        memset(counts,0,sizeof counts); counts[native] = 4;
        int history = -1;
        for (int step = 0; step < 3; ++step) {
            chosen = ChaosChooseNormalPopulationTarget(native,counts,7u,history);
            int count = ChaosNormalAdaptiveAdmission(&c,&e,counts,native,chosen,&local,&committed);
            CHECK(count == (step < 2 ? 1 : 4));
            CHECK((step == 2) == (chosen == native));
            counts[chosen] += count; if(chosen != native) history = chosen;
        }
        CHECK(counts[native] == 8 && counts[(native+1)%3] == 1 && counts[(native+2)%3] == 1);
        counts[native] = 100; counts[(native+1)%3] = 12; counts[(native+2)%3] = 12;
        chosen = ChaosChooseNormalPopulationTarget(native,counts,7u,-1);
        CHECK(chosen != native && ChaosNormalAdaptiveAdmission(&c,&e,counts,native,chosen,&local,&committed) == 1);
    }
}

static void AdvanceOneNormalWave(unsigned expected)
{
    int elapsed=0;
    while((g_wave_seq<expected || g_pending.active || g_spawn_queue.count>0u) && elapsed<200){
        Seconds(1);
        ++elapsed;
        if (g_pending.active && g_pending.is_transport && g_pending.elapsed >= 4.0) {
            int rem = g_pending.squad_size - g_pending.unloaded_count;
            int fac = g_pending.faction;
            uint64_t res = g_rosters[fac][0].entity_hash;
            for (int k = 0; k < rem; ++k) {
                unsigned n = g_mock_roster_entity_count < 64u ? g_mock_roster_entity_count++ : 63u;
                uint32_t eid = 80000u + n;
                uint8_t* desc = g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (500u + n) * UK_EM_DESCRIPTOR_STRIDE;
                memcpy(desc + 0u, &res, 8u);
                memcpy(desc + 8u, &eid, 4u);
                HfSpawnEvent ev = {0};
                ev.info.size = sizeof ev;
                ev.info.kind = HF_ON_SPAWN;
                ev.entity = eid;
                ev.resource = res;
                ev.authority = 1u;
                OnSpawn(self, (const HfEventInfo*)&ev, NULL);
            }
            g_em_snap.valid = 0;
        }
    }
    CHECK(elapsed<200 && g_wave_seq==expected && !g_pending.active && g_spawn_queue.count==0u);
}

static void TestNormalAdaptiveActualPartialArrivals(void)
{
    ChaosConfig saved_ini = g_ini_config;
    const int difficulties[] = {1,5,7,11};
    for(unsigned d=0;d<sizeof difficulties/sizeof difficulties[0];++d) for(int n=1;n<=3;++n) {
        InitMockGameArenas(ChaosDirectorMaskFromFaction(CHAOS_BUGS),(uint8_t)difficulties[d]);
        ResetMockCountersAndModState(); role=HF_SESSION_SOLO;game_state=HF_STATE_MISSION;
        g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
        config=ChaosDefaults();config.air_runs_enabled=0;config.atte_walker_support=0;g_ini_config=config;
        SeedFairTiePrimaryDescriptors(CHAOS_BUGS,(unsigned)n*8u);g_mock_return_roster_entities=1;
        Tick(self,1.0f,NULL);
        for(int f=0;f<3;++f)for(int r=6;r<CHAOS_CURATED_PER_FACTION;++r)for(int level=0;level<10;++level){
            float zero=0.0f;memcpy(g_rosters[f][r].row_bytes+0x30u+(size_t)level*4u,&zero,4u);
        }
        AdvanceOneNormalWave(1u);
        CHECK(g_tracker.total_live == n && g_tracker.live[CHAOS_BOTS] == n);
        CHECK(g_tracker.mission_spawned == n && g_tracker.reserved[CHAOS_BOTS] == 0);
        CHECK(g_spawn_queue.count == 0u && g_mock_roster_entity_count == (unsigned)n);
    }
    g_ini_config=saved_ini;config=saved_ini;g_mock_return_roster_entities=0;
}

static void TestNormalAdaptiveAcceptedQueueShrinkAndSafety(void)
{
    ChaosConfig saved_ini=g_ini_config;
    InitMockGameArenas(ChaosDirectorMaskFromFaction(CHAOS_BUGS),7u);
    ResetMockCountersAndModState();role=HF_SESSION_SOLO;game_state=HF_STATE_MISSION;
    g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
    config=ChaosDefaults();config.air_runs_enabled=0;config.atte_walker_support=0;g_ini_config=config;
    SeedFairTiePrimaryDescriptors(CHAOS_BUGS,24u);g_mock_return_roster_entities=1;
    game_state=HF_STATE_SHIP;Tick(self,1.0f,NULL);game_state=HF_STATE_MISSION;
    Tick(self,1.0f,NULL);
    for(int f=0;f<3;++f)for(int r=6;r<CHAOS_CURATED_PER_FACTION;++r)for(int level=0;level<10;++level){
        float zero=0.0f;memcpy(g_rosters[f][r].row_bytes+0x30u+(size_t)level*4u,&zero,4u);
    }
    ChaosEvidence e={0},committed;ChaosConfig local;int planned[3]={0,0,24};
    CHECK(ChaosNormalAdaptiveAdmission(&config,&e,planned,CHAOS_BUGS,CHAOS_BOTS,&local,&committed)==3);
    float anchor[3]={120,220,10},target[3]={100,200,10};
    CHECK(FixtureEnqueuePlatoonEx(CHAOS_BOTS,7,3,0x3Cu,anchor,target,1u)==3);
    SeedFairTiePrimaryDescriptors(CHAOS_BUGS,0u); /* Accepted target subsequently shrinks. */
    g_mock_headroom=0;
    DrainTheaterSpawnQueue((uintptr_t)g_arena_game,(uintptr_t)g_arena_game+CHAOS_DIRECTOR_RVA);
    CHECK(g_spawn_queue.count==3u && g_roster_calls==0u); /* Existing constructor gate remains hard. */
    g_mock_headroom=1;
    for(int i=0;i<4;++i){clock_state.age+=1.5;DrainTheaterSpawnQueue((uintptr_t)g_arena_game,(uintptr_t)g_arena_game+CHAOS_DIRECTOR_RVA);}
    CHECK(g_spawn_queue.count==0u && g_tracker.total_live==3 && g_tracker.mission_spawned==3);
    int unknown[3]={1,1,1};g_em_snap.valid=0;
    CHECK(!ChaosReadPlannedPopulation(unknown));
    CHECK(unknown[0]==0 && unknown[1]==0 && unknown[2]==0);
    g_ini_config=saved_ini;config=saved_ini;g_mock_return_roster_entities=0;
}

static void TestNormalAdaptivePrimaryCapDoesNotStarveForeign(void)
{
    ChaosConfig saved_ini=g_ini_config;
    InitMockGameArenas(ChaosDirectorMaskFromFaction(CHAOS_BUGS),7u);
    ResetMockCountersAndModState();role=HF_SESSION_SOLO;game_state=HF_STATE_MISSION;
    g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
    config=ChaosDefaults();config.air_runs_enabled=0;config.atte_walker_support=0;g_ini_config=config;
    SeedFairTiePrimaryDescriptors(CHAOS_BUGS,6u);FixtureNormalFactories();g_mock_return_roster_entities=1;
    Tick(self,1.0f,NULL);
    Seconds(3); /* Let the real paced foreign package preloader complete. */
    CHECK(g_rosters_loaded[CHAOS_SQUIDS] && g_faction_resident[CHAOS_SQUIDS]);
    for(unsigned i=1;i<=6;++i)ChaosTrackerRecordSpawnAt(&g_tracker,CHAOS_BUGS,74000u+i,0,clock_state.age);
    for(unsigned i=0;i<32;++i){
        uint8_t* row=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+(7u+i)*UK_EM_DESCRIPTOR_STRIDE;
        uint64_t resource=0x4019623142351cb6ull;uint32_t entity=75000u+i;
        memcpy(row,&resource,8u);memcpy(row+8u,&entity,4u);
        ChaosTrackerRecordSpawnAt(&g_tracker,CHAOS_BOTS,entity,0,clock_state.age);
    }
    g_em_snap.valid=0;ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);
    CHECK(g_tracker.live[CHAOS_BUGS]==6 && g_tracker.live[CHAOS_BOTS]==32);
    CHECK(ChooseTheaterPopulationFaction((uintptr_t)g_arena_game,CHAOS_BUGS,7,4)==CHAOS_SQUIDS);
    Seconds(82);
    CHECK(g_tracker.live[CHAOS_SQUIDS]==1 && g_tracker.live[CHAOS_BUGS]==6 && g_tracker.total_live==39);
    CHECK(g_spawn_queue.count==0u && g_mock_roster_entity_count==1u);
    int extreme[3]={INT_MAX,INT_MAX,INT_MAX};
    CHECK(ChaosChooseNormalPopulationTarget(CHAOS_BUGS,extreme,7u,-1)==CHAOS_BUGS);
    extreme[CHAOS_BOTS]=-1;
    CHECK(ChaosChooseNormalPopulationTarget(CHAOS_BUGS,extreme,7u,-1)==-1);
    g_ini_config=saved_ini;config=saved_ini;g_mock_return_roster_entities=0;
}

static void TestNormalAdaptiveActualFourWaveLifecycle(void)
{
    ChaosConfig saved_ini = g_ini_config;
    const int difficulties[] = {1, 5, 7, 11};
    for (unsigned d = 0; d < sizeof difficulties / sizeof difficulties[0]; ++d) {
        for (int native = 0; native < 3; ++native) {
            InitMockGameArenas(ChaosDirectorMaskFromFaction(native), (uint8_t)difficulties[d]);
            ResetMockCountersAndModState();
            role = HF_SESSION_SOLO; game_state = HF_STATE_MISSION;
            g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
            config = ChaosDefaults(); config.air_runs_enabled = 0; config.atte_walker_support = 0;
            g_ini_config = config; SeedFairTiePrimaryDescriptors(native, 100u);
            g_mock_return_roster_entities = 1;
            Tick(self, 1.0f, NULL);
            CHECK(landed && g_rosters_loaded[native]);
            for (int f = 0; f < 3; ++f) for (int r = 6; r < CHAOS_CURATED_PER_FACTION; ++r) {
                float zero = 0.0f;
                for (int level = 0; level < 10; ++level)
                    memcpy(g_rosters[f][r].row_bytes + 0x30u + (size_t)level * 4u, &zero, 4u);
            }
            for(unsigned wave=1;wave<=4;++wave)AdvanceOneNormalWave(wave);
            CHECK(g_tracker.total_live == 16 && g_spawn_queue.count == 0u);
            int first = native == CHAOS_BOTS ? CHAOS_SQUIDS : CHAOS_BOTS;
            int other = 3 - native - first;
            CHECK(g_tracker.live[first] == 8 && g_tracker.live[other] == 8);
            CHECK(g_tracker.mission_spawned == 16 && g_tracker.reserved[first] == 0 && g_tracker.reserved[other] == 0);
            CHECK(config.total_cap == 12 && config.mission_budget == 36 && config.cooldown == 150);
            for(int replacement=0;replacement<6;++replacement) {
                for(int i=0;i<g_tracker.high_water;++i)if(g_tracker.units[i].active && g_tracker.units[i].faction!=native)
                    g_mock_dead_entities[g_mock_dead_count++]=g_tracker.units[i].entity;
                for(unsigned i=0;i<g_mock_roster_entity_count;++i)
                    memset(g_emgr_mem+UK_EM_DESCRIPTORS_OFF+(500u+i)*UK_EM_DESCRIPTOR_STRIDE,0,UK_EM_DESCRIPTOR_STRIDE);
                g_em_snap.valid=0;AdvanceOneNormalWave(g_wave_seq+1u);
                if(g_tracker.total_live!=4 || g_spawn_queue.count!=0u)
                    fprintf(stderr,"replacement diagnostic diff=%d native=%d iteration=%d live=%d queued=%u lifetime=%d pending=%d reserved=%d,%d,%d age=%.1f\n",difficulties[d],native,replacement,g_tracker.total_live,g_spawn_queue.count,g_tracker.mission_spawned,g_pending.active,g_tracker.reserved[0],g_tracker.reserved[1],g_tracker.reserved[2],clock_state.age);
                CHECK(g_tracker.total_live==4 && g_spawn_queue.count==0u);
            }
            CHECK(g_tracker.mission_spawned==40 && g_tracker.total_live==4);
        }
    }
    g_ini_config = saved_ini; config = saved_ini; g_mock_return_roster_entities = 0;
}

static void TestNormalForeignTieActualTwoWaveLifecycle(void)
{
    ChaosConfig saved_ini = g_ini_config;
    for (int native = 0; native < CHAOS_FACTIONS; ++native) {
        InitMockGameArenas(ChaosDirectorMaskFromFaction(native), 11u);
        ResetMockCountersAndModState();
        role = HF_SESSION_SOLO; game_state = HF_STATE_MISSION;
        g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
        config = ChaosDefaults();
        config.air_runs_enabled = 0; config.atte_walker_support = 0;
        g_ini_config = config;
        SeedFairTiePrimaryDescriptors(native, 100u);
        FixtureNormalFactories();
        g_mock_return_roster_entities = 1;
        CHECK(!g_rosters_loaded[native] && g_last_foreign_faction == -1);
        Tick(self, 1.0f, NULL); /* Real mission/preload/landing initialization. */
        CHECK(landed && g_rosters_loaded[native]);
        /* Isolate faction choice from optional-heavy dependency availability. */
        for (int f = 0; f < CHAOS_FACTIONS; ++f)
            for (int r = 6; r < CHAOS_CURATED_PER_FACTION; ++r) {
                float zero = 0.0f;
                memcpy(g_rosters[f][r].row_bytes + 0x30u + 9u * 4u, &zero, 4u);
            }
        Seconds(52);
        int first = native == CHAOS_BOTS ? CHAOS_SQUIDS : CHAOS_BOTS;
        int second = 3 - native - first;
        CHECK(g_last_foreign_faction == first && g_wave_seq == 1u);
        CHECK(g_tracker.live[first] == 4 && g_tracker.total_live == 4 &&
              g_tracker.mission_spawned == 4 && g_spawn_queue.count == 0u);
        CHECK(g_mock_roster_entity_count == 4u && g_roster_calls == 4u);
        /* Only the dispatched foreign cohort dies. Neither history nor the
         * selector answer is manually seeded; native/player actors survive. */
        for (int i = 0; i < g_tracker.high_water; ++i) {
            const ChaosTrackedUnit* unit = &g_tracker.units[i];
            if (unit->active && unit->faction == first)
                g_mock_dead_entities[g_mock_dead_count++] = unit->entity;
        }
        for (unsigned i = 0; i < 4u; ++i)
            memset(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (500u + i) * UK_EM_DESCRIPTOR_STRIDE,
                   0, UK_EM_DESCRIPTOR_STRIDE);
        g_em_snap.valid = 0;
        AdvanceOneNormalWave(2u);
        CHECK(g_last_foreign_faction == second && g_wave_seq == 2u);
        CHECK(g_tracker.live[first] == 0 && g_tracker.live[second] == 4 &&
              g_tracker.total_live == 4 && g_tracker.mission_spawned == 8);
        CHECK(g_mock_roster_entity_count == 8u && g_roster_calls == 8u && g_spawn_queue.count == 0u);
        CHECK(config.cooldown == 150 && config.grace == 45 && config.total_cap == 12 &&
              config.faction_cap == 6 && config.squad_size == 4 && config.mission_budget == 36);
        int history = g_last_foreign_faction;
        uint32_t random_before = g_prng_state;
        for (int i = 0; i < 10; ++i)
            (void)ChooseTheaterPopulationFaction((uintptr_t)g_arena_game, native, 11, 4);
        CHECK(g_last_foreign_faction == history && g_prng_state == random_before);
        ResetMissionState();
        CHECK(g_last_foreign_faction == -1);
    }
    g_ini_config = saved_ini; config = saved_ini;
    g_mock_return_roster_entities = 0;g_mock_null_roster_remaining=0;g_mock_roster_eid_variant=0;
}

static void TestForeignTiePolicyAndD12PromotionParity(void)
{
    unsigned saved_promotion_role=role;
    for (int native = 0; native < CHAOS_FACTIONS; ++native) {
        int live[3] = {0, 0, 0}; live[native] = 100;
        int first = native == CHAOS_BOTS ? CHAOS_SQUIDS : CHAOS_BOTS;
        int other = 3 - native - first;
        CHECK(ChaosChoosePopulationTargetFair(native, live, 4, 7u, -1) == first);
        CHECK(ChaosChoosePopulationTargetFair(native, live, 4, 7u, first) == other);
        CHECK(ChaosChoosePopulationTargetFair(native, live, 24, 7u, first) == other);
        CHECK(ChaosChoosePopulationTargetFair(native, live, 24, 1u << first, first) == first);
        live[other] = 1; /* Strictly larger first deficit wins despite history. */
        CHECK(ChaosChoosePopulationTargetFair(native, live, 4, 7u, first) == first);
        live[native] = 0; live[first] = 40; live[other] = 40;
        CHECK(ChaosChoosePopulationTargetFair(native, live, 4, 7u, first) == native);

        InitMockGameArenas(ChaosDirectorMaskFromFaction(native), 12u);
        ResetMockCountersAndModState();
        /* Raw original-row promotion parity is the authoritative HOST route;
         * modern solo owned promotions are exercised in D12Ratio41. */
        role = HF_SESSION_HOST; game_state = HF_STATE_MISSION;
        g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
        uint8_t* live_ctx=(uint8_t*)calloc(1,0xAF000u);
        uint8_t* live_lg=(uint8_t*)calloc(1,0x3000u);
        memcpy(g_arena_game+UK_CONTEXT_RVA,&live_ctx,8u);
        memcpy(live_ctx+UK_CONTEXT_LG_OFF,&live_lg,8u);
        live_lg[CD_LG_DIFFICULTY_OFF]=12u;
        uint32_t clamped_director=11u;memcpy(g_director_mem+0x518C4u,&clamped_director,4u);
        CHECK(ProveChaosRuntime());
        CHECK(ChaosLiveMissionDifficulty((uintptr_t)g_arena_game)==12 && ChaosIsUltrakillActiveInMission((uintptr_t)g_arena_game));
        for (int f = 0; f < CHAOS_FACTIONS; ++f) {
            CHECK(ResolveCuratedRosterForFaction((uintptr_t)g_arena_game, f));
            g_faction_resident[f] = 1;
        }
        g_native_faction = native; landed = 1u;
        ChaosApplyHostIntensity(&config, NULL, CD_CHAOS_CLONE_WARS);
        SeedFairTiePrimaryDescriptors(native,8u);
        ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);
        CHECK(ChooseTheaterPopulationFaction((uintptr_t)g_arena_game,native,11,24)==native);
        unsigned census_before=normal_population_logs;
        ServiceNormalCloneWarsPopulationCensus((uintptr_t)g_arena_game,11);
        CHECK(normal_population_logs==census_before);
        SeedFairTiePrimaryDescriptors(native, 400u);
        ChaosRefreshEmSnapshot((uintptr_t)g_arena_game, clock_state.age);
        float players[1][3] = {{100.0f, 200.0f, 10.0f}};
        for (int i = 0; i < 2; ++i) {
            ChaosVirtualBattalion* b = &g_ultrakill.battalions[i];
            b->active = 1u; b->faction = (uint8_t)(i ? other : first);
            b->unit_count = 20u; b->ttl = 60.0f;
            b->pos[0] = 180.0f; b->pos[1] = 200.0f; b->pos[2] = 10.0f;
        }
        BuildPreloadList((uintptr_t)g_arena_game, CHAOS_BUGS);
        g_native_breach_resident = 1;
        uint32_t promotions_before = g_ultrakill.promotions_total;
        ServiceVirtualBattalions((uintptr_t)g_arena_game, native, 11, players, 1, 0.1f);
        if (g_ultrakill.battalions[0].active || g_ultrakill.battalions[1].active) {
            clock_state.age += 4.5;
            ServiceVirtualBattalions((uintptr_t)g_arena_game, native, 11, players, 1, 0.1f);
        }
        CHECK(g_ultrakill.promotions_total == promotions_before + 40u);
        for (int bi = 0; bi < 2; ++bi) {
            const ChaosVirtualBattalion* cb = &g_ultrakill.battalions[bi];
            CHECK(!(cb->active && fabsf(cb->pos[0] - 180.0f) < 5.0f && fabsf(cb->pos[1] - 200.0f) < 5.0f));
        }
        CHECK(g_last_foreign_faction == other);
        unsigned per_faction[3] = {0};
        for (uint32_t i = 0; i < g_spawn_queue.count; ++i)
            ++per_faction[g_spawn_queue.jobs[(g_spawn_queue.head + i) % UK_SPAWN_QUEUE_CAP].faction];
        for (int f = 0; f < 3; ++f) {
            if (g_tracker.reserved[f] > 0) per_faction[f] += (unsigned)g_tracker.reserved[f];
        }
        CHECK(per_faction[first] == 20u && per_faction[other] == 20u && per_faction[native] == 0u);
        ServiceChaosDropZones((uintptr_t)g_arena_game, 1);
        ServiceChaosBugBreaches((uintptr_t)g_arena_game, 1);
        if (g_pending.active) {
            ChaosTrackerReleaseUnusedReservations(&g_tracker, g_pending.faction);
            memset(&g_pending, 0, sizeof g_pending);
        }
        memset(g_arena_game+UK_CONTEXT_RVA,0,8u);free(live_lg);free(live_ctx);
    }
    role=saved_promotion_role;
}

static void TestPrepareMissionZeroPreloadAndPacedMissionQueue(void)
{
    /* v2.3: Verify disabled Host ("off") performs 0 preloads during HF_STATE_PREPARE_MISSION,
     * while active Solo/Host/Joiner pre-stream foreign packages during HF_STATE_PREPARE_MISSION (Hellpod drop)
     * after 1.5s settle at <= 2 requests/frame and preserve residency seamlessly into HF_STATE_MISSION! */
    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT, 11u);
    role = HF_SESSION_SOLO;
    game_state = HF_STATE_SHIP;
    ResetMockCountersAndModState();
    ChaosApplyHostIntensity(&config, &g_ini_config, CD_CHAOS_OFF);
    Publish();
    game_state = HF_STATE_PREPARE_MISSION;
    Seconds(15);
    CHECK(g_pkg_request_calls == 0u && g_pkg_requested_items == 0u && g_lookup_pkg_calls == 0u);

    /* Now test active Host pre-streaming during HF_STATE_PREPARE_MISSION at real 60 FPS (dt = 1/60s):
     * (a) 0 requests during 1.5s settle, (b) <= 2 requests/tick, (c) Squids completes before Bugs starts,
     * (d) transitioning HF_STATE_PREPARE_MISSION -> HF_STATE_MISSION keeps both foreign factions resident immediately! */
    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT, 11u);
    role = HF_SESSION_HOST;
    game_state = HF_STATE_SHIP;
    ResetMockCountersAndModState();
    ChaosApplyHostIntensity(&config, &g_ini_config, CD_CHAOS_TOTAL_WAR);
    Publish();

    game_state = HF_STATE_PREPARE_MISSION;
    const float dt60 = 1.0f / 60.0f;
    for (int f = 0; f < 88; f++) {
        Tick(self, dt60, NULL);
    }
    CHECK(g_pkg_request_calls == 0u && !g_preload_built[CHAOS_SQUIDS] && !g_preload_built[CHAOS_BUGS]);

    unsigned max_per_tick = 0u;
    int saw_squids_before_bugs = 0;
    for (int f = 0; f < 420; f++) {
        unsigned before = g_pkg_request_calls;
        Tick(self, dt60, NULL);
        unsigned delta = g_pkg_request_calls - before;
        if (delta > max_per_tick) max_per_tick = delta;
        if (g_preload_built[CHAOS_SQUIDS] && !g_preload_built[CHAOS_BUGS]) {
            saw_squids_before_bugs = 1;
        }
    }
    CHECK(max_per_tick >= 1u && max_per_tick <= 2u);
    CHECK(saw_squids_before_bugs == 1);
    CHECK(g_faction_resident[CHAOS_SQUIDS] && g_faction_resident[CHAOS_BUGS]);
    CHECK(g_bot_smoke_requested == 0 && g_bot_smoke_resident == 0 && g_load_package_calls == 0u); /* Smoke flare deferred until HF_STATE_MISSION, zero hf->load_package */

    game_state = HF_STATE_MISSION;
    Tick(self, dt60, NULL);
    CHECK(g_faction_resident[CHAOS_SQUIDS] && g_faction_resident[CHAOS_BUGS]);
}

static void TestH4SlowD11JoinerBarrierAndImmediateMissionSync(void)
{
    /* 1. H4 Joiner: Immediate in_mission: 0 -> 1 transmission on the VERY FIRST 60Hz tick in HF_STATE_MISSION
     *    (even if Director is momentarily NULL). */
    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT, 11u);
    role = HF_SESSION_JOINER;
    game_state = HF_STATE_PREPARE_MISSION;
    ResetMockCountersAndModState();
    config = ChaosDefaults();
    Publish();

    uint64_t peers2[4] = {1001ULL, 2002ULL, 0ULL, 0ULL};
    SetMockLobbyPeers(2u, peers2);

    /* Spend 1s in HF_STATE_PREPARE_MISSION (within 1.5s settle) -> sends {resident_mask=0, in_mission=0} once */
    Seconds(1);
    CHECK(g_mock_send_calls == 1u);
    ChaosPeerMsg msg;
    memcpy(&msg, g_mock_last_send_buf, sizeof msg);
    CHECK(ChaosPeerMsgValid(&msg) && msg.resident_mask == 0u && msg.in_mission == 0u);

    /* Spend another 44s in PrepareMission -> preloads foreign packages while keeping in_mission == 0 */
    Seconds(44);
    memcpy(&msg, g_mock_last_send_buf, sizeof msg);
    CHECK(ChaosPeerMsgValid(&msg) && msg.in_mission == 0u);
    unsigned sends_before_mission = g_mock_send_calls;

    /* Temporarily zero Director pointer on Frame 1 of HF_STATE_MISSION to prove Tick 1 STILL sends in_mission=1! */
    void* saved_dir = NULL;
    memcpy(&saved_dir, g_arena_game + CHAOS_DIRECTOR_RVA, 8);
    void* null_dir = NULL;
    memcpy(g_arena_game + CHAOS_DIRECTOR_RVA, &null_dir, 8);

    game_state = HF_STATE_MISSION;
    Tick(self, 1.0f / 60.0f, NULL); /* Single 16.6ms frame! */
    CHECK(g_mock_send_calls == sends_before_mission + 1u);
    memcpy(&msg, g_mock_last_send_buf, sizeof msg);
    CHECK(ChaosPeerMsgValid(&msg) && msg.in_mission == 1u);
    memcpy(g_arena_game + CHAOS_DIRECTOR_RVA, &saved_dir, 8);

    /* 2. H4 Host: Slow D11 Mega City joiner spending 55s (> 30s!) in PrepareMission (in_mission=0) MUST NOT expire at 30s,
     *    and gets a fresh 30s post-entry preload grace window upon transitioning in_mission: 0 -> 1! */
    game_state = HF_STATE_SHIP;
    Seconds(1);
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 11u);
    role = HF_SESSION_HOST;
    game_state = HF_STATE_MISSION;
    ResetMockCountersAndModState();
    config = ChaosDefaults();
    ChaosApplyHostIntensity(&config, &config, CD_CHAOS_TOTAL_WAR);
    config.grace = 30;
    config.cooldown = 30;
    config.bots_weight = 100;
    config.squids_weight = 0;
    Publish();
    ChaosReset(&clock_state, &config);

    SetMockLobbyPeers(2u, peers2);
    Seconds(5); /* Host landed, foreign packages preloaded, clock age ~4s */
    CHECK(landed == 1u && g_faction_resident[CHAOS_BOTS]);

    /* Peer 2002 sends hello in HF_STATE_PREPARE_MISSION (in_mission = 0, resident_mask = 0) */
    HfMessageEvent peer_ev = {0};
    peer_ev.info.size = sizeof peer_ev;
    peer_ev.info.kind = HF_ON_MESSAGE;
    peer_ev.from = 2002ULL;
    ChaosPeerMsg peer_prep = {CHAOS_SYNC_MAGIC, CHAOS_SYNC_VERSION, CHAOS_MSG_PEER_STATUS, 0u, 0u, {0}, g_mission_epoch};
    memcpy(peer_ev.data, &peer_prep, sizeof peer_prep);
    peer_ev.bytes = sizeof peer_prep;
    OnMessage(self, (const HfEventInfo*)&peer_ev, NULL);

    /* Advance 50s (total 55s > 30s CHAOS_PEER_PRELOAD_GRACE_S!) while joiner is STILL in PrepareMission (in_mission=0):
     * Host MUST hold off spawning at t=30s! */
    Seconds(50);
    CHECK(g_transport_calls == 0u && g_roster_calls == 0u && skipped_logs >= 1u);

    /* Now at t=55s, Joiner enters HF_STATE_MISSION (in_mission: 0 -> 1, resident_mask still 0):
     * Host resets mission_entered_age so the 30s preload grace window starts fresh from t=55s! */
    ChaosPeerMsg peer_entered = {CHAOS_SYNC_MAGIC, CHAOS_SYNC_VERSION, CHAOS_MSG_PEER_STATUS, 0u, 1u, {0}, g_mission_epoch};
    memcpy(peer_ev.data, &peer_entered, sizeof peer_entered);
    OnMessage(self, (const HfEventInfo*)&peer_ev, NULL);

    /* Advance +20s (t=75s; next cooldown check fires at t=60s, where since_mission = 5s < 30s -> still held!) */
    Seconds(20);
    CHECK(g_transport_calls == 0u && g_roster_calls == 0u && skipped_logs >= 2u);

    /* Joiner finishes preloading Bots -> sends resident_mask = (1 << CHAOS_BOTS), in_mission = 1 -> unblocks next wave! */
    ChaosPeerMsg peer_ready = {CHAOS_SYNC_MAGIC, CHAOS_SYNC_VERSION, CHAOS_MSG_PEER_STATUS,
                               (uint8_t)(1u << CHAOS_BOTS), 1u, {0}, g_mission_epoch};
    memcpy(peer_ev.data, &peer_ready, sizeof peer_ready);
    OnMessage(self, (const HfEventInfo*)&peer_ev, NULL);
    g_passenger_hooks_ready = 1;
    Seconds(20); /* Passes t=90s cooldown check -> spawns via co-op CIS Dropship! */
    CHECK(g_transport_calls >= 1u && g_roster_calls == 0u);
    g_passenger_hooks_ready = 0;

    /* 3. H4 Safety Cap: A hung peer stuck in PrepareMission (in_mission=0) holds up to 120s, then unblocks past 120s
     *    via diegetic Bot Fabricator apron while still refusing foreign Dropship cargo against the hung peer! */
    game_state = HF_STATE_SHIP;
    Seconds(1);
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 11u);
    role = HF_SESSION_HOST;
    game_state = HF_STATE_MISSION;
    ResetMockCountersAndModState();
    {
        uint64_t fab_res = 0x4FB8EB356AC8553EULL;
        uint32_t fab_eid = 6882u, fab_ts = fab_eid % 32u;
        float fab_pos[3] = {220.0f, 200.0f, 10.0f};
        memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 15u * UK_EM_DESCRIPTOR_STRIDE + 0u, &fab_res, 8u);
        memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 15u * UK_EM_DESCRIPTOR_STRIDE + 8u, &fab_eid, 4u);
        g_tm_buckets[fab_ts].k = fab_eid;
        g_tm_buckets[fab_ts].v = fab_ts;
        memcpy(g_tm_data[fab_ts] + 0x2E0u, fab_pos, 12u);
    }
    config = ChaosDefaults();
    config.grace = 30;
    config.cooldown = 30;
    config.bots_weight = 100;
    config.squids_weight = 0;
    Publish();
    ChaosReset(&clock_state, &config);
    SetMockLobbyPeers(2u, peers2);
    Seconds(5); /* clock age ~4s */
    memcpy(peer_ev.data, &peer_prep, sizeof peer_prep);
    OnMessage(self, (const HfEventInfo*)&peer_ev, NULL);

    Seconds(110); /* clock age ~114s, since_join ~114s < 120s -> still blocked across t=30, 60, 90! */
    CHECK(g_transport_calls == 0u && g_roster_calls == 0u && skipped_logs >= 3u);
    Seconds(15);  /* clock age ~129s > 120s safety cap -> t=120s / 129s unblocks via co-op staggered roster! */
    CHECK(g_transport_calls == 0u && g_roster_calls >= 4u);
}

static void TestV034BotDropDeadlockAndCityHardening(void)
{
    /* 1. Partial headroom & alternate-faction fallback on native Squids (total-war: faction_cap=40, total_cap=64, squad_size=20) */
    ChaosConfig tw = ChaosDefaults();
    ChaosApplyHostIntensity(&tw, &tw, CD_CHAOS_TOTAL_WAR);
    CHECK(tw.faction_cap == 40 && tw.total_cap == 64 && tw.squad_size == 20);
    ChaosEvidence ev = {0};
    ev.host = ev.mission = ev.players = ev.closure = ev.resident = ev.peers = 1;
    ev.placement = ev.constructor = ev.arrival = ev.population_known = 1;
    ev.native_faction = CHAOS_SQUIDS;
    ev.difficulty = 11;
    ev.live[CHAOS_BOTS] = 15; ev.total_live = 15; ev.mission_spawned = 26;
    CHECK(ChaosRefuse(&tw, &ev, CHAOS_BOTS) == NULL);
    CHECK(ChaosEffectiveSquadSize(&tw, &ev, CHAOS_BOTS) == 20);
    ev.live[CHAOS_BOTS] = 36; ev.total_live = 36;
    CHECK(ChaosRefuse(&tw, &ev, CHAOS_BOTS) == NULL);
    CHECK(ChaosEffectiveSquadSize(&tw, &ev, CHAOS_BOTS) == 4);
    ev.live[CHAOS_BOTS] = 39; ev.total_live = 39; /* rem=1 < min_wave=2 -> refuses Bots, allows Bugs */
    CHECK(strcmp(ChaosRefuse(&tw, &ev, CHAOS_BOTS), "population_cap") == 0);
    CHECK(ChaosRefuse(&tw, &ev, CHAOS_BUGS) == NULL);

    /* Live Tick() fallback: Bots capped at 39/40 on native Squids with both weights>0 -> falls back to Bug swarm! */
    InitMockGameArenas(CHAOS_NATIVE_SQUIDS_BIT, 11u);
    role = HF_SESSION_SOLO;
    game_state = HF_STATE_MISSION;
    ResetMockCountersAndModState();
    ChaosApplyHostIntensity(&config, &g_ini_config, CD_CHAOS_TOTAL_WAR);
    config.grace = 15; config.cooldown = 30;
    config.bots_weight = 199; config.bugs_weight = 1; /* strongly favors Bots */
    Publish();
    ChaosReset(&clock_state, &config);
    for (uint32_t i = 0; i < 39u; i++) {
        CHECK(ChaosTrackerRecordSpawnAt(&g_tracker, CHAOS_BOTS, 8000u + i, 0, 10.0));
    }
    Seconds(16);
    Seconds(8); /* Three paced breach subwaves. */
    CHECK(g_roster_calls >= 6 && g_transport_calls == 0);

    /* 2. Paired sub-entity 0x426b3df007be9f18 is NOT double-counted & corpse wrapper 0x62928899dac02979 suppressed */
    CHECK(ChaosEnemyFamily(0x426b3df007be9f18ull) == -1);
    CHECK(ChaosIsKnownCorpseWrapper(0x62928899DAC02979ull) == 1);
    InitMockGameArenas(CHAOS_NATIVE_SQUIDS_BIT, 11u);
    role = HF_SESSION_SOLO;
    game_state = HF_STATE_MISSION;
    ResetMockCountersAndModState();
    ChaosApplyHostIntensity(&config, &g_ini_config, CD_CHAOS_TOTAL_WAR);
    config.grace = 15; config.cooldown = 30; config.squad_size = 6;
    config.bots_weight = 100; config.bugs_weight = 0;
    Publish();
    ChaosReset(&clock_state, &config);
    Seconds(16);
    CHECK(g_transport_calls == 1 && g_pending.active && g_pending.squad_size == 6);
    HfSpawnEvent corpse_ev = {0};
    corpse_ev.info.size = sizeof corpse_ev;
    corpse_ev.entity = 8500u; corpse_ev.resource = 0x62928899DAC02979ull; corpse_ev.authority = 1;
    OnSpawn(self, (const HfEventInfo*)&corpse_ev, NULL);
    CHECK(spawn_unmapped_logs == 0u);
    HfSpawnEvent sub_ev = {0};
    sub_ev.info.size = sizeof sub_ev;
    sub_ev.entity = 8501u; sub_ev.resource = 0x426b3df007be9f18ull; sub_ev.authority = 1;
    OnSpawn(self, (const HfEventInfo*)&sub_ev, NULL);
    CHECK(g_pending.unloaded_count == 0 && g_tracker.live[CHAOS_BOTS] == 0);
    for (uint32_t s = 0; s < 6u; s++) {
        HfSpawnEvent b_ev = {0};
        b_ev.info.size = sizeof b_ev;
        b_ev.entity = 8600u + s; b_ev.resource = 0x0002ba767df856f3ull; b_ev.authority = 1;
        OnSpawn(self, (const HfEventInfo*)&b_ev, NULL);
    }
    CHECK(g_pending.unloaded_count == 6 && g_tracker.live[CHAOS_BOTS] == 6 && g_tracker.mission_spawned == 6);

    /* 3. Mega City tight |dz| anchor guard */
    float player[3] = {100.0f, 200.0f, 5.0f};
    float players[1][3] = {{100.0f, 200.0f, 5.0f}};
    float roof[3] = {145.0f, 200.0f, 23.0f};   /* |dz| = 18m rooftop */
    float street[3] = {145.0f, 200.0f, 9.0f};  /* |dz| = 4m street */
    CHECK(!ChaosAnchorValidEx(roof, player, players, 1, 6.0f));
    CHECK(!ChaosAnchorValid(roof, player, players, 1));
    CHECK(ChaosAnchorValidEx(street, player, players, 1, 6.0f));
}

static void TestV035Mission2PreloadRearmAndCoopSafeRoster(void)
{
    /* 1. ChaosRefMapInspect collision-chain & stale refcount inspection */
    uint8_t entries[16 * 16];
    memset(entries, 0xFF, sizeof entries);
    const uint64_t empty_k = 0xFFFFFFFFFFFFFFFFULL;
    const uint64_t pkg_a = 0xfdf011daecf24312ULL;
    const uint64_t pkg_b = 0x9e430d763af434c1ULL;
    const uint64_t one = 1ULL, zero = 0ULL;
    memcpy(entries + 3u * 16u + 0u, &pkg_a, 8);
    memcpy(entries + 3u * 16u + 8u, &one, 8);
    memcpy(entries + 4u * 16u + 0u, &pkg_b, 8);
    memcpy(entries + 4u * 16u + 8u, &one, 8);
    uint32_t used = 0, slot_a = 0, slot_b = 0;
    uint64_t rc_a = 0, rc_b = 0;
    int pres_a = 0, pres_b = 0;
    CHECK(ChaosRefMapInspect(entries, 16u, empty_k, pkg_a, &used, &pres_a, &slot_a, &rc_a));
    CHECK(used == 2u && pres_a == 1 && slot_a == 3u && rc_a == 1ULL);
    /* Resetting pkg_a.ref_count -> 0 in-place preserves key & collision slot_b */
    memcpy(entries + (size_t)slot_a * 16u + 8u, &zero, 8);
    CHECK(ChaosRefMapInspect(entries, 16u, empty_k, pkg_b, &used, &pres_b, &slot_b, &rc_b));
    CHECK(used == 2u && pres_b == 1 && slot_b == 4u && rc_b == 1ULL);

    /* 2. v2.3 Symmetric RefcountedPackageRelease on ResetMissionState (#43/#45/#46) + Mission-2 reload + mid-mission re-arm */
    InitMockGameArenas(CHAOS_NATIVE_SQUIDS_BIT, 11u);
    role = HF_SESSION_SOLO;
    game_state = HF_STATE_MISSION;
    ResetMockCountersAndModState();
    ChaosApplyHostIntensity(&config, &g_ini_config, CD_CHAOS_TOTAL_WAR);
    config.air_runs_enabled = 0;
    Publish();
    Seconds(6);
    CHECK(g_faction_resident[CHAOS_BOTS] && g_faction_resident[CHAOS_BUGS]);
    int bots_pkgs = g_preload_count[CHAOS_BOTS];
    int bugs_pkgs = g_preload_count[CHAOS_BUGS];
    CHECK(bots_pkgs >= 4 && bugs_pkgs >= 4);
    uint32_t owned_m1 = g_chaos_owned_pkg_count;
    CHECK(owned_m1 == (uint32_t)(bots_pkgs + bugs_pkgs + 1)); /* +1 for CHAOS_PKG_G3_SMOKE managed symmetrically via Chaos refmap */
    CHECK(g_load_package_calls == 0u);

    /* Simulate one shared package (ref == 2) held by an external engine system before mission teardown */
    uint64_t shared_pkg = g_preload_pkgs[CHAOS_BOTS][0];
    for (uint32_t s = 0; s < 256u; s++) {
        if (g_ref_slots[s].key == shared_pkg) g_ref_slots[s].ref = 2ULL;
    }

    /* Return to Ship: ResetMissionState() MUST call RefcountedPackageRelease (0x12FE4E0) on all owned packages!
     * Exclusive packages go 1 -> 0 (unloaded), shared_pkg goes 2 -> 1 (preserved), and repeated ResetMissionState() has 0 double-frees! */
    g_pkg_release_calls = 0u;
    g_pkg_double_free_errors = 0u;
    game_state = HF_STATE_SHIP;
    Seconds(3);
    ResetMissionState(); /* second reset must be a safe no-op */
    CHECK(!g_faction_resident[CHAOS_BOTS] && !g_faction_resident[CHAOS_BUGS]);
    CHECK(g_chaos_owned_pkg_count == 0u);
    CHECK(g_pkg_release_calls == owned_m1 && g_pkg_double_free_errors == 0u);
    for (uint32_t s = 0; s < 256u; s++) {
        if (g_ref_slots[s].key == shared_pkg) CHECK(g_ref_slots[s].ref == 1ULL);
        else if (g_ref_slots[s].key != 0ULL) CHECK(g_ref_slots[s].ref == 0ULL);
    }

    /* Enter Mission 2: shared_pkg is still resident (skips CallPkgRequest), while the (owned_m1 - 1) unloaded packages request cleanly! */
    g_pkg_request_calls = 0;
    g_pkg_requested_items = 0;
    game_state = HF_STATE_MISSION;
    Seconds(6);
    CHECK(g_pkg_request_calls == owned_m1 - 1u && g_pkg_requested_items == owned_m1 - 1u);
    CHECK(g_faction_resident[CHAOS_BOTS] && g_faction_resident[CHAOS_BUGS]);

    /* 3. Mid-mission eviction watchdog + safety guards: inconclusive PackageStateExe (-1), shared refcnt > 1, or unowned package must NEVER overwrite ref_count! */
    uint64_t saved_unloaded[3] = {
        g_preload_pkgs[CHAOS_BOTS][1],
        g_preload_pkgs[CHAOS_BOTS][2],
        g_preload_pkgs[CHAOS_BUGS][0]
    };
    AddExeResidentPkg(saved_unloaded[0], 2u, 0u); /* mid-mission evicted, Chaos-owned ref=1 */
    AddExeResidentPkg(saved_unloaded[1], 2u, 0u); /* mid-mission evicted, shared ref=2 */
    AddExeResidentPkg(saved_unloaded[2], 2u, 0u); /* mid-mission evicted, unowned */
    for (uint32_t s = 0; s < 256u; s++) {
        if (g_ref_slots[s].key == saved_unloaded[1]) g_ref_slots[s].ref = 2ULL;
    }
    for (uint32_t oi = 0; oi < g_chaos_owned_pkg_count; oi++) {
        if (g_chaos_owned_pkgs[oi] == saved_unloaded[2]) {
            g_chaos_owned_pkgs[oi] = g_chaos_owned_pkgs[--g_chaos_owned_pkg_count];
            break;
        }
    }
    /* Corrupt manager->resources pointer temporarily so PackageStateExe returns -1 (inconclusive read) */
    uintptr_t saved_res_ptr = 0;
    memcpy(&saved_res_ptr, g_exe_mgr_mem + 0x208u, 8);
    uintptr_t zero_ptr = 0;
    memcpy(g_exe_mgr_mem + 0x208u, &zero_ptr, 8);
    CHECK(PackageStateExe((uintptr_t)g_arena_exe, kArenaExeSize, saved_unloaded[0]) == -1);
    g_pkg_request_calls = 0;
    Seconds(6); /* crosses 5.0s residency watchdog while PackageStateExe == -1 */
    CHECK(g_pkg_request_calls == 0u);
    for (uint32_t s = 0; s < 256u; s++) {
        if (g_ref_slots[s].key == saved_unloaded[0]) CHECK(g_ref_slots[s].ref == 1ULL);
        if (g_ref_slots[s].key == saved_unloaded[1]) CHECK(g_ref_slots[s].ref == 2ULL);
        if (g_ref_slots[s].key == saved_unloaded[2]) CHECK(g_ref_slots[s].ref == 1ULL);
    }
    unsigned eviction_releases=g_pkg_release_calls;
    /* Restore valid resources pointer: 5.0s watchdog catches eviction:
     *   - saved_unloaded[0] (Chaos-owned & ref==1) re-arms in-place (1 -> 0 -> 1)
     *   - saved_unloaded[1] (Chaos-owned & ref==2) preserves external ref==2 without deadlocking
     *   - saved_unloaded[2] (unowned, externally held ref==1) acquires Chaos's +1 ref (1 -> 2) */
    memcpy(g_exe_mgr_mem + 0x208u, &saved_res_ptr, 8);
    Seconds(6);
    CHECK(g_pkg_request_calls == 2u);
    CHECK(g_pkg_release_calls==eviction_releases+1 && !g_pkg_double_free_errors);
    for (uint32_t s = 0; s < 256u; s++) {
        if (g_ref_slots[s].key == saved_unloaded[0]) CHECK(g_ref_slots[s].ref == 1ULL);
        if (g_ref_slots[s].key == saved_unloaded[1]) CHECK(g_ref_slots[s].ref == 2ULL);
        if (g_ref_slots[s].key == saved_unloaded[2]) CHECK(g_ref_slots[s].ref == 2ULL);
    }
}

static HfDifficultySettings g_mock_d11_row;
static uintptr_t g_mock_d11_ptr_override = 0u;
static unsigned g_mock_proj_calls = 0;
static int g_mock_proj_result = HF_ACT_DONE;
static uint32_t g_last_proj_type = 0u;
static float g_last_proj_pos[3] = {0};
static float g_last_proj_dir[3] = {0};
typedef struct RecordedProj {
    uint32_t type;
    float pos[3];
    float dir[3];
} RecordedProj;
static RecordedProj g_recent_projs[32];
static unsigned g_recent_proj_count = 0u;

static HfStratagemSettings g_mock_strat_rows[8];
static uint64_t g_mock_strat_payloads[8];
static uint32_t g_mock_strat_count = 0u;
static unsigned g_mock_add_entity_calls = 0u;
static uint64_t g_mock_last_entity_base = 0ULL;
static char g_mock_last_entity_name[128] = {0};
static unsigned g_mock_beacon_calls = 0u;
static uint32_t g_mock_last_beacon_stype = 0u;
static float g_mock_last_beacon_pos[3] = {0};

static uint64_t Murmur64ATest_(const char* s)
{
    const uint64_t m = 0xc6a4a7935bd1e995ULL;
    const int r = 47;
    size_t len = strlen(s);
    uint64_t h = len * m;
    const uint8_t* data = (const uint8_t*)s;
    const uint8_t* end = data + (len & ~(size_t)7u);
    while (data != end) {
        uint64_t k = 0;
        memcpy(&k, data, 8);
        k *= m; k ^= k >> r; k *= m;
        h ^= k; h *= m;
        data += 8;
    }
    switch (len & 7u) {
        case 7: h ^= (uint64_t)data[6] << 48; /* fallthrough */
        case 6: h ^= (uint64_t)data[5] << 40; /* fallthrough */
        case 5: h ^= (uint64_t)data[4] << 32; /* fallthrough */
        case 4: h ^= (uint64_t)data[3] << 24; /* fallthrough */
        case 3: h ^= (uint64_t)data[2] << 16; /* fallthrough */
        case 2: h ^= (uint64_t)data[1] << 8;  /* fallthrough */
        case 1: h ^= (uint64_t)data[0]; h *= m;
    }
    h ^= h >> r; h *= m; h ^= h >> r;
    return h;
}

static uint64_t MockAddEntity(HfMod* m, const HfEntity* ent)
{
    (void)m;
    if (!ent || ent->size != sizeof(HfEntity) || !ent->name) return 0ULL;
    ++g_mock_add_entity_calls;
    g_mock_last_entity_base = ent->base;
    snprintf(g_mock_last_entity_name, sizeof g_mock_last_entity_name, "%s", ent->name);
    return Murmur64ATest_(ent->name);
}

static uint32_t MockAddStratagem(HfMod* m, const HfStratagem* st)
{
    (void)m;
    if (!st || st->size != sizeof(HfStratagem) || !st->name || g_mock_strat_count >= 8u) return 0u;
    uint32_t idx = g_mock_strat_count++;
    uint32_t stype = 150u + idx;
    HfStratagemSettings* row = &g_mock_strat_rows[idx];
    memset(row, 0, sizeof *row);
    row->type = stype;
    /* Simulate Eagle base inheriting HF_TRAIT_EAGLE & Eagle Rearm linked_type before sanitization */
    row->traits = (st->flags ? st->flags : HF_TRAIT_ARMOR_PIERCING) | HF_TRAIT_EAGLE;
    row->linked_type = HF_STRATAGEM_EAGLE_REARM;
    row->call_in_time = 2.5f;
    row->package = CHAOS_PKG_EAGLE_BASE;
    g_mock_strat_payloads[idx] = (st->payload && st->payload_count > 0u) ? st->payload[0] : 0ULL;
    return stype;
}

static uintptr_t MockStratagemRow(uint32_t type)
{
    if (type < 150u || type >= 150u + g_mock_strat_count) return 0u;
    return (uintptr_t)&g_mock_strat_rows[type - 150u];
}

static int MockActivateBeacon(uint32_t stype, const float pos[3])
{
    ++g_mock_beacon_calls;
    g_mock_last_beacon_stype = stype;
    if (pos) memcpy(g_mock_last_beacon_pos, pos, 12);
    return 1;
}

static uintptr_t MockDifficultyRow(uint32_t level)
{
    if (level == 11u) return g_mock_d11_ptr_override ? g_mock_d11_ptr_override : (uintptr_t)&g_mock_d11_row;
    return 0u;
}
static int MockSpawnProjectile(HfMod* m, uint32_t type, const float pos[3], const float dir[3])
{
    (void)m;
    ++g_mock_proj_calls;
    g_last_proj_type = type;
    if (pos) memcpy(g_last_proj_pos, pos, 12);
    if (dir) memcpy(g_last_proj_dir, dir, 12);
    if (g_recent_proj_count < 32u) {
        RecordedProj* rp = &g_recent_projs[g_recent_proj_count++];
        rp->type = type;
        if (pos) memcpy(rp->pos, pos, 12);
        if (dir) memcpy(rp->dir, dir, 12);
    }
    MockNestedPayload();
    return g_mock_proj_result;
}
#include "ownership_api_mock.h"

static const char* MockOrigText(uint32_t id, void* a, void* b, void* c)
{
    (void)id; (void)a; (void)b; (void)c;
    return "HELL FORGE";
}

static void TestV040UltrakillD12PoolsAndCloneWarsTheater(HfApi* api)
{
    /* 1. Havok kPhysicsPools uncap: verifies vanilla & HellForge 0.1.47 pins, setup-already-ran guard, & pin corruption fail-closed */
    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT, 11u);
    ResetMockCountersAndModState();
    for (unsigned i = 0; i < UK_PHYSICS_POOL_COUNT; i++) {
        const UkPhysicsPoolPatch* p = &kUkPhysicsPools[i];
        memcpy(g_arena_game + p->rva, p->prefix, p->value_off);
        uint32_t v = (i & 1u) ? p->hf0147_val : p->vanilla_val;
        memcpy(g_arena_game + p->rva + p->value_off, &v, 4u);
    }
    uint64_t zero_setup = 0ULL;
    memcpy(g_arena_game + UK_PHYSICS_SETUP_RVA, &zero_setup, 8u);
    CHECK(UltrakillPatchPoolsWithOps((uintptr_t)g_arena_game, kArenaGameSize, MockRead, MockWrite) == 1);
    for (unsigned i = 0; i < UK_PHYSICS_POOL_COUNT; i++) {
        uint32_t got = 0u;
        memcpy(&got, g_arena_game + kUkPhysicsPools[i].rva + kUkPhysicsPools[i].value_off, 4u);
        CHECK(got == kUkPhysicsPools[i].ultrakill_val);
    }
    /* Setup already ran -> returns 0 without writing */
    uint64_t done_setup = 0x12345678ULL;
    memcpy(g_arena_game + UK_PHYSICS_SETUP_RVA, &done_setup, 8u);
    CHECK(UltrakillPatchPoolsWithOps((uintptr_t)g_arena_game, kArenaGameSize, MockRead, MockWrite) == 0);
    /* Corrupted opcode byte -> fails closed with -1 */
    memcpy(g_arena_game + UK_PHYSICS_SETUP_RVA, &zero_setup, 8u);
    g_arena_game[kUkPhysicsPools[2].rva] ^= 0xFFu;
    CHECK(UltrakillPatchPoolsWithOps((uintptr_t)g_arena_game, kArenaGameSize, MockRead, MockWrite) == -1);
    g_arena_game[kUkPhysicsPools[2].rva] ^= 0xFFu;

    /* 2. O(1) 4,096-unit ChaosTracker hash table stress check (2,500 live units) */
    ChaosTracker big_tr;
    ChaosTrackerReset(&big_tr);
    for (uint32_t e = 10000u; e < 12500u; ++e) {
        CHECK(ChaosTrackerRecordSpawnAt(&big_tr, (int)(e % 3u), e, 0, 1.0) == 1);
        CHECK(ChaosTrackerHasEntity(&big_tr, e) == 1);
        CHECK(ChaosTrackerRecordSpawnAt(&big_tr, (int)(e % 3u), e, 0, 1.0) == 0);
    }
    CHECK(big_tr.total_live == 2500 && big_tr.mission_spawned == 2500);
    big_tr.units[0].active = 0u;
    big_tr.units[1249].active = 0u;
    ChaosTrackerRecount(&big_tr);
    CHECK(big_tr.total_live == 2498 && !ChaosTrackerHasEntity(&big_tr, 10000u) && ChaosTrackerHasEntity(&big_tr, 12499u));

    /* 3. Level 12 ULTRAKILL DifficultySettings row-11 mutation, HUD text override, 942m map area, & 2,000-3,000 unit Clone Wars theater */
    memset(&g_mock_d11_row, 0, sizeof g_mock_d11_row);
    g_mock_d11_row.unlock_item = 0xA0AE653Au;
    g_mock_d11_row.level = 11u;
    g_mock_d11_row.name_text = 0x55AA0011u;
    g_mock_d11_row.description_text = 0x55AA0012u;
    g_mock_d11_row.encounter_points = 1500.0f;
    g_mock_d11_row.guardforce_points = 1500.0f;
    g_mock_d11_row.spawner_cooldown = 1.0f;
    for (int i = 0; i < 4; i++) g_mock_d11_row.map_radius[i] = 0.76f;
    for (int f = 0; f < 3; f++) { g_mock_d11_row.patrol_interval[f] = 35.0f; g_mock_d11_row.patrol_cap[f] = 60u; }

    api->difficulty_row = MockDifficultyRow;
    api->spawn_projectile = MockSpawnProjectile;
    g_ultrakill.orig_text = MockOrigText;
    g_mock_proj_calls = 0;

    /* Wire Context -> LevelGenerator (lg+0x1E4 mode=3, lg+0x2D70 radius=0.76, lg+0x2D74 border=0.93) */
    uint8_t* mock_ctx = (uint8_t*)calloc(1, 0xAF000u);
    uint8_t* mock_lg = (uint8_t*)calloc(1, 0x3000u);
    void* p_ctx = mock_ctx;
    void* p_lg = mock_lg;
    uint32_t lg_mode = 3u;
    float r_init = 0.76f, r_border = 0.98f;
    memcpy(g_arena_game + UK_CONTEXT_RVA, &p_ctx, 8);
    memcpy(mock_ctx + UK_CONTEXT_LG_OFF, &p_lg, 8);
    memcpy(mock_lg + UK_LG_MODE_OFF, &lg_mode, 4);
    memcpy(mock_lg + UK_LG_PLAYABLE_RADIUS_OFF, &r_init, 4);
    memcpy(mock_lg + UK_LG_BORDER_RADIUS_OFF, &r_border, 4);

    /* This selector also runs without the preceding host-options fixture. */
    char mods_dir[1600], unpacked_base[1650], unpacked_pkg[1700];
    snprintf(mods_dir, sizeof mods_dir, "%s\\mods", fixture);
    snprintf(unpacked_base, sizeof unpacked_base, "%s\\.unpacked", mods_dir);
    snprintf(unpacked_pkg, sizeof unpacked_pkg, "%s\\hash031", unpacked_base);
    CreateDirectoryA(mods_dir, NULL);
    CreateDirectoryA(unpacked_base, NULL);
    CreateDirectoryA(unpacked_pkg, NULL);
    char saved_fixture[1800], unpacked_mod[1750], host_json[1700];
    strcpy(saved_fixture, fixture);
    snprintf(unpacked_mod, sizeof unpacked_mod, "%s\\mods\\.unpacked\\hash031\\chaos-invasions", saved_fixture);
    snprintf(host_json, sizeof host_json, "%s\\mods\\clonedivers-host-options.json", saved_fixture);
    CreateDirectoryA(unpacked_mod, NULL);

    const uint64_t t0 = 134400000000000000ULL;
    CHECK(WriteTextWithMtime(
        host_json,
        "{\"format\":1,\"theaterPreset\":\"level12-ultrakill\",\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"fasterCorpseCleanup\":true,\"virtualTheaterBudget\":1600,\"mapRadiusPermille\":920}",
        t0));
    mock_lg[CD_LG_DIFFICULTY_OFF] = 12u;
    strcpy(fixture, unpacked_mod);
    /* Original-row pool/pressure contract runs on authoritative HOST;
     * separate modern solo tests cover30s grace, living quotas and owned debt. */
    role = HF_SESSION_HOST;
    game_state = HF_STATE_MISSION;
    ResetMockCountersAndModState();
    subscriptions = ticks = 0;
    CHECK(hellforge_mod_init(api, (HfMod*)&ownership_test_api) == 0);

    CHECK(g_ultrakill.d12_applied == 1);
    CHECK(UK_D12_ENCOUNTER_POINTS == 2800.0f && UK_D12_SPAWNER_COOLDOWN_S == 1.5f);
    CHECK(g_mock_d11_row.encounter_points == UK_D12_ENCOUNTER_POINTS && g_mock_d11_row.patrol_cap[0] == UK_D12_PATROL_CAP);
    CHECK(fabsf(g_mock_d11_row.spawner_cooldown - UK_D12_SPAWNER_COOLDOWN_S) < 0.001f);
    CHECK(g_mock_d11_row.major_objectives == 1u && g_mock_d11_row.optional_objectives == 5u);
    CHECK(fabsf(g_mock_d11_row.map_radius[0] - 2.000f) < 0.001f);
    CHECK(strcmp(UltrakillTextDetour(0x55AA0011u, NULL, NULL, NULL), "CLONE WARS") == 0);
    CHECK(strcmp(UltrakillTextDetour(0x55AA0012u, NULL, NULL, NULL), "12") == 0);
    CHECK(strcmp(UltrakillTextDetour(0x99999999u, NULL, NULL, NULL), "HELL FORGE") == 0);

    /* Run frames at 60 FPS -> verifies paced <= 2 SpawnRosterRow/frame, preserved lg+0x2D70 (0.76f), and 1,600+ virtual battalion units! */
    const uint32_t entered_start = g_ultrakill.multi_ring_spawns_total;
    const unsigned calls_start = g_roster_calls;
    unsigned max_roster_per_frame = 0u;
    for (int f = 0; f < 180; f++) {
        unsigned before = g_roster_calls;
        Tick(self, 1.0f / 60.0f, NULL);
        unsigned delta = g_roster_calls - before;
        if (delta > max_roster_per_frame) max_roster_per_frame = delta;
    }
    float live_r = 0.0f;
    memcpy(&live_r, mock_lg + UK_LG_PLAYABLE_RADIUS_OFF, 4);
    CHECK(fabsf(live_r - 0.76f) < 0.002f && fabsf(g_ultrakill.live_radius_factor - 0.76f) < 0.002f);
    CHECK(max_roster_per_frame <= UK_MAX_SPAWNS_PER_FRAME && UK_MAX_SPAWNS_PER_FRAME == 2u);
    CHECK(g_ultrakill.virtual_units_total >= 1580u && g_ultrakill.virtual_units_total <= 2200u);
    /* multi_ring_spawns_total is process-wide. At 3s only the first wave of
     * the first portal is due. Require fresh progress, then allow the actual
     * +3.6s / +6.8s schedule and a bounded 0.75s of paced queue service. */
    ChaosActiveBugBreach* first = &g_bug_breaches[0];
    CHECK(first->id && first->requested >= 12 && first->issued > 0);
    CHECK(first->opened + 0.4 <= clock_state.age && clock_state.age < first->opened + 3.6);
    CHECK(first->issued == ((unsigned)first->requested + 2u) / 3u);
    const uint32_t first_id = first->id;
    const unsigned early = first->issued;
    unsigned remaining = 0, waves = 0;
    double due = 0.0;
    for (unsigned q = 0; q < g_spawn_queue.count; ++q) {
        const ChaosSpawnJob* j = &g_spawn_queue.jobs[(g_spawn_queue.head + q) % UK_SPAWN_QUEUE_CAP];
        if (j->breach_id != first_id) continue;
        ++remaining;
        double after_open = j->not_before - first->opened;
        if (fabs(after_open - 3.6) < 1e-5) waves |= 1u;
        if (fabs(after_open - 6.8) < 1e-5) waves |= 2u;
        if (j->not_before > due) due = j->not_before;
    }
    CHECK(waves == 3u && early + remaining == (unsigned)first->requested);
    CHECK(due <= first->opened + 6.80001);
    const double deadline = due + 0.75; /* includes the latest +7.1s top-up */
    for (int f = 0; f < 480 && clock_state.age < deadline; ++f) {
        unsigned before = g_roster_calls;
        Tick(self, 1.0f / 60.0f, NULL);
        CHECK(g_roster_calls - before <= UK_MAX_SPAWNS_PER_FRAME);
        CHECK(first->id == first_id);
    }
    CHECK(clock_state.age >= deadline && first->issued >= 12u);
    CHECK(first->issued == (unsigned)first->requested);
    CHECK(g_ultrakill.multi_ring_spawns_total - entered_start >= 12u);
    CHECK(g_ultrakill.multi_ring_spawns_total - entered_start == g_roster_calls - calls_start);
    printf("PRESSURE_FRESH inherited=%u at3s=%u queued3s=%u first_issued=%u calls=%u source_elapsed=%.3f\n",
           entered_start, early, remaining, first->issued, g_roster_calls - calls_start, clock_state.age - first->opened);

    /* Preserve the existing pressure checkpoint on the HOST path. */
    clock_state.age+=31.0;
    ServiceChaosDropZones((uintptr_t)g_arena_game, 1);
    ServiceChaosBugBreaches((uintptr_t)g_arena_game, 1);
    ChaosSpawnQueueReset(&g_spawn_queue);
    /* Simulate EntityManager crossing governed reserve ceiling (900 live slots -> 1,148 free < 1,180 reserve): must hold real spawns! */
    for (uint32_t i = 0; i < 900u; i++) {
        uint64_t r = 0x0002ba767df856f3ull;
        uint32_t eid = 20000u + i;
        memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)i * 24u + 0u, &r, 8);
        memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)i * 24u + 8u, &eid, 4);
    }
    g_em_snap.valid = 0;
    ChaosSpawnJob test_job = {0};
    test_job.faction = CHAOS_BOTS;
    test_job.row_slot = 0u;
    test_job.flags = 0x3Cu;
    FixturePushJob(&g_spawn_queue, &test_job);
    unsigned before_full = g_roster_calls;
    DrainTheaterSpawnQueue((uintptr_t)g_arena_game, (uintptr_t)g_director_mem);
    CHECK(g_em_snap.valid == 1 && g_em_snap.free_slots == 1148u);
    CHECK(g_roster_calls == before_full); /* Zero EntityManager spawns when free_slots < 1,180! */

    /* Simulate transient EntityManager occupancy bulk-read failure (g_mock_fail_em_bulk_read == 1 -> g_em_snap.valid == 0
     * while CollectLivingPlayers still sees living_players == 1 and ChaosDue fires through full Tick()):
     * ALL population governors AND the due-wave scheduler (ev.constructor / bypass_hr) MUST fail closed! */
    memset(g_emgr_mem + UK_EM_DESCRIPTORS_OFF, 0, 2048u * 24u);
    /* Clearing the descriptors also erased player slot 0. Exercise the
     * intended snapshot-only failure, with a real living avatar. */
    uint32_t restored_avatar=101u;
    memcpy(g_emgr_mem+UK_EM_DESCRIPTORS_OFF+8u,&restored_avatar,4u);
    float still_living[4][3];
    CHECK(CollectLivingPlayers((uintptr_t)g_arena_game,still_living,NULL)==1);
    float low_budget = 100.0f;
    memcpy(g_director_mem + UK_DIR_REINFORCE_BUDGET_OFF, &low_budget, 4);
    g_ultrakill.budget_refresh_s = 0.0f;
    g_ultrakill.surge_accum_s = 1.0f;
    g_ultrakill.salvo_budget_tokens = 2.0f;
    clock_state.next = clock_state.age; /* Force scheduled Chaos wave due on the very next Tick()! */
    g_em_snap.valid = 1;
    g_em_snap.captured_age = -10.0;
    g_mock_fail_em_bulk_read = 1;
    unsigned roster_before_fail = g_roster_calls;
    unsigned transport_before_fail = g_transport_calls;
    unsigned proj_before_fail = g_mock_proj_calls;
    unsigned skip_before_fail = skipped_logs;
    uint32_t q_before_fail = g_spawn_queue.count;
    for (int f = 0; f < 30; f++) {
        Tick(self, 0.5f, NULL);
    }
    float budget_after_fail = 0.0f;
    memcpy(&budget_after_fail, g_director_mem + UK_DIR_REINFORCE_BUDGET_OFF, 4);
    CHECK(g_em_snap.valid == 0);
    CHECK(g_roster_calls == roster_before_fail); /* Neither theater queue nor due-wave scheduler spawned roster units! */
    CHECK(g_transport_calls == transport_before_fail); /* Due-wave scheduler did not dispatch transport waves either! */
    CHECK(skipped_logs > skip_before_fail); /* Due-wave refused with constructor_unqualified! */
    CHECK(g_spawn_queue.count == q_before_fail); /* New platoon admission & virtual promotion blocked! */
    CHECK(fabsf(budget_after_fail - 100.0f) < 0.01f); /* Director budget NOT topped up to 900 without valid occupancy! */
    CHECK(g_mock_proj_calls == proj_before_fail); /* Virtual projectiles blocked when occupancy read fails! */
    g_mock_fail_em_bulk_read = 0;
    g_em_snap.captured_age = -10.0;

    /* Host-role transitions WITHOUT options-file edits must synchronize HfDifficultySettings row 11 immediately! */
    /* Mid-mission demotion: SOLO -> JOINER restores baseline D11 row and flushes spawn queue */
    role = HF_SESSION_JOINER;
    Tick(self, 1.0f / 60.0f, NULL);
    CHECK(g_ultrakill.d12_applied == 0);
    CHECK(fabsf(g_mock_d11_row.map_radius[0] - 0.76f) < 0.001f);
    CHECK(strcmp(UltrakillTextDetour(0x55AA0011u, NULL, NULL, NULL), "HELL FORGE") == 0);
    CHECK(g_spawn_queue.count == 0u);

    /* Mid-mission promotion: JOINER -> HOST re-applies Level 12 row without file edit */
    role = HF_SESSION_HOST;
    Tick(self, 1.0f / 60.0f, NULL);
    CHECK(g_ultrakill.d12_applied == 1);
    CHECK(fabsf(g_mock_d11_row.map_radius[0] - 2.000f) < 0.001f);
    CHECK(strcmp(UltrakillTextDetour(0x55AA0011u, NULL, NULL, NULL), "CLONE WARS") == 0);

    /* Ship-state lobby transitions: HOST -> JOINER -> SOLO also synchronize D12 row immediately */
    game_state = HF_STATE_SHIP;
    Tick(self, 1.0f / 60.0f, NULL);
    role = HF_SESSION_JOINER;
    Tick(self, 1.0f / 60.0f, NULL);
    CHECK(g_ultrakill.d12_applied == 0 && fabsf(g_mock_d11_row.map_radius[0] - 0.76f) < 0.001f);
    /* Original-row pool/pressure contract runs on authoritative HOST;
     * separate modern solo tests cover30s grace, living quotas and owned debt. */
    role = HF_SESSION_HOST;
    Tick(self, 1.0f / 60.0f, NULL);
    CHECK(g_ultrakill.d12_applied == 1 && fabsf(g_mock_d11_row.map_radius[0] - 2.000f) < 0.001f);
    game_state = HF_STATE_MISSION;

    /* Switch back to standard mode -> restores Difficulty 11 row byte-for-byte! */
    CHECK(WriteTextWithMtime(
        host_json,
        "{\"format\":1,\"theaterPreset\":\"standard\",\"chaosIntensity\":\"standard\",\"heavySeaf\":\"standard\",\"fasterCorpseCleanup\":true}",
        t0 + 50000000ULL));
    Seconds(2);
    CHECK(g_ultrakill.d12_applied == 0);
    CHECK(g_mock_d11_row.encounter_points == 1500.0f && fabsf(g_mock_d11_row.map_radius[0] - 0.76f) < 0.001f);

    DeleteFileA(host_json);
    strcpy(fixture, saved_fixture);
    g_host_options_path[0] = 0;
    g_host_options_mtime = 0ULL;
    g_host_opts = cd_host_options_defaults();
    memset(g_arena_game + UK_CONTEXT_RVA, 0, 8u);
    free(mock_ctx);
    free(mock_lg);
}

static uintptr_t D12_MS_ABI CallD12ExtraStubWithIdx(const void* stub, uint32_t idx, uintptr_t bar_ptr)
{
    uintptr_t out_ptr = 0u;
    __asm__ __volatile__(
        "movl %[idx], %%eax\n\t"
        "movq %[bar], %%rcx\n\t"
        "callq *%[stub]\n\t"
        "movq %%rax, %[out]\n\t"
        : [out] "=r"(out_ptr)
        : [stub] "r"(stub), [idx] "r"(idx), [bar] "r"(bar_ptr)
        : "rax", "rcx", "rdx", "r8", "memory", "cc");
    return out_ptr;
}

typedef struct D12BoardExecResult {
    uint64_t rax_out;
    uint64_t rdx_out;
    uint64_t r11_out;
    uint64_t rdi_out;
    uint64_t rcx_out;
    uint64_t r8_out;
    uint64_t r9_out;
    uint64_t r10_out;
    uint32_t hit_skip;
    float xmm_after[6][4];
} D12BoardExecResult;

typedef struct D12BoardExecCtx {
    uint64_t entry;
    uint64_t stack_slot20;
    uint64_t arg38;
    uint64_t arg40;
    uint64_t init_rbx;
    uint64_t init_rsi;
    uint64_t init_r14;
    uint64_t init_r12;
    uint64_t init_rdx;
    uint64_t init_r11;
    float xmm_in[6][4];
    D12BoardExecResult* out;
} D12BoardExecCtx;

static void ExecuteEmittedBoardStub(
    const void* stub_entry,
    uint32_t kind,
    uint32_t level,
    int32_t index,
    uintptr_t war_ptr,
    uint32_t planet,
    uint32_t default_slot,
    const float xmm_init[6][4],
    D12BoardExecResult* res)
{
    memset(res, 0, sizeof *res);
    D12BoardExecCtx ctx;
    memset(&ctx, 0, sizeof ctx);
    ctx.entry = (uint64_t)(uintptr_t)stub_entry;
    ctx.stack_slot20 = 0x778899AABBCCDDE0ULL;
    ctx.arg38 = (kind == 2u) ? (uint64_t)planet : (uint64_t)war_ptr;
    ctx.arg40 = (uint64_t)planet;
    ctx.init_rbx = (uint64_t)level;
    ctx.init_rsi = (uint64_t)(uint32_t)index;
    ctx.init_r14 = (uint64_t)level;
    ctx.init_r12 = (kind == 1u) ? (uint64_t)planet : (uint64_t)war_ptr;
    ctx.init_rdx = (uint64_t)default_slot;
    ctx.init_r11 = (uint64_t)default_slot;
    memcpy(ctx.xmm_in, xmm_init, sizeof ctx.xmm_in);
    ctx.out = res;

    register const D12BoardExecCtx* r15_ctx __asm__("r15") = &ctx;
    __asm__ __volatile__(
        "pushq %%rbp\n\t"
        "subq $0x60, %%rsp\n\t"
        "movq 0x08(%%r15), %%rax\n\t"
        "movq %%rax, 0x20(%%rsp)\n\t"
        "movq 0x10(%%r15), %%rax\n\t"
        "movq %%rax, 0x38(%%rsp)\n\t"
        "movq 0x18(%%r15), %%rax\n\t"
        "movq %%rax, 0x40(%%rsp)\n\t"
        "movups 0x50(%%r15), %%xmm0\n\t"
        "movups 0x60(%%r15), %%xmm1\n\t"
        "movups 0x70(%%r15), %%xmm2\n\t"
        "movups 0x80(%%r15), %%xmm3\n\t"
        "movups 0x90(%%r15), %%xmm4\n\t"
        "movups 0xA0(%%r15), %%xmm5\n\t"
        "movq 0x20(%%r15), %%rbx\n\t"
        "movq 0x28(%%r15), %%rsi\n\t"
        "movq 0x30(%%r15), %%r14\n\t"
        "movq 0x38(%%r15), %%r12\n\t"
        "movq 0x40(%%r15), %%rdx\n\t"
        "movq 0x48(%%r15), %%r11\n\t"
        "movq $0x1122334455667788, %%rcx\n\t"
        "movq $0x2233445566778899, %%r8\n\t"
        "movq $0x33445566778899AA, %%r9\n\t"
        "movq $0x445566778899AABB, %%r10\n\t"
        "callq *0x00(%%r15)\n\t"
        "movq 0xB0(%%r15), %%r12\n\t"
        "movq %%rax, 0x00(%%r12)\n\t"
        "movq %%rdx, 0x08(%%r12)\n\t"
        "movq %%r11, 0x10(%%r12)\n\t"
        "movq %%rdi, 0x18(%%r12)\n\t"
        "movq %%rcx, 0x20(%%r12)\n\t"
        "movq %%r8,  0x28(%%r12)\n\t"
        "movq %%r9,  0x30(%%r12)\n\t"
        "movq %%r10, 0x38(%%r12)\n\t"
        "movl %%ebp, 0x40(%%r12)\n\t"
        "movups %%xmm0, 0x44(%%r12)\n\t"
        "movups %%xmm1, 0x54(%%r12)\n\t"
        "movups %%xmm2, 0x64(%%r12)\n\t"
        "movups %%xmm3, 0x74(%%r12)\n\t"
        "movups %%xmm4, 0x84(%%r12)\n\t"
        "movups %%xmm5, 0x94(%%r12)\n\t"
        "addq $0x60, %%rsp\n\t"
        "popq %%rbp\n\t"
        :
        : "r"(r15_ctx)
        : "rax", "rbx", "rcx", "rdx", "rsi", "rdi",
          "r8", "r9", "r10", "r11", "r12", "r14",
          "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5",
          "memory", "cc");
}

static int g_test_reg_race_mode = 0;
static int g_test_reg_race_fired = 0;
static HANDLE g_test_reg_worker_thread = NULL;
static volatile LONG g_test_reg_worker_started = 0;
static int g_test_reg_worker_rc = 0;
static char g_test_reg_worker_logs_dir[1700];

static DWORD WINAPI MockConcurrentRegistryReplacerThread(LPVOID param)
{
    int mode = (int)(intptr_t)param;
    InterlockedExchange(&g_test_reg_worker_started, 1);
    if (mode == 2 || mode == 3) {
        /* Cooperative atomic-replacement splice writer serialized via registered-items.json.lock */
        const char* needle = (mode == 2) ? "\"mixId\":77665544" : "\"mixId\":88776655";
        const char* entry  = (mode == 2)
            ? "{\"mixId\":77665544,\"copyOf\":54321,\"mod\":\"test.moved\",\"unit\":\"mov\"}"
            : "{\"mixId\":88776655,\"copyOf\":65432,\"mod\":\"test.stage1\",\"unit\":\"st1\"}";
        g_test_reg_worker_rc = D12RegisterRegistryItemEx(g_test_reg_worker_logs_dir, needle, entry, 0, NULL);
    } else if (mode == 4) {
        /* Lock-serialized full-snapshot atomic replacement (e.g. rewriting full registry without D12) at stage 1 */
        wchar_t wdir[MAX_PATH], wpath[MAX_PATH], wother[MAX_PATH];
        MultiByteToWideChar(CP_UTF8, 0, g_test_reg_worker_logs_dir, -1, wdir, MAX_PATH - 48);
        swprintf(wpath, MAX_PATH, L"%ls\\registered-items.json", wdir);
        swprintf(wother, MAX_PATH, L"%ls\\registered-items.json.snapshot", wdir);
        D12RegistryLock lk;
        if (!D12AcquireRegistryLock(wdir, &lk)) {
            g_test_reg_worker_rc = 0;
            return 0;
        }
        static const char kSnapshotJson[] =
            "{\"format\":1,\"items\":["
            "{\"mixId\":44332211,\"copyOf\":98765,\"mod\":\"test.snap\",\"unit\":\"snp\"},"
            "{\"kind\":\"difficulty\",\"mixId\":3369641098,\"copyOf\":2695783738,\"level\":11,\"mod\":\"skyeshade.hell-forge\",\"name\":\"hell_forge\"}"
            "]}\n";
        HANDLE hm_w = CreateFileW(wother, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        DWORD wr = 0u;
        BOOL ok = (hm_w != INVALID_HANDLE_VALUE) &&
                  WriteFile(hm_w, kSnapshotJson, (DWORD)strlen(kSnapshotJson), &wr, NULL) &&
                  wr == (DWORD)strlen(kSnapshotJson);
        if (hm_w != INVALID_HANDLE_VALUE) CloseHandle(hm_w);
        if (ok) ok = D12ReplaceFilePosixAtomic(wother, wpath);
        D12ReleaseRegistryLock(&lk);
        g_test_reg_worker_rc = ok ? 1 : 0;
    }
    return 0;
}

static void MockConcurrentRegistryWriterHook(const char* logs_folder_utf8, int stage)
{
    static HANDLE held=INVALID_HANDLE_VALUE;
    if (stage==3 && held!=INVALID_HANDLE_VALUE) {
        if (g_test_reg_race_mode==9) {
            static const char updated[]="{\"format\":1,\"items\":[{\"mixId\":55443322}]}";
            DWORD n=0;
            CHECK(WriteFile(held,updated,sizeof updated-1u,&n,NULL) && n==sizeof updated-1u);
            CHECK(SetEndOfFile(held));
        }
        CloseHandle(held);
        held=INVALID_HANDLE_VALUE;
        g_test_reg_race_fired=3;
        return;
    }
    if (g_test_reg_race_fired && !(stage==2 && g_test_reg_race_fired==1 && g_test_reg_race_mode>=6)) return;
    wchar_t wdir[MAX_PATH], wpath[MAX_PATH];
    MultiByteToWideChar(CP_UTF8, 0, logs_folder_utf8, -1, wdir, MAX_PATH - 48);
    swprintf(wpath, MAX_PATH, L"%ls\\registered-items.json", wdir);

    if (stage==2 && g_test_reg_race_mode>=8 && g_test_reg_race_fired==1) {
        if (g_test_reg_race_mode==10) {
            CHECK(DeleteFileW(wpath));
        } else {
            // Hold the new target for exactly one open. The next retry
            // sees either the identical staged bytes or a newer writer.
            held=CreateFileW(wpath,GENERIC_READ|GENERIC_WRITE,0,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
            CHECK(held!=INVALID_HANDLE_VALUE);
        }
        g_test_reg_race_fired=2;
        return;
    }
    if (stage==2 && g_test_reg_race_mode>=6 && g_test_reg_race_fired==1) {
        /* The producer rewrites the replacement in place. File ID and byte
         * length are unchanged, but only this latest snapshot is current. */
        BY_HANDLE_FILE_INFORMATION info;
        CHECK(D12QueryPathHandleInfo(wpath,&info) && info.nFileSizeLow<1024u);
        char newest[1024]="{\"format\":1,\"items\":[{\"mixId\":99887766},{\"mixId\":77889900},"
                           "{\"kind\":\"difficulty\",\"mixId\":3369641098,\"level\":11}]}";
        size_t n=strlen(newest);
        if (g_test_reg_race_mode==7) {
            DWORD bytes=0;
            char* complete=D12BuildSplicedRegistryJson(newest,(DWORD)n,&bytes);
            CHECK(complete && bytes<=info.nFileSizeLow);
            memcpy(newest,complete,bytes);
            free(complete);
            n=bytes;
        }
        CHECK(n<=info.nFileSizeLow);
        memset(newest+n,' ',info.nFileSizeLow-n);
        HANDLE f=CreateFileW(wpath,GENERIC_WRITE,FILE_SHARE_READ,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
        CHECK(f!=INVALID_HANDLE_VALUE);
        DWORD written=0;
        CHECK(WriteFile(f,newest,info.nFileSizeLow,&written,NULL) && written==info.nFileSizeLow);
        CloseHandle(f);
        g_test_reg_race_fired=2;
    } else if ((g_test_reg_race_mode == 1 || g_test_reg_race_mode == 5 || g_test_reg_race_mode >= 6) && stage == 1) {
        /* Exact HellForge registry.c WriteRegisteredItems() pattern: in-place CREATE_ALWAYS + FILE_SHARE_READ
         * occurring ONE instruction before D12's POSIX rename! */
        g_test_reg_race_fired = 1;
        static const char kConcurrentJson[] =
            "{\"format\":1,\"items\":["
            "{\"mixId\":99887766,\"copyOf\":12345,\"mod\":\"test.weapon\",\"unit\":\"wep\"},"
            "{\"kind\":\"difficulty\",\"mixId\":3369641098,\"copyOf\":2695783738,\"level\":11,\"mod\":\"skyeshade.hell-forge\",\"name\":\"hell_forge\"}"
            "]}\n";
        static const char complete[] =
            "{\"format\":1,\"items\":[{\"mixId\":99887766},{\"kind\":\"difficulty\",\"mixId\":3369641098,\"level\":11},"
            "{\"kind\":\"difficulty\",\"mixId\":2686115976,\"copyOf\":2695783738,\"level\":12,"
            "\"mod\":\"clonedivers.chaos-invasions\",\"name\":\"clonedivers.chaos-invasions:clone_wars\"}]}";
        const char* snapshot = g_test_reg_race_mode == 5 ? complete : kConcurrentJson;
        HANDLE hf_w = CreateFileW(wpath, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        CHECK(hf_w != INVALID_HANDLE_VALUE);
        DWORD wr = 0u;
        CHECK(WriteFile(hf_w, snapshot, (DWORD)strlen(snapshot), &wr, NULL) != 0);
        CloseHandle(hf_w);
    } else if ((g_test_reg_race_mode == 2 && stage == 0) ||
               ((g_test_reg_race_mode == 3 || g_test_reg_race_mode == 4) && stage == 1)) {
        /* Spawn concurrent thread performing atomic registry replacement at stage 0 (mode 2) or stage 1 (modes 3 & 4) */
        g_test_reg_race_fired = 1;
        snprintf(g_test_reg_worker_logs_dir, sizeof g_test_reg_worker_logs_dir, "%s", logs_folder_utf8);
        InterlockedExchange(&g_test_reg_worker_started, 0);
        g_test_reg_worker_rc = 0;
        g_test_reg_worker_thread = CreateThread(NULL, 0u, MockConcurrentRegistryReplacerThread,
                                                (LPVOID)(intptr_t)g_test_reg_race_mode, 0u, NULL);
        CHECK(g_test_reg_worker_thread != NULL);
        while (InterlockedCompareExchange(&g_test_reg_worker_started, 0, 0) == 0) Sleep(1u);
        Sleep(15u); /* Let worker thread contend directly on registered-items.json.lock while D12 is at stage 0/1! */
    }
}

static void TestV050GenuineDifficulty12SlotAndGating(HfApi* api)
{
    /* 1. Verify D12RegisterUnlockItemInFolder splices level 12 alongside existing HellForge level 11 entry */
    char logs_dir[1700], reg_file[1760];
    snprintf(logs_dir, sizeof logs_dir, "%s\\d12-logs", fixture);
    snprintf(reg_file, sizeof reg_file, "%s\\registered-items.json", logs_dir);
    CreateDirectoryA(logs_dir, NULL);
    FILE* rf = fopen(reg_file, "wb");
    CHECK(rf != NULL);
    fputs("{\"format\":1,\"items\":[{\"kind\":\"difficulty\",\"mixId\":111111,\"copyOf\":2695783738,\"level\":11,\"mod\":\"skyeshade.hell-forge\",\"name\":\"hell_forge\"}]}\n", rf);
    fclose(rf);

    CHECK(D12RegisterUnlockItemInFolder(logs_dir) == 2);
    CHECK(D12RegisterUnlockItemInFolder(logs_dir) == 1); /* Idempotent! */
    rf = fopen(reg_file, "rb");
    CHECK(rf != NULL);
    char reg_buf[1024] = {0};
    size_t rlen = fread(reg_buf, 1, sizeof(reg_buf) - 1u, rf);
    fclose(rf);
    reg_buf[rlen] = '\0';
    CHECK(strstr(reg_buf, "\"mixId\":111111") != NULL);
    CHECK(strstr(reg_buf, "\"mixId\":2686115976,\"copyOf\":2695783738,\"level\":12") != NULL);

    /* A complete registry replay must recognize equivalent JSON and
     * distinguish the primary items array from unrelated metadata. */
    const char pretty[] =
        "{\"format\":1,\"items\":[{\"kind\":\"difficulty\",\"mixId\" :\n 2686115976,"
        "\"copyOf\":2695783738,\"level\":12,\"mod\":\"clonedivers.chaos-invasions\","
        "\"name\":\"clonedivers.chaos-invasions:clone_wars\"}],\"attachments\":[]}\n";
    rf=fopen(reg_file,"wb");CHECK(rf!=NULL);fputs(pretty,rf);fclose(rf);
    CHECK(D12RegisterUnlockItemInFolder(logs_dir)==1);
    rf=fopen(reg_file,"rb");CHECK(rf!=NULL);
    rlen=fread(reg_buf,1,sizeof reg_buf,rf);fclose(rf);
    CHECK(rlen==sizeof pretty-1 && !memcmp(reg_buf,pretty,rlen));

    const char unrelated[] =
        "{\"format\":1,\"metadata\":{\"items\":[]},"
        "\"items\":[{\"mixId\":111111,\"extra\":{\"mixId\":2686115976}}],"
        "\"attachments\":[{\"mixId\":2686115976}]}";
    rf=fopen(reg_file,"wb");CHECK(rf!=NULL);fputs(unrelated,rf);fclose(rf);
    CHECK(D12RegisterUnlockItemInFolder(logs_dir)==2);
    CHECK(D12RegisterUnlockItemInFolder(logs_dir)==1);
    rf=fopen(reg_file,"rb");CHECK(rf!=NULL);
    rlen=fread(reg_buf,1,sizeof reg_buf-1,rf);fclose(rf);reg_buf[rlen]='\0';
    CHECK(strstr(reg_buf,"\"metadata\":{\"items\":[]}")!=NULL);
    CHECK(strstr(reg_buf,"\"extra\":{\"mixId\":2686115976}},{\"kind\":\"difficulty\",\"mixId\":2686115976,")!=NULL);
    CHECK(strstr(reg_buf,"\"attachments\":[{\"mixId\":2686115976}]")!=NULL);

    /* Snapshot truncated after the items array is still incomplete. */
    const char partial[]="{\"format\":1,\"items\":[],\"attachments\":[";
    rf=fopen(reg_file,"wb");CHECK(rf!=NULL);fputs(partial,rf);fclose(rf);
    CHECK(D12RegisterUnlockItemInFolder(logs_dir)==0);
    rf=fopen(reg_file,"rb");CHECK(rf!=NULL);
    rlen=fread(reg_buf,1,sizeof reg_buf,rf);fclose(rf);
    CHECK(rlen==sizeof partial-1 && !memcmp(reg_buf,partial,rlen));
    rf=fopen(reg_file,"wb");CHECK(rf!=NULL);fputs(pretty,rf);fclose(rf);

    /* 2. Verify D12ComputeBoardSlot across standard (<=6 regions), Super Earth (7 regions), and Cyberstan (8 regions) */
    uint8_t std_regions[6 * 0x18] = {0};
    for (uint32_t r = 0; r < 6u; ++r) {
        uint32_t p = 42u;
        memcpy(std_regions + r * 0x18u + 0u, &p, 4u);
        memcpy(std_regions + r * 0x18u + 4u, &r, 4u);
    }
    CHECK(D12ComputeBoardSlot(1u, 10u, 2, std_regions, 6u, 42u, 29u) == 29u);
    CHECK(D12ComputeBoardSlot(1u, 11u, 0, std_regions, 6u, 42u, 30u) == 100u);
    CHECK(D12ComputeBoardSlot(0u, 11u, 5, std_regions, 6u, 42u, 0u) == 108u);
    CHECK(D12ComputeBoardSlot(1u, 12u, 0, std_regions, 6u, 42u, 33u) == 90u);
    CHECK(D12ComputeBoardSlot(1u, 12u, 2, std_regions, 6u, 42u, 35u) == 92u);
    CHECK(D12ComputeBoardSlot(0u, 12u, 0, std_regions, 6u, 42u, 0u) == 93u);
    CHECK(D12ComputeBoardSlot(0u, 12u, 5, std_regions, 6u, 42u, 0u) == 98u);
    CHECK(D12ComputeBoardSlot(0u, 12u, 6, std_regions, 6u, 42u, 0u) == D12_BOARD_SKIP);

    /* 7-region Super Earth Mega Cities (regions 0..6) */
    uint8_t se_regions[7 * 0x18] = {0};
    for (uint32_t r = 0; r < 7u; ++r) {
        uint32_t p = 1u;
        memcpy(se_regions + r * 0x18u + 0u, &p, 4u);
        memcpy(se_regions + r * 0x18u + 4u, &r, 4u);
    }
    CHECK(D12ComputeBoardSlot(0u, 11u, 6, se_regions, 7u, 1u, 0u) == 109u);
    CHECK(D12ComputeBoardSlot(0u, 12u, 0, se_regions, 7u, 1u, 0u) == 31u);
    CHECK(D12ComputeBoardSlot(0u, 12u, 6, se_regions, 7u, 1u, 0u) == 91u);
    CHECK(D12ComputeBoardSlot(1u, 12u, 0, se_regions, 7u, 1u, 33u) == D12_BOARD_SKIP);

    /* 8-region Cyberstan Megafactories (regions 0..7) */
    uint8_t cy_regions[8 * 0x18] = {0};
    for (uint32_t r = 0; r < 8u; ++r) {
        uint32_t p = 77u;
        memcpy(cy_regions + r * 0x18u + 0u, &p, 4u);
        memcpy(cy_regions + r * 0x18u + 4u, &r, 4u);
    }
    CHECK(D12ComputeBoardSlot(0u, 11u, 7, cy_regions, 8u, 77u, 0u) == 100u);
    CHECK(D12ComputeBoardSlot(0u, 12u, 7, cy_regions, 8u, 77u, 0u) == 101u);
    CHECK(D12ComputeBoardSlot(1u, 12u, 0, cy_regions, 8u, 77u, 33u) == D12_BOARD_SKIP);

    /* 3. Full end-to-end D12TryInstallNativeSlot against mock HellForge d_code + 15-row difficulty table */
    uint8_t* hf_table = D12AllocNearGame((uintptr_t)g_arena_game, kArenaGameSize, 0x8000u, 0u);
    uint8_t* hf_code  = D12AllocNearGame((uintptr_t)g_arena_game, kArenaGameSize, 0x1000u, (uintptr_t)hf_table);
    uint8_t* hf_board = D12AllocNearGame((uintptr_t)g_arena_game, kArenaGameSize, 0x1000u, (uintptr_t)hf_code);
    CHECK(hf_table != NULL && hf_code != NULL && hf_board != NULL);
    memset(hf_table, 0, 0x8000u);
    memset(hf_code, 0x90, 0x1000u);

    /* Populate row 10 ("SUPER HELLDIVE") and row 11 ("HELL FORGE") inside moved 15-row table */
    HfDifficultySettings* row10 = (HfDifficultySettings*)(hf_table + 9u * D12_ROW_BYTES);
    row10->unlock_item = D12_SUPER_HELLDIVE_ITEM;
    row10->level = 10u;
    static const uint32_t kMockRow10Outposts[20] = {
        0u, 4u, 3u, 2u, 1u,
        0u, 5u, 3u, 2u, 1u,
        0u, 4u, 2u, 1u, 1u,
        0u, 0u, 0u, 0u, 0u
    };
    static const uint32_t kMockRow11MarathonOutposts[20] = {
        0u, 10u, 8u, 5u, 3u,
        0u, 13u, 8u, 5u, 3u,
        0u, 10u, 5u, 3u, 3u,
        0u,  0u, 0u, 0u, 0u
    };
    static const uint32_t kExpectedRow12Outposts[20] = {
        0u, 5u, 4u, 2u, 1u,
        0u, 6u, 4u, 2u, 1u,
        0u, 5u, 2u, 1u, 1u,
        0u, 0u, 0u, 0u, 0u
    };
    memcpy(row10->outposts, kMockRow10Outposts, sizeof kMockRow10Outposts);

    HfDifficultySettings* row11 = (HfDifficultySettings*)(hf_table + 10u * D12_ROW_BYTES);
    row11->unlock_item = 0x11111111u;
    row11->level = 11u;
    row11->name_text = 0x55AA0011u;
    row11->description_text = 0x55AA0012u;
    row11->encounter_points = 1100.0f;
    row11->guardforce_points = 900.0f;
    row11->spawner_cooldown = 14.0f;
    memcpy(row11->outposts, kMockRow11MarathonOutposts, sizeof kMockRow11MarathonOutposts);
    for (int i = 0; i < 4; ++i) row11->map_radius[i] = 2.00f;
    ((uint8_t*)row11)[0xECu] = 11u;

    /* Populate moved bands & distance after 15 rows (HellForge Level 11 2.0x scaled distance row: 0.76 * 2.0 = 1.52f) */
    uint8_t* hf_bands = hf_table + 15u * D12_ROW_BYTES;
    uint8_t* hf_dist  = hf_bands + 11u * 8u;
    uint64_t sh_band = 0xCAFEBABE12345678ULL;
    memcpy(hf_bands + 10u * 8u, &sh_band, 8u);
    float d11_dist[3] = {1.52f, 1.52f, 1.52f};
    memcpy(hf_dist + 10u * 12u, d11_dist, 12u);

    int32_t band_disp = (int32_t)((int64_t)(uintptr_t)hf_bands - (int64_t)(uintptr_t)g_arena_game);
    int32_t dist_disp = (int32_t)((int64_t)(uintptr_t)hf_dist  - (int64_t)(uintptr_t)g_arena_game);
    static const uint8_t kMockBandPrefix[4] = {0x49, 0x8B, 0x94, 0xC6};
    memcpy(g_arena_game + D12_BAND_SITE_RVA, kMockBandPrefix, 4u);
    memcpy(g_arena_game + D12_BAND_SITE_RVA + 4u, &band_disp, 4u);
    for (size_t i = 0u; i < 7u; ++i) {
        memcpy(g_arena_game + kD12DistanceSites[i].rva, kD12DistanceSites[i].prefix, kD12DistanceSites[i].disp_at);
        memcpy(g_arena_game + kD12DistanceSites[i].rva + kD12DistanceSites[i].disp_at, &dist_disp, 4u);
    }

    /* Wire d->code ExtraWidget (+0x00), kIconStub (+0x40), companion iconChecks (+0x9D0..+0xA00), kRadiiStub (+0xC40), and kBarSites[0] -> d->code + 0x100 */
    memcpy(hf_code + 0x000u, kD12ExtraWidgetTemplate, sizeof kD12ExtraWidgetTemplate);
    static const uint8_t kMockIconHead[5]      = {0x83, 0xFE, 0x0B, 0x0F, 0x85};
    static const uint8_t kMockIconChk0[6]      = {0x83, 0x7F, 0x04, 0x0B, 0x0F, 0x85};
    static const uint8_t kMockIconChk12[7]     = {0x83, 0x7C, 0x33, 0x04, 0x0B, 0x0F, 0x85};
    static const uint8_t kMockIconChk3[7]      = {0x83, 0x7C, 0x2B, 0x04, 0x0B, 0x0F, 0x85};
    static const uint8_t kMockRadiiHead[9]     = {0x41, 0x80, 0xBD, 0xF9, 0x00, 0x00, 0x00, 0x0B, 0x75};
    memcpy(hf_code + 0x040u, kMockIconHead, sizeof kMockIconHead);
    memcpy(hf_code + 0x9D0u, kMockIconChk0, sizeof kMockIconChk0);
    memcpy(hf_code + 0x9E0u, kMockIconChk12, sizeof kMockIconChk12);
    memcpy(hf_code + 0x9F0u, kMockIconChk12, sizeof kMockIconChk12);
    memcpy(hf_code + 0xA00u, kMockIconChk3, sizeof kMockIconChk3);
    memcpy(hf_code + 0xC40u + 14u, kMockRadiiHead, sizeof kMockRadiiHead);

    D12WriteE9JumpPad(api, (uintptr_t)g_arena_game + D12_BAR_SITE0_RVA, (uintptr_t)(hf_code + 0x100u), 8u);
    D12WriteE9JumpPad(api, (uintptr_t)g_arena_game + D12_BOARD_REG_SITE_RVA, (uintptr_t)(hf_board + 0x00u), 6u);
    D12WriteE9JumpPad(api, (uintptr_t)g_arena_game + D12_BOARD_PLN_SITE_RVA, (uintptr_t)(hf_board + 0x80u), 7u);
    D12WriteE9JumpPad(api, (uintptr_t)g_arena_game + D12_BOARD_DEF_SITE_RVA, (uintptr_t)(hf_board + 0x100u), 7u);
    g_arena_game[D12_BOARD_REG_MAX_RVA] = 0xBDu;
    uint32_t eleven = 11u;
    memcpy(g_arena_game + D12_BOARD_REG_MAX_RVA + 1u, &eleven, 4u);
    memcpy(g_arena_game + 0x5E4FAFu, kD12HfInPlace16Pin, 16u);
    memcpy(g_arena_game + 0x5E503Fu, kD12HfInPlace16Pin, 16u);
    memcpy(g_arena_game + 0x17C6AA3u, kD12HfInPlace12Pin, 12u);

    memcpy(g_arena_game + D12_OBJECTIVES_RVA + 0x28u, &eleven, 4u);
    memcpy(g_arena_game + D12_OPERATIONS_RVA + 0x10u, &eleven, 4u);
    memcpy(g_arena_game + D12_MISSIONS_RVA + 0x10u, &eleven, 4u);
    for (size_t i = 0u; i < 14u; ++i) {
        memcpy(g_arena_game + kD12DifficultyBounds[i].rva, kD12DifficultyBounds[i].prefix, kD12DifficultyBounds[i].imm_at);
        memcpy(g_arena_game + kD12DifficultyBounds[i].rva + kD12DifficultyBounds[i].imm_at, &eleven, kD12DifficultyBounds[i].width);
    }

    /* Temporarily point MockDifficultyRow(11) at row11 inside hf_table */
    uintptr_t prev_d11_override = g_mock_d11_ptr_override;
    g_mock_d11_ptr_override = (uintptr_t)row11;

    CdHostOptions def_opts = cd_host_options_defaults();
    CHECK(def_opts.theater_preset == CD_THEATER_CLONE_WARS);

    /* 3a. Verify fail-closed prerequisite checks (including row10 level, distance & bound opcode prefixes) AND full transactional rollback! */
    {
        /* Row 10 level mismatch refuses before touching anything */
        row10->level = 9u;
        D12NativeSlotState bad_r10 = {0};
        CHECK(D12TryInstallNativeSlot(&bad_r10, api, self, (uintptr_t)g_arena_game, kArenaGameSize, &def_opts) == -1);
        CHECK(bad_r10.state == -1 && bad_r10.rw_mem == NULL && bad_r10.rx_mem == NULL);
        row10->level = 10u;

        /* Distance site displacement mismatch refuses before touching anything */
        int32_t bad_disp = dist_disp + 0x100;
        memcpy(g_arena_game + kD12DistanceSites[4].rva + kD12DistanceSites[4].disp_at, &bad_disp, 4u);
        D12NativeSlotState bad_s = {0};
        CHECK(D12TryInstallNativeSlot(&bad_s, api, self, (uintptr_t)g_arena_game, kArenaGameSize, &def_opts) == -1);
        CHECK(bad_s.state == -1 && bad_s.rw_mem == NULL && bad_s.rx_mem == NULL);
        memcpy(g_arena_game + kD12DistanceSites[4].rva + kD12DistanceSites[4].disp_at, &dist_disp, 4u);

        /* Distance site opcode prefix corruption (while keeping disp32 intact!) refuses before touching anything */
        g_arena_game[kD12DistanceSites[2].rva] ^= 0xFFu;
        memset(&bad_s, 0, sizeof bad_s);
        CHECK(D12TryInstallNativeSlot(&bad_s, api, self, (uintptr_t)g_arena_game, kArenaGameSize, &def_opts) == -1);
        CHECK(bad_s.state == -1 && bad_s.rw_mem == NULL && bad_s.rx_mem == NULL);
        g_arena_game[kD12DistanceSites[2].rva] ^= 0xFFu;

        /* Difficulty bound opcode prefix corruption (while keeping imm == 11 intact!) refuses before touching anything */
        g_arena_game[kD12DifficultyBounds[3].rva] ^= 0xFFu;
        memset(&bad_s, 0, sizeof bad_s);
        CHECK(D12TryInstallNativeSlot(&bad_s, api, self, (uintptr_t)g_arena_game, kArenaGameSize, &def_opts) == -1);
        CHECK(bad_s.state == -1 && bad_s.rw_mem == NULL && bad_s.rx_mem == NULL);
        g_arena_game[kD12DifficultyBounds[3].rva] ^= 0xFFu;

        /* Corrupted companion stub slots (including leading opcode/ModRM/SIB bytes 0..2 at +0x9D0..+0xA00!)
         * MUST fail closed before touching anything! */
        hf_code[0x9D0u] ^= 0xFFu;
        memset(&bad_s, 0, sizeof bad_s);
        CHECK(D12TryInstallNativeSlot(&bad_s, api, self, (uintptr_t)g_arena_game, kArenaGameSize, &def_opts) == -1);
        CHECK(bad_s.state == -1 && bad_s.rw_mem == NULL && bad_s.rx_mem == NULL);
        hf_code[0x9D0u] ^= 0xFFu;

        static const uint32_t kChkSlots[3] = {0x9E0u, 0x9F0u, 0xA00u};
        for (size_t si = 0u; si < 3u; ++si) {
            for (size_t bi = 0u; bi < 3u; ++bi) {
                hf_code[kChkSlots[si] + bi] ^= 0xFFu;
                memset(&bad_s, 0, sizeof bad_s);
                CHECK(D12TryInstallNativeSlot(&bad_s, api, self, (uintptr_t)g_arena_game, kArenaGameSize, &def_opts) == -1);
                CHECK(bad_s.state == -1 && bad_s.rw_mem == NULL && bad_s.rx_mem == NULL);
                hf_code[kChkSlots[si] + bi] ^= 0xFFu;
            }
        }

        /* Injected partial write failures at step 4 (mid distance-site redirect) and step 22 (mid kD12DifficultyBounds)
         * MUST roll back EVERY prior patch byte-for-byte and leave all bounds == 11! */
        int fail_points[2] = {4, 22};
        for (int fp = 0; fp < 2; ++fp) {
            D12NativeSlotState rb_s = {0};
            g_mock_fail_write_countdown = fail_points[fp];
            CHECK(D12TryInstallNativeSlot(&rb_s, api, self, (uintptr_t)g_arena_game, kArenaGameSize, &def_opts) == -1);
            g_mock_fail_write_countdown = -1;
            CHECK(rb_s.state == -1 && rb_s.rw_mem == NULL && rb_s.rx_mem == NULL && rb_s.row12 == NULL);

            int32_t chk_band = 0, chk_dist4 = 0;
            memcpy(&chk_band, g_arena_game + D12_BAND_SITE_RVA + 4u, 4u);
            memcpy(&chk_dist4, g_arena_game + kD12DistanceSites[4].rva + kD12DistanceSites[4].disp_at, 4u);
            CHECK(chk_band == band_disp && chk_dist4 == dist_disp);
            CHECK(hf_code[0x000u] == 0x52u && hf_code[0x040u + 4u] == 0x85u && hf_code[0xC40u + 22u] == 0x75u);
            CHECK(memcmp(g_arena_game + 0x5E4FAFu, kD12HfInPlace16Pin, 16u) == 0);
            for (size_t bi = 0u; bi < 14u; ++bi) {
                uint32_t bval = 0u;
                memcpy(&bval, g_arena_game + kD12DifficultyBounds[bi].rva + kD12DifficultyBounds[bi].imm_at, kD12DifficultyBounds[bi].width);
                CHECK(bval == 11u);
            }
            HfDifficultySettings* r12_after = (HfDifficultySettings*)((uint8_t*)row11 + D12_ROW_BYTES);
            CHECK(r12_after->level == 0u);
        }

        /* Post-write readback mismatch on E9 jump pad (0x5E4FAF):
         *   Case A: write mutates 0x5E4FAF -> readback fails -> rollback succeeds & verifies -> memory freed cleanly.
         *   Case B: write mutates 0x5E4FAF -> readback fails AND rollback writes also fail -> RW/RX pages MUST be RETAINED (never freed while referenced)! */
        {
            D12NativeSlotState rb_ok = {0};
            g_mock_corrupt_readback_addr = (uintptr_t)g_arena_game + 0x5E4FAFu;
            g_mock_corrupt_readback_once = 2;
            g_mock_fail_all_writes_after_readback = 0;
            CHECK(D12TryInstallNativeSlot(&rb_ok, api, self, (uintptr_t)g_arena_game, kArenaGameSize, &def_opts) == -1);
            g_mock_corrupt_readback_addr = 0u;
            g_mock_corrupt_readback_once = 0;
            CHECK(rb_ok.state == -1 && rb_ok.rw_mem == NULL && rb_ok.rx_mem == NULL);
            CHECK(memcmp(g_arena_game + 0x5E4FAFu, kD12HfInPlace16Pin, 16u) == 0);

            uint8_t saved_row12_zero[D12_ROW_BYTES];
            memcpy(saved_row12_zero, (const uint8_t*)row11 + D12_ROW_BYTES, D12_ROW_BYTES);
            D12NativeSlotState rb_retain = {0};
            g_mock_corrupt_readback_addr = (uintptr_t)g_arena_game + 0x5E4FAFu;
            g_mock_corrupt_readback_once = 2;
            g_mock_fail_all_writes_after_readback = 1;
            g_mock_writing_active = 0;
            CHECK(D12TryInstallNativeSlot(&rb_retain, api, self, (uintptr_t)g_arena_game, kArenaGameSize, &def_opts) == -1);
            g_mock_corrupt_readback_addr = 0u;
            g_mock_corrupt_readback_once = 0;
            g_mock_fail_all_writes_after_readback = 0;
            g_mock_writing_active = 0;
            /* Because rollback writes failed while 0x5E4FAF still jumps into rx_mem, rw_mem & rx_mem MUST be retained! */
            CHECK(rb_retain.state == -1 && rb_retain.rw_mem != NULL && rb_retain.rx_mem != NULL);
            CHECK(g_arena_game[0x5E4FAFu] == 0xE9u);

            /* Manually restore fixture memory and free retained test allocations before proceeding */
            memcpy(g_arena_game + D12_BAND_SITE_RVA + 4u, &band_disp, 4u);
            for (size_t di = 0u; di < 7u; ++di) {
                memcpy(g_arena_game + kD12DistanceSites[di].rva + kD12DistanceSites[di].disp_at, &dist_disp, 4u);
            }
            memcpy(hf_code + 0x000u, kD12ExtraWidgetTemplate, sizeof kD12ExtraWidgetTemplate);
            memcpy(g_arena_game + 0x5E4FAFu, kD12HfInPlace16Pin, 16u);
            memcpy((uint8_t*)row11 + D12_ROW_BYTES, saved_row12_zero, D12_ROW_BYTES);
            VirtualFree(rb_retain.rw_mem, 0, MEM_RELEASE);
            VirtualFree(rb_retain.rx_mem, 0, MEM_RELEASE);
        }
    }

    D12NativeSlotState d12s = {0};
    CHECK(D12TryInstallNativeSlot(&d12s, api, self, (uintptr_t)g_arena_game, kArenaGameSize, &def_opts) == 1);
    CHECK(d12s.state == 1 && d12s.row12 == (HfDifficultySettings*)((uint8_t*)row11 + D12_ROW_BYTES));

    /* Verify Row 11 ("HELL FORGE") is 100% UNTOUCHED while Row 12 ("CLONE WARS") preserves HellForge Level 11's
     * 2.000f (>= 1.900f floor) map_radius without double-scaling SpreadLocations distance[11], and keeps 1.20x outposts! */
    CHECK(row11->level == 11u && fabsf(row11->encounter_points - 1100.0f) < 0.01f && fabsf(row11->map_radius[0] - 2.00f) < 0.001f);
    CHECK(memcmp(row11->outposts, kMockRow11MarathonOutposts, sizeof kMockRow11MarathonOutposts) == 0);
    CHECK(d12s.row12->level == 12u && d12s.row12->unlock_item == D12_UNLOCK_ITEM_ID);
    CHECK(d12s.row12->name_text == D12_NAME_TEXT_ID && d12s.row12->description_text == D12_NUM_TEXT_ID);
    CHECK(((const uint8_t*)d12s.row12)[0xECu] == 11u);
    CHECK(d12s.row12->major_objectives == 1u && d12s.row12->optional_objectives == 5u);
    CHECK(fabsf(d12s.row12->encounter_points - UK_D12_ENCOUNTER_POINTS) < 0.01f &&
          fabsf(d12s.row12->spawner_cooldown - UK_D12_SPAWNER_COOLDOWN_S) < 0.01f &&
          fabsf(d12s.row12->map_radius[0] - 2.000f) < 0.001f);
    CHECK(memcmp(d12s.row12->outposts, kExpectedRow12Outposts, sizeof kExpectedRow12Outposts) == 0);
    {
        float dist12[3] = {0};
        memcpy(dist12, d12s.rw_mem + 0x12500u + 11u * 12u, sizeof dist12);
        CHECK(fabsf(dist12[0] - 1.520f) < 0.001f && fabsf(dist12[1] - 1.520f) < 0.001f && fabsf(dist12[2] - 1.520f) < 0.001f);

        /* User/profile radius below 1.900f on D12 clamps to >= 1.900f and scales d12_distance[11] proportionally (1.52 * 0.95 = 1.444) */
        CdHostOptions sub_floor_opts = def_opts;
        sub_floor_opts.map_radius_permille = 785;
        D12PopulateRow12(&d12s, &sub_floor_opts);
        memcpy(dist12, d12s.rw_mem + 0x12500u + 11u * 12u, sizeof dist12);
        CHECK(fabsf(d12s.row12->map_radius[0] - 1.900f) < 0.001f);
        CHECK(fabsf(dist12[0] - 1.444f) < 0.002f && fabsf(dist12[1] - 1.444f) < 0.002f && fabsf(dist12[2] - 1.444f) < 0.002f);
        CHECK(memcmp(d12s.row12->outposts, kExpectedRow12Outposts, sizeof kExpectedRow12Outposts) == 0);

        D12PopulateRow12(&d12s, &def_opts);
        memcpy(dist12, d12s.rw_mem + 0x12500u + 11u * 12u, sizeof dist12);
        CHECK(fabsf(d12s.row12->map_radius[0] - 2.000f) < 0.001f && fabsf(dist12[0] - 1.520f) < 0.001f);
    }

    /* Verify kIconStub, companion iconChecks (+0x9D0..+0xA00), & kRadiiStub flipped jne (0x85/0x75) -> jb (0x82/0x72), and bounds/ranges widened 11 -> 12 */
    CHECK(hf_code[0x040u + 4u] == 0x82u);
    CHECK(hf_code[0x9D0u + 5u] == 0x82u);
    CHECK(hf_code[0x9E0u + 6u] == 0x82u);
    CHECK(hf_code[0x9F0u + 6u] == 0x82u);
    CHECK(hf_code[0xA00u + 6u] == 0x82u);
    CHECK(hf_code[0xC40u + 22u] == 0x72u);
    uint32_t obj_hi = 0u, op_hi = 0u, mis_hi = 0u, max_bound = 0u;
    memcpy(&obj_hi, g_arena_game + D12_OBJECTIVES_RVA + 0x28u, 4u);
    memcpy(&op_hi, g_arena_game + D12_OPERATIONS_RVA + 0x10u, 4u);
    memcpy(&mis_hi, g_arena_game + D12_MISSIONS_RVA + 0x10u, 4u);
    memcpy(&max_bound, g_arena_game + kD12DifficultyBounds[0].rva + kD12DifficultyBounds[0].imm_at, 4u);
    CHECK(obj_hi == 12u && op_hi == 12u && mis_hi == 12u && max_bound == 12u);

    /* Verify UltrakillTextDetour serves D12 text on ALL roles (including Joiner) while keeping D11 as "HELL FORGE",
     * and serves "LEVEL 12: STORMTROOPER" in EmpireDivers vs "LEVEL 12: CLONE WARS" in Clonedivers / Regular! */
    g_d12_slot.state = 1;
    role = HF_SESSION_JOINER;
    CHECK(strcmp(UltrakillTextDetour(D12_NAME_TEXT_ID, NULL, NULL, NULL), "CLONE WARS") == 0);
    CHECK(strcmp(UltrakillTextDetour(D12_NUM_TEXT_ID, NULL, NULL, NULL), "12") == 0);
    CHECK(strcmp(UltrakillTextDetour(0x55AA0011u, NULL, NULL, NULL), "HELL FORGE") == 0);

    /* Explicit activeMode="empire" in CdHostOptions -> "STORMTROOPER" on both Joiner & Host */
    {
        CdHostOptions parsed_emp;
        const char* emp_json = "{\"format\":1,\"theaterPreset\":\"clone-wars\",\"chaosIntensity\":\"total-war\",\"heavySeaf\":\"constant\",\"activeMode\":\"empire\",\"fasterCorpseCleanup\":true}";
        CHECK(cd_parse_host_options_json(emp_json, strlen(emp_json), &parsed_emp) == 1);
        CHECK(parsed_emp.active_mode == CD_MODE_EMPIRE);
        CHECK(parsed_emp.corpse_turbo_reaper == 0 && parsed_emp.corpse_delay_seconds == -1);
        CdHostOptions legacy;
        const char* stale = "{\"format\":1,\"theaterPreset\":\"clone-wars\",\"corpseTurboReaper\":true,\"corpseDelaySeconds\":0}";
        CHECK(cd_parse_host_options_json(stale, strlen(stale), &legacy) == 1);
        CHECK(legacy.corpse_turbo_reaper == 0 && legacy.corpse_delay_seconds == -1);
        CHECK(cd_effective_chaos_for_difficulty(&parsed_emp, 10) == CD_CHAOS_TOTAL_WAR);
        CHECK(cd_effective_chaos_for_difficulty(&parsed_emp, 12) == CD_CHAOS_CLONE_WARS);
        CHECK(cd_effective_heavy_seaf_for_difficulty(&parsed_emp, 10) == CD_HEAVY_SEAF_CONSTANT);
        CHECK(cd_effective_heavy_seaf_for_difficulty(&parsed_emp, 12) == CD_HEAVY_SEAF_CLONE_WARS);

        CdHostOptions bad_mode;
        const char* bad_json = "{\"format\":1,\"activeMode\":\"rebel-alliance\",\"fasterCorpseCleanup\":true}";
        CHECK(cd_parse_host_options_json(bad_json, strlen(bad_json), &bad_mode) == -1);

        g_host_opts = parsed_emp;
        RefreshActivePackMode(0);
        CHECK(strcmp(UltrakillTextDetour(D12_NAME_TEXT_ID, NULL, NULL, NULL), "STORMTROOPER") == 0);

        /* Forced level12-ultrakill displays "ULTRAKILL" */
        g_host_opts.theater_preset = CD_THEATER_LEVEL12_ULTRAKILL;
        CHECK(strcmp(UltrakillTextDetour(D12_NAME_TEXT_ID, NULL, NULL, NULL), "ULTRAKILL") == 0);

        /* hellforge-mods.json auto-detection (including stray disabled demo Empire pack + enabled r54 Empire pack) */
        CdActiveMode det_mode = CD_MODE_AUTO;
        const char* hf_emp_mods =
            "{\"format\":1,\"disabled\":[\"pack.b7b312b3-d764-4c7e-a287-3ce7e6b65851\",\"pack.ef3458f5-f409-4f24-8933-05fdc10a2101\"],"
            "\"order\":[\"clonedivers.chaos-invasions\",\"pack.b7b312b3-d764-4c7e-a287-3ce7e6b65851\",\"pack.ef3458f5-f409-4f24-8933-05fdc10a0061\"]}";
        CHECK(cd_parse_hellforge_mods_mode(hf_emp_mods, strlen(hf_emp_mods), &det_mode) == 1 && det_mode == CD_MODE_EMPIRE);

        const char* hf_clones_mods =
            "{\"format\":1,\"disabled\":[\"pack.ef3458f5-f409-4f24-8933-05fdc10a0061\"],"
            "\"order\":[\"clonedivers.chaos-invasions\",\"pack.b7b312b3-d764-4c7e-a287-3ce7e6b65851\",\"pack.ef3458f5-f409-4f24-8933-05fdc10a0061\"]}";
        CHECK(cd_parse_hellforge_mods_mode(hf_clones_mods, strlen(hf_clones_mods), &det_mode) == 1 && det_mode == CD_MODE_CLONES);

        const char* hf_reg_mods =
            "{\"format\":1,\"disabled\":[\"pack.ef3458f5-f409-4f24-8933-05fdc10a0061\",\"pack.b7b312b3-d764-4c7e-a287-3ce7e6b65851\"],"
            "\"order\":[\"clonedivers.chaos-invasions\",\"pack.b7b312b3-d764-4c7e-a287-3ce7e6b65851\",\"pack.ef3458f5-f409-4f24-8933-05fdc10a0061\"]}";
        CHECK(cd_parse_hellforge_mods_mode(hf_reg_mods, strlen(hf_reg_mods), &det_mode) == 1 && det_mode == CD_MODE_REGULAR);

        g_host_opts.active_mode = CD_MODE_REGULAR;
        g_detected_mods_mode = CD_MODE_AUTO;
        InterlockedExchange(&g_empire_mode_active, 0);
        g_client_host_empire_mode = 1;
        UpdateAirNoticeTheme();
        CHECK(!strcmp(ChaosAirNoticeDisplayName(8), "TIE Fighter Strafing Run"));
        g_detected_mods_mode = CD_MODE_CLONES;
        UpdateAirNoticeTheme();
        CHECK(EffectiveClientEmpireMode() == 1);
        CHECK(!strcmp(ChaosAirNoticeDisplayName(0), "ARC-170 Strafing Run"));
        CHECK(!strcmp(ChaosAirNoticeDisplayName(3), "LAAT/i Napalm Airstrike"));
        CHECK(!strcmp(ChaosAirNoticeDisplayName(4), "LAAT/i Smoke Strike"));
        CHECK(!strcmp(ChaosAirNoticeDisplayName(7), "LAAT/i Gas Strike"));
        CHECK(!strcmp(ChaosAirNoticeDisplayName(8), "Vulture Droid Strafing Run"));
        /* Empire joiner on a Clones/Regular host must follow host preload bit (0) while keeping local TIE banners. */
        g_client_host_empire_mode = 0;
        g_detected_mods_mode = CD_MODE_EMPIRE;
        InterlockedExchange(&g_empire_mode_active, 1);
        UpdateAirNoticeTheme();
        CHECK(EffectiveClientEmpireMode() == 0);
        CHECK(!strcmp(ChaosAirNoticeDisplayName(8), "TIE Fighter Strafing Run"));
        InterlockedExchange(&g_empire_mode_active, 0);
        g_client_host_empire_mode = 1;
        g_detected_mods_mode = CD_MODE_REGULAR;
        UpdateAirNoticeTheme();
        CHECK(!strcmp(ChaosAirNoticeDisplayName(8), "Fighter strafing run"));
        g_client_host_empire_mode = -1;
        g_detected_mods_mode = CD_MODE_AUTO;
        g_host_opts = cd_host_options_defaults();
        RefreshActivePackMode(0);
        CHECK(strcmp(UltrakillTextDetour(D12_NAME_TEXT_ID, NULL, NULL, NULL), "CLONE WARS") == 0);
    }
    g_d12_slot.state = 0;

    /* 3b. Execute the actual PAGE_EXECUTE_READ machine-code stubs on the CPU (d12_extra + all 3 D12EmitBoardStub kinds) */
    uintptr_t w10_a = CallD12ExtraStubWithIdx(d12s.rx_mem + 0x080u, 10u, 0xAAAABBBB0001ULL);
    uintptr_t w11_a = CallD12ExtraStubWithIdx(d12s.rx_mem + 0x080u, 11u, 0xAAAABBBB0001ULL);
    uintptr_t w11_b = CallD12ExtraStubWithIdx(d12s.rx_mem + 0x080u, 11u, 0xAAAABBBB0002ULL);
    uintptr_t w11_a_again = CallD12ExtraStubWithIdx(d12s.rx_mem + 0x080u, 11u, 0xAAAABBBB0001ULL);
    uintptr_t expected_w11_base = (uintptr_t)d12s.rw_mem + D12_BAR_SLOTS * 8u;
    CHECK(w10_a != w11_a);
    CHECK(w11_a == expected_w11_base);
    CHECK(w11_b == expected_w11_base + D12_WIDGET_BYTES);
    CHECK(w11_a_again == expected_w11_base);

    uint8_t* exec_page = (uint8_t*)VirtualAlloc(NULL, 0x1000u, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    uint8_t* mock_war = (uint8_t*)calloc(1, 0x50000u);
    CHECK(exec_page != NULL && mock_war != NULL);
    memset(exec_page, 0xCC, 0x1000u);

    /* Wrapper at +0x000..0x060: save caller rbp, clear ebp=0, jmp stub (because game.dll jumps, not calls, into stub!)
     * Back pad at +0x500: xor ebp, ebp; pop rbp; ret (0x31, 0xED, 0x5D, 0xC3) -> hit_skip == 0
     * Skip pad at +0x540: pop rbp; mov ebp, 1; ret (0x5D, 0xBD, 0x01,0x00,0x00,0x00, 0xC3) ->Wait: keep caller rbp intact?
     * Even simpler: ExecuteEmittedBoardStub calls wrapper (+0x000/+0x020/+0x040) which pushes rbp, sets rsp frame so
     * [entry_rsp+0x20..0x40] match ExecuteEmittedBoardStub's stack! Wait: if ExecuteEmittedBoardStub does `jmp` via
     * pushing back/skip return or if back_pad simply `ret`s because `ExecuteEmittedBoardStub` `callq`ed stub?
     * Check stack offsets in D12EmitBoardStub:
     *   entry_rsp: [entry_rsp+0x38] -> [rbp+0x40] (after `push rbp`), [entry_rsp+0x40] -> [rbp+0x48]!
     *   When ExecuteEmittedBoardStub executes `callq *%[entry]`, `callq` pushes an 8-byte return address!
     *   Wait: in ExecuteEmittedBoardStub above, before `callq`:
     *     `0x20(%rsp)` is at `caller_rsp + 0x20`. After `callq` pushes 8 bytes, `entry_rsp = caller_rsp - 8`!
     *     So at `entry_rsp`:
     *       `[entry_rsp + 0x00]` = return address pushed by `callq`!
     *       `[entry_rsp + 0x28]` = `caller_rsp + 0x20`!
     *   Whereas in `game.dll`, `game.dll` reaches stub via `E9 jmp` (NO return address pushed!).
     *   So if wrapper at `+0x000` is entered via `callq`, wrapper's `[rsp]` IS the return address to `ExecuteEmittedBoardStub`!
     *   If wrapper pops that return address into a scratch slot (e.g. `pop rax; mov [rip+saved_ret], rax; mov rax, 3; jmp stub`),
     *   then `entry_rsp == caller_rsp` EXACTLY as in `game.dll`'s `E9 jmp`!
     *   And `back_pad` (`mov dword ptr [rip+hit_flag], 0; jmp [rip+saved_ret]`) and
     *   `skip_pad` (`mov dword ptr [rip+hit_flag], 1; jmp [rip+saved_ret]`) return cleanly without touching ANY register or stack slot! */
    uint8_t* rw_scratch = (uint8_t*)VirtualAlloc(NULL, 0x1000u, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    CHECK(rw_scratch != NULL);
    /* Wait: rip-relative needs near alloc; we can use D12AllocNearGame for both exec_page and rw_scratch! */
    VirtualFree(exec_page, 0, MEM_RELEASE);
    VirtualFree(rw_scratch, 0, MEM_RELEASE);
    exec_page = D12AllocNearGame((uintptr_t)g_arena_game, kArenaGameSize, 0x1000u, 0u);
    rw_scratch = D12AllocNearGame((uintptr_t)g_arena_game, kArenaGameSize, 0x1000u, (uintptr_t)exec_page);
    CHECK(exec_page != NULL && rw_scratch != NULL);
    memset(exec_page, 0xCC, 0x1000u);
    memset(rw_scratch, 0, 0x1000u);

    uintptr_t fn_va = (uintptr_t)(void*)&D12BoardSlotFromSite;
    uintptr_t back_va = (uintptr_t)(exec_page + 0x500u);
    uintptr_t skip_va = (uintptr_t)(exec_page + 0x540u);
    size_t sz0 = D12EmitBoardStub(exec_page + 0x200u, 0u, (uintptr_t)(exec_page + 0x200u), fn_va, back_va, skip_va);
    size_t sz1 = D12EmitBoardStub(exec_page + 0x2C0u, 1u, (uintptr_t)(exec_page + 0x2C0u), fn_va, back_va, skip_va);
    size_t sz2 = D12EmitBoardStub(exec_page + 0x380u, 2u, (uintptr_t)(exec_page + 0x380u), fn_va, back_va, skip_va);
    CHECK(sz0 == 174u && sz1 == 169u && sz2 == 170u);

    /* Emit 3 entry trampolines at +0x000, +0x040, +0x080:
     *   pop rax                        ; 58  (consumes callq return address so RSP == game.dll E9-jmp RSP!)
     *   mov [rip + saved_ret], rax     ; 48 89 05 disp32
     *   mov eax, 3                     ; B8 03 00 00 00 (arm RAX=3 crash canary!)
     *   jmp stub_k                     ; E9 disp32 */
    for (uint32_t k = 0u; k < 3u; ++k) {
        uint8_t* tr = exec_page + k * 0x40u;
        uintptr_t stub_target = (uintptr_t)(exec_page + 0x200u + k * 0xC0u);
        tr[0] = 0x58u;
        tr[1] = 0x48u; tr[2] = 0x89u; tr[3] = 0x05u;
        int32_t disp_ret = (int32_t)((int64_t)(uintptr_t)(rw_scratch + 0x00u) - (int64_t)(uintptr_t)(tr + 8u));
        memcpy(tr + 4u, &disp_ret, 4u);
        tr[8] = 0xB8u; tr[9] = 0x03u; tr[10] = 0x00u; tr[11] = 0x00u; tr[12] = 0x00u;
        tr[13] = 0xE9u;
        int32_t disp_stub = (int32_t)((int64_t)stub_target - (int64_t)(uintptr_t)(tr + 18u));
        memcpy(tr + 14u, &disp_stub, 4u);
    }

    /* back_va (+0x500): mov ebp, 0; jmp qword ptr [rip + saved_ret] */
    exec_page[0x500u] = 0xBDu; memset(exec_page + 0x501u, 0, 4u);
    exec_page[0x505u] = 0xFFu; exec_page[0x506u] = 0x25u;
    int32_t disp_back_ret = (int32_t)((int64_t)(uintptr_t)(rw_scratch + 0x00u) - (int64_t)(uintptr_t)(exec_page + 0x50Bu));
    memcpy(exec_page + 0x507u, &disp_back_ret, 4u);

    /* skip_va (+0x540): mov ebp, 1; jmp qword ptr [rip + saved_ret] */
    exec_page[0x540u] = 0xBDu; exec_page[0x541u] = 1u; memset(exec_page + 0x542u, 0, 3u);
    exec_page[0x545u] = 0xFFu; exec_page[0x546u] = 0x25u;
    int32_t disp_skip_ret = (int32_t)((int64_t)(uintptr_t)(rw_scratch + 0x00u) - (int64_t)(uintptr_t)(exec_page + 0x54Bu));
    memcpy(exec_page + 0x547u, &disp_skip_ret, 4u);

    DWORD old_exec_prot = 0;
    CHECK(VirtualProtect(exec_page, 0x1000u, PAGE_EXECUTE_READ, &old_exec_prot) != 0);
    FlushInstructionCache(GetCurrentProcess(), exec_page, 0x1000u);

    /* Populate mock_war so both kind==0 (base+0x23018 / +0x26018) and kind==1,2 (ptr-0x23008 / -0x20008) work:
     *Note: war_ptr for kind==0 is mock_war; war_ptr for kind==1,2 is mock_war + 0x46020 -> regions at +0x23018, count at +0x26018! */
    memcpy(mock_war + 0x23018u, std_regions, sizeof std_regions);
    uint32_t mock_reg_cnt = 6u;
    memcpy(mock_war + 0x26018u, &mock_reg_cnt, 4u);

    const float xmm_canary[6][4] = {
        { 1.25f,  -2.50f,  3.75f,  -4.50f},
        {11.25f, -12.50f, 13.75f, -14.50f},
        {21.25f, -22.50f, 23.75f, -24.50f},
        {31.25f, -32.50f, 33.75f, -34.50f},
        {41.25f, -42.50f, 43.75f, -44.50f},
        {51.25f, -52.50f, 53.75f, -54.50f},
    };
    D12BoardExecResult bres;

    /* Kind 0 (Region): D12 index 4 on 6-region planet 42 -> slot 97 */
    ExecuteEmittedBoardStub(exec_page + 0x000u, 0u, 12u, 4, (uintptr_t)mock_war, 42u, 7u, xmm_canary, &bres);
    CHECK(bres.hit_skip == 0u && bres.rax_out == 97u && bres.rdx_out == 97u && bres.rdi_out == 97u * 0x5Cu);
    CHECK(bres.rcx_out == 0x1122334455667788ULL && bres.r8_out == 0x2233445566778899ULL &&
          bres.r9_out == 0x33445566778899AAULL && bres.r10_out == 0x445566778899AABBULL);
    CHECK(memcmp(bres.xmm_after, xmm_canary, sizeof xmm_canary) == 0);

    /* Kind 0 (Region): D12 index 6 out-of-range -> D12_BOARD_SKIP -> jumps to skip_va and loads rax = [rsp+0x20]! */
    ExecuteEmittedBoardStub(exec_page + 0x000u, 0u, 12u, 6, (uintptr_t)mock_war, 42u, 7u, xmm_canary, &bres);
    CHECK(bres.hit_skip == 1u && bres.rax_out == 0x778899AABBCCDDE0ULL);
    CHECK(memcmp(bres.xmm_after, xmm_canary, sizeof xmm_canary) == 0);

    /* Kind 1 (Planet campaign — exact site that crashed before fix!): D12 index 2 -> slot 92, D11 index 1 -> slot 101 */
    ExecuteEmittedBoardStub(exec_page + 0x040u, 1u, 12u, 2, (uintptr_t)(mock_war + 0x46020u), 42u, 35u, xmm_canary, &bres);
    CHECK(bres.hit_skip == 0u && bres.rax_out == 92u && bres.r11_out == 92u && bres.rdi_out == 92u * 0x5Cu);
    CHECK(memcmp(bres.xmm_after, xmm_canary, sizeof xmm_canary) == 0);

    ExecuteEmittedBoardStub(exec_page + 0x040u, 1u, 11u, 1, (uintptr_t)(mock_war + 0x46020u), 42u, 31u, xmm_canary, &bres);
    CHECK(bres.hit_skip == 0u && bres.rax_out == 101u && bres.r11_out == 101u && bres.rdi_out == 101u * 0x5Cu);
    CHECK(memcmp(bres.xmm_after, xmm_canary, sizeof xmm_canary) == 0);

    /* Kind 2 (Planet defence): D12 index 0 -> slot 90; D10 passthrough -> default_slot 27 */
    ExecuteEmittedBoardStub(exec_page + 0x080u, 2u, 12u, 0, (uintptr_t)(mock_war + 0x46020u), 42u, 33u, xmm_canary, &bres);
    CHECK(bres.hit_skip == 0u && bres.rax_out == 90u && bres.r11_out == 90u && bres.rdi_out == 90u * 0x5Cu);
    CHECK(memcmp(bres.xmm_after, xmm_canary, sizeof xmm_canary) == 0);

    ExecuteEmittedBoardStub(exec_page + 0x080u, 2u, 10u, 0, (uintptr_t)(mock_war + 0x46020u), 42u, 27u, xmm_canary, &bres);
    CHECK(bres.hit_skip == 0u && bres.rax_out == 27u && bres.r11_out == 27u && bres.rdi_out == 27u * 0x5Cu);
    CHECK(memcmp(bres.xmm_after, xmm_canary, sizeof xmm_canary) == 0);

    VirtualFree(exec_page, 0, MEM_RELEASE);
    VirtualFree(rw_scratch, 0, MEM_RELEASE);
    free(mock_war);

    /* 4. Verify live difficulty gating of default "clone-wars": D11 stays Standard (cooldown=150, cap=12), D12 activates Full Clone Wars! */
    role = HF_SESSION_SOLO;
    game_state = HF_STATE_MISSION;
    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT, 11u);
    ResetMockCountersAndModState();
    uint8_t* mock_ctx = (uint8_t*)calloc(1, 0xAF000u);
    uint8_t* mock_lg  = (uint8_t*)calloc(1, 0x3000u);
    void* p_ctx = mock_ctx;
    void* p_lg  = mock_lg;
    memcpy(g_arena_game + UK_CONTEXT_RVA, &p_ctx, 8u);
    memcpy(mock_ctx + UK_CONTEXT_LG_OFF, &p_lg, 8u);

    char unpacked_mod[1750], host_json[1700], saved_fixture[1800];
    strcpy(saved_fixture, fixture);
    snprintf(unpacked_mod, sizeof unpacked_mod, "%s\\mods\\.unpacked\\hash031\\chaos-invasions", saved_fixture);
    snprintf(host_json, sizeof host_json, "%s\\mods\\clonedivers-host-options.json", saved_fixture);
    CHECK(WriteTextWithMtime(
        host_json,
        "{\"format\":1,\"theaterPreset\":\"clone-wars\",\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"fasterCorpseCleanup\":true}",
        134500000000000000ULL));
    strcpy(fixture, unpacked_mod);

    mock_lg[CD_LG_DIFFICULTY_OFF] = 11u; /* Playing Difficulty 11 ("HELL FORGE") */
    subscriptions = ticks = 0;
    CHECK(hellforge_mod_init(api, (HfMod*)&ownership_test_api) == 0);
    Tick(self, 1.0f / 60.0f, NULL);
    CHECK(config.cooldown == 150 && config.total_cap == 12 && g_ultrakill.virtual_units_total == 0u);

    mock_lg[CD_LG_DIFFICULTY_OFF] = 12u; /* Playing Difficulty 12 ("CLONE WARS")! */
    for (int f = 0; f < 30; ++f) Tick(self, 1.0f / 60.0f, NULL);
    CHECK(config.cooldown == 10 && config.grace == 7 && config.total_cap == 560 && g_ultrakill.virtual_units_total >= 1900u);

    /* 5. Verify full startup sequence: HF_EVENT_GAME_LOADED -> StratagemsInstalled overwrites registered-items.json ->
     *    Ship Tick / HF_EVENT_ENTITIES_READY automatically restores mixId=2686115976 while keeping stratagems + D11! */
    {
        snprintf(g_mock_logs_dir, sizeof g_mock_logs_dir, "%s", logs_dir);
        api->logs_folder = MockLogsFolder;
        DeleteFileA(reg_file);
        game_state = HF_STATE_SHIP;
        subscriptions = ticks = 0;
        g_mock_on_game_loaded = NULL;
        g_mock_on_entities_ready = NULL;
        CHECK(hellforge_mod_init(api, (HfMod*)&ownership_test_api) == 0);
        CHECK(g_mock_on_game_loaded != NULL && g_mock_on_entities_ready != NULL);
        g_mock_on_game_loaded(self, HF_EVENT_GAME_LOADED, NULL);

        /* Simulate HellForge's StratagemsInstalled (WriteRegisteredItems) overwriting registered-items.json 7s later */
        Sleep(20);
        FILE* ow = fopen(reg_file, "wb");
        CHECK(ow != NULL);
        fputs("{\"format\":1,\"items\":["
              "{\"kind\":\"stratagem\",\"mixId\":4179658842,\"mod\":\"local.heavy-seaf-presence\",\"name\":\"seaf_reinforcement\"},"
              "{\"kind\":\"difficulty\",\"mixId\":3369641098,\"copyOf\":2695783738,\"level\":11,\"mod\":\"skyeshade.hell-forge\",\"name\":\"hell_forge\"}"
              "]}\n", ow);
        fclose(ow);

        /* 0.30s on Ship -> g_d12_sync_poll detects changed size/mtime and re-splices mixId=2686115976 automatically! */
        Tick(self, 0.30f, NULL);
        FILE* vf = fopen(reg_file, "rb");
        CHECK(vf != NULL);
        char vbuf[2048] = {0};
        size_t vlen = fread(vbuf, 1, sizeof(vbuf) - 1u, vf);
        fclose(vf);
        vbuf[vlen] = '\0';
        CHECK(strstr(vbuf, "\"mixId\":4179658842") != NULL);
        CHECK(strstr(vbuf, "\"mixId\":3369641098") != NULL);
        CHECK(strstr(vbuf, "\"mixId\":2686115976,\"copyOf\":2695783738,\"level\":12") != NULL);

        /* Simulate a second rewrite of identical byte length or later mtime right before HF_EVENT_ENTITIES_READY */
        ow = fopen(reg_file, "wb");
        CHECK(ow != NULL);
        fputs("{\"format\":1,\"items\":[{\"kind\":\"difficulty\",\"mixId\":3369641098,\"copyOf\":2695783738,\"level\":11,\"mod\":\"skyeshade.hell-forge\",\"name\":\"hell_forge\"}]}\n", ow);
        fclose(ow);
        g_mock_on_entities_ready(self, HF_EVENT_ENTITIES_READY, NULL);
        vf = fopen(reg_file, "rb");
        CHECK(vf != NULL);
        memset(vbuf, 0, sizeof vbuf);
        vlen = fread(vbuf, 1, sizeof(vbuf) - 1u, vf);
        fclose(vf);
        vbuf[vlen] = '\0';
        CHECK(strstr(vbuf, "\"mixId\":3369641098") != NULL);
        CHECK(strstr(vbuf, "\"mixId\":2686115976,\"copyOf\":2695783738,\"level\":12") != NULL);

        /* Simulate an atomic MoveFileExW replacement with IDENTICAL byte length & IDENTICAL forced mtime:
         * NTFS file index check MUST still detect the replacement on a normal non-forced poll (`force_read=0`)! */
        {
            char same_len_tmp[1780];
            snprintf(same_len_tmp, sizeof same_len_tmp, "%s\\registered-items.json.samelen", logs_dir);
            BY_HANDLE_FILE_INFORMATION before_info;
            wchar_t wreg[MAX_PATH], wsame[MAX_PATH];
            MultiByteToWideChar(CP_UTF8, 0, reg_file, -1, wreg, MAX_PATH);
            MultiByteToWideChar(CP_UTF8, 0, same_len_tmp, -1, wsame, MAX_PATH);
            CHECK(D12QueryPathHandleInfo(wreg, &before_info) == 1);

            char* pad_json = (char*)malloc((size_t)before_info.nFileSizeLow + 1u);
            CHECK(pad_json != NULL);
            const char* head_no_d12 = "{\"format\":1,\"items\":[{\"kind\":\"difficulty\",\"mixId\":3369641098,\"copyOf\":2695783738,\"level\":11,\"mod\":\"skyeshade.hell-forge\",\"name\":\"hell_forge\"}]}";
            size_t hlen = strlen(head_no_d12);
            CHECK(before_info.nFileSizeLow > hlen + 2u);
            memcpy(pad_json, head_no_d12, hlen);
            memset(pad_json + hlen, ' ', (size_t)before_info.nFileSizeLow - hlen - 1u);
            pad_json[before_info.nFileSizeLow - 1u] = '\n';

            FILE* sf = fopen(same_len_tmp, "wb");
            CHECK(sf != NULL);
            CHECK(fwrite(pad_json, 1, before_info.nFileSizeLow, sf) == before_info.nFileSizeLow);
            fclose(sf);
            free(pad_json);

            HANDLE hSet = CreateFileW(wsame, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
            CHECK(hSet != INVALID_HANDLE_VALUE);
            CHECK(SetFileTime(hSet, NULL, NULL, &before_info.ftLastWriteTime) != 0);
            CloseHandle(hSet);

            CHECK(MoveFileExW(wsame, wreg, MOVEFILE_REPLACE_EXISTING) != 0);
            CHECK(D12SyncUnlockItemInFolder(&g_d12_slot, logs_dir, 0) == 2);
            vf = fopen(reg_file, "rb");
            CHECK(vf != NULL);
            memset(vbuf, 0, sizeof vbuf);
            vlen = fread(vbuf, 1, sizeof(vbuf) - 1u, vf);
            fclose(vf);
            vbuf[vlen] = '\0';
            CHECK(strstr(vbuf, "\"mixId\":2686115976") != NULL);

            /* Review #3 P1a: Exclusive open failure (ERROR_SHARING_VIOLATION) on an existing registry MUST
             * fail closed (return 0) and NEVER fall through as an absent registry or overwrite existing items! */
            ow = fopen(reg_file, "wb");
            CHECK(ow != NULL);
            fputs("{\"format\":1,\"items\":[{\"mixId\":55443322,\"copyOf\":111,\"mod\":\"keep.me\",\"unit\":\"u\"}]}\n", ow);
            fclose(ow);
            HANDLE hExcl = CreateFileW(wreg, GENERIC_READ | GENERIC_WRITE, 0 /* exclusive! */,
                                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
            CHECK(hExcl != INVALID_HANDLE_VALUE);
            CHECK(D12RegisterUnlockItemInFolder(logs_dir) == 0);
            CloseHandle(hExcl);
            vf = fopen(reg_file, "rb");
            CHECK(vf != NULL);
            memset(vbuf, 0, sizeof vbuf);
            vlen = fread(vbuf, 1, sizeof(vbuf) - 1u, vf);
            fclose(vf);
            vbuf[vlen] = '\0';
            CHECK(strstr(vbuf, "\"mixId\":55443322") != NULL);
            CHECK(strstr(vbuf, "\"mixId\":2686115976") == NULL);

            /* Review #3 P1b: Concurrent HellForge WriteRegisteredItems() (CREATE_ALWAYS + FILE_SHARE_READ)
             * firing ONE instruction before MoveFileExW (stage == 1) MUST NOT lose mixId=99887766! */
            ow = fopen(reg_file, "wb");
            CHECK(ow != NULL);
            fputs("{\"format\":1,\"items\":[{\"kind\":\"difficulty\",\"mixId\":3369641098,\"copyOf\":2695783738,\"level\":11,\"mod\":\"skyeshade.hell-forge\",\"name\":\"hell_forge\"}]}\n", ow);
            fclose(ow);
            g_test_reg_race_mode = 1;
            g_test_reg_race_fired = 0;
            g_d12_test_registry_hook = MockConcurrentRegistryWriterHook;
            CHECK(D12RegisterUnlockItemInFolder(logs_dir) == 2);
            g_d12_test_registry_hook = NULL;
            CHECK(g_test_reg_race_fired == 1);
            vf = fopen(reg_file, "rb");
            CHECK(vf != NULL);
            memset(vbuf, 0, sizeof vbuf);
            vlen = fread(vbuf, 1, sizeof(vbuf) - 1u, vf);
            fclose(vf);
            vbuf[vlen] = '\0';
            CHECK(strstr(vbuf, "\"mixId\":99887766") != NULL);
            CHECK(strstr(vbuf, "\"mixId\":3369641098") != NULL);
            CHECK(strstr(vbuf, "\"mixId\":2686115976") != NULL);

            /* A full rewrite already containing D12 still owns newer siblings. */
            ow=fopen(reg_file,"wb");CHECK(ow!=NULL);
            fputs("{\"format\":1,\"items\":[]}",ow);fclose(ow);
            g_test_reg_race_mode=5;g_test_reg_race_fired=0;
            g_d12_test_registry_hook=MockConcurrentRegistryWriterHook;
            CHECK(D12RegisterUnlockItemInFolder(logs_dir)==2);
            g_d12_test_registry_hook=NULL;
            CHECK(g_test_reg_race_fired==1);
            vf=fopen(reg_file,"rb");CHECK(vf!=NULL);
            vlen=fread(vbuf,1,sizeof vbuf-1,vf);fclose(vf);vbuf[vlen]='\0';
            CHECK(strstr(vbuf,"\"mixId\":99887766") && strstr(vbuf,"\"mixId\":3369641098"));
            const char* own=strstr(vbuf,"\"mixId\":2686115976");
            CHECK(own && !strstr(own+1,"\"mixId\":2686115976"));

            /* A second in-place snapshot after rename supersedes the old inode. */
            for (int mode=6;mode<=7;++mode) {
                ow=fopen(reg_file,"wb");CHECK(ow!=NULL);
                fputs("{\"format\":1,\"items\":[{\"mixId\":99887766},{\"mixId\":77889901},"
                          "{\"kind\":\"difficulty\",\"mixId\":3369641098,\"level\":11}]}",ow);fclose(ow);
                g_test_reg_race_mode=mode;g_test_reg_race_fired=0;
                g_d12_test_registry_hook=MockConcurrentRegistryWriterHook;
                CHECK(D12RegisterUnlockItemInFolder(logs_dir)==2);
                g_d12_test_registry_hook=NULL;
                CHECK(g_test_reg_race_fired==2);
                vf=fopen(reg_file,"rb");CHECK(vf!=NULL);
                vlen=fread(vbuf,1,sizeof vbuf-1,vf);fclose(vf);vbuf[vlen]='\0';
                CHECK(strstr(vbuf,"\"mixId\":77889900") && strstr(vbuf,"\"mixId\":99887766"));
                CHECK(strstr(vbuf,"\"mixId\":3369641098") && !strstr(vbuf,"77889901"));
                own=strstr(vbuf,"\"mixId\":2686115976");
                CHECK(own && !strstr(own+1,"\"mixId\":2686115976"));
                CHECK(D12RegisterUnlockItemInFolder(logs_dir)==1);
            }

            for (int mode=8;mode<=10;++mode) {
                ow=fopen(reg_file,"wb");CHECK(ow!=NULL);
                fputs("{\"format\":1,\"items\":[{\"mixId\":77889901}]}",ow);fclose(ow);
                g_test_reg_race_mode=mode;g_test_reg_race_fired=0;
                g_d12_test_registry_hook=MockConcurrentRegistryWriterHook;
                CHECK(D12RegisterUnlockItemInFolder(logs_dir)==2);
                g_d12_test_registry_hook=NULL;
                CHECK(g_test_reg_race_fired==(mode==10 ? 2 : 3));
                vf=fopen(reg_file,"rb");CHECK(vf!=NULL);
                vlen=fread(vbuf,1,sizeof vbuf-1,vf);fclose(vf);vbuf[vlen]='\0';
                own=strstr(vbuf,"\"mixId\":2686115976");
                CHECK(own && !strstr(own+1,"\"mixId\":2686115976"));
                const int old=strstr(vbuf,"99887766") && strstr(vbuf,"3369641098");
                fprintf(stderr,"REG_CARRY mode=%d captured=%d newer=%d prior=%d\n",mode,
                        old,!!strstr(vbuf,"55443322"),!!strstr(vbuf,"77889901"));
                CHECK(old==(mode==8));
                CHECK(!strstr(vbuf,"77889901"));
                CHECK(!!strstr(vbuf,"55443322")==(mode==9));
                CHECK(D12RegisterUnlockItemInFolder(logs_dir)==1);
            }

            /* Review #3 P1c & Review #5 P1: Concurrent atomic-replacement registry writers at BOTH stage 0 (mode 2)
             * AND stage 1 (modes 3 & 4) serialize via non-recursive LockFileEx on registered-items.json.lock with zero lost items! */
            ow = fopen(reg_file, "wb");
            CHECK(ow != NULL);
            fputs("{\"format\":1,\"items\":[{\"kind\":\"difficulty\",\"mixId\":3369641098,\"copyOf\":2695783738,\"level\":11,\"mod\":\"skyeshade.hell-forge\",\"name\":\"hell_forge\"}]}\n", ow);
            fclose(ow);
            g_test_reg_race_mode = 2;
            g_test_reg_race_fired = 0;
            g_test_reg_worker_thread = NULL;
            g_d12_test_registry_hook = MockConcurrentRegistryWriterHook;
            CHECK(D12RegisterUnlockItemInFolder(logs_dir) == 2);
            g_d12_test_registry_hook = NULL;
            CHECK(g_test_reg_race_fired == 1 && g_test_reg_worker_thread != NULL);
            CHECK(WaitForSingleObject(g_test_reg_worker_thread, 5000u) == WAIT_OBJECT_0);
            CloseHandle(g_test_reg_worker_thread);
            g_test_reg_worker_thread = NULL;
            CHECK(g_test_reg_worker_rc == 2);
            vf = fopen(reg_file, "rb");
            CHECK(vf != NULL);
            memset(vbuf, 0, sizeof vbuf);
            vlen = fread(vbuf, 1, sizeof(vbuf) - 1u, vf);
            fclose(vf);
            vbuf[vlen] = '\0';
            CHECK(strstr(vbuf, "\"mixId\":77665544") != NULL);
            CHECK(strstr(vbuf, "\"mixId\":3369641098") != NULL);
            CHECK(strstr(vbuf, "\"mixId\":2686115976") != NULL);

            /* Stage 1 (mode 3): concurrent splice-and-POSIX-replace writer arriving right before D12ReplaceFilePosixAtomic */
            ow = fopen(reg_file, "wb");
            CHECK(ow != NULL);
            fputs("{\"format\":1,\"items\":[{\"kind\":\"difficulty\",\"mixId\":3369641098,\"copyOf\":2695783738,\"level\":11,\"mod\":\"skyeshade.hell-forge\",\"name\":\"hell_forge\"}]}\n", ow);
            fclose(ow);
            g_test_reg_race_mode = 3;
            g_test_reg_race_fired = 0;
            g_d12_test_registry_hook = MockConcurrentRegistryWriterHook;
            CHECK(D12RegisterUnlockItemInFolder(logs_dir) == 2);
            g_d12_test_registry_hook = NULL;
            CHECK(g_test_reg_race_fired == 1 && g_test_reg_worker_thread != NULL);
            CHECK(WaitForSingleObject(g_test_reg_worker_thread, 5000u) == WAIT_OBJECT_0);
            CloseHandle(g_test_reg_worker_thread);
            g_test_reg_worker_thread = NULL;
            CHECK(g_test_reg_worker_rc == 2);
            vf = fopen(reg_file, "rb");
            CHECK(vf != NULL);
            memset(vbuf, 0, sizeof vbuf);
            vlen = fread(vbuf, 1, sizeof(vbuf) - 1u, vf);
            fclose(vf);
            vbuf[vlen] = '\0';
            CHECK(strstr(vbuf, "\"mixId\":88776655") != NULL);
            CHECK(strstr(vbuf, "\"mixId\":3369641098") != NULL);
            CHECK(strstr(vbuf, "\"mixId\":2686115976") != NULL);

            /* Stage 1 (mode 4): concurrent full-snapshot atomic replacement arriving right before D12ReplaceFilePosixAtomic
             * is NEVER overwritten by D12's stale snapshot, and D12SyncUnlockItemInFolder re-splices 2686115976 cleanly! */
            ow = fopen(reg_file, "wb");
            CHECK(ow != NULL);
            fputs("{\"format\":1,\"items\":[{\"kind\":\"difficulty\",\"mixId\":3369641098,\"copyOf\":2695783738,\"level\":11,\"mod\":\"skyeshade.hell-forge\",\"name\":\"hell_forge\"}]}\n", ow);
            fclose(ow);
            g_test_reg_race_mode = 4;
            g_test_reg_race_fired = 0;
            g_d12_test_registry_hook = MockConcurrentRegistryWriterHook;
            CHECK(D12SyncUnlockItemInFolder(&g_d12_slot, logs_dir, 1) == 2);
            g_d12_test_registry_hook = NULL;
            CHECK(g_test_reg_race_fired == 1 && g_test_reg_worker_thread != NULL);
            CHECK(WaitForSingleObject(g_test_reg_worker_thread, 5000u) == WAIT_OBJECT_0);
            CloseHandle(g_test_reg_worker_thread);
            g_test_reg_worker_thread = NULL;
            CHECK(g_test_reg_worker_rc == 1);
            CHECK(D12SyncUnlockItemInFolder(&g_d12_slot, logs_dir, 0) == 2);
            vf = fopen(reg_file, "rb");
            CHECK(vf != NULL);
            memset(vbuf, 0, sizeof vbuf);
            vlen = fread(vbuf, 1, sizeof(vbuf) - 1u, vf);
            fclose(vf);
            vbuf[vlen] = '\0';
            CHECK(strstr(vbuf, "\"mixId\":44332211") != NULL);
            CHECK(strstr(vbuf, "\"mixId\":3369641098") != NULL);
            CHECK(strstr(vbuf, "\"mixId\":2686115976") != NULL);

            /* Review #4 P1: Forced unsupported POSIX rename (`FileRenameInfoEx` unavailable) MUST fail closed
             * without closing `hIn` prior to replacement and without overwriting existing registry items! */
            ow = fopen(reg_file, "wb");
            CHECK(ow != NULL);
            fputs("{\"format\":1,\"items\":[{\"mixId\":66554433,\"copyOf\":222,\"mod\":\"posix.req\",\"unit\":\"p\"}]}\n", ow);
            fclose(ow);
            g_d12_test_force_posix_unsupported = 1;
            CHECK(D12RegisterUnlockItemInFolder(logs_dir) == 0);
            g_d12_test_force_posix_unsupported = 0;
            vf = fopen(reg_file, "rb");
            CHECK(vf != NULL);
            memset(vbuf, 0, sizeof vbuf);
            vlen = fread(vbuf, 1, sizeof(vbuf) - 1u, vf);
            fclose(vf);
            vbuf[vlen] = '\0';
            CHECK(strstr(vbuf, "\"mixId\":66554433") != NULL);
            CHECK(strstr(vbuf, "\"mixId\":2686115976") == NULL);
        }

        /* HellForge 0.5.0-beta schema: "capacity":{"items":40960,...} precedes "items":[...],
         * and "attachments":[],"patterns":[] follow "items". Splicing MUST insert inside "items":[...]
         * and NEVER corrupt "patterns":[] into "patterns":[,{...}]. */
        {
            static const char kHf05NonEmpty[] =
                "{\"format\":1,\"capacity\":{\"items\":40960,\"packages\":1024},\"customizeCards\":127,"
                "\"items\":[{\"kind\":\"difficulty\",\"mixId\":3369641098,\"copyOf\":2695783738,\"level\":11,"
                "\"mod\":\"skyeshade.hell-forge\",\"name\":\"skyeshade/hell_forge/hell_forge\"}],"
                "\"attachments\":[],\"patterns\":[]}";
            DWORD spliced_len = 0u;
            char* spliced = D12BuildSplicedRegistryJson(kHf05NonEmpty, (DWORD)strlen(kHf05NonEmpty), &spliced_len);
            CHECK(spliced != NULL);
            CHECK(strstr(spliced, "\"capacity\":{\"items\":40960,\"packages\":1024}") != NULL);
            CHECK(strstr(spliced, "\"mixId\":3369641098") != NULL);
            CHECK(strstr(spliced, ",{\"kind\":\"difficulty\",\"mixId\":2686115976") != NULL);
            CHECK(strstr(spliced, "],\"attachments\":[],\"patterns\":[]}") != NULL);
            CHECK(strstr(spliced, "\"patterns\":[,") == NULL);
            free(spliced);

            static const char kHf05Empty[] =
                "{\"format\":1,\"capacity\":{\"items\":40960,\"packages\":1024},\"customizeCards\":127,"
                "\"items\":[],\"attachments\":[],\"patterns\":[]}";
            spliced_len = 0u;
            spliced = D12BuildSplicedRegistryJson(kHf05Empty, (DWORD)strlen(kHf05Empty), &spliced_len);
            CHECK(spliced != NULL);
            CHECK(strstr(spliced, "\"items\":[{\"kind\":\"difficulty\",\"mixId\":2686115976") != NULL);
            CHECK(strstr(spliced, "],\"attachments\":[],\"patterns\":[]}") != NULL);
            CHECK(strstr(spliced, "\"items\":[,") == NULL);
            free(spliced);
        }

        /* v0.5.48: Synchronous LoadEntities unwind (EntityLoaderDetour -> RegisterWeapons -> WriteRegisteredItems
         * CREATE_ALWAYS clobber) MUST restore mixId=2686115976 immediately via ChaosPostLoadEntitiesSync() with
         * zero Tick elapsed, AND pre-ship (< HF_STATE_SHIP) Tick MUST resync every frame regardless of poll timer! */
        {
            static const char kInitialReg[] =
                "{\"format\":1,\"capacity\":{\"items\":40960,\"packages\":1024},\"customizeCards\":127,"
                "\"items\":[{\"kind\":\"difficulty\",\"mixId\":3369641098,\"copyOf\":2695783738,\"level\":11,"
                "\"mod\":\"skyeshade.hell-forge\",\"name\":\"skyeshade/hell_forge/hell_forge\"}],"
                "\"attachments\":[],\"patterns\":[]}";
            static const char kEntityLoaderClobber[] =
                "{\"format\":1,\"capacity\":{\"items\":40960,\"packages\":1024},\"customizeCards\":127,"
                "\"items\":["
                "{\"kind\":\"weapon\",\"mixId\":123456789,\"copyOf\":111111,\"mod\":\"clonedivers.pack\",\"name\":\"dc15a\"},"
                "{\"kind\":\"difficulty\",\"mixId\":3369641098,\"copyOf\":2695783738,\"level\":11,"
                "\"mod\":\"skyeshade.hell-forge\",\"name\":\"skyeshade/hell_forge/hell_forge\"}"
                "],\"attachments\":[],\"patterns\":[]}";

            wchar_t wreg_clobber[MAX_PATH];
            CHECK(MultiByteToWideChar(CP_UTF8, 0, reg_file, -1, wreg_clobber, MAX_PATH) > 0);

            FILE* init_f = fopen(reg_file, "wb");
            CHECK(init_f != NULL);
            fputs(kInitialReg, init_f);
            fclose(init_f);
            ChaosEnsureD12SlotAndItemEx(1);
            CHECK(g_d12_slot.item_registered == 1);

            /* Simulate WriteRegisteredItems() in-place CREATE_ALWAYS + FILE_SHARE_READ during EntityLoaderDetour */
            HANDLE hClobber = CreateFileW(wreg_clobber, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                                          CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            CHECK(hClobber != INVALID_HANDLE_VALUE);
            DWORD clobber_written = 0u;
            DWORD clobber_len = (DWORD)strlen(kEntityLoaderClobber);
            CHECK(WriteFile(hClobber, kEntityLoaderClobber, clobber_len, &clobber_written, NULL) &&
                  clobber_written == clobber_len);
            CloseHandle(hClobber);

            /* Zero Ticks elapsed, poll timer still positive -> ChaosPostLoadEntitiesSync() restores immediately */
            g_d12_sync_poll = 0.25f;
            ChaosPostLoadEntitiesSync();
            CHECK(g_d12_slot.item_registered == 1);

            FILE* rf = fopen(reg_file, "rb");
            CHECK(rf != NULL);
            char rbuf[4096] = {0};
            size_t rlen = fread(rbuf, 1, sizeof(rbuf) - 1u, rf);
            fclose(rf);
            rbuf[rlen] = '\0';
            CHECK(strstr(rbuf, "\"mixId\":123456789") != NULL);
            CHECK(strstr(rbuf, "\"mixId\":3369641098") != NULL);
            CHECK(strstr(rbuf, "\"mixId\":2686115976,\"copyOf\":2695783738,\"level\":12") != NULL);
            CHECK(strstr(rbuf, "],\"attachments\":[],\"patterns\":[]}") != NULL);

            /* Pre-ship (< HF_STATE_SHIP) fallback: clobber again with identical byte count or mtime and verify a
             * single 8.3ms pre-ship Tick immediately restores mixId=2686115976 even when g_d12_sync_poll == 0.25f! */
            hClobber = CreateFileW(wreg_clobber, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                                   CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            CHECK(hClobber != INVALID_HANDLE_VALUE);
            clobber_written = 0u;
            CHECK(WriteFile(hClobber, kEntityLoaderClobber, clobber_len, &clobber_written, NULL) &&
                  clobber_written == clobber_len);
            CloseHandle(hClobber);

            game_state = 0u; /* < HF_STATE_SHIP */
            g_d12_sync_poll = 0.25f;
            Tick(self, 1.0f / 120.0f, NULL);
            rf = fopen(reg_file, "rb");
            CHECK(rf != NULL);
            memset(rbuf, 0, sizeof rbuf);
            rlen = fread(rbuf, 1, sizeof(rbuf) - 1u, rf);
            fclose(rf);
            rbuf[rlen] = '\0';
            CHECK(strstr(rbuf, "\"mixId\":123456789") != NULL);
            CHECK(strstr(rbuf, "\"mixId\":3369641098") != NULL);
            CHECK(strstr(rbuf, "\"mixId\":2686115976,\"copyOf\":2695783738,\"level\":12") != NULL);
            game_state = HF_STATE_SHIP;
        }

        api->logs_folder = NULL;
        g_mock_logs_dir[0] = '\0';
        game_state = HF_STATE_MISSION;
    }

    /* 6. Review #4 P2: Consecutive missions WITHOUT `clonedivers-host-options.json` (`!g_host_opts.loaded_from_file`):
     *    D12 -> Ship -> D5 MUST restore `options.ini` (including custom settings & `enabled=0`), AND preserve explicit
     *    in-session `ChaosInvasions.values` edits across D5 -> Ship -> D12 (multi-second poll) -> Ship -> D5! */
    {
        DeleteFileA(host_json);
        char ini_path[1820];
        snprintf(ini_path, sizeof ini_path, "%s\\options.ini", unpacked_mod);

        /* 6a. Custom `options.ini` (enabled=1, cooldown=180, cap=14, squad=5, budget=40), no host-options JSON */
        FILE* inf = fopen(ini_path, "wb");
        CHECK(inf != NULL);
        fputs("enabled=1\ncooldown_seconds=180\nlanding_grace_seconds=50\ntotal_cap=14\nfaction_cap=8\nsquad_size=5\nmission_budget=40\n", inf);
        fclose(inf);

        strcpy(fixture, unpacked_mod);
        role = HF_SESSION_SOLO;
        game_state = HF_STATE_MISSION;
        mock_lg[CD_LG_DIFFICULTY_OFF] = 5u;
        ResetMockCountersAndModState();
        subscriptions = ticks = 0;
        CHECK(hellforge_mod_init(api, (HfMod*)&ownership_test_api) == 0);
        CHECK(g_host_opts.loaded_from_file == 0);
        Tick(self, 1.0f / 60.0f, NULL);
        CHECK(config.enabled == 1 && config.cooldown == 180 && config.total_cap == 14 &&
              config.squad_size == 5 && config.mission_budget == 40);

        /* Deploy to D12 -> activates Clone Wars D12 config */
        game_state = HF_STATE_SHIP;
        Tick(self, 1.0f / 60.0f, NULL);
        game_state = HF_STATE_MISSION;
        mock_lg[CD_LG_DIFFICULTY_OFF] = 12u;
        for (int f = 0; f < 10; ++f) Tick(self, 1.0f / 60.0f, NULL);
        CHECK(config.enabled == 1 && config.cooldown == 10 && config.grace == 7 && config.total_cap == 560 &&
              config.squad_size == 24 && config.mission_budget == 25000);

        /* Return D12 -> Ship -> D5: MUST restore custom `options.ini` settings (NOT retain D12 settings)! */
        game_state = HF_STATE_SHIP;
        Tick(self, 1.0f / 60.0f, NULL);
        CHECK(config.enabled == 1 && config.cooldown == 180 && config.total_cap == 14 &&
              config.squad_size == 5 && config.mission_budget == 40);
        game_state = HF_STATE_MISSION;
        mock_lg[CD_LG_DIFFICULTY_OFF] = 5u;
        for (int f = 0; f < 10; ++f) Tick(self, 1.0f / 60.0f, NULL);
        CHECK(config.enabled == 1 && config.cooldown == 180 && config.total_cap == 14 &&
              config.squad_size == 5 && config.mission_budget == 40);

        /* Explicit session edit via `ChaosInvasions.values` on D5 -> D12 (multi-second poll!) -> Ship -> D5 */
        char session_edit[512];
        snprintf(session_edit, sizeof session_edit,
                 "session=%lu\nenabled=1\ncooldown_seconds=95\nlanding_grace_seconds=35\ntotal_cap=16\n"
                 "faction_cap=10\nsquad_size=5\nmission_budget=48\ndroid_weight=110\nsquid_weight=70\nbug_weight=90\n"
                 "air_runs_enabled=1\natte_walker_support=1\n",
                 token);
        CHECK(WriteTextWithMtime(bridge, session_edit, 134600000000000000ULL));
        Seconds(2);
        CHECK(config.cooldown == 95 && config.total_cap == 16 && config.squad_size == 5 && config.mission_budget == 48);

        /* Transition D5 -> Ship -> D12 and tick 3 full seconds (past options_poll!) so bridge poll runs on D12 */
        game_state = HF_STATE_SHIP;
        Tick(self, 1.0f / 60.0f, NULL);
        game_state = HF_STATE_MISSION;
        mock_lg[CD_LG_DIFFICULTY_OFF] = 12u;
        Seconds(3);
        CHECK(config.cooldown == 10 && config.total_cap == 560 && config.mission_budget == 25000);

        /* Transition D12 -> Ship -> D5: MUST restore explicit session settings (95 / 16 / 5 / 48)! */
        game_state = HF_STATE_SHIP;
        Tick(self, 1.0f / 60.0f, NULL);
        CHECK(config.cooldown == 95 && config.total_cap == 16 && config.squad_size == 5 && config.mission_budget == 48);
        game_state = HF_STATE_MISSION;
        mock_lg[CD_LG_DIFFICULTY_OFF] = 5u;
        Seconds(2);
        CHECK(config.cooldown == 95 && config.total_cap == 16 && config.squad_size == 5 && config.mission_budget == 48);

        /* 6b. `options.ini` with `enabled=0` and no host-options JSON: D12 -> Ship -> D5 restores `enabled=0`! */
        inf = fopen(ini_path, "wb");
        CHECK(inf != NULL);
        fputs("enabled=0\ncooldown_seconds=200\n", inf);
        fclose(inf);
        ResetMockCountersAndModState();
        subscriptions = ticks = 0;
        mock_lg[CD_LG_DIFFICULTY_OFF] = 12u;
        CHECK(hellforge_mod_init(api, (HfMod*)&ownership_test_api) == 0);
        CHECK(config.enabled == 0 && config.cooldown == 200);
        for (int f = 0; f < 5; ++f) Tick(self, 1.0f / 60.0f, NULL);
        CHECK(config.enabled == 1 && config.cooldown == 10);
        game_state = HF_STATE_SHIP;
        Tick(self, 1.0f / 60.0f, NULL);
        game_state = HF_STATE_MISSION;
        mock_lg[CD_LG_DIFFICULTY_OFF] = 5u;
        Tick(self, 1.0f / 60.0f, NULL);
        CHECK(config.enabled == 0 && config.cooldown == 200);

        DeleteFileA(ini_path);
    }

    DeleteFileA(host_json);
    DeleteFileA(reg_file);
    {
        char lock_file[1780];
        snprintf(lock_file, sizeof lock_file, "%s\\registered-items.json.lock", logs_dir);
        DeleteFileA(lock_file);
    }
    RemoveDirectoryA(logs_dir);
    strcpy(fixture, saved_fixture);
    g_host_options_path[0] = 0;
    g_host_options_mtime = 0ULL;
    g_host_opts = cd_host_options_defaults();
    config = ChaosDefaults();
    g_ini_config = config;
    g_has_session_config = 0;
    g_d12_config_active = 0;
    Publish();
    g_mock_d11_ptr_override = prev_d11_override;
    memset(g_arena_game + UK_CONTEXT_RVA, 0, 8u);
    free(mock_ctx);
    free(mock_lg);
    if (d12s.rw_mem) VirtualFree(d12s.rw_mem, 0, MEM_RELEASE);
    if (d12s.rx_mem) VirtualFree(d12s.rx_mem, 0, MEM_RELEASE);
    VirtualFree(hf_board, 0, MEM_RELEASE);
    VirtualFree(hf_code, 0, MEM_RELEASE);
    VirtualFree(hf_table, 0, MEM_RELEASE);
}

/* Existing package and payload mocks, including synchronous ownership changes. */
enum { ATTE_SWAP=1, ATTE_CLEAR, ATTE_EXIT, ATTE_EPOCH, ATTE_STOP, ATTE_REFUSED, ATTE_WAIT_AFTER_FIRST, ATTE_REENTER };
static int walker_event, walker_retired, walker_late_query;
static unsigned WalkerMockState(HfMod* m)
{
    if(walker_retired) ++walker_late_query;
    return GameState(m);
}
static void WalkerMockSession(HfMod* m,HfSession* s)
{
    if(walker_retired) ++walker_late_query;
    Session(m,s);
}
static float walker_players[1][3]={{100.0f,200.0f,10.0f}};
static void WalkerStep(const float (*players)[3],float dt)
{
    ServiceAutonomousAtteWalker((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,12,players,1,dt);
}
static void WalkerInterrupt(void)
{
    switch(walker_event){
    case ATTE_SWAP: ++g_atte.entity;break;
    case ATTE_CLEAR: g_atte.active=0;g_atte.entity=0;break;
    case ATTE_EXIT: game_state=HF_STATE_SHIP;break;
    case ATTE_EPOCH: ++g_mission_epoch;walker_retired=1;break;
    case ATTE_STOP: g_phase=PHASE_ENDED;walker_retired=1;break;
    case ATTE_REFUSED: OwnershipColdPackages();g_mock_proj_result=0;break;
    case ATTE_WAIT_AFTER_FIRST: OwnershipColdPackages();g_mock_proj_result=HF_ACT_WAITING;break;
    case ATTE_REENTER: WalkerStep(walker_players,.1f);break;
    }
}
static int WalkerReplaceDuringLoad(HfMod* m,uint64_t pkg)
{
    ++g_atte.entity;
    return OwnershipLoadPackage(m,pkg);
}
static void TestWalkerDispatch(HfApi* api)
{
    static ChaosTracker previous_tracker;
    previous_tracker=g_tracker;ChaosTrackerReset(&g_tracker);
    ChaosAtteWalkerState original=g_atte,saved=g_atte;
    uint32_t old_epoch=g_mission_epoch,old_salvos=g_ultrakill.atte_salvos_total;
    unsigned old_state=game_state;
    int old_anchor=g_has_last_wave_anchor;
    LONG old_phase=g_phase;
    unsigned old_recent=g_recent_proj_count;
    RecordedProj previous_recent[32];memcpy(previous_recent,g_recent_projs,sizeof previous_recent);
    api->session=WalkerMockSession;api->game_state=WalkerMockState;
    float anchor[3];memcpy(anchor,g_last_wave_anchor,12);
    memcpy(g_last_wave_anchor,saved.pos,12);
    g_last_wave_anchor[0]+=saved.pos[0]>=100.0f?80.0f:-80.0f;
    g_has_last_wave_anchor=1;
    saved.fire_cd_s=0;saved.redeploy_cd_s=60;
    for(int event=ATTE_SWAP;event<=ATTE_REENTER;++event){
        g_atte=saved;OwnershipColdPackages();g_mock_proj_result=HF_ACT_DONE;
        unsigned calls=g_mock_proj_calls, salvos=g_ultrakill.atte_salvos_total;
        g_recent_proj_count=0;walker_late_query=walker_retired=0;
        walker_event=event;nested_delay=0;g_nested_payload=WalkerInterrupt;
        WalkerStep(walker_players,.1f);
        CHECK(!g_nested_payload);
        printf("ATTE event=%d initial=%u late=%d\n",event,g_mock_proj_calls-calls,walker_late_query);
        CHECK(g_mock_proj_calls==calls+(event==ATTE_REENTER?6u:1u));
        CHECK(!walker_late_query);
        if(event==ATTE_REFUSED){
            g_mock_proj_result=HF_ACT_DONE;
            WalkerStep(walker_players,.11f);CHECK(g_mock_proj_calls==calls+1);
        }
        if(event==ATTE_WAIT_AFTER_FIRST){
            CHECK(g_ultrakill.atte_salvos_total==salvos+1);
            g_mock_proj_result=HF_ACT_DONE;
            WalkerStep(walker_players,.05f);CHECK(g_mock_proj_calls==calls+1);
            WalkerStep(walker_players,.06f);
            printf("ATTE mixed total=%u salvos=%u\n",g_mock_proj_calls-calls,g_ultrakill.atte_salvos_total-salvos);
            CHECK(g_mock_proj_calls==calls+6);
            WalkerStep(walker_players,.1f);CHECK(g_mock_proj_calls==calls+6);
            CHECK(g_recent_proj_count==6 && g_recent_projs[1].pos[2]-g_recent_projs[0].pos[2]==.25f);
            for(int i=2;i<6;++i)CHECK(g_recent_projs[i].type==HF_PROJECTILE_LAS12_SAI);
            CHECK(g_ultrakill.atte_salvos_total==salvos+1);
        }
        if(event==ATTE_SWAP)CHECK(g_atte.entity==saved.entity+1);
        if(event==ATTE_CLEAR)CHECK(!g_atte.active && !g_atte.entity);
        walker_retired=0;g_phase=old_phase;game_state=old_state;g_mission_epoch=old_epoch;
    }
    /* Owner replacement while the final package is being loaded must
     * invalidate even slot 0, before the first request escapes. */
    g_atte=saved;OwnershipColdPackages();g_mock_proj_result=HF_ACT_DONE;
    unsigned start=g_mock_proj_calls;
    api->load_package=WalkerReplaceDuringLoad;
    WalkerStep(walker_players,.1f);
    api->load_package=OwnershipLoadPackage;
    CHECK(g_atte.entity!=saved.entity && g_mock_proj_calls==start);
    for(int test=0;test<11;++test){
        g_atte=saved;OwnershipColdPackages();g_mock_proj_result=HF_ACT_WAITING;
        unsigned calls=g_mock_proj_calls, salvos=g_ultrakill.atte_salvos_total;
        WalkerStep(walker_players,.1f);CHECK(g_mock_proj_calls==calls);
        if(test==1)for(int frame=0;frame<9;++frame)WalkerStep(walker_players,.1f);
        if(test==2)WalkerStep(walker_players,1.3f);
        float near_player[1][3];memcpy(near_player[0],saved.pos,12);
        near_player[0][0]+=(test==3?17.9f:18.1f);
        if(test==4)g_atte.entity++;
        if(test==5)++g_mission_epoch;
        if(test==6)g_mock_auth_deny_entity=(int)saved.entity;
        if(test==7)g_has_last_wave_anchor=0;
        if(test==9)game_state=HF_STATE_SHIP;
        if(test==10)memcpy(near_player[0],g_last_wave_anchor,12);
        g_mock_proj_result=HF_ACT_DONE;
        WalkerStep(test==3 || test==8 || test==10?near_player:walker_players,test==9?.05f:.1f);
        game_state=old_state;
        g_mock_auth_deny_entity=0;g_has_last_wave_anchor=1;g_mission_epoch=old_epoch;
        WalkerStep(walker_players,.1f);
        CHECK(g_mock_proj_calls==calls+((test==0 || test==8)?6u:0u));
        CHECK(g_ultrakill.atte_salvos_total==salvos+(test==0 || test==8));
    }
    /* Losing the original tracked target is terminal. A still-valid
     * anchor must not inherit delayed slots. */
    uint32_t target=56340u;
    if(target%32u==saved.entity%32u)++target;
    unsigned slot=target%32u;
    KV32 old_key=g_tm_buckets[slot];float old_pos[3];
    memcpy(old_pos,g_tm_data[slot]+0x2E0u,12);
    g_tm_buckets[slot].k=target;g_tm_buckets[slot].v=slot;
    memcpy(g_tm_data[slot]+0x2E0u,g_last_wave_anchor,12);
    for(int lost=0;lost<2;++lost){
        CHECK(ChaosTrackerRecordSpawnAt(&g_tracker,CHAOS_BOTS,target,0,0));
        g_atte=saved;OwnershipColdPackages();g_mock_proj_result=HF_ACT_WAITING;
        unsigned calls=g_mock_proj_calls;
        WalkerStep(walker_players,.1f);
        if(lost)ChaosTrackerReset(&g_tracker);
        g_mock_proj_result=HF_ACT_DONE;
        WalkerStep(walker_players,.1f);
        CHECK(g_mock_proj_calls==calls+(lost?0u:6u));
        ChaosTrackerReset(&g_tracker);
    }
    g_tm_buckets[slot]=old_key;memcpy(g_tm_data[slot]+0x2E0u,old_pos,12);
    api->session=Session;api->game_state=GameState;
    g_recent_proj_count=old_recent;memcpy(g_recent_projs,previous_recent,sizeof previous_recent);
    g_atte=original;
    g_ultrakill.atte_salvos_total=old_salvos;
    g_has_last_wave_anchor=old_anchor;memcpy(g_last_wave_anchor,anchor,12);
    g_tracker=previous_tracker;
    printf("WALKER ownership replacement/load, exit, reentry, mixed and bounded WAITING PASS\n");
}

static void FinishPacedRelease(void)
{
    for(int i=0;i<96 && g_chaos_owned_pkg_count;i++){
        unsigned before=g_chaos_owned_pkg_count;
        Tick(self,.25f,NULL);
        CHECK(before>g_chaos_owned_pkg_count && before-g_chaos_owned_pkg_count<=CHAOS_RELEASE_SLICE);
    }
    CHECK(!g_chaos_owned_pkg_count);
}

static void TestV230OvernightDeliverables(HfApi* api)
{
    /* 1. Co-op UltrakillTargetRealAiCap high density (no 420 slash!) & <= 560 GwNav::Bot Director valve */
    CdHostOptions ho = cd_host_options_defaults();
    CHECK(UltrakillTargetRealAiCap(&ho, 0) == 560);
    CHECK(UltrakillTargetRealAiCap(&ho, 1) == 550);
    ho.target_active_units = 900;
    CHECK(UltrakillTargetRealAiCap(&ho, 0) == (int)UK_MAX_WALKING_AI_CAP);
    CHECK(UltrakillTargetRealAiCap(&ho, 1) == (int)UK_MAX_WALKING_AI_CAP);

    /* 2. Verify D12_SELECTION_END_RVA (0x175784F, HellForge MixMission partner hook) stays == 11 (0x75 jne)
     *    while D12 row requests 1-secondary / 5-optional. This does not assert a generated main/marker count. */
    {
        InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT, 11u);
        ResetMockCountersAndModState();
        uint8_t* mix_stub = D12AllocNearGame((uintptr_t)g_arena_game, kArenaGameSize, 0x1000u, 0u);
        CHECK(mix_stub != NULL);
        memset(mix_stub, 0x90, 0x1000u);
        static const uint8_t kMixCheck[5] = {0x83, 0x79, 0x10, 0x0B, 0x75}; /* cmp dword [rcx+0x10], 11; jne */
        memcpy(mix_stub + 19u, kMixCheck, sizeof kMixCheck);
        CHECK(D12WriteE9JumpPad(api, (uintptr_t)g_arena_game + D12_SELECTION_END_RVA, (uintptr_t)mix_stub, 7u) == 1);

        HfDifficultySettings base11 = {0};
        base11.level = 11u;
        base11.major_objectives = 1u;
        base11.optional_objectives = 8u;
        for (int i = 0; i < 4; ++i) base11.map_radius[i] = 2.00f;
        HfDifficultySettings row12_test = {0};
        CdHostOptions cw_opts = cd_host_options_defaults();
        UltrakillApplyDifficultyRow12(&row12_test, (const uint8_t*)&base11, &cw_opts);
        CHECK(row12_test.major_objectives == 1u && row12_test.optional_objectives == 5u);
        CHECK(fabsf(row12_test.map_radius[0] - 2.000f) < 0.001f);
        CHECK(fabsf(UltrakillResolveRadiusFactor(&cw_opts) - 2.000f) < 0.001f);
        cw_opts.map_radius_permille = 785;
        CHECK(fabsf(UltrakillResolveRadiusFactor(&cw_opts) - 1.900f) < 0.001f);
        cw_opts.map_radius_permille = 500;
        CHECK(fabsf(UltrakillResolveRadiusFactor(&cw_opts) - 1.900f) < 0.001f);
        cw_opts.map_radius_permille = 920;
        CHECK(fabsf(UltrakillResolveRadiusFactor(&cw_opts) - 2.000f) < 0.001f);
        cw_opts.map_radius_permille = 940;
        CHECK(fabsf(UltrakillResolveRadiusFactor(&cw_opts) - 2.000f) < 0.001f);
        cw_opts.map_radius_permille = 1950;
        CHECK(fabsf(UltrakillResolveRadiusFactor(&cw_opts) - 1.950f) < 0.001f);
        cw_opts.map_radius_permille = 2000;
        CHECK(fabsf(UltrakillResolveRadiusFactor(&cw_opts) - 2.000f) < 0.001f);
        CHECK(mix_stub[19u + 4u] == 0x75u); /* D11 MixMission check remains strictly == 11! */
        VirtualFree(mix_stub, 0, MEM_RELEASE);
    }

    /* 3. End-to-end D12 Clone Wars simulation:
     *    - PREPARE_MISSION preloading + 7s grace
     *    - Tight <= 580/620 walking-AI Director patrol/reinforce valve
     *    - Outer cohesive SWARM clusters (18-32 units at 95-185 m) & multi-faction foreign rotation
     *    - > 260 m straggler recycling via RemoveEntity (0xFDC310)
     *    - 140-380 m virtual laser salvos
     *    - Periodic friendly Eagle Storm (30u) + enemy gunship strafing runs
     *    - Autonomous friendly Republic AT-TE walker (EXO-49 0xC2D449ECF7FACAB1) on D12 Clones + clean Empire/Ship teardown! */
    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT, 12u);
    ResetMockCountersAndModState();
    memset(&g_mock_d11_row, 0, sizeof g_mock_d11_row);
    g_mock_d11_row.level = 11u;
    g_mock_d11_row.major_objectives = 1u;
    g_mock_d11_row.optional_objectives = 8u;
    for (int i = 0; i < 4; ++i) g_mock_d11_row.map_radius[i] = 0.76f;
    for (int f = 0; f < 3; ++f) {
        g_mock_d11_row.patrol_cap[f] = 24u;
        g_mock_d11_row.patrol_interval[f] = 30.0f;
    }
    api->difficulty_row = MockDifficultyRow;
    api->spawn_projectile = MockSpawnProjectile;

    uint8_t* mock_ctx = (uint8_t*)calloc(1, 0xAF000u);
    uint8_t* mock_lg  = (uint8_t*)calloc(1, 0x3000u);
    void* p_ctx = mock_ctx;
    void* p_lg  = mock_lg;
    uint32_t lg_mode = 3u;
    float r_init = 0.76f, r_border = 0.93f;
    memcpy(g_arena_game + UK_CONTEXT_RVA, &p_ctx, 8u);
    memcpy(mock_ctx + UK_CONTEXT_LG_OFF, &p_lg, 8u);
    memcpy(mock_lg + UK_LG_MODE_OFF, &lg_mode, 4u);
    memcpy(mock_lg + UK_LG_PLAYABLE_RADIUS_OFF, &r_init, 4u);
    memcpy(mock_lg + UK_LG_BORDER_RADIUS_OFF, &r_border, 4u);
    mock_lg[CD_LG_DIFFICULTY_OFF] = 12u;

    /* This integration fixture covers authoritative original-row HOST behavior.
     * Modern solo owned D12 is covered by the actual-selector/debt suites. */
    role = HF_SESSION_HOST;
    game_state = HF_STATE_PREPARE_MISSION;
    subscriptions = ticks = 0u;
    CHECK(hellforge_mod_init(api, (HfMod*)&ownership_test_api) == 0);
    g_d12_slot.state = 1;
    g_d12_slot.row12 = &g_mock_d11_row;
    memcpy(g_d12_slot.row12_baseline, &g_mock_d11_row, sizeof g_mock_d11_row);
    D12PopulateRow12(&g_d12_slot, &g_host_opts);

    /* The fixture must not inherit the live initializer's process-ID-based random seed. */
    g_prng_state = 0x9E3779B9u;
    /* Pre-stream foreign packages (Squids + Bugs) during Hellpod drop (HF_STATE_PREPARE_MISSION) */
    for (int f = 0; f < 420; ++f) Tick(self, 1.0f / 60.0f, NULL);
    CHECK(g_faction_resident[CHAOS_SQUIDS] && g_faction_resident[CHAOS_BUGS]);

    /* A real observed native population funds foreign entitlement. */
    SeedFairTiePrimaryDescriptors(CHAOS_BOTS,400u);
    /* Touch down in HF_STATE_MISSION -> 7s grace, autonomous AT-TE deploys, air runs fire, both foreign factions rotate! */
    game_state = HF_STATE_MISSION;
    g_mock_proj_calls = 0u;
    uint32_t squids_enqueued = 0u, bugs_enqueued = 0u;
    for (int sec = 0; sec < 45; ++sec) {
        for (int f = 0; f < 10; ++f) {
            Tick(self, 0.1f, NULL);
            for (uint32_t q = 0; q < g_spawn_queue.count; ++q) {
                uint8_t fac = g_spawn_queue.jobs[(g_spawn_queue.head + q) % UK_SPAWN_QUEUE_CAP].faction;
                if (fac == CHAOS_SQUIDS) ++squids_enqueued;
                else if (fac == CHAOS_BUGS) ++bugs_enqueued;
            }
        }
    }
    CHECK(squids_enqueued > 0u && bugs_enqueued > 0u); /* Both off-planet factions dropped consistently! */
    CHECK(g_ultrakill.friendly_air_runs_total >= 1u && g_mock_proj_calls >= 8u);
    CHECK(g_ultrakill.enemy_air_runs_total >= 1u);
    CHECK(g_atte.active == 1 && g_atte.entity != 0u && g_atte_spawn_seen >= 1u);
    CHECK(g_ultrakill.enemy_gunships_spawned_total >= 1u && g_gunship_spawn_seen >= 1u);
    CHECK(g_ultrakill.atte_salvos_total >= 1u);
    CHECK(g_ultrakill.salvos_fired_total >= 1u);

    /* Ordinary play preserves a living straggler beyond 260 m. */
    uint32_t far_eid = 30015u;
    uint32_t fslot = far_eid % 32u;
    g_tm_buckets[fslot].k = far_eid;
    g_tm_buckets[fslot].v = fslot;
    float far_pos[3] = {420.0f, 200.0f, 10.0f}; /* 320 m > 260 m */
    memcpy(g_tm_data[fslot] + 0x2E0u, far_pos, 12u);
    CHECK(ChaosTrackerRecordSpawnAt(&g_tracker, CHAOS_BUGS, far_eid, 0, 0.0) == 1);
    /* A breach or beacon may close during the interval. Verify the actual
     * tracked population and recycling counter independently of those FX. */
    uint32_t living_before[CHAOS_MAX_TRACKED];
    int living_count = 0;
    for (int i = 0; i < g_tracker.high_water; ++i)
        if (g_tracker.units[i].active && MockAlive(g_tracker.units[i].entity))
            living_before[living_count++] = g_tracker.units[i].entity;
    unsigned recycled = g_ultrakill.stragglers_recycled_total;
    Seconds(2);
    CHECK(g_ultrakill.stragglers_recycled_total == recycled);
    CHECK(MockAlive(far_eid) && ChaosTrackerHasEntity(&g_tracker, far_eid));
    for (int i = 0; i < living_count; ++i) CHECK(MockAlive(living_before[i]));

    /* Verify Director patrol/reinforce valve closes at walking_ai >= 480, reopens <= 430, hard cap blocks spawns at 560,
     * and #82 emergency shedder at walking_ai >= 740 recycles up to 32 non-objective enemies > 95 m in one tick! */
    float init_reinf = 500.0f;
    memcpy(g_director_mem + UK_DIR_REINFORCE_BUDGET_OFF, &init_reinf, 4u);
    /* Keep slot 0 as player avatar 101; populate slots 1..560 with walking troopers and 561..610 with corpses/Pelicans */
    uint64_t av_res = 0x4D1C334D294DFA97ull;
    uint32_t av_eid = 101u;
    memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 0u, &av_res, 8u);
    memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 8u, &av_eid, 4u);
    for (uint32_t i = 1u; i <= 560u; ++i) {
        uint64_t r = 0x0002ba767df856f3ull; /* Walking trooper */
        uint32_t e = 50000u + i;
        memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)i * 24u + 0u, &r, 8u);
        memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)i * 24u + 8u, &e, 4u);
    }
    /* Add 50 corpse wrappers + Pelicans: must NOT count as walking_ai! */
    for (uint32_t i = 561u; i <= 610u; ++i) {
        uint64_t r = (i & 1u) ? 0x62928899DAC02979ull : 0x3EC790806D0B0540ull;
        uint32_t e = 50000u + i;
        memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)i * 24u + 0u, &r, 8u);
        memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)i * 24u + 8u, &e, 4u);
    }
    g_em_snap.valid = 0;
    ChaosRefreshEmSnapshot((uintptr_t)g_arena_game, clock_state.age + 10.0);
    CHECK(g_em_snap.live_slots == 611u && g_em_snap.walking_ai_slots == 560u);
    UltrakillSyncMissionTheater((uintptr_t)g_arena_game, (uintptr_t)g_director_mem, 0.1f);
    float clamped_reinf = -1.0f;
    memcpy(&clamped_reinf, g_director_mem + UK_DIR_REINFORCE_BUDGET_OFF, 4u);
    CHECK(clamped_reinf == 0.0f && g_d12_slot.row12->patrol_cap[0] == 0u);
    ChaosSpawnJob cap_job = {0};
    cap_job.faction = CHAOS_BUGS; cap_job.row_slot = 0u; cap_job.flags = 0x24u;
    FixturePushJob(&g_spawn_queue, &cap_job);
    unsigned r_before_cap = g_roster_calls;
    DrainTheaterSpawnQueue((uintptr_t)g_arena_game, (uintptr_t)g_director_mem);
    CHECK(g_roster_calls == r_before_cap); /* Zero spawns admitted at walking_ai == 560! */

    /* Reopen check at walking_ai == 430 (<= UK_DIRECTOR_VALVE_RESUME_WALKING) */
    memset(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 431u * 24u, 0, 180u * 24u);
    g_em_snap.valid = 0;
    ChaosRefreshEmSnapshot((uintptr_t)g_arena_game, clock_state.age + 12.0);
    CHECK(g_em_snap.walking_ai_slots == 430u);
    UltrakillSyncMissionTheater((uintptr_t)g_arena_game, (uintptr_t)g_director_mem, 0.1f);
    CHECK(g_d12_slot.row12->patrol_cap[0] == 0u);

    /* Regression: a D12 map with 800 static props must not shut its patrols,
     * foreign waves, or emergency shedder down as if those props were bots. */
    for (uint32_t i = 431u; i <= 1230u; ++i) {
        uint64_t prop = 0x1111222233334444ull;
        uint32_t eid = 70000u + i;
        memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)i * 24u, &prop, 8u);
        memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)i * 24u + 8u, &eid, 4u);
    }
    g_em_snap.valid = 0;
    ChaosRefreshEmSnapshot((uintptr_t)g_arena_game, clock_state.age + 13.0);
    CHECK(g_em_snap.live_slots == 1231u && g_em_snap.walking_ai_slots == 430u);
    CHECK(g_em_snap.free_slots == 817u && g_em_snap.gwnav_reserve == 256u);
    UltrakillSyncMissionTheater((uintptr_t)g_arena_game, (uintptr_t)g_director_mem, 0.1f);
    CHECK(g_d12_slot.row12->patrol_cap[0] == 0u);
    uint64_t seaf = 0x75F7E96AF7DCD303ull; /* Trooper, NOT Pelican cargo. */
    memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 431u * 24u, &seaf, 8u);
    g_em_snap.valid = 0;
    ChaosRefreshEmSnapshot((uintptr_t)g_arena_game, clock_state.age + 14.0);
    CHECK(g_em_snap.walking_ai_slots == 431u);
    /* Actual descriptor exhaustion still closes the director independently. */
    g_em_snap.free_slots = 255u;
    UltrakillSyncMissionTheater((uintptr_t)g_arena_game, (uintptr_t)g_director_mem, 0.1f);
    CHECK(g_d12_slot.row12->patrol_cap[0] == 0u);
    memset(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 431u * 24u, 0, 800u * 24u);

    /* #82 Emergency pressure shedder: populate 745 walking enemies with 20 beyond > 95 m (at 130 m) ->
     * single 16 ms tick (< 1.0s!) recycles those > 95 m enemies via CallRemoveEntity and invalidates g_em_snap! */
    for (uint32_t i = 1u; i <= 745u; ++i) {
        uint64_t r = 0x0002ba767df856f3ull;
        uint32_t e = 60000u + i;
        uint8_t* slot = g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)i * 24u;
        memcpy(slot + 0u, &r, 8u);
        memcpy(slot + 8u, &e, 4u);
        slot[0x14u] = 1u; /* locally owned live enemy */
    }
    /* Map 20 of those enemies into TransformManager at 130 m (> 95 m, < 260 m!) from player (100, 200, 10) */
    {
        uint8_t saved_buckets[sizeof g_tm_buckets];
        uint8_t saved_tm_data[sizeof g_tm_data];
        memcpy(saved_buckets, g_tm_buckets, sizeof g_tm_buckets);
        memcpy(saved_tm_data, g_tm_data, sizeof g_tm_data);
        for (uint32_t k = 0u; k < 20u; ++k) {
            uint32_t b = 10u + k; /* buckets 10..29 (avoids avatar 101 % 32 == 5!) */
            uint32_t e = 64000u + b;
            uint8_t* slot = g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)(1u + k) * 24u;
            memcpy(slot + 8u, &e, 4u);
            g_tm_buckets[b].k = e;
            g_tm_buckets[b].v = b;
            float p130[3] = {230.0f, 200.0f, 10.0f}; /* dx = 130 m (> 95 m, < 260 m) */
            memcpy(g_tm_data[b] + 0x2E0u, p130, 12u);
        }
        float mock_ppos[4][3] = {{100.0f, 200.0f, 10.0f}};
        ChaosTrackerReset(&g_tracker); /* Isolate the synthetic 130 m population from prior far-unit fixtures. */
        g_em_snap.valid = 0;
        g_straggler_recycle_s = 0.0f;
        unsigned shed_before = g_remove_entity_calls;
        RecycleFarEnemyStragglers((uintptr_t)g_arena_game, mock_ppos, 1, clock_state.age + 20.0, 0.016f);
        unsigned shed_delta = g_remove_entity_calls - shed_before;
        CHECK(shed_delta == 0u); /* Even emergency pressure preserves the 130 m combat ring. */
        for (uint32_t k = 0u; k < 20u; ++k) {
            float p300[3] = {400.0f, 200.0f, 10.0f};
            memcpy(g_tm_data[10u + k] + 0x2E0u, p300, 12u);
        }
        RecycleFarEnemyStragglers((uintptr_t)g_arena_game, mock_ppos, 1, clock_state.age + 20.1, 0.016f);
        shed_delta = g_remove_entity_calls - shed_before;
        CHECK(shed_delta == 0u && g_em_snap.valid); /* No positive death evidence: pressure cannot delete these actors. */
        memcpy(g_tm_buckets, saved_buckets, sizeof g_tm_buckets);
        memcpy(g_tm_data, saved_tm_data, sizeof g_tm_data);
    }
    memset(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 1u * 24u, 0, 745u * 24u);

    /* Switching to Empire mode despawns Clones AT-TE immediately; Ship transition releases ALL owned packages (0 leaks)! */
    InterlockedExchange(&g_empire_mode_active, 1L);
    Tick(self, 0.1f, NULL);
    CHECK(g_atte.active == 0 && g_atte.entity == 0u);
    InterlockedExchange(&g_empire_mode_active, 0L);

    g_pkg_double_free_errors = 0u;
    CHECK(g_load_package_calls == 0u); /* Zero hf->load_package calls across entire PREPARE + MISSION run! */
    game_state = HF_STATE_SHIP;
    unsigned held=g_chaos_owned_pkg_count;
    Tick(self, 0.2f, NULL);
    CHECK(held>CHAOS_RELEASE_SLICE && held-g_chaos_owned_pkg_count==CHAOS_RELEASE_SLICE);
    FinishPacedRelease();
    CHECK(g_chaos_owned_pkg_count == 0u && g_pkg_double_free_errors == 0u);
    for (uint32_t s = 0; s < 256u; ++s) {
        if (g_ref_slots[s].key != 0ULL) CHECK(g_ref_slots[s].ref == 0ULL);
    }

    /* 4. Verifier regressions:
     *    (a) Shared foreign package across f0 & f1 while pkg_state == 0 triggers 0 false REARM,
     *        and externally held refcnt >= 2 at pkg_state == 0 acquires N -> N+1 without deadlocking block_next_faction.
     *    (b) Direct HF_STATE_MISSION -> HF_STATE_PREPARE_MISSION retry AND HF_ON_MISSION_END both release owned packages.
     *    (c) Mid-mission chaos.stop releases owned packages, despawns AT-TE, and reopens director_valve_closed.
     *    (d) Failed AT-TE hull spawn (eid == 0) fires 0 disembodied salvos; live hull leapfrog-redeploys when squad moves > 165 m.
     *    (e) Co-op ChaosPickAirRunTarget selects enemy cluster near separated teammate players[1]. */
    {
        InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT, 12u);
        ResetMockCountersAndModState();
        memcpy(g_arena_game + UK_CONTEXT_RVA, &p_ctx, 8u);
        g_d12_slot.state = 1;
        g_d12_slot.row12 = &g_mock_d11_row;
        memcpy(g_d12_slot.row12_baseline, &g_mock_d11_row, sizeof g_mock_d11_row);
        D12PopulateRow12(&g_d12_slot, &g_host_opts);

        /* Wire EXO-49 entity package lookup */
        g_lookup_hashes[g_lookup_count] = CHAOS_ENTITY_EXO49_ATTE;
        g_lookup_recs[g_lookup_count].pkg0 = 0xDDAA004900000001ull;
        g_lookup_recs[g_lookup_count].pkg1 = 0xDDAA004900000002ull;
        ++g_lookup_count;

        /* Share a queued package across Squids & Bugs AND pre-seed an externally-held refcnt=2 package at pkg_state=0 */
        const uint64_t cross_shared_pkg = 0x5555AAAABBBBCCCCull;
        const uint64_t ext_held_pkg = 0x6666DDDDEEEEFFFFull;
        g_lookup_hashes[g_lookup_count] = 0x905809a4c28d8a45ull + 5u; /* Squid curated row 5 */
        g_lookup_recs[g_lookup_count].pkg0 = cross_shared_pkg;
        g_lookup_recs[g_lookup_count].pkg1 = ext_held_pkg;
        ++g_lookup_count;
        g_lookup_hashes[g_lookup_count] = 0x51eea86bf6997e4eull + 2u; /* Bug row 2 */
        g_lookup_recs[g_lookup_count].pkg0 = cross_shared_pkg;
        g_lookup_recs[g_lookup_count].pkg1 = 0ULL;
        ++g_lookup_count;
        /* Put ext_held_pkg in refmap with ref == 2, state == 0 (unloaded / queued externally) */
        uint32_t eh_slot = (uint32_t)(ext_held_pkg & 255ULL);
        g_ref_slots[eh_slot].key = ext_held_pkg;
        g_ref_slots[eh_slot].ref = 2ULL;
        AddExeResidentPkg(ext_held_pkg, 2u, 0u);

        game_state = HF_STATE_MISSION;
        state = HF_STATE_MISSION;
        g_mock_fail_entity_spawn = 1; /* Force AT-TE hull spawn failure first! */
        g_rearm_logs = 0u;
        for (int s = 0; s < 12; ++s) {
            for (int f = 0; f < 10; ++f) {
                Tick(self, 0.1f, NULL);
                /* Simulate f0 requesting cross_shared_pkg while still queued (state 0) before f1 inspects it */
                if (s == 1 && f == 0) {
                    AddExeResidentPkg(cross_shared_pkg, 2u, 0u);
                } else if (s == 3 && f == 0) {
                    AddExeResidentPkg(cross_shared_pkg, 2u, 4u);
                    AddExeResidentPkg(ext_held_pkg, 2u, 4u);
                }
            }
        }
        CHECK(g_rearm_logs == 0u); /* Zero false CHAOS_PRELOAD_REARM on shared package! */
        CHECK(g_faction_resident[CHAOS_SQUIDS] && g_faction_resident[CHAOS_BUGS]); /* No block_next_faction deadlock! */
        CHECK(g_ref_slots[eh_slot].ref == 3ULL); /* Externally held 2 -> 3 (+1 Chaos lease) */
        CHECK(ChaosOwnsPkg(0xDDAA004900000001ull) && ChaosOwnsPkg(0xDDAA004900000002ull) &&
              ChaosOwnsPkg(CHAOS_PKG_COMBAT_WALKER) && ChaosOwnsPkg(CHAOS_PKG_EXO49_ATTE));
        CHECK(g_load_package_calls == 0u);
        /* Hull spawn was forced to fail: MUST NOT latch g_atte.active or fire disembodied ghost salvos! */
        CHECK(g_atte.active == 0 && g_atte.entity == 0u && g_ultrakill.atte_salvos_total == 0u);

        /* A missing ground projection during the drop must not spawn a hull at pod altitude. */
        ChaosTrackerReset(&g_tracker);
        float dropping_players[1][3] = {{100.0f, 200.0f, 1500.0f}};
        unsigned before_missing_ground = g_req_entity_spawn_calls;
        g_force_anchor_missing = 1;
        g_atte.spawn_retry_s = 0.0f;
        ServiceAutonomousAtteWalker((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe,
                                    kArenaExeSize, 12, dropping_players, 1, 0.1f);
        CHECK(g_req_entity_spawn_calls == before_missing_ground);
        CHECK(g_atte.active == 0);
        g_force_anchor_missing = 0;
        g_mock.project_anchor = MockProjectGroundBelowDrop;
        g_atte.spawn_retry_s = 0.0f;
        ServiceAutonomousAtteWalker((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe,
                                    kArenaExeSize, 12, dropping_players, 1, 0.1f);
        CHECK(g_req_entity_spawn_calls == before_missing_ground);
        g_mock.project_anchor = MockProjectAnchor;

        /* Re-enable entity spawn -> AT-TE hull deploys cleanly, fires salvos, and leapfrog-redeploys when squad moves > 165 m! */
        g_mock_fail_entity_spawn = 0;
        Seconds(7);
        CHECK(g_atte.active == 1 && g_atte.entity != 0u && g_ultrakill.atte_salvos_total >= 1u);
        CHECK(fabsf(g_atte.pos[2] - 12.0f) < 0.01f);
        TestWalkerDispatch(api);
        /* Refused/loading package readiness never invokes void native FireProjectile or counts a salvo. */
        float salvo_players[1][3] = {{100.0f, 200.0f, 10.0f}};
        const int unconfirmed_results[] = {0, HF_ACT_WAITING, HF_ACT_QUEUED};
        for (unsigned result = 0; result < sizeof unconfirmed_results / sizeof unconfirmed_results[0]; ++result) {
            uint32_t old_salvos = g_ultrakill.atte_salvos_total;
            unsigned old_calls = g_mock_proj_calls;
            OwnershipColdPackages();
            g_mock_proj_result = unconfirmed_results[result];
            g_atte.fire_cd_s = 0.0f;
            ServiceAutonomousAtteWalker((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe,
                                        kArenaExeSize, 12, salvo_players, 1, 0.1f);
            CHECK(g_mock_proj_calls == old_calls); /* refused/loading never calls void native API */
            CHECK(g_ultrakill.atte_salvos_total == old_salvos);
        }
        g_mock_proj_result = HF_ACT_DONE;

        /* A loading air-run bolt stays pending, then fires once when resident. */
        ChaosAirRunState saved_air = g_air_runs;
        memset(&g_air_runs, 0, sizeof g_air_runs);
        memset(&g_pillar_ring, 0, sizeof g_pillar_ring);
        g_air_runs.friendly_cd_s = g_air_runs.enemy_cd_s = 100.0f;
        g_air_runs.strafe_burst_rem = 1;
        g_air_runs.strafe_is_friendly = 1;
        g_air_runs.strafe_start[0] = 200.0f;
        g_air_runs.strafe_start[1] = 200.0f;
        g_air_runs.strafe_start[2] = 10.0f;
        g_air_runs.strafe_dir[1] = 1.0f;
        OwnershipColdPackages();
        g_mock_proj_result = HF_ACT_WAITING;
        unsigned before_wait = g_mock_proj_calls;
        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, salvo_players, 1, 0.1f);
        CHECK(g_mock_proj_calls == before_wait);
        CHECK(g_air_runs.strafe_burst_rem == 1 && g_air_runs.strafe_step_idx == 0);
        g_mock_proj_result = HF_ACT_DONE;
        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, salvo_players, 1, 0.1f);
        CHECK(g_mock_proj_calls == before_wait + 1u);
        CHECK(g_air_runs.strafe_burst_rem == 0 && g_air_runs.strafe_step_idx == 1);
        g_air_runs.strafe_burst_rem = 1;
        g_air_runs.strafe_step_idx = 0;
        g_air_runs.strafe_age_s = 0.0f;
        OwnershipColdPackages();
        g_mock_proj_result = HF_ACT_WAITING;
        unsigned before_stall = g_mock_proj_calls;
        for (int i = 0; i < 60; ++i)
            ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, salvo_players, 1, 0.1f);
        CHECK(g_air_runs.strafe_burst_rem == 0);
        CHECK(g_mock_proj_calls == before_stall);
        unsigned after_stall = g_mock_proj_calls;
        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, salvo_players, 1, 0.1f);
        CHECK(g_mock_proj_calls == after_stall);
        g_mock_proj_result = HF_ACT_DONE;
        g_air_runs = saved_air;
        /* Virtual battalions retain package readiness/result accounting around the void native request. */
        ChaosUltrakillState saved_theater = g_ultrakill;
        const int projectile_results[] = {0, HF_ACT_WAITING, HF_ACT_QUEUED, HF_ACT_DONE, HF_ACT_REQUESTED};
        for (unsigned result = 0; result < sizeof projectile_results / sizeof projectile_results[0]; ++result) {
            memset(g_ultrakill.battalions, 0, sizeof g_ultrakill.battalions);
            for (int b = 0; b < 2; ++b) {
                g_ultrakill.battalions[b].active = 1;
                g_ultrakill.battalions[b].unit_count = 20;
                g_ultrakill.battalions[b].ttl = 100.0f;
                g_ultrakill.battalions[b].faction = b ? UK_VIRTUAL_FACTION_CLONES : CHAOS_BOTS;
                g_ultrakill.battalions[b].pos[0] = 300.0f;
                g_ultrakill.battalions[b].pos[1] = b ? 250.0f : 150.0f;
            }
            g_ultrakill.salvo_budget_tokens = 3.0f;
            g_ultrakill.salvos_fired_total = 0;
            OwnershipColdPackages();
            g_mock_proj_result = projectile_results[result];
            unsigned old_calls = g_mock_proj_calls;
            ServiceVirtualBattalions((uintptr_t)g_arena_game, CHAOS_BOTS, 12, salvo_players, 1, 0.1f);
            CHECK(g_mock_proj_calls == old_calls + (result>=3u?1u:0u));
            CHECK(g_ultrakill.salvos_fired_total == (result >= 3u ? 1u : 0u));
        }
        g_ultrakill = saved_theater;
        g_mock_proj_result = HF_ACT_DONE;
        uint32_t first_atte_eid = g_atte.entity;
        /* Measure from the hull: its randomized 78..112 m deployment can put
         * it within 165 m of a fixed destination 220 m from the old player. */
        float moved_ppos[3] = {g_atte.pos[0] + 220.0f, g_atte.pos[1], 10.0f};
        memcpy(g_tm_data[0] + 0x2E0u, moved_ppos, 12u);
        Seconds(22);
        CHECK(g_atte.active == 1 && g_atte.entity != 0u && g_atte.entity != first_atte_eid);
        float RestorePpos[3] = {100.0f, 200.0f, 10.0f};
        memcpy(g_tm_data[0] + 0x2E0u, RestorePpos, 12u);

        /* Co-op ChaosPickAirRunTarget nearest-player check: enemy 65 m from players[1] (365 m from players[0]) */
        ChaosTrackerReset(&g_tracker);
        uint32_t coop_enemy = 31007u;
        g_tm_buckets[coop_enemy % 32u].k = coop_enemy;
        g_tm_buckets[coop_enemy % 32u].v = coop_enemy % 32u;
        float coop_epos[3] = {465.0f, 200.0f, 10.0f};
        memcpy(g_tm_data[coop_enemy % 32u] + 0x2E0u, coop_epos, 12u);
        CHECK(ChaosTrackerRecordSpawnAt(&g_tracker, CHAOS_BUGS, coop_enemy, 0, clock_state.age) == 1);
        float coop_players[2][3] = {{100.0f, 200.0f, 10.0f}, {400.0f, 200.0f, 10.0f}};
        float picked_pos[3] = {0}, picked_dir[2] = {0};
        CHECK(ChaosPickAirRunTarget((uintptr_t)g_arena_game, coop_players, 2, 48.0f, 118.0f, 26.0f, picked_pos, picked_dir) == 1);
        CHECK(fabsf(picked_pos[0] - 465.0f) < 0.01f);

        /* Direct HF_STATE_MISSION -> HF_STATE_PREPARE_MISSION transition releases Mission 1's owned packages (3 -> 2 on ext_held_pkg)! */
        g_pkg_double_free_errors = 0u;
        game_state = HF_STATE_PREPARE_MISSION;
        Tick(self,.016f,NULL);
        FinishPacedRelease();
        CHECK(g_chaos_owned_pkg_count == 0u && g_pkg_double_free_errors == 0u);
        CHECK(g_ref_slots[eh_slot].ref == 2ULL); /* External 2 refs preserved! */

        /* Stream again in Mission 2, then verify HF_ON_MISSION_END listener releases cleanly */
        game_state = HF_STATE_MISSION;
        Seconds(5);
        CHECK(g_chaos_owned_pkg_count > 0u && g_mock_on_mission_end != NULL);
        HfStateEvent mend_ev = {0};
        mend_ev.info.size = sizeof(HfStateEvent);
        mend_ev.info.kind = HF_ON_MISSION_END;
        game_state = HF_STATE_SHIP;
        uint32_t pre_end_epoch = g_mission_epoch;
        g_probe_nested_end = 1;
        g_ready_in_release = 1;
        g_mock_on_mission_end(self, (const HfEventInfo*)&mend_ev, NULL);
        CHECK(!g_probe_nested_end && !g_ready_in_release && ReadyPhase());
        CHECK(g_mission_epoch == pre_end_epoch + 1u);
        FinishPacedRelease();
        CHECK(g_chaos_owned_pkg_count == 0u && g_pkg_double_free_errors == 0u);
        CHECK(g_ref_slots[eh_slot].ref == 2ULL);

        /* Mid-mission chaos.stop kill switch releases packages, despawns AT-TE, and reopens director_valve_closed! */
        game_state = HF_STATE_MISSION;
        Seconds(10);
        UltrakillSyncDirectorPatrolValve(1);
        CHECK(g_chaos_owned_pkg_count > 0u && g_atte.active == 1 && g_ultrakill.director_valve_closed == 1);
        /* A resident joiner does no repeated entity lookups. A single unready
         * bundle can retry independently of its already resident siblings. */
        {
            unsigned saved_role = role, lookups = g_lookup_pkg_calls, requests = g_pkg_request_calls;
            int saved_mode = g_client_host_empire_mode, saved_e = g_air_runs.eagle_pkg_resident;
            int saved_g = g_air_runs.gunship_pkg_resident, saved_a = g_atte.pkg_resident;
            float saved_time = g_client_aux_time_s;
            g_client_aux_time_s = 60.0f;
            role = HF_SESSION_JOINER;
            g_client_host_empire_mode = 0;
            g_air_runs.eagle_pkg_resident = g_air_runs.gunship_pkg_resident = g_atte.pkg_resident = 1;
            PreloadClientAuxBundles((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 0.1f, HF_STATE_MISSION);
            CHECK(g_lookup_pkg_calls == lookups && g_pkg_request_calls == requests);
            g_atte.pkg_resident = 0;
            g_client_host_empire_mode = 1;
            PreloadClientAuxBundles((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 0.1f, HF_STATE_MISSION);
            CHECK(g_lookup_pkg_calls == lookups && g_pkg_request_calls == requests);
            g_client_host_empire_mode = 0;
            PreloadClientAuxBundles((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 0.1f, HF_STATE_MISSION);
            CHECK(g_lookup_pkg_calls == lookups + 1u && g_atte.pkg_resident && g_pkg_request_calls == requests);
            role = saved_role;
            g_client_host_empire_mode = saved_mode;
            g_client_aux_time_s = saved_time;
            g_air_runs.eagle_pkg_resident = saved_e;
            g_air_runs.gunship_pkg_resident = saved_g;
            g_atte.pkg_resident = saved_a;
        }
        uint32_t before_stop = g_chaos_owned_pkg_count;
        FILE* sf = fopen(stop_file, "wb"); CHECK(sf != NULL); fclose(sf);
        CHECK(ReadyPhase() && !stopped && g_chaos_owned_pkg_count == before_stop);
        next_stop_check=GetTickCount64()+1000;
        CHECK(!Killed());
        next_stop_check=0;
        Tick(self,.1f,NULL);
        FinishPacedRelease();
        CHECK(!ReadyPhase());
        CHECK(stopped == 1 && g_chaos_owned_pkg_count == 0u && g_atte.active == 0 && g_atte.entity == 0u &&
              g_ultrakill.director_valve_closed == 0);
        CHECK(DeleteFileA(stop_file));
        stopped = 0;
        g_ref_slots[eh_slot].key = 0ULL;
        g_ref_slots[eh_slot].ref = 0ULL;

        /* 5. Codex Wave-3b review regressions (Findings 1, 5, 6, 7): */
        ResetMissionState();
        game_state = HF_STATE_MISSION;
        state = HF_STATE_MISSION;
        role = HF_SESSION_HOST;
        previous_role = 1u;
        g_native_faction = CHAOS_BOTS;
        ResolveCuratedRosterForFaction((uintptr_t)g_arena_game, CHAOS_BOTS);
        ResolveCuratedRosterForFaction((uintptr_t)g_arena_game, CHAOS_BUGS);
        g_faction_resident[CHAOS_BOTS] = 1;
        g_faction_resident[CHAOS_BUGS] = 1;
        g_em_snap.valid = 0;
        ChaosRefreshEmSnapshot((uintptr_t)g_arena_game, clock_state.age + 1.0);

        /* (5a) Finding 5: Late-joiner with resident_mask == 0 blocks DrainTheaterSpawnQueue & ServiceVirtualBattalions for foreign factions! */
        uint32_t pcount2 = 2u;
        uint64_t host_peer = 0x1111ULL, joiner_peer = 0x2222ULL;
        void* p_luser = g_mock_local_user_mem;
        memcpy(g_arena_game + CHAOS_LOCAL_USER_RVA, &p_luser, 8u);
        memcpy(g_mock_local_user_mem + 0xB398u, &host_peer, 8u);
        memcpy(g_pm_mem + 0x84u, &pcount2, 4u);
        memcpy(g_pm_mem + 0x2C8u + 0u * 0x38u, &host_peer, 8u);
        memcpy(g_pm_mem + 0x2C8u + 1u * 0x38u, &joiner_peer, 8u);
        ReconcilePeers((uintptr_t)g_arena_game);
        CHECK(!PeersReadyForFaction((uintptr_t)g_arena_game, CHAOS_BUGS));

        ChaosSpawnJob bug_job = {0};
        bug_job.faction = CHAOS_BUGS; bug_job.row_slot = 0u; bug_job.flags = 0x24u;
        bug_job.pos[0] = 180.0f; bug_job.pos[1] = 200.0f; bug_job.pos[2] = 10.0f;
        bug_job.target[0] = 100.0f; bug_job.target[1] = 200.0f; bug_job.target[2] = 10.0f;
        ChaosSpawnQueueReset(&g_spawn_queue);
        FixturePushJob(&g_spawn_queue, &bug_job);
        unsigned r_before_peer = g_roster_calls;
        DrainTheaterSpawnQueue((uintptr_t)g_arena_game, (uintptr_t)g_director_mem);
        CHECK(g_roster_calls == r_before_peer); /* Foreign job blocked while joiner is still loading! */

        memset(g_ultrakill.battalions, 0, sizeof g_ultrakill.battalions);
        g_ultrakill.battalions[0].active = 1u;
        g_ultrakill.battalions[0].faction = CHAOS_BUGS;
        g_ultrakill.battalions[0].unit_count = 20u;
        g_ultrakill.battalions[0].pos[0] = 180.0f; /* 80m < 135m promotion threshold */
        g_ultrakill.battalions[0].pos[1] = 200.0f;
        g_ultrakill.battalions[0].pos[2] = 10.0f;
        g_ultrakill.battalions[0].ttl = 30.0f;
        uint32_t promo_before = g_ultrakill.promotions_total;
        float host_ppos[1][3] = {{100.0f, 200.0f, 10.0f}};
        ServiceVirtualBattalions((uintptr_t)g_arena_game, CHAOS_BOTS, 12, host_ppos, 1, 0.1f);
        CHECK(g_ultrakill.promotions_total == promo_before && g_ultrakill.battalions[0].active == 1u);

        /* Native faction job IS allowed through DrainTheaterSpawnQueue even while late-joiner loads foreign packages */
        ChaosSpawnJob bot_job = bug_job;
        bot_job.faction = CHAOS_BOTS;
        FixturePushJob(&g_spawn_queue, &bot_job);
        ChaosRefreshEmSnapshot((uintptr_t)g_arena_game, clock_state.age);
        uint32_t em_ai_before_spawn = g_em_snap.em_walking_ai_slots;
        DrainTheaterSpawnQueue((uintptr_t)g_arena_game, (uintptr_t)g_director_mem);
        CHECK(g_roster_calls == r_before_peer + 1u);
        CHECK(g_em_snap.em_walking_ai_slots == em_ai_before_spawn + 1u);

        /* Disabling Chaos (CD_CHAOS_OFF) clears g_spawn_queue immediately and prevents draining! */
        uint32_t pcount1 = 1u;
        memcpy(g_pm_mem + 0x84u, &pcount1, 4u);
        memset(g_peer_sync, 0, sizeof g_peer_sync);
        role = HF_SESSION_SOLO;
        FixturePushJob(&g_spawn_queue, &bug_job);
        CHECK(g_spawn_queue.count == 1u);
        g_host_opts.chaos_intensity = CD_CHAOS_OFF;
        g_host_opts.theater_preset = CD_THEATER_STANDARD;
        ChaosApplyEffectiveHostConfig(5, "TEST_OFF");
        CHECK(config.enabled == 0 && g_spawn_queue.count == 0u);
        FixturePushJob(&g_spawn_queue, &bug_job);
        unsigned r_before_off = g_roster_calls;
        DrainTheaterSpawnQueue((uintptr_t)g_arena_game, (uintptr_t)g_director_mem);
        CHECK(g_roster_calls == r_before_off && g_spawn_queue.count == 0u);
        g_host_opts = cd_host_options_defaults();
        ChaosApplyEffectiveHostConfig(12, "TEST_ON");

        /* (5b) Finding 6: ReleaseChaosOwnedPackages retains unreleased entries on initial or mid-loop ReadMem failure */
        g_chaos_owned_pkg_count = 0u;
        memset(g_chaos_owned_pkgs, 0, sizeof g_chaos_owned_pkgs);
        uint64_t rpkgs[3] = {0x7777000000000001ull, 0x7777000000000002ull, 0x7777000000000003ull};
        for (int k = 0; k < 3; ++k) {
            MockPkgRequest(NULL, &rpkgs[k], 1u);
            ChaosRecordOwnedPkg(rpkgs[k]);
        }
        CHECK(g_chaos_owned_pkg_count == 3u);
        g_pkg_release_calls = 0u;
        g_pkg_double_free_errors = 0u;
        g_mock_fail_read_addr = (uintptr_t)g_ref_slots;
        g_mock_fail_read_countdown = 0; /* Initial ChaosReadRefMapBuffer fails */
        ReleaseChaosOwnedPackages((uintptr_t)g_arena_game);
        CHECK(g_pkg_release_calls == 0u && g_chaos_owned_pkg_count == 3u);

        g_mock_fail_read_countdown = 1; /* Initial read ok, 1st release ok, post-release ReadMem fails mid-loop! */
        ReleaseChaosOwnedPackages((uintptr_t)g_arena_game);
        CHECK(g_pkg_release_calls == 1u && g_chaos_owned_pkg_count == 2u &&
              g_chaos_owned_pkgs[0] == rpkgs[1] && g_chaos_owned_pkgs[1] == rpkgs[2]);

        g_mock_fail_read_addr = 0u;
        g_mock_fail_read_countdown = -1;
        ReleaseChaosOwnedPackages((uintptr_t)g_arena_game);
        CHECK(g_pkg_release_calls == 3u && g_chaos_owned_pkg_count == 0u && g_pkg_double_free_errors == 0u);

        uint64_t paced[26];
        for(unsigned k=0;k<26;k++){paced[k]=0x7777111100000000ull+k;CHECK(ChaosRecordOwnedPkg(paced[k]));}
        MockPkgRequest(NULL,paced,26);
        for(unsigned k=0;k<7;k++){
            unsigned prior=g_pkg_release_calls;
            ReleaseChaosOwnedPackages((uintptr_t)g_arena_game);
            CHECK(g_pkg_release_calls-prior==(k==6?2u:CHAOS_RELEASE_SLICE));
            CHECK(g_chaos_owned_pkg_count==(k==6?0u:(26u-CHAOS_RELEASE_SLICE*(k+1u))));
        }
        CHECK(!g_pkg_double_free_errors);

        /* Any replacement during a callback must stop the old iteration.
         * Every surviving reference can be reconciled once its owner returns. */
        {
            unsigned bad_request=0,bad_release=0,bad_ship=0;
            for (int move=1;move<=5;++move) {
                if (move<=4) {
                    int asked=0,ready=0;
                    ref_move_request=move;
                    unsigned before=g_pkg_request_calls;
                    (void)ChaosEnsureOwnedAuxBundle((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,
                                                     rpkgs,3,&asked,&ready);
                    if (asked || ready || ref_move_request || g_pkg_request_calls!=before+1 ||
                        g_chaos_owned_pkg_count!=1u) ++bad_request;
                    MockRefChange(&ref_move_request);
                    (void)ChaosEnsureOwnedAuxBundle((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,
                                                     rpkgs,3,&asked,&ready);
                    CHECK(asked && g_pkg_request_calls==before+3 && g_chaos_owned_pkg_count==3u);
                } else {
                    MockPkgRequest(NULL,rpkgs,3);
                    for (int k=0;k<3;++k) CHECK(ChaosRecordOwnedPkg(rpkgs[k]));
                }
                unsigned before=g_pkg_release_calls;
                ref_move_release=move;
                ReleaseChaosOwnedPackages((uintptr_t)g_arena_game);
                if (g_pkg_release_calls!=before+1 || ref_move_release || g_chaos_owned_pkg_count!=2u ||
                    g_chaos_owned_pkgs[0]!=rpkgs[1] || g_chaos_owned_pkgs[1]!=rpkgs[2]) ++bad_release;
                if (move==4 || move==5) {
                    /* Even a separate pass must leave a different owner alone. */
                    ReleaseChaosOwnedPackages((uintptr_t)g_arena_game);
                    if (g_pkg_release_calls!=before+1 || g_chaos_owned_pkg_count!=2u) ++bad_release;
                }
                InterlockedExchange(&g_phase,PHASE_ACTIVE);
                MockRefChange(&ref_move_release);
                ReleaseChaosOwnedPackages((uintptr_t)g_arena_game);
                CHECK(g_pkg_release_calls==before+3 && !g_chaos_owned_pkg_count && !g_pkg_double_free_errors);
            }
            /* Read failure at return. A stable ship gets paced
             * delayed attempts, including a nested end during successful retry. */
            for(int mode=0;mode<3;++mode) {
                unsigned before=g_pkg_release_calls;
                MockPkgRequest(NULL,rpkgs,3);
                MockPkgRequest(NULL,rpkgs+2,1); /* independent external owner */
                for (int k=0;k<3;++k) CHECK(ChaosRecordOwnedPkg(rpkgs[k]));
                game_state=HF_STATE_SHIP;
                ref_failures=0;
                g_mock_fail_read_addr=(uintptr_t)g_ref_slots;
                g_mock_fail_read_countdown=mode==1;
                OnMissionEnd(self,NULL,NULL);
                unsigned initial=(mode==1);
                CHECK(g_pkg_release_calls==before+initial && g_chaos_owned_pkg_count==3-initial);
                Tick(self,0.75f,NULL);
                CHECK(ref_failures==1 && g_pkg_release_calls==before+initial);
                if(mode!=2) {
                    g_probe_nested_end=g_ready_in_release=1;
                    g_mock_fail_read_addr=0;
                }
                Tick(self,0.25f,NULL);
                Seconds(7);
                if(mode==2) {
                    if (ref_failures!=9 || g_pkg_release_calls!=before || g_chaos_owned_pkg_count!=3u) ++bad_ship;
                } else if (g_pkg_release_calls!=before+3 || g_chaos_owned_pkg_count ||
                           g_probe_nested_end || g_ready_in_release || !ReadyPhase()) ++bad_ship;
                printf("PKG_SHIP mode=%d failed_reads=%u released=%u retained=%u\n",mode,ref_failures,
                       g_pkg_release_calls-before,g_chaos_owned_pkg_count);
                g_mock_fail_read_addr=0;
                g_mock_fail_read_countdown=-1;
                g_probe_nested_end=0;
                ResetMissionState();
                CHECK(!g_chaos_owned_pkg_count && g_pkg_release_calls==before+3);
                MockPkgRelease(NULL,rpkgs+2,1);
                CHECK(!g_pkg_double_free_errors);
            }
            game_state=state=HF_STATE_MISSION;
            printf("PKG_RETIRE stale_request=%u stale_release=%u recovery=%u\n",bad_request,bad_release,bad_ship);
            CHECK(!bad_request && !bad_release && !bad_ship);
        }

        /* Simulate a retained ledger. No room means no untracked request.
         * A subsequent retry after space returns takes and releases one ref. */
        {
            for (uint32_t i = 0; i < CHAOS_MAX_OWNED_PKGS; ++i)
                CHECK(ChaosRecordOwnedPkg(0x6699000000000001ULL + i));
            uint64_t extra = rpkgs[1];
            unsigned requests = g_pkg_request_calls, releases = g_pkg_release_calls;
            int req = 0, res = 0;
            CHECK(ChaosRecordOwnedPkg(g_chaos_owned_pkgs[0]));
            CHECK(!ChaosRecordOwnedPkg(extra));
            CHECK(!ChaosEnsureOwnedAuxBundle((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize,
                                             &extra, 1, &req, &res));
            CHECK(!req && !res && requests == g_pkg_request_calls && g_chaos_owned_pkg_count == CHAOS_MAX_OWNED_PKGS);
            /* Already evicted entries still cost a refmap lookup. Bound
             * that work, keep unrelated owners and retire all 384. */
            for (unsigned slice=1;slice<=CHAOS_MAX_OWNED_PKGS/CHAOS_RELEASE_SLICE;++slice) {
                ReleaseChaosOwnedPackages((uintptr_t)g_arena_game);
                CHECK(g_chaos_owned_pkg_count==384u-CHAOS_RELEASE_SLICE*slice);
                CHECK(g_pkg_release_calls==releases);
            }
            (void)ChaosEnsureOwnedAuxBundle((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize,
                                            &extra, 1, &req, &res);
            CHECK(req && g_chaos_owned_pkg_count == 1u && g_pkg_request_calls == requests + 1u);
            ReleaseChaosOwnedPackages((uintptr_t)g_arena_game);
            CHECK(g_pkg_release_calls == releases + 1u && !g_chaos_owned_pkg_count && !g_pkg_double_free_errors);
        }

        /* If the mission ends synchronously inside a package request, complete
         * that pair only. Neither the old bundle nor its ready bits survive. */
        {
            unsigned mismatches=0;
            const HfEventInfo start={.kind=HF_ON_MISSION_START};
            for (int when=1;when<=4;++when) {
                OnPlayerChange(self,&start,NULL);
                uint64_t ids[2]={0x6677889900100000ULL+when,0x6677889900200000ULL+when};
                int req=0,res=0;
                unsigned external=when==3;
                if (external) MockPkgRequest(NULL,ids,1);
                package_end_invalid=0;
                unsigned started=g_pkg_request_calls,returned=g_pkg_release_calls;
                uint32_t epoch=g_mission_epoch;
                CHECK(ReadyPhase() && !g_chaos_owned_pkg_count);
                package_end_when=when;
                int done=ChaosEnsureOwnedAuxBundle((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,
                                                    kArenaExeSize,ids,2,&req,&res);
                g_mock_fail_read_addr=0u;
                g_mock_fail_read_countdown=-1;
                unsigned refs=0;
                for (int j=0;j<256;j++) if(g_ref_slots[j].key==ids[0] || g_ref_slots[j].key==ids[1])
                    refs+=(unsigned)g_ref_slots[j].ref;
                printf("PKG_END when=%d requests=%u releases=%u refs=%u ledger=%u ready=%d/%d epoch_delta=%u\n",
                       when,g_pkg_request_calls-started,g_pkg_release_calls-returned,refs,
                       g_chaos_owned_pkg_count,req,res,g_mission_epoch-epoch);
                if (done || req || res || package_end_when || !ReadyPhase() || g_mission_epoch!=epoch+1 ||
                    g_pkg_request_calls!=started+1 || g_pkg_release_calls!=returned+(when!=4) ||
                    g_chaos_owned_pkg_count!=(when==4) || refs!=external+(when==4) ||
                    package_end_invalid || g_pkg_double_free_errors) ++mismatches;
                ReleaseChaosOwnedPackages((uintptr_t)g_arena_game);
                if (g_chaos_owned_pkg_count || g_pkg_release_calls!=returned+1) ++mismatches;
                if (external) {
                    for(int j=0;j<256;j++) if(g_ref_slots[j].key==ids[0] && g_ref_slots[j].ref!=1) ++mismatches;
                    MockPkgRelease(NULL,ids,1);
                }
            }
            /* The external references keep both packages resident even
             * after the idle callback has retired this mission's bundle. */
            OnPlayerChange(self,&start,NULL);
            MockPkgRequest(NULL,rpkgs,2);
            package_end_idle=1;
            int stale=ChaosEnsureOwnedAuxBundle((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,
                                                kArenaExeSize,rpkgs,2,&g_air_runs.eagle_pkg_requested,
                                                &g_air_runs.eagle_pkg_resident);
            printf("PKG_END idle=%d stale=%d/%d\n",stale,g_air_runs.eagle_pkg_requested,g_air_runs.eagle_pkg_resident);
            if (stale || package_end_idle || g_air_runs.eagle_pkg_requested || g_air_runs.eagle_pkg_resident ||
                g_chaos_owned_pkg_count) ++mismatches;
            MockPkgRelease(NULL,rpkgs,2);
            CHECK(!mismatches && !g_pkg_double_free_errors);

            /* No second bundle, foreign preload or ready bit from an old owner. */
            for (int lane=0;lane<2;++lane) {
                OnPlayerChange(self,&start,NULL);
                unsigned before=g_pkg_request_calls;
                package_end_when=2;
                if (!lane) ChaosWarmAirBundles((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,0);
                else PreloadForeignFactionPackages((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,
                                                   kArenaExeSize,1.0f,HF_STATE_MISSION);
                CHECK(!package_end_when && g_pkg_request_calls==before+1 && !g_chaos_owned_pkg_count);
                CHECK(!g_air_runs.eagle_pkg_requested && !g_air_runs.gunship_pkg_requested &&
                      !g_bot_smoke_requested && !g_native_breach_requested);
            }
            /* Nested stream entry cannot replace the outer owner, and even
             * the state refresh callback runs inside the reset gate. */
            for (int nested=0;nested<=1;++nested) {
                OnPlayerChange(self,&start,NULL);
                unsigned before=g_pkg_request_calls;
                uint32_t epoch=g_mission_epoch;
                package_end_invalid=reset_gate_open=0;
                reenter_state=1;
                package_end_when=nested?5:2;
                int asked=0,ready=0;
                int finished=ChaosEnsureOwnedAuxBundle((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,
                                                       kArenaExeSize,rpkgs,2,&asked,&ready);
                printf("PKG_GATE nested=%d requests=%u open=%d delta=%u invalid=%d\n",nested,
                       g_pkg_request_calls-before,reset_gate_open,g_mission_epoch-epoch,package_end_invalid);
                if (finished || asked || ready || reenter_state || reset_gate_open || package_end_invalid ||
                    package_end_when || package_request_active || package_end_pending || !ReadyPhase() ||
                    g_mission_epoch!=epoch+1 || g_pkg_request_calls!=before+1 || g_chaos_owned_pkg_count ||
                    g_pkg_double_free_errors) ++mismatches;
            }
            CHECK(!mismatches);
            /* State 4 alone cannot reopen a retired mission. */
            CHECK(g_mission_closed && !ChaosWorkOpen());
            OnPlayerChange(self,&start,NULL);
            /* A later independent load still succeeds. */
            int req=0,res=0;
            CHECK(ChaosEnsureOwnedAuxBundle((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,
                                            kArenaExeSize,rpkgs,2,&req,&res));
            CHECK(req && res && g_chaos_owned_pkg_count==2);
            ReleaseChaosOwnedPackages((uintptr_t)g_arena_game);
            CHECK(!g_chaos_owned_pkg_count && !g_pkg_double_free_errors);
        }

        /* (5c) Finding 7: HandleHostMigration (1 -> 0) zeroes g_atte without calling CallRemoveEntity */
        g_atte.active = 1;
        g_atte.entity = 44999u;
        unsigned rem_before_mig = g_remove_entity_calls;
        HandleHostMigration(1u, 0u);
        CHECK(g_atte.active == 0 && g_atte.entity == 0u && g_remove_entity_calls == rem_before_mig);

        /* (5d) Finding 1: OnSessionEnd (HF_EVENT_SESSION_END) sets PHASE_ENDED and calls ZERO game.dll functions! */
        CHECK(g_mock_on_session_end != NULL);
        MockPkgRequest(NULL, &rpkgs[0], 1u);
        ChaosRecordOwnedPkg(rpkgs[0]);
        g_atte.active = 1;
        g_atte.entity = 44998u;
        g_pkg_release_calls = 0u;
        unsigned rem_before_se = g_remove_entity_calls;
        g_mock_on_session_end(self, HF_EVENT_SESSION_END, NULL);
        CHECK(InterlockedCompareExchange(&g_phase, PHASE_ENDED, PHASE_ENDED) == PHASE_ENDED);
        CHECK(g_pkg_release_calls == 0u && g_remove_entity_calls == rem_before_se && g_chaos_owned_pkg_count == 1u);
        InterlockedExchange(&g_phase, PHASE_ACTIVE);
        ResetMissionState(); /* Game-thread cleanup releases cleanly */
        CHECK(g_chaos_owned_pkg_count == 0u && g_atte.active == 0);
    }

    g_d12_slot.state = 0;
    g_d12_slot.row12 = NULL;
    memset(g_arena_game + UK_CONTEXT_RVA, 0, 8u);
    free(mock_ctx);
    free(mock_lg);
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 5u);
    ResetMockCountersAndModState();
    subscriptions = ticks = 0u;
    CHECK(hellforge_mod_init(api, (HfMod*)&ownership_test_api) == 0);
}

static void TestD12RatioSnapshot(uintptr_t game, uint8_t* records)
{
    unsigned saved_role = role;
    role = HF_SESSION_HOST;
    g_native_faction = CHAOS_BOTS;
    g_d12_config_active = 1;
    uint64_t saved_alias = g_owned_alias.resources[0];
    g_owned_alias.resources[0] = CdAliasHash(kCdAliasNames[0]);
    uint64_t resources[] = {kCdAliasBases[0], g_owned_alias.resources[0], kCdAliasBases[1],
                            kCdAliasBases[2], CHAOS_ENTITY_DROPSHIP};
    for (unsigned i = 0; i < sizeof resources / sizeof resources[0]; ++i)
        memcpy(records + i * UK_EM_DESCRIPTOR_STRIDE, &resources[i], 8);
    ChaosRefreshEmSnapshot(game, 11.0);
    CHECK(ChaosCloneWarsD12Active() && g_em_snap.walking_family_valid && g_em_snap.em_cap == 4096);
    descriptor_checks38 = 0;
    UltrakillSyncMissionTheater(game, (uintptr_t)g_director_mem, .016f);
    printf("RATIO_CACHE slots=%u theater_classifications=%u\n", g_em_snap.em_cap, descriptor_checks38);
    CHECK(!descriptor_checks38);
    int cached[3], raw[3], deferred[3];
    CHECK(D12HostRatioView(cached, deferred) && cached[0] == 2 && cached[1] == 1 && cached[2] == 1);
    CHECK(!deferred[0] && !deferred[1] && !deferred[2]);
    g_tracker.reserved[CHAOS_BOTS] = 3;
    ChaosSpawnJob job = {.faction=CHAOS_BUGS};
    CHECK(ChaosSpawnQueuePush(&g_spawn_queue, &job));
    CHECK(D12HostRatioView(raw, deferred) && !memcmp(raw, cached, sizeof raw) && !descriptor_checks38);
    CHECK(deferred[0] == 3 && !deferred[1] && deferred[2] == 1);
    g_rosters_loaded[CHAOS_BOTS] = 0;
    CHECK(ResolveCuratedRosterForFaction(game, CHAOS_BOTS) && !g_em_snap.walking_family_valid);
    descriptor_checks38 = 0;
    CHECK(D12HostRatioView(raw, deferred) && !memcmp(raw, cached, sizeof raw));
    CHECK(descriptor_checks38 == g_em_snap.em_cap && deferred[0] == 3 && deferred[2] == 1);
    ChaosSpawnQueueReset(&g_spawn_queue);
    g_tracker.reserved[CHAOS_BOTS] = 0;
    g_owned_alias.resources[0] = saved_alias;
    g_em_snap.valid = 0;
    g_d12_config_active = 0;
    role = saved_role;
}

static void TestV052HellForge05RelocatedEmAndPools(HfApi* api)
{
    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT, 11u);
    ResetMockCountersAndModState();

    /* 1. Verify SDK 20 handshake */
    api->version = 20u;
    subscriptions = ticks = 0u;
    CHECK(hellforge_mod_init(api, (HfMod*)&ownership_test_api) == 0);

    /* 2. Verify Engine 0.1.58 physics pool values (0x10000 ragdoll_actors, 0x800 ragdolls) patch cleanly */
    uintptr_t gbase = (uintptr_t)g_arena_game;
    uint64_t zero_setup = 0ULL;
    memcpy(g_arena_game + UK_PHYSICS_SETUP_RVA, &zero_setup, sizeof zero_setup);
    for (unsigned i = 0; i < UK_PHYSICS_POOL_COUNT; ++i) {
        const UkPhysicsPoolPatch* p = &kUkPhysicsPools[i];
        memcpy(g_arena_game + p->rva, p->prefix, p->value_off);
        memcpy(g_arena_game + p->rva + p->value_off, &p->hf0158_val, 4u);
    }
    CHECK(UltrakillPatchPoolsWithOps(gbase, kArenaGameSize, MockRead, MockWrite) == 1);
    for (unsigned i = 0; i < UK_PHYSICS_POOL_COUNT; ++i) {
        const UkPhysicsPoolPatch* p = &kUkPhysicsPools[i];
        uint32_t after = 0u;
        memcpy(&after, g_arena_game + p->rva + p->value_off, 4u);
        CHECK(after == p->ultrakill_val);
    }

    CHECK(kUkPhysicsPools[3].ultrakill_val == 524288u);
    CHECK(kUkPhysicsPools[6].ultrakill_val == 524288u);
    CHECK(kUkPhysicsPools[0].ultrakill_val == 65536u);
    CHECK(kUkPhysicsPools[1].ultrakill_val == 2048u);
    for (unsigned failure = 0; failure < UK_PHYSICS_POOL_COUNT; ++failure) {
        for (unsigned scenario = 0; scenario < 3; ++scenario) {
            for (unsigned i = 0; i < UK_PHYSICS_POOL_COUNT; ++i) {
                const UkPhysicsPoolPatch* p = &kUkPhysicsPools[i];
                memcpy(g_arena_game + p->rva, p->prefix, p->value_off);
                memcpy(g_arena_game + p->rva + p->value_off, &p->hf0158_val, 4u);
            }
            const UkPhysicsPoolPatch* bad = &kUkPhysicsPools[failure];
            g_mock_write_calls_seen = 0;
            if (scenario == 0) g_arena_game[bad->rva] ^= 0xff;
            if (scenario == 1) g_mock_fail_write_countdown = (int)failure;
            if (scenario == 2) {
                g_mock_corrupt_readback_addr = gbase + bad->rva + bad->value_off;
                g_mock_corrupt_readback_once = 2;
            }
            CHECK(UltrakillPatchPoolsWithOps(gbase, kArenaGameSize, MockRead, MockWrite) == -1);
            if (scenario == 0) {
                CHECK(g_mock_write_calls_seen == 0);
                g_arena_game[bad->rva] ^= 0xff;
            }
            for (unsigned i = 0; i < UK_PHYSICS_POOL_COUNT; ++i) {
                const UkPhysicsPoolPatch* p = &kUkPhysicsPools[i];
                uint32_t after;
                memcpy(&after, g_arena_game + p->rva + p->value_off, 4u);
                CHECK(after == p->hf0158_val);
            }
            g_mock_fail_write_countdown = -1;
            g_mock_corrupt_readback_addr = 0;
            g_mock_corrupt_readback_once = 0;
        }
    }

    /* 3. Verify relocated 4,096-record EntityManager (negative & positive offsets), GwNav reserve scaling (3,228),
     *    and player avatar resolution at descriptor slot 3,000 (> 2,048). */
    uint8_t* big_block = (uint8_t*)calloc(1, 0x1200000u);
    CHECK(big_block != NULL);
    uint8_t* em_root = big_block + 0x100000u; /* records relocated at -0x80000 (-524,288, multiple of 24? align!) */
    int32_t neg_off = -((int32_t)(24 * 16384)); /* -393,216: exact multiple of 24 and 8 */
    uint8_t* reloc_recs = em_root + neg_off;
    void* p_em = em_root;
    memcpy(g_arena_game + CHAOS_ENTITIES_RVA, &p_em, 8u);
    uint32_t inv_ent = 0xFFFFFFFFu;
    memcpy(g_arena_game + UK_INVALID_ENTITY_RVA, &inv_ent, 4u);

    /* Populate the 4 SDK-20 moved-EntityManager witness sites */
    int32_t neg_off8 = neg_off / 8;
    uint32_t cap4096 = 4096u;
    uint8_t s_rec8[7] = {0x48u, 0x8Du, 0x80u, 0, 0, 0, 0};
    uint8_t s_rec1[7] = {0x49u, 0x8Du, 0x85u, 0, 0, 0, 0};
    uint8_t s_cnt1[7] = {0x8Bu, 0xD0u, 0xBAu, 0, 0, 0, 0};
    uint8_t s_cnt2[7] = {0xF3u, 0x00u, 0x3Du, 0, 0, 0, 0};
    memcpy(s_rec8 + 3u, &neg_off8, 4u);
    memcpy(s_rec1 + 3u, &neg_off, 4u);
    memcpy(s_cnt1 + 3u, &cap4096, 4u);
    memcpy(s_cnt2 + 3u, &cap4096, 4u);
    memcpy(g_arena_game + CD_EM_SITE_REC8_RVA, s_rec8, 7u);
    memcpy(g_arena_game + CD_EM_SITE_REC1_RVA, s_rec1, 7u);
    memcpy(g_arena_game + CD_EM_SITE_CNT1_RVA, s_cnt1, 7u);
    memcpy(g_arena_game + CD_EM_SITE_CNT2_RVA, s_cnt2, 7u);

    for (uint32_t i = 0; i < 4096u; ++i) {
        memcpy(reloc_recs + (size_t)i * 24u + 8u, &inv_ent, 4u);
    }
    for (uint32_t i = 0; i < 500u; ++i) {
        uint64_t r = 0x1111222233334444ULL;
        uint32_t e = 0x2000u + i;
        memcpy(reloc_recs + (size_t)i * 24u + 0u, &r, 8u);
        memcpy(reloc_recs + (size_t)i * 24u + 8u, &e, 4u);
    }
    /* Put living player avatar at descriptor slot 3,000 (> 2,048!) via 8,192-slot network map */
    uint8_t* net_buckets = (uint8_t*)calloc(8192u, 8u);
    CHECK(net_buckets != NULL);
    memset(net_buckets, 0xFF, 8192u * 8u);
    uint32_t net_id = 0x77u, slot3000 = 3000u, avatar_eid = 0x4242u;
    uint64_t av_res = 0x4D1C334D294DFA97ULL;
    memcpy(reloc_recs + (size_t)slot3000 * 24u + 0u, &av_res, 8u);
    memcpy(reloc_recs + (size_t)slot3000 * 24u + 8u, &avatar_eid, 4u);
    memcpy(reloc_recs + (size_t)slot3000 * 24u + 16u, &net_id, 4u);
    memcpy(net_buckets + (size_t)(net_id & 8191u) * 8u + 0u, &net_id, 4u);
    memcpy(net_buckets + (size_t)(net_id & 8191u) * 8u + 4u, &slot3000, 4u);
    uintptr_t nb_ptr = (uintptr_t)net_buckets;
    uint32_t nb_cap = 8192u, nb_empty = 0xFFFFFFFFu, nb_mult = 1u;
    memcpy(em_root + 0xF22EC8u + 0u, &nb_ptr, 8u);
    memcpy(em_root + 0xF22EC8u + 8u, &nb_cap, 4u);
    memcpy(em_root + 0xF22EC8u + 12u, &nb_empty, 4u);
    memcpy(em_root + 0xF22EC8u + 16u, &nb_mult, 4u);

    /* Configure PlayerManager slot 0 -> net_id 0x77 and TransformManager for avatar_eid */
    uintptr_t pm = 0, tm = 0, tm_buckets = 0, tm_rows = 0;
    memcpy(&pm, g_arena_game + CHAOS_PLAYERS_RVA, 8u);
    memcpy(&tm, g_arena_game + CHAOS_TRANSFORM_RVA, 8u);
    uint32_t pcnt = 1u, plife = 3u;
    memcpy((void*)(pm + 0x84u), &pcnt, 4u);
    memcpy((void*)(pm + 0x2E0u), &plife, 4u);
    memcpy((void*)(pm + 0x3A8u), &net_id, 4u);
    memcpy(&tm_buckets, (const void*)(tm + 0x40u), 8u);
    memcpy(&tm_rows, (const void*)(tm + 0x68u), 8u);
    uint32_t tm_cap = 0u, tm_mult = 0u, tm_idx = 0u;
    memcpy(&tm_cap, (const void*)(tm + 0x48u), 4u);
    memcpy(&tm_mult, (const void*)(tm + 0x50u), 4u);
    uint32_t bslot = (avatar_eid * tm_mult) & (tm_cap - 1u);
    memcpy((void*)(tm_buckets + (size_t)bslot * 8u + 0u), &avatar_eid, 4u);
    memcpy((void*)(tm_buckets + (size_t)bslot * 8u + 4u), &tm_idx, 4u);
    float av_pos[3] = {12.0f, -34.0f, 5.0f};
    memcpy((void*)(tm_rows + 0x2E0u), av_pos, 12u);
    g_avatar_controller_buckets[avatar_eid % 32u].k = avatar_eid;
    g_avatar_controller_buckets[avatar_eid % 32u].v = 0;

    memset(&g_em_snap, 0, sizeof g_em_snap);
    g_tracker.total_live = 0;
    ChaosRefreshEmSnapshot(gbase, 10.0);
    CHECK(g_em_snap.valid == 1);
    CHECK(g_em_snap.em_cap == 4096u);
    CHECK(g_em_snap.gwnav_reserve == 256u);
    CHECK(g_em_snap.live_slots == 501u);
    CHECK(g_em_snap.walking_ai_slots == 0u); /* Static props and avatar are not walking AI. */
    CHECK(g_em_snap.free_slots == 4096u - 501u);
    TestD12RatioSnapshot(gbase, reloc_recs);

    float out_pos[4][3] = {{0}};
    uint32_t out_av[4] = {0};
    int living = CollectLivingPlayers(gbase, out_pos, out_av);
    CHECK(living == 1 && out_av[0] == avatar_eid && fabsf(out_pos[0][0] - 12.0f) < 1e-3f);

    /* Life==3 also holds during pod descent: spawning avatars are not anchors. */
    uint32_t spawning = 0x00800000u;
    memcpy(g_avatar_controller_mem + 0x53D900u + 0xF8Cu, &spawning, 4);
    CHECK(CollectLivingPlayers(gbase, out_pos, out_av) == 0);
    spawning = 0;
    memcpy(g_avatar_controller_mem + 0x53D900u + 0xF8Cu, &spawning, 4);
    CHECK(CollectLivingPlayers(gbase, out_pos, out_av) == 1);
    uintptr_t absent_controller = 0;
    memcpy(g_arena_game + 0x3326D20u, &absent_controller, 8);
    CHECK(CollectLivingPlayers(gbase, out_pos, out_av) == 0);
    absent_controller = (uintptr_t)g_avatar_controller_mem;
    memcpy(g_arena_game + 0x3326D20u, &absent_controller, 8);
    g_avatar_controller_buckets[avatar_eid % 32u].v = 64;
    CHECK(CollectLivingPlayers(gbase, out_pos, out_av) == 0);
    g_avatar_controller_buckets[avatar_eid % 32u].v = 0;

    memset(g_arena_game + CD_EM_SITE_REC8_RVA, 0, 7u);
    memset(g_arena_game + CD_EM_SITE_REC1_RVA, 0, 7u);
    memset(g_arena_game + CD_EM_SITE_CNT1_RVA, 0, 7u);
    memset(g_arena_game + CD_EM_SITE_CNT2_RVA, 0, 7u);
    api->version = 20u;
    free(net_buckets);
    free(big_block);
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 5u);
    ResetMockCountersAndModState();
    subscriptions = ticks = 0u;
    CHECK(hellforge_mod_init(api, (HfMod*)&ownership_test_api) == 0);
}

static void TestMixedPlayerSpawnEligibility(void)
{
    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT, 12u);
    ResetMockCountersAndModState();
    uint32_t count = 2, life = 3, network = 2, avatar = 202;
    memcpy(g_pm_mem + 0x84u, &count, 4);
    memcpy(g_pm_mem + 0x2E0u + 0x38u, &life, 4);
    memcpy(g_pm_mem + 0x3A8u + 0x20u, &network, 4);
    g_em_net_buckets[network % 32u].k = network;
    g_em_net_buckets[network % 32u].v = 1;
    memcpy(g_emgr_mem + 0xF32F20u + 24u, &avatar, 4);
    g_tm_buckets[avatar % 32u].k = avatar;
    g_tm_buckets[avatar % 32u].v = 1;
    float position[3] = {300.0f, 200.0f, 10.0f};
    memcpy(g_tm_data[1] + 0x2E0u, position, 12);
    g_avatar_controller_buckets[avatar % 32u].k = avatar;
    g_avatar_controller_buckets[avatar % 32u].v = 1;
    memcpy(g_avatar_controller_mem + 0x6Cu, &count, 4);
    float positions[4][3]; uint32_t avatars[4];
    uint32_t spawning = 0x00800000u, ready = 0;
    memcpy(g_avatar_controller_mem + 0x53D900u + 0xF8Cu, &spawning, 4);
    CHECK(CollectLivingPlayers((uintptr_t)g_arena_game, positions, avatars) == 1 && avatars[0] == avatar);
    memcpy(g_avatar_controller_mem + 0x53D900u + 0xF8Cu, &ready, 4);
    CHECK(CollectLivingPlayers((uintptr_t)g_arena_game, positions, avatars) == 2);
    memcpy(g_avatar_controller_mem + 0x53D900u + 0x1238u + 0xF8Cu, &spawning, 4);
    CHECK(CollectLivingPlayers((uintptr_t)g_arena_game, positions, avatars) == 1 && avatars[0] == 101u);
    memcpy(g_avatar_controller_mem + 0x53D900u + 0xF8Cu, &spawning, 4);
    CHECK(CollectLivingPlayers((uintptr_t)g_arena_game, positions, avatars) == 0);
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 5u);
    ResetMockCountersAndModState();
}

static void TestCityScratchReservation(void)
{
    uintptr_t base = (uintptr_t)g_arena_exe;
    uint8_t* code = g_arena_exe + UK_SCRATCH_RESERVE_RVA;
    memcpy(code, kUkScratchReservePin, sizeof kUkScratchReservePin);
    CHECK(UltrakillPatchScratchWithOps(base, kArenaExeSize, MockRead, MockWrite) == 1);
    uint32_t value = 0;
    memcpy(&value, code + 1, 4);
    CHECK(value == 512u * 1024u * 1024u);
    g_mock_write_calls_seen = 0;
    CHECK(UltrakillPatchScratchWithOps(base, kArenaExeSize, MockRead, MockWrite) == 1);
    CHECK(g_mock_write_calls_seen == 0);
    for (unsigned i = 0; i < sizeof kUkScratchReservePin; ++i) {
        memcpy(code, kUkScratchReservePin, sizeof kUkScratchReservePin);
        code[i] ^= 0xff;
        g_mock_write_calls_seen = 0;
        CHECK(UltrakillPatchScratchWithOps(base, kArenaExeSize, MockRead, MockWrite) == -1);
        CHECK(g_mock_write_calls_seen == 0);
    }
    memcpy(code, kUkScratchReservePin, sizeof kUkScratchReservePin);
    CHECK(UltrakillPatchScratchWithOps(base, UK_SCRATCH_RESERVE_RVA + 36, MockRead, MockWrite) == -1);
    for (unsigned failure = 0; failure < 2; ++failure) {
        if (failure == 0) g_mock_fail_write_countdown = 0;
        else {
            g_mock_corrupt_readback_addr = base + UK_SCRATCH_RESERVE_RVA + 1;
            g_mock_corrupt_readback_once = 2;
        }
        CHECK(UltrakillPatchScratchWithOps(base, kArenaExeSize, MockRead, MockWrite) == -1);
        CHECK(memcmp(code, kUkScratchReservePin, sizeof kUkScratchReservePin) == 0);
        g_mock_fail_write_countdown = -1;
        g_mock_corrupt_readback_addr = 0;
        g_mock_corrupt_readback_once = 0;
    }
}

enum { LIST_PLAIN, LIST_NESTED, LIST_REBUILD, LIST_ADOPT, LIST_OTHER };
static int list_mode;
static uint64_t list_other[UK_NETWORK_LIST_MAP_SLOTS];
static unsigned list_destructors;
static uintptr_t list_replacement;
static uintptr_t ListTable(uint8_t* q)
{
    uintptr_t p = 0;
    memcpy(&p, q+UK_NETWORK_LIST_MAP, sizeof p);
    return p;
}
static uintptr_t ListCtor(void* queue)
{
    uint8_t* q = queue;
    uintptr_t table = (uintptr_t)q+0x3020u;
    const uint32_t meta[] = {4096u, 0x7FFFu, 2u};
    memset(q, 0, 0xB038u);
    memcpy(q+UK_NETWORK_LIST_MAP, &table, sizeof table);
    memcpy(q+UK_NETWORK_LIST_MAP+8, meta, sizeof meta);
    if (list_mode == LIST_ADOPT) {
        CHECK(EnsureNetworkList(q, "fixture"));
        list_replacement = ListTable(q);
    }
    return 41;
}
static uintptr_t ListDtor(void* queue)
{
    ++list_destructors;
    int mode = list_mode;
    list_mode = LIST_PLAIN;
    if (mode == LIST_NESTED) CHECK(DestroyNetworkList(queue) == 42);
    if (mode == LIST_REBUILD) {
        CHECK(InitializeNetworkList(queue) == 41);
        list_replacement = ListTable(queue);
    }
    if (mode == LIST_OTHER) {
        uintptr_t other = (uintptr_t)list_other;
        memcpy((uint8_t*)queue+UK_NETWORK_LIST_MAP, &other, sizeof other);
    }
    return 42;
}
static void TestNetworkListOwnership(void)
{
    uint8_t* a = calloc(1, 0xB038u);
    uint8_t* b = calloc(1, 0xB038u);
    CHECK(a && b);
    list_recording = 1;
    g_network_list_ctor = ListCtor;
    g_network_list_dtor = ListDtor;
    g_network_list_ready = 1;
    CHECK(InitializeNetworkList(a) == 41);
    uintptr_t first = ListTable(a);
    memcpy(b, a, 0xB038u);
    CHECK(DestroyNetworkList(b) == 42);
    int alias_ok = !list_released[0] && !list_unknown && ListTable(b) == first;
    list_mode = LIST_NESTED;
    CHECK(DestroyNetworkList(a) == 42);
    int nested_ok = list_destructors == 3 && list_released[0] == 1 &&
                    ListTable(a) == (uintptr_t)a+0x3020u;
    CHECK(InitializeNetworkList(a) == 41);
    list_mode = LIST_REBUILD;
    CHECK(DestroyNetworkList(a) == 42);
    int rebuilt_ok = ListTable(a) == list_replacement && list_released[1] == 1 && !list_released[2];
    CHECK(DestroyNetworkList(a) == 42);
    list_mode = LIST_ADOPT;
    CHECK(InitializeNetworkList(b) == 41);
    int adopted_ok = ListTable(b) == list_replacement;
    CHECK(DestroyNetworkList(b) == 42);
    CHECK(InitializeNetworkList(a) == 41);
    CHECK(InitializeNetworkList(a) == 41);
    CHECK(DestroyNetworkList(a) == 42);
    CHECK(InitializeNetworkList(a) == 41 && InitializeNetworkList(b) == 41);
    uintptr_t live = ListTable(b);
    list_mode = LIST_OTHER;
    CHECK(DestroyNetworkList(a) == 42);
    int other_ok = ListTable(a) == (uintptr_t)list_other && ListTable(b) == live;
    uintptr_t other = (uintptr_t)list_other;
    uint32_t slots = UK_NETWORK_LIST_MAP_SLOTS;
    memcpy(a+UK_NETWORK_LIST_MAP, &other, sizeof other);
    memcpy(a+UK_NETWORK_LIST_MAP+8, &slots, sizeof slots);
    CHECK(DestroyNetworkList(a) == 42);
    other_ok &= ListTable(a) == other && !list_unknown && ListTable(b) == live;
    CHECK(DestroyNetworkList(b) == 42);
    CHECK(ListCtor(b) == 41);
    uint32_t invalid = 2049;
    memcpy(b+0x18, &invalid, sizeof invalid);
    CHECK(!EnsureNetworkList(b, "fixture") && ListTable(b) == (uintptr_t)b+0x3020u);
    CHECK(DestroyNetworkList(b) == 42);

    /* Distinct queues prevent a later constructor at the same address
     * from masking an orphan left by a previous destruction. */
    enum { RETIRED = 24 };
    uint8_t* retired = calloc(RETIRED, 0xB038u);
    CHECK(retired && InitializeNetworkList(b) == 41);
    const unsigned b_owner = list_allocated - 1;
    live = ListTable(b);
    unsigned unclaimed[4] = {0}, altered = 0;
    for (unsigned n = 0; n < RETIRED; ++n) {
        uint8_t* q = retired + n * 0xB038u;
        CHECK(InitializeNetworkList(q) == 41);
        unsigned owner = list_allocated - 1;
        unsigned kind = n % 4;
        uintptr_t replacement = kind == 0 ? other : live;
        uint32_t expected = kind < 2 ? UK_NETWORK_LIST_MAP_SLOTS : kind == 2 ? 0u : 4096u;
        if (kind < 2) memcpy(q+UK_NETWORK_LIST_MAP, &replacement, sizeof replacement);
        else memcpy(q+UK_NETWORK_LIST_MAP+8, &expected, sizeof expected);
        CHECK(DestroyNetworkList(q) == 42);
        if (list_released[owner] != 1) ++unclaimed[kind];
        uint32_t observed = 0;
        memcpy(&observed, q+UK_NETWORK_LIST_MAP+8, sizeof observed);
        if (ListTable(q) != (kind < 2 ? replacement : (uintptr_t)q+0x3020u) ||
            observed != expected || ListTable(b) != live || list_released[b_owner]) ++altered;
    }
    CHECK(DestroyNetworkList(b) == 42 && list_released[b_owner] == 1);
    printf("list ownership missed foreign=%u borrowed=%u zero=%u native=%u incorrect_fields=%u pending=%d\n",
           unclaimed[0], unclaimed[1], unclaimed[2], unclaimed[3], altered, g_network_owners != NULL);
    free(retired);
    list_recording = 0;
    unsigned releases_bad = 0;
    for (unsigned i = 0; i < list_allocated; ++i) {
        if (list_released[i] != 1) ++releases_bad;
        HeapFree(GetProcessHeap(), 0, list_allocations[i]);
    }
    printf("list ownership alias=%d nested=%d rebuilt=%d adopted=%d other=%d bad_releases=%u unknown=%u\n",
           alias_ok, nested_ok, rebuilt_ok, adopted_ok, other_ok, releases_bad, list_unknown);
    CHECK(alias_ok && nested_ok && rebuilt_ok && adopted_ok && other_ok && !releases_bad && !list_unknown);
    CHECK(!altered && !g_network_owners);
    g_network_list_ready = 0;
    g_network_list_ctor = g_network_list_dtor = NULL;
    free(a);
    free(b);
}

static void TestNetworkListExpansion(void)
{
    uintptr_t base = (uintptr_t)g_arena_game;
    memcpy(g_arena_game+UK_NETWORK_LIST_COMPONENTS, kUkNetworkListComponentsPin, sizeof kUkNetworkListComponentsPin);
    CHECK(UkNetworkListFunctionPinned(base, kArenaGameSize, UK_NETWORK_LIST_COMPONENTS,
          kUkNetworkListComponentsPin, sizeof kUkNetworkListComponentsPin, MockRead));
    CHECK(!UkNetworkListFunctionPinned(base, UK_NETWORK_LIST_COMPONENTS+sizeof kUkNetworkListComponentsPin-1,
          UK_NETWORK_LIST_COMPONENTS, kUkNetworkListComponentsPin, sizeof kUkNetworkListComponentsPin, MockRead));
    g_arena_game[UK_NETWORK_LIST_COMPONENTS+sizeof kUkNetworkListComponentsPin-1] ^= 1;
    CHECK(!UkNetworkListFunctionPinned(base, kArenaGameSize, UK_NETWORK_LIST_COMPONENTS,
          kUkNetworkListComponentsPin, sizeof kUkNetworkListComponentsPin, MockRead));
    g_arena_game[UK_NETWORK_LIST_COMPONENTS+sizeof kUkNetworkListComponentsPin-1] ^= 1;
    for (size_t i = 0; i < UK_NETWORK_LIST_SITES; ++i) {
        const UkNetworkListSite* s = &kUkNetworkListSites[i];
        memcpy(g_arena_game+s->rva, s->code, s->length);
    }
    CHECK(UkNetworkListPinned(base, kArenaGameSize, MockRead));
    CHECK(!UkNetworkListPinned(base, 1, MockRead));
    for (size_t i = 0; i < UK_NETWORK_LIST_SITES; ++i) {
        const UkNetworkListSite* s = &kUkNetworkListSites[i];
        g_arena_game[s->rva] ^= 1;
        g_mock_write_calls_seen = 0;
        CHECK(UkNetworkListPatch(base, kArenaGameSize, MockRead, MockWrite) == -1);
        CHECK(g_mock_write_calls_seen == 0);
        g_arena_game[s->rva] ^= 1;
    }
    const int failures[] = {0, (int)UK_NETWORK_LIST_SITES/2, (int)UK_NETWORK_LIST_SITES-1};
    for (size_t i = 0; i < sizeof failures/sizeof failures[0]; ++i) {
        g_mock_fail_write_countdown = failures[i];
        CHECK(UkNetworkListPatch(base, kArenaGameSize, MockRead, MockWrite) == -1);
        CHECK(UkNetworkListPinned(base, kArenaGameSize, MockRead));
    }
    g_mock_fail_write_countdown = -1;
    CHECK(UkNetworkListPatch(base, kArenaGameSize, MockRead, MockWrite) == 1);
    for (size_t i = 0; i < UK_NETWORK_LIST_SITES; ++i) {
        const UkNetworkListSite* s = &kUkNetworkListSites[i];
        uint32_t value = 0;
        memcpy(&value, g_arena_game+s->rva+s->offset, 4);
        CHECK(value == s->wanted);
    }
    CHECK(UkNetworkListRestore(base, UK_NETWORK_LIST_SITES, MockRead, MockWrite) == 1);
    CHECK(UkNetworkListPinned(base, kArenaGameSize, MockRead));

    uint8_t* queue = malloc(0xB038u+16u);
    uint64_t* table = malloc(UK_NETWORK_LIST_MAP_SLOTS*sizeof *table);
    CHECK(queue && table);
    memset(queue, 0xA5, 0xB038u+16u);
    UkNetworkListInitialize(queue, table);
    uintptr_t table_at = 0;
    memcpy(&table_at, queue+UK_NETWORK_LIST_MAP, sizeof table_at);
    CHECK(table_at == (uintptr_t)table);
    CHECK(queue[UK_NETWORK_LIST_FLAGS] == 0 && queue[UK_NETWORK_LIST_FLAGS+1] == 0);
    CHECK(queue[0xB02C] == 0xA5 && queue[0xB030] == 0xA5); /* native sentinel and multiplier preserved */
    /* Regression: appending entry 2048 used to overwrite flag A[0], while
     * writing flag B[2048] overwrote the batching flag and later hash keys. */
    queue[UK_NETWORK_LIST_FLAGS] = 1;
    for (uint32_t i = 0; i < UK_NETWORK_LIST_CAPACITY; ++i) {
        uint32_t id = i+300u;
        memcpy(queue+0x1Cu+4u*i, &id, 4);
        queue[UK_NETWORK_LIST_FLAG_A+i] = (uint8_t)(i%2u);
        queue[UK_NETWORK_LIST_FLAG_B+i] = (uint8_t)((i+1u)%2u);
    }
    for (uint32_t i = 0; i < UK_NETWORK_LIST_CAPACITY; ++i) {
        uint32_t id = 0;
        memcpy(&id, queue+0x1Cu+4u*i, 4);
        CHECK(id == i+300u);
        CHECK(queue[UK_NETWORK_LIST_FLAG_A+i] == i%2u);
        CHECK(queue[UK_NETWORK_LIST_FLAG_B+i] == (i+1u)%2u);
    }
    CHECK(queue[UK_NETWORK_LIST_FLAGS] == 1 && queue[UK_NETWORK_LIST_FLAGS+1] == 0);
    for (uint32_t i = 0; i < UK_NETWORK_LIST_MAP_SLOTS; ++i) CHECK(table[i] == 0x7FFFu);
    for (unsigned i = 0; i < 16; ++i) CHECK(queue[0xB038u+i] == 0xA5);
    memset(queue, 0, 0xB038u);
    const uint32_t original_ids[] = {0, 4096, 8192, 12}; /* deliberate hash collisions */
    uint32_t count = 4, slots = 4096, empty = 0x7FFF, multiplier = 2;
    uintptr_t inline_table = (uintptr_t)queue+0x3020u;
    memcpy(queue+0x18, &count, 4);
    memcpy(queue+0x1C, original_ids, sizeof original_ids);
    memcpy(queue+UK_NETWORK_LIST_MAP, &inline_table, sizeof inline_table);
    memcpy(queue+UK_NETWORK_LIST_MAP+8, &slots, 4);
    memcpy(queue+UK_NETWORK_LIST_MAP+12, &empty, 4);
    memcpy(queue+UK_NETWORK_LIST_MAP+16, &multiplier, 4);
    queue[UK_NETWORK_LIST_FLAGS] = 1;
    queue[UK_NETWORK_LIST_FLAG_A] = 1;
    uint8_t* before = malloc(0xB038u);
    CHECK(before != NULL);
    memcpy(before, queue, 0xB038u);
    CHECK(UkNetworkListAdopt(queue, table));
    CHECK((uint32_t)table[0] == 0 && (uint32_t)(table[0] >> 32) == 0);
    CHECK((uint32_t)table[1] == 4096 && (uint32_t)(table[1] >> 32) == 1);
    CHECK((uint32_t)table[2] == 8192 && (uint32_t)(table[2] >> 32) == 2);
    CHECK((uint32_t)table[24] == 12 && (uint32_t)(table[24] >> 32) == 3);
    CHECK(memcmp(queue, before, UK_NETWORK_LIST_MAP) == 0); /* ids, count, flags unchanged */
    CHECK(memcmp(queue+UK_NETWORK_LIST_MAP+12, before+UK_NETWORK_LIST_MAP+12, 12) == 0);
    memcpy(queue, before, 0xB038u);
    uint32_t duplicate = 0;
    memcpy(queue+0x20, &duplicate, 4);
    memcpy(before, queue, 0xB038u);
    CHECK(!UkNetworkListAdopt(queue, table));
    CHECK(memcmp(queue, before, 0xB038u) == 0);
    count = 2049;
    memcpy(queue+0x18, &count, 4);
    memcpy(before, queue, 0xB038u);
    CHECK(!UkNetworkListAdopt(queue, table));
    CHECK(memcmp(queue, before, 0xB038u) == 0);
    free(before);
    free(table);
    free(queue);
}

static void TestNetworkStateAvailability(void)
{
    uint8_t data = 0;
    UkNetworkState state = {&data, 123, 456};
    CHECK(sizeof state == 16);
    CHECK(UkNetworkStateResult(1, &state) == 1);
    CHECK(UkNetworkStateResult(0, &state) == 0);
    CHECK(UkNetworkStateResult(7, &state) == 7);
    CHECK(state.buffer == &data && state.type == 123 && state.metadata == 456);
    state.buffer = NULL;
    CHECK(UkNetworkStateResult(1, &state) == 0);
    CHECK(UkNetworkStateResult(0, &state) == 0);
    CHECK(state.type == 123 && state.metadata == 456);
    uint8_t* code = g_arena_exe + UK_NETWORK_READ_RVA;
    memcpy(code, kUkNetworkReadPin, sizeof kUkNetworkReadPin);
    CHECK(UkNetworkReadPinned((uintptr_t)g_arena_exe, kArenaExeSize, MockRead));
    CHECK(!UkNetworkReadPinned((uintptr_t)g_arena_exe, UK_NETWORK_READ_RVA + 31, MockRead));
    for (unsigned i = 0; i < sizeof kUkNetworkReadPin; ++i) {
        code[i] ^= 0xff;
        CHECK(!UkNetworkReadPinned((uintptr_t)g_arena_exe, kArenaExeSize, MockRead));
        code[i] ^= 0xff;
    }
}

static unsigned ray_calls;
static const float *ray_origin, *ray_direction;
static float ray_length;
static uint32_t RayProbe(uint32_t world, const float* origin, const float* direction,
    float length, uint32_t filter, void* hits, uint32_t capacity)
{
    ++ray_calls;
    CHECK(world == 0x80000011u && filter == 4349600 && capacity == 1);
    CHECK(origin == ray_origin && direction == ray_direction && length == ray_length);
    uint32_t hit = 123;
    memcpy(hits, &hit, sizeof hit);
    return 7; /* Preserve native return value, including counts above capacity. */
}

static unsigned tree_calls;
static void* tree_args[6];
static void TreeProbe(void* shape, void* a2, const void* query, void* a4, void* a5, void* collector)
{
    ++tree_calls;
    CHECK(shape == tree_args[0] && a2 == tree_args[1] && query == tree_args[2]);
    CHECK(a4 == tree_args[3] && a5 == tree_args[4] && collector == tree_args[5]);
    *(unsigned*)collector = 42;
}

static void TestInternalTreeQuery(void)
{
    float query[24] = {0};
    unsigned collector = 99;
    tree_args[0] = query+1; tree_args[1] = query+2; tree_args[2] = query;
    tree_args[3] = query+3; tree_args[4] = query+4; tree_args[5] = &collector;
    query[12] = -7.0899496f; query[13] = -1.0079781f; query[14] = 4.2190266f;
    query[16] = 1; query[20] = 1; query[21] = INFINITY; query[22] = -INFINITY;
    /* Axis-aligned rays legitimately have infinite inverse components. */
    UkTreeQueryChecked(TreeProbe, tree_args[0], tree_args[1], query, tree_args[3], tree_args[4], &collector);
    CHECK(tree_calls == 1 && collector == 42);
    collector = 99;
    for (unsigned field = 0; field < 3; ++field) for (unsigned axis = 0; axis < 3; ++axis) {
        unsigned index = 12+4*field+axis;
        float saved = query[index];
        query[index] = NAN;
        CHECK(UkTreeQueryInvalid(query) == (1u << (3*field+axis)));
        UkTreeQueryChecked(TreeProbe, tree_args[0], tree_args[1], query, tree_args[3], tree_args[4], &collector);
        CHECK(tree_calls == 1 && collector == 99);
        if (field < 2) {
            query[index] = INFINITY;
            CHECK(UkTreeQueryInvalid(query));
            query[index] = -INFINITY;
            CHECK(UkTreeQueryInvalid(query));
        }
        query[index] = saved;
    }
    /* Run 34's preserved inverse vectors, not packed integer fields. */
    query[20] = query[21] = query[22] = NAN;
    CHECK(UkTreeQueryInvalid(query) == 0x1c0u);
    UkTreeQueryChecked(TreeProbe, tree_args[0], tree_args[1], query, tree_args[3], tree_args[4], &collector);
    UkTreeQueryChecked(TreeProbe, tree_args[0], tree_args[1], NULL, tree_args[3], tree_args[4], &collector);
    CHECK(tree_calls == 1 && collector == 99);
    uintptr_t base = (uintptr_t)g_arena_exe;
    memcpy(g_arena_exe+UK_TREE_QUERY_RVA, kUkTreeQueryPin, sizeof kUkTreeQueryPin);
    CHECK(UkNetworkListFunctionPinned(base, kArenaExeSize, UK_TREE_QUERY_RVA, kUkTreeQueryPin, sizeof kUkTreeQueryPin, MockRead));
    g_arena_exe[UK_TREE_QUERY_RVA+sizeof kUkTreeQueryPin-1] ^= 1;
    CHECK(!UkNetworkListFunctionPinned(base, kArenaExeSize, UK_TREE_QUERY_RVA, kUkTreeQueryPin, sizeof kUkTreeQueryPin, MockRead));
}

#include "ray_window64.inc"
static void TestNonFiniteRayBoundary(void)
{
    float origin[3] = {13.4287958f, -176.0296631f, 2};
    float direction[3] = {-0.0f, -0.0f, -1};
    float bad[3] = {NAN, INFINITY, -INFINITY};
    uint32_t crash_bits = 0xfffffffeu;
    memcpy(&bad[0], &crash_bits, sizeof crash_bits);
    ray_origin = origin; ray_direction = direction; ray_length = 17;
    uint32_t hit = 99;
    CHECK(UkRaycastChecked(RayProbe, 0x80000011u, origin, direction, ray_length, 4349600, &hit, 1) == 7);
    CHECK(ray_calls == 1 && hit == 123);
    ray_calls = 0; hit = 99;
    for (unsigned b = 0; b < 3; ++b) {
        for (unsigned component = 0; component < 7; ++component) {
            float* value = component < 3 ? &origin[component] : component < 6 ? &direction[component-3] : &ray_length;
            float saved = *value; *value = bad[b];
            CHECK(UkRaycastChecked(RayProbe, 0x80000011u, origin, direction, ray_length, 4349600, &hit, 1) == 0);
            CHECK(ray_calls == 0 && hit == 99);
            *value = saved;
        }
    }
    CHECK(UkRaycastChecked(RayProbe, 0, NULL, direction, 1, 0, &hit, 1) == 0);
    CHECK(UkRaycastChecked(RayProbe, 0, origin, NULL, 1, 0, &hit, 1) == 0);
    CHECK(ray_calls == 0 && hit == 99);
    /* Finite zero/negative lengths retain native semantics. */
    for (int length = -1; length <= 0; ++length) {
        ray_length = (float)length;
        CHECK(UkRaycastChecked(RayProbe, 0x80000011u, origin, direction, ray_length, 4349600, &hit, 1) == 7);
    }
    const uint8_t* pins[] = {kUkRaycastPin, kUkRayEnqueuePin, kUkSensorPositionPin, kUkUnitAlivePin, kUkUnitNodeCountPin};
    const size_t sizes[] = {sizeof kUkRaycastPin, sizeof kUkRayEnqueuePin, sizeof kUkSensorPositionPin, sizeof kUkUnitAlivePin, sizeof kUkUnitNodeCountPin};
    for (unsigned p = 0; p < sizeof pins/sizeof pins[0]; ++p) {
        uint8_t* code = g_arena_exe + UK_RAYCAST_RVA;
        memcpy(code, pins[p], sizes[p]);
        CHECK(UkRayCodePinned((uintptr_t)g_arena_exe, kArenaExeSize, UK_RAYCAST_RVA, pins[p], sizes[p], MockRead));
        CHECK(!UkRayCodePinned((uintptr_t)g_arena_exe, UK_RAYCAST_RVA+sizes[p]-1, UK_RAYCAST_RVA, pins[p], sizes[p], MockRead));
        CHECK(!UkRayCodePinned((uintptr_t)g_arena_exe, 1, UK_RAYCAST_RVA, pins[p], sizes[p], MockRead));
        CHECK(!UkRayCodePinned(0, kArenaExeSize, UK_RAYCAST_RVA, pins[p], sizes[p], MockRead));
        CHECK(!UkRayCodePinned((uintptr_t)g_arena_exe, kArenaExeSize, UK_RAYCAST_RVA, pins[p], sizes[p], NULL));
        for (size_t i = 0; i < sizes[p]; ++i) {
            code[i] ^= 0xff;
            CHECK(!UkRayCodePinned((uintptr_t)g_arena_exe, kArenaExeSize, UK_RAYCAST_RVA, pins[p], sizes[p], MockRead));
            code[i] ^= 0xff;
        }
    }
}

static int32_t sensor_expected_node;
static unsigned sensor_position_calls;
static const float sensor_position_result[3] = {13.5f, -176.0f, 2.0f};
static const float* SensorPositionProbe(uint32_t unit, int32_t node)
{
    CHECK(unit == 4214146u && node == sensor_expected_node);
    ++sensor_position_calls;
    return sensor_position_result;
}

static void TestSensorNodeBounds(void)
{
    sensor_position_calls = 0;
    sensor_expected_node = 0;
    CHECK(UkSensorPositionChecked(SensorPositionProbe, 4214146u, -1, 1, 1) == sensor_position_result);
    CHECK(UkSensorPositionChecked(SensorPositionProbe, 4214146u, INT32_MIN, 1, 1) == sensor_position_result);
    CHECK(UkSensorPositionChecked(SensorPositionProbe, 4214146u, 1, 1, 1) == sensor_position_result);
    CHECK(UkSensorPositionChecked(SensorPositionProbe, 4214146u, INT32_MAX, 1, 1) == sensor_position_result);
    CHECK(UkSensorPositionChecked(SensorPositionProbe, 4214146u, 0, 1, 1) == sensor_position_result);
    sensor_expected_node = 17;
    CHECK(UkSensorPositionChecked(SensorPositionProbe, 4214146u, 17, 1, 18) == sensor_position_result);
    CHECK(sensor_position_calls == 6);
    const float direction[3] = {0, 0, -1};
    uint32_t untouched = 99;
    const float* unavailable = UkSensorPositionChecked(SensorPositionProbe, 4214146u, 17, 0, 18);
    CHECK(sensor_position_calls == 6 && UkRayInvalid(unavailable, direction, 1) == 7);
    CHECK(UkRaycastChecked(NULL, 0, unavailable, direction, 1, 0, &untouched, 1) == 0);
    CHECK(untouched == 99);
    unavailable = UkSensorPositionChecked(SensorPositionProbe, 4214146u, 0, 1, 0);
    CHECK(sensor_position_calls == 6 && UkRayInvalid(unavailable, direction, 1) == 7);

    /* Live Run 1 + 0.5.22 P2: 256-slot open-addressed linear-probe table logs each unique unit
     * strictly ONCE per mission (no colliding-slot overwrite, no >= 1024 repeat log, bounded at 256). */
    volatile LONG seen[UK_SENSOR_SEEN_SLOTS] = {0};
    volatile LONG uniq = 0;
    unsigned logged = 0;
    for (unsigned obs = 1; obs <= 5000u; ++obs) logged += (unsigned)UkSensorShouldLogUnit(seen, &uniq, 4216784u);
    CHECK(logged == 1u && uniq == 1);
    uint32_t bucket0 = ((4216784u * 0x9E3779B1u) >> 24) & (UK_SENSOR_SEEN_SLOTS - 1u);
    uint32_t u_collide = 0u;
    for (uint32_t cand = 4216785u; ; ++cand) {
        if ((((cand * 0x9E3779B1u) >> 24) & (UK_SENSOR_SEEN_SLOTS - 1u)) == bucket0) {
            u_collide = cand;
            break;
        }
    }
    CHECK(UkSensorShouldLogUnit(seen, &uniq, u_collide) == 1 && uniq == 2);
    CHECK(UkSensorShouldLogUnit(seen, &uniq, 4216784u) == 0);
    CHECK(UkSensorShouldLogUnit(seen, &uniq, u_collide) == 0);
    for (uint32_t fill = 1u; uniq < (LONG)UK_SENSOR_SEEN_SLOTS; ++fill) {
        (void)UkSensorShouldLogUnit(seen, &uniq, 900000u + fill);
    }
    CHECK(uniq == (LONG)UK_SENSOR_SEEN_SLOTS);
    CHECK(UkSensorShouldLogUnit(seen, &uniq, 999999u) == 0 && uniq == (LONG)UK_SENSOR_SEEN_SLOTS);
}

static void TestV231PlaytestDeliverables(HfApi* api)
{
    /* 1. Items #2 & #3: Custom Vulture Droid entity (0x7da414fb24e482db) + 3 slotless mod air stratagems
     *    (HF_TRAIT_EAGLE 0x80 & linked_type=0 stripped in OnEntitiesReady / ChaosTryDispatchNativeAirSortie) */
    InitMockGameArenas(CHAOS_NATIVE_SQUIDS_BIT, 12u);
    ResetMockCountersAndModState();
    memset(&g_mock_d11_row, 0, sizeof g_mock_d11_row);
    g_mock_d11_row.level = 11u;
    g_mock_d11_row.major_objectives = 1u;
    g_mock_d11_row.optional_objectives = 8u;
    for (int i = 0; i < 4; ++i) g_mock_d11_row.map_radius[i] = 2.00f;
    for (int f = 0; f < 3; ++f) {
        g_mock_d11_row.patrol_cap[f] = 24u;
        g_mock_d11_row.patrol_interval[f] = 30.0f;
    }

    uint8_t* mock_ctx = (uint8_t*)calloc(1, 0xAF000u);
    uint8_t* mock_lg  = (uint8_t*)calloc(1, 0x3000u);
    CHECK(mock_ctx != NULL && mock_lg != NULL);
    void* p_ctx = mock_ctx;
    void* p_lg  = mock_lg;
    uint32_t lg_mode = 3u;
    float r_play = 0.762f, r_bord = 0.998f;
    memcpy(g_arena_game + UK_CONTEXT_RVA, &p_ctx, 8u);
    memcpy(mock_ctx + UK_CONTEXT_LG_OFF, &p_lg, 8u);
    memcpy(mock_lg + UK_LG_MODE_OFF, &lg_mode, 4u);
    memcpy(mock_lg + UK_LG_PLAYABLE_RADIUS_OFF, &r_play, 4u);
    memcpy(mock_lg + UK_LG_BORDER_RADIUS_OFF, &r_bord, 4u);
    mock_lg[CD_LG_DIFFICULTY_OFF] = 12u;

    g_mock_strat_count = 0u;
    g_mock_add_entity_calls = 0u;
    g_mock_beacon_calls = 0u;
    api->difficulty_row = MockDifficultyRow;
    api->spawn_projectile = MockSpawnProjectile;
    api->add_entity = MockAddEntity;
    api->add_stratagem = MockAddStratagem;
    api->stratagem_row = MockStratagemRow;
    g_mock.activate_beacon_override = MockActivateBeacon;

    role = HF_SESSION_SOLO;
    game_state = HF_STATE_MISSION;
    subscriptions = ticks = 0u;
    CHECK(hellforge_mod_init(api, (HfMod*)&ownership_test_api) == 0);
    g_mock.activate_beacon_override = MockActivateBeacon;
    CHECK(g_mock_add_entity_calls == 1u);
    CHECK(strcmp(g_mock_last_entity_name, CHAOS_ENEMY_VULTURE_NAME) == 0);
    CHECK(g_mock_last_entity_base == CHAOS_ENTITY_EAGLE_STRAFE);
    CHECK(g_vulture_entity_id == CHAOS_ENTITY_ENEMY_VULTURE);
    /* Live Run 1 crash fix: ZERO slotless Eagle stratagems registered (no 150/151/152 -> no ActivateStratagemBeacon
     * slot=-1 path into game.dll+0x6abdb0 -> 0x6a8f00 -> 0x6aa1a2 -> 0x6acb86 [rcx+8] Eagle hangar AV)! */
    CHECK(g_mock_strat_count == 0u);
    CHECK(air_sorties_path[0] != 0 && strstr(air_sorties_path, "ChaosAirSorties.values") != NULL);

    CHECK(g_mock_on_entities_ready != NULL);
    g_mock_on_entities_ready((HfMod*)&ownership_test_api, HF_EVENT_ENTITIES_READY, NULL);
    CHECK(g_mock_strat_count == 0u && g_mock_beacon_calls == 0u);

    g_d12_slot.state = 1;
    g_d12_slot.row12 = &g_mock_d11_row;
    memcpy(g_d12_slot.row12_baseline, &g_mock_d11_row, sizeof g_mock_d11_row);
    D12PopulateRow12(&g_d12_slot, &g_host_opts);
    CHECK(fabsf(g_d12_slot.row12->map_radius[0] - 2.000f) < 0.001f);

    /* Pacing is tested on the authoritative original-row HOST route.
     * Solo SDK20 owned queue/quota is covered in population_queue_test.c. */
    unsigned pacing_role=role;role=HF_SESSION_HOST;
    /* 2. Item #10: UK_MAX_SPAWNS_PER_FRAME == 2u, frame-time > 22ms drops to 1u, and 0 per-unit CHAOS_SPAWN disk flushes! */
    g_prng_state = 0x13579BDFu;
    ProveChaosRuntime();
    for (int f = 0; f < CHAOS_FACTIONS; ++f) {
        CHECK(ResolveCuratedRosterForFaction((uintptr_t)g_arena_game, f) == 1);
        g_faction_resident[f] = 1;
    }
    ChaosSpawnQueueReset(&g_spawn_queue);
    for (int j = 0; j < 8; ++j) {
        ChaosSpawnJob jb = {0};
        jb.faction = CHAOS_BOTS;
        jb.row_slot = (uint8_t)(j % CHAOS_CURATED_PER_FACTION);
        jb.flags = 0x3Cu;
        jb.pos[0] = 220.0f; jb.pos[1] = 200.0f; jb.pos[2] = 12.0f;
        jb.target[0] = 100.0f; jb.target[1] = 200.0f; jb.target[2] = 10.0f;
        CHECK(FixturePushJob(&g_spawn_queue, &jb) == 1);
    }
    g_recent_frame_dt = 0.016f;
    g_em_snap.valid = 0;
    unsigned r0 = g_roster_calls;
    DrainTheaterSpawnQueue((uintptr_t)g_arena_game, (uintptr_t)g_director_mem);
    CHECK(g_roster_calls - r0 == 2u && g_spawn_queue.count == 6u);

    g_recent_frame_dt = 0.030f; /* 30 ms hitch frame -> throttles to 1 spawn/frame! */
    g_em_snap.valid = 0;
    unsigned r1 = g_roster_calls;
    DrainTheaterSpawnQueue((uintptr_t)g_arena_game, (uintptr_t)g_director_mem);
    CHECK(g_roster_calls - r1 == 1u && g_spawn_queue.count == 5u);
    ChaosSpawnQueueReset(&g_spawn_queue);
    g_recent_frame_dt = 0.016f;

    /* 3. Item #5: 546 walking-AI surge reserve leaves 14 slots below 560 so ChaosDue dispatches 2x real 6-troop
     *    flying CIS HMP Dropships (0xDB90077E76FAA025) + 12 queued platoon troops instead of ground pop-in! */
    uint64_t av_res = 0x4D1C334D294DFA97ull;
    uint32_t av_eid = 101u;
    memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 0u, &av_res, 8u);
    memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 8u, &av_eid, 4u);
    for (uint32_t i = 1u; i <= 546u; ++i) {
        uint64_t r = 0x905809a4c28d8a45ull; /* Native Squid Voteless walking AI */
        uint32_t e = 71000u + i;
        memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)i * 24u + 0u, &r, 8u);
        memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)i * 24u + 8u, &e, 4u);
    }
    /* Warm up one mission tick so ChaosSyncLiveDifficultyConfig latches live_diff=12, then mark factions resident */
    Tick(self, 0.1f, NULL);
    for (int f = 0; f < CHAOS_FACTIONS; ++f) {
        CHECK(ResolveCuratedRosterForFaction((uintptr_t)g_arena_game, f) == 1);
        g_preload_built[f] = 1;
        g_faction_resident[f] = 1;
    }
    g_preload_watchdog_s = 0.0f;
    landed = 1u;
    g_native_faction = CHAOS_SQUIDS;
    config.enabled = 1;
    config.squad_size = 24;
    config.total_cap = 580;
    config.faction_cap = 435;
    config.mission_budget = 25000;
    config.bots_weight = 100;
    config.bugs_weight = 0;
    g_em_snap.valid = 0;
    ChaosRefreshEmSnapshot((uintptr_t)g_arena_game, clock_state.age + 1.0);
    CHECK(g_em_snap.walking_ai_slots == 546u);

    float live_players[4][3] = {{100.0f, 200.0f, 10.0f}};
    ChaosSpawnQueueReset(&g_spawn_queue);
    g_ultrakill.surge_accum_s = 2.0f;
    ServiceUltrakillTheater((uintptr_t)g_arena_game, (uintptr_t)g_director_mem,
                            CHAOS_SQUIDS, 12, live_players, 1, 0.1f);
    CHECK(g_spawn_queue.count == 0u); /* Background ground surge capped at 546, preserving 14 slots for dropships! */

    g_transport_calls = 0u;
    clock_state.next = clock_state.age; /* Trigger due wave while walking_ai == 546 (< 560)! */
    Tick(self, 0.1f, NULL);
    CHECK(g_transport_calls == 2u && g_last_ship == CHAOS_ENTITY_DROPSHIP);
    CHECK(g_pending.active == 1 && g_pending.is_transport == 1 && g_pending.squad_size == 12);
    CHECK(g_spawn_queue.count == 8u); /* Four escorts per hull. */

    role=pacing_role;
    /* Also verify D12 Co-op native Bot dropship wave on Attempt 3 (safe with remote peers because faction == native!) */
    memset(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 1u * 24u, 0, 546u * 24u);
    ServiceChaosDropZones((uintptr_t)g_arena_game, 1);
    ChaosSpawnQueueReset(&g_spawn_queue);
    if (g_pending.active) {
        ChaosTrackerReleaseUnusedReservations(&g_tracker, g_pending.faction);
        memset(&g_pending, 0, sizeof g_pending);
    }
    uint32_t bot_mask = CHAOS_NATIVE_BOTS_BIT;
    memcpy(g_director_mem + 0x518BCu, &bot_mask, 4u);
    g_native_faction = CHAOS_BOTS;
    for (int f = 0; f < CHAOS_FACTIONS; ++f) {
        g_preload_built[f] = 1;
        g_faction_resident[f] = 1;
    }
    g_preload_watchdog_s = 0.0f;
    role = HF_SESSION_HOST;
    previous_role = 1u;
    g_peer_sync[0].active = 1u;
    g_peer_sync[0].peer = 9009ULL;
    g_peer_sync[0].hello_seen = 1u;
    g_peer_sync[0].in_mission = 1u;
    g_peer_sync[0].resident_mask = 0x7u;
    config.bots_weight = 100;
    config.squids_weight = 100;
    config.bugs_weight = 100;
    /*42: empty raw HOST view has zero quota, not a periodic free native wave.
     * ChaosDue may advance attempts before admission; assert constructor effects only. */
    g_em_snap.valid = 0;
    ChaosRefreshEmSnapshot((uintptr_t)g_arena_game, clock_state.age);
    CHECK(g_em_snap.walking_ai_slots == 0u && g_spawn_queue.count == 0u);
    CHECK(g_tracker.reserved[0] == 0 && g_tracker.reserved[1] == 0 && g_tracker.reserved[2] == 0);
    CHECK(D12HostCardinalityScope((uintptr_t)g_arena_game));
    CHECK(ChoosePhysicalTheaterPopulationFaction((uintptr_t)g_arena_game, CHAOS_BOTS, 12, 24) == CHAOS_BOTS);
    unsigned empty_host_roster_before = g_roster_calls;
    clock_state.attempts = 2u;
    clock_state.next = clock_state.age;
    g_transport_calls = 0u;
    Tick(self, 0.1f, NULL);
    CHECK(g_transport_calls == 0u && g_spawn_queue.count == 0u && !g_pending.active);
    CHECK(g_roster_calls == empty_host_roster_before);
    ChaosSpawnQueueReset(&g_spawn_queue);
    clock_state.age += 30.0;

    /* Preserve exact native transport coverage with observed foreign3+3:
     * nativeBots0 has room4*(3+3)=24. Peer setup and capacity rules stay unchanged. */
    for (uint32_t i = 0u; i < 6u; ++i) {
        uint64_t resource = i < 3u ? 0x905809a4c28d8a45ull : 0x51eea86bf6997e4eull;
        uint32_t entity = 93001u + i;
        uint8_t* row = g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)(i + 1u) * 24u;
        memcpy(row, &resource, 8u);
        memcpy(row + 8u, &entity, 4u);
    }
    g_em_snap.valid = 0;
    ChaosRefreshEmSnapshot((uintptr_t)g_arena_game, clock_state.age);
    CHECK(g_em_snap.walking_ai_slots == 6u && g_em_snap.free_slots >= UK_EM_RESERVE_SLOTS + 24u);
    CHECK(ChoosePhysicalTheaterPopulationFaction((uintptr_t)g_arena_game, CHAOS_BOTS, 12, 24) == CHAOS_BOTS);
    CHECK(D12HostRatioAdmission((uintptr_t)g_arena_game, CHAOS_BOTS, 24) == 24);
    /* Isolate the timer from independent surge and perimeter promotions. */
    g_ultrakill.surge_accum_s=0;
    memset(g_ultrakill.battalions,0,sizeof g_ultrakill.battalions);
    clock_state.attempts = 2u;
    clock_state.next = clock_state.age;
    g_transport_calls = 0u;
    Tick(self, 0.1f, NULL);
    CHECK(clock_state.attempts == 3u && g_transport_calls == 2u && g_last_ship == CHAOS_ENTITY_DROPSHIP);
    CHECK(g_pending.faction == CHAOS_BOTS && g_pending.is_transport == 1);
    CHECK(g_pending.squad_size == 12 && g_spawn_queue.count == 0u);
    ServiceChaosDropZones((uintptr_t)g_arena_game, 1);
    if (g_pending.active) {
        ChaosTrackerReleaseUnusedReservations(&g_tracker, g_pending.faction);
        memset(&g_pending, 0, sizeof g_pending);
    }
    memset(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 24u, 0, 6u * 24u);
    g_em_snap.valid = 0;
    memset(g_peer_sync, 0, sizeof g_peer_sync);
    role = HF_SESSION_SOLO;
    ChaosSpawnQueueReset(&g_spawn_queue);

    /* Legacy initial-clock/cadence cases below represent an already-established
     * full avatar with no pending gear window. They rewind synthetic clocks;
     * never inherit a fresh D12 window from the preceding unrelated Tick cases.
     * Dedicated TestRespawnAirDirectOnly retains fresh-generation grace coverage. */
    uint32_t air_fixture_avatars[4]={0};float air_fixture_positions[4][3]={{0}};
    CHECK(CollectLivingPlayers((uintptr_t)g_arena_game,air_fixture_positions,air_fixture_avatars)==1);
    g_d12_ground_grace.avatar=air_fixture_avatars[0];
    g_d12_ground_grace.ready=1;g_d12_ground_grace.until=0;
    mock_lg[CD_LG_DIFFICULTY_OFF]=11;
    CHECK(ChaosLiveMissionDifficulty((uintptr_t)g_arena_game)==11);

    /* New hostile dispatch must respect the existing configured initial grace.
     * Force both hostile timers due, isolate friendly work, and exercise the
     * actual service repeatedly immediately before the boundary. */
    {
        int saved_grace = config.grace;
        config.grace = 45;
        clock_state.age = 44.999;
        g_air_runs.eagle_pkg_requested = g_air_runs.eagle_pkg_resident = 1;
        g_air_runs.gunship_pkg_requested = g_air_runs.gunship_pkg_resident = 1;
        g_air_runs.friendly_cd_s = 1000.0f;
        g_air_runs.enemy_cd_s = g_air_runs.gunship_cd_s = 0.05f;
        g_air_runs.strafe_burst_rem = 0;
        memset(g_air_runs.gunship_entities, 0, sizeof g_air_runs.gunship_entities);
        memset(g_air_runs.gunship_net_ids, 0, sizeof g_air_runs.gunship_net_ids);
        unsigned enemy_before = g_ultrakill.enemy_air_runs_total;
        unsigned hmp_before = g_ultrakill.enemy_gunships_spawned_total;
        uint32_t seq_before = g_air_sortie_seq;
        for (int tick = 0; tick < 100; ++tick)
            ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 11, live_players, 1, 0.1f);
        CHECK(g_ultrakill.enemy_air_runs_total == enemy_before);
        CHECK(g_ultrakill.enemy_gunships_spawned_total == hmp_before);
        CHECK(g_air_sortie_seq == seq_before);
        CHECK(g_air_runs.enemy_cd_s == 0.05f && g_air_runs.gunship_cd_s == 0.05f);
        clock_state.age = 45.0;
        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 11, live_players, 1, 0.1f);
        CHECK(g_ultrakill.enemy_air_runs_total == enemy_before + 1u);
        CHECK(g_ultrakill.enemy_gunships_spawned_total == hmp_before + 1u);
        CHECK(g_air_runs.enemy_cd_s >= 3.0f && g_air_runs.enemy_cd_s <= 4.3f);
        CHECK(g_air_runs.gunship_cd_s >= 28.0f && g_air_runs.gunship_cd_s <= 39.0f);
        /* Custom grace also applies; temporary loss of player samples must not
         * reset the established mission clock or create a new immunity period. */
        mock_lg[CD_LG_DIFFICULTY_OFF]=12;
        CHECK(ChaosLiveMissionDifficulty((uintptr_t)g_arena_game)==12);
        config.grace = 60;
        clock_state.age = 59.999;
        g_air_runs.enemy_cd_s = g_air_runs.gunship_cd_s = 0.05f;
        g_air_runs.strafe_burst_rem = 0;
        enemy_before = g_ultrakill.enemy_air_runs_total;
        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
        CHECK(g_ultrakill.enemy_air_runs_total == enemy_before && clock_state.age == 59.999);
        clock_state.age = 60.0;
        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 0, 0.1f);
        CHECK(clock_state.age == 60.0 && g_ultrakill.enemy_air_runs_total == enemy_before);
        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
        CHECK(g_ultrakill.enemy_air_runs_total == enemy_before + 1u);
        config.grace = saved_grace;
        clock_state.age = (double)config.grace;
        memset(&g_air_runs, 0, sizeof g_air_runs);
        memset(&g_pillar_ring, 0, sizeof g_pillar_ring);
    }


    /* 4. Items #2 & #3 Runtime: Friendly ARC-170 + Y-Wing sorties, Enemy CIS Vulture sortie, and <= 2 airborne Gunships */
    g_air_runs.eagle_pkg_requested = g_air_runs.eagle_pkg_resident = 1;
    g_air_runs.gunship_pkg_requested = g_air_runs.gunship_pkg_resident = 1;
    g_air_runs.friendly_cd_s = 0.05f;
    g_air_runs.enemy_cd_s = 0.05f;
    g_air_runs.gunship_cd_s = 0.05f;
    g_ultrakill.friendly_air_runs_total = 0u;
    g_ultrakill.enemy_air_runs_total = 0u;
    g_ultrakill.enemy_gunships_spawned_total = 0u;
    memset(g_air_runs.gunship_entities, 0, sizeof g_air_runs.gunship_entities);
    g_mock_beacon_calls = 0u;
    g_air_notice_screen=1;
    #include "air_preflight63.inc"
    uint32_t seq_before_air = g_air_sortie_seq;

    ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
    CHECK(fabsf(g_last_spawned_pose[2] - 47.0f) < 0.05f);
    CHECK(g_ultrakill.friendly_air_runs_total == 1u && g_ultrakill.enemy_air_runs_total == 0u);
    CHECK(g_air_runs.strafe_burst_rem > 0);
    /* The opposing sortie waits until the friendly pass has finished. */
    g_air_runs.strafe_burst_rem = 0;
    g_air_runs.enemy_cd_s = 0.05f;
    ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
    CHECK(g_ultrakill.friendly_air_runs_total == 1u && g_ultrakill.enemy_air_runs_total == 1u);
    /* Crash-proof: 2 Lua 3D dive sorties published (ARC-170 + Vulture), ZERO ActivateStratagemBeacon calls! */
    CHECK(g_mock_beacon_calls == 0u && g_air_sortie_seq == seq_before_air + 2u);
    CHECK(g_air_runs.sortie_ring_count == 2 &&
          g_air_runs.sortie_ring[0].kind == CHAOS_SORTIE_ARC170 &&
          g_air_runs.sortie_ring[1].kind == CHAOS_SORTIE_VULTURE);
    {
        const ChaosAirSortieCmd* c0 = &g_air_runs.sortie_ring[0];
        const ChaosAirSortieCmd* c1 = &g_air_runs.sortie_ring[1];
        /* Friendly ARC-170: -420m..+650m in 4.20 s (~254.8 m/s); Enemy Vulture slowed to -310m..+460m in 4.40 s (175.0 m/s)! */
        CHECK(CHAOS_SORTIE_RING_CAP == 8);
        CHECK(c0->p0[2] > c0->pm[2] && c0->p1[2] > c0->p0[2] && fabsf(c0->dur_s - 4.20f) < 0.05f);
        CHECK(fabsf((c0->p0[2] - c0->pm[2]) - 124.0f) < 0.1f && fabsf((c0->p1[2] - c0->pm[2]) - 244.0f) < 0.1f);
        float tdx = c0->p1[0] - c0->p0[0], tdy = c0->p1[1] - c0->p0[1];
        float chord = sqrtf(tdx * tdx + tdy * tdy);
        float spd = chord / c0->dur_s;
        CHECK(fabsf(chord - 1070.0f) < 0.5f && spd >= 245.0f && spd <= 265.0f);
        float vdx = c1->p1[0] - c1->p0[0], vdy = c1->p1[1] - c1->p0[1];
        float vchord = sqrtf(vdx * vdx + vdy * vdy);
        float vspd = vchord / c1->dur_s;
        CHECK(fabsf(c1->dur_s - 4.40f) < 0.05f && fabsf(vchord - 770.0f) < 0.5f && fabsf(vspd - 175.0f) < 0.5f);
        /* 0.5.51: ZERO fake cylinder pillars in ring or ChaosAirSorties.values; no native beacon allocations. */
        CHECK(g_pillar_ring.count == 0);
        CHECK(beacon_spawn_logs == 0u);
        char sortie_file[2048];
        snprintf(sortie_file, sizeof sortie_file, "%s\\Clonedivers\\ChaosAirSorties.values", fixture);
        FILE* sf = fopen(sortie_file, "rb");
        CHECK(sf != NULL);
        char sbuf[4096] = {0};
        size_t sgot = fread(sbuf, 1, sizeof sbuf - 1u, sf);
        fclose(sf);
        sbuf[sgot] = 0;
        char want_sess[64];
        snprintf(want_sess, sizeof want_sess, "session=%lu\nstate=4\n", token);
        CHECK(strncmp(sbuf, want_sess, strlen(want_sess)) == 0);
        CHECK(strstr(sbuf, ",arc170,") != NULL && strstr(sbuf, ",vulture,") != NULL);
        CHECK(strstr(sbuf, "\np=") == NULL && strstr(sbuf, ",blue,") == NULL && strstr(sbuf, ",red,") == NULL);
    }
    CHECK(g_ultrakill.enemy_gunships_spawned_total == 1u && g_air_runs.gunship_entities[0] != 0u);
    /* Gunship spawns airborne at ground_z (12.0f) + 35.0f = 47.0f! */


    {
        char record[128];
        snprintf(record,sizeof record,"session=%lu\nvisual=%u,vulture\ncomplete\n",token,g_air_runs.strafe_seq);
        g_test_air_receipt=NULL;
        CHECK(WriteTextWithMtime(air_receipt_path,record,ChaosHullFileTime()));
        CHECK(ChaosAirActorPresent(g_air_runs.strafe_seq,CHAOS_SORTIE_VULTURE));
        CHECK(!ChaosAirActorPresent(g_air_runs.strafe_seq+1,CHAOS_SORTIE_VULTURE));
        CHECK(!ChaosAirActorPresent(g_air_runs.strafe_seq,CHAOS_SORTIE_ARC170));
        CHECK(WriteTextWithMtime(air_receipt_path,record,ChaosHullFileTime()-10000000ULL));
        CHECK(!ChaosAirActorPresent(g_air_runs.strafe_seq,CHAOS_SORTIE_VULTURE));
        unsigned prior_denials=receipt_denials;
        uint64_t prior_start=g_air_runs.strafe_started;
        g_air_runs.strafe_started=0;
        CHECK(!ChaosAirActorPresentChecked(g_air_runs.strafe_seq,CHAOS_SORTIE_VULTURE,1));
        CHECK(receipt_denials==prior_denials+1 && strstr(receipt_failure,"reason=stale "));
        CHECK(!ChaosAirActorPresent(g_air_runs.strafe_seq,CHAOS_SORTIE_VULTURE));
        CHECK(receipt_denials==prior_denials+1);
        CHECK(WriteTextWithMtime(air_receipt_path,record,ChaosHullFileTime()));
        CHECK(!ChaosAirActorPresentChecked(g_air_runs.strafe_seq+1,CHAOS_SORTIE_VULTURE,1));
        CHECK(strstr(receipt_failure,"reason=entry_missing "));
        CHECK(ChaosAirActorPresentChecked(g_air_runs.strafe_seq,CHAOS_SORTIE_VULTURE,1));
        CHECK(receipt_denials==prior_denials+2);
        CHECK(WriteTextWithMtime(air_receipt_path,"session=wrong\ncomplete\n",ChaosHullFileTime()));
        CHECK(!ChaosAirActorPresentChecked(g_air_runs.strafe_seq,CHAOS_SORTIE_VULTURE,1));
        CHECK(strstr(receipt_failure,"reason=other_session "));
        CHECK(WriteTextWithMtime(air_receipt_path,record,ChaosHullFileTime()-10000000ULL));
        g_air_runs.strafe_started=prior_start;
        unsigned before_abort=g_mock_proj_calls, before_blast=g_mock_explosion_calls;
        uint32_t previous_seq=g_air_sortie_seq, marker=g_air_runs.marker_serial;
        CHECK(ChaosCheckAirMarker(marker,0) && g_air_runs.strafe_burst_rem>0);
        g_air_runs.strafe_step_cd_s=0.01f;
        ServiceTacticalAirRuns((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,
                               kArenaExeSize,12,live_players,1,0.1f);
        CHECK(!g_air_runs.strafe_burst_rem && !g_air_runs.strafe_seq && !ChaosCheckAirMarker(marker,0));
        CHECK(before_abort==g_mock_proj_calls && before_blast==g_mock_explosion_calls);
        CHECK(!g_air_notice_until[1] && g_air_notice_until[0]);
        CHECK(receipt_denials==prior_denials+4);
        printf("PASS air receipt denial reasons, silent peer polling and one host abort report\n");
        float null_pos[3]={0}, null_dir[2]={1,0}, a[3],b[3],c[3];
        CHECK(!ChaosBeginAirPass((uintptr_t)g_arena_game,0,CHAOS_SORTIE_NONE,null_pos,null_dir,a,b,c,live_players,1));
        CHECK(g_air_sortie_seq==previous_seq);
        g_test_air_receipt=TestAirReceipt;
    }
    /* Factory-only candidate: exercise the actual air service with due HMP
     * timers, real fighter dispatch, an existing owned hull and native OnSpawn. */
    {
        ChaosAirRunState saved_air = g_air_runs;
        CdHostOptions saved_opts = g_host_opts;
        CdActiveMode saved_detected = g_detected_mods_mode;
        double saved_age = clock_state.age;
        unsigned saved_friendly = g_ultrakill.friendly_air_runs_total;
        unsigned saved_enemy = g_ultrakill.enemy_air_runs_total;
        unsigned saved_gunships = g_ultrakill.enemy_gunships_spawned_total;
        uint32_t saved_seq = g_air_sortie_seq;
        unsigned constructors_before = g_gunship_spawn_seen;
        unsigned removes_before = g_remove_entity_calls;
        uint32_t owned_before = g_air_runs.gunship_entities[0];
        const uint32_t native_gunship = 81999u;
        HfSpawnEvent native_event = {0};
        native_event.info.size = sizeof native_event;
        native_event.entity = native_gunship;
        native_event.resource = CHAOS_ENTITY_GUNSHIP;
        native_event.authority = 1u;
        OnSpawn(self, (const HfEventInfo*)&native_event, NULL);
        CHECK(g_air_runs.gunship_entities[0] == owned_before &&
              g_air_runs.gunship_entities[1] != native_gunship);
        g_host_opts.active_mode = CD_MODE_CLONES;
        g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
        g_host_opts.theater_preset = CD_THEATER_CLONE_WARS;
        g_detected_mods_mode = CD_MODE_CLONES;
        clock_state.age = (double)config.grace + 100.0;
        g_air_runs.friendly_cd_s = g_air_runs.enemy_cd_s = 0.05f;
        g_air_runs.strafe_burst_rem = 0;
        for (unsigned tick = 0u; tick < 3u; ++tick) {
            if(tick==1u){g_air_runs.strafe_burst_rem=0;g_air_runs.enemy_cd_s=.05f;}
            g_air_runs.gunship_cd_s = 0.05f;
            ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe,
                                   kArenaExeSize, 12, live_players, 1, 0.1f);
        }
        CHECK(g_gunship_spawn_seen == constructors_before);
        CHECK(g_ultrakill.enemy_gunships_spawned_total == saved_gunships);
        CHECK(g_ultrakill.friendly_air_runs_total == saved_friendly + 1u);
        CHECK(g_ultrakill.enemy_air_runs_total == saved_enemy + 1u);
        CHECK(g_air_sortie_seq == saved_seq + 2u);
        CHECK(g_remove_entity_calls == removes_before);
        CHECK(g_air_runs.gunship_entities[0] == owned_before &&
              g_air_runs.gunship_entities[1] != native_gunship);
        g_air_runs = saved_air;
        g_host_opts = saved_opts;
        g_detected_mods_mode = saved_detected;
        clock_state.age = saved_age;
        g_ultrakill.friendly_air_runs_total = saved_friendly;
        g_ultrakill.enemy_air_runs_total = saved_enemy;
        g_ultrakill.enemy_gunships_spawned_total = saved_gunships;
        g_air_sortie_seq = saved_seq;
    }

    /* Gunship OnSpawn must NEVER consume g_pending ground-wave seats or increment infantry tracker! */
    int live_bots_before_gs = g_tracker.live[CHAOS_BOTS];
    HfSpawnEvent gs_ev = {0};
    gs_ev.info.size = sizeof gs_ev;
    gs_ev.entity = g_air_runs.gunship_entities[0];
    gs_ev.resource = CHAOS_ENTITY_GUNSHIP;
    gs_ev.authority = 1;
    OnSpawn(self, (const HfEventInfo*)&gs_ev, NULL);
    CHECK(g_tracker.live[CHAOS_BOTS] == live_bots_before_gs);

    /* Second friendly sortie alternates to BTL-B Y-Wing: muzzles ride the 3D spline and a 4-bomb stick detonates
     * along the ground track (1:1 with Lua visuals), and concurrent gunships cap strictly at 2! */
    g_air_runs.strafe_burst_rem = 0;
    g_air_runs.friendly_cd_s = 0.05f;
    g_air_runs.gunship_cd_s = 0.05f;
    g_recent_proj_count = 0u;
    ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
    CHECK(g_ultrakill.friendly_air_runs_total == 2u && g_air_runs.strafe_kind == CHAOS_SORTIE_YWING);
    CHECK(g_air_runs.sortie_ring[g_air_runs.sortie_ring_count - 1].kind == CHAOS_SORTIE_YWING);
    CHECK(g_mock_beacon_calls == 0u);
    {
        unsigned expl_before_bombs = g_mock_explosion_calls;
        g_air_runs.friendly_cd_s = g_air_runs.enemy_cd_s = 100.0f;
        /* >250 ms frame hitch clamps sortie_dt to 1/60s to stay locked to menu_bridge.lua's spline clock */
        float cd_before_hitch = g_air_runs.strafe_step_cd_s;
        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.80f);
        CHECK(fabsf(g_air_runs.strafe_age_s - (1.0f / 60.0f)) < 1e-4f);
        CHECK(fabsf(g_air_runs.strafe_step_cd_s - (cd_before_hitch - (1.0f / 60.0f))) < 1e-4f);
        for (int k = 0; k < 15; ++k) {
            ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
        }
        /* Telegraph lead holds Y-Wing bomb release past 1.5s while the blue pillar warns nearby players */
        CHECK(g_mock_explosion_calls == expl_before_bombs && g_air_runs.strafe_burst_rem == 8);
        for (int k = 0; k < 20; ++k) {
            ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
        }
        CHECK(g_air_runs.strafe_burst_rem == 0);
        CHECK(g_mock_explosion_calls >= expl_before_bombs + 1u);
        CHECK(g_recent_proj_count == 0u); /* Airstrike payload does not also fire strafing cannons. */
    }
    /* Every payload profile executes the named native impact, in both pack aircraft modes. */
    {
        static const uint32_t payloads[8] = {0u, 194u, 417u, 359u, 75u, 229u, 193u, 331u};
        ChaosAirRunState saved_air = g_air_runs;
        for (int empire = 0; empire < 2; ++empire) for (int profile = 0; profile < 8; ++profile) {
            g_air_runs.friendly_cd_s = g_air_runs.enemy_cd_s = g_air_runs.gunship_cd_s = 1000.0f;
            g_air_runs.strafe_is_friendly = 1;
            g_air_runs.strafe_profile = profile;
            g_air_runs.strafe_kind = empire ? CHAOS_SORTIE_TIE_BOMBER : CHAOS_SORTIE_YWING;
            g_air_runs.strafe_burst_rem = 8;
            g_air_runs.strafe_age_s = g_air_runs.strafe_step_cd_s = 0.0f;
            g_air_runs.strafe_step_idx = 0;
            g_air_runs.strafe_start[0] = g_air_runs.strafe_start[1] = 1000.0f;
            g_mock_explosion_calls = 0u; g_recent_proj_count = 0u;
            for (int step = 0; step < 12; ++step)
                ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize,
                                       12, live_players, 1, 0.1f);
            CHECK(g_air_runs.strafe_burst_rem == 0);
            if (profile == 0) CHECK(g_recent_proj_count == 8u && g_mock_explosion_calls == 0u);
            else {
                CHECK(g_recent_proj_count == 0u && g_mock_explosion_type == payloads[profile]);
                CHECK(g_mock_explosion_calls == (profile == 6 ? 1u : 3u));
            }
            CHECK(strstr(ChaosAirProfileName(profile), "Eagle") != NULL);
        }
        for (int blast=0; blast<2; ++blast) {
            g_air_runs.strafe_is_friendly=1;
            g_air_runs.strafe_profile=blast;
            g_air_runs.strafe_burst_rem=6;
            g_air_runs.strafe_step_idx=2;
            g_air_runs.strafe_seq=0;
            g_air_runs.strafe_age_s=g_air_runs.strafe_step_cd_s=0.0f;
            g_nested_payload=MockRetireAir;
            ServiceTacticalAirRuns((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,12,live_players,1,.1f);
            fprintf(stderr,"AIR92 blast=%d fired=%d remaining=%d step=%d\n",blast,!g_nested_payload,g_air_runs.strafe_burst_rem,g_air_runs.strafe_step_idx);
            CHECK(!g_nested_payload);
            stale_air += g_air_runs.strafe_burst_rem!=0 || g_air_runs.strafe_step_idx!=2;
        }
        /* SDK WAITING must retry exactly this impact, not consume the payload. */
        g_air_runs.strafe_is_friendly = 1;
        g_air_runs.strafe_profile = 1;
        g_air_runs.strafe_run_id = 321u;
        g_air_runs.strafe_burst_rem = 1;
        g_air_runs.strafe_step_idx = 2;
        g_air_runs.strafe_age_s = g_air_runs.strafe_step_cd_s = 0.0f;
        g_air_runs.strafe_wait_logged = 0;
        OwnershipColdPackages();
        g_mock_explosion_waits = 2;
        unsigned waiting_before = air_payload_wait_logs, ok_before = air_payload_ok_logs;
        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize,12,live_players,1,.1f);
        unsigned native_waiting_calls=g_mock_explosion_calls;
        CHECK(g_air_runs.strafe_burst_rem == 1 && g_air_runs.strafe_step_idx == 2);
        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize,12,live_players,1,.1f);
        CHECK(g_air_runs.strafe_burst_rem == 1 && g_air_runs.strafe_step_idx==2 && g_mock_explosion_calls==native_waiting_calls);
        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize,12,live_players,1,.1f);
        CHECK(g_air_runs.strafe_burst_rem == 0 && g_air_runs.strafe_step_idx == 3);
        CHECK(air_payload_wait_logs == waiting_before+1 && air_payload_ok_logs == ok_before+1);
        CHECK(g_mock_explosion_calls==native_waiting_calls+1u);
        /* Perpetual WAITING expires in the existing five-second run budget with one waiting log. */
        g_air_runs.strafe_burst_rem = 1; g_air_runs.strafe_step_idx = 2;
        g_air_runs.strafe_age_s = g_air_runs.strafe_step_cd_s = 0.0f;
        g_air_runs.strafe_wait_logged = 0;
        OwnershipColdPackages();
        g_mock_explosion_waits = -1;
        waiting_before = air_payload_wait_logs;
        unsigned expired_before = air_payload_expired_logs, attempts_before = g_mock_explosion_calls;
        for(int tick=0;tick<80;++tick)
            ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize,12,live_players,1,.1f);
        CHECK(g_air_runs.strafe_burst_rem == 0 && g_air_runs.strafe_step_idx == 2);
        CHECK(air_payload_wait_logs == waiting_before+1 && air_payload_expired_logs == expired_before+1);
        CHECK(g_mock_explosion_calls-attempts_before <= 51u);
        g_mock_explosion_waits = 0;
        g_air_runs = saved_air;
    }
    CHECK(g_ultrakill.enemy_gunships_spawned_total == 2u &&
          g_air_runs.gunship_entities[0] != 0u && g_air_runs.gunship_entities[1] != 0u);
    g_air_runs.gunship_cd_s = 0.05f;
    ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
    CHECK(g_ultrakill.enemy_gunships_spawned_total == 2u); /* Capped at 2 concurrent gunships! */

    /* Sortie ring caps at 8 entries and ResetMissionState publishes state=0 so Lua tears down every aircraft */
    for (int k = 0; k < 10; ++k) {
        float tp[3] = {150.0f + (float)k, 200.0f, 12.0f}, td[2] = {1.0f, 0.0f};
        CHECK(ChaosDispatchLuaAirSortie(CHAOS_SORTIE_ARC170, tp, td, NULL, NULL, NULL) == 1);
    }
    CHECK(g_air_runs.sortie_ring_count == CHAOS_SORTIE_RING_CAP &&
          g_air_runs.sortie_ring[CHAOS_SORTIE_RING_CAP - 1].seq == g_air_sortie_seq);
    {
        /* Atomic publish: no leftover .tmp, and an unwritable path fails closed (returns 0, ring untouched) */
        char tmp_left[2100];
        snprintf(tmp_left, sizeof tmp_left, "%s.tmp", air_sorties_path);
        CHECK(GetFileAttributesA(tmp_left) == INVALID_FILE_ATTRIBUTES);
        char saved_path[2048];
        strcpy(saved_path, air_sorties_path);
        uint32_t ring_seq_before = g_air_runs.sortie_ring[CHAOS_SORTIE_RING_CAP - 1].seq;
        snprintf(air_sorties_path, sizeof air_sorties_path, "%s\\no-such-dir-xyz\\ChaosAirSorties.values", fixture);
        float tp[3] = {150.0f, 200.0f, 12.0f}, td[2] = {1.0f, 0.0f};
        CHECK(ChaosDispatchLuaAirSortie(CHAOS_SORTIE_VULTURE, tp, td, NULL, NULL, NULL) == 0);
        CHECK(g_air_runs.sortie_ring_count == CHAOS_SORTIE_RING_CAP &&
              g_air_runs.sortie_ring[CHAOS_SORTIE_RING_CAP - 1].seq == ring_seq_before);
        strcpy(air_sorties_path, saved_path);
    }

    /* 5. Item #7: Surprise Friendly & Enemy Skybox Capital Ship Orbitals (ZERO Beacon, Exact 3D Ship Vector + Ground Blast) */
    {
        char sky_file[2048];
        snprintf(sky_file, sizeof sky_file, "%s\\Clonedivers\\ChaosSkyboxOrigins.values", fixture);
        char sky_payload[512];
        snprintf(sky_payload, sizeof sky_payload,
                 "session=%lu\ngeneration=7\nf=-610.0,640.0,850.0,venator,1\ne=790.0,-740.0,1010.0,lucrehulk,2\ncomplete=2\n",
                 token);
        CHECK(WriteTextWithMtime(sky_file, sky_payload, ChaosHullFileTime()-3));
        g_skybox_orbitals.file_mtime = 0ULL;
        LoadSkyboxOriginsFile();
        CHECK(g_skybox_orbitals.live_friendly_count == 1 && g_skybox_orbitals.live_enemy_count == 1);
        CHECK(strcmp(g_skybox_orbitals.live_friendly[0].kind, "venator") == 0);
        CHECK(strcmp(g_skybox_orbitals.live_enemy[0].kind, "lucrehulk") == 0);

        /* Trigger friendly Venator orbital salvo (zero beacon!) */
        memset(g_skybox_orbitals.rounds, 0, sizeof g_skybox_orbitals.rounds);
        g_skybox_orbitals.cooldown_s = 0.05f;
        g_skybox_orbitals.next_side_friendly = 1;
        g_recent_proj_count = 0u;
        g_mock_explosion_calls = 0u;
        unsigned beacons_before_orb = g_mock_beacon_calls;
        unsigned native_beacons_before_orb = beacon_spawn_logs;

        ServiceSkyboxOrbitalStrikes((uintptr_t)g_arena_game, 12, live_players, 1, 0.1f);
        CHECK(g_ultrakill.friendly_orbitals_total == 1u && g_mock_beacon_calls == beacons_before_orb && beacon_spawn_logs == native_beacons_before_orb);
        CHECK(g_skybox_orbitals.rounds[0].active == 1);
        float imp0[3];
        memcpy(imp0, g_skybox_orbitals.rounds[0].impact, 12);
        /* Friendly orbital target must clear player (100, 200) by >= 36 m */
        float fdx = imp0[0] - 100.0f, fdy = imp0[1] - 200.0f;
        CHECK(sqrtf(fdx * fdx + fdy * fdy) >= 35.9f);

        /* No orbital warning marker; zero fake pillars, zero projectiles during first 2.0s telegraph */
        CHECK(g_pillar_ring.count == 0 && beacon_spawn_logs == 0u);
        for (int step = 0; step < 20; ++step) {
            ServiceSkyboxOrbitalStrikes((uintptr_t)g_arena_game, 12, live_players, 1, 0.1f);
        }
        CHECK(g_recent_proj_count == 0u && g_mock_explosion_calls == 0u);
        for (int step = 0; step < 25; ++step) {
            ServiceSkyboxOrbitalStrikes((uintptr_t)g_arena_game, 12, live_players, 1, 0.1f);
        }
        CHECK(g_mock_beacon_calls == beacons_before_orb && beacon_spawn_logs == native_beacons_before_orb); /* ZERO beacon calls! */
        CHECK(g_recent_proj_count==0u && g_mock_explosion_calls==CHAOS_MAX_ORBITAL_ROUNDS);
        for(int i=0;i<CHAOS_MAX_ORBITAL_ROUNDS;++i){
            const ChaosOrbitalSalvoRound* fired=&g_skybox_orbitals.rounds[i];
            CHECK(!fired->active && fired->pulse && fired->hull_id==1u && fired->generation==7u);
            CHECK(fired->origin[0]==-610 && fired->origin[1]==640 && fired->origin[2]==850);
            CHECK(fired->impact[2]>imp0[2]-0.01f && fired->impact[2]<=imp0[2]+3.01f);
            CHECK(fired->explosion_type==(i==2?343u:213u));
        }
        CHECK(!memcmp(g_mock_explosion_pos,g_skybox_orbitals.rounds[2].impact,12));
        CHECK(g_mock_explosion_calls >= 3u &&
              g_mock_explosion_type == HF_EXPLOSION_ORBITAL_PRECISION_STRIKE_SHELL_IMPACT);

        /* Trigger enemy Lucrehulk orbital salvo (zero beacon, accepted HE rounds from (790, -740, 1010)!) */
        g_skybox_orbitals.cooldown_s = 0.05f;
        g_recent_proj_count = 0u;
        g_mock_explosion_calls = 0u;
        ServiceSkyboxOrbitalStrikes((uintptr_t)g_arena_game, 12, live_players, 1, 0.1f);
        CHECK(g_ultrakill.enemy_orbitals_total == 1u && g_mock_beacon_calls == beacons_before_orb && beacon_spawn_logs == native_beacons_before_orb);
        float eimp0[3];
        memcpy(eimp0, g_skybox_orbitals.rounds[0].impact, 12);
        float edx = eimp0[0] - 100.0f, edy = eimp0[1] - 200.0f;
        CHECK(sqrtf(edx * edx + edy * edy) >= 21.9f); /* Survivable scatter >= 22 m! */
        CHECK(g_pillar_ring.count == 0 && beacon_spawn_logs == 0u);
        for (int step = 0; step < 20; ++step) {
            ServiceSkyboxOrbitalStrikes((uintptr_t)g_arena_game, 12, live_players, 1, 0.1f);
        }
        CHECK(g_recent_proj_count == 0u && g_mock_explosion_calls == 0u);
        for (int step = 0; step < 25; ++step) {
            ServiceSkyboxOrbitalStrikes((uintptr_t)g_arena_game, 12, live_players, 1, 0.1f);
        }
        CHECK(g_recent_proj_count==0u && g_mock_explosion_calls==CHAOS_MAX_ORBITAL_ROUNDS);
        for(int i=0;i<CHAOS_MAX_ORBITAL_ROUNDS;++i){
            const ChaosOrbitalSalvoRound* fired=&g_skybox_orbitals.rounds[i];
            CHECK(!fired->active && fired->pulse && fired->hull_id==2u && fired->generation==7u);
            CHECK(fired->origin[0]==790 && fired->origin[1]==-740 && fired->origin[2]==1010);
            CHECK(fired->explosion_type==(i==2?343u:213u));
        }
        CHECK(g_mock_explosion_calls >= 3u && skybox_orbital_logs >= 2u);

        ChaosSkyboxShipOrigin current_hull;
        CHECK(ChaosFindLiveHull(1,7,1,&current_hull));
        CHECK(!ChaosFindLiveHull(1,8,1,&current_hull));
        CHECK(!ChaosFindLiveHull(1,7,2,&current_hull));
        int prev_mode=g_client_host_empire_mode;
        g_client_host_empire_mode=1;
        CHECK(!ChaosFindLiveHull(1,7,1,&current_hull));
        g_client_host_empire_mode=prev_mode;
        char moved[512];
        snprintf(moved,sizeof moved,"session=%lu\ngeneration=7\nf=-510,660,860,venator,1\ncomplete=1\n",token);
        CHECK(WriteTextWithMtime(sky_file,moved,ChaosHullFileTime()-5));
        g_skybox_orbitals.file_mtime=0;
        LoadSkyboxOriginsFile();
        ChaosOrbitalSalvoRound* rd=g_skybox_orbitals.rounds;
        memset(rd,0,sizeof *rd);
        rd->active=1; rd->is_friendly=1; rd->generation=7; rd->hull_id=1; rd->fire_delay_s=5;
        strcpy(rd->hull_kind,"venator");
        ServiceSkyboxOrbitalStrikes((uintptr_t)g_arena_game,12,live_players,1,0.1f);
        CHECK(rd->active && rd->origin[0]==-510 && rd->origin[1]==660 && rd->origin[2]==860);
        /* A valid live hull cannot substitute for a rejected impact. */
        ChaosOrbitalSalvoRound saved_round=*rd;
        {
            unsigned prior_bolts=g_recent_proj_count, prior_impacts=g_mock_explosion_calls;
            unsigned prior_beacons=g_mock_beacon_calls;
            for(int i=0;i<CHAOS_MAX_ORBITAL_ROUNDS;++i)rd[i]=saved_round;
            rd[1].pulse=1;rd[1].active=0;
            ServiceSkyboxOrbitalStrikes((uintptr_t)g_arena_game,12,live_players,0,.1f);
            CHECK(orbital_no_living_pre==2 && orbital_no_living_post==1);
            for(int i=0;i<CHAOS_MAX_ORBITAL_ROUNDS;++i)CHECK(!rd[i].active);
            ServiceSkyboxOrbitalStrikes((uintptr_t)g_arena_game,12,live_players,0,.1f);
            CHECK(orbital_no_living_pre==2 && orbital_no_living_post==1);
            *rd=saved_round;
            ChaosClearSkyboxRounds("authority_handoff");
            ChaosClearSkyboxRounds("authority_handoff");
            CHECK(orbital_handoff==1 && !rd->active);
            CHECK(g_mock_beacon_calls==prior_beacons && g_recent_proj_count==prior_bolts &&
                  g_mock_explosion_calls==prior_impacts);
            printf("PASS orbital pre/post clear, idle repeat, authority cleanup, no payload and no marker\n");
        }
        /* Nested cancellation on any round must retire the entire lease.
         * The retiring native request cannot write a receipt into cleared state. */
        saved_round.fire_delay_s=0;
        saved_round.explosion_type=HF_EXPLOSION_ORBITAL_PRECISION_STRIKE_SHELL_IMPACT;
        saved_round.impact[0]=180;saved_round.impact[1]=280;saved_round.impact[2]=10;
        for(int point=0;point<3;point++) {
            for(int j=0;j<3;++j)rd[j]=saved_round;
            nested_delay=point;
            unsigned shots=g_mock_proj_calls,blasts=g_mock_explosion_calls;
            g_nested_payload=MockRetireRound;
            ServiceSkyboxOrbitalStrikes((uintptr_t)g_arena_game,12,live_players,1,.1f);
            CHECK(!g_nested_payload && g_mock_proj_calls==shots);
            CHECK(g_mock_explosion_calls==blasts+1u+(unsigned)point);
            for(int j=0;j<3;++j)CHECK(!rd[j].active && !rd[j].pulse);
        }
        CHECK(!stale_air);
        for(int failure=0;failure<6;++failure){
            *rd=saved_round;
            unsigned prior_impacts=g_mock_explosion_calls,prior_bolts=g_recent_proj_count;
            unsigned previous_pulse=g_orbit_pulse;
            OwnershipColdPackages();
            g_force_anchor_missing=failure==0;
            g_force_anchor_z_bad=failure==1;
            own_zero_damage=failure==2;
            own_refuse_queue=failure==3;
            if(failure==4)rd->impact[0]=100,rd->impact[1]=200;
            if(failure==5)g_mock_explosion_waits=-1;
            for(int k=0;k<12;++k)ServiceSkyboxOrbitalStrikes((uintptr_t)g_arena_game,12,live_players,1,.1f);
            g_force_anchor_missing=g_force_anchor_z_bad=own_zero_damage=own_refuse_queue=g_mock_explosion_waits=0;
            CHECK(!rd->active && !rd->pulse && g_orbit_pulse==previous_pulse);
            CHECK(g_mock_explosion_calls==prior_impacts+(failure==3) && g_recent_proj_count==prior_bolts);
        }
        *rd=saved_round;
        g_mock_explosion_waits=2;
        unsigned accepted_before=g_mock_explosion_calls;
        OwnershipColdPackages();
        for (int k=0;k<2;++k) {
            ServiceSkyboxOrbitalStrikes((uintptr_t)g_arena_game,12,live_players,1,.1f);
            CHECK(rd->active && !rd->pulse && g_mock_explosion_calls==accepted_before);
        }
        ServiceSkyboxOrbitalStrikes((uintptr_t)g_arena_game,12,live_players,1,.1f);
        CHECK(!rd->active && rd->pulse && g_mock_explosion_calls==accepted_before+1);
        *rd=saved_round;
        strcpy(rd->hull_kind,"providence");
        ServiceSkyboxOrbitalStrikes((uintptr_t)g_arena_game,12,live_players,1,.1f);
        CHECK(!rd->active);
        *rd=saved_round;
        unsigned before_lost=g_mock_explosion_calls, shots_before_lost=g_recent_proj_count;
        CHECK(WriteTextWithMtime(sky_file,moved,ChaosHullFileTime()-60000000ULL));
        LoadSkyboxOriginsFile();
        ServiceSkyboxOrbitalStrikes((uintptr_t)g_arena_game,12,live_players,1,0.1f);
        CHECK(!rd->active && !g_skybox_orbitals.live_friendly_count);
        CHECK(before_lost==g_mock_explosion_calls && shots_before_lost==g_recent_proj_count);
        *rd=saved_round;
        /* A missing hull can no longer leave a second, delayed damage step. */
        ServiceSkyboxOrbitalStrikes((uintptr_t)g_arena_game,12,live_players,1,.1f);
        CHECK(!rd->active && !rd->pulse && before_lost==g_mock_explosion_calls);
        ChaosClearSkyboxRounds("test_reset");
        CHECK(WriteTextWithMtime(sky_file,moved,ChaosHullFileTime()+100000000ULL));
        LoadSkyboxOriginsFile();
        CHECK(!g_skybox_orbitals.live_friendly_count);
        /* Clearing ChaosSkyboxOrigins.values to session=<token> resets live_friendly_count & live_enemy_count to 0 */
        char sky_clear[128];
        snprintf(sky_clear, sizeof sky_clear, "session=%lu\n", token);
        CHECK(WriteTextWithMtime(sky_file, sky_clear, ChaosHullFileTime()-2));
        LoadSkyboxOriginsFile();
        CHECK(g_skybox_orbitals.live_friendly_count == 0 && g_skybox_orbitals.live_enemy_count == 0);

        /* Re-load live origins, then verify ResetMissionState zeroes live_friendly_count, live_enemy_count, and file_mtime */
        CHECK(WriteTextWithMtime(sky_file, sky_payload, ChaosHullFileTime()-1));
        LoadSkyboxOriginsFile();
        CHECK(g_skybox_orbitals.live_friendly_count == 1 && g_skybox_orbitals.live_enemy_count == 1 &&
              g_skybox_orbitals.file_mtime != 0ULL);
        g_client_host_empire_mode=1;
        snprintf(moved,sizeof moved,"session=%lu\ngeneration=11\nf=500,700,900,isd,4\ncomplete=1\n",token);
        CHECK(WriteTextWithMtime(sky_file,moved,ChaosHullFileTime()-10));
        g_skybox_orbitals.file_mtime=0;
        LoadSkyboxOriginsFile();
        CHECK(ChaosFindLiveHull(1,11,4,&current_hull) && !strcmp(current_hull.kind,"isd"));
        CHECK(!ChaosFindLiveHull(0,11,4,&current_hull));
        g_skybox_orbitals.cooldown_s=.05f;
        g_skybox_orbitals.next_side_friendly=0;
        accepted_before=g_mock_explosion_calls;
        unsigned pulse_before=g_orbit_pulse;
        for (int k=0;k<40;++k)ServiceSkyboxOrbitalStrikes((uintptr_t)g_arena_game,12,live_players,1,.1f);
        CHECK(g_mock_explosion_calls==accepted_before+3 && g_orbit_pulse==pulse_before+3);
        CHECK(g_mock_explosion_type==343 && !g_recent_proj_count);
        g_client_host_empire_mode=prev_mode;
        CHECK(!ChaosFindLiveHull(1,11,4,&current_hull));
        DeleteFileA(sky_file);
    }

    /* ResetMissionState despawns active Gunships AND zeroes skybox live_friendly_count/live_enemy_count/file_mtime */
    unsigned rem_gs_before = g_remove_entity_calls;
    ResetMissionState();
    CHECK(g_remove_entity_calls >= rem_gs_before + 2u);
    CHECK(g_air_runs.gunship_entities[0] == 0u && g_air_runs.gunship_entities[1] == 0u);
    CHECK(g_air_runs.sortie_ring_count == 0);
    {
        char sortie_file[2048];
        snprintf(sortie_file, sizeof sortie_file, "%s\\Clonedivers\\ChaosAirSorties.values", fixture);
        FILE* sf = fopen(sortie_file, "rb");
        CHECK(sf != NULL);
        char sbuf[256] = {0};
        size_t sgot = fread(sbuf, 1, sizeof sbuf - 1u, sf);
        fclose(sf);
        sbuf[sgot] = 0;
        char want_reset[64];
        snprintf(want_reset, sizeof want_reset, "session=%lu\nstate=0\n", token);
        CHECK(strcmp(sbuf, want_reset) == 0); /* Lua destroys every live sortie aircraft on teardown */
    }
    CHECK(g_skybox_orbitals.live_friendly_count == 0 &&
          g_skybox_orbitals.live_enemy_count == 0 &&
          g_skybox_orbitals.file_mtime == 0ULL);

    /* 6. Review Item #2: Multi-battalion promotion + DrainTheaterSpawnQueue strictly preserve 546 reserve! */
    {
        /* Original-row pressure route; modern solo ownership covered separately. */
        unsigned pressure_role=role;role=HF_SESSION_HOST;
        ProveChaosRuntime();
        for (int f = 0; f < CHAOS_FACTIONS; ++f) {
            CHECK(ResolveCuratedRosterForFaction((uintptr_t)g_arena_game, f) == 1);
            g_preload_built[f] = 1;
            g_faction_resident[f] = 1;
        }
        g_native_faction = CHAOS_SQUIDS;
        landed = 1u;
        config.enabled = 1;
        memset(g_emgr_mem + UK_EM_DESCRIPTORS_OFF, 0, 600u * 24u);
        memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 0u, &av_res, 8u);
        memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 8u, &av_eid, 4u);
        for (uint32_t i = 1u; i <= 515u; ++i) {
            uint64_t r = 0x905809a4c28d8a45ull;
            uint32_t e = 72000u + i;
            memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)i * 24u + 0u, &r, 8u);
            memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)i * 24u + 8u, &e, 4u);
        }
        g_em_snap.valid = 0;
        ChaosRefreshEmSnapshot((uintptr_t)g_arena_game, clock_state.age + 2.0);
        CHECK(g_em_snap.walking_ai_slots == 515u);

        ChaosSpawnQueueReset(&g_spawn_queue);
        memset(g_ultrakill.battalions, 0, sizeof g_ultrakill.battalions);
        for (int b = 0; b < 2; ++b) {
            g_ultrakill.battalions[b].active = 1u;
            g_ultrakill.battalions[b].faction = CHAOS_BOTS;
            g_ultrakill.battalions[b].unit_count = 20u;
            g_ultrakill.battalions[b].ttl = 60.0f;
            g_ultrakill.battalions[b].pos[0] = 180.0f; /* 80 m < 135 m from player (100, 200) */
            g_ultrakill.battalions[b].pos[1] = 200.0f;
            g_ultrakill.battalions[b].pos[2] = 10.0f;
        }
        /* Deferred virtual groups now participate in composition. Balance the
         * other foreign share so this fixture isolates headroom, not a deficit. */
        g_ultrakill.battalions[2].active = 1u;
        g_ultrakill.battalions[2].faction = CHAOS_BUGS;
        g_ultrakill.battalions[2].unit_count = 40u;
        g_ultrakill.battalions[2].ttl = 60.0f;
        g_ultrakill.battalions[2].pos[0] = 600.0f;
        g_ultrakill.battalions[2].pos[1] = 600.0f;
        g_last_chaos_transport_age = -1000.0;
        g_last_faction_transport_age[CHAOS_BOTS] = -1000.0;
        ServiceVirtualBattalions((uintptr_t)g_arena_game, CHAOS_SQUIDS, 12, live_players, 1, 0.1f);
        /* Battalion 0 promotes diegetically (12 on 2 CIS Dropships + 8 touchdown escort = 20); Battalion 1 sees 515 + 8 + 12 + 24 = 559 > 546 and holds! */
        CHECK(g_ultrakill.battalions[0].active == 0u && g_ultrakill.battalions[1].active == 1u);
        CHECK(g_tracker.reserved[CHAOS_BOTS] == 12 && g_spawn_queue.count == 8u);
        ServiceChaosDropZones((uintptr_t)g_arena_game, 1);
        if (g_pending.active) {
            ChaosTrackerReleaseUnusedReservations(&g_tracker, g_pending.faction);
            memset(&g_pending, 0, sizeof g_pending);
        }

        /* Populate up to 544 walking AI with 6 background jobs + 4 wave-overflow jobs behind them:
         * DrainTheaterSpawnQueue drains 2 background jobs (544 -> 546), holds the remaining 4 background jobs,
         * and drains all 4 wave-overflow jobs (546 -> 550 < 560)! */
        for (uint32_t i = 516u; i <= 544u; ++i) {
            uint64_t r = 0x905809a4c28d8a45ull;
            uint32_t e = 72000u + i;
            memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)i * 24u + 0u, &r, 8u);
            memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)i * 24u + 8u, &e, 4u);
        }
        ChaosSpawnQueueReset(&g_spawn_queue);
        float anch_bg[3] = {210.0f, 200.0f, 12.0f};
        CHECK(FixtureEnqueuePlatoon(CHAOS_BOTS, 12, 6, 0x3Cu, anch_bg, live_players[0]) == 6);
        CHECK(FixtureEnqueuePlatoonEx(CHAOS_BOTS, 12, 4, 0x3Cu, anch_bg, live_players[0], 1u) == 4);
        CHECK(g_spawn_queue.count == 10u);

        /* This fixture measures reserve accounting; optional heavy packages are
         * deliberately absent, so use explicit infantry jobs. */
        for (uint32_t q = 0; q < g_spawn_queue.count; ++q)
            g_spawn_queue.jobs[(g_spawn_queue.head + q) % UK_SPAWN_QUEUE_CAP].row_slot = 0u;

        unsigned r_before_mix = g_roster_calls;
        clock_state.age+=8; /* Both staggered groups are now eligible. */
        g_recent_frame_dt = 0.016f;
        /* Keep snapshot live across frames without overwriting with mock descriptors mid-drain */
        g_em_snap.valid = 0;
        ChaosRefreshEmSnapshot((uintptr_t)g_arena_game, clock_state.age + 5.0);
        CHECK(g_em_snap.walking_ai_slots == 544u);
        for (int step = 0; step < 5; ++step) {
            g_em_snap.captured_age = clock_state.age; /* keep cached EM counters advancing cleanly across steps */
            DrainTheaterSpawnQueue((uintptr_t)g_arena_game, (uintptr_t)g_director_mem);
        }
        CHECK(g_roster_calls - r_before_mix == 6u); /* 2 background (544->546) + 4 wave_overflow (546->550)! */
        CHECK(g_em_snap.walking_ai_slots == 550u && g_spawn_queue.count == 4u); /* 4 background jobs preserved in queue! */
        for (uint32_t qi = 0u; qi < g_spawn_queue.count; ++qi) {
            uint32_t qidx = (g_spawn_queue.head + qi) % UK_SPAWN_QUEUE_CAP;
            CHECK(g_spawn_queue.jobs[qidx].is_wave_overflow == 0u);
        }
        ChaosSpawnQueueReset(&g_spawn_queue);
        memset(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 1u * 24u, 0, 560u * 24u);
    role=pressure_role;
    }

    /* 7. Review Item #1 (P1): Co-op joiner aux preloading (CHAOS_ENTITY_GUNSHIP in BuildPreloadList + 0x08/0x10/0x20 bits)
     *    and Host late-joiner barrier gating native air sorties, Gunships, and AT-TE while keeping cannon rakes active! */
    {
        /* Wire CHAOS_ENTITY_GUNSHIP & CHAOS_ENTITY_EXO49_ATTE package lookups */
        g_lookup_hashes[g_lookup_count] = CHAOS_ENTITY_GUNSHIP;
        g_lookup_recs[g_lookup_count].pkg0 = 0xAA77000100000001ULL;
        g_lookup_recs[g_lookup_count].pkg1 = 0xAA77000100000002ULL;
        ++g_lookup_count;
        g_lookup_hashes[g_lookup_count] = CHAOS_ENTITY_EXO49_ATTE;
        g_lookup_recs[g_lookup_count].pkg0 = 0xEE49000100000001ULL;
        g_lookup_recs[g_lookup_count].pkg1 = 0ULL;
        ++g_lookup_count;

        /* Verify BuildPreloadList(CHAOS_BOTS) includes both gunship packages */
        memset(g_preload_built, 0, sizeof g_preload_built);
        memset(g_preload_count, 0, sizeof g_preload_count);
        BuildPreloadList((uintptr_t)g_arena_game, CHAOS_BOTS);
        int found_gs0 = 0, found_gs1 = 0;
        for (int pi = 0; pi < g_preload_count[CHAOS_BOTS]; ++pi) {
            if (g_preload_pkgs[CHAOS_BOTS][pi] == 0xAA77000100000001ULL) found_gs0 = 1;
            if (g_preload_pkgs[CHAOS_BOTS][pi] == 0xAA77000100000002ULL) found_gs1 = 1;
        }
        CHECK(found_gs0 == 1 && found_gs1 == 1);
        int prior_mode = g_client_host_empire_mode;
        int count = g_preload_count[CHAOS_BOTS];
        uint64_t preload[sizeof g_preload_pkgs[0] / sizeof(uint64_t)];
        memcpy(preload, g_preload_pkgs[CHAOS_BOTS], sizeof preload);
        g_client_host_empire_mode = 1;
        g_preload_count[CHAOS_BOTS] = g_preload_built[CHAOS_BOTS] = 0;
        BuildPreloadList((uintptr_t)g_arena_game, CHAOS_BOTS);
        CHECK(g_preload_count[CHAOS_BOTS] == count - 2);
        for (int i=0, j=0; i<count; ++i) {
            if (preload[i] == 0xAA77000100000001ULL || preload[i] == 0xAA77000100000002ULL) continue;
            CHECK(g_preload_pkgs[CHAOS_BOTS][j++] == preload[i]);
        }
        g_client_host_empire_mode = prior_mode;

        /* Verify Joiner preloads foreign + aux bundles unconditionally in HF_STATE_MISSION EVEN when joiner-local
         * config.enabled, air_runs_enabled, and atte_walker_support are all 0, advertising 0x08 | 0x10 | 0x20! */
        ResetMissionState();
        uint64_t peers_coop[4] = {1001ULL, 2002ULL, 0ULL, 0ULL};
        SetMockLobbyPeers(2u, peers_coop);
        role = HF_SESSION_JOINER;
        previous_role = 0u;
        state = game_state = HF_STATE_MISSION;
        config.enabled = 0;
        config.air_runs_enabled = 0;
        config.atte_walker_support = 0;
        g_mock_send_calls = 0u;
        Seconds(12);
        CHECK(g_air_runs.eagle_pkg_resident == 1 && g_air_runs.gunship_pkg_resident == 1 && g_atte.pkg_resident == 1);
        ChaosPeerMsg jmsg = {0};
        memcpy(&jmsg, g_mock_last_send_buf, sizeof jmsg);
        uint8_t want_aux = CHAOS_RES_MASK_EAGLE | CHAOS_RES_MASK_ATTE | CHAOS_RES_MASK_GUNSHIP;
        CHECK(ChaosPeerMsgValid(&jmsg) && jmsg.in_mission == 1u && (jmsg.resident_mask & want_aux) == want_aux);

        /* Verify Co-op Host strictly fail-closed holds native air sorties, Gunship hull, and AT-TE hull
         * BOTH initially AND past >35s (45s > 30s preload grace & > 10s hello grace) while a connected peer lacks aux bits! */
        ResetMissionState();
        SetMockLobbyPeers(2u, peers_coop);
        role = HF_SESSION_HOST;
        previous_role = 1u;
        state = game_state = HF_STATE_MISSION;
        ProveChaosRuntime();
        for (int f = 0; f < CHAOS_FACTIONS; ++f) {
            ResolveCuratedRosterForFaction((uintptr_t)g_arena_game, f);
            g_preload_built[f] = 1;
            g_faction_resident[f] = 1;
        }
        landed = 1u;
        g_native_faction = CHAOS_SQUIDS;
        config.enabled = 1;
        config.air_runs_enabled = 1;
        config.atte_walker_support = 1;
        g_air_runs.eagle_pkg_requested = g_air_runs.eagle_pkg_resident = 1;
        g_air_runs.gunship_pkg_requested = g_air_runs.gunship_pkg_resident = 1;
        g_atte.pkg_requested = g_atte.pkg_resident = 1;
        g_em_snap.valid = 0;

        /* Late-joiner 2002 enters mission with faction bits 0x7 set, but aux bits 0x38 NOT resident yet */
        HfMessageEvent pev = {0};
        pev.info.size = sizeof pev;
        pev.info.kind = HF_ON_MESSAGE;
        pev.from = 2002ULL;
        ChaosPeerMsg pm_no_aux = {CHAOS_SYNC_MAGIC, CHAOS_SYNC_VERSION, CHAOS_MSG_PEER_STATUS, 0x07u, 1u, {0}, g_mission_epoch};
        memcpy(pev.data, &pm_no_aux, sizeof pm_no_aux);
        pev.bytes = sizeof pm_no_aux;
        OnMessage(self, (const HfEventInfo*)&pev, NULL);
        /* The late joiner is alive on this HOST fixture, not an unknown PM slot.
         * Populate its real avatar/network so native ownership lineage is complete. */
        {uint32_t life=3,network=2,avatar=61001;uint64_t resource=0x4d1c334d294dfa97ULL;
         memcpy(g_pm_mem+0x2e0+0x38,&life,4);memcpy(g_pm_mem+0x3a8+0x20,&network,4);
         g_em_net_buckets[network%32].k=network;g_em_net_buckets[network%32].v=1900;
         memcpy(g_emgr_mem+UK_EM_DESCRIPTORS_OFF+1900u*24u,&resource,8);
         memcpy(g_emgr_mem+UK_EM_DESCRIPTORS_OFF+1900u*24u+8u,&avatar,4);}


        g_air_runs.friendly_cd_s = 0.05f;
        g_air_runs.enemy_cd_s = 0.05f;
        g_air_runs.gunship_cd_s = 0.05f;
        g_atte.spawn_retry_s = 0.0f;
        g_mock_beacon_calls = 0u;
        g_ultrakill.enemy_gunships_spawned_total = 0u;
        unsigned proj_before_hold = g_mock_proj_calls;
        g_ultrakill.friendly_air_runs_total = 0u; /* Explicit cannon profile for this peer-barrier assertion. */
        uint32_t seq_hold = g_air_sortie_seq;

        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
        ServiceAutonomousAtteWalker((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
        CHECK(g_mock_beacon_calls == 0u && g_air_sortie_seq == seq_hold);
        CHECK(g_ultrakill.enemy_gunships_spawned_total == 0u);
        CHECK(g_atte.active == 0 && g_atte.entity == 0u);
        CHECK(g_mock_proj_calls == proj_before_hold);

        /* Advance clock >35s (45s > CHAOS_PEER_PRELOAD_GRACE_S 30s & > CHAOS_LATE_JOIN_HELLO_S 10s):
         * PeersReadyForAuxMask MUST stay strictly fail-closed with NO fail-open timeout and NO unverified rakes! */
        clock_state.age += 45.0;
        g_em_snap.valid = 0;
        g_air_runs.strafe_burst_rem = 0;
        g_air_runs.friendly_cd_s = 0.05f;
        g_air_runs.enemy_cd_s = 0.05f;
        g_air_runs.gunship_cd_s = 0.05f;
        g_atte.spawn_retry_s = 0.0f;
        unsigned proj_before_45s = g_mock_proj_calls;
        g_ultrakill.friendly_air_runs_total = 0u;
        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
        ServiceAutonomousAtteWalker((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
        CHECK(g_mock_beacon_calls == 0u && g_air_sortie_seq == seq_hold);
        CHECK(g_ultrakill.enemy_gunships_spawned_total == 0u);
        CHECK(g_atte.active == 0 && g_atte.entity == 0u);
        CHECK(g_mock_proj_calls == proj_before_45s);

        /* Also verify a silent connected peer (!hello_seen) past 45s fails closed for aux bundles */
        uint64_t peers_silent[4] = {1001ULL, 2002ULL, 3003ULL, 0ULL};
        SetMockLobbyPeers(3u, peers_silent);
        ReconcilePeers((uintptr_t)g_arena_game);
        clock_state.age += 45.0;
        CHECK(PeersReadyForAuxMask((uintptr_t)g_arena_game, CHAOS_RES_MASK_EAGLE) == 0);
        SetMockLobbyPeers(2u, peers_coop);
        ReconcilePeers((uintptr_t)g_arena_game);

        /* Joiner finishes aux bundle preload -> sends 0x07 | 0x38 -> Host immediately dispatches all three! */
        ChaosPeerMsg pm_all_ready = {CHAOS_SYNC_MAGIC, CHAOS_SYNC_VERSION, CHAOS_MSG_PEER_STATUS,
                                     (uint8_t)(0x07u | want_aux), 1u, {0}, g_mission_epoch};
        memcpy(pev.data, &pm_all_ready, sizeof pm_all_ready);
        OnMessage(self, (const HfEventInfo*)&pev, NULL);

        g_air_runs.strafe_burst_rem = 0;
        g_air_runs.friendly_cd_s = 0.05f;
        g_air_runs.enemy_cd_s = 0.05f;
        g_air_runs.gunship_cd_s = 0.05f;
        g_atte.spawn_retry_s = 0.0f;
        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
        ServiceAutonomousAtteWalker((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
        CHECK(g_mock_beacon_calls == 0u && g_air_sortie_seq == seq_hold + 1u);
        CHECK(g_ultrakill.enemy_gunships_spawned_total == 1u &&
              g_air_runs.gunship_entities[0] != 0u &&
              g_air_runs.gunship_net_ids[0] != 0u);
        PublishSharedState(0);
        ChaosSharedState pub_gs_st = {0};
        memcpy(&pub_gs_st, g_mock_share_val, sizeof pub_gs_st);
        CHECK(ChaosSharedStateValid(&pub_gs_st) &&
              pub_gs_st.gunship_net_ids[0] == g_air_runs.gunship_net_ids[0]);
        CHECK(g_atte.active == 1 && g_atte.entity != 0u);
        DespawnActiveGunships((uintptr_t)g_arena_game);
        DespawnAtteWalkerIfActive((uintptr_t)g_arena_game);
        uint64_t solo_peers[4] = {1001ULL, 0ULL, 0ULL, 0ULL};
        SetMockLobbyPeers(1u, solo_peers);
    }

    /* 8. Review Round-2/3: Host migration resolves ONLY cross-machine gunship_net_ids via entity_of_network
     *    (strictly fail-closed on net_id==0 / unmapped net_id so colliding native Automaton Gunships are NEVER
     *    adopted or deleted), supports lazy net_id resolution, and passive client ResetMissionState() does 0 removals! */
    {
        ResetMissionState();
        role = HF_SESSION_JOINER;
        previous_role = 0u;
        state = game_state = HF_STATE_MISSION;
        ProveChaosRuntime();
        landed = 1u;
        config.enabled = 1;
        config.air_runs_enabled = 1;

        /* Populate 2 Chaos-owned gunships (81001 via net_id 19, 81002 via delayed net_id 20) +
         * 1 NATIVE Automaton Gunship (81999) in EM whose integer ID matches an old-host local entity ID! */
        const uint32_t gs_all[3] = {81001u, 81002u, 81999u};
        for (int k = 0; k < 3; ++k) {
            uint64_t r = CHAOS_ENTITY_GUNSHIP;
            uint32_t e = gs_all[k];
            memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)(10 + k) * 24u + 0u, &r, 8u);
            memcpy(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (size_t)(10 + k) * 24u + 8u, &e, 4u);
        }
        g_em_net_buckets[19u % 32u].k = 19u;
        g_em_net_buckets[19u % 32u].v = 10u; /* net_id 19 -> EM slot 10 -> client local entity 81001u */
        g_em_net_buckets[20u % 32u].k = 0xFFFFFFFFu;
        g_em_net_buckets[20u % 32u].v = 0xFFFFFFFFu; /* net_id 20 not yet replicated at migration instant */
        g_em_net_buckets[28u % 32u].k = 0xFFFFFFFFu;
        g_em_net_buckets[28u % 32u].v = 0xFFFFFFFFu; /* unmapped net_id 28 */

        CHECK(ResolveSharedGunshipEntity(0u) == 0u);
        CHECK(ResolveSharedGunshipEntity(0x7FFFu) == 0u);
        CHECK(ResolveSharedGunshipEntity(0xFFFFFFFFu) == 0u);
        CHECK(ResolveSharedGunshipEntity(28u) == 0u);
        CHECK(ResolveSharedGunshipEntity(19u) == 81001u);

        /* Client OnSpawn for native Automaton Gunship 81999 MUST NOT adopt it! */
        HfSpawnEvent native_gev = {0};
        native_gev.info.size = sizeof native_gev;
        native_gev.entity = 81999u;
        native_gev.network = 29u;
        native_gev.resource = CHAOS_ENTITY_GUNSHIP;
        native_gev.authority = 0;
        OnSpawn(self, (const HfEventInfo*)&native_gev, NULL);
        CHECK(g_air_runs.gunship_entities[0] == 0u && g_air_runs.gunship_entities[1] == 0u);

        /* Sub-case A: shared_net_id == 0 (or unmapped) while native gunship 81999 is live in EM ->
         * strictly fail-closed: NEITHER adoption NOR CallRemoveEntity occurs even under Empire-mode cleanup! */
        ChaosSharedState zero_st = {0};
        zero_st.magic = CHAOS_SYNC_MAGIC;
        zero_st.host_peer = 1001ULL;
        zero_st.version = CHAOS_SYNC_VERSION;
        zero_st.native_faction = CHAOS_BOTS;
        zero_st.landed = 1u;
        zero_st.epoch = g_mission_epoch;
        zero_st.gunship_net_ids[0] = 0u;
        zero_st.gunship_net_ids[1] = 28u; /* unmapped */
        HfShareEvent mig_sev = {0};
        mig_sev.info.size = sizeof mig_sev;
        mig_sev.info.kind = HF_ON_SHARE;
        mig_sev.key = CHAOS_SHARE_KEY_STATE;
        mig_sev.bytes = sizeof zero_st;
        memcpy(mig_sev.value, &zero_st, sizeof zero_st);
        OnShare(self, (const HfEventInfo*)&mig_sev, NULL);
        CHECK(g_air_runs.gunship_entities[0] == 0u && g_air_runs.gunship_entities[1] == 0u);

        unsigned rem_before_zero_mig = g_remove_entity_calls;
        role = HF_SESSION_SOLO;
        HandleHostMigration(0u, 1u);
        previous_role = 1u;
        CHECK(g_air_runs.gunship_entities[0] == 0u && g_air_runs.gunship_entities[1] == 0u);
        CHECK(g_remove_entity_calls == rem_before_zero_mig);
        InterlockedExchange(&g_empire_mode_active, 1L);
        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
        CHECK(g_remove_entity_calls == rem_before_zero_mig); /* Native 81999 untouched! */
        CHECK(EntityAlive(81999u, NULL) == 1);
        InterlockedExchange(&g_empire_mode_active, 0L);

        /* Sub-case B: net_id 19 resolved immediately (81001) + net_id 20 resolved lazily 1 tick after migration (81002),
         * while native gunship 81999 remains completely untouched! */
        role = HF_SESSION_JOINER;
        HandleHostMigration(1u, 0u);
        previous_role = 0u;
        ChaosSharedState mig_st = {0};
        mig_st.magic = CHAOS_SYNC_MAGIC;
        mig_st.host_peer = 1001ULL;
        mig_st.version = CHAOS_SYNC_VERSION;
        mig_st.native_faction = CHAOS_BOTS;
        mig_st.landed = 1u;
        mig_st.epoch = g_mission_epoch;
        mig_st.gunship_net_ids[0] = 19u; /* resolved immediately to 81001u */
        mig_st.gunship_net_ids[1] = 20u; /* resolves lazily next tick to 81002u */
        mig_sev.bytes = sizeof mig_st;
        memcpy(mig_sev.value, &mig_st, sizeof mig_st);
        OnShare(self, (const HfEventInfo*)&mig_sev, NULL);
        CHECK(g_air_runs.gunship_entities[0] == 81001u && g_air_runs.gunship_entities[1] == 0u);

        unsigned rem_before_mig = g_remove_entity_calls;
        role = HF_SESSION_SOLO;
        HandleHostMigration(0u, 1u);
        previous_role = 1u;
        CHECK(g_air_runs.gunship_entities[0] == 81001u &&
              g_air_runs.gunship_entities[1] == 0u &&
              g_air_runs.gunship_net_ids[1] == 20u);
        CHECK(g_remove_entity_calls == rem_before_mig);

        /* Replication finishes for net_id 20 -> EM slot 11 (81002u): lazy resolution adopts 81002u on next tick! */
        g_em_net_buckets[20u % 32u].k = 20u;
        g_em_net_buckets[20u % 32u].v = 11u;
        g_air_runs.gunship_pkg_requested = g_air_runs.gunship_pkg_resident = 1;
        g_air_runs.gunship_cd_s = 0.05f;
        uint32_t spawned_before_mig_tick = g_ultrakill.enemy_gunships_spawned_total;
        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
        CHECK(g_air_runs.gunship_entities[0] == 81001u && g_air_runs.gunship_entities[1] == 81002u);
        CHECK(g_ultrakill.enemy_gunships_spawned_total == spawned_before_mig_tick); /* Cap of 2 enforced! */
        CHECK(EntityAlive(81999u, NULL) == 1);

        /* Switching to Empire mode despawns ONLY the 2 Chaos-owned gunships (81001, 81002) — native 81999 stays alive! */
        unsigned rem_before_emp = g_remove_entity_calls;
        InterlockedExchange(&g_empire_mode_active, 1L);
        ServiceTacticalAirRuns((uintptr_t)g_arena_game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, live_players, 1, 0.1f);
        CHECK(g_remove_entity_calls == rem_before_emp + 2u);
        CHECK(g_air_runs.gunship_entities[0] == 0u && g_air_runs.gunship_entities[1] == 0u);
        CHECK(EntityAlive(81999u, NULL) == 1);
        uint32_t native_slot_eid = 0u;
        memcpy(&native_slot_eid, g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 12u * 24u + 8u, 4u);
        CHECK(native_slot_eid == 81999u);
        InterlockedExchange(&g_empire_mode_active, 0L);

        /* Passive client ResetMissionState() MUST NOT call CallRemoveEntity on replicated gunships or AT-TE! */
        role = HF_SESSION_JOINER;
        previous_role = 0u;
        g_air_runs.gunship_entities[0] = 81999u;
        g_air_runs.gunship_entities[1] = 81002u;
        g_atte.active = 1;
        g_atte.entity = 44011u;
        unsigned rem_client_reset = g_remove_entity_calls;
        ResetMissionState();
        CHECK(g_remove_entity_calls == rem_client_reset);
        CHECK(g_air_runs.gunship_entities[0] == 0u && g_air_runs.gunship_entities[1] == 0u);
        CHECK(g_atte.active == 0 && g_atte.entity == 0u);
        CHECK(EntityAlive(81999u, NULL) == 1);

        /* A passive observation is not ownership. A cached network ID can
         * map to a different local occupant before migration is validated.
         * A retry can also leave the previous shared row readable. */
        state = game_state = HF_STATE_MISSION;
        g_em_net_buckets[29u].k = 29u;
        g_em_net_buckets[29u].v = 12u;
        mig_st.epoch = g_mission_epoch;
        mig_st.gunship_net_ids[0] = 29u;
        mig_st.gunship_net_ids[1] = 28u; /* pending */
        memcpy(mig_sev.value, &mig_st, sizeof mig_st);
        OnShare(self, (const HfEventInfo*)&mig_sev, NULL);
        CHECK(g_shared_applied && g_air_runs.gunship_entities[0] == 81999u);
        CHECK(g_air_runs.gunship_net_ids[1] == 28u);
        role = HF_SESSION_HOST;
        CHECK(MockShareSet(self, CHAOS_SHARE_KEY_STATE, &mig_st, sizeof mig_st) == 0);
        game_state = HF_STATE_PREPARE_MISSION;
        Tick(self, .016f, NULL);
        CHECK(state == HF_STATE_PREPARE_MISSION && previous_role == 1u);
        CHECK(g_remove_entity_calls == rem_client_reset && EntityAlive(81999u, NULL));
        CHECK(!g_air_runs.gunship_net_ids[0] && !g_air_runs.gunship_net_ids[1]);
        CHECK(!g_air_runs.gunship_entities[0] && !g_air_runs.gunship_entities[1]);
        ChaosSharedState fresh = {0};
        CHECK(MockShareGet(self, CHAOS_SHARE_KEY_STATE, &fresh, sizeof fresh) == sizeof fresh);
        CHECK(fresh.epoch == g_mission_epoch && !fresh.gunship_net_ids[0] && !fresh.gunship_net_ids[1]);
        g_em_net_buckets[29u].k = g_em_net_buckets[29u].v = 0xFFFFFFFFu;
        state = game_state = HF_STATE_MISSION;

        role = HF_SESSION_SOLO;
        previous_role = 1u;
        g_em_net_buckets[19u % 32u].k = 0xFFFFFFFFu;
        g_em_net_buckets[19u % 32u].v = 0xFFFFFFFFu;
        g_em_net_buckets[20u % 32u].k = 0xFFFFFFFFu;
        g_em_net_buckets[20u % 32u].v = 0xFFFFFFFFu;
        memset(g_emgr_mem + UK_EM_DESCRIPTORS_OFF + 10u * 24u, 0, 3u * 24u);
        ResetMissionState();
    }

    api->add_entity = NULL;
    api->add_stratagem = NULL;
    api->stratagem_row = NULL;
    g_mock.activate_beacon_override = NULL;
    memset(g_arena_game + UK_CONTEXT_RVA, 0, 8u);
    free(mock_ctx);
    free(mock_lg);
}

static void TestDisappearanceTelemetryBoundedAndReadFree(void)
{
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT,11u); ResetMockCountersAndModState();
    role=HF_SESSION_SOLO;game_state=HF_STATE_MISSION;g_native_faction=CHAOS_BUGS;
    trace_birth_logs=trace_queue_logs=trace_prune_logs=trace_overflow_logs=trace_summary_logs=0;
    ChaosTraceReset(); unsigned reads=trace_read_calls;
    double old_age=clock_state.age;
    clock_state.age=1.0;
    journal_lines=journal_truncated=journal_total=journal_rows=0;
    for(unsigned i=0;i<2048u;++i){
        ChaosTraceBirthSource(2,0xff000000u+i,UINT64_MAX,i%4u,i);
        if((i%4u)==3u){
            ChaosJournalPump(0);
            unsigned sent=journal_lines;
            ChaosJournalPump(0);
            CHECK(sent==journal_lines);
            clock_state.age+=0.125;
        }
    }
    CHECK(g_journal.seen==2048u && g_journal.births[2]==2048u && journal_rows==2048u);
    CHECK(!g_journal.dropped && !g_journal.count && !journal_truncated && journal_lines==512u);
    for(unsigned i=0;i<CHAOS_JOURNAL_CAP+7u;++i)
        ChaosJournalAdd('N',2,UINT32_MAX,UINT64_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX);
    CHECK(g_journal.dropped==7u && g_journal.highwater==CHAOS_JOURNAL_CAP);
    CHECK(g_journal.seen==g_journal.sent+g_journal.dropped+g_journal.count);
    ChaosTraceReset();
    CHECK(!journal_truncated && journal_total==1 && journal_lines<=520u);
    CHECK(trace_read_calls==reads && !g_journal.count && !g_journal.sent);
    clock_state.age=old_age;
    g_trace.active_job=42u;
    for(unsigned i=0;i<CHAOS_TRACE_LIMIT+5u;++i) ChaosTraceBirth(CHAOS_BOTS,100u+i,0x53d8919d7b8abd67ull);
    CHECK(trace_birth_logs==CHAOS_TRACE_LIMIT && trace_overflow_logs==1u && g_trace.suppressed[0]==5u);
    CHECK(trace_read_calls==reads);
    ChaosTraceReset();CHECK(trace_summary_logs==1u && g_trace.active_job==0u && g_trace.emitted[0]==0u);
    ChaosTraceQueue(42u,CHAOS_BOTS,6u,0x53d8919d7b8abd67ull,949u,1);
    CHECK(strstr(last_trace_log,"job=42") && strstr(last_trace_log,"returned_entity=949"));
    CHECK(trace_read_calls==reads);
    /* Real successful callback logs once, duplicates do not spend trace budget. */
    HfSpawnEvent ev={0};ev.info.size=sizeof ev;ev.entity=949u;ev.resource=0x53d8919d7b8abd67ull;ev.authority=1u;
    g_trace.active_job=42u;OnSpawn(self,(const HfEventInfo*)&ev,NULL);g_trace.active_job=0u;
    CHECK(g_tracker.total_live==1 && trace_birth_logs==CHAOS_TRACE_LIMIT+1u);
    CHECK(strstr(last_trace_log,"entity=949") && strstr(last_trace_log,"queue_job=42"));
    unsigned births=trace_birth_logs;OnSpawn(self,(const HfEventInfo*)&ev,NULL);
    CHECK(trace_birth_logs==births && g_tracker.total_live==1);
    CHECK(g_journal.count==1 && g_journal.rows[0].tag=='B' &&
          g_journal.rows[0].entity==949 && g_journal.rows[0].a==42);
    /* Existing liveness result is identical with tracing on/off; no extra native read. */
    int (*saved)(uint32_t)=g_mock.alive_override;g_mock.alive_override=NULL;
    ChaosBulkAliveCtx ctx={0};ctx.gens_ok=1;ctx.ent_size=1000u;ctx.gens[949]=1u;
    unsigned prune_before=trace_prune_logs;reads=trace_read_calls;
    g_trace.pruning=0;CHECK(EntityAlive(949u,&ctx)==0 && trace_prune_logs==prune_before);
    g_em_snap.valid=0;g_trace.pruning=1;CHECK(EntityAlive(949u,&ctx)==0);
    CHECK(trace_prune_logs==prune_before+1u && strstr(last_trace_log,"bulk_generation_mismatch") && strstr(last_trace_log,"cached_em_present=-1"));
    CHECK(trace_read_calls==reads);
    ctx.gens[949]=0u;CHECK(EntityAlive(949u,&ctx)==1 && trace_prune_logs==prune_before+1u);
    /* Cached descriptor evidence is labeled stale, and never refreshed by telemetry. */
    g_em_snap.valid=1;g_em_snap.em_cap=1;g_em_snap.captured_age=2;clock_state.age=5;
    memset(g_em_snap.raw,0,UK_EM_DESCRIPTOR_STRIDE);memcpy(g_em_snap.raw,&ev.resource,8);memcpy(g_em_snap.raw+8,&ev.entity,4);
    ctx.gens[949]=1;CHECK(EntityAlive(949u,&ctx)==0);
    CHECK(strstr(last_trace_log,"cached_em_present=1") && strstr(last_trace_log,"cached_snapshot_age=3.000"));
    CHECK(trace_read_calls==reads);
    ChaosTraceRemoval(949u,"ordinary_straggler",501.0f,181.0);
    CHECK(strstr(last_trace_log,"action=remove_requested") && strstr(last_trace_log,"entity=949"));
    CHECK(trace_read_calls==reads);
    g_trace.pruning=0;g_mock.alive_override=saved;ChaosTraceReset();
}

static void SetupNormalBase(int native,int diff,unsigned population)
{
    InitMockGameArenas(ChaosDirectorMaskFromFaction(native),(uint8_t)diff);
    ResetMockCountersAndModState();role=HF_SESSION_SOLO;game_state=HF_STATE_MISSION;
    g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
    config=ChaosDefaults();config.air_runs_enabled=0;config.atte_walker_support=0;g_ini_config=config;
    SeedFairTiePrimaryDescriptors(native,population);g_mock_return_roster_entities=1;
    game_state=HF_STATE_SHIP;Tick(self,1.0f,NULL);game_state=HF_STATE_MISSION;
    Tick(self,1.0f,NULL);
    for(int f=0;f<3;++f)for(int r=6;r<CHAOS_CURATED_PER_FACTION;++r)for(int l=0;l<10;++l){
        float zero=0;memcpy(g_rosters[f][r].row_bytes+0x30u+(size_t)l*4u,&zero,4u);
    }
}
static void SetupNormalCatchup(int native,int diff,unsigned population)
{
    SetupNormalBase(native,diff,population);
    FixtureNormalFactories();
}

static void TestNormalCatchupConvergenceAndBackoff(void)
{
    ChaosConfig saved=g_ini_config,c=ChaosDefaults();
    CHECK(ChaosNormalCatchupDelay(&c)==20);c.cooldown=10;CHECK(ChaosNormalCatchupDelay(&c)==10);
    int exact[3]={10,10,80},zero[3]={0,0,0};
    CHECK(ChaosNormalPopulationBalanced(exact,CHAOS_BUGS));CHECK(!ChaosNormalPopulationBalanced(zero,CHAOS_BUGS));
    const int diffs[]={7,11};
    for(unsigned d=0;d<2;++d)for(int native=0;native<3;++native)for(unsigned scenario=0;scenario<2;++scenario){
        unsigned baseline=scenario?256u:98u;SetupNormalCatchup(native,diffs[d],baseline);
        int a=(native+1)%3,b=(native+2)%3,target=scenario?31:12;
        int elapsed=1;
        while((g_tracker.live[a]<target || g_tracker.live[b]<target) && elapsed<600){
            Tick(self,1.0f,NULL);++elapsed;
            CHECK(g_tracker.total_live<=64 && g_tracker.live[a]<=32 && g_tracker.live[b]<=32 && g_tracker.live[native]<=6);
            if(clock_state.age<45)CHECK(g_wave_seq==0u);
        }
        CHECK(elapsed<600 && g_tracker.live[a]>=target && g_tracker.live[b]>=target);
        CHECK(config.cooldown==150 && config.grace==45 && config.squad_size==4);
        double total=(double)baseline+g_tracker.live[a]+g_tracker.live[b];
        CHECK((double)baseline/total>=.75 && (double)baseline/total<=.85);
        CHECK(g_tracker.live[a]/total>=.05 && g_tracker.live[b]/total>=.05);
        printf("CATCHUP convergence native=%d diff=%d baseline=%u foreign=%d,%d elapsed=%d walking=%u\n",native,diffs[d],baseline,g_tracker.live[a],g_tracker.live[b],elapsed,g_em_snap.walking_ai_slots);
    }
    SetupNormalCatchup(CHAOS_BUGS,11,0u);Seconds(60);
    CHECK(g_wave_seq==0u && g_tracker.total_live==0 && clock_state.next-clock_state.age>100.0);
    SetupNormalCatchup(CHAOS_BUGS,11,100u);Seconds(52);
    CHECK(g_wave_seq==1u && g_tracker.total_live==4);
    g_mock_fail_em_bulk_read=1;Seconds(15);
    CHECK(g_wave_seq==1u && clock_state.next-clock_state.age>100.0);
    g_mock_fail_em_bulk_read=0;
    SetupNormalCatchup(CHAOS_BUGS,11,100u);Seconds(52);g_mock_alive=0;Seconds(15);
    CHECK(g_wave_seq==1u && clock_state.next-clock_state.age>100.0);g_mock_alive=1;
    /* Synchronous NULL-slot uncertainty backs off unless subsequent tracked progress proves otherwise. */
    SetupNormalCatchup(CHAOS_BUGS,11,100u);g_mock_return_roster_entities=0;Seconds(70);
    printf("NULLDIAG calls=%u seq=%u age=%.3f next=%.3f no_slot=%.3f lifetime=%d live_diff=%d\n",g_roster_calls,g_wave_seq,clock_state.age,clock_state.next,g_normal_failed_constructor_age,g_tracker.mission_spawned,g_last_mission_live_diff); CHECK(g_roster_calls==4u && g_wave_seq==1u && clock_state.next-clock_state.age>100.0);
    g_ini_config=saved;config=saved;g_mock_return_roster_entities=0;
}

static void DeliverUncorrelatedMockBirths(unsigned* delivered)
{
    while(*delivered<g_mock_roster_entity_count){
        unsigned i=(*delivered)++;
        uint8_t* row=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+(500u+i)*UK_EM_DESCRIPTOR_STRIDE;
        uint64_t resource=0;memcpy(&resource,row,8u);uint32_t entity=88000u+i;memcpy(row+8u,&entity,4u);
        HfSpawnEvent e={0};e.info.size=sizeof e;e.info.kind=HF_ON_SPAWN;e.entity=entity;e.resource=resource;e.authority=1;
        CHECK(g_trace.active_job==0u);OnSpawn(self,(const HfEventInfo*)&e,NULL);
    }
    g_em_snap.valid=0;
}
static void CheckEscrowCurrentCaps(void)
{
    ChaosEvidence owned={0},committed={0};ChaosConfig a;int planned[3]={0};
    ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);CHECK(ChaosReadPlannedPopulation(planned));
    ChaosReadNormalOwnedCommitments(&owned);
    (void)NormalEscrowAdmission(1,&config,&owned,planned,CHAOS_BUGS,CHAOS_BOTS,&a,&committed);
    CHECK(committed.total_live<=64 && committed.live[CHAOS_BOTS]<=32 && committed.live[CHAOS_SQUIDS]<=32);
    CHECK(committed.live[CHAOS_BUGS]<=6);
}
static void TestNormalCatchupPartialUncertaintyBackoff(void)
{
    ChaosConfig saved=g_ini_config;
    SetupNormalCatchup(CHAOS_BUGS,11,98u);g_mock_null_roster_remaining=3;Seconds(52);
    CHECK(g_roster_calls==4u && g_tracker.mission_spawned==1 && g_normal_uncertain[CHAOS_BOTS]==3);
    HfSpawnEvent e={0};e.info.size=sizeof e;e.info.kind=HF_ON_SPAWN;e.entity=99001u;
    e.resource=g_rosters[CHAOS_SQUIDS][0].entity_hash;e.authority=1;OnSpawn(self,(const HfEventInfo*)&e,NULL);
    CHECK(g_normal_uncertain[CHAOS_BOTS]==3);Seconds(30);
    CHECK(g_roster_calls==4u && clock_state.next-clock_state.age>100.0);
    for(int variant=1;variant<=3;++variant){
        SetupNormalCatchup(CHAOS_BUGS,11,98u);g_mock_roster_eid_variant=variant;
        if(variant==3)CHECK(ChaosTrackerRecordSpawnAt(&g_tracker,CHAOS_BOTS,99000u,0,clock_state.age));
        Seconds(52);CHECK(g_normal_uncertain[CHAOS_BOTS]==4 && g_roster_calls==4u);
    }
    SetupNormalCatchup(CHAOS_BUGS,11,98u);g_mock_fail_read_addr=(uintptr_t)g_mock_roster_slots[0]+8u;
    g_mock_fail_read_countdown=0;Seconds(52);CHECK(g_normal_uncertain[CHAOS_BOTS]==1);g_mock_fail_read_addr=0;
    /* Actual24 EID0/job0 path: no callback releases U, but bounded initial catch-up works. */
    for(int scenario=0;scenario<2;++scenario){
        unsigned native=scenario?256u:98u,delivered=0;int first_target=-1;SetupNormalCatchup(CHAOS_BUGS,11,native);g_mock_roster_eid_variant=1;
        for(int second=0;second<600;++second){
            Seconds(1);DeliverUncorrelatedMockBirths(&delivered);CheckEscrowCurrentCaps();
            double total_now=(double)native+g_tracker.live[0]+g_tracker.live[1];
            if(first_target<0 && native/total_now>=.75 && native/total_now<=.85 &&
               g_tracker.live[0]/total_now>=.05 && g_tracker.live[1]/total_now>=.05)first_target=second+1;
        }
        int bots=g_tracker.live[0],squids=g_tracker.live[1],u=g_normal_uncertain[0]+g_normal_uncertain[1];
        CHECK(bots>0 && squids>0 && u==bots+squids && u<=32);
        double total=(double)native+bots+squids;
        if(!scenario){CHECK(first_target>0 && first_target<=600);CHECK(native/total>=.75 && native/total<=.85);CHECK(bots/total>=.05 && squids/total>=.05);}
        else CHECK(native/total>.85); /* explicit safe saturation, not universal ratio */
        unsigned calls=g_roster_calls;Seconds(160);DeliverUncorrelatedMockBirths(&delivered);CHECK(g_roster_calls==calls);
        printf("CATCHUP async_escrow baseline=%u bots=%d squids=%d U=%d ratio_primary=%.4f first_target_s=%d saturation=1\n",native,bots,squids,u,native/total,first_target);
        /* Casualties/time/unrelated births cannot clear U; repeated replacements eventually stop. */
        for(int cycle=0;cycle<8;++cycle){
            int priorU=g_normal_uncertain[0]+g_normal_uncertain[1];
            for(unsigned i=0;i<g_mock_roster_entity_count;++i){uint8_t* row=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+(500u+i)*UK_EM_DESCRIPTOR_STRIDE;memset(row,0,UK_EM_DESCRIPTOR_STRIDE);}
            ChaosTrackerReset(&g_tracker);g_em_snap.valid=0;
            for(int second=0;second<200;++second){Seconds(1);DeliverUncorrelatedMockBirths(&delivered);CheckEscrowCurrentCaps();}
            CHECK(g_normal_uncertain[0]+g_normal_uncertain[1]>=priorU);
        }
        CHECK(g_normal_uncertain[0]+g_normal_uncertain[1]==32);
        unsigned saturated_calls=g_roster_calls;Seconds(200);CHECK(g_roster_calls==saturated_calls);
        printf("CATCHUP casualty_escrow baseline=%u U=32 future_admission=blocked\n",native);
        int held=g_normal_uncertain[0]+g_normal_uncertain[1];HandleHostMigration(1u,0u);HandleHostMigration(0u,1u);
        CHECK(g_normal_migration_block && g_normal_uncertain[0]+g_normal_uncertain[1]==held);
        calls=g_roster_calls;Seconds(200);CHECK(g_roster_calls==calls);
        ResetMissionState();CHECK(g_normal_uncertain[0]==0 && g_normal_uncertain[1]==0 && !g_normal_migration_block);
    }
    ResetMissionState();g_ini_config=saved;config=saved;g_mock_roster_eid_variant=0;g_mock_null_roster_remaining=0;
}

static void TestNormalEscrowGlobalHeadroom(void)
{
    ChaosConfig saved=g_ini_config;
    SetupNormalCatchup(CHAOS_BUGS,11,UK_MAX_WALKING_AI_CAP-1u);
    g_normal_uncertain[CHAOS_BOTS]=1;Seconds(60);
    CHECK(g_roster_calls==0 && g_spawn_queue.count==0u);
    float anchor[3]={250,250,0},target[3]={1,1,0};
    CHECK(FixtureEnqueuePlatoonEx(CHAOS_SQUIDS,11,1,0x3Cu,anchor,target,1u)==1);
    DrainTheaterSpawnQueue((uintptr_t)g_arena_game,(uintptr_t)g_arena_game+CHAOS_DIRECTOR_RVA);
    CHECK(g_roster_calls==0 && g_spawn_queue.count==1u);
    /* A prior pending request materializes; no second request used its shadow. */
    uint8_t* row=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+700u*UK_EM_DESCRIPTOR_STRIDE;
    uint64_t resource=g_rosters[CHAOS_BOTS][0].entity_hash;uint32_t entity=99888u;
    memcpy(row,&resource,8);memcpy(row+8,&entity,4);g_em_snap.valid=0;
    DrainTheaterSpawnQueue((uintptr_t)g_arena_game,(uintptr_t)g_arena_game+CHAOS_DIRECTOR_RVA);
    CHECK(g_roster_calls==0 && g_spawn_queue.count==1u && g_em_snap.walking_ai_slots==UK_MAX_WALKING_AI_CAP);
    /* Fresh host hotload has no prior escrow proof and cannot accelerate. */
    SetupNormalCatchup(CHAOS_BUGS,11,98u);
    CHECK(hellforge_mod_init(hf,self)==0 && !g_normal_ownership_known);
    g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;config.air_runs_enabled=0;config.atte_walker_support=0;g_ini_config=config;
    Seconds(80);CHECK(g_wave_seq==0u && g_roster_calls==0u);
    game_state=0;Tick(self,1,NULL);CHECK(!g_normal_ownership_known);
    game_state=HF_STATE_MISSION;Seconds(80);CHECK(g_wave_seq==0u && !g_normal_ownership_known);
    game_state=HF_STATE_SHIP;Tick(self,1,NULL);CHECK(g_normal_ownership_known);
    game_state=HF_STATE_MISSION;Seconds(55);CHECK(g_wave_seq==1u);
    /* Fresh descriptor-limit snapshot: one prior-U consumes the last slot. */
    SetupNormalCatchup(CHAOS_BUGS,11,98u);g_normal_uncertain[CHAOS_BOTS]=1;
    ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);
    unsigned desired_live=g_em_snap.em_cap-g_em_snap.gwnav_reserve-1u;
    uint64_t nonwalking=0x4D1C334D294DFA97ull;
    for(unsigned i=99;i<=desired_live;++i){
        uint8_t* rec=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+i*UK_EM_DESCRIPTOR_STRIDE;uint32_t id=700000u+i;
        memcpy(rec,&nonwalking,8);memcpy(rec+8,&id,4);
    }
    g_em_snap.valid=0;ChaosRefreshEmSnapshot((uintptr_t)g_arena_game,clock_state.age);
    printf("EMSHADOW cap=%u live=%u free=%u floor=%u desired=%u\\n",g_em_snap.em_cap,g_em_snap.live_slots,g_em_snap.free_slots,g_em_snap.gwnav_reserve,desired_live);
    CHECK(g_em_snap.free_slots==g_em_snap.gwnav_reserve+1u && NormalGlobalRoom((uintptr_t)g_arena_game+CHAOS_DIRECTOR_RVA)==0);
    CHECK(FixtureEnqueuePlatoonEx(CHAOS_SQUIDS,11,1,0x3Cu,anchor,target,1u)==1);
    DrainTheaterSpawnQueue((uintptr_t)g_arena_game,(uintptr_t)g_arena_game+CHAOS_DIRECTOR_RVA);
    CHECK(g_roster_calls==0 && g_spawn_queue.count==1u);
    row=g_emgr_mem+UK_EM_DESCRIPTORS_OFF+(g_em_snap.em_cap-1u)*UK_EM_DESCRIPTOR_STRIDE;
    memcpy(row,&resource,8);memcpy(row+8,&entity,4);g_em_snap.valid=0;
    DrainTheaterSpawnQueue((uintptr_t)g_arena_game,(uintptr_t)g_arena_game+CHAOS_DIRECTOR_RVA);
    CHECK(g_roster_calls==0 && g_spawn_queue.count==1u && g_em_snap.free_slots==g_em_snap.gwnav_reserve);
    ResetMissionState();g_ini_config=saved;config=saved;
}

static void TestNormalCatchupPendingAndHeavyEligibility(void)
{
    ChaosConfig saved=g_ini_config;
    SetupNormalCatchup(CHAOS_BUGS,11,100u);
    while(g_wave_seq<1u)Seconds(1);
    CHECK(g_spawn_queue.count==4u && g_tracker.total_live==0);
    int planned[3]={0};CHECK(ChaosReadPlannedPopulation(planned));CHECK(planned[CHAOS_BOTS]==4);
    g_mock_headroom=0;Seconds(42);
    CHECK(g_wave_seq==1u && g_spawn_queue.count==4u && g_tracker.total_live==0);
    CHECK(ChaosReadPlannedPopulation(planned) && planned[CHAOS_BOTS]==4);
    g_mock_headroom=1;for(int i=0;i<4;++i){if(i>0)clock_state.age+=1.5;DrainTheaterSpawnQueue((uintptr_t)g_arena_game,(uintptr_t)g_arena_game+CHAOS_DIRECTOR_RVA);if(i==0)CHECK(g_spawn_queue.count==3u && g_tracker.total_live==1);}
    CHECK(g_spawn_queue.count==0u && g_tracker.total_live==4 && g_tracker.mission_spawned==4);
    SetupNormalCatchup(CHAOS_BUGS,11,100u);Seconds(3);
    for(int f=0;f<3;++f)for(int r=0;r<CHAOS_CURATED_PER_FACTION;++r){
        /* Pure picker contract: supply seven valid rows, including one heavy. */
        g_rosters[f][r].valid=1;float weight=r<=6?1.0f:0.0f;
        for(int l=0;l<10;++l)memcpy(g_rosters[f][r].row_bytes+0x30u+(size_t)l*4u,&weight,4u);
    }
    unsigned heavy_seen=0;
    for(int trial=0;trial<100;++trial){
        uint32_t roles[6]={0};int rows[6]={0};
        PickRoleArrayAndRowsEx(CHAOS_BOTS,11,6,roles,rows,1);
        unsigned heavies=0;for(int i=0;i<6;++i)if(rows[i]>=6){++heavies;++heavy_seen;}
        CHECK(heavies<=1u);
        PickRoleArrayAndRowsEx(CHAOS_BOTS,6,6,roles,rows,1);
        for(int i=0;i<6;++i)CHECK(rows[i]<6);
    }
    CHECK(heavy_seen>0u);
    config.cooldown=10;clock_state.age=100;NormalPopulationPoll("fixture_custom_lower_cooldown");
    CHECK(clock_state.next==110.0 && config.cooldown==10);
    g_ini_config=saved;config=saved;g_mock_return_roster_entities=0;
}

#include "owned_alias_test.inc"
#include "full_alias_test.inc"
#include "lifecycle35_test.inc"
#include "world_boundary57.inc"
#include "d12_observation36_test.inc"
static void D12HealthMap38(void);
#include "d12_physical37_test.inc"
#include "d12_capacity38_test.inc"
/* Rearm the just-expired slot twice. Only the last (roster) pass sees
 * the new commitment, so a WALK or EM snapshot cannot substitute for it. */
static void AliasExpiry38(HfMod* mod,const char* format,...){
 (void)mod;
 if(!strstr(format,"CHAOS_D12_CARGO_WINDOW_EXPIRED:"))return;
 if(++expiry_logs38<3){
    g_d12_cargo_calls[0]=1;g_d12_cargo_troops[0]=1;
    g_d12_cargo_slot_troops[0][0]=1;g_d12_cargo_slot_until[0][0]=clock_state.age;
 }else g_owned_alias.identities[1].status=1;
}
static void TestD12ScanReuse38(void){
 const HfApi* saved=hf;D12Setup38(60);
 uintptr_t game=(uintptr_t)g_arena_game,director=(uintptr_t)g_director_mem;
 HfApi api=*hf;api.log=ExpiryLog38;hf=&api;expiry_logs38=0;
 g_d12_cargo_calls[1]=1;g_d12_cargo_troops[1]=g_d12_cargo_ratio_seen[1]=6;
 g_d12_cargo_slot_troops[1][0]=6;g_d12_cargo_slot_until[1][0]=clock_state.age;
 g_d12_variety_next_age=clock_state.age+1;
 full_scans38=0;
 alias_level[CD_LG_DIFFICULTY_OFF]=11;
 ServiceD12NativeVarietyPlatoon(game,director,CHAOS_BUGS,11,NULL,0);
 CHECK(!expiry_logs38 && g_d12_cargo_calls[1]==1 && !full_scans38);
 alias_level[CD_LG_DIFFICULTY_OFF]=12;
 ServiceD12NativeVarietyPlatoon(game,director,CHAOS_BUGS,11,NULL,0);
 CHECK(expiry_logs38==1 && !g_d12_cargo_calls[1] && !g_d12_cargo_troops[1] && !g_d12_cargo_ratio_seen[1]);
 unsigned discarded=full_scans38;
 full_scans38=0;
 ServiceD12NativeVarietyPlatoon(game,director,CHAOS_BUGS,12,NULL,0);
 CHECK(full_scans38==1 && expiry_logs38==1);

 CdObservedRoom base={0},row={0};
 CHECK(D12MeasuredRoom(game,director,1,&base)>0);
 g_owned_alias.identity_count=2;
 g_owned_alias.identities[0]=(CdAliasIdentity){.status=1,.faction=0};
 g_owned_alias.identities[1]=(CdAliasIdentity){.status=1,.faction=1,.detached=1};
 full_scans38=family_scans38=0;
 CHECK(D12MeasuredRoom(game,director,1,&row)>0 && row.debt.complete);
 CHECK(row.floor[CD_P_FAMILY]==base.floor[CD_P_FAMILY]-1);
 printf("D12 scan counts: rejected=%u room=%u family=%u\n",discarded,full_scans38,family_scans38);
 CHECK(!discarded && full_scans38==2 && !family_scans38);
 g_owned_alias.identities[1].status=0;
 CHECK(D12MeasuredRoom(game,director,1,NULL)>0 && !family_scans38);
 api.log=AliasExpiry38;expiry_logs38=0;
 g_d12_cargo_calls[0]=1;g_d12_cargo_troops[0]=1;
 g_d12_cargo_slot_troops[0][0]=1;g_d12_cargo_slot_until[0][0]=clock_state.age;
 memset(&row,0,sizeof row);full_scans38=0;
 CHECK(D12MeasuredRoom(game,director,1,&row)>0 && expiry_logs38==3);
 CHECK(full_scans38==3 && !family_scans38 && row.debt.complete);
 CHECK(row.debt.weight==3 && row.descriptors==5 && row.roster==2);
 CHECK(row.floor[CD_P_FAMILY]==base.floor[CD_P_FAMILY]-1);
 /* Invalid family stops the reduction before the detached commitment.
  * No partial result may replace the original independent family count. */
 g_owned_alias.identities[0].faction=3;g_owned_alias.identities[1].status=1;
 memset(&row,0,sizeof row);
 CHECK(!D12MeasuredRoom(game,director,1,&row) && !row.debt.complete && family_scans38==1);
 CHECK(row.floor[CD_P_FAMILY]==base.floor[CD_P_FAMILY]-1);
 g_owned_alias.identity_count=CD_ALIAS_IDENTITIES+1;
 memset(&row,0,sizeof row);
 CHECK(!D12MeasuredRoom(game,director,1,&row) && !row.debt.complete && family_scans38==2);
 CHECK(row.floor[CD_P_FAMILY]==base.floor[CD_P_FAMILY]-UINT32_MAX);
 memset(&g_owned_alias,0,sizeof g_owned_alias);hf=saved;ResetMissionState();
}
#include "d12_physical39_test.inc"
#include "recycler40_test.inc"
#include "d12_ratio41_test.inc"
static void TestD12CargoDebtDecay49(void)
{
    const HfApi* saved = hf;
    D12Setup38(35);
    uintptr_t game = (uintptr_t)g_arena_game;
    g_native_faction = CHAOS_SQUIDS;
    /* Mirror live Squid D12 telemetry: 35 known native Squids (-> foreign ratio cap 4) and 12 Bot cargo debt from Wave 1 */
    clock_state.age = 40.0;
    Ratio41View(0, 35, 0);
    g_d12_owned_ever = 1;
    g_d12_cargo_calls[CHAOS_BOTS] = 2u;
    g_d12_cargo_troops[CHAOS_BOTS] = 12u;
    /* Within the 50s transport arrival window, active cargo debt blocks duplicate Bot ratio admission */
    CHECK(D12RatioAdmission(game, CHAOS_BOTS, 24) == 8);
    clock_state.age = 61.9;
    Ratio41View(0, 35, 0);
    CHECK(D12RatioAdmission(game, CHAOS_BOTS, 24) == 8);
    /* While a transport wave for Bots is still pending, ratio debt NEVER decays early */
    g_pending.active = 1;
    g_pending.is_transport = 1;
    g_pending.faction = CHAOS_BOTS;
    clock_state.age = 65.0;
    Ratio41View(0, 35, 0);
    CHECK(D12RatioAdmission(game, CHAOS_BOTS, 24) == 8);
    /* Once transport is no longer pending and >=50s have elapsed, stale ratio lock decays while <=560 capacity debt stays */
    g_pending.active = 0;
    Ratio41View(0, 35, 0);
    CHECK(D12RatioAdmission(game, CHAOS_BOTS, 24) == 20);
    CHECK(g_d12_cargo_troops[CHAOS_BOTS] == 12u && D12UnseenPotential(0) >= 24);
    /* Two independent ship windows (5 + 4). The first capacity expiration
     * cannot turn a decayed planning hold into a new four-person commitment. */
    {
        const int f = CHAOS_SQUIDS;
        for (int expired = 1; expired >= 0; --expired) {
            clock_state.age = 60.0;
            g_d12_cargo_calls[f] = 2u;
            g_d12_cargo_troops[f] = g_d12_cargo_ratio_seen[f] = 9u;
            g_d12_cargo_slot_troops[f][0] = 5u;
            g_d12_cargo_slot_troops[f][1] = 4u;
            g_d12_cargo_slot_until[f][0] = 60.0;
            g_d12_cargo_slot_until[f][1] = 77.0;
            const double deadline = expired ? 55.0 : 65.0;
            g_d12_cargo_ratio_until[f] = deadline;
            g_d12_cargo_ratio_expired[f] = (uint8_t)expired;
            g_pending.active = g_pending.is_transport = 1;
            g_pending.faction = f;
            ChaosExpireD12CargoWindows(clock_state.age);
            CHECK(g_d12_cargo_calls[f] == 2u && g_d12_cargo_troops[f] == 9u);
            g_pending.active = 0;
            ChaosExpireD12CargoWindows(clock_state.age);
            CHECK(g_d12_cargo_calls[f] == 1u && g_d12_cargo_troops[f] == 4u);
            CHECK(D12ActiveCargoRatioTroops(f) == (expired ? 0u : 4u));
            CHECK(g_d12_cargo_ratio_until[f] == deadline);
            clock_state.age = 65.0;
            CHECK(D12ActiveCargoRatioTroops(f) == 0u && g_d12_cargo_troops[f] == 4u);
            ChaosExpireD12CargoWindows(77.0);
            CHECK(!g_d12_cargo_calls[f] && !g_d12_cargo_troops[f] && !D12ActiveCargoRatioTroops(f));
        }
        g_d12_cargo_troops[f] = 4u;
        CHECK(D12ActiveCargoRatioTroops(f) == 4u && g_d12_cargo_ratio_until[f] > clock_state.age);
        g_d12_cargo_troops[f] = 0u;
        CHECK(!D12ActiveCargoRatioTroops(f));
    }
    /* Mission boundary clears any active cargo ratio lock immediately while preserving g_d12_cargo_troops */
    g_d12_cargo_troops[CHAOS_BUGS] = 6u;
    CHECK(D12ActiveCargoRatioTroops(CHAOS_BUGS) == 6u);
    ResetMissionState();
    CHECK(g_d12_cargo_troops[CHAOS_BUGS] == 6u && D12ActiveCargoRatioTroops(CHAOS_BUGS) == 0u);
    memset(g_d12_cargo_calls, 0, sizeof g_d12_cargo_calls);
    memset(g_d12_cargo_troops, 0, sizeof g_d12_cargo_troops);
    g_d12_owned_ever = 0;
    memset(&g_owned_alias, 0, sizeof g_owned_alias);
    hf = saved;
    ResetMissionState();
}
#include "d12_host_cardinality42_test.inc"
#include "factory_mode_test.inc"

static void TestDynamicBattleDirectorModesAndHotReload(const HfApi* api)
{
    /* 1. JSON parsing & stat-change detection (same-mtime size delta + invalid directorMode rejection) */
    CdHostOptions parsed;
    const char* arc_json = "{\"format\":1,\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\",\"theaterPreset\":\"clone-wars\",\"directorMode\":\"campaign-arc\",\"fasterCorpseCleanup\":true}";
    CHECK(cd_parse_host_options_json(arc_json, strlen(arc_json), &parsed) == 1 &&
          parsed.director_mode == CD_DIRECTOR_CAMPAIGN_ARC);
    const char* bad_dir = "{\"format\":1,\"chaosIntensity\":\"standard\",\"heavySeaf\":\"standard\",\"directorMode\":\"bogus\",\"fasterCorpseCleanup\":true}";
    CHECK(cd_parse_host_options_json(bad_dir, strlen(bad_dir), &parsed) == -1);
    CHECK(cd_host_file_stat_changed(100ULL, 128u, 100ULL, 144ULL) == 1);
    CHECK(cd_host_file_stat_changed(100ULL, 128u, 100ULL, 128ULL) == 0);

    /* 2. Campaign Arc 3-phase progression + cross-mission Operation Momentum */
    int lull = -1;
    CHECK(cd_resolve_campaign_phase(30.0, 0, &lull) == CD_ARC_RECON_BEACHHEAD && lull == 0);
    CHECK(cd_resolve_campaign_phase(170.0, 0, &lull) == CD_ARC_COUNTER_ATTACK_SURGE && lull == 0);
    CHECK(cd_resolve_campaign_phase(240.0, 0, &lull) == CD_ARC_COUNTER_ATTACK_SURGE && lull == 1);
    CHECK(cd_resolve_campaign_phase(90.0, 1, &lull) == CD_ARC_EXTRACTION_CLIMAX && lull == 0);

    CdOperationMomentum mom;
    cd_operation_momentum_reset_session(&mom);
    /* Mission 1: Clean extraction victory -> momentum +1 */
    cd_operation_momentum_observe_tick(&mom, 4, 0, 120.0);
    cd_operation_momentum_observe_tick(&mom, 3, 1, 5.0); /* 1 death during extraction */
    CHECK(cd_operation_momentum_complete_mission(&mom) == 1 && mom.missions_played == 1u);
    /* Mission 2: Squad wipe before extraction -> momentum drops from +1 back to 0, then Mission 3 wipe -> -1 */
    cd_operation_momentum_observe_tick(&mom, 4, 0, 45.0);
    cd_operation_momentum_observe_tick(&mom, 0, 0, 1.0);
    CHECK(mom.mission_wiped == 1 && cd_operation_momentum_complete_mission(&mom) == 0);
    cd_operation_momentum_observe_tick(&mom, 4, 0, 45.0);
    cd_operation_momentum_observe_tick(&mom, 0, 0, 1.0);
    CHECK(cd_operation_momentum_complete_mission(&mom) == -1);
    /* Desperate encirclement (-1) tightens spawn rings and shortens cooldown compared to Recon (+1) */
    float rmin_pos = 100.0f, rmax_pos = 200.0f, rmin_neg = 100.0f, rmax_neg = 200.0f;
    cd_director_scale_spawn_ring(CD_DIRECTOR_CAMPAIGN_ARC, &rmin_pos, &rmax_pos, CD_ARC_RECON_BEACHHEAD, 1, NULL, 0);
    cd_director_scale_spawn_ring(CD_DIRECTOR_CAMPAIGN_ARC, &rmin_neg, &rmax_neg, CD_ARC_EXTRACTION_CLIMAX, -1, NULL, 0);
    CHECK(rmin_neg < rmin_pos && rmax_neg < rmax_pos);
    int cd_recon = cd_director_scale_cooldown(CD_DIRECTOR_CAMPAIGN_ARC, 20, CD_ARC_RECON_BEACHHEAD, 0, 1, NULL);
    int cd_siege = cd_director_scale_cooldown(CD_DIRECTOR_CAMPAIGN_ARC, 20, CD_ARC_EXTRACTION_CLIMAX, 0, -1, NULL);
    CHECK(cd_siege < cd_recon);

    /* 3. Adaptive Frontline: frame-time EMA shed & lone-split-player protection */
    CdAdaptiveFrontline af;
    cd_adaptive_frontline_init(&af);
    const float split_players[3][3] = {{0.0f, 0.0f, 0.0f}, {12.0f, 0.0f, 0.0f}, {220.0f, 0.0f, 0.0f}};
    for (int k = 0; k < 40; ++k) cd_adaptive_frontline_update(&af, 0.040f, split_players, 3); /* ~25 FPS */
    CHECK(af.frame_dt_ema_s > 0.030f && af.max_spread_m > 210.0f);
    CHECK(cd_adaptive_is_player_isolated(split_players[2], split_players, 3, 85.0f) == 1);
    CHECK(cd_adaptive_is_player_isolated(split_players[0], split_players, 3, 85.0f) == 0);
    int virt_low_fps = cd_director_scale_virtual_budget(CD_DIRECTOR_ADAPTIVE_FRONTLINE, 2050, CD_ARC_RECON_BEACHHEAD, 0, &af);
    CHECK(virt_low_fps <= 1050); /* Sheds ~50%+ outer virtual projectiles under heavy FPS drop */
    int lone_sq = cd_director_scale_wave_batch(CD_DIRECTOR_ADAPTIVE_FRONTLINE, 20, CD_ARC_RECON_BEACHHEAD, 0, 0, &af, 1);
    CHECK(lone_sq <= 12);
    float split_min = 60.0f, split_max = 160.0f;
    cd_director_scale_spawn_ring(CD_DIRECTOR_ADAPTIVE_FRONTLINE, &split_min, &split_max, CD_ARC_RECON_BEACHHEAD, 0, &af, 1);
    CHECK(split_min >= 72.0f && split_max > 190.0f);

    /* 4. Live 2s mid-session hot-reload (including same-mtime size change) & HF_SESSION_JOINER 100% no-op */
    char saved_fixture[1800], mod_dir[1900], host_json[1900];
    strcpy(saved_fixture, fixture);
    snprintf(mod_dir, sizeof mod_dir, "%s\\mods\\chaos-invasions", saved_fixture);
    snprintf(host_json, sizeof host_json, "%s\\mods\\clonedivers-host-options.json", saved_fixture);
    CreateDirectoryA(mod_dir, NULL);
    const uint64_t t_base = 134900000000000000ULL;
    CHECK(WriteTextWithMtime(
        host_json,
        "{\"format\":1,\"chaosIntensity\":\"total-war\",\"heavySeaf\":\"standard\",\"directorMode\":\"standard\",\"fasterCorpseCleanup\":true}",
        t_base));
    strcpy(fixture, mod_dir);
    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT, 8u);
    ResetMockCountersAndModState();
    /* Boot as HF_SESSION_JOINER: must NOT read clonedivers-host-options.json or apply total-war! */
    role = HF_SESSION_JOINER;
    game_state = HF_STATE_MISSION;
    stopped = 0;
    CHECK(hellforge_mod_init(api, (HfMod*)&ownership_test_api) == 0);
    CHECK(g_host_opts.loaded_from_file == 0 && config.cooldown == 150 && g_host_opts.director_mode == CD_DIRECTOR_STANDARD);
    CHECK(WriteTextWithMtime(
        host_json,
        "{\"format\":1,\"chaosIntensity\":\"total-war\",\"heavySeaf\":\"standard\",\"directorMode\":\"campaign-arc\",\"fasterCorpseCleanup\":true}",
        t_base + 10000000ULL));
    Tick(self, 2.1f, NULL);
    CHECK(g_host_opts.loaded_from_file == 0 && config.cooldown == 150); /* Joiner 100% no-op on poll! */

    /* Promote to HOST mid-session -> immediately adopts campaign-arc within <=2s, and same-mtime size change hot-reloads behind-enemy-lines! */
    role = HF_SESSION_HOST;
    Tick(self, 0.25f, NULL);
    CHECK(g_host_opts.loaded_from_file == 1 && g_host_opts.director_mode == CD_DIRECTOR_CAMPAIGN_ARC && config.cooldown == 45);
    /* Write DIFFERENT length JSON with IDENTICAL mtime (t_base + 10000000ULL) -> size poll catches it within 2s! */
    CHECK(WriteTextWithMtime(
        host_json,
        "{\"format\":1,\"chaosIntensity\":\"total-war\",\"heavySeaf\":\"standard\",\"directorMode\":\"behind-enemy-lines\",\"fasterCorpseCleanup\":true,\"spawnRadiusMinM\":38,\"spawnRadiusMaxM\":160}",
        t_base + 10000000ULL));
    Tick(self, 2.0f, NULL);
    CHECK(g_host_opts.director_mode == CD_DIRECTOR_BEHIND_ENEMY_LINES &&
          config.atte_walker_support == 0 &&
          config.cooldown == 38);

    DeleteFileA(host_json);
    strcpy(fixture, saved_fixture);
}

static void TestDirectorValveReload(void)
{
    const HfApi* saved = hf;
    const char* enabled = "{\"format\":1,\"theaterPreset\":\"level12-ultrakill\",\"chaosIntensity\":\"clone-wars\"}";
    uint64_t stamp = 134400000000000000ULL;
    for (int native_slot = 0; native_slot <= 1; ++native_slot) {
        D12Setup38(100);
        uintptr_t game = (uintptr_t)g_arena_game, director = (uintptr_t)g_director_mem;
        role = HF_SESSION_HOST;
        alias_test_api.difficulty_row = MockDifficultyRow;
        g_mock_d11_row = (HfDifficultySettings){.level=11, .encounter_points=1500.0f};
        HfDifficultySettings row12 = {0};
        HfDifficultySettings* row = native_slot ? &row12 : &g_mock_d11_row;
        memset(&g_d12_slot, 0, sizeof g_d12_slot);
        g_d12_slot.state = native_slot;
        g_d12_slot.row12 = native_slot ? &row12 : NULL;
        g_ultrakill.d11_snapshot_valid = 0;
        g_bridge_user_edit_mtime = 0;
        snprintf(g_host_options_path, sizeof g_host_options_path, "%s\\valve.json", fixture);
        CHECK(WriteTextWithMtime(g_host_options_path, enabled, stamp += 10000000));
        LoadHostOptions(1);
        CHECK(g_host_options_mtime == stamp && row->patrol_cap[0] == UK_D12_PATROL_CAP);
        HfDifficultySettings open = *row;
        /* Keep native population and free slots away from their independent stops. */
        Host42View(200, 200, 100);
        CHECK(g_em_snap.walking_ai_slots == 500 && g_em_snap.free_slots >= UK_EM_RESERVE_SLOTS + 64);
        UltrakillSyncMissionTheater(game, director, .1f);
        CHECK(g_ultrakill.director_valve_closed && !row->patrol_cap[0] && !row->encounter_points);
        HfDifficultySettings closed = *row;
        CHECK(WriteTextWithMtime(g_host_options_path, enabled, stamp += 10000000));
        LoadHostOptions(1);
        CHECK(g_host_options_mtime == stamp && !memcmp(row, &closed, sizeof closed));
        float budget = 500.0f;
        memcpy(g_director_mem + UK_DIR_REINFORCE_BUDGET_OFF, &budget, sizeof budget);
        UltrakillSyncMissionTheater(game, director, .1f);
        CHECK(!ReadU32(director + UK_DIR_REINFORCE_BUDGET_OFF, 1) && !memcmp(row, &closed, sizeof closed));
        Host42View(175, 175, 100);
        UltrakillSyncMissionTheater(game, director, .1f);
        CHECK(g_ultrakill.director_valve_closed && !memcmp(row, &closed, sizeof closed));
        Host42View(165, 165, 100);
        UltrakillSyncMissionTheater(game, director, .1f);
        CHECK(!g_ultrakill.director_valve_closed && !memcmp(row, &open, sizeof open));
        UltrakillSyncDirectorPatrolValve(1);
        role = HF_SESSION_JOINER;
        HandleHostMigration(1, 0);
        CHECK(!g_ultrakill.director_valve_closed && row->encounter_points > 0);
        role = HF_SESSION_HOST;
        HandleHostMigration(0, 1);
        UltrakillSyncDirectorPatrolValve(1);
        ResetMissionState();
        CHECK(!g_ultrakill.director_valve_closed && !memcmp(row, &open, sizeof open));
        UltrakillSyncDirectorPatrolValve(1);
        CHECK(WriteTextWithMtime(g_host_options_path, "{\"format\":1,\"chaosIntensity\":\"off\"}", stamp += 10000000));
        LoadHostOptions(1);
        CHECK(!config.enabled && !g_ultrakill.director_valve_closed && row->encounter_points > 0);
        CHECK(DeleteFileA(g_host_options_path));
        g_host_options_path[0] = 0;
        g_host_options_mtime = 0;
        memset(&g_d12_slot, 0, sizeof g_d12_slot);
        memset(&g_owned_alias, 0, sizeof g_owned_alias);
        hf = saved;
        ResetMissionState();
    }
}

static void TestAirRetireAfterBusyStream(void)
{
    /* Simulate a reader temporarily denying atomic replacement at exit. */
    unsigned calls=g_mock_beacon_calls, strat=g_mock_strat_count;
    const float pos[3]={100,200,10}, dir[2]={1,0};
    char want[96], got[512]={0};
    CHECK(state==HF_STATE_MISSION && game_state==HF_STATE_MISSION);
    CHECK(ChaosDispatchLuaAirSortie(CHAOS_SORTIE_ARC170,pos,dir,NULL,NULL,NULL));
    HANDLE reader=CreateFileA(air_sorties_path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    CHECK(reader!=INVALID_HANDLE_VALUE);
    game_state=HF_STATE_SHIP;
    Tick(self,.016f,NULL);
    CHECK(state==HF_STATE_SHIP && !g_air_runs.sortie_ring_count && g_air_sorties_file_dirty);
    CHECK(CloseHandle(reader));
    Tick(self,.016f,NULL);
    FILE* sf=fopen(air_sorties_path,"rb");CHECK(sf!=NULL);
    CHECK(fread(got,1,sizeof got-1,sf)>0);fclose(sf);
    snprintf(want,sizeof want,"session=%lu\nstate=0\n",token);
    CHECK(strcmp(got,want)==0);
    CHECK(!g_air_sorties_file_dirty && !g_air_cancel_retries);
    /* A new stream after a boundary supersedes a failed clear. */
    state=game_state=HF_STATE_MISSION;
    CHECK(ChaosDispatchLuaAirSortie(CHAOS_SORTIE_ARC170,pos,dir,NULL,NULL,NULL));
    reader=CreateFileA(air_sorties_path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    CHECK(reader!=INVALID_HANDLE_VALUE);
    ResetMissionState();
    CHECK(CloseHandle(reader));
    CHECK(ChaosDispatchLuaAirSortie(CHAOS_SORTIE_VULTURE,pos,dir,NULL,NULL,NULL));
    Tick(self,.016f,NULL);
    sf=fopen(air_sorties_path,"rb");CHECK(sf!=NULL);
    memset(got,0,sizeof got);
    CHECK(fread(got,1,sizeof got-1,sf)>0);fclose(sf);
    snprintf(want,sizeof want,"session=%lu\nstate=4\ns=%u,",token,g_air_sortie_seq);
    CHECK(strncmp(got,want,strlen(want))==0);
    /* A permanent denial has a finite retry budget. */
    reader=CreateFileA(air_sorties_path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    CHECK(reader!=INVALID_HANDLE_VALUE);
    game_state=HF_STATE_SHIP;
    Tick(self,.016f,NULL);
    for(int i=0;i<4;++i)Tick(self,.016f,NULL);
    CHECK(CloseHandle(reader));
    Tick(self,.016f,NULL);
    CHECK(g_air_sorties_file_dirty);
    ResetMissionState();
    CHECK(!g_air_sorties_file_dirty);
    CHECK(g_mock_beacon_calls==calls && g_mock_strat_count==strat);
}

static void TestRespawnAirDirectOnly(HfApi* api) {
    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT,12u);
    ResetMockCountersAndModState();
    api->difficulty_row=MockDifficultyRow;api->spawn_projectile=MockSpawnProjectile;
    api->add_entity=MockAddEntity;api->add_stratagem=MockAddStratagem;api->stratagem_row=MockStratagemRow;
    role=HF_SESSION_SOLO;game_state=HF_STATE_MISSION;subscriptions=ticks=0;
    CHECK(hellforge_mod_init(api,(HfMod*)&ownership_test_api)==0);
    CHECK(ProveChaosRuntime());g_native_faction=CHAOS_BOTS;
    float live_players[4][3]={{100,200,10}};
        unsigned before_checks=checks;
        static uint8_t air_world[0xaf000],air_level[0x3000];
        /* The source verifier requires the original registered SDK table. */
        CHECK(hf==api && api->version==20);
        uintptr_t world=(uintptr_t)air_world,level=(uintptr_t)air_level;
        memcpy(g_arena_game+CD_LG_CONTEXT_RVA,&world,8);
        memcpy(air_world+CD_LG_CONTEXT_OFF,&level,8);air_level[CD_LG_DIFFICULTY_OFF]=12;
        role=HF_SESSION_SOLO;game_state=HF_STATE_MISSION;config.enabled=1;config.air_runs_enabled=1;config.grace=7;landed=1;
        g_detected_mods_mode=CD_MODE_AUTO;g_host_opts.active_mode=CD_MODE_REGULAR;
        memset(&g_d12_ground_grace,0,sizeof g_d12_ground_grace);
        memset(&g_air_runs,0,sizeof g_air_runs);
        g_air_runs.eagle_pkg_requested=g_air_runs.eagle_pkg_resident=1;
        g_air_runs.gunship_pkg_requested=g_air_runs.gunship_pkg_resident=1;
        g_air_runs.friendly_cd_s=1000;g_air_runs.enemy_cd_s=g_air_runs.gunship_cd_s=.05f;
        clock_state.age=0;uint32_t avatar=77;ChaosUpdateD12GroundGrace((uintptr_t)g_arena_game,&avatar,1);
        CHECK(g_d12_ground_grace.ready && g_d12_ground_grace.avatar==77 && g_d12_ground_grace.until==30);
        unsigned enemy=g_ultrakill.enemy_air_runs_total,hmp=g_ultrakill.enemy_gunships_spawned_total;
        for(int i=0;i<5;i++){clock_state.age=i;ServiceTacticalAirRuns((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,12,live_players,1,.1f);}
        CHECK(g_ultrakill.enemy_air_runs_total==enemy && g_ultrakill.enemy_gunships_spawned_total==hmp);
        CHECK(g_air_runs.enemy_cd_s==.05f && g_air_runs.gunship_cd_s==.05f);
        /* Native alive identity does not slide/renew the established window. */
        clock_state.age=20;for(int i=0;i<10;i++)ChaosUpdateD12GroundGrace((uintptr_t)g_arena_game,&avatar,1);CHECK(g_d12_ground_grace.until==30);
        /* Friendly dispatch and already-started effects continue during grace. */
        g_air_runs.friendly_cd_s=.05f;unsigned friendly=g_ultrakill.friendly_air_runs_total;
        ServiceTacticalAirRuns((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,12,live_players,1,.1f);
        CHECK(g_ultrakill.friendly_air_runs_total==friendly+1 && g_air_runs.strafe_burst_rem>0);
        float flight_age=g_air_runs.strafe_age_s;ServiceTacticalAirRuns((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,12,live_players,1,.1f);CHECK(g_air_runs.strafe_age_s>flight_age);
        g_air_runs.strafe_is_friendly=0;g_air_runs.strafe_step_cd_s=1000;
        flight_age=g_air_runs.strafe_age_s;ServiceTacticalAirRuns((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,12,live_players,1,.1f);
        CHECK(g_air_runs.strafe_age_s>flight_age && g_ultrakill.enemy_air_runs_total==enemy);
        g_air_runs.strafe_burst_rem=0;g_air_runs.friendly_cd_s=1000;
        clock_state.age=29.999;ServiceTacticalAirRuns((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,12,live_players,1,.1f);
        CHECK(g_ultrakill.enemy_air_runs_total==enemy && g_ultrakill.enemy_gunships_spawned_total==hmp && g_air_runs.enemy_cd_s==.05f && g_air_runs.gunship_cd_s==.05f);
        clock_state.age=30;CHECK(!ChaosD12GroundGraceActive((uintptr_t)g_arena_game));
        ServiceTacticalAirRuns((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,12,live_players,1,.1f);
        CHECK(g_ultrakill.enemy_air_runs_total==enemy+1 && g_ultrakill.enemy_gunships_spawned_total==hmp+1);
        CHECK(g_air_runs.enemy_cd_s>=3 && g_air_runs.enemy_cd_s<=4.3f && g_air_runs.gunship_cd_s>=28 && g_air_runs.gunship_cd_s<=39);
        /* Same slot, NEW full generation renews fresh respawn admission only. */
        clock_state.age=100;avatar=77u+(1u<<22);ChaosUpdateD12GroundGrace((uintptr_t)g_arena_game,&avatar,1);CHECK(g_d12_ground_grace.avatar==avatar && g_d12_ground_grace.until==130);
        g_air_runs.strafe_burst_rem=0;g_air_runs.enemy_cd_s=g_air_runs.gunship_cd_s=.05f;enemy=g_ultrakill.enemy_air_runs_total;hmp=g_ultrakill.enemy_gunships_spawned_total;
        for(int i=0;i<5;i++){clock_state.age=100+i;ServiceTacticalAirRuns((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,12,live_players,1,.1f);}
        CHECK(g_ultrakill.enemy_air_runs_total==enemy && g_ultrakill.enemy_gunships_spawned_total==hmp && g_air_runs.enemy_cd_s==.05f && g_air_runs.gunship_cd_s==.05f);
        clock_state.age=129.999;CHECK(ChaosD12GroundGraceActive((uintptr_t)g_arena_game));clock_state.age=130;CHECK(!ChaosD12GroundGraceActive((uintptr_t)g_arena_game));
        ServiceTacticalAirRuns((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,12,live_players,1,.1f);CHECK(g_ultrakill.enemy_air_runs_total==enemy+1);
        /* Existing nonD12/oldSDK/co-op policy is not broadened. */
        role=HF_SESSION_HOST;g_d12_ground_grace.ready=0;CHECK(!ChaosD12GroundGraceActive((uintptr_t)g_arena_game));role=HF_SESSION_SOLO;g_coop_seen_in_mission=0;
        api->version=16;CHECK(!ChaosD12GroundGraceActive((uintptr_t)g_arena_game));api->version=20;
        air_level[CD_LG_DIFFICULTY_OFF]=11;CHECK(!ChaosD12GroundGraceActive((uintptr_t)g_arena_game));air_level[CD_LG_DIFFICULTY_OFF]=12;
        /* Leave/reenter reset uses actual mission reset, never timer extension. */
        game_state=HF_STATE_SHIP;ResetMissionState();CHECK(!g_d12_ground_grace.avatar && !g_d12_ground_grace.ready && g_d12_ground_grace.until==0);
        game_state=HF_STATE_MISSION;config.enabled=1;config.grace=7;clock_state.age=0;ChaosUpdateD12GroundGrace((uintptr_t)g_arena_game,&avatar,1);CHECK(g_d12_ground_grace.avatar==avatar && g_d12_ground_grace.until==30);
        TestAirRetireAfterBusyStream();
        printf("PASS %u new actual-air-service respawn-grace assertions\n",checks-before_checks);return;
}

static unsigned unissued_last_guard_refusals;
static int RefuseOnlyAfterAliasReserve(uintptr_t address,void* buffer,size_t size){
    if(address==(uintptr_t)g_director_mem+CHAOS_DIRECTOR_ROSTER_OFFSET && g_owned_alias.pending[0]>0){++unissued_last_guard_refusals;return 1;}
    return MockRead(address,buffer,size);
}
static void TestUnissuedConstructorReservation(void){
    unsigned first=checks;
    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT,11);ResetMockCountersAndModState();g_d12_owned_ever=0;
    uint8_t director[0x36c0]={0};float pos[3]={100,200,10};
    CdAliasPool pool={0};pool.enabled=1;pool.pending[2]=pool.planned_pending[2]=pool.issued=4;
    for(unsigned i=0;i<512;i++)director[0x6c0+i*24+0x12]=1;
    CdAliasUnissuedCheckpoint c=CdAliasCheckpoint(&pool,2);CHECK(CdAliasReserveD12(&pool,2,560,420));
    unsigned native_calls=g_roster_calls;int entered=-1;
    CHECK(!CallSpawnRosterRowTracked((uintptr_t)g_arena_game,director,g_bot_rows[3],pos,3,0x3c,pos,0,&entered));
    CHECK(!entered&&g_roster_calls==native_calls);CHECK(CdAliasCancelUnissued(&pool,2,c,entered));
    CHECK(pool.pending[2]==4&&pool.planned_pending[2]==4&&pool.issued==4);
    CHECK(!CdAliasCancelUnissued(&pool,2,c,0));
    memset(director,0,sizeof director);g_mock_fail_read_addr=(uintptr_t)director+0x6c0;g_mock_fail_read_countdown=0;
    c=CdAliasCheckpoint(&pool,2);CHECK(CdAliasReserveD12(&pool,2,560,420));entered=-1;
    CHECK(!CallSpawnRosterRowTracked((uintptr_t)g_arena_game,director,g_bot_rows[3],pos,3,0x3c,pos,0,&entered));CHECK(!entered&&g_roster_calls==native_calls);CHECK(CdAliasCancelUnissued(&pool,2,c,entered));CHECK(pool.pending[2]==4);
    g_mock_fail_read_addr=0;g_mock_fail_read_countdown=-1;
    c=CdAliasCheckpoint(&pool,2);CHECK(CdAliasReserveD12(&pool,2,560,420));entered=-1;g_mock_return_roster_entities=0;
    CHECK(!CallSpawnRosterRowTracked((uintptr_t)g_arena_game,director,g_bot_rows[3],pos,3,0x3c,pos,0,&entered));CHECK(entered&&g_roster_calls==native_calls+1);
    CHECK(!CdAliasCancelUnissued(&pool,2,c,entered));CHECK(pool.pending[2]==5&&pool.issued==5);
    CHECK(CdAliasBirth(&pool,2,777,1)==1);CHECK(pool.pending[2]==4&&pool.planned_pending[2]==4&&CdAliasKnown(&pool,2)==1);
    CHECK(CdAliasBirth(&pool,2,777,2)==0&&pool.pending[2]==4);
    CdAliasDeath(&pool,777);CHECK(CdAliasKnown(&pool,2)==0&&pool.pending[2]==4);
    c=CdAliasCheckpoint(&pool,2);CHECK(CdAliasReserveD12(&pool,2,560,420));
    ++pool.identity_count;CHECK(!CdAliasCancelUnissued(&pool,2,c,0));CHECK(pool.pending[2]==5);
    D12Setup38(80);Ratio41View(0,0,80);unissued_last_guard_refusals=0;
    HfApi refused_api=*hf;const HfApi* saved_api=hf;refused_api.read=RefuseOnlyAfterAliasReserve;hf=&refused_api;
    ChaosSpawnJob job={0};job.faction=0;job.row_slot=0;job.flags=0x3c;job.pos[0]=250;job.pos[1]=250;job.pos[2]=20;job.target[0]=100;job.target[1]=100;job.target[2]=20;
    CHECK(FixturePushJob(&g_spawn_queue,&job));unsigned before_calls=g_roster_calls,before_issued=g_d12_mission_issued,before_pool=g_owned_alias.issued;
    DrainTheaterSpawnQueue((uintptr_t)g_arena_game,(uintptr_t)g_director_mem);
    CHECK(unissued_last_guard_refusals==1);CHECK(g_roster_calls==before_calls);CHECK(g_spawn_queue.count==0);CHECK(g_owned_alias.pending[0]==0&&g_owned_alias.planned_pending[0]==0);
    CHECK(g_owned_alias.issued==before_pool&&g_d12_mission_issued==before_issued);hf=saved_api;
    printf("PASS %u new exact unissued-wrapper reservation assertions\n",checks-first);
}

#include "portal_pressure64.inc"
#include "population_handoff54.inc"
#include "release253_test.inc"
#include "combat_floor_test.inc"

int main(int argc, char** argv)
{
    /* Normal Clone Wars is a population policy, not permission for D12 pressure. */
    g_host_opts = cd_host_options_defaults();
    for (int diff = 1; diff <= 11; ++diff) {
        g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
        CHECK(ChaosNormalCloneWarsPopulation(diff));
        CHECK(!cd_host_options_active_for_difficulty(&g_host_opts, diff));
        for (int mode = CD_CHAOS_OFF; mode < CD_CHAOS_CLONE_WARS; ++mode) {
            g_host_opts.chaos_intensity = (CdChaosIntensity)mode;
            CHECK(!ChaosNormalCloneWarsPopulation(diff));
        }
    }
    CHECK(!ChaosNormalCloneWarsPopulation(0) && !ChaosNormalCloneWarsPopulation(12));
    g_host_opts = cd_host_options_defaults();
    /* Recognized live counts are supplied by the EM census. Deferred arrivals
     * add exactly once; friendly/inactive virtual groups must not skew enemies. */
    {
        int live[3] = {80, 10, 10};
        ChaosSpawnJob j; memset(&j, 0, sizeof j); j.faction = CHAOS_SQUIDS;
        CHECK(FixturePushJob(&g_spawn_queue, &j));
        g_tracker.reserved[CHAOS_BUGS] = 2;
        g_ultrakill.battalions[0].active = 1; g_ultrakill.battalions[0].faction = CHAOS_BOTS; g_ultrakill.battalions[0].unit_count = 3;
        g_ultrakill.battalions[1].active = 1; g_ultrakill.battalions[1].faction = 3; g_ultrakill.battalions[1].unit_count = 200;
        g_ultrakill.battalions[2].active = 0; g_ultrakill.battalions[2].faction = CHAOS_SQUIDS; g_ultrakill.battalions[2].unit_count = 200;
        ChaosAddDeferredPopulation(live);
        CHECK(live[0] == 83 && live[1] == 11 && live[2] == 12);
        ChaosSpawnQueueReset(&g_spawn_queue); memset(&g_tracker,0,sizeof g_tracker); memset(&g_ultrakill,0,sizeof g_ultrakill);
    }
    for (int native = 0; native < CHAOS_FACTIONS; ++native) {
        int population[3] = {0};
        for (int wave = 0; wave < 100; ++wave) {
            int chosen = ChaosChoosePopulationTarget(native, population, 10, 7u);
            CHECK(chosen >= 0 && chosen < CHAOS_FACTIONS);
            population[chosen] += 10;
        }
        for (int f = 0; f < CHAOS_FACTIONS; ++f)
            CHECK(population[f] == (f == native ? 800 : 100));
        population[native] = 100;
        population[(native + 1) % 3] = 400;
        population[(native + 2) % 3] = 400;
        CHECK(ChaosChoosePopulationTarget(native, population, 24, 7u) == native);
        CHECK(ChaosChoosePopulationTarget(native, population, 24, 0u) == -1);
    }
    CHECK(argc == 2 && strlen(argv[1]) < sizeof fixture);
    HfApi weight_api={.read=MockRead,.module_base=MockModuleBase};
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT,5u);
    hf=&weight_api;
    for (int f = 0; f < CHAOS_FACTIONS; ++f) {
        unsigned seen = 0u;
        for (int r = 0; r < CHAOS_CURATED_PER_FACTION; ++r) {
            g_rosters[f][r].valid = 1;
            g_rosters[f][r].role_id = (uint32_t)r + 1u;
            for (int d = 0; d < 10; ++d) {
                float weight = 1.0f;
                memcpy(g_rosters[f][r].row_bytes + 0x30u + d * 4u, &weight, 4u);
            }
        }
        g_rosters_loaded[f] = 1;
        for (int r = 0; r < CHAOS_CURATED_PER_FACTION; ++r) g_rosters[f][r].row_addr = (uintptr_t)(r+1);
        for (int diff = 6; diff <= 11; ++diff) {
            unsigned heavy_seen = 0u;
            for (int draw = 0; draw < 100; ++draw) {
                float a[3] = {100,100,0}, target[3] = {0,0,0};
                ChaosSpawnQueueReset(&g_spawn_queue);
                CHECK(FixtureEnqueuePlatoonEx(f,diff,6,0x3Cu,a,target,1u) == 6);
                unsigned heavies = 0u;
                for (uint32_t k = 0; k < g_spawn_queue.count; ++k) {
                    const ChaosSpawnJob* job = &g_spawn_queue.jobs[k];
                    if (job->row_slot >= 6u) ++heavies;
                    CHECK(job->is_wave_overflow == 1u && job->faction == f);
                }
                CHECK(heavies <= 1u && (diff >= 7 || heavies == 0u));
                heavy_seen += heavies;
            }
            CHECK(diff < 7 || heavy_seen > 0u);
        }
        ChaosSpawnQueueReset(&g_spawn_queue);
        for (int draw = 0; draw < 100; ++draw) {
            uint32_t roles[6]; int rows[6], heavies = 0;
            PickRoleArrayAndRows(f, 12, 6, roles, rows);
            for (int i = 0; i < 6; ++i) { if (rows[i] >= 6) ++heavies; seen |= 1u << rows[i]; }
            CHECK(heavies <= 1);
            PickRoleArrayAndRowsEx(f, 12, 6, roles, rows, 0);
            for (int i = 0; i < 6; ++i) CHECK(rows[i] < 6); /* Transport seats stay infantry-only. */
            PickRoleArrayAndRows(f, 5, 6, roles, rows);
            for (int i = 0; i < 6; ++i) CHECK(rows[i] < 6);
        }
        CHECK((seen & 0xFC0u) == 0xFC0u); /* Every added challenging ground row is reachable. */
    }
    hf=NULL;
    memset(g_rosters, 0, sizeof g_rosters);
    strcpy(fixture, argv[1]);
    CHECK(SetEnvironmentVariableA("LOCALAPPDATA", fixture));

    TestPolicyAndGuards();

    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 5u);
    ResetMockCountersAndModState();

    HfApi api = {0};
    ownership_test_api=&api;
    api.version = 20;
    api.size = sizeof api;
    api.build_id = Build;
    api.mod_folder = Folder;
    api.session = Session;
    api.game_state = GameState;api.add_screen=VisualMockAdd;api.screen_show=VisualMockShow;
    api.log = Log;
    api.set_status = Status;
    api.subscribe = Subscribe;
    api.on_game_thread = OnTick;
    api.on = OnEvent;
    api.read = MockRead;
    api.global = MockGlobal;
    api.read_code = MockReadCode;
    api.write = MockWrite;
    api.module_base = MockModuleBase;
    api.load_package = OwnershipLoadPackage;
    api.function = OwnershipFunction;
    api.get_live = OwnershipLive;
    api.spawn_explosion = MockSpawnExplosion;
    api.hook_function = MockHookFunction;
    api.is_authority=MockIsAuthority;api.entity_of_network=MockEntityOfNetwork;

    CHECK(hellforge_mod_init(NULL, (HfMod*)&ownership_test_api) == 1);
    api.version = 19; CHECK(hellforge_mod_init(&api, (HfMod*)&ownership_test_api) == 1); api.version = 20;
    api.size = offsetof(HfApi, set_status); CHECK(hellforge_mod_init(&api, (HfMod*)&ownership_test_api) == 1); api.size = sizeof api;
    fail_subscription = 1; CHECK(hellforge_mod_init(&api, (HfMod*)&ownership_test_api) == 1 && !ticks);
    subscriptions = 0; fail_subscription = 2; CHECK(hellforge_mod_init(&api, (HfMod*)&ownership_test_api) == 1 && !ticks);
    subscriptions = fail_subscription = 0;
    CHECK(hellforge_mod_init(&api, (HfMod*)&ownership_test_api) == 0 && subscriptions == 5 && ticks == 1);

    TestFailClosedPinsAndResidencyGate();
    TestSpawnersFallbacksAndJoiner();
    TestPerceptionMultiWay();

    /* Re-init with full SDK 16 mod channel + authority callbacks for co-op & migration tests */
    api.is_authority = MockIsAuthority;
    api.entity_of_network = MockEntityOfNetwork;
    api.send = MockSend;
    api.share_set = MockShareSet;
    api.share_get = MockShareGet;
    api.share_row = MockShareRow;
    subscriptions = ticks = 0;
    CHECK(hellforge_mod_init(&api, (HfMod*)&ownership_test_api) == 0 && subscriptions == 7 && ticks == 1);
    game_state=HF_STATE_SHIP;Tick(self,1,NULL);game_state=HF_STATE_MISSION;
    if(getenv("CHAOS_PORTAL64_ONLY")){TestPortalPressure();printf("PASS %u setup+portal checks\n",checks);return 0;}
    if(getenv("CHAOS_UNISSUED_ONLY")){TestUnissuedConstructorReservation();printf("PASS %u setup+unissued checks\n",checks);return 0;}
    if(getenv("CHAOS_FACTORY_MODE_ONLY")){TestFactoryModeActualAir(&api);printf("PASS %u affected setup+factory mode checks\n",checks);return 0;}
    if(getenv("CHAOS_RESPAWN_AIR_ONLY")){TestRespawnAirDirectOnly(&api);printf("PASS %u affected setup+air checks\n",checks);return 0;}
    if(getenv("CHAOS_RECYCLER_PRESSURE_ONLY")){TestV040UltrakillD12PoolsAndCloneWarsTheater(&api);printf("PASS %u affected pressure/theater checks\n",checks);return 0;}
    TestD12HostCardinality42();
    if(getenv("CHAOS_HOST_CARDINALITY_ONLY")){printf("PASS %u HOST cardinality checks\n",checks);return 0;}
    TestD12Ratio41();
    TestD12CargoDebtDecay49();
    if(getenv("CHAOS_D12_RATIO_ONLY")){printf("PASS %u D12 ratio checks\n",checks);return 0;}
    TestDeadOnlyRecycler40();
    TestEmergencyRecyclerRotation();
    if(getenv("CHAOS_RECYCLER_ONLY")){printf("PASS %u recycler checks\n",checks);return 0;}
    TestD12Observation36();
    TestD12PhysicalAndGrace37();
    TestD12GraceActualTick37();
    TestD12Capacity38();
    TestD12PhysicalHost39();
    if(getenv("CHAOS_D12_OBSERVATION_ONLY")){printf("PASS %u D12 observation checks\n",checks);return 0;}
    if(getenv("CHAOS_ALIAS_ONLY")){TestFullAlias34();TestLifecycle35();TestAliasWorldBoundary57();TestOwnedAliasSameMissionDestroyRetire();printf("PASS %u owned-alias experimental checks\n",checks);return 0;}
    if(getenv("CHAOS_CATCHUP_ONLY")){
        TestNormalAdaptiveAdmissionPolicy();
        TestNormalAdaptiveActualPartialArrivals();
        TestNormalAdaptiveAcceptedQueueShrinkAndSafety();
        TestNormalAdaptivePrimaryCapDoesNotStarveForeign();
        TestNormalAdaptiveActualFourWaveLifecycle();
        TestNormalForeignTieActualTwoWaveLifecycle();
        TestForeignTiePolicyAndD12PromotionParity();
        TestNormalCatchupConvergenceAndBackoff();
        TestNormalCatchupPendingAndHeavyEligibility();
        TestNormalCatchupPartialUncertaintyBackoff();
        TestNormalEscrowGlobalHeadroom();
        printf("PASS %u targeted catchup/admission/partial/fairness/D12 parity checks\n",checks);
        return 0;
    }
    if (getenv("CHAOS_TELEMETRY_ONLY")) {
        TestDisappearanceTelemetryBoundedAndReadFree();
        TestNormalAdaptiveActualPartialArrivals();
        /* Normal waves may use the separate transport callback path. This
         * fixture explicitly drains three sourced constructor jobs. */
        unsigned queue_before=trace_queue_logs;
        TestNormalAdaptiveAcceptedQueueShrinkAndSafety();
        CHECK(trace_queue_logs==queue_before+3u);
        printf("PASS %u targeted telemetry and preserved partial-arrival checks\n",checks);
        return 0;
    }
    TestHostClientSplitAndLateJoin(&api);
    TestIncompleteGroundRoster();
    TestStrictPeerRoster();
    TestClientStatusHeartbeat();
    TestMidMissionHostMigration();
    TestInvasionMissionSoak();
    TestGroundHandoff54();
    TestHostOptionsPresetsAndPrecedence(&api);
    TestNormalCloneWarsNativeRosterInitialization();
    TestNormalAdaptiveAdmissionPolicy();
    TestNormalAdaptiveActualPartialArrivals();
    TestNormalAdaptiveAcceptedQueueShrinkAndSafety();
    TestNormalAdaptivePrimaryCapDoesNotStarveForeign();
    TestNormalAdaptiveActualFourWaveLifecycle();
    TestNormalForeignTieActualTwoWaveLifecycle();
    TestForeignTiePolicyAndD12PromotionParity();
    TestPrepareMissionZeroPreloadAndPacedMissionQueue();
    TestH4SlowD11JoinerBarrierAndImmediateMissionSync();
    TestV034BotDropDeadlockAndCityHardening();
    TestV035Mission2PreloadRearmAndCoopSafeRoster();
    TestV040UltrakillD12PoolsAndCloneWarsTheater(&api);
    TestV050GenuineDifficulty12SlotAndGating(&api);
    TestV052HellForge05RelocatedEmAndPools(&api);
    TestMixedPlayerSpawnEligibility();
    TestCityScratchReservation();
    TestNetworkStateAvailability();
    TestNetworkListExpansion();
    TestNetworkListOwnership();
    TestNonFiniteRayBoundary();
    TestQaRay();
    TestInternalTreeQuery();
    TestSensorNodeBounds();
    TestV230OvernightDeliverables(&api);
    TestV231PlaytestDeliverables(&api);
    TestDirectorRosterExhaustion();
    TestOwnedAliasSameMissionDestroyRetire();
    TestOpening253();
    TestCombatFloor();
    TestRelease253();

    /* Visual-only air markers, D12 quota, cargo expiry and gunship cap. */
    {
        CHECK(strcmp(CHAOS_MOD_VERSION, "0.5.108") == 0);
        CHECK(chaos_init_0551_logs >= 2u);

        InitMockGameArenas(CHAOS_NATIVE_SQUIDS_BIT, 12u);
        ResetMockCountersAndModState();
        role = HF_SESSION_SOLO;
        game_state = HF_STATE_MISSION;
        api.hook_function = MockHookFunction;
        g_mock_fail_hook_install = 0;
        CHECK(g_mock_installed_beacon_detour==NULL);
        CHECK(beacon_spawn_logs==0 && beacon_intercept_logs==0);
        CHECK(ProveChaosRuntime()==1);
        #include "visual_checks.inc"

        /* 6) Clone Wars D12 quota floor, native starvation floor, hold-for-dropship, 30s transport pacing & 60s cargo decay */
        {
            int k[3] = {0, 42, 0}, p[3] = {0, 42, 0}, d[3] = {0, 0, 0};
            /* Native Squids=42 (<58): Bots & Bugs each get floor 16, and once foreign >= 14, native gets reinforcement room! */
            CHECK(ChaosD12CloneWarsRatioRoom(CHAOS_SQUIDS, k, p, d, CHAOS_BOTS, 80) == 21);
            CHECK(ChaosD12CloneWarsRatioRoom(CHAOS_SQUIDS, k, p, d, CHAOS_BUGS, 80) == 21);
            k[0] = p[0] = 14; k[2] = p[2] = 14;
            CHECK(ChaosD12CloneWarsRatioChoose(CHAOS_SQUIDS, k, p, d, 7u, CHAOS_BOTS, 90) == CHAOS_BUGS);
            CHECK(ChaosD12CloneWarsRatioRoom(CHAOS_SQUIDS, k, p, d, CHAOS_SQUIDS, 90) == (70 - 42));
            /* At 400 native units, preserves exact 80/10/10 (50) and above 460 walking_plus_unseen falls back to n/8 */
            int k400[3] = {0, 400, 0};
            CHECK(ChaosD12CloneWarsRatioRoom(CHAOS_SQUIDS, k400, k400, d, CHAOS_BOTS, 420) == 110);
            CHECK(ChaosD12CloneWarsRatioRoom(CHAOS_SQUIDS, k, p, d, CHAOS_BOTS, 470) == (42 / 3 - 14 < 0 ? 0 : 42 / 3 - 14));
        }

        /* Exercise live Clone Wars D12 recurring dropships across 60s cargo window expiry */
        {
            const HfApi* saved_hf = hf;
            D12Setup38(64);
            uintptr_t game = (uintptr_t)g_arena_game;
            g_host_opts.loaded_from_file = 1;
            g_host_opts.active_mode = CD_MODE_CLONES;
            g_host_opts.chaos_intensity = CD_CHAOS_CLONE_WARS;
            g_host_opts.theater_preset = CD_THEATER_CLONE_WARS;
            g_detected_mods_mode = CD_MODE_CLONES;
            memset(g_d12_cargo_calls, 0, sizeof g_d12_cargo_calls);
            memset(g_d12_cargo_troops, 0, sizeof g_d12_cargo_troops);
            memset(g_d12_cargo_slot_until, 0, sizeof g_d12_cargo_slot_until);
            memset(g_d12_cargo_slot_troops, 0, sizeof g_d12_cargo_slot_troops);
            g_last_chaos_transport_age = -1000.0;
            ChaosSpawnQueueReset(&g_spawn_queue);

            float anch[3] = {250.0f, 250.0f, 20.0f}, tgt[3] = {100.0f, 100.0f, 20.0f};
            /* 2-unit Bot trickle (14 live vs 16 target -> room=2 < 4) is HELD for dropship, NOT foot-queued! */
            Ratio41View(30, 0, 64);
            unsigned tr_before = g_transport_calls;
            DispatchChaosWave(game, (uintptr_t)g_director_mem, CHAOS_BOTS, 12, 24, anch, tgt);
            CHECK(g_transport_calls == tr_before && g_spawn_queue.count == 0u);

            /* At room=6 (10 live vs 16 target), dispatches 1 flying CIS Dropship at age=200! */
            clock_state.age = 200.0;
            Ratio41View(26, 0, 64);
            DispatchChaosWave(game, (uintptr_t)g_director_mem, CHAOS_BOTS, 12, 24, anch, tgt);
            CHECK(g_transport_calls == tr_before + 1u && g_d12_cargo_calls[CHAOS_BOTS] == 1u);
            g_pending.active = 0; ChaosTrackerReleaseUnusedReservations(&g_tracker, CHAOS_BOTS);

            /* Within <8s per-faction spacing (age=205), second transport is paced (held) */
            clock_state.age = 205.0;
            Ratio41View(18, 0, 64);
            DispatchChaosWave(game, (uintptr_t)g_director_mem, CHAOS_BOTS, 12, 24, anch, tgt);
            CHECK(g_transport_calls == tr_before + 1u);

            /* At age=212 (>=8s), 2nd Bot dropship launches (reaching per-faction concurrent cap = 2) */
            clock_state.age = 212.0;
            Ratio41View(18, 0, 64);
            DispatchChaosWave(game, (uintptr_t)g_director_mem, CHAOS_BOTS, 12, 24, anch, tgt);
            CHECK(g_transport_calls == tr_before + 2u && g_d12_cargo_calls[CHAOS_BOTS] == 2u);
            ServiceChaosDropZones(game, 1);
            ChaosSpawnQueueReset(&g_spawn_queue);
            g_pending.active = 0; ChaosTrackerReleaseUnusedReservations(&g_tracker, CHAOS_BOTS);

            /* Advance past 60s window TTL (age=305): both cargo windows expire -> 3rd & 4th CIS Dropships launch for 24-unit wave! */
            clock_state.age = 305.0;
            Ratio41View(6, 0, 64);
            DispatchChaosWave(game, (uintptr_t)g_director_mem, CHAOS_BOTS, 12, 24, anch, tgt);
            CHECK(g_transport_calls == tr_before + 4u && g_d12_cargo_calls[CHAOS_BOTS] == 2u);
            ServiceChaosDropZones(game, 1);
            ChaosSpawnQueueReset(&g_spawn_queue);
            g_pending.active = 0; ChaosTrackerReleaseUnusedReservations(&g_tracker, CHAOS_BOTS);

            /* Verify Clones D12 with 0 native gunships spawns up to 2 shootable CIS HMP Gunships + Clone Wars air pacing! */
            uint8_t cw_lg[0x3000] = {0}, cw_world[0xAF000] = {0};
            uintptr_t cw_wptr = (uintptr_t)cw_world, cw_lptr = (uintptr_t)cw_lg;
            memcpy(g_arena_game + CD_LG_CONTEXT_RVA, &cw_wptr, 8u);
            memcpy(cw_world + CD_LG_CONTEXT_OFF, &cw_lptr, 8u);
            cw_lg[CD_LG_DIFFICULTY_OFF] = 12u;
            uint32_t avs[4] = {0}; float lpos[4][3] = {{100.0f, 200.0f, 10.0f}};
            (void)CollectLivingPlayers(game, lpos, avs);
            g_d12_ground_grace.ready = 1; g_d12_ground_grace.avatar = avs[0]; g_d12_ground_grace.until = 0.0;
            config.air_runs_enabled = 1; config.grace = 7; landed = 1u;
            memset(&g_air_runs, 0, sizeof g_air_runs);
            memset(g_native_gunships, 0, sizeof g_native_gunships);
            g_air_runs.eagle_pkg_requested = g_air_runs.eagle_pkg_resident = 1;
            g_air_runs.gunship_pkg_requested = g_air_runs.gunship_pkg_resident = 1;
            g_air_runs.friendly_cd_s = g_air_runs.enemy_cd_s = g_air_runs.gunship_cd_s = 0.05f;
            /* End the quota-only alias fixture. SDK attribution must see the
             * same API object as this mock mod's registered owner. */
            hf=saved_hf;
            unsigned gs_before_cw = g_gunship_spawn_seen;
            ServiceTacticalAirRuns(game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, lpos, 1, 0.1f);
            CHECK(g_gunship_spawn_seen == gs_before_cw + 1u);
            CHECK(g_air_runs.friendly_cd_s >= 11.49f && g_air_runs.friendly_cd_s <= 16.05f);
            CHECK(g_air_runs.enemy_cd_s <= 0.21f && g_air_runs.strafe_burst_rem > 0);
            g_air_runs.strafe_burst_rem = 0;
            ServiceTacticalAirRuns(game, (uintptr_t)g_arena_exe, kArenaExeSize, 12, lpos, 1, 0.25f);
            CHECK(g_air_runs.enemy_cd_s >= 9.49f && g_air_runs.enemy_cd_s <= 13.55f);

            memset(&g_owned_alias, 0, sizeof g_owned_alias);
            memset(g_d12_cargo_calls, 0, sizeof g_d12_cargo_calls);
            memset(g_d12_cargo_troops, 0, sizeof g_d12_cargo_troops);
            hf = saved_hf;
            ResetMissionState();
            InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 5u);
            ResetMockCountersAndModState();
            role = HF_SESSION_SOLO; game_state = HF_STATE_MISSION;
            config = ChaosDefaults(); Publish();
        }
    }

    /* Kill switch latch & token mismatch tests */
    FILE* f = fopen(bridge, "wb"); CHECK(f != NULL);
    fprintf(f, "session=%lu\nenabled=0\n", token + 1);
    fclose(f);
    Seconds(1);
    CHECK(config.enabled == 1); /* wrong PID token ignored */

    f = fopen(stop_file, "wb"); CHECK(f != NULL); fclose(f);
    next_stop_check=GetTickCount64()+1000;
    CHECK(!Killed());
    next_stop_check=0;
    Seconds(1);
    CHECK(stopped == 1);
    CHECK(DeleteFileA(stop_file));
    Seconds(5);
    CHECK(stopped == 1); /* latched until session restart */

    TestD12ScanReuse38();
    TestDynamicBattleDirectorModesAndHotReload(&api);
    TestDirectorValveReload();
    TestPeerMessageRefusal(&api);
    /* Verify v2.8.0 tacticalRadioComms JSON parsing, 45s/120s sparsity, Regular-mode silence,
     * Holocomm HfDraw toast, and co-op kind=11 skybox capital-ship takedown replication. */
    {
        CdHostOptions ho_def = cd_host_options_defaults();
        CHECK(ho_def.tactical_radio_comms == 1);
        CdHostOptions ho_off;
        const char* j_off = "{\"format\":1,\"chaosIntensity\":\"clone-wars\",\"heavySeaf\":\"clone-wars\","
                            "\"fasterCorpseCleanup\":true,\"tacticalRadioComms\":false}";
        CHECK(cd_parse_host_options_json(j_off, strlen(j_off), &ho_off) == 1);
        CHECK(ho_off.tactical_radio_comms == 0);

        ChaosTacticalRadioResetMission();
        ChaosTacticalRadioSetEnabled(1);
        g_tac_radio_test_plays = 0u;
        g_tac_radio_test_toasts = 0u;

        /* Regular/Vanilla mode (theme == 0) never plays Star Wars radio chatter */
        CHECK(ChaosTacticalRadioEmit(TAC_CAT_PHASE, "CLONES", "EMPIRE", 100000ULL, 0L) == 0);
        CHECK(g_tac_radio_test_plays == 0u && g_tac_radio_test_toasts == 0u);

        /* Clones mode (theme == 1) emits Cue 0 and enforces 45s global + 120s category cooldowns */
        CHECK(ChaosTacticalRadioEmit(TAC_CAT_PHASE, "CLONES PHASE", "EMPIRE PHASE", 100000ULL, 1L) == 1);
        CHECK(g_tac_radio_test_plays == 1u && g_tac_radio_test_last_cue == TAC_CUE_REPUBLIC);
        CHECK(ChaosTacticalRadioEmit(TAC_CAT_ARMOR_SURGE, "SURGE", "SURGE", 120000ULL, 1L) == 0); /* <45s global */
        CHECK(ChaosTacticalRadioEmit(TAC_CAT_PHASE, "PHASE2", "PHASE2", 160000ULL, 1L) == 0);     /* <120s same cat */
        CHECK(ChaosTacticalRadioEmit(TAC_CAT_ARMOR_SURGE, "SURGE", "SURGE", 160000ULL, 2L) == 1); /* >=45s diff cat, Empire cue */
        CHECK(g_tac_radio_test_plays == 2u && g_tac_radio_test_last_cue == TAC_CUE_EMPIRE);

        /* Opt-out immediately suppresses audio & toast */
        ChaosTacticalRadioSetEnabled(0);
        CHECK(ChaosTacticalRadioEmit(TAC_CAT_EXTRACTION, "EX", "EX", 300000ULL, 1L) == 0);
        CHECK(g_tac_radio_until_ms == 0ULL);
        ChaosTacticalRadioSetEnabled(1);

        /* Delayed shockwave confirmation fires after 9.1s propagation delay with TAC_CUE_SHOCKWAVE,
         * and strictly respects both 45s global and 120s TAC_CAT_TAKEDOWN cooldowns. */
        ChaosTacticalRadioScheduleTakedown(1u, CHAOS_TAKEDOWN_REASON_OUTPOST, 400000ULL);
        CHECK(ChaosTacticalRadioServicePending(&api, self, 405000ULL, 1L) == 0);
        CHECK(ChaosTacticalRadioServicePending(&api, self, 409200ULL, 1L) == 1);
        CHECK(g_tac_radio_test_last_cue == TAC_CUE_SHOCKWAVE);

        /* Overlapping takedown <120s later is suppressed by TAC_CAT_TAKEDOWN cooldown */
        ChaosTacticalRadioScheduleTakedown(2u, CHAOS_TAKEDOWN_REASON_EXTRACTION, 460000ULL);
        CHECK(ChaosTacticalRadioServicePending(&api, self, 469500ULL, 1L) == 0);
        /* Takedown <45s after an ordinary callout is also suppressed by global cooldown */
        CHECK(ChaosTacticalRadioEmit(TAC_CAT_EXTRACTION, "EX", "EX", 530000ULL, 1L) == 1);
        ChaosTacticalRadioScheduleTakedown(2u, CHAOS_TAKEDOWN_REASON_EXTRACTION, 540000ULL);
        CHECK(ChaosTacticalRadioServicePending(&api, self, 549500ULL, 1L) == 0);
        /* Takedown >=120s after prior takedown AND >=45s after last callout succeeds */
        ChaosTacticalRadioScheduleTakedown(2u, CHAOS_TAKEDOWN_REASON_EXTRACTION, 580000ULL);
        CHECK(ChaosTacticalRadioServicePending(&api, self, 589500ULL, 1L) == 1);

        /* Presentation-only tactical_radio_comms flip leaves cd_host_gameplay_options_equal true
         * AND preserves active session overrides across consecutive LoadHostOptions(1) polls. */
        CdHostOptions ho_on = ho_off;
        ho_on.tactical_radio_comms = 1;
        ho_on.mtime_100ns = ho_off.mtime_100ns + 50000000ULL;
        CHECK(cd_host_gameplay_options_equal(&ho_off, &ho_on) == 1);
        ho_on.director_mode = CD_DIRECTOR_CAMPAIGN_ARC;
        CHECK(cd_host_gameplay_options_equal(&ho_off, &ho_on) == 0);

        {
            const HfApi* saved_hf = hf;
            HfMod* saved_self = self;
            hf = &api;
            self = (HfMod*)1;
            char tmp_dir[MAX_PATH] = {0};
            GetTempPathA(MAX_PATH, tmp_dir);
            char radio_opt_path[MAX_PATH];
            snprintf(radio_opt_path, sizeof radio_opt_path, "%schaos_radio_poll_%lu.json", tmp_dir, (unsigned long)GetCurrentProcessId());
            uint64_t rstamp = 134000000000000000ULL;
            CHECK(WriteTextWithMtime(radio_opt_path,
                                     "{\"format\":1,\"chaosIntensity\":\"standard\",\"directorMode\":\"standard\",\"tacticalRadioComms\":true}",
                                     rstamp));
            snprintf(g_host_options_path, sizeof g_host_options_path, "%s", radio_opt_path);
            g_host_options_mtime = 0ULL;
            g_host_options_size = 0ULL;
            g_local_radio_opts_mtime = 0ULL;
            g_local_radio_opts_size = 0ULL;
            g_bridge_user_edit_mtime = 0ULL;
            LoadHostOptions(0);
            CHECK(g_host_opts.loaded_from_file == 1 && g_host_opts.tactical_radio_comms == 1);

            /* Active in-game session override must survive TWO consecutive polls after radio-only flip */
            g_has_session_config = 1;
            config.cooldown = 777;
            CHECK(WriteTextWithMtime(radio_opt_path,
                                     "{\"format\":1,\"chaosIntensity\":\"standard\",\"directorMode\":\"standard\",\"tacticalRadioComms\":false}",
                                     rstamp += 20000000ULL));
            LoadHostOptions(1);
            CHECK(g_host_opts.tactical_radio_comms == 0 && g_has_session_config == 1 && config.cooldown == 777);
            CHECK(g_host_options_mtime == rstamp);
            LoadHostOptions(1);
            CHECK(g_host_opts.tactical_radio_comms == 0 && g_has_session_config == 1 && config.cooldown == 777);

            /* Authority handoff (host migration) must preserve mission takedown sequence & cooldowns,
             * including notification-first adoption -> identical shared snapshot -> promotion -> divergent clocks. */
            ChaosTacticalRadioSetEnabled(1);
            ResetMissionState();
            CHECK(g_last_capital_takedown_age == -1000.0 && g_capital_takedown_seq == 0u);

            unsigned saved_role = role;
            unsigned saved_state = state;
            int saved_landed = landed;
            role = HF_SESSION_JOINER;
            state = HF_STATE_MISSION;
            g_mission_closed = 0;
            g_interrupted_tick = 0;
            g_world_quiet = 0;
            stopped = 0;
            landed = 1;
            clock_state.age = 40.0;
            ChaosTacticalRadioObserveMissionAge(clock_state.age);
            InterlockedExchange(&g_air_notice_theme_mode, 1L);

            /* 1. Notification arrives FIRST on joiner before shared-state snapshot */
            uint64_t mock_hp = 2002ULL;
            memcpy(g_mock_local_user_mem + offsetof(HfLocalUser, host_peer), &mock_hp, sizeof mock_hp);
            if (g_arena_game) {
                void* uptr = g_mock_local_user_mem;
                memcpy(g_arena_game + CHAOS_LOCAL_USER_RVA, &uptr, sizeof uptr);
            }
            uint64_t host_peer = ChaosAirNoticeHostPeer(&api, self);
            CHECK(host_peer == 2002ULL);
            uint32_t mig_epoch = g_mission_epoch ? g_mission_epoch : 1u;
            g_mission_epoch = mig_epoch;
            g_air_notice_state_host = host_peer;
            g_air_notice_state_epoch = mig_epoch;
            ChaosAirNoticePacket td_pkt = {0};
            td_pkt.magic = 0x43414E31u;
            td_pkt.version = 1u;
            td_pkt.epoch = mig_epoch;
            td_pkt.sequence = 1u;
            td_pkt.ttl_ms = (uint16_t)(1u | (CHAOS_TAKEDOWN_REASON_OUTPOST << 4));
            td_pkt.kind = 11u;
            td_pkt.enemy = 0u;
            HfMessageEvent td_ev = {0};
            td_ev.from = host_peer;
            memcpy(td_ev.data, &td_pkt, sizeof td_pkt);
            td_ev.bytes = sizeof td_pkt;
            CHECK(ChaosAirNoticeReceive(&api, self, &td_ev, mig_epoch) == 1);
            CHECK(g_capital_takedown_seq == 1u && g_capital_takedown_reason == CHAOS_TAKEDOWN_REASON_OUTPOST);

            /* 2. Identical shared-state snapshot arrives later (e.g. at age=43s after a wall-clock pause) */
            clock_state.age = 43.0;
            ChaosSharedState same_st = {0};
            same_st.magic = CHAOS_SYNC_MAGIC;
            same_st.version = CHAOS_SYNC_VERSION;
            same_st.native_faction = 0xFFu;
            same_st.active_faction = 0xFFu;
            same_st.epoch = mig_epoch;
            same_st.host_peer = host_peer;
            same_st.landed = 1u;
            same_st.capital_takedown_seq = 1u;
            same_st.capital_takedown_reason = CHAOS_TAKEDOWN_REASON_OUTPOST;
            ApplySharedState(&same_st);
            /* Must preserve the notification-arrival mission age (40.0), NOT -1000.0 */
            CHECK(fabs(g_last_capital_takedown_age - 40.0) < 0.05);

            /* 3. Joiner promotes to host; wall-clock elapsed >= 180s (paused) while mission age is only 95.0s (+55s < 120s) */
            CHECK(ChaosTacticalRadioEmit(TAC_CAT_ARMOR_SURGE, "S1", "S1", 700000ULL, 1L) == 1);
            role = HF_SESSION_HOST;
            HandleHostMigration(0, 1);
            InterlockedExchange(&g_air_notice_theme_mode, 1L);
            CHECK(g_capital_takedown_seq == 1u && g_capital_takedown_reason == CHAOS_TAKEDOWN_REASON_OUTPOST);
            CHECK(ChaosTacticalRadioEmit(TAC_CAT_EXTRACTION, "E1", "E1", 720000ULL, 1L) == 0);
            CHECK(ChaosTacticalRadioEmit(TAC_CAT_ARMOR_SURGE, "S2", "S2", 780000ULL, 1L) == 0);

            g_last_capital_takedown_ms = GetTickCount64() > 200000ULL ? (GetTickCount64() - 180000ULL) : 1ULL;
            clock_state.age = 95.0;
            CHECK(ChaosTriggerCapitalTakedown(CHAOS_TAKEDOWN_REASON_EXTRACTION) == 0);
            CHECK(g_capital_takedown_seq == 1u);

            /* 4. Once >= 120 mission seconds AND >= 120 wall-clock seconds have elapsed, next takedown succeeds */
            clock_state.age = 161.0;
            CHECK(ChaosTriggerCapitalTakedown(CHAOS_TAKEDOWN_REASON_EXTRACTION) == 1);
            CHECK(g_capital_takedown_seq == 2u && g_capital_takedown_reason == CHAOS_TAKEDOWN_REASON_EXTRACTION);

            /* True mission reset clears mission takedown sequence and cooldowns */
            ResetMissionState();
            CHECK(g_capital_takedown_seq == 0u && g_last_capital_takedown_ms == 0ULL &&
                  g_last_capital_takedown_age == -1000.0 && g_tac_radio_last_any_ms == 0ULL);
            role = saved_role;
            state = saved_state;
            landed = saved_landed;

            DeleteFileA(radio_opt_path);
            g_host_options_path[0] = '\0';
            g_host_options_mtime = 0ULL;
            g_host_options_size = 0ULL;
            hf = saved_hf;
            self = saved_self;
        }

        /* v0.5.108: H3 (JOINER(Host A) -> JOINER(Host B) upstream host migration & HOST -> SOLO all-peers departure),
         * H6.1 (5.0f D12 ship poll throttle & mtime/size-gated ChaosLoadEntitiesDetour),
         * H7.2 (1.5f HF_STATE_PREPARE_SHIP settle + 4 pkgs / 250 ms drain), and
         * Feature 3 (tacticalRadioVolumePct PCM scaling <= -14 dBFS & presentation-only g_has_session_config preservation). */
        {
            const HfApi* saved_hf = hf;
            HfMod* saved_self = self;
            unsigned saved_role = role;
            unsigned saved_state = game_state;
            hf = &api;
            self = (HfMod*)&ownership_test_api;

            /* 1. Feature 3: PCM amplitude scaling across 25%..150%, <= -14 dBFS ceiling (int16 <= 6537), zero redundant regen,
             *    and ALL 5 presentation fields preserving g_has_session_config across consecutive LoadHostOptions(1) polls. */
            ChaosTacticalRadioSetVolumePct(100);
            ChaosTacticalRadioEnsureAudio();
            uint32_t builds_100 = g_tac_wav_build_count;
            ChaosTacticalRadioEnsureAudio();
            CHECK(g_tac_wav_build_count == builds_100);

            int16_t rep_100 = 0, emp_100 = 0, shk_100 = 0;
            for (uint32_t i = 0; i < TAC_RADIO_CHIME_FRAMES; ++i) {
                int16_t sr = 0, se = 0;
                memcpy(&sr, g_tac_wav_republic + 44u + (size_t)i * 2u, 2);
                memcpy(&se, g_tac_wav_empire + 44u + (size_t)i * 2u, 2);
                int16_t ar = sr < 0 ? (int16_t)-sr : sr;
                int16_t ae = se < 0 ? (int16_t)-se : se;
                if (ar > rep_100) rep_100 = ar;
                if (ae > emp_100) emp_100 = ae;
            }
            for (uint32_t i = 0; i < TAC_RADIO_SHOCK_FRAMES; ++i) {
                int16_t ss = 0;
                memcpy(&ss, g_tac_wav_shock + 44u + (size_t)i * 2u, 2);
                int16_t as = ss < 0 ? (int16_t)-ss : ss;
                if (as > shk_100) shk_100 = as;
            }
            CHECK(rep_100 > 400 && rep_100 <= 6537 && emp_100 > 400 && emp_100 <= 6537 && shk_100 > 600 && shk_100 <= 6537);
            const uint8_t* ptr_rep_100 = g_tac_wav_republic;
            uint8_t saved_rep_100_pcm[64];
            memcpy(saved_rep_100_pcm, ptr_rep_100 + 44u, sizeof saved_rep_100_pcm);
            ChaosTacticalRadioPlayCue(TAC_CUE_REPUBLIC);

            ChaosTacticalRadioSetVolumePct(25);
            CHECK(g_tac_wav_build_count == builds_100 + 1u && g_tac_wav_vol_pct == 25);
            CHECK(g_tac_wav_republic != ptr_rep_100 &&
                  memcmp(ptr_rep_100 + 44u, saved_rep_100_pcm, sizeof saved_rep_100_pcm) == 0);
            memset(g_tac_wav_slot_busy_until_ms, 0, sizeof g_tac_wav_slot_busy_until_ms);
            int16_t rep_25 = 0, shk_25 = 0;
            for (uint32_t i = 0; i < TAC_RADIO_CHIME_FRAMES; ++i) {
                int16_t sr = 0; memcpy(&sr, g_tac_wav_republic + 44u + (size_t)i * 2u, 2);
                int16_t ar = sr < 0 ? (int16_t)-sr : sr;
                if (ar > rep_25) rep_25 = ar;
            }
            for (uint32_t i = 0; i < TAC_RADIO_SHOCK_FRAMES; ++i) {
                int16_t ss = 0; memcpy(&ss, g_tac_wav_shock + 44u + (size_t)i * 2u, 2);
                int16_t as = ss < 0 ? (int16_t)-ss : ss;
                if (as > shk_25) shk_25 = as;
            }
            CHECK(rep_25 > 100 && rep_25 < rep_100 / 2 && shk_25 > 150 && shk_25 < shk_100 / 2);

            ChaosTacticalRadioSetVolumePct(150);
            CHECK(g_tac_wav_build_count == builds_100 + 2u && g_tac_wav_vol_pct == 150);
            ChaosTacticalRadioSetVolumePct(150);
            CHECK(g_tac_wav_build_count == builds_100 + 2u);
            int16_t rep_150 = 0, emp_150 = 0, shk_150 = 0;
            for (uint32_t i = 0; i < TAC_RADIO_CHIME_FRAMES; ++i) {
                int16_t sr = 0, se = 0;
                memcpy(&sr, g_tac_wav_republic + 44u + (size_t)i * 2u, 2);
                memcpy(&se, g_tac_wav_empire + 44u + (size_t)i * 2u, 2);
                int16_t ar = sr < 0 ? (int16_t)-sr : sr;
                int16_t ae = se < 0 ? (int16_t)-se : se;
                if (ar > rep_150) rep_150 = ar;
                if (ae > emp_150) emp_150 = ae;
            }
            for (uint32_t i = 0; i < TAC_RADIO_SHOCK_FRAMES; ++i) {
                int16_t ss = 0; memcpy(&ss, g_tac_wav_shock + 44u + (size_t)i * 2u, 2);
                int16_t as = ss < 0 ? (int16_t)-ss : ss;
                if (as > shk_150) shk_150 = as;
            }
            /* Every cue at 150% must scale above 100% AND respect <= -14 dBFS (<= 6537 int16 / <= 0.1995f / <= 0.95f)! */
            CHECK(rep_150 > rep_100 && rep_150 <= 6537 && emp_150 > emp_100 && emp_150 <= 6537 &&
                  shk_150 > shk_100 && shk_150 <= 6537);

            char tmp_dir[MAX_PATH] = {0};
            GetTempPathA(MAX_PATH, tmp_dir);
            char pres_opt_path[MAX_PATH];
            snprintf(pres_opt_path, sizeof pres_opt_path, "%schaos_pres_v29_%lu.json", tmp_dir, (unsigned long)GetCurrentProcessId());
            uint64_t pstamp = 134200000000000000ULL;
            role = HF_SESSION_HOST;
            CHECK(WriteTextWithMtime(
                      pres_opt_path,
                      "{\"format\":1,\"chaosIntensity\":\"standard\",\"directorMode\":\"standard\","
                      "\"tacticalRadioComms\":true,\"tacticalRadioVolumePct\":100,"
                      "\"walkerHudOpacityPct\":90,\"walkerStartFirstPerson\":false,\"walkerToggleVk\":118}",
                      pstamp));
            snprintf(g_host_options_path, sizeof g_host_options_path, "%s", pres_opt_path);
            g_host_options_mtime = 0ULL; g_host_options_size = 0u;
            g_local_radio_opts_mtime = 0ULL; g_local_radio_opts_size = 0u;
            g_bridge_user_edit_mtime = 0ULL;
            LoadHostOptions(0);
            CHECK(g_host_opts.loaded_from_file == 1 && g_tac_wav_vol_pct == 100);

            g_has_session_config = 1;
            config.cooldown = 654;
            /* Edit each of the 5 presentation fields across consecutive LoadHostOptions(1) polls -> g_has_session_config stays 1! */
            const char* pres_payloads[4] = {
                "{\"format\":1,\"chaosIntensity\":\"standard\",\"directorMode\":\"standard\","
                "\"tacticalRadioComms\":true,\"tacticalRadioVolumePct\":65,"
                "\"walkerHudOpacityPct\":90,\"walkerStartFirstPerson\":false,\"walkerToggleVk\":118}",
                "{\"format\":1,\"chaosIntensity\":\"standard\",\"directorMode\":\"standard\","
                "\"tacticalRadioComms\":true,\"tacticalRadioVolumePct\":65,"
                "\"walkerHudOpacityPct\":45,\"walkerStartFirstPerson\":false,\"walkerToggleVk\":118}",
                "{\"format\":1,\"chaosIntensity\":\"standard\",\"directorMode\":\"standard\","
                "\"tacticalRadioComms\":true,\"tacticalRadioVolumePct\":65,"
                "\"walkerHudOpacityPct\":45,\"walkerStartFirstPerson\":true,\"walkerToggleVk\":118}",
                "{\"format\":1,\"chaosIntensity\":\"standard\",\"directorMode\":\"standard\","
                "\"tacticalRadioComms\":true,\"tacticalRadioVolumePct\":65,"
                "\"walkerHudOpacityPct\":45,\"walkerStartFirstPerson\":true,\"walkerToggleVk\":5}"
            };
            for (int k = 0; k < 4; ++k) {
                CHECK(WriteTextWithMtime(pres_opt_path, pres_payloads[k], pstamp += 15000000ULL));
                LoadHostOptions(1);
                CHECK(g_has_session_config == 1 && config.cooldown == 654);
                LoadHostOptions(1);
                CHECK(g_has_session_config == 1 && config.cooldown == 654);
            }
            CHECK(g_tac_wav_vol_pct == 65 && g_host_opts.walker_hud_opacity_pct == 45 &&
                  g_host_opts.walker_start_first_person == 1 && g_host_opts.walker_toggle_vk == 0x05);
            DeleteFileA(pres_opt_path);
            g_host_options_path[0] = '\0';
            ChaosTacticalRadioSetVolumePct(100);

            /* 2. H3: Surviving non-promoted joiner enters HF_STATE_MISSION naturally (without manually seeding previous_host_peer!)
             *    so ChaosUpdate's ResetMissionState() + post-reset capture records Host A=1001, survives a 1-tick 0 gap,
             *    and immediately reconciles JOINER(Host B=2002) while preserving mission takedown sequence & cooldowns. */
            InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT, 10u);
            ResetMockCountersAndModState();
            if (g_arena_game) {
                void* uptr = g_mock_local_user_mem;
                memcpy(g_arena_game + CHAOS_LOCAL_USER_RVA, &uptr, sizeof uptr);
            }
            role = HF_SESSION_JOINER;
            state = HF_STATE_SHIP;
            game_state = HF_STATE_MISSION;
            previous_role = 0u;
            previous_session_role = HF_SESSION_JOINER;
            uint64_t hp_a = 1001ULL, hp_zero = 0ULL, hp_b = 2002ULL;
            memcpy(g_mock_local_user_mem + offsetof(HfLocalUser, host_peer), &hp_a, sizeof hp_a);
            Tick(self, 0.016f, NULL);
            CHECK(state == HF_STATE_MISSION && previous_host_peer == hp_a);

            ChaosSharedState st_a = {0};
            st_a.magic = CHAOS_SYNC_MAGIC; st_a.version = CHAOS_SYNC_VERSION;
            st_a.host_peer = hp_a; st_a.epoch = 9u;
            st_a.native_faction = CHAOS_BUGS; st_a.landed = 1u;
            st_a.mission_spawned = 14u; st_a.attempts = 3u;
            st_a.cooldown_rem_ms = 25000; st_a.empire_mode = 1u;
            st_a.capital_takedown_seq = 2u; st_a.capital_takedown_reason = CHAOS_TAKEDOWN_REASON_ESCALATION;
            st_a.gunship_net_ids[0] = 0x1234u;
            ApplySharedState(&st_a);
            g_last_sent_status_epoch = 9u;
            g_next_client_status_ms = GetTickCount64() + 60000ULL;
            g_air_visual.active = 42u;
            g_skybox_orbitals.rounds[0].active = 1;
            g_skybox_orbitals.rounds[0].generation = 7u;
            g_skybox_orbitals.rounds[0].hull_id = 1u;
            g_skybox_orbitals.rounds[0].fire_delay_s = 1.5f;
            CHECK(g_shared_applied == 1 && g_client_host_empire_mode == 1 &&
                  g_air_runs.gunship_net_ids[0] == 0x1234u && g_capital_takedown_seq == 2u);
            double saved_cd_next = clock_state.next;
            unsigned prev_orb_handoff = orbital_handoff;

            /* 1-tick host_peer == 0 gap during host migration -> retains previous_host_peer == 1001 */
            memcpy(g_mock_local_user_mem + offsetof(HfLocalUser, host_peer), &hp_zero, sizeof hp_zero);
            Tick(self, 0.016f, NULL);
            CHECK(previous_host_peer == hp_a);

            /* Next tick: Host B (2002) takes over while local client stays HF_SESSION_JOINER!
             * ChaosUpdate calls HandleJoinerUpstreamHostChanged (resetting g_last_sent_status_epoch=0 & g_next_client_status_ms=0)
             * and immediately dispatches a fresh status heartbeat under the new epoch (!= 9u) in the same frame! */
            uint32_t epoch_before_handoff = g_mission_epoch;
            memcpy(g_mock_local_user_mem + offsetof(HfLocalUser, host_peer), &hp_b, sizeof hp_b);
            Tick(self, 0.016f, NULL);
            CHECK(previous_host_peer == hp_b && g_mission_epoch == epoch_before_handoff + 1u);
            CHECK(g_shared_applied == 0 && g_last_adopted_state.host_peer == 0ULL && g_client_host_empire_mode == -1);
            CHECK(g_air_visual.active == 0u && !g_skybox_orbitals.rounds[0].active && orbital_handoff == prev_orb_handoff + 1u);
            CHECK(g_air_runs.gunship_net_ids[0] == 0u && g_air_runs.gunship_entities[0] == 0u);
            CHECK(g_last_sent_status_epoch != 9u && g_last_sent_status_epoch == g_mission_epoch);
            /* Direct HandleJoinerUpstreamHostChanged check also proves both heartbeat timers zeroed before send */
            g_last_sent_status_epoch = 77u;
            g_next_client_status_ms = 999999ULL;
            HandleJoinerUpstreamHostChanged(2002ULL, 3003ULL);
            CHECK(g_last_sent_status_epoch == 0u && g_next_client_status_ms == 0ULL);
            /* Mission-scoped capital takedown sequence & wave cooldown preserved! */
            CHECK(g_capital_takedown_seq == 2u && fabs(clock_state.next - saved_cd_next) < 0.5);

            /* HOST -> SOLO immediate all-peers departure reconciliation */
            role = HF_SESSION_HOST;
            game_state = state = HF_STATE_MISSION;
            previous_role = 1u;
            previous_session_role = HF_SESSION_HOST;
            g_coop_seen_in_mission = 1;
            g_peer_sync[0].active = 1u; g_peer_sync[0].peer = 3003ULL; g_peer_sync[0].resident_mask = 0u;
            g_peer_sync[1].active = 1u; g_peer_sync[1].peer = 4004ULL; g_peer_sync[1].resident_mask = 3u;
            g_air_end[AIR_END_VISUAL].bytes = 8u;
            unsigned leaves_before = peer_leave_logs;
            role = HF_SESSION_SOLO;
            Tick(self, 0.016f, NULL);
            CHECK(!g_peer_sync[0].active && !g_peer_sync[1].active && peer_leave_logs == leaves_before + 2u);
            CHECK(!ChaosAirTerminalPending() && g_coop_seen_in_mission == 1);

            /* 3. H6.1: 5.0f D12 ship poll throttle once state==1 && online_cap_raised && item_synced,
             *    and zero redundant registered-items.json disk reads in ChaosPostLoadEntitiesSync when mtime/size unchanged. */
            char h6_dir[MAX_PATH];
            snprintf(h6_dir, sizeof h6_dir, "%schaos_h6_%lu", tmp_dir, (unsigned long)GetCurrentProcessId());
            CreateDirectoryA(h6_dir, NULL);
            char h6_reg[MAX_PATH];
            snprintf(h6_reg, sizeof h6_reg, "%s\\registered-items.json", h6_dir);
            FILE* h6f = fopen(h6_reg, "wb");
            CHECK(h6f != NULL);
            fputs("{\"format\":1,\"items\":[]}", h6f);
            fclose(h6f);
            snprintf(g_mock_logs_dir, sizeof g_mock_logs_dir, "%s", h6_dir);
            api.logs_folder = MockLogsFolder;
            memset(&g_d12_slot, 0, sizeof g_d12_slot);
            ChaosEnsureD12SlotAndItemEx(1);
            CHECK(g_d12_slot.item_synced == 1 && g_d12_slot.item_registered == 1);

            unsigned reads_before_load_ent = g_d12_test_reg_reads;
            ChaosPostLoadEntitiesSync();
            ChaosPostLoadEntitiesSync();
            CHECK(g_d12_test_reg_reads == reads_before_load_ent);

            g_d12_slot.state = 1;
            g_d12_slot.online_cap_raised = 1;
            game_state = state = HF_STATE_SHIP;
            g_d12_sync_poll = 0.0f;
            Tick(self, 0.016f, NULL);
            CHECK(g_d12_sync_poll > 4.9f && g_d12_test_reg_reads == reads_before_load_ent);
            /* Before item_synced/cap_raised complete, poll stays fast at 0.10f */
            g_d12_slot.online_cap_raised = 0;
            g_d12_sync_poll = 0.0f;
            Tick(self, 0.016f, NULL);
            if (!g_d12_slot.online_cap_raised) CHECK(fabsf(g_d12_sync_poll - 0.10f) < 0.02f);
            api.logs_folder = NULL;
            g_mock_logs_dir[0] = '\0';
            DeleteFileA(h6_reg);

            /* 4. H7.2: 1.5f initial settle delay on HF_STATE_PREPARE_SHIP entry + 4 pkgs / 250 ms slice drain. */
            CHECK(CHAOS_RELEASE_SLICE == 4u);
            InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT, 10u);
            ResetMockCountersAndModState();
            CHECK(ProveChaosRuntime());
            role = HF_SESSION_SOLO;
            game_state = state = HF_STATE_MISSION;
            uintptr_t gbase_h7 = (uintptr_t)g_arena_game;
            for (uint32_t p = 0; p < 10u; ++p) {
                uint64_t pid = 0x990000ULL + p;
                MockPkgRequest(NULL, &pid, 1u);
                CHECK(ChaosRequestMissionPackage(gbase_h7, (uintptr_t)g_pkg_sys_mem, pid));
            }
            CHECK(g_chaos_owned_pkg_count == 10u);
            unsigned rel_before = g_pkg_release_calls;

            /* Mid-mission host drop / return transitions directly into HF_STATE_PREPARE_SHIP */
            game_state = HF_STATE_PREPARE_SHIP;
            Tick(self, 0.016f, NULL);
            CHECK(g_chaos_owned_pkg_count == 10u && g_pkg_release_calls == rel_before && g_ship_release_delay > 1.45f);
            /* Advance 1.40s (< 1.50s settle): still zero package releases during Stingray world-unload burst! */
            for (int f = 0; f < 14; ++f) Tick(self, 0.10f, NULL);
            CHECK(g_chaos_owned_pkg_count == 10u && g_pkg_release_calls == rel_before);
            /* Cross 1.50s settle -> drains slice 1 of 4 packages (6 remaining, 0.25s delay) */
            Tick(self, 0.15f, NULL);
            CHECK(g_chaos_owned_pkg_count == 6u && g_pkg_release_calls == rel_before + 4u);
            /* +0.20s (< 0.25s): not yet due */
            Tick(self, 0.20f, NULL);
            CHECK(g_chaos_owned_pkg_count == 6u);
            /* +0.10s (>= 0.25s): drains slice 2 of 4 packages (2 remaining) */
            Tick(self, 0.10f, NULL);
            CHECK(g_chaos_owned_pkg_count == 2u && g_pkg_release_calls == rel_before + 8u);
            /* +0.26s (>= 0.25s): drains final 2 packages -> 0 remaining, retries cleared! */
            Tick(self, 0.26f, NULL);
            CHECK(g_chaos_owned_pkg_count == 0u && g_ship_release_retries == 0u && g_pkg_release_calls == rel_before + 10u);

            role = saved_role;
            game_state = state = saved_state;
            hf = saved_hf;
            self = saved_self;
        }
    }
    printf("PASS %u checks; Chaos %s co-op policy, partial-headroom/fallback, Mega City anchor & stranded pruner, %u code pins verified\n",
           checks, CHAOS_MOD_VERSION, (unsigned)CPIN_COUNT);
    return 0;
}





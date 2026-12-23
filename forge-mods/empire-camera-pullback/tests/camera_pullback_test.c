/* Comprehensive C11 unit, offline-capture & 65,672-unit D11 stress suite for empire-camera-pullback 0.1.16.
 * Exercises the exact production implementation in ../src/camera_pullback.c across:
 *   1. INI parsing, defaults, UTF-8 BOM, clamping, and fail-closed allow_experimental_spring_arm.
 *   2. All 79 Compact LEGO (resource, expected_node_count) pairs + vanilla node-count rejection.
 *   3. Offline PE capture pin verification against camera-capture-mission (7 engine pins).
 *   4. Game state guards (TITLE/SPLASH/PREPARE_SHIP blocked; SHIP blocked by default, allowed when opted in).
 *   5. HellForge terminal camera guard (NONE=0 and IDLE=1 allowed; MOVING=2, HELD=3, RETURNING=4 blocked).
 *   6. 4-player co-op LocalUser + PlayerManager (slots 0..3) + EntityManager + HealthManager + offline localFlag.
 *   7. Instant 0.0f bypass & frame-exact pose restoration on ADS (fov < 0.85), FPV/iron sights (dist < 0.55m),
 *      Hellpod / Pelican / FRV link, distant cutscene camera, and Super Destroyer Armory front-preview.
 *   8. Occupied walker profile across all 4 walker IDs (EXO-45/49/51/55), film-scale 2.28x AT-ST auto-detect,
 *      HF_ON_SPAWN O(1) tracking, and rejection of unoccupied parked walkers and teammates' walkers in co-op.
 *   9. Synchronous Havok raycast wall/ceiling/bulkhead clamping + fail-closed when raycast is unavailable.
 *  10. Atomic 4 -> 5 (MISSION -> PREPARE_SHIP) teardown disarm (exe+0x1E6B3E guard), HF_EVENT_SESSION_END
 *      permanent latch, and GetLastError() + SSE MXCSR preservation across EcpStepDetour.
 *  11. Level-11 65,672-unit world stress & real QPC benchmark (< 50 us/frame, O(1) steady-state reads,
 *      zero full-world scans on non-LEGO armor, LEGO armor, HF_ON_SPAWN walkers, and midpoint camera discovery).
 *  12. Co-op teammate Helldiver hijack rejection (FPV/ADS & vanilla armor) + walker fov==0 / avatar==0 fail-closed.
 *  13. Paused / sub-tick unoverwritten-pose guard (zero cumulative camera drift + base-pose restoration).
 *  14. 30-second QPC health telemetry log format & hard 1000 us safety watchdog fail-closed latch.
 *  15. AT-TE muzzle convergence and live ownership on handoff, unlink, bypass and disarm.
 *  16. Lambda cruise, terminal fold, liftoff, peer and standalone shootdowns. */

/* Intercept only the peer lifetime test. All other tests use the Win32 loader. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static BOOL WINAPI TestGetModuleHandleExA(DWORD flags, LPCSTR name, HMODULE* mod);
static FARPROC WINAPI TestGetProcAddress(HMODULE mod, LPCSTR name);
static BOOL WINAPI TestFreeLibrary(HMODULE mod);
static int g_writer_loaded;
static HMODULE WINAPI TestGetModuleHandleW(LPCWSTR name)
{
    if (name && !wcscmp(name, L"empire_atst_writer.dll"))
        return g_writer_loaded ? (HMODULE)&g_writer_loaded : NULL;
    return GetModuleHandleW(name);
}
#define GetModuleHandleW TestGetModuleHandleW
#define GetModuleHandleExA TestGetModuleHandleExA
#define GetProcAddress TestGetProcAddress
#define FreeLibrary TestFreeLibrary
#define ECP_UNIT_TEST 1
#include "../src/camera_pullback.c"
#undef GetModuleHandleW
#undef GetModuleHandleExA
#undef GetProcAddress
#undef FreeLibrary

#include <assert.h>
#include <stdarg.h>
#include <stdlib.h>

static int g_tests_run = 0;
static int g_tests_failed = 0;

#define TEST_CHECK(cond, msg) do { \
    g_tests_run++; \
    if (!(cond)) { \
        fprintf(stderr, "[FAIL] %s (line %d): %s\n", __func__, __LINE__, (msg)); \
        g_tests_failed++; \
        return; \
    } \
} while (0)

#define TEST_NEAR(a, b, eps, msg) TEST_CHECK(fabsf((a) - (b)) <= (eps), (msg))

static struct {
    const char *dll, *symbol;
    FARPROC proc;
    int missing, end_on_lookup;
    int attempts, refs, lookups, calls, releases, errors;
} g_loader;

static BOOL WINAPI TestGetModuleHandleExA(DWORD flags, LPCSTR name, HMODULE* mod)
{
    if (!g_loader.dll) return GetModuleHandleExA(flags, name, mod);
    ++g_loader.attempts;
    if (flags || strcmp(name, g_loader.dll) || g_loader.refs) ++g_loader.errors;
    if (g_loader.missing) return FALSE;
    *mod = (HMODULE)&g_loader; /* A reload may reuse the same address. */
    ++g_loader.refs;
    return TRUE;
}

static FARPROC WINAPI TestGetProcAddress(HMODULE mod, LPCSTR name)
{
    if (!g_loader.dll) return GetProcAddress(mod, name);
    if (mod != (HMODULE)&g_loader || g_loader.refs != 1 || strcmp(name, g_loader.symbol)) ++g_loader.errors;
    ++g_loader.lookups;
    if (g_loader.end_on_lookup) InterlockedExchange(&g_sessionEnded, 1);
    return g_loader.proc;
}

static BOOL WINAPI TestFreeLibrary(HMODULE mod)
{
    if (!g_loader.dll) return FreeLibrary(mod);
    if (mod != (HMODULE)&g_loader || g_loader.refs != 1) ++g_loader.errors;
    --g_loader.refs;
    ++g_loader.releases;
    return TRUE;
}

/* ---- Mock Engine World, Units, PlayerManager, EntityManager, HealthManager & HfApi ------------------------------ */

typedef struct MockSceneGraph {
    uint8_t pad0[0x10];
    uint32_t node_count;      /* +0x10 */
    uint32_t pad14;
    uintptr_t link_parent;    /* +0x18 */
    uintptr_t local_poses;    /* +0x20 */
    uintptr_t world_poses;    /* +0x28 */
    uint8_t pad30[8];
    uintptr_t topology;       /* +0x38 */
    uintptr_t node_names;     /* +0x40 */
    uint8_t pad48[8];
    uintptr_t dirty_words;    /* +0x50 */
    uint32_t dirty_num_bits;  /* +0x58 */
    uint32_t dirty_storage[7]; /* Up to 200 fixture nodes plus bit zero. */
} MockSceneGraph;

_Static_assert(offsetof(MockSceneGraph, node_count) == ECP_GRAPH_NODE_COUNT &&
               offsetof(MockSceneGraph, link_parent) == ECP_GRAPH_LINK_PARENT &&
               offsetof(MockSceneGraph, local_poses) == ECP_GRAPH_LOCAL_POSES &&
               offsetof(MockSceneGraph, dirty_words) == ECP_GRAPH_DIRTY_WORDS &&
               offsetof(MockSceneGraph, dirty_num_bits) == ECP_GRAPH_DIRTY_NUM_BITS, "SceneGraph write ABI");

static void InitMockGraph(MockSceneGraph* graph, uint32_t nodes)
{
    graph->node_count = nodes;
    graph->dirty_words = (uintptr_t)graph->dirty_storage;
    graph->dirty_num_bits = (nodes + 32u) & ~31u; /* +0x09EB1D DirtyBitArray::resize word-rounded capacity */
}

typedef struct MockCamera {
    uint8_t pad0[0x34];
    float vertical_fov;       /* +0x34 */
} MockCamera;

typedef struct MockUnit {
    uintptr_t vtable;         /* +0x00 */
    uint32_t ref;             /* +0x08 */
    uint32_t pad0C;
    uint8_t pad10[0x20];
    uintptr_t res_ptr;        /* +0x30 */
    uint8_t pad38[0x28];
    MockSceneGraph graph;     /* +0x60 */
    uint8_t pad_after_graph[0x1D0 - 0x60 - sizeof(MockSceneGraph)];
    uintptr_t parent;         /* +0x1D0 */
    uintptr_t first_child;    /* +0x1D8 */
    uintptr_t next_sibling;   /* +0x1E0 */

    /* Test-owned backing storage */
    uint16_t link_type, mount;
    uint64_t resource_storage;
    float local_poses[200][16];
    float world_poses[200][16];
    uint32_t node_names[200];
    int cam_count;
    MockCamera cam;
} MockUnit;

_Static_assert(offsetof(MockUnit, graph) == 0x60 && offsetof(MockUnit, graph.topology) == ECP_UNIT_TOPO_OFFSET &&
               offsetof(MockUnit, parent) == 0x1D0 &&
               offsetof(MockUnit, next_sibling) == 0x1E0, "child attachment ABI");

/* Compact prop/enemy stub matching Stingray Unit header layout for 65,672-unit Level-11 stress tests. */
typedef struct MockPropUnit {
    uintptr_t vtable;         /* +0x00 */
    uint32_t ref;             /* +0x08 */
    uint32_t pad0C;
    uint8_t pad10[0x20];
    uintptr_t res_ptr;        /* +0x30 */
    uint64_t resource_storage;
    int cam_count;
    uint8_t pad44[0x1C];
    MockSceneGraph graph;
} MockPropUnit;

_Static_assert(offsetof(MockPropUnit, graph) == 0x60, "prop graph offset");

#define MOCK_PROP_TAG 0x50524F50u

static uintptr_t g_replaced_graph_unit, g_replaced_graph;
static uintptr_t MockVtableGraph(uintptr_t u)
{
    if (u == g_replaced_graph_unit) return g_replaced_graph;
    return u + 0x60u;
}
static int MockVtableCamCount(uintptr_t u)
{
    if (((const MockPropUnit*)u)->pad0C == MOCK_PROP_TAG) {
        return ((MockPropUnit*)u)->cam_count;
    }
    return ((MockUnit*)u)->cam_count;
}
static uintptr_t MockVtableCamera(uintptr_t u, uint32_t idx)
{
    if (((const MockPropUnit*)u)->pad0C == MOCK_PROP_TAG) return 0;
    return idx == 0 ? (uintptr_t)&((MockUnit*)u)->cam : 0;
}

static uint8_t g_mock_exe_module[ECP_EXE_UNIT_VTABLE + 0x200];
static uint8_t g_mock_rogue_vtable[0x200];
static uint8_t g_mock_world[0x231000];
static uintptr_t g_mock_unit_list[16];
static uint32_t g_mock_unit_count;

static uint8_t g_mock_game_module[0x3500000];
static uint8_t g_mock_local_user[0xC000];
static uint8_t g_mock_player_mgr[0x1000];
static uint8_t g_mock_player_descs[4][32];
static uint8_t g_mock_entity_mgr[0xF40000];
static uint8_t g_mock_em_net_buckets[64 * 8];
static uint8_t g_mock_em_ent_buckets[64 * 8];
static uint8_t g_mock_health_mgr[0x2000];
static uint8_t g_mock_hm_buckets[64 * 8];
static uint8_t g_mock_hm_records[8 * ECP_HM_RECORD_STRIDE];

static MockUnit g_shuttle_unit;
static int g_wing_calls, g_crash_root_calls;
#define MOCK_WEAPON_REF 0x400200u
static MockUnit g_weapons[17];
static int g_weapon_calls, g_weapon_updates;
static MockUnit g_cam_unit;
static MockUnit g_drop_cam_unit;
static MockUnit g_diver_unit;
static MockUnit g_garment_unit;
static MockUnit g_walker_unit;
static MockUnit g_walker_unit_b;
static MockUnit g_teammate_unit;
static MockUnit g_teammate_garment;

static volatile uint32_t g_mock_game_state = HF_STATE_MISSION;
static uint32_t g_mock_browse_cam = HF_BROWSE_CAMERA_IDLE;
static uint32_t g_mock_net_to_entity_id = 0x100055u;
static uint32_t g_mock_net_to_entity_key = 0x42u;

static uint64_t g_hf_read_calls = 0;
static int g_orig_step_calls = 0;
static int g_set_pose_calls = 0;
static volatile LONG g_invalid_pose_calls = 0;
static volatile LONG g_rogue_vtable_calls = 0;
static int g_update_unit_calls = 0;
static int g_mutate_cam_pose_in_place = 0;
static float g_last_set_pose[16];
static DWORD g_seen_err_in_orig = 0;
static unsigned int g_seen_csr_in_orig = 0;
static int g_corrupt_csr_inside_raycast = 0;

static int g_ray_should_hit = 0;
static EcpVec3 g_ray_hit_point = {0, 0, 0};

static char g_log_history[16][512];
static uint32_t g_log_count = 0;
static char g_last_status[256];

static uintptr_t g_fail_hf_read_addr_a = 0u;
static uintptr_t g_fail_hf_read_addr_b = 0u;

static int MockHfRead(uintptr_t addr, void* buf, size_t sz)
{
    g_hf_read_calls++;
    if (addr < 0x10000u || buf == NULL) return 1;
    if ((g_fail_hf_read_addr_a && addr == g_fail_hf_read_addr_a) ||
        (g_fail_hf_read_addr_b && addr == g_fail_hf_read_addr_b)) return 1;
    memcpy(buf, (const void*)addr, sz);
    return 0;
}

static void MockLog(HfMod* m, const char* fmt, ...)
{
    (void)m;
    if (!fmt) return;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    memcpy(g_log_history[g_log_count % 16u], buf, sizeof(buf));
    g_log_count++;
}

static void MockSetStatus(HfMod* m, const char* text)
{
    (void)m;
    snprintf(g_last_status, sizeof(g_last_status), "%s", text ? text : "");
}

static int LogHistoryContains(const char* needle)
{
    uint32_t n = g_log_count < 16u ? g_log_count : 16u;
    for (uint32_t i = 0; i < n; i++) {
        if (strstr(g_log_history[i], needle) != NULL) return 1;
    }
    return 0;
}

static const char* MockBuildId(void) { return "25480438"; }
static uint32_t MockGameState(HfMod* m) { (void)m; return g_mock_game_state; }

static int MockBrowseState(HfMod* m, HfBrowseState* out)
{
    (void)m;
    memset(out, 0, out->size < sizeof(*out) ? out->size : sizeof(*out));
    out->size = (uint32_t)sizeof(*out);
    out->state = HF_BROWSE_READY;
    out->camera = g_mock_browse_cam;
    return 1;
}

static uint32_t MockEntityOfNetwork(HfMod* m, uint32_t net)
{
    (void)m;
    return net == g_mock_net_to_entity_key ? g_mock_net_to_entity_id : 0xFFFFFFFFu;
}

static uintptr_t MockGlobal(HfMod* m, const char* name)
{
    (void)m;
    if (strcmp(name, "LocalUser") == 0) return (uintptr_t)(g_mock_game_module + ECP_GAME_LOCALUSER_GLOBAL);
    if (strcmp(name, "PlayerManager") == 0) return (uintptr_t)(g_mock_game_module + ECP_GAME_PLAYERS_GLOBAL);
    if (strcmp(name, "EntityManager") == 0) return (uintptr_t)(g_mock_game_module + ECP_GAME_ENTITIES_GLOBAL);
    if (strcmp(name, "DropAnchors") == 0) return (uintptr_t)(g_mock_game_module + 0x3326658u);
    if (strcmp(name, "HealthManager") == 0) return (uintptr_t)(g_mock_game_module + ECP_GAME_HEALTH_GLOBAL);
    return 0;
}

static HfStateListener g_sub_state;
static HfStateListener g_sub_mstart;
static HfStateListener g_sub_mend;
static HfSpawnListener g_sub_spawn;
static HfStatListener g_sub_stat;
static HfEventCallback g_on_session_end;
static HfEventCallback g_on_game_loaded;

static int MockOn(HfMod* m, HfEvent ev, HfEventCallback cb, void* user)
{
    (void)m;
    (void)user;
    if (ev == HF_EVENT_SESSION_END) g_on_session_end = cb;
    else if (ev == HF_EVENT_GAME_LOADED) g_on_game_loaded = cb;
    return 0;
}

static int MockSubscribe(HfMod* m, uint32_t kind, HfListener cb, void* user, int32_t prio)
{
    (void)m;
    (void)user;
    (void)prio;
    if (kind == HF_ON_STATE) g_sub_state = (HfStateListener)(void (*)(void))cb;
    else if (kind == HF_ON_MISSION_START) g_sub_mstart = (HfStateListener)(void (*)(void))cb;
    else if (kind == HF_ON_MISSION_END) g_sub_mend = (HfStateListener)(void (*)(void))cb;
    else if (kind == HF_ON_SPAWN) g_sub_spawn = (HfSpawnListener)(void (*)(void))cb;
    else if (kind == HF_ON_STAT) g_sub_stat = (HfStatListener)(void (*)(void))cb;
    return 1;
}

static MockUnit *g_viewport = &g_cam_unit;

static void MockOrigStep(void* app)
{
    (void)app;
    g_orig_step_calls++;
    g_seen_err_in_orig = GetLastError();
    g_seen_csr_in_orig = _mm_getcsr();
    /* Materialize the active camera graph and retain the rendered pose until next frame. */
    const float *lp = g_viewport->local_poses[0];
    float *wp = g_viewport->world_poses[0];
    for (int row = 0; row < 4; row++) {
        memcpy(wp + 4 * row, lp + 3 * row, 3 * sizeof(float));
        wp[4 * row + 3] = row == 3 ? 1.0f : 0.0f;
    }
    memcpy(g_mock_world + ECP_WORLD_RENDER_POSE, wp, 16 * sizeof(float));
}

static uintptr_t MockLookupUnit(uint32_t ref);

/* Six disjoint canary buffers cover every transform of the synthetic rig,
 * including dirty-bit writes which might otherwise leave the same bytes. */
static float g_leg_buffers[6][33][16];
static unsigned g_chassis_setter_hits;
static int g_guard_legs;

static void MockSetLocalPose(uint32_t ref, int32_t node, const float pose[16])
{
    MockUnit* unit = (MockUnit*)MockLookupUnit(ref);
    if (!unit || (uint32_t)node >= unit->graph.node_count || !unit->graph.dirty_words ||
        (unit->graph.dirty_num_bits >> 5) <= (((uint32_t)node + 1u) >> 5) || pose == NULL || !isfinite(pose[0]) ||
        (pose[0] == 0.0f && pose[1] == 0.0f && pose[2] == 0.0f)) {
        InterlockedIncrement(&g_invalid_pose_calls);
        return;
    }
    uint32_t* dirty = (uint32_t*)unit->graph.dirty_words;
    uint32_t bit = (uint32_t)node + 1u;
    float* dest = (float*)(unit->graph.local_poses + (uintptr_t)node * 64u);
    if (g_guard_legs) {
        uintptr_t ptrs[3] = {(uintptr_t)dest, (uintptr_t)dirty, (uintptr_t)&dirty[bit / 32u]};
        for (unsigned i = 0; i < 7; ++i) {
            uintptr_t start = i < 6 ? (uintptr_t)g_leg_buffers[i] : (uintptr_t)g_walker_unit.graph.dirty_storage;
            uintptr_t end = start + (i < 6 ? sizeof(g_leg_buffers[i]) : sizeof(g_walker_unit.graph.dirty_storage));
            for (unsigned j = 0; j < 3; ++j) {
                if (ptrs[j] < end && start < ptrs[j] + (j ? 4u : 64u)) ++g_chassis_setter_hits;
            }
        }
    }
    dirty[bit / 32u] |= 1u << (bit % 32u);
    dirty[0] |= 1u;
    if (ref == g_shuttle_unit.ref && (node == 137 || node == 138)) {
        ++g_wing_calls;
        memcpy(dest, pose, 16 * sizeof(float));
    } else if (node == 0 && ref == g_shuttle_unit.ref) {
        ++g_crash_root_calls;
        memcpy(dest, pose, 16 * sizeof(float));
        return;
    } else if (node == 0 && ref - MOCK_WEAPON_REF < 17u) {
        ++g_weapon_calls;
        memcpy(dest, pose, 16 * sizeof(float));
        return;
    } else if (node != 0) {
        InterlockedIncrement(&g_invalid_pose_calls);
    }
    if (node == 0) {
        g_set_pose_calls++;
        memcpy(g_last_set_pose, pose, sizeof(g_last_set_pose));
        if (g_mutate_cam_pose_in_place && ref == g_cam_unit.ref) {
            memcpy(dest, pose, 16u * sizeof(float));
        }
    }
}

static void MockUpdateUnit(uintptr_t world, uintptr_t unit)
{
    if (unit >= (uintptr_t)g_weapons && unit < (uintptr_t)(g_weapons + 17)) {
        if (world != (uintptr_t)g_mock_world) InterlockedIncrement(&g_invalid_pose_calls);
        ++g_weapon_updates;
    }
    g_update_unit_calls++;
}

static uintptr_t MockLookupUnit(uint32_t ref)
{
    if (ref == 0u) return 0;
    if (ref - MOCK_WEAPON_REF < 17u) {
        MockUnit* weapon = &g_weapons[ref - MOCK_WEAPON_REF];
        return weapon->ref == ref ? (uintptr_t)weapon : 0;
    }
    if (ref == g_shuttle_unit.ref) return (uintptr_t)&g_shuttle_unit;
    if (ref == g_cam_unit.ref) return (uintptr_t)&g_cam_unit;
    if (g_drop_cam_unit.ref != 0u && ref == g_drop_cam_unit.ref) return (uintptr_t)&g_drop_cam_unit;
    if (ref == g_diver_unit.ref) return (uintptr_t)&g_diver_unit;
    if (ref == g_walker_unit.ref) return (uintptr_t)&g_walker_unit;
    if (ref == g_walker_unit_b.ref) return (uintptr_t)&g_walker_unit_b;
    if (ref == g_teammate_unit.ref) return (uintptr_t)&g_teammate_unit;
    return 0;
}

static int g_world_gone;
static uintptr_t MockMainWorld(void)
{
    return g_world_gone ? 0 : (uintptr_t)g_mock_world;
}

static int g_ray_self_hit_enabled = 0;
static float g_ray_self_hit_dist = 0.15f;
static float g_ray_self_min_y = -0.40f;
static float g_ray_self_max_z = 8.64f;
static int g_ray_ext_hit_enabled = 0;
static EcpVec3 g_ray_ext_hit_point = {0.0f, 0.0f, 0.0f};

static unsigned g_ray_count;
static float g_test_target_range;
static EcpVec3 g_atte_ray_start, g_atte_ray_forward;
static int g_dismount_during_ray;
static int g_retire_during_ray;
static void (*g_fault_during_ray)(void);
static int g_fault_on_clamp;
static int MockRaycast(
    uint32_t query,
    const float from[3],
    const float dir[3],
    float length,
    int zero,
    float result[16],
    int closest)
{
    (void)length;
    (void)zero;
    (void)closest;
    if (g_corrupt_csr_inside_raycast) {
        SetLastError(0xCAFEBABEu);
        _mm_setcsr(_mm_getcsr() ^ 0x8000u); /* Flip flush-to-zero bit inside detour */
    }
    if (query != ECP_RAYCAST_QUERY_ID) return 0;
    g_ray_count++;
    if (g_fault_during_ray && (g_fault_on_clamp || length == 114.0f || length == 115.0f)) {
        g_fault_during_ray();
        g_fault_during_ray = NULL;
    }
    switch (g_retire_during_ray) {
        case 1: InterlockedExchange(&g_disarmed, 1); break;
        case 2: InterlockedExchange(&g_sessionEnded, 1); break;
        case 3: InterlockedIncrement(&g_cacheEpoch); break;
        case 4: g_cam_unit.ref = 0; break;
        case 5: g_world_gone = 1; break;
    }
    if (length == 114.0f) {
        if (g_dismount_during_ray) g_diver_unit.graph.link_parent = 0;
        if (g_retire_during_ray == 6) g_walker_unit.ref = 0;
        if (g_retire_during_ray == 7) g_walker_unit.graph.world_poses = 0;
        g_atte_ray_start = ecp_load3(from);
        g_atte_ray_forward = ecp_load3(dir);
        if (!g_test_target_range) return 0;
        for (int i = 0; i < 3; ++i) result[i] = from[i] + dir[i] * (g_test_target_range - 6.0f);
        return 1;
    }
    if (length == 115.0f && g_test_target_range != 0) {
        for (int i = 0; i < 3; ++i) result[i] = from[i]+dir[i]*(g_test_target_range - 5.0f);
        return 1;
    }
    if (g_ray_self_hit_enabled && from && dir && from[1] >= g_ray_self_min_y && from[2] < g_ray_self_max_z) {
        result[0] = from[0] + dir[0] * g_ray_self_hit_dist;
        result[1] = from[1] + dir[1] * g_ray_self_hit_dist;
        result[2] = from[2] + dir[2] * g_ray_self_hit_dist;
        return 1;
    }
    if (g_ray_ext_hit_enabled) {
        result[0] = g_ray_ext_hit_point.x;
        result[1] = g_ray_ext_hit_point.y;
        result[2] = g_ray_ext_hit_point.z;
        return 1;
    }
    if (!g_ray_should_hit) return 0;
    result[0] = g_ray_hit_point.x;
    result[1] = g_ray_hit_point.y;
    result[2] = g_ray_hit_point.z;
    return 1;
}

static void InitIdentityWorldMatrix(float m[16], float x, float y, float z)
{
    memset(m, 0, 16u * sizeof(float));
    m[0] = 1.0f;
    m[5] = 1.0f;
    m[10] = 1.0f;
    m[12] = x;
    m[13] = y;
    m[14] = z;
    m[15] = 1.0f;
}

static void InitRenderPose(float x, float y, float z)
{
    float pose[16];
    InitIdentityWorldMatrix(pose, x, y, z);
    memcpy(g_mock_world + ECP_WORLD_RENDER_POSE, pose, sizeof pose);
}

static void InitLocalPoseLookingPlusY(float p[16], float x, float y, float z)
{
    memset(p, 0, 16u * sizeof(float));
    p[0] = 1.0f;
    p[4] = 1.0f;
    p[8] = 1.0f;
    p[9] = x;
    p[10] = y;
    p[11] = z;
    p[12] = 1.0f;
    p[13] = 1.0f;
    p[14] = 1.0f;
}

static void InitMockUnit(MockUnit* u, uint32_t ref, uint64_t res, uint32_t nodes, int cameras)
{
    memset(u, 0, sizeof(*u));
    u->vtable = (uintptr_t)(g_mock_exe_module + ECP_EXE_UNIT_VTABLE);
    u->ref = ref;
    u->resource_storage = res;
    u->res_ptr = (uintptr_t)&u->resource_storage;
    u->cam_count = cameras;
    u->cam.vertical_fov = 0.9599f;
    InitMockGraph(&u->graph, nodes);
    u->graph.local_poses = (uintptr_t)u->local_poses;
    u->graph.world_poses = (uintptr_t)u->world_poses;
    u->graph.node_names = (uintptr_t)u->node_names;
    for (uint32_t i = 0; i < nodes && i < 200u; i++) {
        InitIdentityWorldMatrix(u->world_poses[i], 0.0f, 0.0f, 0.0f);
    }
    InitLocalPoseLookingPlusY(u->local_poses[0], 0.0f, 0.0f, 0.0f);
}

static void RegisterMockEntityDescriptor(
    uint32_t slot_idx,
    uint64_t resource,
    uint32_t entity_id,
    uint32_t unit_ref,
    uint32_t net_id,
    uint32_t flags)
{
    const uint32_t cap = 32u;
    const uint32_t mult = 2654435761u;

    EcpEntityDescriptor d;
    d.resource = resource;
    d.entity = entity_id;
    d.reference = unit_ref;
    d.network = net_id;
    d.flags = flags;
    memcpy(g_mock_entity_mgr + ECP_EM_DESCRIPTORS + (uintptr_t)slot_idx * ECP_EM_DESC_STRIDE, &d, sizeof(d));

    if (net_id < ECP_NET_ID_NONE) {
        for (uint32_t p = 0; p < cap; p++) {
            uint32_t b = ((net_id * mult) + p) & (cap - 1u);
            uint32_t cur_k = 0;
            memcpy(&cur_k, g_mock_em_net_buckets + b * 8u, 4);
            if (cur_k == ECP_NET_ID_NONE || cur_k == net_id) {
                memcpy(g_mock_em_net_buckets + b * 8u + 0u, &net_id, 4);
                memcpy(g_mock_em_net_buckets + b * 8u + 4u, &slot_idx, 4);
                break;
            }
        }
    }

    if (entity_id != 0u && entity_id != 0xFFFFFFFFu) {
        for (uint32_t p = 0; p < cap; p++) {
            uint32_t b = ((entity_id * mult) + p) & (cap - 1u);
            uint32_t cur_k = 0;
            memcpy(&cur_k, g_mock_em_ent_buckets + b * 8u, 4);
            if (cur_k == 0xFFFFFFFFu || cur_k == entity_id) {
                memcpy(g_mock_em_ent_buckets + b * 8u + 0u, &entity_id, 4);
                memcpy(g_mock_em_ent_buckets + b * 8u + 4u, &slot_idx, 4);
                break;
            }
        }
    }
}

static void InitMockEntityManager(void)
{
    memset(g_mock_entity_mgr, 0, sizeof(g_mock_entity_mgr));
    memset(g_mock_em_ent_buckets, 0xFF, sizeof(g_mock_em_ent_buckets));
    for (uint32_t i = 0; i < 64u; i++) {
        uint32_t empty_net = ECP_NET_ID_NONE;
        uint32_t empty_val = 0xFFFFFFFFu;
        memcpy(g_mock_em_net_buckets + i * 8u + 0u, &empty_net, 4);
        memcpy(g_mock_em_net_buckets + i * 8u + 4u, &empty_val, 4);
    }

    uintptr_t em_ptr = (uintptr_t)g_mock_entity_mgr;
    memcpy(g_mock_game_module + ECP_GAME_ENTITIES_GLOBAL, &em_ptr, sizeof(em_ptr));

    uint64_t net_buckets_ptr = (uint64_t)(uintptr_t)g_mock_em_net_buckets;
    uint64_t ent_buckets_ptr = (uint64_t)(uintptr_t)g_mock_em_ent_buckets;
    uint32_t cap = 32u, empty_net = ECP_NET_ID_NONE, empty_ent = 0xFFFFFFFFu, mult = 2654435761u;

    memcpy(g_mock_entity_mgr + ECP_EM_NETWORK_MAP + 0, &net_buckets_ptr, 8);
    memcpy(g_mock_entity_mgr + ECP_EM_NETWORK_MAP + 8, &cap, 4);
    memcpy(g_mock_entity_mgr + ECP_EM_NETWORK_MAP + 12, &empty_net, 4);
    memcpy(g_mock_entity_mgr + ECP_EM_NETWORK_MAP + 16, &mult, 4);

    memcpy(g_mock_entity_mgr + ECP_EM_ENTITY_MAP + 0, &ent_buckets_ptr, 8);
    memcpy(g_mock_entity_mgr + ECP_EM_ENTITY_MAP + 8, &cap, 4);
    memcpy(g_mock_entity_mgr + ECP_EM_ENTITY_MAP + 12, &empty_ent, 4);
    memcpy(g_mock_entity_mgr + ECP_EM_ENTITY_MAP + 16, &mult, 4);
}

static void ConfigureCoopPlayers(
    uint32_t total_players,
    uint32_t local_slot,
    uint32_t local_lifecycle,
    int32_t health,
    uint32_t hm_life)
{
    memset(g_mock_local_user, 0, sizeof(g_mock_local_user));
    memset(g_mock_player_mgr, 0, sizeof(g_mock_player_mgr));
    memset(g_mock_player_descs, 0, sizeof(g_mock_player_descs));
    memset(g_mock_health_mgr, 0, sizeof(g_mock_health_mgr));
    memset(g_mock_hm_buckets, 0xFF, sizeof(g_mock_hm_buckets));
    memset(g_mock_hm_records, 0, sizeof(g_mock_hm_records));
    InitMockEntityManager();

    uintptr_t lu_ptr = (uintptr_t)g_mock_local_user;
    uintptr_t pm_ptr = (uintptr_t)g_mock_player_mgr;
    uintptr_t hm_ptr = (uintptr_t)g_mock_health_mgr;
    memcpy(g_mock_game_module + ECP_GAME_LOCALUSER_GLOBAL, &lu_ptr, sizeof(lu_ptr));
    memcpy(g_mock_game_module + ECP_GAME_PLAYERS_GLOBAL, &pm_ptr, sizeof(pm_ptr));
    memcpy(g_mock_game_module + ECP_GAME_HEALTH_GLOBAL, &hm_ptr, sizeof(hm_ptr));

    uint64_t local_peer = 0x1122334455667788ULL;
    memcpy(g_mock_local_user + ECP_LOCALUSER_PEER_OFFSET, &local_peer, sizeof(local_peer));
    memcpy(g_mock_player_mgr + ECP_PLAYERS_COUNT_OFFSET, &total_players, sizeof(total_players));

    for (uint32_t i = 0; i < total_players; i++) {
        uint64_t peer = (i == local_slot) ? local_peer : (0x9900000000000000ULL + i);
        uint32_t life = (i == local_slot) ? local_lifecycle : ECP_PLAYER_LIFE_SPAWNED;
        uint32_t net = (i == local_slot) ? g_mock_net_to_entity_key : (0x10u + i);
        uintptr_t pdesc = (uintptr_t)g_mock_player_descs[i];
        g_mock_player_descs[i][ECP_PLAYERS_LOCAL_FLAG] = (i == local_slot) ? 1u : 0u;
        memcpy(g_mock_player_mgr + ECP_PLAYERS_DESC_OFFSET + i * sizeof(uintptr_t), &pdesc, sizeof(pdesc));
        memcpy(g_mock_player_mgr + ECP_PLAYERS_PEER_OFFSET + i * ECP_PLAYERS_SLOT_STRIDE, &peer, 8);
        memcpy(g_mock_player_mgr + ECP_PLAYERS_LIFE_OFFSET + i * ECP_PLAYERS_SLOT_STRIDE, &life, 4);
        memcpy(g_mock_player_mgr + ECP_PLAYERS_NET_OFFSET + i * ECP_PLAYERS_NET_STRIDE, &net, 4);
    }

    /* Register local player's Helldiver descriptor in EntityManager (slot 5) */
    RegisterMockEntityDescriptor(
        5u,
        ECP_RES_HELLDIVER_AVATAR,
        g_mock_net_to_entity_id,
        g_diver_unit.ref,
        g_mock_net_to_entity_key,
        1u);

    /* Populate HealthManager hash map at +0x1030 for g_mock_net_to_entity_id -> index 2 */
    uint32_t hm_count = 4u;
    uint64_t buckets_ptr = (uint64_t)(uintptr_t)g_mock_hm_buckets;
    uint32_t cap = 32u, empty = 0xFFFFFFFFu, mult = 2654435761u;
    uintptr_t recs_ptr = (uintptr_t)g_mock_hm_records;
    memcpy(g_mock_health_mgr + ECP_HM_COUNT_OFFSET, &hm_count, 4);
    memcpy(g_mock_health_mgr + ECP_HM_ENTITY_MAP + 0, &buckets_ptr, 8);
    memcpy(g_mock_health_mgr + ECP_HM_ENTITY_MAP + 8, &cap, 4);
    memcpy(g_mock_health_mgr + ECP_HM_ENTITY_MAP + 12, &empty, 4);
    memcpy(g_mock_health_mgr + ECP_HM_ENTITY_MAP + 16, &mult, 4);
    memcpy(g_mock_health_mgr + ECP_HM_RECORDS_PTR, &recs_ptr, sizeof(recs_ptr));

    uint32_t bucket = (g_mock_net_to_entity_id * mult) & (cap - 1u);
    uint32_t rec_idx = 2u;
    memcpy(g_mock_hm_buckets + bucket * 8u + 0u, &g_mock_net_to_entity_id, 4);
    memcpy(g_mock_hm_buckets + bucket * 8u + 4u, &rec_idx, 4);

    uintptr_t rec_off = (uintptr_t)rec_idx * ECP_HM_RECORD_STRIDE;
    memcpy(g_mock_hm_records + rec_off + ECP_HM_HEALTH_OFFSET, &health, 4);
    memcpy(g_mock_hm_records + rec_off + ECP_HM_LIFE_OFFSET, &hm_life, 4);
}

static HfApi g_mock_api;
static struct { const HfApi* api; } g_mock_mod_obj;

static uintptr_t RogueVtableTrap(uintptr_t u)
{
    (void)u;
    InterlockedIncrement(&g_rogue_vtable_calls);
    return 0;
}

static void ResetHarnessScene(void)
{
    g_viewport = &g_cam_unit;
    g_guard_legs = g_fault_on_clamp = 0;
    g_replaced_graph_unit = g_replaced_graph = 0;
    g_chassis_setter_hits = 0;
    g_fail_hf_read_addr_a = g_fail_hf_read_addr_b = 0;
    g_fault_during_ray = NULL;
    g_writer_loaded = 1;
    memset(&g_loader, 0, sizeof(g_loader));
    uint8_t* unit_vtbl = g_mock_exe_module + ECP_EXE_UNIT_VTABLE;
    memset(unit_vtbl, 0, 0x200);
    memset(g_mock_rogue_vtable, 0, sizeof(g_mock_rogue_vtable));
    uintptr_t fn_g = (uintptr_t)MockVtableGraph;
    uintptr_t fn_cc = (uintptr_t)MockVtableCamCount;
    uintptr_t fn_c = (uintptr_t)MockVtableCamera;
    uintptr_t fn_rogue = (uintptr_t)RogueVtableTrap;
    memcpy(unit_vtbl + ECP_UNIT_VTABLE_GRAPH, &fn_g, sizeof(fn_g));
    memcpy(unit_vtbl + ECP_UNIT_VTABLE_CAM_COUNT, &fn_cc, sizeof(fn_cc));
    memcpy(unit_vtbl + ECP_UNIT_VTABLE_CAMERA, &fn_c, sizeof(fn_c));
    memcpy(g_mock_rogue_vtable + ECP_UNIT_VTABLE_GRAPH, &fn_rogue, sizeof(fn_rogue));
    memcpy(g_mock_rogue_vtable + ECP_UNIT_VTABLE_CAM_COUNT, &fn_rogue, sizeof(fn_rogue));
    memcpy(g_mock_rogue_vtable + ECP_UNIT_VTABLE_CAMERA, &fn_rogue, sizeof(fn_rogue));

    memset(&g_mock_api, 0, sizeof(g_mock_api));
    g_mock_api.version = 20;
    g_mock_api.size = sizeof(HfApi);
    g_mock_api.log = MockLog;
    g_mock_api.set_status = MockSetStatus;
    g_mock_api.build_id = MockBuildId;
    g_mock_api.read = MockHfRead;
    g_mock_api.on = MockOn;
    g_mock_api.subscribe = MockSubscribe;
    g_mock_api.game_state = MockGameState;
    g_mock_api.browse_state = MockBrowseState;
    g_mock_api.global = MockGlobal;
    g_mock_api.entity_of_network = MockEntityOfNetwork;

    g_mock_mod_obj.api = &g_mock_api;
    g_mock_game_state = HF_STATE_MISSION;
    g_mock_browse_cam = HF_BROWSE_CAMERA_IDLE;
    g_testPeerIsFpOverride = NULL;
    g_testPeerQueryCrashingShuttleOverride = NULL;
    g_dismount_during_ray = 0;
    g_retire_during_ray = 0;
    g_world_gone = 0;
    g_ray_count = 0;
    g_ray_should_hit = 0;
    g_test_target_range = 0;
    g_ray_self_hit_enabled = 0;
    g_ray_ext_hit_enabled = 0;
    g_corrupt_csr_inside_raycast = 0;
    g_mutate_cam_pose_in_place = 0;
    g_testSyntheticUs = 0ULL;
    g_testTickMsOverride = 0ULL;
    g_hf_read_calls = 0;
    g_orig_step_calls = 0;
    g_set_pose_calls = 0;
    InterlockedExchange(&g_invalid_pose_calls, 0);
    InterlockedExchange(&g_rogue_vtable_calls, 0);
    g_update_unit_calls = 0;
    memset(&g_drop_cam_unit, 0, sizeof(g_drop_cam_unit));
    memset(&g_walker_unit_b, 0, sizeof(g_walker_unit_b));
    g_wing_calls = g_crash_root_calls = 0;
    g_weapon_calls = g_weapon_updates = 0;
    memset(g_weapons, 0, sizeof(g_weapons));
    memset(g_mock_game_module + 0x3326658, 0, 8);
    memset(&g_shuttle_unit, 0, sizeof(g_shuttle_unit));
    g_log_count = 0;
    memset(g_log_history, 0, sizeof(g_log_history));
    g_last_status[0] = '\0';
    memset(g_last_set_pose, 0, sizeof(g_last_set_pose));

    /* Camera at (0, -2.0, 1.7) looking +Y; world render pose matches camera. */
    InitMockUnit(&g_cam_unit, 0x400001u, 0x1111ULL, 1u, 1);
    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, -2.0f, 1.7f);
    InitRenderPose(0.0f, -2.0f, 1.7f);

    /* Helldiver at (0, 0, 0) with head node 90 at (0, 0, 1.58). */
    InitMockUnit(&g_diver_unit, 0x400002u, ECP_RES_HELLDIVER_AVATAR, 107u, 0);
    g_diver_unit.node_names[90] = ECP_NODE_HASH_HEAD;
    InitIdentityWorldMatrix(g_diver_unit.world_poses[0], 0.0f, 0.0f, 0.0f);
    InitIdentityWorldMatrix(g_diver_unit.world_poses[90], 0.0f, 0.0f, 1.58f);

    /* Compact LEGO torso attached to Helldiver (Captain Rex, body 0). */
    InitMockUnit(&g_garment_unit, 0x400003u, 0xDDCAF179A5CF81B4ULL, 29u, 0);
    g_diver_unit.first_child = (uintptr_t)&g_garment_unit;

    g_mock_unit_list[0] = (uintptr_t)&g_cam_unit;
    g_mock_unit_list[1] = (uintptr_t)&g_diver_unit;
    g_mock_unit_count = 2u;
    uintptr_t list_ptr = (uintptr_t)g_mock_unit_list;
    memcpy(g_mock_world + ECP_WORLD_UNITS_COUNT, &g_mock_unit_count, 4);
    memcpy(g_mock_world + ECP_WORLD_UNITS_ARRAY, &list_ptr, sizeof(list_ptr));

    ConfigureCoopPlayers(4u, 2u, ECP_PLAYER_LIFE_SPAWNED, 125, ECP_HM_LIFE_ALIVE);

    int rc = hellforge_mod_init(&g_mock_api, (HfMod*)&g_mock_mod_obj);
    if (rc != 0) abort();
    g_opts.blend_in_seconds = 0.0f; /* Instant 1.0 blend in deterministic tests unless testing ramp. */
    g_opts.toggle_vk = 0u; /* The fixture has no foreground or keyboard. */
    g_hookInstalled = 1;
    ecp_test_bind_engine_fns(
        (uintptr_t)g_mock_exe_module,
        (uintptr_t)g_mock_game_module,
        MockOrigStep,
        MockSetLocalPose,
        MockUpdateUnit,
        MockLookupUnit,
        MockMainWorld,
        MockRaycast,
        1);
    EcpUpdateArmForState(HF_STATE_MISSION);
}

/* ---- Individual Test Cases -------------------------------------------------------------------------------------- */

static void test_options_parser_and_bounds(const char* temp_dir)
{
    EcpOptions opts;
    ecp_options_defaults(&opts);
    TEST_CHECK(opts.enabled == 1, "default enabled");
    TEST_CHECK(opts.ship_walk_enabled == 0, "default ship_walk_enabled == false");
    TEST_CHECK(opts.allow_experimental_spring_arm == 0, "default allow_experimental_spring_arm == false");
    TEST_NEAR(opts.walker_pullback_distance, 4.80f, 1e-4f, "default walker pullback clears enlarged hull");
    TEST_NEAR(opts.walker_lift_z, 2.40f, 1e-4f, "default walker lift clears enlarged hull");
    TEST_NEAR(opts.atst_scaled_pullback_distance, 12.50f, 1e-4f, "default film-scale AT-ST pullback 12.50m");
    TEST_NEAR(opts.atst_scaled_lift_z, 6.80f, 1e-4f, "default film-scale AT-ST lift 6.80m");
    TEST_NEAR(opts.atst_scaled_shoulder_x, 1.15f, 1e-4f, "default film-scale AT-ST shoulder +1.15m");
    TEST_NEAR(opts.atst_scaled_pitch_deg, -5.50f, 1e-4f, "default film-scale AT-ST pitch -5.50 deg");

    const char* raw_ini =
        "\xEF\xBB\xBF; UTF-8 BOM + comment\r\n"
        "[general]\r\n"
        "ship_walk_enabled = true # inline comment\n"
        "wall_safety_margin = 0.01 ; clamped to 0.05\n"
        "fov_min = 0.88\n"
        "walker_fov_min = 0.35\n"
        "toggle_vk = 0x78\n"
        "allow_experimental_spring_arm = true\n"
        "[walker]\n"
        "walker_pullback_distance = 3.10\n"
        "walker_lift_z = 1.90\n"
        "[lego]\n"
        "lego_pullback_distance = 0.35\n"
        "lego_lift_z = -0.10\n";
    ecp_options_parse_text(&opts, raw_ini);
    TEST_CHECK(opts.ship_walk_enabled == 1, "parsed ship_walk_enabled");
    TEST_CHECK(opts.allow_experimental_spring_arm == 1, "parsed experimental flag");
    TEST_CHECK(opts.toggle_vk == 0x78u, "parsed hex toggle_vk");
    TEST_NEAR(opts.wall_safety_margin, 0.05f, 1e-5f, "clamped min safety margin");
    TEST_NEAR(opts.fov_min, 0.88f, 1e-5f, "parsed fov_min");
    TEST_CHECK(opts.walker_fov_min == 0.45f, "configured 0.35 cannot lower mounted optics floor");
    TEST_NEAR(opts.walker_pullback_distance, 3.10f, 1e-5f, "parsed walker pullback");
    TEST_NEAR(opts.lego_pullback_distance, 0.35f, 1e-5f, "parsed lego pullback");

    if (temp_dir && *temp_dir) {
        char path[1024];
        snprintf(path, sizeof(path), "%s\\test_options.ini", temp_dir);
        FILE* f = fopen(path, "wb");
        if (f) {
            fwrite(raw_ini, 1, strlen(raw_ini), f);
            fclose(f);
            EcpOptions loaded;
            TEST_CHECK(ecp_options_load_file(&loaded, path) == 1, "load options file");
            TEST_CHECK(loaded.walker_fov_min == 0.45f, "options.ini enforces mounted optics floor");
            TEST_NEAR(loaded.walker_lift_z, 1.90f, 1e-5f, "file walker_lift_z");
        }
    }
}

static void test_all_79_lego_garments_and_vanilla_rejection(void)
{
    TEST_CHECK(ECP_LEGO_GARMENT_COUNT == 79u, "exact 79 garments");
    for (size_t i = 0; i < ECP_LEGO_GARMENT_COUNT; i++) {
        if (i > 0) {
            TEST_CHECK(kEcpLegoGarments[i - 1].resource < kEcpLegoGarments[i].resource, "garment table strictly sorted");
        }
        uint64_t res = kEcpLegoGarments[i].resource;
        uint32_t nodes = kEcpLegoGarments[i].expected_nodes;
        TEST_CHECK(ecp_match_lego_garment(res, nodes) == 1, "exact LEGO garment match");
        TEST_CHECK(ecp_match_lego_garment(res, nodes + 15u) == 0, "reject vanilla higher node count");
        TEST_CHECK(ecp_match_lego_garment(res, nodes - 1u) == 0, "reject mismatched node count");
    }
    TEST_CHECK(ecp_match_lego_garment(0ULL, 21u) == 0, "reject zero resource");
    TEST_CHECK(ecp_match_lego_garment(0xBC20D0B4EFFF128CULL, 18u) == 0, "reject vanilla B-01 helmet");
}

static int MatchPatternBytes(const uint8_t* data, const char* pat)
{
    size_t idx = 0;
    const char* p = pat;
    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;
        if (p[0] == '?' && p[1] == '?') {
            p += 2;
            idx++;
            continue;
        }
        unsigned int byte_val = 0;
        if (sscanf(p, "%2x", &byte_val) != 1) return 0;
        if (data[idx] != (uint8_t)byte_val) return 0;
        p += 2;
        idx++;
    }
    return 1;
}

static void test_offline_capture_pins_if_present(void)
{
    const char* exe_text_path =
        "D:\\ClaudeWork\\clonedivers-lab\\camera-evidence-astra\\camera-capture-mission\\capture-helldivers2.exe-00001000.bin";

    FILE* f = fopen(exe_text_path, "rb");
    if (!f) return; /* Skip gracefully if lab capture folder is not mounted on another machine. */

    struct { uint32_t rva; const char* pin; const char* name; } checks[] = {
        {ECP_EXE_CAMERA_STEP, kEcpPinCameraStep, "CAMERA_STEP"},
        {ECP_EXE_CAMERA_SUB_STEP, kEcpPinCameraSubStep, "CAMERA_SUB_STEP_PROTON_FALLBACK"},
        {ECP_EXE_SET_LOCAL_POSE, kEcpPinSetLocalPose, "SET_LOCAL_POSE"},
        {ECP_EXE_UPDATE_UNIT, kEcpPinUpdateUnit, "UPDATE_UNIT"},
        {ECP_EXE_LOOKUP_UNIT, kEcpPinLookupUnit, "LOOKUP_UNIT"},
        {ECP_EXE_MAIN_WORLD, kEcpPinMainWorld, "MAIN_WORLD"},
        {ECP_EXE_PHYSICS_RAYCAST, kEcpPinRaycast, "PHYSICS_RAYCAST"},
    };
    for (size_t i = 0; i < sizeof(checks) / sizeof(checks[0]); i++) {
        uint8_t buf[40];
        long file_off = (long)(checks[i].rva - 0x1000u);
        TEST_CHECK(fseek(f, file_off, SEEK_SET) == 0, checks[i].name);
        TEST_CHECK(fread(buf, 1, sizeof(buf), f) == sizeof(buf), checks[i].name);
        TEST_CHECK(MatchPatternBytes(buf, checks[i].pin) == 1, checks[i].name);
    }
    /* Verify the callsite at exe+0x689BFB inside CAMERA_STEP is `E8 00 CD B3 FF` (call 0x1C6900, ret 0x689C00). */
    {
        uint8_t call_bytes[5] = {0};
        TEST_CHECK(fseek(f, (long)(0x689BFBu - 0x1000u), SEEK_SET) == 0, "CAMERA_STEP_SUB_CALL_SEEK");
        TEST_CHECK(fread(call_bytes, 1, sizeof(call_bytes), f) == sizeof(call_bytes), "CAMERA_STEP_SUB_CALL_READ");
        TEST_CHECK(MatchPatternBytes(call_bytes, "E8 00 CD B3 FF") == 1, "CAMERA_STEP_CALLS_1C6900_RET_689C00");
    }
    fclose(f);
}

static void test_lego_torso_activation(void)
{
    /* Selected Empire r60 shares these IDs and node counts with compact Clone
     * hip variants of KDM-73, O-2, and TG-122, including both body types. */
    const EcpLegoGarmentPin excluded[] = {
        {0x4185F04A2DD2FA90ULL, 18u}, {0x0ED7F5717E4DF15DULL, 18u},
        {0x33F67BDEDFF4B04EULL, 17u}, {0x24105347EBD202F4ULL, 17u},
        {0x4AF7E6656DA96318ULL, 17u}, {0x29A22CECE5427D2DULL, 17u},
        {0x0208D1FFFB6C1675ULL, 21u}, /* Captain Rex helmet */
        {0x48E63F84996BE394ULL, 21u}  /* DP-11 helmet */
    };
    unsigned torsos = 0;
    for (size_t i = 0; i < ECP_LEGO_GARMENT_COUNT; i++) {
        const EcpLegoGarmentPin* pin = &kEcpLegoGarments[i];
        if (!ecp_match_lego_torso(pin->resource, pin->expected_nodes)) continue;
        ++torsos;
        TEST_CHECK(!ecp_match_lego_torso(pin->resource, pin->expected_nodes + 1u), "torso needs exact graph");
        ResetHarnessScene();
        InitMockUnit(&g_garment_unit, 0x400003u, pin->resource, pin->expected_nodes, 0);
        EcpStepDetour(NULL);
        TEST_CHECK(g_set_pose_calls == 1, "compact torso alone qualifies");
    }
    TEST_CHECK(torsos == 20u, "all twenty unique torso variants");
    for (size_t i = 0; i < sizeof(excluded) / sizeof(excluded[0]); ++i) {
        ResetHarnessScene();
        TEST_CHECK(ecp_match_lego_garment(excluded[i].resource, excluded[i].expected_nodes),
                   "regression fixture reproduces earlier broad match");
        InitMockUnit(&g_garment_unit, 0x400003u, excluded[i].resource, excluded[i].expected_nodes, 0);
        EcpStepDetour(NULL);
        TEST_CHECK(g_set_pose_calls == 0, "isolated helmet or matching hip leaves framing unchanged");
    }
    ResetHarnessScene();
    InitMockUnit(&g_garment_unit, 0x400003u, 0x3B695637FA81E193ULL, 18u, 0);
    InitMockUnit(&g_teammate_garment, 0x400089u, 0xA4443F91278A5C5FULL, 27u, 0);
    g_garment_unit.next_sibling = (uintptr_t)&g_teammate_garment;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1, "mixed BFM helmet does not hide DP-11 torso later in the child list");
}

static void test_lego_on_foot_and_coop_slots_0_to_3(void)
{
    for (uint32_t slot = 0; slot < 4u; slot++) {
        ResetHarnessScene();
        ConfigureCoopPlayers(4u, slot, ECP_PLAYER_LIFE_SPAWNED, 100, ECP_HM_LIFE_ALIVE);
        g_set_pose_calls = 0;
        EcpStepDetour(NULL);
        TEST_CHECK(g_set_pose_calls == 1, "LEGO pullback applied across all co-op slots 0..3");
        TEST_NEAR(g_last_set_pose[10], -2.0f - g_opts.lego_pullback_distance, 1e-4f, "LEGO Y pullback");
        TEST_NEAR(g_last_set_pose[11], 1.7f + g_opts.lego_lift_z, 1e-4f, "LEGO Z lift");
    }

    /* Offline / solo fallback when LocalUser.peer == 0 (resolved via playerDescriptor + 20 localFlag & 1). */
    ResetHarnessScene();
    ConfigureCoopPlayers(4u, 3u, ECP_PLAYER_LIFE_SPAWNED, 100, ECP_HM_LIFE_ALIVE);
    uint64_t zero_peer = 0ULL;
    memcpy(g_mock_local_user + ECP_LOCALUSER_PEER_OFFSET, &zero_peer, sizeof(zero_peer));
    g_set_pose_calls = 0;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1, "localFlag fallback resolves local player when LocalUser.peer == 0");

    /* Vanilla armor sharing a resource ID but with vanilla node count (50 != 21) MUST NOT trigger. */
    ResetHarnessScene();
    g_garment_unit.graph.node_count = 50u;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 0, "vanilla garment node count rejected");
}

static void test_player_downed_dead_and_terminal_camera_guards(void)
{
    ResetHarnessScene();
    ConfigureCoopPlayers(4u, 3u, ECP_PLAYER_LIFE_SPAWNED, 25, 1u);
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 0, "downed Helldiver rejected");

    ResetHarnessScene();
    ConfigureCoopPlayers(4u, 1u, ECP_PLAYER_LIFE_SPAWNED, 0, 2u);
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 0, "dead Helldiver rejected");

    ResetHarnessScene();
    ConfigureCoopPlayers(4u, 0u, 2u, 100, 0u);
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 0, "waiting-to-reinforce lifecycle==2 rejected");

    ResetHarnessScene();
    g_mock_browse_cam = HF_BROWSE_CAMERA_NONE;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1, "terminal camera NONE allowed");

    for (uint32_t cam_state = HF_BROWSE_CAMERA_MOVING; cam_state <= HF_BROWSE_CAMERA_RETURNING; cam_state++) {
        g_set_pose_calls = 0;
        g_mock_browse_cam = cam_state;
        EcpStepDetour(NULL);
        TEST_CHECK(g_set_pose_calls == 0, "terminal camera glide/hold blocked");
    }
}

static void test_instant_bypass_ads_fpv_hellpod_ship_armory(void)
{
    ResetHarnessScene();
    g_opts.blend_in_seconds = 0.25f;
    g_rt.last_tick_ms = GetTickCount64() - 100ULL;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1 && g_rt.blend > 0.0f, "blend ramped up on foot");

    g_set_pose_calls = 0;
    g_cam_unit.cam.vertical_fov = 0.72f;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 0 && g_rt.blend == 0.0f, "instant 0.0f bypass on ADS FOV zoom");

    g_opts.blend_in_seconds = 0.0f;
    g_cam_unit.cam.vertical_fov = 0.96f;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1, "restored after ADS");

    g_set_pose_calls = 0;
    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, -0.16f, 1.58f);
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 0 && g_rt.blend == 0.0f, "instant 0.0f bypass on FPV/iron sights");

    ResetHarnessScene();
    g_diver_unit.graph.link_parent = 0x77770000ULL;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 0, "Hellpod/Pelican parent link bypassed");

    ResetHarnessScene();
    g_mock_game_state = HF_STATE_SHIP;
    EcpUpdateArmForState(HF_STATE_SHIP);
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 0, "HF_STATE_SHIP blocked by default");

    g_opts.ship_walk_enabled = 1;
    EcpUpdateArmForState(HF_STATE_SHIP);
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1, "HF_STATE_SHIP walk allowed when opted in");

    g_set_pose_calls = 0;
    g_diver_unit.world_poses[0][4] = 0.0f;
    g_diver_unit.world_poses[0][5] = -1.0f;
    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, -1.4f, 1.55f);
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 0, "Super Destroyer Armory front preview bypassed");
}

static uint8_t g_anchors[0x68];
static uint32_t g_anchor_buckets[8][2];
static float g_anchor_record[8];

static HfSpawnEvent SpawnMockLambda(unsigned type)
{
    const uint64_t resources[] = { ECP_SEAF_STRAT_116, ECP_SEAF_MOD_1401 };
    HfSpawnEvent spawn = {{sizeof(spawn), HF_ON_SPAWN, 1}, 963u, 42u, resources[type], type};
    memset(g_anchors, 0, sizeof(g_anchors));
    memset(g_anchor_buckets, 0, sizeof(g_anchor_buckets));
    g_anchor_record[0] = 2;
    g_anchor_record[1] = -9;
    g_anchor_record[2] = 76;
    uintptr_t global = (uintptr_t)g_anchors, map = (uintptr_t)g_anchor_buckets, rows = (uintptr_t)g_anchor_record;
    uint32_t header[] = {8, 0, 1};
    g_anchor_buckets[963u & 7u][0] = 963u;
    memcpy(g_anchors + 0x30, &map, 8);
    memcpy(g_anchors + 0x38, header, sizeof(header));
    memcpy(g_anchors + 0x60, &rows, 8);
    memcpy(g_mock_game_module + 0x3326658, &global, 8);
    MockUnit* ship = &g_shuttle_unit;
    InitMockUnit(ship, 0x400050u, ECP_LAMBDA_UNIT, 139, 0);
    ship->node_names[137] = 0x703BF4F7u;
    ship->node_names[138] = 0xAEAEBB0Cu;
    InitLocalPoseLookingPlusY(ship->local_poses[137], -2.7325222f, 1.0951973f, -2.397218f);
    InitLocalPoseLookingPlusY(ship->local_poses[138],  2.7674778f, 1.0951973f, -2.397218f);
    RegisterMockEntityDescriptor(9, spawn.resource, 963u, ship->ref, spawn.network, type);
    g_sub_spawn(g_mod, &spawn, NULL);
    return spawn;
}

static HfSpawnEvent InitMockLambda(unsigned type)
{
    ResetHarnessScene();
    g_testTickMsOverride = 10000;
    InterlockedExchange(&g_userToggledOff, 1); /* Wing motion is independent of camera use. */
    return SpawnMockLambda(type);
}

static void test_lambda_wings(void)
{
    for (unsigned type = 0; type < 2; ++type) {
        HfSpawnEvent spawn = InitMockLambda(type);
        uint32_t (*buckets)[2] = g_anchor_buckets;
        float* record = g_anchor_record;
        MockUnit* ship = &g_shuttle_unit;
        ship->resource_storage = HF_ENTITY_PELICAN_GUNSHIP;
        EcpStepDetour(NULL);
        ship->resource_storage = 0x75BE82ED8592A6B3ULL;
        EcpStepDetour(NULL);
        ship->resource_storage = ECP_LAMBDA_UNIT;
        ship->graph.node_count = 137;
        EcpStepDetour(NULL);
        ship->graph.node_count = 139;
        ship->node_names[138] ^= 1;
        EcpStepDetour(NULL);
        ship->node_names[138] ^= 1;
        ship->local_poses[138][9] += 1;
        EcpStepDetour(NULL);
        ship->local_poses[138][9] -= 1;
        record[2] = NAN;
        EcpStepDetour(NULL);
        record[2] = 76;
        ship->world_poses[0][12] = INFINITY;
        EcpStepDetour(NULL);
        ship->world_poses[0][12] = 0;
        TEST_CHECK(!g_wing_calls && !g_update_unit_calls, "exclude extraction, cargo, vanilla, Clones and invalid input");

        uint64_t start = 0, old_start = 0;
        for (int f = 0; f <= 640; ++f) {
            if (f == 321) buckets[963u & 7u][0] = 0; /* Beacon retired at departure. */
            g_testTickMsOverride += 9;
            float h = fabsf((float)(f - 320)) / 8.0f;
            ship->world_poses[0][14] = 76 + h;
            EcpStepDetour(NULL);
            TEST_CHECK(g_wing_calls == (f+1)*2 && g_update_unit_calls == f+1, "two leaves, one update");
            if (!start && g_rt.landings[0].fold_t < 1.0f) start = g_testTickMsOverride;
            if (!old_start && h < 18.0f) old_start = g_testTickMsOverride;
            double t = fmax(0, fmin(1, (h-6.5)/(f <= 320 ? 26.5 : 19.5)));
            double angle = (123.0*3.141592653589793/180.0) * (1-cos(t*3.141592653589793)) / 2;
            for (int j = 0; j < 2; ++j) {
                const float* p = ship->local_poses[137+j];
                EcpVec3 x = ecp_v3(p[0], p[1], p[2]), y = ecp_v3(p[3], p[4], p[5]), z = ecp_v3(p[6], p[7], p[8]);
                TEST_NEAR(p[0], (float)cos(angle), 1e-6f, "cosine easing over final descent");
                TEST_NEAR(p[6], (float)sin(angle)*(j ? 1 : -1), 1e-6f, "mirrored port/starboard dihedral");
                TEST_NEAR(p[2], -p[6], 1e-7f, "proper rotation about hinge");
                TEST_NEAR(ecp_dot(x, ecp_cross(y, z)), 1, 1e-6f, "positive unit determinant");
                TEST_NEAR(ecp_dot(x, z), 0, 1e-6f, "orthogonal wing basis");
                TEST_NEAR(ecp_len(x), 1, 1e-6f, "rigid wing");
                TEST_NEAR(p[9], j ? 2.7674778f : -2.7325222f, 1e-6f, "hinges stationary");
                TEST_CHECK(ecp_local_pose_valid(p, NULL, NULL), "all pose components finite");
            }
        }
        TEST_CHECK(start && old_start - start == 1080, "at 13.89 m/s, reduction starts 1.08 s earlier");
        TEST_CHECK(g_set_pose_calls == 0 && !g_crash_root_calls && !g_invalid_pose_calls,
                   "controlled approach never touches camera, ramp or cabin");
        TEST_CHECK(g_rt.landings[0].departing_latched && g_rt.landings[0].fold_t == 1,
                   "fully deployed on departure after beacon retires");
        TEST_CHECK(LogHistoryContains("ECP_LAMBDA wing pair active"), "wing telemetry for live check");
        int calls = g_wing_calls;
        g_sub_spawn(g_mod, &spawn, NULL);
        EcpStepDetour(NULL);
        TEST_CHECK(g_wing_calls == calls, "reused spawn must acquire a new beacon");
        buckets[963u & 7u][0] = 963u;
        RegisterMockEntityDescriptor(9, spawn.resource, 963u, ship->ref, 45, type);
        EcpStepDetour(NULL);
        TEST_CHECK(g_wing_calls == calls, "stale network identity");
        RegisterMockEntityDescriptor(9, spawn.resource, 963u, ship->ref, spawn.network, type);
        g_sub_mend(g_mod, NULL, NULL);
        EcpStepDetour(NULL);
        g_sub_mstart(g_mod, NULL, NULL);
        EcpStepDetour(NULL);
        TEST_CHECK(g_wing_calls == calls, "mission end and next start discard shuttles");
        memset(g_mock_game_module + 0x3326658, 0, 8);
    }
    float invalid[2][16] = {{0}};
    TEST_CHECK(!ecp_lambda_poses(NAN, invalid) && !ecp_lambda_poses(INFINITY, invalid), "reject invalid height");
    TEST_CHECK(HF_ENTITY_PELICAN_GUNSHIP == 0xEF3A4136B21592CBULL && !ecp_seaf_transport(HF_ENTITY_PELICAN_GUNSHIP) &&
               !ecp_seaf_transport(0x75BE82ED8592A6B3ULL), "non-SEAF craft excluded");
}

static void LambdaFrame(float x, float y, float height, unsigned step_ms)
{
    float* root = g_shuttle_unit.world_poses[0];
    root[12] = 2.0f + x;
    root[13] = -9.0f + y;
    root[14] = 76.0f + height;
    g_testTickMsOverride += step_ms;
    EcpStepDetour(NULL);
}

static void test_lambda_flight_latches(void)
{
    InitMockLambda(0);
    EcpLanding* s = &g_rt.landings[0];
    float deployed = cosf(123.0f * 0.01745329252f);
    LambdaFrame(0, 75, 800, 16);
    for (int i = 1; i <= 12; ++i) {
        LambdaFrame(0, 75.0f - 4*i, 800.0f - 2*i, 100);
        TEST_CHECK(!s->crashing_latched && !s->landing_latched && s->fold_t == 1,
                   "fast high-altitude lateral fly-in is not a crash");
    }
    /* Low clearance changes over spires with no corresponding root plunge. */
    for (int i = 0; i < 20; ++i) {
        g_anchor_record[2] = i % 2 ? 101.0f : 76.0f;
        LambdaFrame(0, 40, 28, 50);
        TEST_CHECK(s->far_from_pad && !s->landing_latched && !s->crashing_latched,
                   "far hover ignores low terrain clearance");
        TEST_NEAR(g_shuttle_unit.local_poses[137][0], deployed, 1e-6f, "cruise port at 123 degrees");
        TEST_NEAR(g_shuttle_unit.local_poses[138][0], deployed, 1e-6f, "cruise starboard at 123 degrees");
    }
    g_anchor_record[2] = 76;
    LambdaFrame(0, 27, 28, 200);
    TEST_CHECK(s->far_from_pad, "distance hysteresis holds in 24 to 30 m band");
    g_anchor_record[0] = NAN;
    LambdaFrame(0, 24, 28, 100);
    TEST_CHECK(!s->far_from_pad && s->fast && s->anchor_pos[0] == 2 && s->anchor_pos[1] == -9 &&
               s->anchor_pos[2] == 76, "last valid full anchor retained until spawn or ref changes");
    for (int i = 0; i < 8; ++i) LambdaFrame(0, 23.0f-i, 28, 100);
    TEST_CHECK(s->hspeed > 9 && s->hspeed < 10.5f && s->fast && !s->landing_latched && s->fold_t == 1,
               "high speed latch prevents folding during lateral deceleration");
    LambdaFrame(0, 16, 28, 100);
    TEST_CHECK(s->fast && !s->landing_latched, "one replicated hold cannot signal terminal slowdown");
    LambdaFrame(0, 16, 28, 60);
    TEST_CHECK(!s->fast && s->landing_latched && s->fold_t < 1, "terminal slowdown starts early fold");
    float prev = s->fold_t;
    for (int i = 0; i < 20; ++i) {
        LambdaFrame(0, 16, i % 2 ? 25.0f : 24.0f, 100);
        TEST_CHECK(s->fold_t <= prev && !s->departing_latched && !s->crashing_latched,
                   "descent and hover corrections cannot open the wings");
        prev = s->fold_t;
    }
    for (int i = 23; i >= 6; --i) LambdaFrame(0, 16, (float)i, 100);
    TEST_CHECK(s->fold_t == 0 && !s->departing_latched, "closed above pad");
    for (int i = 0; i < 8; ++i) LambdaFrame(0, 16, 6, 100);
    LambdaFrame(0, 16, 7, 100);
    TEST_CHECK(s->vz > 2.5f && !s->departing_latched && s->fold_t == 0, "one meter pad bounce held");
    LambdaFrame(0, 16, 7.5f, 100);
    TEST_CHECK(s->departing_latched && s->fold_t > 0 && s->min_fold_t == 0, "positive climb unlatches pad");
    prev = s->fold_t;
    for (int i = 8; i <= 28; ++i) {
        LambdaFrame(0, 16, (float)i, 100);
        LambdaFrame(0, 16, i - 0.8f, 100);
        TEST_CHECK(s->fold_t >= prev && s->fold_t <= 1 && !s->crashing_latched, "monotonic takeoff");
        prev = s->fold_t;
    }
    TEST_CHECK(prev == 1 && !g_crash_root_calls, "fully deployed again without any root intervention");
}

static void test_lambda_diversion_and_return(void)
{
    InitMockLambda(0);
    EcpLanding* s = &g_rt.landings[0];
    for (int h = 31; h >= 17; --h) LambdaFrame(0, 0, (float)h, 100);
    TEST_CHECK(s->landing_latched && !s->departing_latched && s->fold_t < 0.5f, "partly folded on approach");
    float previous = s->fold_t;
    g_anchor_record[0] += 66; /* HeavyRedirectFlight relocates the beacon before the craft moves. */
    LambdaFrame(0, 0, 17, 0);
    TEST_CHECK(!s->landing_latched && !s->departing_latched && s->min_height == 17 && s->min_fold_t == 1 &&
               s->fold_t == previous, "beacon jump clears approach history without snapping the wings");
    for (int i = 1; i <= 33; ++i) {
        LambdaFrame(2.0f * i, 0, 17, 100); /* 20 m/s toward the new pad. */
        TEST_CHECK(!s->landing_latched && s->fold_t >= previous && s->fold_t - previous <= 0.20001f,
                   "diversion opens smoothly and holds at cruise during fast flight");
        previous = s->fold_t;
        if (i == 8) {
            TEST_CHECK(s->fold_t == 1 && s->far_from_pad && s->fast, "fully deployed at 50 m separation");
            for (int wing = 137; wing <= 138; ++wing)
                TEST_NEAR(g_shuttle_unit.local_poses[wing][0], cosf(123 * 0.01745329252f), 1e-6f,
                          "both wings open to 123 degrees");
        }
    }
    for (int i = 0; i <= 21; ++i) {
        LambdaFrame(66, 0, 17.0f - 0.5f * i, i == 0 ? 160 : 100);
        TEST_CHECK(s->landing_latched && s->fold_t <= previous, "fold monotonically over the new pad");
        previous = s->fold_t;
    }
    TEST_CHECK(s->fold_t == 0 && !g_crash_root_calls, "redirected craft lands fully folded");

    InitMockLambda(1);
    LambdaFrame(0, 0, 7, 100);
    LambdaFrame(0, 0, 6, 100);
    for (int h = 7; h <= 24; ++h) LambdaFrame(0, 0, (float)h, 100);
    for (int i = 0; i < 10; ++i) LambdaFrame(0, 0, 24, 100);
    TEST_CHECK(s->departing_latched && s->fold_t > 0.89f, "low hold climbed back to 24 m");
    LambdaFrame(0, 0, 23, 100);
    TEST_CHECK(s->landing_latched && !s->departing_latched && s->min_height == 23,
               "renewed descent cancels the departure latch");
    TEST_NEAR(s->min_fold_t, (23.0f - 6.5f) / 26.5f, 1e-6f, "resume on the approach curve");
    for (int i = 1; i <= 33; ++i) {
        previous = s->fold_t;
        LambdaFrame(0, 0, 23.0f - 0.5f * i, 100);
        TEST_CHECK(s->fold_t < previous, "renewed approach keeps closing");
    }
    TEST_CHECK(s->fold_t == 0 && g_shuttle_unit.local_poses[137][0] == 1 &&
               g_shuttle_unit.local_poses[138][0] == 1, "both wings reach zero degrees at 6.5 m");

    InitMockLambda(0);
    LambdaFrame(0, 0, 18, 100);
    LambdaFrame(0, 0, 17, 100);
    for (int h = 18; h <= 26; ++h) LambdaFrame(0, 0, (float)h, 100);
    TEST_CHECK(!s->landing_latched && !s->departing_latched && s->fold_t == 1,
               "sustained climb before touchdown deploys by 26 m");
}

static void test_lambda_hysteresis(void)
{
    EcpLanding s = {.fold_t = 1, .min_fold_t = 1, .have_velocity = 1, .hspeed = 11};
    TEST_CHECK(ecp_lambda_fold(&s, 22, 27) < 1 && s.landing_latched && !s.fast && !s.far_from_pad,
               "enter landing inside both hysteresis bands from the near, slow side");
    s.hspeed = 12;
    s.motion_dt = 0.1f;
    ecp_lambda_fold(&s, 22, 31);
    TEST_CHECK(s.fast && s.far_from_pad && !s.landing_latched, "fast 31 m diversion releases landing");
    s.hspeed = 10;
    ecp_lambda_fold(&s, 22, 27);
    TEST_CHECK(s.fast && s.far_from_pad && !s.landing_latched, "hold both latches from the far, fast side");
    s.hspeed = 9;
    ecp_lambda_fold(&s, 22, 27);
    TEST_CHECK(!s.fast && s.far_from_pad && !s.landing_latched, "speed clears independently at 9 m/s");
    s.hspeed = 11.5f;
    ecp_lambda_fold(&s, 22, 24);
    TEST_CHECK(!s.fast && !s.far_from_pad && s.landing_latched, "distance clears at 24 m within speed band");
}

static uint32_t g_crash_entity;
static unsigned g_crash_queries;
static float g_peer_elapsed, g_peer_duration, g_peer_spin;

static int MockQueryCrashingShuttle(uint32_t entity, float* elapsed, float* duration, float* spin)
{
    ++g_crash_queries;
    if (entity != g_crash_entity) return 0;
    *elapsed = g_peer_elapsed;
    *duration = g_peer_duration;
    *spin = g_peer_spin;
    return 1;
}

static void test_lambda_peer_shootdown(void)
{
    HfSpawnEvent spawn = InitMockLambda(1);
    EcpLanding* s = &g_rt.landings[0];
    MockUnit* ship = &g_shuttle_unit;
    float* p = ship->local_poses[0];
    g_testPeerQueryCrashingShuttleOverride = MockQueryCrashingShuttle;
    g_crash_entity = spawn.entity + 1;
    LambdaFrame(0, 0, 20, 100);
    LambdaFrame(0, 0, 19, 100);
    TEST_CHECK(s->landing_latched && s->fold_t < 1 && !g_crash_root_calls, "wrong entity cannot trigger dive");
    g_crash_entity = spawn.entity;
    g_peer_elapsed = NAN;
    g_peer_duration = 2;
    g_peer_spin = -0.4f;
    LambdaFrame(0, 0, 18, 100);
    TEST_CHECK(!s->crashing_latched && !g_crash_root_calls, "bad peer clock rejected");
    int updates = g_update_unit_calls;
    for (int i = 0; i <= 20; ++i) {
        g_peer_elapsed = (float)i / 10;
        p[9] = 1.5f + i;
        p[10] = -6;
        p[11] = 94.0f - i; /* Engine only rewrites position after our initial basis. */
        LambdaFrame(0, 0, 18.0f-i, 100);
        TEST_CHECK(s->crashing_latched && g_crash_root_calls == i+1 && g_update_unit_calls == updates+i+1,
                   "crashing root and pair batched in one update");
        TEST_CHECK(s->fold_t == 1.0f && !s->departing_latched, "shootdown overrides landing even below pad");
        for (unsigned w = 137; w <= 138; ++w) {
            TEST_NEAR(ship->local_poses[w][0], cosf(123.0f * 0.01745329252f), 1e-6f,
                      "wings locked out on shootdown");
        }
        float pitch = -58.0f * (float)(i*i) / 400.0f * 0.01745329252f;
        float roll = -210.0f * g_peer_elapsed * 0.01745329252f;
        TEST_NEAR(p[5], sinf(pitch), 1e-6f, "accelerating pitch to -58 degrees");
        TEST_NEAR(p[0], cosf(roll), 1e-6f, "210 degrees per second roll, no accumulation");
        TEST_NEAR(p[2], -sinf(roll)*cosf(pitch), 1e-6f, "peer spin sets handedness");
        TEST_NEAR(ecp_dot(ecp_load3(p), ecp_cross(ecp_load3(p+3), ecp_load3(p+6))), 1, 1e-6f,
                  "crash root proper rotation");
        TEST_CHECK(p[9] == 1.5f+i && p[10] == -6 && p[11] == 94.0f-i &&
                   p[12] == 1 && p[13] == 1 && p[14] == 1, "engine position and unit scale");
    }
    TEST_CHECK(LogHistoryContains("source=heavy_seaf"), "report peer shootdown source");
    float held[16];
    memcpy(held, p, sizeof(held));
    g_peer_elapsed = 3;
    for (int i = 0; i < 60; ++i) LambdaFrame(0, 0, 0, 16);
    TEST_CHECK(!memcmp(p, held, sizeof(held)), "bounded dive retains exact basis at peer duration");
    InitLocalPoseLookingPlusY(p, 4, 5, 6);
    p[0] = p[4] = 0;
    p[1] = 1;
    p[3] = -1;
    LambdaFrame(0, 0, 0, 16);
    TEST_NEAR(p[3], -cosf(58 * 0.01745329252f), 1e-6f, "fresh yaw replaces saved basis");
    TEST_NEAR(p[4], 0, 1e-6f, "roll composed about new forward");
    int roots = g_crash_root_calls;
    p[5] = NAN;
    LambdaFrame(0, 0, 0, 16);
    TEST_CHECK(g_crash_root_calls == roots && !g_invalid_pose_calls, "no corrupted root written");
    g_crash_entity = 0;
    g_sub_spawn(g_mod, &spawn, NULL);
    LambdaFrame(0, 0, 0, 16);
    TEST_CHECK(!s->crashing_latched && !s->have_base_root_rot && !s->landing_latched &&
               g_crash_root_calls == roots, "spawn generation cannot inherit crash state");

    InitMockLambda(0);
    g_testPeerQueryCrashingShuttleOverride = MockQueryCrashingShuttle;
    g_crash_entity = spawn.entity;
    g_peer_duration = 1.5f;
    g_peer_elapsed = 0.5f;
    g_peer_spin = 0.25f;
    g_anchor_buckets[963u & 7u][0] = 0;
    LambdaFrame(0, 0, 20, 16);
    TEST_CHECK(s->crashing_latched && !s->valid && g_crash_root_calls == 1, "peer crash without beacon");
    g_testPeerQueryCrashingShuttleOverride = NULL; /* DLL unloaded, no authoritative withdrawal. */
    LambdaFrame(0, 0, 10, 250);
    TEST_NEAR(s->crash_elapsed_s, 0.75f, 1e-6f, "continue from peer time on dropout");
    TEST_NEAR(p[5], sinf(-14.5f * 0.01745329252f), 1e-6f, "short peer crash duration used for pitch");
    TEST_CHECK(p[2] < 0, "positive spin turns the opposite way");
}

static void test_lambda_joiner_and_high_altitude(void)
{
    EcpLanding* s = &g_rt.landings[0];
    InitMockLambda(0);
    g_testPeerQueryCrashingShuttleOverride = MockQueryCrashingShuttle;
    g_crash_entity = g_crash_queries = 0;
    LambdaFrame(0, 0, 36, 100);
    LambdaFrame(0, 0, 33, 100);
    TEST_CHECK(s->plunge_samples == 1 && !s->crashing_latched, "joiner waits for the second plunge sample");
    LambdaFrame(0, 0, 30, 100);
    TEST_CHECK(g_crash_queries == 3 && s->crashing_latched && !s->reported_by_peer &&
               g_crash_root_calls == 1 && LogHistoryContains("source=descent"),
               "loaded peer with no report still detects a 36 m, -30 m/s client plunge");
    LambdaFrame(0, 0, 27, 100);
    TEST_CHECK(s->crashing_latched && g_crash_root_calls == 2 && g_shuttle_unit.local_poses[0][5] < 0,
               "kinematic dive continues independently of an empty publication");

    InitMockLambda(0);
    g_testPeerQueryCrashingShuttleOverride = MockQueryCrashingShuttle;
    for (int i = 0; i <= 2; ++i) LambdaFrame(0, 0, 36 - 4*i, 250);
    TEST_CHECK(s->vz == -16.0f && s->crashing_latched, "plunge threshold includes -16 m/s");

    g_crash_entity = InitMockLambda(1).entity;
    g_testPeerQueryCrashingShuttleOverride = MockQueryCrashingShuttle;
    g_peer_duration = 12;
    g_peer_spin = 1;
    float last_pitch = 1;
    for (int i = 0; i <= 48; ++i) {
        g_peer_elapsed = i * 0.25f;
        LambdaFrame(0, 0, 800.0f * (1.0f - i / 48.0f), 250);
        const float* p = g_shuttle_unit.local_poses[0];
        TEST_CHECK(s->reported_by_peer && s->crash_duration_s == 12 && s->crash_elapsed_s == g_peer_elapsed &&
                   p[5] < last_pitch, "800 m shootdown keeps pitching through all twelve seconds");
        float t = g_peer_elapsed / 12.0f;
        TEST_NEAR(p[5], sinf(-58.0f * 0.01745329252f * t * t), 1e-6f, "peer pitch follows full duration");
        TEST_NEAR(p[0], cosf(210.0f * 0.01745329252f * g_peer_elapsed), 1e-6f, "full-duration roll");
        last_pitch = p[5];
    }
    g_peer_duration = 18;
    g_peer_elapsed = 14;
    LambdaFrame(0, 0, 0, 100);
    TEST_CHECK(s->crash_elapsed_s == 12 && s->crash_duration_s == 12, "duration and elapsed cap at 12 s");
    EcpLanding clock = {0};
    ecp_lambda_crash_clock(&clock, 20000, 1, 1, 5, 0, 0);
    TEST_CHECK(clock.crash_duration_s == 2 && clock.crash_elapsed_s == 2, "missing duration defaults to two seconds");
}

static void test_lambda_crash_withdrawal(void)
{
    EcpLanding* s = &g_rt.landings[0];
    for (int kind = 0; kind < 4; ++kind) {
        g_crash_entity = InitMockLambda(1).entity;
        g_testPeerQueryCrashingShuttleOverride = MockQueryCrashingShuttle;
        g_peer_duration = 4;
        g_peer_elapsed = 1;
        g_peer_spin = -1;
        if (kind == 3) g_anchor_buckets[g_crash_entity & 7u][0] = 0;
        float* p = g_shuttle_unit.local_poses[0];
        p[0] = p[4] = 0;
        p[1] = 1;
        p[3] = -1;
        p[12] = 1.05f;
        float expected[16];
        memcpy(expected, p, sizeof(expected));
        LambdaFrame(0, 0, 26, 100);
        TEST_CHECK(s->crashing_latched && s->reported_by_peer && g_crash_root_calls == 1 &&
                   p[5] < 0 && p[12] == 1.05f, "published crash starts from the engine's scaled yaw");
        g_crash_entity = 0; /* HSP withdrew the report on behavior-202 reassignment. */
        if (kind == 1) InitLocalPoseLookingPlusY(p, 0, 0, 0);
        if (kind == 2) {
            static float replacement[ECP_LAMBDA_NODES][16];
            memcpy(replacement, g_shuttle_unit.local_poses, sizeof(replacement));
            g_shuttle_unit.graph.local_poses = (uintptr_t)replacement;
            p = replacement[0];
        }
        p[9] = 7; p[10] = -42; p[11] = 80;
        p[12] = 1.1f; p[13] = 0.95f; p[14] = 1.2f; p[15] = 53;
        int held = kind == 0 || kind == 3;
        if (held) memcpy(expected + 9, p + 9, 7 * sizeof(float));
        else memcpy(expected, p, sizeof(expected));
        LambdaFrame(0, 0, 26, 100);
        TEST_CHECK(!s->crashing_latched && s->reported_by_peer && s->peer_vetoed &&
                   !s->have_base_root_rot && !s->crash_elapsed_s,
                   "stationary withdrawal immediately revokes crash ownership");
        TEST_CHECK(g_crash_root_calls == 1 + held && !memcmp(p, expected, sizeof(expected)),
                   "restore only a held rotation, retaining live translation, scale and padding");
        LambdaFrame(0, 0, 25, 100);
        TEST_CHECK(g_crash_root_calls == 1 + held && !s->crashing_latched,
                   "no more root writes after revocation, even without a beacon");
    }

    HfSpawnEvent spawn = InitMockLambda(1);
    g_loader.dll = "heavy_seaf_presence.dll";
    g_loader.symbol = "hellforge_hsp_query_crashing_shuttle";
    g_loader.proc = (FARPROC)(uintptr_t)MockQueryCrashingShuttle;
    g_crash_entity = spawn.entity;
    g_peer_duration = 5;
    g_peer_elapsed = 4.9f;
    float base[16];
    memcpy(base, g_shuttle_unit.local_poses[0], sizeof(base));
    LambdaFrame(0, 0, 180, 250);
    TEST_CHECK(s->reported_by_peer && memcmp(base, g_shuttle_unit.local_poses[0], sizeof(base)),
               "host owns a nontrivial dive rotation before reassignment");
    g_crash_entity = 0;
    LambdaFrame(0, 0, 176, 250);
    TEST_CHECK(g_loader.attempts == 2 && g_loader.releases == 2 && !g_loader.errors && !g_loader.refs,
               "both positive and negative queries use the available DLL export");
    TEST_CHECK(s->vz == -16 && !s->crashing_latched && s->reported_by_peer && s->peer_vetoed &&
               !s->plunge_samples && !s->crash_elapsed_s && !s->have_base_root_rot &&
               g_crash_root_calls == 2 && !memcmp(base, g_shuttle_unit.local_poses[0], sizeof(base)),
               "behavior 202 revokes a dive at -16 m/s and restores the engine basis immediately");
    for (int i = 1; i <= 4; ++i) LambdaFrame(0, 0, 176 - 5*i, 250);
    TEST_CHECK(!s->crashing_latched && !s->plunge_samples && g_crash_root_calls == 2,
               "continued plunge cannot override a live peer veto");
    g_crash_entity = spawn.entity;
    LambdaFrame(0, 0, 152, 250);
    TEST_CHECK(s->reported_by_peer && !s->peer_vetoed && s->crashing_latched && g_crash_root_calls == 3,
               "new publication lifts veto");
    g_crash_entity = 0;
    LambdaFrame(0, 0, 148, 250);
    TEST_CHECK(s->peer_vetoed && !s->crashing_latched && g_crash_root_calls == 4, "peer withdraws the new report");
    g_loader.missing = 1;
    LambdaFrame(0, 0, 144, 250);
    TEST_CHECK(s->vz <= -16 && s->peer_vetoed && !s->crashing_latched && !s->plunge_samples && g_crash_root_calls == 4,
               "one frame without the provider cannot clear a veto during descent");
    g_loader.missing = 0;
    LambdaFrame(0, 0, 140, 250);
    TEST_CHECK(s->reported_by_peer && s->peer_vetoed && !s->crashing_latched &&
               !s->plunge_samples && g_crash_root_calls == 4,
               "returning provider with no report keeps the dive unlatched");
    g_sub_spawn(g_mod, &spawn, NULL);
    LambdaFrame(0, 0, 136, 250);
    TEST_CHECK(!s->reported_by_peer && !s->peer_vetoed && !s->crashing_latched,
               "a new spawn of the same entity inherits neither publication nor veto");

    g_crash_entity = InitMockLambda(1).entity;
    g_testPeerQueryCrashingShuttleOverride = MockQueryCrashingShuttle;
    LambdaFrame(0, 0, 180, 250);
    TEST_CHECK(s->reported_by_peer && s->crashing_latched && g_crash_root_calls == 1,
               "peer publishes a dive before disappearing");
    g_testPeerQueryCrashingShuttleOverride = NULL;
    g_loader.dll = "heavy_seaf_presence.dll";
    g_loader.missing = 1;
    LambdaFrame(0, 0, 176, 250);
    TEST_CHECK(g_loader.attempts == 1 && !g_loader.errors && s->vz == -16 && s->crashing_latched &&
               s->reported_by_peer && !s->peer_vetoed && s->crash_elapsed_s == 5 && g_crash_root_calls == 2,
               "DLL unload at -16 m/s keeps the dive and advances the peer clock locally");
    g_loader.missing = 0;
    g_loader.symbol = "hellforge_hsp_query_crashing_shuttle";
    g_loader.proc = (FARPROC)(uintptr_t)MockQueryCrashingShuttle;
    g_crash_entity = 0;
    LambdaFrame(0, 0, 172, 250);
    TEST_CHECK(g_loader.releases == 1 && !g_loader.errors && s->peer_vetoed && !s->crashing_latched &&
               !s->have_base_root_rot && g_crash_root_calls == 3 && !memcmp(base, g_shuttle_unit.local_poses[0], sizeof(base)),
               "returning provider can revoke the dive and restore the root during continued descent");

    g_crash_entity = InitMockLambda(1).entity;
    g_testPeerQueryCrashingShuttleOverride = MockQueryCrashingShuttle;
    LambdaFrame(0, 0, 180, 250);
    g_testPeerQueryCrashingShuttleOverride = NULL;
    LambdaFrame(0, 0, 176, 250);
    LambdaFrame(0, 0, 176, 250);
    LambdaFrame(0, 0, 176, 250);
    TEST_CHECK(!s->crashing_latched && s->reported_by_peer && !memcmp(base, g_shuttle_unit.local_poses[0], sizeof(base)),
               "local recovery also releases a dive inherited from an unloaded peer");
    g_testPeerQueryCrashingShuttleOverride = MockQueryCrashingShuttle;
    LambdaFrame(0, 0, 172, 250);
    TEST_CHECK(s->crashing_latched && s->roll_sign == -1, "a fresh report after recovery respects peer spin");
}

static EcpEntityDescriptor g_reassigned;

static int MockReassignDuringQuery(uint32_t entity, float* elapsed, float* duration, float* spin)
{
    RegisterMockEntityDescriptor(9, g_reassigned.resource, g_reassigned.entity, g_reassigned.reference,
                                 g_reassigned.network, 1);
    return MockQueryCrashingShuttle(entity, elapsed, duration, spin);
}

static void test_lambda_live_descriptor(void)
{
    const uint64_t excluded[] = { HF_ENTITY_PELICAN_GUNSHIP, 0x8C3D23C34E3C26A1ULL };
    for (int i = 0; i < 2; ++i) {
        HfSpawnEvent spawn = InitMockLambda(1);
        HfSpawnEvent pelican = spawn;
        pelican.resource = excluded[i];
        EcpClearWalkerSlots();
        g_sub_spawn(g_mod, &pelican, NULL);
        TEST_CHECK(!ecp_seaf_transport(pelican.resource) && !g_lambdaPresent, "extraction spawn excluded");
        g_sub_spawn(g_mod, &spawn, NULL);
        g_testPeerQueryCrashingShuttleOverride = MockQueryCrashingShuttle;
        g_crash_entity = spawn.entity;
        g_crash_queries = 0;
        RegisterMockEntityDescriptor(9, pelican.resource, spawn.entity, g_shuttle_unit.ref, spawn.network, 1);
        LambdaFrame(0, 0, 120, 250);
        TEST_CHECK(!g_crash_queries && !g_wing_calls && !g_crash_root_calls && !g_update_unit_calls,
                   "neither extraction descriptor receives a query or pose");
    }

    for (int restoring = 0; restoring <= 1; ++restoring) {
        for (int kind = 0; kind < 5; ++kind) {
            HfSpawnEvent spawn = InitMockLambda(1);
            g_crash_entity = spawn.entity;
            g_peer_duration = 2;
            g_peer_elapsed = 1;
            g_peer_spin = 1;
            if (restoring) {
                g_testPeerQueryCrashingShuttleOverride = MockQueryCrashingShuttle;
                LambdaFrame(0, 0, 40, 100);
                TEST_CHECK(g_crash_root_calls == 1 && g_rt.landings[0].have_base_root_rot, "held crash pose");
                g_crash_entity = 0;
            }
            g_reassigned = (EcpEntityDescriptor){spawn.resource, spawn.entity, g_shuttle_unit.ref, spawn.network, 1};
            if (kind < 2) g_reassigned.resource = excluded[kind];
            if (kind == 2) ++g_reassigned.entity;
            if (kind == 3) ++g_reassigned.reference;
            if (kind == 4) ++g_reassigned.network;
            g_crash_queries = 0;
            g_testPeerQueryCrashingShuttleOverride = MockReassignDuringQuery;
            LambdaFrame(0, 0, 37, 100);
            TEST_CHECK(g_crash_queries == 1 && g_crash_root_calls == restoring && g_wing_calls == 2 * restoring &&
                       g_update_unit_calls == restoring && !g_invalid_pose_calls,
                       "descriptor change during query blocks dive, restoration and hinges");
        }
    }
}

static void test_lambda_replication_and_recovery(void)
{
    EcpLanding clock = {0};
    ecp_lambda_motion(&clock, ecp_v3(0, 0, 36), 0, 36, 1);
    ecp_lambda_motion(&clock, ecp_v3(0, 0, 36), 90, 36, 1);
    ecp_lambda_motion(&clock, ecp_v3(0, 0, 33), 100, 33, 1);
    TEST_NEAR(clock.vz, -30, 1e-4f, "an initial sample at time zero spans the full replication interval");
    ecp_lambda_motion(&clock, ecp_v3(0, 0, 33), 700, 33, 1);
    TEST_CHECK(clock.have_velocity && !clock.vz && !clock.plunge_samples, "a long stationary hold clears velocity");

    InitMockLambda(0);
    EcpLanding* s = &g_rt.landings[0];
    for (int frame = 0; frame <= 20; ++frame) {
        float z = 100.0f - 1.6f * (frame / 10);
        LambdaFrame(0, 0, z - g_anchor_record[2], 10);
    }
    TEST_CHECK(s->plunge_samples == 2 && s->crashing_latched && g_crash_root_calls == 1,
               "float32 -16 m/s at 10 Hz latches on the second distinct step at 100 Hz render");

    InitMockLambda(0);
    g_testPeerQueryCrashingShuttleOverride = MockQueryCrashingShuttle;
    g_crash_entity = g_crash_queries = 0;
    float* p = g_shuttle_unit.local_poses[0];
    float expected[16];
    p[0] = p[4] = 0;
    p[1] = 1;
    p[3] = -1;
    memcpy(expected, p, sizeof(expected));
    uint64_t start = g_testTickMsOverride + 10;
    for (int frame = 0; frame <= 20; ++frame) {
        unsigned sample = frame / 10;
        LambdaFrame(0, 0, 36 - 3 * sample, 10);
        TEST_CHECK(s->prev_ms == start + 100 * sample && s->plunge_samples == sample &&
                   s->crashing_latched == (sample == 2) && !s->landing_latched,
                   "100 Hz render keeps the last 10 Hz position and counts only distinct steep steps");
        if (sample) TEST_NEAR(s->vz, -30, 1e-4f, "36, 33, 30 m at 100 ms intervals");
    }
    TEST_CHECK(g_crash_queries == 21 && !s->reported_by_peer && !s->peer_vetoed && g_crash_root_calls == 1,
               "joiner with a loaded silent provider starts a local dive");
    for (int frame = 1; frame < 32; ++frame) {
        LambdaFrame(0, 0, 30, 10);
        TEST_CHECK(s->crashing_latched && s->recovery_samples == (unsigned)(frame >= 16),
                   "stationary recovery advances once per 160 ms, never once per render frame");
        if (frame < 16) TEST_NEAR(s->vz, -30, 1e-4f, "retain velocity during the replication hold");
        else TEST_CHECK(!s->vz && !s->hspeed && !s->plunge_samples, "stationary sample clears motion");
    }
    TEST_CHECK(p[5] < 0 && s->have_base_root_rot, "nontrivial rotation held through first recovery sample");
    p[9] = 4; p[10] = 8; p[11] = 106; p[12] = 1.01f; p[15] = 7;
    memcpy(expected + 9, p + 9, 7 * sizeof(float));
    int roots = g_crash_root_calls;
    LambdaFrame(0, 0, 30, 10);
    TEST_CHECK(!s->crashing_latched && !s->have_base_root_rot && !s->crash_elapsed_s && !s->plunge_samples &&
               g_crash_root_calls == roots + 1 && !memcmp(p, expected, sizeof(expected)),
               "second stationary sample restores only the original basis");
    LambdaFrame(0, 0, 30, 10);
    TEST_CHECK(g_crash_root_calls == roots + 1, "no further root writes after recovery");

    InitMockLambda(0);
    LambdaFrame(0, 0, 36, 100);
    LambdaFrame(0, 0, 33, 100);
    uint64_t sample_ms = s->prev_ms;
    LambdaFrame(0.00005f, 0, 33, 159);
    TEST_CHECK(s->prev_ms == sample_ms && s->prev_root.x == 2 && !s->hspeed && s->plunge_samples == 1,
               "sub-millimeter jitter below the movement threshold does not advance a sample");
    LambdaFrame(0, 0, 30, 1);
    TEST_CHECK(s->crashing_latched, "a distinct position at the timeout still counts as motion");
    LambdaFrame(0, 0, 30, 160);
    LambdaFrame(0, 0, 26, 100);
    TEST_CHECK(s->crashing_latched && !s->recovery_samples, "renewed descent breaks consecutive recovery");
    LambdaFrame(1, 0, 26, 500);
    TEST_CHECK(s->crashing_latched && s->recovery_samples == 1, "level flight starts recovery");
    LambdaFrame(2, 0, 26, 100);
    TEST_CHECK(!s->crashing_latched && !s->have_base_root_rot && g_shuttle_unit.local_poses[0][5] == 0,
               "two distinct level-flight samples also restore the hull");
}

static void test_lambda_standalone_shootdown(void)
{
    HfSpawnEvent spawn = InitMockLambda(0);
    EcpLanding* s = &g_rt.landings[0];
    LambdaFrame(0, 0, 60, 100);
    LambdaFrame(0, 0, 57, 100);
    LambdaFrame(0, 0, 57, 0);
    TEST_CHECK(!s->crashing_latched && s->plunge_samples == 1, "substep cannot count one plunge twice");
    LambdaFrame(0, 0, 54, 100);
    TEST_CHECK(s->crashing_latched && s->crash_t0_ms == g_testTickMsOverride && g_crash_root_calls == 1 &&
               LogHistoryContains("source=descent"), "two steep samples latch independent crash");
    for (int i = 1; i <= 20; ++i) {
        LambdaFrame(0, 0, 54.0f - 3*i, 100);
        TEST_CHECK(!s->landing_latched && s->fold_t == 1 && g_crash_root_calls == i+1,
                   "plunge stays unfolded through touchdown");
    }
    TEST_NEAR(g_shuttle_unit.local_poses[0][5], sinf(-58 * 0.01745329252f), 1e-6f, "standalone nose down");
    ++g_shuttle_unit.ref;
    RegisterMockEntityDescriptor(9, spawn.resource, spawn.entity, g_shuttle_unit.ref, spawn.network, 0);
    LambdaFrame(0, 0, 25, 100);
    TEST_CHECK(!s->crashing_latched && !s->have_base_root_rot && s->ref == g_shuttle_unit.ref,
               "new unit ref resets dive on same entity");

    InitMockLambda(0);
    LambdaFrame(0, 0, 800, 100);
    LambdaFrame(0, 0, 55, 100);
    LambdaFrame(0, 0, 50, 100);
    LambdaFrame(0, 0, 50, 100);
    LambdaFrame(0, 0, 45, 800);
    TEST_CHECK(!s->crashing_latched && !g_crash_root_calls, "no crash on teleport, one correction or pause");
    LambdaFrame(0, 0, 6, 800);
    LambdaFrame(0, 0, 4, 100);
    LambdaFrame(0, 0, 2, 100);
    TEST_CHECK(!s->crashing_latched && !g_crash_root_calls, "near-pad movement alone cannot trigger a dive");

    /* At twice the simulation rate a stationary render sample separates every
     * two motion samples. It must neither latch landing nor break a plunge. */
    InitMockLambda(0);
    LambdaFrame(0, 0, 22, 8);
    LambdaFrame(0, 0, 22, 8);
    LambdaFrame(0, 0, 21.6f, 8);
    LambdaFrame(0, 0, 21.6f, 8);
    TEST_CHECK(!s->landing_latched && s->fold_t == 1 && s->plunge_samples == 1,
               "no premature landing fold between network motion samples");
    LambdaFrame(0, 0, 21.2f, 8);
    TEST_CHECK(s->crashing_latched && g_crash_root_calls == 1, "plunge recognized at double render rate");

    InitMockLambda(0);
    for (int i = 0; i < 120; ++i) {
        LambdaFrame(0, 0, 35.0f - 0.22f*i, 8);
        LambdaFrame(0, 0, 35.0f - 0.22f*i, 8);
    }
    TEST_CHECK(s->landing_latched && !s->crashing_latched && s->fold_t < 0.1f,
               "double render rate still permits a normal 13.75 m/s landing");
}

static void test_walker_profiles_atte_atst_and_parked_rejection(void)
{
    for (size_t w = 0; w < 4u; w++) {
        ResetHarnessScene();
        InitMockUnit(&g_walker_unit, 0x400010u, kEcpWalkerResources[w], 198u, 0);
        g_walker_unit.node_names[13] = ECP_NODE_HASH_ATST_PELVIS;
        InitIdentityWorldMatrix(g_walker_unit.world_poses[0], 0.0f, 3.0f, 0.0f);
        InitIdentityWorldMatrix(g_walker_unit.world_poses[13], 0.0f, 3.0f, 2.06f);
        InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, -2.5f, 2.4f);
        InitRenderPose(0.0f, -2.5f, 2.4f);

        RegisterMockEntityDescriptor(9u, kEcpWalkerResources[w], 0x200010u + (uint32_t)w, g_walker_unit.ref, 0x90u + (uint32_t)w, 1u);
        HfSpawnEvent sp = {{sizeof(sp), HF_ON_SPAWN, 1}, 0x200010u + (uint32_t)w, 0x90u + (uint32_t)w, kEcpWalkerResources[w], 1u};
        if (g_sub_spawn) g_sub_spawn((HfMod*)&g_mock_mod_obj, &sp, NULL);

        g_mock_unit_list[2] = (uintptr_t)&g_walker_unit;
        g_mock_unit_count = 3u;
        memcpy(g_mock_world + ECP_WORLD_UNITS_COUNT, &g_mock_unit_count, 4);

        g_opts.lego_enabled = 0;
        EcpStepDetour(NULL);
        TEST_CHECK(g_set_pose_calls == 0, "parked/teammate walker rejected when diver is on foot outside");

        InitIdentityWorldMatrix(g_diver_unit.world_poses[0], 0.0f, 2.0f, 0.0f);
        InitIdentityWorldMatrix(g_diver_unit.world_poses[90], 0.0f, 2.0f, 1.55f);
        EcpStepDetour(NULL);
        TEST_CHECK(g_set_pose_calls == 0, "standing under parked walker does not engage camera");
        InitIdentityWorldMatrix(g_diver_unit.world_poses[0], 0.0f, 2.0f, 1.0f);
        InitIdentityWorldMatrix(g_diver_unit.world_poses[90], 0.0f, 2.0f, 2.55f);
        EcpStepDetour(NULL);
        TEST_CHECK(!g_set_pose_calls, "uphill diver beside teammate walker stays on foot");

        g_diver_unit.graph.link_parent = g_walker_unit.graph.world_poses;
        EcpStepDetour(NULL);
        TEST_CHECK(g_set_pose_calls == 1 && g_rt.active_profile == ECP_PROFILE_WALKER, "occupied walker triggers");
        TEST_NEAR(g_last_set_pose[10], -2.5f - g_opts.walker_pullback_distance, 1e-4f, "walker pullback Y");
        TEST_NEAR(g_last_set_pose[11], 2.4f + g_opts.walker_lift_z, 1e-4f, "walker dorsal lift Z");
        g_mutate_cam_pose_in_place = 1;
        for (int frame = 0; frame < 30; ++frame) {
            InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, -2.5f, 2.4f);
            EcpStepDetour(NULL);
            TEST_CHECK(g_rt.cam_ref == g_cam_unit.ref && !g_rt.cam_mismatch_streak &&
                       g_set_pose_calls == frame + 2 &&
                       fabsf(g_cam_unit.local_poses[0][10] + 2.5f + g_opts.walker_pullback_distance) < 1e-4f,
                       "AT-TE retains its offset on each fresh engine frame");
        }
        g_mutate_cam_pose_in_place = 0;
        InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, -2.5f, 2.4f);
        int before_exit = g_set_pose_calls;
        g_diver_unit.graph.link_parent = 0;
        InitIdentityWorldMatrix(g_diver_unit.world_poses[0], 0.0f, 2.0f, -0.50f);
        EcpStepDetour(NULL);
        TEST_CHECK(g_set_pose_calls == before_exit, "dismount on downslope clears walker camera immediately");
        g_diver_unit.graph.link_parent = g_walker_unit.graph.world_poses;
    }

    g_set_pose_calls = 0;
    InitIdentityWorldMatrix(g_walker_unit.world_poses[13], 0.0f, 3.0f, 4.70f);
    g_cam_unit.cam.vertical_fov = 0.78f;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1 && g_rt.active_profile == ECP_PROFILE_WALKER_ATST_SCALED,
        "film-scale 2.28x AT-ST auto-detected while aiming in 3P");
    TEST_NEAR(g_last_set_pose[9], g_opts.atst_scaled_shoulder_x, 1e-4f, "AT-ST scaled right-shoulder X");
    TEST_NEAR(g_last_set_pose[10], -2.5f - g_opts.atst_scaled_pullback_distance, 1e-4f, "AT-ST scaled pullback Y");
    TEST_NEAR(g_last_set_pose[11], 2.4f + g_opts.atst_scaled_lift_z, 1e-4f, "AT-ST scaled lift Z");

    /* Raised AT-ST cab pilot (Z=6.52m, cur_link==0 fallback + high camera Z=6.80m):
     * Must stay active AND lift cleanly above the 9.04m AT-ST crown to Z=12.40m without double-lifting! */
    g_set_pose_calls = 0;
    g_diver_unit.graph.link_parent = 0;
    InitIdentityWorldMatrix(g_diver_unit.world_poses[0], 0.0f, 1.92f, 6.52f);
    InitIdentityWorldMatrix(g_diver_unit.world_poses[90], 0.0f, 1.92f, 8.07f);
    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, -2.5f, 6.80f);
    InitRenderPose(0.0f, -2.5f, 6.80f);
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1 && g_rt.active_profile == ECP_PROFILE_WALKER_ATST_SCALED,
        "raised Z=6.52m AT-ST cab pilot + high Z=6.80m camera stays active without look-up dropout");
    TEST_NEAR(g_last_set_pose[11], ECP_ATST_SCALED_MAX_REL_Z, 1e-3f,
        "elevated Z=6.80m AT-ST camera lifts above 9.04m crown and caps cleanly at Z=12.40m");
}

static void test_atst_mount_handoff_all_variants(void)
{
    for (size_t w = 0; w < 4u; ++w) {
        ResetHarnessScene();
        g_opts.lego_enabled = 0;
        uint64_t res = kEcpWalkerResources[w];
        InitMockUnit(&g_walker_unit, 0x400077u, res, 106u, 0);
        g_walker_unit.node_names[12] = ECP_NODE_HASH_ATST_PELVIS;
        InitIdentityWorldMatrix(g_walker_unit.world_poses[0], 0.0f, 3.0f, 0.0f);
        InitIdentityWorldMatrix(g_walker_unit.world_poses[12], 0.0f, 3.0f, 2.0632844f);
        RegisterMockEntityDescriptor(9u, res, 0x200077u, g_walker_unit.ref, 0x99u, 1u);
        HfSpawnEvent sp = {{sizeof(sp), HF_ON_SPAWN, 1}, 0x200077u, 0x99u, res, 1u};
        if (g_sub_spawn) g_sub_spawn((HfMod*)&g_mock_mod_obj, &sp, NULL);
        g_mock_unit_list[2] = (uintptr_t)&g_walker_unit;
        g_mock_unit_count = 3u;
        memcpy(g_mock_world + ECP_WORLD_UNITS_COUNT, &g_mock_unit_count, 4);
        InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, -2.5f, 6.80f);
        InitRenderPose(0.0f, -2.5f, 6.80f);
        InitIdentityWorldMatrix(g_diver_unit.world_poses[0], 0.0f, 1.92f, 0.0f);
        EcpStepDetour(NULL);
        TEST_CHECK(g_set_pose_calls == 0, "on foot under AT-ST");
        g_diver_unit.graph.link_parent = g_walker_unit.graph.world_poses;
        EcpStepDetour(NULL);
        TEST_CHECK(g_set_pose_calls == 1 && g_rt.active_profile == ECP_PROFILE_WALKER_ATST_SCALED,
                   "linked AT-ST mount before pilot pose rises");
        g_diver_unit.graph.link_parent = 0;
        InitIdentityWorldMatrix(g_diver_unit.world_poses[0], 0.0f, 1.92f, 6.52f);
        EcpStepDetour(NULL);
        TEST_CHECK(g_set_pose_calls == 2 && g_rt.active_profile == ECP_PROFILE_WALKER_ATST_SCALED,
                   "raised cockpit fallback during link loss");
        InitIdentityWorldMatrix(g_diver_unit.world_poses[0], 0.0f, 1.92f, 0.0f);
        EcpStepDetour(NULL);
        TEST_CHECK(g_set_pose_calls == 2, "on-foot exit stops AT-ST offset");
    }
}

static void test_havok_wall_clamp_and_raycast_fail_closed(void)
{
    ResetHarnessScene();
    g_opts.lego_pullback_distance = 2.00f;
    g_opts.lego_lift_z = 0.00f;
    g_opts.wall_safety_margin = 0.30f;

    g_ray_should_hit = 1;
    g_ray_hit_point = ecp_v3(0.0f, -3.00f, 1.70f);
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1, "clamped wall pose written");
    TEST_NEAR(g_last_set_pose[10], -2.70f, 1e-4f, "camera stopped 0.30m in front of wall");
    TEST_CHECK(g_rt.raycast_hits == 1u, "raycast_hits incremented on clamped hit");

    g_set_pose_calls = 0;
    g_ray_hit_point = ecp_v3(0.0f, -2.20f, 1.70f);
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 0, "wall within safety margin suppresses pullback completely");
    TEST_CHECK(g_rt.raycast_hits == 2u && g_rt.last_bypass == ECP_BYPASS_WALL_BLOCKED, "wall_blocked bypass recorded");

    g_ray_should_hit = 0;
    g_set_pose_calls = 0;
    g_raycastState = -1;
    g_raycast = NULL;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 0, "fail-closed when Havok raycast is unavailable");

    for (int kind = 1; kind <= 5; ++kind) {
        ResetHarnessScene();
        g_retire_during_ray = kind;
        EcpStepDetour(NULL);
        TEST_CHECK(g_ray_count == 1 && !g_set_pose_calls && !g_update_unit_calls && !g_invalid_pose_calls &&
                   !g_rt.has_last_written && !g_rt.applied_frames,
                   "no camera write after disarm, session end, epoch change, camera loss or world loss in the ray");
    }
}

static void test_teardown_4_to_5_session_end_and_mxcsr_lasterror(void)
{
    ResetHarnessScene();
    g_corrupt_csr_inside_raycast = 1;
    unsigned int orig_csr = _mm_getcsr();
    SetLastError(0x13572468u);

    EcpStepDetour(NULL);
    TEST_CHECK(g_orig_step_calls == 1 && g_set_pose_calls == 1, "active frame ran");
    TEST_CHECK(g_seen_err_in_orig == 0x13572468u && GetLastError() == 0x13572468u, "GetLastError preserved across StepDetour");
    TEST_CHECK(g_seen_csr_in_orig == orig_csr && _mm_getcsr() == orig_csr, "SSE MXCSR preserved across StepDetour");

    g_set_pose_calls = 0;
    g_update_unit_calls = 0;
    LONG epoch_before = InterlockedCompareExchange(&g_cacheEpoch, 0, 0);
    HfStateEvent sev = {{sizeof(sev), HF_ON_STATE, 10}, HF_STATE_MISSION, HF_STATE_PREPARE_SHIP};
    g_mock_game_state = HF_STATE_PREPARE_SHIP;
    if (g_sub_state) g_sub_state((HfMod*)&g_mock_mod_obj, &sev, NULL);
    TEST_CHECK(InterlockedCompareExchange(&g_disarmed, 0, 0) == 1, "4 -> 5 atomically disarmed");
    TEST_CHECK(InterlockedCompareExchange(&g_cacheEpoch, 0, 0) != epoch_before && g_rt.cam_ref != 0u,
        "H1: 4 -> 5 state callback bumps g_cacheEpoch without touching g_rt off the render thread");

    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.world == 0 && g_rt.cam_ref == 0u, "H1: render thread purges g_rt on g_cacheEpoch mismatch");
    TEST_CHECK(g_set_pose_calls == 0 && g_update_unit_calls == 0, "zero UPDATE_UNIT calls during 4 -> 5 teardown");

    EcpUpdateArmForState(HF_STATE_MISSION);
    g_mock_game_state = HF_STATE_PREPARE_SHIP;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 0 && InterlockedCompareExchange(&g_disarmed, 0, 0) == 1,
        "StepDetour self-disarms on live state == 5 before event delivery");

    if (g_on_session_end) g_on_session_end((HfMod*)&g_mock_mod_obj, HF_EVENT_SESSION_END, NULL);
    g_mock_game_state = HF_STATE_MISSION;
    EcpUpdateArmForState(HF_STATE_MISSION);
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 0 && InterlockedCompareExchange(&g_sessionEnded, 0, 0) == 1,
        "HF_EVENT_SESSION_END permanently latches disarmed");

    TEST_CHECK(hellforge_mod_unload(&g_mock_api, (HfMod*)&g_mock_mod_obj, HF_UNLOAD_REMOVE) == 0, "clean unload");
}

static void test_level11_65672_unit_stress_and_qpc_budget(void)
{
    const uint32_t kD11Units = 65672u;
    MockPropUnit* props = (MockPropUnit*)calloc(kD11Units, sizeof(MockPropUnit));
    uintptr_t* big_list = (uintptr_t*)calloc(kD11Units, sizeof(uintptr_t));
    TEST_CHECK(props != NULL && big_list != NULL, "allocated 65,672-unit D11 world buffers");

    ResetHarnessScene();
    for (uint32_t i = 0; i < kD11Units; i++) {
        props[i].vtable = (uintptr_t)(g_mock_exe_module + ECP_EXE_UNIT_VTABLE);
        props[i].ref = 0x500000u + i;
        props[i].pad0C = MOCK_PROP_TAG;
        props[i].resource_storage = 0xDEAD000000000000ULL + (uint64_t)i;
        props[i].res_ptr = (uintptr_t)&props[i].resource_storage;
        props[i].cam_count = 0;
        InitMockGraph(&props[i].graph, 8u);
        big_list[i] = (uintptr_t)&props[i];
    }

    /* Case A: Owen's exact D11 demo scenario — 65,672 live units, player alive wearing NON-LEGO armor (garments=0)! */
    g_diver_unit.first_child = 0;
    big_list[0] = (uintptr_t)&g_cam_unit;
    big_list[42123] = (uintptr_t)&g_diver_unit;
    memcpy(g_mock_world + ECP_WORLD_UNITS_COUNT, &kD11Units, 4);
    memcpy(g_mock_world + ECP_WORLD_UNITS_ARRAY, &big_list, sizeof(big_list));

    uint64_t max_reads_frame = 0;
    uint64_t steady_reads_max = 0;
    LARGE_INTEGER qf, qt0, qt1;
    QueryPerformanceFrequency(&qf);
    QueryPerformanceCounter(&qt0);

    for (uint32_t frame = 0; frame < 1000u; frame++) {
        uint64_t r0 = g_hf_read_calls;
        EcpStepDetour(NULL);
        uint64_t reads = g_hf_read_calls - r0;
        if (reads > max_reads_frame) max_reads_frame = reads;
        if (frame >= 2u && reads > steady_reads_max) steady_reads_max = reads;
    }
    QueryPerformanceCounter(&qt1);
    double d11_non_lego_avg_us =
        (double)(qt1.QuadPart - qt0.QuadPart) * 1000000.0 / ((double)qf.QuadPart * 1000.0);

    printf("  [D11 65,672-unit non-LEGO 1000 frames] cold_max_reads=%llu steady_max_reads=%llu avg_us=%.2f\n",
        (unsigned long long)max_reads_frame,
        (unsigned long long)steady_reads_max,
        d11_non_lego_avg_us);

    TEST_CHECK(g_set_pose_calls == 0, "D11 non-LEGO armor performs zero pose writes");
    TEST_CHECK(max_reads_frame <= 64u, "D11 cold discovery reads strictly bounded (<= 64 vs 460,000 in 0.1.0)");
    TEST_CHECK(steady_reads_max <= 60u, "D11 steady-state reads strictly O(1) (<= 60 across 65,672 units)");
    TEST_CHECK(d11_non_lego_avg_us < 50.0, "D11 non-LEGO average frame time < 50 us");

    /* Case B: Adversarial midpoint camera discovery (camera placed at index 32836 of 65,672). */
    big_list[0] = (uintptr_t)&props[0];
    big_list[32836] = (uintptr_t)&g_cam_unit;
    EcpForgetRuntimeCache();
    g_rt.world = (uintptr_t)g_mock_world;
    g_diver_unit.first_child = (uintptr_t)&g_garment_unit;
    g_set_pose_calls = 0;

    uint64_t worst_slice_reads = 0;
    uint32_t frames_to_acquire = 0;
    for (uint32_t frame = 0; frame < 1200u; frame++) {
        uint64_t r0 = g_hf_read_calls;
        EcpStepDetour(NULL);
        uint64_t reads = g_hf_read_calls - r0;
        if (reads > worst_slice_reads) worst_slice_reads = reads;
        if (g_rt.cam_ref != 0u) {
            frames_to_acquire = frame + 1u;
            break;
        }
    }
    printf("  [D11 midpoint cam index=32836] acquired_in_frames=%u worst_slice_reads=%llu\n",
        frames_to_acquire, (unsigned long long)worst_slice_reads);
    TEST_CHECK(g_rt.cam_ref == g_cam_unit.ref && g_set_pose_calls == 1,
        "adversarial midpoint camera acquired cleanly via bidirectional micro-slices");
    TEST_CHECK(worst_slice_reads <= 260u,
        "adversarial midpoint camera slice never scans more than 64 units in a single frame");

    /* Case C: Occupied AT-ST Walker at index 65,670 via HF_ON_SPAWN in 65,672-unit world -> Frame-1 O(1)! */
    big_list[32836] = (uintptr_t)&props[32836];
    big_list[65671] = (uintptr_t)&g_cam_unit; /* Tail of world->units — bidirectional finds on Frame 1! */
    InitMockUnit(&g_walker_unit, 0x400099u, kEcpWalkerResources[0], 198u, 0);
    g_walker_unit.node_names[13] = ECP_NODE_HASH_ATST_PELVIS;
    InitIdentityWorldMatrix(g_walker_unit.world_poses[0], 0.0f, 3.0f, 0.0f);
    InitIdentityWorldMatrix(g_walker_unit.world_poses[13], 0.0f, 3.0f, 4.70f);
    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, -2.5f, 2.4f);
    InitRenderPose(0.0f, -2.5f, 2.4f);
    big_list[65670] = (uintptr_t)&g_walker_unit;
    g_diver_unit.graph.link_parent = g_walker_unit.graph.world_poses;

    EcpForgetRuntimeCache();
    RegisterMockEntityDescriptor(11u, kEcpWalkerResources[0], 0x300077u, g_walker_unit.ref, 0xCCu, 1u);
    HfSpawnEvent wsp = {{sizeof(wsp), HF_ON_SPAWN, 2}, 0x300077u, 0xCCu, kEcpWalkerResources[0], 1u};
    if (g_sub_spawn) g_sub_spawn((HfMod*)&g_mock_mod_obj, &wsp, NULL);

    g_set_pose_calls = 0;
    QueryPerformanceCounter(&qt0);
    uint64_t frame1_walker_reads = 0;
    uint64_t steady_walker_reads_max = 0;
    for (uint32_t frame = 0; frame < 500u; frame++) {
        uint64_t r0 = g_hf_read_calls;
        EcpStepDetour(NULL);
        uint64_t r = g_hf_read_calls - r0;
        if (frame == 0u) frame1_walker_reads = r;
        else if (r > steady_walker_reads_max) steady_walker_reads_max = r;
    }
    QueryPerformanceCounter(&qt1);
    double d11_walker_avg_us =
        (double)(qt1.QuadPart - qt0.QuadPart) * 1000000.0 / ((double)qf.QuadPart * 500.0);

    printf("  [D11 65,672-unit AT-ST walker 500 frames] frame1_reads=%llu steady_max_reads=%llu avg_us=%.2f\n",
        (unsigned long long)frame1_walker_reads,
        (unsigned long long)steady_walker_reads_max,
        d11_walker_avg_us);

    TEST_CHECK(g_set_pose_calls == 500 && g_rt.active_profile == ECP_PROFILE_WALKER_ATST_SCALED,
        "HF_ON_SPAWN walker activates on Frame 1 in 65,672-unit world");
    TEST_CHECK(frame1_walker_reads <= 128u && steady_walker_reads_max <= 80u,
        "Frame-1 and steady-state walker + tail camera acquisition are strictly O(1)");
    TEST_CHECK(d11_walker_avg_us < 50.0, "D11 active AT-ST walker average frame time < 50 us");

    /* Case D: Compact LEGO armor on foot in 65,672-unit world -> 500 frames O(1) + < 50 us! */
    EcpClearWalkerSlots();
    g_diver_unit.graph.link_parent = 0;
    g_diver_unit.first_child = (uintptr_t)&g_garment_unit;
    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, -2.0f, 1.7f);
    InitRenderPose(0.0f, -2.0f, 1.7f);
    EcpForgetRuntimeCache();

    g_set_pose_calls = 0;
    uint64_t steady_lego_reads_max = 0;
    QueryPerformanceCounter(&qt0);
    for (uint32_t frame = 0; frame < 500u; frame++) {
        uint64_t r0 = g_hf_read_calls;
        EcpStepDetour(NULL);
        uint64_t r = g_hf_read_calls - r0;
        if (frame >= 2u && r > steady_lego_reads_max) steady_lego_reads_max = r;
    }
    QueryPerformanceCounter(&qt1);
    double d11_lego_avg_us =
        (double)(qt1.QuadPart - qt0.QuadPart) * 1000000.0 / ((double)qf.QuadPart * 500.0);

    printf("  [D11 65,672-unit Compact LEGO 500 frames] steady_max_reads=%llu avg_us=%.2f\n",
        (unsigned long long)steady_lego_reads_max,
        d11_lego_avg_us);

    TEST_CHECK(g_set_pose_calls == 500 && g_rt.active_profile == ECP_PROFILE_LEGO,
        "Compact LEGO activates on Frame 1 in 65,672-unit world");
    TEST_CHECK(steady_lego_reads_max <= 80u, "Compact LEGO steady-state reads strictly O(1)");
    TEST_CHECK(d11_lego_avg_us < 50.0, "D11 Compact LEGO average frame time < 50 us");

    free(big_list);
    free(props);
}

static void test_coop_teammate_hijack_and_walker_fail_closed(void)
{
    /* Place a LEGO-wearing teammate Helldiver right in front of the camera at (0, 0.5, 0). */
    ResetHarnessScene();
    InitMockUnit(&g_teammate_unit, 0x400088u, ECP_RES_HELLDIVER_AVATAR, 107u, 0);
    g_teammate_unit.node_names[90] = ECP_NODE_HASH_HEAD;
    InitIdentityWorldMatrix(g_teammate_unit.world_poses[0], 0.0f, 0.5f, 0.0f);
    InitIdentityWorldMatrix(g_teammate_unit.world_poses[90], 0.0f, 0.5f, 1.58f);
    InitMockUnit(&g_teammate_garment, 0x400089u, 0xDDCAF179A5CF81B4ULL, 29u, 0);
    g_teammate_unit.first_child = (uintptr_t)&g_teammate_garment;

    g_mock_unit_list[2] = (uintptr_t)&g_teammate_unit;
    g_mock_unit_count = 3u;
    memcpy(g_mock_world + ECP_WORLD_UNITS_COUNT, &g_mock_unit_count, 4);

    /* 1. Local player wears vanilla non-LEGO armor -> teammate's LEGO torso MUST NOT trigger pullback! */
    g_diver_unit.first_child = 0;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 0, "co-op teammate LEGO kit rejected when local player wears vanilla armor");

    /* 2. Local player wears LEGO armor AND is in FPV/iron sights (0.15m from local head, looking up so local root
     *    is behind camera while teammate stands 2.0m ahead in view) -> MUST bypass cleanly! */
    g_diver_unit.first_child = (uintptr_t)&g_garment_unit;
    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, -0.15f, 1.58f);
    InitRenderPose(0.0f, -0.15f, 1.58f);
    InitIdentityWorldMatrix(g_teammate_unit.world_poses[0], 0.0f, 2.0f, 0.0f);
    InitIdentityWorldMatrix(g_teammate_unit.world_poses[90], 0.0f, 2.0f, 1.58f);
    EcpForgetRuntimeCache();
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 0, "co-op teammate in front of FPV camera cannot hijack local avatar");

    /* 3. Walker mode MUST fail closed if Camera+0x34 vertical_fov <= 0.0f or if local avatar is unresolved. */
    ResetHarnessScene();
    InitMockUnit(&g_walker_unit, 0x400010u, kEcpWalkerResources[0], 198u, 0);
    InitIdentityWorldMatrix(g_walker_unit.world_poses[0], 0.0f, 3.0f, 0.0f);
    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, -2.5f, 2.4f);
    InitRenderPose(0.0f, -2.5f, 2.4f);
    g_mock_unit_list[2] = (uintptr_t)&g_walker_unit;
    g_mock_unit_count = 3u;
    memcpy(g_mock_world + ECP_WORLD_UNITS_COUNT, &g_mock_unit_count, 4);
    g_diver_unit.graph.link_parent = g_walker_unit.graph.world_poses;
    g_cam_unit.cam.vertical_fov = 0.0f; /* Unreadable / zero FOV */
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 0 && g_rt.last_bypass == ECP_BYPASS_FOV,
        "walker mode fails closed when vertical_fov == 0.0f");

    /* Unresolved local avatar (d.reference = 0x999999 invalid) facing parked walker -> MUST NOT trigger! */
    g_cam_unit.cam.vertical_fov = 0.96f;
    RegisterMockEntityDescriptor(5u, ECP_RES_HELLDIVER_AVATAR, g_mock_net_to_entity_id, 0x999999u, g_mock_net_to_entity_key, 1u);
    EcpForgetRuntimeCache();
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 0, "walker mode fails closed when local avatar unit is unresolved");
}

static void test_paused_unoverwritten_pose_drift_guard(void)
{
    ResetHarnessScene();
    g_mutate_cam_pose_in_place = 1;

    /* Simulate 20 consecutive render frames while game simulation is paused (game.dll does NOT rewrite local_poses[0]). */
    for (int f = 0; f < 20; f++) {
        EcpStepDetour(NULL);
    }
    TEST_CHECK(g_set_pose_calls == 20, "20 paused frames rendered");
    TEST_NEAR(g_cam_unit.local_poses[0][10], -2.0f - g_opts.lego_pullback_distance, 1e-4f,
        "zero cumulative camera Y drift across 20 unoverwritten frames");
    TEST_NEAR(g_cam_unit.local_poses[0][11], 1.7f + g_opts.lego_lift_z, 1e-4f,
        "zero cumulative camera Z drift across 20 unoverwritten frames");

    /* Now trigger ADS bypass while local_poses[0] still holds our written pose -> base pose (-2.0, 1.7) restored! */
    g_cam_unit.cam.vertical_fov = 0.70f;
    EcpStepDetour(NULL);
    TEST_NEAR(g_cam_unit.local_poses[0][10], -2.0f, 1e-4f, "unmodified base Y pose immediately restored on bypass");
    TEST_NEAR(g_cam_unit.local_poses[0][11], 1.7f, 1e-4f, "unmodified base Z pose immediately restored on bypass");
}

static unsigned g_camera_world_probes;
static uintptr_t CountCameraWorldProbe(void)
{
    ++g_camera_world_probes;
    return MockMainWorld();
}

static void test_camera_pose_ownership(void)
{
    const uintptr_t world = (uintptr_t)g_mock_world;
    float base[16], xyz[3];
    ResetHarnessScene();
    g_mutate_cam_pose_in_place = 1;
    EcpStepDetour(NULL);
    EcpStepDetour(NULL);
    uint32_t ref = g_cam_unit.ref;
    TEST_CHECK(g_rt.has_last_written && g_rt.had_prev_frame_written && g_set_pose_calls == 2,
               "both displaced samples exist before a storage replacement");
    g_drop_cam_unit = g_cam_unit;
    g_cam_unit.ref = 0;
    TEST_CHECK(!hellforge_ecp_peek_base_pose(world, ref, g_cam_unit.local_poses[0], base),
               "reused reference on a different unit cannot inherit the old camera base");
    g_cam_unit.ref = ref;
    g_drop_cam_unit.ref = 0;
    memcpy(g_cam_unit.local_poses[1], g_cam_unit.local_poses[0], sizeof(base));
    g_cam_unit.graph.local_poses = (uintptr_t)g_cam_unit.local_poses[1];
    TEST_CHECK(!hellforge_ecp_peek_base_pose(world, ref, g_cam_unit.local_poses[1], base),
               "copied transform in replacement storage cannot inherit the peer base");
    TEST_CHECK(!hellforge_ecp_peek_last_written_pos(world, ref, xyz),
               "previous displaced position also belongs to the old storage");
    EcpRestoreBasePoseIfNeeded();
    TEST_CHECK(g_set_pose_calls == 2 && !g_rt.has_last_written,
               "restore never writes an old base into a replacement pose buffer");

    ResetHarnessScene();
    g_mutate_cam_pose_in_place = 1;
    EcpStepDetour(NULL);
    memcpy(g_cam_unit.local_poses[1], g_cam_unit.local_poses[0], sizeof(base));
    g_cam_unit.graph.local_poses = (uintptr_t)g_cam_unit.local_poses[1];
    g_cam_unit.cam.vertical_fov = 0.70f;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1 && !g_rt.has_last_written,
               "profile bypass does not undo another camera's matching pose");

    ResetHarnessScene();
    g_mutate_cam_pose_in_place = 1;
    EcpStepDetour(NULL);
    g_cam_unit.local_poses[0][13] = 1.25f;
    memcpy(base, g_cam_unit.local_poses[0], sizeof(base));
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 2 && !memcmp(base, g_rt.last_base_pose, sizeof(base)) &&
               g_cam_unit.local_poses[0][13] == base[13], "scale-only update supplies a fresh camera base");

    ResetHarnessScene();
    g_mutate_cam_pose_in_place = 1;
    memcpy(base, g_cam_unit.local_poses[0], sizeof(base));
    EcpStepDetour(NULL);
    InitMockUnit(&g_drop_cam_unit, 0x400005u, 0x1111ULL, 1, 1);
    InitLocalPoseLookingPlusY(g_drop_cam_unit.local_poses[0], 0, 0, 120);
    g_mock_unit_list[1] = (uintptr_t)&g_drop_cam_unit;
    InitRenderPose(0, 0, 120);
    g_cam_unit.graph.dirty_words = 0;
    EcpApplyFrame();
    TEST_CHECK(g_rt.has_last_written && g_set_pose_calls == 1, "viewport switch retains the blocked old camera");
    InitMockGraph(&g_cam_unit.graph, 1);
    EcpApplyFrame();
    TEST_CHECK(g_rt.cam_ref == g_drop_cam_unit.ref && !g_rt.has_last_written && g_set_pose_calls == 2 &&
               !memcmp(base, g_cam_unit.local_poses[0], sizeof(base)), "restore the old camera before switching");

    ResetHarnessScene();
    g_mutate_cam_pose_in_place = 1;
    EcpStepDetour(NULL);
    EcpOnMissionEnd(NULL, NULL, NULL);
    EcpOnMissionStart(NULL, NULL, NULL);
    g_camera_world_probes = 0;
    g_mainWorld = CountCameraWorldProbe;
    TEST_CHECK(!hellforge_ecp_peek_last_written_pos(world, ref, xyz),
               "previous mission position unavailable before render");
    TEST_CHECK(!hellforge_ecp_query_base_pose(world, ref, g_cam_unit.local_poses[0], base, 1),
               "no old mission handoff before the first new render");
    TEST_CHECK(!g_camera_world_probes, "epoch mismatch rejected before querying the world");
    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, -2.0f, 1.7f);
    EcpStepDetour(NULL);
    TEST_CHECK(hellforge_ecp_peek_base_pose(world, ref, g_cam_unit.local_poses[0], base),
               "new mission establishes its own pose");
    EcpOnSessionEnd(NULL, HF_EVENT_SESSION_END, NULL);
    g_camera_world_probes = 0;
    TEST_CHECK(!hellforge_ecp_peek_last_written_pos(world, ref, xyz),
               "terminal session stops previous position requests");
    TEST_CHECK(!hellforge_ecp_peek_base_pose(world, ref, g_cam_unit.local_poses[0], base),
               "end stops peer handoff even without another render step");
    TEST_CHECK(!g_camera_world_probes, "terminal handoff never queries a retired world");
}

static void test_health_telemetry_and_hard_watchdog(void)
{
    ResetHarnessScene();
    g_testTickMsOverride = 10000ULL;
    g_health.next_log_ms = 10000ULL + ECP_HEALTH_FIRST_MS;
    g_ray_should_hit = 1;
    g_ray_hit_point = ecp_v3(0.0f, -3.50f, 1.70f);

    EcpStepDetour(NULL);
    TEST_CHECK(LogHistoryContains("ECP_CAMERA camera_acquired"), "logged camera_acquired");
    TEST_CHECK(LogHistoryContains("ECP_CAMERA profile_change from=none to=lego"), "logged profile_change to lego");

    /* Advance clock past first health interval -> verify 30s health telemetry line fields. */
    g_testTickMsOverride = 10000ULL + ECP_HEALTH_FIRST_MS + 10ULL;
    EcpStepDetour(NULL);
    TEST_CHECK(
        LogHistoryContains("ECP_CAMERA health row=1 profile=lego cam_ok=1 avatar_ok=1 walker_ok=0 applied_frames=2 raycast_hits=2 bypass_reason=active"),
        "logged 30s health telemetry with all required metrics");
    TEST_CHECK(LogHistoryContains("tick_us_avg=") && LogHistoryContains("tick_us_max="),
        "health telemetry includes QPC tick_us_avg and tick_us_max");

    /* Inject 8 consecutive > 1000 us slow frames -> hard watchdog MUST fail closed & restore base pose! */
    g_ray_should_hit = 0;
    g_mutate_cam_pose_in_place = 1;
    EcpStepDetour(NULL);
    TEST_NEAR(g_cam_unit.local_poses[0][10], -2.0f - g_opts.lego_pullback_distance, 1e-4f, "pose offset active before watchdog");

    g_testSyntheticUs = 1500ULL;
    for (int i = 0; i < 8; i++) {
        EcpStepDetour(NULL);
    }
    TEST_CHECK(InterlockedCompareExchange(&g_watchdog.tripped, 0, 0) == 1, "watchdog tripped after 8 frames > 1000 us");
    TEST_CHECK(LogHistoryContains("ECP_WATCHDOG FAIL-CLOSED"), "watchdog logged fail-closed reason");
    TEST_NEAR(g_cam_unit.local_poses[0][10], -2.0f, 1e-4f, "watchdog restored unmodified base camera pose on trip");

    /* While tripped, StepDetour must perform ZERO hf->read calls and ZERO pose writes! */
    g_testSyntheticUs = 0ULL;
    uint64_t r0 = g_hf_read_calls;
    int p0 = g_set_pose_calls;
    EcpStepDetour(NULL);
    TEST_CHECK((g_hf_read_calls - r0) == 0ULL && g_set_pose_calls == p0,
        "tripped watchdog short-circuits in O(1) with 0 memory reads");

    /* Transitioning out of mission and into a new mission resets the per-mission watchdog cleanly. */
    EcpUpdateArmForState(HF_STATE_PREPARE_SHIP);
    EcpUpdateArmForState(HF_STATE_MISSION);
    TEST_CHECK(InterlockedCompareExchange(&g_watchdog.tripped, 0, 0) == 0, "watchdog resets cleanly for next mission");
    EcpStepDetour(NULL);
    TEST_CHECK(g_watchdog.slow_score == 0u && g_rt.seen_epoch == InterlockedCompareExchange(&g_cacheEpoch, 0, 0),
        "H1: render thread resets g_watchdog.slow_score and syncs seen_epoch on new mission");
}

static volatile LONG g_churn_stop = 0;

static DWORD WINAPI StateAndSpawnChurnThread(LPVOID param)
{
    (void)param;
    for (uint32_t iter = 0; iter < 2000u && InterlockedCompareExchange(&g_churn_stop, 0, 0) == 0; iter++) {
        g_mock_game_state = HF_STATE_PREPARE_SHIP;
        EcpUpdateArmForState(HF_STATE_PREPARE_SHIP);
        if ((iter & 3u) == 0u && g_sub_mend) {
            HfStateEvent mend = {{sizeof(mend), HF_ON_MISSION_END, iter}, HF_STATE_MISSION, HF_STATE_PREPARE_SHIP};
            g_sub_mend((HfMod*)&g_mock_mod_obj, &mend, NULL);
        }
        g_mock_game_state = HF_STATE_MISSION;
        EcpUpdateArmForState(HF_STATE_MISSION);

        HfSpawnEvent sp = {
            {sizeof(sp), HF_ON_SPAWN, iter},
            0x200010u + (iter % 20u),
            0x90u + (iter % 20u),
            kEcpWalkerResources[iter & 3u],
            1u
        };
        if (g_sub_spawn) g_sub_spawn((HfMod*)&g_mock_mod_obj, &sp, NULL);
        if ((iter % 17u) == 0u) EcpClearWalkerSlots();
    }
    return 0;
}

static void test_h1_h2_m3_concurrency_and_vtable_guards(void)
{
    /* 1. M3: Verify Unit vtable pin in offline capture (013F6000.bin) if present, and fail-closed rejection on mismatch. */
    const char* rdata_path =
        "D:\\ClaudeWork\\clonedivers-lab\\camera-evidence-astra\\camera-capture-mission\\capture-helldivers2.exe-013F6000.bin";
    FILE* rf = fopen(rdata_path, "rb");
    if (rf) {
        uint64_t fn_graph = 0, fn_cam_count = 0, fn_cam = 0;
        long base_off = (long)(ECP_EXE_UNIT_VTABLE - 0x013F6000u);
        TEST_CHECK(fseek(rf, base_off + (long)ECP_UNIT_VTABLE_GRAPH, SEEK_SET) == 0 &&
                   fread(&fn_graph, 1, 8, rf) == 8, "read Unit vtable +0xE8 in 013F6000.bin");
        TEST_CHECK(fseek(rf, base_off + (long)ECP_UNIT_VTABLE_CAM_COUNT, SEEK_SET) == 0 &&
                   fread(&fn_cam_count, 1, 8, rf) == 8, "read Unit vtable +0x160 in 013F6000.bin");
        TEST_CHECK(fseek(rf, base_off + (long)ECP_UNIT_VTABLE_CAMERA, SEEK_SET) == 0 &&
                   fread(&fn_cam, 1, 8, rf) == 8, "read Unit vtable +0x168 in 013F6000.bin");
        /* PASS3.md: exe_base = 0x00007FF648DF0000; slots point to +0x2BD870, +0x2BD950, +0x2BD960 */
        TEST_CHECK((fn_graph & 0xFFFFu) == 0xD870u &&
                   (fn_cam_count - fn_graph) == (0x2BD950ULL - 0x2BD870ULL) &&
                   (fn_cam - fn_graph) == (0x2BD960ULL - 0x2BD870ULL),
                   "M3: offline capture confirms Stingray Unit vtable slots at exe+0x1676D80");
        fclose(rf);
    }

    ResetHarnessScene();
    g_garment_unit.vtable = (uintptr_t)g_mock_rogue_vtable;
    EcpStepDetour(NULL);
    TEST_CHECK(InterlockedCompareExchange(&g_rogue_vtable_calls, 0, 0) == 0 && g_set_pose_calls == 0,
        "M3: non-Unit vtable on child attachment rejected with 0 indirect vtable calls");

    ResetHarnessScene();
    g_cam_unit.vtable = (uintptr_t)g_mock_rogue_vtable;
    EcpStepDetour(NULL);
    TEST_CHECK(InterlockedCompareExchange(&g_rogue_vtable_calls, 0, 0) == 0 && g_set_pose_calls == 0,
        "M3: non-Unit vtable in world->units rejected with 0 indirect vtable calls");

    /* 2. H2: Render-thread-private walker_slot_cache + generation counter prevents stale unit_ref leaks across slot reuse. */
    ResetHarnessScene();
    g_opts.lego_enabled = 0;
    InitMockUnit(&g_walker_unit, 0x400010u, kEcpWalkerResources[0], 198u, 0);
    g_walker_unit.node_names[13] = ECP_NODE_HASH_ATST_PELVIS;
    InitIdentityWorldMatrix(g_walker_unit.world_poses[0], 0.0f, 3.0f, 0.0f);
    InitIdentityWorldMatrix(g_walker_unit.world_poses[13], 0.0f, 3.0f, 2.06f);

    InitMockUnit(&g_walker_unit_b, 0x400020u, kEcpWalkerResources[1], 106u, 0);
    g_walker_unit_b.node_names[12] = ECP_NODE_HASH_ATST_PELVIS;
    InitIdentityWorldMatrix(g_walker_unit_b.world_poses[0], 0.0f, 3.0f, 0.0f);
    InitIdentityWorldMatrix(g_walker_unit_b.world_poses[12], 0.0f, 3.0f, 4.70f); /* Film-scale S2c EXO-49 AT-ST! */

    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, -2.5f, 2.4f);
    InitRenderPose(0.0f, -2.5f, 2.4f);

    RegisterMockEntityDescriptor(9u, kEcpWalkerResources[0], 0x200001u, g_walker_unit.ref, 0x91u, 1u);
    HfSpawnEvent sp_a = {{sizeof(sp_a), HF_ON_SPAWN, 1}, 0x200001u, 0x91u, kEcpWalkerResources[0], 1u};
    g_sub_spawn((HfMod*)&g_mock_mod_obj, &sp_a, NULL);
    g_diver_unit.graph.link_parent = g_walker_unit.graph.world_poses;

    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1 && g_rt.active_profile == ECP_PROFILE_WALKER &&
               g_rt.walker_slot_cache[0].unit_ref == g_walker_unit.ref,
               "H2: slot 0 cached Walker A unit_ref privately in g_rt");

    /* Recycle slot 0 via EcpClearWalkerSlots + new spawn of Walker B (EXO-49 S2c AT-ST) while stale Walker A still exists! */
    EcpClearWalkerSlots();
    RegisterMockEntityDescriptor(10u, kEcpWalkerResources[1], 0x200002u, g_walker_unit_b.ref, 0x92u, 1u);
    HfSpawnEvent sp_b = {{sizeof(sp_b), HF_ON_SPAWN, 2}, 0x200002u, 0x92u, kEcpWalkerResources[1], 1u};
    g_sub_spawn((HfMod*)&g_mock_mod_obj, &sp_b, NULL);
    g_diver_unit.graph.link_parent = g_walker_unit_b.graph.world_poses;
    g_rt.walker_ref = 0u; /* Force Tier-1 lookup from slot 0 */
    g_set_pose_calls = 0;

    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1 && g_rt.active_profile == ECP_PROFILE_WALKER_ATST_SCALED &&
               g_rt.walker_slot_cache[0].unit_ref == g_walker_unit_b.ref,
               "H2: slot 0 generation bump invalidated stale Walker A ref and resolved Walker B cleanly");

    /* Same-entity re-spawn update on 0x200002 -> bumps generation & refreshes unit_ref! */
    g_walker_unit_b.ref = 0x400021u;
    RegisterMockEntityDescriptor(10u, kEcpWalkerResources[1], 0x200002u, g_walker_unit_b.ref, 0x93u, 1u);
    HfSpawnEvent sp_b2 = {{sizeof(sp_b2), HF_ON_SPAWN, 3}, 0x200002u, 0x93u, kEcpWalkerResources[1], 1u};
    g_sub_spawn((HfMod*)&g_mock_mod_obj, &sp_b2, NULL);
    g_rt.walker_ref = 0u;
    g_set_pose_calls = 0;

    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1 && g_rt.walker_slot_cache[0].unit_ref == 0x400021u,
               "H2: same-entity re-spawn bumped generation and refreshed unit_ref");

    /* 3. H1 + H2 Multi-Threaded Stress Test: concurrent state/mission-end/spawn churn vs render-thread EcpStepDetour. */
    ResetHarnessScene();
    g_mutate_cam_pose_in_place = 1;
    InterlockedExchange(&g_churn_stop, 0);
    InterlockedExchange(&g_invalid_pose_calls, 0);
    HANDLE worker = CreateThread(NULL, 0, StateAndSpawnChurnThread, NULL, 0, NULL);
    TEST_CHECK(worker != NULL, "spawned concurrent H1/H2 churn thread");
    for (uint32_t f = 0; f < 2000u; f++) {
        EcpStepDetour(NULL);
    }
    InterlockedExchange(&g_churn_stop, 1);
    WaitForSingleObject(worker, 5000);
    CloseHandle(worker);
    TEST_CHECK(InterlockedCompareExchange(&g_invalid_pose_calls, 0, 0) == 0,
        "H1/H2: 0 invalid/zeroed cam_ref or base_pose writes across 2,000 concurrent state/teardown/spawn transitions");
}

static uint32_t g_fake_sub_calls = 0;
static uint64_t FakeOrigSub(void* a, void* b, void* c, uint64_t d, void* e)
{
    (void)a; (void)b; (void)c; (void)d; (void)e;
    g_fake_sub_calls++;
    return 0xCAFEBABEULL;
}

static void test_proton_fallback_substep_caller_filter(void)
{
    ResetHarnessScene();
    g_origSubStep = FakeOrigSub;
    g_fake_sub_calls = 0;
    g_set_pose_calls = 0;
    /* Non-matching caller (e.g. exe+0x68922A) -> delegates to g_origSubStep WITHOUT applying camera pullback! */
    uint64_t r1 = EcpSubStepDetourWithCaller((void*)1, (void*)2, (void*)3, 4ULL, (void*)5, g_exeBase + 0x68922Au);
    TEST_CHECK(r1 == 0xCAFEBABEULL && g_fake_sub_calls == 1u && g_set_pose_calls == 0,
        "Proton SubStep ignores non-CAMERA_STEP callers");
    /* Matching caller (exe+0x689C00) -> applies camera pullback AND delegates to g_origSubStep! */
    uint64_t r2 = EcpSubStepDetourWithCaller((void*)1, (void*)2, (void*)3, 4ULL, (void*)5, g_exeBase + ECP_EXE_CAMERA_STEP_RET);
    TEST_CHECK(r2 == 0xCAFEBABEULL && g_fake_sub_calls == 2u && g_set_pose_calls == 1,
        "Proton SubStep applies pullback on exact exe+0x689C00 return address");
    g_origSubStep = NULL;
}

static void test_hellforge_05_relocated_4096_entity_manager(void)
{
    ResetHarnessScene();
    g_mock_api.version = 20u;
    TEST_CHECK(hellforge_mod_init(&g_mock_api, (HfMod*)&g_mock_mod_obj) == 0, "SDK 20 handshake succeeds");
    ecp_test_bind_engine_fns(
        (uintptr_t)g_mock_exe_module,
        (uintptr_t)g_mock_game_module,
        MockOrigStep,
        MockSetLocalPose,
        MockUpdateUnit,
        MockLookupUnit,
        MockMainWorld,
        MockRaycast,
        1);

    const size_t arena_size = 0x2000000u;
    uint8_t* combo = (uint8_t*)calloc(1, arena_size);
    TEST_CHECK(combo != NULL, "allocated relocated 4,096-record EntityManager slab");
    memcpy(combo, g_mock_entity_mgr, sizeof(g_mock_entity_mgr));
    int32_t off1 = 0x1200000; /* +18 MB, exact multiple of 24 & 8 */
    uint8_t* reloc_recs = combo + (size_t)off1;
    int32_t off8 = off1 / 8;
    uint32_t cap = 4096u;

    uint8_t s_rec8[7] = {0x48u, 0x8Du, 0x80u, 0, 0, 0, 0};
    uint8_t s_rec1[7] = {0x49u, 0x8Du, 0x85u, 0, 0, 0, 0};
    uint8_t s_cnt1[7] = {0x8Bu, 0xD0u, 0xBAu, 0, 0, 0, 0};
    uint8_t s_cnt2[7] = {0xF3u, 0x00u, 0x3Du, 0, 0, 0, 0};
    memcpy(s_rec8 + 3u, &off8, 4u);
    memcpy(s_rec1 + 3u, &off1, 4u);
    memcpy(s_cnt1 + 3u, &cap, 4u);
    memcpy(s_cnt2 + 3u, &cap, 4u);
    memcpy(g_mock_game_module + CD_EM_SITE_REC8_RVA, s_rec8, 7u);
    memcpy(g_mock_game_module + CD_EM_SITE_REC1_RVA, s_rec1, 7u);
    memcpy(g_mock_game_module + CD_EM_SITE_CNT1_RVA, s_cnt1, 7u);
    memcpy(g_mock_game_module + CD_EM_SITE_CNT2_RVA, s_cnt2, 7u);
    g_emLayoutResolved = 0;

    const uint32_t kSlot = 3500u;
    const uint32_t kNet = 0x79u;
    const uint32_t kEnt = 0x200079u;
    EcpEntityDescriptor want = {kEcpWalkerResources[0], kEnt, 0x400010u, kNet, 1u};
    memcpy(reloc_recs + (size_t)kSlot * 24u, &want, sizeof(want));

    memset(combo + ECP_EM_NETWORK_MAP, 0, 20u);
    memset(combo + ECP_EM_ENTITY_MAP, 0, 20u);
    uintptr_t netPtr = (uintptr_t)g_mock_em_net_buckets;
    uintptr_t entPtr = (uintptr_t)g_mock_em_ent_buckets;
    uint32_t bCap = 64u, bEmpty = 0xFFFFFFFFu, bMult = 1u;
    memcpy(combo + ECP_EM_NETWORK_MAP + 0u, &netPtr, 8u);
    memcpy(combo + ECP_EM_NETWORK_MAP + 8u, &bCap, 4u);
    memcpy(combo + ECP_EM_NETWORK_MAP + 12u, &bEmpty, 4u);
    memcpy(combo + ECP_EM_NETWORK_MAP + 16u, &bMult, 4u);
    memcpy(combo + ECP_EM_ENTITY_MAP + 0u, &entPtr, 8u);
    memcpy(combo + ECP_EM_ENTITY_MAP + 8u, &bCap, 4u);
    memcpy(combo + ECP_EM_ENTITY_MAP + 12u, &bEmpty, 4u);
    memcpy(combo + ECP_EM_ENTITY_MAP + 16u, &bMult, 4u);

    memset(g_mock_em_net_buckets, 0xFF, sizeof(g_mock_em_net_buckets));
    memset(g_mock_em_ent_buckets, 0xFF, sizeof(g_mock_em_ent_buckets));
    memcpy(g_mock_em_net_buckets + (kNet & 63u) * 8u + 0u, &kNet, 4u);
    memcpy(g_mock_em_net_buckets + (kNet & 63u) * 8u + 4u, &kSlot, 4u);
    memcpy(g_mock_em_ent_buckets + (kEnt & 63u) * 8u + 0u, &kEnt, 4u);
    memcpy(g_mock_em_ent_buckets + (kEnt & 63u) * 8u + 4u, &kSlot, 4u);

    EcpEntityDescriptor gotNet = {0}, gotEnt = {0};
    TEST_CHECK(EcpReadDescriptorByNetwork((uintptr_t)combo, kNet, &gotNet) == 1 && gotNet.entity == kEnt,
               "EcpReadDescriptorByNetwork resolves relocated slot 3,500 (> 2,048)");
    TEST_CHECK(EcpReadDescriptorByEntity((uintptr_t)combo, kEnt, &gotEnt) == 1 && gotEnt.resource == kEcpWalkerResources[0],
               "EcpReadDescriptorByEntity resolves relocated slot 3,500 (> 2,048)");

    memset(g_mock_game_module + CD_EM_SITE_REC8_RVA, 0, 7u);
    memset(g_mock_game_module + CD_EM_SITE_REC1_RVA, 0, 7u);
    memset(g_mock_game_module + CD_EM_SITE_CNT1_RVA, 0, 7u);
    memset(g_mock_game_module + CD_EM_SITE_CNT2_RVA, 0, 7u);
    g_emLayoutResolved = 0;
    free(combo);
}

static int g_mock_peer_fp_active = 0;
static int MockPeerIsFpActive(void) { return g_mock_peer_fp_active; }

static int ProbeHud(void)
{
    if (g_loader.refs != 1) ++g_loader.errors;
    ++g_loader.calls;
    return 1;
}

static int ProbeShuttle(uint32_t entity, float* elapsed, float* duration, float* spin)
{
    *elapsed = 3;
    *duration = 8;
    *spin = -1;
    return entity == 963u && ProbeHud();
}

static void test_peer_module_lifetime(void)
{
    for (int shuttle = 0; shuttle < 2; ++shuttle) {
        ResetHarnessScene();
        g_loader.dll = shuttle ? "heavy_seaf_presence.dll" : "titanfall_walker_hud.dll";
        g_loader.symbol = shuttle ? "hellforge_hsp_query_crashing_shuttle" : "hellforge_tfh_is_first_person_active";
        FARPROC proc = shuttle ? (FARPROC)(uintptr_t)ProbeShuttle : (FARPROC)(uintptr_t)ProbeHud;
        float elapsed = 0, duration = 0, spin = 0;
        int present = 0;
        for (int step = 0; step < 6; ++step) {
            g_loader.missing = step == 0;
            g_loader.proc = step == 2 ? NULL : proc;
            g_loader.end_on_lookup = step == 4;
            int result = shuttle ? EcpQueryCrashingShuttle(963, &elapsed, &duration, &spin, &present)
                                 : EcpIsPeerFirstPersonActive();
            TEST_CHECK(result == (step == 1 || step == 3), "call only a current export before session end");
            if (shuttle) TEST_CHECK(present == result, "only an available and queried export is present");
            TEST_CHECK(!g_loader.refs && !g_loader.errors, "correct DLL held for lookup and call, then released");
        }
        TEST_CHECK(g_loader.attempts == 5 && g_loader.lookups == 4 && g_loader.releases == 4 &&
                   g_loader.calls == 2, "balanced references through missing DLL, reload and mid-lookup teardown");
        if (shuttle) TEST_CHECK(elapsed == 3 && duration == 8 && spin == -1, "forward crash data");
        g_testPeerIsFpOverride = ProbeHud;
        g_testPeerQueryCrashingShuttleOverride = ProbeShuttle;
        TEST_CHECK(!EcpIsPeerFirstPersonActive() && !EcpQueryCrashingShuttle(963, &elapsed, &duration, &spin, &present) &&
                   g_loader.calls == 2, "session end also blocks test overrides");
    }
}

static void test_peer_titanfall_1p_coordination_and_base_pose_handoff(void)
{
    ResetHarnessScene();
    g_mutate_cam_pose_in_place = 1;
    g_mock_peer_fp_active = 0;
    g_testPeerIsFpOverride = MockPeerIsFpActive;

    /* Frame 1 (3P): Ecp pulls camera back from (0, -2.0, 1.7) to (0, -2.25, 1.64). */
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1 && g_rt.has_last_written == 1, "3P pullback active before peer 1P");
    TEST_NEAR(g_cam_unit.local_poses[0][10], -2.0f - g_opts.lego_pullback_distance, 1e-4f, "3P pulled-back Y");

    /* Peer Tfh (-20) peeks pre-pullback base_pose without clearing Ecp ownership while staying in 3P. */
    float peeked[16];
    memset(peeked, 0, sizeof(peeked));
    TEST_CHECK(hellforge_ecp_peek_base_pose(
                   (uintptr_t)g_mock_world, g_cam_unit.ref, g_cam_unit.local_poses[0], peeked) == 1,
               "hellforge_ecp_peek_base_pose recognizes Ecp's written pose");
    TEST_NEAR(peeked[10], -2.0f, 1e-4f, "peeked base_pose Y is exact pre-pullback -2.0m");
    TEST_NEAR(peeked[11], 1.7f, 1e-4f, "peeked base_pose Z is exact pre-pullback 1.7m");
    TEST_CHECK(g_rt.has_last_written == 1, "peek leaves has_last_written intact for paused 3P frames");

    /* W1-R5-08: Scale-only mutation on raw_pose must be rejected by both peek and consume handoff. */
    float scaled_raw[16];
    memcpy(scaled_raw, g_cam_unit.local_poses[0], sizeof(scaled_raw));
    scaled_raw[13] = 2.0f;
    TEST_CHECK(hellforge_ecp_peek_base_pose((uintptr_t)g_mock_world, g_cam_unit.ref, scaled_raw, peeked) == 0,
               "W1-R5-08: hellforge_ecp_peek_base_pose rejects scale-modified camera pose");
    TEST_CHECK(hellforge_ecp_query_base_pose((uintptr_t)g_mock_world, g_cam_unit.ref, scaled_raw, peeked, 1) == 0 &&
                   g_rt.has_last_written == 1,
               "W1-R5-08: hellforge_ecp_query_base_pose consume rejects scale-modified camera pose");

    /* Peer Tfh (-20) toggles 3P -> 1P: consumes Ecp base_pose & writes 1P pose (0, +1.5, 2.85). */
    float consumed[16];
    TEST_CHECK(hellforge_ecp_query_base_pose(
                   (uintptr_t)g_mock_world, g_cam_unit.ref, g_cam_unit.local_poses[0], consumed, 1) == 1,
               "consume succeeds and hands off base_pose");
    TEST_CHECK(g_rt.has_last_written == 0 && g_rt.blend == 0.0f, "consume clears Ecp ownership");
    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, 1.50f, 2.85f);
    g_mock_peer_fp_active = 1;

    /* Paused & live frames while peer 1P is active: Ecp (-10) yields completely without touching local_poses[0]! */
    g_set_pose_calls = 0;
    for (int f = 0; f < 10; f++) {
        EcpStepDetour(NULL);
    }
    TEST_CHECK(g_set_pose_calls == 0 && g_rt.last_bypass == ECP_BYPASS_PEER_FIRST_PERSON,
               "Ecp yields with zero setLocalPose calls while peer 1P is active");
    TEST_NEAR(g_cam_unit.local_poses[0][10], 1.50f, 1e-4f, "peer 1P Y untouched across paused frames");

    /* Peer toggles 1P -> 3P (restoring engine base_pose -2.0, 1.7): Ecp resumes 3P pullback cleanly on next frame. */
    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, -2.0f, 1.7f);
    g_mock_peer_fp_active = 0;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1 && g_rt.has_last_written == 1, "Ecp resumes 3P cleanly after peer exits 1P");
    TEST_NEAR(g_cam_unit.local_poses[0][10], -2.0f - g_opts.lego_pullback_distance, 1e-4f, "resumed 3P Y");

    g_testPeerIsFpOverride = NULL;
    g_mock_peer_fp_active = 0;
}

static void InitMockAtte(unsigned variant, unsigned count)
{
    ResetHarnessScene();
    g_writer_loaded = 0;
    g_opts.lego_enabled = 0;
    g_mutate_cam_pose_in_place = 1;
    g_testTickMsOverride = 10000;
    uint64_t res = kEcpWalkerResources[variant];
    InitMockUnit(&g_walker_unit, 0x400010u, res, 198, 0);
    InitIdentityWorldMatrix(g_walker_unit.world_poses[0], 0, 3, 0);
    g_walker_unit.node_names[13] = ECP_NODE_HASH_ATST_PELVIS;
    InitIdentityWorldMatrix(g_walker_unit.world_poses[13], 0, 2.46f, 2.06f);
    RegisterMockEntityDescriptor(10, res, 77, g_walker_unit.ref, 99, 1);
    HfSpawnEvent spawn = {{sizeof(spawn), HF_ON_SPAWN, 1}, 77, 99, res, 1};
    g_sub_spawn(g_mod, &spawn, NULL);
    g_diver_unit.graph.link_parent = g_walker_unit.graph.world_poses;
    float* cam = g_cam_unit.local_poses[0];
    InitLocalPoseLookingPlusY(cam, 0.75f, -2.5f, 2.4f);
    cam[4] = cam[8] = cosf(0.08f);
    cam[5] = -sinf(0.08f);
    cam[7] = -cam[5];
    InitRenderPose(cam[9], cam[10], cam[11]);
    g_walker_unit.first_child = (uintptr_t)g_weapons;
    for (unsigned i = 0; i < count; ++i) {
        unsigned pin = (2 * variant + i) % 8;
        MockUnit* u = &g_weapons[i];
        InitMockUnit(u, MOCK_WEAPON_REF + i, kEcpWeaponPins[pin].resource, 25, 0);
        u->parent = (uintptr_t)&g_walker_unit;
        u->graph.link_parent = g_walker_unit.graph.world_poses;
        u->graph.topology = (uintptr_t)&u->link_type;
        u->link_type = 2;
        u->next_sibling = i + 1 < count ? (uintptr_t)(u+1) : 0;
        InitLocalPoseLookingPlusY(u->local_poses[0], 0.07f, -0.18f, 0.02f);
        /* r52 patch_34 rolled sockets on the 198-node rig. Exercise both
         * the parent pair and the high-index children of those nodes. */
        int right = pin == 1 || pin == 2 || pin == 4 || pin == 6;
        u->mount = variant == 1 || variant == 2 ? (right ? 82 : 83) : (right ? 171 : 190);
        float* p = g_walker_unit.world_poses[u->mount];
        InitIdentityWorldMatrix(p, (right ? 1.0478f : -1.0477f) * (u->mount > 100 ? 0.9523f : 1),
                                3.0f - 0.4281f, 3.2762f);
        p[0] = p[10] = p[15] = 0;
        p[2] = right ? -1 : 1;
        p[8] = -p[2];
    }
}

static int MockUnreadableNetwork(uintptr_t addr, void* buf, size_t size)
{
    if (addr != (uintptr_t)g_mock_player_mgr + ECP_PLAYERS_NET_OFFSET + 3 * ECP_PLAYERS_NET_STRIDE)
        return MockHfRead(addr, buf, size);
    memset(buf, 0, size);
    return 1;
}

static int CanWriteMockPose(MockUnit* u, uint32_t node)
{
    return EcpCanWriteLocalPose((uintptr_t)u, u->ref, (uintptr_t)&u->graph, u->graph.local_poses, node);
}

static void test_local_pose_write_spans(void)
{
    ResetHarnessScene();
    MockUnit* cam = &g_cam_unit;
    uintptr_t unit = (uintptr_t)cam, graph = (uintptr_t)&cam->graph, locals = cam->graph.local_poses;
    TEST_CHECK(EcpUnitGraph(unit) == unit + 0x60 && CanWriteMockPose(cam, 0), "one-node graph has two dirty bits");
    TEST_CHECK(!CanWriteMockPose(cam, 1) && !CanWriteMockPose(cam, UINT32_MAX) &&
               !EcpCanWriteLocalPose(unit, g_diver_unit.ref, graph, locals, 0) &&
               !EcpCanWriteLocalPose(unit, cam->ref, graph + 8, locals, 0) &&
               !EcpCanWriteLocalPose(unit, cam->ref, graph, locals + 64, 0), "stale owner, graph, buffer or index");
    cam->graph.node_count = ECP_GRAPH_MAX_NODES + 1u;
    TEST_CHECK(!CanWriteMockPose(cam, 0), "corrupt graph size fails closed");
    cam->graph.node_count = 1;
    cam->graph.local_poses = UINTPTR_MAX - 31;
    TEST_CHECK(!CanWriteMockPose(cam, 0), "reject a wrapping pose span");
    cam->graph.local_poses = locals;

    SYSTEM_INFO sys;
    GetSystemInfo(&sys);
    size_t page = sys.dwPageSize;
    uint8_t* pages = VirtualAlloc(NULL, 2 * page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    TEST_CHECK(pages, "allocate two private pages");
    uint8_t* edge = pages + page;
    memcpy(edge - 32, (void*)locals, 64);
    memcpy(edge + 64, (void*)locals, 64);
    DWORD old;
    TEST_CHECK(VirtualProtect(edge, page, PAGE_READONLY, &old), "protect the second page");
    for (int i = 0; i < 5; ++i) {
        InitMockGraph(&cam->graph, 1);
        cam->graph.local_poses = locals;
        switch (i) {
            case 0: cam->graph.local_poses = (uintptr_t)(edge + 64); break;
            case 1: cam->graph.local_poses = (uintptr_t)(edge - 32); break;
            case 2: cam->graph.dirty_words = 0; break;
            case 3: cam->graph.dirty_words = (uintptr_t)edge; break;
            case 4: cam->graph.dirty_num_bits = 1; break;
        }
        TEST_CHECK(!CanWriteMockPose(cam, 0), "reject read-only or split pose, null/read-only words or missing bit 1");
        EcpStepDetour(NULL);
        TEST_CHECK(!g_set_pose_calls && !g_invalid_pose_calls && !g_update_unit_calls && !g_rt.applied_frames &&
                   !g_rt.has_last_written && g_rt.last_bypass == ECP_BYPASS_CAM_POSE_INVALID,
                   "invalid storage cannot invoke the setter, update the unit or claim a camera write");
    }
    InitMockGraph(&cam->graph, 1);
    cam->graph.local_poses = locals;
    SetLastError(0xBADCAFEu);
    cam->graph.dirty_words = UINTPTR_MAX - 4096u;
    TEST_CHECK(!CanWriteMockPose(cam, 0) && GetLastError() == 0xBADCAFEu, "failed VirtualQuery preserves LastError");
    cam->graph.dirty_words = (uintptr_t)cam->graph.dirty_storage;
    TEST_CHECK(CanWriteMockPose(cam, 0) && GetLastError() == 0xBADCAFEu, "successful queries preserve LastError");
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1 && g_update_unit_calls == 1 && cam->graph.dirty_storage[0] == 3,
               "camera recovers and marks bits 0 and 1");

    InitMockAtte(1, 1);
    float camera[16], weapon[16];
    memcpy(camera, cam->local_poses[0], sizeof(camera));
    memcpy(weapon, g_weapons[0].local_poses[0], sizeof(weapon));
    EcpStepDetour(NULL);
    cam->graph.dirty_words = (uintptr_t)edge;
    g_weapons[0].graph.dirty_words = (uintptr_t)(edge + sizeof(uint32_t));
    InterlockedExchange(&g_userToggledOff, 1);
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.has_last_written && g_rt.weapon_count == 1 && g_update_unit_calls == 2 &&
               memcmp(camera, cam->local_poses[0], sizeof(camera)) && memcmp(weapon, g_weapons[0].local_poses[0], sizeof(weapon)),
               "read-only dirty words defer both restores without losing the held poses");
    TEST_CHECK(VirtualProtect(edge, page, PAGE_READWRITE, &old), "make the same dirty words writable");
    EcpStepDetour(NULL);
    TEST_CHECK(!g_rt.has_last_written && !g_rt.weapon_count && g_set_pose_calls == 2 && g_weapon_calls == 2 &&
               g_update_unit_calls == 4 && !memcmp(camera, cam->local_poses[0], sizeof(camera)) &&
               !memcmp(weapon, g_weapons[0].local_poses[0], sizeof(weapon)),
               "next writable frame restores the exact camera and weapon bases and releases both");
    TEST_CHECK(VirtualProtect(edge, page, PAGE_READONLY, &old), "restore read-only boundary for wing checks");

    InitMockLambda(0);
    MockUnit* ship = &g_shuttle_unit;
    ship->graph.dirty_words = (uintptr_t)(edge - sizeof(uint32_t));
    TEST_CHECK(CanWriteMockPose(ship, 30) && !CanWriteMockPose(ship, 31) && !CanWriteMockPose(ship, ECP_LAMBDA_STBD),
               "node 31 needs bit 32 and a writable second word, wings need word 4");
    LambdaFrame(0, 0, 36, 10);
    TEST_CHECK(VirtualProtect(edge, page, PAGE_READWRITE, &old) && VirtualProtect(pages, page, PAGE_READONLY, &old),
               "protect the first word instead");
    TEST_CHECK(!CanWriteMockPose(ship, ECP_LAMBDA_PORT), "bit zero must also be writable for nonzero nodes");
    LambdaFrame(0, 0, 36, 10);
    TEST_CHECK(VirtualProtect(pages, page, PAGE_READWRITE | PAGE_GUARD, &old) &&
               !CanWriteMockPose(ship, ECP_LAMBDA_STBD), "reject guarded dirty words without touching them");
    TEST_CHECK(VirtualFree(pages, page, MEM_DECOMMIT) && !CanWriteMockPose(ship, 0), "reject uncommitted words");
    TEST_CHECK(VirtualFree(pages, 0, MEM_RELEASE), "release test pages");
    ship->graph.dirty_words = (uintptr_t)ship->graph.dirty_storage;
    ship->graph.dirty_storage[4] = 0xDEADB2EFu;
    ship->graph.dirty_num_bits = 140u; /* 4 words (128 bits): valid for node 126, insufficient for wing nodes 137/138! */
    TEST_CHECK(CanWriteMockPose(ship, 126) && !CanWriteMockPose(ship, ECP_LAMBDA_PORT) && !CanWriteMockPose(ship, ECP_LAMBDA_STBD),
               "W1-R6-01: word-granular (dirty.num_bits >> 5) > ((node + 1) >> 5) rejects 140-bit 4-word bitset for node 137/138");
    LambdaFrame(0, 0, 36, 10);
    TEST_CHECK(!g_wing_calls && !g_update_unit_calls && !g_invalid_pose_calls && ship->graph.dirty_storage[4] == 0xDEADB2EFu,
               "W1-R6-01: 140-bit short bitset makes zero wing calls and leaves adjacent word 4 canary untouched");
    ship->graph.dirty_storage[4] = 0u;
    ship->graph.dirty_num_bits = 160u; /* (139 + 32) & ~31 = 160 (5 words) */
    LambdaFrame(0, 0, 36, 10);
    TEST_CHECK(g_wing_calls == 2 && g_update_unit_calls == 1 && ship->graph.dirty_storage[0] == 1 &&
               ship->graph.dirty_storage[4] == ((1u << 10) | (1u << 11)), "both hinges mark bits 0, 138 and 139");
}

static void test_pose_write_revalidation(void)
{
    InitMockAtte(1, 1);
    g_weapons[0].graph.dirty_words = 0;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1 && !g_weapon_calls && !g_weapon_updates && !g_rt.weapon_count &&
               !g_invalid_pose_calls, "unwritable weapon cannot claim convergence");
    InitMockGraph(&g_weapons[0].graph, 25);
    EcpStepDetour(NULL);
    TEST_CHECK(g_weapon_calls == 1 && g_weapon_updates == 1 && g_rt.weapon_count, "weapon storage recovered");
    g_cam_unit.graph.dirty_num_bits = g_weapons[0].graph.dirty_num_bits = 1;
    InterlockedExchange(&g_userToggledOff, 1);
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 2 && g_weapon_calls == 1 && g_update_unit_calls == 3 && !g_invalid_pose_calls,
               "camera and weapon restoration both recheck dirty storage");
    g_cam_unit.local_poses[0][9] += 1;
    g_weapons[0].local_poses[0][9] += 1;
    InitMockGraph(&g_cam_unit.graph, 1);
    InitMockGraph(&g_weapons[0].graph, 25);
    EcpStepDetour(NULL);
    TEST_CHECK(!g_rt.has_last_written && !g_rt.weapon_count && g_update_unit_calls == 3,
               "new engine poses cancel pending restores before retry");

    /* W1-R6-06: Transient EcpRead failure on live pose buffers during deferred restore retains ownership
     * and restores cleanly on the next readable frame. */
    InitMockAtte(1, 1);
    float orig_cam_base[16], orig_wep_base[16];
    memcpy(orig_cam_base, g_cam_unit.local_poses[0], sizeof(orig_cam_base));
    memcpy(orig_wep_base, g_weapons[0].local_poses[0], sizeof(orig_wep_base));
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.has_last_written && g_rt.weapon_count == 1u, "camera and weapon converged");
    g_fail_hf_read_addr_a = (uintptr_t)g_cam_unit.local_poses[0];
    g_fail_hf_read_addr_b = (uintptr_t)g_weapons[0].local_poses[0];
    InterlockedExchange(&g_userToggledOff, 1);
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.has_last_written && g_rt.weapon_count == 1u &&
               memcmp(orig_cam_base, g_cam_unit.local_poses[0], sizeof(orig_cam_base)) != 0 &&
               memcmp(orig_wep_base, g_weapons[0].local_poses[0], sizeof(orig_wep_base)) != 0,
               "W1-R6-06: transient EcpRead failure on live poses retains camera and weapon restore ownership");
    g_fail_hf_read_addr_a = g_fail_hf_read_addr_b = 0u;
    EcpStepDetour(NULL);
    TEST_CHECK(!g_rt.has_last_written && !g_rt.weapon_count &&
               !memcmp(orig_cam_base, g_cam_unit.local_poses[0], sizeof(orig_cam_base)) &&
               !memcmp(orig_wep_base, g_weapons[0].local_poses[0], sizeof(orig_wep_base)),
               "W1-R6-06: next readable frame completes deferred camera and weapon restores");

    /* Transient weapon ownership / graph-header read failures retain restore ownership,
     * while confirmed replacement values drop the stale weapon slot. */
    {
        const uintptr_t transient_addrs[4] = {
            (uintptr_t)&g_weapons[0] + ECP_UNIT_REF_OFFSET,
            (uintptr_t)&g_weapons[0] + ECP_UNIT_RES_PTR_OFFSET,
            (uintptr_t)&g_weapons[0].resource_storage,
            (uintptr_t)&g_weapons[0].graph + ECP_GRAPH_NODE_COUNT
        };
        for (unsigned ti = 0; ti < 4u; ++ti) {
            InitMockAtte(1, 1);
            memcpy(orig_wep_base, g_weapons[0].local_poses[0], sizeof(orig_wep_base));
            EcpStepDetour(NULL);
            TEST_CHECK(g_rt.weapon_count == 1u, "weapon converged before transient ownership/header fault");
            g_fail_hf_read_addr_a = transient_addrs[ti];
            InterlockedExchange(&g_userToggledOff, 1);
            EcpStepDetour(NULL);
            TEST_CHECK(g_rt.weapon_count == 1u &&
                       memcmp(orig_wep_base, g_weapons[0].local_poses[0], sizeof(orig_wep_base)) != 0,
                       "transient unit/resource/graph-header read failure retains pending weapon restore slot");
            g_fail_hf_read_addr_a = 0u;
            EcpStepDetour(NULL);
            TEST_CHECK(g_rt.weapon_count == 0u &&
                       !memcmp(orig_wep_base, g_weapons[0].local_poses[0], sizeof(orig_wep_base)),
                       "next readable frame restores weapon base pose after transient ownership/header fault");
        }
        InitMockAtte(1, 1);
        EcpStepDetour(NULL);
        g_weapons[0].resource_storage ^= 0xFFULL; /* confirmed replacement resource */
        float replaced_pose[16];
        memcpy(replaced_pose, g_weapons[0].local_poses[0], sizeof(replaced_pose));
        InterlockedExchange(&g_userToggledOff, 1);
        EcpStepDetour(NULL);
        TEST_CHECK(g_rt.weapon_count == 0u &&
                   !memcmp(replaced_pose, g_weapons[0].local_poses[0], sizeof(replaced_pose)),
                   "confirmed non-matching weapon ownership drops the stale slot without touching replacement pose");
    }

    /* W1-R7-05: Active EcpApplyFrame cam_read_failed path (unit vtable, graph+LOCAL_POSES, or local_poses)
     * after a blocked viewport switch retains g_rt.has_last_written and g_rt.cam_ref until restored. */
    for (int stage = 0; stage < 3; ++stage) {
        ResetHarnessScene();
        g_mutate_cam_pose_in_place = 1;
        InitMockUnit(&g_drop_cam_unit, 0x00400AE0u, 0x1111ULL, 1, 1);
        InitLocalPoseLookingPlusY(g_drop_cam_unit.local_poses[0], 0.0f, 0.0f, 120.0f);
        g_mock_unit_list[g_mock_unit_count++] = (uintptr_t)&g_drop_cam_unit;
        memcpy(g_mock_world + ECP_WORLD_UNITS_COUNT, &g_mock_unit_count, 4);

        float saved_cam_base[16];
        memcpy(saved_cam_base, g_cam_unit.local_poses[0], sizeof(saved_cam_base));
        EcpStepDetour(NULL);
        TEST_CHECK(g_rt.has_last_written && g_rt.cam_ref == g_cam_unit.ref, "initial camera displaced");

        /* Switch viewport to distant drop camera while old camera's dirty_words is unwritable -> cam_restore_deferred */
        g_viewport = &g_drop_cam_unit;
        g_cam_unit.graph.dirty_words = 0u;
        EcpStepDetour(NULL);
        TEST_CHECK(g_rt.has_last_written && g_rt.cam_ref == g_cam_unit.ref, "viewport switch deferred camera restore");

        /* Transient read failure at EcpApplyFrame entry must NOT drop has_last_written or cam_ref! */
        if (stage == 0) g_fail_hf_read_addr_a = (uintptr_t)&g_cam_unit;
        else if (stage == 1) g_fail_hf_read_addr_a = (uintptr_t)&g_cam_unit.graph + ECP_GRAPH_LOCAL_POSES;
        else g_fail_hf_read_addr_a = (uintptr_t)g_cam_unit.local_poses[0];
        EcpStepDetour(NULL);
        TEST_CHECK(g_rt.has_last_written && g_rt.cam_ref == g_cam_unit.ref &&
                   memcmp(saved_cam_base, g_cam_unit.local_poses[0], sizeof(saved_cam_base)) != 0,
                   "W1-R7-05: cam_read_failed preserves deferred camera restore state");

        /* Restore reads and dirty storage -> deferred restore succeeds, switches to drop cam, clears has_last_written! */
        g_fail_hf_read_addr_a = 0u;
        InitMockGraph(&g_cam_unit.graph, 1);
        EcpStepDetour(NULL);
        g_viewport = &g_cam_unit;
        TEST_CHECK(!g_rt.has_last_written && g_rt.cam_ref == 0x00400AE0u &&
                   !memcmp(saved_cam_base, g_cam_unit.local_poses[0], sizeof(saved_cam_base)),
                   "W1-R7-05: recovered reads restore exact saved base_pose after cam_read_failed");
    }

    for (int axis = 12; axis <= 14; ++axis) {
        ResetHarnessScene();
        g_mutate_cam_pose_in_place = 1;
        EcpStepDetour(NULL);
        g_cam_unit.graph.dirty_words = 0;
        InterlockedExchange(&g_userToggledOff, 1);
        EcpStepDetour(NULL);
        TEST_CHECK(g_rt.has_last_written && g_set_pose_calls == 1, "blocked camera restore stays pending");
        float scaled[16];
        g_cam_unit.local_poses[0][axis] = 1.000001f;
        memcpy(scaled, g_cam_unit.local_poses[0], sizeof(scaled));
        InitMockGraph(&g_cam_unit.graph, 1);
        EcpStepDetour(NULL);
        TEST_CHECK(!g_rt.has_last_written && g_set_pose_calls == 1 && g_update_unit_calls == 1 &&
                   !memcmp(scaled, g_cam_unit.local_poses[0], sizeof(scaled)),
                   "scale-only engine update cancels deferred camera restore without a write");
    }

    g_crash_entity = InitMockLambda(1).entity;
    g_testPeerQueryCrashingShuttleOverride = MockQueryCrashingShuttle;
    g_peer_duration = 2;
    g_peer_elapsed = 1;
    g_peer_spin = 1;
    EcpLanding* s = &g_rt.landings[0];
    MockUnit* ship = &g_shuttle_unit;
    float base[16];
    memcpy(base, ship->local_poses[0], sizeof(base));
    ship->graph.dirty_words = 0;
    LambdaFrame(0, 0, 32, 100);
    TEST_CHECK(!g_crash_root_calls && !s->have_base_root_rot && !g_invalid_pose_calls,
               "rejected crash write owns no rotation");
    InitMockGraph(&ship->graph, ECP_LAMBDA_NODES);
    LambdaFrame(0, 0, 30, 100);
    TEST_CHECK(g_crash_root_calls == 1 && s->have_base_root_rot, "writable root receives the peer pose");
    g_crash_entity = 0;
    ship->graph.dirty_words = 0;
    LambdaFrame(0, 0, 28, 100);
    TEST_CHECK(!s->crashing_latched && g_crash_root_calls == 1 && !g_invalid_pose_calls,
               "authoritative withdrawal stops the dive even when restoration is unsafe");
    InitMockGraph(&ship->graph, ECP_LAMBDA_NODES);
    LambdaFrame(0, 0, 26, 100);
    TEST_CHECK(g_crash_root_calls == 2 && !s->have_base_root_rot && !memcmp(base, ship->local_poses[0], sizeof(base)),
               "restore a still-held root once its storage is writable again");
}

static void test_sparse_local_slot_zero_network(void)
{
    InitMockAtte(0, 1);
    ConfigureCoopPlayers(4, 3, ECP_PLAYER_LIFE_SPAWNED, 100, ECP_HM_LIFE_ALIVE);
    uint32_t count = 1, net = 0;
    memcpy(g_mock_player_mgr + ECP_PLAYERS_COUNT_OFFSET, &count, sizeof(count));
    for (unsigned i = 0; i < 3; ++i)
        memset(g_mock_player_mgr + ECP_PLAYERS_PEER_OFFSET + i * ECP_PLAYERS_SLOT_STRIDE, 0, sizeof(uint64_t));
    uint8_t* network = g_mock_player_mgr + ECP_PLAYERS_NET_OFFSET + 3 * ECP_PLAYERS_NET_STRIDE;
    memcpy(network, &net, sizeof(net));
    RegisterMockEntityDescriptor(5, ECP_RES_HELLDIVER_AVATAR, g_mock_net_to_entity_id, g_diver_unit.ref, net, 1);
    RegisterMockEntityDescriptor(10, kEcpWalkerResources[0], 77, g_walker_unit.ref, 99, 1);
    g_mock_api.entity_of_network = NULL;
    EcpEntityDescriptor d;
    TEST_CHECK(EcpReadDescriptorByNetwork((uintptr_t)g_mock_entity_mgr, 0, &d) && d.reference == g_diver_unit.ref,
               "network key zero resolves through the map without an SDK fallback");
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.avatar_authoritative && g_rt.avatar_unit == (uintptr_t)&g_diver_unit &&
               g_rt.weapon_count == 1 && g_weapon_calls == 1, "live pilot in slot 3 with count 1 and network ID 0");
    memset(g_mock_local_user + ECP_LOCALUSER_PEER_OFFSET, 0, sizeof(uint64_t));
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.avatar_authoritative && g_weapon_calls == 2, "sparse local flag also identifies the pilot");
    g_mock_api.read = MockUnreadableNetwork;
    EcpStepDetour(NULL);
    TEST_CHECK(!g_rt.avatar_authoritative && !g_rt.weapon_count && g_weapon_calls == 3 &&
               g_rt.last_bypass == ECP_BYPASS_PLAYER_NOT_ALIVE, "failed read cannot supply a valid zero network ID");
    g_mock_api.read = MockHfRead;
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.avatar_authoritative && g_weapon_calls == 4, "successful zero read restores pilot authority");
    memset(g_mock_hm_records + 2 * ECP_HM_RECORD_STRIDE + ECP_HM_HEALTH_OFFSET, 0, sizeof(int32_t));
    EcpStepDetour(NULL);
    TEST_CHECK(!g_rt.avatar_authoritative && !g_rt.weapon_count && g_weapon_calls == 5 &&
               g_rt.last_bypass == ECP_BYPASS_PLAYER_NOT_ALIVE, "zero ID still requires a living pilot");

    const uint32_t invalid[] = {ECP_NET_ID_NONE, ECP_NET_ID_NONE + 1, 0xFFFFu, UINT32_MAX};
    for (unsigned i = 0; i < sizeof(invalid)/sizeof(*invalid); ++i) {
        ResetHarnessScene();
        memcpy(g_mock_player_mgr + ECP_PLAYERS_NET_OFFSET + 2 * ECP_PLAYERS_NET_STRIDE, &invalid[i], sizeof(net));
        uint32_t saved = g_mock_net_to_entity_key;
        g_mock_net_to_entity_key = invalid[i]; /* Even a matching SDK result cannot rescue an invalid ID. */
        EcpStepDetour(NULL);
        g_mock_net_to_entity_key = saved;
        TEST_CHECK(!g_rt.avatar_authoritative && !g_set_pose_calls &&
                   g_rt.last_bypass == ECP_BYPASS_PLAYER_NOT_ALIVE, "reject sentinel and out-of-range IDs");
    }
}

static void test_weapon_pilot_authority(void)
{
    InitMockAtte(0, 1);
    float base[16], target[3];
    memcpy(base, g_weapons[0].local_poses[0], sizeof(base));
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.avatar_authoritative && g_rt.weapon_count == 1 && g_weapon_calls == 1, "live local pilot");
    uint8_t* em_global = g_mock_game_module + ECP_GAME_ENTITIES_GLOBAL;
    memset(em_global, 0, sizeof(uintptr_t));
    EcpStepDetour(NULL);
    TEST_CHECK(!g_rt.avatar_authoritative && g_rt.active_profile == ECP_PROFILE_WALKER &&
               !g_rt.weapon_count && g_weapon_calls == 2 && !memcmp(g_weapons[0].local_poses[0], base, sizeof(base)),
               "lost descriptor immediately restores live weapons but keeps cached camera");
    EcpStepDetour(NULL);
    TEST_CHECK(g_weapon_calls == 2 && g_ray_count == 4, "cached pilot gets only the camera ray");
    uintptr_t em = (uintptr_t)g_mock_entity_mgr;
    memcpy(em_global, &em, sizeof(em));
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.avatar_authoritative && g_weapon_calls == 3, "fresh descriptor reauthorizes convergence");

    InitMockAtte(0, 1);
    memset(em_global, 0, sizeof(uintptr_t));
    g_diver_unit.graph.link_parent = 0;
    InitMockUnit(&g_teammate_unit, 0x400088u, ECP_RES_HELLDIVER_AVATAR, 107, 0);
    g_teammate_unit.graph.link_parent = g_walker_unit.graph.world_poses;
    g_mock_unit_list[1] = (uintptr_t)&g_teammate_unit;
    g_mock_unit_list[2] = (uintptr_t)&g_walker_unit;
    g_mock_unit_count = 3;
    memcpy(g_mock_world + ECP_WORLD_UNITS_COUNT, &g_mock_unit_count, sizeof(g_mock_unit_count));
    for (int i = 0; i < 4; ++i) EcpStepDetour(NULL);
    TEST_CHECK(g_rt.avatar_unit == (uintptr_t)&g_teammate_unit && g_rt.active_profile == ECP_PROFILE_WALKER &&
               !g_rt.avatar_authoritative && !g_weapon_calls && !g_rt.weapon_count,
               "proximity and cache can frame a nearby seated teammate without steering the guns");
    memcpy(em_global, &em, sizeof(em));
    RegisterMockEntityDescriptor(5, ECP_RES_HELLDIVER_AVATAR, g_mock_net_to_entity_id, g_teammate_unit.ref,
                                 g_mock_net_to_entity_key + 1, 1);
    EcpStepDetour(NULL);
    TEST_CHECK(!g_rt.avatar_authoritative && !g_weapon_calls, "stale SDK entity with foreign network ID rejected");
    g_walker_unit.graph.node_count = ECP_ATST_SCALED_NODES;
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.active_profile == ECP_PROFILE_WALKER_ATST_SCALED && !g_rt.has_target &&
               !hellforge_ecp_atst_aim((uintptr_t)g_mock_world, (uintptr_t)&g_walker_unit, target),
               "fallback camera cannot publish a teammate's AT-ST target");
}

static void test_atte_boarding(void)
{
    for (unsigned variant = 0; variant < 2; ++variant) {
        for (int direct = 0; direct < 2; ++direct) {
            InitMockAtte(variant, 2);
            EcpClearWalkerSlots(); /* Board after reload or a missed spawn. */
            InitMockUnit(&g_walker_unit_b, 0x400020u, kEcpWalkerResources[1-variant], 198, 0);
            InitIdentityWorldMatrix(g_walker_unit_b.world_poses[0], 0, 1, 0);
            EcpBindWalkerUnit((uintptr_t)&g_walker_unit_b, g_walker_unit_b.ref, g_walker_unit_b.resource_storage);
            if (direct) {
                g_diver_unit.parent = (uintptr_t)&g_walker_unit;
            } else {
                g_mock_unit_list[2] = (uintptr_t)&g_walker_unit_b;
                g_mock_unit_list[3] = (uintptr_t)&g_walker_unit;
                g_mock_unit_count = 4;
                memcpy(g_mock_world + ECP_WORLD_UNITS_COUNT, &g_mock_unit_count, 4);
            }
            for (int step = 0; step < 5 && !g_weapon_calls; ++step) EcpStepDetour(NULL);
            TEST_CHECK(g_rt.walker_ref == g_walker_unit.ref && g_weapon_calls == 2,
                       "nearby parked chassis cannot starve the actual mounted walker");
        }
    }
}

static void test_atte_profile_edges(void)
{
    InitMockAtte(0, 2);
    EcpClearWalkerSlots();
    g_walker_unit.resource_storage = 0x058E6DC1D55C0720ULL;
    g_diver_unit.parent = (uintptr_t)&g_walker_unit;
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.active_profile == ECP_PROFILE_WALKER && g_weapon_calls == 2,
               "linked alternate Patriot unit keeps its two pinned guns after a missed spawn");
    g_walker_unit.graph.node_count = 106;
    EcpStepDetour(NULL);
    TEST_CHECK(!g_rt.walker_ref && !g_rt.weapon_count, "alternate Patriot requires full 198-node graph");
    g_walker_unit.graph.node_count = 198;
    g_diver_unit.graph.link_parent = 0;
    EcpStepDetour(NULL);
    TEST_CHECK(!g_rt.walker_ref && !g_rt.weapon_count, "alternate Patriot requires a pilot link");
    InitMockAtte(0, 2);
    g_walker_unit.world_poses[13][14] = 3.8f;
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.active_profile == ECP_PROFILE_WALKER && g_weapon_calls == 2,
               "no Empire writer: raised pelvis on a linked AT-TE still converges");
    TEST_CHECK(LogHistoryContains("nodes=198 weapons=2 resource=0x79E4B3D2DA5E45E3 frame=1"),
               "first sample identifies the exact chassis and both weapons");
    g_testTickMsOverride += 999;
    EcpStepDetour(NULL);
    TEST_CHECK(!LogHistoryContains(" frame=2"), "no log per frame");
    g_testTickMsOverride++;
    EcpStepDetour(NULL);
    TEST_CHECK(LogHistoryContains(" frame=3"), "new live sample after one second");
    g_diver_unit.graph.link_parent = 0;
    g_testTickMsOverride += 1000;
    EcpStepDetour(NULL);
    TEST_CHECK(!LogHistoryContains(" frame=4") && !g_rt.weapon_count, "no convergence proof on foot");
    InitMockAtte(1, 2);
    g_cam_unit.cam.vertical_fov = 0.52f;
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.active_profile == ECP_PROFILE_WALKER && g_weapon_calls == 2,
               "third-person walker zoom retains the mounted Clones reticle");
    g_cam_unit.cam.vertical_fov = 0.40f;
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.last_bypass == ECP_BYPASS_FOV && !g_rt.weapon_count, "sights hand back both guns");
    InitMockAtte(0, 2);
    g_walker_unit.resource_storage = 0xABCDULL;
    g_diver_unit.parent = (uintptr_t)&g_walker_unit;
    EcpStepDetour(NULL);
    TEST_CHECK(!g_weapon_calls && !g_rt.walker_unit, "stale spawn cannot promote a foreign unit");
    InitMockAtte(0, 2);
    g_diver_unit.parent = (uintptr_t)&g_walker_unit;
    g_diver_unit.graph.link_parent = g_garment_unit.graph.world_poses;
    EcpStepDetour(NULL);
    TEST_CHECK(!g_weapon_calls && !g_rt.walker_unit, "a parent pointer alone never proves boarding");
}

static void test_atte_retire_during_aim(void)
{
    for (int kind = 6; kind <= 7; ++kind) {
        InitMockAtte(1, 2);
        g_retire_during_ray = kind;
        EcpStepDetour(NULL);
        TEST_CHECK(!g_weapon_calls && !g_rt.weapon_count, "retired walker cannot authorize a child write");
    }
}

static int g_fault;
static void InvalidateMount(void)
{
    EcpEntityDescriptor* pilot = (EcpEntityDescriptor*)(g_mock_entity_mgr + ECP_EM_DESCRIPTORS + 5 * 24);
    switch (g_fault) {
        case 0: g_diver_unit.graph.link_parent = 0; break;
        case 1: --g_walker_unit.graph.node_count; break;
        case 2: ++g_walker_unit.graph.node_count; break;
        case 3: g_walker_unit.graph.node_count = g_walker_unit.graph.node_count == 106 ? 198 : 106; break;
        case 4: g_walker_unit.resource_storage ^= 1; break;
        case 5: g_walker_unit.ref = 0; break;
        case 6: g_walker_unit.graph.world_poses = 0; break;
        case 7: g_diver_unit.parent = (uintptr_t)&g_walker_unit_b; break;
        case 8: g_diver_unit.resource_storage = 0; break;
        case 9: pilot->reference = 0; break;
        case 10: pilot->flags = 0; break;
        case 11: memset(g_mock_hm_records + 2 * ECP_HM_RECORD_STRIDE + ECP_HM_HEALTH_OFFSET, 0, 4); break;
        case 12: memset(g_mock_player_mgr + ECP_PLAYERS_LIFE_OFFSET + 2 * ECP_PLAYERS_SLOT_STRIDE, 0, 4); break;
        case 13: memset(g_mock_player_mgr + ECP_PLAYERS_NET_OFFSET + 2 * ECP_PLAYERS_NET_STRIDE, 0, 4); break;
        case 14: memset(g_mock_player_mgr + ECP_PLAYERS_PEER_OFFSET + 2 * ECP_PLAYERS_SLOT_STRIDE, 0, 8); break;
        case 15: g_testPeerIsFpOverride = MockPeerIsFpActive; g_mock_peer_fp_active = 1; break;
        case 16: g_cam_unit.cam.vertical_fov = 0.449f; break;
        case 17: g_mock_browse_cam = HF_BROWSE_CAMERA_HELD; break;
        case 18: case 19: case 20: {
            MockUnit* unit = g_fault == 18 ? &g_walker_unit : g_fault == 19 ? &g_diver_unit : &g_cam_unit;
            g_replaced_graph_unit = (uintptr_t)unit;
            g_walker_unit_b.graph = unit->graph;
            g_replaced_graph = (uintptr_t)&g_walker_unit_b.graph;
            break;
        }
        case 21:
            memcpy(g_cam_unit.local_poses[1], g_cam_unit.local_poses[0], 64);
            g_cam_unit.graph.local_poses = (uintptr_t)g_cam_unit.local_poses[1];
            break;
        case 22: g_cam_unit.ref = 0; break;
        case 23: g_cam_unit.local_poses[0][9] += 1; break;
        case 24: g_fail_hf_read_addr_a = (uintptr_t)g_cam_unit.local_poses; break;
        case 25: g_cam_unit.graph.dirty_words = 0; g_diver_unit.graph.link_parent = 0; break;
        case 26: g_mock_player_descs[2][ECP_PLAYERS_LOCAL_FLAG] = 0; break;
        case 27: g_diver_unit.parent = 0; break;
        case 28: {
            uintptr_t other = (uintptr_t)g_mock_player_descs[3];
            g_mock_player_descs[3][ECP_PLAYERS_LOCAL_FLAG] = 1;
            memcpy(g_mock_player_mgr + ECP_PLAYERS_DESC_OFFSET + 2 * sizeof(other), &other, sizeof(other));
            break;
        }
        case 29: memset(g_mock_local_user + ECP_LOCALUSER_PEER_OFFSET, 0, sizeof(uint64_t)); break;
        case 30: pilot->resource = 0; break;
        case 31: pilot->network++; break;
        case 32: pilot->entity++; break;
        case 33: g_diver_unit.ref = 0; break;
        case 34: g_mock_hm_records[2 * ECP_HM_RECORD_STRIDE + ECP_HM_LIFE_OFFSET] = 1; break;
        case 35: g_walker_unit.graph.local_poses = (uintptr_t)g_leg_buffers; break;
        case 36: g_walker_unit.graph.dirty_words = (uintptr_t)g_walker_unit_b.graph.dirty_storage; break;
        case 37: g_walker_unit.graph.dirty_num_bits += 32; break;
        case 38: g_cam_unit.graph.dirty_words = g_walker_unit.graph.dirty_words; break;
        case 39: g_walker_unit.graph.local_poses = g_cam_unit.graph.local_poses; break;
    }
}

static void test_mid_ray_invalidation(void)
{
    for (unsigned rig = 0; rig < 4; ++rig) {
        for (g_fault = 0; g_fault <= 39; ++g_fault) {
            InitMockAtte(rig == 1, 2);
            if (g_fault == 27) g_diver_unit.parent = (uintptr_t)&g_walker_unit;
            if (rig == 2) {
                g_walker_unit.resource_storage = ECP_ALT_PATRIOT;
                g_diver_unit.parent = (uintptr_t)&g_walker_unit;
            }
            if (rig == 3) g_walker_unit.graph.node_count = 106;
            float camera[16], weapons[2][16];
            memcpy(camera, g_cam_unit.local_poses, sizeof(camera));
            for (unsigned i = 0; i < 2; ++i) memcpy(weapons[i], g_weapons[i].local_poses, 64);
            EcpStepDetour(NULL);
            TEST_CHECK(g_rt.has_last_written && g_rt.applied_frames == 1 &&
                       (rig == 3 ? g_rt.has_target : g_rt.weapon_count == 2), "prior frame owns mount");
            g_testTickMsOverride += 1000;
            g_fault_during_ray = InvalidateMount;
            EcpStepDetour(NULL);
            g_mock_peer_fp_active = 0;
            TEST_CHECK(!g_fault_during_ray && !g_rt.has_target && !g_rt.weapon_count &&
                       g_rt.applied_frames == 1 && !LogHistoryContains(" frame=2") &&
                       g_rt.last_bypass != ECP_BYPASS_NONE && g_rt.active_profile == ECP_PROFILE_NONE,
                       "mid-aim invalidation cannot count a frame, publish a sight line or log convergence");
            TEST_CHECK(g_weapon_calls == (rig == 3 ? 0 : 4) && !memcmp(weapons[0], g_weapons[0].local_poses, 64) &&
                       !memcmp(weapons[1], g_weapons[1].local_poses, 64), "both guns restored on invalidated frame");
            if (g_fault == 38 || g_fault == 39) {
                TEST_CHECK(g_set_pose_calls == 1 && !g_rt.has_last_written &&
                           !memcmp(g_cam_unit.local_poses, g_last_set_pose, sizeof(camera)) &&
                           !memcmp(g_walker_unit.graph.dirty_storage, (uint32_t[7]){0}, 7 * sizeof(uint32_t)),
                           "mid-ray alias blocks both camera commit and invalidated-ray restore");
            } else if (g_fault < 20 || g_fault > 25) {
                TEST_CHECK(!g_rt.has_last_written && g_set_pose_calls == 2 &&
                           !memcmp(camera, g_cam_unit.local_poses, sizeof(camera)),
                           "mid-ray dismount restores the exact camera base in the same frame as both guns");
            } else {
                TEST_CHECK(g_set_pose_calls == 1 && g_rt.has_last_written == (g_fault == 24),
                           "never restore changed camera, retain ownership only on transient read failure");
                if (g_fault == 24) {
                    g_fail_hf_read_addr_a = 0;
                    g_diver_unit.graph.link_parent = 0;
                    EcpStepDetour(NULL);
                    TEST_CHECK(!g_rt.has_last_written && !memcmp(camera, g_cam_unit.local_poses, sizeof(camera)),
                               "transient ray read fault restores camera on the first readable frame");
                }
            }
        }
    }
    InitMockAtte(1, 2);
    EcpStepDetour(NULL);
    g_fault = 0;
    g_fault_on_clamp = 1;
    g_fault_during_ray = InvalidateMount;
    EcpStepDetour(NULL);
    TEST_CHECK(!g_rt.has_last_written && !g_rt.weapon_count && g_rt.applied_frames == 1 &&
               g_set_pose_calls == 2 && g_weapon_calls == 4, "wall ray dismount releases both previous writes");
    for (unsigned variant = 0; variant < 2; ++variant) {
        InitMockAtte(variant, 2);
        g_walker_unit.graph.node_count = 197;
        EcpStepDetour(NULL);
        TEST_CHECK(!g_rt.has_last_written && !g_weapon_calls && !g_rt.applied_frames,
                   "reject an already-short EXO chassis at admission");
    }
}

static void test_atte_optics_floor(void)
{
    for (unsigned rig = 0; rig < 3; ++rig) {
        InitMockAtte(rig == 1, 2);
        if (rig == 2) {
            g_walker_unit.resource_storage = ECP_ALT_PATRIOT;
            g_diver_unit.parent = (uintptr_t)&g_walker_unit;
        }
        g_opts.walker_fov_min = 0.35f; /* Also exercise an unsanitized value. */
        g_testPeerIsFpOverride = MockPeerIsFpActive;
        g_cam_unit.cam.vertical_fov = 0.449f;
        EcpStepDetour(NULL);
        TEST_CHECK(!g_set_pose_calls && !g_weapon_calls && g_rt.last_bypass == ECP_BYPASS_FOV, "0.449 rad yields");
        g_cam_unit.cam.vertical_fov = 0.450f;
        EcpStepDetour(NULL);
        TEST_CHECK(g_rt.has_last_written && g_rt.weapon_count == 2, "0.450 rad admits linked third person");
        g_mock_peer_fp_active = 1;
        EcpStepDetour(NULL);
        g_mock_peer_fp_active = 0;
        TEST_CHECK(!g_rt.has_last_written && !g_rt.weapon_count && g_rt.last_bypass == ECP_BYPASS_PEER_FIRST_PERSON,
                   "peer HUD sight transition immediately restores both");
        EcpStepDetour(NULL);
        TEST_CHECK(g_rt.has_last_written && g_rt.weapon_count == 2, "return from peer sight resumes third person");
        g_cam_unit.cam.vertical_fov = 0.449f;
        EcpStepDetour(NULL);
        TEST_CHECK(!g_rt.has_last_written && !g_rt.weapon_count && g_rt.applied_frames == 2,
                   "crossing below the floor releases both without counting an applied frame");
    }
}

static void test_atte_stat_evidence(void)
{
    InitMockAtte(1, 2);
    TEST_CHECK(g_sub_stat != NULL, "local shot listener installed");
    HfStatEvent event = {{sizeof(event), HF_ON_STAT, 1}, HF_STAT_SHOTS, 2, 25, 0, 42, 1,
                         {{kEcpWeaponPins[2].resource, 2, 0}}};
    g_sub_stat(g_mod, &event, NULL);
    TEST_CHECK(!LogHistoryContains("AT-TE shots"), "no attribution before mounting");
    g_cam_unit.cam.vertical_fov = 0.51f;
    EcpStepDetour(NULL);
    TEST_CHECK(LogHistoryContains("frame=1 fov=0.510000 qpc_ns="), "timestamped zoom evidence");
    event.stat = HF_STAT_HITS;
    g_sub_stat(g_mod, &event, NULL);
    event.stat = HF_STAT_SHOTS;
    event.sources[0].added = 0;
    g_sub_stat(g_mod, &event, NULL);
    event.sources[0].added = 2;
    event.sources[0].resource = 1;
    g_sub_stat(g_mod, &event, NULL);
    TEST_CHECK(!LogHistoryContains("AT-TE shots"), "reject unrelated, empty or foreign shot samples");
    event.sources[0].resource = kEcpWeaponPins[2].resource;
    g_sub_stat(g_mod, &event, NULL);
    TEST_CHECK(LogHistoryContains("AT-TE shots walker=0x00400010 source=0xFF9878576A4C543B added=2 qpc_ns="),
               "local shot growth bound to current walker");
    g_dismount_during_ray = 1;
    EcpStepDetour(NULL);
    uint32_t count = g_log_count;
    g_sub_stat(g_mod, &event, NULL);
    TEST_CHECK(g_log_count == count, "no shot credit after mid-ray dismount");
}

/* Seed a valid camera pose even where the alias would normally contain
 * bone/bitset data. During release move the rig under the owned camera,
 * so the unchanged-camera check alone cannot make this test pass. */
static void CheckCameraAlias(unsigned span, unsigned index, int dirty, int restore)
{
    InitMockAtte(1, 1);
    MockSceneGraph *camera = &g_cam_unit.graph, *walker = &g_walker_unit.graph;
    uintptr_t* buffer = span == 0 ? &walker->local_poses : span == 1 ? &walker->world_poses : &walker->dirty_words;
    uintptr_t original = *buffer, storage = (uintptr_t)g_leg_buffers;
    uintptr_t alias = span == 2 ? storage + index * sizeof(uint32_t) : (uintptr_t)g_leg_buffers[index][1];
    float expected[6][33][16];
    memcpy(g_leg_buffers, g_walker_unit.world_poses, sizeof(g_leg_buffers));
    if (!dirty) {
        memcpy((void*)alias, g_cam_unit.local_poses, 64);
        camera->local_poses = alias;
    }
    if (restore) {
        EcpStepDetour(NULL);
        TEST_CHECK(g_rt.has_last_written && g_set_pose_calls == 1, "separate camera applied before alias");
        InterlockedExchange(&g_userToggledOff, 1); /* Before profile selection on the next frame. */
    }
    *buffer = storage;
    if (span == 1) g_diver_unit.graph.link_parent = storage;
    if (dirty) camera->dirty_words = alias;
    memcpy(expected, g_leg_buffers, sizeof(expected));
    g_guard_legs = 1;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == restore && g_rt.has_last_written == restore &&
               g_rt.applied_frames == (unsigned)restore && !g_invalid_pose_calls &&
               !g_chassis_setter_hits && !memcmp(expected, g_leg_buffers, sizeof(expected)),
               "no camera setter or bit writes into a leg, world pose or chassis dirty word");
    if (!restore) {
        TEST_CHECK(g_ray_count == 2 && !g_update_unit_calls && !g_weapon_calls &&
                   g_rt.last_bypass == ECP_BYPASS_CAM_POSE_INVALID, "alias reached the final camera guard");
    } else {
        g_guard_legs = 0;
        *buffer = original;
        camera->dirty_words = (uintptr_t)camera->dirty_storage;
        EcpStepDetour(NULL);
        TEST_CHECK(!g_rt.has_last_written && g_set_pose_calls == 2, "separate camera restore retries once");
    }
}

static void test_atte_chassis_canaries(void)
{
    float expected[6][33][16];
    for (unsigned leg = 0; leg < 6; ++leg)
        for (unsigned i = 0; i < 33; ++i)
            InitLocalPoseLookingPlusY(expected[leg][i], 0.07f, -0.18f, (float)(leg * 33 + i) * 0.0001f);
    for (int kind = 0; kind < 15; ++kind) {
        InitMockAtte(1, 1);
        memcpy(g_leg_buffers, expected, sizeof(expected));
        g_walker_unit.graph.local_poses = (uintptr_t)g_leg_buffers;
        g_guard_legs = 1;
        MockSceneGraph* child = &g_weapons[0].graph;
        uintptr_t locals = (uintptr_t)g_leg_buffers, dirty = g_walker_unit.graph.dirty_words;
        if (kind < 6) child->local_poses = (uintptr_t)g_leg_buffers[kind];
        if (kind == 6) child->dirty_words = dirty + 6 * sizeof(uint32_t);
        if (kind == 7) child->dirty_words = locals + sizeof(expected) - 2;
        if (kind == 8) child->local_poses = dirty;
        if (kind == 9) child->local_poses = locals - 32;
        if (kind == 10) child->dirty_words = dirty - 2;
        if (kind == 11) child->local_poses = UINTPTR_MAX - 32u;
        if (kind == 12) child->dirty_words = UINTPTR_MAX - 2u;
        if (kind == 14) child->dirty_words = dirty;
        EcpStepDetour(NULL);
        if (kind == 13) {
            TEST_CHECK(g_rt.weapon_count == 1 && g_weapon_calls == 1, "separate child admitted before alias");
            child->dirty_words = dirty;
            g_diver_unit.graph.link_parent = 0;
            EcpStepDetour(NULL);
            TEST_CHECK(g_weapon_calls == 1 && g_rt.weapon_count == 1, "aliased dirty pointer blocks restore too");
            child->dirty_words = (uintptr_t)child->dirty_storage;
            EcpStepDetour(NULL);
            TEST_CHECK(g_weapon_calls == 2 && !g_rt.weapon_count, "restore completes once buffers are separate");
        } else {
            TEST_CHECK(!g_weapon_calls && !g_rt.weapon_count && !LogHistoryContains("AT-TE convergence"),
                       "overlap or overflow cannot authorize the weapon setter");
        }
        TEST_CHECK(!g_chassis_setter_hits && !memcmp(expected, g_leg_buffers, sizeof(expected)) &&
                   !memcmp(g_walker_unit.graph.dirty_storage, (uint32_t[7]){0}, 7 * sizeof(uint32_t)),
                   "six leg buffers and every chassis dirty word unchanged throughout");
    }
    for (unsigned span = 0; span < 3; ++span)
        for (unsigned index = 0; index < (span == 2 ? 7u : 6u); ++index)
            for (int dirty = 0; dirty <= 1; ++dirty)
                for (int restore = 0; restore <= 1; ++restore)
                    CheckCameraAlias(span, index, dirty, restore);

    InitMockAtte(1, 1);
    g_walker_unit.graph.local_poses = (uintptr_t)g_leg_buffers;
    EcpStepDetour(NULL);
    g_guard_legs = 1;
    g_cam_unit.graph.dirty_words = (uintptr_t)g_leg_buffers + sizeof(g_leg_buffers) - 2;
    g_walker_unit.graph.local_poses = (uintptr_t)g_walker_unit.local_poses;
    g_diver_unit.graph.link_parent = 0;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1 && !g_chassis_setter_hits && g_rt.has_last_written,
               "a partial overlap with the pre-unlink chassis also blocks camera restoration");
    InitMockAtte(1, 1);
    float transient_cam[16];
    memcpy(transient_cam, g_cam_unit.local_poses, sizeof(transient_cam));
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.has_last_written && g_set_pose_calls == 1, "camera pose applied before transient walker read fault");
    g_fail_hf_read_addr_a = (uintptr_t)&g_walker_unit.graph + ECP_GRAPH_NODE_COUNT;
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.has_last_written && g_set_pose_calls == 1,
               "transient walker-graph read fault during ray invalidation retains pending camera restoration");
    g_fail_hf_read_addr_a = 0;
    g_diver_unit.graph.link_parent = 0;
    EcpStepDetour(NULL);
    TEST_CHECK(!g_rt.has_last_written && g_set_pose_calls == 2 &&
               !memcmp(transient_cam, g_cam_unit.local_poses, sizeof(transient_cam)),
               "camera restoration completes once walker graph becomes readable");
    TEST_CHECK(EcpSeparateSpans(0x10000, 64, 0x10040, 4) && !EcpSeparateSpans(0x10000, 64, 0x1003f, 4),
               "half-open spans admit adjacency and reject one byte of overlap");
}

static void test_atte_convergence(void)
{
    for (unsigned variant = 0; variant < 4; ++variant) {
        InitMockAtte(variant, 2);
        MockUnit chassis = g_walker_unit;
        float original[16];
        memcpy(original, g_weapons[0].local_poses[0], sizeof(original));
        for (int range = 12; range <= 120; range += 9) {
            g_test_target_range = range == 120 ? 0 : (float)range;
            g_ray_ext_hit_enabled = range == 30;
            g_ray_ext_hit_point = ecp_v3(0.75f, -4.2f, 3.4f);
            unsigned before = g_ray_count;
            EcpStepDetour(NULL);
            TEST_CHECK(g_rt.active_profile == ECP_PROFILE_WALKER && g_ray_count == before + 2 &&
                       g_rt.weapon_count == 2 && !g_rt.has_target, "one shared AT-TE ray, no AT-ST handoff");
            EcpVec3 eye, dir;
            TEST_CHECK(ecp_local_pose_valid(g_cam_unit.local_poses[0], &eye, &dir), "final walker view");
            if (range == 30) TEST_CHECK(g_rt.raycast_hits == 1 && eye.y > -4.2f, "wall limited eye point");
            EcpVec3 center = ecp_v3(0, 3, 2.5f);
            TEST_NEAR(ecp_dot(ecp_sub(g_atte_ray_start, center), dir), 6, 1e-5f, "skip hull and dorsal cannon");
            TEST_NEAR(ecp_len(ecp_cross(ecp_sub(g_atte_ray_start, eye), dir)), 0, 1e-5f, "ray starts on crosshair");
            TEST_NEAR(ecp_dot(g_atte_ray_forward, dir), 1, 1e-6f, "match final pitch");
            EcpVec3 target = ecp_add(eye, ecp_scale(dir, ecp_dot(ecp_sub(center, eye), dir) + range));
            for (unsigned i = 0; i < 2; ++i) {
                MockUnit* w = &g_weapons[i];
                const float* p = w->local_poses[0], *parent = g_walker_unit.world_poses[w->mount];
                const float* muzzle = kEcpWeaponPins[2 * variant + i].muzzle;
                float pivot[3], bore[3];
                for (int k = 0; k < 3; ++k) {
                    float local = p[9+k];
                    pivot[k] = parent[12+k];
                    bore[k] = 0;
                    for (int j = 0; j < 3; ++j) {
                        local += p[3*j+k] * muzzle[j];
                        pivot[k] += parent[4*j+k] * (original[9+j] + muzzle[j]);
                        bore[k] += parent[4*j+k] * p[3+j];
                    }
                    TEST_NEAR(local, original[9+k] + muzzle[k], 1e-6f, "unchanged native muzzle, no cab lift");
                }
                EcpVec3 delta = ecp_sub(target, ecp_load3(pivot));
                TEST_NEAR(ecp_len(ecp_cross(delta, ecp_load3(bore))), 0, 4e-5f, "world bore intersects sight ray");
                TEST_CHECK(ecp_dot(delta, ecp_load3(bore)) > 0, "target ahead of muzzle");
                TEST_NEAR(ecp_dot(ecp_load3(p), ecp_cross(ecp_load3(p+3), ecp_load3(p+6))), 1, 1e-6f,
                          "proper rotation on both rolled arms");
            }
        }
        TEST_CHECK(g_weapon_updates == g_weapon_calls && g_weapon_calls == 26 && !g_invalid_pose_calls,
                   "two weapon updates per frame across hit and clear rays");
        TEST_CHECK(LogHistoryContains("AT-TE convergence"), "live evidence of actual child writes");
        TEST_CHECK(g_walker_unit.local_poses[0][11] == 0 && g_diver_unit.local_poses[0][11] == 0,
                   "no pilot or chassis edits");
        float held[16];
        memcpy(held, g_weapons[0].local_poses[0], sizeof(held));
        for (int f = 0; f < 128; ++f) EcpStepDetour(NULL);
        TEST_CHECK(!memcmp(held, g_weapons[0].local_poses[0], sizeof(held)), "no cumulative muzzle drift");
        g_diver_unit.graph.link_parent = 0;
        EcpStepDetour(NULL);
        TEST_CHECK(!g_rt.weapon_count && !memcmp(original, g_weapons[0].local_poses[0], sizeof(original)) &&
                   !memcmp(original, g_weapons[1].local_poses[0], sizeof(original)), "dismount restores both");
        TEST_CHECK(!memcmp(&chassis, &g_walker_unit, sizeof(chassis)),
                   "all 198 chassis nodes, including every leg, and dirty bits untouched");
    }
}

static int MockWeaponContent(HfMod* mod, uint32_t index, HfContent* out)
{
    if (!mod || out->size != sizeof(*out) || index > 17) return 0;
    out->kind = index == 17 ? HF_KIND_PROJECTILE : HF_KIND_ENTITY;
    out->id = 0xFE00000000000000ULL + index;
    out->base = index < 16 ? kEcpWalkerResources[0] : kEcpWeaponPins[1].resource;
    return 1;
}

static void test_atte_child_guards(void)
{
    InitMockAtte(0, 17);
    EcpStepDetour(NULL);
    TEST_CHECK(g_weapon_calls == 16 && g_weapons[16].local_poses[0][4] == 1, "strict 16-child bound");
    g_weapons[1].next_sibling = (uintptr_t)g_weapons;
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.weapon_count == 2 && g_weapon_calls == 32, "only two children in cycle, others restored");
    EcpStepDetour(NULL);
    TEST_CHECK(g_weapon_calls == 34, "cycle visits each child once");

    InitMockAtte(0, 17);
    EcpStepDetour(NULL);
    g_walker_unit.first_child = (uintptr_t)&g_weapons[1];
    g_weapons[0].graph.dirty_words = 0;
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.weapon_count == 16 && g_weapon_calls == 31 && g_weapons[16].local_poses[0][4] == 1,
               "a full list retains the blocked restore alongside 15 re-aimed weapons");
    InitMockGraph(&g_weapons[0].graph, 25);
    EcpStepDetour(NULL);
    TEST_CHECK(g_weapons[0].local_poses[0][4] == 1 && g_rt.weapon_count == 15 && g_weapon_calls == 47,
               "the unlisted weapon recovers without losing active weapons");
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.weapon_count == 16 && g_weapon_calls == 63, "new weapon can claim the released slot");

    InitMockAtte(0, 2);
    g_mock_api.content = MockWeaponContent;
    EcpOnModsChanged(g_mod, HF_EVENT_MODS_CHANGED, NULL);
    g_weapons[0].resource_storage = 0xFE00000000000011ULL;
    g_weapons[1].resource_storage = 0xFE00000000000010ULL;
    EcpStepDetour(NULL);
    TEST_CHECK(g_weapon_calls == 1 && g_rt.weapons[0].weapon_unit == (uintptr_t)&g_weapons[1] &&
               EcpFindWeaponPin(g_weapons[1].resource_storage) == &kEcpWeaponPins[1],
               "custom weapon entity follows exact base even after a full chassis cache");
    g_mock_api.content = NULL;
    EcpOnModsChanged(g_mod, HF_EVENT_MODS_CHANGED, NULL);
    EcpStepDetour(NULL);
    TEST_CHECK(g_weapon_calls == 2 && !g_rt.weapon_count && g_weapons[1].local_poses[0][4] == 1,
               "removed alias released, projectile never authorized");

    InitMockAtte(0, 12);
    g_weapons[0].vtable = (uintptr_t)g_mock_rogue_vtable;
    g_weapons[1].parent = (uintptr_t)&g_walker_unit_b;
    g_weapons[2].ref = 0;
    g_weapons[3].ref = g_cam_unit.ref;
    g_weapons[4].link_type = 1;
    g_weapons[5].mount = 198;
    g_weapons[6].graph.link_parent = g_diver_unit.graph.world_poses;
    g_weapons[7].graph.local_poses = 0;
    g_weapons[8].graph.topology = 0;
    g_weapons[9].resource_storage = ECP_RES_HELLDIVER_AVATAR;
    g_weapons[10].local_poses[0][0] = NAN;
    g_weapons[11].local_poses[0][8] = -1;
    EcpStepDetour(NULL);
    TEST_CHECK(!g_weapon_calls && !g_rogue_vtable_calls && !g_invalid_pose_calls, "reject unsafe child inputs");

    InitMockAtte(0, 2);
    g_writer_loaded = 1;
    g_walker_unit.graph.node_count = 106;
    g_weapons[0].mount = 83;
    g_weapons[1].mount = 82;
    EcpStepDetour(NULL);
    float target[3];
    TEST_CHECK(!g_weapon_calls && hellforge_ecp_atst_aim((uintptr_t)g_mock_world, (uintptr_t)&g_walker_unit, target),
               "106-node profile leaves weapons entirely to AT-ST writer");
    g_walker_unit.graph.node_count = 198;
    g_walker_unit.world_poses[13][14] = 4.7f;
    EcpStepDetour(NULL);
    TEST_CHECK(!g_weapon_calls && g_rt.active_profile == ECP_PROFILE_WALKER_ATST_SCALED,
               "scaled fallback is also excluded from AT-TE writes");

    float mount[16], base[16], muzzle[3] = {0};
    InitIdentityWorldMatrix(mount, 0, 0, 0);
    InitLocalPoseLookingPlusY(base, 0, 0, 0);
    float invalid[][3] = {{0,2.99f,0}, {0,165.01f,0}, {0,-100,0}, {10,3,0}, {NAN,20,0}};
    for (size_t i = 0; i < sizeof(invalid)/sizeof(*invalid); ++i) {
        TEST_CHECK(!ecp_converge_weapon(muzzle, mount, invalid[i], base), "reject range and pan outliers");
    }
    float valid[] = {2,20,0};
    mount[0] = 0;
    TEST_CHECK(!ecp_converge_weapon(muzzle, mount, valid, base), "reject singular socket");
    mount[0] = 2;
    mount[5] = 0.8f;
    base[3] = 0.01f;
    base[12] = 1.05f;
    TEST_CHECK(ecp_converge_weapon(muzzle, mount, valid, base), "scaled parent and noisy local basis");
    TEST_NEAR(base[3]/base[4], 1.0f/25.0f, 1e-6f, "inverse parent basis handles nonuniform scale");
    TEST_CHECK(base[12] == 1.05f && base[13] == 1 && base[14] == 1, "local scale preserved");
}

static EcpVec3 WeaponMuzzleWorld(const float p[16], const float parent[16], const float muzzle[3])
{
    float world[3];
    memcpy(world, parent + 12, sizeof(world));
    for (int j = 0; j < 3; ++j) {
        float local = p[9 + j];
        for (int k = 0; k < 3; ++k) local += p[3*k + j] * p[12 + k] * muzzle[k];
        for (int k = 0; k < 3; ++k) world[k] += parent[4*j + k] * local;
    }
    return ecp_load3(world);
}

static void test_scaled_weapon_pivot(void)
{
    InitMockAtte(1, 1);
    float* p = g_weapons[0].local_poses[0];
    float* parent = g_walker_unit.world_poses[g_weapons[0].mount];
    const float* muzzle = kEcpWeaponPins[2].muzzle;
    parent[2] *= 1.2f;
    parent[5] *= 0.8f;
    parent[8] *= 1.1f;
    p[3] = 0.01f; /* The animated pivot includes the original basis noise. */
    p[12] = 1.05f;
    p[13] = 1.4f;
    p[14] = 0.7f;
    p[15] = 37;
    EcpVec3 original = WeaponMuzzleWorld(p, parent, muzzle);
    g_test_target_range = 25;
    EcpStepDetour(NULL);
    TEST_CHECK(g_weapon_calls == 1 && p[12] == 1.05f && p[13] == 1.4f && p[14] == 0.7f && p[15] == 37,
               "nonuniform weapon scale and padding survive convergence");
    TEST_NEAR(ecp_len(ecp_sub(WeaponMuzzleWorld(p, parent, muzzle), original)), 0, 2e-6f,
              "scaled muzzle stays fixed in world space under a rolled scaled mount");
    float sample[16];
    p[13] = 1.25f;
    memcpy(sample, p, sizeof(sample));
    g_test_target_range = 50;
    EcpStepDetour(NULL);
    TEST_CHECK(g_weapon_calls == 2 && p[13] == 1.25f && !memcmp(sample, g_rt.weapons[0].last_base_pose, sizeof(sample)),
               "scale-only update is a fresh engine sample during held aim");
    g_diver_unit.graph.link_parent = 0;
    EcpStepDetour(NULL);
    TEST_CHECK(g_weapon_calls == 3 && !memcmp(sample, p, sizeof(sample)), "restore latest scaled engine sample");

    const float invalid[] = {0.0f, -1.0f, 0.049f, 20.01f, NAN, INFINITY};
    InitMockAtte(0, 6);
    for (unsigned i = 0; i < 6; ++i) g_weapons[i].local_poses[0][12 + i % 3] = invalid[i];
    EcpStepDetour(NULL);
    TEST_CHECK(!g_weapon_calls && !g_rt.weapon_count, "invalid scales suppress weapon writes");
    InitLocalPoseLookingPlusY(sample, 0, 0, 0);
    sample[12] = 0.05f;
    sample[14] = 20.0f;
    TEST_CHECK(ecp_rigid_local(sample) && sample[12] == 0.05f && sample[14] == 20.0f, "scale limits inclusive");
}

static void test_atte_restoration(void)
{
    float base[16], camera[16];
    InitMockAtte(2, 1);
    memcpy(base, g_weapons[0].local_poses[0], sizeof(base));
    EcpStepDetour(NULL);
    TEST_CHECK(hellforge_ecp_peek_base_pose((uintptr_t)g_mock_world, g_cam_unit.ref, g_cam_unit.local_poses[0],
               camera) && g_weapon_calls == 1, "peek leaves convergence active");
    TEST_CHECK(hellforge_ecp_query_base_pose((uintptr_t)g_mock_world, g_cam_unit.ref, g_cam_unit.local_poses[0],
               camera, 1) && !g_rt.weapon_count && g_weapon_calls == 2 &&
               !memcmp(base, g_weapons[0].local_poses[0], sizeof(base)), "consume restores weapon on same frame");

    for (int kind = 0; kind < 11; ++kind) {
        InitMockAtte(1, 1);
        MockUnit* w = g_weapons;
        EcpStepDetour(NULL);
        base[10] = -0.35f; /* New recoil sample, including an untouched original scale. */
        base[12] = 1.02f;
        memcpy(w->local_poses[0], base, sizeof(base));
        EcpStepDetour(NULL);
        TEST_CHECK(g_weapon_calls == 2 && g_rt.weapon_count == 1, "new engine sample used for aim");
        switch (kind) {
            case 0: g_testPeerIsFpOverride = MockPeerIsFpActive; g_mock_peer_fp_active = 1; break;
            case 1: InterlockedExchange(&g_userToggledOff, 1); break;
            case 2: g_cam_unit.cam.vertical_fov = 0.30f; break;
            case 3: w->parent = 0; w->graph.link_parent = 0; break;
            case 4: g_walker_unit.first_child = 0; break;
            case 5: g_test_target_range = NAN; break;
            case 6: g_sub_mend(g_mod, NULL, NULL); break;
            case 7: g_mock_browse_cam = HF_BROWSE_CAMERA_HELD; break;
            case 8: g_diver_unit.graph.link_parent = 0; g_opts.lego_enabled = 1; break;
            case 9: g_watchdog.slow_score = ECP_WATCHDOG_TRIP_SCORE - 1; g_testSyntheticUs = 1500; break;
            case 10: g_dismount_during_ray = 1; break;
        }
        EcpStepDetour(NULL);
        TEST_CHECK(!g_rt.weapon_count && !memcmp(base, w->local_poses[0], sizeof(base)) &&
                   g_weapon_calls == (kind == 9 ? 4 : 3), "release latest unmodified base on every bypass");
        g_mock_peer_fp_active = 0;
    }
    for (int kind = 0; kind < 10; ++kind) {
        InitMockAtte(3, 1);
        MockUnit* w = g_weapons;
        EcpStepDetour(NULL);
        switch (kind) {
            case 0: w->local_poses[0][9] += 0.25f; break;
            case 1: w->ref++; break;
            case 2: w->resource_storage++; break;
            case 3: w->parent = (uintptr_t)&g_walker_unit_b; break;
            case 4:
                memcpy(w->local_poses[1], w->local_poses[0], sizeof(base));
                w->graph.local_poses = (uintptr_t)w->local_poses[1];
                break;
            case 5: EcpOnSessionEnd(g_mod, HF_EVENT_SESSION_END, NULL); break;
            case 6: g_mock_game_state = HF_STATE_PREPARE_SHIP; g_sub_mend(g_mod, NULL, NULL); break;
            case 7: case 8: case 9: w->local_poses[0][12 + kind - 7] = nextafterf(1.0f, 2.0f); break;
        }
        InterlockedExchange(&g_userToggledOff, 1);
        EcpStepDetour(NULL);
        TEST_CHECK(!g_rt.weapon_count && g_weapon_calls == 1, "no writes to changed, recycled or retiring units");
    }
}

static void test_atte_lambda_budget(void)
{
    InitMockAtte(1, 2);
    g_crash_entity = SpawnMockLambda(1).entity;
    g_peer_duration = 2;
    g_peer_elapsed = 0;
    g_peer_spin = 1;
    g_testPeerQueryCrashingShuttleOverride = MockQueryCrashingShuttle;
    LambdaFrame(0, 0, 70, 16);
    LARGE_INTEGER begin, end, freq;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&begin);
    uint64_t reads_max = 0;
    for (int i = 0; i < 2000; ++i) {
        uint64_t reads = g_hf_read_calls;
        g_peer_elapsed = (i+1) * 0.001f;
        g_test_target_range = 10.0f + i % 110;
        LambdaFrame(0, 0, 70.0f - 30.0f * g_peer_elapsed, 1);
        reads = g_hf_read_calls - reads;
        if (reads > reads_max) reads_max = reads;
    }
    QueryPerformanceCounter(&end);
    double avg = (end.QuadPart - begin.QuadPart) * 1000000.0 / (freq.QuadPart * 2000.0);
    printf("  [AT-TE 2 guns + crashing Lambda 2000 frames] steady_max_reads=%llu avg_us=%.2f\n",
           (unsigned long long)reads_max, avg);
    TEST_CHECK(g_weapon_calls == 4002 && g_crash_root_calls == 2001 && g_wing_calls == 4002 &&
               g_update_unit_calls == 8004 && g_ray_count == 4002, "all camera, weapon and crash paths ran");
    TEST_CHECK(!g_watchdog.tripped && reads_max <= 160 && avg < 100, "bounded combined render hook");
}

static void test_final_camera_target(void)
{
    ResetHarnessScene();
    g_testTickMsOverride = 4000;
    InitMockUnit(&g_walker_unit, 0x400077u, kEcpWalkerResources[1], 106, 0);
    InitIdentityWorldMatrix(g_walker_unit.world_poses[0], 0, 3, 0);
    RegisterMockEntityDescriptor(9, kEcpWalkerResources[1], 77, g_walker_unit.ref, 99, 1);
    HfSpawnEvent sp = {{sizeof(sp), HF_ON_SPAWN, 1}, 77, 99, kEcpWalkerResources[1], 1};
    g_sub_spawn(g_mod, &sp, NULL);
    g_diver_unit.graph.link_parent = g_walker_unit.graph.world_poses;
    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0, 2.6f, 6.8f);
    InitRenderPose(0, 2.6f, 6.8f);
    uintptr_t ship = (uintptr_t)&g_walker_unit, world = (uintptr_t)g_mock_world;
    float hit[3] = {0};
    for (int range = 15; range <= 120; ++range) {
        g_test_target_range = range == 120 ? 0 : (float)range;
        EcpStepDetour(NULL);
        TEST_CHECK(hellforge_ecp_atst_aim(world, ship, hit), "local AT-ST sees post-clamp ray");
        EcpVec3 dir, pos, aim = ecp_v3(hit[0], hit[1], hit[2]);
        TEST_CHECK(ecp_local_pose_valid(g_last_set_pose, &pos, &dir), "camera pose finite");
        EcpVec3 delta = ecp_sub(aim, pos);
        TEST_NEAR(ecp_len(ecp_cross(dir, delta)), 0, 3e-5f, "actual crosshair ray passes through target");
        TEST_NEAR(ecp_dot(dir, ecp_sub(aim, ecp_v3(0,3,6.5f))), (float)range, 4e-5f,
                  "15-120 m point in front of walker, including no-hit fallback");
    }
    g_test_target_range = 30;
    g_ray_ext_hit_enabled = 1;
    EcpVec3 back = ecp_v3(1.15f, -12.5f, 5.6f);
    (void)ecp_normalize(&back);
    g_ray_ext_hit_point = ecp_add(ecp_v3(0,2.6f,6.8f), ecp_scale(back, 7.5f));
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.raycast_hits && hellforge_ecp_atst_aim(world, ship, hit), "wall clamp still publishes");
    EcpVec3 dir, pos;
    TEST_CHECK(ecp_local_pose_valid(g_last_set_pose, &pos, &dir), "valid clamped camera");
    TEST_NEAR(ecp_len(ecp_cross(dir, ecp_sub(ecp_v3(hit[0], hit[1], hit[2]), pos))), 0, 2e-5f,
              "wall clamp uses reduced camera offset");
    TEST_CHECK(!hellforge_ecp_atst_aim(world, (uintptr_t)&g_walker_unit_b, hit) &&
               !hellforge_ecp_atst_aim(world + 1, ship, hit), "foreign walker or world rejected");
    g_diver_unit.graph.link_parent = 0;
    TEST_CHECK(!hellforge_ecp_atst_aim(world, ship, hit), "immediate dismount");
    g_diver_unit.graph.link_parent = g_walker_unit.graph.world_poses;
    g_testPeerIsFpOverride = MockPeerIsFpActive;
    g_mock_peer_fp_active = 1;
    TEST_CHECK(!hellforge_ecp_atst_aim(world, ship, hit), "cockpit view does not inherit third-person convergence");
    g_mock_peer_fp_active = 0;
    g_testPeerIsFpOverride = NULL;
    g_testTickMsOverride += 101;
    TEST_CHECK(!hellforge_ecp_atst_aim(world, ship, hit), "stale frame rejected");
    g_test_target_range = NAN;
    EcpStepDetour(NULL);
    TEST_CHECK(!hellforge_ecp_atst_aim(world, ship, hit), "invalid ray result cannot revive last point");
    g_test_target_range = 60;
    EcpStepDetour(NULL);
    g_sub_mend(g_mod, NULL, NULL);
    TEST_CHECK(!hellforge_ecp_atst_aim(world, ship, hit), "no handoff during mission teardown");
}

static void test_live_bug_a_106node_atst_cab_clearance_and_self_hit_skip(void)
{
    /* Reproduce exact Run 2 live QA conditions (#70 / #71):
     *   - 106-node S2c AT-ST whose shared world_poses pelvis is unscaled at Z=1.90m (< 3.50m)
     *   - Authoritative cur_link == walker_unit.graph.world_poses
     *   - Camera at Y=+2.60m, Z=6.80m inside the 8.64m cab (only 0.4m horizontally from wroot=3.0m,
     *     where focus=wroot+2.0m is 4.80m BELOW cam_pos -> dot=+0.08 < 0.45, previously dropping to no_subject!)
     *   - Near Havok self-collider inside cab at d_hit = 0.15m (<= 0.28m margin, previously wall_blocked!) */
    ResetHarnessScene();
    g_opts.lego_enabled = 0;

    InitMockUnit(&g_walker_unit, 0x400077u, kEcpWalkerResources[0], 106u, 0);
    g_walker_unit.node_names[12] = ECP_NODE_HASH_ATST_PELVIS;
    InitIdentityWorldMatrix(g_walker_unit.world_poses[0], 0.0f, 3.0f, 0.0f);
    InitIdentityWorldMatrix(g_walker_unit.world_poses[12], 0.0f, 3.0f, 1.90f); /* Unscaled 1.0x shared pose! */

    RegisterMockEntityDescriptor(9u, kEcpWalkerResources[0], 0x200077u, g_walker_unit.ref, 0x99u, 1u);
    HfSpawnEvent sp = {{sizeof(sp), HF_ON_SPAWN, 1}, 0x200077u, 0x99u, kEcpWalkerResources[0], 1u};
    if (g_sub_spawn) g_sub_spawn((HfMod*)&g_mock_mod_obj, &sp, NULL);
    g_mock_unit_list[2] = (uintptr_t)&g_walker_unit;
    g_mock_unit_count = 3u;
    memcpy(g_mock_world + ECP_WORLD_UNITS_COUNT, &g_mock_unit_count, 4);

    /* Mount local Helldiver via authoritative scene-graph link & place camera inside cab at (0, 2.60, 6.80). */
    g_diver_unit.graph.link_parent = g_walker_unit.graph.world_poses;
    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, 2.60f, 6.80f);
    InitRenderPose(0.0f, 2.60f, 6.80f);

    /* Enable near self-collider inside the AT-ST cab volume (Y >= 0.10m, Z < 8.64m -> d_hit = 0.15m <= 0.28m). */
    g_ray_self_hit_enabled = 1;
    g_ray_self_hit_dist = 0.15f;
    g_ray_self_min_y = 0.10f; /* Leave the hit inside r=3.20 about Y=3 even after a 0.15m ray step. */
    g_ray_self_max_z = 8.64f;
    g_set_pose_calls = 0;

    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1 && g_rt.active_profile == ECP_PROFILE_WALKER_ATST_SCALED,
        "Live Bug A (1+2+4): 106-node AT-ST + cur_link==wwposes + d_hit=0.15m self-collider activates ECP_PROFILE_WALKER_ATST_SCALED");
    TEST_CHECK(g_rt.last_bypass == ECP_BYPASS_NONE && g_rt.raycast_hits == 0u,
        "Live Bug A (4): near cab self-collider skipped cleanly without wall_blocked or false raycast_hits");
    TEST_CHECK(g_last_set_pose[11] > 9.04f, "Live Bug A (3): 3P camera Z clears 9.04m S2c AT-ST crown");
    TEST_NEAR(g_last_set_pose[11], ECP_ATST_SCALED_MAX_REL_Z, 1e-3f,
        "Live Bug A (3): cam_rel_z=6.80m lifts cleanly to Z=12.40m (+3.36m above 9.04m crown)");
    TEST_NEAR(g_last_set_pose[9], g_opts.atst_scaled_shoulder_x, 1e-3f,
        "Live Bug A (3): +1.15m right-shoulder offset applied");
    TEST_NEAR(g_last_set_pose[10], 2.60f - g_opts.atst_scaled_pullback_distance, 1e-3f,
        "Live Bug A (3): full 12.50m pullback applied behind cab");

    /* Also verify chassis-height camera (cam_rel_z = 3.80m) clears 9.04m crown (3.80 + 6.80 = 10.60m > 9.04m)! */
    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, -2.50f, 3.80f);
    InitRenderPose(0.0f, -2.50f, 3.80f);
    g_set_pose_calls = 0;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1 && g_last_set_pose[11] > 9.04f,
        "Live Bug A: cam_rel_z=3.80m also lifts to 10.60m (> 9.04m AT-ST crown)");
    TEST_NEAR(g_last_set_pose[11], 3.80f + g_opts.atst_scaled_lift_z, 1e-3f, "cam_rel_z=3.80m exact 10.60m Z");

    /* Verify exterior cave ceiling beyond skip_pos STILL clamps safely (self-hit at 0.15m + ceiling at 7.50m along dir)! */
    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, 2.60f, 6.80f);
    InitRenderPose(0.0f, 2.60f, 6.80f);
    EcpVec3 delta = ecp_v3(
        g_opts.atst_scaled_shoulder_x,
        -g_opts.atst_scaled_pullback_distance,
        ECP_ATST_SCALED_MAX_REL_Z - 6.80f);
    EcpVec3 dir = delta;
    (void)ecp_normalize(&dir);
    g_ray_ext_hit_enabled = 1;
    g_ray_ext_hit_point = ecp_add(ecp_v3(0.0f, 2.60f, 6.80f), ecp_scale(dir, 7.50f));
    g_set_pose_calls = 0;
    EcpStepDetour(NULL);
    float expected_clamped_z = 6.80f + dir.z * (7.50f - g_opts.wall_safety_margin);
    TEST_CHECK(g_set_pose_calls == 1 && g_rt.raycast_hits == 1u,
        "Live Bug A (4): exterior overhang beyond skip_pos still increments raycast_hits and clamps");
    TEST_NEAR(g_last_set_pose[11], expected_clamped_z, 1e-3f,
        "Live Bug A (4): exterior overhang clamped to exact 7.50m - 0.28m = 7.22m travel");

    g_ray_self_hit_enabled = 0;
    g_ray_ext_hit_enabled = 0;
}

static void test_cf775894_hellpod_drop_camera_0x00400AE0_to_0x00000001_handoff(void)
{
    /* Reproduce playtest session cf775894e7934fc8bc0afff07231e52a exact failure mode:
     *   1. units[0] = primary 3P camera 0x00000001 at (0.85, -3.80, 5.37)
     *      units[3] = overhead Hellpod drop-in camera 0x00400AE0 at (0, 0, 120.0) pointing straight down (|fwd.z| > 0.94).
     *   2. During Hellpod drop, world+0x230920 is (0, 0, 120.0) -> mod latches cam_ref = 0x00400AE0.
     *   3. Hellpod lands: 0x00400AE0 is NEVER destroyed (g_lookupUnit(0x00400AE0) still succeeds!), while
     *      the viewport switches world+0x230920 to 0x00000001 (0.85, -3.80, 5.37) and player boards AT-ST.
     *   4. Verify same-frame hot-prefix re-acquisition of 0x00000001 (0 dropped frames), clean restoration of any
     *      unoverwritten pose on stale camera, camera_reacquired log, and steady-state min(sq_game, sq_raw, sq_previous)==0 stability. */
    ResetHarnessScene();
    g_opts.lego_enabled = 0;
    g_mutate_cam_pose_in_place = 1;

    /* Primary 3P gameplay camera at units[0] (ref 0x00000001) */
    InitMockUnit(&g_cam_unit, 0x00000001u, 0x465F4895F3DC98D1ULL, 1u, 1);
    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.85f, -3.80f, 5.37f);

    /* Overhead Hellpod drop-in sky camera at units[3] (ref 0x00400AE0) pointing straight down (-Z) */
    InitMockUnit(&g_drop_cam_unit, 0x00400AE0u, 0x465F4895F3DC98D1ULL, 1u, 1);
    memset(g_drop_cam_unit.local_poses[0], 0, 64u);
    g_drop_cam_unit.local_poses[0][0]  = 1.0f;
    g_drop_cam_unit.local_poses[0][4]  = 0.04f;
    g_drop_cam_unit.local_poses[0][5]  = -0.9992f; /* |cam_fwd.z| = 0.9992 > 0.94! */
    g_drop_cam_unit.local_poses[0][7]  = 0.9992f;
    g_drop_cam_unit.local_poses[0][8]  = 0.04f;
    g_drop_cam_unit.local_poses[0][9]  = 0.0f;
    g_drop_cam_unit.local_poses[0][10] = 0.0f;
    g_drop_cam_unit.local_poses[0][11] = 120.0f;
    g_drop_cam_unit.local_poses[0][12] = 1.0f;
    g_drop_cam_unit.local_poses[0][13] = 1.0f;
    g_drop_cam_unit.local_poses[0][14] = 1.0f;

    /* 106-node S2c Empire AT-ST walker */
    InitMockUnit(&g_walker_unit, 0x00400B10u, kEcpWalkerResources[0], 106u, 0);
    g_walker_unit.node_names[12] = ECP_NODE_HASH_ATST_PELVIS;
    InitIdentityWorldMatrix(g_walker_unit.world_poses[0], 0.0f, 0.0f, 0.0f);
    InitIdentityWorldMatrix(g_walker_unit.world_poses[12], 0.0f, 0.0f, 1.90f);
    RegisterMockEntityDescriptor(9u, kEcpWalkerResources[0], 0x2000B1u, g_walker_unit.ref, 0x9Bu, 1u);
    HfSpawnEvent sp = {{sizeof(sp), HF_ON_SPAWN, 1}, 0x2000B1u, 0x9Bu, kEcpWalkerResources[0], 1u};
    if (g_sub_spawn) g_sub_spawn((HfMod*)&g_mock_mod_obj, &sp, NULL);

    g_mock_unit_list[0] = (uintptr_t)&g_cam_unit;      /* units[0] = 0x00000001 */
    g_mock_unit_list[1] = (uintptr_t)&g_diver_unit;
    g_mock_unit_list[2] = (uintptr_t)&g_walker_unit;
    g_mock_unit_list[3] = (uintptr_t)&g_drop_cam_unit; /* units[3] = 0x00400AE0 */
    g_mock_unit_count = 4u;
    memcpy(g_mock_world + ECP_WORLD_UNITS_COUNT, &g_mock_unit_count, 4);

    /* Phase 1: Hellpod drop-in frame — world+0x230920 is at drop camera (0, 0, 120.0) */
    InitRenderPose(0.0f, 0.0f, 120.0f);
    g_viewport = &g_drop_cam_unit;
    EcpStepDetour(NULL);
    TEST_CHECK(g_rt.cam_ref == 0x00400AE0u && g_set_pose_calls == 0,
        "cf775894 Phase 1: drop-in frame latches overhead Hellpod drop camera 0x00400AE0");

    g_viewport = &g_cam_unit;
    /* Phase 2: Hellpod lands & player boards AT-ST; the viewport switches world+0x230920 to 0x00000001
     * while 0x00400AE0 stays alive at Z=120m! Must re-acquire 0x00000001 & apply AT-ST rig on THIS EXACT FRAME! */
    g_diver_unit.graph.link_parent = g_walker_unit.graph.world_poses;
    InitRenderPose(0.85f, -3.80f, 5.37f);
    g_set_pose_calls = 0;
    EcpStepDetour(NULL);

    TEST_CHECK(g_rt.cam_ref == 0x00000001u,
        "cf775894 Phase 2: immediately re-acquired primary 3P camera 0x00000001 in the same frame (0 dropped frames)");
    TEST_CHECK(g_set_pose_calls == 1 && g_rt.active_profile == ECP_PROFILE_WALKER_ATST_SCALED && g_rt.applied_frames == 1u,
        "cf775894 Phase 2: ECP_PROFILE_WALKER_ATST_SCALED activated on Frame 0 after drop-camera handoff");
    TEST_CHECK(LogHistoryContains("ECP_CAMERA camera_reacquired") && LogHistoryContains("old_cam_ref=0x00400AE0 cam_ref=0x00000001"),
        "cf775894 Phase 2: logged camera_reacquired transition from 0x00400AE0 to 0x00000001");

    /* Phase 3: 30 consecutive live & paused displaced AT-ST frames -> min(sq_game, sq_raw, sq_previous) == 0.0f (zero false re-scans!) */
    for (int f = 0; f < 30; f++) {
        if ((f & 1) == 0) {
            /* Engine refreshes local_poses[0] to un-displaced game_pose (0.85, -3.80, 5.37) */
            InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.85f, -3.80f, 5.37f);
        }
        /* On odd frames, local_poses[0] holds our displaced pose (also retained by World::render), testing paused sub-ticks! */
        float previous_y;
        memcpy(&previous_y, g_mock_world + ECP_WORLD_RENDER_POSE + 13 * sizeof(float), sizeof previous_y);
        EcpStepDetour(NULL);
        float xyz[3];
        TEST_CHECK(hellforge_ecp_peek_last_written_pos((uintptr_t)g_mock_world, 1u, xyz) &&
                   fabsf(xyz[1] - previous_y) < 1e-4f,
                   "peer receives the previous rendered pose even after a fresh camera write");
    }
    TEST_CHECK(g_rt.cam_ref == 0x00000001u && g_rt.applied_frames == 31u && g_rt.cam_mismatch_streak == 0u,
        "cf775894 Phase 3: zero false camera invalidations across 30 live & paused wide-pullback AT-ST frames");
}

static void test_wide_atst_rig_framing_zoom_tighten_and_hull_cylinder_skip(void)
{
    /* 1. Verify shipped options.ini matches pullback_options.h defaults (12.50, 6.80, 1.15, -5.50)!
     *    Resolve relative to __FILE__ so running from another CWD never reads a different workspace's options.ini. */
    EcpOptions shipped;
    char ini_path[1024];
    snprintf(ini_path, sizeof(ini_path), "%s", __FILE__);
    char* sep1 = strrchr(ini_path, '\\');
    char* sep2 = strrchr(ini_path, '/');
    char* sep = (sep1 && sep2) ? (sep1 > sep2 ? sep1 : sep2) : (sep1 ? sep1 : sep2);
    if (sep) {
        *sep = '\0';
        sep1 = strrchr(ini_path, '\\');
        sep2 = strrchr(ini_path, '/');
        sep = (sep1 && sep2) ? (sep1 > sep2 ? sep1 : sep2) : (sep1 ? sep1 : sep2);
        if (sep) {
            snprintf(sep + 1, sizeof(ini_path) - (size_t)(sep + 1 - ini_path), "options.ini");
        }
    }
    int loaded_ini = ecp_options_load_file(&shipped, ini_path);
    TEST_CHECK(loaded_ini == 1, "loaded shipped options.ini from mod root");
    if (loaded_ini) {
        TEST_NEAR(shipped.atst_scaled_pullback_distance, 12.50f, 1e-4f, "shipped options.ini AT-ST pullback == 12.50");
        TEST_NEAR(shipped.atst_scaled_lift_z, 6.80f, 1e-4f, "shipped options.ini AT-ST lift_z == 6.80");
        TEST_NEAR(shipped.atst_scaled_shoulder_x, 1.15f, 1e-4f, "shipped options.ini AT-ST shoulder_x == +1.15");
        TEST_NEAR(shipped.atst_scaled_pitch_deg, -5.50f, 1e-4f, "shipped options.ini AT-ST pitch_deg == -5.50");
    }

    /* 2. Full 9.04m AT-ST frustum framing verification (-6 deg combat aim, vFOV = 0.96 rad / 55 deg):
     *    Feet (Z=0.00m) AND Crown (Z=9.04m) simultaneously visible on screen, +2.00m right shoulder clears +-1.77m cab,
     *    orthonormal det==+1.000000 rotation matrix, and 40m combat aim reticle centered near NDC_y ~ 0! */
    ResetHarnessScene();
    g_opts.lego_enabled = 0;
    InitMockUnit(&g_walker_unit, 0x4000C0u, kEcpWalkerResources[0], 106u, 0);
    InitIdentityWorldMatrix(g_walker_unit.world_poses[0], 0.0f, 0.0f, 0.0f);
    RegisterMockEntityDescriptor(9u, kEcpWalkerResources[0], 0x2000C0u, g_walker_unit.ref, 0x9Cu, 1u);
    HfSpawnEvent sp = {{sizeof(sp), HF_ON_SPAWN, 1}, 0x2000C0u, 0x9Cu, kEcpWalkerResources[0], 1u};
    if (g_sub_spawn) g_sub_spawn((HfMod*)&g_mock_mod_obj, &sp, NULL);
    g_mock_unit_list[2] = (uintptr_t)&g_walker_unit;
    g_mock_unit_count = 3u;
    memcpy(g_mock_world + ECP_WORLD_UNITS_COUNT, &g_mock_unit_count, 4);
    g_diver_unit.graph.link_parent = g_walker_unit.graph.world_poses;

    /* Vanilla walker camera at (+0.85, -3.80, +5.37) aiming -6 deg combat pitch */
    const float aim_rad = -6.0f * 0.0174532925f;
    memset(g_cam_unit.local_poses[0], 0, 64u);
    g_cam_unit.local_poses[0][0]  = 1.0f;
    g_cam_unit.local_poses[0][4]  = cosf(aim_rad);
    g_cam_unit.local_poses[0][5]  = sinf(aim_rad);
    g_cam_unit.local_poses[0][7]  = -sinf(aim_rad);
    g_cam_unit.local_poses[0][8]  = cosf(aim_rad);
    g_cam_unit.local_poses[0][9]  = 0.85f;
    g_cam_unit.local_poses[0][10] = -3.80f;
    g_cam_unit.local_poses[0][11] = 5.37f;
    g_cam_unit.local_poses[0][12] = 1.0f;
    g_cam_unit.local_poses[0][13] = 1.0f;
    g_cam_unit.local_poses[0][14] = 1.0f;
    g_cam_unit.cam.vertical_fov = 0.96f;
    InitRenderPose(0.85f, -3.80f, 5.37f);

    g_set_pose_calls = 0;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1 && g_rt.active_profile == ECP_PROFILE_WALKER_ATST_SCALED,
        "wide AT-ST rig applied");
    TEST_NEAR(g_last_set_pose[9], 2.00f, 1e-2f, "right-shoulder X == +2.00m (clears +-1.77m cab & +1.46m cheek pod)");
    TEST_CHECK(g_last_set_pose[10] < -15.8f && g_last_set_pose[11] > 11.8f &&
               g_last_set_pose[11] <= ECP_ATST_SCALED_MAX_REL_Z + 1e-4f,
        "wide AT-ST camera placed ~14m behind cab rear and capped cleanly at ECP_ATST_SCALED_MAX_REL_Z (12.40m)");

    /* Check det(out_pose[0..8]) == +1.000000 */
    EcpVec3 r_out = ecp_v3(g_last_set_pose[0], g_last_set_pose[1], g_last_set_pose[2]);
    EcpVec3 f_out = ecp_v3(g_last_set_pose[3], g_last_set_pose[4], g_last_set_pose[5]);
    EcpVec3 u_out = ecp_v3(g_last_set_pose[6], g_last_set_pose[7], g_last_set_pose[8]);
    EcpVec3 cam_p = ecp_v3(g_last_set_pose[9], g_last_set_pose[10], g_last_set_pose[11]);
    float det_out = ecp_dot(r_out, ecp_cross(f_out, u_out));
    TEST_NEAR(det_out, 1.0f, 1e-5f, "pitched AT-ST camera 3x3 rotation has exact det == +1.000000");

    /* Project AT-ST feet (0, 0, 0), crown (0, -1.13, 9.04), and 40m aim point along vanilla aim ray into NDC_y */
    float tan_half_vfov = tanf(0.5f * g_cam_unit.cam.vertical_fov);
    EcpVec3 to_feet = ecp_sub(ecp_v3(0.0f, 0.0f, 0.0f), cam_p);
    float ndc_feet = ecp_dot(to_feet, u_out) / (ecp_dot(to_feet, f_out) * tan_half_vfov);
    EcpVec3 to_crown = ecp_sub(ecp_v3(0.0f, -1.13f, 9.04f), cam_p);
    float ndc_crown = ecp_dot(to_crown, u_out) / (ecp_dot(to_crown, f_out) * tan_half_vfov);
    EcpVec3 aim_pt_40 = ecp_v3(0.85f, -3.80f + 40.0f * cosf(aim_rad), 5.37f + 40.0f * sinf(aim_rad));
    EcpVec3 to_aim40 = ecp_sub(aim_pt_40, cam_p);
    float ndc_aim40 = ecp_dot(to_aim40, u_out) / (ecp_dot(to_aim40, f_out) * tan_half_vfov);

    TEST_CHECK(ndc_feet > -0.99f && ndc_feet < -0.70f, "AT-ST feet visible inside lower viewport (NDC_y > -1.0)");
    TEST_CHECK(ndc_crown > -0.10f && ndc_crown < 0.30f, "AT-ST 9.04m crown framed cleanly with upper-half sky");
    TEST_CHECK(fabsf(ndc_aim40) < 0.16f, "40m combat aim reticle centered near screen middle (|NDC_y| < 0.16)");

    /* 3. Smooth narrow-FOV walker zoom tighten (0.45 <= cam_fov < 0.70 -> 0.82x pullback, 100% lift & shoulder) */
    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.85f, -3.80f, 5.37f);
    InitRenderPose(0.85f, -3.80f, 5.37f);
    g_cam_unit.cam.vertical_fov = 0.52f; /* Between 0.45f AT-ST min and 0.70f walker_fov_min */
    g_set_pose_calls = 0;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 1 && g_rt.active_profile == ECP_PROFILE_WALKER_ATST_SCALED,
        "narrow-FOV walker zoom (0.52 rad >= 0.45 rad) stays active instead of snapping into pelvis");
    TEST_NEAR(g_last_set_pose[10], -3.80f - (12.50f * 0.82f), 1e-3f, "zoom tightens pullback smoothly by 0.82x (10.25m)");
    TEST_NEAR(g_last_set_pose[9], 0.85f + 1.15f, 1e-3f, "zoom preserves 100% of +1.15m right-shoulder offset");
    TEST_NEAR(g_last_set_pose[11], 5.37f + 6.80f, 1e-3f, "zoom preserves 100% of +6.80m lift_z");

    g_cam_unit.cam.vertical_fov = 0.40f; /* Below 0.45f -> bypasses cleanly */
    g_set_pose_calls = 0;
    EcpStepDetour(NULL);
    TEST_CHECK(g_set_pose_calls == 0 && g_rt.last_bypass == ECP_BYPASS_FOV, "FOV < 0.45 rad bypasses with ECP_BYPASS_FOV");

    /* 4. Self-hull cylinder (r=3.20m, z=9.50m) skips a lifted cheek weapon collider hit even at d_hit=5.85m (> 5.50m)! */
    g_cam_unit.cam.vertical_fov = 0.96f;
    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, 4.80f, 6.60f);
    InitRenderPose(0.0f, 4.80f, 6.60f);
    /* First cast hits lifted cheek weapon collider at (0.50, -0.80, 7.20) -> d_hit ~ 5.65m (> 5.50m), inside r=0.94m < 3.20m, z=7.20 <= 9.50m! */
    float test_out[16];
    int test_hit = 0;
    float test_len = 0.0f;
    /* Use a custom 1-shot self-cylinder collider mock via g_ray_self_hit_enabled: from[1] >= -1.5m && from[2] < 9.4m at dist 5.65m */
    g_ray_self_hit_enabled = 1;
    g_ray_self_hit_dist = 5.65f;
    g_ray_self_min_y = 4.0f; /* Only triggers on initial cast from Y=4.80m, producing hit inside wroot cylinder! */
    g_ray_self_max_z = 9.40f;
    EcpVec3 wroot_zero = ecp_v3(0.0f, 0.0f, 0.0f);
    int cyl_ok = ecp_compute_clamped_pose_rig(
        g_cam_unit.local_poses[0], 12.50f, 5.80f, 1.15f, -5.50f, 1.0f, 0.28f,
        ECP_ATST_SELF_SKIP_M, &wroot_zero, ECP_ATST_SELF_CYL_R_M, ECP_ATST_SELF_CYL_Z_M,
        ECP_RAYCAST_QUERY_ID, MockRaycast, test_out, &test_len, &test_hit);
    g_ray_self_hit_enabled = 0;
    TEST_CHECK(cyl_ok == 1 && test_hit == 0 && test_len > 13.0f,
        "walker self-hull cylinder (r=3.20m, z=9.50m) skips lifted cheek weapon collider hit even beyond 5.50m");

    g_ray_self_hit_enabled = 1;
    g_ray_self_min_y = -4.0f;
    g_ray_self_hit_dist = 1.5f;
    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, -4.0f, 5.0f);
    g_ray_count = 0;
    int wall_ok = ecp_compute_clamped_pose_rig(
        g_cam_unit.local_poses[0], 12.5f, 0, 0, 0, 1, 0.28f, 5.50f,
        &wroot_zero, 3.2f, 9.5f, ECP_RAYCAST_QUERY_ID, MockRaycast, test_out, &test_len, &test_hit);
    TEST_CHECK(wall_ok && test_hit && g_ray_count == 1 && fabsf(test_len - 1.22f) < 1e-4f,
               "a real wall 1.5m behind the camera outside the hull clamps on the first cast");

    InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0.0f, 0.0f, 5.0f);
    g_ray_count = 0;
    int short_ok = ecp_compute_clamped_pose_rig(
        g_cam_unit.local_poses[0], 1.6f, 0, 0, 0, 1, 0.28f, 5.50f,
        &wroot_zero, 3.2f, 9.5f, ECP_RAYCAST_QUERY_ID, MockRaycast, test_out, &test_len, &test_hit);
    TEST_CHECK(short_ok && !test_hit && g_ray_count == 1 && fabsf(test_len - 1.6f) < 1e-4f,
               "a short blend stops before recasting beyond the desired position");
    g_ray_self_hit_enabled = 0;
}

static void test_walker_mission_soak(void)
{
    ResetHarnessScene();
    g_opts.lego_enabled = 0;
    int before = g_tests_run;
    for (unsigned i = 0; i < 64; ++i) {
        g_mock_game_state = HF_STATE_MISSION;
        EcpUpdateArmForState(HF_STATE_MISSION);
        g_diver_unit.ref = ((i + 1u) << 22) | 2u;
        ConfigureCoopPlayers(4u, i % 4, ECP_PLAYER_LIFE_SPAWNED, 125, ECP_HM_LIFE_ALIVE);
        uint64_t resource = kEcpWalkerResources[i % 4];
        InitMockUnit(&g_walker_unit, 0x400010u, resource, 198u, 0);
        g_walker_unit.node_names[13] = ECP_NODE_HASH_ATST_PELVIS;
        InitIdentityWorldMatrix(g_walker_unit.world_poses[0], 0, 3, 0);
        InitIdentityWorldMatrix(g_walker_unit.world_poses[13], 0, 3, 2.06f);
        InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0, -2.5f, 2.4f);
        InitRenderPose(0, -2.5f, 2.4f);
        RegisterMockEntityDescriptor(9u, resource, 0x200010u, g_walker_unit.ref, 0x90u, 1u);
        HfSpawnEvent sp = {{sizeof(sp), HF_ON_SPAWN, i+1}, 0x200010u, 0x90u, resource, 1u};
        g_sub_spawn((HfMod*)&g_mock_mod_obj, &sp, NULL);
        g_diver_unit.graph.link_parent = g_walker_unit.graph.world_poses;
        int writes = g_set_pose_calls;
        EcpStepDetour(NULL);
        TEST_CHECK(!g_watchdog.tripped && g_set_pose_calls == writes + 1 &&
                   g_rt.active_profile == ECP_PROFILE_WALKER, "new pilot activates camera");
        /* Occupancy alone cannot identify a departed player in a sparse roster. */
        uint32_t peers = i % 4;
        uint8_t* peer = g_mock_player_mgr + ECP_PLAYERS_PEER_OFFSET + (i % 4) * ECP_PLAYERS_SLOT_STRIDE;
        memset(peer, 0, sizeof(uint64_t));
        memcpy(g_mock_player_mgr + ECP_PLAYERS_COUNT_OFFSET, &peers, sizeof peers);
        InitLocalPoseLookingPlusY(g_cam_unit.local_poses[0], 0, -2.5f, 2.4f);
        EcpStepDetour(NULL);
        TEST_CHECK(g_rt.active_profile == ECP_PROFILE_NONE && g_set_pose_calls == writes + 1,
                   "spectating cannot move the previous pilot's camera");
        peers = 4;
        memcpy(peer, g_mock_local_user + ECP_LOCALUSER_PEER_OFFSET, sizeof(uint64_t));
        memcpy(g_mock_player_mgr + ECP_PLAYERS_COUNT_OFFSET, &peers, sizeof peers);
        EcpStepDetour(NULL);
        TEST_CHECK(g_rt.active_profile == ECP_PROFILE_WALKER && g_set_pose_calls == writes + 2,
                   "roster recovery revalidates the rider");
        g_diver_unit.graph.link_parent = 0;
        g_walker_unit.ref = 0;
        EcpStepDetour(NULL);
        TEST_CHECK(g_set_pose_calls == writes + 2, "no dismounted camera write");
        g_testSyntheticUs = 1500;
        for (int j = 0; j < 8; ++j) EcpStepDetour(NULL);
        g_testSyntheticUs = 0;
        TEST_CHECK(g_watchdog.tripped, "slow frames trip this mission only");
        g_mock_game_state = HF_STATE_PREPARE_SHIP;
        EcpUpdateArmForState(HF_STATE_PREPARE_SHIP);
        EcpStepDetour(NULL);
        TEST_CHECK(g_disarmed && !g_rt.world && !g_rt.cam_ref && !g_rt.walker_ref, "ship drops camera references");
    }
    printf("Camera soak: %d checks\n", g_tests_run - before);
}

static int PreemptedSleep6MsPeerHook(void)
{
    Sleep(6);
    return 0;
}

static int RealCpuSpin1500UsPeerHook(void)
{
    LARGE_INTEGER f, t0, t1;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t0);
    do {
        QueryPerformanceCounter(&t1);
    } while (((t1.QuadPart - t0.QuadPart) * 1000000LL) / f.QuadPart < 1500LL);
    return 0;
}

static void test_watchdog_ignores_os_preemption_and_trips_on_real_cpu_spin(void)
{
    ResetHarnessScene();
    g_testSyntheticUs = 0ULL;
    /* Trigger one warm frame so QueryThreadCycleTime calibration finishes before timed assertions. */
    EcpStepDetour(NULL);
    TEST_CHECK(g_cyclesPerUs >= 200ULL && !g_watchdog.tripped, "thread cycle calibration initialized cleanly");

    /* 10 consecutive frames suffering 6+ ms OS scheduler preemption / kernel lock waits MUST NOT trip watchdog. */
    g_testPeerIsFpOverride = PreemptedSleep6MsPeerHook;
    for (int i = 0; i < 10; ++i) {
        EcpStepDetour(NULL);
    }
    TEST_CHECK(InterlockedCompareExchange(&g_watchdog.tripped, 0, 0) == 0 && g_watchdog.slow_score == 0u,
               "6+ ms OS thread preemption across 10 consecutive frames does not accumulate slow_score or disarm mod");

    /* 8 consecutive frames of genuine 1500 us render-thread CPU execution MUST still trip fail-closed watchdog. */
    g_testPeerIsFpOverride = RealCpuSpin1500UsPeerHook;
    for (int i = 0; i < 8; ++i) {
        EcpStepDetour(NULL);
    }
    g_testPeerIsFpOverride = NULL;
    TEST_CHECK(InterlockedCompareExchange(&g_watchdog.tripped, 0, 0) == 1 &&
               LogHistoryContains("ECP_WATCHDOG FAIL-CLOSED"),
               "genuine 1500 us render-thread CPU overrun across 8 frames still trips fail-closed watchdog");
}

int main(int argc, char** argv)
{
    const char* temp_dir = argc > 1 ? argv[1] : NULL;
    test_options_parser_and_bounds(temp_dir);
    test_all_79_lego_garments_and_vanilla_rejection();
    test_offline_capture_pins_if_present();
    test_lego_torso_activation();
    test_lego_on_foot_and_coop_slots_0_to_3();
    test_player_downed_dead_and_terminal_camera_guards();
    test_instant_bypass_ads_fpv_hellpod_ship_armory();
    test_lambda_wings();
    test_lambda_flight_latches();
    test_lambda_diversion_and_return();
    test_lambda_hysteresis();
    test_lambda_peer_shootdown();
    test_lambda_joiner_and_high_altitude();
    test_lambda_crash_withdrawal();
    test_lambda_live_descriptor();
    test_lambda_replication_and_recovery();
    test_lambda_standalone_shootdown();
    test_walker_profiles_atte_atst_and_parked_rejection();
    test_atst_mount_handoff_all_variants();
    test_havok_wall_clamp_and_raycast_fail_closed();
    test_teardown_4_to_5_session_end_and_mxcsr_lasterror();
    test_level11_65672_unit_stress_and_qpc_budget();
    test_coop_teammate_hijack_and_walker_fail_closed();
    test_paused_unoverwritten_pose_drift_guard();
    test_camera_pose_ownership();
    test_local_pose_write_spans();
    test_pose_write_revalidation();
    test_health_telemetry_and_hard_watchdog();
    test_watchdog_ignores_os_preemption_and_trips_on_real_cpu_spin();
    test_walker_mission_soak();
    test_h1_h2_m3_concurrency_and_vtable_guards();
    test_proton_fallback_substep_caller_filter();
    test_hellforge_05_relocated_4096_entity_manager();
    test_peer_module_lifetime();
    test_peer_titanfall_1p_coordination_and_base_pose_handoff();
    test_sparse_local_slot_zero_network();
    test_weapon_pilot_authority();
    test_atte_boarding();
    test_atte_profile_edges();
    test_atte_retire_during_aim();
    test_mid_ray_invalidation();
    test_atte_optics_floor();
    test_atte_stat_evidence();
    test_atte_chassis_canaries();
    test_atte_convergence();
    test_atte_child_guards();
    test_scaled_weapon_pivot();
    test_atte_restoration();
    test_atte_lambda_budget();
    test_final_camera_target();
    test_live_bug_a_106node_atst_cab_clearance_and_self_hit_skip();
    test_cf775894_hellpod_drop_camera_0x00400AE0_to_0x00000001_handoff();
    test_wide_atst_rig_framing_zoom_tighten_and_hull_cylinder_skip();

    printf("empire-camera-pullback v0.1.16 unit suite: %d checks run, %d failed\n", g_tests_run, g_tests_failed);
    return g_tests_failed == 0 ? 0 : 1;
}

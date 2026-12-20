/*
 * Comprehensive offline C test suite for clonedivers.empire-atst-writer 0.2.14.
 *
 * Verifies:
 *   1. Build 25480438 code pin checking + fail-closed rejection on single-byte mutation
 *   2. hellforge_mod_init SDK-16 and SDK-20 handshakes against loaded empire_atst_writer.dll
 *   3. Joint-aware kinematics on all 15 decoded walking/turning frames (< 1e-5 m error),
 *      proving elimination of 3.793m bind-only limb pivot error and 2.28x joint-0 stride error
 *   4. Full S2c 512B80 -> 5B2990 runtime pipeline + protected functional socket invariance
 *   5. 4 concurrent co-op EXO-45/49 walkers + 1E7CD0 retirement + spawn/destroy slot recycling
 *   6. Cross-world isolation, ABA generation checks, descriptor tamper passthrough, MXCSR & LastError
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <fenv.h>
#include <float.h>
#include <immintrin.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hellforge_mod.h"
#include "atst_writer_core.h"
#include "atst_clip_fixture.h"

static volatile LONG assertion_count;
#define TEST_ASSERT(cond, msg)                                                              \
    do {                                                                                    \
        InterlockedIncrement(&assertion_count);                                              \
        if (!(cond)) {                                                                      \
            fprintf(stderr, "FAIL %s:%d: %s (%s)\n", __FILE__, __LINE__, #cond, (msg));     \
            exit(1);                                                                        \
        }                                                                                   \
    } while (0)

typedef struct {
    unsigned char hdr[0xB0];
    uintptr_t slots[32];
    uint8_t gens[32];
} sim_unit_mgr;

typedef struct {
    unsigned char hdr[0xD8];
    uint64_t resource_id;
    at_render48 worlds[AT_S2C_NODES];
    struct {
        uint16_t type;
        uint16_t parent;
    } topology[AT_S2C_NODES];
} sim_unit;

typedef struct {
    unsigned char queue[0x400];
    unsigned char world[0x700];
    unsigned char mgr[0x80];
    uint32_t handles[64];
    uint32_t map[64];
    uintptr_t objects[64];
    uint32_t types[64];
} sim_render_sys;

typedef struct {
    unsigned char hdr[0x80];
    at_render48 cur[AT_S2C_NODES];
    at_render48 prev[AT_S2C_NODES];
} sim_render_graph;

typedef struct {
    unsigned char bytes[0xE0];
    unsigned char sub[AT_SKIN_GROUPS_COUNT * 40u];
    uint32_t skin_hdr[4];
    uint32_t skin_map[AT_SKIN_BONES_COUNT];
    uint32_t dir_hdr[1 + 2 * AT_SKIN_GROUPS_COUNT];
    uint32_t pal0[8];
    uint32_t pal1[1];
    uint32_t pal2[1];
    uint32_t binds48[AT_SKIN_BONES_COUNT * 12] __attribute__((aligned(16)));
} sim_mesh;

typedef struct {
    unsigned char bytes[0x200];
} sim_pool;

typedef struct {
    sim_unit unit;
    sim_render_graph graph;
    sim_mesh mesh;
    sim_pool pool;
    at_render48 factor[64] __attribute__((aligned(16)));
    at_render48 dst_pool[64] __attribute__((aligned(16)));
    uint32_t handle;
    uint32_t slot_index;
} sim_walker;

static sim_render_sys *g_render_sys = NULL;
static sim_unit_mgr *g_sim_um = NULL;
static uint8_t *g_fake_engine = NULL;
static at_writer_state *g_hook_state = NULL;
static __thread uintptr_t g_last_leaf_addrs[6];
static __thread at_render48 g_last_leaf_snapshots[6][AT_S2C_NODES];
static __thread uint32_t g_last_leaf_count = 0;
static int g_tamper_leaf_palette = 0;
static int g_retire_before_leaf = 0;
static uintptr_t g_retire_world = 0u;
static uint32_t g_retire_handle = 0u;
static uintptr_t g_custom_leaf_rets[2] = {0u, 0u};

static void w_u32(void *base, size_t off, uint32_t val) {
    memcpy((unsigned char *)base + off, &val, sizeof(val));
}

static void w_u64(void *base, size_t off, uint64_t val) {
    memcpy((unsigned char *)base + off, &val, sizeof(val));
}

static uintptr_t fail_pose_read;
static int sim_read(uintptr_t addr, void *buf, size_t sz, void *user) {
    if (addr == fail_pose_read && sz == 64u) { fail_pose_read = 0; return -1; }
    (void)user;
    if (!buf || addr < 0x10000ULL) return -1;
    memcpy(buf, (const void *)addr, sz);
    return 0;
}

static int reject_bulk(uintptr_t addr, void *buf, size_t sz, void *user) {
    if (sz == 512u * sizeof(uintptr_t)) return -1;
    return sim_read(addr, buf, sz, user);
}

static int sim_read_code_ok(uintptr_t addr, void *buf, size_t sz) {
    memcpy(buf, (const void *)addr, sz);
    return 0;
}

static void populate_fake_engine(uint8_t *eng) {
    memset(eng, 0xCC, 0x02000000u);
    for (size_t i = 0; i < sizeof(AT_CODE_PINS) / sizeof(AT_CODE_PINS[0]); i++) {
        memcpy(eng + AT_CODE_PINS[i].rva, AT_CODE_PINS[i].bytes, AT_CODE_PINS[i].size);
    }
}

static void init_render_sys(sim_render_sys *rs, uintptr_t eng_base) {
    memset(rs, 0, sizeof(*rs));
    uintptr_t mgr = (uintptr_t)rs->mgr;
    uintptr_t wld = (uintptr_t)rs->world;
    uintptr_t q = (uintptr_t)rs->queue;
    /* HeaderRead reads manager + 0x10 (80 bytes) */
    w_u64(rs->mgr, 0x10 + 0x00, (uint64_t)q);
    w_u64(rs->mgr, 0x10 + 0x08, (uint64_t)(uintptr_t)rs->handles);
    w_u32(rs->mgr, 0x10 + 0x2C, 64u);
    w_u32(rs->mgr, 0x10 + 0x30, 63u);
    w_u32(rs->mgr, 0x10 + 0x34, 0u);
    w_u32(rs->mgr, 0x10 + 0x3C, 64u);
    w_u64(rs->mgr, 0x10 + 0x48, (uint64_t)(uintptr_t)rs->handles);

    /* queue + 0x80 == world + 0x10, queue + 0x20 == world + 0x550 */
    w_u64(rs->queue, 0x80, (uint64_t)(wld + 0x10u));
    w_u64(rs->queue, 0x20, (uint64_t)(wld + 0x550u));

    /* world + 0x150 back == mgr, Vecs at +0x168/+0x180/+0x1B8 */
    w_u64(rs->world, 0x150, (uint64_t)mgr);
    w_u32(rs->world, 0x168 + 0, 64u);
    w_u32(rs->world, 0x168 + 4, 64u);
    w_u64(rs->world, 0x168 + 8, (uint64_t)(uintptr_t)rs->objects);
    w_u32(rs->world, 0x180 + 0, 64u);
    w_u32(rs->world, 0x180 + 4, 64u);
    w_u64(rs->world, 0x180 + 8, (uint64_t)(uintptr_t)rs->types);
    w_u32(rs->world, 0x1B8 + 0, 64u);
    w_u32(rs->world, 0x1B8 + 4, 64u);
    w_u64(rs->world, 0x1B8 + 8, (uint64_t)(uintptr_t)rs->map);
    (void)eng_base;
}

static void bind_walker(
    sim_walker *w,
    sim_unit_mgr *um,
    sim_render_sys *rs,
    uintptr_t eng_base,
    uint32_t unit_slot,
    uint8_t unit_gen,
    uint32_t handle_idx,
    uint32_t mesh_desc_idx) {
    memset(w, 0, sizeof(*w));
    TEST_ASSERT(handle_idx > 0u && handle_idx < sizeof(rs->handles)/sizeof(rs->handles[0]),
                "bind_walker takes a render index without the live bit");
    TEST_ASSERT(unit_slot < sizeof(um->slots)/sizeof(um->slots[0]) && mesh_desc_idx < AT_MESH_DESC_COUNT,
                "mock walker slot and mesh descriptor");
    w->slot_index = unit_slot;
    w->handle = 64u | handle_idx; /* live bit (64) + slot idx (1..63) */

    w->unit.resource_id = AT_UNIT_RESOURCE_ID;
    w->unit.topology[0].type = 0u;
    w->unit.topology[0].parent = AT_S2C_PARENT[0];
    for (unsigned k = 1u; k < AT_S2C_NODES; k++) {
        w->unit.topology[k].type = 1u;
        w->unit.topology[k].parent = AT_S2C_PARENT[k];
    }
    w_u64(w->unit.hdr, 0x00, (uint64_t)(eng_base + AT_RVA_UNIT_VTABLE));
    w_u64(w->unit.hdr, 0x30, (uint64_t)(uintptr_t)&w->unit.resource_id);
    w_u32(w->unit.hdr, 0x64, w->handle);
    w_u64(w->unit.hdr, 0x68, (uint64_t)((uintptr_t)rs->mgr + 0x10u));
    w_u32(w->unit.hdr, 0x70, AT_S2C_NODES);
    w_u64(w->unit.hdr, 0x88, (uint64_t)(uintptr_t)w->unit.worlds);
    w_u64(w->unit.hdr, 0x98, (uint64_t)(uintptr_t)w->unit.topology);
    w_u32(w->unit.hdr, 0xC8, AT_MESH_DESC_COUNT);

    um->slots[unit_slot] = (uintptr_t)&w->unit;
    um->gens[unit_slot] = unit_gen;

    /* RenderGraph header */
    w_u64(w->graph.hdr, 0x00, (uint64_t)(eng_base + 0x16880B0ULL));
    w_u32(w->graph.hdr, 0x08, 2u);
    w_u32(w->graph.hdr, 0x10, AT_S2C_NODES);
    w_u64(w->graph.hdr, 24u, (uint64_t)(uintptr_t)w->graph.cur);
    w_u64(w->graph.hdr, 48u, (uint64_t)(uintptr_t)w->graph.prev);

    rs->handles[handle_idx] = w->handle;
    rs->map[handle_idx] = handle_idx;
    rs->objects[handle_idx] = (uintptr_t)&w->graph;
    rs->types[handle_idx] = 2u;

    /* Skin, binds, sub-groups */
    memcpy(w->mesh.skin_map, AT_SKIN_BONES, sizeof(AT_SKIN_BONES));
    memcpy(w->mesh.binds48, AT_BINDS_48_U32, sizeof(AT_BINDS_48_U32));
    memcpy(w->mesh.pal0, AT_PALETTE_0, sizeof(AT_PALETTE_0));
    memcpy(w->mesh.pal1, AT_PALETTE_1, sizeof(AT_PALETTE_1));
    memcpy(w->mesh.pal2, AT_PALETTE_2, sizeof(AT_PALETTE_2));

    uintptr_t skin_base = (uintptr_t)w->mesh.skin_hdr;
    w->mesh.skin_hdr[0] = AT_SKIN_BONES_COUNT;
    w->mesh.skin_hdr[1] = 16u;
    w->mesh.skin_hdr[2] = (uint32_t)((uintptr_t)w->mesh.skin_map - skin_base);
    w->mesh.skin_hdr[3] = (uint32_t)((uintptr_t)w->mesh.dir_hdr - skin_base);

    uintptr_t dir_base = (uintptr_t)w->mesh.dir_hdr;
    w->mesh.dir_hdr[0] = AT_SKIN_GROUPS_COUNT;
    w->mesh.dir_hdr[1] = (uint32_t)((uintptr_t)w->mesh.pal0 - dir_base);
    w->mesh.dir_hdr[2] = AT_GROUP_COUNTS[0];
    w->mesh.dir_hdr[3] = (uint32_t)((uintptr_t)w->mesh.pal1 - dir_base);
    w->mesh.dir_hdr[4] = AT_GROUP_COUNTS[1];
    w->mesh.dir_hdr[5] = (uint32_t)((uintptr_t)w->mesh.pal2 - dir_base);
    w->mesh.dir_hdr[6] = AT_GROUP_COUNTS[2];

    uint32_t offsets_at[3][2] = {{0u, 8u}, {9u, 10u}, {11u, 12u}};
    for (unsigned i = 0; i < AT_SKIN_GROUPS_COUNT; i++) {
        w_u32(w->mesh.sub + i * 40u, 24u, i);
        w_u32(w->mesh.sub + i * 40u, 28u, offsets_at[i][0] * 3u);
        w_u32(w->mesh.sub + i * 40u, 32u, offsets_at[i][1] * 3u);
    }

    w_u32(w->mesh.bytes, 0x30, AT_DESC_NODES[mesh_desc_idx]);
    w_u32(w->mesh.bytes, 0x34, w->handle);
    w_u64(w->mesh.bytes, 0x38, (uint64_t)(uintptr_t)&w->graph);
    w_u64(w->mesh.bytes, 0x70, (uint64_t)skin_base);
    w_u64(w->mesh.bytes, 0x80, (uint64_t)(uintptr_t)w->mesh.binds48);
    w_u32(w->mesh.bytes, 0x90, AT_SKIN_GROUPS_COUNT);
    w_u64(w->mesh.bytes, 0x98, (uint64_t)(uintptr_t)w->mesh.sub);
    w_u32(w->mesh.bytes, 0xC8, AT_SKIN_OUTPUT_COUNT);

    /* pool lives at world + 0x318? In tests we point world = pool - 0x318, so set pool pointer matching world + 0x318 */
    /* Wait: our sim_render_sys has fixed world buffer; allocate pool inside rs->world + 0x318! */
    (void)w->pool;
    w_u64(rs->world + 0x318u, 0x170u, (uint64_t)(uintptr_t)w->dst_pool);
    (void)eng_base;
}

static uint32_t sim_leaf_next(
    void *dst,
    const void *factor,
    const void *graph,
    const void *bind,
    const void *palette,
    const void *map,
    uint32_t count) {
    (void)dst;
    (void)factor;
    (void)bind;
    (void)palette;
    (void)map;
    (void)count;
    if (g_last_leaf_count < 6u) {
        uint32_t idx = g_last_leaf_count++;
        g_last_leaf_addrs[idx] = (uintptr_t)graph;
        if (graph) {
            memcpy(g_last_leaf_snapshots[idx], graph, sizeof(g_last_leaf_snapshots[idx]));
        } else {
            memset(g_last_leaf_snapshots[idx], 0, sizeof(g_last_leaf_snapshots[idx]));
        }
    }
    return 0u;
}

static uint32_t sim_skin_next(void *mesh_p, void *pool_p, void *opt_graph) {
    (void)opt_graph;
    sim_mesh *m = (sim_mesh *)mesh_p;
    uintptr_t skin_base = (uintptr_t)m->skin_hdr;
    void *map = (void *)(skin_base + m->skin_hdr[2]);
    void *bind = (void *)m->binds48;
    uintptr_t dir_base = (uintptr_t)m->dir_hdr;
    uintptr_t pool_base = 0;
    memcpy(&pool_base, (unsigned char *)pool_p + 0x170u, sizeof(pool_base));
    void *factor = (void *)(((uintptr_t)pool_p + 15u) & ~(uintptr_t)15u);
    if ((uintptr_t)factor < 0x10000ULL) factor = (void *)m->pal0;

    /* Locate parent graph */
    uintptr_t graph_ptr = 0;
    memcpy(&graph_ptr, m->bytes + 0x38u, 8u);
    const sim_render_graph *rg = (const sim_render_graph *)graph_ptr;

    g_last_leaf_count = 0u;
    if (g_retire_before_leaf) {
        unsigned char pkt[8] = {0};
        w_u32(pkt, 4u, g_retire_handle);
        at_writer_retire_1E7CD0(g_hook_state, g_retire_world, pkt, 0u);
    }
    uint32_t res_off = 0u; /* matches frame reservation == pool_base */
    for (unsigned g = 0; g < AT_SKIN_GROUPS_COUNT; g++) {
        uint32_t q = 0, enc0 = 0, enc1 = 0;
        memcpy(&q, m->sub + g * 40u + 24u, 4u);
        memcpy(&enc0, m->sub + g * 40u + 28u, 4u);
        memcpy(&enc1, m->sub + g * 40u + 32u, 4u);
        const void *pal = (const void *)(dir_base + m->dir_hdr[1u + 2u * q]);
        uint32_t cnt = m->dir_hdr[2u + 2u * q];
        uint32_t offs[2] = {(enc0 / 3u) * 48u, (enc1 / 3u) * 48u};
        const void *arrs[2] = {rg->cur, rg->prev};
        uintptr_t rets[2] = {
            g_custom_leaf_rets[0] ? g_custom_leaf_rets[0] : ((uintptr_t)g_fake_engine + AT_RVA_LEAF_CUR_RET),
            g_custom_leaf_rets[1] ? g_custom_leaf_rets[1] : ((uintptr_t)g_fake_engine + AT_RVA_LEAF_PREV_RET),
        };
        for (unsigned t = 0; t < 2u; t++) {
            const void *call_pal = (g_tamper_leaf_palette && g == 0 && t == 0) ? (const void *)m->pal1 : pal;
            at_writer_leaf_5B2990(
                g_hook_state,
                (void *)(pool_base + offs[t]),
                m->binds48, /* 16-byte aligned factor pointer check */
                arrs[t],
                bind,
                call_pal,
                map,
                cnt,
                rets[t]);
        }
    }
    return res_off;
}

static uint64_t sim_remove_next(uintptr_t world, void *packet, uintptr_t aux) {
    (void)world;
    (void)packet;
    (void)aux;
    return 1ULL;
}

static at_mat4 mat4_from_r48_f(const float v[12]) {
    at_mat4 m;
    memset(&m, 0, sizeof(m));
    for (unsigned k = 0; k < 12; k++) m.v[k] = (double)v[k];
    m.v[15] = 1.0;
    return m;
}

static at_mat4 mul_mat4_host(const at_mat4 *a, const at_mat4 *b) {
    at_mat4 o;
    memset(&o, 0, sizeof(o));
    for (unsigned r = 0; r < 3; r++) {
        for (unsigned c = 0; c < 4; c++) {
            double s = a->v[r * 4 + 0] * b->v[c] +
                       a->v[r * 4 + 1] * b->v[4 + c] +
                       a->v[r * 4 + 2] * b->v[8 + c];
            if (c == 3) s += a->v[r * 4 + 3];
            o.v[r * 4 + c] = s;
        }
    }
    o.v[15] = 1.0;
    return o;
}

static double eval_pose_vertex_err(
    const at_mat4 world_actual_8[8],
    const at_mat4 world_expected_8[8],
    const at_mat4 binds_8[8]) {
    double max_err = 0.0;
    at_mat4 skin_a[8], skin_e[8];
    for (unsigned b = 0; b < 8; b++) {
        skin_a[b] = mul_mat4_host(&world_actual_8[b], &binds_8[b]);
        skin_e[b] = mul_mat4_host(&world_expected_8[b], &binds_8[b]);
    }
    for (unsigned vi = 0; vi < AT_SAMPLE_VERTS; vi++) {
        double pa[3] = {0}, pe[3] = {0};
        const float *p = AT_SAMPLE_POS[vi];
        for (unsigned k = 0; k < 4; k++) {
            double wk = (double)AT_SAMPLE_WGT[vi][k];
            if (wk <= 0.0) continue;
            unsigned b = AT_SAMPLE_BONE8[vi][k];
            for (unsigned r = 0; r < 3; r++) {
                pa[r] += wk * (skin_a[b].v[r * 4 + 0] * p[0] + skin_a[b].v[r * 4 + 1] * p[1] + skin_a[b].v[r * 4 + 2] * p[2] + skin_a[b].v[r * 4 + 3]);
                pe[r] += wk * (skin_e[b].v[r * 4 + 0] * p[0] + skin_e[b].v[r * 4 + 1] * p[1] + skin_e[b].v[r * 4 + 2] * p[2] + skin_e[b].v[r * 4 + 3]);
            }
        }
        double dx = pa[0] - pe[0], dy = pa[1] - pe[1], dz = pa[2] - pe[2];
        double err = sqrt(dx * dx + dy * dy + dz * dz);
        if (err > max_err) max_err = err;
    }
    return max_err;
}

/* Construct S2c 106-node native render48 world array from a 198-joint native local pose + UnitWorld frame. */
static void build_s2c_graph_from_clip(
    const at_rig *rig,
    const float clip_local[198][12],
    const at_mat4 *unit_world,
    at_render48 out_s2c[AT_S2C_NODES]) {
    at_mat4 w198[AT_JOINTS];
    for (unsigned j = 0; j < AT_JOINTS; j++) {
        at_mat4 loc = mat4_from_r48_f(clip_local[j]);
        if (j == 0u) {
            /* Runtime RenderGraph stores UnitWorld at slot 0 (locomotion applied by engine). */
            loc = *unit_world;
        }
        unsigned p = rig->parent[j];
        w198[j] = (p == j) ? loc : mul_mat4_host(&w198[p], &loc);
    }
    for (unsigned k = 0; k < AT_S2C_NODES; k++) {
        at_status st = at_pack(&w198[AT_S2C_ORIG_JOINT[k]], &out_s2c[k]);
        TEST_ASSERT(st == AT_OK, "pack s2c graph");
    }
}

static HfEventCallback g_dll_game_loaded_cb = NULL;
static HfEventCallback g_dll_session_end_cb = NULL;
static uintptr_t g_dll_hook_targets[8];
static int32_t g_dll_hook_priorities[8];
static uint32_t g_dll_hook_count = 0;
static uint32_t g_dll_peer_module_queries = 0;
static uintptr_t g_dll_fake_peer_base = 0;
static size_t g_dll_fake_peer_size = 0;

static int ready_version_seen;
static void mock_hf_log(HfMod *mod, const char *fmt, ...) {
    (void)mod;
    if (strstr(fmt, "ATST_WRITER ready version=0.2.14 ")) ready_version_seen = 1;
}
static const char *mock_hf_build_id(void) { return AT_EXPECTED_BUILD; }
static const char *mock_hf_mod_id(HfMod *mod) {
    (void)mod;
    return "clonedivers.empire-atst-writer";
}
static uint32_t mock_hf_load_phase(HfMod *mod) {
    (void)mod;
    return HF_LOAD_BOOT;
}
static HfListener spawn_listener;
static HfTickCallback writer_tick;
static unsigned manager_polls;
static int mock_hf_read(uintptr_t address, void *buffer, size_t size) {
    if (address == (uintptr_t)g_fake_engine + AT_RVA_UNIT_MANAGER) {
        manager_polls++;
        return -1;
    }
    return sim_read(address, buffer, size, NULL);
}
static uintptr_t mock_hf_module_base(const char *module, size_t *size) {
    if (!module) return 0u;
    if (strcmp(module, "helldivers2.exe") == 0) {
        if (size) *size = 0x02000000u;
        return (uintptr_t)g_fake_engine;
    }
    if (strcmp(module, AT_PEER_LEAF_DLL) == 0) {
        g_dll_peer_module_queries++;
        if (size) *size = g_dll_fake_peer_size;
        return g_dll_fake_peer_base;
    }
    return 0u;
}
static int mock_hf_on(HfMod *mod, HfEvent event, HfEventCallback cb, void *user) {
    (void)mod;
    (void)user;
    if (event == HF_EVENT_GAME_LOADED) g_dll_game_loaded_cb = cb;
    if (event == HF_EVENT_SESSION_END) g_dll_session_end_cb = cb;
    return 0;
}
static uint32_t g_dll_spawn_subscribed = 0;
static int mock_hf_subscribe(HfMod *mod, uint32_t kind, HfListener cb, void *user, int32_t priority) {
    (void)mod;
    (void)user;
    (void)priority;
    if (kind == HF_ON_SPAWN && cb != NULL) { spawn_listener = cb; g_dll_spawn_subscribed++; }
    return 1;
}
static int mock_hf_on_game_thread(HfMod *mod, HfTickCallback cb, void *user) {
    (void)mod;
    writer_tick = cb;
    (void)user;
    return 1;
}
static int mock_hf_hook_ex(HfMod *mod, uintptr_t target, void *detour, void **original, int32_t priority) {
    (void)mod;
    if (!detour || !original || g_dll_hook_count >= 8u) return 1;
    g_dll_hook_targets[g_dll_hook_count] = target;
    g_dll_hook_priorities[g_dll_hook_count] = priority;
    g_dll_hook_count++;
    *original = (void *)(uintptr_t)(0x7FF000001000ULL + g_dll_hook_count * 0x100ULL);
    return 0;
}

static void test_code_pins_and_dll_handshake(uint8_t *eng) {
    uint32_t failed_rva = 0;
    TEST_ASSERT(atst_verify_code_pins(sim_read_code_ok, (uintptr_t)eng, &failed_rva) == 1, "pins valid");

    /* Single-byte mutation must fail closed and report exact RVA */
    eng[AT_RVA_LEAF_SKIN + 5u] ^= 0xFFu;
    TEST_ASSERT(atst_verify_code_pins(sim_read_code_ok, (uintptr_t)eng, &failed_rva) == 0, "pin mutation rejected");
    TEST_ASSERT(failed_rva == AT_RVA_LEAF_SKIN, "reports mutated leaf RVA");
    eng[AT_RVA_LEAF_SKIN + 5u] ^= 0xFFu;

    /* Load actual built DLL and verify hellforge_mod_init + OnGameLoaded hook priorities (-10) & peer lookup */
    HMODULE mod_dll = LoadLibraryA("..\\build\\empire_atst_writer.dll");
    TEST_ASSERT(mod_dll != NULL, "load compiled empire_atst_writer.dll");
    typedef int (*init_fn_t)(const HfApi *, HfMod *);
    init_fn_t init_fn = (init_fn_t)GetProcAddress(mod_dll, "hellforge_mod_init");
    TEST_ASSERT(init_fn != NULL, "hellforge_mod_init exported");
    TEST_ASSERT(init_fn(NULL, NULL) != 0, "NULL api refused");

    HfApi api;
    memset(&api, 0, sizeof(api));
    api.version = HF_MOD_SDK_VERSION;
    api.size = sizeof(api);
    api.log = mock_hf_log;
    api.build_id = mock_hf_build_id;
    api.mod_id = mock_hf_mod_id;
    api.load_phase = mock_hf_load_phase;
    api.read = mock_hf_read;
    api.read_code = sim_read_code_ok;
    api.module_base = mock_hf_module_base;
    api.on = mock_hf_on;
    api.on_game_thread = mock_hf_on_game_thread;
    api.subscribe = mock_hf_subscribe;
    api.hook_ex = mock_hf_hook_ex;
    const HfApi *fake_mod_slot = &api;

    g_dll_game_loaded_cb = NULL;
    g_dll_session_end_cb = NULL;
    g_dll_hook_count = 0;
    g_dll_spawn_subscribed = 0;
    g_dll_peer_module_queries = 0;
    g_dll_fake_peer_base = 0x7FFE12340000ULL;
    g_dll_fake_peer_size = 0x28000u;

    api.version = 15u;
    TEST_ASSERT(init_fn(&api, (HfMod *)&fake_mod_slot) != 0, "hellforge_mod_init refuses SDK < 16");
    api.version = 16u;
    TEST_ASSERT(init_fn(&api, (HfMod *)&fake_mod_slot) == 0, "hellforge_mod_init valid SDK-16 handshake");
    g_dll_game_loaded_cb = NULL;
    g_dll_session_end_cb = NULL;
    api.version = 20u;
    TEST_ASSERT(init_fn(&api, (HfMod *)&fake_mod_slot) == 0, "hellforge_mod_init forward-compatible SDK-20 handshake");
    TEST_ASSERT(g_dll_game_loaded_cb != NULL && g_dll_session_end_cb != NULL, "registered load & session callbacks");
    g_dll_game_loaded_cb((HfMod *)&fake_mod_slot, HF_EVENT_GAME_LOADED, NULL);
    TEST_ASSERT(ready_version_seen, "loaded DLL reports the 0.2.14 writer");
    TEST_ASSERT(g_dll_hook_count == 4u, "OnGameLoaded registered all 4 hooks (leaf, skin, retire, camera_step)");
    TEST_ASSERT(g_dll_spawn_subscribed == 1u, "OnGameLoaded subscribed to HF_ON_SPAWN burst trigger");
    TEST_ASSERT(g_dll_hook_targets[0] == (uintptr_t)eng + AT_RVA_LEAF_SKIN && g_dll_hook_priorities[0] == -10,
                "5B2990 hooked at priority -10");
    TEST_ASSERT(g_dll_hook_targets[1] == (uintptr_t)eng + AT_RVA_SKIN_JOB && g_dll_hook_priorities[1] == -10,
                "512B80 hooked at priority -10");
    TEST_ASSERT(g_dll_hook_targets[2] == (uintptr_t)eng + AT_RVA_RENDER_REMOVE && g_dll_hook_priorities[2] == -10,
                "1E7CD0 hooked at priority -10");
    TEST_ASSERT(g_dll_hook_targets[3] == (uintptr_t)eng + AT_RVA_CAMERA_STEP && g_dll_hook_priorities[3] == -15,
                "689BC0 camera step hooked at priority -15 after camera pullback and before cockpit HUD");
    TEST_ASSERT(g_dll_peer_module_queries == 1u, "OnGameLoaded queried lego_compact_leaf_writer.dll module_base");
    HfMod *mock = (HfMod *)&fake_mod_slot;
    HfSpawnEvent spawn = {{sizeof spawn, HF_ON_SPAWN, 1}, 1, 1, 0xDEADBEEFULL, 1};
    TEST_ASSERT(writer_tick && spawn_listener, "SDK callbacks captured");
    for (unsigned i = 0; i < 120; i++) writer_tick(mock, 0.016f, NULL);
    manager_polls = 0;
    for (unsigned i = 0; i < 90; i++) {
        spawn_listener(mock, (const HfEventInfo *)&spawn, NULL);
        writer_tick(mock, 0.016f, NULL);
    }
    TEST_ASSERT(manager_polls < 90, "continuous infantry spawns allow steady polling");
    spawn.resource = AT_UNIT_EXO49_RESOURCE_ID;
    spawn_listener(mock, (const HfEventInfo *)&spawn, NULL);
    manager_polls = 0;
    for (unsigned i = 0; i < 90; i++) writer_tick(mock, 0.016f, NULL);
    TEST_ASSERT(manager_polls == 90, "walker spawn triggers full discovery burst");
    g_dll_session_end_cb(mock, HF_EVENT_SESSION_END, NULL);

    FreeLibrary(mod_dll);
    printf("[PASS] test_code_pins_and_dll_handshake\n");
}

static void eval_hinge_point(const at_mat4 *w, const at_mat4 *inv_w0, const double h0[3], double out[3]) {
    at_mat4 t = mul_mat4_host(w, inv_w0);
    out[0] = t.v[0] * h0[0] + t.v[1] * h0[1] + t.v[2]  * h0[2] + t.v[3];
    out[1] = t.v[4] * h0[0] + t.v[5] * h0[1] + t.v[6]  * h0[2] + t.v[7];
    out[2] = t.v[8] * h0[0] + t.v[9] * h0[1] + t.v[10] * h0[2] + t.v[11];
}

static double dist3_host(const double a[3], const double b[3]) {
    double dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return sqrt(dx * dx + dy * dy + dz * dz);
}

static double determinant3(const at_mat4 *m) {
    const double *v = m->v;
    return v[0]*(v[5]*v[10] - v[6]*v[9]) - v[1]*(v[4]*v[10] - v[6]*v[8]) +
           v[2]*(v[4]*v[9] - v[5]*v[8]);
}

static void assert_orthonormal_rigid_skin_transform(const at_mat4 *w, const at_mat4 *inv_w0, const char *label) {
    at_mat4 t = mul_mat4_host(w, inv_w0);
    double det = determinant3(&t);
    TEST_ASSERT(fabs(det - 1.0) < 1e-6, label);
    for (unsigned a = 0; a < 3; a++) {
        for (unsigned b = 0; b < 3; b++) {
            double g = t.v[0 * 4 + a] * t.v[0 * 4 + b] +
                       t.v[1 * 4 + a] * t.v[1 * 4 + b] +
                       t.v[2 * 4 + a] * t.v[2 * 4 + b];
            TEST_ASSERT(fabs(g - (a == b ? 1.0 : 0.0)) < 1e-6, label);
        }
    }
}

static const double leg_pins[2][3][3] = {
    {{ .9350,-1.8291,4.9290}, { 1.6067,-2.66245,4.6216}, { 1.5600,-1.8912,.5084}},
    {{-.9350,-1.8201,4.9382}, {-1.6359,-2.8032, 4.5783}, {-1.5637,-1.8916,.45115}}
};

static double check_all_six_leg_hinges(const at_rig *rig, const at_mat4 world_198[AT_JOINTS]) {
    double max_gap = 0;
    for (unsigned side = 0; side < 2; ++side) {
        const double (*pins)[3] = leg_pins[side];
        unsigned thigh = 1+3*side;
        double joint[3][3];
        for (unsigned k = 0; k < 3; ++k) {
            unsigned child = thigh+k, parent = k ? child-1 : 0;
            double other[3];
            eval_hinge_point(&world_198[AT_SKIN_ORIG_JOINTS[parent]], &rig->inv_auth_world_skin[parent],
                             pins[k], other);
            eval_hinge_point(&world_198[AT_SKIN_ORIG_JOINTS[child]], &rig->inv_auth_world_skin[child],
                             pins[k], joint[k]);
            max_gap = fmax(max_gap, dist3_host(joint[k], other));
            assert_orthonormal_rigid_skin_transform(&world_198[AT_SKIN_ORIG_JOINTS[child]],
                &rig->inv_auth_world_skin[child], "leg bone rigid transform orthonormal det==+1");
        }
        at_mat4 upper = mul_mat4_host(&world_198[AT_SKIN_ORIG_JOINTS[thigh]], &rig->inv_auth_world_skin[thigh]);
        at_mat4 lower = mul_mat4_host(&world_198[AT_SKIN_ORIG_JOINTS[thigh+1]], &rig->inv_auth_world_skin[thigh+1]);
        for (unsigned k = 0; k < 3; ++k)
            TEST_ASSERT(fabs(upper.v[4*k]-lower.v[4*k]) < 2e-6, "one physical axle on both links");
        for (unsigned k = 0; k < 2; ++k) {
            double along = 0;
            for (unsigned j = 0; j < 3; ++j) along += upper.v[4*j]*(joint[k+1][j]-joint[k][j]);
            double length = dist3_host(joint[k+1], joint[k]);
            double yz = hypot(pins[k+1][1]-pins[k][1], pins[k+1][2]-pins[k][2]);
            TEST_ASSERT(fabs(along - (pins[k+1][0]-pins[k][0])) < 2e-5 &&
                        fabs(sqrt(length*length-along*along)-yz) < 2e-5, "authored lateral offsets and l1/l2");
        }
    }
    return max_gap;
}

static void check_native_sockets(const at_render48 *actual, const at_render48 *native) {
    for (unsigned k = 0; k < AT_S2C_NODES; ++k) {
        unsigned b = 0;
        while (b < AT_SKIN_BONES_COUNT && AT_SKIN_BONES[b] != k) ++b;
        if (b == AT_SKIN_BONES_COUNT)
            TEST_ASSERT(!memcmp(&actual[k], &native[k], sizeof(at_render48)), "non-skin node unchanged");
    }
}

static void test_clip_pose_and_pipeline_accuracy(at_writer_state *ws, sim_unit_mgr *um, sim_render_sys *rs) {
    at_mat4 binds_8[8];
    for (unsigned b = 0; b < 8; b++) {
        at_render48 r;
        memcpy(r.v, AT_BINDS_48_U32[b], sizeof(r.v));
        TEST_ASSERT(at_unpack(&r, &binds_8[b]) == AT_OK, "unpack bind");
    }

    sim_walker w0;
    bind_walker(&w0, um, rs, (uintptr_t)g_fake_engine, 0u, 1u, 1u, 0u);
    TEST_ASSERT(at_writer_tick(ws, 16u) == 1u, "admit test walker");

    /* Part A: Offline clip pose retargeting across all 15 walk/turn poses (with joint-0 stride + 2-bone hock lock) */
    double max_torso_cab_err = 0.0;
    double max_hinge_gap = 0.0;
    double max_old_fk_knee_tear = 0.0;
    double max_bind_only_err = 0.0;
    double peak_lift = 0, peak_raw = 0, peak_bob = 0;
    unsigned swings = 0;
    for (unsigned p = 0; p < AT_CLIP_POSE_COUNT; p++) {
        const at_clip_pose_sample *cur_s = &AT_CLIP_POSES[p];
        const at_clip_pose_sample *prev_s = &AT_CLIP_POSES[(p + AT_CLIP_POSE_COUNT - 1u) % AT_CLIP_POSE_COUNT];
        at_pair pair;
        for (unsigned j = 0; j < AT_JOINTS; j++) {
            pair.current.local[j] = mat4_from_r48_f(cur_s->native_local[j]);
            pair.previous.local[j] = mat4_from_r48_f(prev_s->native_local[j]);
        }
        at_retarget_result retarg;
        TEST_ASSERT(at_retarget_pair(&ws->rig, &pair, &retarg) == AT_OK, "at_retarget_pair");

        double gap = check_all_six_leg_hinges(&ws->rig, retarg.world[0]);
        if (gap > max_hinge_gap) max_hinge_gap = gap;

        /* Verify old non-IK FK tore reverse-hock knees apart on these walk/turn clips while new IK has 0.000m tear */
        static const double H_KNEE_R[3] = {  1.6067, -2.66245, 4.6216 };
        at_mat4 old_th = mat4_from_r48_f(cur_s->expected_world[20]);
        at_mat4 old_sh = mat4_from_r48_f(cur_s->expected_world[34]);
        double old_kp[3], old_kc[3];
        eval_hinge_point(&old_th, &ws->rig.inv_auth_world_skin[1], H_KNEE_R, old_kp);
        eval_hinge_point(&old_sh, &ws->rig.inv_auth_world_skin[2], H_KNEE_R, old_kc);
        double old_tear = dist3_host(old_kp, old_kc);
        if (old_tear > max_old_fk_knee_tear) max_old_fk_knee_tear = old_tear;

        /* The clips carry a small uniform scale. Independently normalize
         * their axes and account for the same Z correction on boss and cab. */
        at_mat4 root = mat4_from_r48_f(cur_s->expected_world[0]);
        at_mat4 rest = mul_mat4_host(&root, &ws->rig.auth_world_198[13]);
        double bob = cur_s->expected_world[13][11] - rest.v[11];
        peak_bob = fmax(peak_bob, fabs(retarg.world[0][13].v[11] - rest.v[11]));
        at_mat4 boss = {0};
        for (unsigned idx = 0; idx < 2; idx++) {
            unsigned j = (idx == 0) ? 13u : 66u;
            at_mat4 exp_m = mat4_from_r48_f(cur_s->expected_world[j]);
            for (unsigned col = 0; col < 3; ++col) {
                double n = hypot(hypot(exp_m.v[col], exp_m.v[col+4]), exp_m.v[col+8]);
                for (unsigned row = 0; row < 3; ++row) exp_m.v[4*row+col] /= n;
            }
            exp_m.v[11] -= .36*bob;
            if (!idx) boss = exp_m;
            assert_orthonormal_rigid_skin_transform(&retarg.world[0][j],
                &ws->rig.inv_auth_world_skin[idx ? 7 : 0], "rigid clip body");
            for (unsigned k = 0; k < 12; k++) {
                double d = fabs(retarg.world[0][j].v[k] - exp_m.v[k]);
                if (d > max_torso_cab_err) max_torso_cab_err = d;
            }
        }

        for (unsigned side = 0; side < 2; ++side) {
            const double *pin = leg_pins[side][2];
            unsigned b = side ? 6 : 3, j = AT_SKIN_ORIG_JOINTS[b];
            double fk[3], actual[3];
            eval_hinge_point(&retarg.world[0][j], &ws->rig.inv_auth_world_skin[b], pin, actual);
            for (unsigned row = 0; row < 3; ++row) {
                fk[row] = cur_s->expected_world[j][4*row+3];
                for (unsigned k = 0; k < 3; ++k)
                    fk[row] += boss.v[4*row+k]*(pin[k] - ws->rig.auth_world_198[j].v[4*k+3]);
            }
            double z0 = root.v[10]*pin[2] + root.v[11];
            double lift = fk[2] - z0;
            if (lift > .1) {
                ++swings;
                peak_raw = fmax(peak_raw, lift);
                peak_lift = fmax(peak_lift, actual[2]-z0);
                TEST_ASSERT(fabs(actual[2]-z0-.62*lift/hypot(1, lift/3)) < 1e-5,
                            "decoded airborne ankle follows the soft lift curve");
                TEST_ASSERT(hypot(actual[0]-fk[0], actual[1]-fk[1]) < 1e-5,
                            "airborne stride retains both horizontal components");
            }
        }

        at_mat4 exp_8[8], nat_8[8];
        at_mat4 w_nat198[AT_JOINTS];
        for (unsigned j = 0; j < AT_JOINTS; j++) {
            unsigned par = ws->rig.parent[j];
            w_nat198[j] = (par == j) ? pair.current.local[j] : mul_mat4_host(&w_nat198[par], &pair.current.local[j]);
        }
        at_mat4 auth_rest_198[AT_JOINTS], nat_rest_198[AT_JOINTS], reanchor_bind[8];
        for (unsigned j = 0; j < AT_JOINTS; j++) {
            at_mat4 nr = mat4_from_r48_f(AT_NAT_LOCAL_198[j]);
            at_mat4 ar = mat4_from_r48_f(AT_AUTH_LOCAL_198[j]);
            unsigned par = ws->rig.parent[j];
            nat_rest_198[j] = (par == j) ? nr : mul_mat4_host(&nat_rest_198[par], &nr);
            auth_rest_198[j] = (par == j) ? ar : mul_mat4_host(&auth_rest_198[par], &ar);
        }
        for (unsigned b = 0; b < 8; b++) {
            unsigned j = AT_SKIN_ORIG_JOINTS[b];
            exp_8[b] = mat4_from_r48_f(cur_s->expected_world[j]);
            at_mat4 inv_nr;
            TEST_ASSERT(at_inv_affine(&nat_rest_198[j], &inv_nr) == AT_OK, "inv_nr");
            at_mat4 delta = mul_mat4_host(&inv_nr, &auth_rest_198[j]);
            reanchor_bind[b] = mul_mat4_host(&delta, &binds_8[b]);
            nat_8[b] = w_nat198[j];
        }
        double bind_err = eval_pose_vertex_err(nat_8, exp_8, reanchor_bind);
        if (bind_err > max_bind_only_err) max_bind_only_err = bind_err;
    }
    printf("[INFO] 15-pose walk/turn torso/cab_err=%.9e m, max_hinge_gap=%.9e m (vs old FK knee tear=%.4f m), bind_only_err=%.4f m\n",
           max_torso_cab_err, max_hinge_gap, max_old_fk_knee_tear, max_bind_only_err);
    TEST_ASSERT(max_torso_cab_err < 1e-5, "torso & cab walk/turn pose accuracy < 1e-5 m");
    TEST_ASSERT(max_hinge_gap < 1e-9, "exact 0.000m digitigrade hinge lock across all 15 walk/turn poses");
    TEST_ASSERT(max_old_fk_knee_tear > 0.25, "confirms old FK hock knee tear eliminated");
    TEST_ASSERT(max_bind_only_err > 3.79, "confirms >3.79m bind-only error eliminated");
    TEST_ASSERT(swings == 10 && peak_raw > 1.47 && peak_lift > .81 && peak_lift < .84 &&
                peak_bob > .39 && peak_bob < .40, "exercise the largest steps and crouch in the decoded clips");
    printf("[GAIT] swings=%u raw_peak=%.5f m solved_peak=%.5f m pelvis_peak=%.5f m\n",
           swings, peak_raw, peak_lift, peak_bob);

    /* Part B: Full 512B80 -> 5B2990 runtime pipeline SE(3) equivariance on all 15 poses under yawed UnitWorld (< 1e-5 m)
     * plus far-field (120.5, -45.25, 8.75) mission translation float32 quantization verification */
    at_mat4 id_uw = {{ 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }};
    double yaw = 0.64577; /* ~37 deg */
    at_mat4 rotated_origin = {{
        cos(yaw), -sin(yaw), 0.0, 0.0,
        sin(yaw),  cos(yaw), 0.0, 0.0,
        0.0,       0.0,      1.0, 0.0,
        0.0,       0.0,      0.0, 1.0
    }};
    at_mat4 mission_world = {{
        cos(yaw), -sin(yaw), 0.0, 120.5,
        sin(yaw),  cos(yaw), 0.0, -45.25,
        0.0,       0.0,      1.0,  8.75,
        0.0,       0.0,      0.0,  1.0
    }};
    double max_hook_err = 0.0;
    double max_far_err = 0.0;
    for (unsigned pass = 0; pass < 2u; pass++) {
        const at_mat4 *uw = (pass == 0u) ? &rotated_origin : &mission_world;
        for (unsigned p = 0; p < AT_CLIP_POSE_COUNT; p++) {
            const at_clip_pose_sample *cur_s = &AT_CLIP_POSES[p];
            const at_clip_pose_sample *prev_s = &AT_CLIP_POSES[(p + AT_CLIP_POSE_COUNT - 1u) % AT_CLIP_POSE_COUNT];

            at_render48 ref_cur_s2c[AT_S2C_NODES], ref_prev_s2c[AT_S2C_NODES];
            at_private_graph ref_priv;
            build_s2c_graph_from_clip(&ws->rig, cur_s->native_local, &id_uw, ref_cur_s2c);
            build_s2c_graph_from_clip(&ws->rig, prev_s->native_local, &id_uw, ref_prev_s2c);
            TEST_ASSERT(at_evaluate_s2c_pair(&ws->rig, ref_cur_s2c, ref_prev_s2c, AT_S2C_NODES, &ref_priv) == AT_OK,
                        "reference model-space s2c evaluation");

            build_s2c_graph_from_clip(&ws->rig, cur_s->native_local, uw, w0.graph.cur);
            build_s2c_graph_from_clip(&ws->rig, prev_s->native_local, uw, w0.graph.prev);

            at_receipt rec;
            at_writer_dispatch_512B80(
                ws, &w0.mesh, (void *)(rs->world + 0x318u), &w0.graph,
                (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);

            TEST_ASSERT(rec.seen == 6u && rec.replaced == 6u && rec.failure == 0u, "all 6 leaf calls replaced");
            TEST_ASSERT(rec.allocation_ok == 1u && rec.environment_ok == 1u, "alloc & csr ok");
            TEST_ASSERT(g_last_leaf_count == 6u, "6 leaf hooks observed");
            TEST_ASSERT(g_last_leaf_addrs[0] != (uintptr_t)w0.graph.cur &&
                        g_last_leaf_addrs[1] != (uintptr_t)w0.graph.prev,
                        "substituted private S2c graph used");
            const at_render48 *sub_cur = g_last_leaf_snapshots[0];

            check_native_sockets(sub_cur, w0.graph.cur);
            check_native_sockets(g_last_leaf_snapshots[1], w0.graph.prev);

            at_mat4 exp_8[8], act_8[8];
            for (unsigned b = 0; b < 8; b++) {
                at_mat4 ref_m;
                TEST_ASSERT(at_unpack(&ref_priv.graph[0][AT_SKIN_BONES[b]], &ref_m) == AT_OK, "unpack ref model");
                exp_8[b] = mul_mat4_host(uw, &ref_m);
                TEST_ASSERT(at_unpack(&sub_cur[AT_SKIN_BONES[b]], &act_8[b]) == AT_OK, "unpack substituted");
            }
            double err = eval_pose_vertex_err(act_8, exp_8, binds_8);
            if (pass == 0u) {
                if (err > max_hook_err) max_hook_err = err;
            } else {
                if (err > max_far_err) max_far_err = err;
            }
        }
    }
    TEST_ASSERT(max_hook_err < 1e-5, "512B80->5B2990 rotated UnitWorld pose accuracy < 1e-5 m");
    TEST_ASSERT(max_far_err < 2e-5, "512B80->5B2990 129m far-field mission pose accuracy < 2e-5 m");
    printf("[PASS] test_clip_pose_and_pipeline_accuracy yawed_hook_max_err=%.9e m (< 1e-5 m), far_129m_max_err=%.9e m\n",
           max_hook_err, max_far_err);
}

static void reset_fixture(at_writer_state *s) {
    AcquireSRWLockExclusive(&s->pilot_step_lock);
    AcquireSRWLockExclusive(&s->lock);
    at_writer_shutdown(s);
    TEST_ASSERT(!s->ready && !s->pilot.mounts_armed && !s->pilot.active_mount_count,
                "shutdown disarms even with both writer locks held");
    ReleaseSRWLockExclusive(&s->lock);
    ReleaseSRWLockExclusive(&s->pilot_step_lock);
    /* Only the single-threaded fixture reuses a stopped writer. */
    at_registry_reset(&s->reg);
    s->pilot_hide_count = 0u;
    memset(s->pilot_hide_entries, 0, sizeof(s->pilot_hide_entries));
    memset(s->pilot.slots, 0, sizeof(s->pilot.slots));
    memset(s->pilot.weapon_slots, 0, sizeof(s->pilot.weapon_slots));
    s->pilot.last_world = 0u;
    at_writer_republish_fast_locked(s);
}

static void test_four_coop_walkers_and_slot_recycling(at_writer_state *ws, sim_unit_mgr *um, sim_render_sys *rs) {
    /* Reset cleanly */
    reset_fixture(ws);
    memset(um->slots, 0, sizeof(um->slots));
    memset(um->gens, 0, sizeof(um->gens));
    InterlockedExchange(&ws->ready, 1);
    __atomic_store_n(&ws->pilot.mounts_armed, 1u, __ATOMIC_RELEASE);

    sim_walker walkers[4];
    double yaws[4] = {0.0, 0.5, 1.2, -0.9};
    for (unsigned i = 0; i < 4u; i++) {
        bind_walker(&walkers[i], um, rs, (uintptr_t)g_fake_engine, i, (uint8_t)(10u + i), 10u + i, i % 8u);
        at_mat4 mw = {{
            cos(yaws[i]), -sin(yaws[i]), 0.0, 10.0 * (double)i,
            sin(yaws[i]),  cos(yaws[i]), 0.0, -5.0 * (double)i,
            0.0,           0.0,          1.0, 2.0,
            0.0,           0.0,          0.0, 1.0
        }};
        build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[(i * 3u) % AT_CLIP_POSE_COUNT].native_local, &mw, walkers[i].graph.cur);
        build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[(i * 3u + 1u) % AT_CLIP_POSE_COUNT].native_local, &mw, walkers[i].graph.prev);
    }

    /* Admit all 4 concurrent walkers via WriterTick (never UnitManager-scanning inside 512B80) */
    TEST_ASSERT(at_writer_tick(ws, 0u) == 4u, "tick admits all 4 walkers");
    for (unsigned i = 0; i < 4u; i++) {
        at_receipt rec;
        at_writer_dispatch_512B80(
            ws, &walkers[i].mesh, (void *)(rs->world + 0x318u), &walkers[i].graph,
            (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
        TEST_ASSERT(rec.seen == 6u && rec.replaced == 6u && rec.failure == 0u, "4-walker concurrent draw");
        TEST_ASSERT(ws->reg.slots[i].occupied == 1u && ws->reg.slots[i].graph_handle == walkers[i].handle,
                    "occupied expected slot");
    }
    TEST_ASSERT(ws->reg.admissions == 4u, "4 admitted");

    /* 5th simultaneous live walker fails closed cleanly without disturbing slots 0..3 */
    sim_walker w5_extra;
    bind_walker(&w5_extra, um, rs, (uintptr_t)g_fake_engine, 4u, 20u, 20u, 0u);
    at_mat4 id = {{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
    build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[0].native_local, &id, w5_extra.graph.cur);
    build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[0].native_local, &id, w5_extra.graph.prev);
    TEST_ASSERT(at_writer_tick(ws, 0u) == 0u, "5th walker refused by tick at 4-walker cap");
    at_receipt rec5;
    at_writer_dispatch_512B80(
        ws, &w5_extra.mesh, (void *)(rs->world + 0x318u), &w5_extra.graph,
        (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec5);
    TEST_ASSERT(rec5.replaced == 0u && g_last_leaf_addrs[0] == (uintptr_t)w5_extra.graph.cur, "5th live fails closed");
    TEST_ASSERT(ws->reg.capacity_refusals >= 1u, "capacity refusal recorded");

    /* Cross-world 1E7CD0 isolation: retiring wrong world leaves slot 1 intact */
    unsigned char pkt[8];
    w_u32(pkt, 4u, walkers[1].handle);
    at_writer_retire_1E7CD0(ws, (uintptr_t)rs->world + 0x1000u, pkt, 0u);
    TEST_ASSERT(ws->reg.slots[1].occupied == 1u, "cross-world retire ignored");

    TEST_ASSERT(ws->reg.slots[1].leg_history.revision != 0, "cross-world retire preserves history");
    /* Real 1E7CD0 retire of walker 1 + destroy slot 1 in UnitManager */
    uint32_t old_epoch1 = ws->reg.slots[1].epoch;
    at_writer_retire_1E7CD0(ws, (uintptr_t)rs->world, pkt, 0u);
    TEST_ASSERT(ws->reg.slots[1].occupied == 0u && ws->reg.slots[1].epoch == old_epoch1 + 1u,
                "walker 1 retired & epoch bumped");
    at_leg_history empty = {0};
    TEST_ASSERT(!memcmp(&ws->reg.slots[1].leg_history, &empty, sizeof(empty)), "retired history cleared");
    um->slots[1] = 0u;
    um->gens[1]++;

    /* Move walker 5 into UnitManager slot 1 -> lowest-free-slot recycles slot 1 with bumped epoch! */
    bind_walker(&walkers[1], um, rs, (uintptr_t)g_fake_engine, 1u, um->gens[1], 25u, 2u);
    at_mat4 mw_rec = {{1,0,0,33.0, 0,1,0,44.0, 0,0,1,5.0, 0,0,0,1}};
    build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[7].native_local, &mw_rec, walkers[1].graph.cur);
    build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[6].native_local, &mw_rec, walkers[1].graph.prev);
    TEST_ASSERT(at_writer_tick(ws, 0u) == 1u, "tick recycles slot 1");
    at_receipt rec_new1;
    at_writer_dispatch_512B80(
        ws, &walkers[1].mesh, (void *)(rs->world + 0x318u), &walkers[1].graph,
        (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec_new1);
    TEST_ASSERT(rec_new1.replaced == 6u && ws->reg.slots[1].occupied == 1u, "slot 1 recycled");
    TEST_ASSERT(ws->reg.slots[1].epoch > old_epoch1 + 1u, "epoch monotonically advanced on readmit");
    TEST_ASSERT(ws->reg.slots[1].graph_handle == walkers[1].handle, "new handle bound");

    /* ABA generation guard on slot 2: bump generation without calling 1E7CD0 -> detected & evicted cleanly */
    um->gens[2]++;
    at_receipt rec_aba;
    at_writer_dispatch_512B80(
        ws, &walkers[2].mesh, (void *)(rs->world + 0x318u), &walkers[2].graph,
        (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec_aba);
    TEST_ASSERT(rec_aba.replaced == 0u && ws->reg.slots[2].occupied == 0u, "ABA generation mismatch scavenged");
    TEST_ASSERT(ws->reg.scavenged >= 1u, "scavenge counter incremented");

    printf("[PASS] test_four_coop_walkers_and_slot_recycling\n");
}

static void test_fail_closed_and_env_preservation(at_writer_state *ws, sim_unit_mgr *um, sim_render_sys *rs) {
    reset_fixture(ws);
    memset(um->slots, 0, sizeof(um->slots));
    memset(um->gens, 0, sizeof(um->gens));
    InterlockedExchange(&ws->ready, 1);
    __atomic_store_n(&ws->pilot.mounts_armed, 1u, __ATOMIC_RELEASE);

    sim_walker w;
    bind_walker(&w, um, rs, (uintptr_t)g_fake_engine, 0u, 1u, 1u, 0u);
    at_mat4 id = {{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
    build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[0].native_local, &id, w.graph.cur);
    build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[0].native_local, &id, w.graph.prev);
    TEST_ASSERT(at_writer_tick(ws, 0u) == 1u, "admit walker for fail-closed test");

    /* 1. Foreign caller RVA -> passthrough */
    at_receipt rec;
    uint32_t saved_csr = _mm_getcsr();
    SetLastError(0x1337BEEFu);
    _mm_setcsr((saved_csr & ~0x6000u) | 0x4000u); /* Round +inf */
    at_writer_dispatch_512B80(
        ws, &w.mesh, (void *)(rs->world + 0x318u), &w.graph,
        (uintptr_t)g_fake_engine + 0x123456u, &rec);
    TEST_ASSERT(GetLastError() == 0x1337BEEFu, "LastError preserved on passthrough");
    TEST_ASSERT((_mm_getcsr() & 0x6000u) == 0x4000u, "MXCSR rounding preserved on passthrough");
    _mm_setcsr(saved_csr);
    TEST_ASSERT(ws->caller_rejects >= 1u && rec.replaced == 0u, "foreign caller passthrough");

    /* 2. Foreign UNIT resource -> rejected */
    w.unit.resource_id = 0xDEADBEEFCAFEBABEULL;
    at_writer_dispatch_512B80(
        ws, &w.mesh, (void *)(rs->world + 0x318u), &w.graph,
        (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
    TEST_ASSERT(rec.replaced == 0u && g_last_leaf_addrs[0] == (uintptr_t)w.graph.cur, "foreign resource untouched");
    w.unit.resource_id = AT_UNIT_RESOURCE_ID;
    TEST_ASSERT(at_writer_tick(ws, 0u) == 1u, "re-admit walker after foreign-resource scavenge");

    /* 3. Mid-leaf palette tamper -> 5B2990 fails closed and passes native graph through */
    g_tamper_leaf_palette = 1;
    SetLastError(0xCAFE0001u);
    at_writer_dispatch_512B80(
        ws, &w.mesh, (void *)(rs->world + 0x318u), &w.graph,
        (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
    g_tamper_leaf_palette = 0;
    TEST_ASSERT(GetLastError() == 0xCAFE0001u, "LastError preserved across active substitution");
    TEST_ASSERT(_mm_getcsr() == saved_csr, "MXCSR preserved across active substitution");
    TEST_ASSERT(rec.failure != 0u && rec.replaced == 0u && g_last_leaf_addrs[0] == (uintptr_t)w.graph.cur,
                "tampered leaf palette fails closed");

    /* 4. Mutated bind matrix -> capture_rejects passthrough */
    w.mesh.binds48[0] ^= 1u;
    at_writer_dispatch_512B80(
        ws, &w.mesh, (void *)(rs->world + 0x318u), &w.graph,
        (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
    TEST_ASSERT(ws->capture_rejects >= 1u && rec.replaced == 0u, "mutated bind matrix rejected");

    printf("[PASS] test_fail_closed_and_env_preservation\n");
}

typedef struct {
    uintptr_t base;
    size_t size;
    int available;
    uint32_t calls;
} sim_peer_ctx;

static uintptr_t sim_peer_lookup_cb(const char *module_name, size_t *out_size, void *user) {
    sim_peer_ctx *ctx = (sim_peer_ctx *)user;
    if (!ctx || !module_name || strcmp(module_name, AT_PEER_LEAF_DLL) != 0) return 0u;
    ctx->calls++;
    if (!ctx->available) return 0u;
    if (out_size) *out_size = ctx->size;
    return ctx->base;
}

static void test_peer_hook_chaining_and_lazy_lookup(at_writer_state *ws, sim_unit_mgr *um, sim_render_sys *rs) {
    reset_fixture(ws);
    memset(um->slots, 0, sizeof(um->slots));
    at_writer_set_peer_lookup(ws, NULL, NULL);
    g_custom_leaf_rets[0] = 0u;
    g_custom_leaf_rets[1] = 0u;
    InterlockedExchange(&ws->ready, 1);

    sim_walker w;
    bind_walker(&w, um, rs, (uintptr_t)g_fake_engine, 0u, 1u, 1u, 0u);
    at_mat4 id = {{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
    build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[2].native_local, &id, w.graph.cur);
    build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[1].native_local, &id, w.graph.prev);
    TEST_ASSERT(at_writer_tick(ws, 0u) == 1u, "admit walker for peer hook test");

    /* 1. Solo caller RVAs: normal (opt_graph != NULL) and rest (opt_graph == NULL) both succeed */
    at_receipt rec;
    at_writer_dispatch_512B80(
        ws, &w.mesh, (void *)(rs->world + 0x318u), &w.graph,
        (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
    TEST_ASSERT(rec.seen == 6u && rec.replaced == 6u && rec.failure == 0u, "solo normal caller RVA accepted");

    at_writer_dispatch_512B80(
        ws, &w.mesh, (void *)(rs->world + 0x318u), NULL,
        (uintptr_t)g_fake_engine + AT_RVA_CALLER_REST, &rec);
    TEST_ASSERT(rec.seen == 6u && rec.replaced == 6u && rec.failure == 0u, "solo rest caller RVA accepted");

    /* Mismatched solo RVA vs opt_graph must reject */
    uint32_t rej_before = ws->caller_rejects;
    at_writer_dispatch_512B80(
        ws, &w.mesh, (void *)(rs->world + 0x318u), NULL,
        (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
    TEST_ASSERT(ws->caller_rejects == rej_before + 1u && rec.replaced == 0u,
                "solo normal RVA with NULL opt_graph rejected");
    at_writer_dispatch_512B80(
        ws, &w.mesh, (void *)(rs->world + 0x318u), &w.graph,
        (uintptr_t)g_fake_engine + AT_RVA_CALLER_REST, &rec);
    TEST_ASSERT(ws->caller_rejects == rej_before + 2u && rec.replaced == 0u,
                "solo rest RVA with non-NULL opt_graph rejected");

    /* 2. Lazy peer lookup: peer unavailable at OnGameLoaded, then available on first chained dispatch */
    uint8_t *fake_peer_mod = (uint8_t *)VirtualAlloc(NULL, 0x24000u, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    TEST_ASSERT(fake_peer_mod != NULL, "alloc fake peer module");
    uintptr_t peer_base = (uintptr_t)fake_peer_mod;
    size_t peer_size = 0x24000u;

    sim_peer_ctx pctx = {peer_base, peer_size, 0, 0u};
    at_writer_set_peer_lookup(ws, sim_peer_lookup_cb, &pctx);
    TEST_ASSERT(pctx.calls == 1u && ws->peer_leaf_base == 0u && ws->peer_leaf_size == 0u,
                "initial lookup sees peer unloaded");

    /* While peer is still unloaded, peer-range address is rejected cleanly */
    rej_before = ws->caller_rejects;
    at_writer_dispatch_512B80(
        ws, &w.mesh, (void *)(rs->world + 0x318u), &w.graph,
        peer_base + 0x3140u, &rec);
    TEST_ASSERT(pctx.calls == 2u && ws->caller_rejects == rej_before + 1u && rec.replaced == 0u,
                "unloaded peer range still rejected");

    /* Now peer DLL loads -> next chained 512B80 normal & 5B2990 cur/prev lazily refresh and succeed! */
    pctx.available = 1;
    g_custom_leaf_rets[0] = peer_base + 0x4810u; /* cur leaf return inside lego_compact_leaf_writer.dll */
    g_custom_leaf_rets[1] = peer_base + 0x4898u; /* prev leaf return inside lego_compact_leaf_writer.dll */
    at_writer_dispatch_512B80(
        ws, &w.mesh, (void *)(rs->world + 0x318u), &w.graph,
        peer_base + 0x3140u, &rec);
    TEST_ASSERT(ws->peer_leaf_base == peer_base && ws->peer_leaf_size == peer_size,
                "lazy peer lookup populated base & size");
    TEST_ASSERT(pctx.calls == 3u, "single lazy refresh performed");
    TEST_ASSERT(rec.seen == 6u && rec.replaced == 6u && rec.failure == 0u,
                "chained peer 512B80 normal + 5B2990 cur/prev succeeded");

    /* 3. Chained peer 512B80 rest (opt_graph == NULL) + inclusive boundary callers [base, base + size - 1] */
    g_custom_leaf_rets[0] = peer_base;                   /* exact start of peer DLL */
    g_custom_leaf_rets[1] = peer_base + peer_size - 1u;  /* exact last byte of peer DLL */
    at_writer_dispatch_512B80(
        ws, &w.mesh, (void *)(rs->world + 0x318u), NULL,
        peer_base + 0x31F0u, &rec);
    TEST_ASSERT(rec.seen == 6u && rec.replaced == 6u && rec.failure == 0u,
                "chained peer 512B80 rest + boundary 5B2990 callers succeeded");
    TEST_ASSERT(pctx.calls == 3u, "cached peer module bounds reused without extra lookups");

    /* 4. Unknown external caller addresses outside [peer_base, peer_base + peer_size) must be rejected! */
    rej_before = ws->caller_rejects;
    at_writer_dispatch_512B80(
        ws, &w.mesh, (void *)(rs->world + 0x318u), &w.graph,
        peer_base - 1u, &rec);
    TEST_ASSERT(ws->caller_rejects == rej_before + 1u && rec.replaced == 0u,
                "caller 1 byte below peer_base rejected");

    at_writer_dispatch_512B80(
        ws, &w.mesh, (void *)(rs->world + 0x318u), &w.graph,
        peer_base + peer_size, &rec);
    TEST_ASSERT(ws->caller_rejects == rej_before + 2u && rec.replaced == 0u,
                "caller at peer_base + peer_size upper bound rejected");

    at_writer_dispatch_512B80(
        ws, &w.mesh, (void *)(rs->world + 0x318u), NULL,
        peer_base + peer_size + 0x50000u, &rec);
    TEST_ASSERT(ws->caller_rejects == rej_before + 3u && rec.replaced == 0u,
                "unknown external rest caller rejected");

    /* Valid 512B80 peer caller, but unknown external 5B2990 leaf caller -> fails closed inside leaf */
    g_custom_leaf_rets[0] = peer_base + peer_size; /* 1 byte outside peer module */
    g_custom_leaf_rets[1] = peer_base + 0x4898u;
    at_writer_dispatch_512B80(
        ws, &w.mesh, (void *)(rs->world + 0x318u), &w.graph,
        peer_base + 0x3140u, &rec);
    TEST_ASSERT(rec.failure == 1u && rec.replaced == 0u && g_last_leaf_addrs[0] == (uintptr_t)w.graph.cur,
                "unknown external 5B2990 leaf caller fails closed");

    /* Lazy peer lookup triggered first inside 5B2990 (when 512B80 came from engine RVA) */
    pctx.calls = 0u;
    at_writer_set_peer_lookup(ws, NULL, NULL);
    ws->peer_lookup_fn = sim_peer_lookup_cb;
    ws->peer_lookup_user = &pctx;
    g_custom_leaf_rets[0] = peer_base + 0x4810u;
    g_custom_leaf_rets[1] = peer_base + 0x4898u;
    at_writer_dispatch_512B80(
        ws, &w.mesh, (void *)(rs->world + 0x318u), &w.graph,
        (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
    TEST_ASSERT(pctx.calls == 1u && rec.seen == 6u && rec.replaced == 6u && rec.failure == 0u,
                "lazy peer lookup inside 5B2990 succeeded");

    g_custom_leaf_rets[0] = 0u;
    g_custom_leaf_rets[1] = 0u;
    at_writer_set_peer_lookup(ws, NULL, NULL);
    VirtualFree(fake_peer_mod, 0, MEM_RELEASE);
    printf("[PASS] test_peer_hook_chaining_and_lazy_lookup\n");
}

typedef struct {
    at_writer_state *ws;
    sim_walker *w;
    void *pool_ptr;
    uintptr_t caller;
    const at_private_graph *expected;
    volatile LONG *start_gate;
    uintptr_t observed_cur_ptr;
    uint32_t iterations;
    int ok;
} mt_pass_worker_arg;

static DWORD WINAPI mt_pass_worker_proc(LPVOID param) {
    mt_pass_worker_arg *arg = (mt_pass_worker_arg *)param;
    while (InterlockedCompareExchange(arg->start_gate, 0, 0) == 0) {
        YieldProcessor();
    }
    for (uint32_t i = 0; i < arg->iterations; i++) {
        at_receipt rec;
        at_writer_dispatch_512B80(arg->ws, &arg->w->mesh, arg->pool_ptr, &arg->w->graph, arg->caller, &rec);
        if (rec.seen != 6u || rec.replaced != 6u || rec.failure != 0u || g_last_leaf_count != 6u) {
            arg->ok = 0;
            return 1u;
        }
        uintptr_t cur_addr = g_last_leaf_addrs[0];
        uintptr_t prev_addr = g_last_leaf_addrs[1];
        if ((cur_addr % 16u) != 0u || (prev_addr % 16u) != 0u) {
            arg->ok = 0;
            return 1u;
        }
        if (memcmp(g_last_leaf_snapshots[0], arg->expected->graph[0], AT_S2C_NODES * sizeof(at_render48)) != 0 ||
            memcmp(g_last_leaf_snapshots[1], arg->expected->graph[1], AT_S2C_NODES * sizeof(at_render48)) != 0) {
            arg->ok = 0;
            return 1u;
        }
        if (i == 0u) arg->observed_cur_ptr = cur_addr;
    }
    arg->ok = 1;
    return 0u;
}

static void test_concurrent_multi_pass_and_mid_leaf_retire(at_writer_state *ws, sim_unit_mgr *um, sim_render_sys *rs) {
    reset_fixture(ws);
    memset(um->slots, 0, sizeof(um->slots));
    at_writer_set_peer_lookup(ws, NULL, NULL);
    g_custom_leaf_rets[0] = 0u;
    g_custom_leaf_rets[1] = 0u;
    g_retire_before_leaf = 0;
    InterlockedExchange(&ws->ready, 1);

    sim_walker w;
    bind_walker(&w, um, rs, (uintptr_t)g_fake_engine, 0u, 1u, 1u, 0u);
    at_mat4 mw = {{1,0,0,15.0, 0,1,0,-9.5, 0,0,1,3.25, 0,0,0,1}};
    build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[4].native_local, &mw, w.graph.cur);
    build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[3].native_local, &mw, w.graph.prev);
    TEST_ASSERT(at_writer_tick(ws, 0u) == 1u, "admit walker for concurrent test");

    at_private_graph expected_priv;
    memset(&expected_priv, 0, sizeof(expected_priv));
    TEST_ASSERT(at_evaluate_s2c_pair(&ws->rig, w.graph.cur, w.graph.prev, AT_S2C_NODES, &expected_priv) == AT_OK,
                "reference s2c pair evaluation");

    /* 1. 4 concurrent render worker threads dispatching 200 passes each on the same walker slot */
    volatile LONG start_gate = 0;
    mt_pass_worker_arg args[4];
    HANDLE threads[4];
    for (unsigned t = 0; t < 4u; t++) {
        memset(&args[t], 0, sizeof(args[t]));
        args[t].ws = ws;
        args[t].w = &w;
        args[t].pool_ptr = (void *)(rs->world + 0x318u);
        args[t].caller = (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL;
        args[t].expected = &expected_priv;
        args[t].start_gate = &start_gate;
        args[t].iterations = 200u;
        threads[t] = CreateThread(NULL, 0, mt_pass_worker_proc, &args[t], 0, NULL);
        TEST_ASSERT(threads[t] != NULL, "spawn mt worker thread");
    }
    InterlockedExchange(&start_gate, 1);
    WaitForMultipleObjects(4u, threads, TRUE, INFINITE);
    for (unsigned t = 0; t < 4u; t++) {
        CloseHandle(threads[t]);
        TEST_ASSERT(args[t].ok == 1, "concurrent worker thread passes clean & uncorrupted");
        for (unsigned u = t + 1u; u < 4u; u++) {
            TEST_ASSERT(args[t].observed_cur_ptr != args[u].observed_cur_ptr,
                        "each worker thread uses distinct thread-private TLS stack graph");
        }
    }

    /* 2. Mid-dispatch 1E7CD0 retirement before 5B2990 leaf call -> SRWLockShared observes retirement & fails closed */
    g_retire_before_leaf = 1;
    g_retire_world = (uintptr_t)rs->world;
    g_retire_handle = w.handle;
    at_receipt rec;
    at_writer_dispatch_512B80(
        ws, &w.mesh, (void *)(rs->world + 0x318u), &w.graph,
        (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
    g_retire_before_leaf = 0;
    TEST_ASSERT(rec.failure == 1u && rec.replaced == 0u && g_last_leaf_addrs[0] == (uintptr_t)w.graph.cur,
                "mid-dispatch 1E7CD0 retirement before leaf fails closed under SRWLockShared");
    printf("[PASS] test_concurrent_multi_pass_and_mid_leaf_retire\n");
}

static volatile LONG g_counted_reads = 0;
static int counting_read(uintptr_t addr, void *buf, size_t sz, void *user) {
    InterlockedIncrement(&g_counted_reads);
    return sim_read(addr, buf, sz, user);
}

static void test_zero_walker_and_d11_fast_path(at_writer_state *ws, sim_unit_mgr *um, sim_render_sys *rs) {
    reset_fixture(ws);
    memset(um->slots, 0, sizeof(um->slots));
    at_safe_read_fn orig_read = ws->read_fn;
    ws->read_fn = counting_read;
    InterlockedExchange(&ws->ready, 1);

    /* 1. Zero active walkers: 10,000 non-walker 512B80 calls & 1E7CD0 calls do ZERO read_fn calls and ZERO locks! */
    sim_walker dummy;
    bind_walker(&dummy, um, rs, (uintptr_t)g_fake_engine, 0u, 1u, 13u, 0u);
    um->slots[0] = 0u; /* Not admitted */
    unsigned char pkt[8] = {0};
    w_u32(pkt, 4u, dummy.handle);
    InterlockedExchange(&g_counted_reads, 0);
    for (unsigned i = 0; i < 10000u; i++) {
        at_receipt rec;
        at_writer_dispatch_512B80(
            ws, &dummy.mesh, (void *)(rs->world + 0x318u), &dummy.graph,
            (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
        TEST_ASSERT(rec.replaced == 0u, "zero-walker fast reject passthrough");
        at_writer_retire_1E7CD0(ws, (uintptr_t)rs->world, pkt, 0u);
    }
    TEST_ASSERT(g_counted_reads == 0, "zero read_fn calls when 0 walkers active");

    /* 2. Active walker present + rolling cursor finds walker beyond first scan window, foreign mesh does 1 read */
    sim_walker w_active, w_foreign;
    bind_walker(&w_active, um, rs, (uintptr_t)g_fake_engine, 12u, 1u, 30u, 0u);
    at_mat4 id = {{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
    build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[0].native_local, &id, w_active.graph.cur);
    build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[0].native_local, &id, w_active.graph.prev);
    TEST_ASSERT(at_writer_tick(ws, 8u) == 0u, "first 8-slot slice advances cursor");
    TEST_ASSERT(ws->reg.scan_cursor == 8u, "scan cursor advanced to 8");
    TEST_ASSERT(at_writer_tick(ws, 8u) == 1u, "second 8-slot slice discovers walker at slot 12");
    TEST_ASSERT(ws->fast.count == 1u, "fast filter published 1 active walker");

    bind_walker(&w_foreign, um, rs, (uintptr_t)g_fake_engine, 2u, 1u, 35u, 0u);
    um->slots[2] = 0u;
    InterlockedExchange(&g_counted_reads, 0);
    for (unsigned i = 0; i < 1000u; i++) {
        at_receipt rec;
        at_writer_dispatch_512B80(
            ws, &w_foreign.mesh, (void *)(rs->world + 0x318u), &w_foreign.graph,
            (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
        TEST_ASSERT(rec.replaced == 0u, "foreign mesh rejected lock-free");
    }
    TEST_ASSERT(g_counted_reads == 1, "exact 1 one-time negative-cache probe per unresolved foreign mesh, then 0 reads");

    /* 3. Pre-resolved uhdr+0xD0 walker mesh descriptor table -> all_meshes_resolved == 1 -> ZERO foreign reads even on first sight! */
    struct {
        unsigned char desc[AT_MESH_DESC_COUNT][0xE0];
        unsigned char entries[AT_MESH_DESC_COUNT * 16u];
    } resolved_tbl;
    memset(&resolved_tbl, 0, sizeof(resolved_tbl));
    uint32_t m_hidx = 31u;
    uint32_t m_handle = 64u | m_hidx;
    w_u64(w_active.mesh.bytes, 0x00u, (uint64_t)((uintptr_t)g_fake_engine + 0x1688950ULL));
    w_u32(w_active.mesh.bytes, 0x08u, 3u);
    rs->handles[m_hidx] = m_handle;
    rs->map[m_hidx] = m_hidx;
    rs->objects[m_hidx] = (uintptr_t)&w_active.mesh;
    rs->types[m_hidx] = 3u;
    for (unsigned d = 0; d < AT_MESH_DESC_COUNT; d++) {
        w_u64(resolved_tbl.entries, d * 16u, (uint64_t)(uintptr_t)resolved_tbl.desc[d]);
        if (d == 0u) {
            w_u32(resolved_tbl.desc[d], 4u, m_handle);
            w_u64(resolved_tbl.desc[d], 8u, (uint64_t)((uintptr_t)rs->mgr + 0x10u));
        } else {
            w_u32(resolved_tbl.desc[d], 4u, 0xFFFFFFu);
            w_u64(resolved_tbl.desc[d], 8u, 0u);
        }
    }
    w_u64(w_active.unit.hdr, 0xD0u, (uint64_t)(uintptr_t)resolved_tbl.entries);
    at_writer_tick(ws, 16u);
    TEST_ASSERT(ws->fast.all_meshes_resolved == 1u, "uhdr+0xD0 pre-resolves walker MeshObjects into mesh_ht");

    sim_walker w_brand_new_foreign;
    bind_walker(&w_brand_new_foreign, um, rs, (uintptr_t)g_fake_engine, 4u, 1u, 60u, 0u);
    um->slots[4] = 0u;
    InterlockedExchange(&g_counted_reads, 0);
    for (unsigned i = 0; i < 1000u; i++) {
        at_receipt rec;
        at_writer_dispatch_512B80(
            ws, &w_brand_new_foreign.mesh, (void *)(rs->world + 0x318u), &w_brand_new_foreign.graph,
            (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
        TEST_ASSERT(rec.replaced == 0u, "pre-resolved mesh_ht rejects brand-new foreign mesh lock-free");
    }
    TEST_ASSERT(g_counted_reads == 0, "ZERO read_fn calls on foreign meshes when walker MeshObjects are pre-resolved");

    ws->read_fn = orig_read;
    printf("[PASS] test_zero_walker_and_d11_fast_path\n");
}

static void test_exo49_and_mixed_variant_walkers(at_writer_state *ws, sim_unit_mgr *um, sim_render_sys *rs) {
    reset_fixture(ws);
    memset(um->slots, 0, sizeof(um->slots));
    memset(um->gens, 0, sizeof(um->gens));
    InterlockedExchange(&ws->ready, 1);
    __atomic_store_n(&ws->pilot.mounts_armed, 1u, __ATOMIC_RELEASE);

    at_mat4 binds_8[8];
    for (unsigned b = 0; b < 8; b++) {
        at_render48 r;
        memcpy(r.v, AT_BINDS_48_U32[b], sizeof(r.v));
        TEST_ASSERT(at_unpack(&r, &binds_8[b]) == AT_OK, "unpack bind exo49");
    }

    /* 1. Solo Emancipator EXO-49 (0xC2D449ECF7FACAB1ULL): admit, full 15-pose walk/turn S2c substitution, 1E7CD0 retire */
    sim_walker w49;
    bind_walker(&w49, um, rs, (uintptr_t)g_fake_engine, 3u, 7u, 14u, 0u);
    w49.unit.resource_id = AT_UNIT_EXO49_RESOURCE_ID;
    TEST_ASSERT(at_writer_tick(ws, 16u) == 1u, "admit EXO-49 Emancipator walker");
    TEST_ASSERT(ws->reg.slots[0].occupied == 1u && ws->reg.slots[0].resource_id == AT_UNIT_EXO49_RESOURCE_ID,
                "slot 0 tracks EXO-49 resource_id");

    double yaw = -0.48;
    at_mat4 uw = {{
        cos(yaw), -sin(yaw), 0.0, -34.0,
        sin(yaw),  cos(yaw), 0.0,  62.5,
        0.0,       0.0,      1.0,   4.25,
        0.0,       0.0,      0.0,   1.0
    }};
    at_mat4 id_uw = {{ 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }};
    double max_exo49_err = 0.0;
    for (unsigned p = 0; p < AT_CLIP_POSE_COUNT; p++) {
        const at_clip_pose_sample *cur_s = &AT_CLIP_POSES[p];
        const at_clip_pose_sample *prev_s = &AT_CLIP_POSES[(p + AT_CLIP_POSE_COUNT - 1u) % AT_CLIP_POSE_COUNT];

        at_render48 ref_cur_s2c[AT_S2C_NODES], ref_prev_s2c[AT_S2C_NODES];
        at_private_graph ref_priv;
        build_s2c_graph_from_clip(&ws->rig, cur_s->native_local, &id_uw, ref_cur_s2c);
        build_s2c_graph_from_clip(&ws->rig, prev_s->native_local, &id_uw, ref_prev_s2c);
        TEST_ASSERT(at_evaluate_s2c_pair(&ws->rig, ref_cur_s2c, ref_prev_s2c, AT_S2C_NODES, &ref_priv) == AT_OK,
                    "exo49 ref model-space evaluation");

        build_s2c_graph_from_clip(&ws->rig, cur_s->native_local, &uw, w49.graph.cur);
        build_s2c_graph_from_clip(&ws->rig, prev_s->native_local, &uw, w49.graph.prev);

        at_receipt rec;
        at_writer_dispatch_512B80(
            ws, &w49.mesh, (void *)(rs->world + 0x318u), &w49.graph,
            (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
        TEST_ASSERT(rec.seen == 6u && rec.replaced == 6u && rec.failure == 0u, "EXO-49 all 6 leaf calls replaced");

        const at_render48 *sub_cur = g_last_leaf_snapshots[0];
        at_mat4 exp_8[8], act_8[8];
        for (unsigned b = 0; b < 8; b++) {
            at_mat4 ref_m;
            TEST_ASSERT(at_unpack(&ref_priv.graph[0][AT_SKIN_BONES[b]], &ref_m) == AT_OK, "unpack exo49 ref");
            exp_8[b] = mul_mat4_host(&uw, &ref_m);
            TEST_ASSERT(at_unpack(&sub_cur[AT_SKIN_BONES[b]], &act_8[b]) == AT_OK, "unpack exo49 substituted");
        }
        double err = eval_pose_vertex_err(act_8, exp_8, binds_8);
        if (err > max_exo49_err) max_exo49_err = err;
    }
    TEST_ASSERT(max_exo49_err < 2e-5, "EXO-49 512B80->5B2990 pose accuracy < 2e-5 m");

    unsigned char pkt[8] = {0};
    w_u32(pkt, 4u, w49.handle);
    at_writer_retire_1E7CD0(ws, (uintptr_t)rs->world, pkt, 0u);
    TEST_ASSERT(ws->reg.slots[0].occupied == 0u && ws->fast.count == 0u, "EXO-49 retired cleanly via 1E7CD0");

    /* 2. Mixed 4-walker co-op: EXO-45 + EXO-49 + EXO-51 + EXO-55 simultaneously active */
    reset_fixture(ws);
    memset(um->slots, 0, sizeof(um->slots));
    memset(um->gens, 0, sizeof(um->gens));
    InterlockedExchange(&ws->ready, 1);
    __atomic_store_n(&ws->pilot.mounts_armed, 1u, __ATOMIC_RELEASE);

    const uint64_t variant_ids[4] = {
        AT_UNIT_RESOURCE_ID,
        AT_UNIT_EXO49_RESOURCE_ID,
        AT_UNIT_EXO51_RESOURCE_ID,
        AT_UNIT_EXO55_RESOURCE_ID,
    };
    sim_walker mix[4];
    for (unsigned i = 0; i < 4u; i++) {
        bind_walker(&mix[i], um, rs, (uintptr_t)g_fake_engine, 2u + i, (uint8_t)(30u + i), 30u + i, i);
        mix[i].unit.resource_id = variant_ids[i];
        at_mat4 mw = {{1,0,0, 8.0 * (double)i, 0,1,0, -4.0 * (double)i, 0,0,1, 1.5, 0,0,0, 1}};
        build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[i].native_local, &mw, mix[i].graph.cur);
        build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[(i + 1u) % AT_CLIP_POSE_COUNT].native_local, &mw, mix[i].graph.prev);
    }
    TEST_ASSERT(at_writer_tick(ws, 0u) == 4u, "admit mixed EXO-45/49/51/55 co-op squad");
    for (unsigned i = 0; i < 4u; i++) {
        at_receipt rec;
        at_writer_dispatch_512B80(
            ws, &mix[i].mesh, (void *)(rs->world + 0x318u), &mix[i].graph,
            (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
        TEST_ASSERT(rec.seen == 6u && rec.replaced == 6u && rec.failure == 0u, "mixed variant walker draw ok");
        TEST_ASSERT(ws->reg.slots[i].resource_id == variant_ids[i], "slot preserves exact variant resource_id");
    }

    /* 3. Mid-slot resource_id mutation (even to another valid walker ID without generation bump) -> scavenged! */
    mix[1].unit.resource_id = AT_UNIT_RESOURCE_ID;
    at_receipt rec_swap;
    at_writer_dispatch_512B80(
        ws, &mix[1].mesh, (void *)(rs->world + 0x318u), &mix[1].graph,
        (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec_swap);
    TEST_ASSERT(rec_swap.replaced == 0u && ws->reg.slots[1].occupied == 0u,
                "resource_id swap without generation bump scavenged cleanly");

    printf("[PASS] test_exo49_and_mixed_variant_walkers exo49_max_err=%.9e m\n", max_exo49_err);
}

static void test_stingray_4byte_topology_and_subnormal_resilience(at_writer_state *ws, sim_unit_mgr *um, sim_render_sys *rs) {
    reset_fixture(ws);
    memset(um->slots, 0, sizeof(um->slots));
    memset(um->gens, 0, sizeof(um->gens));
    InterlockedExchange(&ws->ready, 1);
    __atomic_store_n(&ws->pilot.mounts_armed, 1u, __ATOMIC_RELEASE);

    /* 1. Reject flat 2-byte topology layout; admit real 4-byte {type, parent} Stingray topology */
    sim_walker w;
    bind_walker(&w, um, rs, (uintptr_t)g_fake_engine, 0u, 1u, 11u, 0u);
    uint16_t flat_2b[AT_S2C_NODES * 2u];
    memset(flat_2b, 0, sizeof(flat_2b));
    memcpy(flat_2b, AT_S2C_PARENT, sizeof(AT_S2C_PARENT));
    w_u64(w.unit.hdr, 0x98, (uint64_t)(uintptr_t)flat_2b);
    TEST_ASSERT(at_writer_tick(ws, 0u) == 0u, "flat 2-byte uint16_t[106] topology must fail admission");

    w_u64(w.unit.hdr, 0x98, (uint64_t)(uintptr_t)w.unit.topology);
    TEST_ASSERT(at_writer_tick(ws, 0u) == 1u, "4-byte {type, parent}[106] Stingray topology admitted");

    /* 1b. Live Pelican/Lambda dropship carrier link (type=2, parent=26) & post-unlink_unit landed state (type=0, parent=26) */
    reset_fixture(ws);
    memset(um->slots, 0, sizeof(um->slots));
    memset(um->gens, 0, sizeof(um->gens));
    InterlockedExchange(&ws->ready, 1);
    __atomic_store_n(&ws->pilot.mounts_armed, 1u, __ATOMIC_RELEASE);
    bind_walker(&w, um, rs, (uintptr_t)g_fake_engine, 0u, 2u, 11u, 0u);
    w.unit.topology[0].type = 2u;
    w.unit.topology[0].parent = 26u;
    TEST_ASSERT(at_writer_tick(ws, 0u) == 1u, "mid-flight carrier-linked root (type=2, parent=26) admitted");

    /* Transition from carrier-linked (type=2, parent=26) to landed unlinked (type=0, parent=26 retained by unlink_unit) */
    w.unit.topology[0].type = 0u;
    w.unit.topology[0].parent = 26u;
    TEST_ASSERT(at_writer_tick(ws, 0u) == 0u && ws->reg.slots[0].occupied == 1u && ws->reg.scavenged == 0u,
                "post-unlink landed root (type=0, parent=26) stays admitted without eviction");

    /* Invalid root type (type=1 internal self-link or type=3 detached actor) must still fail closed! */
    w.unit.topology[0].type = 1u;
    TEST_ASSERT(at_writer_tick(ws, 0u) == 0u && ws->reg.slots[0].occupied == 0u && ws->reg.scavenged == 1u,
                "invalid root type=1 evicted fail-closed");
    w.unit.topology[0].type = 3u;
    TEST_ASSERT(at_writer_tick(ws, 0u) == 0u && ws->reg.slots[0].occupied == 0u,
                "invalid root type=3 rejected fail-closed");

    /* Restore landed (type=0, parent=26) for downstream live S2c solve test */
    w.unit.topology[0].type = 0u;
    w.unit.topology[0].parent = 26u;
    TEST_ASSERT(at_writer_tick(ws, 0u) == 1u, "re-admit landed walker (type=0, parent=26)");

    /* 2. Subnormal / double-to-float underflow residuals (1.274e-57, 8.386e-38f * -0.00914f) flush cleanly to 0.0f */
    at_mat4 near_axis = {{
         1.0,  1.274474e-57, -5.829008e-58, -2.595067e-58,
        -1.274474e-57, 1.0,   1.0e-42,       3.5,
         5.829008e-58, -1.0e-42, 1.0,       -1.25,
         0.0,  0.0,           0.0,           1.0
    }};
    at_render48 packed;
    TEST_ASSERT(at_pack(&near_axis, &packed) == AT_OK, "at_pack flushes <FLT_MIN double residuals to 0.0f");
    TEST_ASSERT(packed.v[1] == 0.0f && packed.v[2] == 0.0f && packed.v[3] == 0.0f, "tiny residuals flushed to exact 0.0f");

    at_render48 tiny_rot = {{
        1.0f, 8.3859653e-38f, 0.0f, 0.0f,
        -8.3859653e-38f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f
    }};
    at_render48 rhs = {{
        1.0f, 0.0f, 0.0f, -0.00914f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f
    }};
    at_render48 comp;
    TEST_ASSERT(at_compose48(&tiny_rot, &rhs, &comp) == AT_OK, "at_compose48 flushes subnormal product <FLT_MIN to 0.0f");

    /* Inject near-zero 8.3859653e-38f off-diagonal elements into live S2c graph and verify full 512B80->5B2990 pass */
    at_mat4 id = {{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
    build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[0].native_local, &id, w.graph.cur);
    build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[0].native_local, &id, w.graph.prev);
    w.graph.cur[0].v[1] = 8.3859653e-38f;
    w.graph.cur[0].v[4] = -8.3859653e-38f;
    at_receipt rec;
    at_writer_dispatch_512B80(
        ws, &w.mesh, (void *)(rs->world + 0x318u), &w.graph,
        (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
    TEST_ASSERT(rec.seen == 6u && rec.replaced == 6u && rec.failure == 0u && ws->math_failures == 0u,
                "live S2c solve with 8.386e-38f rotation off-diagonals succeeds with 0 math_failures");

    /* 3. Sticky SSE exception bit (PE=0x20) set by downstream leaf skinning must NOT trigger false env_failures! */
    uint32_t prev_env_fail = ws->env_failures;
    uint32_t orig_csr = _mm_getcsr();
    _mm_setcsr(orig_csr & ~0x3Fu); /* Clear sticky exception bits on entry */
    /* Simulate sim_leaf_next raising PE (0x20) during SIMD FP multiply-add */
    uint32_t csr_with_pe = (orig_csr & ~0x3Fu) | 0x20u;
    TEST_ASSERT((((csr_with_pe ^ (orig_csr & ~0x3Fu)) & ~0x3Fu) == 0u), "sticky PE masked in MXCSR control check");
    _mm_setcsr(csr_with_pe);
    at_writer_dispatch_512B80(
        ws, &w.mesh, (void *)(rs->world + 0x318u), &w.graph,
        (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
    _mm_setcsr(orig_csr);
    TEST_ASSERT(rec.environment_ok == 1u && ws->env_failures == prev_env_fail,
                "sticky SSE PE bit does not trigger false env_failures");

    /* 4. 131,072-slot (>126,170 Mega City) UnitManager burst admission admits walker at slot 126,150 in <= 4 frames! */
    uintptr_t *big_slots = (uintptr_t *)calloc(131072u, sizeof(uintptr_t));
    uint8_t *big_gens = (uint8_t *)calloc(131072u, sizeof(uint8_t));
    unsigned char *dummy_prop = (unsigned char *)calloc(1, 0xE0u);
    TEST_ASSERT(big_slots && big_gens && dummy_prop, "alloc 131k Mega City UnitManager fixture");
    w_u64(dummy_prop, 0x00, (uint64_t)((uintptr_t)g_fake_engine + 0x123400ULL)); /* Non-Unit prop vtable */
    for (uint32_t i = 0; i < 126170u; i++) {
        big_slots[i] = (uintptr_t)dummy_prop;
        big_gens[i] = 1u;
    }
    reset_fixture(ws);
    InterlockedExchange(&ws->ready, 1);
    w_u64(um->hdr, 0x88, (uint64_t)(uintptr_t)big_slots);
    w_u32(um->hdr, 0x98, 131072u);
    w_u64(um->hdr, 0xA0, (uint64_t)(uintptr_t)big_gens);

    at_registry_reconcile(&ws->reg, reject_bulk, NULL, 4096u);
    TEST_ASSERT(ws->reg.scan_cursor == 512u, "failed bulk reads respect steady budget");
    at_registry_reconcile(&ws->reg, reject_bulk, NULL, 32768u);
    TEST_ASSERT(ws->reg.scan_cursor == 4608u, "burst fallback resumes and caps at 4096");
    ws->reg.scan_cursor = 0;
    /* Pre-warm static Mega City props during drop-in burst (32 frames * 4,096 probes = 131,072 slots cached) */
    for (int f = 0; f < 34; f++) {
        at_writer_tick(ws, 32768u);
    }
    /* Drop AT-ST at slot 126,150 (near tail of 126,170-unit Mega City table!) */
    sim_walker w_city;
    bind_walker(&w_city, um, rs, (uintptr_t)g_fake_engine, 0u, 2u, 22u, 0u);
    w_city.slot_index = 126150u;
    big_slots[126150u] = (uintptr_t)&w_city.unit;
    big_gens[126150u] = 2u;
    uint32_t city_admitted = 0u;
    int frames_to_admit = 0;
    for (int f = 1; f <= 4; f++) {
        city_admitted += at_writer_tick(ws, 32768u);
        if (city_admitted > 0u) { frames_to_admit = f; break; }
    }
    TEST_ASSERT(city_admitted == 1u && frames_to_admit >= 1 && frames_to_admit <= 4,
                "126,170-unit Mega City admits newly spawned AT-ST at slot 126,150 within <= 4 frames (<67 ms)");

    /* Restore 16-slot UnitManager fixture */
    w_u64(um->hdr, 0x88, (uint64_t)(uintptr_t)um->slots);
    w_u32(um->hdr, 0x98, 16u);
    w_u64(um->hdr, 0xA0, (uint64_t)(uintptr_t)um->gens);
    free(dummy_prop);
    free(big_gens);
    free(big_slots);

    printf("[PASS] test_stingray_4byte_topology_and_subnormal_resilience\n");
}

typedef struct {
    unsigned char hdr[0x1F0];
    uint64_t resource_id;
    unsigned char scene_graph[0x40];
    float local_poses[128][16];
    float world_poses[128][16];
    struct { uint16_t type; uint16_t parent; } topology[128];
    unsigned char mesh_entries[16];
    unsigned char mesh_desc[0x20];
    unsigned char mesh_obj[0xE0];
    uint32_t pal[4];
    uint32_t map[4];
    at_render48 dst[4] __attribute__((aligned(16)));
} sim_pilot_unit;

static sim_pilot_unit *g_pilot_graph_units[8];
static uint32_t g_pilot_graph_unit_cnt = 0u;
static uint32_t g_pilot_set_pose_calls = 0u;
static uint32_t g_pilot_update_calls = 0u;
static float g_pilot_last_pose[16];
static sim_pilot_unit *g_pilot_avatar_mut = NULL;

static uintptr_t sim_pilot_unit_graph(uintptr_t u) {
    for (uint32_t i = 0; i < g_pilot_graph_unit_cnt; i++) {
        if ((uintptr_t)g_pilot_graph_units[i]->hdr == u) {
            return (uintptr_t)g_pilot_graph_units[i]->scene_graph;
        }
    }
    return 0u;
}

static uintptr_t sim_lookup_unit(uint32_t unit_ref) {
    if (!g_sim_um || unit_ref == 0u) return 0u;
    uint32_t cap = 0u;
    memcpy(&cap, g_sim_um->hdr + 0x98u, 4u);
    uint32_t idx = unit_ref & 0x003FFFFFu;
    uint8_t gen = (uint8_t)(unit_ref >> 22);
    if (idx >= cap || idx >= 32u) return 0u;
    if (g_sim_um->gens[idx] != gen) return 0u;
    return g_sim_um->slots[idx];
}

static int sim_unit_ptr_is_live(uintptr_t unit) {
    if (!g_sim_um || unit == 0u) return 0;
    uint32_t cap = 0u;
    memcpy(&cap, g_sim_um->hdr + 0x98u, 4u);
    if (cap > 32u) cap = 32u;
    for (uint32_t i = 0; i < cap; i++) {
        if (g_sim_um->slots[i] == unit) return 1;
    }
    return 0;
}

static uint32_t register_sim_child_in_um(sim_unit_mgr *um, uint32_t slot, uint8_t gen, sim_pilot_unit *pu) {
    uint32_t ref = ((uint32_t)gen << 22) | slot;
    w_u32(pu->hdr, 0x08u, ref);
    um->slots[slot] = (uintptr_t)pu->hdr;
    um->gens[slot] = gen;
    return ref;
}

static void sim_pilot_set_local_pose(uint32_t unit_ref, int32_t node, const float pose[16]) {
    /* Replicate helldivers2.exe+0x1FCAD0 (+0x1FCAF3 mov r9,[rax] with NO NULL check after LOOKUP_UNIT)! */
    uintptr_t live_u = sim_lookup_unit(unit_ref);
    TEST_ASSERT(live_u != 0u, "SET_LOCAL_POSE (0x1FCAD0) called on dead/retired unit_ref -> +0x1FCAF3 AV crash!");
    if (node == 0 && pose) {
        g_pilot_set_pose_calls++;
        memcpy(g_pilot_last_pose, pose, sizeof(g_pilot_last_pose));
        if (g_pilot_avatar_mut && live_u == (uintptr_t)g_pilot_avatar_mut->hdr) {
            memcpy(g_pilot_avatar_mut->local_poses[0], pose, 64u);
        }
    }
}

static void sim_pilot_update_unit(uintptr_t world, uintptr_t unit) {
    (void)world;
    TEST_ASSERT(sim_unit_ptr_is_live(unit), "UPDATE_UNIT (0x1B2DC0) called on dead/retired Unit* -> UAF crash!");
    g_pilot_update_calls++;
}

static uint32_t sim_pilot_skin_next(void *mesh_p, void *pool_p, void *opt_graph) {
    (void)pool_p;
    (void)opt_graph;
    for (uint32_t i = 0; i < g_pilot_graph_unit_cnt; i++) {
        sim_pilot_unit *pu = g_pilot_graph_units[i];
        if ((void *)pu->mesh_obj == mesh_p) {
            for (unsigned k = 0; k < 4u; k++) {
                pu->dst[k] = (at_render48){{
                    1.0f, 0.0f, 0.0f, (float)k * 0.2f,
                    0.0f, 1.0f, 0.0f, -1.08f,
                    0.0f, 0.0f, 1.0f, 6.52f
                }};
            }
            if (g_retire_before_leaf) {
                unsigned char pkt[8] = {0};
                w_u32(pkt, 4u, g_retire_handle);
                at_writer_retire_1E7CD0(g_hook_state, g_retire_world, pkt, 0u);
            }
            return at_writer_leaf_5B2990(
                g_hook_state, pu->dst, pu->dst, pu->dst, pu->dst,
                pu->pal, pu->map, 4u, (uintptr_t)g_fake_engine + AT_RVA_LEAF_CUR_RET);
        }
    }
    return sim_skin_next(mesh_p, pool_p, opt_graph);
}

static void init_sim_pilot_unit(
    sim_pilot_unit *pu,
    sim_render_sys *rs,
    uintptr_t eng_base,
    uint32_t ref,
    uint64_t res_id,
    uint32_t nodes,
    uint32_t graph_handle_idx,
    uint32_t mesh_handle_idx) {
    memset(pu, 0, sizeof(*pu));
    pu->resource_id = res_id;
    w_u64(pu->hdr, 0x00u, (uint64_t)(eng_base + AT_RVA_UNIT_VTABLE));
    w_u32(pu->hdr, 0x08u, ref);
    w_u64(pu->hdr, 0x30u, (uint64_t)(uintptr_t)&pu->resource_id);
    w_u32(pu->hdr, 0x64u, 64u | graph_handle_idx);
    w_u64(pu->hdr, 0x68u, (uint64_t)((uintptr_t)rs->mgr + 0x10u));
    w_u32(pu->hdr, 0x70u, nodes);
    w_u64(pu->hdr, 0x98u, (uint64_t)(uintptr_t)pu->topology);
    w_u32(pu->hdr, 0xC8u, 1u);
    w_u64(pu->hdr, 0xD0u, (uint64_t)(uintptr_t)pu->mesh_entries);

    w_u32(pu->scene_graph, 0x10u, nodes);
    w_u64(pu->scene_graph, 0x20u, (uint64_t)(uintptr_t)pu->local_poses);
    w_u64(pu->scene_graph, 0x28u, (uint64_t)(uintptr_t)pu->world_poses);

    pu->local_poses[0][0] = 1.0f;
    pu->local_poses[0][4] = 1.0f;
    pu->local_poses[0][8] = 1.0f;
    pu->local_poses[0][12] = 1.0f;
    pu->local_poses[0][13] = 1.0f;
    pu->local_poses[0][14] = 1.0f;

    TEST_ASSERT(mesh_handle_idx > 0u && mesh_handle_idx < sizeof(rs->handles)/sizeof(rs->handles[0]),
                "mock mesh render index");
    uint32_t mh = 64u | mesh_handle_idx;
    w_u64(pu->mesh_entries, 0u, (uint64_t)(uintptr_t)pu->mesh_desc);
    w_u32(pu->mesh_desc, 4u, mh);
    w_u64(pu->mesh_desc, 8u, (uint64_t)((uintptr_t)rs->mgr + 0x10u));

    w_u64(pu->mesh_obj, 0x00u, (uint64_t)(eng_base + 0x1688950ULL));
    w_u32(pu->mesh_obj, 0x08u, 3u);
    rs->handles[mesh_handle_idx] = mh;
    rs->map[mesh_handle_idx] = mesh_handle_idx;
    rs->objects[mesh_handle_idx] = (uintptr_t)pu->mesh_obj;
    rs->types[mesh_handle_idx] = 3u;

    for (uint32_t k = 0; k < 4u; k++) {
        pu->pal[k] = k;
        pu->map[k] = k;
    }
}

static uintptr_t g_custom_walker_ptr;
static uintptr_t g_custom_walker_sg;

static uintptr_t custom_graph_lookup(uintptr_t u) {
    if (u == g_custom_walker_ptr) return g_custom_walker_sg;
    return sim_pilot_unit_graph(u);
}

static void test_mounted_pilot_cab_lift_and_lower_body_hide(
    at_writer_state *ws,
    sim_unit_mgr *um,
    sim_render_sys *rs) {
    reset_fixture(ws);
    memset(um->slots, 0, sizeof(um->slots));
    memset(um->gens, 0, sizeof(um->gens));
    InterlockedExchange(&ws->ready, 1);
    __atomic_store_n(&ws->pilot.mounts_armed, 1u, __ATOMIC_RELEASE);

    /*Verify garment lookup tables are strictly sorted & non-overlapping */
    TEST_ASSERT(at_is_lego_lower_garment(0x4D2F00B6C4929F00ULL) == 1, "Empire baked hips is lower garment");
    TEST_ASSERT(at_is_lego_lower_garment(0x7305FDF48136C05CULL) == 1, "Empire baked leg is lower garment");
    TEST_ASSERT(at_is_lego_lower_garment(0xF19F70AF86F4CDB0ULL) == 1, "Stormtrooper lean hips is lower garment");
    TEST_ASSERT(at_is_lego_lower_garment(0xBB11C8041C14C747ULL) == 0, "Empire baked torso is NOT lower garment");
    TEST_ASSERT(at_is_any_lego_garment(0xBB11C8041C14C747ULL) == 1, "Empire baked torso IS recognized upper garment");

    sim_walker w;
    bind_walker(&w, um, rs, (uintptr_t)g_fake_engine, 0u, 1u, 10u, 0u);
    at_mat4 id = {{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
    build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[0].native_local, &id, w.graph.cur);
    build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[0].native_local, &id, w.graph.prev);
    TEST_ASSERT(at_writer_tick(ws, 16u) == 1u, "admit walker for pilot cab test");

    sim_pilot_unit walker_sg_holder;
    memset(&walker_sg_holder, 0, sizeof(walker_sg_holder));
    /* Point walker_unit's scene_graph lookup at walker_sg_holder while keeping w.unit as walker_unit */
    for (unsigned k = 0; k < AT_S2C_NODES; k++) {
        const at_render48 *r = &w.graph.cur[k];
        float *m = walker_sg_holder.world_poses[k];
        m[0] = r->v[0]; m[4] = r->v[1]; m[8]  = r->v[2];  m[12] = r->v[3];
        m[1] = r->v[4]; m[5] = r->v[5]; m[9]  = r->v[6];  m[13] = r->v[7];
        m[2] = r->v[8]; m[6] = r->v[9]; m[10] = r->v[10]; m[14] = r->v[11];
        m[15] = 1.0f;
    }
    w_u32(walker_sg_holder.scene_graph, 0x10u, AT_S2C_NODES);
    w_u64(walker_sg_holder.scene_graph, 0x28u, (uint64_t)(uintptr_t)walker_sg_holder.world_poses);

    /* Verify direct cab local pose math: native attach_driver Z=2.68m -> lifted cab Z~6.52m, det==+1.0 */
    float base_id[16] = {1,0,0, 0,1,0, 0,0,1, 0,0,0, 1,1,1, 0};
    float lifted_pose[16] = {0};
    TEST_ASSERT(at_pilot_compute_cab_local_pose(
                    &ws->rig, walker_sg_holder.world_poses, AT_S2C_ATTACH_DRIVER_NODE,
                    AT_PILOT_CAB_OFFSET_X, AT_PILOT_CAB_OFFSET_Y, AT_PILOT_CAB_OFFSET_Z,
                    base_id, lifted_pose) == 1,
                "at_pilot_compute_cab_local_pose succeeds");
    const float *wp39 = walker_sg_holder.world_poses[AT_S2C_ATTACH_DRIVER_NODE];
    const float *exp_cab = AT_CLIP_POSES[0].expected_world[66];
    double exp_wx = exp_cab[0]*AT_PILOT_CAB_OFFSET_X + exp_cab[1]*AT_PILOT_CAB_OFFSET_Y + exp_cab[2]*AT_PILOT_CAB_OFFSET_Z + exp_cab[3];
    double exp_wy = exp_cab[4]*AT_PILOT_CAB_OFFSET_X + exp_cab[5]*AT_PILOT_CAB_OFFSET_Y + exp_cab[6]*AT_PILOT_CAB_OFFSET_Z + exp_cab[7];
    double exp_wz = exp_cab[8]*AT_PILOT_CAB_OFFSET_X + exp_cab[9]*AT_PILOT_CAB_OFFSET_Y + exp_cab[10]*AT_PILOT_CAB_OFFSET_Z + exp_cab[11];
    double world_x = wp39[0]*lifted_pose[9] + wp39[4]*lifted_pose[10] + wp39[8]*lifted_pose[11]  + wp39[12];
    double world_y = wp39[1]*lifted_pose[9] + wp39[5]*lifted_pose[10] + wp39[9]*lifted_pose[11]  + wp39[13];
    double world_z = wp39[2]*lifted_pose[9] + wp39[6]*lifted_pose[10] + wp39[10]*lifted_pose[11] + wp39[14];
    TEST_ASSERT(fabs(world_x - exp_wx) < 3e-3 && fabs(world_y - exp_wy) < 3e-3 && fabs(world_z - exp_wz) < 3e-3 && world_z > 6.50,
                "pilot world root lifted from Z=2.68m into swaying 2.28x AT-ST head cab (Z=6.52m)");
    double det3 = lifted_pose[0]*(lifted_pose[4]*lifted_pose[8] - lifted_pose[5]*lifted_pose[7]) -
                  lifted_pose[1]*(lifted_pose[3]*lifted_pose[8] - lifted_pose[5]*lifted_pose[6]) +
                  lifted_pose[2]*(lifted_pose[3]*lifted_pose[7] - lifted_pose[4]*lifted_pose[6]);
    TEST_ASSERT(fabs(det3 - 1.0) < 1e-6 && lifted_pose[12] == 1.0f && lifted_pose[13] == 1.0f && lifted_pose[14] == 1.0f,
                "lifted local pose preserves unit scale {1,1,1} and det==+1.0 for LEGO cm_solve_parent");

    /* Full scene-graph & render-hide integration test: avatar + LEGO leg + LEGO torso + realistic armor/cape */
    sim_pilot_unit avatar, lego_leg, lego_torso, real_armor;
    init_sim_pilot_unit(&avatar, rs, (uintptr_t)g_fake_engine, 0u, AT_HELLDIVER_AVATAR_ID, AT_HELLDIVER_NODES, 40u, 41u);
    init_sim_pilot_unit(&lego_leg, rs, (uintptr_t)g_fake_engine, 0u, 0x7305FDF48136C05CULL, 21u, 42u, 43u);
    init_sim_pilot_unit(&lego_torso, rs, (uintptr_t)g_fake_engine, 0u, 0xBB11C8041C14C747ULL, 29u, 44u, 45u);
    init_sim_pilot_unit(&real_armor, rs, (uintptr_t)g_fake_engine, 0u, 0x9999888877776666ULL, 4u, 46u, 47u);
    (void)register_sim_child_in_um(um, 4u, 5u, &avatar);
    (void)register_sim_child_in_um(um, 5u, 5u, &lego_leg);
    (void)register_sim_child_in_um(um, 6u, 5u, &lego_torso);
    (void)register_sim_child_in_um(um, 7u, 5u, &real_armor);

    /* Link avatar to walker node 39 (attach_driver) */
    avatar.topology[0].type = 2u;
    avatar.topology[0].parent = AT_S2C_ATTACH_DRIVER_NODE;
    w_u64(avatar.scene_graph, 0x18u, (uint64_t)(uintptr_t)walker_sg_holder.world_poses);
    w_u64(avatar.hdr, 0x1D0u, (uint64_t)(uintptr_t)w.unit.hdr);

    /* Link walker -> avatar (walker.unit.hdr needs 0x1E0 bytes; allocate padded walker unit copy) */
    unsigned char walker_padded[0x200];
    memset(walker_padded, 0, sizeof(walker_padded));
    memcpy(walker_padded, w.unit.hdr, sizeof(w.unit.hdr));
    w_u64(walker_padded, 0x1D8u, (uint64_t)(uintptr_t)avatar.hdr);
    w_u64(avatar.hdr, 0x1D0u, (uint64_t)(uintptr_t)walker_padded);
    um->slots[0] = (uintptr_t)walker_padded;
    ws->reg.slots[0].unit = (uintptr_t)walker_padded;

    /* Link avatar -> lego_leg -> lego_torso -> real_armor (with parent back-pointers at +0x1D0) */
    w_u64(avatar.hdr, 0x1D8u, (uint64_t)(uintptr_t)lego_leg.hdr);
    w_u64(lego_leg.hdr, 0x1D0u, (uint64_t)(uintptr_t)avatar.hdr);
    w_u64(lego_leg.hdr, 0x1E0u, (uint64_t)(uintptr_t)lego_torso.hdr);
    w_u64(lego_torso.hdr, 0x1D0u, (uint64_t)(uintptr_t)avatar.hdr);
    w_u64(lego_torso.hdr, 0x1E0u, (uint64_t)(uintptr_t)real_armor.hdr);
    w_u64(real_armor.hdr, 0x1D0u, (uint64_t)(uintptr_t)avatar.hdr);

    /* real_armor has node 0=spine1(21), node 1=r_thigh(10), node 2=l_foot(18), node 3=cape(36) */
    real_armor.topology[0].type = 2u; real_armor.topology[0].parent = 21u;
    real_armor.topology[1].type = 2u; real_armor.topology[1].parent = 10u;
    real_armor.topology[2].type = 2u; real_armor.topology[2].parent = 18u;
    real_armor.topology[3].type = 2u; real_armor.topology[3].parent = 36u;

    g_pilot_graph_units[0] = &avatar;
    g_pilot_graph_units[1] = &lego_leg;
    g_pilot_graph_units[2] = &lego_torso;
    g_pilot_graph_units[3] = &real_armor;
    g_pilot_graph_unit_cnt = 4u;
    g_pilot_avatar_mut = &avatar;

    g_custom_walker_ptr = (uintptr_t)walker_padded;
    g_custom_walker_sg = (uintptr_t)walker_sg_holder.scene_graph;

    ws->pilot.set_local_pose = sim_pilot_set_local_pose;
    ws->pilot.update_unit = sim_pilot_update_unit;
    ws->pilot.lookup_unit = sim_lookup_unit;
    ws->pilot.unit_graph_override = custom_graph_lookup;
    at_skin_job_fn prev_skin = ws->skin_next;
    ws->skin_next = ws->approved_skin_next = sim_pilot_skin_next;

    g_pilot_set_pose_calls = 0u;
    g_pilot_update_calls = 0u;
    for (int f = 0; f < 20; f++) {
        at_writer_step_pilots(ws, (uintptr_t)rs->world);
    }
    TEST_ASSERT(g_pilot_set_pose_calls == 20u, "20 frames wrote lifted pilot pose");
    TEST_ASSERT(g_pilot_update_calls == 80u, "updated avatar + all 3 child units across 20 frames");
    TEST_ASSERT(fabsf(avatar.local_poses[0][11] - lifted_pose[11]) < 1e-4f,
                "unoverwritten-pose guard prevents cumulative Z drift across 20 paused frames");
    TEST_ASSERT(ws->fast.pilot_mesh_count == 3u, "published avatar, lego_leg, and real_armor hide entries (skipping lego_torso)");

    /* Dispatch 512B80 -> 5B2990 on lego_leg, lego_torso, and real_armor */
    at_writer_dispatch_512B80(ws, lego_leg.mesh_obj, (void *)(rs->world + 0x318u), NULL,
                              (uintptr_t)g_fake_engine + AT_RVA_CALLER_REST, NULL);
    for (unsigned k = 0; k < 4u; k++) {
        TEST_ASSERT(lego_leg.dst[k].v[0] == 0.0f && lego_leg.dst[k].v[5] == 0.0f && lego_leg.dst[k].v[10] == 0.0f &&
                    fabsf(lego_leg.dst[k].v[11] - (6.52f + AT_PILOT_WAIST_MODEL_Z)) < 1e-3f,
                    "LEGO leg skinning matrices collapsed to zero linear area at cab waist");
    }

    at_writer_dispatch_512B80(ws, lego_torso.mesh_obj, (void *)(rs->world + 0x318u), NULL,
                              (uintptr_t)g_fake_engine + AT_RVA_CALLER_REST, NULL);
    TEST_ASSERT(lego_torso.dst[0].v[0] == 1.0f && lego_torso.dst[0].v[5] == 1.0f && lego_torso.dst[0].v[10] == 1.0f,
                "LEGO torso skinning matrices remain 100% intact inside cab");

    at_writer_dispatch_512B80(ws, real_armor.mesh_obj, (void *)(rs->world + 0x318u), NULL,
                              (uintptr_t)g_fake_engine + AT_RVA_CALLER_REST, NULL);
    TEST_ASSERT(real_armor.dst[0].v[0] == 1.0f && real_armor.dst[0].v[5] == 1.0f,
                "realistic armor spine1 matrix remains intact");
    for (unsigned k = 1u; k < 4u; k++) {
        TEST_ASSERT(real_armor.dst[k].v[0] == 0.0f && real_armor.dst[k].v[5] == 0.0f && real_armor.dst[k].v[10] == 0.0f,
                    "realistic armor r_thigh, l_foot, and cape matrices collapsed to cab waist");
    }

    /* A different walker can disappear while the pilot is drawing. Then
     * retire the actual owner between selection and leaf on each chassis. */
    sim_walker sibling;
    bind_walker(&sibling, um, rs, (uintptr_t)g_fake_engine, 1u, 1u, 11u, 0u);
    TEST_ASSERT(at_writer_tick(ws, 0u) == 1u, "admit independent second walker");
    g_retire_world = (uintptr_t)rs->world;
    g_retire_handle = sibling.handle;
    g_retire_before_leaf = 1;
    at_writer_dispatch_512B80(ws, lego_leg.mesh_obj, (void *)(rs->world + 0x318u), NULL,
                              (uintptr_t)g_fake_engine + AT_RVA_CALLER_REST, NULL);
    TEST_ASSERT(ws->fast.count == 1u && ws->fast.pilot_mesh_count == 3u && lego_leg.dst[0].v[0] == 0.f,
                "unrelated retirement keeps the live pilot mask");
    um->slots[1] = 0;
    const uint64_t replacements[] = {
        AT_UNIT_EXO49_RESOURCE_ID, AT_UNIT_EXO51_RESOURCE_ID, AT_UNIT_EXO55_RESOURCE_ID, AT_UNIT_RESOURCE_ID
    };
    unsigned stale_leaf = 0, stale_table = 0, stale_reuse = 0;
    for (unsigned i = 0; i < 4u; ++i) {
        g_retire_handle = w.handle;
        g_retire_before_leaf = 1;
        at_writer_dispatch_512B80(ws, lego_leg.mesh_obj, (void *)(rs->world + 0x318u), NULL,
                                  (uintptr_t)g_fake_engine + AT_RVA_CALLER_REST, NULL);
        g_retire_before_leaf = 0;
        TEST_ASSERT(ws->fast.count == 0u, "draw retired the expected walker");
        stale_table += ws->fast.pilot_mesh_count != 0u;
        stale_leaf += lego_leg.dst[0].v[0] != 1.f;
        w.unit.resource_id = replacements[i];
        TEST_ASSERT(at_writer_tick(ws, 0u) == 1u && ws->reg.slots[0].resource_id == replacements[i],
                    "same slot and handle now represent replacement chassis");
        at_writer_dispatch_512B80(ws, lego_leg.mesh_obj, (void *)(rs->world + 0x318u), NULL,
                                  (uintptr_t)g_fake_engine + AT_RVA_CALLER_REST, NULL);
        stale_reuse += lego_leg.dst[0].v[0] != 1.f;
        at_writer_step_pilots(ws, (uintptr_t)rs->world);
        at_writer_dispatch_512B80(ws, lego_leg.mesh_obj, (void *)(rs->world + 0x318u), NULL,
                                  (uintptr_t)g_fake_engine + AT_RVA_CALLER_REST, NULL);
        TEST_ASSERT(ws->fast.pilot_mesh_count == 3u && lego_leg.dst[0].v[0] == 0.f,
                    "current mount verification restores the correct mask");
    }
    /* A replacement detected by reconciliation alone owes the same handoff. */
    unsigned stale_scavenged = 0, lost_masks = 0, failed_unlinks = 0;
    float worst_residual = 0.0f;
    for (unsigned i = 0; i < 4u; ++i) {
        w.unit.resource_id = replacements[i];
        TEST_ASSERT(at_writer_tick(ws, 0u) == 1u && ws->reg.slots[0].resource_id == replacements[i],
                    "scavenge detects the changed model without removal notification");
        stale_scavenged += ws->fast.pilot_mesh_count != 0u;
        at_writer_step_pilots(ws, (uintptr_t)rs->world);
        TEST_ASSERT(ws->fast.pilot_mesh_count == 3u, "current pilot masks recover after scavenge");

        /* A bad parent frame can interrupt a paused avatar whose local root
         * still contains our cab lift. Never treat that lift as a new base. */
        float *attach = walker_sg_holder.world_poses[AT_S2C_ATTACH_DRIVER_NODE];
        float saved[16];
        memcpy(saved, attach, sizeof saved);
        if (i & 1u) attach[12] = NAN;
        else memset(attach, 0, 3u * sizeof(float));
        g_pilot_set_pose_calls = g_pilot_update_calls = 0u;
        at_writer_step_pilots(ws, (uintptr_t)rs->world);
        TEST_ASSERT(!g_pilot_set_pose_calls && !g_pilot_update_calls && !ws->fast.pilot_mesh_count,
                    "rejected parent pose issues no writes or stale hide entries");
        memcpy(attach, saved, sizeof saved);
        at_writer_step_pilots(ws, (uintptr_t)rs->world);
        lost_masks += ws->fast.pilot_mesh_count != 3u || g_pilot_set_pose_calls != 1u ||
                      fabsf(avatar.local_poses[0][11] - lifted_pose[11]) > 1e-4f;
        w_u64(walker_padded, 0x1D8u, 0ULL);
        w_u64(avatar.hdr, 0x1D0u, 0ULL);
        w_u64(avatar.scene_graph, 0x18u, 0ULL);
        at_writer_step_pilots(ws, (uintptr_t)rs->world);
        float residual = fabsf(avatar.local_poses[0][11]);
        if (residual > worst_residual) worst_residual = residual;
        failed_unlinks += residual > 1e-5f;

        /* Give each chassis an independent fresh attachment. */
        memcpy(avatar.local_poses[0], base_id, sizeof base_id);
        w_u64(walker_padded, 0x1D8u, (uint64_t)(uintptr_t)avatar.hdr);
        w_u64(avatar.hdr, 0x1D0u, (uint64_t)(uintptr_t)walker_padded);
        w_u64(avatar.scene_graph, 0x18u, (uint64_t)(uintptr_t)walker_sg_holder.world_poses);
        at_writer_step_pilots(ws, (uintptr_t)rs->world);
    }
    fprintf(stderr, "W06 cab lost masks=%u failed exits=%u of 4, max local Z residual=%.6fm\n",
            lost_masks, failed_unlinks, worst_residual);
    TEST_ASSERT(!lost_masks && !failed_unlinks, "verified pilot recovers pose and unlink after a rejected parent frame");
    fprintf(stderr, "WRECK114 stale leaf=%u published=%u reused=%u scavenged=%u of 4 each\n",
            stale_leaf, stale_table, stale_reuse, stale_scavenged);
    TEST_ASSERT(!stale_leaf && !stale_table && !stale_reuse && !stale_scavenged,
                "no mask persists past its walker owner");

    /* No intervening valid solve before exit. */
    float saved_z = walker_sg_holder.world_poses[AT_S2C_ATTACH_DRIVER_NODE][14];
    walker_sg_holder.world_poses[AT_S2C_ATTACH_DRIVER_NODE][14] = NAN;
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    TEST_ASSERT(ws->pilot.active_mount_count == 1u && !ws->fast.pilot_mesh_count,
                "repeated rejected frames retain only the verified base");
    walker_sg_holder.world_poses[AT_S2C_ATTACH_DRIVER_NODE][14] = saved_z;

    /* Unlink pilot -> base pose restored cleanly and pilot_mesh_count drops to 0 */
    w_u64(walker_padded, 0x1D8u, 0ULL);
    w_u64(avatar.hdr, 0x1D0u, 0ULL);
    w_u64(avatar.scene_graph, 0x18u, 0ULL);
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    TEST_ASSERT(ws->fast.pilot_mesh_count == 0u, "pilot_mesh_count cleared immediately on disembark");
    TEST_ASSERT(fabsf(avatar.local_poses[0][11]) < 1e-5f, "disembark restored unmodified base local pose");

    /* Leave a readable retired slab and a matching pose. Generation must veto restoration. */
    w_u64(walker_padded, 0x1D8u, (uint64_t)(uintptr_t)avatar.hdr);
    w_u64(avatar.hdr, 0x1D0u, (uint64_t)(uintptr_t)walker_padded);
    w_u64(avatar.scene_graph, 0x18u, (uint64_t)(uintptr_t)walker_sg_holder.world_poses);
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    TEST_ASSERT(ws->pilot.active_mount_count == 1u, "pilot remounted");
    walker_sg_holder.world_poses[AT_S2C_ATTACH_DRIVER_NODE][14] = NAN;
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    walker_sg_holder.world_poses[AT_S2C_ATTACH_DRIVER_NODE][14] = saved_z;
    w_u64(walker_padded, 0x1D8u, 0ULL);
    w_u64(avatar.hdr, 0x1D0u, 0ULL);
    w_u64(avatar.scene_graph, 0x18u, 0ULL);
    um->gens[4]++;
    g_pilot_set_pose_calls = g_pilot_update_calls = 0;
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    TEST_ASSERT(!g_pilot_set_pose_calls && !g_pilot_update_calls && !ws->pilot.active_mount_count,
                "retired pilot slab with changed generation is never restored");

    LONG before = assertion_count;
    for (unsigned cycle = 0; cycle < 64; ++cycle) {
        __atomic_store_n(&ws->pilot.mounts_armed, 1u, __ATOMIC_RELEASE);
        register_sim_child_in_um(um, 4u, (uint8_t)(224u + cycle), &avatar);
        memcpy(avatar.local_poses[0], base_id, sizeof base_id);
        w_u64(walker_padded, 0x1D8u, (uintptr_t)avatar.hdr);
        w_u64(avatar.hdr, 0x1D0u, (uintptr_t)walker_padded);
        w_u64(avatar.scene_graph, 0x18u, (uintptr_t)walker_sg_holder.world_poses);
        at_writer_step_pilots(ws, (uintptr_t)rs->world);
        TEST_ASSERT(ws->pilot.active_mount_count == 1 && ws->fast.pilot_mesh_count == 3, "fresh pilot mask");
        TEST_ASSERT(fabsf(lifted_pose[11]) > 1e-4f && fabsf(avatar.local_poses[0][11] - lifted_pose[11]) < 1e-4f,
                    "pilot reaches cab height before unlink");
        w_u64(walker_padded, 0x1D8u, 0);
        w_u64(avatar.hdr, 0x1D0u, 0);
        w_u64(avatar.scene_graph, 0x18u, 0);
        /* Include the 255 -> 0 generation rollover on a retired seat. */
        if (cycle & 1u) um->gens[4]++;
        if (cycle == 31u) TEST_ASSERT(!um->gens[4], "pilot generation wrapped");
        g_pilot_set_pose_calls = g_pilot_update_calls = 0;
        at_writer_step_pilots(ws, (uintptr_t)rs->world);
        if (cycle & 1u) {
            TEST_ASSERT(!g_pilot_set_pose_calls && !g_pilot_update_calls, "retired pilot untouched");
        } else {
            TEST_ASSERT(fabsf(avatar.local_poses[0][11]) < 1e-5f, "pilot restored on exit");
        }
        unsigned char packet[8] = {0};
        w_u32(packet, 4u, w.handle);
        at_writer_retire_1E7CD0(ws, (uintptr_t)rs->world, packet, 0u);
        at_writer_disarm_mounts(ws);
        TEST_ASSERT(!ws->pilot.mounts_armed && !ws->pilot.active_mount_count &&
                    !ws->fast.count && !ws->fast.pilot_mesh_count, "ship clears retired walker");
        TEST_ASSERT(at_writer_tick(ws, 0u) == 1u, "readmit recycled walker");
    }
    printf("Pilot soak: %ld checks\n", assertion_count - before);

    ws->skin_next = ws->approved_skin_next = prev_skin;
    ws->pilot.unit_graph_override = NULL;
    g_pilot_avatar_mut = NULL;
    g_pilot_graph_unit_cnt = 0u;
    printf("[PASS] test_mounted_pilot_cab_lift_and_lower_body_hide\n");
}

static at_mat4 make_rot_xyz(double rx_deg, double ry_deg, double rz_deg, double tx, double ty, double tz) {
    const double d2r = 3.14159265358979323846 / 180.0;
    double cx = cos(rx_deg * d2r), sx = sin(rx_deg * d2r);
    double cy = cos(ry_deg * d2r), sy = sin(ry_deg * d2r);
    double cz = cos(rz_deg * d2r), sz = sin(rz_deg * d2r);
    at_mat4 mx = {{ 1,0,0,0, 0,cx,-sx,0, 0,sx,cx,0, 0,0,0,1 }};
    at_mat4 my = {{ cy,0,sy,0, 0,1,0,0, -sy,0,cy,0, 0,0,0,1 }};
    at_mat4 mz = {{ cz,-sz,0,0, sz,cz,0,0, 0,0,1,0, 0,0,0,1 }};
    at_mat4 r = mul_mat4_host(&mz, &my);
    r = mul_mat4_host(&r, &mx);
    r.v[3] = tx; r.v[7] = ty; r.v[11] = tz;
    return r;
}

static at_mat4 apply_rot_xyz_host(double rx_deg, double ry_deg, double rz_deg, double tx, double ty, double tz, const at_mat4 *base) {
    at_mat4 rot = make_rot_xyz(rx_deg, ry_deg, rz_deg, tx, ty, tz);
    return mul_mat4_host(&rot, base);
}

static void solve_native_pose_from_world_targets(
    const at_rig *rig,
    const at_mat4 *w_boss_target,
    const at_mat4 *w_foot_r_target,
    const at_mat4 *w_foot_l_target,
    at_pose *out_pose) {
    /* Build a native pose whose retargeted FK produces exact w_boss_target (13) and w_foot_r/l_target (38/61). */
    at_mat4 scaled_w[AT_JOINTS];
    for (unsigned j = 0; j < AT_JOINTS; j++) {
        out_pose->local[j] = rig->native_local[j];
        scaled_w[j] = rig->auth_world_198[j];
    }
    /* Set joint 13 (parent 9, which is identity at origin) so scaled_local[13] == w_boss_target */
    at_mat4 inv_p13;
    TEST_ASSERT(at_inv_affine(&scaled_w[rig->parent[13]], &inv_p13) == AT_OK, "inv p13");
    at_mat4 sl13 = mul_mat4_host(&inv_p13, w_boss_target);
    out_pose->local[13] = sl13;
    for (unsigned k = 3; k < 12; k += 4) {
        out_pose->local[13].v[k] = rig->native_local[13].v[k] +
                                   (sl13.v[k] - rig->authored_local[13].v[k]) / rig->ratio[13];
    }
    /* Recompute FK down to parents of 38 (34) and 61 (57) */
    for (unsigned j = 1; j < AT_JOINTS; j++) {
        at_mat4 sl = out_pose->local[j];
        for (unsigned k = 3; k < 12; k += 4) {
            sl.v[k] = rig->authored_local[j].v[k] + rig->ratio[j] * (out_pose->local[j].v[k] - rig->native_local[j].v[k]);
        }
        scaled_w[j] = mul_mat4_host(&scaled_w[rig->parent[j]], &sl);
    }
    const unsigned fts[2] = { 38u, 61u };
    const at_mat4 *ft_targets[2] = { w_foot_r_target, w_foot_l_target };
    for (unsigned side = 0; side < 2; side++) {
        unsigned ft = fts[side];
        at_mat4 inv_pft;
        TEST_ASSERT(at_inv_affine(&scaled_w[rig->parent[ft]], &inv_pft) == AT_OK, "inv pft");
        at_mat4 sl_ft = mul_mat4_host(&inv_pft, ft_targets[side]);
        out_pose->local[ft] = sl_ft;
        for (unsigned k = 3; k < 12; k += 4) {
            out_pose->local[ft].v[k] = rig->native_local[ft].v[k] +
                                       (sl_ft.v[k] - rig->authored_local[ft].v[k]) / rig->ratio[ft];
        }
    }
}

static void pack_native_pose(const at_rig *rig, const at_pose *pose, at_render48 graph[AT_S2C_NODES]) {
    at_mat4 native[AT_JOINTS];
    native[0] = pose->local[0];
    for (unsigned j = 1; j < AT_JOINTS; ++j)
        native[j] = mul_mat4_host(&native[rig->parent[j]], &pose->local[j]);
    for (unsigned k = 0; k < AT_S2C_NODES; ++k)
        TEST_ASSERT(at_pack(&native[AT_S2C_ORIG_JOINT[k]], &graph[k]) == AT_OK, "native clip");
}

/* Sweep a leg through the chassis axle, then back to a normal downward pose.
 * Use native float render inputs. A smooth crossing used to move each knee
 * by over two metres while the foot moved by less than one millimetre. */
static void test_lateral_crossing(const at_rig *rig, const double rims[2][4][3],
                                  const double sockets[2][3]) {
    at_leg_history history = {0};
    at_render48 prior[AT_S2C_NODES], current[AT_S2C_NODES];
    at_private_graph graph, repeated, control;
    double peak = 0;
    for (int frame = -10; frame <= 200; ++frame) {
        const double angle = frame <= 10 ? frame * .000125 : .00125 + (frame - 10) * .025;
        at_mat4 feet[] = {rig->auth_world_198[38], rig->auth_world_198[61]};
        for (unsigned s = 0; s < 2; ++s) {
            for (unsigned k = 0; k < 3; ++k)
                feet[s].v[4*k+3] += rims[s][0][k] - .5*(rims[s][3][k]+sockets[s][k]);
            feet[s].v[3] += (s ? -4 : 4)*cos(angle);
            feet[s].v[11] += 4*sin(angle);
        }
        at_pose pose;
        solve_native_pose_from_world_targets(rig, &rig->auth_world_198[13], &feet[0], &feet[1], &pose);
        pack_native_pose(rig, &pose, current);
        if (frame == -10) {
            memcpy(prior, current, sizeof(prior));
            continue;
        }
        TEST_ASSERT(at_evaluate_s2c_tracked(rig, current, prior, AT_S2C_NODES, &graph, &history) == AT_OK,
                    "lateral crossing");
        if (frame > -9)
            TEST_ASSERT(!memcmp(graph.graph[1], repeated.graph[0], sizeof(current)), "prior draw continuity");
        TEST_ASSERT(at_evaluate_s2c_tracked(rig, current, prior, AT_S2C_NODES, &repeated, &history) == AT_OK &&
                    !memcmp(graph.graph, repeated.graph, sizeof(graph.graph)), "repeat mesh has identical pose");
        for (unsigned s = 0; s < 2; ++s) {
            const unsigned thigh = 1 + 3*s;
            double knee[2][3];
            for (unsigned t = 0; t < 2; ++t) {
                at_mat4 m;
                TEST_ASSERT(at_unpack(&graph.graph[t][AT_SKIN_BONES[thigh]], &m) == AT_OK, "thigh");
                eval_hinge_point(&m, &rig->inv_auth_world_skin[thigh], rims[s][1], knee[t]);
            }
            double travel = dist3_host(knee[0], knee[1]);
            if (frame <= 10) peak = fmax(peak, travel);
            TEST_ASSERT(travel < .25, "no jump on recovery");
        }
        if (frame == 8 || frame == 200) {
            TEST_ASSERT(at_evaluate_s2c_pair(rig, current, prior, AT_S2C_NODES, &control) == AT_OK, "control");
            TEST_ASSERT((memcmp(graph.graph, control.graph, sizeof(graph.graph)) == 0) == (frame == 200),
                        "adjustment ends after leaving the pole");
        }
        memcpy(prior, current, sizeof(prior));
        if (frame == 8) {
            at_leg_history saved = history;
            TEST_ASSERT(at_evaluate_s2c_tracked(rig, current, prior, AT_S2C_NODES, &graph,
                        (at_leg_history *)(void *)&graph) == AT_OVERLAP, "reject overlapping history");
            current[4].v[3] = NAN;
            TEST_ASSERT(at_evaluate_s2c_tracked(rig, current, prior, AT_S2C_NODES, &graph, &history) != AT_OK &&
                        !memcmp(&history, &saved, sizeof(saved)) &&
                        !memcmp(graph.graph, repeated.graph, sizeof(graph.graph)), "invalid sample rolls back");
        }
    }
    printf("   Lateral crossing maximum travel at knee = %.6f m\n", peak);
    TEST_ASSERT(peak < .002, "no lateral knee flip");
}


/* R59 patch 1038, measured on the two actual rims in each joint. The
 * contact faces on the right sit 43 mm apart along the axle. A common
 * model-space point on both bones cannot detect an incorrect pivot. */
static void test_mesh_landmarks(const at_rig *rig) {
    static const double rims[2][4][3] = {
        {{0.9350,-1.8291,4.9290}, {1.6283,-2.7570,4.5303},
         {1.5851,-2.5679,4.7129}, {1.5600,-1.8901,0.5507}},
        {{-0.9350,-1.8201,4.9382}, {-1.6359,-2.7735,4.6105},
         {-1.6359,-2.8329,4.5461}, {-1.5637,-1.8909,0.4362}}
    };
    static const double sockets[2][3] = {
        {1.5600,-1.8923,0.4661}, {-1.5637,-1.8923,0.4661}
    };
    test_lateral_crossing(rig, rims, sockets);
    static const double offsets[][3] = {
        {0,0,0}, {0,0,-14}, {0,9,-3}, {0,-9,-3},
        {3,2,-5}, {-3,-2,-5}, {0,0,4.4}, {0,0,8}, {0,1.4,.45}
    };
    /* Exercise the zero-length ray and the chassis-X fallback as well. */
    double peak[2] = {0}, extended[2] = {0}, hip[2] = {0}, ankle[2] = {0};
    double axis_err = 0;
    for (unsigned i = 0; i < sizeof(offsets)/sizeof(offsets[0])+2; ++i) {
        at_pair pair;
        for (unsigned t = 0; t < 2; ++t) {
            at_mat4 feet[2] = {rig->auth_world_198[38], rig->auth_world_198[61]};
            for (unsigned side = 0; side < 2; ++side) {
                for (unsigned k = 0; k < 3; ++k) {
                    const unsigned count = sizeof(offsets)/sizeof(offsets[0]);
                    if (i < count) {
                        feet[side].v[4*k+3] += offsets[i][k] * ((k == 0 && side != t) ? -1 : 1);
                    } else {
                        feet[side].v[4*k+3] += rims[side][0][k] - (rims[side][3][k]+sockets[side][k])/2;
                        if (i == count+1 && k == 0) feet[side].v[3] += side ? -6 : 6;
                    }
                }
                if (t) {
                    at_mat4 pitched = apply_rot_xyz_host(28, -15, 32, 0, 0, 0, &feet[side]);
                    for (unsigned k = 0; k < 3; ++k) pitched.v[4*k+3] = feet[side].v[4*k+3];
                    feet[side] = pitched;
                }
            }
            solve_native_pose_from_world_targets(rig, &rig->auth_world_198[13], &feet[0], &feet[1],
                                                 t ? &pair.previous : &pair.current);
        }
        at_retarget_result res;
        TEST_ASSERT(at_retarget_pair(rig,&pair,&res)==AT_OK,"retarget edge poses");
        for (unsigned t = 0; t < 2; ++t) for (unsigned side = 0; side < 2; ++side) {
            at_mat4 w[4], motion[4];
            unsigned skin[4] = {0,1+3*side,2+3*side,3+3*side};
            for (unsigned k = 0; k < 4; ++k) {
                TEST_ASSERT(at_unpack(&res.packed[t][AT_SKIN_ORIG_JOINTS[skin[k]]],&w[k])==AT_OK,
                            "packed segment transform");
                motion[k] = mul_mat4_host(&w[k], &rig->inv_auth_world_skin[skin[k]]);
            }
            for (unsigned k=0;k<3;++k)
                axis_err = fmax(axis_err,fabs(motion[1].v[4*k]-motion[2].v[4*k]));
            double a[3], b[3];
            const double (*r)[3] = rims[side];
            eval_hinge_point(&w[0], &rig->inv_auth_world_skin[skin[0]],r[0],a);
            eval_hinge_point(&w[1], &rig->inv_auth_world_skin[skin[1]],r[0],b);
            hip[side]=fmax(hip[side],dist3_host(a,b));
            eval_hinge_point(&w[1], &rig->inv_auth_world_skin[skin[1]],r[1],a);
            eval_hinge_point(&w[2], &rig->inv_auth_world_skin[skin[2]],r[2],b);
            double gap=dist3_host(a,b);
            peak[side]=fmax(peak[side],gap);
            if (i==1 && !t) extended[side]=gap;
            eval_hinge_point(&w[2], &rig->inv_auth_world_skin[skin[2]],r[3],a);
            eval_hinge_point(&w[3], &rig->inv_auth_world_skin[skin[3]],sockets[side],b);
            ankle[side]=fmax(ankle[side],dist3_host(a,b));
        }
    }
    for (unsigned side = 0; side < 2; ++side)
        printf("[MESH] side=%u knee_rest=%.6f extended=%.6f peak=%.6f hip=%.6f ankle=%.6f axis_err=%.3e\n",
               side,dist3_host(rims[side][1],rims[side][2]),extended[side],peak[side],hip[side],ankle[side],axis_err);
    for (unsigned side = 0; side < 2; ++side) {
        TEST_ASSERT(peak[side] <= dist3_host(rims[side][1],rims[side][2])+2e-5 &&
                    peak[side] < .463, "knee rim centers remain within authored offset and one hub radius");
        TEST_ASSERT(hip[side] < 2e-5,"hip pin seated");
        TEST_ASSERT(ankle[side] <= dist3_host(rims[side][3],sockets[side])+2e-5,
                    "ankle hubs stay within authored offset");
    }
    TEST_ASSERT(axis_err < 2e-6,"knee axle stays parallel on both links");
}

static void test_digitigrade_leg_ik_hinge_lock_and_planted_stance(at_writer_state *ws) {
    const at_rig *rig = &ws->rig;
    at_mat4 binds_8[8];
    for (unsigned b = 0; b < 8; b++) {
        at_render48 r;
        memcpy(r.v, AT_BINDS_48_U32[b], sizeof(r.v));
        TEST_ASSERT(at_unpack(&r, &binds_8[b]) == AT_OK, "unpack bind ik test");
    }

    test_mesh_landmarks(rig);
    /* 1. Exact Rest Pose Identity (< 1e-12 m double, < 1e-6 m packed float32, Z=0.0000 m planted foot contact) */
    at_pair rest_pair;
    for (unsigned j = 0; j < AT_JOINTS; j++) {
        rest_pair.current.local[j] = rig->native_local[j];
        rest_pair.previous.local[j] = rig->native_local[j];
    }
    at_retarget_result rest_res;
    TEST_ASSERT(at_retarget_pair(rig, &rest_pair, &rest_res) == AT_OK, "rest retarget_pair");
    double max_rest_double_dev = 0.0;
    double max_rest_packed_dev = 0.0;
    at_mat4 act_rest_8[8], exp_rest_8[8];
    for (unsigned b = 0; b < 8; b++) {
        unsigned j = AT_SKIN_ORIG_JOINTS[b];
        act_rest_8[b] = rest_res.world[0][j];
        exp_rest_8[b] = rig->auth_world_198[j];
        for (unsigned k = 0; k < 12; k++) {
            double d = fabs(rest_res.world[0][j].v[k] - rig->auth_world_198[j].v[k]);
            if (d > max_rest_double_dev) max_rest_double_dev = d;
            double dp = fabs((double)rest_res.packed[0][j].v[k] - (double)(float)rig->auth_world_198[j].v[k]);
            if (dp > max_rest_packed_dev) max_rest_packed_dev = dp;
        }
    }
    double rest_vert_err = eval_pose_vertex_err(act_rest_8, exp_rest_8, binds_8);
    double rest_hinge_gap = check_all_six_leg_hinges(rig, rest_res.world[0]);
    TEST_ASSERT(max_rest_double_dev < 1e-12 && rest_vert_err < 1e-12, "rest double deviation < 1e-12 m");
    TEST_ASSERT(max_rest_packed_dev < 1e-6, "rest packed float32 deviation < 1e-6 m");
    TEST_ASSERT(rest_hinge_gap < 1e-12, "rest hinge separation == 0.000000 m");

    /* Check planted AT-ST foot sole points at Z = 0.0000 m (under ankle [+-1.26, -1.96, 0.0] and toe [+-1.26, +0.10, 0.0]) */
    const double sole_r_pts[2][3] = { { 1.2600, -1.9600, 0.0000 }, { 1.2600, 0.1000, 0.0000 } };
    const double sole_l_pts[2][3] = { {-1.2633, -1.9600, 0.0000 }, {-1.2633, 0.1000, 0.0000 } };
    for (unsigned sp = 0; sp < 2; sp++) {
        double pr[3], pl[3];
        eval_hinge_point(&rest_res.world[0][38], &rig->inv_auth_world_skin[3], sole_r_pts[sp], pr);
        eval_hinge_point(&rest_res.world[0][61], &rig->inv_auth_world_skin[6], sole_l_pts[sp], pl);
        TEST_ASSERT(fabs(pr[2]) < 1e-12 && fabs(pl[2]) < 1e-12, "rest planted foot sole exact Z = 0.0000 m");
    }

    /* 2. Walk Stride (+1.40m fwd, +0.45m R step lift + -18 deg toe pitch, -0.25m pelvis crouch, L foot planted Z=0) */
    at_mat4 boss_walk = apply_rot_xyz_host(0.0, 0.0, 0.0, 0.0, 0.70, -0.25, &rig->auth_world_198[13]);
    at_mat4 ft_l_planted = rig->auth_world_198[61]; /* Planted flat on Z = 0.0000m ground */
    at_mat4 ft_r_step = apply_rot_xyz_host(-18.0, 0.0, 0.0, 0.0, 1.40, 0.45, &rig->auth_world_198[38]);
    /* Keep ft_r_step translation at +1.40m fwd, +0.45m lift relative to rest foot pivot */
    ft_r_step.v[3]  = rig->auth_world_198[38].v[3];
    ft_r_step.v[7]  = rig->auth_world_198[38].v[7]  + 1.40;
    ft_r_step.v[11] = rig->auth_world_198[38].v[11] + 0.45;

    at_pair walk_pair;
    solve_native_pose_from_world_targets(rig, &boss_walk, &ft_r_step, &ft_l_planted, &walk_pair.current);
    walk_pair.previous = walk_pair.current;
    at_retarget_result walk_res;
    TEST_ASSERT(at_retarget_pair(rig, &walk_pair, &walk_res) == AT_OK, "walk stride retarget_pair");
    TEST_ASSERT(check_all_six_leg_hinges(rig, walk_res.world[0]) < 1e-9, "walk stride 0.000m hinge lock");
    for (unsigned sp = 0; sp < 2; sp++) {
        double pl[3];
        eval_hinge_point(&walk_res.world[0][61], &rig->inv_auth_world_skin[6], sole_l_pts[sp], pl);
        TEST_ASSERT(fabs(pl[2]) < 1e-9, "planted stance left foot sole stays at exact Z = 0.0000 m during crouch/stride");
    }
    static const double H_ANKLE_R[3] = {  1.5600, -1.8912,  0.5084 };
    double ank_r_walk[3];
    eval_hinge_point(&walk_res.world[0][38], &rig->inv_auth_world_skin[3], H_ANKLE_R, ank_r_walk);
    TEST_ASSERT(fabs(ank_r_walk[2] - (0.5084 + .62*.45/hypot(1,.15))) < 1e-6 &&
                fabs(ank_r_walk[1]-H_ANKLE_R[1]-1.40) < 1e-6 && fabs(ank_r_walk[0]-H_ANKLE_R[0]) < 1e-6,
                "soft ankle lift retains 1.40 m stride without a toe-pitch lever-arm jump");
    TEST_ASSERT(fabs(walk_res.world[0][13].v[11] - rig->auth_world_198[13].v[11] + .16) < 1e-9,
                "pelvis crouch retains 64% of its vertical excursion");

    /* A translated, tilted root must transport the whole solved step. */
    at_mat4 frame = make_rot_xyz(19, -13, 35, -8, 12, 6);
    walk_pair.current.local[0] = frame;
    for (unsigned k = 3; k < 12; k += 4) walk_pair.current.local[0].v[k] /= rig->ratio[0];
    at_retarget_result tilted;
    TEST_ASSERT(at_retarget_pair(rig, &walk_pair, &tilted) == AT_OK, "tilted step");
    for (unsigned b = 0; b < 8; ++b) {
        unsigned j = AT_SKIN_ORIG_JOINTS[b];
        at_mat4 expected = mul_mat4_host(&frame, &walk_res.world[0][j]);
        for (unsigned k = 0; k < 12; ++k)
            TEST_ASSERT(fabs(tilted.world[0][j].v[k] - expected.v[k]) < 1e-9,
                        "root motion and slope do not leak into swing or bob");
        TEST_ASSERT(!memcmp(&tilted.packed[1][j], &walk_res.packed[1][j], sizeof(at_render48)),
                    "root change does not affect the previous pose");
    }

    /* 3. 25-deg Turn + +0.60m / 10-deg Slope Rock + Extreme Over-Reach / Collapsed / 180-deg Ragdoll */
    at_mat4 boss_slope = apply_rot_xyz_host(6.0, -4.0, 25.0, 0.25, -0.30, 0.15, &rig->auth_world_198[13]);
    at_mat4 ft_r_slope = apply_rot_xyz_host(10.0, 0.0, 25.0, 0.0, 0.0, 0.0, &rig->auth_world_198[38]);
    ft_r_slope.v[3]  = rig->auth_world_198[38].v[3]  + 0.35;
    ft_r_slope.v[7]  = rig->auth_world_198[38].v[7]  + 0.80;
    ft_r_slope.v[11] = rig->auth_world_198[38].v[11] + 0.60;
    at_mat4 ft_l_slope = apply_rot_xyz_host(0.0, 0.0, 25.0, 0.0, 0.0, 0.0, &rig->auth_world_198[61]);
    ft_l_slope.v[3]  = rig->auth_world_198[61].v[3]  - 0.20;
    ft_l_slope.v[7]  = rig->auth_world_198[61].v[7]  - 0.40;
    ft_l_slope.v[11] = rig->auth_world_198[61].v[11];

    at_pair slope_pair;
    solve_native_pose_from_world_targets(rig, &boss_slope, &ft_r_slope, &ft_l_slope, &slope_pair.current);

    /* Previous slot exercises extreme ragdoll: R foot over-extended 14m below hip, L foot collapsed into hip + 180 flip! */
    at_mat4 boss_rag = apply_rot_xyz_host(75.0, -40.0, 140.0, 1.0, -2.0, 3.0, &rig->auth_world_198[13]);
    at_mat4 ft_r_rag = apply_rot_xyz_host(179.9, 5.0, -90.0, 0.0, 0.0, -14.0, &rig->auth_world_198[38]);
    at_mat4 ft_l_rag = apply_rot_xyz_host(-179.9, 12.0, 45.0, 0.0, 0.0, 5.10, &rig->auth_world_198[61]);
    solve_native_pose_from_world_targets(rig, &boss_rag, &ft_r_rag, &ft_l_rag, &slope_pair.previous);

    at_retarget_result slope_res;
    TEST_ASSERT(at_retarget_pair(rig, &slope_pair, &slope_res) == AT_OK, "turn/slope + extreme ragdoll retarget_pair");
    TEST_ASSERT(check_all_six_leg_hinges(rig, slope_res.world[0]) < 1e-9, "25-deg turn + slope 0.000m hinge lock");
    TEST_ASSERT(check_all_six_leg_hinges(rig, slope_res.world[1]) < 1e-9, "extreme ragdoll 0.000m hinge lock");

    printf("[PASS] test_digitigrade_leg_ik_hinge_lock_and_planted_stance rest_dev=%.3e m\n", rest_vert_err);
}

static sim_pilot_unit *g_wpn_mut_units[16];
static uint32_t g_wpn_mut_refs[16];
static uint32_t g_wpn_mut_cnt = 0u;
static uintptr_t g_wpn_walker_ptrs[4];
static uintptr_t g_wpn_walker_sgs[4];
static uint32_t g_wpn_walker_cnt = 0u;

static uintptr_t sim_wpn_graph_lookup(uintptr_t u) {
    for (uint32_t i = 0; i < g_wpn_walker_cnt; i++) {
        if (g_wpn_walker_ptrs[i] == u) return g_wpn_walker_sgs[i];
    }
    for (uint32_t i = 0; i < g_wpn_mut_cnt; i++) {
        if ((uintptr_t)g_wpn_mut_units[i]->hdr == u) return (uintptr_t)g_wpn_mut_units[i]->scene_graph;
    }
    return 0u;
}

static void sim_wpn_set_local_pose(uint32_t unit_ref, int32_t node, const float pose[16]) {
    /* Replicate helldivers2.exe+0x1FCAD0 (+0x1FCAF3 mov r9,[rax] with NO NULL check after LOOKUP_UNIT)! */
    uintptr_t live_u = sim_lookup_unit(unit_ref);
    TEST_ASSERT(live_u != 0u, "SET_LOCAL_POSE (0x1FCAD0) called on dead/retired weapon_ref -> +0x1FCAF3 AV crash!");
    if (!pose || node < 0 || node >= 128) return;
    g_pilot_set_pose_calls++;
    for (uint32_t i = 0; i < g_wpn_mut_cnt; i++) {
        if (g_wpn_mut_refs[i] == unit_ref) {
            memcpy(g_wpn_mut_units[i]->local_poses[node], pose, 64u);
            break;
        }
    }
}

static uint32_t sim_wpn_skin_next(void *mesh_p, void *pool_p, void *opt_graph) {
    (void)pool_p;
    (void)opt_graph;
    for (uint32_t i = 0; i < g_wpn_mut_cnt; i++) {
        sim_pilot_unit *pu = g_wpn_mut_units[i];
        if ((void *)pu->mesh_obj == mesh_p) {
            for (unsigned k = 0; k < 4u; k++) {
                pu->dst[k] = (at_render48){{
                    1.0f, 0.0f, 0.0f, (float)k * 0.1f,
                    0.0f, 1.0f, 0.0f, 1.80f,
                    0.0f, 0.0f, 1.0f, -2.10f
                }};
            }
            return at_writer_leaf_5B2990(
                g_hook_state, pu->dst, pu->dst, pu->dst, pu->dst,
                pu->pal, pu->map, 4u, (uintptr_t)g_fake_engine + AT_RVA_LEAF_CUR_RET);
        }
    }
    return sim_skin_next(mesh_p, pool_p, opt_graph);
}

static float terrain_x, terrain_y, terrain_z, terrain_dx, terrain_dy;
static unsigned terrain_reads;
static int sim_ground_ray(uint32_t query, const float from[3], const float dir[3], float depth,
                          int zero, float result[16], int closest) {
    TEST_ASSERT(query == 0x80000004 && !zero && closest == 1 && dir[0] == 0 && dir[1] == 0 &&
                dir[2] == -1 && depth == 1.65f, "validated vertical damage_los_query");
    ++terrain_reads;
    float z = terrain_z + terrain_dx*(from[0]-terrain_x) + terrain_dy*(from[1]-terrain_y);
    if (from[2] < z || from[2]-z > depth) return 0;
    result[0] = from[0];
    result[1] = from[1];
    result[2] = z;
    return 1;
}
static at_ground_ray_fn sim_ground_query(void) { return sim_ground_ray; }

static void test_unreachable_floor(const at_rig *rig, const at_render48 rest[AT_S2C_NODES]) {
    at_private_graph measured, solved;
    TEST_ASSERT(at_evaluate_s2c_pair(rig, rest, rest, AT_S2C_NODES, &measured) == AT_OK,
                "unplanted bind stance");
    const double (*pins)[3] = leg_pins[0];
    double reach = hypot(pins[1][1]-pins[0][1], pins[1][2]-pins[0][2]) +
                   hypot(pins[2][1]-pins[1][1], pins[2][2]-pins[1][2]) - .02;
    double span = hypot(reach, pins[2][0]-pins[0][0]);
    terrain_x = terrain_y = 0;
    terrain_z = -.73f;
    for (int slope = -1; slope <= 1; ++slope) {
        terrain_dx = slope*.03f;
        terrain_dy = slope*.02f;
        at_contact feet[2];
        terrain_reads = 0;
        at_sample_floor(rig, rest, measured.graph[0], sim_ground_ray, feet);
        at_contact floor = feet[0];
        double height = floor.offset + pins[2][2] - .050;
        double dz = height, depth = -height;
        for (unsigned k = 0; k < 3; ++k) {
            dz -= floor.normal[k]*pins[2][k];
            depth += floor.normal[k]*pins[0][k];
        }
        dz /= floor.normal[2];
        TEST_ASSERT(terrain_reads == 6 && fabs(dz) < .80 && depth > span && !floor.weight,
                    "three coherent hits inside the correction gate but beyond leg reach");
        if (!slope) {
            TEST_ASSERT(fabs(dz+.78) < 1e-6 && fabs(depth-5.2006) < 1e-6 &&
                        fabs(span-5.091626) < 1e-6 && feet[1].weight == 1,
                        "flat drop exceeds only the right leg's normal reach");
        }
        /* A cached hit can become unreachable between sampling and draw.
         * Exercise the solver independently of the camera-side rejection. */
        at_leg_history history = {0};
        floor.weight = 1;
        history.floor[0][0] = floor;
        floor.weight = .5;
        history.floor[1][0] = floor;
        TEST_ASSERT(at_evaluate_s2c_tracked(rig, rest, rest, AT_S2C_NODES, &solved, &history) == AT_OK &&
                    !memcmp(&solved, &measured, sizeof(solved)),
                    "unreachable full and blended contacts preserve both ankle positions and rotations exactly");
        at_mat4 foot = mat4_from_r48_f(solved.graph[0][AT_SKIN_BONES[3]].v);
        double pad[3];
        eval_hinge_point(&foot, &rig->inv_auth_world_skin[3], (double[]){1.56,-1.96,.011}, pad);
        TEST_ASSERT(fabs(pad[2]-.011) < 1e-6, "bind pad stays at 11 mm instead of false contact at -660 mm");
    }
    /* Straddle the exact limit by 0.1 mm. Inside, shortening the stride
     * along the plane is still necessary to seat the pad. */
    terrain_dx = terrain_dy = 0;
    for (int inside = 0; inside <= 1; ++inside) {
        terrain_z = (float)(pins[0][2] - span - (pins[2][2]-.050) + (inside ? .0001 : -.0001));
        at_leg_history history = {0};
        at_sample_floor(rig, rest, measured.graph[0], sim_ground_ray, history.floor[0]);
        TEST_ASSERT(history.floor[0][0].weight == inside, "normal depth gates the right stance at full extension");
        history.floor[0][1].weight = 0;
        TEST_ASSERT(at_evaluate_s2c_tracked(rig, rest, rest, AT_S2C_NODES, &solved, &history) == AT_OK,
                    "near-limit stance remains solvable");
        at_mat4 foot = mat4_from_r48_f(solved.graph[0][AT_SKIN_BONES[3]].v);
        double pad[3];
        eval_hinge_point(&foot, &rig->inv_auth_world_skin[3], (double[]){1.56,-1.96,.011}, pad);
        TEST_ASSERT(fabs(pad[2] - (inside ? terrain_z-.039 : .011)) < 1e-6,
                    "only a reachable plane gets the 39 mm seating correction");
    }
    terrain_z = 0;
    printf("[PASS] unreachable floor flat and tilted, right span_m=%.8f\n", span);
}

static void test_minimum_reach_floor(const at_rig *rig) {
    const double (*pins)[3] = leg_pins[0];
    const double upper = hypot(pins[1][1]-pins[0][1], pins[1][2]-pins[0][2]);
    const double lower = hypot(pins[2][1]-pins[1][1], pins[2][2]-pins[1][2]);
    const double min_span = hypot(fabs(lower-upper)+.02, pins[2][0]-pins[0][0]);
    static const struct {
        double crouch;
        float step, slope;
        int centered, plant;
    } cases[] = {
        {.75, .75f, 0,       0, 1}, /* R2-14: radial clamping sank the pad another 72.76 mm */
        {.75, .75f, .01f,    0, 1},
        {.77, .75f, 0,       0, 0}, /* would slide 358 mm */
        {1.0, .75f, 0,       1, 0},
        {1.0, .47f, 0,       1, 0}, /* directly under the hip, no direction for a short slide */
        {1.0, .47f, .00015f, 1, 0}, /* 0.5 mm tangent is too short to trust */
        {1.0, .47f, .00045f, 1, 1}  /* 1.5 mm tangent is usable */
    };
    double worst = 0;
    for (unsigned i = 0; i < sizeof(cases)/sizeof(cases[0]); ++i) {
        at_mat4 pelvis = rig->auth_world_198[13];
        pelvis.v[11] -= cases[i].crouch;
        /* Pitch the foot about its own pivot so a rejected rotation is observable. */
        at_mat4 foot = apply_rot_xyz_host(4, 0, 0, 0, 0, 0, &rig->auth_world_198[38]);
        for (unsigned k = 3; k < 12; k += 4) foot.v[k] = rig->auth_world_198[38].v[k];
        if (cases[i].centered) {
            foot.v[3] += pins[0][0]-pins[2][0];
            foot.v[7] += pins[0][1]-pins[2][1];
        }
        at_pose pose;
        at_render48 native[AT_S2C_NODES];
        at_private_graph measured, solved;
        solve_native_pose_from_world_targets(rig, &pelvis, &foot, &rig->auth_world_198[61], &pose);
        pack_native_pose(rig, &pose, native);
        TEST_ASSERT(at_evaluate_s2c_pair(rig, native, native, AT_S2C_NODES, &measured) == AT_OK,
                    "unplanted crouch");
        terrain_x = (float)pins[2][0];
        terrain_y = terrain_dy = 0;
        terrain_z = cases[i].step;
        terrain_dx = cases[i].slope;
        terrain_reads = 0;
        at_leg_history history = {0};
        at_sample_floor(rig, native, measured.graph[0], sim_ground_ray, history.floor[0]);
        at_contact *floor = &history.floor[0][0];
        TEST_ASSERT(terrain_reads == 6 && floor->normal[2] > .99 && floor->weight == cases[i].plant,
                    "publish only crouch contacts with a bounded correction along the plane");
        history.floor[0][1].weight = 0;
        if (!cases[i].plant) {
            /* Recheck stale full and blended hits independently of the sampler. */
            floor->weight = 1;
            history.floor[1][0] = *floor;
            history.floor[1][0].weight = .5;
        }
        TEST_ASSERT(at_evaluate_s2c_tracked(rig, native, native, AT_S2C_NODES, &solved, &history) == AT_OK,
                    "solve crouch with cached floor");
        if (!cases[i].plant) {
            TEST_ASSERT(!memcmp(&measured, &solved, sizeof(solved)),
                        "reject excessive or directionless expansion without moving or rotating the foot");
            continue;
        }
        pelvis = mat4_from_r48_f(solved.graph[0][AT_SKIN_BONES[0]].v);
        foot = mat4_from_r48_f(solved.graph[0][AT_SKIN_BONES[3]].v);
        double hip[3], ankle[3];
        eval_hinge_point(&pelvis, &rig->inv_auth_world_skin[0], pins[0], hip);
        eval_hinge_point(&foot, &rig->inv_auth_world_skin[3], pins[2], ankle);
        TEST_ASSERT(fabs(dist3_host(hip, ankle)-min_span) < 1e-6, "folded leg reaches its minimum span");
        for (int toe = 0; toe < 2; ++toe) {
            const double pad[] = {1.56, toe ? .10 : -1.96, .011};
            double p[3];
            eval_hinge_point(&foot, &rig->inv_auth_world_skin[3], pad, p);
            double height = terrain_z + terrain_dx*(p[0]-terrain_x);
            double error = (p[2]-height)/hypot(1, terrain_dx) + .039;
            TEST_ASSERT(fabs(error) < 1e-6, "minimum reach keeps heel and toe at the 39 mm seat");
            worst = fmax(worst, fabs(error));
        }
        if (!i) {
            const double projected[] = {pins[2][0], pins[2][1], pins[2][2]+terrain_z-.050};
            TEST_ASSERT(fabs(dist3_host(hip, projected)-3.300904) < 1e-6 &&
                        fabs(dist3_host(projected, ankle)-.314931) < 2e-6,
                        "75 cm crouch and step require a 315 mm slide along the floor");
        }
    }
    terrain_x = terrain_z = terrain_dx = 0;
    printf("[PASS] crouch min_span_m=%.8f peak_seating_error_mm=%.6f\n", min_span, worst*1000);
}

static void test_terrain(at_writer_state *ws, const at_render48 rest[AT_S2C_NODES]) {
    double worst = 0;
    for (int i = 0; i < 24; ++i) {
        double yaw = i*3.141592653589793/12;
        terrain_x = 124.25f; terrain_y = -45.25f; terrain_z = 8.625f;
        terrain_dx = .06f; terrain_dy = -.08f;
        at_mat4 frame = {{cos(yaw), -sin(yaw), 0, terrain_x, sin(yaw), cos(yaw), 0, terrain_y,
                          0,0,1,8.75, 0,0,0,1}};
        at_render48 model, native[AT_S2C_NODES];
        TEST_ASSERT(at_pack(&frame, &model) == AT_OK, "terrain fixture transformed root");
        for (unsigned k = 0; k < AT_S2C_NODES; ++k)
            TEST_ASSERT(at_compose48(&model, &rest[k], &native[k]) == AT_OK, "rotated native pose");
        at_private_graph measured, planted;
        TEST_ASSERT(at_evaluate_s2c_pair(&ws->rig, native, native, AT_S2C_NODES, &measured) == AT_OK,
                    "unplanted live walker");
        at_leg_history history = {0};
        terrain_reads = 0;
        at_sample_floor(&ws->rig, native, measured.graph[0], sim_ground_ray, history.floor[0]);
        TEST_ASSERT(terrain_reads == 6 && history.floor[0][0].weight == 1 && history.floor[0][1].weight == 1,
                    "both feet sampled at heel corners and toe");
        TEST_ASSERT(at_evaluate_s2c_tracked(&ws->rig, native, native, AT_S2C_NODES, &planted, &history) == AT_OK,
                    "yawed slope full pipeline");
        TEST_ASSERT(!memcmp(measured.graph[1], planted.graph[1], sizeof(native)), "previous motion palette independent");
        TEST_ASSERT(!memcmp(&measured.graph[0][32], &planted.graph[0][32], sizeof(model)) &&
                    !memcmp(&measured.graph[0][12], &planted.graph[0][12], sizeof(model)),
                    "planting keeps cab, pelvis and muzzle hierarchy");
        at_mat4 solved[AT_JOINTS] = {0};
        for (unsigned b = 0; b < 8; ++b)
            TEST_ASSERT(at_unpack(&planted.graph[0][AT_SKIN_BONES[b]], &solved[AT_SKIN_ORIG_JOINTS[b]]) == AT_OK,
                        "planted graph remains finite");
        TEST_ASSERT(check_all_six_leg_hinges(&ws->rig, solved) < 2e-5, "foot contact keeps every hinge closed");
        for (int side = 0; side < 2; ++side) {
            int b = side ? 6 : 3;
            for (int toe = 0; toe < 2; ++toe) {
                double p[3] = {side ? -1.56 : 1.56, toe ? .10 : -1.96, side ? .023 : .011};
                double contact[3];
                eval_hinge_point(&solved[AT_SKIN_ORIG_JOINTS[b]], &ws->rig.inv_auth_world_skin[b], p, contact);
                double ref = terrain_z + terrain_dx*(contact[0]-terrain_x) + terrain_dy*(contact[1]-terrain_y);
                double distance = (ref-contact[2])/sqrt(1+terrain_dx*terrain_dx+terrain_dy*terrain_dy);
                worst = fmax(worst, fabs(distance-.039));
            }
        }
    }
    TEST_ASSERT(worst < .00005, "both pad references seated 39 mm along slope normal within 0.05 mm");
    at_private_graph measured;
    at_contact feet[2];
    at_render48 native[AT_S2C_NODES];
    memcpy(native, rest, sizeof(native));
    TEST_ASSERT(at_evaluate_s2c_pair(&ws->rig, native, native, AT_S2C_NODES, &measured) == AT_OK, "flat control");
    terrain_x = terrain_y = terrain_z = terrain_dx = terrain_dy = 0;
    native[20].v[11] += .25f;
    terrain_reads = 0;
    at_sample_floor(&ws->rig, native, measured.graph[0], sim_ground_ray, feet);
    TEST_ASSERT(terrain_reads == 3 && !feet[0].weight && feet[1].weight == 1,
                "release the raised right foot without querying it");
    native[20].v[11] -= .03f;
    at_sample_floor(&ws->rig, native, measured.graph[0], sim_ground_ray, feet);
    TEST_ASSERT(feet[0].weight > .05 && feet[0].weight < .06, "retain light contact at 22 cm");
    native[20].v[11] -= .05f;
    at_sample_floor(&ws->rig, native, measured.graph[0], sim_ground_ray, feet);
    TEST_ASSERT(fabs(feet[0].weight-.5) < .001 && feet[1].weight == 1, "smooth mid-step release");
    terrain_z = NAN;
    at_sample_floor(&ws->rig, rest, measured.graph[0], sim_ground_ray, feet);
    TEST_ASSERT(!feet[0].weight && !feet[1].weight, "invalid terrain ignored");
    terrain_z = -10;
    at_sample_floor(&ws->rig, rest, measured.graph[0], sim_ground_ray, feet);
    TEST_ASSERT(!feet[0].weight && !feet[1].weight, "no reach across a cliff");
    terrain_z = 0; terrain_dy = .89f;
    at_sample_floor(&ws->rig, rest, measured.graph[0], sim_ground_ray, feet);
    TEST_ASSERT(!feet[0].weight && !feet[1].weight, "reject a steep discontinuity");
    terrain_dy = 0;
    at_sample_floor(&ws->rig, rest, measured.graph[0], NULL, feet);
    TEST_ASSERT(!feet[0].weight && !feet[1].weight, "missing ray query keeps native animation");

    /* Both planes return hits. Only the high step is within 80 cm of the
     * seated ankle target. The low plane would require a drop of 81/82 cm. */
    for (unsigned high = 0; high < 2; ++high) {
        terrain_z = high ? .75f : -.76f;
        at_leg_history history = {0};
        at_private_graph planted;
        terrain_reads = 0;
        at_sample_floor(&ws->rig, rest, measured.graph[0], sim_ground_ray, history.floor[0]);
        TEST_ASSERT(terrain_reads == 6 && fabs(history.floor[0][0].offset-terrain_z) < 1e-6 &&
                    fabs(history.floor[0][1].offset-terrain_z) < 1e-6 &&
                    history.floor[0][0].weight == high && history.floor[0][1].weight == high,
                    "both planes are hit but only the high step is a valid contact");
        /* Also verify the draw-side correction gate with a stale full-weight hit. */
        history.floor[0][0].weight = history.floor[0][1].weight = 1;
        TEST_ASSERT(at_evaluate_s2c_tracked(&ws->rig, rest, rest, AT_S2C_NODES, &planted, &history) == AT_OK,
                    "captured step and rejected drop solve cleanly");
        if (!high) {
            TEST_ASSERT(!memcmp(measured.graph, planted.graph, sizeof(planted.graph)),
                        "reject excessive drop even with three coherent hits");
        } else {
            for (unsigned side = 0; side < 2; ++side) {
                unsigned b = side ? 6 : 3;
                at_mat4 foot;
                TEST_ASSERT(at_unpack(&planted.graph[0][AT_SKIN_BONES[b]], &foot) == AT_OK, "high step");
                at_mat4 m = mul_mat4_host(&foot, &ws->rig.inv_auth_world_skin[b]);
                TEST_ASSERT(fabs(m.v[11] - (.75 - (side ? .062 : .050))) < 1e-6,
                            "capture the full high step and preserve asymmetric pad depths");
            }
        }
    }
    terrain_z = 0;
    /* Exercise every decoded stance, including both overextended strides.
     * No graph evaluation is allowed to issue another physics query. */
    at_mat4 identity = make_rot_xyz(0, 0, 0, 0, 0, 0);
    unsigned contacts = 0;
    for (unsigned i = 0; i < AT_CLIP_POSE_COUNT; ++i) {
        at_private_graph planted;
        at_leg_history history = {0};
        build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[i].native_local, &identity, native);
        TEST_ASSERT(at_evaluate_s2c_pair(&ws->rig, native, native, AT_S2C_NODES, &measured) == AT_OK,
                    "measure walk clip before terrain queries");
        terrain_reads = 0;
        at_sample_floor(&ws->rig, native, measured.graph[0], sim_ground_ray, history.floor[0]);
        unsigned queries = terrain_reads;
        TEST_ASSERT(queries == (i < 10 ? 6u : 0u), "only the stance clips require probes");
        TEST_ASSERT(at_evaluate_s2c_tracked(&ws->rig, native, native, AT_S2C_NODES, &planted, &history) == AT_OK &&
                    terrain_reads == queries, "skin job only consumes the cached floor");
        for (unsigned side = 0; side < 2; ++side) {
            unsigned b = side ? 6 : 3, slot = AT_SKIN_BONES[b];
            if (!history.floor[0][side].weight) {
                TEST_ASSERT(!memcmp(&measured.graph[0][slot], &planted.graph[0][slot], sizeof(at_render48)),
                            "the ground sample leaves airborne feet alone");
                continue;
            }
            ++contacts;
            at_mat4 foot;
            TEST_ASSERT(at_unpack(&planted.graph[0][slot], &foot) == AT_OK, "solved walk foot");
            for (int toe = 0; toe < 2; ++toe) {
                const double pad[] = {side ? -1.56 : 1.56, toe ? .10 : -1.96, side ? .023 : .011};
                double p[3];
                eval_hinge_point(&foot, &ws->rig.inv_auth_world_skin[b], pad, p);
                TEST_ASSERT(fabs(p[2]+.039) < 2e-5, "planted walk pad stays seated through long strides");
            }
        }
    }
    TEST_ASSERT(contacts == 20, "all 20 decoded stance feet planted and 10 swing feet released");
    printf("[PASS] terrain 24 yaw angles peak_seating_error_m=%.8f clip_contacts=%u\n", worst, contacts);
}

static uintptr_t test_health_manager_ptr;
static uintptr_t sim_health_manager(void) { return test_health_manager_ptr; }

/* Original float3 positions from r70 patch 1038, before the skin bind.
 * Include contact vertices missing from the 256-sample walk fixture. */
static const struct {
    unsigned bone;
    float point[3];
} wreck_vertices[] = {
    /* Forward chassis corners */
    {0, { 0.9672247f,  1.3987191f, -0.9871454f}}, {0, {-0.7232247f,  1.3987191f, -0.9871454f}},
    /* Right heel, rim and toe */
    {3, { 1.6695393f,  0.9561923f, -5.5691895f}}, {3, { 1.7148296f,  0.9561923f, -5.5691895f}},
    {3, { 1.6124284f,  0.8971848f, -5.7101507f}}, {3, { 1.7715329f,  0.8971848f, -5.7101507f}},
    {3, { 2.2033682f, -0.2547922f, -5.7114625f}}, {3, { 1.1803317f, -0.2547922f, -5.7114625f}},
    {3, { 2.2459681f, -0.3610690f, -5.7114620f}}, {3, { 1.1377317f, -0.3610690f, -5.7114620f}},
    {3, { 2.2816849f, -0.4748194f, -5.7114620f}}, {3, { 2.3057015f, -0.5868264f, -5.7114625f}},
    {3, { 2.3172016f, -0.7023011f, -5.7114625f}}, {3, { 2.3132024f, -0.8195240f, -5.7114630f}},
    {3, { 1.4500347f, -0.8904374f, -5.7236552f}}, {3, { 1.9336650f, -0.8904374f, -5.7236552f}},
    {3, { 2.2982621f, -0.9334821f, -5.7114630f}}, {3, { 2.2682698f, -1.0391623f, -5.7114625f}},
    {3, { 2.2275920f, -1.1269644f, -5.7114620f}}, {3, { 1.9336650f, -1.3368840f, -5.7236552f}},
    {3, { 1.4500347f, -1.3368840f, -5.7236552f}}, {3, { 1.4779767f, -1.3864957f, -5.7236552f}},
    {3, { 1.9057232f, -1.3864957f, -5.7236552f}},
    /* Left heel, rim and toe */
    {6, {-1.4264454f,  0.9085342f, -5.5629115f}}, {6, {-1.4698964f,  0.9085342f, -5.5629115f}},
    {6, {-1.5242971f,  0.8519229f, -5.6981483f}}, {6, {-1.3716537f,  0.8519229f, -5.6981483f}},
    {6, {-0.9162342f, -0.3552334f, -5.6994061f}}, {6, {-0.8819681f, -0.4643645f, -5.6994066f}},
    {6, {-2.0662150f, -0.5704210f, -5.6920900f}}, {6, {-0.8294849f, -0.5704210f, -5.6920900f}},
    {6, {-0.8589268f, -0.5718229f, -5.6994066f}}, {6, {-2.0776556f, -0.6867353f, -5.6920900f}},
    {6, {-0.8180444f, -0.6867353f, -5.6920900f}}, {6, {-1.6840861f, -0.8904374f, -5.7236552f}},
    {6, {-1.2004558f, -0.8904374f, -5.7236552f}},
    /* Brow, chin, cheek weapons, roof and rear corners */
    {7, {-0.0223351f,  3.2624359f,  0.1280648f}}, {7, { 0.2950167f,  3.2624359f,  0.2351062f}},
    {7, { 0.3160132f,  3.2624359f,  0.1567459f}}, {7, { 0.3160132f,  3.2624359f,  0.2141099f}},
    {7, { 0.2663351f,  3.2624359f,  0.1280648f}}, {7, { 0.2950167f,  3.2624359f,  0.1357491f}},
    {7, {-0.0510167f,  3.2624359f,  0.1357491f}}, {7, {-0.0720131f,  3.2624359f,  0.2141099f}},
    {7, {-0.0720131f,  3.2624359f,  0.1567459f}}, {7, { 0.3236984f,  3.2624357f,  0.1854276f}},
    {7, {-0.0796984f,  3.2624357f,  0.1854276f}}, {7, {-0.1459635f,  2.3200893f, -0.4559372f}},
    {7, { 0.3899635f,  2.3200893f, -0.4559372f}}, {7, { 0.6601244f,  2.2627330f, -0.3114489f}},
    {7, {-0.4161244f,  2.2627330f, -0.3114489f}}, {7, { 0.3899635f,  2.2547176f, -0.4908797f}},
    {7, {-0.1459635f,  2.2547176f, -0.4908797f}}, {7, {-0.4476247f,  2.1996491f,  2.1501260f}},
    {7, {-0.4780476f,  2.1844213f,  2.1562216f}}, {7, { 0.7220476f,  2.1834717f,  2.1562216f}},
    {7, {-1.3951668f,  2.1796129f,  1.2323203f}}, {7, {-1.3883252f,  2.1796110f,  1.2442614f}},
    {7, {-0.1459635f,  2.1100183f, -0.5196623f}}, {7, { 0.3899635f,  2.1100183f, -0.5196623f}},
    {7, { 0.7350885f,  1.9455869f, -0.4370239f}}, {7, {-0.4910884f,  1.9455869f, -0.4370239f}},
    {7, {-1.6849796f,  1.8990473f,  0.8618571f}}, {7, {-1.6907432f,  1.8990436f,  0.8830848f}},
    {7, {-0.6438438f,  1.7969657f,  2.3301177f}}, {7, { 0.8878438f,  1.7969657f,  2.3301177f}},
    {7, {-1.8641607f,  1.6828535f,  0.8701991f}}, {7, {-1.8706561f,  1.6828479f,  0.9012406f}},
    {7, {-1.8761189f,  1.6828426f,  0.9312330f}}, {7, {-1.8808124f,  1.6828377f,  0.9613559f}},
    {7, {-1.8847336f,  1.6828326f,  0.9915887f}}, {7, {-1.8878794f,  1.6828274f,  1.0219123f}},
    {7, {-1.8902483f,  1.6828222f,  1.0523062f}}, {7, {-1.8918383f,  1.6828170f,  1.0827502f}},
    {7, {-1.8926489f,  1.6828120f,  1.1132256f}}, {7, {-1.8926789f,  1.6828070f,  1.1437122f}},
    {7, {-1.8918821f,  1.6828015f,  1.1754162f}}, {7, {-1.8557581f,  1.6763072f,  0.8350672f}},
    {7, {-1.8899468f,  1.6762438f,  1.2114846f}}, {7, {-1.8494719f,  1.6637676f,  0.8114529f}},
    {7, {-1.8880174f,  1.6636958f,  1.2358403f}}, {7, {-1.8864312f,  1.6456558f,  1.2522697f}},
    {7, { 1.5726720f,  1.5125723f,  1.0878656f}}, {7, { 1.5834713f,  1.5044333f,  1.0590080f}},
    {7, { 1.5814883f,  1.4969029f,  1.0963758f}}, {7, { 1.1499605f,  1.2688522f,  2.4902804f}},
    {7, { 1.6614928f,  1.2011095f,  1.2114356f}}, {7, { 1.6770989f,  1.1799477f,  1.1442702f}},
    {7, {-0.6066956f, -0.7049528f,  3.3152041f}}, {7, { 0.8506956f, -0.7049528f,  3.3152041f}},
    {7, { 1.3175632f, -0.9704075f,  2.8802402f}}, {7, {-1.0735632f, -0.9704075f,  2.8802402f}},
    {7, {-0.9271182f, -1.4283463f,  0.6771191f}}, {7, { 1.1711181f, -1.4283463f,  0.6771191f}},
};

typedef struct {
    double pad, body, lowest, vertex132, det_error;
} wreck_heights;

static double skinned_height(const at_mat4 *skin, const float p[3]) {
    return skin->v[8]*p[0] + skin->v[9]*p[1] + skin->v[10]*p[2] + skin->v[11];
}

static wreck_heights measure_hull(const at_render48 graph[AT_S2C_NODES]) {
    at_mat4 skin[AT_SKIN_BONES_COUNT];
    double bottom[AT_SKIN_BONES_COUNT];
    wreck_heights h = {.lowest = DBL_MAX};
    for (unsigned b = 0; b < AT_SKIN_BONES_COUNT; ++b) {
        at_render48 bind;
        memcpy(bind.v, AT_BINDS_48_U32[b], sizeof(bind.v));
        at_mat4 inverse = mat4_from_r48_f(bind.v);
        at_mat4 pose = mat4_from_r48_f(graph[AT_SKIN_BONES[b]].v);
        double error = fabs(determinant3(&pose)-1);
        TEST_ASSERT(error < 1e-6, "packed collapse rotation has determinant +1");
        h.det_error = fmax(h.det_error, error);
        skin[b] = mul_mat4_host(&pose, &inverse);
        bottom[b] = DBL_MAX;
    }
    for (unsigned i = 0; i < AT_SAMPLE_VERTS; ++i) {
        unsigned b = AT_SAMPLE_BONE8[i][0];
        bottom[b] = fmin(bottom[b], skinned_height(&skin[b], AT_SAMPLE_POS[i]));
    }
    for (unsigned i = 0; i < sizeof(wreck_vertices)/sizeof(wreck_vertices[0]); ++i) {
        unsigned b = wreck_vertices[i].bone;
        bottom[b] = fmin(bottom[b], skinned_height(&skin[b], wreck_vertices[i].point));
    }
    for (unsigned b = 0; b < AT_SKIN_BONES_COUNT; ++b) h.lowest = fmin(h.lowest, bottom[b]);
    h.pad = fmin(bottom[3], bottom[6]);
    h.body = fmin(bottom[0], bottom[7]);
    h.vertex132 = skinned_height(&skin[7], AT_SAMPLE_POS[132]);
    return h;
}

typedef struct {
    double base, chin, span[2], cab_z, cab_to_pelvis;
} wreck_sample;

/* Measure the packed palette, independently of the wreck's internal model
 * matrices. All test roots here preserve world Z, including the yawed one. */
static wreck_sample measure_wreck(const at_rig *rig, const at_render48 graph[AT_S2C_NODES]) {
    const at_mat4 identity = make_rot_xyz(0, 0, 0, 0, 0, 0);
    at_mat4 solved[AT_JOINTS];
    for (unsigned b = 0; b < 8; ++b) {
        at_mat4 *bone = &solved[AT_SKIN_ORIG_JOINTS[b]];
        TEST_ASSERT(at_unpack(&graph[AT_SKIN_BONES[b]], bone) == AT_OK, "finite wreck basis");
        assert_orthonormal_rigid_skin_transform(bone, &identity, "unit packed wreck frame, positive determinant");
    }
    TEST_ASSERT(check_all_six_leg_hinges(rig, solved) < 2e-5, "wreck pins remain closed");
    wreck_sample sample = {.base = measure_hull(graph).pad, .chin = DBL_MAX, .cab_z = solved[66].v[11]};
    double cab[3], pelvis[3];
    for (unsigned k = 0; k < 3; ++k) {
        cab[k] = solved[66].v[4*k+3];
        pelvis[k] = solved[13].v[4*k+3];
    }
    sample.cab_to_pelvis = dist3_host(cab, pelvis);
    for (unsigned s = 0; s < 2; ++s) {
        unsigned b = 3+3*s, j = AT_SKIN_ORIG_JOINTS[b];
        double hip[3], ankle[3], chin[3];
        eval_hinge_point(&solved[13], &rig->inv_auth_world_skin[0], leg_pins[s][0], hip);
        eval_hinge_point(&solved[j], &rig->inv_auth_world_skin[b], leg_pins[s][2], ankle);
        sample.span[s] = dist3_host(hip, ankle);
        /* The low rim of either chin barrel can land first (vertices 49453 and 53187). */
        eval_hinge_point(&solved[66], &rig->inv_auth_world_skin[7],
                         (double[]){s ? -.14376743 : .14490278, 2.58763671, 5.85090479}, chin);
        sample.chin = fmin(sample.chin, chin[2]);
    }
    return sample;
}

static void test_wreck_strides(const at_rig *rig) {
    double peak = 0;
    for (unsigned p = 0; p <= AT_CLIP_POSE_COUNT; ++p) for (unsigned odd = 0; odd < 2; ++odd) {
        at_mat4 world = make_rot_xyz(0, 0, 0, 10+odd, -8, 3);
        at_render48 native[AT_S2C_NODES];
        at_private_graph live, out, repeat;
        at_wreck wreck = {.active = 1, .start_ms = 100};
        build_s2c_graph_from_clip(rig, AT_CLIP_POSES[p % AT_CLIP_POSE_COUNT].native_local, &world, native);
        if (p < AT_CLIP_POSE_COUNT) {
            TEST_ASSERT(at_evaluate_s2c_pair(rig, native, native, AT_S2C_NODES, &live) == AT_OK,
                        "capture a live stride for collapse");
            wreck.valid = 1;
            wreck.root = native[0];
            for (unsigned b = 0; b < 8; ++b) wreck.bones[b] = live.graph[0][AT_SKIN_BONES[b]];
        }
        /* First call is already at impact for late joiners. Replaying the
         * seeded pose must give exactly the same frames, even out of order. */
        TEST_ASSERT(at_wreck_graph(rig, &wreck, 1000, native, native, &out) == AT_OK && wreck.valid,
                    "capture impact from a live pose or the bind pose");
        at_wreck saved = wreck;
        TEST_ASSERT(at_wreck_graph(rig, &wreck, 99, native, native, &live) == AT_OK,
                    "pre-start time clamps to first intact frame");
        wreck_sample initial = measure_wreck(rig, live.graph[0]);
        TEST_ASSERT(at_wreck_graph(rig, &wreck, 1000, native, native, &repeat) == AT_OK &&
                    !memcmp(&out, &repeat, sizeof(out)) && !memcmp(&saved, &wreck, sizeof(wreck)),
                    "repeated draws are deterministic and do not accumulate collapse");
        at_mat4 before, after, inv;
        TEST_ASSERT(at_unpack(&saved.bones[0], &before) == AT_OK && at_inv_affine(&before, &inv) == AT_OK &&
                    at_unpack(&out.graph[0][12], &after) == AT_OK, "isolate body roll");
        at_mat4 tip = mul_mat4_host(&after, &inv);
        double roll = atan2(tip.v[2], tip.v[0])*180/3.141592653589793;
        TEST_ASSERT(fabs(roll - (odd ? -12 : 12)) < 1e-4, "root parity sets the 12 degree list");
        wreck_sample impact = measure_wreck(rig, out.graph[0]);
        TEST_ASSERT(impact.cab_z < initial.cab_z - 2 && impact.span[0] < initial.span[0] - .1 &&
                    impact.span[1] < initial.span[1] - .1, "both legs buckle across the stride set");
        peak = fmax(peak, fmax(fabs(impact.base-initial.base), fabs(impact.chin-initial.base)));
        TEST_ASSERT(at_wreck_graph(rig, &wreck, 1300, native, native, &repeat) == AT_OK &&
                    !memcmp(out.graph[0], repeat.graph[0], sizeof(native)) &&
                    !memcmp(repeat.graph[0], repeat.graph[1], sizeof(native)),
                    "settled pose returns to the impact supports on both histories");
    }
    TEST_ASSERT(peak < 2e-5, "chin and pad share the captured support plane on every stride");
    printf("[PASS] wreck supports 15 clips plus bind, both lists, peak_error_m=%.8f\n", peak);
}

static void test_wreck_hull(const at_rig *rig) {
    static const unsigned times[] = {
        0, 100, 200, 300, 400, 500, 600, 620, 700, 800, 899, 900, 901, 1020, 1100, 1180, 1200
    };
    unsigned poses = 0;
    double worst = DBL_MAX, det_error = 0, regression = DBL_MAX;
    for (unsigned i = 0; i < AT_SAMPLE_VERTS; ++i)
        TEST_ASSERT(AT_SAMPLE_WGT[i][0] == 1, "walk fixture vertices each have one rigid influence");
    TEST_ASSERT(AT_SAMPLE_BONE8[132][0] == 7, "regression vertex belongs to the cab");

    for (unsigned odd = 0; odd < 2; ++odd) {
        at_mat4 root = make_rot_xyz(0, 0, 0, odd, 0, 0);
        at_render48 native[AT_S2C_NODES] = {0};
        at_wreck wreck = {.active = 1};
        at_private_graph out;
        TEST_ASSERT(at_pack(&root, native) == AT_OK &&
                    at_wreck_graph(rig, &wreck, 0, native, native, &out) == AT_OK, "seed bind wreck");
        const double base = measure_hull(out.graph[0]).pad;
        TEST_ASSERT(fabs(base + .000815) < 2e-6, "lowest bind heel sets the support plane");
        at_mat4 cab;
        TEST_ASSERT(at_unpack(&wreck.bones[7], &cab) == AT_OK, "capture bind cab center");
        for (int pitch = -35; pitch <= 35; pitch += 5)
        for (int roll = -25; roll <= 25; roll += 5)
        for (int yaw = -180; yaw <= 180; yaw += 5) {
            at_mat4 turned = make_rot_xyz(pitch, roll, yaw, cab.v[3], cab.v[7], cab.v[11]);
            TEST_ASSERT(at_pack(&turned, &wreck.bones[7]) == AT_OK, "rotate cab about its socket");
            for (unsigned i = 0; i < sizeof(times)/sizeof(times[0]); ++i) {
                unsigned ms = times[i];
                TEST_ASSERT(at_wreck_graph(rig, &wreck, ms, native, native, &out) == AT_OK, "combined cab pose");
                for (unsigned t = 0; t < 2; ++t) {
                    wreck_heights h = measure_hull(out.graph[t]);
                    ++poses;
                    worst = fmin(worst, h.lowest-base);
                    det_error = fmax(det_error, h.det_error);
                    TEST_ASSERT(h.lowest >= base-2e-5 && h.lowest > -.001 && fabs(h.pad-base) < 2e-5,
                                "both histories keep the feet seated and all skinned samples clear");
                    if (ms == 900+16*t || ms >= 1180+16*t)
                        TEST_ASSERT(fabs(h.body-base) < 2e-5, "cab or chassis meets the pads at impact and rest");
                    if (!odd && pitch == -35 && roll == 0 && yaw == -20 && ms == 900 && !t)
                        regression = h.vertex132-base;
                }
            }
        }
    }
    TEST_ASSERT(fabs(regression) < 2e-5, "vertex 132 at -35/0/-20 degrees, +12 list, 900 ms lands on the plane");
    printf("[PASS] wreck hull poses=%u lowest_m=%.9f vertex132_gap_m=%.9f max_det_error=%.3e\n",
           poses, worst, regression, det_error);
}

static void test_wreck_draw(at_writer_state *ws, sim_unit_mgr *um, sim_render_sys *rs) {
    reset_fixture(ws);
    memset(um->slots, 0, sizeof(um->slots));
    memset(um->gens, 0, sizeof(um->gens));
    InterlockedExchange(&ws->ready, 1);
    __atomic_store_n(&ws->pilot.mounts_armed, 1u, __ATOMIC_RELEASE);
    sim_walker w;
    at_mat4 world = {{ 0,-1,0,115, 1,0,0,-12, 0,0,1,8, 0,0,0,1 }};
    bind_walker(&w, um, rs, (uintptr_t)g_fake_engine, 0, 3, 19, 0);
    build_s2c_graph_from_clip(&ws->rig, AT_CLIP_POSES[1].native_local, &world, w.graph.cur);
    memcpy(w.graph.prev, w.graph.cur, sizeof(w.graph.cur));
    TEST_ASSERT(at_writer_tick(ws, 16) == 1, "admit live walker before wreck");
    at_receipt rec;
    at_writer_dispatch_512B80(ws, &w.mesh, (void *)(rs->world+0x318), &w.graph,
                              (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
    at_walker_slot *slot = &ws->reg.slots[0];
    TEST_ASSERT(rec.replaced == 6 && slot->wreck.valid && !slot->wreck.active, "live palette captured");
    slot->health.entity = 0x456u;
    at_writer_on_kill(ws, 0x455u);
    TEST_ASSERT(!slot->wreck.active, "foreign kill ignored");
    at_writer_on_kill(ws, 0x456u);
    TEST_ASSERT(slot->wreck.active, "matching kill latches wreck");
    uint64_t start = slot->wreck.start_ms;
    at_writer_on_kill(ws, 0x456u);
    TEST_ASSERT(slot->wreck.start_ms == start, "repeat event cannot restart fall");
    /* Wreck physics now reports divergent, non-finite and degenerate bones. */
    w.graph.cur[0].v[11] += 80;
    w.graph.cur[12].v[7] = -1e5f;
    w.graph.cur[32].v[3] = NAN;
    memset(&w.graph.prev[20], 0, sizeof(at_render48));
    at_private_graph out, previous;
    at_wreck held = slot->wreck;
    TEST_ASSERT(fesetround(FE_DOWNWARD) == 0, "set alternate rounding mode");
    TEST_ASSERT(at_wreck_graph(&ws->rig, &slot->wreck, start, w.graph.cur, w.graph.prev, &out) == AT_NUMERIC &&
                fegetround() == FE_DOWNWARD && !memcmp(&held, &slot->wreck, sizeof(held)),
                "wrong rounding fails without altering the caller environment or cached pose");
    TEST_ASSERT(fesetround(FE_TONEAREST) == 0, "restore nearest rounding");
    at_wreck bad = held;
    bad.bones[3].v[0] *= 2;
    bad.bones[3].v[4] *= 2;
    bad.bones[3].v[8] *= 2;
    TEST_ASSERT(at_wreck_graph(&ws->rig, &bad, start+300, w.graph.cur, w.graph.prev, &out) == AT_AFFINE,
                "fail closed on a non-rigid saved foot");

    double max_error = 0;
    wreck_sample initial = {0};
    for (unsigned ms = 0; ms <= 1200; ms += 10) {
        TEST_ASSERT(at_wreck_graph(&ws->rig, &slot->wreck, start+ms, w.graph.cur, w.graph.prev, &out) == AT_OK &&
                    at_wreck_graph(&ws->rig, &slot->wreck, start+(ms > 16 ? ms-16 : 0),
                                   w.graph.cur, w.graph.prev, &previous) == AT_OK,
                    "bounded wreck never consumes ragdoll motion");
        for (unsigned b = 0; b < 8; ++b) {
            unsigned k = AT_SKIN_BONES[b];
            TEST_ASSERT(!memcmp(&out.graph[1][k], &previous.graph[0][k], sizeof(at_render48)),
                        "previous pose follows exactly 16 ms behind");
            if (!ms) TEST_ASSERT(!memcmp(&out.graph[0][k], &held.bones[b], sizeof(at_render48)),
                                 "fall starts at last intact pose");
        }
        for (unsigned t = 0; t < 2; ++t) {
            wreck_sample sample = measure_wreck(&ws->rig, out.graph[t]);
            if (!ms && !t) initial = sample;
            max_error = fmax(max_error, fabs(sample.base-initial.base));
            TEST_ASSERT(sample.chin >= initial.base-2e-5 &&
                        fabs(sample.cab_to_pelvis-initial.cab_to_pelvis) < 2e-5,
                        "chin clears the ground and the cab stays rigidly attached");
            if (!t && ms == 300)
                TEST_ASSERT(sample.cab_z < initial.cab_z-.3 && sample.span[0] < initial.span[0]-.1 &&
                            sample.span[1] < initial.span[1]-.3, "early knee buckle lowers the cab before impact");
            if (!t && (ms == 900 || ms >= 1180))
                TEST_ASSERT(fabs(sample.chin-initial.base) < 2e-5, "chin supported at impact and rest");
            if (!t && ms == 1020)
                TEST_ASSERT(sample.chin-initial.base > .1 && sample.chin-initial.base < .4,
                            "one small rebound after impact");
            check_native_sockets(out.graph[t], t ? w.graph.prev : w.graph.cur);
        }
    }
    TEST_ASSERT(max_error < 2e-5 && !memcmp(&held, &slot->wreck, sizeof(held)),
                "ground support stays fixed without mutating the saved palette");
    for (unsigned end = 900; end <= 1180; end += 280) {
        at_private_graph contact;
        TEST_ASSERT(at_wreck_graph(&ws->rig, &held, start+end, w.graph.cur, w.graph.prev, &contact) == AT_OK,
                    "sample contact");
        for (int delta = -1; delta <= 1; delta += 2) {
            TEST_ASSERT(at_wreck_graph(&ws->rig, &held, start+end+delta, w.graph.cur, w.graph.prev, &previous) == AT_OK,
                        "sample both sides of impact and rest");
            for (unsigned b = 0; b < 8; ++b) for (unsigned k = 0; k < 12; ++k) {
                unsigned j = AT_SKIN_BONES[b];
                TEST_ASSERT(fabs(previous.graph[0][j].v[k]-contact.graph[0][j].v[k]) < .0003,
                            "all bones ease to zero velocity at contact and rest");
            }
        }
    }
    TEST_ASSERT(out.graph[0][32].v[11] < slot->wreck.bones[7].v[11] - 1.0f, "cab falls towards ground");
    at_private_graph final;
    TEST_ASSERT(at_wreck_graph(&ws->rig, &slot->wreck, start+30000, w.graph.cur, w.graph.prev, &final) == AT_OK &&
                !memcmp(&out, &final, sizeof(out)), "wreck settles and stays down in both histories");
    at_writer_dispatch_512B80(ws, &w.mesh, (void *)(rs->world+0x318), &w.graph,
                              (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
    TEST_ASSERT(rec.replaced == 6 && !rec.failure && isfinite(g_last_leaf_snapshots[0][32].v[3]) &&
                g_last_leaf_snapshots[0][32].v[11] < 20, "both palettes reject flung root and NaN cab");
    um->gens[0]++;
    um->slots[0] = 0;
    (void)at_writer_tick(ws, 16);
    TEST_ASSERT(!slot->occupied && !slot->health.entity && !slot->wreck.active && !slot->wreck.valid,
                "slot generation change clears cached wreck and health");
    bind_walker(&w, um, rs, (uintptr_t)g_fake_engine, 0, 4, 19, 0);
    TEST_ASSERT(at_writer_tick(ws, 16) == 1, "replacement walker admitted");
    at_writer_on_kill(ws, 0x456u);
    TEST_ASSERT(!slot->wreck.active, "stale kill cannot latch replacement");
    slot->health.entity = 0x789u;
    at_writer_on_kill(ws, 0x789u);
    TEST_ASSERT(slot->wreck.active && !slot->wreck.valid, "dead before first draw");
    at_writer_dispatch_512B80(ws, &w.mesh, (void *)(rs->world+0x318), &w.graph,
                              (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
    TEST_ASSERT(!slot->wreck.valid, "uninitialized root cannot seed wreck");
    TEST_ASSERT(at_pack(&world, &w.graph.cur[0]) == AT_OK, "initialize late wreck root");
    w.graph.cur[0].v[11] = 2.0f;
    at_writer_dispatch_512B80(ws, &w.mesh, (void *)(rs->world+0x318), &w.graph,
                              (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
    TEST_ASSERT(rec.replaced == 6 && slot->wreck.valid && slot->wreck.root.v[11] == 2,
                "first dead draw captures bind pose once");
    w.graph.cur[0].v[11] += 90;
    at_writer_dispatch_512B80(ws, &w.mesh, (void *)(rs->world+0x318), &w.graph,
                              (uintptr_t)g_fake_engine + AT_RVA_CALLER_NORMAL, &rec);
    TEST_ASSERT(rec.replaced == 6 && slot->wreck.root.v[11] == 2 &&
                g_last_leaf_snapshots[0][32].v[11] < 15, "late wreck ignores subsequent root launch");
    printf("[PASS] wreck draw 121 frames peak_support_drift_m=%.8f\n", max_error);
}

static int sim_local_aim(uintptr_t world, uintptr_t unit, float target[3]) {
    if (!world || unit != g_wpn_walker_ptrs[1]) return 0;
    target[0] = 4.5f; target[1] = 32; target[2] = 1.2f;
    return 1;
}

static void test_all_8_child_weapon_mounts_and_buried_mesh_suppression(
    at_writer_state *ws,
    sim_unit_mgr *um,
    sim_render_sys *rs) {
    reset_fixture(ws);
    memset(um->slots, 0, sizeof(um->slots));
    memset(um->gens, 0, sizeof(um->gens));
    InterlockedExchange(&ws->ready, 1);
    __atomic_store_n(&ws->pilot.mounts_armed, 1u, __ATOMIC_RELEASE);

    /* Build exact 1.0x rest walker S2c world_poses[106][16] (Stingray row-vector 4x4) */
    at_render48 rest_s2c[AT_S2C_NODES];
    at_mat4 nat_w198[AT_JOINTS];
    for (unsigned j = 0; j < AT_JOINTS; j++) {
        unsigned p = ws->rig.parent[j];
        nat_w198[j] = (p == j) ? ws->rig.native_local[j] : mul_mat4_host(&nat_w198[p], &ws->rig.native_local[j]);
    }
    float rest_w64[AT_S2C_NODES][16];
    memset(rest_w64, 0, sizeof(rest_w64));
    for (unsigned k = 0; k < AT_S2C_NODES; k++) {
        TEST_ASSERT(at_pack(&nat_w198[AT_S2C_ORIG_JOINT[k]], &rest_s2c[k]) == AT_OK, "pack nat rest s2c");
        const at_render48 *r = &rest_s2c[k];
        float *m = rest_w64[k];
        m[0] = r->v[0]; m[4] = r->v[1]; m[8]  = r->v[2];  m[12] = r->v[3];
        m[1] = r->v[4]; m[5] = r->v[5]; m[9]  = r->v[6];  m[13] = r->v[7];
        m[2] = r->v[8]; m[6] = r->v[9]; m[10] = r->v[10]; m[14] = r->v[11];
        m[15] = 1.0f;
    }

    test_unreachable_floor(&ws->rig, rest_s2c);
    test_minimum_reach_floor(&ws->rig);
    test_terrain(ws, rest_s2c);

    /* 1. Verify all 8 child weapon Unit resource IDs lift from Z=2.40-3.25m to exact AT-ST chin/cheek barrels! */
    struct {
        uint64_t id;
        uint32_t attach_s2c;
        uint32_t nodes;
        double m_local[3];
        double exp_world[3];
        uint8_t hide_skinned;
        uint8_t zero_0736;
    } cases[8] = {
        { AT_WPN_EXO45_LEFT_GATLING_ID, 100u, 67u, { -0.0312, +0.8714, +0.2979 }, {  0.0000, +2.5812, +6.4527 }, 0u, 0u },
        { AT_WPN_EXO45_RIGHT_ROCKET_ID,  85u, 36u, { +0.5096, +1.6984, +0.3359 }, { +1.3653, +0.6994, +7.1402 }, 0u, 0u },
        { AT_WPN_EXO49_RIGHT_AC_ID,      42u, 40u, { +0.7773, +1.8359, +0.6627 }, { +0.1365, +2.5812, +6.4527 }, 0u, 0u },
        { AT_WPN_EXO49_LEFT_AC_ID,       43u, 40u, { -0.7773, +1.8359, +0.6627 }, { -0.1365, +2.5812, +6.4527 }, 0u, 0u },
        { AT_WPN_EXO51_RIGHT_FLAME_ID,   42u, 57u, { +0.8728, +2.1080, +0.5720 }, { +0.1365, +2.5812, +6.4527 }, 1u, 0u },
        { AT_WPN_EXO51_LEFT_CANNON_ID,   43u, 28u, { -0.5244, +1.2244, +0.3080 }, { -1.4498, +0.9047, +7.2636 }, 0u, 1u },
        { AT_WPN_EXO55_RIGHT_WPN_ID,     85u, 52u, { +0.4444, +0.9190, +0.4067 }, { +0.1365, +2.5812, +6.4527 }, 1u, 0u },
        { AT_WPN_EXO55_LEFT_WPN_ID,     100u, 29u, { -0.7454, +1.4377, +0.4196 }, { -1.4498, +0.9047, +7.2636 }, 1u, 0u },
    };

    float base_id[16] = { 1,0,0, 0,1,0, 0,0,1, 0,0,0, 1,1,1, 0 };
    for (unsigned i = 0; i < 8u; i++) {
        const at_weapon_mount_pin *pin = at_find_weapon_mount_pin(cases[i].id);
        TEST_ASSERT(pin != NULL, "weapon mount pin found");
        TEST_ASSERT(pin->hide_skinned == cases[i].hide_skinned && pin->zero_unskinned_0736 == cases[i].zero_0736,
                    "weapon buried-mesh suppression flags match");

        float lifted[16] = {0};
        TEST_ASSERT(at_pilot_compute_cab_local_pose(
                        &ws->rig, rest_w64, cases[i].attach_s2c,
                        pin->ox, pin->oy, pin->oz, base_id, lifted) == 1,
                    "compute weapon cab local pose");

        /* Compose parent attach socket (with +-90 deg roll) * lifted root * weapon-local muzzle */
        const float *p = rest_w64[cases[i].attach_s2c];
        double root_wx = p[0] * lifted[9] + p[4] * lifted[10] + p[8]  * lifted[11] + p[12];
        double root_wy = p[1] * lifted[9] + p[5] * lifted[10] + p[9]  * lifted[11] + p[13];
        double root_wz = p[2] * lifted[9] + p[6] * lifted[10] + p[10] * lifted[11] + p[14];

        /* Since base_id rotation is Identity, child world 3x3 == attach socket 3x3 */
        const double *ml = cases[i].m_local;
        double muz_wx = p[0] * ml[0] + p[4] * ml[1] + p[8]  * ml[2] + root_wx;
        double muz_wy = p[1] * ml[0] + p[5] * ml[1] + p[9]  * ml[2] + root_wy;
        double muz_wz = p[2] * ml[0] + p[6] * ml[1] + p[10] * ml[2] + root_wz;

        /* Also verify unlifted native muzzle Z was 2.40-3.25m (down at shins) */
        double unlifted_wz = p[2] * ml[0] + p[6] * ml[1] + p[10] * ml[2] + p[14];
        TEST_ASSERT(unlifted_wz >= 2.38 && unlifted_wz <= 3.26, "unlifted weapon muzzle was at shin height 2.40-3.25m");
        TEST_ASSERT(fabs(muz_wx - cases[i].exp_world[0]) < 2e-3 &&
                    fabs(muz_wy - cases[i].exp_world[1]) < 2e-3 &&
                    fabs(muz_wz - cases[i].exp_world[2]) < 2e-3,
                    "lifted weapon muzzle aligns with 2.28x AT-ST chin/cheek cannon tip (< 2 mm)");

        /* Exercise the final camera ray after pullback (+1.15 shoulder,
         * -12.5 pullback, 12.4 high) and recompute each muzzle independently. */
        double peak_miss = 0;
        for (int range = 15; range <= 120; ++range) {
            for (int pan = -1; pan <= 1; ++pan) {
                const double yaw = 0.28 * pan, pitch = -0.09599310886 + 0.12 * pan;
                const float target[3] = {
                    (float)(1.15 + (range + 12.5) * sin(yaw) * cos(pitch)),
                    (float)(-12.5 + (range + 12.5) * cos(yaw) * cos(pitch)),
                    (float)(12.4 + (range + 12.5) * sin(pitch))
                };
                float pose[16];
                memcpy(pose, lifted, sizeof(pose));
                TEST_ASSERT(at_converge_weapon(pin, p, target, pose), "solve weapon bore");
                double muzzle[3], dir[3], delta[3], dot = 0;
                for (int axis = 0; axis < 3; ++axis) {
                    muzzle[axis] = p[12+axis];
                    dir[axis] = 0;
                    for (int k = 0; k < 3; ++k) {
                        double q = pose[9+k];
                        for (int v = 0; v < 3; ++v) q += pose[3*v+k]*ml[v];
                        muzzle[axis] += p[4*k+axis]*q;
                        dir[axis] += (double)p[4*k+axis]*pose[3+k];
                    }
                    delta[axis] = target[axis] - muzzle[axis];
                    dot += dir[axis]*delta[axis];
                }
                TEST_ASSERT(dist3_host(muzzle, cases[i].exp_world) < .002, "aim keeps cab muzzle pinned");
                TEST_ASSERT(dot > 0, "target in front of barrel");
                double impact[3];
                for (int k = 0; k < 3; ++k) {
                    impact[k] = muzzle[k] + dot*dir[k] - target[k];
                    TEST_ASSERT(isfinite(impact[k]), "finite convergence");
                }
                const double origin[3] = {0};
                peak_miss = fmax(peak_miss, dist3_host(impact, origin));
                double det = pose[0]*(pose[4]*pose[8]-pose[5]*pose[7]) -
                             pose[1]*(pose[3]*pose[8]-pose[5]*pose[6]) +
                             pose[2]*(pose[3]*pose[7]-pose[4]*pose[6]);
                TEST_ASSERT(fabs(det-1) < 1e-6, "convergence basis determinant +1");
            }
        }
        TEST_ASSERT(peak_miss < .0001, "bore to center-ray miss under 0.1 mm through 120 m");
        printf("[AIM] mount=%u rays=318 peak_miss_m=%.8f\n", i, peak_miss);
        float padded[16], canonical_pose[16], padded_pose[16], front[3] = {1.5f, 32.0f, 1.0f};
        memcpy(padded, p, sizeof(padded));
        padded[3] = .01f; padded[7] = -1.0f; padded[11] = 42.0f; padded[15] = 0;
        memcpy(canonical_pose, lifted, sizeof(lifted));
        memcpy(padded_pose, lifted, sizeof(lifted));
        TEST_ASSERT(at_converge_weapon(pin, p, front, canonical_pose) &&
                    at_converge_weapon(pin, padded, front, padded_pose) &&
                    !memcmp(canonical_pose, padded_pose, sizeof(padded_pose)),
                    "parent padding does not affect aim");
        float invalid_pose[16], bad_target[3] = {0, NAN, 0};
        memcpy(invalid_pose, lifted, sizeof(invalid_pose));
        TEST_ASSERT(!at_converge_weapon(pin, p, bad_target, invalid_pose), "invalid aim rejected");
        bad_target[1] = -15;
        TEST_ASSERT(!at_converge_weapon(pin, p, bad_target, invalid_pose), "backwards aim rejected");
        TEST_ASSERT(!memcmp(invalid_pose, lifted, sizeof(lifted)), "invalid aim leaves lift untouched");

        if (i == 0u) {
            /* Patriot Gatling 14 muzzles span local Z in [+0.1511, +0.4447] -> horizontal X spread [-0.1468, +0.1468] */
            double x_hi = p[0] * ml[0] + p[4] * ml[1] + p[8] * 0.1511 + root_wx;
            double x_lo = p[0] * ml[0] + p[4] * ml[1] + p[8] * 0.4447 + root_wx;
            TEST_ASSERT(fabs(x_hi - 0.1468) < 2e-3 && fabs(x_lo - (-0.1468)) < 2e-3,
                        "Patriot Gatling 14-muzzle ring maps to +-0.1468m horizontal twin chin barrel spread");
        }
    }

    /* 2. Full 4-walker co-op squad (8 simultaneous child weapons: EXO-45, EXO-49, EXO-51, EXO-55)
     *    exercising AT_MAX_WEAPON_SLOTS, dual-phase stepping, skinned hide_all (17c5/df51/6548),
     *    and unskinned 0736 zero-scale local_poses[3] & local_poses[22] while keeping node 0/8..15 det==+1.0! */
    const uint64_t walker_ids[4] = {
        AT_UNIT_RESOURCE_ID, AT_UNIT_EXO49_RESOURCE_ID, AT_UNIT_EXO51_RESOURCE_ID, AT_UNIT_EXO55_RESOURCE_ID
    };
    sim_walker squad[4];
    unsigned char walker_pad[4][0x200];
    sim_pilot_unit walker_sg[4];
    sim_pilot_unit *wpns = (sim_pilot_unit *)calloc(8, sizeof(sim_pilot_unit));
    TEST_ASSERT(wpns != NULL, "alloc 8 weapon units");

    g_wpn_walker_cnt = 4u;
    g_wpn_mut_cnt = 8u;
    for (unsigned wi = 0; wi < 4u; wi++) {
        bind_walker(&squad[wi], um, rs, (uintptr_t)g_fake_engine, wi, (uint8_t)(1u + wi), 10u + wi, wi);
        squad[wi].unit.resource_id = walker_ids[wi];
        memcpy(squad[wi].graph.cur, rest_s2c, sizeof(rest_s2c));
        memcpy(squad[wi].graph.prev, rest_s2c, sizeof(rest_s2c));

        memset(&walker_sg[wi], 0, sizeof(walker_sg[wi]));
        memcpy(walker_sg[wi].world_poses, rest_w64, sizeof(rest_w64));
        w_u32(walker_sg[wi].scene_graph, 0x10u, AT_S2C_NODES);
        w_u64(walker_sg[wi].scene_graph, 0x28u, (uint64_t)(uintptr_t)walker_sg[wi].world_poses);

        memset(walker_pad[wi], 0, sizeof(walker_pad[wi]));
        memcpy(walker_pad[wi], squad[wi].unit.hdr, sizeof(squad[wi].unit.hdr));
        um->slots[wi] = (uintptr_t)walker_pad[wi];
        g_wpn_walker_ptrs[wi] = (uintptr_t)walker_pad[wi];
        g_wpn_walker_sgs[wi] = (uintptr_t)walker_sg[wi].scene_graph;

        for (unsigned side = 0; side < 2u; side++) {
            unsigned idx = wi * 2u + side;
            init_sim_pilot_unit(&wpns[idx], rs, (uintptr_t)g_fake_engine, 0u,
                                cases[idx].id, cases[idx].nodes, 20u + idx, 40u + idx);
            uint32_t wref = register_sim_child_in_um(um, 4u + idx, (uint8_t)(7u + idx), &wpns[idx]);
            /* Initialize all nodes to orthonormal identity with unit scale {1,1,1} */
            for (uint32_t n = 0; n < cases[idx].nodes; n++) {
                memcpy(wpns[idx].local_poses[n], base_id, 64u);
            }
            wpns[idx].topology[0].type = 2u;
            wpns[idx].topology[0].parent = (uint16_t)cases[idx].attach_s2c;
            w_u64(wpns[idx].scene_graph, 0x18u, (uint64_t)(uintptr_t)walker_sg[wi].world_poses);
            w_u64(wpns[idx].hdr, 0x1D0u, (uint64_t)(uintptr_t)walker_pad[wi]);
            g_wpn_mut_units[idx] = &wpns[idx];
            g_wpn_mut_refs[idx] = wref;
        }
        w_u64(walker_pad[wi], 0x1D8u, (uint64_t)(uintptr_t)wpns[wi * 2u].hdr);
        w_u64(wpns[wi * 2u].hdr, 0x1E0u, (uint64_t)(uintptr_t)wpns[wi * 2u + 1u].hdr);
    }

    TEST_ASSERT(at_writer_tick(ws, 16u) == 4u, "admit all 4 unoccupied/parked AT-ST walkers");

    ws->pilot.set_local_pose = sim_wpn_set_local_pose;
    ws->pilot.update_unit = sim_pilot_update_unit;
    ws->pilot.lookup_unit = sim_lookup_unit;
    ws->pilot.unit_graph_override = sim_wpn_graph_lookup;
    at_skin_job_fn prev_skin = ws->skin_next;
    ws->skin_next = ws->approved_skin_next = sim_wpn_skin_next;

    /* A nonzero authored root must not move the rendered mount away from its pin. */
    wpns[0].local_poses[0][11] = 0.35f;
    const at_weapon_mount_pin *first_pin = at_find_weapon_mount_pin(cases[0].id);
    float static_expected[16];
    TEST_ASSERT(at_pilot_compute_cab_local_pose(&ws->rig, rest_w64, cases[0].attach_s2c,
                first_pin->ox, first_pin->oy, first_pin->oz, base_id, static_expected), "static mount reference");

    /* Run 10 dual-phase frames (WriterTick game-thread step + HookCameraStep pre-render step = 20 steps) */
    g_pilot_set_pose_calls = 0u;
    g_pilot_update_calls = 0u;
    float first_frame_z[8];
    fail_pose_read = (uintptr_t)wpns[5].local_poses[22];
    for (int f = 0; f < 10; f++) {
        at_writer_step_pilots(ws, (uintptr_t)rs->world); /* Game-thread WriterTick step */
        if (!f) {
            TEST_ASSERT(!fail_pose_read && !memcmp(wpns[5].local_poses[3], base_id, 64u) &&
                        !memcmp(wpns[5].local_poses[22], base_id, 64u), "failed node 22 read hides neither node");
        }
        at_writer_step_pilots(ws, (uintptr_t)rs->world); /* Pre-render HookCameraStep step */
        if (f == 0) {
            for (unsigned idx = 0; idx < 8u; idx++) first_frame_z[idx] = wpns[idx].local_poses[0][11];
        }
    }
    TEST_ASSERT(ws->pilot.weapon_lifted_frames == 160u, "8 weapons * 20 dual-phase steps = 160 weapon lifts");
    TEST_ASSERT(ws->fast.pilot_mesh_count == 3u, "exact 3 skinned buried weapon meshes published (17c5, df51, 6548)");
    for (unsigned idx = 0; idx < 8u; idx++) {
        TEST_ASSERT(fabsf(wpns[idx].local_poses[0][11] - first_frame_z[idx]) < 1e-5f,
                    "zero cumulative drift across dual-phase WriterTick + HookCameraStep weapon stepping");
    }

    float initial[8][16], converged[16];
    for (int i = 0; i < 8; ++i) memcpy(initial[i], wpns[i].local_poses[0], 64);
    terrain_reads = 0;
    terrain_z = -.15f;
    ws->pilot.ground_query = sim_ground_query;
    w_u64(walker_sg[3].scene_graph, 0x18u, (uintptr_t)&walker_sg[0]);
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    TEST_ASSERT(terrain_reads == 18 && ws->pilot.grounded_feet == 6,
                "three grounded walkers, transport-linked walker remains airborne");
    TEST_ASSERT(ws->reg.slots[0].leg_history.floor[0][0].weight == 1 &&
                ws->reg.slots[3].leg_history.floor[0][0].weight == 0, "contact cache stays per-walker");
    terrain_z = -.73f;
    terrain_reads = 0;
    for (unsigned i = 0; i < 4; ++i) ws->reg.slots[i].floor_ms = 0;
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    TEST_ASSERT(terrain_reads == 18 && ws->pilot.grounded_feet == 9 &&
                !ws->reg.slots[0].leg_history.floor[0][0].weight &&
                ws->reg.slots[0].leg_history.floor[0][1].weight == 1,
                "only three reachable left contacts count toward grounded_feet on a 73 cm drop");
    w_u64(walker_sg[3].scene_graph, 0x18u, 0);
    ws->pilot.ground_query = NULL;
    ws->pilot.camera_aim = sim_local_aim;
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    memcpy(converged, wpns[2].local_poses[0], 64);
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    TEST_ASSERT(!memcmp(converged, wpns[2].local_poses[0], 64), "aim is absolute across tick and step");
    TEST_ASSERT(ws->pilot.converged_frames == 4, "both local barrels only");
    for (int i = 0; i < 8; ++i) {
        TEST_ASSERT((memcmp(initial[i], wpns[i].local_poses[0], 64) != 0) == (i == 2 || i == 3),
                    "three other co-op walkers keep native aim");
    }
    ws->pilot.camera_aim = NULL;
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    for (int i = 0; i < 8; ++i)
        TEST_ASSERT(!memcmp(initial[i], wpns[i].local_poses[0], 64), "restore on camera bypass");

    TEST_ASSERT(fabsf(first_frame_z[0] - static_expected[11]) < 1e-5f, "nonzero mount rest offset removed");
    memcpy(wpns[0].local_poses[0], base_id, sizeof(base_id));
    wpns[0].local_poses[0][11] = 0.40f;
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    TEST_ASSERT(fabsf(wpns[0].local_poses[0][11] - first_frame_z[0] - 0.05f) < 1e-5f,
                "preserves the animated translation relative to attachment");

    /* Check unskinned 0736 (idx == 5): nodes 3 and 22 collapsed to zero scale at Z=-200, while nodes 0 and 8..15 stay det==+1! */
    TEST_ASSERT(wpns[5].local_poses[3][12] == 0.0f && wpns[5].local_poses[3][13] == 0.0f &&
                wpns[5].local_poses[3][14] == 0.0f && wpns[5].local_poses[3][11] == -200.0f,
                "unskinned 0736 node 3 zero-scaled and buried");
    TEST_ASSERT(wpns[5].local_poses[22][12] == 0.0f && wpns[5].local_poses[22][13] == 0.0f &&
                wpns[5].local_poses[22][14] == 0.0f && wpns[5].local_poses[22][11] == -200.0f,
                "unskinned 0736 node 22 zero-scaled and buried");
    for (uint32_t mnode = 8u; mnode <= 15u; mnode++) {
        TEST_ASSERT(wpns[5].local_poses[mnode][0] == 1.0f && wpns[5].local_poses[mnode][4] == 1.0f &&
                    wpns[5].local_poses[mnode][8] == 1.0f && wpns[5].local_poses[mnode][12] == 1.0f,
                    "unskinned 0736 sibling muzzle chain nodes 8..15 stay orthonormal det==+1.0");
    }

    /* Dispatch 512B80 -> 5B2990 on skinned buried weapons (4=17c5, 6=df51, 7=6548) -> collapsed; invisible 0=824b -> untouched */
    const unsigned buried_idxs[3] = { 4u, 6u, 7u };
    for (unsigned bi = 0; bi < 3u; bi++) {
        sim_pilot_unit *bw = &wpns[buried_idxs[bi]];
        at_writer_dispatch_512B80(ws, bw->mesh_obj, (void *)(rs->world + 0x318u), NULL,
                                  (uintptr_t)g_fake_engine + AT_RVA_CALLER_REST, NULL);
        for (unsigned k = 0; k < 4u; k++) {
            TEST_ASSERT(bw->dst[k].v[0] == 0.0f && bw->dst[k].v[5] == 0.0f && bw->dst[k].v[10] == 0.0f,
                        "skinned buried EXO-51/55 weapon matrices collapsed to zero triangle area");
        }
    }

    /* Unlink all 4 walkers' children cleanly (even if game.dll already overwrote 0736 node 0 during unlink!) ->
     * restores all live weapon roots AND 0736 nodes 3 & 22 independently! */
    wpns[5].local_poses[0][11] = 0.777f; /* Simulate engine overwriting node 0 on 0736 while nodes 3 & 22 stay zeroed */
    for (unsigned wi = 0; wi < 4u; wi++) {
        w_u64(walker_pad[wi], 0x1D8u, 0ULL);
    }
    for (unsigned idx = 0; idx < 8u; idx++) {
        w_u64(wpns[idx].hdr, 0x1D0u, 0ULL);
        w_u64(wpns[idx].scene_graph, 0x18u, 0ULL);
    }
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    TEST_ASSERT(ws->fast.pilot_mesh_count == 0u && ws->pilot.active_mount_count == 0u,
                "weapon hide meshes and active mount count cleared on unlink");
    TEST_ASSERT(fabsf(wpns[0].local_poses[0][11] - 0.40f) < 1e-5f, "restores latest absolute translation");
    TEST_ASSERT(wpns[5].local_poses[3][0] == 1.0f && wpns[5].local_poses[3][12] == 1.0f &&
                wpns[5].local_poses[22][0] == 1.0f && wpns[5].local_poses[22][12] == 1.0f &&
                fabsf(wpns[4].local_poses[0][11]) < 1e-5f,
                "unlinking 0736 restores node 3 and node 22 independently even when node 0 was overwritten");

    /* 3. Wave B P1 Crash-Guard Proof: Re-link all 4 walkers + 8 weapons, step once, then DESTROY Walker 0 + wpns[0..1]
     *    in UnitManager (generation bump + NULL slot -> sim_lookup_unit returns NULL!) while leaving wpns[0..1] slab
     *    memory completely intact (stale vtable, ref, scene_graph, and lifted local_poses[0]).
     *    Any SET_LOCAL_POSE (0x1FCAD0 -> +0x1FCAF3) or UPDATE_UNIT (0x1B2DC0) call on wpns[0..1] would trigger TEST_ASSERT! */
    memcpy(wpns[5].local_poses[0], base_id, 64u);
    for (unsigned wi = 0; wi < 4u; wi++) {
        w_u64(walker_pad[wi], 0x1D8u, (uint64_t)(uintptr_t)wpns[wi * 2u].hdr);
        for (unsigned side = 0; side < 2u; side++) {
            unsigned idx = wi * 2u + side;
            w_u64(wpns[idx].hdr, 0x1D0u, (uint64_t)(uintptr_t)walker_pad[wi]);
            w_u64(wpns[idx].scene_graph, 0x18u, (uint64_t)(uintptr_t)walker_sg[wi].world_poses);
        }
    }
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    TEST_ASSERT(ws->pilot.active_mount_count == 8u, "all 8 weapons re-mounted before destruction test");

    /* Destroy Walker 0 (slot 0) and its 2 child weapons (slots 4 and 5) in UnitManager WITHOUT zeroing wpns[0..1] slab! */
    um->gens[0]++; um->slots[0] = 0u;
    um->gens[4]++; um->slots[4] = 0u;
    um->gens[5]++; um->slots[5] = 0u;
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    TEST_ASSERT(ws->pilot.active_mount_count == 6u,
                "destroyed Walker 0's 2 dead weapons evicted with 0 SET_LOCAL_POSE/UPDATE_UNIT calls; 6 live weapons remain");

    /* The registry can briefly outlive the old world. Never update those mounts on a world switch. */
    g_pilot_set_pose_calls = g_pilot_update_calls = 0;
    at_writer_step_pilots(ws, (uintptr_t)rs->world + 0x200u);
    TEST_ASSERT(!ws->pilot.active_mount_count && !ws->fast.pilot_mesh_count &&
                !g_pilot_set_pose_calls && !g_pilot_update_calls,
                "world switch clears cached mounts without touching old scene graphs");
    for (unsigned idx = 2u; idx < 8u; idx++) memcpy(wpns[idx].local_poses[0], base_id, sizeof(base_id));
    memcpy(wpns[5].local_poses[3], base_id, sizeof(base_id));
    memcpy(wpns[5].local_poses[22], base_id, sizeof(base_id));
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    TEST_ASSERT(ws->pilot.active_mount_count == 6u, "live mounts rediscovered after switch");

    /* Bind to generation-qualified health descriptors. Move one descriptor
     * between rows, then exercise independent HP, life-state and kill paths. */
    HfHealthManager hm = {0};
    unsigned char records[40][0x1B8] = {{0}};
    uint32_t descriptors[4][6] = {{0}};
    uintptr_t table[40] = {0};
    hm.count = 40;
    hm.descriptors = table;
    hm.records = records;
    for (unsigned wi = 0; wi < 4; ++wi) {
        uint32_t ref = wi | ((wi+1u) << 22);
        w_u32(walker_pad[wi], 8, ref);
        descriptors[wi][2] = 0x300u + wi;
        descriptors[wi][3] = ref;
        table[wi] = (uintptr_t)descriptors[wi];
        w_u32(records[wi], 0x14, 100);
    }
    at_health_ref first_health = {0};
    w_u32(records[1], 0x14, 0);
    for (int i = 0; i < 4; ++i)
        TEST_ASSERT(!at_health_dead((uintptr_t)&hm, descriptors[1][3], &first_health, ws->read_fn, ws->read_user),
                    "a zero-filled spawn record does not latch");
    TEST_ASSERT(first_health.entity == descriptors[1][2] && !first_health.seen_alive, "bound, pending first HP sample");
    w_u32(records[1], 0x19C, 2);
    TEST_ASSERT(at_health_dead((uintptr_t)&hm, descriptors[1][3], &first_health, ws->read_fn, ws->read_user),
                "late join accepts a dead life state");
    w_u32(records[1], 0x19C, 0);
    w_u32(records[1], 0x14, 100);
    test_health_manager_ptr = (uintptr_t)&hm;
    ws->pilot.health_manager = sim_health_manager;
    for (int step = 0; step < 4; ++step) at_writer_step_pilots(ws, (uintptr_t)rs->world);
    TEST_ASSERT(ws->reg.slots[2].health.entity == 0x302 && ws->pilot.active_mount_count == 6,
                "late bounded health lookup leaves live weapons mounted");
    /* Old row no longer names the same generation. */
    table[39] = table[2];
    table[2] = (uintptr_t)descriptors[0];
    w_u32(records[2], 0x14, 0);
    w_u32(records[39], 0x14, 100);
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    TEST_ASSERT(!ws->reg.slots[2].wreck.active, "stale record ignored");
    w_u32(records[39], 0x14, 0);
    for (int step = 0; step < 4; ++step) at_writer_step_pilots(ws, (uintptr_t)rs->world);
    TEST_ASSERT(ws->reg.slots[2].wreck.active && ws->pilot.active_mount_count == 4 &&
                ws->fast.pilot_mesh_count == 2, "zero HP retires both arms and only their hide masks");
    w_u32(records[39], 0x14, 100);
    w_u32(records[1], 0x19C, 2);
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    TEST_ASSERT(ws->reg.slots[1].wreck.active && ws->reg.slots[2].wreck.active &&
                ws->pilot.active_mount_count == 2, "death state latches independently of HP");
    at_writer_on_kill(ws, 0x303);
    TEST_ASSERT(ws->fast.pilot_mesh_count == 0, "kill immediately revokes published weapon masks");
    g_pilot_set_pose_calls = g_pilot_update_calls = 0;
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    TEST_ASSERT(ws->pilot.active_mount_count == 0 && ws->pilot.pending_restore_count == 6 &&
                !g_pilot_set_pose_calls && !g_pilot_update_calls,
                "no child writes on linked wrecks while retaining pending restoration records");
    /* Unlink Walker 1 & Walker 2 weapons (wpns[2..5], including EXO-51 0736 sub-nodes 3 & 22) one frame AFTER wreck transition:
     * must restore all base poses cleanly while keeping still-linked Walker 3 weapons (wpns[6..7]) pending until teardown! */
    for (unsigned idx = 2u; idx < 6u; idx++) {
        w_u64(wpns[idx].hdr, 0x1D0u, 0ULL);
        w_u64(wpns[idx].scene_graph, 0x18u, 0ULL);
    }
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    TEST_ASSERT(ws->pilot.active_mount_count == 0 && ws->pilot.pending_restore_count == 2 &&
                g_pilot_set_pose_calls == 6u && g_pilot_update_calls == 4u,
                "delayed unlink after wreck transition restores root + 0736 sub-node base poses cleanly");
    for (unsigned idx = 2u; idx < 6u; idx++) {
        TEST_ASSERT(memcmp(wpns[idx].local_poses[0], base_id, 48u) == 0,
                    "delayed unlink restored weapon root base pose");
    }
    TEST_ASSERT(memcmp(wpns[5].local_poses[3], base_id, 48u) == 0 &&
                memcmp(wpns[5].local_poses[22], base_id, 48u) == 0,
                "delayed unlink restored 0736 sub-poses 3 and 22");
    ws->pilot.health_manager = NULL;
    test_health_manager_ptr = 0;

    /* 4. Mission-exit 4 -> 5 teardown disarm: retire remaining units in UnitManager & call at_writer_disarm_mounts ->
     *    clears all weapon/pilot slots & hide meshes with ZERO engine setter calls! */
    g_pilot_set_pose_calls = 0u;
    g_pilot_update_calls = 0u;
    for (uint32_t s_i = 0; s_i < 16u; s_i++) {
        um->gens[s_i]++;
        um->slots[s_i] = 0u;
    }
    at_writer_disarm_mounts(ws);
    at_writer_step_pilots(ws, (uintptr_t)rs->world);
    TEST_ASSERT(g_pilot_set_pose_calls == 0u && g_pilot_update_calls == 0u &&
                ws->pilot.active_mount_count == 0u && ws->fast.pilot_mesh_count == 0u,
                "4 -> 5 mission-exit disarm clears all mount slots & hide meshes with zero engine calls");

    ws->skin_next = ws->approved_skin_next = prev_skin;
    ws->pilot.unit_graph_override = NULL;
    g_wpn_mut_cnt = 0u;
    g_wpn_walker_cnt = 0u;
    free(wpns);
    printf("[PASS] test_all_8_child_weapon_mounts_and_buried_mesh_suppression\n");
}

int main(void) {
    g_fake_engine = (uint8_t *)VirtualAlloc(NULL, 0x02000000u, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    g_render_sys = (sim_render_sys *)calloc(1, sizeof(sim_render_sys));
    sim_unit_mgr *um = (sim_unit_mgr *)calloc(1, sizeof(sim_unit_mgr));
    at_writer_state *ws = (at_writer_state *)calloc(1, sizeof(at_writer_state));
    TEST_ASSERT(g_fake_engine && g_render_sys && um && ws, "alloc test fixtures");

    g_sim_um = um;
    populate_fake_engine(g_fake_engine);
    init_render_sys(g_render_sys, (uintptr_t)g_fake_engine);
    w_u64(um->hdr, 0x88, (uint64_t)(uintptr_t)um->slots);
    w_u32(um->hdr, 0x98, 16u);
    w_u64(um->hdr, 0xA0, (uint64_t)(uintptr_t)um->gens);
    w_u64(g_fake_engine, AT_RVA_UNIT_MANAGER, (uint64_t)(uintptr_t)um->hdr);

    TEST_ASSERT(at_writer_init(ws, (uintptr_t)g_fake_engine, sim_read, NULL) == 1, "writer init");
    ws->skin_next = ws->approved_skin_next = sim_skin_next;
    ws->leaf_next = ws->approved_leaf_next = sim_leaf_next;
    ws->remove_next = ws->approved_remove_next = sim_remove_next;
    InterlockedExchange(&ws->ready, 1);
    g_hook_state = ws;

    test_code_pins_and_dll_handshake(g_fake_engine);
    test_clip_pose_and_pipeline_accuracy(ws, um, g_render_sys);
    test_four_coop_walkers_and_slot_recycling(ws, um, g_render_sys);
    test_fail_closed_and_env_preservation(ws, um, g_render_sys);
    test_peer_hook_chaining_and_lazy_lookup(ws, um, g_render_sys);
    test_concurrent_multi_pass_and_mid_leaf_retire(ws, um, g_render_sys);
    test_zero_walker_and_d11_fast_path(ws, um, g_render_sys);
    test_exo49_and_mixed_variant_walkers(ws, um, g_render_sys);
    test_stingray_4byte_topology_and_subnormal_resilience(ws, um, g_render_sys);
    test_mounted_pilot_cab_lift_and_lower_body_hide(ws, um, g_render_sys);
    test_digitigrade_leg_ik_hinge_lock_and_planted_stance(ws);
    test_all_8_child_weapon_mounts_and_buried_mesh_suppression(ws, um, g_render_sys);
    test_wreck_strides(&ws->rig);
    test_wreck_hull(&ws->rig);
    test_wreck_draw(ws, um, g_render_sys);

    printf("ALL C TESTS PASSED (%ld checks, 0 failures)\n", assertion_count);
    free(ws);
    free(um);
    free(g_render_sys);
    VirtualFree(g_fake_engine, 0, MEM_RELEASE);
    return 0;
}

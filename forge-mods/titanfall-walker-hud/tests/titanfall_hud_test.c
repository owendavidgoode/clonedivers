/* Comprehensive C11 unit & mock-HfDraw verification suite for titanfall-walker-hud 0.2.0.
 * Exercises:
 *   1. INI parsing, UTF-8 BOM, bounds clamping, AT-ST default-on & 2.28x cab offsets, and VK_F8 (0x77) refusal.
 *   2. Compass heading [0..360), pitch [-89..+89], and signed shortest hull-vs-look delta wrap.
 *   3. Game-thread telemetry pipeline (LocalUser, PlayerManager, EntityManager, HealthManager HP/MaxHP,
 *      MotionManager m/s speed, MountManager + MagazineRounds / MagazineCapacity + mount resource IDs).
 *   4. Smart faction walker dispatch: 198-node Clonedivers AT-TE renders Republic Rothana 6-leg visor,
 *      106-node Empire 2.28x AT-ST renders Imperial Kuat Drive Yards 2-leg Targeting Computer Visor by default
 *      (and skips cleanly when enable_on_atst = false), while FRVs, tanks, Hellpods, and extraction craft stay excluded.
 *   5. Non-modal HfScreen open/close transitions, 0.15s boot shutter, 0.20s power-down shutter, strict 96-unit
 *      center reticle deadzone verification, bipedal stance/pitch/roll stability, chin/cheek ordnance bays, and
 *      aspect-adaptive HfDraw primitives across 16:9 (1920x1080), 21:9 (2520x1080), and 32:9 (3840x1080).
 *   6. F7 (0x76) 1P Forward-Canopy / 3P Tactical dual-view camera toggle on both AT-TE and 2.28x AT-ST
 *      (including overhead riser ceiling guard & +1.42m cab-faceplate collapse rejection), unoverwritten-pose
 *      drift guard, disembark & 4->5 teardown pose restoration, and GetLastError() + SSE MXCSR preservation. */

#define TFH_UNIT_TEST 1
#include "../src/titanfall_walker_hud.c"

#include <stdarg.h>
#include <stdlib.h>

static int g_checks = 0;
static int g_failed = 0;

#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __func__, __LINE__, (msg)); \
        g_failed++; \
        return; \
    } \
} while (0)

#define CHECK_NEAR(a, b, eps, msg) CHECK(fabsf((a) - (b)) <= (eps), (msg))

/* ---- Mock Stingray Units, Game Managers, and HfDraw Host -------------------------------------------------------- */

typedef struct MockGraph {
    uint8_t pad0[0x10];
    uint32_t node_count;      /* +0x10 */
    uint32_t pad14;
    uintptr_t link_parent;    /* +0x18 */
    uintptr_t local_poses;    /* +0x20 */
    uintptr_t world_poses;    /* +0x28 */
    uint8_t pad30[0x10];
    uintptr_t node_names;     /* +0x40 */
} MockGraph;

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
    uint64_t res_storage;
    MockGraph graph;
    float local_poses[2][16];
    float world_poses[200][16];
    uint32_t node_names[200];
    int cam_count;
    MockCamera cam;
} MockUnit;

static uintptr_t MockVtblGraph(uintptr_t u) { return (uintptr_t)&((MockUnit*)u)->graph; }
static int MockVtblCamCount(uintptr_t u) { return ((MockUnit*)u)->cam_count; }
static uintptr_t MockVtblCamera(uintptr_t u, uint32_t idx) { return idx == 0u ? (uintptr_t)&((MockUnit*)u)->cam : 0u; }

static uint8_t g_mock_exe[TFH_EXE_RAYCAST_QUERIES + 0x200];
static uint8_t g_mock_game[0x3500000];
static uint8_t g_mock_phys_api[0x100];
static uint8_t g_mock_world[0x231000];
static uintptr_t g_mock_units[8];
static uint32_t g_mock_unit_cnt;

static uintptr_t g_cell_local_user;
static uintptr_t g_cell_player_mgr;
static uintptr_t g_cell_entity_mgr;
static uintptr_t g_cell_health_mgr;
static uintptr_t g_cell_motion_mgr;
static uintptr_t g_cell_mount_mgr;
static uintptr_t g_cell_weapon_mgr;

static uint8_t g_mock_lu[0xC000];
static uint8_t g_mock_pm[0x800];
static uint8_t g_mock_em[0xF40000];
static uint8_t g_mock_em_net_tbl[64 * 8];
static uint8_t g_mock_em_ent_tbl[64 * 8];

static uint8_t g_mock_hm[0x1100];
static uint8_t g_mock_hm_tbl[64 * 8];
static uint8_t g_mock_hm_recs[8 * TFH_HM_RECORD_STRIDE];
static uint8_t g_mock_hm_ext[8 * TFH_HM_EXT_STRIDE];

static uint8_t g_mock_mm[0x4900];
static uint8_t g_mock_mm_tbl[64 * 8];
static uint8_t g_mock_mm_recs[8 * TFH_MM_RECORD_STRIDE];

static uint8_t g_mock_mounts[0x100];
static uint8_t g_mock_mounts_tbl[64 * 8];
static uint32_t g_mock_mounts_recs[8][6];
static uint8_t g_mock_wmgr[0x40];

static MockUnit g_u_cam;
static MockUnit g_u_drop_cam;
static MockUnit g_u_avatar;
static MockUnit g_u_walker;

static uint32_t g_mock_state = HF_STATE_MISSION;
static uint32_t g_mock_browse_cam = HF_BROWSE_CAMERA_IDLE;
static HfScreen g_registered_screen;
static int g_screen_add_calls = 0;
static int g_screen_open_state = 0;
static int g_screen_show_calls = 0;

static HfTickCallback g_gt_tick;
static HfStateListener g_ev_state;
static HfSpawnListener g_ev_spawn;
static HfEventCallback g_ev_session_end;

static int g_set_pose_calls = 0;
static int g_update_unit_calls = 0;
static int g_mutate_cam_in_place = 1;
static float g_last_pose[16];
static int g_ray_hit = 0;
static TfhVec3 g_ray_hit_pt;
static int g_corrupt_env_in_raycast = 0;
static DWORD g_orig_seen_err = 0;
static unsigned int g_orig_seen_csr = 0;
static float g_orig_seen_cam_pose[16];
static int g_unhook_calls = 0;
static uintptr_t g_last_unhook_target = 0u;

static void MockLog(HfMod* m, const char* fmt, ...) { (void)m; (void)fmt; }
static const char* MockBuildId(void) { return "25480438"; }
static int g_turn_mission_during_tick;

static void MockMissionTurn(HfMod* m)
{
    HfStateEvent event = {{sizeof(event), HF_ON_STATE, 5}, HF_STATE_MISSION, HF_STATE_PREPARE_SHIP};
    g_mock_state = event.to;
    g_ev_state(m, &event, NULL);
    HfStateEvent next = {{sizeof(next), HF_ON_STATE, 6}, HF_STATE_PREPARE_SHIP, HF_STATE_MISSION};
    g_mock_state = next.to;
    g_ev_state(m, &next, NULL);
}

static uint32_t MockGameState(HfMod* m)
{
    if (g_turn_mission_during_tick) {
        g_turn_mission_during_tick = 0;
        MockMissionTurn(m);
    }
    return g_mock_state;
}
static int g_deny_camera_pose;
static int MockRead(uintptr_t addr, void* buf, size_t sz)
{
    if (g_deny_camera_pose && addr == (uintptr_t)g_u_cam.local_poses[0]) return 1;
    if (addr < 0x10000u || !buf) return 1;
    memcpy(buf, (const void*)addr, sz);
    return 0;
}
static int MockCodeMatches(uintptr_t addr, const char* pat) { (void)addr; (void)pat; return 1; }
static int MockHookEx(HfMod* m, uintptr_t t, void* d, void** o, int32_t p)
{
    (void)m; (void)t; (void)d; (void)o; (void)p;
    return 0;
}
static int MockUnhook(HfMod* m, uintptr_t target)
{
    (void)m;
    g_unhook_calls++;
    g_last_unhook_target = target;
    return 0;
}
static int MockOn(HfMod* m, HfEvent ev, HfEventCallback cb, void* u)
{
    (void)m; (void)u;
    if (ev == HF_EVENT_SESSION_END) g_ev_session_end = cb;
    return 0;
}
static int MockSubscribe(HfMod* m, uint32_t kind, HfListener cb, void* u, int32_t p)
{
    (void)m; (void)u; (void)p;
    if (kind == HF_ON_STATE) g_ev_state = (HfStateListener)(void (*)(void))cb;
    else if (kind == HF_ON_SPAWN) g_ev_spawn = (HfSpawnListener)(void (*)(void))cb;
    return 1;
}
static int MockOnGameThread(HfMod* m, HfTickCallback cb, void* u)
{
    (void)m; (void)u;
    g_gt_tick = cb;
    return 1;
}
static int MockBrowseState(HfMod* m, HfBrowseState* out)
{
    (void)m;
    memset(out, 0, sizeof(*out));
    out->size = sizeof(*out);
    out->camera = g_mock_browse_cam;
    return 1;
}
static int MockAddScreen(HfMod* m, const HfScreen* s)
{
    (void)m;
    g_screen_add_calls++;
    g_registered_screen = *s;
    return 7;
}
static void MockScreenShow(HfMod* m, int id, int open)
{
    (void)m;
    if (id == 7) {
        g_screen_show_calls++;
        g_screen_open_state = open;
        if (g_registered_screen.opened) g_registered_screen.opened(g_registered_screen.user, open);
    }
}

static int32_t MockMagRounds(void* wmgr, uint32_t ent)
{
    (void)wmgr;
    if (ent == 0x9001u) return 14;
    if (ent == 0x9002u) return 750;
    return 0;
}
static int32_t MockMagCap(void* unused, uint32_t ent)
{
    (void)unused;
    if (ent == 0x9001u) return 14;
    if (ent == 0x9002u) return 1000;
    return 0;
}

static uintptr_t MockFunction(HfMod* m, const char* name)
{
    (void)m;
    if (strcmp(name, "MagazineRounds") == 0) return (uintptr_t)MockMagRounds;
    if (strcmp(name, "MagazineCapacity") == 0) return (uintptr_t)MockMagCap;
    return 0u;
}
static uintptr_t MockGlobal(HfMod* m, const char* name)
{
    (void)m;
    if (strcmp(name, "LocalUser") == 0) return (uintptr_t)&g_cell_local_user;
    if (strcmp(name, "PlayerManager") == 0) return (uintptr_t)&g_cell_player_mgr;
    if (strcmp(name, "EntityManager") == 0) return (uintptr_t)&g_cell_entity_mgr;
    if (strcmp(name, "HealthManager") == 0) return (uintptr_t)&g_cell_health_mgr;
    if (strcmp(name, "MotionManager") == 0) return (uintptr_t)&g_cell_motion_mgr;
    if (strcmp(name, "MountManager") == 0) return (uintptr_t)&g_cell_mount_mgr;
    if (strcmp(name, "WeaponManager") == 0) return (uintptr_t)&g_cell_weapon_mgr;
    return 0u;
}

static MockUnit *g_viewport = &g_u_cam;

static void MockOrigStep(void* app)
{
    (void)app;
    g_orig_seen_err = GetLastError();
    g_orig_seen_csr = _mm_getcsr();
    /* Materialize the active camera graph and retain the rendered pose until next frame. */
    const float *lp = g_viewport->local_poses[0];
    float *wp = g_viewport->world_poses[0];
    for (int row = 0; row < 4; row++) {
        memcpy(wp + 4 * row, lp + 3 * row, 3 * sizeof(float));
        wp[4 * row + 3] = row == 3 ? 1.0f : 0.0f;
    }
    memcpy(g_mock_world + TFH_WORLD_RENDER_POSE, wp, 16 * sizeof(float));
    memcpy(g_orig_seen_cam_pose, g_u_cam.local_poses[0], sizeof(g_orig_seen_cam_pose));
}
static void MockSetLocalPose(uint32_t ref, int32_t node, const float pose[16])
{
    if (node == 0) {
        g_set_pose_calls++;
        memcpy(g_last_pose, pose, sizeof(g_last_pose));
        if (g_mutate_cam_in_place) {
            if (ref == g_u_cam.ref) {
                memcpy(g_u_cam.local_poses[0], pose, sizeof(g_last_pose));
            } else if (ref == g_u_drop_cam.ref && g_u_drop_cam.ref != 0u) {
                memcpy(g_u_drop_cam.local_poses[0], pose, sizeof(g_last_pose));
            }
        }
    }
}
static void MockUpdateUnit(uintptr_t world, uintptr_t unit) { (void)world; (void)unit; g_update_unit_calls++; }
static uintptr_t MockLookupUnit(uint32_t ref)
{
    if (ref == g_u_cam.ref) return (uintptr_t)&g_u_cam;
    if (ref != 0u && ref == g_u_drop_cam.ref) return (uintptr_t)&g_u_drop_cam;
    if (ref == g_u_avatar.ref) return (uintptr_t)&g_u_avatar;
    if (ref == g_u_walker.ref) return (uintptr_t)&g_u_walker;
    return 0u;
}
static uintptr_t MockMainWorld(void) { return (uintptr_t)g_mock_world; }
static int end_in_raycast;
static int g_ray_plane_mode = 0; /* 0 = legacy g_ray_hit, 1 = plane intersection (wall_y / ceil_z) */
static int g_ray_has_wall_y = 0;
static float g_ray_wall_y = 0.0f;
static int g_ray_has_ceil_z = 0;
static float g_ray_ceil_z = 0.0f;

static int MockRaycast(uint32_t q, const float from[3], const float dir[3], float len, int z, float res[16], int cl)
{
    (void)z; (void)cl;
    if (end_in_raycast) {
        end_in_raycast = 0;
        TfhOnMissionEnd(g_mod, NULL, NULL);
        return 0;
    }
    if (g_corrupt_env_in_raycast) {
        SetLastError(0xDEADBEEFu);
        _mm_setcsr(_mm_getcsr() ^ 0x8000u);
    }
    if (q != TFH_RAYCAST_QUERY_ID) return 0;
    if (g_ray_plane_mode) {
        float best_t = len + 1.0f;
        int hit = 0;
        if (g_ray_has_wall_y && fabsf(dir[1]) > 1e-4f) {
            float t = (g_ray_wall_y - from[1]) / dir[1];
            if (t >= 0.0f && t <= len && t < best_t) {
                best_t = t;
                hit = 1;
            }
        }
        if (g_ray_has_ceil_z && fabsf(dir[2]) > 1e-4f) {
            float t = (g_ray_ceil_z - from[2]) / dir[2];
            if (t >= 0.0f && t <= len && t < best_t) {
                best_t = t;
                hit = 1;
            }
        }
        if (!hit) return 0;
        res[0] = from[0] + dir[0] * best_t;
        res[1] = from[1] + dir[1] * best_t;
        res[2] = from[2] + dir[2] * best_t;
        return 1;
    }
    if (!g_ray_hit) return 0;
    res[0] = g_ray_hit_pt.x;
    res[1] = g_ray_hit_pt.y;
    res[2] = g_ray_hit_pt.z;
    return 1;
}

/* Mock HfDraw counters, palette trackers, & geometric 96-unit center deadzone verifier */
static int g_deadzone_watch_active = 0;
static float g_deadzone_cx = 960.0f;
static float g_deadzone_cy = 540.0f;

static struct {
    uint32_t rects;
    uint32_t lines;
    uint32_t polygons;
    uint32_t circles;
    uint32_t texts;
    uint32_t clips_pushed;
    uint32_t clips_popped;
    uint32_t seen_imperial_emerald;
    uint32_t seen_imperial_amber;
    uint32_t seen_republic_cyan;
    uint32_t deadzone_violations;
    HfColour last_text_colour;
    char seen_texts[64][96];
} g_draw_stats;

static void RecordDrawColour(HfColour c)
{
    uint8_t a = (uint8_t)((c >> 24) & 0xFFu);
    if (a == 0u) return;
    uint8_t r = (uint8_t)(c & 0xFFu);
    uint8_t g = (uint8_t)((c >> 8) & 0xFFu);
    uint8_t b = (uint8_t)((c >> 16) & 0xFFu);
    if (r == 72u && g == 238u && b == 136u) g_draw_stats.seen_imperial_emerald++;
    if (r == 255u && g == 184u && b == 48u) g_draw_stats.seen_imperial_amber++;
    if (r == 76u && g == 216u && b == 255u) g_draw_stats.seen_republic_cyan++;
}

static int ClipTest1D(float p, float q, float* t0, float* t1)
{
    if (fabsf(p) < 1e-6f) return q >= 0.0f;
    float r = q / p;
    if (p < 0.0f) {
        if (r > *t1) return 0;
        if (r > *t0) *t0 = r;
    } else {
        if (r < *t0) return 0;
        if (r < *t1) *t1 = r;
    }
    return 1;
}

static int SegmentHitsCenter96Deadzone(float ax, float ay, float bx, float by)
{
    const float x0 = g_deadzone_cx - 47.99f, x1 = g_deadzone_cx + 47.99f;
    const float y0 = g_deadzone_cy - 47.99f, y1 = g_deadzone_cy + 47.99f;
    float t0 = 0.0f, t1 = 1.0f;
    float dx = bx - ax, dy = by - ay;
    return ClipTest1D(-dx, ax - x0, &t0, &t1) &&
           ClipTest1D( dx, x1 - ax, &t0, &t1) &&
           ClipTest1D(-dy, ay - y0, &t0, &t1) &&
           ClipTest1D( dy, y1 - ay, &t0, &t1) &&
           t0 <= t1;
}

static int RectHitsCenter96Deadzone(float rx0, float ry0, float rx1, float ry1)
{
    float minx = fminf(rx0, rx1), maxx = fmaxf(rx0, rx1);
    float miny = fminf(ry0, ry1), maxy = fmaxf(ry0, ry1);
    return maxx > (g_deadzone_cx - 47.99f) && minx < (g_deadzone_cx + 47.99f) &&
           maxy > (g_deadzone_cy - 47.99f) && miny < (g_deadzone_cy + 47.99f);
}

static void DrawRect(float x0, float y0, float x1, float y1, HfColour f, HfColour o, float t)
{
    (void)t;
    RecordDrawColour(f);
    RecordDrawColour(o);
    if (g_deadzone_watch_active && RectHitsCenter96Deadzone(x0, y0, x1, y1)) {
        g_draw_stats.deadzone_violations++;
    }
    g_draw_stats.rects++;
}
static void DrawLines(const HfPoint* pts, uint32_t cnt, HfColour c, float t, int cl)
{
    (void)t;
    RecordDrawColour(c);
    if (g_deadzone_watch_active && pts && cnt >= 2u) {
        for (uint32_t i = 0u; i + 1u < cnt; i++) {
            if (SegmentHitsCenter96Deadzone(pts[i].x, pts[i].y, pts[i + 1u].x, pts[i + 1u].y)) {
                g_draw_stats.deadzone_violations++;
            }
        }
        if (cl && cnt > 2u && SegmentHitsCenter96Deadzone(pts[cnt - 1u].x, pts[cnt - 1u].y, pts[0].x, pts[0].y)) {
            g_draw_stats.deadzone_violations++;
        }
    }
    g_draw_stats.lines++;
}
static void DrawPolygon(const HfPoint* pts, uint32_t cnt, HfColour f)
{
    RecordDrawColour(f);
    if (g_deadzone_watch_active && pts && cnt >= 3u) {
        int inside = 0;
        for (uint32_t i = 0u, j = cnt - 1u; i < cnt; j = i++) {
            if (SegmentHitsCenter96Deadzone(pts[j].x, pts[j].y, pts[i].x, pts[i].y)) {
                g_draw_stats.deadzone_violations++;
            }
            if (((pts[i].y > g_deadzone_cy) != (pts[j].y > g_deadzone_cy)) &&
                (g_deadzone_cx < (pts[j].x - pts[i].x) * (g_deadzone_cy - pts[i].y) / (pts[j].y - pts[i].y) + pts[i].x)) {
                inside = !inside;
            }
        }
        if (inside) g_draw_stats.deadzone_violations++;
    }
    g_draw_stats.polygons++;
}
static void DrawCircle(float x, float y, float r, HfColour f, HfColour o, float t)
{
    (void)t;
    RecordDrawColour(f);
    RecordDrawColour(o);
    if (g_deadzone_watch_active) {
        float qx = tfh_clampf(x, g_deadzone_cx - 47.99f, g_deadzone_cx + 47.99f, x);
        float qy = tfh_clampf(y, g_deadzone_cy - 47.99f, g_deadzone_cy + 47.99f, y);
        float dx = x - qx, dy = y - qy;
        if (dx * dx + dy * dy < r * r) g_draw_stats.deadzone_violations++;
    }
    g_draw_stats.circles++;
}
static float DrawTextFn(float x, float y, const char* utf8, float sz, uint32_t face, uint32_t align, HfColour col)
{
    (void)face;
    RecordDrawColour(col);
    float tw = utf8 ? (float)strlen(utf8) * 8.0f : 0.0f;
    if (g_deadzone_watch_active && utf8 && *utf8) {
        float tx0 = (align == HF_ALIGN_CENTRE) ? (x - tw * 0.5f) : ((align == HF_ALIGN_RIGHT) ? (x - tw) : x);
        float tx1 = tx0 + tw;
        if (RectHitsCenter96Deadzone(tx0, y - sz * 0.55f, tx1, y + sz * 0.55f)) {
            g_draw_stats.deadzone_violations++;
        }
    }
    if (utf8) {
        snprintf(g_draw_stats.seen_texts[g_draw_stats.texts % 64u], 96u, "%s", utf8);
    }
    g_draw_stats.texts++;
    g_draw_stats.last_text_colour = col;
    return tw;
}
static float DrawTextWidth(const char* utf8, float sz, uint32_t face)
{
    (void)sz; (void)face;
    return utf8 ? (float)strlen(utf8) * 8.0f : 0.0f;
}
static void DrawClipPush(float x0, float y0, float x1, float y1)
{
    (void)x0; (void)y0; (void)x1; (void)y1;
    g_draw_stats.clips_pushed++;
}
static void DrawClipPop(void) { g_draw_stats.clips_popped++; }

static int SeenDrawText(const char* needle)
{
    uint32_t lim = g_draw_stats.texts < 64u ? g_draw_stats.texts : 64u;
    for (uint32_t i = 0u; i < lim; i++) {
        if (strstr(g_draw_stats.seen_texts[i], needle) != NULL) return 1;
    }
    return 0;
}

static void InitMapHeader(uint8_t* mgr, uint32_t at, uint8_t* tbl, uint32_t cap, uint32_t empty)
{
    uint64_t ptr = (uint64_t)(uintptr_t)tbl;
    uint32_t mult = 2654435761u;
    for (uint32_t i = 0u; i < cap; i++) {
        uint32_t inv = 0xFFFFFFFFu;
        memcpy(tbl + i * 8u + 0u, &empty, 4u);
        memcpy(tbl + i * 8u + 4u, &inv, 4u);
    }
    memcpy(mgr + at + 0u, &ptr, 8u);
    memcpy(mgr + at + 8u, &cap, 4u);
    memcpy(mgr + at + 12u, &empty, 4u);
    memcpy(mgr + at + 16u, &mult, 4u);
}

static void InsertMapKey(uint8_t* tbl, uint32_t cap, uint32_t empty, uint32_t key, uint32_t val)
{
    uint32_t mult = 2654435761u;
    for (uint32_t i = 0u; i < cap; i++) {
        uint32_t s = (i + mult * key) & (cap - 1u);
        uint32_t cur = 0u;
        memcpy(&cur, tbl + s * 8u, 4u);
        if (cur == empty || cur == key) {
            memcpy(tbl + s * 8u + 0u, &key, 4u);
            memcpy(tbl + s * 8u + 4u, &val, 4u);
            return;
        }
    }
}

static void InitWorldPose(float m[16], float x, float y, float z)
{
    memset(m, 0, 64u);
    m[0] = 1.0f; m[5] = 1.0f; m[10] = 1.0f;
    m[12] = x; m[13] = y; m[14] = z; m[15] = 1.0f;
}

static void InitLocalPosePlusY(float p[16], float x, float y, float z)
{
    memset(p, 0, 64u);
    p[0] = 1.0f; p[4] = 1.0f; p[8] = 1.0f;
    p[9] = x; p[10] = y; p[11] = z;
    p[12] = 1.0f; p[13] = 1.0f; p[14] = 1.0f;
}

static void InitMockUnitObj(MockUnit* u, uint32_t ref, uint64_t res, uint32_t nodes, int cams)
{
    memset(u, 0, sizeof(*u));
    u->vtable = (uintptr_t)(g_mock_exe + TFH_EXE_UNIT_VTABLE);
    u->ref = ref;
    u->res_storage = res;
    u->res_ptr = (uintptr_t)&u->res_storage;
    u->cam_count = cams;
    u->cam.vertical_fov = 0.96f;
    u->graph.node_count = nodes;
    u->graph.local_poses = (uintptr_t)u->local_poses;
    u->graph.world_poses = (uintptr_t)u->world_poses;
    u->graph.node_names = (uintptr_t)u->node_names;
    for (uint32_t i = 0u; i < nodes && i < 200u; i++) {
        InitWorldPose(u->world_poses[i], 0.0f, 0.0f, 0.0f);
    }
    InitLocalPosePlusY(u->local_poses[0], 0.0f, 0.0f, 0.0f);
}

static HfApi g_api;
static struct { const HfApi* api; } g_mod_obj;

static void ResetHarness(uint64_t walker_res, uint32_t walker_nodes, float pelvis_z)
{
    memset(g_mock_exe, 0, sizeof(g_mock_exe));
    memset(g_mock_game, 0, 0x2000u);
    memset(g_mock_phys_api, 0, sizeof(g_mock_phys_api));
    uintptr_t fn_g = (uintptr_t)MockVtblGraph;
    uintptr_t fn_cc = (uintptr_t)MockVtblCamCount;
    uintptr_t fn_c = (uintptr_t)MockVtblCamera;
    memcpy(g_mock_exe + TFH_EXE_UNIT_VTABLE + TFH_UNIT_VTABLE_GRAPH, &fn_g, 8u);
    memcpy(g_mock_exe + TFH_EXE_UNIT_VTABLE + TFH_UNIT_VTABLE_CAM_COUNT, &fn_cc, 8u);
    memcpy(g_mock_exe + TFH_EXE_UNIT_VTABLE + TFH_UNIT_VTABLE_CAMERA, &fn_c, 8u);

    /* Populate real 20-byte-stride Havok raycast query table (+0x5C for row 4) & physics slot (+0x68). */
    uintptr_t phys_ptr = (uintptr_t)g_mock_phys_api;
    uintptr_t ray_slot = (uintptr_t)(g_mock_exe + TFH_EXE_PHYSICS_RAYCAST);
    uint32_t ray_hash = TFH_RAYCAST_QUERY_HASH;
    memcpy(g_mock_game + TFH_GAME_PHYSICS_GLOBAL, &phys_ptr, sizeof(phys_ptr));
    memcpy(g_mock_phys_api + TFH_PHYSICS_RAYCAST_SLOT, &ray_slot, sizeof(ray_slot));
    memcpy(g_mock_exe + TFH_EXE_RAYCAST_QUERIES + TFH_RAYCAST_QUERY_ROW * 20u + 12u, &ray_hash, sizeof(ray_hash));

    memset(&g_api, 0, sizeof(g_api));
    g_api.version = 20;
    g_api.size = sizeof(HfApi);
    g_api.log = MockLog;
    g_api.build_id = MockBuildId;
    g_api.read = MockRead;
    g_api.read_code = MockRead;
    g_api.code_matches = MockCodeMatches;
    g_api.hook_ex = MockHookEx;
    g_api.unhook = MockUnhook;
    g_api.on = MockOn;
    g_api.subscribe = MockSubscribe;
    g_api.on_game_thread = MockOnGameThread;
    g_api.game_state = MockGameState;
    g_api.browse_state = MockBrowseState;
    g_api.global = MockGlobal;
    g_api.function = MockFunction;
    g_api.add_screen = MockAddScreen;
    g_api.screen_show = MockScreenShow;
    g_mod_obj.api = &g_api;

    g_mock_state = HF_STATE_MISSION;
    g_mock_browse_cam = HF_BROWSE_CAMERA_IDLE;
    g_screen_add_calls = 0;
    g_screen_open_state = 0;
    g_screen_show_calls = 0;
    g_set_pose_calls = 0;
    g_update_unit_calls = 0;
    g_mutate_cam_in_place = 1;
    g_ray_hit = 0;
    g_ray_plane_mode = 0;
    g_ray_has_wall_y = 0;
    g_ray_has_ceil_z = 0;
    g_deadzone_watch_active = 0;
    g_corrupt_env_in_raycast = 0;
    g_testSimulatedVkDown = 0u;
    g_unhook_calls = 0;
    g_last_unhook_target = 0u;
    memset(g_orig_seen_cam_pose, 0, sizeof(g_orig_seen_cam_pose));

    memset(&g_u_drop_cam, 0, sizeof(g_u_drop_cam));
    InitMockUnitObj(&g_u_cam, 0x500001u, 0x1111ULL, 1u, 1);
    InitLocalPosePlusY(g_u_cam.local_poses[0], 0.0f, -4.5f, 3.8f);
    InitWorldPose(g_u_cam.world_poses[0], 0.0f, -4.5f, 3.8f);
    InitWorldPose((float*)(g_mock_world + TFH_WORLD_RENDER_POSE), 0.0f, -4.5f, 3.8f);

    InitMockUnitObj(&g_u_avatar, 0x500002u, TFH_RES_HELLDIVER_AVATAR, 107u, 0);
    InitMockUnitObj(&g_u_walker, 0x500003u, walker_res, walker_nodes, 0);
    unsigned pelvis_node = walker_nodes == 198u ? 13u : 12u;
    g_u_walker.node_names[pelvis_node] = TFH_NODE_HASH_WALKER_PELVIS;
    InitWorldPose(g_u_walker.world_poses[0], 0.0f, 2.0f, 0.0f);
    InitWorldPose(g_u_walker.world_poses[pelvis_node], 0.0f, 2.0f, pelvis_z);

    g_mock_units[0] = (uintptr_t)&g_u_cam;
    g_mock_units[1] = (uintptr_t)&g_u_avatar;
    g_mock_units[2] = (uintptr_t)&g_u_walker;
    g_mock_unit_cnt = 3u;
    uintptr_t uarr = (uintptr_t)g_mock_units;
    memcpy(g_mock_world + TFH_WORLD_UNITS_COUNT, &g_mock_unit_cnt, 4u);
    memcpy(g_mock_world + TFH_WORLD_UNITS_ARRAY, &uarr, 8u);

    /* Populate game globals */
    memset(g_mock_lu, 0, sizeof(g_mock_lu));
    memset(g_mock_pm, 0, sizeof(g_mock_pm));
    memset(g_mock_em, 0, sizeof(g_mock_em));
    memset(g_mock_hm, 0, sizeof(g_mock_hm));
    memset(g_mock_hm_recs, 0, sizeof(g_mock_hm_recs));
    memset(g_mock_hm_ext, 0, sizeof(g_mock_hm_ext));
    memset(g_mock_mm, 0, sizeof(g_mock_mm));
    memset(g_mock_mm_recs, 0, sizeof(g_mock_mm_recs));
    memset(g_mock_mounts, 0, sizeof(g_mock_mounts));
    memset(g_mock_mounts_recs, 0, sizeof(g_mock_mounts_recs));

    g_cell_local_user = (uintptr_t)g_mock_lu;
    g_cell_player_mgr = (uintptr_t)g_mock_pm;
    g_cell_entity_mgr = (uintptr_t)g_mock_em;
    g_cell_health_mgr = (uintptr_t)g_mock_hm;
    g_cell_motion_mgr = (uintptr_t)g_mock_mm;
    g_cell_mount_mgr = (uintptr_t)g_mock_mounts;
    g_cell_weapon_mgr = (uintptr_t)g_mock_wmgr;

    uint64_t peer = 0xAABBCCDDEEFF0011ULL;
    uint32_t pcnt = 2u, life = TFH_PLAYER_LIFE_SPAWNED, net = 0x33u;
    memcpy(g_mock_lu + TFH_LOCALUSER_PEER_OFFSET, &peer, 8u);
    memcpy(g_mock_pm + TFH_PLAYERS_COUNT_OFFSET, &pcnt, 4u);
    memcpy(g_mock_pm + TFH_PLAYERS_PEER_OFFSET + 1u * TFH_PLAYERS_SLOT_STRIDE, &peer, 8u);
    memcpy(g_mock_pm + TFH_PLAYERS_LIFE_OFFSET + 1u * TFH_PLAYERS_SLOT_STRIDE, &life, 4u);
    memcpy(g_mock_pm + TFH_PLAYERS_NET_OFFSET + 1u * TFH_PLAYERS_NET_STRIDE, &net, 4u);

    InitMapHeader(g_mock_em, TFH_EM_NETWORK_MAP, g_mock_em_net_tbl, 32u, TFH_NET_ID_NONE);
    InitMapHeader(g_mock_em, TFH_EM_ENTITY_MAP, g_mock_em_ent_tbl, 32u, 0xFFFFFFFFu);

    TfhEntityDescriptor d_av = {TFH_RES_HELLDIVER_AVATAR, 0x1001u, g_u_avatar.ref, net, 1u};
    TfhEntityDescriptor d_wk = {walker_res, 0x2002u, g_u_walker.ref, 0x44u, 1u};
    memcpy(g_mock_em + TFH_EM_DESCRIPTORS + 1u * TFH_EM_DESC_STRIDE, &d_av, sizeof(d_av));
    memcpy(g_mock_em + TFH_EM_DESCRIPTORS + 2u * TFH_EM_DESC_STRIDE, &d_wk, sizeof(d_wk));
    InsertMapKey(g_mock_em_net_tbl, 32u, TFH_NET_ID_NONE, net, 1u);
    InsertMapKey(g_mock_em_ent_tbl, 32u, 0xFFFFFFFFu, 0x1001u, 1u);
    InsertMapKey(g_mock_em_ent_tbl, 32u, 0xFFFFFFFFu, 0x2002u, 2u);

    /* HealthManager: avatar (idx 0: 125/125), walker (idx 1: 1350/1500) */
    uint32_t hm_cnt = 2u;
    uintptr_t hm_rptr = (uintptr_t)g_mock_hm_recs, hm_eptr = (uintptr_t)g_mock_hm_ext;
    memcpy(g_mock_hm + TFH_HM_COUNT_OFFSET, &hm_cnt, 4u);
    memcpy(g_mock_hm + TFH_HM_RECORDS_PTR, &hm_rptr, 8u);
    memcpy(g_mock_hm + TFH_HM_EXT_PTR, &hm_eptr, 8u);
    InitMapHeader(g_mock_hm, TFH_HM_ENTITY_MAP, g_mock_hm_tbl, 32u, 0xFFFFFFFFu);
    InsertMapKey(g_mock_hm_tbl, 32u, 0xFFFFFFFFu, 0x1001u, 0u);
    InsertMapKey(g_mock_hm_tbl, 32u, 0xFFFFFFFFu, 0x2002u, 1u);
    int32_t av_hp = 125, wk_hp = 1350, wk_max = 1500;
    memcpy(g_mock_hm_recs + 0u * TFH_HM_RECORD_STRIDE + TFH_HM_HEALTH_OFFSET, &av_hp, 4u);
    memcpy(g_mock_hm_recs + 1u * TFH_HM_RECORD_STRIDE + TFH_HM_HEALTH_OFFSET, &wk_hp, 4u);
    memcpy(g_mock_hm_ext + 1u * TFH_HM_EXT_STRIDE + TFH_HM_HEALTH_OFFSET, &wk_max, 4u);

    /* MotionManager: walker velocity (3.0, 4.0, 0.0) -> 5.0 m/s */
    uint32_t mm_cnt = 2u;
    uintptr_t mm_rptr = (uintptr_t)g_mock_mm_recs;
    memcpy(g_mock_mm + TFH_MM_COUNT_OFFSET, &mm_cnt, 4u);
    memcpy(g_mock_mm + TFH_MM_RECORDS_PTR, &mm_rptr, 8u);
    InitMapHeader(g_mock_mm, TFH_MM_ENTITY_MAP, g_mock_mm_tbl, 32u, 0xFFFFFFFFu);
    InsertMapKey(g_mock_mm_tbl, 32u, 0xFFFFFFFFu, 0x2002u, 1u);
    float wk_vel[3] = {3.0f, 4.0f, 0.0f};
    memcpy(g_mock_mm_recs + 1u * TFH_MM_RECORD_STRIDE, wk_vel, sizeof(wk_vel));

    /* MountManager: walker mounts 0x9001 (14/14 rockets) and 0x9002 (750/1000 gatling) */
    uintptr_t mnt_rptr = (uintptr_t)g_mock_mounts_recs;
    memcpy(g_mock_mounts + TFH_MOUNT_RECORDS_PTR, &mnt_rptr, 8u);
    InitMapHeader(g_mock_mounts, TFH_MOUNT_ENTITY_MAP, g_mock_mounts_tbl, 32u, 0xFFFFFFFFu);
    InsertMapKey(g_mock_mounts_tbl, 32u, 0xFFFFFFFFu, 0x2002u, 0u);
    g_mock_mounts_recs[0][0] = 0x9001u;
    g_mock_mounts_recs[0][1] = 0x9002u;

    if (hellforge_mod_init(&g_api, (HfMod*)&g_mod_obj) != 0) abort();
    tfh_test_bind_engine(
        (uintptr_t)g_mock_exe,
        (uintptr_t)g_mock_game,
        MockOrigStep,
        MockSetLocalPose,
        MockUpdateUnit,
        MockLookupUnit,
        MockMainWorld,
        MockRaycast,
        0); /* Exercise real TfhEnsureRaycastReady() 20-byte stride validation from unchecked state 0! */

    HfSpawnEvent sp = {{sizeof(sp), HF_ON_SPAWN, 1}, 0x2002u, 0x44u, walker_res, 1u};
    if (g_ev_spawn) g_ev_spawn((HfMod*)&g_mod_obj, &sp, NULL);
}

static void TestOptionsAndAngles(const char* temp_dir)
{
    TfhOptions o;
    tfh_options_defaults(&o);
    CHECK(o.enabled == 1 && o.hud_enabled == 1 && o.enable_on_atst == 1, "default 0.2.0 flags enable AT-ST visor");
    CHECK(o.dual_view_vk == 0x76u, "default dual_view_vk is F7 (0x76), avoiding F8 editor");
    CHECK_NEAR(o.fp_forward_offset, 2.35f, 1e-5f, "default AT-TE fp_forward_offset");
    CHECK_NEAR(o.fp_up_offset, 2.85f, 1e-5f, "default AT-TE fp_up_offset");
    CHECK_NEAR(o.atst_fp_forward_offset, 2.10f, 1e-5f, "default 2.28x AT-ST atst_fp_forward_offset");
    CHECK_NEAR(o.atst_fp_up_offset, 7.85f, 1e-5f, "default 2.28x AT-ST atst_fp_up_offset");

    const char* txt =
        "\xEF\xBB\xBF[general]\r\n"
        "hud_opacity = 0.05 ; clamp to 0.15\n"
        "enable_on_atst = false\n"
        "[camera]\n"
        "dual_view_vk = 0x77 ; F8 must be rejected to protect HellForge live editor!\n"
        "fp_forward_offset = 2.60\n"
        "fp_up_offset = 3.10\n"
        "atst_fp_forward_offset = 2.25\n"
        "atst_fp_up_offset = 19.00 ; clamp to 12.00\n";
    tfh_options_parse_text(&o, txt);
    CHECK(o.enable_on_atst == 0, "parsed enable_on_atst = false opt-out");
    CHECK_NEAR(o.hud_opacity, 0.15f, 1e-5f, "clamped min hud_opacity");
    CHECK(o.dual_view_vk == 0x76u, "VK_F8 (0x77) collision refused, keeping safe 0x76");
    CHECK_NEAR(o.fp_forward_offset, 2.60f, 1e-5f, "parsed fp_forward_offset");
    CHECK_NEAR(o.fp_up_offset, 3.10f, 1e-5f, "parsed fp_up_offset");
    CHECK_NEAR(o.atst_fp_forward_offset, 2.25f, 1e-5f, "parsed atst_fp_forward_offset");
    CHECK_NEAR(o.atst_fp_up_offset, 12.00f, 1e-5f, "clamped max atst_fp_up_offset to 12.00m");

    if (temp_dir && *temp_dir) {
        char p[512];
        snprintf(p, sizeof(p), "%s\\opts.ini", temp_dir);
        FILE* f = fopen(p, "wb");
        if (f) {
            fwrite(txt, 1, strlen(txt), f);
            fclose(f);
            TfhOptions loaded;
            CHECK(tfh_options_load_file(&loaded, p) == 1, "loaded options file");
            CHECK(loaded.enable_on_atst == 0, "file enable_on_atst opt-out");
            CHECK_NEAR(loaded.fp_up_offset, 3.10f, 1e-5f, "file fp_up_offset");
            CHECK_NEAR(loaded.atst_fp_forward_offset, 2.25f, 1e-5f, "file atst_fp_forward_offset");
        }
    }

    /* Verify the shipped options.ini file in the mod root matches 0.2.0 defaults. */
    TfhOptions shipped;
    if (tfh_options_load_file(&shipped, "options.ini") || tfh_options_load_file(&shipped, "..\\options.ini")) {
        CHECK(shipped.enabled == 1 && shipped.hud_enabled == 1 && shipped.enable_on_atst == 1,
              "shipped options.ini enables AT-ST visor by default");
        CHECK_NEAR(shipped.atst_fp_forward_offset, 2.10f, 1e-5f, "shipped options.ini atst_fp_forward_offset");
        CHECK_NEAR(shipped.atst_fp_up_offset, 7.85f, 1e-5f, "shipped options.ini atst_fp_up_offset");
    }

    float hdg = 0.0f, pch = 0.0f;
    tfh_angles_from_forward(tfh_v3(0.0f, 1.0f, 0.0f), &hdg, &pch);
    CHECK_NEAR(hdg, 0.0f, 1e-3f, "North (+Y) == 0 deg");
    CHECK_NEAR(pch, 0.0f, 1e-3f, "level pitch == 0 deg");
    tfh_angles_from_forward(tfh_v3(1.0f, 0.0f, 0.0f), &hdg, &pch);
    CHECK_NEAR(hdg, 90.0f, 1e-3f, "East (+X) == 90 deg");
    tfh_angles_from_forward(tfh_v3(-1.0f, 0.0f, 0.0f), &hdg, &pch);
    CHECK_NEAR(hdg, 270.0f, 1e-3f, "West (-X) == 270 deg");
    CHECK_NEAR(tfh_wrap_delta_deg(10.0f, 350.0f), 20.0f, 1e-3f, "wrap +20 deg across 0/360");
    CHECK_NEAR(tfh_wrap_delta_deg(350.0f, 10.0f), -20.0f, 1e-3f, "wrap -20 deg across 0/360");
}

static void TestHudAppearsBeforeCameraDiscovery(void)
{
    ResetHarness(kTfhWalkerResources[0], 198u, 2.06f);
    g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
    g_u_cam.cam_count = 0;
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
    TfhStepDetour(NULL);
    TfhPoseTelemetry pt;
    TfhSnapshotAllTelemetry(NULL, &pt);
    CHECK(g_screen_open_state == 1 && pt.mounted && !pt.optics_ready,
          "boarding HUD opens while render camera scan is still pending");
    CHECK(g_set_pose_calls == 0, "pending optics never write a camera pose");
    HfDraw draw = {0};
    draw.size = sizeof draw; draw.width = 1920; draw.height = 1080;
    draw.rect = DrawRect; draw.lines = DrawLines; draw.polygon = DrawPolygon;
    draw.circle = DrawCircle; draw.text = DrawTextFn;
    HfInput input = {0}; input.size = sizeof input;
    g_opts.hud_opacity = 0.5f;
    memset(&g_draw_stats, 0, sizeof g_draw_stats);
    CHECK(g_registered_screen.draw(NULL, &draw, &input, 0.075f) == 1 &&
          SeenDrawText("WALKER LINK ACTIVE // OPTICS SYNC") && g_draw_stats.texts == 1u,
          "pending optics renders actual sync text without invented compass telemetry");
    CHECK((g_draw_stats.last_text_colour >> 24) >= 57u && (g_draw_stats.last_text_colour >> 24) <= 58u,
          "pending text alpha respects half opacity and half boot progress");
    g_opts.hud_toggle_vk = 0x78u;
    g_testSimulatedVkDown = 0x78u;
    TfhStepDetour(NULL);
    CHECK(g_screen_open_state == 0 && g_cam.hud_hidden && g_set_pose_calls == 0,
          "HUD can be hidden during pending optics without writing camera pose");
    TfhStepDetour(NULL);
    CHECK(g_cam.hud_hidden, "holding visibility key never toggles repeatedly");
    g_testSimulatedVkDown = 0u; TfhStepDetour(NULL);
    g_testSimulatedVkDown = 0x78u; TfhStepDetour(NULL);
    CHECK(g_screen_open_state == 1 && !g_cam.hud_hidden, "second visibility key press restores pending HUD");
    g_testSimulatedVkDown = 0x76u;
    TfhStepDetour(NULL);
    CHECK(!g_cam.mounted_prev && !g_cam.first_person && g_set_pose_calls == 0,
          "pending F7 never initializes or writes an unqualified camera");
    g_testSimulatedVkDown = 0u;
    g_u_cam.cam_count = 1;
    TfhStepDetour(NULL);
    TfhSnapshotAllTelemetry(NULL, &pt);
    CHECK(pt.optics_ready, "real camera discovery replaces pending optics telemetry");
    CHECK(!g_cam.first_person, "camera discovery preserves default initial third-person mode after released pending F7");
    g_u_avatar.graph.link_parent = 0u;
    TfhStepDetour(NULL);
    CHECK(g_screen_open_state == 0, "early-open HUD closes on disembark");
}

static void TestDismountBeforeOptics(void)
{
    int cleared = 0, released = 0, reboarded = 0;
    for (int mode = 0; mode < 3; ++mode) {
        ResetHarness(kTfhWalkerResources[mode], 198u, 2.06f);
        g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
        g_u_cam.cam_count = 0;
        if (mode == 1) g_opts.hud_enabled = 0;
        else {
            if (mode == 2) g_opts.enable_on_atst = 0;
            g_opts.hud_toggle_vk = 0x78u;
            g_testSimulatedVkDown = 0x78u;
        }
        g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
        TfhStepDetour(NULL);
        g_testSimulatedVkDown = 0u;
        TfhPoseTelemetry pt;
        TfhGameTelemetry gt;
        TfhSnapshotAllTelemetry(NULL, &pt);
        CHECK(pt.mounted && !pt.optics_ready && !g_screen_open_state && g_activeWalkerEntity,
              "hidden or disabled pending optics still publish the linked walker");
        if (mode == 0) g_u_avatar.graph.link_parent = 0u;
        if (mode == 1) g_u_avatar.graph.link_parent = g_u_cam.graph.world_poses;
        if (mode == 2) g_u_walker.graph.node_count = TFH_ATST_S2C_NODES;
        TfhStepDetour(NULL);
        TfhSnapshotAllTelemetry(NULL, &pt);
        if (!pt.mounted && !g_activeWalkerEntity && !g_fpCameraActive && !g_set_pose_calls) cleared++;
        g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
        TfhSnapshotAllTelemetry(&gt, NULL);
        if (!gt.walker_entity && !gt.walker_ref && !gt.hull_max_hp) released++;
        g_u_walker.graph.node_count = 198u;
        g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
        g_u_cam.cam_count = 1;
        TfhStepDetour(NULL);
        TfhSnapshotAllTelemetry(NULL, &pt);
        if (pt.mounted && pt.optics_ready && !g_screen_open_state && g_activeWalkerEntity) reboarded++;
    }
    printf("Hidden pending dismounts: %d/3 released immediately, %d/3 stopped telemetry on next tick\n", cleared, released);
    CHECK(reboarded == 3, "reboarding recovers optics and preserves a hidden or disabled HUD");
    CHECK(cleared == 3 && released == 3, "pending optics must stop tracking the departed walker");
}

static void TestAtteHudLifecycleTelemetryAndAtstGate(void)
{
    /* Verify all 4 walker resource IDs activate cleanly on 198-node AT-TE */
    for (size_t w = 0u; w < 4u; w++) {
        ResetHarness(kTfhWalkerResources[w], 198u, 2.06f);
        CHECK(g_screen_add_calls == 1 && g_registered_screen.flags == 0u && g_registered_screen.key == 0u,
              "registered non-modal screen with key=0");

        /* On foot -> HUD stays closed */
        g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
        TfhStepDetour(NULL);
        CHECK(g_screen_open_state == 0, "HUD stays closed while Helldiver is on foot");

        /* Board AT-TE -> HUD opens automatically */
        g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
        TfhStepDetour(NULL);
        g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL); /* Populates walker HP, velocity & mount ammo */
        CHECK(g_screen_open_state == 1, "HUD opens automatically on boarding 198-node AT-TE");
    }

    /* Exercise HfScreen.draw across boot sequence & steady state on 16:9 and 21:9 */
    HfDraw draw;
    memset(&draw, 0, sizeof(draw));
    draw.size = sizeof(draw);
    draw.width = 1920.0f;
    draw.height = 1080.0f;
    draw.pixels = 1.0f;
    draw.rect = DrawRect;
    draw.lines = DrawLines;
    draw.polygon = DrawPolygon;
    draw.circle = DrawCircle;
    draw.text = DrawTextFn;
    draw.text_width = DrawTextWidth;
    draw.clip_push = DrawClipPush;
    draw.clip_pop = DrawClipPop;

    HfInput in;
    memset(&in, 0, sizeof(in));
    in.size = sizeof(in);

    memset(&g_draw_stats, 0, sizeof(g_draw_stats));
    CHECK(g_registered_screen.draw(NULL, &draw, &in, 0.10f) == 1, "boot frame draws");
    CHECK(SeenDrawText("ROTHANA HEAVY ENG."), "boot sequence displays Rothana AT-TE OS banner");
    CHECK(g_draw_stats.clips_pushed == g_draw_stats.clips_popped && g_draw_stats.clips_pushed == 1u,
          "balanced clip_push / clip_pop on compass tape");
    CHECK(g_registered_screen.draw(NULL, &draw, &in, 0.10f) == 1 && g_overlay.boot_progress == 1.0f,
          "walker HUD is fully online within 200ms");

    /* Advance past 0.15s boot (6 x 0.10s frames) into full steady-state HUD on 21:9 ultrawide (2520x1080) */
    draw.width = 2520.0f;
    for (int bf = 0; bf < 5; bf++) {
        CHECK(g_registered_screen.draw(NULL, &draw, &in, 0.10f) == 1, "boot ramp frame");
    }
    memset(&g_draw_stats, 0, sizeof(g_draw_stats));
    CHECK(g_registered_screen.draw(NULL, &draw, &in, 0.10f) == 1, "steady-state 21:9 frame draws");
    CHECK(g_draw_stats.polygons >= 6u && g_draw_stats.lines >= 15u && g_draw_stats.rects >= 6u,
          "emitted canopy bezels, 6-leg hexapod schematic, compass & ordnance bars");
    CHECK(SeenDrawText("ARMOR INTEGRITY  90%  [1350 / 1500]"), "rendered exact HealthManager 1350/1500 HP");
    CHECK(SeenDrawText("VEL   05.0 M/S"), "rendered exact MotionManager 5.0 m/s ground speed");
    CHECK(SeenDrawText("14 / 14") && SeenDrawText("750 / 1000"), "rendered both MountManager weapon bays");
    CHECK(SeenDrawText("MOUNT 1") && SeenDrawText("MOUNT 2"), "preserved Republic AT-TE MOUNT 1/2 labels");
    CHECK(SeenDrawText("CHASSIS // AT-TE HEXAPOD") && !SeenDrawText("KUAT DRIVE YARDS"),
          "rendered Republic AT-TE hexapod label without Imperial headers");
    CHECK(g_draw_stats.seen_republic_cyan > 0u && g_draw_stats.seen_imperial_emerald == 0u,
          "198-node AT-TE uses Republic cyan palette without Imperial emerald");

    /* Drop walker HP to 300 / 1500 (20%) -> critical warning banner triggers */
    int32_t crit_hp = 300;
    memcpy(g_mock_hm_recs + 1u * TFH_HM_RECORD_STRIDE + TFH_HM_HEALTH_OFFSET, &crit_hp, 4u);
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
    memset(&g_draw_stats, 0, sizeof(g_draw_stats));
    CHECK(g_registered_screen.draw(NULL, &draw, &in, 0.05f) == 1, "critical hull frame draws");
    CHECK(SeenDrawText("WARNING // HULL CRITICAL"), "critical hull warning activates below 30% HP");

    /* Disembark -> screen_show(0) + smooth 0.20s closing animation to 0 */
    g_u_avatar.graph.link_parent = 0u;
    TfhStepDetour(NULL);
    CHECK(g_screen_open_state == 0, "HUD closes immediately upon disembarking AT-TE");
    in.closing = 1u;
    CHECK(g_registered_screen.draw(NULL, &draw, &in, 0.10f) == 1, "mid-shutdown animation frame returns 1");
    CHECK(g_registered_screen.draw(NULL, &draw, &in, 0.15f) == 0, "completed shutdown animation returns 0");

    /* 0.2.0: 106-node Empire AT-ST walker opens AUTOMATICALLY by default, and skips cleanly when enable_on_atst = false */
    for (size_t w = 0; w < 4; ++w) {
        /* The private render lift does not appear in the shared skeleton. */
        ResetHarness(kTfhWalkerResources[w], TFH_ATST_S2C_NODES, 2.0632844f);
        g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
        g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
        TfhStepDetour(NULL);
        TfhPoseTelemetry atst_pt;
        TfhSnapshotAllTelemetry(NULL, &atst_pt);
        CHECK(g_screen_open_state == 1 && atst_pt.is_atst == 1 && g_set_pose_calls == 0,
              "106-node Empire AT-ST opens Imperial AT-ST Visor by default in 3P");

        g_opts.enable_on_atst = 0;
        TfhStepDetour(NULL);
        CHECK(g_screen_open_state == 0 && !g_fpCameraActive, "106-node Empire AT-ST closes when enable_on_atst = false");

        g_opts.enable_on_atst = 1;
        TfhStepDetour(NULL);
        CHECK(g_screen_open_state == 1, "106-node Empire AT-ST reopens when enable_on_atst = true");
        g_u_avatar.graph.link_parent = 0u;
        TfhStepDetour(NULL);
        CHECK(!g_screen_open_state && !g_fpCameraActive, "AT-ST visor clears on disembark");
    }
}

static void TestPendingOpticsAfterCameraLoss(void)
{
    int pending = 0, preserved = 0;
    for (size_t i = 0; i < 4; ++i) {
        ResetHarness(kTfhWalkerResources[i], 198u, 2.06f);
        g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
        g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
        TfhStepDetour(NULL);
        float base[16];
        memcpy(base, g_u_cam.local_poses[0], sizeof(base));
        g_testSimulatedVkDown = 0x76u;
        TfhStepDetour(NULL);
        g_testSimulatedVkDown = 0u;
        CHECK(g_set_pose_calls == 1 && g_cam.first_person && g_fpCameraActive, "initial canopy");
        g_deny_camera_pose = 1;
        TfhStepDetour(NULL);
        TfhPoseTelemetry pt;
        TfhSnapshotAllTelemetry(NULL, &pt);
        pending += !g_fpCameraActive && pt.mounted && !pt.optics_ready && !pt.first_person;
        CHECK(g_set_pose_calls == 1, "never write an unreadable camera");
        g_deny_camera_pose = 0;
        if (i == 1) {
            /* Rider leaves during the unreadable frame. */
            g_u_avatar.graph.link_parent = 0;
        } else if (i == 2) {
            /* A new native pose belongs to the engine. */
            g_u_avatar.graph.link_parent = 0;
            base[10] += 2.0f;
            memcpy(g_u_cam.local_poses[0], base, sizeof(base));
        } else if (i == 3) {
            /* A new pose array with coincidental matching values is not ours. */
            float replacement[16];
            memcpy(replacement, g_u_cam.local_poses[0], sizeof(replacement));
            g_u_cam.graph.local_poses = (uintptr_t)replacement;
            g_u_avatar.graph.link_parent = 0;
            TfhStepDetour(NULL);
            CHECK(g_set_pose_calls == 1, "a replaced camera buffer is left alone");
            g_u_cam.graph.local_poses = (uintptr_t)g_u_cam.local_poses;
            continue;
        } else {
            /* A readable frame resumes the canopy before the rider toggles out. */
            TfhStepDetour(NULL);
            CHECK(g_fpCameraActive, "canopy recovered");
            g_testSimulatedVkDown = 0x76u;
        }
        TfhStepDetour(NULL);
        g_testSimulatedVkDown = 0u;
        preserved += !g_fpCameraActive && !memcmp(g_u_cam.local_poses[0], base, sizeof(base));
    }
    ResetHarness(kTfhWalkerResources[0], 198u, 2.06f);
    g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
    TfhStepDetour(NULL);
    g_u_cam.local_poses[0][4] = NAN;
    TfhStepDetour(NULL);
    TfhPoseTelemetry pt;
    TfhSnapshotAllTelemetry(NULL, &pt);
    printf("Recovered correct camera after %d/3 interruptions and pending optics on %d/4 failed reads\n", preserved, pending);
    CHECK(preserved == 3, "toggle out, dismount and native updates preserve the correct pose");
    CHECK(pending == 4, "read failure clears stale 1P and compass telemetry");
    CHECK(!pt.optics_ready && !g_set_pose_calls, "invalid local rotation clears the previous compass");
}




static void TestMissionEndInRaycast(void)
{
    const uint32_t rigs[2] = {198u, TFH_ATST_S2C_NODES};
    for (int r = 0; r < 2; r++) {
        ResetHarness(kTfhWalkerResources[1], rigs[r], 2.06f);
        g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
        g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
        TfhStepDetour(NULL);
        g_testSimulatedVkDown = 0x76u;
        end_in_raycast = 1;
        TfhStepDetour(NULL);
        g_testSimulatedVkDown = 0u;
        TfhPoseTelemetry pt;
        TfhSnapshotAllTelemetry(NULL, &pt);
        CHECK(!end_in_raycast && !g_set_pose_calls && !g_update_unit_calls, "retired raycast never writes camera");
        CHECK(!pt.mounted && !hellforge_tfh_is_first_person_active(), "retired raycast never republishes");
    }
}

static void TestDualViewFirstPersonRaycastAndRestore(void)
{
    ResetHarness(kTfhWalkerResources[1], 198u, 2.06f);
    g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);

    /* Frame 1: starts in 3P Tactical (zero camera pose overrides) */
    TfhStepDetour(NULL);
    CHECK(g_set_pose_calls == 0 && g_cam.first_person == 0, "starts in 3P Tactical without overriding camera");

    /* Press F7 (0x76) -> switches to 1P Forward-Canopy viewport (walker at Y=2.0, Z=0.0 -> Y=4.35, Z=2.85) */
    g_testSimulatedVkDown = 0x76u;
    g_corrupt_env_in_raycast = 1;
    unsigned int orig_csr = _mm_getcsr();
    SetLastError(0x24681357u);

    TfhStepDetour(NULL);
    g_testSimulatedVkDown = 0u;
    CHECK(g_set_pose_calls == 1 && g_cam.first_person == 1 && g_raycastState == 1,
          "F7 toggled into 1P Forward-Canopy view via real 20B-stride TfhEnsureRaycastReady()");
    CHECK(hellforge_tfh_is_first_person_active() == 1, "exported 1P flag active while rendering 1P canopy");
    CHECK_NEAR(g_last_pose[9], 0.0f, 1e-4f, "1P canopy X");
    CHECK_NEAR(g_last_pose[10], 2.0f + g_opts.fp_forward_offset, 1e-4f, "1P canopy Y (forward)");
    CHECK_NEAR(g_last_pose[11], 0.0f + g_opts.fp_up_offset, 1e-4f, "1P canopy Z (up)");
    /* Pre-call ordering: g_origStep (exe+0x689BC0) MUST see fp_pose on the exact toggle frame! */
    CHECK_NEAR(g_orig_seen_cam_pose[10], 2.0f + g_opts.fp_forward_offset, 1e-4f, "origStep rendered 1P Y pre-call");
    CHECK_NEAR(g_orig_seen_cam_pose[11], 0.0f + g_opts.fp_up_offset, 1e-4f, "origStep rendered 1P Z pre-call");
    CHECK(g_orig_seen_err == 0x24681357u && GetLastError() == 0x24681357u, "GetLastError preserved");
    CHECK(g_orig_seen_csr == orig_csr && _mm_getcsr() == orig_csr, "SSE MXCSR preserved");

    /* 20 paused frames (engine does not overwrite local_poses[0]) -> zero cumulative drift! */
    for (int f = 0; f < 20; f++) {
        TfhStepDetour(NULL);
    }
    CHECK_NEAR(g_last_pose[10], 2.0f + g_opts.fp_forward_offset, 1e-4f, "unoverwritten-pose guard prevents drift");

    /* Cliff wall 1.20m ahead of walker spine (Y = 3.20m) -> Havok raycast clamps 1P camera to 3.20 - 0.28 = 2.92m */
    g_ray_hit = 1;
    g_ray_hit_pt = tfh_v3(0.0f, 3.20f, g_opts.fp_up_offset);
    TfhStepDetour(NULL);
    CHECK_NEAR(g_last_pose[10], 3.20f - g_opts.wall_safety_margin, 1e-4f, "1P canopy clamped safely before cliff wall");
    /* A reported collision with invalid coordinates cannot certify an empty path. */
    const TfhVec3 malformed[] = {
        {NAN,3.20f,2.85f}, {0.0f,INFINITY,2.85f}, {0.0f,3.20f,-INFINITY}
    };
    for (size_t i=0; i<sizeof malformed / sizeof malformed[0]; i++) {
        g_ray_hit_pt = malformed[i];
        g_set_pose_calls = 0;
        TfhStepDetour(NULL);
        CHECK(!hellforge_tfh_is_first_person_active() && g_cam.first_person && g_set_pose_calls == 1,
              "invalid collision releases 1P and restores the previous base exactly once");
        CHECK_NEAR(g_last_pose[10], -4.5f, 1e-4f, "invalid collision restores native camera Y");
        CHECK_NEAR(g_last_pose[11], 3.8f, 1e-4f, "invalid collision restores native camera Z");
        TfhGameTelemetry gt; TfhPoseTelemetry pt;
        TfhSnapshotAllTelemetry(&gt,&pt);
        CHECK(!pt.first_person && pt.first_person_unavailable, "invalid collision marks optics unavailable");
        TfhStepDetour(NULL);
        CHECK(g_set_pose_calls == 1, "continued invalid collision does not keep rewriting native view");
        g_ray_hit_pt = tfh_v3(0.0f,3.20f,g_opts.fp_up_offset);
        TfhStepDetour(NULL);
        CHECK(hellforge_tfh_is_first_person_active(), "valid geometry resumes requested 1P");
        CHECK_NEAR(g_last_pose[10], 3.20f - g_opts.wall_safety_margin, 1e-4f,
                   "return to valid collision preserves wall margin");
    }
    /* A near/self hit must retain clear 3P, never collapse into pilot geometry. */
    g_ray_hit_pt = tfh_v3(0.0f, 2.05f, g_opts.fp_up_offset);
    g_set_pose_calls = 0;
    TfhStepDetour(NULL);
    CHECK(hellforge_tfh_is_first_person_active() == 0 && g_cam.first_person == 1,
          "near-hit canopy request is unavailable and releases 1P camera ownership");
    CHECK(g_set_pose_calls == 1, "blocked previous 1P frame restores exact base pose once");
    CHECK_NEAR(g_last_pose[10], -4.5f, 1e-4f, "blocked canopy restores clear 3P Y");
    CHECK_NEAR(g_last_pose[11], 3.8f, 1e-4f, "blocked canopy restores clear 3P Z");
    TfhGameTelemetry blocked_gt; TfhPoseTelemetry blocked_pt;
    TfhSnapshotAllTelemetry(&blocked_gt, &blocked_pt);
    CHECK(!blocked_pt.first_person && blocked_pt.first_person_unavailable,
          "blocked telemetry truthfully reports fallback instead of 1P canopy");
    HfDraw blocked_draw = {0}; blocked_draw.size = sizeof blocked_draw;
    blocked_draw.width = 1920; blocked_draw.height = 1080;
    blocked_draw.rect = DrawRect; blocked_draw.lines = DrawLines; blocked_draw.polygon = DrawPolygon;
    blocked_draw.circle = DrawCircle; blocked_draw.text = DrawTextFn;
    memset(&g_draw_stats,0,sizeof g_draw_stats);
    tfh_render_cockpit_hud(&blocked_draw,&g_opts,&blocked_gt,&blocked_pt,1.0f,0.0f);
    CHECK(SeenDrawText("OPTICS: 3P (1P BLOCKED)") && !SeenDrawText("OPTICS: 1P CANOPY"),
          "actual blocked branch draws unavailable optics without falsely labeling 1P");
    CHECK(!tfh_canopy_clearance_ok(tfh_v3(0,0,0),tfh_v3(.017f,-.027f,.161f),tfh_v3(0,0,0),2.35f),
          "saved D1 near-pilot 0.164m camera displacement is rejected");
    g_ray_hit = 0;
    TfhStepDetour(NULL);
    TfhSnapshotAllTelemetry(NULL,&blocked_pt);
    CHECK(hellforge_tfh_is_first_person_active() == 1 && blocked_pt.first_person && !blocked_pt.first_person_unavailable,
          "unobstructed legitimate canopy recovers without skipping wall collision checks");

    /* Press F7 again -> restores exact unmodified 3P base pose (-4.5, 3.8)! */
    g_set_pose_calls = 0;
    g_testSimulatedVkDown = 0x76u;
    TfhStepDetour(NULL);
    g_testSimulatedVkDown = 0u;
    CHECK(g_cam.first_person == 0 && g_set_pose_calls == 1, "F7 back to 3P writes restored base pose");
    CHECK_NEAR(g_last_pose[10], -4.5f, 1e-4f, "restored exact 3P Y=-4.5m");
    CHECK_NEAR(g_last_pose[11], 3.8f, 1e-4f, "restored exact 3P Z=3.8m");

    /* Release F7 for 1 frame, then toggle 1P back on & trigger 4 -> 5 mission teardown */
    TfhStepDetour(NULL);
    g_testSimulatedVkDown = 0x76u;
    TfhStepDetour(NULL);
    g_testSimulatedVkDown = 0u;
    CHECK(g_cam.first_person == 1, "re-entered 1P canopy");

    HfStateEvent sev = {{sizeof(sev), HF_ON_STATE, 5}, HF_STATE_MISSION, HF_STATE_PREPARE_SHIP};
    g_mock_state = HF_STATE_PREPARE_SHIP;
    if (g_ev_state) g_ev_state((HfMod*)&g_mod_obj, &sev, NULL);
    CHECK(g_screen_open_state == 0 && InterlockedCompareExchange(&g_disarmed, 0, 0) == 1 &&
          hellforge_tfh_is_first_person_active() == 0,
          "4 -> 5 teardown closes HUD, clears 1P flag, and disarms atomically");
    CHECK(!TfhScreenRequested(), "state callback also clears screen visibility ownership");
    g_set_pose_calls = 0;
    g_update_unit_calls = 0;
    TfhStepDetour(NULL);
    CHECK(g_set_pose_calls == 0 && g_update_unit_calls == 0 && !g_cam.has_last_written,
          "first render after mission exit drops canopy ownership without touching the retiring camera");
    CHECK(hellforge_mod_unload(&g_api, (HfMod*)&g_mod_obj, HF_UNLOAD_REMOVE) == 0, "clean unload");
    CHECK(g_unhook_calls == 1 && g_last_unhook_target == (uintptr_t)(g_mock_exe + TFH_EXE_CAMERA_STEP),
          "hellforge_mod_unload unhooked exact TFH_EXE_CAMERA_STEP RVA");
}

/* Mock peer empire-camera-pullback (-10) state machine to verify end-to-end (-10) + (-20) co-existence. */
static struct {
    int has_last_written;
    uintptr_t world;
    uint32_t cam_ref;
    float last_base_pose[16];
    float last_written_pose[16];
    int step_writes;
} g_mock_peer_ecp;

static int MockPeerQueryBasePose(
    uintptr_t world,
    uint32_t cam_ref,
    const float raw_pose[16],
    float out_base[16],
    int consume)
{
    if (!g_mock_peer_ecp.has_last_written || g_mock_peer_ecp.world != world ||
        g_mock_peer_ecp.cam_ref != cam_ref || !TfhPoseMatches12(raw_pose, g_mock_peer_ecp.last_written_pose)) {
        return 0;
    }
    if (out_base) memcpy(out_base, g_mock_peer_ecp.last_base_pose, sizeof(g_mock_peer_ecp.last_base_pose));
    if (consume) g_mock_peer_ecp.has_last_written = 0;
    return 1;
}

static void SimulateCombinedCameraStepFrame(int engine_updates_cam, float eng_y, float eng_z)
{
    if (engine_updates_cam) {
        InitLocalPosePlusY(g_u_cam.local_poses[0], 0.0f, eng_y, eng_z);
    }
    /* 1. Outer hook: empire-camera-pullback (priority -10) runs BEFORE titanfall-walker-hud (-20). */
    if (hellforge_tfh_is_first_person_active()) {
        /* Peer 1P active: Ecp restores only if it still owns local_poses[0], otherwise leaves 1P untouched. */
        if (g_mock_peer_ecp.has_last_written &&
            TfhPoseMatches12(g_u_cam.local_poses[0], g_mock_peer_ecp.last_written_pose)) {
            memcpy(g_u_cam.local_poses[0], g_mock_peer_ecp.last_base_pose, 64u);
        }
        g_mock_peer_ecp.has_last_written = 0;
    } else if (g_u_avatar.graph.link_parent != 0u) {
        float game_p[16];
        if (g_mock_peer_ecp.has_last_written &&
            TfhPoseMatches12(g_u_cam.local_poses[0], g_mock_peer_ecp.last_written_pose)) {
            memcpy(game_p, g_mock_peer_ecp.last_base_pose, 64u);
        } else {
            memcpy(game_p, g_u_cam.local_poses[0], 64u);
        }
        float out_p[16];
        memcpy(out_p, game_p, 64u);
        out_p[10] -= 2.80f; /* 3P walker pullback */
        out_p[11] += 1.65f; /* 3P walker lift */
        memcpy(g_u_cam.local_poses[0], out_p, 64u);
        memcpy(g_mock_peer_ecp.last_base_pose, game_p, 64u);
        memcpy(g_mock_peer_ecp.last_written_pose, out_p, 64u);
        g_mock_peer_ecp.world = (uintptr_t)g_mock_world;
        g_mock_peer_ecp.cam_ref = g_u_cam.ref;
        g_mock_peer_ecp.has_last_written = 1;
        g_mock_peer_ecp.step_writes++;
    }
    /* 2. Inner hook: titanfall-walker-hud (priority -20) runs BEFORE exe+0x689BC0 (MockOrigStep). */
    TfhStepDetour(NULL);
}

static uint64_t g_substep_orig_seen_calls = 0u;
static float g_substep_orig_seen_y = 0.0f;
static uint64_t MockOrigSubStep(void* a, void* b, void* c, uint64_t d, void* e)
{
    (void)a; (void)b; (void)c; (void)d; (void)e;
    g_substep_orig_seen_calls++;
    g_substep_orig_seen_y = g_u_cam.local_poses[0][10];
    return 0x12345678ULL;
}

static void TestRelocated4096EntityManagerRaycastStrideAndPeerCoexistence(void)
{
    /* A. Relocated 4,096-slot EntityManager (slot 3,500 > 2,048 at +0x1200000; inline em + 0xF32F18 zeroed). */
    ResetHarness(kTfhWalkerResources[0], 198u, 2.06f);
    const size_t arena_sz = 0x2000000u;
    uint8_t* reloc_em = (uint8_t*)calloc(1, arena_sz);
    CHECK(reloc_em != NULL, "allocated relocated EntityManager slab");
    memcpy(reloc_em, g_mock_em, sizeof(g_mock_em));
    memset(reloc_em + TFH_EM_DESCRIPTORS, 0, 8u * TFH_EM_DESC_STRIDE); /* Zero inline 0xF32F18 table! */

    int32_t off1 = 0x1200000;
    int32_t off8 = off1 / 8;
    uint32_t cap4k = 4096u;
    uint8_t s_rec8[7] = {0x48u, 0x8Du, 0x80u, 0, 0, 0, 0};
    uint8_t s_rec1[7] = {0x49u, 0x8Du, 0x85u, 0, 0, 0, 0};
    uint8_t s_cnt1[7] = {0x8Bu, 0xD0u, 0xBAu, 0, 0, 0, 0};
    uint8_t s_cnt2[7] = {0xF3u, 0x00u, 0x3Du, 0, 0, 0, 0};
    memcpy(s_rec8 + 3u, &off8, 4u);
    memcpy(s_rec1 + 3u, &off1, 4u);
    memcpy(s_cnt1 + 3u, &cap4k, 4u);
    memcpy(s_cnt2 + 3u, &cap4k, 4u);
    memcpy(g_mock_game + CD_EM_SITE_REC8_RVA, s_rec8, 7u);
    memcpy(g_mock_game + CD_EM_SITE_REC1_RVA, s_rec1, 7u);
    memcpy(g_mock_game + CD_EM_SITE_CNT1_RVA, s_cnt1, 7u);
    memcpy(g_mock_game + CD_EM_SITE_CNT2_RVA, s_cnt2, 7u);
    TfhInvalidateEmLayout();

    g_cell_entity_mgr = (uintptr_t)reloc_em;
    InitMapHeader(reloc_em, TFH_EM_NETWORK_MAP, g_mock_em_net_tbl, 32u, TFH_NET_ID_NONE);
    InitMapHeader(reloc_em, TFH_EM_ENTITY_MAP, g_mock_em_ent_tbl, 32u, 0xFFFFFFFFu);
    TfhEntityDescriptor d_av = {TFH_RES_HELLDIVER_AVATAR, 0x1001u, g_u_avatar.ref, 0x33u, 1u};
    TfhEntityDescriptor d_wk = {kTfhWalkerResources[0], 0x2002u, g_u_walker.ref, 0x44u, 1u};
    memcpy(reloc_em + (size_t)off1 + 3499u * CD_EM_RECORD_STRIDE, &d_av, sizeof(d_av));
    memcpy(reloc_em + (size_t)off1 + 3500u * CD_EM_RECORD_STRIDE, &d_wk, sizeof(d_wk));
    InsertMapKey(g_mock_em_net_tbl, 32u, TFH_NET_ID_NONE, 0x33u, 3499u);
    InsertMapKey(g_mock_em_ent_tbl, 32u, 0xFFFFFFFFu, 0x1001u, 3499u);
    InsertMapKey(g_mock_em_ent_tbl, 32u, 0xFFFFFFFFu, 0x2002u, 3500u);

    g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
    TfhStepDetour(NULL);
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
    CHECK(g_screen_open_state == 1, "HUD opens cleanly on relocated 4,096-slot EntityManager (slots 3499/3500)");
    TfhGameTelemetry gt_check;
    TfhSnapshotGameTelemetry(&gt_check);
    CHECK(gt_check.hull_hp == 1350 && gt_check.mount_count == 2u,
          "relocated EntityManager resolves walker entity 0x2002 telemetry");

    memset(g_mock_game + CD_EM_SITE_REC8_RVA, 0, 7u);
    memset(g_mock_game + CD_EM_SITE_REC1_RVA, 0, 7u);
    memset(g_mock_game + CD_EM_SITE_CNT1_RVA, 0, 7u);
    memset(g_mock_game + CD_EM_SITE_CNT2_RVA, 0, 7u);
    TfhInvalidateEmLayout();
    free(reloc_em);

    /* B. Raycast 20B stride negative proof: putting hash only at wrong 16B offset (+0x4C) must fail-closed (-1). */
    ResetHarness(kTfhWalkerResources[0], 198u, 2.06f);
    uint32_t zero_u32 = 0u, good_hash = TFH_RAYCAST_QUERY_HASH;
    memcpy(g_mock_exe + TFH_EXE_RAYCAST_QUERIES + TFH_RAYCAST_QUERY_ROW * 20u + 12u, &zero_u32, 4u);
    memcpy(g_mock_exe + TFH_EXE_RAYCAST_QUERIES + TFH_RAYCAST_QUERY_ROW * 16u + 12u, &good_hash, 4u);
    CHECK(TfhEnsureRaycastReady() == 0 && g_raycastState == -1,
          "wrong 16B stride offset (+0x4C) rejected and latches g_raycastState = -1");

    /* C. Proton SubStep pre-call ordering & unhook target verification. */
    ResetHarness(kTfhWalkerResources[0], 198u, 2.06f);
    g_origStep = NULL;
    g_origSubStep = MockOrigSubStep;
    g_hookedRva = TFH_EXE_CAMERA_SUB_STEP;
    g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
    g_substep_orig_seen_calls = 0u;
    (void)TfhSubStepDetourWithCaller(NULL, NULL, NULL, 0ULL, NULL, (uintptr_t)g_mock_exe + TFH_EXE_CAMERA_STEP_RET);
    g_testSimulatedVkDown = 0x76u;
    (void)TfhSubStepDetourWithCaller(NULL, NULL, NULL, 0ULL, NULL, (uintptr_t)g_mock_exe + TFH_EXE_CAMERA_STEP_RET);
    g_testSimulatedVkDown = 0u;
    CHECK_NEAR(g_substep_orig_seen_y, 2.0f + g_opts.fp_forward_offset, 1e-4f,
               "TfhSubStepDetour writes 1P pose BEFORE calling g_origSubStep");
    CHECK(hellforge_mod_unload(&g_api, (HfMod*)&g_mod_obj, HF_UNLOAD_REMOVE) == 0 &&
          g_last_unhook_target == (uintptr_t)(g_mock_exe + TFH_EXE_CAMERA_SUB_STEP),
          "hellforge_mod_unload unhooked Proton fallback TFH_EXE_CAMERA_SUB_STEP RVA");

    /* D. Full empire-camera-pullback (-10) + titanfall-walker-hud (-20) co-existence across live & paused toggles! */
    ResetHarness(kTfhWalkerResources[0], 198u, 2.06f);
    memset(&g_mock_peer_ecp, 0, sizeof(g_mock_peer_ecp));
    g_testPeerQueryBaseOverride = MockPeerQueryBasePose;
    g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);

    /* 1. Live & paused 3P frames: Ecp (-10) renders (-7.30, 5.45) with zero drift. */
    SimulateCombinedCameraStepFrame(1, -4.5f, 3.8f);
    CHECK_NEAR(g_orig_seen_cam_pose[10], -7.30f, 1e-4f, "3P frame rendered Ecp pullback Y=-7.30m");
    for (int f = 0; f < 10; f++) {
        SimulateCombinedCameraStepFrame(0, -4.5f, 3.8f); /* Paused 3P */
    }
    CHECK_NEAR(g_orig_seen_cam_pose[10], -7.30f, 1e-4f, "paused 3P zero drift with both mods active");

    /* 2. Press F7 while PAUSED (3P -> 1P): Tfh consumes pre-pullback (-4.5, 3.8) & renders 1P (+4.35, 2.85) immediately! */
    g_testSimulatedVkDown = 0x76u;
    SimulateCombinedCameraStepFrame(0, -4.5f, 3.8f);
    g_testSimulatedVkDown = 0u;
    CHECK_NEAR(g_orig_seen_cam_pose[10], 2.0f + g_opts.fp_forward_offset, 1e-4f, "paused 3P->1P rendered 1P immediately");
    CHECK_NEAR(g_cam.last_base_pose[10], -4.5f, 1e-4f, "captured true pre-pullback engine base_pose Y=-4.5m");
    CHECK_NEAR(g_cam.last_base_pose[11], 3.8f, 1e-4f, "captured true pre-pullback engine base_pose Z=3.8m");

    /* 3. 20 paused frames + 5 live frames in 1P: Ecp (-10) never overwrites 1P or corrupts base_pose! */
    for (int f = 0; f < 20; f++) {
        SimulateCombinedCameraStepFrame(0, -4.5f, 3.8f);
        CHECK_NEAR(g_orig_seen_cam_pose[10], 2.0f + g_opts.fp_forward_offset, 1e-4f, "paused 1P stays locked on canopy");
    }
    for (int f = 0; f < 5; f++) {
        SimulateCombinedCameraStepFrame(1, -4.5f, 3.8f);
        CHECK_NEAR(g_orig_seen_cam_pose[10], 2.0f + g_opts.fp_forward_offset, 1e-4f, "live 1P wins over Ecp -10");
    }

    /* 4. Press F7 while PAUSED (1P -> 3P): restores exact (-4.5, 3.8), then next paused frame resumes 3P (-7.30, 5.45)! */
    g_testSimulatedVkDown = 0x76u;
    SimulateCombinedCameraStepFrame(0, -4.5f, 3.8f);
    g_testSimulatedVkDown = 0u;
    CHECK_NEAR(g_orig_seen_cam_pose[10], -4.5f, 1e-4f, "paused 1P->3P restored exact engine Y=-4.5m");
    SimulateCombinedCameraStepFrame(0, -4.5f, 3.8f);
    CHECK_NEAR(g_orig_seen_cam_pose[10], -7.30f, 1e-4f, "next paused frame cleanly resumed 3P pullback Y=-7.30m");

    /* 5. Re-enter 1P while live, then disembark while paused -> restores exact (-4.5, 3.8) & closes HUD! */
    g_testSimulatedVkDown = 0x76u;
    SimulateCombinedCameraStepFrame(1, -4.5f, 3.8f);
    g_testSimulatedVkDown = 0u;
    CHECK_NEAR(g_orig_seen_cam_pose[10], 2.0f + g_opts.fp_forward_offset, 1e-4f, "live 3P->1P active");
    g_u_avatar.graph.link_parent = 0u;
    SimulateCombinedCameraStepFrame(0, -4.5f, 3.8f);
    CHECK(g_screen_open_state == 0 && hellforge_tfh_is_first_person_active() == 0, "disembark closed HUD & 1P flag");
    CHECK_NEAR(g_orig_seen_cam_pose[10], -4.5f, 1e-4f, "disembark restored exact engine base_pose Y=-4.5m");

    g_testPeerQueryBaseOverride = NULL;
}

static volatile LONG g_race_failures = 0;

static DWORD WINAPI RaceGameAndCustomWalkersThread(LPVOID param)
{
    (void)param;
    TfhGameTelemetry a, b;
    memset(&a, 0, sizeof(a));
    memset(&b, 0, sizeof(b));
    a.avatar_entity = 0x1001u; a.avatar_ref = 0xAA01u; a.hull_hp = 1111; a.hull_max_hp = 2222;
    a.speed_mps = 4.25f; a.mount_count = 1u; a.mounts[0].present = 1u; a.mounts[0].rounds = 111; a.mounts[0].capacity = 222;
    b.avatar_entity = 0x2002u; b.avatar_ref = 0xBB02u; b.hull_hp = 3333; b.hull_max_hp = 4444;
    b.speed_mps = 8.50f; b.mount_count = 2u; b.mounts[0].present = 1u; b.mounts[0].rounds = 333; b.mounts[0].capacity = 444;
    b.mounts[1].present = 1u; b.mounts[1].rounds = 55; b.mounts[1].capacity = 66;

    for (uint32_t i = 0u; i < 4000u; i++) {
        TfhPublishGameTelemetry((i & 1u) ? &b : &a);
        if ((i & 3u) == 0u) {
            TfhRefreshCustomWalkers();
        }
    }
    return 0;
}

static DWORD WINAPI RaceCameraPoseAndLookupThread(LPVOID param)
{
    uint64_t custom_id = *(const uint64_t*)param;
    TfhPoseTelemetry p0, p1;
    memset(&p0, 0, sizeof(p0));
    memset(&p1, 0, sizeof(p1));
    p0.mounted = 1; p0.first_person = 0; p0.heading_deg = 45.0f;  p0.walker_yaw_deg = 30.0f;  p0.pitch_deg = -10.0f; p0.cam_fov = 1.05f;
    p1.mounted = 1; p1.first_person = 1; p1.heading_deg = 225.0f; p1.walker_yaw_deg = 210.0f; p1.pitch_deg = 15.0f;  p1.cam_fov = 1.25f;

    for (uint32_t i = 0u; i < 4000u; i++) {
        TfhPublishPoseTelemetry((i & 1u) ? &p1 : &p0);
        TfhGameTelemetry gt;
        TfhSnapshotGameTelemetry(&gt);
        int ok_gt = (gt.hull_hp == 0 && gt.hull_max_hp == 0) ||
                    (gt.hull_hp == 1111 && gt.hull_max_hp == 2222 && gt.mount_count == 1u && gt.mounts[0].rounds == 111 && gt.mounts[0].capacity == 222) ||
                    (gt.hull_hp == 3333 && gt.hull_max_hp == 4444 && gt.mount_count == 2u && gt.mounts[0].rounds == 333 && gt.mounts[1].capacity == 66);
        if (!ok_gt) InterlockedIncrement(&g_race_failures);

        if (!TfhIsWalkerResource(kTfhWalkerResources[0]) ||
            !TfhIsWalkerResource(custom_id) ||
            TfhIsWalkerResource(0xDEAD0000BEEF1234ULL)) {
            InterlockedIncrement(&g_race_failures);
        }
    }
    return 0;
}

static DWORD WINAPI RaceOverlaySnapshotReaderThread(LPVOID param)
{
    (void)param;
    for (uint32_t i = 0u; i < 6000u; i++) {
        TfhGameTelemetry gt;
        TfhPoseTelemetry pt;
        TfhSnapshotAllTelemetry(&gt, &pt);
        int ok_gt = (gt.hull_hp == 0 && gt.hull_max_hp == 0) ||
                    (gt.hull_hp == 1111 && gt.hull_max_hp == 2222 && gt.mount_count == 1u && gt.mounts[0].rounds == 111 && gt.mounts[0].capacity == 222) ||
                    (gt.hull_hp == 3333 && gt.hull_max_hp == 4444 && gt.mount_count == 2u && gt.mounts[0].rounds == 333 && gt.mounts[1].capacity == 66);
        int ok_pt = (pt.mounted == 0 && pt.heading_deg == 0.0f && pt.pitch_deg == 0.0f) ||
                    (pt.mounted == 1 && pt.first_person == 0 && pt.heading_deg == 45.0f && pt.pitch_deg == -10.0f && pt.cam_fov == 1.05f) ||
                    (pt.mounted == 1 && pt.first_person == 1 && pt.heading_deg == 225.0f && pt.pitch_deg == 15.0f && pt.cam_fov == 1.25f);
        if (!ok_gt || !ok_pt) {
            InterlockedIncrement(&g_race_failures);
        }
    }
    return 0;
}

static int MockCustomWalkerContent(HfMod* m, uint32_t idx, HfContent* out)
{
    (void)m;
    if (idx == 0u && out) {
        memset(out, 0, sizeof(*out));
        out->size = sizeof(*out);
        out->kind = 2u; /* HF_KIND_ENTITY */
        out->base = kTfhWalkerResources[0];
        out->id = 0xCAFE5555AAAA7777ULL;
        return 1;
    }
    return 0;
}

static DWORD WINAPI RetireWithLocksHeld(LPVOID unused)
{
    (void)unused;
    TfhOnLoadEvent((HfMod*)&g_mod_obj, HF_EVENT_SESSION_END, NULL);
    TfhGameTelemetry gt;
    TfhSnapshotGameTelemetry(&gt);
    TfhPublishGameTelemetry(&gt);
    TfhPublishPoseTelemetry(NULL);
    TfhApplyCameraAndTelemetryStep();
    if (gt.avatar_ref) return 1;
    return (DWORD)hellforge_mod_unload(&g_api, (HfMod*)&g_mod_obj, HF_UNLOAD_REMOVE);
}

static void TestConcurrentTelemetryAndCustomWalkerLocks(void)
{
    const uint64_t kCustomWalker = 0xCAFE5555AAAA7777ULL;
    ResetHarness(kCustomWalker, 198u, 2.06f);
    g_api.content = MockCustomWalkerContent;
    TfhRefreshCustomWalkers();
    CHECK(TfhIsWalkerResource(kCustomWalker) == 1, "initial custom walker registered before multi-thread stress");

    InterlockedExchange(&g_race_failures, 0);
    HANDLE th[3];
    th[0] = CreateThread(NULL, 0, RaceGameAndCustomWalkersThread, NULL, 0, NULL);
    th[1] = CreateThread(NULL, 0, RaceCameraPoseAndLookupThread, (LPVOID)&kCustomWalker, 0, NULL);
    th[2] = CreateThread(NULL, 0, RaceOverlaySnapshotReaderThread, NULL, 0, NULL);
    CHECK(th[0] != NULL && th[1] != NULL && th[2] != NULL, "spawned 3 concurrent publisher/reader Win32 threads");
    if (th[0] && th[1] && th[2]) {
        DWORD w = WaitForMultipleObjects(3, th, TRUE, 10000);
        CHECK(w == WAIT_OBJECT_0, "all 3 concurrent stress threads finished within timeout");
    }
    for (int i = 0; i < 3; i++) {
        if (th[i]) CloseHandle(th[i]);
    }
    CHECK(InterlockedCompareExchange(&g_race_failures, 0, 0) == 0,
          "Findings 8 & 9: zero torn telemetry snapshots or custom-walker race failures across 14,000+ concurrent ops");
    AcquireSRWLockExclusive(&g_telLock);
    AcquireSRWLockExclusive(&g_walkerLock);
    AcquireSRWLockExclusive(&g_customWalkerLock);
    AcquireSRWLockExclusive(&g_screenLock);
    LONG epoch = g_cacheEpoch;
    g_gameTelBuf[g_gameTelIdx & 1].avatar_ref = 99;
    g_poseTelBuf[g_poseTelIdx & 1].mounted = 1;
    HANDLE end = CreateThread(NULL, 0, RetireWithLocksHeld, NULL, 0, NULL);
    DWORD wait = end ? WaitForSingleObject(end, 3000) : WAIT_FAILED;
    ReleaseSRWLockExclusive(&g_screenLock);
    ReleaseSRWLockExclusive(&g_customWalkerLock);
    ReleaseSRWLockExclusive(&g_walkerLock);
    ReleaseSRWLockExclusive(&g_telLock);
    CHECK(wait == WAIT_OBJECT_0, "session end and unload do not wait for abandoned SRW locks");
    DWORD rc = 1;
    if (end) {
        WaitForSingleObject(end, 3000);
        GetExitCodeThread(end, &rc);
        CloseHandle(end);
    }
    CHECK(!rc && g_sessionEnded && g_disarmed && epoch != g_cacheEpoch, "session atomically retired");
    TfhGameTelemetry gt;
    TfhPoseTelemetry pt;
    TfhSnapshotAllTelemetry(&gt, &pt);
    CHECK(!gt.avatar_ref && !pt.mounted, "retired telemetry invisible before buffer reset");
}

static int MockPeerPreviousPosition(uintptr_t world, uint32_t ref, float xyz[3])
{
    if (world != (uintptr_t)g_mock_world || ref != g_u_cam.ref) return 0;
    memcpy(xyz, &g_mock_peer_ecp.last_written_pose[9], 3 * sizeof(float));
    return 1;
}

static void TestDropCameraHandoffRevalidationWithPeerPullback(void)
{
    /* Regression proof for playtest cf775894:
     * 1. During Hellpod drop, units[4] = 0x00400AE0 is active at Z = 120.0 m (matching TFH_WORLD_RENDER_POSE)
     *    while units[0] = 0x00000001 already exists at (0, -4.5, 3.8).
     * 2. On pod exit / walker board, TFH_WORLD_RENDER_POSE switches to 0x00000001 while 0x00400AE0 stays alive
     *    in LOOKUP_UNIT, AND empire-camera-pullback (-10) has ALREADY displaced 0x00000001 by ~15.3 m
     *    (1.15, -17.00, 10.60) earlier in the same 0x689BC0 frame!
     * 3. TfhStepDetour (-20) must restore 0x00400AE0 if unoverwritten, invalidate 0x00400AE0 immediately,
     *    and re-acquire 0x00000001 on the EXACT SAME FRAME (0 dropped frames) via TfhQueryPeerBasePose,
     *    with zero false invalidations across subsequent wide-AT-ST-pulled-back live and paused frames. */
    ResetHarness(kTfhWalkerResources[0], 198u, 2.06f);
    memset(&g_mock_peer_ecp, 0, sizeof(g_mock_peer_ecp));
    g_testPeerQueryBaseOverride = MockPeerQueryBasePose;

    g_u_cam.ref = 0x00000001u;
    InitLocalPosePlusY(g_u_cam.local_poses[0], 0.0f, -4.5f, 3.8f);
    InitWorldPose(g_u_cam.world_poses[0], 0.0f, -4.5f, 3.8f);

    InitMockUnitObj(&g_u_drop_cam, 0x00400AE0u, 0x2222ULL, 1u, 1);
    InitLocalPosePlusY(g_u_drop_cam.local_poses[0], 0.0f, 0.0f, 120.0f);
    InitWorldPose(g_u_drop_cam.world_poses[0], 0.0f, 0.0f, 120.0f);
    InitWorldPose((float*)(g_mock_world + TFH_WORLD_RENDER_POSE), 0.0f, 0.0f, 120.0f);
    g_viewport = &g_u_drop_cam;

    g_mock_units[0] = (uintptr_t)&g_u_cam;
    g_mock_units[1] = (uintptr_t)&g_u_avatar;
    g_mock_units[2] = (uintptr_t)&g_u_walker;
    g_mock_units[3] = (uintptr_t)&g_u_avatar;
    g_mock_units[4] = (uintptr_t)&g_u_drop_cam;
    g_mock_unit_cnt = 5u;
    memcpy(g_mock_world + TFH_WORLD_UNITS_COUNT, &g_mock_unit_cnt, 4u);

    /* Phase 1: Mounted while transient/drop camera 0x00400AE0 is still active viewport -> latches 0x00400AE0. */
    g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
    TfhStepDetour(NULL);
    CHECK(g_cam.cam_ref == 0x00400AE0u, "latched active transient/drop camera 0x00400AE0 before viewport switch");

    /* Simulate a stale unoverwritten pose write on 0x00400AE0 to prove clean stale-camera restore on handoff. */
    float drop_orig[16], drop_mod[16];
    memcpy(drop_orig, g_u_drop_cam.local_poses[0], 64u);
    memcpy(drop_mod, drop_orig, 64u);
    drop_mod[10] += 2.0f;
    memcpy(g_u_drop_cam.local_poses[0], drop_mod, 64u);
    memcpy(g_cam.last_base_pose, drop_orig, 64u);
    memcpy(g_cam.last_written_pose, drop_mod, 64u);
    g_cam.last_written_world = (uintptr_t)g_mock_world;
    g_cam.last_written_cam_ref = 0x00400AE0u;
    g_cam.last_written_unit = (uintptr_t)&g_u_drop_cam;
    g_cam.last_written_graph = (uintptr_t)&g_u_drop_cam.graph;
    g_cam.last_written_poses = g_u_drop_cam.graph.local_poses;
    g_cam.has_last_written = 1;

    g_viewport = &g_u_cam;
    /* Phase 2: Engine switches active viewport to 0x00000001 (0, -4.5, 3.8),
     * AND empire-camera-pullback (-10) has ALREADY displaced 0x00000001 to (+1.15, -17.00, +10.60) (+15.3m)! */
    InitWorldPose((float*)(g_mock_world + TFH_WORLD_RENDER_POSE), 0.0f, -4.5f, 3.8f);

    float follow_base[16], follow_wide[16];
    InitLocalPosePlusY(follow_base, 0.0f, -4.5f, 3.8f);
    memcpy(follow_wide, follow_base, 64u);
    follow_wide[9]  += 1.15f;
    follow_wide[10] -= 12.50f;
    follow_wide[11] += 6.80f;
    memcpy(g_u_cam.local_poses[0], follow_wide, 64u);
    memcpy(g_u_cam.world_poses[0], follow_base, 64u); /* InitWorldPose layout differs from local, set exact world too */
    InitWorldPose(g_u_cam.world_poses[0], 1.15f, -17.00f, 10.60f);
    memcpy(g_mock_peer_ecp.last_base_pose, follow_base, 64u);
    memcpy(g_mock_peer_ecp.last_written_pose, follow_wide, 64u);
    g_mock_peer_ecp.world = (uintptr_t)g_mock_world;
    g_mock_peer_ecp.cam_ref = 0x00000001u;
    g_mock_peer_ecp.has_last_written = 1;

    TfhStepDetour(NULL);
    CHECK(MockLookupUnit(0x00400AE0u) != 0u, "stale drop camera 0x00400AE0 is still alive in LOOKUP_UNIT");
    CHECK_NEAR(g_u_drop_cam.local_poses[0][10], 0.0f, 1e-4f, "stale drop camera 0x00400AE0 restored cleanly on handoff");
    CHECK(g_cam.cam_ref == 0x00000001u, "re-acquired follow camera 0x00000001 on exact same frame (0 dropped frames)");
    CHECK(g_cam.cam_mismatch_streak == 0u, "cam_mismatch_streak cleared to 0 after same-frame re-acquisition");
    TfhPoseTelemetry pt;
    TfhSnapshotAllTelemetry(NULL, &pt);
    CHECK(pt.mounted == 1 && pt.optics_ready == 1, "HUD optics immediately online on Frame 0 of camera handoff");

    /* Phase 3: 30 frames with wide 15.3m Ecp pullback active -> TfhQueryPeerBasePose prevents any false invalidation! */
    for (int f = 0; f < 30; f++) {
        TfhStepDetour(NULL);
        CHECK(g_cam.cam_ref == 0x00000001u && g_cam.cam_mismatch_streak == 0u,
              "wide 15.3m peer pullback never triggers false cam_mismatch_streak");
    }

    /* A wall clamp or bypass changes the peer's pose between two renders. */
    g_peerEcpPreviousPosition = MockPeerPreviousPosition;
    g_mock_peer_ecp.has_last_written = 0;
    memcpy(g_u_cam.local_poses[0], follow_base, sizeof(follow_base));
    TfhStepDetour(NULL);
    CHECK(g_cam.cam_ref == 1u && g_cam.cam_mismatch_streak == 0u,
          "abrupt peer bypass still matches the previous rendered 3P pose");
    g_peerEcpPreviousPosition = NULL;
    g_mock_peer_ecp.has_last_written = 1;
    memcpy(g_u_cam.local_poses[0], follow_wide, sizeof(follow_wide));

    /* Phase 4: Press F7 -> enters 1P canopy cleanly using true pre-pullback base_pose (-4.5, 3.8). */
    g_testSimulatedVkDown = 0x76u;
    TfhStepDetour(NULL);
    g_testSimulatedVkDown = 0u;
    CHECK(g_cam.first_person == 1 && hellforge_tfh_is_first_person_active() == 1, "1P canopy engages on re-acquired 0x00000001");
    CHECK_NEAR(g_cam.last_base_pose[10], -4.5f, 1e-4f, "captured true pre-pullback base Y=-4.5m on 0x00000001");
    CHECK_NEAR(g_orig_seen_cam_pose[10], 2.0f + g_opts.fp_forward_offset, 1e-4f, "1P canopy rendered on 0x00000001");

    for (int frame = 0; frame < 60; ++frame) {
        memcpy(g_u_cam.local_poses[0], follow_base, sizeof(follow_base));
        TfhStepDetour(NULL);
        CHECK(g_cam.cam_ref == 1u && g_cam.cam_mismatch_streak == 0u &&
              hellforge_tfh_is_first_person_active() &&
              fabsf(g_orig_seen_cam_pose[10] - (2.0f + g_opts.fp_forward_offset)) < 1e-4f,
              "fresh 3P pose does not interrupt canopy rendering");
    }
    g_testPeerQueryBaseOverride = NULL;
    CHECK(hellforge_mod_unload(&g_api, (HfMod*)&g_mod_obj, HF_UNLOAD_REMOVE) == 0, "clean unload after drop-camera handoff test");
}

static void TestRiderTurnover(int mode)
{
    HfMod* mod = (HfMod*)&g_mod_obj;
    ResetHarness(kTfhWalkerResources[1], 198u, 2.06f);
    g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
    g_gt_tick(mod, 0.016f, NULL);
    TfhStepDetour(NULL);
    g_gt_tick(mod, 0.016f, NULL);
    g_testSimulatedVkDown = 0x76u;
    TfhStepDetour(NULL);
    g_testSimulatedVkDown = 0u;
    CHECK(g_fpCameraActive && g_screen_open_state && g_activeWalkerEntity, "mounted with current rider and view");

    if (mode == 0) {
        /* The slot and entity survive but the avatar reference generation changes. */
        g_u_avatar.ref += 1u << 22;
        TfhEntityDescriptor next = {TFH_RES_HELLDIVER_AVATAR, 0x1001u, g_u_avatar.ref, 0x33u, 1u};
        memcpy(g_mock_em + TFH_EM_DESCRIPTORS + TFH_EM_DESC_STRIDE, &next, sizeof(next));
        g_gt_tick(mod, 0.016f, NULL);
    } else {
        /* Even with all numeric identities reused, a new mission must wait
         * for its own game sample. Leave the previous linked units readable. */
        if (mode == 1) MockMissionTurn(mod);
        else if (mode == 3) {
            /* The render step can observe the exit before a state event. */
            g_mock_state = HF_STATE_PREPARE_SHIP;
            TfhStepDetour(NULL);
            HfStateEvent next = {{sizeof(next), HF_ON_STATE, 6}, HF_STATE_PREPARE_SHIP, HF_STATE_MISSION};
            g_mock_state = next.to;
            g_ev_state(mod, &next, NULL);
        } else {
            g_turn_mission_during_tick = 1;
            g_gt_tick(mod, 0.016f, NULL);
        }
    }
    TfhGameTelemetry sample;
    TfhSnapshotGameTelemetry(&sample);
    TfhStepDetour(NULL);
    CHECK(!g_fpCameraActive && !g_screen_open_state && !g_activeWalkerEntity && !g_cam.walker_linked &&
          (!mode || (!sample.avatar_ref && !sample.walker_ref)),
          mode == 0 ? "replacement avatar cannot inherit the cockpit" :
          mode == 1 ? "mission turnover drops stale rider and chassis" :
          mode == 3 ? "render-observed mission exit retires prior game samples" :
                      "an interrupted game tick cannot restore retired telemetry");
    g_gt_tick(mod, 0.016f, NULL);
    TfhStepDetour(NULL);
    CHECK(g_screen_open_state && g_cam.walker_linked && !g_fpCameraActive,
          "freshly confirmed rider can board with default view");
}

static void TestWalkerMissionSoak(void)
{
    HfMod* mod = (HfMod*)&g_mod_obj;
    ResetHarness(kTfhWalkerResources[1], 198u, 2.06f);
    g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
    int before = g_checks;
    for (unsigned i = 0; i < 64; ++i) {
        /* Reuse the same rider and chassis addresses across every exit. */
        InitLocalPosePlusY(g_u_cam.local_poses[0], 0.0f, -4.5f, 3.8f);
        HfSpawnEvent sp = {{sizeof(sp), HF_ON_SPAWN, i + 1}, 0x2002u, 0x44u, kTfhWalkerResources[1], 1u};
        if (i) g_ev_spawn(mod, &sp, NULL);
        g_gt_tick(mod, 0.016f, NULL);
        TfhStepDetour(NULL);
        g_gt_tick(mod, 0.016f, NULL);
        CHECK(g_screen_open_state && g_cam.walker_linked && !g_fpCameraActive, "fresh third-person mount");
        g_testSimulatedVkDown = 0x76u;
        TfhStepDetour(NULL);
        g_testSimulatedVkDown = 0;
        CHECK(g_fpCameraActive && g_activeWalkerEntity && g_cam.has_last_written, "canopy rearmed");
        int poses = g_set_pose_calls;
        if (i % 4 == 0) {
            /* The player list shrinks before the linked avatar disappears. */
            InitLocalPosePlusY(g_u_cam.local_poses[0], 7.0f, -2.0f, 4.0f);
            uint32_t count = 1;
            memcpy(g_mock_pm + TFH_PLAYERS_COUNT_OFFSET, &count, sizeof count);
            g_gt_tick(mod, 0.016f, NULL);
            TfhStepDetour(NULL);
            g_gt_tick(mod, 0.016f, NULL);
            CHECK(!g_cam.walker_linked && !g_screen_open_state && !g_fpCameraActive &&
                  poses == g_set_pose_calls, "lost rider cannot keep spectator optics");
            count = 2;
            memcpy(g_mock_pm + TFH_PLAYERS_COUNT_OFFSET, &count, sizeof count);
        }
        if (i & 1) {
            g_turn_mission_during_tick = 1;
            g_gt_tick(mod, 0.016f, NULL);
        } else {
            MockMissionTurn(mod);
        }
        TfhStepDetour(NULL);
        TfhGameTelemetry game;
        TfhPoseTelemetry pose;
        TfhSnapshotAllTelemetry(&game, &pose);
        CHECK(!game.avatar_ref && !game.walker_ref && !pose.mounted, "retired telemetry cleared");
        CHECK(!g_activeWalkerEntity && !g_cam.walker_linked && !g_screen_open_state, "old mount stays closed");
        CHECK(!g_fpCameraActive && !g_cam.has_last_written && poses == g_set_pose_calls, "no retired camera writes");
        for (unsigned j = 0; j < TFH_MAX_TRACKED_WALKERS; ++j)
            CHECK(!g_walkerSlots[j].valid, "no retained walker slots");
    }
    printf("Walker soak 64 missions, %d checks\n", g_checks - before);
}

static void TestRecycledMountAndRider(void)
{
    for (int mode = 0; mode < 5; ++mode) {
        ResetHarness(kTfhWalkerResources[0], 198u, 2.06f);
        g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
        g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
        TfhStepDetour(NULL);
        CHECK(g_screen_open_state == 1, "fixture begins mounted");
        if (mode == 0) g_u_walker.res_storage = 0xBADBADULL;
        if (mode == 1) g_u_avatar.res_storage = 0xBADBADULL;
        if (mode == 2) g_u_walker.graph.node_count = 0;
        if (mode == 3) g_u_walker.graph.node_count = 106;
        if (mode == 4) g_u_walker.graph.node_count = 75;
        TfhStepDetour(NULL);
        CHECK(!g_screen_open_state && !g_fpCameraActive && !g_activeWalkerEntity,
              "replacement rider, invalid vehicle, unqualified rig or AT-ST clears stale HUD");
    }
}

static void TestLateSpawnAndUnavailableReadouts(void)
{
    for (unsigned w = 0; w < 4; ++w) {
        ResetHarness(kTfhWalkerResources[w], 198u, 2.06f);
        TfhClearWalkers();
        g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
        g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
        TfhStepDetour(NULL);
        CHECK(g_screen_open_state && !g_activeWalkerEntity, "late spawn starts with fallback optics only");
        HfSpawnEvent sp = {{sizeof(sp), HF_ON_SPAWN, 1}, 0x2002u, 0x44u, kTfhWalkerResources[w], 1u};
        g_ev_spawn((HfMod*)&g_mod_obj, &sp, NULL);
        TfhStepDetour(NULL);
        g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
        TfhGameTelemetry known;
        TfhSnapshotGameTelemetry(&known);
        CHECK(g_activeWalkerEntity == 0x2002 && known.walker_ref == g_u_walker.ref &&
              known.hull_hp == 1350 && known.mount_count == 2, "delayed notification restores exact vehicle data");
    }
    ResetHarness(kTfhWalkerResources[0], 198u, 2.06f);
    g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
    g_u_walker.res_storage = kTfhWalkerResources[1];
    TfhStepDetour(NULL);
    CHECK(!g_activeWalkerEntity, "changed chassis with matching reference gets no previous readings");
    TfhEntityDescriptor later = {kTfhWalkerResources[1], 0x2002u, g_u_walker.ref, 0x44u, 1u};
    HfSpawnEvent new_sp = {{sizeof(new_sp), HF_ON_SPAWN, 1}, 0x2002u, 0x44u, kTfhWalkerResources[1], 1u};
    g_ev_spawn((HfMod*)&g_mod_obj, &new_sp, NULL);
    TfhStepDetour(NULL);
    CHECK(!g_activeWalkerEntity, "new event before matching descriptor remains pending");
    memcpy(g_mock_em + TFH_EM_DESCRIPTORS + 2u * TFH_EM_DESC_STRIDE, &later, sizeof(later));
    for(int i=0;i<29;i++) TfhStepDetour(NULL);
    CHECK(!g_activeWalkerEntity, "no per-frame tracked rescan during descriptor delay");
    TfhStepDetour(NULL);
    CHECK(g_activeWalkerEntity == 0x2002, "bounded retry picks up delayed descriptor without repeat event");
    ResetHarness(kTfhWalkerResources[0], 198u, 2.06f);
    g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
    TfhStepDetour(NULL);
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
    HfDraw draw;
    memset(&draw, 0, sizeof(draw));
    draw.size = sizeof(draw);
    draw.width = 1920.0f;
    draw.height = 1080.0f;
    draw.pixels = 1.0f;
    draw.rect = DrawRect;
    draw.lines = DrawLines;
    draw.polygon = DrawPolygon;
    draw.circle = DrawCircle;
    draw.text = DrawTextFn;
    draw.text_width = DrawTextWidth;
    draw.clip_push = DrawClipPush;
    draw.clip_pop = DrawClipPop;

    HfInput in;
    memset(&in, 0, sizeof(in));
    in.size = sizeof(in);


    TfhGameTelemetry good;
    TfhSnapshotGameTelemetry(&good);
    for (int i=0;i<6;i++) {
        TfhGameTelemetry stale = good;
        if (i==0) stale.walker_entity++;
        if (i==1) stale.walker_ref++;
        if (i==2) stale.avatar_entity++;
        if (i==3) stale.avatar_ref++;
        if (i==4) memset(&stale,0,sizeof(stale));
        if (i==5) stale.walker_res=kTfhWalkerResources[1];
        TfhPublishGameTelemetry(&stale);
        memset(&g_draw_stats, 0, sizeof(g_draw_stats));
        g_registered_screen.draw(NULL, &draw, &in, 0.10f);
        CHECK(!SeenDrawText("1350") && !SeenDrawText("750 / 1000") && !SeenDrawText("05.0 M/S"),
              "stale identity never paints previous vehicle data");
        CHECK(SeenDrawText("ARMOR INTEGRITY --") && SeenDrawText("VEL   --.- M/S") &&
              SeenDrawText("TELEMETRY UNAVAILABLE") && !SeenDrawText("READY") && !SeenDrawText("HULL CRITICAL"),
              "missing telemetry is neither healthy, stationary, ready nor critical");
    }
    float vertical[3] = {0.0f,0.0f,8.0f};
    memcpy(g_mock_mm_recs + TFH_MM_RECORD_STRIDE, vertical, sizeof(vertical));
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
    memset(&g_draw_stats, 0, sizeof(g_draw_stats));
    g_registered_screen.draw(NULL, &draw, &in, 0.10f);
    CHECK(SeenDrawText("VEL   00.0 M/S"), "vertical-only movement has measured zero ground speed");
    g_cell_motion_mgr = 0;
    memset(g_mock_hm + TFH_HM_RECORDS_PTR, 0, sizeof(uintptr_t));
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
    memset(&g_draw_stats, 0, sizeof(g_draw_stats));
    g_registered_screen.draw(NULL, &draw, &in, 0.10f);
    CHECK(SeenDrawText("ARMOR INTEGRITY --") && SeenDrawText("VEL   --.- M/S") &&
          SeenDrawText("750 / 1000") && !SeenDrawText("HULL CRITICAL"),
          "partial reads retain known fields without a false zero or damage warning");
}

static uint64_t g_testExcludedEntityId = 0ULL;
static int MockExcludedVehicleAsCustomWalkerContent(HfMod* m, uint32_t idx, HfContent* out)
{
    (void)m;
    if (idx == 0u && out && g_testExcludedEntityId != 0ULL) {
        memset(out, 0, sizeof(*out));
        out->size = sizeof(*out);
        out->kind = 2u; /* HF_KIND_ENTITY */
        out->base = kTfhWalkerResources[0];
        out->id = g_testExcludedEntityId;
        return 1;
    }
    return 0;
}

static void SetWalkerTerrainAttitude(float pitch_deg, float roll_deg)
{
    float p = pitch_deg * TFH_DEG2RAD;
    float r = roll_deg * TFH_DEG2RAD;
    float cp = cosf(p), sp = sinf(p);
    float cr = cosf(r), sr = sinf(r);
    /* Intrinsic Tait-Bryan Pitch (around +X) then Roll (around pitched +Y) at (0, 2.0, 0). */
    float* m = g_u_walker.world_poses[0];
    memset(m, 0, 64u);
    m[0] = cr;          m[1] = sr * sp;  m[2] = -sr * cp;
    m[4] = 0.0f;        m[5] = cp;       m[6] = sp;
    m[8] = sr;          m[9] = -cr * sp; m[10] = cr * cp;
    m[12] = 0.0f;       m[13] = 2.0f;    m[14] = 0.0f; m[15] = 1.0f;
}

static void TestImperialAtstTargetingVisorPaletteSchematicDeadzoneAndShutdown(void)
{
    ResetHarness(kTfhWalkerResources[0], TFH_ATST_S2C_NODES, 2.0632844f);
    /* Register pinned EXO-45 weapon entity descriptors (0x9001 = right cheek rocket pod, 0x9002 = chin twin gatling). */
    TfhEntityDescriptor d_pod = {TFH_WPN_EXO45_RIGHT_ROCKET_ID, 0x9001u, 0x6001u, 0x51u, 1u};
    TfhEntityDescriptor d_chin = {TFH_WPN_EXO45_LEFT_GATLING_ID, 0x9002u, 0x6002u, 0x52u, 1u};
    memcpy(g_mock_em + TFH_EM_DESCRIPTORS + 3u * TFH_EM_DESC_STRIDE, &d_pod, sizeof(d_pod));
    memcpy(g_mock_em + TFH_EM_DESCRIPTORS + 4u * TFH_EM_DESC_STRIDE, &d_chin, sizeof(d_chin));
    InsertMapKey(g_mock_em_ent_tbl, 32u, 0xFFFFFFFFu, 0x9001u, 3u);
    InsertMapKey(g_mock_em_ent_tbl, 32u, 0xFFFFFFFFu, 0x9002u, 4u);

    g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
    g_u_cam.cam_count = 0; /* Pending camera scan first */
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
    TfhStepDetour(NULL);

    HfDraw draw;
    memset(&draw, 0, sizeof(draw));
    draw.size = sizeof(draw);
    draw.width = 1920.0f;
    draw.height = 1080.0f;
    draw.pixels = 1.0f;
    draw.rect = DrawRect;
    draw.lines = DrawLines;
    draw.polygon = DrawPolygon;
    draw.circle = DrawCircle;
    draw.text = DrawTextFn;
    draw.text_width = DrawTextWidth;
    draw.clip_push = DrawClipPush;
    draw.clip_pop = DrawClipPop;

    HfInput in;
    memset(&in, 0, sizeof(in));
    in.size = sizeof(in);

    /* 1. Pending optics banner uses Kuat Drive Yards Imperial emerald identity */
    memset(&g_draw_stats, 0, sizeof(g_draw_stats));
    CHECK(g_registered_screen.draw(NULL, &draw, &in, 0.075f) == 1, "AT-ST pending optics frame draws");
    CHECK(SeenDrawText("KUAT DRIVE YARDS // AT-ST TACTICAL OPTICS // SYNC") &&
          g_draw_stats.seen_imperial_emerald > 0u && g_draw_stats.seen_republic_cyan == 0u,
          "AT-ST pending optics renders Imperial KDY emerald sync banner");

    /* 2. Camera acquired -> 0.15s Imperial boot-up shutter header */
    g_u_cam.cam_count = 1;
    TfhStepDetour(NULL);
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
    g_overlay.boot_progress = 0.0f;
    memset(&g_draw_stats, 0, sizeof(g_draw_stats));
    CHECK(g_registered_screen.draw(NULL, &draw, &in, 0.075f) == 1, "AT-ST 50% boot shutter frame draws");
    CHECK(SeenDrawText("KUAT DRIVE YARDS // AT-ST TACTICAL OPTICS // ONLINE") &&
          !SeenDrawText("ROTHANA HEAVY ENG."),
          "0.15s boot sequence displays Kuat Drive Yards AT-ST Tactical Optics header");
    CHECK(g_registered_screen.draw(NULL, &draw, &in, 0.075f) == 1 &&
          fabsf(g_overlay.boot_progress - 1.0f) <= 1e-4f,
          "AT-ST visor completes 0.15s boot sequence cleanly");

    /* 3. Steady-state Imperial AT-ST visor across 16:9, 21:9, and 32:9 with strict 96-unit center deadzone proof */
    const float widths[3] = {1920.0f, 2520.0f, 3840.0f};
    InitWorldPose(g_u_walker.world_poses[20], -1.1f, 2.2f, 0.05f);
    InitWorldPose(g_u_walker.world_poses[29],  1.1f, 1.8f, 0.28f); /* Stride plant offset */
    TfhStepDetour(NULL);
    for (int wi = 0; wi < 3; wi++) {
        draw.width = widths[wi];
        g_deadzone_cx = draw.width * 0.5f;
        g_deadzone_cy = draw.height * 0.5f;
        g_deadzone_watch_active = 1;
        memset(&g_draw_stats, 0, sizeof(g_draw_stats));
        CHECK(g_registered_screen.draw(NULL, &draw, &in, 0.016f) == 1, "steady-state Imperial AT-ST visor draws");
        g_deadzone_watch_active = 0;

        CHECK(g_draw_stats.deadzone_violations == 0u,
              "strict 96-unit ([cx-48..cx+48] x [cy-48..cy+48]) center reticle deadzone is 100% clear");
        CHECK(g_draw_stats.clips_pushed == 1u && g_draw_stats.clips_popped == 1u,
              "balanced clip_push / clip_pop on Imperial compass tape");
        CHECK(g_draw_stats.polygons >= 9u,
              "angular AT-ST dual-slit brow, nose-bridge septum, cheek bulkheads, chin sill & hull chevron drawn");
        CHECK(g_draw_stats.seen_imperial_emerald > 0u && g_draw_stats.seen_imperial_amber > 0u &&
              g_draw_stats.seen_republic_cyan == 0u,
              "distinct Imperial emerald/amber vector palette with zero Republic cyan bleed");
        CHECK(SeenDrawText("KUAT DRIVE YARDS // AT-ST TACTICAL OPTICS"), "top brow KDY optics header");
        CHECK(SeenDrawText("CHASSIS // AT-ST BIPEDAL SCOUT") && !SeenDrawText("AT-TE HEXAPOD"),
              "2-leg bipedal scout-walker schematic header replaces 6-leg hexapod");
        CHECK(SeenDrawText("VEL   05.0 M/S"), "rendered AT-ST ground speed");
        CHECK(SeenDrawText("STANCE: STRIDE"), "moving level AT-ST reports STANCE: STRIDE");
        CHECK(SeenDrawText("ARMOR INTEGRITY  90%  [1350 / 1500]"), "rendered AT-ST hull integrity");
        CHECK(SeenDrawText("ORDNANCE // CHIN & CHEEK PODS") &&
              SeenDrawText("CHIN TWIN-BLASTER") && SeenDrawText("CHEEK POD // ORD") &&
              SeenDrawText("750 / 1000") && SeenDrawText("14 / 14"),
              "rendered AT-ST chin twin-blaster & cheek pod ammo counters");
    }

    /* 4. Stance, pitch, & roll stability telemetry transitions + pitch-sweep 96-unit deadzone invariance */
    draw.width = 1920.0f;
    g_deadzone_cx = 960.0f;
    g_deadzone_cy = 540.0f;
    float zero_vel[3] = {0.0f, 0.0f, 0.0f};
    memcpy(g_mock_mm_recs + 1u * TFH_MM_RECORD_STRIDE, zero_vel, sizeof(zero_vel));
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
    TfhStepDetour(NULL);
    memset(&g_draw_stats, 0, sizeof(g_draw_stats));
    g_registered_screen.draw(NULL, &draw, &in, 0.016f);
    CHECK(SeenDrawText("STANCE: LEVEL") && SeenDrawText("PITCH +00.0  ROLL +00.0"),
          "stationary level AT-ST reports STANCE: LEVEL and zero pitch/roll");

    SetWalkerTerrainAttitude(10.5f, -5.0f);
    TfhStepDetour(NULL);
    memset(&g_draw_stats, 0, sizeof(g_draw_stats));
    g_registered_screen.draw(NULL, &draw, &in, 0.016f);
    CHECK(SeenDrawText("STANCE: GRADE") && SeenDrawText("PITCH +10.5  ROLL -05.0"),
          "moderate terrain incline reports exact pitch/roll and STANCE: GRADE");

    SetWalkerTerrainAttitude(-14.0f, 15.0f);
    int32_t crit_hp = 420; /* 28% < 30% */
    memcpy(g_mock_hm_recs + 1u * TFH_HM_RECORD_STRIDE + TFH_HM_HEALTH_OFFSET, &crit_hp, 4u);
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
    /* Also sweep camera aim pitch (-25..+25 deg) while watching center 96-unit deadzone */
    for (int aim_p = -25; aim_p <= 25; aim_p += 10) {
        float rad = (float)aim_p * TFH_DEG2RAD;
        memset(g_u_cam.local_poses[0], 0, 64u);
        g_u_cam.local_poses[0][0] = 1.0f;
        g_u_cam.local_poses[0][4] = cosf(rad);
        g_u_cam.local_poses[0][5] = sinf(rad);
        g_u_cam.local_poses[0][7] = -sinf(rad);
        g_u_cam.local_poses[0][8] = cosf(rad);
        g_u_cam.local_poses[0][10] = -4.5f;
        g_u_cam.local_poses[0][11] = 3.8f;
        g_u_cam.local_poses[0][12] = 1.0f;
        g_u_cam.local_poses[0][13] = 1.0f;
        g_u_cam.local_poses[0][14] = 1.0f;
        TfhStepDetour(NULL);
        g_deadzone_watch_active = 1;
        memset(&g_draw_stats, 0, sizeof(g_draw_stats));
        g_registered_screen.draw(NULL, &draw, &in, 0.016f);
        g_deadzone_watch_active = 0;
        CHECK(g_draw_stats.deadzone_violations == 0u,
              "pitch-ladder sweep never intrudes into 96-unit center reticle deadzone");
    }
    CHECK(SeenDrawText("STANCE: TILT WARN") && SeenDrawText("WARNING // HULL CRITICAL // AT-ST INTEGRITY <30%"),
          "steep slope + <30% hull triggers STANCE: TILT WARN and Imperial critical hull alert");

    /* 5. Imperial 0.20s power-down blast-shutter sequence displays POWER DOWN header */
    g_u_avatar.graph.link_parent = 0u;
    TfhStepDetour(NULL);
    CHECK(g_screen_open_state == 0, "AT-ST visor closes on disembark");
    in.closing = 1u;
    memset(&g_draw_stats, 0, sizeof(g_draw_stats));
    CHECK(g_registered_screen.draw(NULL, &draw, &in, 0.08f) == 1 &&
          SeenDrawText("KUAT DRIVE YARDS // AT-ST TACTICAL OPTICS // POWER DOWN"),
          "AT-ST power-down shutter displays KUAT DRIVE YARDS // POWER DOWN header");
    CHECK(g_registered_screen.draw(NULL, &draw, &in, 0.15f) == 0,
          "AT-ST power-down shutter terminates cleanly at 0.0 progress");
}

static void TestAtstDualViewCalibrationHavokRiserCabGuardAndVehicleExclusions(void)
{
    /* A. 2.28x Film-Scale AT-ST F7 1P Canopy calibration (+2.10m fwd, +7.85m up), overhead ceiling riser guard,
     *    +1.42m cab-faceplate collapse rejection, and empire-camera-pullback (-10) wide AT-ST 3P co-existence. */
    ResetHarness(kTfhWalkerResources[0], TFH_ATST_S2C_NODES, 2.0632844f);
    memset(&g_mock_peer_ecp, 0, sizeof(g_mock_peer_ecp));
    g_testPeerQueryBaseOverride = MockPeerQueryBasePose;
    g_ray_plane_mode = 1;
    g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
    /* Simulate empire-atst-writer lifting pilot root into 2.28x cab at [0, 2.0 - 1.077, 6.521]. */
    InitWorldPose(g_u_avatar.world_poses[0], 0.0f, 0.923f, 6.521f);
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);

    /* Frame 1: 3P Tactical co-exists with peer pullback */
    SimulateCombinedCameraStepFrame(1, -4.5f, 3.8f);
    CHECK(!hellforge_tfh_is_first_person_active() && g_screen_open_state == 1, "AT-ST starts in 3P Tactical");

    /* Press F7 -> enters calibrated 2.28x AT-ST 1P armored eye-slit viewport (Y = 2.0 + 2.10 = 4.10m, Z = 7.85m) */
    g_testSimulatedVkDown = 0x76u;
    SimulateCombinedCameraStepFrame(1, -4.5f, 3.8f);
    g_testSimulatedVkDown = 0u;
    CHECK(hellforge_tfh_is_first_person_active() == 1, "AT-ST 1P canopy active in open terrain");
    CHECK_NEAR(g_orig_seen_cam_pose[9], 0.0f, 1e-4f, "AT-ST 1P canopy X = 0.0m");
    CHECK_NEAR(g_orig_seen_cam_pose[10], 2.0f + g_opts.atst_fp_forward_offset, 1e-4f, "AT-ST 1P canopy Y = +4.10m");
    CHECK_NEAR(g_orig_seen_cam_pose[11], g_opts.atst_fp_up_offset, 1e-4f, "AT-ST 1P canopy Z = +7.85m cab slit");

    /* 1. Hangar arch ceiling at Z = 8.00m -> riser ducks Z smoothly to 8.00 - 0.28 = 7.72m (>= 7.40m) */
    g_ray_has_ceil_z = 1;
    g_ray_ceil_z = 8.00f;
    SimulateCombinedCameraStepFrame(1, -4.5f, 3.8f);
    CHECK(hellforge_tfh_is_first_person_active() == 1, "8.00m hangar doorway keeps AT-ST 1P canopy active");
    CHECK_NEAR(g_orig_seen_cam_pose[11], 8.00f - g_opts.wall_safety_margin, 1e-4f,
               "AT-ST overhead riser ducks viewport Z cleanly under 8.00m doorway");

    /* 2. Low cave ceiling / bridge at Z = 6.50m (above 3.9m stock physics, cutting through 2.28x cab!) ->
     *    overhead riser refuses 1P, restores unmodified 3P pose, and marks OPTICS: 3P (1P BLOCKED)! */
    g_ray_ceil_z = 6.50f;
    SimulateCombinedCameraStepFrame(1, -4.5f, 3.8f);
    TfhPoseTelemetry pt;
    TfhSnapshotAllTelemetry(NULL, &pt);
    CHECK(!hellforge_tfh_is_first_person_active() && !pt.first_person && pt.first_person_unavailable,
          "low 6.50m overhang blocks 2.28x AT-ST 1P canopy instead of clipping above cave roof");
    g_ray_has_ceil_z = 0;

    /* 3. Forward cliff wall 2.00m ahead of AT-ST root (Y = 4.00m) -> clamps forward to 4.00 - 0.28 = 3.72m
     *    (1.72m ahead of root >= 1.45m cab faceplate clearance -> stays in 1P!) */
    g_ray_has_wall_y = 1;
    g_ray_wall_y = 4.00f;
    SimulateCombinedCameraStepFrame(1, -4.5f, 3.8f);
    CHECK(hellforge_tfh_is_first_person_active() == 1, "wall at +2.00m clamps cleanly outside +1.42m AT-ST cab");
    CHECK_NEAR(g_orig_seen_cam_pose[10], 4.00f - g_opts.wall_safety_margin, 1e-4f, "clamped AT-ST 1P Y = 3.72m");

    /* 4. Nose-against-wall 1.50m ahead of AT-ST root (Y = 3.50m -> clamped 1.22m < 1.45m inside +1.42m cab!) ->
     *    cab-faceplate guard refuses 1P and restores clean 3P camera! */
    g_ray_wall_y = 3.50f;
    SimulateCombinedCameraStepFrame(1, -4.5f, 3.8f);
    TfhSnapshotAllTelemetry(NULL, &pt);
    CHECK(!hellforge_tfh_is_first_person_active() && !pt.first_person && pt.first_person_unavailable,
          "wall clamp collapsing inside +1.42m AT-ST cab faceplate is rejected to 3P (1P BLOCKED)");

    /* 5. Clear wall -> resumes 1P at (0, 4.10, 7.85); second F7 restores exact 3P base pose */
    g_ray_has_wall_y = 0;
    SimulateCombinedCameraStepFrame(1, -4.5f, 3.8f);
    CHECK(hellforge_tfh_is_first_person_active() == 1 &&
          fabsf(g_orig_seen_cam_pose[10] - 4.10f) < 1e-4f &&
          fabsf(g_orig_seen_cam_pose[11] - 7.85f) < 1e-4f,
          "AT-ST 1P canopy recovers automatically once clear of cliff/overhang");

    g_testSimulatedVkDown = 0x76u;
    SimulateCombinedCameraStepFrame(0, -4.5f, 3.8f);
    g_testSimulatedVkDown = 0u;
    CHECK(!hellforge_tfh_is_first_person_active() && fabsf(g_orig_seen_cam_pose[10] - (-4.5f)) < 1e-4f,
          "F7 toggle out of AT-ST 1P restores exact pre-pullback 3P engine pose");
    g_testPeerQueryBaseOverride = NULL;
    g_ray_plane_mode = 0;

    /* B. Explicit exclusion of FRVs, Extraction Pelicans, Transport/Lambda Shuttles, Tanks, and pelvis-less rigs. */
    static const uint64_t kExcludedCraft[] = {
        0x9B2140378640432EULL, /* M-103 Supply FRV */
        0x2D85BFE3D8717FE5ULL, /* M-104 Incinerator FRV */
        0x75BE82ED8592A6B3ULL, /* Pelican Transport */
        0xEF3A4136B21592CBULL, /* Pelican Gunship (extraction craft) */
        0x8365609B35EF6672ULL, /* Pelican Turret */
        0x8C3D23C34E3C26A1ULL, /* Extraction Pelican shuttle */
        0x3EC790806D0B0540ULL, /* SEAF Transport */
        0xA56F9F7E8CD25D04ULL, /* Mod SEAF Dropship */
        0x18F11A4E18192CFEULL, /* Imperial Lambda Shuttle */
        0x16474112801385B6ULL, /* TD-220 Bastion Mk XVI Tank */
        0xB0C9FAF4AF8903F9ULL, /* TD-110 Maelstrom Tank */
    };
    for (size_t i = 0; i < sizeof(kExcludedCraft) / sizeof(kExcludedCraft[0]); i++) {
        uint32_t test_nodes = (i & 1u) ? TFH_ATST_S2C_NODES : 198u;
        ResetHarness(kExcludedCraft[i], test_nodes, 2.06f);
        g_testExcludedEntityId = kExcludedCraft[i];
        g_api.content = MockExcludedVehicleAsCustomWalkerContent;
        TfhRefreshCustomWalkers();
        CHECK(TfhIsWalkerResource(kExcludedCraft[i]) == 0,
              "FRV / extraction craft / tank resource rejected even if registered as custom entity");

        g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
        g_opts.start_in_first_person = 1;
        g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
        TfhStepDetour(NULL);
        g_testSimulatedVkDown = 0x76u;
        TfhStepDetour(NULL);
        g_testSimulatedVkDown = 0u;
        CHECK(g_screen_open_state == 0 && g_set_pose_calls == 0 && !hellforge_tfh_is_first_person_active(),
              "FRV / extraction craft / tank never opens walker HUD or overrides camera");
    }
    g_testExcludedEntityId = 0ULL;

    /* A 106-node unit lacking TFH_NODE_HASH_WALKER_PELVIS (0x9B115563) must also stay excluded. */
    ResetHarness(kTfhWalkerResources[0], TFH_ATST_S2C_NODES, 2.06f);
    memset(g_u_walker.node_names, 0, sizeof(g_u_walker.node_names));
    g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
    g_opts.start_in_first_person = 1;
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
    TfhStepDetour(NULL);
    CHECK(g_screen_open_state == 0 && g_set_pose_calls == 0 && !hellforge_tfh_is_first_person_active(),
          "106-node rig without walker pelvis bone hash 0x9B115563 is excluded");
}

static int16_t MaxAbsWavSample(const uint8_t* wav, uint32_t frames)
{
    int16_t peak = 0;
    for (uint32_t i = 0u; i < frames; ++i) {
        int16_t s = 0;
        memcpy(&s, wav + 44u + (size_t)i * 2u, sizeof(s));
        int32_t a = (s < 0) ? -(int32_t)s : (int32_t)s;
        if (a > (int32_t)peak) peak = (int16_t)a;
    }
    return peak;
}

static char g_test_mod_folder[512];
static const char* MockModFolderForHotReload(HfMod* m)
{
    (void)m;
    return g_test_mod_folder;
}

static int WriteTextFileForTest(const char* path, const char* text, uint64_t mtime_100ns)
{
    FILE* f = fopen(path, "wb");
    if (!f) return 0;
    size_t len = strlen(text);
    size_t wr = len ? fwrite(text, 1u, len, f) : 0u;
    fclose(f);
    if (wr != len) return 0;
    if (mtime_100ns != 0ULL) {
        HANDLE h = CreateFileA(path, FILE_WRITE_ATTRIBUTES,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) return 0;
        FILETIME ft;
        ft.dwLowDateTime = (DWORD)(mtime_100ns & 0xFFFFFFFFULL);
        ft.dwHighDateTime = (DWORD)(mtime_100ns >> 32);
        BOOL ok = SetFileTime(h, NULL, NULL, &ft);
        CloseHandle(h);
        if (!ok) return 0;
    }
    return 1;
}

static void TestWalkerCockpitHostOptionsHotReloadAndChimeVolume(const char* temp_dir)
{
    char root[512], mods_dir[512], mod_dir[512], ini_path[512], json_path[512];
    if (temp_dir && *temp_dir) {
        snprintf(root, sizeof(root), "%s\\tfh_hotreload", temp_dir);
    } else {
        char sys_tmp[MAX_PATH];
        DWORD n = GetTempPathA((DWORD)sizeof(sys_tmp), sys_tmp);
        snprintf(root, sizeof(root), "%stfh_hotreload_%lu",
                 (n > 0 && n < sizeof(sys_tmp) - 48u) ? sys_tmp : "",
                 (unsigned long)GetCurrentProcessId());
    }
    snprintf(mods_dir, sizeof(mods_dir), "%s\\mods", root);
    snprintf(mod_dir, sizeof(mod_dir), "%s\\mods\\titanfall-walker-hud", root);
    snprintf(ini_path, sizeof(ini_path), "%s\\options.ini", mod_dir);
    snprintf(json_path, sizeof(json_path), "%s\\clonedivers-host-options.json", mods_dir);

    CreateDirectoryA(root, NULL);
    CreateDirectoryA(mods_dir, NULL);
    CreateDirectoryA(mod_dir, NULL);
    DeleteFileA(json_path);

    /* 1. Custom options.ini baseline: opacity 0.62, start_in_first_person=1, dual_view_vk=0x75 (VK_F6) */
    CHECK(WriteTextFileForTest(
              ini_path,
              "[general]\nhud_opacity = 0.62\n[camera]\nstart_in_first_person = true\ndual_view_vk = 0x75\n",
              0ULL) == 1,
          "write custom options.ini baseline");

    ResetHarness(kTfhWalkerResources[0], 198u, 2.06f);
    snprintf(g_test_mod_folder, sizeof(g_test_mod_folder), "%s", mod_dir);
    g_api.mod_folder = MockModFolderForHotReload;
    CHECK(hellforge_mod_init(&g_api, (HfMod*)&g_mod_obj) == 0, "re-init with mod_folder for hot-reload suite");
    tfh_test_bind_engine(
        (uintptr_t)g_mock_exe, (uintptr_t)g_mock_game,
        MockOrigStep, MockSetLocalPose, MockUpdateUnit, MockLookupUnit, MockMainWorld, MockRaycast, 0);

    CHECK_NEAR(g_opts.hud_opacity, 0.62f, 1e-5f, "options.ini hud_opacity loaded as baseline");
    CHECK(g_opts.start_in_first_person == 1 && g_opts.dual_view_vk == 0x75u,
          "options.ini start_in_first_person=1 & dual_view_vk=0x75 loaded as baseline");
    CHECK(g_tfhBootWavReady == 1 && g_tfhBootWavVolPct == 100 && g_tfhBootWavBuildCount == 1u,
          "initial WAV boot chimes synthesized exactly once at 100%");
    int16_t peak_atte_100 = MaxAbsWavSample(g_tfhBootWavAtte, TFH_CHIME_FRAMES);
    int16_t peak_atst_100 = MaxAbsWavSample(g_tfhBootWavAtst, TFH_CHIME_FRAMES);
    /* -14.0 dBFS ceiling in int16 PCM is floor(32767 * 10^(-14/20)) = 6537 */
    CHECK(peak_atte_100 > 500 && peak_atte_100 <= 6537 && peak_atst_100 > 500 && peak_atst_100 <= 6537,
          "100% walker boot chimes well below -14 dBFS ceiling");

    /* Calling TfhEnsureBootChimes again at unchanged volume does NOT regenerate static WAV buffers */
    TfhEnsureBootChimes();
    CHECK(g_tfhBootWavBuildCount == 1u, "unchanged chime volume skips static WAV regeneration");
    const uint8_t* ptr_atte_100 = g_tfhBootWavAtte;
    uint8_t saved_atte_100_pcm[64];
    memcpy(saved_atte_100_pcm, ptr_atte_100 + 44u, sizeof(saved_atte_100_pcm));

    /* Mounted live hot-reload test: start mounted in 1P, then hot-reload walkerStartFirstPerson=false while mounted */
    g_u_avatar.graph.link_parent = g_u_walker.graph.world_poses;
    g_gt_tick((HfMod*)&g_mod_obj, 0.016f, NULL);
    TfhStepDetour(NULL);
    CHECK(g_cam.mounted_prev == 1 && g_cam.first_person == 1, "fresh mount honors initial start_in_first_person=1");

    /* 2. Write clonedivers-host-options.json overriding all 4 cockpit/audio fields -> hot-reloads in <= 2.0s */
    uint64_t t1 = 134100000000000000ULL;
    CHECK(WriteTextFileForTest(
              json_path,
              "{\"format\":1,\"tacticalRadioVolumePct\":25,\"walkerHudOpacityPct\":40,"
              "\"walkerStartFirstPerson\":false,\"walkerToggleVk\":5}",
              t1) == 1,
          "write host options JSON with 25% vol, 40% opacity, 3P start, VK_XBUTTON1 (0x05)");
    TfhPollWalkerRadioPrefGameThread(2.0f);
    CHECK_NEAR(g_opts.hud_opacity, 0.40f, 1e-5f, "hot-reloaded walkerHudOpacityPct=40 -> 0.40f in <= 2.0s");
    CHECK(g_opts.start_in_first_person == 0, "hot-reloaded walkerStartFirstPerson=false -> 0");
    CHECK(g_opts.dual_view_vk == 0x05u, "hot-reloaded walkerToggleVk=0x05 (VK_XBUTTON1)");
    CHECK(g_tfhBootWavVolPct == 25 && g_tfhBootWavBuildCount == 2u, "regenerated boot chimes once on 100% -> 25% change");
    CHECK(g_tfhBootWavAtte != ptr_atte_100 &&
          memcmp(ptr_atte_100 + 44u, saved_atte_100_pcm, sizeof(saved_atte_100_pcm)) == 0,
          "boot chime volume hot-reload switches WAV ring slot without mutating prior async playback buffer");
    TfhStepDetour(NULL);
    CHECK(g_cam.mounted_prev == 1 && g_cam.first_person == 0,
          "mounted walker camera switches live from 1P to 3P within <= 2.0s on walkerStartFirstPerson hot-reload");
    int16_t peak_atte_25 = MaxAbsWavSample(g_tfhBootWavAtte, TFH_CHIME_FRAMES);
    int16_t peak_atst_25 = MaxAbsWavSample(g_tfhBootWavAtst, TFH_CHIME_FRAMES);
    CHECK(peak_atte_25 > 100 && peak_atte_25 < peak_atte_100 / 2 &&
          peak_atst_25 > 100 && peak_atst_25 < peak_atst_100 / 2,
          "25% boot chime amplitude scales down proportionally");

    /* 3. Scale up to 150% -> regenerates once, peaks strictly > 100% and strictly <= -14 dBFS (6537) */
    CHECK(WriteTextFileForTest(
              json_path,
              "{\"format\":1,\"tacticalRadioVolumePct\":150,\"walkerHudOpacityPct\":100,"
              "\"walkerStartFirstPerson\":1,\"walkerToggleVk\":118}",
              t1 + 10000000ULL) == 1,
          "write host options JSON with 150% vol, 100% opacity, 1P start, VK_F7 (0x76)");
    TfhPollWalkerRadioPrefGameThread(2.0f);
    CHECK_NEAR(g_opts.hud_opacity, 1.00f, 1e-5f, "hot-reloaded walkerHudOpacityPct=100 -> 1.00f");
    CHECK(g_opts.start_in_first_person == 1 && g_opts.dual_view_vk == 0x76u, "hot-reloaded 1P=1 & VK_F7");
    CHECK(g_tfhBootWavVolPct == 150 && g_tfhBootWavBuildCount == 3u, "regenerated boot chimes once on 25% -> 150% change");
    int16_t peak_atte_150 = MaxAbsWavSample(g_tfhBootWavAtte, TFH_CHIME_FRAMES);
    int16_t peak_atst_150 = MaxAbsWavSample(g_tfhBootWavAtst, TFH_CHIME_FRAMES);
    CHECK(peak_atte_150 > peak_atte_100 && peak_atte_150 <= 6537 &&
          peak_atst_150 > peak_atst_100 && peak_atst_150 <= 6537,
          "150% walker boot chimes scale up while staying <= -14 dBFS (<= 0.1995f / <= 0.95f)");

    /* 4. Unchanged volume with opacity edit does NOT regenerate WAV buffers */
    CHECK(WriteTextFileForTest(
              json_path,
              "{\"format\":1,\"tacticalRadioVolumePct\":150,\"walkerHudOpacityPct\":75}",
              t1 + 20000000ULL) == 1,
          "write JSON omitting walkerStartFirstPerson & walkerToggleVk while keeping volume 150%");
    TfhPollWalkerRadioPrefGameThread(2.0f);
    CHECK_NEAR(g_opts.hud_opacity, 0.75f, 1e-5f, "hot-reloaded walkerHudOpacityPct=75 -> 0.75f");
    CHECK(g_opts.start_in_first_person == 1 && g_opts.dual_view_vk == 0x75u,
          "omitted JSON walker keys fall back cleanly to options.ini baseline (1P=1, VK_F6=0x75)");
    CHECK(g_tfhBootWavBuildCount == 3u, "opacity-only edit does not regenerate static WAV buffers");

    /* 5. VK_F8 (0x77 = 119) in JSON is rejected fail-closed without clobbering active settings */
    CHECK(WriteTextFileForTest(
              json_path,
              "{\"format\":1,\"walkerToggleVk\":119,\"walkerHudOpacityPct\":20}",
              t1 + 30000000ULL) == 1,
          "write invalid JSON attempting reserved VK_F8 (0x77)");
    TfhPollWalkerRadioPrefGameThread(2.0f);
    CHECK(g_opts.dual_view_vk == 0x75u && fabsf(g_opts.hud_opacity - 0.75f) <= 1e-5f,
          "VK_F8 (0x77) JSON payload rejected fail-closed, preserving prior valid settings");

    /* 6. Deleting clonedivers-host-options.json restores options.ini baseline and 100% chime volume */
    DeleteFileA(json_path);
    TfhPollWalkerRadioPrefGameThread(2.0f);
    CHECK_NEAR(g_opts.hud_opacity, 0.62f, 1e-5f, "deleting host options JSON restores options.ini hud_opacity=0.62");
    CHECK(g_opts.start_in_first_person == 1 && g_opts.dual_view_vk == 0x75u,
          "deleting host options JSON restores options.ini 1P=1 & VK_F6");
    CHECK(g_tfhBootWavVolPct == 100 && g_tfhBootWavBuildCount == 4u,
          "deleting host options JSON restores 100% boot chime volume");

    DeleteFileA(ini_path);
    g_api.mod_folder = NULL;
}

static void TestWalkerBootChimeAndTacticalRadioOptOut(void)
{
    g_tfhTestBootChimes = 0u;
    g_tfhTestLastBootKind = 0;
    g_tfhLastBootChimeMs = 0ULL;
    LONG ep = InterlockedCompareExchange(&g_cacheEpoch, 0, 0);
    InterlockedExchange(&g_walkerTacRadioEnabled, 1L);
    InterlockedExchange(&g_pendingWalkerBootEpoch, ep);
    InterlockedExchange(&g_pendingWalkerBootChime, 1L);
    TfhServiceWalkerRadioGameThread(0.016f, ep);
    CHECK(g_tfhTestBootChimes == 1u && g_tfhTestLastBootKind == 1, "AT-TE mount triggers subtle systems-online chime");
    /* Immediate remount within 90s cooldown stays silent */
    InterlockedExchange(&g_pendingWalkerBootEpoch, ep);
    InterlockedExchange(&g_pendingWalkerBootChime, 2L);
    TfhServiceWalkerRadioGameThread(0.016f, ep);
    CHECK(g_tfhTestBootChimes == 1u, "90s walker boot chime cooldown prevents remount spam");
    /* Opt-out suppresses chime even when cooldown is clear */
    g_tfhLastBootChimeMs = 0ULL;
    InterlockedExchange(&g_walkerTacRadioEnabled, 0L);
    InterlockedExchange(&g_pendingWalkerBootEpoch, ep);
    InterlockedExchange(&g_pendingWalkerBootChime, 2L);
    TfhServiceWalkerRadioGameThread(0.016f, ep);
    CHECK(g_tfhTestBootChimes == 1u, "tacticalRadioComms=false mutes walker boot chime");
    InterlockedExchange(&g_walkerTacRadioEnabled, 1L);
    /* Mission retirement clears pending boot chime and invalidates epoch */
    InterlockedExchange(&g_pendingWalkerBootEpoch, ep);
    InterlockedExchange(&g_pendingWalkerBootChime, 2L);
    TfhRetireMissionTelemetry();
    LONG next_ep = InterlockedCompareExchange(&g_cacheEpoch, 0, 0);
    TfhServiceWalkerRadioGameThread(0.016f, next_ep);
    CHECK(g_tfhTestBootChimes == 1u, "mission retirement clears pending walker boot chime without consuming cooldown");
    InterlockedExchange(&g_pendingWalkerBootEpoch, next_ep);
    InterlockedExchange(&g_pendingWalkerBootChime, 2L);
    TfhServiceWalkerRadioGameThread(0.016f, next_ep);
    CHECK(g_tfhTestBootChimes == 2u && g_tfhTestLastBootKind == 2, "AT-ST mount triggers Kuat targeting-computer chime");
}

int main(int argc, char** argv)
{
    const char* temp_dir = (argc > 1) ? argv[1] : "";
    TestOptionsAndAngles(temp_dir);
    TestHudAppearsBeforeCameraDiscovery();
    TestDismountBeforeOptics();
    TestAtteHudLifecycleTelemetryAndAtstGate();
    TestImperialAtstTargetingVisorPaletteSchematicDeadzoneAndShutdown();
    TestAtstDualViewCalibrationHavokRiserCabGuardAndVehicleExclusions();
    TestRecycledMountAndRider();
    for (int mode = 0; mode < 4; ++mode) TestRiderTurnover(mode);
    TestWalkerMissionSoak();
    TestLateSpawnAndUnavailableReadouts();
    TestPendingOpticsAfterCameraLoss();
    TestMissionEndInRaycast();
    TestDualViewFirstPersonRaycastAndRestore();
    TestRelocated4096EntityManagerRaycastStrideAndPeerCoexistence();
    TestConcurrentTelemetryAndCustomWalkerLocks();
    TestDropCameraHandoffRevalidationWithPeerPullback();
    TestWalkerBootChimeAndTacticalRadioOptOut();
    TestWalkerCockpitHostOptionsHotReloadAndChimeVolume(temp_dir);

    if (g_failed != 0) {
        fprintf(stderr, "titanfall-walker-hud unit suite FAILED (%d / %d)\n", g_failed, g_checks);
        return 1;
    }
    printf("titanfall-walker-hud v0.2.2 unit suite: %d checks run, 0 failed\n", g_checks);
    return 0;
}

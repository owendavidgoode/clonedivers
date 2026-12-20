/* AT-ST Pilot Cab Seat Lift & Lower-Body/Cape Render Suppression implementation. */
#include "atst_pilot_seat.h"
#include "atst_writer_core.h"

#include <float.h>
#include <immintrin.h>
#include <math.h>
#include <string.h>

#define AT_UNIT_REF_OFFSET       0x08u
#define AT_UNIT_RES_PTR_OFFSET   0x30u
#define AT_UNIT_GRAPH_HANDLE_OFF 0x64u
#define AT_UNIT_ASSOC_OFFSET     0x68u
#define AT_UNIT_NODES_OFFSET     0x70u
#define AT_UNIT_TOPO_OFFSET      0x98u
#define AT_UNIT_MESH_CNT_OFFSET  0xC8u
#define AT_UNIT_MESH_ARR_OFFSET  0xD0u
#define AT_UNIT_PARENT_OFFSET    0x1D0u
#define AT_UNIT_CHILD_FIRST      0x1D8u
#define AT_UNIT_CHILD_NEXT       0x1E0u

#define AT_GRAPH_NODE_COUNT_OFF  0x10u
#define AT_GRAPH_LINK_PARENT_OFF 0x18u
#define AT_GRAPH_LOCAL_POSES_OFF 0x20u
#define AT_GRAPH_WORLD_POSES_OFF 0x28u

/* Sorted table of all 32 Compact LEGO lower-body garments (hips, left_leg, right_leg; 3 baked + 29 dynamic). */
static const uint64_t AT_LEGO_LOWER_GARMENTS[32] = {
    0x001A106B352493D5ULL, /* commander_cody_left_leg */
    0x0A09425DA11544D7ULL, /* commander_cody_right_leg */
    0x0ED7F5717E4DF15DULL, /* phase2_501st_hips_bt1 */
    0x174D1DCEB75D16D4ULL, /* cm09_af02_bikini_stormtrooper_hips_brawny */
    0x1E25DAEB99B1A917ULL, /* empire_baked_3 (leg) */
    0x1FC7B7C36F0B1674ULL, /* commander_cody_hips_bt1 */
    0x24105347EBD202F4ULL, /* phase2_212th_hips_bt1 */
    0x29A22CECE5427D2DULL, /* coruscant_guard_hips_bt1 */
    0x322A9A41C3477441ULL, /* coruscant_guard_right_leg */
    0x33F67BDEDFF4B04EULL, /* phase2_212th_hips_bt0 */
    0x3EBFC76341E98F39ULL, /* phase2_212th_left_leg */
    0x4185F04A2DD2FA90ULL, /* phase2_501st_hips_bt0 */
    0x453B56313057297AULL, /* phase1_shiny_hips_bt0 */
    0x4A1DE6A0D1FFC6A7ULL, /* coruscant_guard_left_leg */
    0x4AF7E6656DA96318ULL, /* coruscant_guard_hips_bt0 */
    0x4B330E182EFA97D7ULL, /* cm09_af02_bikini_stormtrooper_left_leg */
    0x4D2F00B6C4929F00ULL, /* empire_baked_5 (hips) */
    0x51E5214EAE73D316ULL, /* phase1_shiny_left_leg */
    0x53D3B2302BF7BC85ULL, /* captain_rex_right_leg */
    0x572650ED5C6665CBULL, /* captain_rex_hips_bt1 */
    0x5A6301820AAAF66BULL, /* phase2_501st_left_leg */
    0x69AD165D13A46FF1ULL, /* cm09_af02_bikini_stormtrooper_hips_lean */
    0x7305FDF48136C05CULL, /* empire_baked_1 (leg) */
    0x75548295338B975AULL, /* phase1_shiny_right_leg */
    0x7604826C8C96A881ULL, /* commander_cody_hips_bt0 */
    0x9588C31DE55D589CULL, /* cm09_af02_bikini_stormtrooper_right_leg */
    0xB26FA103A77BE3F9ULL, /* captain_rex_left_leg */
    0xB850E0612E74845EULL, /* captain_rex_hips_bt0 */
    0xD5024911ADDDFEAAULL, /* phase2_212th_right_leg */
    0xE25339F051883B91ULL, /* phase2_501st_right_leg */
    0xF19F70AF86F4CDB0ULL, /* dp40_tr9_dp11_o44_stormtrooper_hips_lean */
    0xFD1F3953E73C6DFBULL, /* phase1_shiny_hips_bt1 */
};

/* Sorted table of the 47 Compact LEGO upper-body garments (helmet, torso, left_arm, right_arm) — NEVER hidden. */
static const uint64_t AT_LEGO_UPPER_GARMENTS[47] = {
    0x003CC8A527711DA5ULL, 0x0208D1FFFB6C1675ULL, 0x0377EA04BCBD7319ULL, 0x0506E669825C1648ULL,
    0x0593D8E403C51BC2ULL, 0x088772986FCA2B13ULL, 0x09AD5784B873E58FULL, 0x2B507DE741D174E9ULL,
    0x2B7598966411556FULL, 0x2BB094EDBC756963ULL, 0x356EB2A710E33523ULL, 0x37D0A8598D125564ULL,
    0x4249A344A5268033ULL, 0x43840F40D7999C80ULL, 0x48E63F84996BE394ULL, 0x512399E005614901ULL,
    0x590D30736E66432CULL, 0x6B826D06AB7AF07CULL, 0x6FF15ACC991E8A9AULL, 0x7514090FA90DA6F0ULL,
    0x95EC84B1EFA977B3ULL, 0x9E291E101E16DC4FULL, 0xA111DE5354035DD7ULL, 0xA4443F91278A5C5FULL,
    0xA88278A6EA6B3E94ULL, 0xB63D3C0BD23EE274ULL, 0xBAFFF2673EB5CBCAULL, 0xBB11C8041C14C747ULL,
    0xBFDC0F01475D16C8ULL, 0xC11416CC62AA026CULL, 0xC1141B792C1B621AULL, 0xC5BCFEDD0D88A16BULL,
    0xC6369F219C208C0DULL, 0xC6F9903FD728206BULL, 0xC86087DDDF60D9DEULL, 0xCBB536EEDB3005EDULL,
    0xD184172E9096A6C2ULL, 0xD3D41E93EC4C7842ULL, 0xDAB5777BFBBD1A83ULL, 0xDD25333BDF5F0143ULL,
    0xDDCAF179A5CF81B4ULL, 0xDE118AD3932E0A23ULL, 0xE0EEAE016DA8C9EDULL, 0xE79251F8F34D351AULL,
    0xF2EEF185355BAE5EULL, 0xF4AF05AD6D4D73A4ULL, 0xF6F783E1679BA0FDULL,
};

static int bsearch_u64(const uint64_t *arr, size_t n, uint64_t key) {
    if (!key) return 0;
    size_t lo = 0, hi = n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        uint64_t cur = arr[mid];
        if (cur == key) return 1;
        if (cur < key) lo = mid + 1u;
        else hi = mid;
    }
    return 0;
}

int at_is_lego_lower_garment(uint64_t resource_id) {
    return bsearch_u64(AT_LEGO_LOWER_GARMENTS, sizeof(AT_LEGO_LOWER_GARMENTS) / sizeof(AT_LEGO_LOWER_GARMENTS[0]), resource_id);
}

int at_is_any_lego_garment(uint64_t resource_id) {
    return at_is_lego_lower_garment(resource_id) ||
           bsearch_u64(AT_LEGO_UPPER_GARMENTS, sizeof(AT_LEGO_UPPER_GARMENTS) / sizeof(AT_LEGO_UPPER_GARMENTS[0]), resource_id);
}

/* Pinned per-weapon s2c=32 (cockpit) local mount offsets & buried-mesh suppression flags:
 *   EXO-45 Patriot Left  (824b, s2c=100) -> Twin Chin Blasters [ 0.000, +2.581, +6.453 ] (+-0.147m spread)
 *   EXO-45 Patriot Right (08f6, s2c=85)  -> Right Cheek Pod    [ +1.365, +0.699, +7.140 ]
 *   EXO-49 Emancipator R (ff98, s2c=42)  -> Right Chin Cannon  [ +0.137, +2.581, +6.453 ]
 *   EXO-49 Emancipator L (e5f6, s2c=43)  -> Left Chin Cannon   [ -0.137, +2.581, +6.453 ]
 *   EXO-51 Lumberer R    (17c5, s2c=42)  -> Right Chin Cannon  [ +0.137, +2.581, +6.453 ] (hide skinned buried mesh)
 *   EXO-51 Lumberer L    (0736, s2c=43)  -> Left Cheek Pod     [ -1.450, +0.905, +7.264 ] (zero unskinned nodes 3 & 22)
 *   EXO-55 Breakthrough R(df51, s2c=85)  -> Right Chin Cannon  [ +0.137, +2.581, +6.453 ] (hide skinned buried mesh)
 *   EXO-55 Breakthrough L(6548, s2c=100) -> Left Cheek Pod     [ -1.450, +0.905, +7.264 ] (hide skinned buried mesh) */
static const at_weapon_mount_pin AT_WEAPON_MOUNT_PINS[AT_WEAPON_PIN_COUNT] = {
    { AT_WPN_EXO45_LEFT_GATLING_ID,  +0.2979f, +2.8369f, -0.1871f, { -0.0312f, +0.8714f, +0.2979f }, 0u, 0u },
    { AT_WPN_EXO45_RIGHT_ROCKET_ID,  +1.0294f, +0.1281f, +0.9788f, { +0.5096f, +1.6984f, +0.3359f }, 0u, 0u },
    { AT_WPN_EXO49_RIGHT_AC_ID,      -0.5262f, +1.8724f, +0.5590f, { +0.7773f, +1.8359f, +0.6627f }, 0u, 0u },
    { AT_WPN_EXO49_LEFT_AC_ID,       +0.5262f, +1.8724f, +0.5590f, { -0.7773f, +1.8359f, +0.6627f }, 0u, 0u },
    { AT_WPN_EXO51_RIGHT_FLAME_ID,   -0.4355f, +1.6003f, +0.6545f, { +0.8728f, +2.1080f, +0.5720f }, 1u, 0u },
    { AT_WPN_EXO51_LEFT_CANNON_ID,   -1.1418f, +0.8074f, +1.1170f, { -0.5244f, +1.2244f, +0.3080f }, 0u, 1u },
    { AT_WPN_EXO55_RIGHT_WPN_ID,     -0.2702f, +2.7893f, +0.2261f, { +0.4444f, +0.9190f, +0.4067f }, 1u, 0u },
    { AT_WPN_EXO55_LEFT_WPN_ID,      -1.0302f, +0.5941f, +1.3380f, { -0.7454f, +1.4377f, +0.4196f }, 1u, 0u },
};

const at_weapon_mount_pin *at_find_weapon_mount_pin(uint64_t resource_id) {
    if (!resource_id) return NULL;
    for (unsigned i = 0; i < AT_WEAPON_PIN_COUNT; i++) {
        if (AT_WEAPON_MOUNT_PINS[i].resource_id == resource_id) {
            return &AT_WEAPON_MOUNT_PINS[i];
        }
    }
    return NULL;
}

/* A weapon's +Y is the bore, even on the +/-90 degree rolled arm sockets.
 * Solve in parent space and rotate around the lifted muzzle center, not
 * around the child origin. This retains recoil, roll and multi-barrel spread. */
int at_converge_weapon(const at_weapon_mount_pin *pin, const float parent[16],
                       const float target[3], float pose[16]) {
    if (!pin || !parent || !target || !pose) return 0;
    /* SceneGraph stores padded float3s. Match measure_walker even when
     * the final padding lane is zero rather than homogeneous W. */
    at_mat4 p = {0}, inv;
    for (int i = 0; i < 16; ++i) {
        if (!isfinite(parent[i]) || !isfinite(pose[i])) return 0;
        if (i < 12) p.v[i] = parent[(i % 4) * 4 + i / 4];
    }
    p.v[15] = 1;
    if (at_inv_affine(&p, &inv) != AT_OK) return 0;
    double pivot[3], f[3], r[3], u[3];
    double dist2 = 0.0;
    for (int i = 0; i < 3; ++i) {
        pivot[i] = pose[9+i];
        f[i] = inv.v[4*i+3];
        for (int j = 0; j < 3; ++j) {
            pivot[i] += (double)pose[3*j+i] * pin->muzzle[j];
            f[i] += inv.v[4*i+j] * target[j];
        }
        f[i] -= pivot[i];
        dist2 += f[i]*f[i];
    }
    if (!isfinite(dist2) || dist2 < 9.0 || dist2 > 165.0*165.0) return 0;
    double norm = sqrt(dist2);
    for (int i = 0; i < 3; ++i) f[i] /= norm;
    /* Never turn a weapon backwards through the cab when the turret trails a pan. */
    if (f[0]*pose[3] + f[1]*pose[4] + f[2]*pose[5] < 0.35) return 0;
    for (int i = 0; i < 3; ++i) {
        int j = (i+1)%3, k = (i+2)%3;
        r[i] = f[j]*pose[6+k] - f[k]*pose[6+j];
    }
    norm = sqrt(r[0]*r[0] + r[1]*r[1] + r[2]*r[2]);
    if (!isfinite(norm) || norm < 1e-6) return 0;
    for (int i = 0; i < 3; ++i) r[i] /= norm;
    for (int i = 0; i < 3; ++i) {
        int j = (i+1)%3, k = (i+2)%3;
        u[i] = r[j]*f[k] - r[k]*f[j];
        pivot[i] -= r[i]*pin->muzzle[0] + f[i]*pin->muzzle[1] + u[i]*pin->muzzle[2];
        if (!isfinite(pivot[i]) || fabs(pivot[i]) > 32) return 0;
    }
    for (int i = 0; i < 3; ++i) {
        pose[i] = (float)r[i];
        pose[3+i] = (float)f[i];
        pose[6+i] = (float)u[i];
        pose[9+i] = (float)pivot[i];
    }
    return 1;
}

static int p_span_ok(uintptr_t a, size_t n) {
    return a >= 0x10000ULL && a < 0x0000800000000000ULL && n <= 0x0000800000000000ULL - a;
}

static uint32_t p_u32(const unsigned char *p) {
    uint32_t v = 0;
    memcpy(&v, p, sizeof(v));
    return v;
}

static uint64_t p_u64(const unsigned char *p) {
    uint64_t v = 0;
    memcpy(&v, p, sizeof(v));
    return v;
}

static int valid_subpose(const float pose[16]) {
    for (int i = 0; i < 16; ++i) if (!isfinite(pose[i])) return 0;
    return pose[11] != -200.0f;
}

static int pose_matches_12(const float a[16], const float b[16]) {
    for (int i = 0; i < 12; i++) {
        if (!isfinite(a[i]) || !isfinite(b[i]) || fabsf(a[i] - b[i]) > 1e-4f) return 0;
    }
    return 1;
}

static int is_helldiver_leg_or_cape_bone(uint16_t hb) {
    /* 10..20 = r_thigh..r_toe & l_thigh..l_toe; 34..41 = cape_01..cape_08 */
    return (hb >= 10u && hb <= 20u) || (hb >= 34u && hb <= 41u);
}

static int is_helldiver_upper_body_bone(uint16_t hb) {
    /* 21..33 = spine1..chest; 42..94 = clavicles/arms/hands/neck/head; 103..104, 106 = arm/head/spine helpers */
    return (hb >= 21u && hb <= 33u) || (hb >= 42u && hb <= 94u) || hb == 103u || hb == 104u || hb == 106u;
}

static void set_mask_bit(uint64_t *lo, uint64_t *hi, uint32_t bit) {
    if (bit < 64u) *lo |= (1ULL << bit);
    else if (bit < 128u) *hi |= (1ULL << (bit - 64u));
}

static int get_mask_bit(uint64_t lo, uint64_t hi, uint32_t bit) {
    if (bit < 64u) return (int)((lo >> bit) & 1ULL);
    if (bit < 128u) return (int)((hi >> (bit - 64u)) & 1ULL);
    return 0;
}

/* The camera and game passes evaluate the shared skeleton once per walker,
 * so the pilot, both weapons and ground probes use the same measured pose. */
static int measure_walker(const at_rig *rig, const float walker_world_64[AT_S2C_NODES][16],
                          at_render48 cur_s2c[AT_S2C_NODES], at_private_graph *priv) {
    /* Convert Stingray SceneGraph world_poses (row-vector 4x4: right=[0..2], fwd=[4..6], up=[8..10], pos=[12..14])
     * into column-vector row-major at_render48 so at_evaluate_s2c_pair computes the exact 2.28x retargeted cab! */
    for (unsigned k = 0; k < AT_S2C_NODES; k++) {
        const float *m = walker_world_64[k];
        for (unsigned j = 0; j < 16; j++) {
            if (!isfinite(m[j])) return 0;
        }
        cur_s2c[k].v[0]  = m[0]; cur_s2c[k].v[1]  = m[4]; cur_s2c[k].v[2]  = m[8];  cur_s2c[k].v[3]  = m[12];
        cur_s2c[k].v[4]  = m[1]; cur_s2c[k].v[5]  = m[5]; cur_s2c[k].v[6]  = m[9];  cur_s2c[k].v[7]  = m[13];
        cur_s2c[k].v[8]  = m[2]; cur_s2c[k].v[9]  = m[6]; cur_s2c[k].v[10] = m[10]; cur_s2c[k].v[11] = m[14];
    }

    uint32_t saved_csr = _mm_getcsr();
    _mm_setcsr(saved_csr & ~0x6000u); /* FE_TONEAREST for at_evaluate_s2c_pair */
    at_status st = at_evaluate_s2c_pair(rig, cur_s2c, cur_s2c, AT_S2C_NODES, priv);
    _mm_setcsr(saved_csr);
    return st == AT_OK;
}

static int mount_pose(
    const at_private_graph *priv,
    const at_render48 cur_s2c[AT_S2C_NODES],
    uint32_t attach_node,
    float ox,
    float oy,
    float oz,
    const float base_local_pose[16],
    float out_local_pose[16]) {
    if (!base_local_pose || !out_local_pose || attach_node >= AT_S2C_NODES) {
        return 0;
    }
    if (!isfinite(ox) || !isfinite(oy) || !isfinite(oz)) {
        return 0;
    }
    for (int i = 0; i < 16; i++) {
        if (!isfinite(base_local_pose[i])) return 0;
    }
    /* Guard against corrupt/extreme base local offsets while preserving normal mount/seat local rotations. */
    float bx = base_local_pose[9], by = base_local_pose[10], bz = base_local_pose[11];
    if (fabsf(bx) > 3.5f || fabsf(by) > 3.5f || fabsf(bz) > 3.5f) return 0;

    /* Desired world child root from retargeted s2c=32 cockpit + local offset (ox, oy, oz): */
    const at_render48 *cab = &priv->graph[0][AT_S2C_COCKPIT_NODE];
    double target_wx = (double)cab->v[0] * (double)ox +
                       (double)cab->v[1] * (double)oy +
                       (double)cab->v[2] * (double)oz + (double)cab->v[3];
    double target_wy = (double)cab->v[4] * (double)ox +
                       (double)cab->v[5] * (double)oy +
                       (double)cab->v[6] * (double)oz + (double)cab->v[7];
    double target_wz = (double)cab->v[8] * (double)ox +
                       (double)cab->v[9] * (double)oy +
                       (double)cab->v[10] * (double)oz + (double)cab->v[11];

    /* Invert walker_world_64[attach_node] linear 3x3 to map world delta into attach_node's local frame. */
    at_mat4 parent_m, inv_parent;
    if (at_unpack(&cur_s2c[attach_node], &parent_m) != AT_OK ||
        at_inv_affine(&parent_m, &inv_parent) != AT_OK) {
        return 0;
    }

    double dx = target_wx - parent_m.v[3];
    double dy = target_wy - parent_m.v[7];
    double dz = target_wz - parent_m.v[11];

    double lx = inv_parent.v[0] * dx + inv_parent.v[1] * dy + inv_parent.v[2] * dz + (double)bx;
    double ly = inv_parent.v[4] * dx + inv_parent.v[5] * dy + inv_parent.v[6] * dz + (double)by;
    double lz = inv_parent.v[8] * dx + inv_parent.v[9] * dy + inv_parent.v[10] * dz + (double)bz;
    if (!isfinite(lx) || !isfinite(ly) || !isfinite(lz) ||
        fabs(lx) > 32.0 || fabs(ly) > 32.0 || fabs(lz) > 32.0) {
        return 0;
    }

    /* Orthonormalize base 3x3 rotation (Gram-Schmidt) and enforce unit scale {1,1,1} (det == +1.0)
     * so cm_solve_parent in lego-compact-leaf-writer ALWAYS sees a pure proper rotation! */
    double rx = (double)base_local_pose[0], ry = (double)base_local_pose[1], rz = (double)base_local_pose[2];
    double fx = (double)base_local_pose[3], fy = (double)base_local_pose[4], fz = (double)base_local_pose[5];
    double ux = (double)base_local_pose[6], uy = (double)base_local_pose[7], uz = (double)base_local_pose[8];

    double rlen = sqrt(rx * rx + ry * ry + rz * rz);
    if (!isfinite(rlen) || rlen < 0.5 || rlen > 2.0) return 0;
    rx /= rlen; ry /= rlen; rz /= rlen;

    double rf = rx * fx + ry * fy + rz * fz;
    fx -= rf * rx; fy -= rf * ry; fz -= rf * rz;
    double flen = sqrt(fx * fx + fy * fy + fz * fz);
    if (!isfinite(flen) || flen < 0.5 || flen > 2.0) return 0;
    fx /= flen; fy /= flen; fz /= flen;

    /* Right-handed cross product up = right x forward (guarantees det == +1.000000). */
    double cx = ry * fz - rz * fy;
    double cy = rz * fx - rx * fz;
    double cz = rx * fy - ry * fx;
    if (cx * ux + cy * uy + cz * uz < 0.0) {
        /* Refuse improper reflection rather than flipping pilot handedness. */
        return 0;
    }

    out_local_pose[0]  = (float)rx;
    out_local_pose[1]  = (float)ry;
    out_local_pose[2]  = (float)rz;
    out_local_pose[3]  = (float)fx;
    out_local_pose[4]  = (float)fy;
    out_local_pose[5]  = (float)fz;
    out_local_pose[6]  = (float)cx;
    out_local_pose[7]  = (float)cy;
    out_local_pose[8]  = (float)cz;
    out_local_pose[9]  = (float)lx;
    out_local_pose[10] = (float)ly;
    out_local_pose[11] = (float)lz;
    out_local_pose[12] = 1.0f;
    out_local_pose[13] = 1.0f;
    out_local_pose[14] = 1.0f;
    out_local_pose[15] = base_local_pose[15];
    return 1;
}

int at_pilot_compute_cab_local_pose(
    const at_rig *rig,
    const float walker_world_64[AT_S2C_NODES][16],
    uint32_t attach_node,
    float ox,
    float oy,
    float oz,
    const float base_local_pose[16],
    float out_local_pose[16]) {
    at_render48 native[AT_S2C_NODES];
    at_private_graph measured;
    return rig && walker_world_64 && measure_walker(rig, walker_world_64, native, &measured) &&
           mount_pose(&measured, native, attach_node, ox, oy, oz, base_local_pose, out_local_pose);
}

uint32_t at_pilot_collapse_leaf_output(
    void *dst,
    const void *palette,
    const void *map,
    uint32_t count,
    int hide_all,
    uint64_t mask_lo,
    uint64_t mask_hi,
    at_safe_read_fn read_fn,
    void *read_user) {
    if (!dst || !palette || !map || count == 0u || count > 128u || !read_fn) return 0u;
    if (!p_span_ok((uintptr_t)dst, (size_t)count * sizeof(at_render48)) ||
        !p_span_ok((uintptr_t)palette, (size_t)count * sizeof(uint32_t))) {
        return 0u;
    }

    uint32_t pal_buf[128];
    if (read_fn((uintptr_t)palette, pal_buf, (size_t)count * sizeof(uint32_t), read_user) != 0) {
        return 0u;
    }

    uint32_t node_buf[128];
    int hide_flags[128];
    int ref_idx = -1;
    uint32_t to_collapse = 0u;

    for (uint32_t k = 0; k < count; k++) {
        uint32_t p_idx = pal_buf[k];
        if (p_idx >= 128u) return 0u;
        uint32_t n_idx = 0u;
        if (read_fn((uintptr_t)map + (uintptr_t)p_idx * sizeof(uint32_t), &n_idx, sizeof(uint32_t), read_user) != 0) {
            return 0u;
        }
        node_buf[k] = n_idx;
        int h = hide_all ? 1 : get_mask_bit(mask_lo, mask_hi, n_idx);
        hide_flags[k] = h;
        if (h) {
            to_collapse++;
        } else if (ref_idx < 0) {
            ref_idx = (int)k;
        }
    }
    if (to_collapse == 0u) return 0u;
    if (ref_idx < 0) ref_idx = 0;

    at_render48 *out_mats = (at_render48 *)dst;
    const at_render48 *mref = &out_mats[ref_idx];
    for (unsigned i = 0; i < 12u; i++) {
        if (!isfinite(mref->v[i])) return 0u;
    }

    /* Evaluate cab waist collapse anchor in dst's exact (*factor)-transformed render space. */
    float px = mref->v[2]  * AT_PILOT_WAIST_MODEL_Z + mref->v[3];
    float py = mref->v[6]  * AT_PILOT_WAIST_MODEL_Z + mref->v[7];
    float pz = mref->v[10] * AT_PILOT_WAIST_MODEL_Z + mref->v[11];
    if (!isfinite(px) || !isfinite(py) || !isfinite(pz)) return 0u;

    for (uint32_t k = 0; k < count; k++) {
        if (!hide_flags[k]) continue;
        out_mats[k].v[0]  = 0.0f; out_mats[k].v[1]  = 0.0f; out_mats[k].v[2]  = 0.0f; out_mats[k].v[3]  = px;
        out_mats[k].v[4]  = 0.0f; out_mats[k].v[5]  = 0.0f; out_mats[k].v[6]  = 0.0f; out_mats[k].v[7]  = py;
        out_mats[k].v[8]  = 0.0f; out_mats[k].v[9]  = 0.0f; out_mats[k].v[10] = 0.0f; out_mats[k].v[11] = pz;
    }
    (void)node_buf;
    return to_collapse;
}

static uintptr_t unit_scene_graph(at_writer_state *s, uintptr_t unit) {
    if (!s || !p_span_ok(unit, 0xE0u)) return 0u;
    uintptr_t vtbl = 0u;
    if (s->read_fn(unit, &vtbl, sizeof(vtbl), s->read_user) != 0 ||
        vtbl != s->engine_base + AT_RVA_UNIT_VTABLE) {
        return 0u;
    }
    if (s->pilot.unit_graph_override) {
        return s->pilot.unit_graph_override(unit);
    }
    uintptr_t fn_addr = 0u;
    if (!p_span_ok(vtbl + AT_UNIT_VTABLE_GRAPH, sizeof(fn_addr)) ||
        s->read_fn(vtbl + AT_UNIT_VTABLE_GRAPH, &fn_addr, sizeof(fn_addr), s->read_user) != 0 ||
        !p_span_ok(fn_addr, 16u)) {
        return 0u;
    }
    return ((at_unit_graph_fn)fn_addr)(unit);
}

static void collect_unit_hide_meshes(
    at_writer_state *s,
    uintptr_t unit,
    int is_avatar_self,
    uint8_t walker_slot,
    uint32_t walker_epoch,
    at_pilot_hide_entry *out_entries,
    uint32_t *inout_count) {
    if (!s || !out_entries || !inout_count || *inout_count >= AT_MAX_PILOT_HIDE_MESHES) return;
    if (!p_span_ok(unit, 0xE0u)) return;

    unsigned char uhdr[0xD8];
    if (s->read_fn(unit, uhdr, sizeof(uhdr), s->read_user) != 0) return;
    if ((uintptr_t)p_u64(uhdr + 0x00u) != s->engine_base + AT_RVA_UNIT_VTABLE) return;

    uintptr_t res_ptr = (uintptr_t)p_u64(uhdr + AT_UNIT_RES_PTR_OFFSET);
    uint64_t res_id = 0ULL;
    if (!p_span_ok(res_ptr, sizeof(res_id)) || s->read_fn(res_ptr, &res_id, sizeof(res_id), s->read_user) != 0) {
        return;
    }

    uint32_t nodes = p_u32(uhdr + AT_UNIT_NODES_OFFSET);
    uint32_t mesh_cnt = p_u32(uhdr + AT_UNIT_MESH_CNT_OFFSET);
    uintptr_t mesh_arr = (uintptr_t)p_u64(uhdr + AT_UNIT_MESH_ARR_OFFSET);
    uintptr_t assoc = (uintptr_t)p_u64(uhdr + AT_UNIT_ASSOC_OFFSET);
    uint32_t ghandle = p_u32(uhdr + AT_UNIT_GRAPH_HANDLE_OFF);
    if (!nodes || nodes > 128u || !mesh_cnt || mesh_cnt > AT_MAX_UNIT_MESH_ENTRIES ||
        !p_span_ok(mesh_arr, (size_t)mesh_cnt * 16u) || !ghandle || ghandle == 0xFFFFFFu || assoc < 0x10010ULL) {
        return;
    }

    int hide_all = 0;
    uint64_t mask_lo = 0ULL, mask_hi = 0ULL;
    const at_weapon_mount_pin *wpin = at_find_weapon_mount_pin(res_id);

    if (is_avatar_self) {
        if (res_id != AT_HELLDIVER_AVATAR_ID || nodes != AT_HELLDIVER_NODES) return;
        for (uint16_t hb = 10u; hb <= 20u; hb++) set_mask_bit(&mask_lo, &mask_hi, hb);
        for (uint16_t hb = 34u; hb <= 41u; hb++) set_mask_bit(&mask_lo, &mask_hi, hb);
    } else if (wpin && wpin->hide_skinned) {
        hide_all = 1;
        mask_lo = ~0ULL;
        mask_hi = ~0ULL;
    } else if (at_is_lego_lower_garment(res_id)) {
        hide_all = 1;
        mask_lo = ~0ULL;
        mask_hi = ~0ULL;
    } else if (at_is_any_lego_garment(res_id)) {
        /* Compact LEGO helmet / torso / arms stay 100% visible inside the cab. */
        return;
    } else {
        /* Realistic / vanilla child unit (armor, cape, belt/hips): inspect 4-byte topology links to avatar_unit. */
        uintptr_t topo_ptr = (uintptr_t)p_u64(uhdr + AT_UNIT_TOPO_OFFSET);
        struct { uint16_t type; uint16_t parent; } topo[128];
        if (!p_span_ok(topo_ptr, (size_t)nodes * 4u) ||
            s->read_fn(topo_ptr, topo, (size_t)nodes * 4u, s->read_user) != 0) {
            return;
        }
        int has_upper = 0;
        int16_t ext_anchor[128];
        for (uint32_t n = 0; n < nodes; n++) {
            ext_anchor[n] = -1;
            uint32_t cur = n;
            for (unsigned hop = 0; hop < 16u; hop++) {
                uint16_t tp = topo[cur].type;
                uint16_t pr = topo[cur].parent;
                if (tp == 2u) {
                    if (pr < AT_HELLDIVER_NODES) {
                        ext_anchor[n] = (int16_t)pr;
                        if (is_helldiver_upper_body_bone(pr)) has_upper = 1;
                    }
                    break;
                } else if (tp == 1u && pr < cur) {
                    cur = pr;
                } else {
                    break;
                }
            }
        }
        for (uint32_t n = 0; n < nodes; n++) {
            if (ext_anchor[n] < 0) continue;
            uint16_t hb = (uint16_t)ext_anchor[n];
            if (is_helldiver_leg_or_cape_bone(hb) || (hb == 9u && !has_upper)) {
                set_mask_bit(&mask_lo, &mask_hi, n);
            }
        }
    }

    if (!hide_all && mask_lo == 0ULL && mask_hi == 0ULL) return;

    at_render_header rhdr;
    if (!at_read_render_header(assoc - 0x10u, s->read_fn, s->read_user, &rhdr)) return;

    unsigned char raw_entries[AT_MAX_UNIT_MESH_ENTRIES * 16u];
    if (s->read_fn(mesh_arr, raw_entries, (size_t)mesh_cnt * 16u, s->read_user) != 0) return;

    for (uint32_t i = 0; i < mesh_cnt && *inout_count < AT_MAX_PILOT_HIDE_MESHES; i++) {
        uintptr_t desc = (uintptr_t)p_u64(raw_entries + i * 16u);
        if (!p_span_ok(desc, 16u)) continue;
        unsigned char d[16];
        if (s->read_fn(desc, d, sizeof(d), s->read_user) != 0) continue;
        uint32_t mhandle = p_u32(d + 4u);
        uintptr_t massoc = (uintptr_t)p_u64(d + 8u);
        if (massoc != assoc || !mhandle || mhandle == 0xFFFFFFu) continue;

        uintptr_t mobj = 0u;
        if (!at_resolve_render_mesh_obj(&s->reg, &rhdr, mhandle, s->read_fn, s->read_user, &mobj) || !mobj) {
            continue;
        }
        int dup = 0;
        for (uint32_t k = 0; k < *inout_count; k++) {
            if (out_entries[k].mesh == mobj) {
                if (out_entries[k].walker_slot != walker_slot || out_entries[k].walker_epoch != walker_epoch) {
                    out_entries[k].walker_epoch = 0u; /* ambiguous ownership, never publish */
                    dup = 1;
                    break;
                }
                out_entries[k].hide_all |= (uint8_t)hide_all;
                out_entries[k].mask_lo |= mask_lo;
                out_entries[k].mask_hi |= mask_hi;
                dup = 1;
                break;
            }
        }
        if (!dup) {
            at_pilot_hide_entry *e = &out_entries[(*inout_count)++];
            memset(e, 0, sizeof(*e));
            e->mesh = mobj;
            e->walker_slot = walker_slot;
            e->walker_epoch = walker_epoch;
            e->hide_all = (uint8_t)hide_all;
            e->mask_lo = mask_lo;
            e->mask_hi = mask_hi;
        }
    }
}

/* Verifies directly against UnitManager (AT_RVA_UNIT_MANAGER) slot + generation + Unit* identity
 * AND optional engine LOOKUP_UNIT (0x09D8C0) that unit_ref resolves to expected_unit != NULL.
 * Required before EVERY SET_LOCAL_POSE (0x1FCAD0) / UPDATE_UNIT (0x1B2DC0) call because 0x1FCAD0
 * executes `mov r9, [rax]` at +0x1FCAF3 with no NULL check if LOOKUP_UNIT returns NULL on a dead unit. */
static int unit_is_live_in_manager(
    const at_writer_state *s,
    const at_unit_manager_view *mgr,
    int have_mgr,
    uint32_t ref,
    uintptr_t expected_unit) {
    if (!s || !have_mgr || !mgr || ref == 0u || !p_span_ok(expected_unit, 0xE0u)) return 0;
    uint32_t idx = ref & 0x003FFFFFu;
    uint8_t expected_gen = (uint8_t)(ref >> 22);
    if (idx >= mgr->capacity) return 0;

    uint8_t live_gen = 0u;
    uintptr_t live_ptr = 0u;
    if (s->read_fn(mgr->generations + idx, &live_gen, 1u, s->read_user) != 0 || live_gen != expected_gen) {
        return 0;
    }
    if (s->read_fn(mgr->slots + (uintptr_t)idx * 8u, &live_ptr, 8u, s->read_user) != 0 || live_ptr != expected_unit) {
        return 0;
    }

    uintptr_t vtbl = 0u;
    uint32_t live_ref = 0u;
    if (s->read_fn(expected_unit, &vtbl, sizeof(vtbl), s->read_user) != 0 ||
        vtbl != s->engine_base + AT_RVA_UNIT_VTABLE ||
        s->read_fn(expected_unit + AT_UNIT_REF_OFFSET, &live_ref, sizeof(live_ref), s->read_user) != 0 ||
        live_ref != ref) {
        return 0;
    }
    if (s->pilot.lookup_unit && s->pilot.lookup_unit(ref) != expected_unit) {
        return 0;
    }
    return 1;
}

static int unit_matches_resource(const at_writer_state *s, uintptr_t unit_ptr, uint64_t expected_res_id) {
    uintptr_t res_ptr = 0u;
    uint64_t res_id = 0ULL;
    if (!expected_res_id || !p_span_ok(unit_ptr, 0x1E8u) ||
        s->read_fn(unit_ptr + AT_UNIT_RES_PTR_OFFSET, &res_ptr, sizeof(res_ptr), s->read_user) != 0 ||
        !p_span_ok(res_ptr, sizeof(res_id)) ||
        s->read_fn(res_ptr, &res_id, sizeof(res_id), s->read_user) != 0) {
        return 0;
    }
    return res_id == expected_res_id ? 1 : 0;
}

/* Must hold pilot_step_lock. Retire cached visual state without touching a retiring world. */
static void clear_mounts_locked(at_writer_state *s) {
    memset(s->pilot.slots, 0, sizeof(s->pilot.slots));
    memset(s->pilot.weapon_slots, 0, sizeof(s->pilot.weapon_slots));
    s->pilot.last_world = 0u;
    __atomic_store_n(&s->pilot.active_mount_count, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&s->pilot.pending_restore_count, 0u, __ATOMIC_RELEASE);
    if (s->pilot_hide_count > 0u) {
        AcquireSRWLockExclusive(&s->lock);
        s->pilot_hide_count = 0u;
        memset(s->pilot_hide_entries, 0, sizeof(s->pilot_hide_entries));
        at_writer_republish_fast_locked(s);
        ReleaseSRWLockExclusive(&s->lock);
    }
}

void at_writer_disarm_mounts(at_writer_state *s) {
    if (!s) return;
    __atomic_store_n(&s->pilot.mounts_armed, 0u, __ATOMIC_RELEASE);
    AcquireSRWLockExclusive(&s->pilot_step_lock);
    clear_mounts_locked(s);
    ReleaseSRWLockExclusive(&s->pilot_step_lock);
}

/* Called under s->lock. A wreck stays latched until the registry retires
 * this handle. Invalidate any outstanding live leaf or pilot hide masks. */
static void begin_wreck(at_writer_state *s, at_walker_slot *slot) {
    if (slot->wreck.active) return;
    slot->wreck.active = 1;
    slot->wreck.start_ms = GetTickCount64();
    if (!++slot->epoch) ++slot->epoch;
    __atomic_fetch_add(&s->pilot.wrecks, 1u, __ATOMIC_RELAXED);
    at_writer_republish_fast_locked(s);
}

void at_writer_on_kill(at_writer_state *s, uint32_t victim) {
    if (!s || !victim || victim == UINT32_MAX ||
        !__atomic_load_n(&s->pilot.mounts_armed, __ATOMIC_ACQUIRE) ||
        !__atomic_load_n(&s->fast.count, __ATOMIC_ACQUIRE)) return;
    AcquireSRWLockExclusive(&s->lock);
    for (unsigned i = 0; i < AT_MAX_WALKERS; ++i) {
        at_walker_slot *slot = &s->reg.slots[i];
        if (slot->occupied && slot->health.entity == victim) begin_wreck(s, slot);
    }
    ReleaseSRWLockExclusive(&s->lock);
}

void at_writer_step_pilots(at_writer_state *s, uintptr_t explicit_world) {
    if (!s || !__atomic_load_n(&s->ready, __ATOMIC_ACQUIRE)) return;

    uint32_t fast_walkers = __atomic_load_n(&s->fast.count, __ATOMIC_ACQUIRE);
    uint32_t fast_pilot_meshes = __atomic_load_n(&s->fast.pilot_mesh_count, __ATOMIC_ACQUIRE);
    uint32_t fast_mounts = __atomic_load_n(&s->pilot.active_mount_count, __ATOMIC_ACQUIRE);
    uint32_t fast_pending = __atomic_load_n(&s->pilot.pending_restore_count, __ATOMIC_ACQUIRE);
    if (!__atomic_load_n(&s->pilot.mounts_armed, __ATOMIC_ACQUIRE)) {
        if (fast_mounts > 0u || fast_pending > 0u || fast_pilot_meshes > 0u) {
            at_writer_disarm_mounts(s);
        }
        return;
    }
    if (fast_walkers == 0u && fast_pilot_meshes == 0u && fast_mounts == 0u && fast_pending == 0u) {
        return; /* Lock-free 2ns fast path when no AT-ST walkers, pilots, or weapon mounts exist. */
    }
    if (!s->pilot.set_local_pose || !s->pilot.update_unit) return;

    AcquireSRWLockExclusive(&s->pilot_step_lock);
    if (!__atomic_load_n(&s->ready, __ATOMIC_ACQUIRE) ||
        !__atomic_load_n(&s->pilot.mounts_armed, __ATOMIC_ACQUIRE)) {
        clear_mounts_locked(s);
        ReleaseSRWLockExclusive(&s->pilot_step_lock);
        return;
    }

    uintptr_t world = explicit_world ? explicit_world : (s->pilot.main_world ? s->pilot.main_world() : 0u);
    if (!p_span_ok(world, 0x200u) || (s->pilot.last_world != 0u && s->pilot.last_world != world)) {
        clear_mounts_locked(s);
        ReleaseSRWLockExclusive(&s->pilot_step_lock);
        return;
    }
    s->pilot.last_world = world;

    at_unit_manager_view umgr;
    int have_umgr = at_read_unit_manager(&s->reg, s->read_fn, s->read_user, &umgr);

    struct {
        uintptr_t unit;
        uint32_t idx;
        uint8_t gen;
        uint8_t slot;
        uint32_t epoch;
        at_health_ref health;
        uint64_t floor_ms;
    } active_walkers[AT_MAX_WALKERS];
    uint32_t walker_cnt = 0u;

    AcquireSRWLockShared(&s->lock);
    for (unsigned i = 0; i < AT_MAX_WALKERS; i++) {
        if (s->reg.slots[i].occupied && s->reg.slots[i].unit && !s->reg.slots[i].wreck.active) {
            active_walkers[walker_cnt].unit = s->reg.slots[i].unit;
            active_walkers[walker_cnt].idx = s->reg.slots[i].unit_index;
            active_walkers[walker_cnt].gen = s->reg.slots[i].unit_gen;
            active_walkers[walker_cnt].slot = (uint8_t)i;
            active_walkers[walker_cnt].epoch = s->reg.slots[i].epoch;
            active_walkers[walker_cnt].floor_ms = s->reg.slots[i].floor_ms;
            active_walkers[walker_cnt].health = s->reg.slots[i].health;
            walker_cnt++;
        }
    }
    ReleaseSRWLockShared(&s->lock);

    uint8_t slot_seen[AT_MAX_PILOT_SLOTS];
    uint8_t wslot_seen[AT_MAX_WEAPON_SLOTS];
    memset(slot_seen, 0, sizeof(slot_seen));
    memset(wslot_seen, 0, sizeof(wslot_seen));
    at_pilot_hide_entry hide_list[AT_MAX_PILOT_HIDE_MESHES];
    uint32_t hide_count = 0u;

    uintptr_t hm = walker_cnt && s->pilot.health_manager ? s->pilot.health_manager() : 0;
    for (uint32_t wi = 0; wi < walker_cnt && have_umgr; wi++) {
        uintptr_t wunit = active_walkers[wi].unit;
        uint32_t widx = active_walkers[wi].idx;
        uint8_t wgen = active_walkers[wi].gen;
        const uint8_t slot = active_walkers[wi].slot;
        const uint32_t epoch = active_walkers[wi].epoch;
        uint8_t live_wgen = 0u;
        uintptr_t live_wptr = 0u;
        if (widx >= umgr.capacity ||
            s->read_fn(umgr.generations + widx, &live_wgen, 1u, s->read_user) != 0 || live_wgen != wgen ||
            s->read_fn(umgr.slots + (uintptr_t)widx * 8u, &live_wptr, 8u, s->read_user) != 0 || live_wptr != wunit) {
            continue;
        }
        if (hm) {
            uint32_t ref;
            if (s->read_fn(wunit + AT_UNIT_REF_OFFSET, &ref, sizeof(ref), s->read_user) != 0 ||
                (ref & 0x003FFFFFu) != widx || (uint8_t)(ref >> 22) != wgen) continue;
            at_health_ref health = active_walkers[wi].health;
            int dead = at_health_dead(hm, ref, &health, s->read_fn, s->read_user);
            AcquireSRWLockExclusive(&s->lock);
            at_walker_slot *current = &s->reg.slots[slot];
            int valid = current->occupied && current->epoch == epoch && current->unit == wunit;
            if (valid) {
                current->health = health;
                if (dead) begin_wreck(s, current);
            }
            ReleaseSRWLockExclusive(&s->lock);
            if (!valid || dead) continue;
        }
        uintptr_t wgraph = unit_scene_graph(s, wunit);
        if (!p_span_ok(wgraph, 0x30u)) continue;

        uint32_t wnodes = 0u;
        uintptr_t wwposes = 0u;
        if (s->read_fn(wgraph + AT_GRAPH_NODE_COUNT_OFF, &wnodes, sizeof(wnodes), s->read_user) != 0 ||
            wnodes != AT_S2C_NODES ||
            s->read_fn(wgraph + AT_GRAPH_WORLD_POSES_OFF, &wwposes, sizeof(wwposes), s->read_user) != 0 ||
            !p_span_ok(wwposes, (size_t)AT_S2C_NODES * 64u)) {
            continue;
        }

        uintptr_t child = 0u;
        if (s->read_fn(wunit + AT_UNIT_CHILD_FIRST, &child, sizeof(child), s->read_user) != 0) continue;

        uintptr_t visited[AT_MAX_PILOT_CHILDREN];
        uint32_t n_vis = 0u;
        float target[3];
        int aiming = s->pilot.camera_aim && s->pilot.camera_aim(world, wunit, target);
        float walker_w64[AT_S2C_NODES][16];
        at_render48 native[AT_S2C_NODES];
        at_private_graph measured;
        uint64_t now = GetTickCount64();
        int sample = s->pilot.ground_query &&
                     (!active_walkers[wi].floor_ms || now-active_walkers[wi].floor_ms >= 30);
        if (!child && !sample) continue;
        if (s->read_fn(wwposes, walker_w64, sizeof(walker_w64), s->read_user) != 0) continue;
        int measured_ok = measure_walker(&s->rig, walker_w64, native, &measured);
        if (sample) {
            uintptr_t link;
            at_contact feet[2] = {0};
            if (measured_ok &&
                s->read_fn(wgraph + AT_GRAPH_LINK_PARENT_OFF, &link, sizeof(link), s->read_user) == 0 &&
                !link) { /* Do not plant feet while attached to a transport. */
                at_sample_floor(&s->rig, native, measured.graph[0], s->pilot.ground_query(), feet);
            }
            AcquireSRWLockExclusive(&s->lock);
            at_walker_slot *live = &s->reg.slots[slot];
            int owned = live->occupied && live->epoch == epoch && live->unit == wunit;
            if (owned) {
                at_leg_history *legs = &live->leg_history;
                memcpy(legs->floor[1], live->floor_ms ? legs->floor[0] : feet, sizeof(feet));
                memcpy(legs->floor[0], feet, sizeof(feet));
                ++legs->revision;
                live->floor_ms = now;
                __atomic_fetch_add(&s->pilot.grounded_feet,
                    (uint32_t)(feet[0].weight > 0) + (uint32_t)(feet[1].weight > 0), __ATOMIC_RELAXED);
            }
            ReleaseSRWLockExclusive(&s->lock);
            if (!owned) continue;
        }

        while (p_span_ok(child, 0x1E8u) && n_vis < AT_MAX_PILOT_CHILDREN) {
            int cycle = 0;
            for (uint32_t k = 0; k < n_vis; k++) {
                if (visited[k] == child) { cycle = 1; break; }
            }
            if (cycle) break;
            visited[n_vis++] = child;

            uintptr_t next_sib = 0u;
            (void)s->read_fn(child + AT_UNIT_CHILD_NEXT, &next_sib, sizeof(next_sib), s->read_user);

            unsigned char chdr[0xD8];
            uintptr_t cparent = 0u;
            if (s->read_fn(child, chdr, sizeof(chdr), s->read_user) == 0 &&
                (uintptr_t)p_u64(chdr + 0x00u) == s->engine_base + AT_RVA_UNIT_VTABLE &&
                s->read_fn(child + AT_UNIT_PARENT_OFFSET, &cparent, sizeof(cparent), s->read_user) == 0 &&
                cparent == wunit) {

                uint32_t cnodes = p_u32(chdr + AT_UNIT_NODES_OFFSET);
                uintptr_t cres_ptr = (uintptr_t)p_u64(chdr + AT_UNIT_RES_PTR_OFFSET);
                uint64_t cres_id = 0ULL;
                uint32_t cref = p_u32(chdr + AT_UNIT_REF_OFFSET);
                uintptr_t ctopo_ptr = (uintptr_t)p_u64(chdr + AT_UNIT_TOPO_OFFSET);
                struct { uint16_t type; uint16_t parent; } root_topo = {0, 0};

                if (!unit_is_live_in_manager(s, &umgr, have_umgr, cref, child)) {
                    child = next_sib;
                    continue;
                }

                uintptr_t agraph = (cnodes > 0u && cnodes <= 256u) ? unit_scene_graph(s, child) : 0u;
                uintptr_t alink = 0u, alocal = 0u;
                if (cnodes > 0u && cnodes <= 256u && cref != 0u && p_span_ok(cres_ptr, 8u) &&
                    s->read_fn(cres_ptr, &cres_id, 8u, s->read_user) == 0 &&
                    p_span_ok(ctopo_ptr, 4u) &&
                    s->read_fn(ctopo_ptr, &root_topo, 4u, s->read_user) == 0 &&
                    root_topo.type == 2u && root_topo.parent < AT_S2C_NODES &&
                    p_span_ok(agraph, 0x30u) &&
                    s->read_fn(agraph + AT_GRAPH_LINK_PARENT_OFF, &alink, sizeof(alink), s->read_user) == 0 &&
                    alink == wwposes &&
                    s->read_fn(agraph + AT_GRAPH_LOCAL_POSES_OFF, &alocal, sizeof(alocal), s->read_user) == 0 &&
                    p_span_ok(alocal, (size_t)cnodes * 64u)) {

                    const at_weapon_mount_pin *wpin = at_find_weapon_mount_pin(cres_id);
                    int is_pilot = (cres_id == AT_HELLDIVER_AVATAR_ID && cnodes == AT_HELLDIVER_NODES);

                    if (is_pilot || wpin != NULL) {
                        float raw_local[16];
                        if (s->read_fn(alocal, raw_local, sizeof(raw_local), s->read_user) == 0) {
                            if (is_pilot) {
                                int pslot_idx = -1, free_idx = -1;
                                for (unsigned ps = 0; ps < AT_MAX_PILOT_SLOTS; ps++) {
                                    if (s->pilot.slots[ps].active && s->pilot.slots[ps].avatar_unit == child &&
                                        s->pilot.slots[ps].avatar_ref == cref) {
                                        pslot_idx = (int)ps;
                                        break;
                                    }
                                    if (!s->pilot.slots[ps].active && free_idx < 0) free_idx = (int)ps;
                                }
                                if (pslot_idx < 0) pslot_idx = free_idx;

                                if (pslot_idx >= 0) {
                                    at_pilot_slot *pslot = &s->pilot.slots[pslot_idx];
                                    float base_pose[16];
                                    if (pslot->active && pslot->has_written && pslot->world == world &&
                                        pose_matches_12(raw_local, pslot->last_written_pose)) {
                                        memcpy(base_pose, pslot->last_base_pose, sizeof(base_pose));
                                        /* The verified pilot is still attached. If this frame's
                                         * parent pose is unusable, keep the original base for
                                         * recovery or unlink. Only a fresh solve publishes masks. */
                                        if (pslot->walker_unit == wunit) slot_seen[pslot_idx] = 1u;
                                    } else {
                                        memcpy(base_pose, raw_local, sizeof(base_pose));
                                    }

                                    float lifted[16];
                                    if (measured_ok && mount_pose(
                                            &measured, native, root_topo.parent,
                                            AT_PILOT_CAB_OFFSET_X, AT_PILOT_CAB_OFFSET_Y, AT_PILOT_CAB_OFFSET_Z,
                                            base_pose, lifted)) {
                                        s->pilot.set_local_pose(cref, 0, lifted);
                                        s->pilot.update_unit(world, child);

                                        pslot->active = 1u;
                                        pslot->has_written = 1u;
                                        pslot->avatar_ref = cref;
                                        pslot->avatar_unit = child;
                                        pslot->walker_unit = wunit;
                                        pslot->world = world;
                                        memcpy(pslot->last_base_pose, base_pose, sizeof(base_pose));
                                        memcpy(pslot->last_written_pose, lifted, sizeof(lifted));
                                        slot_seen[pslot_idx] = 1u;
                                        __atomic_fetch_add(&s->pilot.lifted_frames, 1u, __ATOMIC_RELAXED);

                                        /* Update attached child units (armor/garments/cape/equipment) & collect lower-body/cape meshes. */
                                        collect_unit_hide_meshes(s, child, 1, slot, epoch, hide_list, &hide_count);
                                        uintptr_t gchild = 0u;
                                        if (s->read_fn(child + AT_UNIT_CHILD_FIRST, &gchild, sizeof(gchild), s->read_user) == 0) {
                                            uintptr_t gvis[AT_MAX_PILOT_CHILDREN];
                                            uint32_t ng = 0u;
                                            while (p_span_ok(gchild, 0x1E8u) && ng < AT_MAX_PILOT_CHILDREN) {
                                                int gcyc = 0;
                                                for (uint32_t k = 0; k < ng; k++) {
                                                    if (gvis[k] == gchild) { gcyc = 1; break; }
                                                }
                                                if (gcyc) break;
                                                gvis[ng++] = gchild;

                                                uintptr_t gnext = 0u;
                                                (void)s->read_fn(gchild + AT_UNIT_CHILD_NEXT, &gnext, sizeof(gnext), s->read_user);

                                                uint32_t gref = 0u;
                                                uintptr_t gparent = 0u;
                                                if (s->read_fn(gchild + AT_UNIT_REF_OFFSET, &gref, sizeof(gref), s->read_user) == 0 &&
                                                    s->read_fn(gchild + AT_UNIT_PARENT_OFFSET, &gparent, sizeof(gparent), s->read_user) == 0 &&
                                                    gparent == child &&
                                                    unit_is_live_in_manager(s, &umgr, have_umgr, gref, gchild)) {
                                                    s->pilot.update_unit(world, gchild);
                                                    collect_unit_hide_meshes(s, gchild, 0, slot, epoch, hide_list, &hide_count);
                                                }
                                                gchild = gnext;
                                            }
                                        }
                                    }
                                }
                            } else if (wpin != NULL) {
                                int wslot_idx = -1, wfree_idx = -1;
                                for (unsigned ws_i = 0; ws_i < AT_MAX_WEAPON_SLOTS; ws_i++) {
                                    if (s->pilot.weapon_slots[ws_i].active &&
                                        s->pilot.weapon_slots[ws_i].weapon_unit == child &&
                                        s->pilot.weapon_slots[ws_i].weapon_ref == cref) {
                                        wslot_idx = (int)ws_i;
                                        break;
                                    }
                                    if (!s->pilot.weapon_slots[ws_i].active && wfree_idx < 0) wfree_idx = (int)ws_i;
                                }
                                if (wslot_idx < 0) wslot_idx = wfree_idx;

                                if (wslot_idx >= 0) {
                                    at_weapon_slot *wslot = &s->pilot.weapon_slots[wslot_idx];
                                    float base_pose[16];
                                    if (wslot->active && wslot->has_written && wslot->world == world &&
                                        pose_matches_12(raw_local, wslot->last_written_pose)) {
                                        memcpy(base_pose, wslot->last_base_pose, sizeof(base_pose));
                                    } else {
                                        memcpy(base_pose, raw_local, sizeof(base_pose));
                                    }

                                    /* Pin the visual root at attachment, then retain animation deltas.
                                     * Keep the absolute base pose untouched for clean unlink. */
                                    float animated[16], lifted[16];
                                    memcpy(animated, base_pose, sizeof(animated));
                                    int attaching = !wslot->active || wslot->walker_unit != wunit;
                                    for (int k = 0; k < 3; k++) {
                                        float rest = attaching ? base_pose[9 + k] : wslot->attached_translation[k];
                                        if (fabsf(rest) > 3.5f) {
                                            animated[9 + k] = NAN;
                                            break;
                                        }
                                        animated[9 + k] -= rest;
                                    }
                                    if (measured_ok && mount_pose(
                                            &measured, native, root_topo.parent,
                                            wpin->ox, wpin->oy, wpin->oz,
                                            animated, lifted)) {
                                        if (attaching) {
                                            memcpy(wslot->attached_translation, &base_pose[9], sizeof(wslot->attached_translation));
                                        }
                                        if (aiming && at_converge_weapon(wpin, walker_w64[root_topo.parent], target, lifted)) {
                                            __atomic_fetch_add(&s->pilot.converged_frames, 1u, __ATOMIC_RELAXED);
                                        }
                                        s->pilot.set_local_pose(cref, 0, lifted);

                                        if (wpin->zero_unskinned_0736 && cnodes > 22u) {
                                            float zero_sub[16];
                                            memset(zero_sub, 0, sizeof(zero_sub));
                                            zero_sub[11] = -200.0f;
                                            if (!wslot->has_zeroed_0736) {
                                                float p3[16], p22[16];
                                                if (s->read_fn(alocal + 3u * 64u, p3, sizeof(p3), s->read_user) == 0 &&
                                                    s->read_fn(alocal + 22u * 64u, p22, sizeof(p22), s->read_user) == 0 &&
                                                    valid_subpose(p3) && valid_subpose(p22)) {
                                                    memcpy(wslot->last_base_pose_3, p3, sizeof(p3));
                                                    memcpy(wslot->last_base_pose_22, p22, sizeof(p22));
                                                    wslot->has_zeroed_0736 = 1u;
                                                }
                                            }
                                            if (wslot->has_zeroed_0736) {
                                                s->pilot.set_local_pose(cref, 3, zero_sub);
                                                s->pilot.set_local_pose(cref, 22, zero_sub);
                                            }
                                        }

                                        s->pilot.update_unit(world, child);

                                        if (wpin->hide_skinned) {
                                            collect_unit_hide_meshes(s, child, 0, slot, epoch, hide_list, &hide_count);
                                        }

                                        wslot->active = 1u;
                                        wslot->has_written = 1u;
                                        wslot->weapon_ref = cref;
                                        wslot->resource_id = cres_id;
                                        wslot->weapon_unit = child;
                                        wslot->walker_unit = wunit;
                                        wslot->world = world;
                                        memcpy(wslot->last_base_pose, base_pose, sizeof(base_pose));
                                        memcpy(wslot->last_written_pose, lifted, sizeof(lifted));
                                        wslot_seen[wslot_idx] = 1u;
                                        __atomic_fetch_add(&s->pilot.weapon_lifted_frames, 1u, __ATOMIC_RELAXED);
                                    }
                                }
                            }
                        }
                    }
                }
            }
            child = next_sib;
        }
    }

    /* Restore base pose ONLY if the previously mounted pilot unit is still LIVE in UnitManager
     * and cleanly unlinked (cur_parent == 0 && cur_link == 0). Retain pending restoration across
     * wreck transition frames while still linked; destroyed units are simply zeroed. */
    uint32_t live_mounts = 0u;
    uint32_t pending_restores = 0u;
    for (unsigned ps = 0; ps < AT_MAX_PILOT_SLOTS; ps++) {
        at_pilot_slot *pslot = &s->pilot.slots[ps];
        if (pslot->active && slot_seen[ps]) {
            live_mounts++;
            continue;
        }
        if (!pslot->active) continue;
        if (pslot->has_written && pslot->world == world &&
            unit_is_live_in_manager(s, &umgr, have_umgr, pslot->avatar_ref, pslot->avatar_unit) &&
            unit_matches_resource(s, pslot->avatar_unit, AT_HELLDIVER_AVATAR_ID)) {
            uintptr_t cur_parent = 0u;
            uintptr_t agraph = unit_scene_graph(s, pslot->avatar_unit);
            uintptr_t cur_link = 0u;
            uintptr_t alocal = 0u;
            float cur_local[16];
            if (p_span_ok(pslot->avatar_unit, 0x1E8u) &&
                s->read_fn(pslot->avatar_unit + AT_UNIT_PARENT_OFFSET, &cur_parent, sizeof(cur_parent), s->read_user) == 0 &&
                p_span_ok(agraph, 0x30u) &&
                s->read_fn(agraph + AT_GRAPH_LINK_PARENT_OFF, &cur_link, sizeof(cur_link), s->read_user) == 0) {
                if (cur_parent != 0u || cur_link != 0u) {
                    pending_restores++;
                    continue;
                }
                if (s->read_fn(agraph + AT_GRAPH_LOCAL_POSES_OFF, &alocal, sizeof(alocal), s->read_user) == 0 &&
                    p_span_ok(alocal, 64u) &&
                    s->read_fn(alocal, cur_local, sizeof(cur_local), s->read_user) == 0 &&
                    pose_matches_12(cur_local, pslot->last_written_pose)) {
                    s->pilot.set_local_pose(pslot->avatar_ref, 0, pslot->last_base_pose);
                    s->pilot.update_unit(world, pslot->avatar_unit);
                }
            }
        }
        memset(pslot, 0, sizeof(*pslot));
    }

    /* Restore base pose ONLY if the previously tracked child weapon unit is still LIVE in UnitManager
     * and cleanly unlinked (cur_parent == 0 && cur_link == 0). Retain pending restoration across
     * wreck transition frames while still linked; destroyed walker weapons are cleared cleanly. */
    float zero_sub_ref[16];
    memset(zero_sub_ref, 0, sizeof(zero_sub_ref));
    zero_sub_ref[11] = -200.0f;
    for (unsigned ws_i = 0; ws_i < AT_MAX_WEAPON_SLOTS; ws_i++) {
        at_weapon_slot *wslot = &s->pilot.weapon_slots[ws_i];
        if (wslot->active && wslot_seen[ws_i]) {
            live_mounts++;
            continue;
        }
        if (!wslot->active) continue;
        if (wslot->has_written && wslot->world == world &&
            unit_is_live_in_manager(s, &umgr, have_umgr, wslot->weapon_ref, wslot->weapon_unit) &&
            unit_matches_resource(s, wslot->weapon_unit, wslot->resource_id)) {
            uint32_t live_nodes = 0u;
            uintptr_t cur_parent = 0u;
            uintptr_t wngraph = unit_scene_graph(s, wslot->weapon_unit);
            uintptr_t cur_link = 0u;
            uintptr_t wnlocal = 0u;
            if (p_span_ok(wslot->weapon_unit, 0x1E8u) &&
                s->read_fn(wslot->weapon_unit + AT_UNIT_NODES_OFFSET, &live_nodes, sizeof(live_nodes), s->read_user) == 0 &&
                s->read_fn(wslot->weapon_unit + AT_UNIT_PARENT_OFFSET, &cur_parent, sizeof(cur_parent), s->read_user) == 0 &&
                p_span_ok(wngraph, 0x30u) &&
                s->read_fn(wngraph + AT_GRAPH_LINK_PARENT_OFF, &cur_link, sizeof(cur_link), s->read_user) == 0) {
                if (cur_parent != 0u || cur_link != 0u) {
                    pending_restores++;
                    continue;
                }
                if (s->read_fn(wngraph + AT_GRAPH_LOCAL_POSES_OFF, &wnlocal, sizeof(wnlocal), s->read_user) == 0 &&
                    p_span_ok(wnlocal, 64u)) {
                    int restored_any = 0;
                    float cur_local[16];
                    if (s->read_fn(wnlocal, cur_local, sizeof(cur_local), s->read_user) == 0 &&
                        pose_matches_12(cur_local, wslot->last_written_pose)) {
                        s->pilot.set_local_pose(wslot->weapon_ref, 0, wslot->last_base_pose);
                        restored_any = 1;
                    }
                    if (wslot->has_zeroed_0736 && live_nodes > 22u && p_span_ok(wnlocal, 23u * 64u)) {
                        float cur_p3[16], cur_p22[16];
                        if (s->read_fn(wnlocal + 3u * 64u, cur_p3, sizeof(cur_p3), s->read_user) == 0 &&
                            pose_matches_12(cur_p3, zero_sub_ref)) {
                            s->pilot.set_local_pose(wslot->weapon_ref, 3, wslot->last_base_pose_3);
                            restored_any = 1;
                        }
                        if (s->read_fn(wnlocal + 22u * 64u, cur_p22, sizeof(cur_p22), s->read_user) == 0 &&
                            pose_matches_12(cur_p22, zero_sub_ref)) {
                            s->pilot.set_local_pose(wslot->weapon_ref, 22, wslot->last_base_pose_22);
                            restored_any = 1;
                        }
                    }
                    if (restored_any) {
                        s->pilot.update_unit(world, wslot->weapon_unit);
                    }
                }
            }
        }
        memset(wslot, 0, sizeof(*wslot));
    }
    __atomic_store_n(&s->pilot.active_mount_count, live_mounts, __ATOMIC_RELEASE);
    __atomic_store_n(&s->pilot.pending_restore_count, pending_restores, __ATOMIC_RELEASE);

    /* Publish pilot & weapon hide table into s->fast under exclusive lock ONLY when changed. */
    int changed = (hide_count != s->pilot_hide_count) ||
                  (hide_count > 0u && memcmp(hide_list, s->pilot_hide_entries, (size_t)hide_count * sizeof(hide_list[0])) != 0);
    if (changed) {
        AcquireSRWLockExclusive(&s->lock);
        s->pilot_hide_count = hide_count;
        memset(s->pilot_hide_entries, 0, sizeof(s->pilot_hide_entries));
        if (hide_count > 0u) {
            memcpy(s->pilot_hide_entries, hide_list, (size_t)hide_count * sizeof(hide_list[0]));
        }
        at_writer_republish_fast_locked(s);
        ReleaseSRWLockExclusive(&s->lock);
    }
    ReleaseSRWLockExclusive(&s->pilot_step_lock);
}

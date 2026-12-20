/* AT-ST film-scale joint-aware kinematics and S2c graph scatter implementation. */
#include "atst_policy.h"

#include <fenv.h>
#include <float.h>
#include <math.h>
#include <string.h>

#define TRY(expr)               \
    do {                        \
        at_status st_ = (expr); \
        if (st_ != AT_OK) {     \
            return st_;         \
        }                       \
    } while (0)

static int overlap(const void *a, size_t an, const void *b, size_t bn) {
    uintptr_t aa = (uintptr_t)a;
    uintptr_t bb = (uintptr_t)b;
    if (!a || !b || !an || !bn) return 0;
    return aa < bb + bn && bb < aa + an;
}

static at_mat4 mat4_identity(void) {
    at_mat4 m;
    memset(&m, 0, sizeof(m));
    m.v[0] = 1.0;
    m.v[5] = 1.0;
    m.v[10] = 1.0;
    m.v[15] = 1.0;
    return m;
}

static double mat3_det(const at_mat4 *m) {
    return m->v[0] * (m->v[5] * m->v[10] - m->v[6] * m->v[9]) -
           m->v[1] * (m->v[4] * m->v[10] - m->v[6] * m->v[8]) +
           m->v[2] * (m->v[4] * m->v[9] - m->v[5] * m->v[8]);
}

static at_status check_affine(const at_mat4 *m) {
    for (unsigned i = 0; i < 16; i++) {
        if (!isfinite(m->v[i])) return AT_NONFINITE;
    }
    if (m->v[12] != 0.0 || m->v[13] != 0.0 || m->v[14] != 0.0 || m->v[15] != 1.0) {
        return AT_AFFINE;
    }
    double d = mat3_det(m);
    if (!isfinite(d)) return AT_NONFINITE;
    if (fabs(d) <= 1e-12) return AT_SINGULAR;
    return AT_OK;
}

static at_mat4 mat4_mul(const at_mat4 *a, const at_mat4 *b) {
    at_mat4 out;
    memset(&out, 0, sizeof(out));
    for (unsigned r = 0; r < 3; r++) {
        for (unsigned c = 0; c < 4; c++) {
            double s = a->v[r * 4 + 0] * b->v[0 * 4 + c] +
                       a->v[r * 4 + 1] * b->v[1 * 4 + c] +
                       a->v[r * 4 + 2] * b->v[2 * 4 + c];
            if (c == 3) s += a->v[r * 4 + 3];
            out.v[r * 4 + c] = s;
        }
    }
    out.v[15] = 1.0;
    return out;
}

at_status at_inv_affine(const at_mat4 *m, at_mat4 *out) {
    if (!m || !out) return AT_ARGUMENT;
    if (overlap(m, sizeof(*m), out, sizeof(*out))) return AT_OVERLAP;
    TRY(check_affine(m));
    double d = mat3_det(m);
    double invd = 1.0 / d;
    at_mat4 inv = mat4_identity();
    inv.v[0] = (m->v[5] * m->v[10] - m->v[6] * m->v[9]) * invd;
    inv.v[1] = (m->v[2] * m->v[9] - m->v[1] * m->v[10]) * invd;
    inv.v[2] = (m->v[1] * m->v[6] - m->v[2] * m->v[5]) * invd;
    inv.v[4] = (m->v[6] * m->v[8] - m->v[4] * m->v[10]) * invd;
    inv.v[5] = (m->v[0] * m->v[10] - m->v[2] * m->v[8]) * invd;
    inv.v[6] = (m->v[2] * m->v[4] - m->v[0] * m->v[6]) * invd;
    inv.v[8] = (m->v[4] * m->v[9] - m->v[5] * m->v[8]) * invd;
    inv.v[9] = (m->v[1] * m->v[8] - m->v[0] * m->v[9]) * invd;
    inv.v[10] = (m->v[0] * m->v[5] - m->v[1] * m->v[4]) * invd;

    double tx = m->v[3], ty = m->v[7], tz = m->v[11];
    inv.v[3] = -(inv.v[0] * tx + inv.v[1] * ty + inv.v[2] * tz);
    inv.v[7] = -(inv.v[4] * tx + inv.v[5] * ty + inv.v[6] * tz);
    inv.v[11] = -(inv.v[8] * tx + inv.v[9] * ty + inv.v[10] * tz);
    TRY(check_affine(&inv));
    *out = inv;
    return AT_OK;
}

at_status at_unpack(const at_render48 *in, at_mat4 *out) {
    if (!in || !out) return AT_ARGUMENT;
    if (overlap(in, sizeof(*in), out, sizeof(*out))) return AT_OVERLAP;
    at_mat4 m = mat4_identity();
    for (unsigned i = 0; i < 12; i++) {
        if (!isfinite(in->v[i])) return AT_NONFINITE;
        m.v[i] = (double)in->v[i];
    }
    TRY(check_affine(&m));
    *out = m;
    return AT_OK;
}

at_status at_pack(const at_mat4 *m, at_render48 *out) {
    if (!m || !out) return AT_ARGUMENT;
    if (overlap(m, sizeof(*m), out, sizeof(*out))) return AT_OVERLAP;
    if (fegetround() != FE_TONEAREST) return AT_NUMERIC;
    TRY(check_affine(m));
    at_render48 p;
    at_mat4 check = mat4_identity();
    for (unsigned k = 0; k < 12; k++) {
        if (!isfinite(m->v[k])) return AT_NONFINITE;
        if (fabs(m->v[k]) > (double)FLT_MAX) return AT_NUMERIC;
        float fv = (fabs(m->v[k]) < (double)FLT_MIN) ? 0.0f : (float)m->v[k];
        if (!isfinite(fv)) return AT_NONFINITE;
        if (fabsf(fv) < FLT_MIN) fv = 0.0f;
        p.v[k] = fv;
        check.v[k] = (double)fv;
    }
    TRY(check_affine(&check));
    *out = p;
    return AT_OK;
}

static at_status number32(float *x) {
    if (!isfinite(*x)) return AT_NONFINITE;
    if (fabsf(*x) < FLT_MIN) *x = 0.0f;
    return AT_OK;
}

static at_status mul32(float a, float b, float *out) {
    if (!isfinite(a) || !isfinite(b)) return AT_NONFINITE;
    if (fabsf(a) < FLT_MIN) a = 0.0f;
    if (fabsf(b) < FLT_MIN) b = 0.0f;
    volatile float v = a * b;
    float fv = v;
    TRY(number32(&fv));
    *out = fv;
    return AT_OK;
}

static at_status add32(float a, float b, float *out) {
    if (!isfinite(a) || !isfinite(b)) return AT_NONFINITE;
    if (fabsf(a) < FLT_MIN) a = 0.0f;
    if (fabsf(b) < FLT_MIN) b = 0.0f;
    volatile float v = a + b;
    float fv = v;
    TRY(number32(&fv));
    *out = fv;
    return AT_OK;
}

at_status at_compose48(const at_render48 *a, const at_render48 *b, at_render48 *out) {
    if (!a || !b || !out) return AT_ARGUMENT;
    if (overlap(out, sizeof(*out), a, sizeof(*a)) || overlap(out, sizeof(*out), b, sizeof(*b))) {
        return AT_OVERLAP;
    }
    if (fegetround() != FE_TONEAREST) return AT_NUMERIC;
    for (unsigned i = 0; i < 12; i++) {
        if (!isfinite(a->v[i]) || !isfinite(b->v[i])) return AT_NONFINITE;
    }
    at_render48 res;
    for (unsigned r = 0; r < 3; r++) {
        for (unsigned c = 0; c < 4; c++) {
            float t0 = 0.0f, t1 = 0.0f, t2 = 0.0f, sum = 0.0f;
            TRY(mul32(a->v[r * 4 + 0], b->v[0 * 4 + c], &t0));
            TRY(mul32(a->v[r * 4 + 1], b->v[1 * 4 + c], &t1));
            TRY(mul32(a->v[r * 4 + 2], b->v[2 * 4 + c], &t2));
            TRY(add32(t0, t1, &sum));
            TRY(add32(sum, t2, &sum));
            if (c == 3) TRY(add32(sum, a->v[r * 4 + 3], &sum));
            res.v[r * 4 + c] = sum;
        }
    }
    at_mat4 verify;
    TRY(at_unpack(&res, &verify));
    *out = res;
    return AT_OK;
}

static double vec3_norm(const at_mat4 *m) {
    double x = m->v[3], y = m->v[7], z = m->v[11];
    return sqrt(x * x + y * y + z * z);
}

at_status at_rig_init(
    at_rig *out,
    const uint16_t parent[AT_JOINTS],
    const uint32_t hash[AT_JOINTS],
    const at_mat4 native_local[AT_JOINTS],
    const at_mat4 authored_local[AT_JOINTS]) {
    if (!out || !parent || !hash || !native_local || !authored_local) return AT_ARGUMENT;
    at_rig r;
    memset(&r, 0, sizeof(r));
    for (unsigned i = 0; i < AT_JOINTS; i++) {
        if (parent[i] > i) return AT_HIERARCHY;
        if (i > 0 && parent[i] >= i) return AT_HIERARCHY;
        r.parent[i] = parent[i];
        r.hash[i] = hash[i];
        TRY(check_affine(&native_local[i]));
        TRY(check_affine(&authored_local[i]));
        r.native_local[i] = native_local[i];
        r.authored_local[i] = authored_local[i];
        if (i == 0u) {
            r.ratio[i] = AT_FILM_SCALE_STRIDE;
        } else {
            double nn = vec3_norm(&native_local[i]);
            double aa = vec3_norm(&authored_local[i]);
            if (!isfinite(nn) || !isfinite(aa)) return AT_NONFINITE;
            if (nn <= 1e-8 && aa > 1e-8) return AT_RATIO;
            r.ratio[i] = (nn > 1e-8) ? (aa / nn) : 1.0;
        }
        if (r.ratio[i] < 0.1 || r.ratio[i] > 10.0 || !isfinite(r.ratio[i])) return AT_RATIO;
        if (i == 0u || r.parent[i] == i) {
            r.auth_world_198[i] = r.authored_local[i];
        } else {
            r.auth_world_198[i] = mat4_mul(&r.auth_world_198[r.parent[i]], &r.authored_local[i]);
        }
        TRY(check_affine(&r.auth_world_198[i]));
    }
    for (unsigned b = 0; b < AT_SKIN_BONES_COUNT; b++) {
        unsigned j = AT_SKIN_ORIG_JOINTS[b];
        if (j >= AT_JOINTS) return AT_MAPPING;
        TRY(at_inv_affine(&r.auth_world_198[j], &r.inv_auth_world_skin[b]));
    }
    *out = r;
    return AT_OK;
}

at_status at_rig_init_pinned(at_rig *out) {
    if (!out) return AT_ARGUMENT;
    at_mat4 nat[AT_JOINTS];
    at_mat4 auth[AT_JOINTS];
    for (unsigned i = 0; i < AT_JOINTS; i++) {
        nat[i] = mat4_identity();
        auth[i] = mat4_identity();
        for (unsigned k = 0; k < 12; k++) {
            nat[i].v[k] = (double)AT_NAT_LOCAL_198[i][k];
            auth[i].v[k] = (double)AT_AUTH_LOCAL_198[i][k];
        }
    }
    return at_rig_init(out, AT_PARENT_198, AT_HASH_198, nat, auth);
}

static at_status compute_world(
    unsigned i,
    const at_rig *rig,
    const at_mat4 local[AT_JOINTS],
    at_mat4 world_out[AT_JOINTS],
    unsigned char done[AT_JOINTS]) {
    if (done[i]) return AT_OK;
    unsigned p = rig->parent[i];
    if (p == i) {
        world_out[i] = local[i];
    } else {
        TRY(compute_world(p, rig, local, world_out, done));
        world_out[i] = mat4_mul(&world_out[p], &local[i]);
    }
    TRY(check_affine(&world_out[i]));
    done[i] = 1;
    return AT_OK;
}

/* Fitted to r59 patch 1038, all four walker variants. Hip pins sit at the
 * inner chassis contact. The opposing knee and ankle drums have slightly
 * different authored centers. Rotating their rigid halves about the midpoint
 * preserves rest and bounds the offset by the original rim separation. */
static const struct {
    double hip[3], knee[3], ankle[3];
} hinges[2] = {
    {{ .9350, -1.8291, 4.9290}, { 1.6067, -2.66245, 4.6216}, { 1.5600, -1.8912, .5084}},
    {{-.9350, -1.8201, 4.9382}, {-1.6359, -2.8032,  4.5783}, {-1.5637, -1.8916, .45115}}
};

static void v3_sub(const double a[3], const double b[3], double out[3]) {
    out[0] = a[0] - b[0];
    out[1] = a[1] - b[1];
    out[2] = a[2] - b[2];
}

static double v3_dot(const double a[3], const double b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static double v3_len(const double a[3]) {
    return sqrt(v3_dot(a, a));
}

static void transform_point(const at_mat4 *m, const double p[3], double out[3]) {
    for (unsigned k = 0; k < 3; ++k)
        out[k] = v3_dot(&m->v[4*k], p) + m->v[4*k+3];
}

static double smoothstep(double t) {
    t = fmin(1.0, fmax(0.0, t));
    return t*t*(3.0-2.0*t);
}

static void v3_cross(const double a[3], const double b[3], double out[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

static void mat3_mul_v3(const double r[9], const double v[3], double out[3]) {
    out[0] = r[0] * v[0] + r[1] * v[1] + r[2] * v[2];
    out[1] = r[3] * v[0] + r[4] * v[1] + r[5] * v[2];
    out[2] = r[6] * v[0] + r[7] * v[1] + r[8] * v[2];
}

static at_status mat3_orthonormalize_from_mat4(const at_mat4 *m, double r_out[9]) {
    if (mat3_det(m) <= 1e-8) return AT_SINGULAR;
    double c0[3] = { m->v[0], m->v[4], m->v[8] };
    double c1[3] = { m->v[1], m->v[5], m->v[9] };
    double n0 = v3_len(c0);
    if (!isfinite(n0) || n0 <= 1e-8) return AT_SINGULAR;
    c0[0] /= n0; c0[1] /= n0; c0[2] /= n0;

    double d01 = v3_dot(c0, c1);
    c1[0] -= d01 * c0[0];
    c1[1] -= d01 * c0[1];
    c1[2] -= d01 * c0[2];
    double n1 = v3_len(c1);
    if (!isfinite(n1) || n1 <= 1e-8) return AT_SINGULAR;
    c1[0] /= n1; c1[1] /= n1; c1[2] /= n1;

    double c2[3];
    v3_cross(c0, c1, c2);
    r_out[0] = c0[0]; r_out[1] = c1[0]; r_out[2] = c2[0];
    r_out[3] = c0[1]; r_out[4] = c1[1]; r_out[5] = c2[1];
    r_out[6] = c0[2]; r_out[7] = c1[2]; r_out[8] = c2[2];
    return AT_OK;
}

/* Map the authored X axle and a link's YZ direction to a posed frame.
 * Using the same axle for both links prevents independent twist during turns. */
static void link_rotation(const double axle[3], const double direction[3],
                          const double rest[3], double length, double r[9]) {
    double perpendicular[3];
    v3_cross(axle, direction, perpendicular);
    const double y = rest[1] / length, z = rest[2] / length;
    for (unsigned i = 0; i < 3; ++i) {
        r[3*i]   = axle[i];
        r[3*i+1] = y * direction[i] - z * perpendicular[i];
        r[3*i+2] = z * direction[i] + y * perpendicular[i];
    }
}

static at_mat4 mat4_from_rt(const double r[9], const double t[3]) {
    at_mat4 m = mat4_identity();
    m.v[0] = r[0]; m.v[1] = r[1]; m.v[2]  = r[2];  m.v[3]  = t[0];
    m.v[4] = r[3]; m.v[5] = r[4]; m.v[6]  = r[5];  m.v[7]  = t[1];
    m.v[8] = r[6]; m.v[9] = r[7]; m.v[10] = r[8];  m.v[11] = t[2];
    return m;
}

/* Rigid motion taking an authored pin to its posed position. */
static at_mat4 pin_motion(const double r[9], const double rest[3], const double posed[3]) {
    double rotated[3], offset[3];
    mat3_mul_v3(r, rest, rotated);
    v3_sub(posed, rotated, offset);
    return mat4_from_rt(r, offset);
}

/* Preserve the axle through the lateral pole. The unmodified projection can
 * reverse in a fraction of a millimeter. Store only exact pose witnesses.
 * An out-of-order frame starts from its own previous input, never another
 * actor. No frame count or wall clock enters the angular budget. */
static int same_leg_direction(const at_leg_frame *leg, const double ray[3], const double right[3]) {
    return leg->valid && !memcmp(leg->ray, ray, sizeof(leg->ray)) &&
           !memcmp(leg->right, right, sizeof(leg->right));
}

static void track_axle(const at_leg_history *history, at_leg_history *next,
                       unsigned t, unsigned side, const double ray[3], const double right[3],
                       double normal[3], double *magnitude) {
    at_leg_frame *out = &next->legs[t][side];
    const at_leg_frame *prior = &next->legs[1][side];
    if (t) {
        prior = &history->legs[0][side];
        if (!same_leg_direction(prior, ray, right)) prior = &history->legs[1][side];
    }
    if (same_leg_direction(prior, ray, right)) {
        *out = *prior;
        if (prior->adjusting) {
            memcpy(normal, prior->normal, sizeof(prior->normal));
            *magnitude = 1;
        }
        return;
    }
    out->valid = 1;
    for (unsigned i = 0; i < 3; ++i) {
        out->ray[i] = ray[i];
        out->right[i] = right[i];
        out->normal[i] = normal[i]/(*magnitude);
    }
    if (t || !prior->valid) return;
    const double before = v3_dot(prior->right, prior->ray), after = v3_dot(right, ray);
    if (!prior->adjusting && fabs(before) < .97 && fabs(after) < .97) return;
    double delta[3], turn[3];
    v3_sub(prior->ray, ray, delta);
    v3_sub(prior->right, right, turn);
    const double moved = v3_len(delta) + v3_len(turn);
    if (moved > .30) return; /* discontinuous input */
    /* Shortest transport from the prior target plane to the current one. */
    const double k = v3_dot(prior->normal, ray)/(1 + v3_dot(prior->ray, ray));
    double a[3], b[3];
    for (unsigned i = 0; i < 3; ++i) a[i] = prior->normal[i] - k*(prior->ray[i] + ray[i]);
    v3_cross(ray, a, b);
    const double theta = atan2(v3_dot(b, out->normal), v3_dot(a, out->normal));
    /* Outside the pole cap the projection stretches angles by at most
     * 1/sqrt(1-.97^2), about 4.1. Six allows recovery with movement.
     * Cap the correction at eight degrees on any single draw. */
    const double limit = fmin(.14, 6*moved);
    if (fabs(theta) <= limit) return;
    const double co = cos(limit), si = copysign(sin(limit), theta);
    for (unsigned i = 0; i < 3; ++i) normal[i] = co*a[i] + si*b[i];
    *magnitude = v3_len(normal);
    for (unsigned i = 0; i < 3; ++i) out->normal[i] = normal[i]/(*magnitude);
    out->adjusting = 1;
}

/* Three hits, at the rear corners and toe of the actual 2.28x foot, define
 * a plane in walker space. Never issue a physics query on a skin-job thread. */
void at_sample_floor(const at_rig *rig, const at_render48 native[AT_S2C_NODES],
                     const at_render48 measured[AT_S2C_NODES], at_ground_ray_fn ray,
                     at_contact feet[2]) {
    memset(feet, 0, 2*sizeof(*feet));
    at_mat4 root, inv_root;
    if (!rig || !native || !measured || !ray || at_unpack(&native[0], &root) != AT_OK ||
        at_inv_affine(&root, &inv_root) != AT_OK) return;
    for (unsigned side = 0; side < 2; ++side) {
        unsigned b = side ? 6 : 3, node = AT_SKIN_BONES[b];
        at_mat4 foot, small;
        if (at_unpack(&measured[node], &foot) != AT_OK || at_unpack(&native[node], &small) != AT_OK) continue;
        at_mat4 sole = mat4_mul(&foot, &rig->inv_auth_world_skin[b]);
        at_mat4 native_local = mat4_mul(&inv_root, &small);
        double swing = native_local.v[11] - (side ? .22191 : .22080);
        if (swing >= .24) continue;
        const double center = side ? -1.56 : 1.56;
        const double probe[3][2] = {{center-.42, -1.67}, {center+.42, -1.67}, {center, .06}};
        double points[3][3];
        unsigned n = 0;
        for (; n < 3; ++n) {
            float from[3], dir[3] = {0, 0, -1}, hit[16] = {0};
            for (unsigned j = 0; j < 3; ++j) {
                const double *row = sole.v + 4*j;
                from[j] = (float)(row[0]*probe[n][0] + row[1]*probe[n][1] + row[3]);
            }
            /* Cover the full upward capture range without probing farther
             * down across a ledge (still 85 cm below the measured sole). */
            from[2] += .80f;
            if (ray(AT_GROUND_QUERY_ID, from, dir, 1.65f, 0, hit, 1) <= 0 ||
                !isfinite(hit[0]) || !isfinite(hit[1]) || !isfinite(hit[2]) ||
                fabsf(hit[0]-from[0]) > .025f || fabsf(hit[1]-from[1]) > .025f ||
                hit[2] > from[2] || hit[2] < from[2]-1.65f) break;
            for (unsigned j = 0; j < 3; ++j) {
                const double *row = inv_root.v + 4*j;
                points[n][j] = row[0]*hit[0] + row[1]*hit[1] + row[2]*hit[2] + row[3];
            }
        }
        if (n != 3) continue;
        double a[3], bvec[3], normal[3];
        v3_sub(points[1], points[0], a);
        v3_sub(points[2], points[0], bvec);
        v3_cross(a, bvec, normal);
        double len = v3_len(normal);
        if (!isfinite(len) || len < .25 || normal[2] < .86*len) continue;
        for (int k = 0; k < 3; ++k) feet[side].normal[k] = normal[k]/len;
        feet[side].offset = v3_dot(feet[side].normal, points[0]);
        /* Let the native stance release smoothly as a foot lifts. */
        feet[side].weight = smoothstep((.24-swing)/.14);
    }
}

static void plant_ankle(const at_contact *floor, double sole_depth, const double hip[3],
                        double max_span, double ankle[3], double rot[9]) {
    if (floor->weight <= 0 || floor->weight > 1 || floor->normal[2] < .86) return;
    double dz = (floor->offset + sole_depth - v3_dot(floor->normal, ankle)) / floor->normal[2];
    if (!isfinite(dz) || fabs(dz) > .80) return; /* drop, cliff or discontinuous hit */
    double up[3], forward[3] = {rot[1], rot[4], rot[7]}, right[3];
    for (int k = 0; k < 3; ++k)
        up[k] = rot[3*k+2]*(1-floor->weight) + floor->normal[k]*floor->weight;
    double length = v3_len(up);
    if (!isfinite(length) || length < .5) return;
    for (int k = 0; k < 3; ++k) up[k] /= length;
    v3_cross(forward, up, right);
    length = v3_len(right);
    if (!isfinite(length) || length < .5) return;
    for (int k = 0; k < 3; ++k) right[k] /= length;
    v3_cross(up, right, forward);
    for (int k = 0; k < 3; ++k) {
        rot[3*k] = right[k];
        rot[3*k+1] = forward[k];
        rot[3*k+2] = up[k];
    }
    /* An extended stride can push the contact outside the reach sphere.
     * The ordinary radial IK clamp would lift the pad back off the plane.
     * Shorten only the excess travel along that plane, then blend out. */
    double target[3];
    v3_sub(ankle, hip, target);
    target[2] += dz;
    const double d2 = v3_dot(target, target);
    if (d2 > max_span*max_span) {
        const double depth = v3_dot(target, floor->normal);
        const double tangent2 = d2 - depth*depth;
        if (tangent2 > 1e-12) {
            const double scale = sqrt(fmax(0, max_span*max_span - depth*depth)/tangent2);
            for (int k = 0; k < 3; ++k) {
                double along = depth*floor->normal[k];
                target[k] = along + scale*(target[k]-along);
            }
        }
    }
    for (int k = 0; k < 3; ++k) ankle[k] += (hip[k]+target[k]-ankle[k])*floor->weight;
}

/* Both gait and collapse use the same two links and physical axle. Motion
 * maps authored model coordinates to posed coordinates, before scattering. */
static at_status at_lock_single_leg(at_mat4 motion[AT_SKIN_BONES_COUNT], unsigned side,
    double h_ankle_star[3], double rft[9], const at_mat4 *reference,
    const at_leg_history *history, at_leg_history *next, unsigned t) {
    const double *h_hip_0 = hinges[side].hip, *h_knee_0 = hinges[side].knee;
    const double *h_ankle_0 = hinges[side].ankle;
    double h_hip[3];
    transform_point(&motion[0], h_hip_0, h_hip);

    /* Solve in the hinge plane. Each rigid link has a fixed lateral
     * offset along the common axle. Only its YZ projection can flex. */
    double upper[3], lower[3], target[3];
    v3_sub(h_knee_0, h_hip_0, upper);
    v3_sub(h_ankle_0, h_knee_0, lower);
    const double l1 = sqrt(upper[1]*upper[1] + upper[2]*upper[2]);
    const double l2 = sqrt(lower[1]*lower[1] + lower[2]*lower[2]);
    const double lateral = upper[0] + lower[0];
    const double max_reach = l1+l2-.02;
    if (history) {
        /* Patch 1038 pad references at 11/23 mm plus 39 mm of seating
         * along the fitted normal for bevels and uneven ground. */
        double depth = h_ankle_0[2] - (side ? .062 : .050);
        plant_ankle(&history->floor[t][side], depth, h_hip,
                    sqrt(max_reach*max_reach + lateral*lateral), h_ankle_star, rft);
    }
    v3_sub(h_ankle_star, h_hip, target);
    const double distance = v3_len(target);
    if (!isfinite(distance) || l1 <= 0.02 || l2 <= 0.02) return AT_SINGULAR;
    double reach = sqrt(fmax(0.0, distance*distance - lateral*lateral));
    reach = fmin(max_reach, fmax(fabs(l2-l1)+0.02, reach));

    /* Choose the axle nearest the chassis X axis that leaves the required
     * lateral displacement. Coincident or sideways targets use chassis down. */
    double ray[3], normal[3];
    for (unsigned i = 0; i < 3; ++i)
        ray[i] = distance > 1e-8 ? target[i]/distance : -motion[0].v[4*i+2];
    const double right[3] = {reference->v[0], reference->v[4], reference->v[8]};
    const double dot = v3_dot(right, ray);
    for (unsigned i = 0; i < 3; ++i) normal[i] = right[i] - dot*ray[i];
    double magnitude = v3_len(normal);
    if (magnitude < 1e-5) {
        const double forward[3] = {motion[0].v[1], motion[0].v[5], motion[0].v[9]};
        v3_cross(ray, forward, normal);
        magnitude = v3_len(normal);
        if (magnitude < 1e-8) return AT_SINGULAR;
    }

    if (history && distance > 1e-8)
        track_axle(history, next, t, side, ray, right, normal, &magnitude);
    const double span = sqrt(reach*reach + lateral*lateral);
    double axle[3], down[3], rear[3];
    for (unsigned i = 0; i < 3; ++i) {
        const double n = normal[i]/magnitude;
        axle[i] = (lateral*ray[i] + reach*n)/span;
        down[i] = (reach*ray[i] - lateral*n)/span;
    }
    v3_cross(down, axle, rear);
    const double along = (l1*l1 + reach*reach - l2*l2)/(2.0*reach);
    const double bend = sqrt(fmax(0.0, l1*l1 - along*along));
    double h_knee[3], h_ankle[3], thigh[3], shin[3];
    for (unsigned i = 0; i < 3; ++i) {
        thigh[i] = (along*down[i] + bend*rear[i])/l1;
        shin[i] = ((reach-along)*down[i] - bend*rear[i])/l2;
        h_knee[i] = h_hip[i] + upper[0]*axle[i] + l1*thigh[i];
        h_ankle[i] = h_hip[i] + span*ray[i];
    }

    double r_th[9], r_sh[9];
    link_rotation(axle, thigh, upper, l1, r_th);
    link_rotation(axle, shin, lower, l2, r_sh);

    motion[1+3*side] = pin_motion(r_th, h_hip_0, h_hip);
    motion[2+3*side] = pin_motion(r_sh, h_knee_0, h_knee);
    motion[3+3*side] = pin_motion(rft, h_ankle_0, h_ankle);
    return AT_OK;
}

/* Measure excursion along root up. Root travel, including stairs and the
 * decoded joint-0 stride, must never enter the gait correction. */
static double lift_above_rest(const at_mat4 *root, const double up[3],
                              const double rest[3], const double posed[3]) {
    double baseline[3], delta[3];
    transform_point(root, rest, baseline);
    v3_sub(posed, baseline, delta);
    return v3_dot(delta, up);
}

static at_status at_lock_digitigrade_legs(const at_rig *rig, at_mat4 world[AT_JOINTS],
                                          const at_leg_history *history, at_leg_history *next, unsigned t) {
    at_mat4 motion[AT_SKIN_BONES_COUNT];
    double up[3] = {world[0].v[2], world[0].v[6], world[0].v[10]};
    double length = v3_len(up), bob = 0;
    if (!isfinite(length) || length < 1e-8) return AT_SINGULAR;
    for (unsigned k = 0; k < 3; ++k) up[k] /= length;

    /* Keep 64% of the pelvis bob. Apply the same correction to the cab,
     * leaving the original FK feet available as independent stride targets.
     * Decoded clips contain a small scale error even on the two body bones. */
    for (unsigned b = 0; b <= 7; b += 7) {
        unsigned j = AT_SKIN_ORIG_JOINTS[b];
        at_mat4 raw = mat4_mul(&world[j], &rig->inv_auth_world_skin[b]);
        double r[9], rest[3], posed[3];
        TRY(mat3_orthonormalize_from_mat4(&raw, r));
        for (unsigned k = 0; k < 3; ++k) {
            rest[k] = rig->auth_world_198[j].v[4*k+3];
            posed[k] = world[j].v[4*k+3];
        }
        if (!b) bob = lift_above_rest(world, up, rest, posed);
        for (unsigned k = 0; k < 3; ++k) posed[k] -= .36*bob*up[k];
        motion[b] = pin_motion(r, rest, posed);
    }
    for (unsigned side = 0; side < 2; ++side) {
        unsigned b = 3+3*side, j = AT_SKIN_ORIG_JOINTS[b];
        at_mat4 raw = mat4_mul(&world[j], &rig->inv_auth_world_skin[b]);
        const double *rest = hinges[side].ankle;
        double rft[9], offset[3], ankle[3];
        TRY(mat3_orthonormalize_from_mat4(&raw, rft));
        for (unsigned k = 0; k < 3; ++k) offset[k] = rest[k] - rig->auth_world_198[j].v[4*k+3];
        /* Chassis rotation keeps toe pitch from levering the ankle upward. */
        for (unsigned k = 0; k < 3; ++k)
            ankle[k] = world[j].v[4*k+3] + v3_dot(&motion[0].v[4*k], offset);

        double lift = lift_above_rest(world, up, rest, ankle);
        if (lift > 0) {
            double hip[3], down[3];
            transform_point(&motion[0], hinges[side].hip, hip);
            v3_sub(hip, ankle, down);
            /* Ease in over 10 cm. Fade out near hip height so track_axle
             * sees the original direction through the lateral crossing. */
            double weight = smoothstep(lift/.10) * smoothstep((v3_dot(down, up)-.25)/1.75);
            double softened = .62*lift / sqrt(1.0 + lift*lift/9.0);
            for (unsigned k = 0; k < 3; ++k) ankle[k] += weight*(softened-lift)*up[k];
        }
        TRY(at_lock_single_leg(motion, side, ankle, rft, &motion[0], history, next, t));
    }
    for (unsigned b = 0; b < AT_SKIN_BONES_COUNT; ++b) {
        unsigned j = AT_SKIN_ORIG_JOINTS[b];
        world[j] = mat4_mul(&motion[b], &rig->auth_world_198[j]);
        TRY(check_affine(&world[j]));
    }
    return AT_OK;
}

at_status at_retarget_pair(const at_rig *rig, const at_pair *pair, at_retarget_result *out) {
    return at_retarget_pair_tracked(rig, pair, out, NULL);
}

at_status at_retarget_pair_tracked(const at_rig *rig, const at_pair *pair,
                                    at_retarget_result *out, at_leg_history *history) {
    if (!rig || !pair || !out) return AT_ARGUMENT;
    if (history && (overlap(history, sizeof(*history), out, sizeof(*out)) ||
                    overlap(history, sizeof(*history), pair, sizeof(*pair)) ||
                    overlap(history, sizeof(*history), rig, sizeof(*rig)))) return AT_OVERLAP;
    if (overlap(out, sizeof(*out), rig, sizeof(*rig)) ||
        overlap(out, sizeof(*out), pair, sizeof(*pair))) {
        return AT_OVERLAP;
    }
    if (fegetround() != FE_TONEAREST) return AT_NUMERIC;

    at_retarget_result res;
    memset(&res, 0, sizeof(res));
    at_leg_history next = {0};
    if (history) memcpy(next.floor, history->floor, sizeof(next.floor));
    for (unsigned n = 0; n < 2; n++) {
        const unsigned t = history ? 1u - n : n;
        const at_pose *pose = (t == 0) ? &pair->current : &pair->previous;
        at_mat4 scaled_local[AT_JOINTS];
        unsigned char done[AT_JOINTS];
        memset(done, 0, sizeof(done));

        for (unsigned i = 0; i < AT_JOINTS; i++) {
            TRY(check_affine(&pose->local[i]));
            scaled_local[i] = pose->local[i];
            for (unsigned k = 3; k < 12; k += 4) {
                double delta = pose->local[i].v[k] - rig->native_local[i].v[k];
                scaled_local[i].v[k] = rig->authored_local[i].v[k] + rig->ratio[i] * delta;
            }
            TRY(check_affine(&scaled_local[i]));
        }
        for (unsigned i = 0; i < AT_JOINTS; i++) {
            TRY(compute_world(i, rig, scaled_local, res.world[t], done));
        }
        TRY(at_lock_digitigrade_legs(rig, res.world[t], history, &next, t));
        for (unsigned i = 0; i < AT_JOINTS; i++) {
            TRY(at_pack(&res.world[t][i], &res.packed[t][i]));
        }
    }
    if (history) {
        next.revision = history->revision + 1;
        *history = next;
    }
    *out = res;
    return AT_OK;
}

static at_status check_unit_rot_frame(const at_mat4 *m) {
    if (mat3_det(m) <= 0.0) return AT_AFFINE;
    for (unsigned a = 0; a < 3; a++) {
        for (unsigned b = 0; b < 3; b++) {
            double gram = 0.0;
            for (unsigned k = 0; k < 3; k++) {
                gram += m->v[k * 4 + a] * m->v[k * 4 + b];
            }
            if (fabs(gram - (a == b ? 1.0 : 0.0)) > 2e-5) return AT_AFFINE;
        }
    }
    return AT_OK;
}

/* Pad, chin and cab extremities in authored model space. The side and rear
 * limits come from the walk fixture vertices transformed by the skin binds.
 * A turned cab can land on one of these before its chin reaches the ground. */
static const struct {
    unsigned bone;
    double point[3];
} wreck_supports[] = {
    {3, {1.49, .22, .011}}, {3, {1.56, -2.06, 0}},
    {6, {-1.49, .18, .023}}, {6, {-1.56, -2.06, 0}},
    {7, {-.14, 2.588, 5.85}}, {7, {.171, 2.582, 6.385}},
    {7, {1.36, .184, 7.05}}, {7, {1.062, .488, 7.614}},
    {7, {.90, -1.476, 6.65}}, {7, {.69, -1.64, 7.35}},
    {7, {-1.056, -1.97, 6.70}}, {7, {-2.494, -.92, 7.43}},
    {7, {-2.336, -.505, 7.35}}, {7, {-1.44, .906, 7.26}},
    {0, {-.024, .107, 5.66}}, {0, {-.585, .059, 5.416}}
};
enum { PAD_COUNT = 4, SUPPORT_COUNT = sizeof(wreck_supports)/sizeof(wreck_supports[0]) };

static at_status wreck_pose(const at_mat4 start[AT_SKIN_BONES_COUNT], double ms,
                            double base, double pivot_y, double list,
                            at_mat4 motion[AT_SKIN_BONES_COUNT], at_mat4 *tip) {
    /* Let the chassis give way before falling. Solve back to the captured
     * ankle pins, using each last live thigh axle even at the lateral pole. */
    double fold = smoothstep(ms/620);
    for (unsigned b = 0; b <= 7; b += 7) {
        motion[b] = start[b];
        motion[b].v[7] += .45*fold;
        motion[b].v[11] -= .95*fold;
    }
    for (unsigned side = 0; side < 2; ++side) {
        unsigned b = 3+3*side;
        double ankle[3], rft[9];
        transform_point(&start[b], hinges[side].ankle, ankle);
        TRY(mat3_orthonormalize_from_mat4(&start[b], rft));
        TRY(at_lock_single_leg(motion, side, ankle, rft, &start[b-2], NULL, NULL, 0));
    }

    /* Build speed into contact at 900 ms. One damped rock ends at 1180 ms.
     * The fall and both ends of the rebound have zero endpoint velocity. */
    double u = fmax(0, (ms-100)/800);
    double settle = fmin(1, fmax(0, (ms-900)/280));
    double pulse = 4*settle*(1-settle);
    double rock = pulse*pulse*(1-.75*settle);
    double roll = list*(smoothstep(u)-.08*rock);
    double cr = cos(roll), sr = sin(roll);

    /* Roll first. A hull point reaches a pad when cot(pitch) = dy/dz.
     * Find the first hull point to meet the lowest pad, accounting for
     * the actual stride instead of tipping every wreck by the same angle. */
    double y[SUPPORT_COUNT], z[SUPPORT_COUNT];
    double first = -DBL_MAX;
    for (unsigned i = 0; i < SUPPORT_COUNT; ++i) {
        double p[3];
        transform_point(&motion[wreck_supports[i].bone], wreck_supports[i].point, p);
        y[i] = p[1];
        z[i] = cr*p[2] - sr*p[0];
        if (i < PAD_COUNT) continue;
        double last = DBL_MAX;
        for (unsigned j = 0; j < PAD_COUNT; ++j) {
            double dz = z[i]-z[j];
            if (dz > 1e-8) last = fmin(last, (y[i]-y[j])/dz);
        }
        if (last != DBL_MAX) first = fmax(first, last);
    }
    if (first == -DBL_MAX) return AT_AFFINE;
    double impact = atan2(1, first);
    double pitch = impact*(smoothstep(u*u)-.06*rock);
    double c = cos(pitch), s = sin(pitch), bottom = DBL_MAX;
    for (unsigned i = 0; i < SUPPORT_COUNT; ++i) bottom = fmin(bottom, c*z[i] - s*y[i]);

    *tip = mat4_identity();
    tip->v[0] = cr;    tip->v[2] = sr;     tip->v[3] = -sr*base;
    tip->v[4] = -s*sr; tip->v[5] = c;      tip->v[6] = s*cr;
    tip->v[7] = pivot_y*(1-c) - s*cr*base;
    tip->v[8] = -c*sr; tip->v[9] = -s;     tip->v[10] = c*cr;
    tip->v[11] = base-bottom;
    return AT_OK;
}

/* Ragdoll joints may separate by metres. Only the cached live pose (or a
 * late join's first usable root and bind pose) drives the private wreck. */
at_status at_wreck_graph(const at_rig *rig, at_wreck *wreck, uint64_t now_ms,
                         const at_render48 *cur, const at_render48 *prev, at_private_graph *out) {
    if (!rig || !wreck || !wreck->active || !cur || !prev || !out) return AT_ARGUMENT;
    if (fegetround() != FE_TONEAREST) return AT_NUMERIC;
    at_wreck seed = *wreck;
    at_mat4 root, inv_root, start[AT_SKIN_BONES_COUNT];
    TRY(at_unpack(seed.valid ? &seed.root : cur, &root));
    TRY(check_unit_rot_frame(&root));
    TRY(at_inv_affine(&root, &inv_root));
    for (unsigned b = 0; b < AT_SKIN_BONES_COUNT; ++b) {
        if (!seed.valid) {
            at_mat4 bind = mat4_mul(&root, &rig->auth_world_198[AT_SKIN_ORIG_JOINTS[b]]);
            TRY(at_pack(&bind, &seed.bones[b]));
        }
        at_mat4 saved;
        TRY(at_unpack(&seed.bones[b], &saved));
        TRY(check_unit_rot_frame(&saved));
        at_mat4 local = mat4_mul(&inv_root, &saved);
        start[b] = mat4_mul(&local, &rig->inv_auth_world_skin[b]);
    }
    double base = DBL_MAX, pivot_y = -DBL_MAX;
    for (unsigned i = 0; i < PAD_COUNT; ++i) {
        double p[3];
        transform_point(&start[wreck_supports[i].bone], wreck_supports[i].point, p);
        base = fmin(base, p[2]);
        pivot_y = fmax(pivot_y, p[1]);
    }
    double parity = fmod(floor(root.v[3]) + floor(root.v[7]), 2.0);
    double list = (parity == 0 ? 1 : -1) * (12.0 * 3.141592653589793 / 180.0);
    double age = now_ms > seed.start_ms ? (double)(now_ms - seed.start_ms) : 0;
    at_private_graph result = {0};
    for (unsigned t = 0; t < 2; ++t) {
        memcpy(result.graph[t], t ? prev : cur, AT_S2C_NODES * sizeof(*cur));
        double ms = age-16*t;
        if (ms <= 0) {
            for (unsigned b = 0; b < AT_SKIN_BONES_COUNT; ++b)
                result.graph[t][AT_SKIN_BONES[b]] = seed.bones[b];
            continue;
        }
        at_mat4 tip, motion[AT_SKIN_BONES_COUNT];
        TRY(wreck_pose(start, ms, base, pivot_y, list, motion, &tip));
        at_mat4 frame = mat4_mul(&root, &tip);
        for (unsigned b = 0; b < AT_SKIN_BONES_COUNT; ++b) {
            at_mat4 local = mat4_mul(&motion[b], &rig->auth_world_198[AT_SKIN_ORIG_JOINTS[b]]);
            at_mat4 rigid = mat4_mul(&frame, &local), packed;
            at_render48 *dst = &result.graph[t][AT_SKIN_BONES[b]];
            TRY(at_pack(&rigid, dst));
            TRY(at_unpack(dst, &packed));
            TRY(check_unit_rot_frame(&packed));
        }
    }
    if (!seed.valid) {
        seed.root = cur[0];
        seed.valid = 1;
        *wreck = seed;
    }
    *out = result;
    return AT_OK;
}

at_status at_scatter(
    const at_leaf_plan *plan,
    const at_retarget_result *retarget,
    at_private_graph *out) {
    if (!plan || !retarget || !out) return AT_ARGUMENT;
    if (overlap(out, sizeof(*out), plan, sizeof(*plan)) ||
        overlap(out, sizeof(*out), retarget, sizeof(*retarget))) {
        return AT_OVERLAP;
    }
    if (fegetround() != FE_TONEAREST) return AT_NUMERIC;
    if (!plan->graph_count || plan->graph_count > AT_GRAPH_CAP ||
        plan->previous_count != plan->graph_count ||
        plan->bones != AT_SKIN_BONES_COUNT ||
        plan->protected_count > AT_S2C_NODES) {
        return AT_MAPPING;
    }

    uint8_t slot_used[AT_GRAPH_CAP];
    memset(slot_used, 0, sizeof(slot_used));
    for (unsigned i = 0; i < plan->bones; i++) {
        if (plan->map[i] >= plan->graph_count || plan->joint[i] >= AT_JOINTS || plan->used[i] > 1u) {
            return AT_MAPPING;
        }
        if (plan->used[i]) {
            if (slot_used[plan->map[i]]) return AT_MAPPING;
            slot_used[plan->map[i]] = 1u;
        }
    }
    for (unsigned i = 0; i < plan->protected_count; i++) {
        if (plan->protected_slot[i] >= plan->graph_count || slot_used[plan->protected_slot[i]]) {
            return AT_MAPPING;
        }
    }

    for (unsigned t = 0; t < 2; t++) {
        at_render48 frame;
        TRY(at_pack(&plan->model_to_graph[t], &frame));
        at_mat4 frame_q;
        TRY(at_unpack(&frame, &frame_q));
        TRY(check_unit_rot_frame(&frame_q));

        for (unsigned b = 0; b < plan->bones; b++) {
            if (!plan->used[b]) continue;
            at_render48 world_packed;
            TRY(at_pack(&retarget->world[t][plan->joint[b]], &world_packed));
            TRY(at_compose48(&frame, &world_packed, &out->graph[t][plan->map[b]]));
        }
    }
    return AT_OK;
}

void at_init_s2c_plan(at_leaf_plan *plan, const at_mat4 *model_cur, const at_mat4 *model_prev) {
    memset(plan, 0, sizeof(*plan));
    plan->graph_count = AT_S2C_NODES;
    plan->previous_count = AT_S2C_NODES;
    plan->bones = AT_SKIN_BONES_COUNT;
    for (unsigned b = 0; b < AT_SKIN_BONES_COUNT; b++) {
        plan->map[b] = AT_SKIN_BONES[b];
        plan->joint[b] = AT_SKIN_ORIG_JOINTS[b];
        plan->used[b] = 1u;
    }
    for (unsigned k = 0; k < AT_S2C_NODES; k++) {
        /* All functional non-weighted sockets stay untouched at native graph slots. */
        int is_skin = 0;
        for (unsigned b = 0; b < AT_SKIN_BONES_COUNT; b++) {
            if (AT_SKIN_BONES[b] == k) {
                is_skin = 1;
                break;
            }
        }
        if (!is_skin && AT_S2C_IS_PROTECTED[k]) {
            plan->protected_slot[plan->protected_count++] = k;
        }
    }
    plan->model_to_graph[0] = model_cur ? *model_cur : mat4_identity();
    plan->model_to_graph[1] = model_prev ? *model_prev : mat4_identity();
}

at_status at_evaluate_s2c_pair(
    const at_rig *rig,
    const at_render48 *cur_s2c,
    const at_render48 *prev_s2c,
    uint32_t node_count,
    at_private_graph *out) {
    return at_evaluate_s2c_tracked(rig, cur_s2c, prev_s2c, node_count, out, NULL);
}

at_status at_evaluate_s2c_tracked(const at_rig *rig, const at_render48 *cur_s2c,
    const at_render48 *prev_s2c, uint32_t node_count, at_private_graph *out, at_leg_history *history) {
    if (!rig || !cur_s2c || !prev_s2c || !out) return AT_ARGUMENT;
    if (history && (overlap(history, sizeof(*history), out, sizeof(*out)) ||
                    overlap(history, sizeof(*history), rig, sizeof(*rig)) ||
                    overlap(history, sizeof(*history), cur_s2c, AT_S2C_NODES * sizeof(*cur_s2c)) ||
                    overlap(history, sizeof(*history), prev_s2c, AT_S2C_NODES * sizeof(*prev_s2c)))) return AT_OVERLAP;
    if (node_count != AT_S2C_NODES) return AT_COUNT;
    if (fegetround() != FE_TONEAREST) return AT_NUMERIC;

    at_pair poses;
    at_mat4 g_unpacked[2][AT_S2C_NODES];
    at_mat4 inv_g[AT_S2C_NODES];

    for (unsigned t = 0; t < 2; t++) {
        const at_render48 *src = (t == 0) ? cur_s2c : prev_s2c;
        at_pose *pose = (t == 0) ? &poses.current : &poses.previous;

        /* Unpack all 106 runtime S2c nodes and pre-fill collapsed leaves with native rest. */
        for (unsigned i = 0; i < AT_JOINTS; i++) {
            pose->local[i] = rig->native_local[i];
        }
        for (unsigned k = 0; k < AT_S2C_NODES; k++) {
            TRY(at_unpack(&src[k], &g_unpacked[t][k]));
            TRY(at_inv_affine(&g_unpacked[t][k], &inv_g[k]));
        }

        /* G[0] acts as model_to_graph[t]; joint 0 local relative to model root is Identity. */
        pose->local[0] = mat4_identity();
        for (unsigned k = 1; k < AT_S2C_NODES; k++) {
            unsigned p = AT_S2C_PARENT[k];
            unsigned orig_j = AT_S2C_ORIG_JOINT[k];
            if (p == k) {
                pose->local[orig_j] = mat4_mul(&inv_g[0], &g_unpacked[t][k]);
            } else {
                pose->local[orig_j] = mat4_mul(&inv_g[p], &g_unpacked[t][k]);
            }
            TRY(check_affine(&pose->local[orig_j]));
        }
    }

    at_retarget_result retarg;
    at_leg_history next;
    if (history) next = *history;
    TRY(at_retarget_pair_tracked(rig, &poses, &retarg, history ? &next : NULL));

    at_private_graph next_graph;
    memset(&next_graph, 0, sizeof(next_graph));
    memcpy(next_graph.graph[0], cur_s2c, AT_S2C_NODES * sizeof(at_render48));
    memcpy(next_graph.graph[1], prev_s2c, AT_S2C_NODES * sizeof(at_render48));

    at_leaf_plan plan;
    at_init_s2c_plan(&plan, &g_unpacked[0][0], &g_unpacked[1][0]);
    TRY(at_scatter(&plan, &retarg, &next_graph));

    if (history) *history = next;
    *out = next_graph;
    return AT_OK;
}

const char *at_status_name(at_status s) {
    static const char *const names[] = {
        "OK", "ARGUMENT", "COUNT", "HASH", "HIERARCHY", "NONFINITE", "AFFINE",
        "SINGULAR", "RATIO", "NUMERIC", "OVERLAP", "TEMPORAL", "MAPPING",
        "LAYOUT", "PALETTE", "FRAME_UNKNOWN", "PIN"
    };
    unsigned idx = (unsigned)s;
    return idx < (unsigned)(sizeof(names) / sizeof(names[0])) ? names[idx] : "UNKNOWN";
}

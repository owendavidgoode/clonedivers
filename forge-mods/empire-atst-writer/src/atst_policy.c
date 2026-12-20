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

/* Each rigid link has a fixed lateral offset along the common axle.
 * Only its YZ projection can flex. Sampling and IK use the same limits. */
typedef struct {
    double upper[3], lower[3], l1, l2, lateral, min_reach, max_reach;
} leg_geometry;

static leg_geometry measure_leg(unsigned side) {
    leg_geometry leg;
    v3_sub(hinges[side].knee, hinges[side].hip, leg.upper);
    v3_sub(hinges[side].ankle, hinges[side].knee, leg.lower);
    leg.l1 = sqrt(leg.upper[1]*leg.upper[1] + leg.upper[2]*leg.upper[2]);
    leg.l2 = sqrt(leg.lower[1]*leg.lower[1] + leg.lower[2]*leg.lower[2]);
    leg.lateral = leg.upper[0] + leg.lower[0];
    leg.min_reach = fabs(leg.l2-leg.l1) + .02;
    leg.max_reach = leg.l1 + leg.l2 - .02;
    return leg;
}

static int plant_ankle(const at_contact *floor, unsigned side, const double hip[3],
                       const leg_geometry *leg, double ankle[3], double rot[9]) {
    if (!(floor->weight > 0 && floor->weight <= 1 && floor->normal[2] >= .86)) return 0;
    /* Patch 1038 pad references at 11/23 mm plus 39 mm of seating. */
    const double sole_depth = hinges[side].ankle[2] - (side ? .062 : .050);
    double dz = (floor->offset + sole_depth - v3_dot(floor->normal, ankle)) / floor->normal[2];
    if (!isfinite(dz) || fabs(dz) > .80) return 0; /* drop, cliff or discontinuous hit */
    /* Resolve both reach limits before committing either foot output. */
    double target[3];
    v3_sub(ankle, hip, target);
    target[2] += dz;
    const double depth = v3_dot(target, floor->normal);
    const double depth2 = depth*depth, lateral2 = leg->lateral*leg->lateral;
    const double min_span2 = leg->min_reach*leg->min_reach + lateral2;
    const double max_span2 = leg->max_reach*leg->max_reach + lateral2;
    if (!(max_span2 >= min_span2 && depth2 <= max_span2)) return 0;
    const double d2 = v3_dot(target, target);
    const int expand = d2 < min_span2;
    if (expand || d2 > max_span2) {
        /* Stay on the plane so the radial IK clamp cannot sink or lift the pad.
         * Only expand along a stable stride direction, by at most 35 cm. */
        const double tangent2 = d2 - depth2;
        if (!isfinite(tangent2) || tangent2 <= (expand ? 1e-6 : 1e-12)) return 0;
        const double span2 = expand ? min_span2 : max_span2;
        const double scale = sqrt((span2 - depth2)/tangent2);
        if (expand && (scale-1)*sqrt(tangent2) > .35) return 0;
        for (int k = 0; k < 3; ++k) {
            double along = depth*floor->normal[k];
            target[k] = along + scale*(target[k]-along);
        }
    }

    double up[3], forward[3] = {rot[1], rot[4], rot[7]}, right[3];
    for (int k = 0; k < 3; ++k)
        up[k] = rot[3*k+2]*(1-floor->weight) + floor->normal[k]*floor->weight;
    double length = v3_len(up);
    if (!isfinite(length) || length < .5) return 0;
    for (int k = 0; k < 3; ++k) up[k] /= length;
    v3_cross(forward, up, right);
    length = v3_len(right);
    if (!isfinite(length) || length < .5) return 0;
    for (int k = 0; k < 3; ++k) right[k] /= length;
    v3_cross(up, right, forward);
    for (int k = 0; k < 3; ++k) {
        rot[3*k] = right[k];
        rot[3*k+1] = forward[k];
        rot[3*k+2] = up[k];
        ankle[k] += (hip[k]+target[k]-ankle[k])*floor->weight;
    }
    return 1;
}

/* Three hits, at the rear corners and toe of the actual 2.28x foot, define
 * a plane in walker space. Never issue a physics query on a skin-job thread. */
void at_sample_floor(const at_rig *rig, const at_render48 native[AT_S2C_NODES],
                     const at_render48 measured[AT_S2C_NODES], at_ground_ray_fn ray,
                     at_contact feet[2]) {
    memset(feet, 0, 2*sizeof(*feet));
    at_mat4 root, inv_root, pelvis;
    if (!rig || !native || !measured || !ray || at_unpack(&native[0], &root) != AT_OK ||
        at_inv_affine(&root, &inv_root) != AT_OK ||
        at_unpack(&measured[AT_SKIN_BONES[0]], &pelvis) != AT_OK) return;
    at_mat4 body = mat4_mul(&inv_root, &pelvis);
    body = mat4_mul(&body, &rig->inv_auth_world_skin[0]);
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

        /* Only publish and count a contact the measured leg can accept.
         * A later skin pose must recheck the cached plane against its own hip. */
        at_mat4 local = mat4_mul(&inv_root, &sole);
        double hip[3], ankle[3], rot[9];
        transform_point(&body, hinges[side].hip, hip);
        transform_point(&local, hinges[side].ankle, ankle);
        leg_geometry leg = measure_leg(side);
        if (mat3_orthonormalize_from_mat4(&local, rot) != AT_OK ||
            !plant_ankle(&feet[side], side, hip, &leg, ankle, rot)) feet[side].weight = 0;
    }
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

    const leg_geometry leg = measure_leg(side);
    const double l1 = leg.l1, l2 = leg.l2, lateral = leg.lateral;
    if (history) plant_ankle(&history->floor[t][side], side, h_hip, &leg, h_ankle_star, rft);
    double target[3];
    v3_sub(h_ankle_star, h_hip, target);
    const double distance = v3_len(target);
    if (!isfinite(distance) || l1 <= 0.02 || l2 <= 0.02) return AT_SINGULAR;
    double reach = sqrt(fmax(0.0, distance*distance - lateral*lateral));
    reach = fmin(leg.max_reach, fmax(leg.min_reach, reach));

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
        h_knee[i] = h_hip[i] + leg.upper[0]*axle[i] + l1*thigh[i];
        h_ankle[i] = h_hip[i] + span*ray[i];
    }

    double r_th[9], r_sh[9];
    link_rotation(axle, thigh, leg.upper, l1, r_th);
    link_rotation(axle, shin, leg.lower, l2, r_sh);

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

/* Rigid support hulls in authored metres. For each skin bone, take the
 * convex hull of authored_world * AT_BINDS_48 * position over the indexed
 * patch 1038 vertices and the decoded walk fixture. Include both influences
 * of blended cab/chassis vertices. A linear height reaches its minimum at
 * a hull vertex, even under simultaneous cab pitch, roll, yaw and list.
 * All four r70 units share GPU SHA-256
 * 731b6ad5045d818b427e4a1305225eb30a8f9c5dfc6f9acd6f247c215c4448c8.
 * Front points first so most candidates can stop after the first few pads. */
static const struct {
    unsigned bone;
    double point[3];
} wreck_supports[] = {
    /* Right and left pads, including the outer edges of both toes and heels. */
    {3, { 1.548107,  0.285224,  0.175373}}, {3, { 1.593397,  0.285224,  0.175373}},
    {3, { 1.548107,  0.281393,  0.153651}}, {3, { 1.593397,  0.281393,  0.153651}},
    {3, { 1.548107,  0.279856,  0.183727}}, {3, { 1.593397,  0.279856,  0.183727}},
    {6, {-1.591329,  0.237410,  0.180774}}, {6, {-1.547878,  0.237410,  0.180774}},
    {6, {-1.591329,  0.233735,  0.159934}}, {6, {-1.547878,  0.233735,  0.159934}},
    {6, {-1.591329,  0.232260,  0.188790}}, {6, {-1.547878,  0.232260,  0.188790}},
    {3, { 1.490996,  0.226363,  0.035248}}, {3, { 1.650101,  0.226363,  0.035248}},
    {3, { 1.490996,  0.222386,  0.012690}}, {3, { 1.650101,  0.222386,  0.012690}},
    {6, {-1.645730,  0.180940,  0.046340}}, {6, {-1.493086,  0.180940,  0.046340}},
    {6, {-1.645730,  0.177124,  0.024698}}, {6, {-1.493086,  0.177124,  0.024698}},
    {3, { 1.639497,  0.074943,  0.220108}}, {6, {-1.635556,  0.035669,  0.223694}},
    {3, { 1.570418, -0.513589,  0.454738}}, {3, { 1.537945, -0.513876,  0.451450}},
    {3, { 1.602890, -0.513876,  0.451450}}, {3, { 1.507129, -0.514709,  0.441927}},
    {3, { 1.633707, -0.514709,  0.441927}}, {3, { 1.475814, -0.516059,  0.426499}},
    {3, { 1.665021, -0.516059,  0.426499}}, {3, { 1.692906, -0.517856,  0.405959}},
    {3, { 1.716614, -0.519933,  0.382215}}, {6, {-1.569282, -0.528963,  0.448795}},
    {6, {-1.600437, -0.529239,  0.445640}}, {6, {-1.538129, -0.529239,  0.445640}},
    {6, {-1.630001, -0.530038,  0.436504}}, {6, {-1.508564, -0.530038,  0.436504}},
    {6, {-1.660044, -0.531333,  0.421703}}, {6, {-1.686797, -0.533057,  0.401997}},
    {6, {-1.709542, -0.535050,  0.379217}}, {6, {-1.080665, -0.643591,  0.125965}},
    {6, {-1.650505, -0.695759,  0.000007}}, {3, { 1.570418, -0.769824,  0.523930}},
    {3, { 1.539835, -0.774520,  0.521848}}, {3, { 1.601000, -0.774520,  0.521848}},
    {6, {-1.569282, -0.774793,  0.515177}}, {6, {-1.598623, -0.779298,  0.513180}},
    {6, {-1.539942, -0.779298,  0.513180}}, {3, { 1.629757, -0.794292,  0.517290}},
    {6, {-1.626212, -0.798267,  0.508806}}, {3, { 1.658371, -0.831413,  0.511361}},
    {6, {-1.653664, -0.833880,  0.503119}}, {6, {-2.086566, -0.910929,  0.030756}},
    {6, {-1.051999, -0.910930,  0.030756}}, {6, {-2.102175, -0.911645,  0.053747}},
    {3, { 1.031238, -0.911723,  0.019004}}, {3, { 2.109597, -0.911723,  0.019004}},
    {3, { 2.125867, -0.912469,  0.042969}}, {3, { 1.058899, -0.929591,  0.011378}},
    {3, { 2.081936, -0.929591,  0.011378}}, {6, {-2.104268, -0.942378,  0.086138}},
    {3, { 2.128049, -0.944503,  0.076731}}, {6, {-2.128694, -1.017897,  0.030756}},
    {6, {-1.009871, -1.017897,  0.030756}}, {6, {-2.145442, -1.020779,  0.052622}},
    {6, {-0.993123, -1.020779,  0.052622}}, {3, { 0.987327, -1.023218,  0.019004}},
    {3, { 2.153508, -1.023218,  0.019004}}, {3, { 2.170965, -1.026222,  0.041796}},
    {6, {-2.100898, -1.030033,  0.023440}}, {6, {-1.037667, -1.030033,  0.023440}},
    {3, { 1.016299, -1.035868,  0.011378}}, {3, { 2.124536, -1.035868,  0.011378}},
    {6, {-2.148927, -1.049686,  0.081636}}, {3, { 2.174597, -1.056354,  0.072038}},
    {6, {-2.128491, -1.120582,  0.156942}}, {3, { 2.153297, -1.130250,  0.150532}},
    {6, {-2.163870, -1.132418,  0.030756}}, {6, {-0.974695, -1.132418,  0.030756}},
    {6, {-2.181468, -1.137415,  0.051401}}, {6, {-2.135164, -1.139164,  0.023440}},
    {6, {-1.003401, -1.139164,  0.023439}}, {3, { 0.950662, -1.142587,  0.019004}},
    {3, { 2.190173, -1.142587,  0.019004}}, {3, { 2.208516, -1.147796,  0.040523}},
    {3, { 0.980583, -1.149618,  0.011378}}, {3, { 2.160253, -1.149618,  0.011378}},
    {6, {-2.186070, -1.163699,  0.076754}}, {3, { 2.213313, -1.175192,  0.066949}},
    {6, {-2.180538, -1.206303,  0.109586}}, {3, { 2.207547, -1.219600,  0.101171}},
    {6, {-2.187648, -1.245220,  0.030756}}, {6, {-0.950917, -1.245220,  0.030756}},
    {6, {-2.158206, -1.246622,  0.023439}}, {6, {-0.980359, -1.246622,  0.023439}},
    {6, {-2.205444, -1.251950,  0.050226}}, {3, { 0.925878, -1.260164,  0.019004}},
    {3, { 2.214957, -1.260164,  0.019004}}, {3, { 0.956566, -1.261625,  0.011378}},
    {3, { 2.184269, -1.261625,  0.011378}}, {3, { 2.233507, -1.267179,  0.039299}},
    {6, {-2.209449, -1.274492,  0.072055}}, {3, { 2.237681, -1.290675,  0.062051}},
    {6, {-2.096122, -1.297585,  0.269269}}, {6, {-2.203257, -1.311892,  0.100997}},
    {3, { 2.119558, -1.314745,  0.267613}}, {3, { 2.231227, -1.329658,  0.092218}},
    {6, {-2.093552, -1.336982,  0.280536}}, {6, {-1.581591, -1.342288,  0.588649}},
    {6, {-1.592026, -1.349260,  0.588649}}, {3, { 2.116879, -1.355810,  0.279358}},
    {6, {-2.169239, -1.357407,  0.023439}}, {6, {-0.969326, -1.357407,  0.023439}},
    {3, { 1.557588, -1.361341,  0.600513}}, {3, { 1.583247, -1.361341,  0.600513}},
    {6, {-2.199088, -1.361534,  0.030756}}, {6, {-0.939477, -1.361534,  0.030756}},
    {3, { 1.594124, -1.368608,  0.600513}}, {6, {-2.216661, -1.369664,  0.049294}},
    {6, {-2.115477, -1.369817,  0.269269}}, {6, {-1.569282, -1.372004,  0.593074}},
    {3, { 0.945066, -1.377100,  0.011378}}, {3, { 2.195769, -1.377100,  0.011378}},
    {3, { 0.913953, -1.381402,  0.019004}}, {3, { 2.226882, -1.381402,  0.019004}},
    {6, {-2.219330, -1.387130,  0.068324}}, {3, { 2.245199, -1.389875,  0.038327}},
    {3, { 2.139731, -1.390035,  0.267613}}, {3, { 1.570418, -1.392315,  0.605124}},
    {3, { 2.247981, -1.408081,  0.058163}}, {3, { 0.673619, -1.412057,  0.205993}},
    {6, {-2.212082, -1.417732,  0.093926}}, {3, { 2.240426, -1.439978,  0.084849}},
    {6, {-2.165402, -1.469870,  0.023439}}, {6, {-0.973163, -1.469870,  0.023439}},
    {6, {-2.186084, -1.477083,  0.150798}}, {6, {-2.195110, -1.479942,  0.030755}},
    {6, {-0.943454, -1.479942,  0.030755}}, {6, {-2.212305, -1.489187,  0.048799}},
    {3, { 0.949065, -1.494323,  0.011377}}, {3, { 2.191770, -1.494323,  0.011377}},
    {6, {-2.214070, -1.500030,  0.066346}}, {3, { 2.213327, -1.501841,  0.144127}},
    {3, { 0.918099, -1.504821,  0.019004}}, {3, { 2.222736, -1.504821,  0.019004}},
    {3, { 2.240658, -1.514457,  0.037811}}, {6, {-2.206664, -1.520405,  0.089303}},
    {3, { 2.242498, -1.525760,  0.056101}}, {6, {-0.652635, -1.542738,  0.267787}},
    {3, { 2.234779, -1.546997,  0.080029}}, {6, {-2.188398, -1.555546,  0.119183}},
    {3, { 1.328602, -1.565236, -0.000815}}, {3, { 1.812233, -1.565236, -0.000815}},
    {6, {-1.805519, -1.565236, -0.000809}}, {6, {-1.321888, -1.565236, -0.000809}},
    {3, { 1.163304, -1.575897,  0.607268}}, {6, {-2.151068, -1.579200,  0.023439}},
    {6, {-0.987497, -1.579200,  0.023439}}, {3, { 2.215739, -1.583626,  0.111175}},
    {6, {-2.180103, -1.595060,  0.030755}}, {6, {-0.958462, -1.595060,  0.030755}},
    {6, {-2.196532, -1.605850,  0.048542}}, {3, { 0.964006, -1.608281,  0.011377}},
    {3, { 2.176830, -1.608281,  0.011377}}, {6, {-2.197123, -1.611621,  0.065318}},
    {6, {-2.189137, -1.622692,  0.086275}}, {3, { 0.933742, -1.624812,  0.019004}},
    {3, { 2.207094, -1.624812,  0.019004}}, {3, { 2.184402, -1.627248,  0.146220}},
    {3, { 2.224218, -1.636059,  0.037543}}, {3, { 2.224834, -1.642075,  0.055029}},
    {6, {-2.172066, -1.645134,  0.112213}}, {3, { 2.216511, -1.653614,  0.076873}},
    {3, { 2.198716, -1.677006,  0.103909}}, {6, {-2.122294, -1.680589,  0.023439}},
    {6, {-2.149894, -1.701509,  0.030756}}, {6, {-0.988672, -1.701509,  0.030756}},
    {3, { 0.993998, -1.713961,  0.011378}}, {3, { 2.146837, -1.713961,  0.011378}},
    {6, {-2.165066, -1.714986,  0.048322}}, {6, {-0.973499, -1.714986,  0.048321}},
    {6, {-2.164299, -1.720334,  0.064436}}, {6, {-2.155468, -1.727376,  0.083993}},
    {3, { 1.178830, -1.730264,  0.001127}}, {3, { 0.965230, -1.735767,  0.019004}},
    {3, { 2.175605, -1.735767,  0.019004}}, {3, { 2.191420, -1.749815,  0.037313}},
    {3, { 2.190621, -1.755389,  0.054110}}, {3, { 2.181416, -1.762729,  0.074495}},
    {6, {-2.083268, -1.764825,  0.023440}}, {3, { 2.164313, -1.776239,  0.098992}},
    {6, {-0.999509, -1.789882,  0.658187}}, {6, {-2.108920, -1.789949,  0.030756}},
    {3, { 1.034676, -1.801763,  0.011378}}, {3, { 2.106160, -1.801763,  0.011378}},
    {6, {-2.122623, -1.806140,  0.048100}}, {6, {-1.015943, -1.806140,  0.048100}},
    {6, {-2.120710, -1.812578,  0.063550}}, {6, {-2.111145, -1.818077,  0.081909}},
    {3, { 1.007938, -1.827951,  0.019005}}, {3, { 2.132897, -1.827951,  0.019005}},
    {3, { 2.147180, -1.844827,  0.037083}}, {3, { 1.812233, -1.848596,  0.629135}},
    {6, {-1.805519, -1.848597,  0.629141}}, {3, { 2.145187, -1.851537,  0.053186}},
    {3, { 0.652132, -1.854322,  0.125960}}, {3, { 2.135217, -1.857269,  0.072322}},
    {6, {-2.063763, -1.857693,  0.030757}}, {3, { 1.079506, -1.869018,  0.011379}},
    {3, { 2.061329, -1.869018,  0.011379}}, {6, {-2.076022, -1.875507,  0.047841}},
    {6, {-2.073380, -1.881412,  0.062508}}, {3, { 1.328602, -1.892295,  0.634888}},
    {3, { 1.812233, -1.892295,  0.634888}}, {6, {-1.805519, -1.892296,  0.634894}},
    {3, { 1.055006, -1.898562,  0.019005}}, {3, { 2.085829, -1.898562,  0.019005}},
    {6, {-2.010279, -1.911508,  0.030757}}, {3, { 2.098607, -1.917130,  0.036812}},
    {3, { 2.095853, -1.923285,  0.052101}}, {6, {-0.944893, -1.927948,  0.593356}},
    {6, {-2.021016, -1.930348,  0.047518}}, {6, {-2.018068, -1.935043,  0.061216}},
    {3, { 1.328602, -1.935994,  0.629135}}, {3, { 1.812233, -1.935994,  0.629135}},
    {6, {-1.805519, -1.935995,  0.629141}}, {6, {-1.321888, -1.935995,  0.629141}},
    {3, { 1.110754, -1.954654,  0.019006}}, {3, { 2.030081, -1.954654,  0.019006}},
    {3, { 2.041272, -1.974293,  0.036476}}, {3, { 1.328602, -1.976715,  0.612268}},
    {3, { 1.812233, -1.976715,  0.612268}}, {6, {-1.805519, -1.976715,  0.612273}},
    {6, {-1.321888, -1.976715,  0.612273}}, {6, {-1.953352, -1.977924,  0.047108}},
    {3, { 2.038200, -1.979186,  0.050754}}, {6, {-1.950534, -1.981675,  0.059576}},
    {3, { 1.179501, -2.003280,  0.019006}}, {3, { 1.961335, -2.003280,  0.019006}},
    {3, { 1.328602, -2.011683, -0.000815}}, {3, { 1.812233, -2.011683,  0.585436}},
    {3, { 1.812233, -2.011683, -0.000815}}, {6, {-1.805519, -2.011683,  0.585442}},
    {6, {-1.321888, -2.011683,  0.585442}}, {6, {-1.805519, -2.011683, -0.000809}},
    {6, {-1.321888, -2.011683, -0.000809}}, {6, {-1.869470, -2.021759,  0.058347}},
    {3, { 1.170091, -2.023882,  0.036048}}, {3, { 1.970744, -2.023882,  0.036048}},
    {3, { 1.967807, -2.027792,  0.049045}}, {3, { 1.797133, -2.038514,  0.550468}},
    {6, {-1.790419, -2.038515,  0.550474}}, {6, {-1.336988, -2.038515,  0.550474}},
    {3, { 1.787649, -2.055382,  0.509747}}, {6, {-1.780935, -2.055382,  0.509753}},
    {6, {-1.346472, -2.055382,  0.509753}}, {3, { 1.784291, -2.061135,  0.466049}},
    {6, {-1.777577, -2.061135,  0.466054}}, {3, { 1.356544, -2.061294, -0.000815}},
    {3, { 1.784291, -2.061294, -0.000815}}, {6, {-1.777577, -2.061295, -0.000809}},
    {6, {-1.349830, -2.061295, -0.000809}}, {3, { 1.263766, -2.069487,  0.035621}},
    {3, { 1.877069, -2.069487,  0.035621}}, {3, { 1.257524, -2.069573,  0.047764}},
    {3, { 1.883312, -2.069573,  0.047764}}, {3, { 1.003948, -2.072620,  0.567839}},
    {6, {-1.263326, -2.213307,  0.000007}},
    /* Cab chin, brow, cheeks, side pods, roof and rear corners. */
    {7, {-0.193445,  2.587637,  5.936950}}, {7, {-0.193445,  2.587637,  5.879586}},
    {7, {-0.172449,  2.587637,  5.957946}}, {7, {-0.172449,  2.587637,  5.858589}},
    {7, {-0.143767,  2.587637,  5.850905}}, {7, {-0.143767,  2.587637,  5.965630}},
    {7, { 0.144903,  2.587637,  5.965630}}, {7, { 0.144903,  2.587637,  5.850905}},
    {7, { 0.173584,  2.587637,  5.957946}}, {7, { 0.173584,  2.587637,  5.858589}},
    {7, { 0.194581,  2.587637,  5.879586}}, {7, { 0.194581,  2.587637,  5.936950}},
    {7, {-0.201131,  2.587636,  5.908268}}, {7, { 0.202266,  2.587636,  5.908268}},
    {7, {-0.112669,  2.581180,  6.515348}}, {7, { 0.170556,  2.581180,  6.409529}},
    {7, {-0.267396,  1.645290,  5.266903}}, {7, { 0.268531,  1.645290,  5.266903}},
    {7, {-0.537557,  1.587934,  5.411391}}, {7, { 0.538692,  1.587934,  5.411391}},
    {7, {-0.267396,  1.579918,  5.231960}}, {7, { 0.268531,  1.579918,  5.231960}},
    {7, {-0.569057,  1.524850,  7.872966}}, {7, {-0.543447,  1.524044,  7.874187}},
    {7, { 0.570192,  1.523901,  7.872966}}, {7, { 0.544582,  1.523094,  7.874187}},
    {7, {-0.587071,  1.520189,  7.874539}}, {7, { 0.588207,  1.519239,  7.874539}},
    {7, {-0.599480,  1.509622,  7.879062}}, {7, {-0.267396,  1.508986,  5.210443}},
    {7, { 0.268531,  1.508986,  5.210443}}, {7, { 0.600615,  1.508672,  7.879062}},
    {7, {-1.516599,  1.504814,  6.955160}}, {7, {-1.509758,  1.504812,  6.967101}},
    {7, {-0.267396,  1.435219,  5.203178}}, {7, { 0.268531,  1.435219,  5.203178}},
    {7, {-0.612521,  1.270788,  5.285816}}, {7, { 0.613656,  1.270788,  5.285816}},
    {7, {-1.806412,  1.224248,  6.584697}}, {7, {-1.812176,  1.224244,  6.605925}},
    {7, { 0.782824,  1.128793,  8.015381}}, {7, {-0.765276,  1.122167,  8.052958}},
    {7, { 0.766411,  1.122167,  8.052958}}, {7, { 0.660042,  1.064234,  8.263922}},
    {7, {-0.266733,  1.059301,  8.301478}}, {7, {-1.985593,  1.008054,  6.593039}},
    {7, {-1.992088,  1.008049,  6.624081}}, {7, {-1.997551,  1.008043,  6.654073}},
    {7, {-2.002245,  1.008039,  6.684196}}, {7, {-2.006166,  1.008033,  6.714429}},
    {7, {-2.009312,  1.008028,  6.744752}}, {7, {-2.011681,  1.008023,  6.775146}},
    {7, {-2.013271,  1.008018,  6.805590}}, {7, {-2.014081,  1.008013,  6.836066}},
    {7, {-2.014111,  1.008008,  6.866552}}, {7, {-2.013314,  1.008002,  6.898256}},
    {7, {-0.562533,  1.005052,  8.276371}}, {7, {-1.977190,  1.001508,  6.557907}},
    {7, {-2.011379,  1.001445,  6.934325}}, {7, {-1.970904,  0.988968,  6.534293}},
    {7, {-2.009450,  0.988897,  6.958680}}, {7, {-1.966383,  0.970934,  6.518413}},
    {7, {-2.007864,  0.970857,  6.975110}}, {7, {-1.962396,  0.949381,  6.505056}},
    {7, {-1.959394,  0.917809,  6.495359}}, {7, { 1.451240,  0.837773,  6.810706}},
    {7, {-0.685112,  0.831277,  5.220786}}, {7, { 0.686247,  0.831277,  5.220786}},
    {7, { 1.462039,  0.829634,  6.781848}}, {7, { 1.460056,  0.822104,  6.819216}},
    {7, { 0.714490,  0.819551,  5.270054}}, {7, { 1.464912,  0.819232,  6.751861}},
    {7, { 1.471339,  0.813599,  6.789060}}, {7, { 1.459664,  0.807276,  6.722788}},
    {7, { 1.474342,  0.802730,  6.757727}}, {7, {-0.691165,  0.797391,  5.221080}},
    {7, { 0.692301,  0.797391,  5.221080}}, {7, { 1.468858,  0.790239,  6.727351}},
    {7, {-0.697786,  0.765342,  5.231760}}, {7, { 0.698921,  0.765342,  5.231760}},
    {7, { 1.498182,  0.754724,  6.784620}}, {7, { 1.500523,  0.752038,  6.775869}},
    {7, { 1.497502,  0.748325,  6.767718}}, {7, { 1.505436,  0.730945,  6.783656}},
    {7, { 0.361740,  0.668990,  8.528947}}, {7, {-0.401546,  0.643408,  8.514809}},
    {7, {-0.708227,  0.617686,  8.396715}}, {7, {-0.999854,  0.600750,  8.248989}},
    {7, { 0.993833,  0.600750,  8.248989}}, {7, { 1.028528,  0.594053,  8.213120}},
    {7, {-0.717081,  0.586532,  8.406473}}, {7, { 0.718217,  0.586532,  8.406473}},
    {7, { 1.529699,  0.570800,  6.917850}}, {7, { 1.542025,  0.561510,  6.884911}},
    {7, {-0.718924,  0.558427,  8.415275}}, {7, { 0.720060,  0.558427,  8.415275}},
    {7, { 1.539314,  0.535991,  6.817500}}, {7, { 1.540061,  0.526310,  6.934276}},
    {7, { 1.524462,  0.521502,  6.787624}}, {7, { 1.552387,  0.517020,  6.901337}},
    {7, {-1.945606,  0.508965,  6.454101}}, {7, { 1.555667,  0.505149,  6.867110}},
    {7, { 1.549676,  0.491502,  6.833926}}, {7, {-1.945417,  0.479278,  6.453566}},
    {7, { 1.534824,  0.477013,  6.804049}}, {7, {-1.947379,  0.450929,  6.459127}},
    {7, { 1.098154,  0.219567,  8.309433}}, {7, {-1.071005,  0.217305,  8.347716}},
    {7, { 1.064983,  0.217305,  8.347716}}, {7, {-1.129953, -0.132522,  8.435074}},
    {7, { 1.123932, -0.132522,  8.435074}}, {7, { 1.157914, -0.134471,  8.397815}},
    {7, {-0.301794, -0.448254,  5.299908}}, {7, { 0.303955, -0.448254,  5.299907}},
    {7, {-2.305665, -0.498060,  7.505043}}, {7, {-1.186149, -0.516736,  8.527131}},
    {7, { 1.180127, -0.516736,  8.527131}}, {7, { 1.214064, -0.518541,  8.489871}},
    {7, {-0.270470, -0.523878,  5.299909}}, {7, { 0.272630, -0.523878,  5.299907}},
    {7, {-0.220639, -0.588819,  5.299908}}, {7, { 0.222800, -0.588819,  5.299908}},
    {7, {-0.155699, -0.638649,  5.299908}}, {7, { 0.157860, -0.638649,  5.299907}},
    {7, {-0.080075, -0.669974,  5.299908}}, {7, { 0.082235, -0.669974,  5.299907}},
    {7, { 0.001080, -0.680658,  5.299907}}, {7, {-0.561012, -0.726609,  8.894039}},
    {7, { 0.585339, -0.729377,  8.884346}}, {7, {-1.214906, -0.778032,  8.588750}},
    {7, { 1.208884, -0.778032,  8.588750}}, {7, { 1.243063, -0.781934,  8.552013}},
    {7, {-2.474364, -0.914750,  7.530440}}, {7, {-2.492092, -0.919875,  7.439193}},
    {7, {-1.244018, -1.072162,  8.657337}}, {7, { 1.237997, -1.072162,  8.657337}},
    {7, { 1.272204, -1.076490,  8.620770}}, {7, {-0.728128, -1.357425,  9.032353}},
    {7, { 0.729263, -1.357425,  9.032353}}, {7, {-1.266707, -1.367167,  8.724582}},
    {7, { 1.260685, -1.367167,  8.724582}}, {7, { 1.294870, -1.371908,  8.688261}},
    {7, {-0.728128, -1.379752,  9.038044}}, {7, { 0.729263, -1.379752,  9.038044}},
    {7, {-0.774733, -1.440373,  9.030297}}, {7, { 0.775869, -1.440373,  9.030297}},
    {7, {-0.946178, -1.446935,  9.001876}}, {7, { 0.947314, -1.446935,  9.001876}},
    {7, {-0.745635, -1.462487,  9.001267}}, {7, { 0.746770, -1.462487,  9.001268}},
    {7, { 1.333295, -1.484672,  8.554705}}, {7, { 1.331614, -1.487548,  8.538353}},
    {7, { 1.313930, -1.517789,  8.366412}}, {7, {-1.236151, -1.565818,  8.783089}},
    {7, { 1.230130, -1.565818,  8.783089}}, {7, {-1.279949, -1.568040,  8.769845}},
    {7, { 1.273927, -1.568040,  8.769845}}, {7, {-1.314200, -1.574580,  8.734063}},
    {7, { 1.308178, -1.574580,  8.734063}}, {7, {-1.325132, -1.583269,  8.688218}},
    {7, { 1.319110, -1.583269,  8.688218}}, {7, {-1.050809, -1.624607,  8.728145}},
    {7, { 1.051944, -1.624607,  8.728145}}, {7, {-1.106411, -1.624786,  8.720210}},
    {7, { 1.107546, -1.624786,  8.720210}}, {7, {-1.157530, -1.629646,  8.691328}},
    {7, { 1.158666, -1.629646,  8.691328}}, {7, {-1.182979, -1.636524,  8.652323}},
    {7, { 1.184115, -1.636524,  8.652323}}, {7, {-1.194996, -1.645207,  8.603080}},
    {7, { 1.196131, -1.645207,  8.603080}}, {7, { 1.080495, -1.667539,  6.306018}},
    {7, { 0.730749, -1.676540,  8.523179}}, {7, {-0.729288, -1.676540,  8.523179}},
    {7, { 0.489768, -1.676540,  8.523179}}, {7, { 0.010086, -1.727095,  6.058050}},
    {7, { 1.074734, -1.772579,  6.328064}}, {7, { 1.068111, -1.876555,  6.350731}},
    {7, { 1.058691, -1.996582,  6.376861}}, {7, {-1.081047, -2.044105,  6.733412}},
    {7, { 1.082182, -2.044105,  6.733412}}, {7, {-1.048551, -2.103145,  6.399959}},
    {7, { 1.049686, -2.103145,  6.399959}},
    /* The chassis can touch first with the cab facing sideways or backwards. */
    {0, { 0.053904,  0.735857,  4.707980}}, {0, { 0.091906,  0.731752,  4.678693}},
    {0, {-0.796920,  0.730086,  4.950107}}, {0, { 0.798056,  0.730086,  4.950107}},
    {0, {-0.844657,  0.723920,  4.735694}}, {0, { 0.845792,  0.723920,  4.735694}},
    {0, { 0.079235,  0.722819,  4.664017}}, {0, { 0.129250,  0.718365,  4.652979}},
    {0, {-0.879541,  0.718296,  4.732883}}, {0, { 0.880676,  0.718296,  4.732883}},
    {0, {-0.796920,  0.717034,  4.994426}}, {0, { 0.798056,  0.717034,  4.994426}},
    {0, { 0.115967,  0.709589,  4.638745}}, {0, {-0.796920,  0.703912,  5.029089}},
    {0, { 0.798056,  0.703912,  5.029089}}, {0, {-0.907543,  0.703811,  4.725625}},
    {0, { 0.908678,  0.703811,  4.725625}}, {0, {-0.907526,  0.696920,  4.739213}},
    {0, { 0.908662,  0.696920,  4.739213}}, {0, { 0.151474,  0.689766,  4.616532}},
    {0, {-0.796920,  0.684546,  5.067805}}, {0, { 0.798056,  0.684546,  5.067805}},
    {0, {-0.926884,  0.678370,  4.712861}}, {0, { 0.928020,  0.678370,  4.712861}},
    {0, {-0.926884,  0.671483,  4.726452}}, {0, { 0.928020,  0.671483,  4.726452}},
    {0, { 0.185337,  0.665265,  4.596891}}, {0, {-0.796920,  0.660842,  5.104310}},
    {0, { 0.798056,  0.660842,  5.104310}}, {0, {-0.935050,  0.647733,  4.697508}},
    {0, { 0.936185,  0.647733,  4.697508}}, {0, { 0.217037,  0.636958,  4.579644}},
    {0, {-0.796920,  0.633313,  5.137717}}, {0, { 0.798056,  0.633313,  5.137717}},
    {0, { 0.246084,  0.605013,  4.564848}}, {0, {-0.796920,  0.601099,  5.166440}},
    {0, { 0.798056,  0.601099,  5.166440}}, {0, { 0.271733,  0.569606,  4.552783}},
    {0, { 0.798056,  0.561186,  5.191682}}, {0, { 0.293708,  0.531328,  4.543371}},
    {0, {-0.935050,  0.378838,  4.562736}}, {0, { 0.936185,  0.378838,  4.562736}},
    {0, {-0.935050,  0.357402,  4.555831}}, {0, { 0.936185,  0.357402,  4.555831}},
    {0, {-0.035951,  0.283493,  4.456349}}, {0, { 0.037087,  0.283493,  4.456349}},
    {0, {-0.043867,  0.280118,  4.455350}}, {0, { 0.045002,  0.280118,  4.455350}},
    {0, {-0.024237,  0.263602,  4.450498}}, {0, { 0.025372,  0.263602,  4.450498}},
    {0, { 0.000568,  0.255350,  4.447572}}, {0, { 0.000568,  0.245686,  4.445117}},
    {0, {-0.033441,  0.241208,  4.445117}}, {0, { 0.034576,  0.241208,  4.445117}},
    {0, {-0.065132,  0.228081,  4.445117}}, {0, { 0.066267,  0.228081,  4.445117}},
    {0, { 0.000568,  0.203155,  4.438985}}, {0, {-0.022433,  0.200127,  4.438985}},
    {0, { 0.023569,  0.200127,  4.438985}}, {0, {-0.935050,  0.151338,  4.522856}},
    {0, { 0.936185,  0.151338,  4.522856}}, {0, {-0.926178,  0.122047,  4.518168}},
    {0, { 0.927313,  0.122047,  4.518168}}, {0, { 0.001080,  0.087905,  5.931753}},
    {0, { 0.118844,  0.072401,  5.931753}}, {0, { 0.228582,  0.026946,  5.931755}},
    {0, { 0.322816, -0.045363,  5.931752}}, {0, { 0.643166, -0.132598,  5.746160}},
    {0, { 0.395125, -0.139597,  5.931753}}, {0, {-0.212302, -0.144149,  6.261161}},
    {0, {-0.853344, -0.271666,  4.482486}}, {0, { 0.854480, -0.271666,  4.482486}},
    {0, {-0.617892, -0.347376,  4.405104}}, {0, { 0.619027, -0.347376,  4.405104}},
    {0, {-0.257673, -0.370521,  4.373360}}, {0, { 0.258809, -0.370521,  4.373360}},
    {0, {-0.257673, -0.382400,  4.371952}}, {0, { 0.258809, -0.382400,  4.371952}},
    {0, {-0.908583, -0.558844,  4.514378}}, {0, {-0.853344, -0.558844,  4.482486}},
    {0, { 0.854480, -0.558844,  4.482486}}, {0, { 0.909718, -0.558844,  4.514378}},
    {0, {-1.187788, -0.635736,  5.724885}}, {0, { 1.206900, -0.787439,  5.724883}},
    {0, { 1.177428, -1.201893,  5.484230}}, {0, {-1.177426, -1.201893,  5.501543}},
    {0, {-0.617892, -1.223010,  4.405104}}, {0, { 0.619027, -1.223010,  4.405104}},
    {0, {-0.785480, -1.239686,  4.507425}}, {0, { 0.786615, -1.239686,  4.507425}},
    {0, {-1.033832, -1.249303,  5.882900}}, {0, {-0.257673, -1.274725,  4.371917}},
    {0, { 0.258809, -1.274725,  4.371917}}, {0, { 0.665131, -1.482890,  6.404110}},
    {0, {-0.797450, -1.603478,  6.012746}}, {0, { 0.331396, -1.918943,  6.404110}},
    {0, { 0.746403, -1.935698,  6.071866}}, {0, {-0.081823, -2.020426,  6.224576}},
    {0, {-0.442160, -2.282587,  4.527568}}, {0, { 0.443296, -2.282587,  4.527568}},
    {0, {-0.823087, -2.413666,  4.754962}}, {0, { 0.824147, -2.413666,  4.754962}},
    {0, {-0.813340, -2.414368,  4.743243}}, {0, { 0.814400, -2.414368,  4.743243}},
    {0, {-0.800149, -2.414827,  4.735586}}, {0, { 0.801209, -2.414827,  4.735586}},
    {0, {-0.752718, -2.417041,  5.566524}}, {0, {-0.766653, -2.417507,  5.558868}},
    {0, {-1.053441, -2.417939,  5.185772}}, {0, { 1.054501, -2.417939,  5.185772}},
    {0, {-0.777520, -2.418160,  5.547285}}, {0, { 0.287253, -2.418464,  6.063656}},
    {0, {-1.053441, -2.420331,  5.149996}}, {0, { 1.054501, -2.420331,  5.149996}},
    {0, {-0.747613, -2.430478,  5.551023}}, {0, {-0.762206, -2.431038,  5.542114}},
    {0, {-0.773396, -2.431844,  5.529250}}, {0, {-0.741768, -2.437999,  5.522467}},
    {0, {-0.760524, -2.439029,  5.503762}}, {0, { 0.655993, -2.440467,  5.953646}},
    {0, {-1.046150, -2.445375,  5.187282}}, {0, { 1.047210, -2.445375,  5.187282}},
    {0, {-1.046865, -2.447010,  5.151473}}, {0, { 1.047925, -2.447011,  5.151473}},
    {0, {-0.813495, -2.458670,  4.776731}}, {0, { 0.814555, -2.458671,  4.776731}},
    {0, {-0.712228, -2.458813,  5.381078}}, {0, {-0.803509, -2.459328,  4.764637}},
    {0, { 0.804569, -2.459329,  4.764637}}, {0, {-0.789999, -2.459745,  4.756644}},
    {0, { 0.791059, -2.459745,  4.756644}}, {0, {-0.774543, -2.459864,  4.753839}},
    {0, { 0.775603, -2.459864,  4.753839}}, {0, {-1.024848, -2.460718,  5.188127}},
    {0, { 1.025908, -2.460718,  5.188127}}, {0, {-1.026825, -2.462414,  5.152341}},
    {0, { 1.027885, -2.462414,  5.152341}}, {0, {-0.982796, -2.467925,  5.188523}},
    {0, { 0.983856, -2.467926,  5.188523}}, {0, {-0.832497, -2.469407,  5.188605}},
    {0, {-0.985687, -2.469893,  5.152781}}, {0, { 0.986747, -2.469893,  5.152781}},
    {0, {-0.833937, -2.471370,  5.152955}}, {0, {-0.807406, -2.472132,  4.795627}},
    {0, { 0.808466, -2.472132,  4.795627}}, {0, {-0.797135, -2.472805,  4.782153}},
    {0, { 0.798196, -2.472805,  4.782153}}, {0, {-0.782961, -2.473273,  4.772792}},
    {0, { 0.784021, -2.473273,  4.772792}}, {0, {-0.766291, -2.473444,  4.769373}},
    {0, { 0.767351, -2.473444,  4.769373}}, {0, {-0.791852, -2.476556,  4.822010}},
    {0, { 0.792912, -2.476556,  4.822010}}, {0, {-0.774281, -2.477605,  4.802944}},
    {0, { 0.775342, -2.477605,  4.802944}}, {0, {-0.749851, -2.478080,  4.794316}},
    {0, { 0.750911, -2.478080,  4.794316}}, {0, {-0.711520, -2.482132,  4.957436}},
    {0, { 0.712580, -2.482132,  4.957436}}, {0, {-0.696454, -2.482588,  4.949139}},
    {0, { 0.697514, -2.482588,  4.949139}},
};
enum { PAD_COUNT = 267, SUPPORT_COUNT = sizeof(wreck_supports)/sizeof(wreck_supports[0]) };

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
            if (last <= first) break; /* More pads can only lower this minimum. */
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

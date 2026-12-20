/* Pose validation, 3D vector helpers, entry blending, and synchronous Havok raycast clamping. */
#ifndef ECP_PULLBACK_MATH_H
#define ECP_PULLBACK_MATH_H

#include <math.h>
#include <stdint.h>
#include <string.h>

typedef struct EcpVec3 {
    float x, y, z;
} EcpVec3;

typedef int (*EcpRaycastFn)(
    uint32_t query,
    const float from[3],
    const float dir[3],
    float length,
    int zero,
    float result[16],
    int closest);

static inline EcpVec3 ecp_v3(float x, float y, float z)
{
    EcpVec3 v = {x, y, z};
    return v;
}

static inline EcpVec3 ecp_add(EcpVec3 a, EcpVec3 b)
{
    return ecp_v3(a.x + b.x, a.y + b.y, a.z + b.z);
}

static inline EcpVec3 ecp_sub(EcpVec3 a, EcpVec3 b)
{
    return ecp_v3(a.x - b.x, a.y - b.y, a.z - b.z);
}

static inline EcpVec3 ecp_scale(EcpVec3 a, float s)
{
    return ecp_v3(a.x * s, a.y * s, a.z * s);
}

static inline float ecp_dot(EcpVec3 a, EcpVec3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static inline EcpVec3 ecp_cross(EcpVec3 a, EcpVec3 b)
{
    return ecp_v3(
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x);
}

static inline float ecp_len(EcpVec3 a)
{
    return sqrtf(ecp_dot(a, a));
}

static inline float ecp_xy_dist(EcpVec3 a, EcpVec3 b)
{
    float dx = a.x - b.x;
    float dy = a.y - b.y;
    return sqrtf(dx * dx + dy * dy);
}

static inline int ecp_normalize(EcpVec3* v)
{
    float l = ecp_len(*v);
    if (!isfinite(l) || l < 1e-5f) return 0;
    v->x /= l;
    v->y /= l;
    v->z /= l;
    return 1;
}

/* Validates a 16-float Stingray local pose:
 * [0..2]=right, [3..5]=forward, [6..8]=up, [9..11]=position, [12..15]=scale/pad. */
static inline int ecp_local_pose_valid(const float pose[16], EcpVec3* out_pos, EcpVec3* out_fwd)
{
    if (!pose) return 0;
    for (int i = 0; i < 16; i++) {
        if (!isfinite(pose[i])) return 0;
    }
    EcpVec3 fwd = ecp_v3(pose[3], pose[4], pose[5]);
    float fl = ecp_len(fwd);
    if (fl < 0.85f || fl > 1.15f) return 0;
    fwd = ecp_scale(fwd, 1.0f / fl);
    if (out_pos) *out_pos = ecp_v3(pose[9], pose[10], pose[11]);
    if (out_fwd) *out_fwd = fwd;
    return 1;
}

/* Validates a 16-float Stingray row-major 4x4 world pose (position at [12..14], forward at [4..6]). */
static inline int ecp_world_pose_valid(const float m[16], EcpVec3* out_pos, EcpVec3* out_fwd_xy)
{
    if (!m) return 0;
    for (int i = 0; i < 16; i++) {
        if (!isfinite(m[i])) return 0;
    }
    if (out_pos) *out_pos = ecp_v3(m[12], m[13], m[14]);
    if (out_fwd_xy) {
        EcpVec3 f = ecp_v3(m[4], m[5], 0.0f);
        if (!ecp_normalize(&f)) f = ecp_v3(0.0f, 0.0f, 0.0f);
        *out_fwd_xy = f;
    }
    return 1;
}

/* Solve on the ACTUAL view after displacement, wall clearance, pitch and
 * blending. Start beyond the walker so the ray cannot select its own cab.
 * A clear ray converges at 120 m. Reject invalid or off-ray hit records. */
static inline int ecp_atst_target(const float pose[16], EcpVec3 root,
                                  uint32_t query, EcpRaycastFn cast, float target[3])
{
    EcpVec3 camera, forward;
    if (!cast || !query || !target || !ecp_local_pose_valid(pose, &camera, &forward)) return 0;
    EcpVec3 center = ecp_add(root, ecp_v3(0, 0, 6.5f));
    float along = ecp_dot(ecp_sub(center, camera), forward);
    if (!isfinite(along) || along < -4.0f || along > 64.0f) return 0;
    const float skip = 5.0f;
    EcpVec3 start = ecp_add(camera, ecp_scale(forward, along + skip));
    const float from[3] = {start.x, start.y, start.z};
    const float dir[3] = {forward.x, forward.y, forward.z};
    float hit[16] = {0};
    float range = 120.0f - skip;
    int hits = cast(query, from, dir, range, 0, hit, 1);
    if (hits < 0) return 0;
    if (hits) {
        EcpVec3 delta = ecp_sub(ecp_v3(hit[0], hit[1], hit[2]), start);
        float distance = ecp_dot(delta, forward);
        if (!isfinite(distance) || distance < 0.0f || distance > range + 0.01f ||
            ecp_len(ecp_sub(delta, ecp_scale(forward, distance))) > 0.05f) return 0;
        range = distance;
    }
    EcpVec3 point = ecp_add(start, ecp_scale(forward, range));
    target[0] = point.x;
    target[1] = point.y;
    target[2] = point.z;
    return 1;
}

/* Smooth blend-in when entering standard 3P follow; INSTANT 0.0f snap on any bypass/guard exit. */
static inline float ecp_step_blend(float current_blend, int active, float dt, float blend_in_seconds)
{
    if (!active) return 0.0f;
    if (blend_in_seconds <= 1e-4f || dt <= 0.0f) return 1.0f;
    if (dt > 0.10f) dt = 0.10f;
    float next = current_blend + (dt / blend_in_seconds);
    return next >= 1.0f ? 1.0f : (next < 0.0f ? 0.0f : next);
}

/* Computes the collision-clamped camera local pose for this frame.
 * Fails closed (returns 0 without modifying out_pose) if raycast is NULL or travel is blocked.
 * Supports optional right-shoulder clearance (shoulder_x), downward framing pitch (pitch_deg), and
 * AT-ST self-skip (self_skip_max + walker hull cylinder self_wroot/self_cyl_r/self_cyl_z). */
#define ECP_MAX_DISPLACEMENT_M 26.0f

static inline int ecp_compute_clamped_pose_rig(
    const float game_pose[16],
    float pullback_distance,
    float lift_z,
    float shoulder_x,
    float pitch_deg,
    float blend,
    float safety_margin,
    float self_skip_max,
    const EcpVec3* self_wroot,
    float self_cyl_r,
    float self_cyl_z,
    uint32_t query_id,
    EcpRaycastFn raycast,
    float out_pose[16],
    float* out_applied_len,
    int* out_ray_hit)
{
    if (out_applied_len) *out_applied_len = 0.0f;
    if (out_ray_hit) *out_ray_hit = 0;
    if (!game_pose || !out_pose) return 0;
    memcpy(out_pose, game_pose, 16u * sizeof(float));

    if (!isfinite(blend) || blend <= 1e-4f) return 0;
    if (!raycast || query_id == 0u) return 0; /* Fail closed when Havok raycast is unavailable. */

    EcpVec3 cam_pos, cam_fwd;
    if (!ecp_local_pose_valid(game_pose, &cam_pos, &cam_fwd)) return 0;

    EcpVec3 cam_right = ecp_v3(game_pose[0], game_pose[1], game_pose[2]);
    float r_len = ecp_len(cam_right);
    if (!isfinite(r_len) || r_len < 0.85f || r_len > 1.15f) return 0;
    cam_right = ecp_scale(cam_right, 1.0f / r_len);

    float sh_x = isfinite(shoulder_x) ? shoulder_x : 0.0f;
    EcpVec3 delta = ecp_v3(
        (-cam_fwd.x * pullback_distance + cam_right.x * sh_x) * blend,
        (-cam_fwd.y * pullback_distance + cam_right.y * sh_x) * blend,
        (-cam_fwd.z * pullback_distance + cam_right.z * sh_x + lift_z) * blend);

    float raw_len = ecp_len(delta);
    if (!isfinite(raw_len) || raw_len <= 1e-4f) return 0;
    float desired_len = raw_len > ECP_MAX_DISPLACEMENT_M ? ECP_MAX_DISPLACEMENT_M : raw_len;

    EcpVec3 dir = ecp_scale(delta, 1.0f / raw_len);
    float margin = (isfinite(safety_margin) && safety_margin > 0.05f) ? safety_margin : 0.28f;
    float skip_lim = (isfinite(self_skip_max) && self_skip_max > 0.0f) ? self_skip_max : 0.0f;
    float udir[3] = {dir.x, dir.y, dir.z};

    float allowed_len = desired_len;
    float cur_origin = 0.0f;
    int have_self_cyl = (self_wroot != NULL && isfinite(self_cyl_r) && self_cyl_r > 0.0f &&
                         isfinite(self_cyl_z) && self_cyl_z > 0.0f);
    float fallback_skip = (skip_lim > 1.0f) ? 1.0f : skip_lim;
    for (int hop = 0; hop < 16; hop++) {
        if (cur_origin >= desired_len) break;
        EcpVec3 cast_orig = ecp_add(cam_pos, ecp_scale(dir, cur_origin));
        float rem_desired = desired_len > cur_origin ? (desired_len - cur_origin) : 0.0f;
        float cast_len = rem_desired + margin;
        float from[3] = {cast_orig.x, cast_orig.y, cast_orig.z};
        float hit_buf[16];
        memset(hit_buf, 0, sizeof(hit_buf));

        int hits = raycast(query_id, from, udir, cast_len, 0, hit_buf, 1);
        if (hits <= 0) break;

        EcpVec3 hit_pos = ecp_v3(hit_buf[0], hit_buf[1], hit_buf[2]);
        if (!isfinite(hit_pos.x) || !isfinite(hit_pos.y) || !isfinite(hit_pos.z)) {
            if (out_ray_hit) *out_ray_hit = 1;
            return 0;
        }
        float d_seg = ecp_dot(ecp_sub(hit_pos, cast_orig), dir);
        if (!isfinite(d_seg)) {
            if (out_ray_hit) *out_ray_hit = 1;
            return 0;
        }
        float d_total = cur_origin + (d_seg > 0.0f ? d_seg : 0.0f);
        int in_self_cyl = 0;
        if (have_self_cyl) {
            float rel_z = hit_pos.z - self_wroot->z;
            if (ecp_xy_dist(hit_pos, *self_wroot) < self_cyl_r &&
                rel_z >= -0.50f && rel_z <= self_cyl_z) {
                in_self_cyl = 1;
            }
        }
        /* When self_wroot cylinder is provided, skip ONLY hits inside the walker's own hull cylinder
         * (never real cliffs/walls outside r=3.20m), and advance strictly by d_total + 0.35m without
         * jumping across untested world space into single-sided static mesh back-faces. */
        int should_skip = (hop < 15) &&
                          (have_self_cyl ? in_self_cyl : (fallback_skip > 0.0f && d_total < fallback_skip));
        if (should_skip) {
            float next_origin = d_total + 0.35f;
            if (next_origin <= cur_origin + 0.05f) next_origin = cur_origin + 0.35f;
            cur_origin = next_origin;
            if (cur_origin >= desired_len) break;
            continue;
        }

        if (out_ray_hit) *out_ray_hit = 1;
        if (d_total <= margin) {
            return 0;
        }
        float clamped = d_total - margin;
        if (clamped < allowed_len) allowed_len = clamped;
        break;
    }

    if (allowed_len <= 1e-4f) return 0;

    float nx = cam_pos.x + dir.x * allowed_len;
    float ny = cam_pos.y + dir.y * allowed_len;
    float nz = cam_pos.z + dir.z * allowed_len;
    if (!isfinite(nx) || !isfinite(ny) || !isfinite(nz)) return 0;

    if (isfinite(pitch_deg) && fabsf(pitch_deg) > 1e-4f) {
        /* Orthonormalize [right, forward, up] (det == +1.0) and rotate forward & up around right
         * by theta = pitch_deg * (PI / 180) * blend, clamped so |out_fwd.z| <= 0.92f. */
        EcpVec3 r_orth = cam_right;
        float rf = ecp_dot(r_orth, cam_fwd);
        EcpVec3 f_orth = ecp_sub(cam_fwd, ecp_scale(r_orth, rf));
        if (ecp_normalize(&f_orth)) {
            EcpVec3 u_orth = ecp_cross(r_orth, f_orth);
            EcpVec3 raw_up = ecp_v3(game_pose[6], game_pose[7], game_pose[8]);
            if (ecp_normalize(&u_orth) && ecp_dot(u_orth, raw_up) > 0.25f) {
                float theta = (pitch_deg * 0.017453292519943295f) * blend;
                EcpVec3 cand_f = ecp_add(ecp_scale(f_orth, cosf(theta)), ecp_scale(u_orth, sinf(theta)));
                if (fabsf(cand_f.z) > 0.92f) {
                    if (fabsf(f_orth.z) >= 0.92f) {
                        theta = 0.0f;
                        cand_f = f_orth;
                    } else {
                        float lo = 0.0f, hi = theta;
                        for (int b = 0; b < 12; b++) {
                            float mid = 0.5f * (lo + hi);
                            float mz = f_orth.z * cosf(mid) + u_orth.z * sinf(mid);
                            if (fabsf(mz) <= 0.92f) lo = mid;
                            else hi = mid;
                        }
                        theta = lo;
                        cand_f = ecp_add(ecp_scale(f_orth, cosf(theta)), ecp_scale(u_orth, sinf(theta)));
                    }
                }
                if (ecp_normalize(&cand_f)) {
                    EcpVec3 cand_u = ecp_cross(r_orth, cand_f);
                    if (ecp_normalize(&cand_u)) {
                        out_pose[0] = r_orth.x; out_pose[1] = r_orth.y; out_pose[2] = r_orth.z;
                        out_pose[3] = cand_f.x; out_pose[4] = cand_f.y; out_pose[5] = cand_f.z;
                        out_pose[6] = cand_u.x; out_pose[7] = cand_u.y; out_pose[8] = cand_u.z;
                    }
                }
            }
        }
    }

    out_pose[9] = nx;
    out_pose[10] = ny;
    out_pose[11] = nz;
    if (out_applied_len) *out_applied_len = allowed_len;
    return 1;
}

static inline int ecp_compute_clamped_pose_profiled(
    const float game_pose[16],
    float pullback_distance,
    float lift_z,
    float blend,
    float safety_margin,
    float self_skip_max,
    uint32_t query_id,
    EcpRaycastFn raycast,
    float out_pose[16],
    float* out_applied_len,
    int* out_ray_hit)
{
    return ecp_compute_clamped_pose_rig(
        game_pose,
        pullback_distance,
        lift_z,
        0.0f,
        0.0f,
        blend,
        safety_margin,
        self_skip_max,
        NULL,
        0.0f,
        0.0f,
        query_id,
        raycast,
        out_pose,
        out_applied_len,
        out_ray_hit);
}

static inline int ecp_compute_clamped_pose_ex(
    const float game_pose[16],
    float pullback_distance,
    float lift_z,
    float blend,
    float safety_margin,
    uint32_t query_id,
    EcpRaycastFn raycast,
    float out_pose[16],
    float* out_applied_len,
    int* out_ray_hit)
{
    return ecp_compute_clamped_pose_profiled(
        game_pose,
        pullback_distance,
        lift_z,
        blend,
        safety_margin,
        0.0f,
        query_id,
        raycast,
        out_pose,
        out_applied_len,
        out_ray_hit);
}

static inline int ecp_compute_clamped_pose(
    const float game_pose[16],
    float pullback_distance,
    float lift_z,
    float blend,
    float safety_margin,
    uint32_t query_id,
    EcpRaycastFn raycast,
    float out_pose[16],
    float* out_applied_len)
{
    return ecp_compute_clamped_pose_ex(
        game_pose,
        pullback_distance,
        lift_z,
        blend,
        safety_margin,
        query_id,
        raycast,
        out_pose,
        out_applied_len,
        NULL);
}

#endif /* ECP_PULLBACK_MATH_H */

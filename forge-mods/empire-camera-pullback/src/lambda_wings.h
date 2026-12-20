/* Only build_lambda_wings.py adds these visual-only leaves to the Empire
 * personnel UNIT. Pelican-1 has its own keyed animations in patch_1036. */
#ifndef ECP_LAMBDA_WINGS_H
#define ECP_LAMBDA_WINGS_H

#include <math.h>
#include <stdint.h>
#include <string.h>
#include "pullback_math.h"

#define ECP_SEAF_STRAT_116  0x3EC790806D0B0540ULL
#define ECP_SEAF_MOD_1401   0xA56F9F7E8CD25D04ULL
#define ECP_LAMBDA_UNIT     0x18F11A4E18192CFEULL
#define ECP_LAMBDA_PORT     137u
#define ECP_LAMBDA_STBD     138u
#define ECP_LAMBDA_NODES    139u
#define ECP_LAMBDA_PORT_ID  0x703BF4F7u
#define ECP_LAMBDA_STBD_ID  0xAEAEBB0Cu

typedef struct EcpLanding {
    uint32_t generation, ref;
    float anchor_pos[3];
    int valid;
    EcpVec3 prev_root;
    uint64_t prev_ms;
    float hspeed, vz;
    int have_velocity, fast, far_from_pad;
    int landing_latched, departing_latched, crashing_latched;
    float fold_t, min_fold_t, min_height;
    unsigned plunge_samples;
    uint64_t crash_t0_ms;
    float crash_elapsed_s, crash_duration_s, roll_sign;
    uintptr_t root_locals;
    int have_base_root_rot;
    float base_root_rot[9], last_written_root[9];
} EcpLanding;

static inline int ecp_seaf_transport(uint64_t res)
{
    return res == ECP_SEAF_STRAT_116 || res == ECP_SEAF_MOD_1401;
}

/* Use displacement of the craft itself, never changes in beacon elevation,
 * to measure descent. A pause, teleport or duplicate substep is not a dive. */
static inline void ecp_lambda_motion(EcpLanding* s, EcpVec3 root, uint64_t ms,
                                     float height, int detect_plunge)
{
    if (s->prev_ms && ms == s->prev_ms) return;
    uint64_t delta = ms - s->prev_ms;
    EcpVec3 move = ecp_sub(root, s->prev_root);
    /* Render may run faster than replication. Count a repeated root as
     * stationary only after a real hold, keeping dt across short repeats. */
    if (s->prev_ms && delta < 50 && move.x == 0 && move.y == 0 && move.z == 0) return;
    int continuous = s->prev_ms && delta <= 500;
    s->prev_ms = ms;
    s->prev_root = root;
    float dt = (float)delta * 0.001f;
    if (!continuous || ecp_len(move) > 180.0f * dt) {
        s->have_velocity = 0;
        s->plunge_samples = 0;
        return;
    }
    float horizontal = sqrtf(move.x * move.x + move.y * move.y) / dt;
    float vertical = move.z / dt;
    float alpha = s->have_velocity ? dt / (0.07f + dt) : 1.0f;
    s->hspeed += alpha * (horizontal - s->hspeed);
    s->vz += alpha * (vertical - s->vz);
    s->have_velocity = 1;
    /* A steep, sustained plunge must outrun both lateral fly-in and the
     * normal ~13.6 m/s approach. Reject isolated network corrections. */
    if (detect_plunge && height > 6.0f && vertical <= -16.5f && s->vz <= -16.5f &&
        -s->vz > s->hspeed) {
        if (s->plunge_samples < 2) ++s->plunge_samples;
    } else {
        s->plunge_samples = 0;
    }
}

static inline float ecp_lambda_fold(EcpLanding* s, float height, float xy)
{
    if (s->crashing_latched) return s->fold_t = 1.0f;
    if (s->plunge_samples) return s->fold_t; /* Hold while confirming a possible shootdown. */
    if (!s->landing_latched) {
        s->fast = s->hspeed > (s->fast ? 9.0f : 11.5f);
        s->far_from_pad = xy > (s->far_from_pad ? 24.0f : 30.0f);
        if (!s->have_velocity || s->fast || s->far_from_pad || xy > 24.0f ||
            s->hspeed > 10.5f || height > 34.0f || s->vz > 1.0f) return s->fold_t = 1.0f;
        s->landing_latched = 1;
        s->min_height = height;
    }
    if (!s->departing_latched) {
        int low = s->min_height <= 8.5f || s->min_fold_t <= 0.15f;
        if (low && s->have_velocity && s->vz >= 2.5f && height > s->min_height + 1.2f) {
            s->departing_latched = 1;
        } else {
            s->min_height = fminf(s->min_height, height);
            float raw = fmaxf(0.0f, (height - 6.5f) / (33.0f - 6.5f));
            s->min_fold_t = fminf(s->min_fold_t, raw);
            return s->fold_t = s->min_fold_t;
        }
    }
    float raw = fminf(1.0f, (height - 6.5f) / (26.0f - 6.5f));
    return s->fold_t = fmaxf(s->fold_t, raw);
}

static inline int ecp_lambda_hinges_valid(const float poses[2][16])
{
    for (int i = 0; i < 2; ++i) {
        const float* p = poses[i];
        const float side = i == 0 ? -1.0f : 1.0f;
        if (fabsf(p[9] - (side * 2.75f + 0.01747764f)) > 0.002f ||
            fabsf(p[10] - 1.0951973f) > 0.002f || fabsf(p[11] + 2.397218f) > 0.002f) return 0;
        for (int j = 0; j < 16; ++j) {
            if (!isfinite(p[j]) || (j >= 12 && j < 15 && fabsf(p[j] - 1.0f) > 0.001f)) return 0;
        }
    }
    return 1;
}

/* Absolute rotations about local +Y. The latched fraction is linear in
 * height, then eased once here for both descent and departure. */
static inline int ecp_lambda_poses(float t, float poses[2][16])
{
    if (!isfinite(t) || t < 0 || t > 1) return 0;
    const float pi = 3.14159265358979323846f;
    const float angle = (123.0f * pi / 180.0f) * (0.5f - 0.5f * cosf(pi * t));
    const float c = cosf(angle), s = sinf(angle);
    for (int i = 0; i < 2; ++i) {
        float v = i == 0 ? -s : s;
        const float basis[9] = { c, 0, -v, 0, 1, 0, v, 0, c };
        memcpy(poses[i], basis, sizeof(basis));
    }
    return 1;
}

/* The peer owns the crash clock when present. A retired peer entry or a
 * standalone plunge continues locally, without restarting or reversing. */
static inline void ecp_lambda_crash_clock(EcpLanding* s, uint64_t ms, int reported,
                                          float elapsed, float duration, float spin)
{
    if (!s->crashing_latched) {
        if (!reported && s->plunge_samples < 2) return;
        s->crashing_latched = 1;
        s->crash_t0_ms = ms;
        s->crash_duration_s = reported && duration > 0.0f ? fminf(2.0f, duration) : 2.0f;
        s->roll_sign = reported && spin < 0.0f ? -1.0f : 1.0f;
    }
    if (reported) {
        s->crash_elapsed_s = fmaxf(s->crash_elapsed_s, fminf(2.0f, elapsed));
        uint64_t age = (uint64_t)(s->crash_elapsed_s * 1000.0f + 0.5f);
        s->crash_t0_ms = ms > age ? ms - age : 0;
    } else if (ms >= s->crash_t0_ms) {
        float age = (float)(ms - s->crash_t0_ms) * 0.001f;
        s->crash_elapsed_s = fmaxf(s->crash_elapsed_s, fminf(age, 2.0f));
    }
}

/* Compare rotation only. The engine can update translation while leaving
 * our last rotation in place. Always pitch and roll from the clean basis. */
static inline int ecp_lambda_crash_pose(EcpLanding* s, uintptr_t locals, float p[16])
{
    int held = s->have_base_root_rot && s->root_locals == locals;
    for (int i = 0; held && i < 9; ++i) {
        held = isfinite(p[i]) && fabsf(p[i] - s->last_written_root[i]) <= 1e-5f;
    }
    if (held) memcpy(p, s->base_root_rot, sizeof(s->base_root_rot));
    if (!ecp_rigid_local(p)) return 0;
    if (!held) {
        memcpy(s->base_root_rot, p, sizeof(s->base_root_rot));
        s->have_base_root_rot = 1;
        s->root_locals = locals;
    }
    float t = fminf(1.0f, s->crash_elapsed_s / s->crash_duration_s);
    float pitch = -58.0f * 0.01745329252f * t * t;
    float roll = s->roll_sign * 210.0f * 0.01745329252f * s->crash_elapsed_s;
    EcpVec3 r = ecp_load3(p), f = ecp_load3(p + 3), u = ecp_load3(p + 6);
    EcpVec3 nose = ecp_add(ecp_scale(f, cosf(pitch)), ecp_scale(u, sinf(pitch)));
    EcpVec3 top = ecp_cross(r, nose);
    EcpVec3 side = ecp_sub(ecp_scale(r, cosf(roll)), ecp_scale(top, sinf(roll)));
    ecp_store3(p, side);
    ecp_store3(p + 3, nose);
    ecp_store3(p + 6, ecp_cross(side, nose));
    memcpy(s->last_written_root, p, sizeof(s->last_written_root));
    return 1;
}
#endif

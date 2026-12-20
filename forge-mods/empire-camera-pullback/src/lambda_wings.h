/* Only build_lambda_wings.py adds these visual-only leaves to the Empire
 * personnel UNIT. Pelican-1 has its own keyed animations in patch_1036. */
#ifndef ECP_LAMBDA_WINGS_H
#define ECP_LAMBDA_WINGS_H

#include <math.h>
#include <stdint.h>
#include <string.h>
#include "hellforge_mod.h"
#include "pullback_math.h"

#define ECP_SEAF_STRAT_116  0x3EC790806D0B0540ULL
#define ECP_SEAF_MOD_1401   0xA56F9F7E8CD25D04ULL
#define ECP_EXTRACTION_PELICAN 0x8C3D23C34E3C26A1ULL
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
    int have_sample;
    uint64_t prev_ms;
    float hspeed, vz, motion_dt;
    int have_velocity, fast, far_from_pad;
    int landing_latched, departing_latched, crashing_latched, reported_by_peer, peer_vetoed;
    float fold_t, min_fold_t, min_height;
    unsigned plunge_samples, recovery_samples;
    uint64_t crash_t0_ms;
    float crash_elapsed_s, crash_duration_s, roll_sign;
    uintptr_t root_locals;
    int have_base_root_rot;
    float base_root_rot[9], last_written_root[9];
} EcpLanding;

static inline int ecp_seaf_transport(uint64_t res)
{
    if (res == HF_ENTITY_PELICAN_GUNSHIP || res == ECP_EXTRACTION_PELICAN) return 0;
    return res == ECP_SEAF_STRAT_116 || res == ECP_SEAF_MOD_1401;
}

/* Use displacement of the craft itself, never changes in beacon elevation,
 * to measure descent. A pause, teleport or duplicate substep is not a dive. */
static inline void ecp_lambda_motion(EcpLanding* s, EcpVec3 root, uint64_t ms,
                                     float height, int detect_plunge)
{
    s->motion_dt = 0;
    if (s->have_sample && ms == s->prev_ms) return;
    uint64_t delta = ms - s->prev_ms;
    EcpVec3 move = ecp_sub(root, s->prev_root);
    float distance = ecp_len(move);
    int stationary = distance < 1e-4f;
    /* Keep the last distinct sample across 10 Hz replication plus jitter.
     * Repeated render frames count neither as plunges nor as recovery. */
    if (s->have_sample && stationary && delta < 160) return;
    int continuous = s->have_sample && ms > s->prev_ms && (stationary || delta <= 500);
    s->have_sample = 1;
    s->prev_ms = ms;
    s->prev_root = root;
    float dt = (float)delta * 0.001f;
    if (continuous) s->motion_dt = dt;
    if (!continuous || distance > 180.0f * dt) {
        s->have_velocity = 0;
        s->plunge_samples = 0;
        return;
    }
    if (stationary) {
        s->vz = s->hspeed = 0.0f;
        s->have_velocity = 1;
        s->plunge_samples = 0;
        return;
    }
    float horizontal = sqrtf(move.x * move.x + move.y * move.y) / dt;
    float vertical = move.z / dt;
    float alpha = s->have_velocity ? dt / (0.07f + dt) : 1.0f;
    s->hspeed += alpha * (horizontal - s->hspeed);
    /* Filter small altitude corrections on approach and liftoff, keeping
     * the faster response for actual plunges. */
    if (s->landing_latched && !s->crashing_latched && s->have_velocity && fabsf(vertical) < 16.0f)
        alpha = dt / (0.22f + dt);
    s->vz += alpha * (vertical - s->vz);
    s->have_velocity = 1;
    /* A steep, sustained plunge must outrun both lateral fly-in and the
     * normal ~13.6 m/s approach. Reject isolated network corrections. */
    if (detect_plunge && height > 6.0f && vertical <= -16.0f && s->vz <= -16.0f &&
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
    s->fast = s->hspeed > (s->fast ? 9.0f : 11.5f);
    s->far_from_pad = xy > (s->far_from_pad ? 24.0f : 30.0f);
    if (!s->landing_latched) {
        if (s->have_velocity && !s->fast && !s->far_from_pad && height <= 34.0f && s->vz <= 1.0f) {
            s->landing_latched = 1;
            s->min_height = height;
        }
    } else if (s->departing_latched) {
        /* A low hold can turn back into a landing. Restart the descent curve here. */
        if (s->have_velocity && s->vz <= -1.5f && !s->far_from_pad && height < 33.0f) {
            s->departing_latched = 0;
            s->min_height = height;
            s->min_fold_t = 1.0f;
        }
    } else {
        int low = s->min_height <= 8.5f || s->min_fold_t <= 0.15f;
        if (height > 10.0f && ((s->far_from_pad && s->fast) || xy > 36.0f ||
            (s->have_velocity && s->vz >= 2.0f && height > 14.0f && !low))) {
            s->landing_latched = 0;
            s->min_height = height;
            s->min_fold_t = 1.0f;
        } else if (low && s->have_velocity && s->vz >= 2.5f && height > s->min_height + 1.2f) {
            s->departing_latched = 1;
        }
    }
    if (!s->landing_latched) {
        /* A redirect can move the beacon instantly. Open over at most half a second. */
        return s->fold_t = fminf(1.0f, s->fold_t + 2.0f * s->motion_dt);
    }
    if (!s->departing_latched) {
        s->min_height = fminf(s->min_height, height);
        float raw = fmaxf(0.0f, (height - 6.5f) / (33.0f - 6.5f));
        s->min_fold_t = fminf(s->min_fold_t, raw);
        return s->fold_t = s->min_fold_t;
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

/* A negative query after a publication vetoes this spawn's local fallback.
 * Joiners never saw a publication. An unloaded provider has no veto. */
static inline void ecp_lambda_crash_clock(EcpLanding* s, uint64_t ms, int provider_present, int reported,
                                          float elapsed, float duration, float spin)
{
    if (reported || !provider_present) s->peer_vetoed = 0;
    else if (s->reported_by_peer) s->peer_vetoed = 1;
    if (!provider_present) s->reported_by_peer = 0;

    if (!s->crashing_latched || reported || !s->have_velocity)
        s->recovery_samples = 0;
    else if (!s->reported_by_peer && s->motion_dt > 0.0f)
        s->recovery_samples = s->vz > -4.0f ? s->recovery_samples + 1 : 0;

    if (s->peer_vetoed || s->recovery_samples >= 2) {
        s->crashing_latched = 0;
        s->reported_by_peer = 0;
        s->plunge_samples = s->recovery_samples = 0;
        s->crash_elapsed_s = 0.0f;
        return;
    }
    if (!s->crashing_latched) {
        if (!reported && s->plunge_samples < 2) return;
        s->crashing_latched = 1;
        s->crash_t0_ms = ms;
        s->crash_duration_s = 2.0f;
        s->roll_sign = 1.0f;
    }
    if (reported) {
        if (!s->reported_by_peer) s->roll_sign = spin < 0.0f ? -1.0f : 1.0f;
        s->reported_by_peer = 1;
        s->crash_duration_s = duration > 0.0f ? fminf(12.0f, duration) : 2.0f;
        s->crash_elapsed_s = fminf(s->crash_duration_s, fmaxf(s->crash_elapsed_s, elapsed));
        uint64_t age = (uint64_t)(s->crash_elapsed_s * 1000.0f + 0.5f);
        s->crash_t0_ms = ms > age ? ms - age : 0;
    } else if (ms >= s->crash_t0_ms) {
        float age = (float)(ms - s->crash_t0_ms) * 0.001f;
        s->crash_elapsed_s = fminf(s->crash_duration_s, fmaxf(s->crash_elapsed_s, age));
    }
}

/* Compare rotation only. The engine can update translation while leaving
 * our last rotation in place. Always pitch and roll from the clean basis. */
static inline int ecp_lambda_root_held(const EcpLanding* s, uintptr_t locals, const float p[16])
{
    int held = s->have_base_root_rot && s->root_locals == locals;
    for (int i = 0; held && i < 9; ++i) {
        held = isfinite(p[i]) && fabsf(p[i] - s->last_written_root[i]) <= 1e-5f;
    }
    return held;
}

static inline int ecp_lambda_crash_pose(EcpLanding* s, uintptr_t locals, float p[16])
{
    int held = ecp_lambda_root_held(s, locals, p);
    /* Orthonormalize only the working pose. Withdrawal restores the exact engine basis. */
    float rigid[16];
    memcpy(rigid, p, sizeof(rigid));
    if (held) memcpy(rigid, s->base_root_rot, sizeof(s->base_root_rot));
    if (!ecp_rigid_local(rigid)) return 0;
    if (!held) {
        memcpy(s->base_root_rot, p, sizeof(s->base_root_rot));
        s->have_base_root_rot = 1;
        s->root_locals = locals;
    }
    float t = fminf(1.0f, s->crash_elapsed_s / s->crash_duration_s);
    float pitch = -58.0f * 0.01745329252f * t * t;
    float roll = s->roll_sign * 210.0f * 0.01745329252f * s->crash_elapsed_s;
    EcpVec3 r = ecp_load3(rigid), f = ecp_load3(rigid + 3), u = ecp_load3(rigid + 6);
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

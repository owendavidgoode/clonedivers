/* Only build_lambda_wings.py adds these visual-only leaves to the Empire
 * personnel UNIT. Pelican-1 has its own keyed animations in patch_1036. */
#ifndef ECP_LAMBDA_WINGS_H
#define ECP_LAMBDA_WINGS_H

#include <math.h>
#include <stdint.h>
#include <string.h>

#define ECP_SEAF_STRAT_116  0x3EC790806D0B0540ULL
#define ECP_SEAF_MOD_1401   0xA56F9F7E8CD25D04ULL
#define ECP_LAMBDA_UNIT     0x18F11A4E18192CFEULL
#define ECP_LAMBDA_PORT     137u
#define ECP_LAMBDA_STBD     138u
#define ECP_LAMBDA_NODES    139u
#define ECP_LAMBDA_PORT_ID  0x703BF4F7u
#define ECP_LAMBDA_STBD_ID  0xAEAEBB0Cu

static inline int ecp_seaf_transport(uint64_t res)
{
    return res == ECP_SEAF_STRAT_116 || res == ECP_SEAF_MOD_1401;
}

/* Absolute rotations about local +Y, with the same cosine easing on descent
 * and ascent. Finish folding above the ground before the ramp opens. */
static inline int ecp_lambda_poses(float height, float poses[2][16])
{
    if (!isfinite(height) || fabsf(height) > 10000.0f) return 0;
    const float t = fminf(1.0f, fmaxf(0.0f, (height - 4.5f) / (18.0f - 4.5f)));
    const float pi = 3.14159265358979323846f;
    const float angle = (123.0f * pi / 180.0f) * (0.5f - 0.5f * cosf(pi * t));
    const float c = cosf(angle), s = sinf(angle);
    for (int i = 0; i < 2; ++i) {
        float* p = poses[i];
        const float side = i == 0 ? -1.0f : 1.0f;
        if (fabsf(p[9] - (side * 2.75f + 0.01747764f)) > 0.002f ||
            fabsf(p[10] - 1.0951973f) > 0.002f || fabsf(p[11] + 2.397218f) > 0.002f) return 0;
        for (int j = 0; j < 16; ++j) {
            if (!isfinite(p[j]) || (j >= 12 && j < 15 && fabsf(p[j] - 1.0f) > 0.001f)) return 0;
        }
    }
    for (int i = 0; i < 2; ++i) {
        float v = i == 0 ? -s : s;
        const float basis[9] = { c, 0, -v, 0, 1, 0, v, 0, c };
        memcpy(poses[i], basis, sizeof(basis));
    }
    return 1;
}
#endif

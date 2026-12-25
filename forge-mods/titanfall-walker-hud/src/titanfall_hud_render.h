/* Pure math, telemetry structs, and SDK 17 HfDraw Walker Tactical Cockpit HUD renderers (0.2.0):
 *   - Republic Rothana Heavy Eng. 6-leg AT-TE Tactical OS (198-node Clonedivers AT-TE, preserved unchanged)
 *   - Imperial Kuat Drive Yards 2-leg AT-ST Targeting Computer Visor (106-node 2.28x Empire AT-ST) */
#ifndef TFH_RENDER_H
#define TFH_RENDER_H

#include "hellforge_mod.h"
#include "titanfall_hud_options.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TFH_PI            3.14159265358979323846f
#define TFH_RAD2DEG       (180.0f / TFH_PI)
#define TFH_DEG2RAD       (TFH_PI / 180.0f)
#define TFH_BOOT_DURATION 0.15f
#define TFH_SHUT_DURATION 0.20f
#define TFH_MAX_MOUNTS    4u

/* 2.28x film-scale AT-ST cab clearance & Havok riser bounds (from S2c cockpit geometry:
 * cab front armor Y=+1.42m, lifted cab pilot head Y=-1.10m / Z=8.07m, stock 1.0x physics top ~3.90m). */
#define TFH_ATST_CAB_FRONT_CLEARANCE_M 1.45f
#define TFH_ATST_CAB_PILOT_HEAD_Y      (-1.10f)
#define TFH_ATST_CAB_PILOT_HEAD_Z      8.07f
#define TFH_ATST_CAB_HEAD_SEPARATION_M 1.10f
#define TFH_ATST_RISER_BASE_Z          4.25f
#define TFH_ATST_RISER_FWD_M           0.20f
#define TFH_ATST_EYE_DUCK_MAX_M        0.45f

/* Pinned child weapon entity/unit resource IDs for Imperial AT-ST chin & cheek pod classification. */
#define TFH_WPN_EXO45_LEFT_GATLING_ID  0x824B7E0C4C879EB5ULL
#define TFH_WPN_EXO45_RIGHT_ROCKET_ID  0x08F6089289C83D22ULL
#define TFH_WPN_EXO49_RIGHT_AC_ID      0xFF9878576A4C543BULL
#define TFH_WPN_EXO49_LEFT_AC_ID       0xE5F64DCC3BFE9DD1ULL
#define TFH_WPN_EXO51_RIGHT_FLAME_ID   0x17C5D12D8D5DEE2CULL
#define TFH_WPN_EXO51_LEFT_CANNON_ID   0x0736BEE2D6328726ULL
#define TFH_WPN_EXO55_RIGHT_WPN_ID     0xDF51FE8D62F294BEULL
#define TFH_WPN_EXO55_LEFT_WPN_ID      0x65489809A8181B96ULL

typedef struct TfhVec3 {
    float x, y, z;
} TfhVec3;

typedef struct TfhMountTelemetry {
    uint8_t present;
    int32_t rounds;
    int32_t capacity;
    uint64_t resource;
} TfhMountTelemetry;

typedef struct TfhGameTelemetry {
    uint32_t avatar_entity;
    uint32_t avatar_ref;
    uint32_t walker_entity;
    uint32_t walker_ref;
    uint64_t walker_res;
    int32_t hull_hp;
    int32_t hull_max_hp;
    float speed_mps;
    int speed_valid;
    uint32_t mount_count;
    TfhMountTelemetry mounts[TFH_MAX_MOUNTS];
} TfhGameTelemetry;

typedef struct TfhPoseTelemetry {
    int mounted;
    int optics_ready;
    int is_atst;
    int first_person;
    int first_person_unavailable;
    int hud_hidden_by_user;
    float heading_deg;         /* 0 = +Y (North), 90 = +X (East), [0..360) */
    float walker_yaw_deg;      /* Chassis forward heading [0..360) */
    float pitch_deg;           /* Camera aim pitch [-89..+89] degrees */
    float walker_pitch_deg;    /* Chassis terrain pitch [-89..+89] degrees */
    float walker_roll_deg;     /* Chassis terrain roll [-89..+89] degrees */
    float walker_stride_delta; /* Bipedal foot elevation delta [-1..+1] */
    float cam_fov;
    uint32_t avatar_entity, avatar_ref, walker_entity, walker_ref;
    uint64_t walker_resource;
} TfhPoseTelemetry;

static inline TfhVec3 tfh_v3(float x, float y, float z)
{
    TfhVec3 v = {x, y, z};
    return v;
}

static inline float tfh_dot(TfhVec3 a, TfhVec3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static inline float tfh_len(TfhVec3 a)
{
    return sqrtf(tfh_dot(a, a));
}

static inline int tfh_normalize(TfhVec3* v)
{
    float l = tfh_len(*v);
    if (!isfinite(l) || l < 1e-5f) return 0;
    v->x /= l;
    v->y /= l;
    v->z /= l;
    return 1;
}

/* A ray hit must not collapse the canopy onto the pilot/spine. This rejects
 * ambiguous near/self hits rather than skipping collision geometry. */
static inline int tfh_canopy_clearance_ok(TfhVec3 anchor, TfhVec3 final_pos, TfhVec3 pilot, float requested)
{
    TfhVec3 travel = tfh_v3(final_pos.x - anchor.x, final_pos.y - anchor.y, final_pos.z - anchor.z);
    TfhVec3 separation = tfh_v3(final_pos.x - pilot.x, final_pos.y - pilot.y, final_pos.z - pilot.z);
    float distance = tfh_len(travel), pilot_distance = tfh_len(separation);
    float minimum = fminf(0.75f, requested * 0.5f);
    return isfinite(requested) && requested > 0.0f && isfinite(distance) && isfinite(pilot_distance) &&
           distance >= minimum && pilot_distance >= 0.75f;
}

/* Extends canopy clearance validation to the 2.28x film-scale AT-ST armored head cab:
 * rejects wall-clamped poses pushed back inside the +1.42m opaque cab faceplate or near the lifted cab pilot head. */
static inline int tfh_walker_canopy_clearance_ok(
    int is_atst,
    TfhVec3 wroot,
    TfhVec3 wfwd,
    TfhVec3 wup,
    TfhVec3 anchor,
    TfhVec3 final_pos,
    TfhVec3 pilot,
    float requested)
{
    if (!tfh_canopy_clearance_ok(anchor, final_pos, pilot, requested)) return 0;
    if (!is_atst) return 1;

    TfhVec3 travel = tfh_v3(final_pos.x - anchor.x, final_pos.y - anchor.y, final_pos.z - anchor.z);
    float distance = tfh_len(travel);
    float min_cab_front = fminf(TFH_ATST_CAB_FRONT_CLEARANCE_M, requested * 0.70f);
    if (!isfinite(distance) || distance < min_cab_front) return 0;

    TfhVec3 cab_head = tfh_v3(
        wroot.x + wfwd.x * TFH_ATST_CAB_PILOT_HEAD_Y + wup.x * TFH_ATST_CAB_PILOT_HEAD_Z,
        wroot.y + wfwd.y * TFH_ATST_CAB_PILOT_HEAD_Y + wup.y * TFH_ATST_CAB_PILOT_HEAD_Z,
        wroot.z + wfwd.z * TFH_ATST_CAB_PILOT_HEAD_Y + wup.z * TFH_ATST_CAB_PILOT_HEAD_Z);
    TfhVec3 head_sep = tfh_v3(final_pos.x - cab_head.x, final_pos.y - cab_head.y, final_pos.z - cab_head.z);
    float head_dist = tfh_len(head_sep);
    return isfinite(head_dist) && head_dist >= TFH_ATST_CAB_HEAD_SEPARATION_M;
}

/* Converts a Stingray forward vector (+X East, +Y North, +Z Up) into compass heading [0, 360) and pitch [-89, +89]. */
static inline void tfh_angles_from_forward(TfhVec3 fwd, float* out_heading_deg, float* out_pitch_deg)
{
    if (!tfh_normalize(&fwd)) {
        if (out_heading_deg) *out_heading_deg = 0.0f;
        if (out_pitch_deg) *out_pitch_deg = 0.0f;
        return;
    }
    float hdg = atan2f(fwd.x, fwd.y) * TFH_RAD2DEG;
    if (!isfinite(hdg)) hdg = 0.0f;
    while (hdg < 0.0f) hdg += 360.0f;
    while (hdg >= 360.0f) hdg -= 360.0f;

    float cz = fwd.z;
    if (cz > 0.9998f) cz = 0.9998f;
    if (cz < -0.9998f) cz = -0.9998f;
    float pitch = asinf(cz) * TFH_RAD2DEG;
    if (!isfinite(pitch)) pitch = 0.0f;
    if (pitch > 89.0f) pitch = 89.0f;
    if (pitch < -89.0f) pitch = -89.0f;

    if (out_heading_deg) *out_heading_deg = hdg;
    if (out_pitch_deg) *out_pitch_deg = pitch;
}

/* Signed shortest angular delta (target - ref) in [-180, +180]. */
static inline float tfh_wrap_delta_deg(float target_deg, float ref_deg)
{
    float d = fmodf(target_deg - ref_deg, 360.0f);
    if (!isfinite(d)) return 0.0f;
    if (d > 180.0f) d -= 360.0f;
    if (d < -180.0f) d += 360.0f;
    return d;
}

static inline uint8_t tfh_u8_alpha(float base_a, float scale)
{
    float v = base_a * scale;
    if (!isfinite(v) || v <= 0.0f) return 0u;
    if (v >= 255.0f) return 255u;
    return (uint8_t)(v + 0.5f);
}

static inline HfColour tfh_rgba(uint8_t r, uint8_t g, uint8_t b, float base_a, float alpha_scale)
{
    return HF_RGBA(r, g, b, tfh_u8_alpha(base_a, alpha_scale));
}

/* Classifies an AT-ST weapon bay as Chin Twin-Blaster vs Cheek Pod using pinned mount resources or capacity profile. */
static inline const char* tfh_atst_mount_label(const TfhGameTelemetry* gt, uint32_t slot, uint32_t shown)
{
    if (!gt || slot >= TFH_MAX_MOUNTS) return shown == 0u ? "CHIN TWIN-BLASTER" : "CHEEK POD // ORD";
    uint64_t res = gt->mounts[slot].resource;
    if (res == TFH_WPN_EXO45_LEFT_GATLING_ID ||
        res == TFH_WPN_EXO51_RIGHT_FLAME_ID ||
        res == TFH_WPN_EXO55_RIGHT_WPN_ID) {
        return "CHIN TWIN-BLASTER";
    }
    if (res == TFH_WPN_EXO45_RIGHT_ROCKET_ID ||
        res == TFH_WPN_EXO51_LEFT_CANNON_ID ||
        res == TFH_WPN_EXO55_LEFT_WPN_ID) {
        return "CHEEK POD // ORD";
    }
    if (res == TFH_WPN_EXO49_RIGHT_AC_ID || res == TFH_WPN_EXO49_LEFT_AC_ID) {
        return shown == 0u ? "CHIN TWIN-BLASTER" : "CHEEK / AUX POD";
    }

    int has_high_cap = 0, has_low_cap = 0;
    for (uint32_t i = 0u; i < TFH_MAX_MOUNTS; i++) {
        if (!gt->mounts[i].present) continue;
        if (gt->mounts[i].capacity >= 60) has_high_cap = 1;
        else if (gt->mounts[i].capacity > 0) has_low_cap = 1;
    }
    if (has_high_cap && has_low_cap) {
        return (gt->mounts[slot].capacity >= 60) ? "CHIN TWIN-BLASTER" : "CHEEK POD // ORD";
    }
    return shown == 0u ? "CHIN TWIN-BLASTER" : "CHEEK POD // ORD";
}

/* Republic Rothana Heavy Eng. 6-Leg AT-TE Tactical OS Visor (198-node Clonedivers AT-TE, preserved unchanged). */
static inline void tfh_render_republic_atte_hud(
    const HfDraw* d,
    const TfhOptions* opts,
    const TfhGameTelemetry* gt,
    const TfhPoseTelemetry* pt,
    float boot,
    float op,
    float anim_time)
{
    const float w = d->width;
    const float h = d->height;
    const float cx = w * 0.5f;
    const float cy = h * 0.5f;

    if (!pt->optics_ready) {
        d->text(cx, h * 0.82f, "WALKER LINK ACTIVE // OPTICS SYNC", 18.0f,
                HF_FACE_TITLE, HF_ALIGN_CENTRE, tfh_rgba(76u, 216u, 255u, 230.0f, op));
        return;
    }

    int hull_known = gt->hull_max_hp > 0 && gt->hull_hp >= 0;
    float hp_frac = 0.0f;
    if (hull_known) {
        hp_frac = (float)gt->hull_hp / (float)gt->hull_max_hp;
        hp_frac = tfh_clampf(hp_frac, 0.0f, 1.0f, 1.0f);
    }
    int crit_pulse = (hull_known && hp_frac < 0.30f) ? 1 : 0;
    float pulse = crit_pulse ? (0.65f + 0.35f * sinf(anim_time * 9.0f)) : 1.0f;

    uint8_t pri_r = 76u, pri_g = 216u, pri_b = 255u; /* Titanfall / Republic Holo-Cyan */
    uint8_t hull_r = pri_r, hull_g = pri_g, hull_b = pri_b;
    if (hull_known && hp_frac < 0.30f) {
        hull_r = 255u; hull_g = 68u; hull_b = 56u;
    } else if (hull_known && hp_frac < 0.60f) {
        hull_r = 255u; hull_g = 196u; hull_b = 58u;
    }

    HfColour col_bezel      = tfh_rgba(8u, 14u, 22u, pt->first_person ? 228.0f : 170.0f, op);
    HfColour col_panel      = tfh_rgba(10u, 20u, 32u, 168.0f, op);
    HfColour col_trim       = tfh_rgba(pri_r, pri_g, pri_b, 190.0f, op);
    HfColour col_trim_dim   = tfh_rgba(pri_r, pri_g, pri_b, 85.0f, op);
    HfColour col_text       = tfh_rgba(225u, 246u, 255u, 235.0f, op);
    HfColour col_text_dim   = tfh_rgba(150u, 198u, 220u, 185.0f, op);
    HfColour col_hull       = tfh_rgba(hull_r, hull_g, hull_b, 230.0f * pulse, op);
    HfColour col_amber      = tfh_rgba(255u, 196u, 64u, 220.0f, op);

    /* 1. Optical Visor Boot-Up Scanline Shutter. */
    if (boot < 0.995f) {
        float aperture_half = (h * 0.5f) * boot;
        float top_shut = cy - aperture_half;
        float bot_shut = cy + aperture_half;
        if (top_shut > 0.0f) {
            d->rect(0.0f, 0.0f, w, top_shut, tfh_rgba(4u, 10u, 18u, 220.0f, 1.0f - boot * 0.65f), 0u, 0.0f);
        }
        if (bot_shut < h) {
            d->rect(0.0f, bot_shut, w, h, tfh_rgba(4u, 10u, 18u, 220.0f, 1.0f - boot * 0.65f), 0u, 0.0f);
        }
        HfPoint scan_t[2] = {{0.0f, top_shut}, {w, top_shut}};
        HfPoint scan_b[2] = {{0.0f, bot_shut}, {w, bot_shut}};
        d->lines(scan_t, 2u, tfh_rgba(pri_r, pri_g, pri_b, 220.0f, 1.0f), 2.0f, 0);
        d->lines(scan_b, 2u, tfh_rgba(pri_r, pri_g, pri_b, 220.0f, 1.0f), 2.0f, 0);
        d->text(
            cx,
            cy - 18.0f,
            "ROTHANA HEAVY ENG. // AT-TE TACTICAL OS v2.3 // NEURAL LINK",
            20.0f,
            HF_FACE_TITLE,
            HF_ALIGN_CENTRE,
            tfh_rgba(pri_r, pri_g, pri_b, 245.0f, 1.0f - boot * 0.35f));
    }

    /* 2. Armored Canopy Top/Bottom Bezels & Angled Titanfall A-Pillar Struts. */
    float strut_w = pt->first_person ? (w * 0.068f) : (w * 0.036f);
    float top_h = pt->first_person ? 52.0f : 34.0f;
    float bot_h = pt->first_person ? 44.0f : 26.0f;

    HfPoint top_bezel[4] = {
        {0.0f, 0.0f},
        {w, 0.0f},
        {w - strut_w * 1.4f, top_h},
        {strut_w * 1.4f, top_h},
    };
    HfPoint bot_bezel[4] = {
        {strut_w * 1.6f, h - bot_h},
        {w - strut_w * 1.6f, h - bot_h},
        {w, h},
        {0.0f, h},
    };
    HfPoint left_strut[4] = {
        {0.0f, 0.0f},
        {strut_w * 1.4f, top_h},
        {strut_w * 0.55f, cy},
        {0.0f, cy},
    };
    HfPoint left_strut_lo[4] = {
        {0.0f, cy},
        {strut_w * 0.55f, cy},
        {strut_w * 1.6f, h - bot_h},
        {0.0f, h},
    };
    HfPoint right_strut[4] = {
        {w - strut_w * 1.4f, top_h},
        {w, 0.0f},
        {w, cy},
        {w - strut_w * 0.55f, cy},
    };
    HfPoint right_strut_lo[4] = {
        {w - strut_w * 0.55f, cy},
        {w, cy},
        {w, h},
        {w - strut_w * 1.6f, h - bot_h},
    };

    d->polygon(top_bezel, 4u, col_bezel);
    d->polygon(bot_bezel, 4u, col_bezel);
    d->polygon(left_strut, 4u, col_bezel);
    d->polygon(left_strut_lo, 4u, col_bezel);
    d->polygon(right_strut, 4u, col_bezel);
    d->polygon(right_strut_lo, 4u, col_bezel);

    HfPoint left_rail[3] = {
        {strut_w * 1.4f + 4.0f, top_h},
        {strut_w * 0.55f + 4.0f, cy},
        {strut_w * 1.6f + 4.0f, h - bot_h},
    };
    HfPoint right_rail[3] = {
        {w - strut_w * 1.4f - 4.0f, top_h},
        {w - strut_w * 0.55f - 4.0f, cy},
        {w - strut_w * 1.6f - 4.0f, h - bot_h},
    };
    d->lines(left_rail, 3u, col_trim, 2.2f, 0);
    d->lines(right_rail, 3u, col_trim, 2.2f, 0);

    /* 3. Top Tactical Compass Tape (000..359 deg + Cardinal/Intercardinal + Chassis Nose Marker). */
    const float comp_half_w = 270.0f;
    const float comp_x0 = cx - comp_half_w;
    const float comp_x1 = cx + comp_half_w;
    const float comp_y0 = top_h + 10.0f;
    const float comp_y1 = comp_y0 + 38.0f;
    const float px_per_deg = comp_half_w / 60.0f;

    d->rect(comp_x0, comp_y0, comp_x1, comp_y1, col_panel, col_trim_dim, 1.5f);
    if (d->clip_push && d->clip_pop) {
        d->clip_push(comp_x0 + 2.0f, comp_y0, comp_x1 - 2.0f, comp_y1);
    }

    int base_tick = ((int)floorf(pt->heading_deg / 5.0f)) * 5;
    for (int offset_deg = -65; offset_deg <= 65; offset_deg += 5) {
        int deg = (base_tick + offset_deg) % 360;
        if (deg < 0) deg += 360;
        float rel = tfh_wrap_delta_deg((float)deg, pt->heading_deg);
        float tx = cx + rel * px_per_deg;
        if (tx < comp_x0 + 4.0f || tx > comp_x1 - 4.0f) continue;

        int major = (deg % 15) == 0;
        HfPoint tick[2] = {{tx, comp_y1 - (major ? 12.0f : 6.0f)}, {tx, comp_y1 - 1.5f}};
        d->lines(tick, 2u, major ? col_trim : col_trim_dim, major ? 1.8f : 1.1f, 0);

        if ((deg % 45) == 0) {
            static const char* const kCardinals[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
            const char* lbl = kCardinals[(deg / 45) & 7];
            d->text(tx, comp_y0 + 13.0f, lbl, 16.0f, HF_FACE_TITLE, HF_ALIGN_CENTRE,
                    (deg == 0) ? col_amber : col_text);
        } else if (major) {
            char nbuf[8];
            snprintf(nbuf, sizeof(nbuf), "%03d", deg);
            d->text(tx, comp_y0 + 13.0f, nbuf, 13.0f, HF_FACE_BODY, HF_ALIGN_CENTRE, col_text_dim);
        }
    }

    float hull_rel = tfh_wrap_delta_deg(pt->walker_yaw_deg, pt->heading_deg);
    float hx = tfh_clampf(cx + hull_rel * px_per_deg, comp_x0 + 10.0f, comp_x1 - 10.0f, cx);
    HfPoint hull_tri[3] = {{hx, comp_y1 - 2.0f}, {hx - 6.0f, comp_y1 - 10.0f}, {hx + 6.0f, comp_y1 - 10.0f}};
    d->polygon(hull_tri, 3u, col_amber);

    if (d->clip_push && d->clip_pop) {
        d->clip_pop();
    }

    char hdg_buf[16];
    int hdg_int = ((int)floorf(pt->heading_deg + 0.5f)) % 360;
    if (hdg_int < 0) hdg_int += 360;
    snprintf(hdg_buf, sizeof(hdg_buf), "%03d", hdg_int);
    d->rect(cx - 28.0f, comp_y1 + 2.0f, cx + 28.0f, comp_y1 + 22.0f, col_bezel, col_trim, 1.4f);
    d->text(cx, comp_y1 + 12.0f, hdg_buf, 15.0f, HF_FACE_TITLE, HF_ALIGN_CENTRE, col_text);

    /* 4. Hull Integrity Bar. */
    const float hb_w = 340.0f;
    const float hb_x0 = cx - hb_w * 0.5f;
    const float hb_x1 = cx + hb_w * 0.5f;
    const float hb_y0 = comp_y1 + 28.0f;
    const float hb_y1 = hb_y0 + 14.0f;
    d->rect(hb_x0, hb_y0, hb_x1, hb_y1, col_panel, col_trim_dim, 1.3f);
    if (hp_frac > 0.005f) {
        float fill_x1 = hb_x0 + 2.0f + (hb_w - 4.0f) * hp_frac;
        d->rect(hb_x0 + 2.0f, hb_y0 + 2.0f, fill_x1, hb_y1 - 2.0f, col_hull, 0u, 0.0f);
    }

    char hp_buf[64];
    if (hull_known) {
        int pct = (int)(hp_frac * 100.0f + 0.5f);
        snprintf(hp_buf, sizeof(hp_buf), "ARMOR INTEGRITY %3d%%  [%d / %d]", pct, gt->hull_hp, gt->hull_max_hp);
    } else {
        snprintf(hp_buf, sizeof(hp_buf), "ARMOR INTEGRITY --");
    }
    d->text(cx, hb_y1 + 12.0f, hp_buf, 13.5f, HF_FACE_TITLE, HF_ALIGN_CENTRE, crit_pulse ? col_hull : col_text_dim);

    if (crit_pulse) {
        d->text(cx, hb_y1 + 32.0f, "WARNING // HULL CRITICAL // EVASIVE MANEUVERS", 18.0f, HF_FACE_TITLE, HF_ALIGN_CENTRE, col_hull);
    }

    /* 5. Center Pitch Ladder & Non-Intrusive Tactical Reticle Brackets (96-unit center deadzone). */
    const float lad_inner = 112.0f;
    const float lad_outer = 148.0f;
    const float pitch_px_per_deg = 5.2f;
    for (int pdeg = -30; pdeg <= 30; pdeg += 10) {
        float py = cy + (pt->pitch_deg - (float)pdeg) * pitch_px_per_deg;
        if (py < cy - 155.0f || py > cy + 155.0f) continue;
        float tick_len = (pdeg == 0) ? (lad_outer - lad_inner + 14.0f) : (lad_outer - lad_inner);
        HfPoint l_bar[3] = {
            {cx - lad_inner - tick_len, py},
            {cx - lad_inner, py},
            {cx - lad_inner, py + (pdeg == 0 ? 0.0f : (pdeg > 0 ? 6.0f : -6.0f))},
        };
        HfPoint r_bar[3] = {
            {cx + lad_inner + tick_len, py},
            {cx + lad_inner, py},
            {cx + lad_inner, py + (pdeg == 0 ? 0.0f : (pdeg > 0 ? 6.0f : -6.0f))},
        };
        d->lines(l_bar, pdeg == 0 ? 2u : 3u, pdeg == 0 ? col_trim : col_trim_dim, pdeg == 0 ? 1.9f : 1.3f, 0);
        d->lines(r_bar, pdeg == 0 ? 2u : 3u, pdeg == 0 ? col_trim : col_trim_dim, pdeg == 0 ? 1.9f : 1.3f, 0);
    }

    const float brk_r = 68.0f;
    const float brk_l = 16.0f;
    HfPoint b_tl[3] = {{cx - brk_r, cy - brk_r + brk_l}, {cx - brk_r, cy - brk_r}, {cx - brk_r + brk_l, cy - brk_r}};
    HfPoint b_tr[3] = {{cx + brk_r - brk_l, cy - brk_r}, {cx + brk_r, cy - brk_r}, {cx + brk_r, cy - brk_r + brk_l}};
    HfPoint b_bl[3] = {{cx - brk_r, cy + brk_r - brk_l}, {cx - brk_r, cy + brk_r}, {cx - brk_r + brk_l, cy + brk_r}};
    HfPoint b_br[3] = {{cx + brk_r - brk_l, cy + brk_r}, {cx + brk_r, cy + brk_r}, {cx + brk_r, cy + brk_r - brk_l}};
    d->lines(b_tl, 3u, col_trim, 1.8f, 0);
    d->lines(b_tr, 3u, col_trim, 1.8f, 0);
    d->lines(b_bl, 3u, col_trim, 1.8f, 0);
    d->lines(b_br, 3u, col_trim, 1.8f, 0);

    /* 6. Lower-Left Panel: 6-Leg AT-TE Hexapod Schematic, Ground Speed & Dual-View Status. */
    const float lp_x0 = strut_w * 1.6f + 24.0f;
    const float lp_y1 = h - bot_h - 22.0f;
    const float lp_x1 = lp_x0 + 318.0f;
    const float lp_y0 = lp_y1 - 126.0f;

    d->rect(lp_x0, lp_y0, lp_x1, lp_y1, col_panel, col_trim_dim, 1.6f);
    d->text(lp_x0 + 14.0f, lp_y0 + 18.0f, "CHASSIS // AT-TE HEXAPOD",
            14.5f, HF_FACE_TITLE, HF_ALIGN_LEFT, col_trim);

    float sx = lp_x0 + 56.0f;
    float sy = lp_y0 + 74.0f;
    d->rect(sx - 14.0f, sy - 26.0f, sx + 14.0f, sy + 26.0f, 0u, col_hull, 1.8f);
    for (int row = -1; row <= 1; row++) {
        float ly = sy + (float)row * 18.0f;
        HfPoint leg_l[3] = {{sx - 14.0f, ly}, {sx - 28.0f, ly - 3.0f}, {sx - 34.0f, ly + 4.0f}};
        HfPoint leg_r[3] = {{sx + 14.0f, ly}, {sx + 28.0f, ly - 3.0f}, {sx + 34.0f, ly + 4.0f}};
        d->lines(leg_l, 3u, col_hull, 1.7f, 0);
        d->lines(leg_r, 3u, col_hull, 1.7f, 0);
    }
    float rel_rad = hull_rel * (-TFH_DEG2RAD);
    HfPoint look_ray[2] = {{sx, sy}, {sx - sinf(rel_rad) * 24.0f, sy - cosf(rel_rad) * 24.0f}};
    d->lines(look_ray, 2u, col_amber, 1.8f, 0);
    d->circle(sx, sy, 3.5f, col_amber, 0u, 0.0f);

    char spd_buf[48];
    if (gt->speed_valid)
        snprintf(spd_buf, sizeof(spd_buf), "VEL   %04.1f M/S", gt->speed_mps);
    else
        snprintf(spd_buf, sizeof(spd_buf), "VEL   --.- M/S");
    d->text(lp_x0 + 112.0f, lp_y0 + 48.0f, spd_buf, 16.0f, HF_FACE_TITLE, HF_ALIGN_LEFT, col_text);

    char pch_buf[48];
    snprintf(pch_buf, sizeof(pch_buf), "ELEV  %+05.1f DEG", pt->pitch_deg);
    d->text(lp_x0 + 112.0f, lp_y0 + 74.0f, pch_buf, 14.5f, HF_FACE_BODY, HF_ALIGN_LEFT, col_text_dim);

    if (opts->dual_view_enabled && opts->dual_view_vk != 0u) {
        const char* view_str = pt->first_person ? "OPTICS: 1P CANOPY [F7]" : "OPTICS: 3P TACTICAL [F7]";
        if (opts->dual_view_vk != 0x76u) {
            view_str = pt->first_person ? "OPTICS: 1P CANOPY" : "OPTICS: 3P TACTICAL";
        }
        if (pt->first_person_unavailable) view_str = "OPTICS: 3P (1P BLOCKED)";
        d->text(lp_x0 + 112.0f, lp_y0 + 102.0f, view_str, 13.5f, HF_FACE_TITLE, HF_ALIGN_LEFT,
                (pt->first_person || pt->first_person_unavailable) ? col_amber : col_trim);
    }

    /* 7. Lower-Right Panel: Live Walker Ordnance Counters. */
    const float rp_x1 = w - strut_w * 1.6f - 24.0f;
    const float rp_x0 = rp_x1 - 318.0f;
    const float rp_y1 = lp_y1;
    const float rp_y0 = lp_y0;

    d->rect(rp_x0, rp_y0, rp_x1, rp_y1, col_panel, col_trim_dim, 1.6f);
    d->text(rp_x1 - 14.0f, rp_y0 + 18.0f, "ORDNANCE // WEAPON BAYS", 14.5f, HF_FACE_TITLE, HF_ALIGN_RIGHT, col_trim);

    uint32_t shown = 0u;
    for (uint32_t m = 0u; m < TFH_MAX_MOUNTS && shown < 2u; m++) {
        if (!gt->mounts[m].present) continue;
        float ry = rp_y0 + 48.0f + (float)shown * 38.0f;
        int32_t rnd = gt->mounts[m].rounds;
        int32_t cap = gt->mounts[m].capacity;
        if (cap < rnd) cap = 0;

        char wlbl[64];
        snprintf(wlbl, sizeof(wlbl), "MOUNT %u", shown + 1u);
        d->text(rp_x0 + 14.0f, ry, wlbl, 14.0f, HF_FACE_TITLE, HF_ALIGN_LEFT, col_text_dim);

        char abuf[48];
        if (cap > 0) {
            snprintf(abuf, sizeof(abuf), "%d / %d", rnd >= 0 ? rnd : 0, cap);
        } else {
            snprintf(abuf, sizeof(abuf), "%d RDS", rnd >= 0 ? rnd : 0);
        }
        HfColour acol = (cap > 0 && rnd <= cap / 5) ? tfh_rgba(255u, 82u, 64u, 235.0f, op) : col_text;
        d->text(rp_x1 - 14.0f, ry, abuf, 16.0f, HF_FACE_TITLE, HF_ALIGN_RIGHT, acol);

        float bar_x0 = rp_x0 + 14.0f;
        float bar_x1 = rp_x1 - 14.0f;
        float bar_y0 = ry + 12.0f;
        float bar_y1 = bar_y0 + 8.0f;
        d->rect(bar_x0, bar_y0, bar_x1, bar_y1, col_bezel, col_trim_dim, 1.0f);
        float afrac = (cap > 0 && rnd > 0) ? tfh_clampf((float)rnd / (float)cap, 0.0f, 1.0f, 0.0f) : 0.0f;
        if (afrac > 0.005f) {
            d->rect(bar_x0 + 1.5f, bar_y0 + 1.5f, bar_x0 + 1.5f + (bar_x1 - bar_x0 - 3.0f) * afrac, bar_y1 - 1.5f,
                    (afrac <= 0.20f) ? tfh_rgba(255u, 82u, 64u, 230.0f, op) : col_trim, 0u, 0.0f);
        }
        shown++;
    }

    if (shown == 0u) {
        d->text(rp_x0 + 14.0f, rp_y0 + 58.0f, "TELEMETRY UNAVAILABLE", 14.5f, HF_FACE_TITLE, HF_ALIGN_LEFT, col_text);
    }
}

/* Imperial Kuat Drive Yards 2-Leg AT-ST Targeting Computer Visor (106-node 2.28x Empire AT-ST):
 *   - Distinct Imperial emerald/amber vector CRT palette + angular dual-slit AT-ST armored viewport bezels
 *   - 0.15 s Imperial boot-up & 0.20 s power-down blast-shutter sequence
 *   - 2-leg digitigrade bipedal scout-walker schematic with live stance/pitch/roll stability & ground velocity
 *   - Chin twin-blaster & cheek pod ordnance counters/bars, segmented hull integrity, compass tape, & pitch ladder
 *   - Strict 96-unit ([cx-48..cx+48] x [cy-48..cy+48]) unobstructed center reticle deadzone */
static inline void tfh_render_imperial_atst_hud(
    const HfDraw* d,
    const TfhOptions* opts,
    const TfhGameTelemetry* gt,
    const TfhPoseTelemetry* pt,
    float boot,
    float op,
    float anim_time,
    int is_closing)
{
    const float w = d->width;
    const float h = d->height;
    const float cx = w * 0.5f;
    const float cy = h * 0.5f;

    if (!pt->optics_ready) {
        d->text(cx, h * 0.82f, "KUAT DRIVE YARDS // AT-ST TACTICAL OPTICS // SYNC", 18.0f,
                HF_FACE_TITLE, HF_ALIGN_CENTRE, tfh_rgba(72u, 238u, 136u, 232.0f, op));
        return;
    }

    int hull_known = gt->hull_max_hp > 0 && gt->hull_hp >= 0;
    float hp_frac = 0.0f;
    if (hull_known) {
        hp_frac = (float)gt->hull_hp / (float)gt->hull_max_hp;
        hp_frac = tfh_clampf(hp_frac, 0.0f, 1.0f, 1.0f);
    }
    int crit_pulse = (hull_known && hp_frac < 0.30f) ? 1 : 0;
    float pulse = crit_pulse ? (0.62f + 0.38f * sinf(anim_time * 9.5f)) : 1.0f;

    /* Imperial Targeting Computer Emerald + Amber Vector Palette */
    const uint8_t em_r = 72u,  em_g = 238u, em_b = 136u;
    const uint8_t am_r = 255u, am_g = 184u, am_b = 48u;
    uint8_t hull_r = em_r, hull_g = em_g, hull_b = em_b;
    if (hull_known && hp_frac < 0.30f) {
        hull_r = 255u; hull_g = 64u; hull_b = 48u;
    } else if (hull_known && hp_frac < 0.60f) {
        hull_r = am_r; hull_g = am_g; hull_b = am_b;
    }

    HfColour col_bezel     = tfh_rgba(10u, 14u, 12u, pt->first_person ? 236.0f : 178.0f, op);
    HfColour col_panel     = tfh_rgba(7u, 17u, 12u, 176.0f, op);
    HfColour col_emerald   = tfh_rgba(em_r, em_g, em_b, 208.0f, op);
    HfColour col_em_dim    = tfh_rgba(em_r, em_g, em_b, 92.0f, op);
    HfColour col_amber     = tfh_rgba(am_r, am_g, am_b, 232.0f, op);
    HfColour col_amber_dim = tfh_rgba(am_r, am_g, am_b, 125.0f, op);
    HfColour col_text      = tfh_rgba(218u, 252u, 228u, 238.0f, op);
    HfColour col_text_dim  = tfh_rgba(146u, 214u, 168u, 192.0f, op);
    HfColour col_hull      = tfh_rgba(hull_r, hull_g, hull_b, 235.0f * pulse, op);
    HfColour col_crimson   = tfh_rgba(255u, 64u, 48u, 238.0f, op);

    /* 1. 0.15 s Imperial Armored Blast-Shutter Boot-Up / 0.20 s Power-Down Sequence. */
    if (boot < 0.995f) {
        float aperture_half = (h * 0.5f) * boot;
        float top_shut = cy - aperture_half;
        float bot_shut = cy + aperture_half;
        if (top_shut > 0.0f) {
            d->rect(0.0f, 0.0f, w, top_shut, tfh_rgba(6u, 10u, 8u, 228.0f, 1.0f - boot * 0.60f), 0u, 0.0f);
        }
        if (bot_shut < h) {
            d->rect(0.0f, bot_shut, w, h, tfh_rgba(6u, 10u, 8u, 228.0f, 1.0f - boot * 0.60f), 0u, 0.0f);
        }
        HfPoint scan_t[2] = {{0.0f, top_shut}, {w, top_shut}};
        HfPoint scan_b[2] = {{0.0f, bot_shut}, {w, bot_shut}};
        d->lines(scan_t, 2u, tfh_rgba(am_r, am_g, am_b, 230.0f, 1.0f), 2.2f, 0);
        d->lines(scan_b, 2u, tfh_rgba(em_r, em_g, em_b, 230.0f, 1.0f), 2.2f, 0);
        /* Keep boot/power-down banner at cy - 68 (strictly outside 96-unit center reticle deadzone). */
        d->text(
            cx,
            cy - 68.0f,
            is_closing ? "KUAT DRIVE YARDS // AT-ST TACTICAL OPTICS // POWER DOWN"
                       : "KUAT DRIVE YARDS // AT-ST TACTICAL OPTICS // ONLINE",
            19.5f,
            HF_FACE_TITLE,
            HF_ALIGN_CENTRE,
            is_closing ? tfh_rgba(am_r, am_g, am_b, 245.0f, 1.0f - boot * 0.25f)
                       : tfh_rgba(em_r, em_g, em_b, 245.0f, 1.0f - boot * 0.30f));
    }

    /* 2. Angular AT-ST Dual-Slit Armored Viewport Brow, Nose-Bridge Septum, Cheek Plates & Chin Sill. */
    float cheek_w = pt->first_person ? (w * 0.078f) : (w * 0.042f);
    float top_h   = pt->first_person ? 56.0f : 38.0f;
    float bot_h   = pt->first_person ? 48.0f : 30.0f;
    float notch_h = pt->first_person ? 16.0f : 9.0f;

    HfPoint top_brow[4] = {
        {0.0f, 0.0f},
        {w, 0.0f},
        {w - cheek_w * 1.15f, top_h},
        {cheek_w * 1.15f, top_h},
    };
    /* Characteristic angular AT-ST dual-slit center nose-bridge armor divider at top brow */
    HfPoint nose_septum[4] = {
        {cx - 44.0f, top_h},
        {cx + 44.0f, top_h},
        {cx + 22.0f, top_h + notch_h},
        {cx - 22.0f, top_h + notch_h},
    };
    HfPoint bot_sill[4] = {
        {cheek_w * 1.45f, h - bot_h},
        {w - cheek_w * 1.45f, h - bot_h},
        {w, h},
        {0.0f, h},
    };
    HfPoint left_cheek_hi[4] = {
        {0.0f, 0.0f},
        {cheek_w * 1.15f, top_h},
        {cheek_w * 0.48f, cy - 86.0f},
        {0.0f, cy - 86.0f},
    };
    HfPoint left_cheek_mid[4] = {
        {0.0f, cy - 86.0f},
        {cheek_w * 0.48f, cy - 86.0f},
        {cheek_w * 0.48f, cy + 86.0f},
        {0.0f, cy + 86.0f},
    };
    HfPoint left_cheek_lo[4] = {
        {0.0f, cy + 86.0f},
        {cheek_w * 0.48f, cy + 86.0f},
        {cheek_w * 1.45f, h - bot_h},
        {0.0f, h},
    };
    HfPoint right_cheek_hi[4] = {
        {w - cheek_w * 1.15f, top_h},
        {w, 0.0f},
        {w, cy - 86.0f},
        {w - cheek_w * 0.48f, cy - 86.0f},
    };
    HfPoint right_cheek_mid[4] = {
        {w - cheek_w * 0.48f, cy - 86.0f},
        {w, cy - 86.0f},
        {w, cy + 86.0f},
        {w - cheek_w * 0.48f, cy + 86.0f},
    };
    HfPoint right_cheek_lo[4] = {
        {w - cheek_w * 0.48f, cy + 86.0f},
        {w, cy + 86.0f},
        {w, h},
        {w - cheek_w * 1.45f, h - bot_h},
    };

    d->polygon(top_brow, 4u, col_bezel);
    d->polygon(nose_septum, 4u, col_bezel);
    d->polygon(bot_sill, 4u, col_bezel);
    d->polygon(left_cheek_hi, 4u, col_bezel);
    d->polygon(left_cheek_mid, 4u, col_bezel);
    d->polygon(left_cheek_lo, 4u, col_bezel);
    d->polygon(right_cheek_hi, 4u, col_bezel);
    d->polygon(right_cheek_mid, 4u, col_bezel);
    d->polygon(right_cheek_lo, 4u, col_bezel);

    /* Angular Imperial vector bezel trim rails (amber brow & cheek witness corners, emerald side rails). */
    HfPoint brow_trim[6] = {
        {cheek_w * 1.15f + 4.0f, top_h},
        {cx - 44.0f, top_h},
        {cx - 22.0f, top_h + notch_h},
        {cx + 22.0f, top_h + notch_h},
        {cx + 44.0f, top_h},
        {w - cheek_w * 1.15f - 4.0f, top_h},
    };
    HfPoint left_rail[4] = {
        {cheek_w * 1.15f + 4.0f, top_h},
        {cheek_w * 0.48f + 4.0f, cy - 86.0f},
        {cheek_w * 0.48f + 4.0f, cy + 86.0f},
        {cheek_w * 1.45f + 4.0f, h - bot_h},
    };
    HfPoint right_rail[4] = {
        {w - cheek_w * 1.15f - 4.0f, top_h},
        {w - cheek_w * 0.48f - 4.0f, cy - 86.0f},
        {w - cheek_w * 0.48f - 4.0f, cy + 86.0f},
        {w - cheek_w * 1.45f - 4.0f, h - bot_h},
    };
    d->lines(brow_trim, 6u, col_amber_dim, 1.8f, 0);
    d->lines(left_rail, 4u, col_emerald, 2.2f, 0);
    d->lines(right_rail, 4u, col_emerald, 2.2f, 0);

    d->text(cx, top_h * 0.52f, "KUAT DRIVE YARDS // AT-ST TACTICAL OPTICS",
            12.5f, HF_FACE_TITLE, HF_ALIGN_CENTRE, col_amber);

    /* 3. Top Imperial Bearing Compass Tape (000..359 deg + Cab-vs-Pelvis Azimuth Chevron). */
    const float comp_half_w = 276.0f;
    const float comp_x0 = cx - comp_half_w;
    const float comp_x1 = cx + comp_half_w;
    const float comp_y0 = top_h + notch_h + 6.0f;
    const float comp_y1 = comp_y0 + 38.0f;
    const float px_per_deg = comp_half_w / 60.0f;

    d->rect(comp_x0, comp_y0, comp_x1, comp_y1, col_panel, col_em_dim, 1.5f);
    if (d->clip_push && d->clip_pop) {
        d->clip_push(comp_x0 + 2.0f, comp_y0, comp_x1 - 2.0f, comp_y1);
    }

    int base_tick = ((int)floorf(pt->heading_deg / 5.0f)) * 5;
    for (int offset_deg = -65; offset_deg <= 65; offset_deg += 5) {
        int deg = (base_tick + offset_deg) % 360;
        if (deg < 0) deg += 360;
        float rel = tfh_wrap_delta_deg((float)deg, pt->heading_deg);
        float tx = cx + rel * px_per_deg;
        if (tx < comp_x0 + 4.0f || tx > comp_x1 - 4.0f) continue;

        int major = (deg % 15) == 0;
        HfPoint tick[2] = {{tx, comp_y1 - (major ? 12.0f : 6.0f)}, {tx, comp_y1 - 1.5f}};
        d->lines(tick, 2u, major ? col_emerald : col_em_dim, major ? 1.8f : 1.1f, 0);

        if ((deg % 45) == 0) {
            static const char* const kCardinals[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
            const char* lbl = kCardinals[(deg / 45) & 7];
            d->text(tx, comp_y0 + 13.0f, lbl, 16.0f, HF_FACE_TITLE, HF_ALIGN_CENTRE,
                    (deg == 0) ? col_amber : col_text);
        } else if (major) {
            char nbuf[8];
            snprintf(nbuf, sizeof(nbuf), "%03d", deg);
            d->text(tx, comp_y0 + 13.0f, nbuf, 13.0f, HF_FACE_BODY, HF_ALIGN_CENTRE, col_text_dim);
        }
    }

    float hull_rel = tfh_wrap_delta_deg(pt->walker_yaw_deg, pt->heading_deg);
    float hx = tfh_clampf(cx + hull_rel * px_per_deg, comp_x0 + 10.0f, comp_x1 - 10.0f, cx);
    HfPoint hull_tri[3] = {{hx, comp_y1 - 2.0f}, {hx - 6.0f, comp_y1 - 10.0f}, {hx + 6.0f, comp_y1 - 10.0f}};
    d->polygon(hull_tri, 3u, col_amber);

    if (d->clip_push && d->clip_pop) {
        d->clip_pop();
    }

    char hdg_buf[16];
    int hdg_int = ((int)floorf(pt->heading_deg + 0.5f)) % 360;
    if (hdg_int < 0) hdg_int += 360;
    snprintf(hdg_buf, sizeof(hdg_buf), "BRG %03d", hdg_int);
    d->rect(cx - 40.0f, comp_y1 + 2.0f, cx + 40.0f, comp_y1 + 22.0f, col_bezel, col_amber, 1.4f);
    d->text(cx, comp_y1 + 12.0f, hdg_buf, 14.5f, HF_FACE_TITLE, HF_ALIGN_CENTRE, col_amber);

    /* 4. Segmented Imperial Hull Integrity Bar & <30% Critical Hull Alert. */
    const float hb_w = 348.0f;
    const float hb_x0 = cx - hb_w * 0.5f;
    const float hb_x1 = cx + hb_w * 0.5f;
    const float hb_y0 = comp_y1 + 28.0f;
    const float hb_y1 = hb_y0 + 14.0f;
    d->rect(hb_x0, hb_y0, hb_x1, hb_y1, col_panel, col_em_dim, 1.4f);
    if (hp_frac > 0.005f) {
        float fill_x1 = hb_x0 + 2.0f + (hb_w - 4.0f) * hp_frac;
        d->rect(hb_x0 + 2.0f, hb_y0 + 2.0f, fill_x1, hb_y1 - 2.0f, col_hull, 0u, 0.0f);
    }
    for (int seg = 1; seg < 10; seg++) {
        float sx_seg = hb_x0 + (hb_w * (float)seg) * 0.1f;
        HfPoint divider[2] = {{sx_seg, hb_y0 + 1.5f}, {sx_seg, hb_y1 - 1.5f}};
        d->lines(divider, 2u, col_bezel, 1.2f, 0);
    }

    char hp_buf[64];
    if (hull_known) {
        int pct = (int)(hp_frac * 100.0f + 0.5f);
        snprintf(hp_buf, sizeof(hp_buf), "ARMOR INTEGRITY %3d%%  [%d / %d]", pct, gt->hull_hp, gt->hull_max_hp);
    } else {
        snprintf(hp_buf, sizeof(hp_buf), "ARMOR INTEGRITY --");
    }
    d->text(cx, hb_y1 + 12.0f, hp_buf, 13.5f, HF_FACE_TITLE, HF_ALIGN_CENTRE, crit_pulse ? col_hull : col_text_dim);

    if (crit_pulse) {
        d->text(cx, hb_y1 + 32.0f, "WARNING // HULL CRITICAL // AT-ST INTEGRITY <30%",
                18.0f, HF_FACE_TITLE, HF_ALIGN_CENTRE, col_hull);
    }

    /* 5. Imperial Targeting Computer Stepped Pitch Ladder & Vector Rangefinder Scope Brackets.
     *    Every vertex stays >= 54 units from (cx, cy), preserving the 96-unit ([cx-48..cx+48] x [cy-48..cy+48])
     *    center reticle deadzone completely clear. */
    const float lad_inner = 116.0f;
    const float lad_outer = 154.0f;
    const float pitch_px_per_deg = 5.2f;
    for (int pdeg = -30; pdeg <= 30; pdeg += 10) {
        float py = cy + (pt->pitch_deg - (float)pdeg) * pitch_px_per_deg;
        if (py < cy - 156.0f || py > cy + 156.0f) continue;
        float tick_len = (pdeg == 0) ? (lad_outer - lad_inner + 16.0f) : (lad_outer - lad_inner);
        HfColour rung_col = (pdeg == 0) ? col_amber : col_em_dim;
        HfPoint l_bar[3] = {
            {cx - lad_inner - tick_len, py},
            {cx - lad_inner, py},
            {cx - lad_inner, py + (pdeg == 0 ? 0.0f : (pdeg > 0 ? 7.0f : -7.0f))},
        };
        HfPoint r_bar[3] = {
            {cx + lad_inner + tick_len, py},
            {cx + lad_inner, py},
            {cx + lad_inner, py + (pdeg == 0 ? 0.0f : (pdeg > 0 ? 7.0f : -7.0f))},
        };
        d->lines(l_bar, pdeg == 0 ? 2u : 3u, rung_col, pdeg == 0 ? 2.0f : 1.3f, 0);
        d->lines(r_bar, pdeg == 0 ? 2u : 3u, rung_col, pdeg == 0 ? 2.0f : 1.3f, 0);
        if (pdeg != 0 && (pdeg % 20) == 0) {
            char p_lbl[8];
            snprintf(p_lbl, sizeof(p_lbl), "%+03d", pdeg);
            d->text(cx + lad_outer + 18.0f, py, p_lbl, 11.5f, HF_FACE_BODY, HF_ALIGN_LEFT, col_text_dim);
        }
    }

    /* Stepped Imperial vector targeting computer brackets outside 96-unit center deadzone (min coord offset = 54 > 48). */
    const float brk_r = 74.0f;
    const float brk_l = 20.0f;
    HfPoint b_tl[3] = {{cx - brk_r, cy - brk_r + brk_l}, {cx - brk_r, cy - brk_r}, {cx - brk_r + brk_l, cy - brk_r}};
    HfPoint b_tr[3] = {{cx + brk_r - brk_l, cy - brk_r}, {cx + brk_r, cy - brk_r}, {cx + brk_r, cy - brk_r + brk_l}};
    HfPoint b_bl[3] = {{cx - brk_r, cy + brk_r - brk_l}, {cx - brk_r, cy + brk_r}, {cx - brk_r + brk_l, cy + brk_r}};
    HfPoint b_br[3] = {{cx + brk_r - brk_l, cy + brk_r}, {cx + brk_r, cy + brk_r}, {cx + brk_r, cy + brk_r - brk_l}};
    d->lines(b_tl, 3u, col_amber, 2.0f, 0);
    d->lines(b_tr, 3u, col_amber, 2.0f, 0);
    d->lines(b_bl, 3u, col_amber, 2.0f, 0);
    d->lines(b_br, 3u, col_amber, 2.0f, 0);

    HfPoint gate_l[2] = {{cx - 92.0f, cy}, {cx - 62.0f, cy}};
    HfPoint gate_r[2] = {{cx + 62.0f, cy}, {cx + 92.0f, cy}};
    HfPoint gate_t[2] = {{cx, cy - 86.0f}, {cx, cy - 62.0f}};
    HfPoint gate_b[2] = {{cx, cy + 62.0f}, {cx, cy + 86.0f}};
    d->lines(gate_l, 2u, col_emerald, 1.6f, 0);
    d->lines(gate_r, 2u, col_emerald, 1.6f, 0);
    d->lines(gate_t, 2u, col_em_dim, 1.4f, 0);
    d->lines(gate_b, 2u, col_em_dim, 1.4f, 0);

    /* 6. Lower-Left Panel: 2-Leg Bipedal AT-ST Scout-Walker Schematic, Stance/Pitch/Roll Stability & Ground Speed. */
    const float lp_x0 = cheek_w * 1.45f + 22.0f;
    const float lp_y1 = h - bot_h - 20.0f;
    const float lp_x1 = lp_x0 + 346.0f;
    const float lp_y0 = lp_y1 - 140.0f;

    d->rect(lp_x0, lp_y0, lp_x1, lp_y1, col_panel, col_em_dim, 1.6f);
    HfPoint lp_hdr_bar[2] = {{lp_x0 + 10.0f, lp_y0 + 28.0f}, {lp_x1 - 10.0f, lp_y0 + 28.0f}};
    d->lines(lp_hdr_bar, 2u, col_amber_dim, 1.1f, 0);
    d->text(lp_x0 + 12.0f, lp_y0 + 16.0f, "CHASSIS // AT-ST BIPEDAL SCOUT",
            14.0f, HF_FACE_TITLE, HF_ALIGN_LEFT, col_amber);

    /* 2-leg digitigrade bipedal AT-ST wireframe + roll horizon & foot-plant stance telemetry */
    const float sx = lp_x0 + 58.0f;
    const float sy = lp_y0 + 76.0f;
    const float roll_clamped = tfh_clampf(pt->walker_roll_deg, -25.0f, 25.0f, 0.0f);
    const float roll_rad = roll_clamped * TFH_DEG2RAD;
    const float stride = tfh_clampf(pt->walker_stride_delta, -1.0f, 1.0f, 0.0f);

    /* Ground horizon reference line & roll inclinometer bar */
    HfPoint horizon_ref[2] = {{sx - 38.0f, sy + 46.0f}, {sx + 38.0f, sy + 46.0f}};
    d->lines(horizon_ref, 2u, col_em_dim, 1.1f, 0);
    float rx_off = cosf(roll_rad) * 26.0f;
    float ry_off = sinf(roll_rad) * 26.0f;
    HfPoint gyro_axle[2] = {{sx - rx_off, sy + 2.0f - ry_off}, {sx + rx_off, sy + 2.0f + ry_off}};
    d->lines(gyro_axle, 2u, col_amber_dim, 1.3f, 0);

    /* Angular trapezoidal AT-ST armored scout head cab + twin chin blasters + cheek pods */
    float cab_shift = tfh_clampf(hull_rel * 0.12f, -6.0f, 6.0f, 0.0f);
    HfPoint atst_cab[5] = {
        {sx + cab_shift - 11.0f, sy - 34.0f},
        {sx + cab_shift + 11.0f, sy - 34.0f},
        {sx + cab_shift + 15.0f, sy - 10.0f},
        {sx + cab_shift - 15.0f, sy - 10.0f},
        {sx + cab_shift - 11.0f, sy - 34.0f},
    };
    d->lines(atst_cab, 5u, col_hull, 1.9f, 0);
    HfPoint slit_l[2] = {{sx + cab_shift - 9.0f, sy - 25.0f}, {sx + cab_shift - 2.0f, sy - 25.0f}};
    HfPoint slit_r[2] = {{sx + cab_shift + 2.0f, sy - 25.0f}, {sx + cab_shift + 9.0f, sy - 25.0f}};
    HfPoint chin_guns[2] = {{sx + cab_shift, sy - 10.0f}, {sx + cab_shift, sy - 3.0f}};
    HfPoint cheek_l[2] = {{sx + cab_shift - 15.0f, sy - 20.0f}, {sx + cab_shift - 20.0f, sy - 20.0f}};
    HfPoint cheek_r[2] = {{sx + cab_shift + 15.0f, sy - 20.0f}, {sx + cab_shift + 20.0f, sy - 20.0f}};
    d->lines(slit_l, 2u, col_amber, 1.6f, 0);
    d->lines(slit_r, 2u, col_amber, 1.6f, 0);
    d->lines(chin_guns, 2u, col_amber, 1.8f, 0);
    d->lines(cheek_l, 2u, col_emerald, 1.6f, 0);
    d->lines(cheek_r, 2u, col_emerald, 1.6f, 0);

    /* Pelvis turret ring + 2 multi-segment digitigrade bipedal AT-ST legs & splayed foot pads */
    HfPoint neck_turret[2] = {{sx, sy - 10.0f}, {sx, sy + 2.0f}};
    d->lines(neck_turret, 2u, col_hull, 2.0f, 0);
    float l_foot_y = sy + 44.0f - stride * 5.0f - sinf(roll_rad) * 10.0f;
    float r_foot_y = sy + 44.0f + stride * 5.0f + sinf(roll_rad) * 10.0f;
    HfPoint biped_leg_l[4] = {
        {sx - 9.0f,  sy + 2.0f},
        {sx - 24.0f, sy + 15.0f},
        {sx - 18.0f, sy + 31.0f},
        {sx - 22.0f, l_foot_y},
    };
    HfPoint biped_leg_r[4] = {
        {sx + 9.0f,  sy + 2.0f},
        {sx + 24.0f, sy + 15.0f},
        {sx + 18.0f, sy + 31.0f},
        {sx + 22.0f, r_foot_y},
    };
    HfPoint foot_pad_l[3] = {{sx - 30.0f, l_foot_y + 2.0f}, {sx - 22.0f, l_foot_y}, {sx - 14.0f, l_foot_y + 2.0f}};
    HfPoint foot_pad_r[3] = {{sx + 14.0f, r_foot_y + 2.0f}, {sx + 22.0f, r_foot_y}, {sx + 30.0f, r_foot_y + 2.0f}};
    d->lines(biped_leg_l, 4u, col_hull, 2.1f, 0);
    d->lines(biped_leg_r, 4u, col_hull, 2.1f, 0);
    d->lines(foot_pad_l, 3u, col_amber, 1.8f, 0);
    d->lines(foot_pad_r, 3u, col_amber, 1.8f, 0);

    float rel_rad = hull_rel * (-TFH_DEG2RAD);
    HfPoint look_ray[2] = {{sx, sy + 2.0f}, {sx - sinf(rel_rad) * 22.0f, sy + 2.0f - cosf(rel_rad) * 22.0f}};
    d->lines(look_ray, 2u, col_amber, 1.7f, 0);
    d->circle(sx, sy + 2.0f, 3.2f, col_amber, 0u, 0.0f);

    /* Ground Speed, Chassis Pitch/Roll Gyro Telemetry, Bipedal Stance Stability & Dual-View Readout */
    const float tx_col = lp_x0 + 114.0f;
    char spd_buf[48];
    if (gt->speed_valid)
        snprintf(spd_buf, sizeof(spd_buf), "VEL   %04.1f M/S", gt->speed_mps);
    else
        snprintf(spd_buf, sizeof(spd_buf), "VEL   --.- M/S");
    d->text(tx_col, lp_y0 + 46.0f, spd_buf, 15.5f, HF_FACE_TITLE, HF_ALIGN_LEFT, col_text);

    char gyro_buf[56];
    snprintf(gyro_buf, sizeof(gyro_buf), "PITCH %+05.1f  ROLL %+05.1f", pt->walker_pitch_deg, pt->walker_roll_deg);
    d->text(tx_col, lp_y0 + 69.0f, gyro_buf, 13.0f, HF_FACE_BODY, HF_ALIGN_LEFT, col_text_dim);

    float tilt_mag = hypotf(pt->walker_pitch_deg, pt->walker_roll_deg);
    const char* stance_str = "STANCE: LEVEL";
    HfColour stance_col = col_emerald;
    if (tilt_mag >= 18.0f) {
        stance_str = "STANCE: TILT WARN";
        stance_col = col_crimson;
    } else if (tilt_mag >= 8.0f) {
        stance_str = "STANCE: GRADE";
        stance_col = col_amber;
    } else if (gt->speed_valid && gt->speed_mps >= 0.40f) {
        stance_str = "STANCE: STRIDE";
        stance_col = col_emerald;
    }
    d->text(tx_col, lp_y0 + 93.0f, stance_str, 13.5f, HF_FACE_TITLE, HF_ALIGN_LEFT, stance_col);

    if (opts->dual_view_enabled && opts->dual_view_vk != 0u) {
        const char* view_str = pt->first_person ? "OPTICS: 1P CANOPY [F7]" : "OPTICS: 3P TACTICAL [F7]";
        if (opts->dual_view_vk != 0x76u) {
            view_str = pt->first_person ? "OPTICS: 1P CANOPY" : "OPTICS: 3P TACTICAL";
        }
        if (pt->first_person_unavailable) view_str = "OPTICS: 3P (1P BLOCKED)";
        d->text(tx_col, lp_y0 + 118.0f, view_str, 13.0f, HF_FACE_TITLE, HF_ALIGN_LEFT,
                (pt->first_person || pt->first_person_unavailable) ? col_amber : col_emerald);
    }

    /* 7. Lower-Right Panel: Imperial Chin Twin-Blaster & Cheek Pod Ordnance Counters / Bars. */
    const float rp_x1 = w - cheek_w * 1.45f - 22.0f;
    const float rp_x0 = rp_x1 - 346.0f;
    const float rp_y1 = lp_y1;
    const float rp_y0 = lp_y0;

    d->rect(rp_x0, rp_y0, rp_x1, rp_y1, col_panel, col_em_dim, 1.6f);
    HfPoint rp_hdr_bar[2] = {{rp_x0 + 10.0f, rp_y0 + 28.0f}, {rp_x1 - 10.0f, rp_y0 + 28.0f}};
    d->lines(rp_hdr_bar, 2u, col_amber_dim, 1.1f, 0);
    d->text(rp_x1 - 12.0f, rp_y0 + 16.0f, "ORDNANCE // CHIN & CHEEK PODS",
            14.0f, HF_FACE_TITLE, HF_ALIGN_RIGHT, col_amber);

    uint32_t shown = 0u;
    for (uint32_t m = 0u; m < TFH_MAX_MOUNTS && shown < 2u; m++) {
        if (!gt->mounts[m].present) continue;
        float ry = rp_y0 + 50.0f + (float)shown * 44.0f;
        int32_t rnd = gt->mounts[m].rounds;
        int32_t cap = gt->mounts[m].capacity;
        if (cap < rnd) cap = 0;

        const char* wlbl = tfh_atst_mount_label(gt, m, shown);
        d->text(rp_x0 + 14.0f, ry, wlbl, 13.5f, HF_FACE_TITLE, HF_ALIGN_LEFT, col_amber);

        char abuf[48];
        if (cap > 0) {
            snprintf(abuf, sizeof(abuf), "%d / %d", rnd >= 0 ? rnd : 0, cap);
        } else {
            snprintf(abuf, sizeof(abuf), "%d RDS", rnd >= 0 ? rnd : 0);
        }
        int low_ammo = (cap > 0 && rnd <= cap / 5);
        d->text(rp_x1 - 14.0f, ry, abuf, 15.5f, HF_FACE_TITLE, HF_ALIGN_RIGHT, low_ammo ? col_crimson : col_text);

        float bar_x0 = rp_x0 + 14.0f;
        float bar_x1 = rp_x1 - 14.0f;
        float bar_y0 = ry + 13.0f;
        float bar_y1 = bar_y0 + 9.0f;
        d->rect(bar_x0, bar_y0, bar_x1, bar_y1, col_bezel, col_em_dim, 1.0f);
        float afrac = (cap > 0 && rnd > 0) ? tfh_clampf((float)rnd / (float)cap, 0.0f, 1.0f, 0.0f) : 0.0f;
        if (afrac > 0.005f) {
            d->rect(bar_x0 + 1.5f, bar_y0 + 1.5f, bar_x0 + 1.5f + (bar_x1 - bar_x0 - 3.0f) * afrac, bar_y1 - 1.5f,
                    (afrac <= 0.20f) ? col_crimson : col_emerald, 0u, 0.0f);
        }
        for (int seg = 1; seg < 8; seg++) {
            float sx_seg = bar_x0 + ((bar_x1 - bar_x0) * (float)seg) * 0.125f;
            HfPoint tick_seg[2] = {{sx_seg, bar_y0 + 1.0f}, {sx_seg, bar_y1 - 1.0f}};
            d->lines(tick_seg, 2u, col_bezel, 1.0f, 0);
        }
        shown++;
    }

    if (shown == 0u) {
        d->text(rp_x0 + 14.0f, rp_y0 + 64.0f, "TELEMETRY UNAVAILABLE", 14.5f, HF_FACE_TITLE, HF_ALIGN_LEFT, col_text);
    }
}

/* Extended cockpit visor dispatcher supporting boot-up vs power-down shutter state. */
static inline void tfh_render_cockpit_hud_ex(
    const HfDraw* d,
    const TfhOptions* opts,
    const TfhGameTelemetry* gt,
    const TfhPoseTelemetry* pt,
    float boot_progress,
    float anim_time,
    int is_closing)
{
    if (!d || !opts || !gt || !pt) return;
    if (!d->rect || !d->lines || !d->polygon || !d->circle || !d->text) return;
    if (d->width < 320.0f || d->height < 240.0f) return;

    float boot = tfh_clampf(boot_progress, 0.0f, 1.0f, 1.0f);
    if (boot <= 0.01f) return;

    float op = tfh_clampf(opts->hud_opacity, 0.15f, 1.0f, 0.90f) * boot;
    if (pt->is_atst) {
        tfh_render_imperial_atst_hud(d, opts, gt, pt, boot, op, anim_time, is_closing);
    } else {
        tfh_render_republic_atte_hud(d, opts, gt, pt, boot, op, anim_time);
    }
}

/* Draws the complete tactical walker visor HUD into HfDraw (1080-unit height, aspect-adaptive width).
 * Purely deterministic and unit-testable with a mock HfDraw struct. */
static inline void tfh_render_cockpit_hud(
    const HfDraw* d,
    const TfhOptions* opts,
    const TfhGameTelemetry* gt,
    const TfhPoseTelemetry* pt,
    float boot_progress,
    float anim_time)
{
    tfh_render_cockpit_hud_ex(d, opts, gt, pt, boot_progress, anim_time, 0);
}

#endif /* TFH_RENDER_H */

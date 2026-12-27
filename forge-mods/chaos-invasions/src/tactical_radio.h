/* Subtle Star Wars Tactical Radio Announcer & Non-Intrusive Holocomm Toast (Clonedivers 2.8).
 *
 * Client-side presentation only: zero EntityManager entities, zero gameplay mutation, zero Wwise bank conflict.
 * - Controlled by tacticalRadioComms (default true) in clonedivers-host-options.json, hot-reloaded within <= 2.0s.
 * - Strict sparsity: 45s global cooldown, 120s per-category cooldown; silent in Regular/vanilla Helldivers mode.
 * - Synthesizes compact 24 kHz 16-bit PCM RIFF WAV buffers once in memory:
 *     1) Republic Clone Command helmet-filtered (450-2400 Hz) transceiver squelch + G5->C6 telemetry chime (-23 dBFS)
 *     2) Imperial Fleet Control bridge transceiver gate + B5->F#5 tactical telemetry chime (-23 dBFS)
 *     3) Distant orbital capital-ship breakup atmospheric shockwave rumble (38-140 Hz) + comm confirmation pip (-20 dBFS)
 *   Played via dynamically resolved winmm.dll!PlaySoundW(..., SND_MEMORY | SND_ASYNC | SND_NODEFAULT | SND_NOSTOP)
 *   so active audio is never interrupted. */
#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TAC_RADIO_SAMPLE_RATE       24000u
#define TAC_RADIO_CHIME_FRAMES      8160u   /* 0.34s */
#define TAC_RADIO_SHOCK_FRAMES      20640u  /* 0.86s */
#define TAC_RADIO_MAX_PEAK          0.1995f /* -14.001 dBFS ceiling (<= -14 dBFS and <= 0.95f) */
#define TAC_RADIO_GLOBAL_CD_MS      45000ULL
#define TAC_RADIO_CATEGORY_CD_MS    120000ULL
#define TAC_RADIO_TOAST_TTL_MS      3400ULL
#define TAC_RADIO_SHOCKWAVE_DELAY_MS 9100ULL /* 6.5s Stage-3 core breakup + ~2.6s speed-of-sound from 900m skybox */

enum {
    TAC_CUE_REPUBLIC  = 0,
    TAC_CUE_EMPIRE    = 1,
    TAC_CUE_SHOCKWAVE = 2,
    TAC_CUE_COUNT     = 3
};

enum {
    TAC_CAT_PHASE       = 0,
    TAC_CAT_TAKEDOWN    = 1,
    TAC_CAT_ARMOR_SURGE = 2,
    TAC_CAT_ALLIED_WAVE = 3,
    TAC_CAT_EXTRACTION  = 4,
    TAC_CAT_COUNT       = 5
};

enum {
    CHAOS_TAKEDOWN_REASON_OUTPOST    = 1u,
    CHAOS_TAKEDOWN_REASON_ESCALATION = 2u,
    CHAOS_TAKEDOWN_REASON_EXTRACTION = 3u
};

static SRWLOCK g_tac_radio_lock = SRWLOCK_INIT;
static volatile LONG g_tac_radio_enabled = 1L;
static volatile LONG g_tac_radio_volume_pct = 100L;
static char g_tac_radio_header[48];
static char g_tac_radio_caption[96];
static ULONGLONG g_tac_radio_start_ms;
static ULONGLONG g_tac_radio_until_ms;
static int g_tac_radio_toast_theme;

/* Game-thread cooldown, pending delayed shockwave, and C<->Lua capital-takedown state. */
static ULONGLONG g_tac_radio_last_any_ms;
static ULONGLONG g_tac_radio_last_cat_ms[TAC_CAT_COUNT];
static uint32_t g_tac_pending_shock_seq;
static uint32_t g_tac_pending_shock_reason;
static ULONGLONG g_tac_pending_shock_due_ms;

static uint32_t g_capital_takedown_seq;
static uint32_t g_capital_takedown_reason;
static ULONGLONG g_capital_takedown_publish_until;
static ULONGLONG g_last_capital_takedown_ms;
static volatile LONGLONG g_tac_observed_mission_age_ms = -1LL;
static volatile LONGLONG g_tac_remote_takedown_age_ms = -1LL;
static volatile LONG g_tac_remote_takedown_need_age;
static volatile LONG g_capital_takedown_remote_dirty;

/* Synthesized static RIFF WAVE ring buffers (44-byte header + 16-bit mono PCM).
 * Four immutable slots + per-slot async playback leases ensure PlaySoundW(..., SND_MEMORY | SND_ASYNC)
 * never reads PCM bytes while a hot-reloaded volume change synthesizes a new slot. */
#define TAC_RADIO_WAV_SLOTS 4u
#define TAC_RADIO_PLAY_LEASE_MS 1500ULL
static uint8_t g_tac_wav_republic_slots[TAC_RADIO_WAV_SLOTS][44u + TAC_RADIO_CHIME_FRAMES * 2u];
static uint8_t g_tac_wav_empire_slots[TAC_RADIO_WAV_SLOTS][44u + TAC_RADIO_CHIME_FRAMES * 2u];
static uint8_t g_tac_wav_shock_slots[TAC_RADIO_WAV_SLOTS][44u + TAC_RADIO_SHOCK_FRAMES * 2u];
static ULONGLONG g_tac_wav_slot_busy_until_ms[TAC_RADIO_WAV_SLOTS];
static volatile LONG g_tac_wav_active_slot;
static int g_tac_wav_ready;
static int g_tac_wav_vol_pct;
static uint32_t g_tac_wav_build_count;
#define g_tac_wav_republic (g_tac_wav_republic_slots[(uint32_t)InterlockedCompareExchange(&g_tac_wav_active_slot, 0L, 0L) & (TAC_RADIO_WAV_SLOTS - 1u)])
#define g_tac_wav_empire   (g_tac_wav_empire_slots[(uint32_t)InterlockedCompareExchange(&g_tac_wav_active_slot, 0L, 0L) & (TAC_RADIO_WAV_SLOTS - 1u)])
#define g_tac_wav_shock    (g_tac_wav_shock_slots[(uint32_t)InterlockedCompareExchange(&g_tac_wav_active_slot, 0L, 0L) & (TAC_RADIO_WAV_SLOTS - 1u)])

typedef BOOL (WINAPI *TacPlaySoundWFn)(LPCWSTR pszSound, HMODULE hmod, DWORD fdwSound);
static TacPlaySoundWFn g_tac_play_sound_w;
static int g_tac_play_sound_probed;

#ifdef CHAOS_UNIT_TEST
static unsigned g_tac_radio_test_plays;
static int g_tac_radio_test_last_cue = -1;
static unsigned g_tac_radio_test_toasts;
#endif

static void ChaosTacWriteWavHeader(uint8_t* dst, uint32_t frames)
{
    uint32_t data_bytes = frames * 2u;
    uint32_t riff_size = 36u + data_bytes;
    uint32_t fmt_size = 16u;
    uint16_t audio_fmt = 1u, channels = 1u, block_align = 2u, bits = 16u;
    uint32_t rate = TAC_RADIO_SAMPLE_RATE, byte_rate = TAC_RADIO_SAMPLE_RATE * 2u;
    memcpy(dst + 0,  "RIFF", 4);
    memcpy(dst + 4,  &riff_size, 4);
    memcpy(dst + 8,  "WAVEfmt ", 8);
    memcpy(dst + 16, &fmt_size, 4);
    memcpy(dst + 20, &audio_fmt, 2);
    memcpy(dst + 22, &channels, 2);
    memcpy(dst + 24, &rate, 4);
    memcpy(dst + 28, &byte_rate, 4);
    memcpy(dst + 32, &block_align, 2);
    memcpy(dst + 34, &bits, 2);
    memcpy(dst + 36, "data", 4);
    memcpy(dst + 40, &data_bytes, 4);
}

static float ChaosTacWindow(float u, float edge)
{
    if (u <= 0.0f || u >= 1.0f) return 0.0f;
    if (u < edge) return 0.5f * (1.0f - cosf(3.14159265f * (u / edge)));
    if (u > 1.0f - edge) return 0.5f * (1.0f - cosf(3.14159265f * ((1.0f - u) / edge)));
    return 1.0f;
}

static void ChaosTacticalRadioEnsureAudio(void)
{
    int want_vol = (int)InterlockedCompareExchange(&g_tac_radio_volume_pct, 0L, 0L);
    if (want_vol < 25) want_vol = 25;
    if (want_vol > 150) want_vol = 150;
    if (g_tac_wav_ready && g_tac_wav_vol_pct == want_vol) return;

    uint32_t cur_slot = (uint32_t)InterlockedCompareExchange(&g_tac_wav_active_slot, 0L, 0L) & (TAC_RADIO_WAV_SLOTS - 1u);
    uint32_t dst_slot = 0u;
    if (g_tac_wav_ready) {
        ULONGLONG now_ms = GetTickCount64();
        int found_free = 0;
        for (uint32_t step = 1u; step <= TAC_RADIO_WAV_SLOTS; ++step) {
            uint32_t cand = (cur_slot + step) & (TAC_RADIO_WAV_SLOTS - 1u);
            if (cand != cur_slot && now_ms >= g_tac_wav_slot_busy_until_ms[cand]) {
                dst_slot = cand;
                found_free = 1;
                break;
            }
        }
        if (!found_free) {
            /* All 3 standby slots are actively leased by PlaySoundW; defer synthesis until lease expiry. */
            return;
        }
    }

    uint8_t* dst_rep = g_tac_wav_republic_slots[dst_slot];
    uint8_t* dst_emp = g_tac_wav_empire_slots[dst_slot];
    uint8_t* dst_shk = g_tac_wav_shock_slots[dst_slot];
    float gain = (float)want_vol / 100.0f;

    ChaosTacWriteWavHeader(dst_rep, TAC_RADIO_CHIME_FRAMES);
    ChaosTacWriteWavHeader(dst_emp, TAC_RADIO_CHIME_FRAMES);
    ChaosTacWriteWavHeader(dst_shk, TAC_RADIO_SHOCK_FRAMES);

    uint32_t lcg = 0x6C8E9CF5u;
    float lp_r = 0.0f, hp_prev_r = 0.0f, hp_out_r = 0.0f;
    float lp_e = 0.0f, hp_prev_e = 0.0f, hp_out_e = 0.0f;
    for (uint32_t i = 0; i < TAC_RADIO_CHIME_FRAMES; ++i) {
        float t = (float)i / (float)TAC_RADIO_SAMPLE_RATE;
        lcg = lcg * 1664525u + 1013904223u;
        float white = ((float)(int32_t)(lcg >> 16) / 32768.0f) - 1.0f;

        /* Helmet comm band-pass (~480..2400 Hz) */
        hp_out_r = 0.88f * (hp_out_r + white - hp_prev_r);
        hp_prev_r = white;
        lp_r += 0.44f * (hp_out_r - lp_r);

        hp_out_e = 0.86f * (hp_out_e + white - hp_prev_e);
        hp_prev_e = white;
        lp_e += 0.48f * (hp_out_e - lp_e);

        /* Cue 0: Republic Clone Command (G5 784 Hz -> C6 1046.5 Hz, subtle -23 dBFS peak) */
        float sr = 0.0f;
        if (t < 0.024f) {
            sr = lp_r * 0.024f * ChaosTacWindow(t / 0.024f, 0.25f);
        } else if (t >= 0.026f && t < 0.156f) {
            float u = (t - 0.026f) / 0.130f;
            float w = ChaosTacWindow(u, 0.14f) * expf(-1.6f * u);
            float ph = 6.2831853f * 783.99f * t;
            sr = (sinf(ph) + 0.24f * sinf(2.0f * ph) + 0.08f * lp_r) * 0.056f * w;
        } else if (t >= 0.170f && t < 0.312f) {
            float u = (t - 0.170f) / 0.142f;
            float w = ChaosTacWindow(u, 0.12f) * expf(-1.9f * u);
            float ph = 6.2831853f * 1046.50f * t;
            sr = (sinf(ph) + 0.20f * sinf(2.0f * ph) + 0.06f * lp_r) * 0.060f * w;
        } else if (t >= 0.314f) {
            sr = lp_r * 0.018f * ChaosTacWindow((t - 0.314f) / 0.026f, 0.30f);
        }

        /* Cue 1: Imperial Fleet Control (B5 987.77 Hz -> F#5 739.99 Hz descending fourth, -23 dBFS peak) */
        float se = 0.0f;
        if (t < 0.020f) {
            se = lp_e * 0.022f * ChaosTacWindow(t / 0.020f, 0.25f);
        } else if (t >= 0.022f && t < 0.150f) {
            float u = (t - 0.022f) / 0.128f;
            float w = ChaosTacWindow(u, 0.10f) * expf(-1.8f * u);
            float ph = 6.2831853f * 987.77f * t;
            se = (sinf(ph) + 0.28f * sinf(2.0f * ph) + 0.05f * lp_e) * 0.055f * w;
        } else if (t >= 0.164f && t < 0.312f) {
            float u = (t - 0.164f) / 0.148f;
            float w = ChaosTacWindow(u, 0.10f) * expf(-2.1f * u);
            float ph = 6.2831853f * 739.99f * t;
            se = (sinf(ph) + 0.24f * sinf(2.0f * ph) + 0.05f * lp_e) * 0.058f * w;
        } else if (t >= 0.314f) {
            se = lp_e * 0.016f * ChaosTacWindow((t - 0.314f) / 0.026f, 0.30f);
        }

        sr *= gain;
        se *= gain;
        if (sr > TAC_RADIO_MAX_PEAK) sr = TAC_RADIO_MAX_PEAK; else if (sr < -TAC_RADIO_MAX_PEAK) sr = -TAC_RADIO_MAX_PEAK;
        if (se > TAC_RADIO_MAX_PEAK) se = TAC_RADIO_MAX_PEAK; else if (se < -TAC_RADIO_MAX_PEAK) se = -TAC_RADIO_MAX_PEAK;
        int16_t s_rep = (int16_t)(sr * 32767.0f);
        int16_t s_emp = (int16_t)(se * 32767.0f);
        memcpy(dst_rep + 44u + (size_t)i * 2u, &s_rep, sizeof s_rep);
        memcpy(dst_emp + 44u + (size_t)i * 2u, &s_emp, sizeof s_emp);
    }

    float low1 = 0.0f, low2 = 0.0f, phase = 0.0f;
    for (uint32_t i = 0; i < TAC_RADIO_SHOCK_FRAMES; ++i) {
        float t = (float)i / (float)TAC_RADIO_SAMPLE_RATE;
        lcg = lcg * 1664525u + 1013904223u;
        float white = ((float)(int32_t)(lcg >> 16) / 32768.0f) - 1.0f;
        /* 2-pole ~135 Hz low-pass for distant atmospheric orbital shockwave */
        low1 += 0.034f * (white - low1);
        low2 += 0.034f * (low1 - low2);

        float ss = 0.0f;
        if (t < 0.64f) {
            float u = t / 0.64f;
            float freq = 84.0f - 46.0f * u;
            phase += 6.2831853f * freq / (float)TAC_RADIO_SAMPLE_RATE;
            float atk = (t < 0.045f) ? (t / 0.045f) : 1.0f;
            float env = atk * expf(-3.4f * u) * ChaosTacWindow(u, 0.08f);
            ss = (0.72f * sinf(phase) + 0.28f * sinf(1.5f * phase) + 1.35f * low2) * 0.095f * env;
        } else if (t >= 0.66f && t < 0.84f) {
            float u = (t - 0.66f) / 0.18f;
            float freq = (u < 0.48f) ? 880.0f : 1174.66f;
            float w = ChaosTacWindow(u, 0.15f) * expf(-1.5f * u);
            ss = (sinf(6.2831853f * freq * t) + 0.20f * sinf(12.5663706f * freq * t)) * 0.046f * w;
        }
        ss *= gain;
        if (ss > TAC_RADIO_MAX_PEAK) ss = TAC_RADIO_MAX_PEAK; else if (ss < -TAC_RADIO_MAX_PEAK) ss = -TAC_RADIO_MAX_PEAK;
        int16_t s_shk = (int16_t)(ss * 32767.0f);
        memcpy(dst_shk + 44u + (size_t)i * 2u, &s_shk, sizeof s_shk);
    }
    InterlockedExchange(&g_tac_wav_active_slot, (LONG)dst_slot);
    g_tac_wav_vol_pct = want_vol;
    g_tac_wav_ready = 1;
    ++g_tac_wav_build_count;
}

static void ChaosTacticalRadioPlayCue(int cue)
{
    if (cue < 0 || cue >= TAC_CUE_COUNT) return;
    if (InterlockedCompareExchange(&g_tac_radio_enabled, 0L, 0L) == 0L) return;
    ChaosTacticalRadioEnsureAudio();
    if (!g_tac_wav_ready) return;
    uint32_t play_slot = (uint32_t)InterlockedCompareExchange(&g_tac_wav_active_slot, 0L, 0L) & (TAC_RADIO_WAV_SLOTS - 1u);
#ifdef CHAOS_UNIT_TEST
    g_tac_wav_slot_busy_until_ms[play_slot] = GetTickCount64() + TAC_RADIO_PLAY_LEASE_MS;
    ++g_tac_radio_test_plays;
    g_tac_radio_test_last_cue = cue;
#else
    if (!g_tac_play_sound_probed) {
        g_tac_play_sound_probed = 1;
        HMODULE winmm = GetModuleHandleW(L"winmm.dll");
        if (!winmm) winmm = LoadLibraryW(L"winmm.dll");
        if (winmm) {
            union { FARPROC fp; TacPlaySoundWFn fn; } u;
            u.fp = GetProcAddress(winmm, "PlaySoundW");
            g_tac_play_sound_w = u.fn;
        }
    }
    if (!g_tac_play_sound_w) return;
    const uint8_t* wav = (cue == TAC_CUE_EMPIRE)    ? g_tac_wav_empire_slots[play_slot]
                       : (cue == TAC_CUE_SHOCKWAVE) ? g_tac_wav_shock_slots[play_slot]
                                                    : g_tac_wav_republic_slots[play_slot];
    g_tac_wav_slot_busy_until_ms[play_slot] = GetTickCount64() + TAC_RADIO_PLAY_LEASE_MS;
    /* SND_MEMORY (0x4) | SND_ASYNC (0x1) | SND_NODEFAULT (0x2) | SND_NOSTOP (0x10): never cut off active audio. */
    (void)g_tac_play_sound_w((LPCWSTR)(const void*)wav, NULL, 0x0017u);
#endif
}

static void ChaosTacticalRadioSetEnabled(int enabled)
{
    InterlockedExchange(&g_tac_radio_enabled, enabled ? 1L : 0L);
    if (!enabled) {
        AcquireSRWLockExclusive(&g_tac_radio_lock);
        g_tac_radio_until_ms = 0ULL;
        ReleaseSRWLockExclusive(&g_tac_radio_lock);
    }
}

static void ChaosTacticalRadioSetVolumePct(int vol_pct)
{
    if (vol_pct < 25) vol_pct = 25;
    if (vol_pct > 150) vol_pct = 150;
    LONG prev = InterlockedExchange(&g_tac_radio_volume_pct, (LONG)vol_pct);
    if (prev != (LONG)vol_pct && g_tac_wav_ready) {
        ChaosTacticalRadioEnsureAudio();
    }
}

static void ChaosTacticalRadioHide(void)
{
    AcquireSRWLockExclusive(&g_tac_radio_lock);
    g_tac_radio_until_ms = 0ULL;
    ReleaseSRWLockExclusive(&g_tac_radio_lock);
    g_tac_pending_shock_seq = 0u;
    g_tac_pending_shock_due_ms = 0ULL;
}

static void ChaosTacticalRadioObserveMissionAge(double age_s)
{
    LONGLONG ms = (isfinite(age_s) && age_s >= 0.0) ? (LONGLONG)(age_s * 1000.0 + 0.5) : -1LL;
    InterlockedExchange64(&g_tac_observed_mission_age_ms, ms);
}

static void ChaosTacticalRadioNoteRemoteTakedownAge(void)
{
    LONGLONG obs = InterlockedCompareExchange64(&g_tac_observed_mission_age_ms, 0LL, 0LL);
    if (obs >= 0LL) {
        InterlockedExchange64(&g_tac_remote_takedown_age_ms, obs);
        InterlockedExchange(&g_tac_remote_takedown_need_age, 0L);
    } else {
        InterlockedExchange(&g_tac_remote_takedown_need_age, 1L);
    }
}

static void ChaosTacticalRadioResetMission(void)
{
    ChaosTacticalRadioHide();
    g_tac_radio_last_any_ms = 0ULL;
    memset(g_tac_radio_last_cat_ms, 0, sizeof g_tac_radio_last_cat_ms);
    g_capital_takedown_seq = 0u;
    g_capital_takedown_reason = 0u;
    g_capital_takedown_publish_until = 0ULL;
    g_last_capital_takedown_ms = 0ULL;
    InterlockedExchange64(&g_tac_observed_mission_age_ms, -1LL);
    InterlockedExchange64(&g_tac_remote_takedown_age_ms, -1LL);
    InterlockedExchange(&g_tac_remote_takedown_need_age, 0L);
    InterlockedExchange(&g_capital_takedown_remote_dirty, 0L);
}

static int ChaosTacticalRadioEmit(int category, const char* clones_caption, const char* empire_caption,
                                  ULONGLONG now_ms, LONG theme_mode)
{
    if (category < 0 || category >= TAC_CAT_COUNT) return 0;
    if (InterlockedCompareExchange(&g_tac_radio_enabled, 0L, 0L) == 0L) return 0;
    /* Regular / Vanilla Helldivers mode (theme_mode == 0) stays completely silent. */
    if (theme_mode != 1L && theme_mode != 2L) return 0;

    /* Strict sparsity across ALL categories (including capital takedowns & shockwaves):
     * >= 45s global cooldown and >= 120s per-category cooldown. */
    if (g_tac_radio_last_any_ms && now_ms >= g_tac_radio_last_any_ms &&
        (now_ms - g_tac_radio_last_any_ms) < TAC_RADIO_GLOBAL_CD_MS) {
        return 0;
    }
    if (g_tac_radio_last_cat_ms[category] && now_ms >= g_tac_radio_last_cat_ms[category] &&
        (now_ms - g_tac_radio_last_cat_ms[category]) < TAC_RADIO_CATEGORY_CD_MS) {
        return 0;
    }

    const char* msg = (theme_mode == 2L) ? empire_caption : clones_caption;
    if (!msg || !msg[0]) return 0;
    const char* hdr = (theme_mode == 2L) ? "IMPERIAL FLEET // TAC-1" : "CLONE COMMAND // CH-7";

    g_tac_radio_last_any_ms = now_ms;
    g_tac_radio_last_cat_ms[category] = now_ms;

    AcquireSRWLockExclusive(&g_tac_radio_lock);
    snprintf(g_tac_radio_header, sizeof g_tac_radio_header, "%s", hdr);
    snprintf(g_tac_radio_caption, sizeof g_tac_radio_caption, "%s", msg);
    g_tac_radio_start_ms = now_ms;
    g_tac_radio_until_ms = now_ms + TAC_RADIO_TOAST_TTL_MS;
    g_tac_radio_toast_theme = (int)theme_mode;
    ReleaseSRWLockExclusive(&g_tac_radio_lock);

#ifdef CHAOS_UNIT_TEST
    ++g_tac_radio_test_toasts;
#endif
    int cue = (category == TAC_CAT_TAKEDOWN) ? TAC_CUE_SHOCKWAVE
            : (theme_mode == 2L)             ? TAC_CUE_EMPIRE
                                             : TAC_CUE_REPUBLIC;
    ChaosTacticalRadioPlayCue(cue);
    return 1;
}

static void ChaosTacticalRadioScheduleTakedown(uint32_t takedown_seq, uint32_t reason, ULONGLONG now_ms)
{
    if (!takedown_seq) return;
    g_tac_pending_shock_seq = takedown_seq;
    g_tac_pending_shock_reason = reason;
    g_tac_pending_shock_due_ms = now_ms + TAC_RADIO_SHOCKWAVE_DELAY_MS;
}

static int ChaosTacticalRadioServicePending(const HfApi* api, HfMod* mod, ULONGLONG now_ms, LONG theme_mode)
{
    if (!g_tac_pending_shock_seq || now_ms < g_tac_pending_shock_due_ms) return 0;
    uint32_t seq = g_tac_pending_shock_seq;
    uint32_t reason = g_tac_pending_shock_reason;
    g_tac_pending_shock_seq = 0u;
    g_tac_pending_shock_due_ms = 0ULL;

    const char* clones_msg = (reason == CHAOS_TAKEDOWN_REASON_EXTRACTION)
        ? "VENATOR BROADSIDE // CIS CRUISER SPLASHED OVER LZ"
        : "ORBITAL KILL CONFIRMED // CIS DREADNOUGHT DESTROYED";
    const char* empire_msg = (reason == CHAOS_TAKEDOWN_REASON_EXTRACTION)
        ? "STAR DESTROYER SALVO // REBEL CRUISER DESTROYED"
        : "FLEET KILL CONFIRMED // REBEL FRIGATE DESTROYED";

    int fired = ChaosTacticalRadioEmit(TAC_CAT_TAKEDOWN, clones_msg, empire_msg, now_ms, theme_mode);
    if (api && api->log) {
        api->log(mod, "CHAOS_CAPITAL_TAKEDOWN_SHOCKWAVE: seq=%u reason=%u theme=%ld radio_fired=%d",
                 seq, reason, (long)theme_mode, fired);
    }
    return fired;
}

static void ChaosTacticalRadioDraw(const HfDraw* d, ULONGLONG now_ms)
{
    if (!d || d->size < offsetof(HfDraw, text) + sizeof d->text || !d->text) return;
    if (InterlockedCompareExchange(&g_tac_radio_enabled, 0L, 0L) == 0L) return;

    char hdr[48], msg[96];
    ULONGLONG start_ms = 0ULL, until_ms = 0ULL;
    int theme = 0;
    AcquireSRWLockShared(&g_tac_radio_lock);
    if (now_ms < g_tac_radio_until_ms) {
        memcpy(hdr, g_tac_radio_header, sizeof hdr);
        memcpy(msg, g_tac_radio_caption, sizeof msg);
        start_ms = g_tac_radio_start_ms;
        until_ms = g_tac_radio_until_ms;
        theme = g_tac_radio_toast_theme;
    }
    ReleaseSRWLockShared(&g_tac_radio_lock);

    if (!until_ms || now_ms >= until_ms || (theme != 1 && theme != 2)) return;

    float fade = 1.0f;
    if (now_ms > start_ms && (now_ms - start_ms) < 280ULL) {
        fade = (float)(now_ms - start_ms) / 280.0f;
    } else if ((until_ms - now_ms) < 520ULL) {
        fade = (float)(until_ms - now_ms) / 520.0f;
    }
    if (fade < 0.05f) return;
    if (fade > 1.0f) fade = 1.0f;

    /* Compact upper-right holocomm caption clear of crosshair, compass, stratagems, and minimap. */
    const float right_x = d->width - 26.0f;
    const float top_y = 104.0f;
    const float box_h = 42.0f;
    uint8_t bg_a   = (uint8_t)(132.0f * fade);
    uint8_t bar_a  = (uint8_t)(210.0f * fade);
    uint8_t hdr_a  = (uint8_t)(195.0f * fade);
    uint8_t text_a = (uint8_t)(236.0f * fade);

    uint32_t col_accent = (theme == 2)
        ? HF_RGBA(118, 226, 170, bar_a)
        : HF_RGBA(92, 198, 246, bar_a);
    uint32_t col_hdr = (theme == 2)
        ? HF_RGBA(134, 228, 178, hdr_a)
        : HF_RGBA(114, 206, 248, hdr_a);
    uint32_t col_txt = HF_RGBA(228, 238, 245, text_a);

    if (d->rect && d->size >= offsetof(HfDraw, text_width) + sizeof d->text_width && d->text_width) {
        float w1 = d->text_width(hdr, 12.0f, HF_FACE_TITLE);
        float w2 = d->text_width(msg, 15.0f, HF_FACE_BODY);
        float max_w = (w1 > w2) ? w1 : w2;
        if (max_w > 0.0f && max_w <= d->width - 64.0f) {
            float x0 = right_x - max_w - 22.0f;
            d->rect(x0, top_y, right_x, top_y + box_h, HF_RGBA(10, 15, 22, bg_a), 0, 0.0f);
            d->rect(right_x - 2.5f, top_y + 4.0f, right_x, top_y + box_h - 4.0f, col_accent, 0, 0.0f);
        }
    }
    d->text(right_x - 10.0f, top_y + 13.0f, hdr, 12.0f, HF_FACE_TITLE, HF_ALIGN_RIGHT, col_hdr);
    d->text(right_x - 10.0f, top_y + 30.0f, msg, 15.0f, HF_FACE_BODY, HF_ALIGN_RIGHT, col_txt);
}

/* Shared Clonedivers Host Gameplay Mutator Options reader (C11 & C++17 compatible).
 *
 * Resolves <installRoot>\mods\clonedivers-host-options.json cleanly from api->mod_folder(mod)
 * for BOTH folder installs (<installRoot>\mods\<mod>) and .unpacked zip installs
 * (<installRoot>\mods\.unpacked\<pkg-hash>\<submod>), validates against reparse points and
 * oversized payloads, parses the HostMutatorConfig JSON contract (format 1, including additive
 * Level 12 ULTRAKILL & Clone Wars theater fields), and exposes 100ns Win32 FILETIME mtimes so
 * newer in-game Mod Options Menu edits take precedence during an active session while newer
 * Launcher Apply writes override stale session caches.
 */
#ifndef CLONEDIVERS_HOST_OPTIONS_H
#define CLONEDIVERS_HOST_OPTIONS_H

#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CD_HOST_OPTIONS_FILENAME   "clonedivers-host-options.json"
#define CD_HELLFORGE_MODS_FILENAME "hellforge-mods.json"
#define CD_HOST_OPTIONS_MAX_BYTES  65536u
#define CD_HELLFORGE_MODS_MAX_BYTES 262144u
#define CD_HOST_OPTIONS_MAX_PATH   4096u

typedef enum CdChaosIntensity {
    CD_CHAOS_STANDARD   = 0,
    CD_CHAOS_OFF        = 1,
    CD_CHAOS_TOTAL_WAR  = 2,
    CD_CHAOS_ULTRAKILL  = 3,
    CD_CHAOS_CLONE_WARS = 4
} CdChaosIntensity;

typedef enum CdHeavySeafMode {
    CD_HEAVY_SEAF_STANDARD   = 0,
    CD_HEAVY_SEAF_HEAVY      = 1,
    CD_HEAVY_SEAF_CONSTANT   = 2,
    CD_HEAVY_SEAF_CLONE_WARS = 3
} CdHeavySeafMode;

typedef enum CdTheaterPreset {
    CD_THEATER_STANDARD          = 0,
    CD_THEATER_LEVEL12_ULTRAKILL = 1,
    CD_THEATER_CLONE_WARS        = 2
} CdTheaterPreset;

typedef enum CdActiveMode {
    CD_MODE_AUTO    = 0,
    CD_MODE_CLONES  = 1,
    CD_MODE_EMPIRE  = 2,
    CD_MODE_REGULAR = 3
} CdActiveMode;

typedef enum CdDirectorMode {
    CD_DIRECTOR_STANDARD           = 0,
    CD_DIRECTOR_CAMPAIGN_ARC       = 1,
    CD_DIRECTOR_ADAPTIVE_FRONTLINE = 2,
    CD_DIRECTOR_BEHIND_ENEMY_LINES = 3
} CdDirectorMode;

typedef struct CdHostOptions {
    int format;
    CdChaosIntensity chaos_intensity;
    CdHeavySeafMode heavy_seaf;
    CdTheaterPreset theater_preset;
    CdActiveMode active_mode;
    CdDirectorMode director_mode;
    int faster_corpse_cleanup;
    int tactical_radio_comms;      /* 1 by default; 0 when opted out in clonedivers-host-options.json */
    int tactical_radio_volume_pct; /* 25..150, default 100 */
    int walker_hud_opacity_pct;    /* 15..100, default 90 */
    int walker_start_first_person; /* 0..1, default 0 */
    int walker_toggle_vk;          /* 0x70..0x87 excl 0x77 (VK_F8), plus 0x04..0x06; default 0x76 (VK_F7) */
    uint8_t has_tactical_radio_comms;
    uint8_t has_tactical_radio_volume_pct;
    uint8_t has_walker_hud_opacity_pct;
    uint8_t has_walker_start_first_person;
    uint8_t has_walker_toggle_vk;
    int corpse_delay_seconds;    /* -1 when omitted; 0..120 when overridden */
    int corpse_turbo_reaper;     /* 1 only when explicitly enabled in JSON (default 0) */
    int target_active_units;     /* -1 when omitted; 12..8000 when overridden */
    int virtual_theater_budget;  /* -1 when omitted; 12..20000 when overridden */
    int spawn_radius_min_m;      /* -1 when omitted; 28..400 when overridden */
    int spawn_radius_max_m;      /* -1 when omitted; 45..950 when overridden */
    int seaf_wave_ceiling;       /* -1 when omitted; 6..600 when overridden */
    int map_radius_permille;     /* -1 when omitted; 380..950 when overridden (920 = 0.92f = 942m) */
    uint64_t mtime_100ns;
    uint32_t file_size_bytes;
    int loaded_from_file;
} CdHostOptions;

static inline int cd_is_valid_walker_toggle_vk(int vk)
{
    return ((vk >= 0x70 && vk <= 0x87 && vk != 0x77) ||
            vk == 0x04 || vk == 0x05 || vk == 0x06) ? 1 : 0;
}

static inline int cd_host_gameplay_options_equal(const CdHostOptions* a, const CdHostOptions* b)
{
    if (!a || !b) return 0;
    return a->format == b->format &&
           a->chaos_intensity == b->chaos_intensity &&
           a->heavy_seaf == b->heavy_seaf &&
           a->theater_preset == b->theater_preset &&
           a->active_mode == b->active_mode &&
           a->director_mode == b->director_mode &&
           a->faster_corpse_cleanup == b->faster_corpse_cleanup &&
           a->corpse_delay_seconds == b->corpse_delay_seconds &&
           a->corpse_turbo_reaper == b->corpse_turbo_reaper &&
           a->target_active_units == b->target_active_units &&
           a->virtual_theater_budget == b->virtual_theater_budget &&
           a->spawn_radius_min_m == b->spawn_radius_min_m &&
           a->spawn_radius_max_m == b->spawn_radius_max_m &&
           a->seaf_wave_ceiling == b->seaf_wave_ceiling &&
           a->map_radius_permille == b->map_radius_permille;
}

static inline int cd_host_presentation_options_equal(const CdHostOptions* a, const CdHostOptions* b)
{
    if (!a || !b) return 0;
    return a->tactical_radio_comms == b->tactical_radio_comms &&
           a->tactical_radio_volume_pct == b->tactical_radio_volume_pct &&
           a->walker_hud_opacity_pct == b->walker_hud_opacity_pct &&
           a->walker_start_first_person == b->walker_start_first_person &&
           a->walker_toggle_vk == b->walker_toggle_vk &&
           a->has_tactical_radio_comms == b->has_tactical_radio_comms &&
           a->has_tactical_radio_volume_pct == b->has_tactical_radio_volume_pct &&
           a->has_walker_hud_opacity_pct == b->has_walker_hud_opacity_pct &&
           a->has_walker_start_first_person == b->has_walker_start_first_person &&
           a->has_walker_toggle_vk == b->has_walker_toggle_vk;
}

static inline void cd_host_copy_presentation_options(CdHostOptions* dst, const CdHostOptions* src)
{
    if (!dst || !src) return;
    dst->tactical_radio_comms = src->tactical_radio_comms;
    dst->tactical_radio_volume_pct = src->tactical_radio_volume_pct;
    dst->walker_hud_opacity_pct = src->walker_hud_opacity_pct;
    dst->walker_start_first_person = src->walker_start_first_person;
    dst->walker_toggle_vk = src->walker_toggle_vk;
    dst->has_tactical_radio_comms = src->has_tactical_radio_comms;
    dst->has_tactical_radio_volume_pct = src->has_tactical_radio_volume_pct;
    dst->has_walker_hud_opacity_pct = src->has_walker_hud_opacity_pct;
    dst->has_walker_start_first_person = src->has_walker_start_first_person;
    dst->has_walker_toggle_vk = src->has_walker_toggle_vk;
}

static inline CdHostOptions cd_host_options_defaults(void)
{
    CdHostOptions o;
    memset(&o, 0, sizeof o);
    o.format = 1;
    o.chaos_intensity = CD_CHAOS_STANDARD;
    o.heavy_seaf = CD_HEAVY_SEAF_STANDARD;
    o.theater_preset = CD_THEATER_CLONE_WARS;
    o.active_mode = CD_MODE_AUTO;
    o.director_mode = CD_DIRECTOR_STANDARD;
    o.faster_corpse_cleanup = 1;
    o.tactical_radio_comms = 1;
    o.tactical_radio_volume_pct = 100;
    o.walker_hud_opacity_pct = 90;
    o.walker_start_first_person = 0;
    o.walker_toggle_vk = 0x76; /* VK_F7 */
    o.corpse_delay_seconds = -1;
    o.corpse_turbo_reaper = 0;
    o.target_active_units = -1;
    o.virtual_theater_budget = -1;
    o.spawn_radius_min_m = -1;
    o.spawn_radius_max_m = -1;
    o.seaf_wave_ceiling = -1;
    o.map_radius_permille = -1;
    o.mtime_100ns = 0ULL;
    o.file_size_bytes = 0u;
    o.loaded_from_file = 0;
    return o;
}

#define CD_LG_CONTEXT_RVA     0x3326340u
#define CD_LG_CONTEXT_OFF     0xAE288u
#define CD_LG_DIFFICULTY_OFF  0xF9u

typedef int (*CdMemReadFn)(uintptr_t address, void* buffer, size_t size);

/* Reads live mission difficulty (1..15) from [[game.dll+0x3326340]+0xAE288]+0xF9, or 0 outside a level. */
static inline int cd_read_live_mission_difficulty(CdMemReadFn read_fn, uintptr_t game_base)
{
    if (!read_fn || game_base < 0x10000u) return 0;
    uint64_t ctx = 0ULL, lg = 0ULL;
    uint8_t diff = 0u;
    if (read_fn(game_base + CD_LG_CONTEXT_RVA, &ctx, sizeof ctx) != 0) return 0;
    if (ctx < 0x10000ULL || (ctx >> 32) > 0x7FFFULL) return 0;
    if (read_fn((uintptr_t)ctx + CD_LG_CONTEXT_OFF, &lg, sizeof lg) != 0) return 0;
    if (lg < 0x10000ULL || (lg >> 32) > 0x7FFFULL) return 0;
    if (read_fn((uintptr_t)lg + CD_LG_DIFFICULTY_OFF, &diff, sizeof diff) != 0) return 0;
    return (diff >= 1u && diff <= 15u) ? (int)diff : 0;
}

/* True when Clone Wars / ULTRAKILL theater overrides should run in a mission at `live_diff`:
 * - Difficulty 12+ (`live_diff >= 12`): ALWAYS active unless Chaos is explicitly turned off.
 * - Explicit "level12-ultrakill" / "ultrakill": active on every difficulty when forced.
 * - Default "clone-wars": active ONLY on Difficulty 12+ (`live_diff >= 12`), keeping D1..D11 normal! */
static inline int cd_host_options_active_for_difficulty(const CdHostOptions* o, int live_diff)
{
    if (!o) return (live_diff >= 12) ? 1 : 0;
    if (o->chaos_intensity == CD_CHAOS_OFF) return 0;
    if (live_diff >= 12) return 1;
    if (o->theater_preset == CD_THEATER_LEVEL12_ULTRAKILL || o->chaos_intensity == CD_CHAOS_ULTRAKILL)
        return 1;
    return 0;
}

static inline CdChaosIntensity cd_effective_chaos_for_difficulty(const CdHostOptions* o, int live_diff)
{
    if (!o) return (live_diff >= 12) ? CD_CHAOS_CLONE_WARS : CD_CHAOS_STANDARD;
    if (o->chaos_intensity == CD_CHAOS_OFF) return CD_CHAOS_OFF;
    if (cd_host_options_active_for_difficulty(o, live_diff)) {
        if (o->chaos_intensity == CD_CHAOS_CLONE_WARS || o->theater_preset == CD_THEATER_CLONE_WARS)
            return CD_CHAOS_CLONE_WARS;
        return CD_CHAOS_ULTRAKILL;
    }
    if (o->chaos_intensity == CD_CHAOS_TOTAL_WAR) return CD_CHAOS_TOTAL_WAR;
    return CD_CHAOS_STANDARD;
}

static inline CdHeavySeafMode cd_effective_heavy_seaf_for_difficulty(const CdHostOptions* o, int live_diff)
{
    if (!o) return (live_diff >= 12) ? CD_HEAVY_SEAF_CLONE_WARS : CD_HEAVY_SEAF_STANDARD;
    if (live_diff >= 12) return CD_HEAVY_SEAF_CLONE_WARS;
    if (o->theater_preset == CD_THEATER_LEVEL12_ULTRAKILL) {
        if (o->heavy_seaf == CD_HEAVY_SEAF_CLONE_WARS) return CD_HEAVY_SEAF_CLONE_WARS;
        return (o->heavy_seaf == CD_HEAVY_SEAF_STANDARD) ? CD_HEAVY_SEAF_CONSTANT : o->heavy_seaf;
    }
    if (o->heavy_seaf == CD_HEAVY_SEAF_CLONE_WARS) return CD_HEAVY_SEAF_STANDARD;
    return o->heavy_seaf;
}

static inline int cd_host_options_is_ultrakill(const CdHostOptions* o)
{
    if (!o) return 0;
    return (o->theater_preset != CD_THEATER_STANDARD ||
            o->chaos_intensity == CD_CHAOS_ULTRAKILL ||
            o->chaos_intensity == CD_CHAOS_CLONE_WARS) ? 1 : 0;
}

static inline CdChaosIntensity cd_effective_chaos_intensity(const CdHostOptions* o)
{
    if (!o) return CD_CHAOS_STANDARD;
    if (o->chaos_intensity == CD_CHAOS_OFF) return CD_CHAOS_OFF;
    if (o->chaos_intensity == CD_CHAOS_CLONE_WARS || o->theater_preset == CD_THEATER_CLONE_WARS)
        return CD_CHAOS_CLONE_WARS;
    if (o->chaos_intensity == CD_CHAOS_ULTRAKILL || o->theater_preset == CD_THEATER_LEVEL12_ULTRAKILL)
        return CD_CHAOS_ULTRAKILL;
    return o->chaos_intensity;
}

static inline CdHeavySeafMode cd_effective_heavy_seaf(const CdHostOptions* o)
{
    if (!o) return CD_HEAVY_SEAF_STANDARD;
    if (o->heavy_seaf == CD_HEAVY_SEAF_CLONE_WARS) return CD_HEAVY_SEAF_CLONE_WARS;
    if (o->theater_preset != CD_THEATER_STANDARD && o->heavy_seaf == CD_HEAVY_SEAF_CONSTANT)
        return CD_HEAVY_SEAF_CLONE_WARS;
    return o->heavy_seaf;
}

static inline const char* cd_chaos_intensity_name(CdChaosIntensity v)
{
    switch (v) {
        case CD_CHAOS_OFF:        return "off";
        case CD_CHAOS_TOTAL_WAR:  return "total-war";
        case CD_CHAOS_ULTRAKILL:  return "ultrakill";
        case CD_CHAOS_CLONE_WARS: return "clone-wars";
        default:                  return "standard";
    }
}

static inline const char* cd_heavy_seaf_name(CdHeavySeafMode v)
{
    switch (v) {
        case CD_HEAVY_SEAF_HEAVY:      return "heavy";
        case CD_HEAVY_SEAF_CONSTANT:   return "constant";
        case CD_HEAVY_SEAF_CLONE_WARS: return "clone-wars";
        default:                       return "standard";
    }
}

static inline const char* cd_theater_preset_name(CdTheaterPreset v)
{
    switch (v) {
        case CD_THEATER_LEVEL12_ULTRAKILL: return "level12-ultrakill";
        case CD_THEATER_CLONE_WARS:        return "clone-wars";
        default:                           return "standard";
    }
}

static inline const char* cd_active_mode_name(CdActiveMode v)
{
    switch (v) {
        case CD_MODE_CLONES:  return "clonedivers";
        case CD_MODE_EMPIRE:  return "empire";
        case CD_MODE_REGULAR: return "regular";
        default:              return "auto";
    }
}

static inline const char* cd_director_mode_name(CdDirectorMode v)
{
    switch (v) {
        case CD_DIRECTOR_CAMPAIGN_ARC:       return "campaign-arc";
        case CD_DIRECTOR_ADAPTIVE_FRONTLINE: return "adaptive-frontline";
        case CD_DIRECTOR_BEHIND_ENEMY_LINES: return "behind-enemy-lines";
        default:                             return "standard";
    }
}

static inline int cd_ascii_ieq_span_(const char* a, size_t alen, const char* b)
{
    size_t blen = strlen(b);
    if (alen != blen) return 0;
    for (size_t i = 0; i < alen; ++i) {
        unsigned char ca = (unsigned char)a[i];
        unsigned char cb = (unsigned char)b[i];
        if (tolower(ca) != tolower(cb)) return 0;
    }
    return 1;
}

static inline int cd_is_sep_(char c)
{
    return c == '\\' || c == '/';
}

static inline int cd_resolve_mods_sibling_path(const char* mod_folder, const char* filename, char* out_path, size_t out_cap)
{
    if (!out_path || out_cap == 0) return 0;
    out_path[0] = '\0';
    if (!mod_folder || !mod_folder[0] || !filename || !filename[0]) return 0;

    size_t len = strlen(mod_folder);
    if (len >= CD_HOST_OPTIONS_MAX_PATH - 64u) return 0;

    while (len > 0 && cd_is_sep_(mod_folder[len - 1])) {
        if (len == 3 && mod_folder[1] == ':') break;
        if (len == 1) break;
        --len;
    }
    if (len == 0) return 0;

    size_t seg_start[64];
    size_t seg_end[64];
    size_t seg_count = 0;
    size_t i = 0;
    while (i < len) {
        while (i < len && cd_is_sep_(mod_folder[i])) ++i;
        if (i >= len) break;
        if (seg_count >= 64u) return 0;
        size_t s = i;
        while (i < len && !cd_is_sep_(mod_folder[i])) ++i;
        seg_start[seg_count] = s;
        seg_end[seg_count] = i;
        ++seg_count;
    }

    if (seg_count < 2u) return 0;

    size_t mods_seg_idx = (size_t)-1;
    for (size_t k = seg_count; k > 0; --k) {
        size_t idx = k - 1u;
        size_t slen = seg_end[idx] - seg_start[idx];
        if (cd_ascii_ieq_span_(mod_folder + seg_start[idx], slen, ".unpacked")) {
            if (idx == 0u || idx + 1u >= seg_count) return 0;
            mods_seg_idx = idx - 1u;
            break;
        }
    }

    if (mods_seg_idx == (size_t)-1) {
        mods_seg_idx = seg_count - 2u;
    }

    size_t mlen = seg_end[mods_seg_idx] - seg_start[mods_seg_idx];
    if (!cd_ascii_ieq_span_(mod_folder + seg_start[mods_seg_idx], mlen, "mods")) {
        return 0;
    }

    size_t prefix_len = seg_end[mods_seg_idx];
    size_t fn_len = strlen(filename);
    if (prefix_len + 1u + fn_len + 1u > out_cap) return 0;

    for (size_t p = 0; p < prefix_len; ++p) {
        out_path[p] = (mod_folder[p] == '/') ? '\\' : mod_folder[p];
    }
    out_path[prefix_len] = '\\';
    memcpy(out_path + prefix_len + 1u, filename, fn_len + 1u);
    return 1;
}

static inline int cd_resolve_host_options_path(const char* mod_folder, char* out_path, size_t out_cap)
{
    return cd_resolve_mods_sibling_path(mod_folder, CD_HOST_OPTIONS_FILENAME, out_path, out_cap);
}

static inline int cd_resolve_hellforge_mods_path(const char* mod_folder, char* out_path, size_t out_cap)
{
    return cd_resolve_mods_sibling_path(mod_folder, CD_HELLFORGE_MODS_FILENAME, out_path, out_cap);
}

static inline int cd_get_file_stat_100ns(const char* utf8_path, uint64_t* mtime_out, uint64_t* size_out)
{
    if (mtime_out) *mtime_out = 0ULL;
    if (size_out) *size_out = 0ULL;
    if (!utf8_path || !utf8_path[0]) return 0;

    wchar_t wpath[CD_HOST_OPTIONS_MAX_PATH];
    int wn = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8_path, -1, wpath, CD_HOST_OPTIONS_MAX_PATH);
    if (wn <= 0 || wn >= (int)CD_HOST_OPTIONS_MAX_PATH) return -1;

    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!GetFileAttributesExW(wpath, GetFileExInfoStandard, &fad)) {
        DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) return 0;
        return -1;
    }
    if ((fad.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 ||
        (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return -1;
    }
    if (mtime_out) {
        *mtime_out = ((uint64_t)fad.ftLastWriteTime.dwHighDateTime << 32) |
                     (uint64_t)fad.ftLastWriteTime.dwLowDateTime;
    }
    if (size_out) {
        *size_out = ((uint64_t)fad.nFileSizeHigh << 32) |
                    (uint64_t)fad.nFileSizeLow;
    }
    return 1;
}

static inline int cd_get_file_mtime_100ns(const char* utf8_path, uint64_t* mtime_out)
{
    return cd_get_file_stat_100ns(utf8_path, mtime_out, NULL);
}

static inline int cd_host_file_stat_changed(uint64_t prev_mtime, uint32_t prev_size,
                                            uint64_t cur_mtime, uint64_t cur_size)
{
    return (cur_mtime != prev_mtime || (uint64_t)prev_size != cur_size) ? 1 : 0;
}

static inline int cd_session_override_is_newer(uint64_t host_options_mtime, uint64_t session_bridge_mtime)
{
    if (session_bridge_mtime == 0ULL) return 0;
    if (host_options_mtime == 0ULL) return 1;
    return session_bridge_mtime > host_options_mtime ? 1 : 0;
}

/* ---- Minimal strict RFC-8259 JSON parser for CdHostOptions ---- */

typedef struct CdJsonCursor_ {
    const char* p;
    const char* end;
} CdJsonCursor_;

static inline void cd_json_skip_ws_(CdJsonCursor_* c)
{
    while (c->p < c->end) {
        char ch = *c->p;
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') ++c->p;
        else break;
    }
}

static inline int cd_json_parse_null_(CdJsonCursor_* c)
{
    cd_json_skip_ws_(c);
    if ((size_t)(c->end - c->p) >= 4u && memcmp(c->p, "null", 4) == 0) {
        c->p += 4;
        return 1;
    }
    return 0;
}

static inline int cd_json_parse_string_(CdJsonCursor_* c, char* out, size_t out_cap)
{
    cd_json_skip_ws_(c);
    if (c->p >= c->end || *c->p != '"') return 0;
    ++c->p;
    size_t used = 0;
    while (c->p < c->end) {
        unsigned char ch = (unsigned char)*c->p++;
        if (ch == '"') {
            if (out && out_cap > 0) out[used < out_cap ? used : (out_cap - 1u)] = '\0';
            return 1;
        }
        if (ch < 0x20u) return 0;
        if (ch == '\\') {
            if (c->p >= c->end) return 0;
            unsigned char esc = (unsigned char)*c->p++;
            char mapped = 0;
            switch (esc) {
                case '"':  mapped = '"'; break;
                case '\\': mapped = '\\'; break;
                case '/':  mapped = '/'; break;
                case 'b':  mapped = '\b'; break;
                case 'f':  mapped = '\f'; break;
                case 'n':  mapped = '\n'; break;
                case 'r':  mapped = '\r'; break;
                case 't':  mapped = '\t'; break;
                case 'u': {
                    if ((size_t)(c->end - c->p) < 4u) return 0;
                    uint32_t code = 0;
                    for (int k = 0; k < 4; ++k) {
                        unsigned char hc = (unsigned char)c->p[k];
                        code <<= 4;
                        if (hc >= '0' && hc <= '9') code |= (uint32_t)(hc - '0');
                        else if (hc >= 'a' && hc <= 'f') code |= (uint32_t)(hc - 'a' + 10);
                        else if (hc >= 'A' && hc <= 'F') code |= (uint32_t)(hc - 'A' + 10);
                        else return 0;
                    }
                    c->p += 4;
                    mapped = (code < 0x80u && code != 0u) ? (char)code : '?';
                    break;
                }
                default: return 0;
            }
            if (out && used + 1u < out_cap) out[used] = mapped;
            ++used;
        } else {
            if (out && used + 1u < out_cap) out[used] = (char)ch;
            ++used;
        }
    }
    return 0;
}

static inline int cd_json_parse_int_(CdJsonCursor_* c, int* out_val)
{
    cd_json_skip_ws_(c);
    if (c->p >= c->end) return 0;
    int neg = 0;
    if (*c->p == '-') { neg = 1; ++c->p; }
    if (c->p >= c->end || *c->p < '0' || *c->p > '9') return 0;
    if (*c->p == '0' && (c->p + 1 < c->end) && c->p[1] >= '0' && c->p[1] <= '9') return 0;
    int64_t acc = 0;
    while (c->p < c->end && *c->p >= '0' && *c->p <= '9') {
        acc = acc * 10 + (*c->p - '0');
        if (acc > 0x7FFFFFFFLL) return 0;
        ++c->p;
    }
    if (c->p < c->end && (*c->p == '.' || *c->p == 'e' || *c->p == 'E')) return 0;
    *out_val = neg ? -(int)acc : (int)acc;
    return 1;
}

static inline int cd_json_parse_opt_bounded_int_(CdJsonCursor_* c, int lo, int hi, int* out_val)
{
    if (cd_json_parse_null_(c)) return 1;
    int v = 0;
    if (!cd_json_parse_int_(c, &v) || v < lo || v > hi) return 0;
    *out_val = v;
    return 1;
}

static inline int cd_json_parse_bool_(CdJsonCursor_* c, int* out_bool)
{
    cd_json_skip_ws_(c);
    if ((size_t)(c->end - c->p) >= 4u && memcmp(c->p, "true", 4) == 0) {
        c->p += 4;
        *out_bool = 1;
        return 1;
    }
    if ((size_t)(c->end - c->p) >= 5u && memcmp(c->p, "false", 5) == 0) {
        c->p += 5;
        *out_bool = 0;
        return 1;
    }
    return 0;
}

static inline int cd_json_skip_value_(CdJsonCursor_* c, int depth)
{
    if (depth > 16) return 0;
    cd_json_skip_ws_(c);
    if (c->p >= c->end) return 0;
    char ch = *c->p;
    if (ch == '"') {
        return cd_json_parse_string_(c, NULL, 0);
    }
    if (ch == '{') {
        ++c->p;
        cd_json_skip_ws_(c);
        if (c->p < c->end && *c->p == '}') { ++c->p; return 1; }
        for (;;) {
            if (!cd_json_parse_string_(c, NULL, 0)) return 0;
            cd_json_skip_ws_(c);
            if (c->p >= c->end || *c->p != ':') return 0;
            ++c->p;
            if (!cd_json_skip_value_(c, depth + 1)) return 0;
            cd_json_skip_ws_(c);
            if (c->p >= c->end) return 0;
            if (*c->p == '}') { ++c->p; return 1; }
            if (*c->p != ',') return 0;
            ++c->p;
        }
    }
    if (ch == '[') {
        ++c->p;
        cd_json_skip_ws_(c);
        if (c->p < c->end && *c->p == ']') { ++c->p; return 1; }
        for (;;) {
            if (!cd_json_skip_value_(c, depth + 1)) return 0;
            cd_json_skip_ws_(c);
            if (c->p >= c->end) return 0;
            if (*c->p == ']') { ++c->p; return 1; }
            if (*c->p != ',') return 0;
            ++c->p;
        }
    }
    if (ch == 't') {
        if ((size_t)(c->end - c->p) < 4u || memcmp(c->p, "true", 4) != 0) return 0;
        c->p += 4;
        return 1;
    }
    if (ch == 'f') {
        if ((size_t)(c->end - c->p) < 5u || memcmp(c->p, "false", 5) != 0) return 0;
        c->p += 5;
        return 1;
    }
    if (ch == 'n') {
        if ((size_t)(c->end - c->p) < 4u || memcmp(c->p, "null", 4) != 0) return 0;
        c->p += 4;
        return 1;
    }
    if (ch == '-' || (ch >= '0' && ch <= '9')) {
        if (*c->p == '-') ++c->p;
        if (c->p >= c->end || *c->p < '0' || *c->p > '9') return 0;
        if (*c->p == '0') ++c->p;
        else while (c->p < c->end && *c->p >= '0' && *c->p <= '9') ++c->p;
        if (c->p < c->end && *c->p == '.') {
            ++c->p;
            if (c->p >= c->end || *c->p < '0' || *c->p > '9') return 0;
            while (c->p < c->end && *c->p >= '0' && *c->p <= '9') ++c->p;
        }
        if (c->p < c->end && (*c->p == 'e' || *c->p == 'E')) {
            ++c->p;
            if (c->p < c->end && (*c->p == '+' || *c->p == '-')) ++c->p;
            if (c->p >= c->end || *c->p < '0' || *c->p > '9') return 0;
            while (c->p < c->end && *c->p >= '0' && *c->p <= '9') ++c->p;
        }
        return 1;
    }
    return 0;
}

static inline int cd_parse_host_options_json(const char* text, size_t len, CdHostOptions* out)
{
    if (!text || !out || len == 0 || len > CD_HOST_OPTIONS_MAX_BYTES) return -1;

    const unsigned char* u = (const unsigned char*)text;
    size_t offset = 0;
    if (len >= 3u && u[0] == 0xEFu && u[1] == 0xBBu && u[2] == 0xBFu) {
        offset = 3u;
    }

    CdJsonCursor_ c;
    c.p = text + offset;
    c.end = text + len;

    cd_json_skip_ws_(&c);
    if (c.p >= c.end || *c.p != '{') return -1;
    ++c.p;

    CdHostOptions parsed = cd_host_options_defaults();
    parsed.theater_preset = CD_THEATER_STANDARD;
    parsed.corpse_turbo_reaper = 0;
    parsed.loaded_from_file = 1;
    int explicit_turbo = -1;

    cd_json_skip_ws_(&c);
    if (c.p < c.end && *c.p == '}') {
        ++c.p;
        cd_json_skip_ws_(&c);
        if (c.p != c.end) return -1;
        *out = parsed;
        return 1;
    }

    for (;;) {
        char key[64];
        if (!cd_json_parse_string_(&c, key, sizeof key)) return -1;
        size_t klen = strlen(key);
        cd_json_skip_ws_(&c);
        if (c.p >= c.end || *c.p != ':') return -1;
        ++c.p;

        if (cd_ascii_ieq_span_(key, klen, "format")) {
            int fmt = 0;
            if (!cd_json_parse_int_(&c, &fmt) || fmt != 1) return -1;
            parsed.format = fmt;
        } else if (cd_ascii_ieq_span_(key, klen, "chaosIntensity")) {
            char val[32];
            if (!cd_json_parse_string_(&c, val, sizeof val)) return -1;
            if (strcmp(val, "standard") == 0) parsed.chaos_intensity = CD_CHAOS_STANDARD;
            else if (strcmp(val, "off") == 0) parsed.chaos_intensity = CD_CHAOS_OFF;
            else if (strcmp(val, "total-war") == 0) parsed.chaos_intensity = CD_CHAOS_TOTAL_WAR;
            else if (strcmp(val, "ultrakill") == 0) parsed.chaos_intensity = CD_CHAOS_ULTRAKILL;
            else if (strcmp(val, "clone-wars") == 0 || strcmp(val, "galactic-civil-war") == 0)
                parsed.chaos_intensity = CD_CHAOS_CLONE_WARS;
            else return -1;
        } else if (cd_ascii_ieq_span_(key, klen, "heavySeaf")) {
            char val[32];
            if (!cd_json_parse_string_(&c, val, sizeof val)) return -1;
            if (strcmp(val, "standard") == 0) parsed.heavy_seaf = CD_HEAVY_SEAF_STANDARD;
            else if (strcmp(val, "heavy") == 0) parsed.heavy_seaf = CD_HEAVY_SEAF_HEAVY;
            else if (strcmp(val, "constant") == 0) parsed.heavy_seaf = CD_HEAVY_SEAF_CONSTANT;
            else if (strcmp(val, "clone-wars") == 0 || strcmp(val, "galactic-civil-war") == 0)
                parsed.heavy_seaf = CD_HEAVY_SEAF_CLONE_WARS;
            else return -1;
        } else if (cd_ascii_ieq_span_(key, klen, "theaterPreset")) {
            if (!cd_json_parse_null_(&c)) {
                char val[32];
                if (!cd_json_parse_string_(&c, val, sizeof val)) return -1;
                if (strcmp(val, "standard") == 0) parsed.theater_preset = CD_THEATER_STANDARD;
                else if (strcmp(val, "level12-ultrakill") == 0 || strcmp(val, "ultrakill") == 0)
                    parsed.theater_preset = CD_THEATER_LEVEL12_ULTRAKILL;
                else if (strcmp(val, "clone-wars") == 0 || strcmp(val, "galactic-civil-war") == 0)
                    parsed.theater_preset = CD_THEATER_CLONE_WARS;
                else return -1;
            }
        } else if (cd_ascii_ieq_span_(key, klen, "activeMode")) {
            if (!cd_json_parse_null_(&c)) {
                char val[32];
                if (!cd_json_parse_string_(&c, val, sizeof val)) return -1;
                if (strcmp(val, "empire") == 0) parsed.active_mode = CD_MODE_EMPIRE;
                else if (strcmp(val, "clonedivers") == 0 || strcmp(val, "clones") == 0 || strcmp(val, "commandos") == 0)
                    parsed.active_mode = CD_MODE_CLONES;
                else if (strcmp(val, "regular") == 0) parsed.active_mode = CD_MODE_REGULAR;
                else if (strcmp(val, "auto") == 0) parsed.active_mode = CD_MODE_AUTO;
                else return -1;
            }
        } else if (cd_ascii_ieq_span_(key, klen, "directorMode")) {
            if (!cd_json_parse_null_(&c)) {
                char val[32];
                if (!cd_json_parse_string_(&c, val, sizeof val)) return -1;
                if (strcmp(val, "standard") == 0) parsed.director_mode = CD_DIRECTOR_STANDARD;
                else if (strcmp(val, "campaign-arc") == 0) parsed.director_mode = CD_DIRECTOR_CAMPAIGN_ARC;
                else if (strcmp(val, "adaptive-frontline") == 0) parsed.director_mode = CD_DIRECTOR_ADAPTIVE_FRONTLINE;
                else if (strcmp(val, "behind-enemy-lines") == 0) parsed.director_mode = CD_DIRECTOR_BEHIND_ENEMY_LINES;
                else return -1;
            }
        } else if (cd_ascii_ieq_span_(key, klen, "fasterCorpseCleanup")) {
            int b = 0;
            if (!cd_json_parse_bool_(&c, &b)) return -1;
            parsed.faster_corpse_cleanup = b;
        } else if (cd_ascii_ieq_span_(key, klen, "tacticalRadioComms") ||
                   cd_ascii_ieq_span_(key, klen, "tactical_radio_comms")) {
            if (!cd_json_parse_null_(&c)) {
                int b = 1;
                if (!cd_json_parse_bool_(&c, &b)) return -1;
                parsed.tactical_radio_comms = b;
                parsed.has_tactical_radio_comms = 1u;
            }
        } else if (cd_ascii_ieq_span_(key, klen, "tacticalRadioVolumePct") ||
                   cd_ascii_ieq_span_(key, klen, "tactical_radio_volume_pct")) {
            if (!cd_json_parse_null_(&c)) {
                int v = 0;
                if (!cd_json_parse_int_(&c, &v) || v < 25 || v > 150) return -1;
                parsed.tactical_radio_volume_pct = v;
                parsed.has_tactical_radio_volume_pct = 1u;
            }
        } else if (cd_ascii_ieq_span_(key, klen, "walkerHudOpacityPct") ||
                   cd_ascii_ieq_span_(key, klen, "walker_hud_opacity_pct")) {
            if (!cd_json_parse_null_(&c)) {
                int v = 0;
                if (!cd_json_parse_int_(&c, &v) || v < 15 || v > 100) return -1;
                parsed.walker_hud_opacity_pct = v;
                parsed.has_walker_hud_opacity_pct = 1u;
            }
        } else if (cd_ascii_ieq_span_(key, klen, "walkerStartFirstPerson") ||
                   cd_ascii_ieq_span_(key, klen, "walker_start_first_person")) {
            if (!cd_json_parse_null_(&c)) {
                int v = 0;
                if (cd_json_parse_bool_(&c, &v)) {
                    parsed.walker_start_first_person = v;
                    parsed.has_walker_start_first_person = 1u;
                } else if (cd_json_parse_int_(&c, &v) && (v == 0 || v == 1)) {
                    parsed.walker_start_first_person = v;
                    parsed.has_walker_start_first_person = 1u;
                } else {
                    return -1;
                }
            }
        } else if (cd_ascii_ieq_span_(key, klen, "walkerToggleVk") ||
                   cd_ascii_ieq_span_(key, klen, "walker_toggle_vk")) {
            if (!cd_json_parse_null_(&c)) {
                int v = 0;
                if (!cd_json_parse_int_(&c, &v) || !cd_is_valid_walker_toggle_vk(v)) return -1;
                parsed.walker_toggle_vk = v;
                parsed.has_walker_toggle_vk = 1u;
            }
        } else if (cd_ascii_ieq_span_(key, klen, "corpseDelaySeconds")) {
            if (!cd_json_parse_opt_bounded_int_(&c, 0, 120, &parsed.corpse_delay_seconds)) return -1;
        } else if (cd_ascii_ieq_span_(key, klen, "corpseTurboReaper")) {
            if (!cd_json_parse_null_(&c)) {
                int b = 0;
                if (!cd_json_parse_bool_(&c, &b)) return -1;
                explicit_turbo = b;
            }
        } else if (cd_ascii_ieq_span_(key, klen, "targetActiveUnits")) {
            if (!cd_json_parse_opt_bounded_int_(&c, 12, 8000, &parsed.target_active_units)) return -1;
        } else if (cd_ascii_ieq_span_(key, klen, "virtualTheaterBudget")) {
            if (!cd_json_parse_opt_bounded_int_(&c, 12, 20000, &parsed.virtual_theater_budget)) return -1;
        } else if (cd_ascii_ieq_span_(key, klen, "spawnRadiusMinM")) {
            if (!cd_json_parse_opt_bounded_int_(&c, 28, 400, &parsed.spawn_radius_min_m)) return -1;
        } else if (cd_ascii_ieq_span_(key, klen, "spawnRadiusMaxM")) {
            if (!cd_json_parse_opt_bounded_int_(&c, 45, 950, &parsed.spawn_radius_max_m)) return -1;
        } else if (cd_ascii_ieq_span_(key, klen, "seafWaveCeiling")) {
            if (!cd_json_parse_opt_bounded_int_(&c, 6, 600, &parsed.seaf_wave_ceiling)) return -1;
        } else if (cd_ascii_ieq_span_(key, klen, "mapRadiusPermille")) {
            if (!cd_json_parse_opt_bounded_int_(&c, 380, 950, &parsed.map_radius_permille)) return -1;
        } else {
            if (!cd_json_skip_value_(&c, 1)) return -1;
        }

        cd_json_skip_ws_(&c);
        if (c.p >= c.end) return -1;
        if (*c.p == '}') {
            ++c.p;
            break;
        }
        if (*c.p != ',') return -1;
        ++c.p;
    }

    cd_json_skip_ws_(&c);
    if (c.p != c.end) return -1;

    if (parsed.spawn_radius_min_m > 0 && parsed.spawn_radius_max_m > 0 &&
        parsed.spawn_radius_min_m > parsed.spawn_radius_max_m) {
        return -1;
    }

    if (explicit_turbo >= 0) {
        parsed.corpse_turbo_reaper = explicit_turbo;
    }

    /* Legacy v2.2.0-v2.3.5 HostMutatorConfig.BuildOptions hardcoded
     * "corpseDelaySeconds": 0 and "corpseTurboReaper": true on every Clone Wars /
     * Level 12 ULTRAKILL write. Normalize that exact stale signature back to
     * natural theater decay (-1) with turbo disabled (0) so existing installs
     * automatically upgrade to natural 20.0s corpse persistence. */
    if (cd_host_options_is_ultrakill(&parsed) &&
        parsed.corpse_delay_seconds == 0 &&
        explicit_turbo == 1) {
        parsed.corpse_delay_seconds = -1;
        parsed.corpse_turbo_reaper = 0;
    }

    *out = parsed;
    return 1;
}

static inline int cd_load_host_options_file(const char* utf8_path, CdHostOptions* out)
{
    if (!out) return -1;
    *out = cd_host_options_defaults();
    if (!utf8_path || !utf8_path[0]) return -1;

    wchar_t wpath[CD_HOST_OPTIONS_MAX_PATH];
    int wn = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8_path, -1, wpath, CD_HOST_OPTIONS_MAX_PATH);
    if (wn <= 0 || wn >= (int)CD_HOST_OPTIONS_MAX_PATH) return -1;

    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!GetFileAttributesExW(wpath, GetFileExInfoStandard, &fad)) {
        DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) return 0;
        return -1;
    }
    if ((fad.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 ||
        (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return -1;
    }

    HANDLE h = CreateFileW(
        wpath,
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT,
        NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) return 0;
        return -1;
    }

    BY_HANDLE_FILE_INFORMATION bhfi;
    if (!GetFileInformationByHandle(h, &bhfi) ||
        (bhfi.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 ||
        (bhfi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
        bhfi.nFileSizeHigh != 0 ||
        bhfi.nFileSizeLow == 0 ||
        bhfi.nFileSizeLow > CD_HOST_OPTIONS_MAX_BYTES) {
        CloseHandle(h);
        return -1;
    }

    DWORD want = bhfi.nFileSizeLow;
    HANDLE heap = GetProcessHeap();
    char* buf = heap ? (char*)HeapAlloc(heap, 0, (SIZE_T)want + 1u) : NULL;
    if (!buf) {
        CloseHandle(h);
        return -1;
    }
    DWORD got = 0;
    BOOL ok = ReadFile(h, buf, want, &got, NULL);
    CloseHandle(h);
    if (!ok || got != want) {
        HeapFree(heap, 0, buf);
        return -1;
    }
    buf[got] = '\0';

    CdHostOptions parsed;
    int parse_rc = cd_parse_host_options_json(buf, (size_t)got, &parsed);
    HeapFree(heap, 0, buf);
    if (parse_rc != 1) {
        return -1;
    }
    parsed.mtime_100ns = ((uint64_t)bhfi.ftLastWriteTime.dwHighDateTime << 32) |
                         (uint64_t)bhfi.ftLastWriteTime.dwLowDateTime;
    parsed.file_size_bytes = bhfi.nFileSizeLow;
    parsed.loaded_from_file = 1;
    *out = parsed;
    return 1;
}

static inline int cd_load_host_options_from_mod_folder(const char* mod_folder, CdHostOptions* out)
{
    if (!out) return -1;
    *out = cd_host_options_defaults();
    char path[CD_HOST_OPTIONS_MAX_PATH];
    if (!cd_resolve_host_options_path(mod_folder, path, sizeof path)) return -1;
    return cd_load_host_options_file(path, out);
}

static inline int cd_is_sw_overhaul_pack_id_(const char* s)
{
    if (!s) return 0;
    return strncmp(s, "pack.ef3458f5-f409-4f24-8933-", 29u) == 0 ||
           strncmp(s, "pack.b7b312b3-d764-4c7e-a287-", 29u) == 0 ||
           strncmp(s, "pack.e9f12495-", 14u) == 0;
}

static inline int cd_parse_sw_pack_array_(CdJsonCursor_* c, char out_ids[32][80], size_t* out_count)
{
    *out_count = 0u;
    if (cd_json_parse_null_(c)) return 1;
    cd_json_skip_ws_(c);
    if (c->p >= c->end || *c->p != '[') return 0;
    ++c->p;
    cd_json_skip_ws_(c);
    if (c->p < c->end && *c->p == ']') { ++c->p; return 1; }
    for (;;) {
        char item[160];
        if (!cd_json_parse_string_(c, item, sizeof item)) return 0;
        if (cd_is_sw_overhaul_pack_id_(item)) {
            if (*out_count >= 32u || strlen(item) >= 80u) return 0;
            memcpy(out_ids[*out_count], item, strlen(item) + 1u);
            ++(*out_count);
        }
        cd_json_skip_ws_(c);
        if (c->p >= c->end) return 0;
        if (*c->p == ']') { ++c->p; return 1; }
        if (*c->p != ',') return 0;
        ++c->p;
    }
}

/* Parses <installRoot>\mods\hellforge-mods.json to determine which Star Wars overhaul pack
 * is enabled in the active mod order (1 = resolved Empire/Clones/Regular, 0 = order omitted
 * or ambiguous, -1 = malformed JSON). */
static inline int cd_parse_hellforge_mods_mode(const char* text, size_t len, CdActiveMode* out)
{
    if (out) *out = CD_MODE_AUTO;
    if (!text || !out || len == 0 || len > CD_HELLFORGE_MODS_MAX_BYTES) return -1;

    const unsigned char* u = (const unsigned char*)text;
    size_t offset = 0;
    if (len >= 3u && u[0] == 0xEFu && u[1] == 0xBBu && u[2] == 0xBFu) {
        offset = 3u;
    }

    CdJsonCursor_ c;
    c.p = text + offset;
    c.end = text + len;

    cd_json_skip_ws_(&c);
    if (c.p >= c.end || *c.p != '{') return -1;
    ++c.p;

    char disabled_sw[32][80];
    char order_sw[32][80];
    size_t disabled_count = 0u;
    size_t order_count = 0u;
    int saw_order = 0;

    cd_json_skip_ws_(&c);
    if (c.p < c.end && *c.p == '}') {
        ++c.p;
        cd_json_skip_ws_(&c);
        return (c.p == c.end) ? 0 : -1;
    }

    for (;;) {
        char key[64];
        if (!cd_json_parse_string_(&c, key, sizeof key)) return -1;
        size_t klen = strlen(key);
        cd_json_skip_ws_(&c);
        if (c.p >= c.end || *c.p != ':') return -1;
        ++c.p;

        if (cd_ascii_ieq_span_(key, klen, "disabled")) {
            if (!cd_parse_sw_pack_array_(&c, disabled_sw, &disabled_count)) return -1;
        } else if (cd_ascii_ieq_span_(key, klen, "order")) {
            saw_order = 1;
            if (!cd_parse_sw_pack_array_(&c, order_sw, &order_count)) return -1;
        } else {
            if (!cd_json_skip_value_(&c, 1)) return -1;
        }

        cd_json_skip_ws_(&c);
        if (c.p >= c.end) return -1;
        if (*c.p == '}') {
            ++c.p;
            break;
        }
        if (*c.p != ',') return -1;
        ++c.p;
    }

    cd_json_skip_ws_(&c);
    if (c.p != c.end) return -1;
    if (!saw_order) return 0;

    int has_empire = 0;
    int has_clones = 0;
    for (size_t i = 0; i < order_count; ++i) {
        int is_disabled = 0;
        for (size_t d = 0; d < disabled_count; ++d) {
            if (strcmp(order_sw[i], disabled_sw[d]) == 0) {
                is_disabled = 1;
                break;
            }
        }
        if (is_disabled) continue;
        if (strncmp(order_sw[i], "pack.ef3458f5-f409-4f24-8933-", 29u) == 0) has_empire = 1;
        else if (strncmp(order_sw[i], "pack.b7b312b3-d764-4c7e-a287-", 29u) == 0 ||
                 strncmp(order_sw[i], "pack.e9f12495-", 14u) == 0) has_clones = 1;
    }

    if (has_empire && !has_clones) { *out = CD_MODE_EMPIRE; return 1; }
    if (has_clones && !has_empire) { *out = CD_MODE_CLONES; return 1; }
    if (!has_empire && !has_clones) { *out = CD_MODE_REGULAR; return 1; }
    return 0;
}

static inline int cd_detect_hellforge_mods_mode_file(const char* utf8_path, uint64_t* mtime_out, CdActiveMode* out)
{
    if (mtime_out) *mtime_out = 0ULL;
    if (out) *out = CD_MODE_AUTO;
    if (!utf8_path || !utf8_path[0] || !out) return -1;

    wchar_t wpath[CD_HOST_OPTIONS_MAX_PATH];
    int wn = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8_path, -1, wpath, CD_HOST_OPTIONS_MAX_PATH);
    if (wn <= 0 || wn >= (int)CD_HOST_OPTIONS_MAX_PATH) return -1;

    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!GetFileAttributesExW(wpath, GetFileExInfoStandard, &fad)) {
        DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) return 0;
        return -1;
    }
    if ((fad.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 ||
        (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return -1;
    }

    HANDLE h = CreateFileW(
        wpath,
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT,
        NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) return 0;
        return -1;
    }

    BY_HANDLE_FILE_INFORMATION bhfi;
    if (!GetFileInformationByHandle(h, &bhfi) ||
        (bhfi.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 ||
        (bhfi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
        bhfi.nFileSizeHigh != 0 ||
        bhfi.nFileSizeLow == 0 ||
        bhfi.nFileSizeLow > CD_HELLFORGE_MODS_MAX_BYTES) {
        CloseHandle(h);
        return -1;
    }

    DWORD want = bhfi.nFileSizeLow;
    HANDLE heap = GetProcessHeap();
    char* buf = heap ? (char*)HeapAlloc(heap, 0, (SIZE_T)want + 1u) : NULL;
    if (!buf) {
        CloseHandle(h);
        return -1;
    }
    DWORD got = 0;
    BOOL ok = ReadFile(h, buf, want, &got, NULL);
    CloseHandle(h);
    if (!ok || got != want) {
        HeapFree(heap, 0, buf);
        return -1;
    }
    buf[got] = '\0';

    CdActiveMode detected = CD_MODE_AUTO;
    int rc = cd_parse_hellforge_mods_mode(buf, (size_t)got, &detected);
    HeapFree(heap, 0, buf);
    if (rc < 0) return -1;

    if (mtime_out) {
        *mtime_out = ((uint64_t)bhfi.ftLastWriteTime.dwHighDateTime << 32) |
                     (uint64_t)bhfi.ftLastWriteTime.dwLowDateTime;
    }
    *out = detected;
    return rc;
}

/* ---- Dynamic Galactic Battle Director (Campaign Arc, Adaptive Frontline, Behind Enemy Lines) ---- */

#define CD_HOST_OPTIONS_POLL_S 2.0f

typedef enum CdCampaignPhase {
    CD_ARC_RECON_BEACHHEAD      = 0,
    CD_ARC_COUNTER_ATTACK_SURGE = 1,
    CD_ARC_EXTRACTION_CLIMAX    = 2
} CdCampaignPhase;

typedef struct CdOperationMomentum {
    int score;                /* -3..+3 across consecutive missions in session */
    unsigned missions_played; /* completed ground missions in session */
    unsigned mission_deaths;  /* squad deaths observed in active mission */
    int mission_landed;       /* 1 once host/squad landed on mission ground */
    int mission_extraction;   /* 1 once extraction beacon/Pelican active */
    int mission_wiped;        /* 1 if all living players fell after landing */
    int prev_living_players;  /* frame-to-frame player count delta detector */
    double mission_elapsed_s; /* active ground combat duration */
} CdOperationMomentum;

typedef struct CdAdaptiveFrontline {
    float frame_dt_ema_s;     /* smoothed frame time EMA (0.016f = ~62.5 FPS) */
    float max_spread_m;       /* max 2D distance across living squadmates */
    int living_players;
} CdAdaptiveFrontline;

static inline const char* cd_campaign_phase_name(CdCampaignPhase p)
{
    switch (p) {
        case CD_ARC_COUNTER_ATTACK_SURGE: return "counter-attack-surge";
        case CD_ARC_EXTRACTION_CLIMAX:    return "extraction-climax";
        default:                          return "recon-beachhead";
    }
}

static inline CdCampaignPhase cd_resolve_campaign_phase(double mission_age_s, int extraction_active, int* out_in_lull)
{
    if (out_in_lull) *out_in_lull = 0;
    if (extraction_active || (isfinite(mission_age_s) && mission_age_s >= 720.0)) {
        return CD_ARC_EXTRACTION_CLIMAX;
    }
    if (!isfinite(mission_age_s) || mission_age_s < 150.0) {
        return CD_ARC_RECON_BEACHHEAD;
    }
    if (out_in_lull) {
        double cycle = fmod(mission_age_s - 150.0, 110.0);
        *out_in_lull = (cycle >= 75.0) ? 1 : 0;
    }
    return CD_ARC_COUNTER_ATTACK_SURGE;
}

static inline void cd_operation_momentum_reset_session(CdOperationMomentum* m)
{
    if (!m) return;
    memset(m, 0, sizeof *m);
}

static inline void cd_operation_momentum_observe_tick(CdOperationMomentum* m, int living_players,
                                                      int extraction_active, double dt)
{
    if (!m) return;
    if (living_players < 0) living_players = 0;
    if (extraction_active) m->mission_extraction = 1;
    if (living_players > 0) {
        if (!m->mission_landed) {
            m->mission_landed = 1;
            m->prev_living_players = living_players;
        } else if (living_players < m->prev_living_players) {
            m->mission_deaths += (unsigned)(m->prev_living_players - living_players);
        }
        m->prev_living_players = living_players;
        if (isfinite(dt) && dt > 0.0 && dt <= 5.0) {
            m->mission_elapsed_s += dt;
        }
    } else if (m->mission_landed) {
        if (m->prev_living_players > 0) {
            m->mission_deaths += (unsigned)m->prev_living_players;
            m->prev_living_players = 0;
        }
        if (!m->mission_extraction) {
            m->mission_wiped = 1;
        }
    }
}

static inline int cd_operation_momentum_complete_mission(CdOperationMomentum* m)
{
    if (!m) return 0;
    int qualified = m->mission_landed &&
                    (m->mission_elapsed_s >= 20.0 || m->mission_extraction || m->mission_wiped);
    if (qualified) {
        ++m->missions_played;
        if (m->mission_wiped || m->mission_deaths >= 5u) {
            if (m->score > -3) --m->score;
        } else if ((m->mission_extraction && m->mission_deaths <= 2u) ||
                   (m->mission_elapsed_s >= 180.0 && m->mission_deaths <= 1u)) {
            if (m->score < 3) ++m->score;
        }
    }
    m->mission_deaths = 0u;
    m->mission_landed = 0;
    m->mission_extraction = 0;
    m->mission_wiped = 0;
    m->prev_living_players = 0;
    m->mission_elapsed_s = 0.0;
    return m->score;
}

static inline void cd_adaptive_frontline_init(CdAdaptiveFrontline* a)
{
    if (!a) return;
    a->frame_dt_ema_s = 0.016f;
    a->max_spread_m = 0.0f;
    a->living_players = 1;
}

static inline void cd_adaptive_frontline_update(CdAdaptiveFrontline* a, float dt,
                                                const float (*players)[3], int living)
{
    if (!a) return;
    if (isfinite(dt) && dt >= 0.001f && dt <= 0.25f) {
        if (a->frame_dt_ema_s <= 0.0f || !isfinite(a->frame_dt_ema_s)) a->frame_dt_ema_s = 0.016f;
        a->frame_dt_ema_s += 0.08f * (dt - a->frame_dt_ema_s);
    }
    a->living_players = (living > 0) ? living : 0;
    float max_d2 = 0.0f;
    if (players && living >= 2) {
        int count = (living > 4) ? 4 : living;
        for (int i = 0; i < count; ++i) {
            for (int j = i + 1; j < count; ++j) {
                float dx = players[i][0] - players[j][0];
                float dy = players[i][1] - players[j][1];
                float d2 = dx * dx + dy * dy;
                if (isfinite(d2) && d2 > max_d2) max_d2 = d2;
            }
        }
    }
    a->max_spread_m = (max_d2 > 0.0f) ? sqrtf(max_d2) : 0.0f;
}

static inline int cd_adaptive_is_player_isolated(const float pos[3], const float (*players)[3],
                                                 int living, float ally_radius_m)
{
    if (!pos || !players || living < 2) return 0;
    int count = (living > 4) ? 4 : living;
    float r2 = ally_radius_m * ally_radius_m;
    int nearby = 0;
    for (int i = 0; i < count; ++i) {
        float dx = players[i][0] - pos[0];
        float dy = players[i][1] - pos[1];
        float d2 = dx * dx + dy * dy;
        if (isfinite(d2) && d2 <= r2) ++nearby;
    }
    return (nearby <= 1) ? 1 : 0;
}

static inline float cd_adaptive_perf_scale(float frame_dt_ema_s)
{
    if (!isfinite(frame_dt_ema_s) || frame_dt_ema_s <= 0.018f) return 1.00f;
    if (frame_dt_ema_s >= 0.034f) return 0.45f;
    float t = (frame_dt_ema_s - 0.018f) / (0.034f - 0.018f);
    return 1.00f - t * 0.55f;
}

static inline int cd_clamp_int_(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline int cd_director_scale_cooldown(CdDirectorMode mode, int base_cd,
                                             CdCampaignPhase phase, int in_lull, int momentum_score,
                                             const CdAdaptiveFrontline* af)
{
    if (mode == CD_DIRECTOR_STANDARD || base_cd <= 0) return base_cd;
    int cd = base_cd;
    if (mode == CD_DIRECTOR_CAMPAIGN_ARC) {
        if (phase == CD_ARC_RECON_BEACHHEAD) cd = (base_cd * 125 + 50) / 100;
        else if (phase == CD_ARC_EXTRACTION_CLIMAX) cd = (base_cd * 65 + 50) / 100;
        else cd = (base_cd * (in_lull ? 115 : 75) + 50) / 100;
        if (momentum_score < 0) {
            cd = (cd * (100 + 7 * momentum_score) + 50) / 100;
        } else if (momentum_score > 0 && phase == CD_ARC_RECON_BEACHHEAD) {
            cd += momentum_score;
        }
    } else if (mode == CD_DIRECTOR_ADAPTIVE_FRONTLINE && af) {
        if (af->frame_dt_ema_s > 0.026f) {
            float stretch = 1.0f + (af->frame_dt_ema_s - 0.026f) * 25.0f;
            if (stretch > 1.35f) stretch = 1.35f;
            cd = (int)((float)base_cd * stretch + 0.5f);
        } else if (af->frame_dt_ema_s <= 0.018f && af->living_players >= 2 && af->max_spread_m <= 65.0f) {
            cd = (base_cd * 90 + 50) / 100;
        }
    } else if (mode == CD_DIRECTOR_BEHIND_ENEMY_LINES) {
        cd = (base_cd * 85 + 50) / 100;
    }
    return cd_clamp_int_(cd, 6, 900);
}

static inline int cd_director_scale_virtual_budget(CdDirectorMode mode, int base_virtual,
                                                   CdCampaignPhase phase, int in_lull,
                                                   const CdAdaptiveFrontline* af)
{
    if (mode == CD_DIRECTOR_STANDARD || base_virtual <= 0) return base_virtual;
    int out = base_virtual;
    if (mode == CD_DIRECTOR_CAMPAIGN_ARC) {
        int pct = (phase == CD_ARC_RECON_BEACHHEAD) ? 78 :
                  (phase == CD_ARC_EXTRACTION_CLIMAX) ? 115 :
                  (in_lull ? 88 : 108);
        out = (base_virtual * pct + 50) / 100;
    } else if (mode == CD_DIRECTOR_ADAPTIVE_FRONTLINE) {
        float ps = af ? cd_adaptive_perf_scale(af->frame_dt_ema_s) : 1.0f;
        out = (int)((float)base_virtual * ps + 0.5f);
    } else if (mode == CD_DIRECTOR_BEHIND_ENEMY_LINES) {
        out = (base_virtual * 55 + 50) / 100;
    }
    return cd_clamp_int_(out, 0, 2150);
}

static inline int cd_director_scale_real_ai_cap(CdDirectorMode mode, int base_real_cap,
                                                CdCampaignPhase phase, int in_lull, int momentum_score,
                                                const CdAdaptiveFrontline* af)
{
    if (mode == CD_DIRECTOR_STANDARD || base_real_cap <= 0) return base_real_cap;
    int out = base_real_cap;
    if (mode == CD_DIRECTOR_CAMPAIGN_ARC) {
        int pct = (phase == CD_ARC_RECON_BEACHHEAD) ? 80 :
                  (phase == CD_ARC_EXTRACTION_CLIMAX) ? 105 :
                  (in_lull ? 88 : 100);
        if (momentum_score < 0) pct += (-momentum_score) * 4;
        out = (base_real_cap * pct + 50) / 100;
    } else if (mode == CD_DIRECTOR_ADAPTIVE_FRONTLINE && af) {
        if (af->frame_dt_ema_s > 0.024f) {
            float trim = 1.0f - (af->frame_dt_ema_s - 0.024f) * 18.0f;
            if (trim < 0.76f) trim = 0.76f;
            out = (int)((float)base_real_cap * trim + 0.5f);
        }
    } else if (mode == CD_DIRECTOR_BEHIND_ENEMY_LINES) {
        out = (base_real_cap * 80 + 50) / 100;
    }
    return cd_clamp_int_(out, 200, 560);
}

static inline void cd_director_scale_spawn_ring(CdDirectorMode mode, float* io_min_r, float* io_max_r,
                                                CdCampaignPhase phase, int momentum_score,
                                                const CdAdaptiveFrontline* af, int target_isolated)
{
    if (mode == CD_DIRECTOR_STANDARD || !io_min_r || !io_max_r) return;
    float min_r = *io_min_r;
    float max_r = *io_max_r;
    if (mode == CD_DIRECTOR_CAMPAIGN_ARC) {
        if (phase == CD_ARC_RECON_BEACHHEAD) {
            min_r *= 1.12f;
            max_r *= 1.15f;
        } else if (phase == CD_ARC_EXTRACTION_CLIMAX) {
            min_r *= 0.85f;
            max_r *= 0.82f;
        }
        if (momentum_score < 0) {
            float enc = 1.0f + 0.06f * (float)momentum_score;
            min_r *= enc;
            max_r *= enc;
        }
    } else if (mode == CD_DIRECTOR_ADAPTIVE_FRONTLINE) {
        if (target_isolated || (af && af->max_spread_m > 110.0f)) {
            min_r *= 1.20f;
            max_r *= 1.25f;
            if (target_isolated && min_r < 72.0f) min_r = 72.0f;
        } else if (af && af->living_players >= 2 && af->max_spread_m <= 65.0f) {
            min_r *= 0.92f;
            max_r *= 0.92f;
        }
    } else if (mode == CD_DIRECTOR_BEHIND_ENEMY_LINES) {
        min_r = (min_r > 40.0f) ? (min_r * 0.72f) : min_r;
        max_r *= 0.68f;
        if (max_r > 195.0f) max_r = 195.0f;
    }
    if (min_r < 36.0f) min_r = 36.0f;
    if (min_r > 320.0f) min_r = 320.0f;
    if (max_r < min_r + 18.0f) max_r = min_r + 18.0f;
    if (max_r > 900.0f) max_r = 900.0f;
    *io_min_r = min_r;
    *io_max_r = max_r;
}

static inline int cd_director_scale_wave_batch(CdDirectorMode mode, int base_sq,
                                               CdCampaignPhase phase, int in_lull, int momentum_score,
                                               const CdAdaptiveFrontline* af, int target_isolated)
{
    if (mode == CD_DIRECTOR_STANDARD || base_sq <= 1) return base_sq;
    int sq = base_sq;
    if (mode == CD_DIRECTOR_CAMPAIGN_ARC) {
        int pct = (phase == CD_ARC_RECON_BEACHHEAD) ? 75 :
                  (phase == CD_ARC_EXTRACTION_CLIMAX) ? 125 :
                  (in_lull ? 80 : 120);
        sq = (base_sq * pct + 50) / 100;
        if (momentum_score < 0) sq += (-momentum_score);
    } else if (mode == CD_DIRECTOR_ADAPTIVE_FRONTLINE) {
        if (target_isolated) {
            sq = (base_sq * 55 + 50) / 100;
        } else if (af && af->frame_dt_ema_s > 0.028f) {
            sq = (base_sq * 75 + 50) / 100;
        }
    } else if (mode == CD_DIRECTOR_BEHIND_ENEMY_LINES) {
        sq = (base_sq * 75 + 50) / 100;
    }
    return cd_clamp_int_(sq, 2, 32);
}

static inline void cd_director_apply_seaf_policy(
    CdDirectorMode mode,
    CdCampaignPhase phase,
    int in_lull,
    int momentum_score,
    const CdAdaptiveFrontline* af,
    int* io_constant,
    int* io_squads,
    int* io_interval_ms,
    int* io_extra_squads,
    int* io_ceiling,
    uint64_t* io_grace_ms,
    int* out_suppress_native_1401)
{
    if (out_suppress_native_1401) *out_suppress_native_1401 = 0;
    if (mode == CD_DIRECTOR_STANDARD) return;

    if (mode == CD_DIRECTOR_BEHIND_ENEMY_LINES) {
        if (io_constant) *io_constant = 0;
        if (io_extra_squads) *io_extra_squads = 0;
        if (out_suppress_native_1401) *out_suppress_native_1401 = 1;
        if (io_ceiling) {
            int req = *io_ceiling;
            *io_ceiling = (req >= 6 && req <= 16) ? req : 8;
        }
        return;
    }

    if (mode == CD_DIRECTOR_CAMPAIGN_ARC) {
        if (io_constant) *io_constant = 1;
        if (io_extra_squads) *io_extra_squads = 0;
        if (out_suppress_native_1401) *out_suppress_native_1401 = 1;
        int sq = io_squads ? *io_squads : 1;
        int iv = io_interval_ms ? *io_interval_ms : 60000;
        int ceil = io_ceiling ? *io_ceiling : 24;
        if (phase == CD_ARC_RECON_BEACHHEAD) {
            sq = sq > 1 ? sq - 1 : 1;
            iv = (iv * 105) / 100;
            ceil = (ceil * 85) / 100;
        } else if (phase == CD_ARC_EXTRACTION_CLIMAX) {
            sq = cd_clamp_int_(sq + 1, 2, 3);
            iv = (iv * 68) / 100;
            ceil += 16;
        } else {
            if (!in_lull) {
                sq = cd_clamp_int_(sq + 1, 2, 3);
                iv = (iv * 75) / 100;
                ceil += 12;
            } else {
                iv = (iv * 115) / 100;
            }
        }
        if (momentum_score > 0) {
            ceil += 6 * momentum_score;
            iv = (iv * (100 - 8 * momentum_score)) / 100;
            if (io_grace_ms) {
                uint64_t cut = (uint64_t)momentum_score * 1500ULL;
                *io_grace_ms = (*io_grace_ms > 3500ULL + cut) ? (*io_grace_ms - cut) : 3500ULL;
            }
        } else if (momentum_score < 0) {
            ceil += 5 * momentum_score;
            iv = (iv * (100 - 8 * momentum_score)) / 100;
            if (io_grace_ms) {
                *io_grace_ms += (uint64_t)(-momentum_score) * 2500ULL;
            }
        }
        if (io_squads) *io_squads = cd_clamp_int_(sq, 1, 3);
        if (io_interval_ms) *io_interval_ms = cd_clamp_int_(iv, 12000, 900000);
        if (io_ceiling) *io_ceiling = cd_clamp_int_(ceil, 12, 96);
        return;
    }

    if (mode == CD_DIRECTOR_ADAPTIVE_FRONTLINE && af) {
        float ps = cd_adaptive_perf_scale(af->frame_dt_ema_s);
        int ceil = io_ceiling ? *io_ceiling : 24;
        int iv = io_interval_ms ? *io_interval_ms : 60000;
        ceil = (int)((float)ceil * ps + 0.5f);
        if (af->frame_dt_ema_s <= 0.018f && af->living_players >= 2 && af->max_spread_m <= 65.0f) {
            ceil += 6;
            iv = (iv * 88) / 100;
        } else if (af->max_spread_m > 130.0f || af->frame_dt_ema_s > 0.026f) {
            iv = (iv * 118) / 100;
        }
        if (io_ceiling) *io_ceiling = cd_clamp_int_(ceil, 12, 96);
        if (io_interval_ms) *io_interval_ms = cd_clamp_int_(iv, 12000, 900000);
    }
}

#ifdef __cplusplus
}
#endif

#endif /* CLONEDIVERS_HOST_OPTIONS_H */

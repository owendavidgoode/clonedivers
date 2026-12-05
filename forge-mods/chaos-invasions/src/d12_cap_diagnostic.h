/* Isolated read-only observer. Include AFTER d12_native_slot.h and SDK16.
 * No hook, writer, cap-sync, grant, or persistent entry pointer. Caller owns
 * game-thread invocation and supplies monotonic seconds. Not release acceptance. */
#ifndef CD_D12_CAP_DIAGNOSTIC_H
#define CD_D12_CAP_DIAGNOSTIC_H
#define CD_CAP_BOUND_COUNT 14u
_Static_assert(sizeof(kD12DifficultyBounds)/sizeof(kD12DifficultyBounds[0])==CD_CAP_BOUND_COUNT,"Reviewed bound count changed");
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>
typedef struct CdCapEntryObservation {
    int found, type_read, value_read;
    uint32_t type, value;
} CdCapEntryObservation;
typedef struct CdCapObservation {
    int installed, cached, cfg_read, menu_read;
    uint32_t menu;
    uintptr_t cfg, online_entries, default_entries;
    int online_table_read, default_table_read;
    CdCapEntryObservation online, defaults;
    int selected, selected_valid, getter_available;
    uint32_t selected_value, getter_value;
    int max_code_read, max_prefix_match;
    uint32_t max_immediate;
    uint32_t bounds_read_mask, bounds_prefix_mask, bounds_12_mask, bounds_11_mask;
    uint32_t bounds_unknown_mask, bounds_other_mask, bounds_code_bytes;
    uint32_t bound_values[CD_CAP_BOUND_COUNT];
} CdCapObservation;
typedef struct CdCapDiagnostic {
    int started, sampled, logged;
    double start, last_sample, last_log;
    unsigned lines, change_lines;
    CdCapObservation previous;
} CdCapDiagnostic;
static inline CdCapEntryObservation CdCapReadEntry(const HfApi* api, uintptr_t table, uint32_t key)
{
    CdCapEntryObservation out = {0};
    uintptr_t entry = D12FindConfigOverrideEntry(api, table, key);
    if (!entry) return out;
    out.found = 1;
    out.type_read = api->read(entry + 0x14u, &out.type, sizeof(out.type)) == 0;
    out.value_read = api->read(entry + 0x18u, &out.value, sizeof(out.value)) == 0;
    return out;
}
static inline CdCapObservation CdCapObserve(const HfApi* api, HfMod* mod, uintptr_t game, int installed, int cached)
{
    CdCapObservation out = {0};
    out.installed = installed; out.cached = cached; (void)mod;
    out.bounds_unknown_mask = (1u << CD_CAP_BOUND_COUNT) - 1u;
    if (!api || !api->read || !game) return out;
    uintptr_t ui = 0;
    if (api->read(game + D12_UI_RVA, &ui, sizeof(ui)) == 0 && ui)
        out.menu_read = api->read(ui + 0x4294u, &out.menu, sizeof(out.menu)) == 0;
    out.cfg_read = api->read(game + D12_CONFIG_RVA, &out.cfg, sizeof(out.cfg)) == 0;
    if (out.cfg_read && out.cfg) {
        uint32_t m = 0x5BD1E995u, k = 0xFAABBEA9u * m;
        uint32_t key = ((k ^ (k >> 24)) * m) ^ (0xAF218CACu * m);
        out.online_table_read = api->read(out.cfg + 0x12078u, &out.online_entries, sizeof(uintptr_t)) == 0;
        out.default_table_read = api->read(out.cfg + 0xC050u, &out.default_entries, sizeof(uintptr_t)) == 0;
        out.online = CdCapReadEntry(api, out.cfg + 0x12078u, key);
        out.defaults = CdCapReadEntry(api, out.cfg + 0xC050u, key);
        out.selected = out.online.found ? 1 : out.defaults.found ? 2 : 0;
        CdCapEntryObservation chosen = out.selected == 1 ? out.online : out.defaults;
        out.selected_valid = out.selected && chosen.type_read && chosen.value_read && chosen.type == 6u;
        if (out.selected_valid) out.selected_value = chosen.value;
    }
    /* Every address/width/prefix comes ONLY from the existing reviewed table.
     * At most14*(2+4)=84 read_code bytes; actual authored table totals50. */
    const uint32_t all = (1u << CD_CAP_BOUND_COUNT) - 1u;
    if (api->size >= offsetof(HfApi, read_code) + sizeof(api->read_code) && api->read_code) {
        for (uint32_t i = 0; i < CD_CAP_BOUND_COUNT; ++i) {
            const D12BoundSite* site = &kD12DifficultyBounds[i];
            if ((site->width != 1u && site->width != 4u) || site->imm_at < 1u || site->imm_at > sizeof(site->prefix)) continue;
            size_t length = (size_t)site->imm_at + site->width;
            if (length > 6u || out.bounds_code_bytes + length > 84u) continue;
            uint8_t bytes[6] = {0};
            out.bounds_code_bytes += (uint32_t)length;
            if (api->read_code(game + site->rva, bytes, length) != 0) continue;
            out.bounds_read_mask |= 1u << i;
            if (memcmp(bytes, site->prefix, site->imm_at) != 0) continue;
            out.bounds_prefix_mask |= 1u << i;
            memcpy(&out.bound_values[i], bytes + site->imm_at, site->width);
            if (out.bound_values[i] == 12u) out.bounds_12_mask |= 1u << i;
            else if (out.bound_values[i] == 11u) out.bounds_11_mask |= 1u << i;
            else out.bounds_other_mask |= 1u << i;
        }
    }
    out.bounds_unknown_mask = all & ~out.bounds_prefix_mask;
    out.max_code_read = (out.bounds_read_mask & 1u) != 0;
    out.max_prefix_match = (out.bounds_prefix_mask & 1u) != 0;
    out.max_immediate = out.bound_values[0];
    /* This successor performs NO function resolution/getter calls. Legacy
     * getter fields remain explicit unknown for parser compatibility. */
    return out;
}
static inline int CdCapDiagnosticTick(CdCapDiagnostic* st, const HfApi* api, HfMod* mod,
                                     uintptr_t game, int installed, int cached, double now)
{
    if (!st || !api || !api->log || !isfinite(now)) return 0;
    if (!st->started) { st->started = 1; st->start = now; }
    if (now < st->start || now - st->start > 1800.0 || st->lines >= 120u ||
        (st->sampled && now - st->last_sample < 1.0)) return 0;
    CdCapObservation cur = CdCapObserve(api, mod, game, installed, cached);
    int initial = !st->sampled;
    int cfg_changed = !initial && cur.cfg != st->previous.cfg;
    int online_changed = !initial && cur.online_entries != st->previous.online_entries;
    int default_changed = !initial && cur.default_entries != st->previous.default_entries;
    int changed = initial || cfg_changed || online_changed || default_changed ||
        cur.installed != st->previous.installed || cur.cached != st->previous.cached ||
        cur.cfg_read != st->previous.cfg_read || cur.menu_read != st->previous.menu_read || cur.menu != st->previous.menu ||
        cur.online_table_read != st->previous.online_table_read || cur.default_table_read != st->previous.default_table_read ||
        memcmp(&cur.online, &st->previous.online, sizeof(cur.online)) != 0 ||
        memcmp(&cur.defaults, &st->previous.defaults, sizeof(cur.defaults)) != 0 ||
        cur.selected != st->previous.selected || cur.selected_valid != st->previous.selected_valid ||
        cur.selected_value != st->previous.selected_value || cur.getter_available != st->previous.getter_available ||
        cur.getter_value != st->previous.getter_value ||
        cur.max_code_read != st->previous.max_code_read || cur.max_prefix_match != st->previous.max_prefix_match || cur.max_immediate != st->previous.max_immediate ||
        cur.bounds_read_mask != st->previous.bounds_read_mask || cur.bounds_prefix_mask != st->previous.bounds_prefix_mask ||
        cur.bounds_12_mask != st->previous.bounds_12_mask || cur.bounds_11_mask != st->previous.bounds_11_mask ||
        cur.bounds_unknown_mask != st->previous.bounds_unknown_mask || cur.bounds_other_mask != st->previous.bounds_other_mask ||
        cur.bounds_code_bytes != st->previous.bounds_code_bytes ||
        memcmp(cur.bound_values, st->previous.bound_values, sizeof(cur.bound_values)) != 0;
    st->sampled = 1; st->last_sample = now;
    /* Reserve up to60 heartbeat lines across30min; early churn gets at most59
     * additional change lines, so it cannot consume all120 lines at startup. */
    int change_allowed = changed && !initial && st->change_lines < 59u;
    if (!initial && !change_allowed && st->logged && now - st->last_log < 30.0) return 0;
    api->log(mod, "CHAOS_D12_CAP_OBSERVE: readonly=1 elapsed=%.3f sample_hz_max=1 line=%u installed=%d cached=%d cfg_read=%d cfg_present=%d config_changed=%d online_table_read=%d online_table_changed=%d default_table_read=%d default_table_changed=%d menu_read=%d menu=%u online_found=%d online_type_read=%d online_type=%u online_value_read=%d online_value=%u default_found=%d default_type_read=%d default_type=%u default_value_read=%d default_value=%u selected=%d selected_valid=%d selected_value=%u getter_available=%d getter_value=%u max_code_read=%d max_prefix_match=%d max_immediate=%u bounds_read=%04x bounds_prefix=%04x bounds12=%04x bounds11=%04x bounds_unknown=%04x bounds_other=%04x bounds_code_bytes=%u values=%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u reason=%s",
        now-st->start, st->lines+1u, cur.installed, cur.cached, cur.cfg_read, cur.cfg!=0, cfg_changed,
        cur.online_table_read, online_changed, cur.default_table_read, default_changed, cur.menu_read, cur.menu,
        cur.online.found, cur.online.type_read, cur.online.type, cur.online.value_read, cur.online.value,
        cur.defaults.found, cur.defaults.type_read, cur.defaults.type, cur.defaults.value_read, cur.defaults.value,
        cur.selected, cur.selected_valid, cur.selected_value, cur.getter_available, cur.getter_value,
        cur.max_code_read, cur.max_prefix_match, cur.max_immediate,
        cur.bounds_read_mask, cur.bounds_prefix_mask, cur.bounds_12_mask, cur.bounds_11_mask,
        cur.bounds_unknown_mask, cur.bounds_other_mask, cur.bounds_code_bytes,
        cur.bound_values[0],cur.bound_values[1],cur.bound_values[2],cur.bound_values[3],cur.bound_values[4],cur.bound_values[5],cur.bound_values[6],
        cur.bound_values[7],cur.bound_values[8],cur.bound_values[9],cur.bound_values[10],cur.bound_values[11],cur.bound_values[12],cur.bound_values[13],
        initial ? "initial" : change_allowed ? "change" : "heartbeat");
    st->lines++; if (change_allowed) st->change_lines++;
    st->logged = 1; st->last_log = now; st->previous = cur;
    return 1;
}
#endif

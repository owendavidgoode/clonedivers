/* Rows on the MODS page + Clonedivers Launcher host options integration.
 * Precedence:
 *   1. options.ini defaults (constant=0 by default)
 *   2. <modsDir>\clonedivers-host-options.json ("standard" / "heavy" / "constant") on SOLO/HOST
 *   3. Newer live session edits on the MODS page (HeavySeafMenu.values / UMM callback)
 *      via Win32 FILETIME mtime comparison; a newer Launcher Apply overrides stale session caches. */
#include "options_menu.h"
#include "heavy_gate_and_pacing.h"
#include "umm_api.h"

#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MOD_ID "local.heavy-seaf-presence"
#define MOD_NAME "Allied Squad Presence"

static const HfApi* g_hf;
static HfMod* g_self;
static int g_constant = 0;
static int g_support_squads = 0;
static int g_tank_hunters = 0;
static int g_smarter_seaf = 1;
static int g_interval = 120;
static int g_squads = 1;
static int g_extra_squads = 0;
static int g_wave_ceiling = 24;
static int g_clone_wars = 0;
static int g_registered;

enum {
    MENU_EDIT_CONSTANT     = 1u << 0,
    MENU_EDIT_SUPPORT      = 1u << 1,
    MENU_EDIT_TANK_HUNTERS = 1u << 2,
    MENU_EDIT_INTERVAL     = 1u << 3,
    MENU_EDIT_SQUADS       = 1u << 4,
};

static int g_ini_constant = 0;
static int g_ini_support_squads = 0;
static int g_ini_interval = 120;
static int g_ini_squads = 1;

static unsigned g_session_edit_mask = 0u;
static int g_sess_constant = 0;
static int g_sess_support_squads = 0;
static int g_sess_interval = 120;
static int g_sess_squads = 1;

static int g_bridge_vals[5] = { 0, 0, 0, 120, 1 };

static char g_host_opts_path[CD_HOST_OPTIONS_MAX_PATH];
static uint64_t g_host_opts_mtime;
static uint32_t g_host_opts_size;
static float g_host_poll_wait;
static uint64_t g_session_edit_mtime;
static int g_host_opts_loaded;
static CdHostOptions g_last_host_opts;
static CdActiveMode g_pack_mode = CD_MODE_AUTO;

static int MenuIsHostOrSolo(void)
{
    HfSession s;
    if (g_hf == NULL || g_self == NULL || g_hf->session == NULL) return 0;
    memset(&s, 0, sizeof s);
    s.role = 0xFFFFFFFFu;
    g_hf->session(g_self, &s);
    return s.role == HF_SESSION_SOLO || s.role == HF_SESSION_HOST;
}

static uint64_t MenuNowFileTime100ns(void)
{
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    return ((uint64_t)ft.dwHighDateTime << 32) | (uint64_t)ft.dwLowDateTime;
}

static void BridgeWrite(void);

static void Save(void)
{
    /* Mod folder may be read-only during active HellForge 0.4.0 sessions; keep bridge synced
     * and only best-effort update options.ini if writable. */
    char path[520];
    FILE* file;
    const char* folder = g_hf ? g_hf->mod_folder(g_self) : NULL;
    BridgeWrite();
    if (folder == NULL) return;
    snprintf(path, sizeof path, "%s\\options.ini", folder);
    file = fopen(path, "w");
    if (file == NULL) return;
    fprintf(file, "constant=%d\nsupport_squads=%d\ntank_hunters=%d\ninterval_seconds=%d\nsquads_per_wave=%d\nsmarter_seaf=%d\n",
        g_constant ? 1 : 0, g_support_squads ? 1 : 0, g_tank_hunters ? 1 : 0, g_interval, g_squads, g_smarter_seaf);
    fclose(file);
}

static int ReadTankSetting(const char* line)
{
    if (strncmp(line, "tank_hunters=", 13) || (line[13] != '0' && line[13] != '1') ||
        (line[14] && line[14] != '\n')) return 0;
    g_tank_hunters = line[13] == '1';
    return 1;
}

static void Load(void)
{
    char path[520];
    char line[64];
    FILE* file;
    const char* folder = g_hf->mod_folder(g_self);
    g_constant = 0;
    g_support_squads = 0;
    g_tank_hunters = 0;
    g_smarter_seaf = 1;
    g_interval = 120;
    g_squads = 1;
    g_extra_squads = 0;
    g_wave_ceiling = 24;
    g_clone_wars = 0;
    g_ini_constant = 0;
    g_ini_support_squads = 0;
    g_ini_interval = 120;
    g_ini_squads = 1;
    if (folder == NULL) return;
    snprintf(path, sizeof path, "%s\\options.ini", folder);
    file = fopen(path, "r");
    if (file == NULL) return;
    while (fgets(line, sizeof line, file) != NULL) {
        if (strncmp(line, "constant=1", 10) == 0) g_constant = 1;
        else if (strncmp(line, "constant=0", 10) == 0) g_constant = 0;
        else if (strncmp(line, "support_squads=1", 16) == 0) g_support_squads = 1;
        else if (strncmp(line, "support_squads=0", 16) == 0) g_support_squads = 0;
        else if (strncmp(line, "smarter_seaf=1", 14) == 0) g_smarter_seaf = 1;
        else if (strncmp(line, "smarter_seaf=0", 14) == 0) g_smarter_seaf = 0;
        else if (ReadTankSetting(line)) {
        } else if (strncmp(line, "interval_seconds=", 17) == 0) {
            int seconds = atoi(line + 17);
            if (seconds >= 10 && seconds <= 900) g_interval = seconds;
        } else if (strncmp(line, "squads_per_wave=", 16) == 0) {
            int squads = atoi(line + 16);
            if (squads >= 1 && squads <= 6) g_squads = squads;
        }
    }
    fclose(file);
    g_ini_constant = g_constant;
    g_ini_support_squads = g_support_squads;
    g_ini_interval = g_interval;
    g_ini_squads = g_squads;
}

static void RecordSessionBoolEdit(int row, int on)
{
    int b = on ? 1 : 0;
    if (row == 0) { g_sess_constant = b; g_session_edit_mask |= MENU_EDIT_CONSTANT; }
    else if (row == 1) { g_sess_support_squads = b; g_session_edit_mask |= MENU_EDIT_SUPPORT; }
    else if (row == 2) { g_session_edit_mask |= MENU_EDIT_TANK_HUNTERS; }
}

static void RecordSessionNumEdit(int row, int value)
{
    if (row == 3 && value >= 10 && value <= 900) {
        g_sess_interval = value;
        g_session_edit_mask |= MENU_EDIT_INTERVAL;
    } else if (row == 4 && value >= 1 && value <= 6) {
        g_sess_squads = value;
        g_session_edit_mask |= MENU_EDIT_SQUADS;
    }
}

/* ------------------------------------------------------------- Lua bridge */
#define BRIDGE_FILE "HeavySeafMenu.values"

static char g_bridge_path[600];
static char g_bridge_seen[160];

static void BridgeLocate(void)
{
    char base[480];
    char folder[560];
    DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", base, (DWORD)sizeof base);
    g_bridge_path[0] = 0;
    if (n == 0 || n >= (DWORD)sizeof base) return;
    snprintf(folder, sizeof folder, "%s\\CowboyBingus", base);
    CreateDirectoryA(folder, NULL);
    snprintf(folder, sizeof folder, "%s\\CowboyBingus\\Helldivers2", base);
    CreateDirectoryA(folder, NULL);
    snprintf(folder, sizeof folder, "%s\\CowboyBingus\\Helldivers2\\Logs", base);
    CreateDirectoryA(folder, NULL);
    snprintf(g_bridge_path, sizeof g_bridge_path,
        "%s\\CowboyBingus\\Helldivers2\\Logs\\" BRIDGE_FILE, base);
}

static void BridgeWrite(void)
{
    FILE* file;
    g_bridge_vals[0] = g_constant ? 1 : 0;
    g_bridge_vals[1] = g_support_squads ? 1 : 0;
    g_bridge_vals[2] = g_tank_hunters ? 1 : 0;
    g_bridge_vals[3] = g_interval;
    g_bridge_vals[4] = g_squads;
    if (g_bridge_path[0] == 0) return;
    snprintf(g_bridge_seen, sizeof g_bridge_seen,
        "constant=%d\nsupport_squads=%d\ntank_hunters=%d\ninterval_seconds=%d\nsquads_per_wave=%d\nsmarter_seaf=%d\n",
        g_constant ? 1 : 0, g_support_squads ? 1 : 0, g_tank_hunters ? 1 : 0, g_interval, g_squads, g_smarter_seaf);
    if (cd_get_file_mtime_100ns(g_bridge_path, NULL) < 0) return;
    file = fopen(g_bridge_path, "wb");
    if (file == NULL) return;
    fputs(g_bridge_seen, file);
    fclose(file);
}

static void ApplyNumber(int which, int value, const char* from);
static void Apply(int which, int on, const char* from);

static void BridgePoll(void)
{
    FILE* file;
    char text[sizeof g_bridge_seen];
    size_t n;
    int constant, support, tank, interval, squads;
    int prev[5];
    int smart = g_smarter_seaf;
    if (g_bridge_path[0] == 0) return;
    static uint64_t seen_mtime;
    uint64_t stamp;
    if (cd_get_file_mtime_100ns(g_bridge_path, &stamp) != 1 || (stamp && stamp == seen_mtime)) return;
    file = fopen(g_bridge_path, "rb");
    if (file == NULL) return;
    n = fread(text, 1, sizeof text - 1, file);
    int failed = ferror(file);
    if (fclose(file) || failed) return;
    text[n] = 0;
    if (!n) return;
    if (!strcmp(text, g_bridge_seen)) { seen_mtime = stamp; return; }
    if (sscanf(text,
            "constant=%d\nsupport_squads=%d\ntank_hunters=%d\ninterval_seconds=%d\nsquads_per_wave=%d\nsmarter_seaf=%d",
            &constant, &support, &tank, &interval, &squads, &smart) < 5)
        return;
    memcpy(prev, g_bridge_vals, sizeof prev);
    memcpy(g_bridge_seen, text, n + 1);
    seen_mtime = stamp;
    g_session_edit_mtime = stamp ? stamp : MenuNowFileTime100ns();
    if ((constant ? 1 : 0) != prev[0]) RecordSessionBoolEdit(0, constant != 0);
    if ((support ? 1 : 0) != prev[1]) RecordSessionBoolEdit(1, support != 0);
    if ((tank ? 1 : 0) != prev[2]) RecordSessionBoolEdit(2, tank != 0);
    if (interval != prev[3]) RecordSessionNumEdit(3, interval);
    if (squads != prev[4]) RecordSessionNumEdit(4, squads);
    ApplyNumber(3, interval, "MODS page");
    ApplyNumber(4, squads, "MODS page");
    Apply(0, constant, "MODS page");
    Apply(1, support, "MODS page");
    Apply(2, tank, "MODS page");
    Apply(5, smart != 0, "MODS page");
    g_bridge_vals[0] = g_constant ? 1 : 0;
    g_bridge_vals[1] = g_support_squads ? 1 : 0;
    g_bridge_vals[2] = g_tank_hunters ? 1 : 0;
    g_bridge_vals[3] = g_interval;
    g_bridge_vals[4] = g_squads;
}

static int WaveCeilingForMode(bool clone_wars, int requested)
{
    if (!clone_wars) return 24;
    if (requested <= 0) return HEAVY_CLONE_WARS_DEFAULT_CEILING;
    if (requested < HEAVY_CLONE_WARS_MIN_CEILING) return HEAVY_CLONE_WARS_MIN_CEILING;
    return requested > HEAVY_MAX_BOT_SAFE_SEAF_CEILING ? HEAVY_MAX_BOT_SAFE_SEAF_CEILING : requested;
}

static void LoadHostOptions(int is_poll)
{
    uint64_t hm = 0ULL, hsz = 0ULL;
    CdHostOptions ho;
    int c, sup, iv, sq, ex;
    if (!g_host_opts_path[0] || !MenuIsHostOrSolo()) return;
    if (cd_get_file_stat_100ns(g_host_opts_path, &hm, &hsz) != 1) return;
    if (is_poll && !cd_host_file_stat_changed(g_host_opts_mtime, g_host_opts_size, hm, hsz)) return;
    if (is_poll && cd_session_override_is_newer(hm, g_session_edit_mtime)) return;
    if (cd_load_host_options_file(g_host_opts_path, &ho) != 1) return;
    CdDirectorMode prev_dir = g_last_host_opts.director_mode;
    g_host_opts_mtime = ho.mtime_100ns;
    g_host_opts_size = ho.file_size_bytes;
    g_host_opts_loaded = 1;
    g_last_host_opts = ho;
    /* Host presets do not expose the independent targeting toggle. */
    g_session_edit_mask &= MENU_EDIT_TANK_HUNTERS;
    CdHeavySeafMode eff_seaf = cd_effective_heavy_seaf(&ho);
    int cw = (eff_seaf == CD_HEAVY_SEAF_CLONE_WARS) ? 1 : 0;
    int wc = WaveCeilingForMode(cw, ho.seaf_wave_ceiling);
    HeavyApplyHostMode(eff_seaf, &c, &sup, &iv, &sq, &ex);
    if (ho.director_mode == CD_DIRECTOR_BEHIND_ENEMY_LINES) {
        c = 0;
        ex = 0;
        cw = 0;
        wc = (ho.seaf_wave_ceiling >= 6 && ho.seaf_wave_ceiling <= 16) ? ho.seaf_wave_ceiling : 8;
    }
    int keep_tank = (g_session_edit_mask & MENU_EDIT_TANK_HUNTERS) != 0;
    int tank = keep_tank ? g_tank_hunters : (c || sup);
    if (c != g_constant || sup != g_support_squads || tank != g_tank_hunters || iv != g_interval || sq != g_squads ||
        ex != g_extra_squads || wc != g_wave_ceiling || cw != g_clone_wars || prev_dir != ho.director_mode) {
        g_constant = c;
        g_support_squads = sup;
        g_tank_hunters = tank;
        g_interval = iv;
        g_squads = sq;
        g_extra_squads = ex;
        g_wave_ceiling = wc;
        g_clone_wars = cw;
        BridgeWrite();
        if (g_hf && g_self) {
            g_hf->log(g_self,
                "Host options (%s): heavySeaf=%s director=%s -> constant=%d support_squads=%d tank_hunters=%d interval=%ds squads_per_wave=%d extra_squads=%d ceiling=%d",
                is_poll ? "reloaded" : "startup", cd_heavy_seaf_name(eff_seaf), cd_director_mode_name(ho.director_mode),
                g_constant, g_support_squads, g_tank_hunters, g_interval, g_squads, g_extra_squads, g_wave_ceiling);
        }
    }
}

static void ApplyNumber(int which, int value, const char* from)
{
    if (which == 3) {
        if (value < 10 || value > 900 || value == g_interval) return;
        g_interval = value;
        Save();
        g_hf->log(g_self, "Seconds between waves %d (%s).", g_interval, from);
        return;
    }
    if (value < 1 || value > 6 || value == g_squads) return;
    g_squads = value;
    Save();
    g_hf->log(g_self, "Squads per wave %d (%s).", g_squads, from);
}

static void Apply(int which, int on, const char* from)
{
    if (which == 5) {
        if (on == g_smarter_seaf) return;
        g_smarter_seaf = on;
        Save();
        g_hf->log(g_self, "Smarter SEAF %s (%s)", on ? "on" : "off", from);
        return;
    }
    if (which == 2) {
        if (on == g_tank_hunters) return;
        g_tank_hunters = on ? 1 : 0;
        Save();
        g_hf->log(g_self, "Tank Hunter heavy targeting %s (%s). %s",
            g_tank_hunters ? "on" : "off", from,
            g_tank_hunters ? "Tank Hunter squads prioritize visible heavy targets."
                           : "Tank Hunter squads target like any other SEAF squad.");
        return;
    }
    if (which == 1) {
        if (on == g_support_squads) return;
        g_support_squads = on ? 1 : 0;
        Save();
        g_hf->log(g_self, "Custom SEAF wave pool %s (%s). %s",
            g_support_squads ? "on" : "off", from,
            g_support_squads ? "The next wave can call any bundled squad."
                             : "Waves use the game's own SEAF drop; its roster already carries the stealth, riot and tank squads.");
        return;
    }
    if (on == g_constant) return;
    g_constant = on ? 1 : 0;
    Save();
    g_hf->log(g_self, "Constant drops %s (%s). %s",
        g_constant ? "on" : "off", from,
        g_constant ? "SEAF lands on the timer after mission ground entry (+15s grace)."
                   : "SEAF lands from native patrols and the SEAF Reinforcement stratagem.");
}

typedef struct Arena {
    umm_arena base;
    void* blocks[64];
    int count;
} Arena;

static void* ArenaAlloc(umm_arena* self, size_t bytes)
{
    Arena* arena = (Arena*)self->impl;
    void* block;
    if (arena->count >= (int)(sizeof arena->blocks / sizeof arena->blocks[0])) return NULL;
    block = _aligned_malloc(bytes ? bytes : 1, 16);
    if (block == NULL) return NULL;
    memset(block, 0, bytes ? bytes : 1);
    arena->blocks[arena->count++] = block;
    return block;
}

static void ArenaInit(Arena* arena)
{
    arena->base.alloc = ArenaAlloc;
    arena->base.impl = arena;
    arena->count = 0;
}

static void ArenaFree(Arena* arena)
{
    int i;
    for (i = 0; i < arena->count; i++) _aligned_free(arena->blocks[i]);
    arena->count = 0;
}

static umm_value Str(const char* text)
{
    umm_value value;
    memset(&value, 0, sizeof value);
    value.type = UMM_STR;
    value.len = (uint32_t)strlen(text);
    value.u.s = text;
    return value;
}

static umm_value Bool(int on)
{
    umm_value value;
    memset(&value, 0, sizeof value);
    value.type = UMM_BOOL;
    value.u.b = on ? 1 : 0;
    return value;
}

static umm_value Num(double number)
{
    umm_value value;
    memset(&value, 0, sizeof value);
    value.type = UMM_NUM;
    value.u.n = number;
    return value;
}

static const umm_value* Field(const umm_value* table, const char* key)
{
    uint32_t i;
    if (table == NULL || table->type != UMM_TAB || table->u.t == NULL) return NULL;
    for (i = 0; i < table->u.t->count; i++) {
        const umm_pair* pair = &table->u.t->pairs[i];
        if (pair->key.type == UMM_STR && strcmp(pair->key.u.s, key) == 0) return &pair->value;
    }
    return NULL;
}

static const char g_owner = 0;

static void Keep(umm_callback* callback) { callback->refs++; }
static void Drop(umm_callback* callback) { if (callback->refs) callback->refs--; }

static int OnChange(umm_callback* callback, int argc, umm_value* argv, umm_arena* out, umm_value* rets, int maxrets, uint32_t flags)
{
    int row = (int)callback->user;
    (void)out;
    (void)rets;
    (void)maxrets;
    (void)flags;
    if (argc < 1) return 0;
    g_session_edit_mtime = MenuNowFileTime100ns();
    if (row == 3 || row == 4) {
        int v;
        if (argv[0].type != UMM_NUM) return 0;
        v = (int)(argv[0].u.n + 0.5);
        RecordSessionNumEdit(row, v);
        ApplyNumber(row, v, "MODS page");
        return 0;
    }
    if (argv[0].type != UMM_BOOL) return 0;
    RecordSessionBoolEdit(row, argv[0].u.b != 0);
    Apply(row, argv[0].u.b != 0, "MODS page");
    return 0;
}

static umm_callback g_callback[6] = {
    { sizeof(umm_callback), 0, OnChange, Keep, Drop, &g_owner, 0 },
    { sizeof(umm_callback), 0, OnChange, Keep, Drop, &g_owner, 1 },
    { sizeof(umm_callback), 0, OnChange, Keep, Drop, &g_owner, 2 },
    { sizeof(umm_callback), 0, OnChange, Keep, Drop, &g_owner, 3 },
    { sizeof(umm_callback), 0, OnChange, Keep, Drop, &g_owner, 4 },
    { sizeof(umm_callback), 0, OnChange, Keep, Drop, &g_owner, 5 },
};

static int Call(const umm_value* fn, int argc, umm_value* argv, Arena* out, umm_value* rets)
{
    if (fn == NULL || fn->type != UMM_FN || fn->u.fn == NULL || fn->u.fn->call == NULL) return -2;
    return fn->u.fn->call(fn->u.fn, argc, argv, &out->base, rets, UMM_MAXRETS, 0);
}

static int Register(const umm_api* api)
{
    Arena snap;
    Arena out;
    umm_value menu;
    uint64_t instance = 0;
    const umm_value* api_table;
    const umm_value* reg;
    const umm_value* get;
    const umm_value* set_fn;
    const umm_value* on_change;
    static const char* ids[6] = { "constant_drops", "support_squads", "tank_hunters", "interval_seconds", "squads_per_wave", "smarter_seaf" };
    static const char* labels[6] = { "CONSTANT DROPS", "CUSTOM SQUADS IN WAVES", "TANK HUNTERS TARGET HEAVIES", "SECONDS BETWEEN WAVES", "SQUADS PER WAVE", "SMARTER ALLIES" };
    static const char* descriptions[6] = {
        "Send allied squad reinforcements automatically after landing. The host sets the interval and troop limit. Patrols and manual call-ins still work when off.",
        "Use the bundled Patrol, Stealth, Riot Control and Tank Hunter squads for automatic waves. Turn off to use the regular drop roster.",
        "Tank Hunter squads prioritize heavy armor even when Smarter Allies is off.",
        "Set the time between automatic waves. Changes apply from the next wave.",
        "Set how many squads land in each automatic wave. Each squad arrives in its own shuttle.",
        "In solo play or as host, have allies check their line of fire and favor visible, vulnerable or pinged targets."
    };
    static const int defaults[6] = { 0, 0, 0, 120, 1, 1 };
    static int row_ready[6];
    umm_pair pairs[9];
    umm_table spec;
    umm_value args[2];
    umm_value rets[UMM_MAXRETS];
    int row;
    int count;
    int added;

    ArenaInit(&snap);
    if (!api->snapshot("ModOptionsMenu", &snap.base, &menu, &instance)) {
        ArenaFree(&snap);
        return 0;
    }
    api_table = Field(&menu, "api");
    if (api_table == NULL || api_table->type != UMM_TAB) api_table = &menu;
    reg = Field(api_table, "register_option");
    get = Field(api_table, "get");
    set_fn = Field(api_table, "set");
    on_change = Field(api_table, "on_change");
    if (reg == NULL || get == NULL || on_change == NULL) {
        ArenaFree(&snap);
        return 0;
    }

    for (row = 0; row < 6; row++) {
        if (row_ready[row]) continue;
        pairs[0].key = Str("mod");
        pairs[0].value = Str(MOD_NAME);
        pairs[1].key = Str("mod_id");
        pairs[1].value = Str(MOD_ID);
        pairs[2].key = Str("label");
        pairs[2].value = Str(labels[row]);
        pairs[3].key = Str("description");
        pairs[3].value = Str(descriptions[row]);
        pairs[4].key = Str("type");
        if (row < 3 || row == 5) {
            pairs[4].value = Str("toggle");
            pairs[5].key = Str("default");
            pairs[5].value = Bool(defaults[row]);
            spec.count = 6;
        } else {
            pairs[4].value = Str("slider");
            pairs[5].key = Str("default");
            pairs[5].value = Num(defaults[row]);
            pairs[6].key = Str("min");
            pairs[6].value = Num(row == 3 ? 10 : 1);
            pairs[7].key = Str("max");
            pairs[7].value = Num(row == 3 ? 900 : 6);
            pairs[8].key = Str("step");
            pairs[8].value = Num(row == 3 ? 5 : 1);
            spec.count = 9;
        }
        spec.flags = 0;
        spec.pairs = pairs;
        args[0] = Str(ids[row]);
        memset(&args[1], 0, sizeof args[1]);
        args[1].type = UMM_TAB;
        args[1].u.t = &spec;

        ArenaInit(&out);
        count = Call(reg, 2, args, &out, rets);
        added = count >= 1 && rets[0].type == UMM_BOOL && rets[0].u.b;
        if (!added) {
            g_hf->log(g_self, "MODS page refused %s (%s)", labels[row],
                count >= 2 && rets[1].type == UMM_STR ? rets[1].u.s : "no reason given");
            ArenaFree(&out);
            ArenaFree(&snap);
            return 1;
        }
        ArenaFree(&out);

        args[0] = Str(ids[row]);
        memset(&args[1], 0, sizeof args[1]);
        args[1].type = UMM_FN;
        args[1].u.fn = &g_callback[row];
        ArenaInit(&out);
        count = Call(on_change, 2, args, &out, rets);
        added = count >= 1 && rets[0].type == UMM_BOOL && rets[0].u.b;
        ArenaFree(&out);
        if (!added) {
            ArenaFree(&snap);
            return 0;
        }

        if (g_host_opts_loaded && set_fn != NULL) {
            int cur_val = (row == 0) ? g_constant : (row == 1) ? g_support_squads :
                          (row == 2) ? g_tank_hunters : (row == 3) ? g_interval : (row == 4) ? g_squads : g_smarter_seaf;
            args[0] = Str(ids[row]);
            args[1] = ((row < 3 || row == 5)) ? Bool(cur_val) : Num(cur_val);
            ArenaInit(&out);
            (void)Call(set_fn, 2, args, &out, rets);
            ArenaFree(&out);
        } else {
            args[0] = Str(ids[row]);
            ArenaInit(&out);
            count = Call(get, 1, args, &out, rets);
            if (count >= 1 && (row < 3 || row == 5) && rets[0].type == UMM_BOOL) Apply(row, rets[0].u.b != 0, "MODS page");
            else if (count >= 1 && (row == 3 || row == 4) && rets[0].type == UMM_NUM) ApplyNumber(row, (int)(rets[0].u.n + 0.5), "MODS page");
            g_ini_constant = g_constant;
            g_ini_support_squads = g_support_squads;
            g_ini_interval = g_interval;
            g_ini_squads = g_squads;
            ArenaFree(&out);
        }
        row_ready[row] = 1;
    }
    ArenaFree(&snap);
    g_hf->log(g_self, "MODS page rows 6 of 6 ready (Universal Mod Menu %s)", api->build != NULL ? api->build : "");
    return 1;
}

void OptionsMenuStart(const HfApi* api, HfMod* mod)
{
    const char* folder;
    g_hf = api;
    g_self = mod;
    g_host_opts_path[0] = 0;
    g_host_opts_mtime = 0ULL;
    g_host_opts_size = 0u;
    g_host_poll_wait = 0.0f;
    g_session_edit_mtime = 0ULL;
    g_session_edit_mask = 0u;
    g_host_opts_loaded = 0;
    g_last_host_opts = cd_host_options_defaults();
    Load();
    BridgeLocate();
    folder = g_hf ? g_hf->mod_folder(mod) : NULL;
    g_pack_mode = CD_MODE_AUTO;
    if (folder != NULL) {
        char order[CD_HOST_OPTIONS_MAX_PATH];
        if (cd_resolve_hellforge_mods_path(folder, order, sizeof order))
            cd_detect_hellforge_mods_mode_file(order, nullptr, &g_pack_mode);
        cd_resolve_host_options_path(folder, g_host_opts_path, sizeof g_host_opts_path);
        if (MenuIsHostOrSolo()) {
            LoadHostOptions(0);
        }
    }
    BridgeWrite();
    g_hf->log(mod, "Constant drops %s (every %d s, %d squads per wave, extra_squads=%d); Custom SEAF pool %s; Tank Hunter heavy targeting %s.",
        g_constant ? "on" : "off", g_interval, g_squads, g_extra_squads,
        g_support_squads ? "on" : "off", g_tank_hunters ? "on" : "off");
}

void OptionsForceHostPoll(void)
{
    g_host_poll_wait = 0.0f;
}

void OptionsMenuPoll(float dt)
{
    static float wait;
    static int misses;
    const umm_api* api;
    /* <= 2.0s throttled mtime+size hot-reload poll (1.5s preserves 1.5s baseline unit-test steps). */
    g_host_poll_wait -= dt;
    if (g_host_poll_wait <= 0.0f) {
        g_host_poll_wait = 1.5f;
        LoadHostOptions(1);
    }
    wait -= dt;
    if (wait > 0.0f) return;
    wait = 1.0f;
    BridgePoll();
    if (g_registered) return;
    api = umm_api_find();
    if (api == NULL) {
        if (++misses == 8)
            g_hf->log(g_self, "Universal Mod Menu not found. Using Lua bridge + clonedivers-host-options.json: constant=%d, support_squads=%d, tank_hunters=%d, interval_seconds=%d, squads_per_wave=%d, smarter_seaf=%d.",
                g_constant ? 1 : 0, g_support_squads ? 1 : 0, g_tank_hunters ? 1 : 0, g_interval, g_squads, g_smarter_seaf);
        return;
    }
    g_registered = Register(api);
}

int OptionsConstant(void)
{
    return g_constant;
}

int OptionsSupportSquads(void)
{
    return g_support_squads;
}

int OptionsSmarterSeaf(void) { return g_smarter_seaf; }

int OptionsTankHunters(void)
{
    return g_tank_hunters;
}

int OptionsWaveIntervalMs(void)
{
    return g_interval * 1000;
}

int OptionsSquadsPerWave(void)
{
    return g_squads;
}

int OptionsExtraSquads(void)
{
    return g_extra_squads;
}

int OptionsWaveCeiling(void)
{
    int wc = g_wave_ceiling > 0 ? g_wave_ceiling : 24;
    return wc > HEAVY_MAX_BOT_SAFE_SEAF_CEILING ? HEAVY_MAX_BOT_SAFE_SEAF_CEILING : wc;
}

int OptionsCloneWars(void)
{
    return g_clone_wars;
}

static CdHeavySeafMode OptionsEffectiveModeForDifficulty(int live_diff)
{
    int eff_diff = (live_diff >= 1) ? live_diff : 1;
    CdHeavySeafMode mode = cd_effective_heavy_seaf_for_difficulty(&g_last_host_opts, eff_diff);
    if (cd_host_options_active_for_difficulty(&g_last_host_opts, eff_diff) &&
        (g_last_host_opts.heavy_seaf == CD_HEAVY_SEAF_CLONE_WARS ||
         g_last_host_opts.heavy_seaf == CD_HEAVY_SEAF_CONSTANT)) {
        mode = CD_HEAVY_SEAF_CLONE_WARS;
    }
    return mode;
}

static void OptionsComputeEffective(
    int live_diff,
    int* out_clone_wars,
    int* out_constant,
    int* out_support,
    int* out_squads,
    int* out_interval_ms,
    int* out_extra_squads,
    int* out_ceiling)
{
    int cw = 0;
    int constant = g_ini_constant;
    int sup = g_ini_support_squads;
    int iv = g_ini_interval;
    int squads = g_ini_squads;
    int ex = 0;
    int ceiling = 24;

    if (g_host_opts_loaded) {
        CdHeavySeafMode mode = OptionsEffectiveModeForDifficulty(live_diff);
        cw = (mode == CD_HEAVY_SEAF_CLONE_WARS) ? 1 : 0;
        HeavyApplyHostMode(mode, &constant, &sup, &iv, &squads, &ex);
        ceiling = WaveCeilingForMode(cw, g_last_host_opts.seaf_wave_ceiling);
        if (live_diff == 11 && mode == CD_HEAVY_SEAF_CONSTANT &&
            g_last_host_opts.theater_preset == CD_THEATER_CLONE_WARS) {
            iv = 54;
            squads = 2;
            ceiling = 36;
        }
        if (g_last_host_opts.director_mode == CD_DIRECTOR_BEHIND_ENEMY_LINES) {
            cw = 0;
            constant = 0;
            ex = 0;
            ceiling = (g_last_host_opts.seaf_wave_ceiling >= 6 && g_last_host_opts.seaf_wave_ceiling <= 16)
                      ? g_last_host_opts.seaf_wave_ceiling : 8;
        }
    } else if (live_diff >= 12) {
        cw = 1;
        constant = 1;
        sup = 0;
        iv = 24;
        squads = 2;
        ex = 0;
        ceiling = HEAVY_CLONE_WARS_DEFAULT_CEILING;
    }

    if (g_session_edit_mask != 0u &&
        (!g_host_opts_loaded || cd_session_override_is_newer(g_host_opts_mtime, g_session_edit_mtime))) {
        if (g_session_edit_mask & MENU_EDIT_CONSTANT) {
            constant = g_sess_constant;
            if (!constant) cw = 0;
        }
        if (g_session_edit_mask & MENU_EDIT_SUPPORT) {
            sup = g_sess_support_squads;
            if (sup) cw = 0;
        }
        if (g_session_edit_mask & MENU_EDIT_INTERVAL) {
            iv = g_sess_interval;
        }
        if (g_session_edit_mask & MENU_EDIT_SQUADS) {
            squads = g_sess_squads;
        }
    }
    if (constant) {
        ex = 0;
    }

    if (out_clone_wars) *out_clone_wars = cw;
    if (out_constant) *out_constant = constant;
    if (out_support) *out_support = sup;
    if (out_squads) *out_squads = squads;
    if (out_interval_ms) *out_interval_ms = iv * 1000;
    if (out_extra_squads) *out_extra_squads = ex;
    if (out_ceiling) *out_ceiling = ceiling;
}

int OptionsEffectiveExtraSquads(int live_diff)
{
    int ex = 0;
    OptionsComputeEffective(live_diff, NULL, NULL, NULL, NULL, NULL, &ex, NULL);
    return ex;
}

int OptionsEffectiveSupportSquads(int live_diff)
{
    int sup = 0;
    OptionsComputeEffective(live_diff, NULL, NULL, &sup, NULL, NULL, NULL, NULL);
    return sup;
}

static CdActiveMode ActivePackMode()
{
    // A selected pack wins over an old launcher preference.
    return g_pack_mode == CD_MODE_AUTO ? g_last_host_opts.active_mode : g_pack_mode;
}

int OptionsEmpire(void) { return ActivePackMode() == CD_MODE_EMPIRE; }
bool OptionsClones(void) { return ActivePackMode() == CD_MODE_CLONES; }

// Launcher preferences alone cannot establish that pack materials are staged.
bool OptionsVerifiedClonesPack(void) { return g_pack_mode == CD_MODE_CLONES; }
bool OptionsVerifiedEmpirePack(void) { return g_pack_mode == CD_MODE_EMPIRE; }

int OptionsForgiveness(int live_diff)
{
    const auto chaos = cd_effective_chaos_for_difficulty(&g_last_host_opts, live_diff);
    return chaos == CD_CHAOS_CLONE_WARS || chaos == CD_CHAOS_TOTAL_WAR ||
        g_last_host_opts.chaos_intensity == CD_CHAOS_TOTAL_WAR;
}

CdDirectorMode OptionsDirectorMode(void)
{
    if (!g_host_opts_loaded || !MenuIsHostOrSolo()) return CD_DIRECTOR_STANDARD;
    if ((g_session_edit_mask & MENU_EDIT_CONSTANT) != 0u &&
        cd_session_override_is_newer(g_host_opts_mtime, g_session_edit_mtime)) {
        return CD_DIRECTOR_STANDARD;
    }
    return g_last_host_opts.director_mode;
}

int OptionsEffectiveCloneWars(int live_diff)
{
    int cw = 0;
    OptionsComputeEffective(live_diff, &cw, NULL, NULL, NULL, NULL, NULL, NULL);
    return cw;
}

void OptionsResolveForDifficulty(
    int live_diff,
    int* out_clone_wars,
    int* out_constant,
    int* out_squads,
    int* out_interval_ms,
    int* out_ceiling)
{
    OptionsComputeEffective(live_diff, out_clone_wars, out_constant, NULL, out_squads, out_interval_ms, NULL, out_ceiling);
}

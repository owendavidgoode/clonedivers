/* SEAF steering: the rules, independent of HellForge (heavy_seaf_presence.cpp supplies memory access; the tests a simulated game).
 *
 * A first-party re-implementation of what Smarter SEAF 1.1.0 (chef.smarter-seaf) does on game build 25480438, plus
 * this mod's Tank Hunter preference, in one module so a soldier's perception record has a single owner.
 *
 * Nothing in the game's code is touched. The game's AI still chooses and fires; this module only
 *   - hides an enemy from one soldier by blanking that enemy's faction mask in the soldier's perception record
 *     (remembered, and put back the moment it is no longer wanted, the soldier goes, or the mission ends), and
 *   - asks a soldier to choose again (his selection deadline, his AI record's target, his targeting state).
 * Every write follows a fresh read proving the record still belongs to the same soldier and enemy.
 *
 * The rules, for the soldiers this game runs (host or solo):
 *   Friendly Fire Safety   no shot while a Helldiver, a sentry, another SEAF soldier or a civilian is in the line of
 *                          fire, nor while the gun itself points at one (staggered, getting up);
 *   Armor Intelligence     armor a soldier cannot hurt waits while there is something else to shoot; a specialist
 *                          keeps the EAT for Chargers and heavier and for structures it destroys;
 *   Priority               specialists and Tank Hunter squads take heavy armor first, everyone else the closest;
 *   Ping Targeting         soldiers within 50 m of the host go for a pinged enemy they can see and hurt. */
#pragma once
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <vector>
#include "layout.h"
#include "tables.h"

namespace steer {

struct Host {
    bool (*read)(uintptr_t at, void* out, size_t n);         /* true: all n bytes read (a bad address fails cleanly) */
    bool (*write)(uintptr_t at, const void* data, size_t n); /* true: written to plain private data and read back */
    void (*log)(const char* line);
    int (*squad_of)(uint32_t entity);                        /* 0 stock loadout, 1 re-equipped by this mod, 2 Tank Hunter */
    double (*clock)();                                       /* seconds, for the per-update budget only */
};
struct Config {
    uintptr_t game = 0, exe = 0;
    int64_t rows_offset = 0;     /* the entity rows, relative to the entity manager (clonedivers_em_layout.h) */
    uint32_t rows = 0;           /* how many */
    bool smart = false;          /* the Smarter SEAF rules */
    bool hunters = false;        /* Tank Hunter squads prefer heavies */
    double budget = 0.002;       /* seconds one update may spend before the remaining soldiers wait for the next */
};

constexpr int max_cand = 51;     /* 3 groups of 16 and 3 singles */
constexpr int max_soldiers = 64, max_troops = 128, max_posts = 64, max_mates = 8;
constexpr uint32_t blank_mask = 0x20202020u; /* ANDed with the soldier's own filter: matches no faction */

/* ------------------------------------------------------------------------------------------------- reading */
inline uint32_t le32(const uint8_t* b, size_t o) { uint32_t v; memcpy(&v, b + o, 4); return v; }
inline uint64_t le64(const uint8_t* b, size_t o) { uint64_t v; memcpy(&v, b + o, 8); return v; }
inline double lef(const uint8_t* b, size_t o) { float v; memcpy(&v, b + o, 4); return (double)v; }
inline bool user_ptr(uint64_t v) { return v >= 65536 && v < 0x800000000000ull; }
inline bool finite3(double x, double y, double z) { return fabs(x) < 1e6 && fabs(y) < 1e6 && fabs(z) < 1e6; }
inline bool row_local(const uint8_t* row) { return (row[20] & 3) == 1; }

/* A run of reads that must all succeed: after the first failure the rest return zeros and `ok` stays false, so a
 * step is written straight through and checked once, before anything is decided or written. */
struct Rd {
    const Host* host;
    bool ok = true;
    const char* why = "";
    explicit Rd(const Host* h) : host(h) {}
    void need(bool cond, const char* what) { if (ok && !cond) { ok = false; why = what; } }
    void get(uintptr_t at, void* out, size_t n, const char* what)
    {
        if (ok && at >= 65536 && host->read(at, out, n)) return;
        need(false, what);
        memset(out, 0, n);
    }
    uint32_t u32(uintptr_t at, const char* what) { uint32_t v; get(at, &v, 4, what); return v; }
    uint64_t u64(uintptr_t at, const char* what) { uint64_t v; get(at, &v, 8, what); return v; }
    uintptr_t ptr(uintptr_t at, const char* what)
    {
        uint64_t v = u64(at, what);
        need(user_ptr(v), what);
        return ok ? (uintptr_t)v : 0;
    }
};
inline bool soft_read(const Host* h, uintptr_t at, void* out, size_t n) { return at >= 65536 && h->read(at, out, n); }
inline uintptr_t soft_ptr(const Host* h, uintptr_t at)
{
    uint64_t v = 0;
    return soft_read(h, at, &v, 8) && user_ptr(v) ? (uintptr_t)v : 0;
}

struct MapHead { uintptr_t slots = 0; uint32_t cap = 0, empty = 0, mult = 0; };
/* false: the map is empty (cap 0) or unreadable (r.ok says which) */
inline bool map_head(Rd& r, uintptr_t map, uint32_t max_cap, MapHead& h)
{
    uint8_t b[20];
    r.get(map, b, sizeof b, "map header");
    if (!r.ok) return false;
    h.slots = (uintptr_t)le64(b, 0);
    h.cap = le32(b, 8);
    h.empty = le32(b, 12);
    h.mult = le32(b, 16);
    if (h.cap == 0) return false;
    r.need(h.cap <= max_cap && (h.cap & (h.cap - 1)) == 0, "map capacity");
    r.need(user_ptr(h.slots), "map slots");
    return r.ok;
}
/* the value stored for key, or -1. soft: running out of probes is "none" instead of a failed read. snap: the whole
 * slot table read earlier this update. */
inline int64_t map_probe(Rd& r, const MapHead& h, uint32_t key, bool soft, const uint32_t* snap = nullptr)
{
    uint32_t hash = key * h.mult, probes = h.cap < 128 ? h.cap : 128;
    for (uint32_t i = 0; i < probes; i++) {
        uint32_t j = (hash + i) & (h.cap - 1), pair[2];
        if (snap) { pair[0] = snap[2 * j]; pair[1] = snap[2 * j + 1]; }
        else {
            r.get(h.slots + 8 * (uintptr_t)j, pair, 8, "map slot");
            if (!r.ok) return -1;
        }
        if (pair[0] == key) return pair[1] != 0xFFFFFFFFu ? (int64_t)pair[1] : -1;
        if (pair[0] == h.empty) return -1;
    }
    if (!soft) r.need(false, "map probe");
    return -1;
}
inline int64_t map_find(Rd& r, uintptr_t map, uint32_t key, uint32_t max_cap, bool soft = false)
{
    MapHead h;
    if (!map_head(r, map, max_cap, h)) return -1;
    return map_probe(r, h, key, soft);
}

/* ------------------------------------------------------------------------------------------------ geometry */
inline double clamp01(double x) { return x < 0 ? 0 : (x > 1 ? 1 : x); }
inline double dot3(const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline double dist2(const double* a, const double* b)
{
    double x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return x * x + y * y + z * z;
}
/* the shortest distance between segments p1-q1 and p2-q2 */
inline double segment_distance(const double* p1, const double* q1, const double* p2, const double* q2)
{
    double d1[3], d2[3], w[3];
    for (int k = 0; k < 3; k++) { d1[k] = q1[k] - p1[k]; d2[k] = q2[k] - p2[k]; w[k] = p1[k] - p2[k]; }
    double a = dot3(d1, d1), e = dot3(d2, d2), f = dot3(d2, w), s = 0, t = 0;
    const double tiny = 1e-9;
    if (a <= tiny && e <= tiny) { s = t = 0; }
    else if (a <= tiny) { t = clamp01(f / e); }
    else {
        double c = dot3(d1, w);
        if (e <= tiny) { s = clamp01(-c / a); }
        else {
            double b = dot3(d1, d2), den = a * e - b * b;
            s = den != 0 ? clamp01((b * f - c * e) / den) : 0;
            t = (b * s + f) / e;
            if (t < 0) { t = 0; s = clamp01(-c / a); }
            else if (t > 1) { t = 1; s = clamp01((b - c) / a); }
        }
    }
    double c1[3], c2[3];
    for (int k = 0; k < 3; k++) { c1[k] = p1[k] + d1[k] * s; c2[k] = p2[k] + d2[k] * t; }
    return sqrt(dist2(c1, c2));
}
inline bool unit3(double x, double y, double z, double* out)
{
    double len = sqrt(x * x + y * y + z * z);
    if (!(len >= 1e-6)) return false;
    out[0] = x / len; out[1] = y / len; out[2] = z / len;
    return true;
}

/* a friend's body: a vertical segment with a radius margin */
enum Who : uint8_t { who_none, who_you, who_mate, who_sentry, who_seaf, who_civilian };
struct Body { double lo[3], hi[3], at[3], extra; uint8_t who; uint32_t entity; };
inline Body body_at(const double* p, double bottom, double top, double extra, uint8_t who, uint32_t entity)
{
    Body b{};
    for (int k = 0; k < 3; k++) b.lo[k] = b.hi[k] = b.at[k] = p[k];
    b.lo[2] += bottom;
    b.hi[2] += top;
    b.extra = extra;
    b.who = who;
    b.entity = entity;
    return b;
}
constexpr double body_bottom = 0.2, body_top = 1.75, body_mid = 0.9;
constexpr double line_width = 0.45, line_spread = 0.015, muzzle_up = 1.4; /* 0.45 m wide plus 0.015 m per metre */
constexpr double aim_low = 0.3, aim_high = 1.0;

/* ------------------------------------------------------------------------------------------------- tables */
inline const Armor* armor_of(uint64_t type)
{
    size_t lo = 0, hi = sizeof armor_table / sizeof armor_table[0];
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (armor_table[mid].type < type) lo = mid + 1; else hi = mid;
    }
    return lo < sizeof armor_table / sizeof armor_table[0] && armor_table[lo].type == type ? &armor_table[lo] : nullptr;
}
inline uint8_t trooper_kind(uint64_t type)
{
    for (const auto& t : trooper_types) if (t.type == type) return t.kind;
    return kind_none;
}
inline bool is_civilian(uint64_t type)
{
    for (uint64_t t : civilian_types) if (t == type) return true;
    return false;
}
inline const Sentry* sentry_of(uint64_t type)
{
    for (const auto& s : sentry_types) if (s.type == type) return &s;
    return nullptr;
}
template <size_t N> const char* named(const Named (&list)[N], uint64_t type)
{
    for (const auto& n : list) if (n.type == type) return n.name;
    return nullptr;
}

/* ---------------------------------------------------------------------------------------------- candidates */
struct Cand {
    uint32_t id = 0, flags = 0, mask = 0;
    double score = 0, memory = 0, d2 = 0, pos[3] = {0, 0, 0};
    bool has_pos = false, has_d2 = false, alive = false, eligible = false, visible = false, has_kind = false;
    uint64_t kind = 0;
    uintptr_t entry = 0, mask_at = 0;
};
struct EntityInfo { bool found = false; uint64_t kind = 0; };
/* Reads a perception record's candidates out of its first pc_read bytes. lookup(id) tells whether the entity still
 * exists and its type. Returns how many, or -1 when the record is not laid out as expected (being rewritten). */
template <class Lookup>
int parse_candidates(const uint8_t* rec, uintptr_t base, const double* origin, Lookup&& lookup, Cand* out)
{
    using namespace layout;
    uint32_t factions = le32(rec, 0);
    if (factions > 32) return -1;
    uint32_t filter = 0;
    for (uint32_t j = 0; j < factions; j++) {
        uint32_t f = le32(rec, 8 + (size_t)j * 8);
        if (f >= 32) return -1;
        filter |= 1u << f;
    }
    int n = 0;
    auto add = [&](uint32_t off) -> bool {
        uint32_t id = le32(rec, off);
        if (id == 0) return true;
        double score = lef(rec, off + cand_score);
        if (!(fabs(score) < 100000)) return false;
        Cand& c = out[n++];
        c = Cand{};
        c.id = id;
        c.flags = le32(rec, off + cand_flags);
        c.mask = le32(rec, off + cand_mask);
        c.score = score;
        c.memory = lef(rec, off + cand_memory);
        c.visible = rec[off + cand_sight] != 0;
        double x = lef(rec, off + cand_pos), y = lef(rec, off + cand_pos + 4), z = lef(rec, off + cand_pos + 8);
        if (finite3(x, y, z)) {
            c.has_pos = true;
            c.pos[0] = x; c.pos[1] = y; c.pos[2] = z;
            if (origin) { c.has_d2 = true; c.d2 = dist2(c.pos, origin); }
        }
        c.entry = base + off;
        c.mask_at = base + off + cand_mask;
        EntityInfo e = lookup(id);
        c.has_kind = e.found;
        c.kind = e.kind;
        c.alive = e.found && (c.flags & 1);
        c.eligible = c.alive && (c.mask & filter) && score > 0;
        return true;
    };
    for (const auto& group : pc_groups) {
        uint32_t count = le32(rec, group[0]);
        if (count > 16) return -1;
        for (uint32_t k = 0; k < count; k++) if (!add(group[1] + k * cand_size)) return -1;
    }
    for (uint32_t one : pc_singles)
        if (le32(rec, one + cand_flags) != 0 && !add(one)) return -1;
    return n;
}

/* ------------------------------------------------------------------------------------------------ soldiers */
struct Def { const char* name; int pen; bool prefer_heavy; int eat; /* -1 no EAT rules, 1 carries it, 0 fired it */ };
inline constexpr Def def_rifleman{"SEAF Soldier", 3, false, -1}, def_leader{"SEAF Squad Leader", 3, false, -1},
    def_medic{"SEAF Medic", 2, false, -1}, def_specialist{"SEAF Specialist", 6, true, 1},
    def_spent{"SEAF Specialist (EAT used)", 3, false, 0};
inline const Def* def_of(uint8_t kind)
{
    switch (kind) {
    case kind_rifleman: return &def_rifleman;
    case kind_leader: return &def_leader;
    case kind_medic: return &def_medic;
    case kind_specialist: return &def_specialist;
    default: return nullptr;
    }
}

struct IdTimes {
    int n = 0;
    uint32_t id[64];
    double v[64];
    bool get(uint32_t key, double* out = nullptr) const
    {
        for (int k = 0; k < n; k++) if (id[k] == key) { if (out) *out = v[k]; return true; }
        return false;
    }
    void del(uint32_t key)
    {
        for (int k = 0; k < n; k++) if (id[k] == key) { id[k] = id[n - 1]; v[k] = v[n - 1]; n--; return; }
    }
    void set(uint32_t key, double value)
    {
        for (int k = 0; k < n; k++) if (id[k] == key) { v[k] = value; return; }
        int k = n;
        if (n == 64) { k = 0; for (int j = 1; j < 64; j++) if (v[j] < v[k]) k = j; } /* full: the oldest goes */
        else n++;
        id[k] = key;
        v[k] = value;
    }
};

enum Reason : uint8_t { r_none, r_safety, r_target_lost, r_dropship, r_out_of_sight, r_cannot_hurt, r_priority, r_resume,
    r_ping, r_structure, r_cannot_damage, r_eat, r_count };

struct Hidden { uintptr_t mask_at, entry; uint32_t id, before; };
struct Policy {
    IdTimes unsafe_seen, dead;
    int ignored = 0;
    bool has_kicked = false, has_hold = false, hold_deaf = false, has_lost_target = false, has_lost_from = false;
    uint8_t kick_reason = 0, hold_reason = 0;
    uint32_t kicked = 0, hold_target = 0, hold_block = 0, on_target = 0, prev_target = 0, lost_target = 0, lost_from = 0;
    int lost_again = 0, lost_tries = 0;
    double hold_until = 0, last_kick = -99, safety_seen = -99, prio_t = -99, lost_t = 0, clear_t = 0, on_fire = 0;
    bool has_loss_left = false;
    uint64_t loss_left = 0;
};
struct Gun { uint32_t id = 0, unit = 0, node = 0; uint64_t kind = 0; bool has_node = false; };

/* what one read of a soldier found */
struct Sight {
    double base[3], muzzle[3], aim[3];
    Cand c[max_cand];
    int n = 0, cur = -1;
    uint32_t target = 0, friend_target = 0, step = 0;
    uint64_t deadline = 0, aboard = 0;
    bool synced = false, has_aim = false, dups = false, unsafe_target = false;
    double dt = 0;
    /* the safety's findings, per candidate */
    uint8_t why[max_cand];
    double gap[max_cand];
    bool checked[max_cand];
};

struct Soldier {
    enum State : uint8_t { unused, live, lost } state = unused;
    const Def* def = nullptr;
    int squad = 0;               /* Host::squad_of */
    bool hunter = false, lite = false;
    uint32_t id = 0, unit = 0, ai = 0, bi = 0, pi = 0, slot = 0;
    uint8_t row[17];
    uintptr_t row_at = 0, rec = 0, pbase = 0, tstate = 0, tstates = 0, recs = 0, precs = 0;
    Hidden hidden[max_cand + 8];
    int nhidden = 0;
    Policy P;
    char tag[40];
    /* pacing */
    bool moved = false, has_sight = false, idle = false, distant = false, staggered = false, keep_hidden = false;
    int busy = -1;
    double check_next = 0, read_t = -1, next_read = 0, lost_at = 0;
    Sight st;
    /* his gun and his EAT */
    bool has_gun = false, eat_seen = false, eat_gone = false, eat_out = false;
    Gun gun;
    int64_t gun_id = -1;
    double gun_next = 0, gun_hold = 0, eat_gone_t = 0, gun_m[3], gun_axes[3][3];
    /* pings and structures */
    bool has_ping = false, ping_on = false, has_struct = false, struct_on = false, struct_drawn = false;
    uint32_t ping_id = 0, ping_word = 0, struct_id = 0;
    double ping_t0 = 0, struct_t0 = 0, struct_on_t = 0;
    IdTimes ping_skip, struct_skip;
};

struct Request { uint64_t block = 0; bool kick = false; uint8_t reason = r_none; uint32_t release = 0; };

struct Stats {
    long updates = 0, writes = 0, write_failures = 0, read_failures = 0, over_budget = 0, steered = 0, hides = 0,
        restores = 0, kicks[r_count] = {}, gun_blocks = 0, targets_cleared = 0, hunts = 0;
};

/* --------------------------------------------------------------------------------------------- the engine */
struct Engine {
    Host host{};
    Config cfg{};
    Stats stats;
    double t = 0;
    int frame = 0;
    bool in_mission = false;
    Soldier soldiers[max_soldiers];
    int cursor = 0;

    /* everyone to keep out of the line of fire */
    struct Troop { uint32_t id, unit; bool civ, used, has_at, has_v; double at[3], t, v[3]; } troops[max_troops]{};
    struct Post { uint32_t id, unit; const Sentry* def; bool used, has_body; double next, at[3], h; } posts[max_posts]{};
    struct Player { bool ok = false, vehicle = false; uint32_t unit = 0; } me;
    struct Mate { uint32_t unit, network; bool vehicle, has, has_vel; double p[3], t, vel[3]; } mates[max_mates]{};
    int nmates = 0;
    double players_next = 0, scan_next = 0, scan_last = -1, troops_next = 0, posts_next = 0, summary_next = 0;
    int last_count = -1;
    std::vector<Body> people, friends, sentries; /* Helldivers; Helldivers + SEAF + civilians; sentries */

    /* this update's lookups */
    struct { int frame = -1; uintptr_t reg = 0, rows = 0; MapHead head; bool ok = false, snapped = false; int uses = 0; std::vector<uint32_t> snap; } fc;
    struct Seen { uint32_t id; int frame; EntityInfo info; } seen[1024]{};
    struct { int frame = -1; uint64_t now = 0; bool ok = false; } ck;
    struct { int frame = -1; bool ok = false; uintptr_t recs = 0, precs = 0, tstates = 0; MapHead beh, perc, targ; } rc;
    struct UnitSlot { uint32_t id; uintptr_t obj; } units[4096]{};
    struct PosSlot { uint32_t id; int frame; bool ok; double p[3]; uintptr_t pose; } pos_memo[1024]{};
    struct { int frame = -1; uintptr_t mgr = 0, rows = 0; MapHead head; bool ok = false; } hand;

    /* barrels: which axis of a weapon's muzzle part runs along it, per weapon type */
    struct Axis { uint64_t kind; int axis, sign; bool preset; } axes[24]{};
    int naxes = 0;
    struct Learn { uint64_t kind; double sums[6], d0[3], spread; int n, tries; } learn[24]{};
    int nlearn = 0;

    /* pings */
    struct Pinged { uint32_t id, word; double t; bool used; } pinged[64]{};
    struct { uint32_t id, word; } ping_dead[256]{};
    int nping_dead = 0;
    double ping_next = 0;

    int notes = 0;
    const char* last_error = nullptr;
    bool said_no_players = false; /* once a mission */

    /* working space kept between updates (never shared between engines) */
    std::vector<uint64_t> scan_rows;
    Soldier fresh;
    double me_pos[3] = {0, 0, 0};
    std::vector<Body> troop_kept, near_bodies;
    uint8_t record[layout::pc_read];
    std::vector<double> reach;

    /* ---- logging ---- */
    void say(const char* format, ...)
    {
        if (!host.log) return;
        char line[320];
        va_list a;
        va_start(a, format);
        vsnprintf(line, sizeof line, format, a);
        va_end(a);
        host.log(line);
    }
    uintptr_t g(uint32_t rva) const { return cfg.game + rva; }

    void start(const Host& h, const Config& c)
    {
        host = h;
        cfg = c;
        naxes = 0;
        for (const auto& w : stock_weapons) axes[naxes++] = Axis{w.type, 2, 1, true};
    }

    /* ---- units ---- */
    uintptr_t unit_object(Rd& r, uint32_t id, uint8_t* head, bool refresh)
    {
        using namespace layout;
        uint32_t home = (id * 2654435761u) & 4095;
        /* A released player's old object may still carry the old ID. Check the
         * registry generation even on a warm cache for those four bodies. */
        for (uint32_t i = 0; !refresh && i < 16; i++) {
            UnitSlot& u = units[(home + i) & 4095];
            if (!u.obj) break;
            if (u.id != id) continue;
            if (soft_read(&host, u.obj, head, 144) && le32(head, un_id) == id) return u.obj;
            u.id = 0xFFFFFFFFu; /* stale: found again below */
            break;
        }
        uintptr_t reg = r.ptr(cfg.exe + exe_units, "unit registry");
        uint32_t index = id & 0x3FFFFFu, count = r.u32(reg + un_count, "unit count");
        if (!r.ok || index >= count) return 0;
        uint8_t generation = 0;
        r.get(r.ptr(reg + un_generations, "unit generations") + index, &generation, 1, "unit generation");
        if (!r.ok || generation != ((id >> 22) & 0xFF)) return 0;
        uintptr_t obj = r.ptr(r.ptr(reg + un_objects, "unit objects") + 8 * (uintptr_t)index, "unit");
        r.get(obj, head, 144, "unit");
        if (!r.ok || le32(head, un_id) != id) return 0;
        /* a unit's vtable: its world-pose accessor is `lea rax,[rcx+60h]; ret` */
        static const uint8_t accessor[5] = {0x48, 0x8D, 0x41, 0x60, 0xC3};
        uint8_t code[5];
        r.get(r.ptr(r.ptr(obj, "unit vtable") + un_vslot, "unit accessor"), code, 5, "unit accessor");
        if (!r.ok || memcmp(code, accessor, 5) != 0) return 0;
        for (uint32_t i = 0; i < 16; i++) {
            UnitSlot& u = units[(home + i) & 4095];
            if (!u.obj || u.id == id || u.id == 0xFFFFFFFFu || i == 15) { u.id = id; u.obj = obj; break; }
        }
        return obj;
    }
    /* a unit's place (and its pose, for its parts); once per update per unit */
    bool unit_position(uint32_t id, double* p, uintptr_t* pose = nullptr, bool refresh = false)
    {
        if (id == 0 || id == 0xFFFFFFFFu) return false;
        PosSlot* slot = nullptr;
        uint32_t home = (id * 2654435761u) & 1023;
        for (uint32_t i = 0; i < 8; i++) {
            PosSlot& m = pos_memo[(home + i) & 1023];
            if (m.frame != frame) { slot = &m; break; }
            if (m.id == id) {
                if (m.ok) { memcpy(p, m.p, sizeof m.p); if (pose) *pose = m.pose; }
                return m.ok;
            }
        }
        Rd r(&host);
        uint8_t head[144], matrix[64];
        bool ok = false;
        uintptr_t at = 0;
        if (unit_object(r, id, head, refresh) && r.ok) {
            at = (uintptr_t)le64(head, layout::un_pose);
            if (user_ptr(at) && soft_read(&host, at, matrix, 64)) {
                double x = lef(matrix, 48), y = lef(matrix, 52), z = lef(matrix, 56);
                if (finite3(x, y, z)) { p[0] = x; p[1] = y; p[2] = z; ok = true; }
            }
        }
        if (pose) *pose = ok ? at : 0;
        if (slot) { slot->id = id; slot->frame = frame; slot->ok = ok; slot->pose = at; if (ok) memcpy(slot->p, p, sizeof slot->p); }
        return ok;
    }
    /* a part of a unit: its place and its three axes */
    bool part_pose(uintptr_t pose, uint32_t node, double* at, double axes_out[3][3])
    {
        uint8_t m[64];
        if (!pose || node >= 1024 || !soft_read(&host, pose + 64 * (uintptr_t)node, m, 64)) return false;
        double x = lef(m, 48), y = lef(m, 52), z = lef(m, 56);
        if (!finite3(x, y, z)) return false;
        at[0] = x; at[1] = y; at[2] = z;
        for (int k = 0; k < 3; k++)
            if (!unit3(lef(m, k * 16), lef(m, k * 16 + 4), lef(m, k * 16 + 8), axes_out[k])) return false;
        return true;
    }

    /* ---- entities ---- */
    uintptr_t entity_rows(uintptr_t manager) const
    {
        if (cfg.rows_offset >= 0) return manager + (uintptr_t)cfg.rows_offset;
        uintptr_t back = (uintptr_t)(-(cfg.rows_offset + 1)) + 1;
        return back < manager ? manager - back : 0;
    }
    EntityInfo entity_info(uint32_t id)
    {
        using namespace layout;
        uint32_t home = (id * 2654435761u) & 1023;
        Seen* free_slot = nullptr;
        for (uint32_t i = 0; i < 8; i++) {
            Seen& s = seen[(home + i) & 1023];
            if (s.frame != frame) { free_slot = &s; break; }
            if (s.id == id) return s.info;
        }
        EntityInfo info;
        if (fc.frame != frame) {
            fc.frame = frame;
            fc.uses = 0;
            fc.snapped = false;
            Rd r(&host);
            fc.reg = r.ptr(g(factions), "factions");
            fc.ok = r.ok && map_head(r, fc.reg + fc_map, 32768, fc.head);
            fc.rows = fc.ok ? soft_ptr(&host, fc.reg + fc_rows) : 0;
        }
        if (fc.ok && fc.rows) {
            /* soldiers mostly list the same enemies: from the third lookup of an update on, the table is read whole */
            if (!fc.snapped && ++fc.uses >= 3 && fc.head.cap <= 16384) {
                fc.snap.resize((size_t)fc.head.cap * 2);
                fc.snapped = soft_read(&host, fc.head.slots, fc.snap.data(), (size_t)fc.head.cap * 8);
                if (!fc.snapped) fc.uses = -1000000; /* not this update */
            }
            Rd r(&host);
            int64_t index = map_probe(r, fc.head, id, true, fc.snapped ? fc.snap.data() : nullptr);
            if (r.ok && index >= 0 && index < 16384) {
                uint8_t row[row_size];
                uintptr_t at = soft_ptr(&host, fc.rows + 8 * (uintptr_t)index);
                if (at && soft_read(&host, at, row, sizeof row) && le32(row, 8) == id) { info.found = true; info.kind = le64(row, 0); }
            }
        }
        if (free_slot) { free_slot->id = id; free_slot->frame = frame; free_slot->info = info; }
        return info;
    }
    bool clock_now(uint64_t* now)
    {
        if (ck.frame != frame) {
            ck.frame = frame;
            Rd r(&host);
            ck.now = r.u64(r.ptr(g(layout::clock), "clock") + 24, "clock");
            ck.ok = r.ok && ck.now != 0 && ck.now < (1ull << 53);
        }
        *now = ck.now;
        return ck.ok;
    }

    /* ---- hiding enemies from a soldier, and putting them back ---- */
    bool write32(uintptr_t at, uint32_t v)
    {
        if (host.write(at, &v, 4)) { stats.writes++; return true; }
        stats.write_failures++;
        return false;
    }
    /* put one mask back, if the entry is still that enemy's and still blank (otherwise the game owns it again) */
    void unhide(const Hidden& h)
    {
        uint32_t id = 0, mask = 0;
        if (soft_read(&host, h.entry, &id, 4) && id == h.id && soft_read(&host, h.mask_at, &mask, 4) && mask == blank_mask)
            if (write32(h.mask_at, h.before)) stats.restores++;
    }
    void restore(Soldier& s)
    {
        uint8_t row[layout::row_size], key[17];
        if (!s.nhidden || records_current(s) != 1 || !soft_read(&host, s.row_at, row, sizeof row)) return;
        row_key(row, key);
        if (memcmp(key, s.row, sizeof key)) return; // slot reused or no longer ours
        for (int k = 0; k < s.nhidden; k++) unhide(s.hidden[k]);
        s.nhidden = 0;
    }
    static uint64_t id_mask(const Sight& st, uint32_t id)
    {
        uint64_t m = 0;
        if (id) for (int i = 0; i < st.n; i++) if (st.c[i].id == id) m |= 1ull << i;
        return m;
    }
    static bool has_id(const Sight& st, uint64_t m, uint32_t id) { return (m & id_mask(st, id)) != 0; }
    static uint64_t all_mask(const Sight& st) { return st.n >= 64 ? ~0ull : (1ull << st.n) - 1; }
    /* one enemy can be listed in more than one place; every decision is per enemy */
    static uint64_t same_id(const Sight& st, uint64_t m)
    {
        if (!st.dups || !m) return m;
        uint64_t out = m;
        for (int i = 0; i < st.n; i++) if (m >> i & 1) out |= id_mask(st, st.c[i].id);
        return out;
    }
    /* a Scout Strider's pilot within 3 m of something hidden is hidden with it (the game can pick the Strider through him) */
    static uint64_t with_riders(const Sight& st, uint64_t block)
    {
        uint64_t add = 0;
        for (int r = 0; r < st.n; r++) {
            const Cand& rider = st.c[r];
            if (!(rider.has_kind && rider.kind == strider_rider_type && rider.has_pos) || (block >> r & 1)) continue;
            for (int v = 0; v < st.n; v++)
                if (v != r && (block >> v & 1) && st.c[v].has_pos && dist2(st.c[v].pos, rider.pos) < 9) { add |= id_mask(st, rider.id); break; }
        }
        return block | add;
    }
    static int cand_at(const Sight& st, uintptr_t mask_at)
    {
        for (int i = 0; i < st.n; i++) if (st.c[i].mask_at == mask_at) return i;
        return -1;
    }
    void apply_hidden(Soldier& s, uint64_t block)
    {
        Sight& st = s.st;
        if (!block && !s.nhidden) return;
        if (block) block = with_riders(st, block);
        /* entries the game moved or dropped since last time are followed to where they went */
        Hidden moved[max_cand + 8];
        int nmoved = 0;
        for (int k = 0; k < s.nhidden;) {
            int i = cand_at(st, s.hidden[k].mask_at);
            if (i < 0 || st.c[i].id != s.hidden[k].id) { moved[nmoved++] = s.hidden[k]; s.hidden[k] = s.hidden[--s.nhidden]; }
            else k++;
        }
        for (int i = 0; i < st.n && nmoved; i++) {
            const Cand& c = st.c[i];
            if (c.mask != blank_mask) continue;
            bool tracked = false;
            for (int k = 0; k < s.nhidden; k++) if (s.hidden[k].mask_at == c.mask_at) { tracked = true; break; }
            if (tracked) continue;
            for (int m = nmoved - 1; m >= 0; m--)
                if (moved[m].id == c.id && s.nhidden < max_cand + 8) { s.hidden[s.nhidden++] = Hidden{c.mask_at, c.entry, c.id, moved[m].before}; break; }
        }
        /* put back what is no longer wanted; a mask the game wrote afresh is the new original */
        for (int k = 0; k < s.nhidden;) {
            Hidden& h = s.hidden[k];
            int i = cand_at(st, h.mask_at);
            if (i >= 0 && st.c[i].mask != blank_mask) h.before = st.c[i].mask;
            if (!has_id(st, block, h.id)) { unhide(h); s.hidden[k] = s.hidden[--s.nhidden]; }
            else k++;
        }
        for (int i = 0; i < st.n; i++) {
            Cand& c = st.c[i];
            if (!(block >> i & 1) || c.mask == blank_mask) continue;
            uint32_t id = 0, mask = 0;
            if (!(soft_read(&host, c.entry, &id, 4) && id == c.id && soft_read(&host, c.mask_at, &mask, 4) && mask == c.mask)) continue;
            int k = 0;
            while (k < s.nhidden && s.hidden[k].mask_at != c.mask_at) k++;
            if (k == s.nhidden && s.nhidden == max_cand + 8) continue; /* no room to remember it: left alone */
            if (!write32(c.mask_at, blank_mask)) continue;
            stats.hides++;
            if (k == s.nhidden) s.nhidden++;
            s.hidden[k] = Hidden{c.mask_at, c.entry, c.id, c.mask};
        }
    }

    /* ---- the game's lists, once an update: has a soldier's record moved? (the game fills a removed agent's place
     * with the last record of each list; the old copy stays behind, looking alive but never updated again) ---- */
    int records_current(Soldier& s)
    {
        using namespace layout;
        if (rc.frame != frame) {
            rc.frame = frame;
            Rd r(&host);
            uintptr_t beh = r.ptr(g(behaviours), "behaviours"), perc = r.ptr(g(perception), "perception"), targ = r.ptr(g(targeting), "targeting");
            rc.tstates = r.ptr(targ + tg_states, "targeting states");
            rc.recs = r.ptr(beh + bh_records, "behaviour records");
            rc.precs = r.ptr(perc + pc_records, "perception records");
            rc.ok = r.ok && map_head(r, beh + bh_map, 32768, rc.beh) && map_head(r, perc + pc_map, 32768, rc.perc) &&
                map_head(r, targ + tg_map, 16384, rc.targ);
        }
        if (!rc.ok) return -1;
        if (rc.recs != s.recs || rc.precs != s.precs || rc.tstates != s.tstates) return 0;
        Rd r(&host);
        bool same = map_probe(r, rc.beh, s.id, false) == (int64_t)s.bi && map_probe(r, rc.perc, s.id, false) == (int64_t)s.pi &&
            map_probe(r, rc.targ, s.id, false) == (int64_t)s.slot;
        return r.ok ? same : -1;
    }

    Soldier* soldier_of(uint32_t id, Soldier::State state)
    {
        for (auto& s : soldiers) if (s.state == state && s.id == id) return &s;
        return nullptr;
    }
    bool any_live() const
    {
        for (const auto& s : soldiers) if (s.state == Soldier::live) return true;
        return false;
    }
    /* stop steering him. His masks are put back when his records are still his; when the game has moved them, the
     * blanked masks moved too, and are kept to be found again (shift_hidden) for two minutes */
    void drop(Soldier& s)
    {
        bool own = !s.moved && records_current(s) == 1;
        if (own) restore(s);
        s.keep_hidden = !own && s.nhidden > 0;
        if (!s.keep_hidden) s.nhidden = 0;
        s.state = Soldier::lost;
        s.lost_at = t;
        s.has_sight = false;
    }
    static void row_key(const uint8_t* row, uint8_t* key) { memcpy(key, row, 16); key[16] = row[20] & 3; }

    void set_role(Soldier& s)
    {
        s.squad = host.squad_of ? host.squad_of(s.id) : 0;
        s.hunter = cfg.hunters && s.squad == 2;
        s.lite = !cfg.smart; /* Tank Hunter preference only */
    }
    bool wanted(const Soldier& s) const { return cfg.smart || s.hunter; }

    /* find a soldier's records; false with why when he cannot be steered (yet) */
    bool build(Soldier& s, uintptr_t targ, uintptr_t beh, uintptr_t perc, const char** why)
    {
        using namespace layout;
        Rd r(&host);
        r.need(map_find(r, targ + tg_map, s.id, 16384) == (int64_t)s.slot, "targeting slot");
        int64_t bi = map_find(r, beh + bh_map, s.id, 32768);
        if (r.ok && bi < 0) { *why = "no AI record yet"; return false; }
        r.need(bi < 16384, "behaviour index");
        r.need(r.ptr(r.ptr(beh + bh_rows, "behaviour rows") + 8 * (uintptr_t)bi, "behaviour row") == s.row_at, "behaviour owner");
        uintptr_t recs = r.ptr(beh + bh_records, "behaviour records"), rec = recs + (uintptr_t)bi * bh_size;
        uint8_t head[160];
        r.get(rec, head, sizeof head, "behaviour record");
        if (r.ok && le32(head, bh_entity) != s.id) { *why = "AI record is another entity's"; return false; }
        int64_t pi = map_find(r, perc + pc_map, s.id, 32768);
        if (r.ok && pi < 0) { *why = "no perception yet"; return false; }
        r.need(pi < 16384, "perception index");
        r.need(r.ptr(r.ptr(perc + pc_rows, "perception rows") + 8 * (uintptr_t)pi, "perception row") == s.row_at, "perception owner");
        uintptr_t precs = r.ptr(perc + pc_records, "perception records"), tstates = r.ptr(targ + tg_states, "targeting states");
        if (!r.ok) { *why = r.why; return false; }
        s.ai = le32(head, bh_ai);
        s.rec = rec;
        s.bi = (uint32_t)bi;
        s.pi = (uint32_t)pi;
        s.recs = recs;
        s.precs = precs;
        s.pbase = precs + (uintptr_t)pi * pc_size;
        s.tstates = tstates;
        s.tstate = tstates + (uintptr_t)s.slot * tg_state_size;
        return true;
    }

    /* every AI agent: the SEAF soldiers this game runs (steered), and every friendly NPC and sentry (bodies) */
    bool scan(int from)
    {
        using namespace layout;
        Rd r(&host);
        uintptr_t targ = r.ptr(g(targeting), "targeting"), beh = r.ptr(g(behaviours), "behaviours"), perc = r.ptr(g(perception), "perception");
        uint8_t counts[16];
        r.get(targ + tg_counts, counts, sizeof counts, "targeting counts");
        uint32_t total = le32(counts, 0), used = le32(counts, 12);
        r.need(used <= total && total <= 8192, "targeting counts");
        if (!r.ok) { fail(r.why); return false; }
        last_count = (int)used;
        if (from >= 0 && (uint32_t)from >= used) return true;
        uint32_t first = from >= 0 ? (uint32_t)from : 0;
        bool full = from < 0;
        std::vector<uint64_t>& rows = scan_rows;
        rows.resize(used - first);
        if (used > first) r.get(r.ptr(targ + tg_rows, "targeting rows") + 8 * (uintptr_t)first, rows.data(), 8 * (size_t)(used - first), "targeting rows");
        if (!r.ok) { fail(r.why); return false; }
        bool troop_seen[max_troops] = {}, post_seen[max_posts] = {}, soldier_seen[max_soldiers] = {};
        for (uint32_t i = first; i < used; i++) {
            uint64_t at = rows[i - first];
            uint8_t row[row_size];
            if (!user_ptr(at) || !soft_read(&host, (uintptr_t)at, row, sizeof row)) continue;
            uint64_t type = le64(row, 0);
            uint32_t id = le32(row, 8), unit = le32(row, 12);
            uint8_t kind = trooper_kind(type);
            if (kind || is_civilian(type)) {
                int k = -1, free_k = -1;
                for (int j = 0; j < max_troops; j++) {
                    if (troops[j].used && troops[j].id == id) { k = j; break; }
                    if (!troops[j].used && free_k < 0) free_k = j;
                }
                if (k < 0) k = free_k;
                if (k >= 0) {
                    if (!troops[k].used || troops[k].unit != unit) { troops[k] = Troop{}; troops[k].used = true; troops[k].id = id; troops[k].unit = unit; troops[k].civ = !kind; troops[k].t = -99; }
                    troop_seen[k] = true;
                }
            }
            const Sentry* sentry = sentry_of(type);
            if (sentry && !sentry->skip) {
                int k = -1, free_k = -1;
                for (int j = 0; j < max_posts; j++) {
                    if (posts[j].used && posts[j].id == id) { k = j; break; }
                    if (!posts[j].used && free_k < 0) free_k = j;
                }
                if (k < 0) k = free_k;
                if (k >= 0) {
                    if (!posts[k].used || posts[k].unit != unit || posts[k].def != sentry) { posts[k] = Post{}; posts[k].used = true; posts[k].id = id; posts[k].unit = unit; posts[k].def = sentry; }
                    post_seen[k] = true;
                }
            }
            const Def* def = def_of(kind);
            if (!def || !row_local(row)) continue;
            uint8_t key[17];
            row_key(row, key);
            Soldier* s = soldier_of(id, Soldier::live);
            if (s) soldier_seen[s - soldiers] = true;
            if (s && !s->moved && s->row_at == (uintptr_t)at && memcmp(s->row, key, 17) == 0) { set_role(*s); if (!wanted(*s)) drop(*s); continue; }
            fresh = Soldier{};
            fresh.def = def;
            fresh.id = id;
            fresh.unit = unit;
            fresh.row_at = (uintptr_t)at;
            fresh.slot = i;
            memcpy(fresh.row, key, 17);
            set_role(fresh);
            if (!wanted(fresh)) { if (s) drop(*s); continue; }
            const char* why = "";
            if (!build(fresh, targ, beh, perc, &why)) {
                if (s) drop(*s);
                if (notes < 24) { notes++; say("STEER_WAIT: %s %u is not steered: %s", def->name, id, why); }
                continue;
            }
            /* the same soldier, found again (his records moved, or lost within the last two minutes): his policy and the
             * enemies hidden from him carry over to where his perception record is now */
            Soldier* old = s ? s : soldier_of(id, Soldier::lost);
            if (old && old->unit == unit && trooper_kind(le64(old->row, 0)) == kind) {
                fresh.P = old->P;
                fresh.P.has_hold = false;
                memcpy(fresh.tag, old->tag, sizeof fresh.tag);
                fresh.eat_seen = old->eat_seen; fresh.eat_gone = old->eat_gone; fresh.eat_gone_t = old->eat_gone_t;
                fresh.ping_skip = old->ping_skip;
                fresh.struct_skip = old->struct_skip;
                if (old->def->eat >= 0) fresh.def = old->def;
                if (old->state == Soldier::live || old->keep_hidden) {
                    intptr_t shift = (intptr_t)(fresh.pbase - old->pbase);
                    fresh.nhidden = old->nhidden;
                    for (int k = 0; k < old->nhidden; k++) {
                        fresh.hidden[k] = old->hidden[k];
                        fresh.hidden[k].mask_at += (uintptr_t)shift;
                        fresh.hidden[k].entry += (uintptr_t)shift;
                    }
                }
            } else {
                snprintf(fresh.tag, sizeof fresh.tag, "%s %u", def->name, id);
                stats.steered++;
                if (notes < 24) { notes++; say("STEER_SOLDIER: %s is steered (AI %u%s)", fresh.tag, fresh.ai, fresh.hunter ? ", Tank Hunter" : fresh.squad ? ", custom squad" : ""); }
            }
            Soldier* place = old;
            if (!place) for (auto& candidate : soldiers) if (candidate.state == Soldier::unused) { place = &candidate; break; }
            if (!place) {   /* full: the longest-lost one goes (its masks cannot be followed any more) */
                for (auto& candidate : soldiers)
                    if (candidate.state == Soldier::lost && (!place || candidate.lost_at < place->lost_at)) place = &candidate;
            }
            if (!place) continue;
            fresh.state = Soldier::live;
            *place = fresh;
            soldier_seen[place - soldiers] = true;
        }
        if (!full) return true;
        for (int k = 0; k < max_troops; k++) if (troops[k].used && !troop_seen[k]) troops[k].used = false;
        for (int k = 0; k < max_posts; k++) if (posts[k].used && !post_seen[k]) posts[k].used = false;
        for (int k = 0; k < max_soldiers; k++) {
            Soldier& s = soldiers[k];
            if (s.state == Soldier::live && !soldier_seen[k]) drop(s);
            if (s.state == Soldier::lost && t - s.lost_at > 120) s = Soldier{};
        }
        return true;
    }
    void fail(const char* why)
    {
        stats.read_failures++;
        if (why != last_error) { last_error = why; if (notes < 48) { notes++; say("STEER_READ: %s", why); } }
    }

    /* ---- the Helldivers ---- */
    void find_players()
    {
        using namespace layout;
        players_next = t + 0.25;
        Rd r(&host);
        uintptr_t pm = r.ptr(g(players), "players"), em = r.ptr(g(entities), "entities");
        uint32_t count = r.u32(pm + 132, "player count");
        r.need(count <= 4, "player count");
        uintptr_t rows = entity_rows(em);
        if (!r.ok || !rows) return;
        if (count == 0) { me.ok = false; nmates = 0; return; }
        MapHead net;
        if (!map_head(r, em + em_network_map, 1048576, net)) return;
        me.ok = false;
        int previous = nmates;
        Mate next[max_mates]{};
        int nfound = 0;
        /* all four slots, wherever the players sit: an empty one holds 0x7FFF. (The u32 at +136 is not a slot count:
         * heavy_seaf_presence.cpp reads it as the local player's index, so it cannot bound this loop.) */
        for (uint32_t slot = 0; slot < 4; slot++) {
            uint32_t network = 0;
            if (!soft_read(&host, pm + 936 + 32 * (uintptr_t)slot, &network, 4) || network == 0x7FFF) continue;
            Rd q(&host);
            int64_t index = map_probe(q, net, network, true);
            if (!q.ok || index < 0 || (uint64_t)index >= cfg.rows) continue;
            uint8_t row[row_size];
            if (!soft_read(&host, rows + (uintptr_t)index * row_size, row, sizeof row)) continue;
            uint32_t unit = le32(row, 12);
            if (unit == 0 || unit == 0xFFFFFFFFu || le32(row, 16) != network) continue;
            bool vehicle = le64(row, 0) != avatar_type;
            if (row_local(row) && !me.ok) { me.ok = true; me.unit = unit; me.vehicle = vehicle; }
            else if (nfound < max_mates) {
                Mate& m = next[nfound++];
                m.unit = unit; m.network = network; m.vehicle = vehicle;
                for (int j = 0; j < previous; ++j)
                    if (mates[j].unit == unit && mates[j].network == network && mates[j].vehicle == vehicle)
                        { m = mates[j]; break; }
            }
        }
        memcpy(mates, next, sizeof mates);
        nmates = nfound;
    }
    /* the Helldivers' bodies (the host's own first), with a short look-ahead where a teammate runs: his place arrives
     * in network steps, so his speed is taken between changes of place and smoothed */
    void people_bodies(const double** me_at)
    {
        double* mine = me_pos;
        people.clear();
        *me_at = nullptr;
        if (me.ok && unit_position(me.unit, mine, nullptr, true)) {
            *me_at = mine;
            people.push_back(me.vehicle ? body_at(mine, 0, 3.8, 1.0, who_you, 0) : body_at(mine, body_bottom, body_top, 0, who_you, 0));
        }
        for (int k = 0; k < nmates; k++) {
            Mate& m = mates[k];
            double p[3];
            if (!unit_position(m.unit, p, nullptr, true)) continue;
            const double bottom = m.vehicle ? 0 : body_bottom;
            const double top = m.vehicle ? 3.8 : body_top;
            const double margin = m.vehicle ? 1.0 : 0.1;
            if (!m.has) { m.has = true; m.has_vel = false; memcpy(m.p, p, sizeof p); m.t = t; }
            else if (p[0] != m.p[0] || p[1] != m.p[1] || p[2] != m.p[2]) {
                double dt = t - m.t;
                if (dt > 0.004 && dt < 0.3) {
                    double v[3] = {(p[0] - m.p[0]) / dt, (p[1] - m.p[1]) / dt, (p[2] - m.p[2]) / dt};
                    if (dot3(v, v) < (m.vehicle ? 1600 : 225)) {
                        if (m.has_vel) for (int a = 0; a < 3; a++) m.vel[a] = m.vel[a] * 0.5 + v[a] * 0.5;
                        else { memcpy(m.vel, v, sizeof v); m.has_vel = true; }
                    } else m.has_vel = false;
                } else m.has_vel = false;
                memcpy(m.p, p, sizeof p);
                m.t = t;
            } else if (t - m.t > 0.3) m.has_vel = false;
            people.push_back(body_at(p, bottom, top, margin, who_mate, 0));
            if (m.has_vel && m.vel[0] * m.vel[0] + m.vel[1] * m.vel[1] > 1) {
                double ahead[3] = {p[0] + m.vel[0] * 0.2, p[1] + m.vel[1] * 0.2, p[2] + m.vel[2] * 0.2};
                people.push_back(body_at(ahead, bottom, top, margin, who_mate, 0));
            }
        }
    }
    /* SEAF soldiers and civilians within 250 m of the host, ten times a second, with a look-ahead for the running ones */
    void troop_bodies(const double* me_at)
    {
        friends = people;
        std::vector<Body>& kept = troop_kept;
        if (t >= troops_next) {
            troops_next = t + 0.1;
            kept.clear();
            for (auto& q : troops) {
                if (!q.used) continue;
                double p[3];
                bool has = unit_position(q.unit, p);
                if (has && me_at && (p[0] - me_at[0]) * (p[0] - me_at[0]) + (p[1] - me_at[1]) * (p[1] - me_at[1]) > 250.0 * 250.0) { has = false; q.has_at = false; }
                if (!has) continue;
                double dt = t - q.t;
                if (q.has_at && dt > 0.02 && dt < 0.5) { for (int a = 0; a < 3; a++) q.v[a] = (p[a] - q.at[a]) / dt; q.has_v = true; }
                else if (!(q.has_at && dt <= 0.02)) q.has_v = false;
                memcpy(q.at, p, sizeof p);
                q.has_at = true;
                q.t = t;
                uint8_t who = q.civ ? who_civilian : who_seaf;
                kept.push_back(body_at(p, body_bottom, body_top, 0.2, who, q.id));
                double v2 = q.v[0] * q.v[0] + q.v[1] * q.v[1];
                if (q.has_v && v2 > 1 && v2 < 144) {
                    double ahead[3] = {p[0] + q.v[0] * 0.25, p[1] + q.v[1] * 0.25, p[2]};
                    kept.push_back(body_at(ahead, body_bottom, body_top, 0.2, who, q.id));
                }
            }
        }
        friends.insert(friends.end(), kept.begin(), kept.end());
    }
    /* sentries stand still once landed: each one's place is read once a second */
    void sentry_bodies()
    {
        if (t < posts_next) return;
        posts_next = t + 0.25;
        sentries.clear();
        for (auto& q : posts) {
            if (!q.used) continue;
            if (t >= q.next) {
                q.next = t + 1.0;
                q.has_body = unit_position(q.unit, q.at);
                q.h = q.def->height > 0 ? q.def->height : 1.8;
            }
            if (q.has_body) sentries.push_back(body_at(q.at, 0.3, q.h, 0.5, who_sentry, q.id));
        }
    }

    /* ---- reading one soldier ---- */
    bool read_soldier(Soldier& s, const char** why)
    {
        using namespace layout;
        Sight& st = s.st;
        uint8_t row[row_size], key[17], rec[160];
        if (!soft_read(&host, s.row_at, row, sizeof row)) { *why = "gone"; return false; }
        row_key(row, key);
        if (memcmp(key, s.row, 17) != 0 || le32(row, 8) != s.id) { *why = "gone"; return false; }
        if (!soft_read(&host, s.rec, rec, sizeof rec) || le32(rec, bh_ai) != s.ai || le32(rec, bh_entity) != s.id) { *why = "gone"; return false; }
        if (!unit_position(s.unit, st.base)) { *why = "no position"; return false; }
        st.muzzle[0] = st.base[0]; st.muzzle[1] = st.base[1]; st.muzzle[2] = st.base[2] + muzzle_up;
        if (!soft_read(&host, s.pbase, record, sizeof record)) { *why = "perception unreadable"; return false; }
        Cand all[max_cand];
        int n = parse_candidates(record, s.pbase, st.muzzle, [this](uint32_t id) { return entity_info(id); }, all);
        if (n < 0) { *why = "perception record changing"; return false; }
        st.target = le32(rec, bh_target);
        st.step = le32(rec, bh_step);
        st.deadline = le64(rec, bh_deadline);
        /* his friends in his list (who he follows, heals or covers) are never enemies: left out, never hidden; while one
         * is his "target" he is left alone */
        st.n = 0;
        st.friend_target = 0;
        for (int i = 0; i < n; i++) {
            bool friendly = all[i].has_kind && (all[i].kind == avatar_type || trooper_kind(all[i].kind) || is_civilian(all[i].kind));
            if (friendly) { if (all[i].id == st.target) st.friend_target = st.target; }
            else st.c[st.n++] = all[i];
        }
        if (st.friend_target) st.target = 0;
        uint8_t ts[32];
        bool got = st.target != 0 && soft_read(&host, s.tstate, ts, sizeof ts);
        st.synced = got && le32(ts, 0) == st.target && rec[bh_engaged] == 1 && (le32(rec, bh_flags) & 1);
        st.has_aim = false;
        if (st.synced) {
            double x = lef(ts, 20), y = lef(ts, 24), z = lef(ts, 28); /* where he actually aims, lead included */
            if (finite3(x, y, z) && (x != 0 || y != 0 || z != 0)) { st.aim[0] = x; st.aim[1] = y; st.aim[2] = z; st.has_aim = true; }
        }
        st.cur = -1;
        st.dups = false;
        for (int i = 0; i < st.n; i++) {
            if (st.c[i].id == st.target) st.cur = i;
            for (int j = 0; j < i && !st.dups; j++) if (st.c[j].id == st.c[i].id) st.dups = true;
        }
        st.aboard = 0;
        return true;
    }

    /* ---- Friendly Fire Safety: which enemies he must not shoot right now ---- */
    static bool pickable(const Sight& st, const Cand& c) { return c.eligible || c.mask == blank_mask || c.id == st.target; }
    static bool in_play(const Sight& st, const Cand& c) { return c.alive || c.mask == blank_mask || c.id == st.target; }
    static bool open(const Cand& c) { return c.eligible || (c.mask == blank_mask && c.alive && c.score > 0); }
    uint64_t unsafe_for(Soldier& s, const std::vector<Body>& nearby, const std::vector<Body>& posts_now)
    {
        Sight& st = s.st;
        const double* m = st.muzzle;
        size_t total = nearby.size() + posts_now.size();
        reach.resize(total);
        auto body = [&](size_t i) -> const Body& { return i < nearby.size() ? nearby[i] : posts_now[i - nearby.size()]; };
        for (size_t i = 0; i < total; i++) {
            const Body& b = body(i);
            double mid[3] = {b.at[0], b.at[1], b.at[2] + body_mid};
            reach[i] = sqrt(dist2(mid, m));
        }
        uint64_t unsafe = 0;
        st.unsafe_target = false;
        for (int ci = 0; ci < st.n; ci++) {
            const Cand& c = st.c[ci];
            st.why[ci] = who_none;
            st.checked[ci] = false;
            st.gap[ci] = INFINITY;
            if (!c.has_pos || !pickable(st, c)) continue;
            st.checked[ci] = true;
            double to_enemy = sqrt(dist2(c.pos, m)), closest = INFINITY;
            double low[3] = {c.pos[0], c.pos[1], c.pos[2] + aim_low}, high[3] = {c.pos[0], c.pos[1], c.pos[2] + aim_high};
            for (size_t i = 0; i < total && st.why[ci] == who_none; i++) {
                const Body& b = body(i);
                if ((b.entity && b.entity == s.id) || reach[i] >= to_enemy + 3) continue;
                double margin = line_width + line_spread * reach[i] + b.extra;
                double d = fmin(segment_distance(m, low, b.lo, b.hi), segment_distance(m, high, b.lo, b.hi));
                if (c.id == st.target && st.has_aim) d = fmin(d, segment_distance(m, st.aim, b.lo, b.hi));
                d -= margin;
                if (d < closest) closest = d;
                if (closest < 0) st.why[ci] = b.who;
            }
            st.gap[ci] = closest;
            if (st.why[ci] != who_none) unsafe |= 1ull << ci;
        }
        unsafe = same_id(st, unsafe);
        /* his target when the enemy itself could not be checked (gone from his list, or without a position): the line
         * to where he aims, so a friend on it is never left unchecked */
        bool checked = false;
        for (int ci = 0; ci < st.n; ci++) if (st.c[ci].id == st.target && st.checked[ci]) checked = true;
        if (st.target != 0 && !checked && st.has_aim)
            for (size_t i = 0; i < total; i++) {
                const Body& b = body(i);
                if (b.entity && b.entity == s.id) continue;
                if (segment_distance(m, st.aim, b.lo, b.hi) - (line_width + line_spread * reach[i] + b.extra) < 0) {
                    st.unsafe_target = true;
                    unsafe |= id_mask(st, st.target);
                    break;
                }
            }
        return unsafe;
    }
    static bool gap_of(const Sight& st, uint32_t id, double* gap)
    {
        for (int i = st.n - 1; i >= 0; i--) if (st.c[i].id == id && st.checked[i]) { *gap = st.gap[i]; return true; }
        return false;
    }
    static bool why_of(const Sight& st, uint32_t id)
    {
        for (int i = st.n - 1; i >= 0; i--) if (st.c[i].id == id && st.why[i] != who_none) return true;
        return id == st.target && st.unsafe_target;
    }
    static bool unsafe_now(const Soldier& s, uint32_t id) { return why_of(s.st, id) || s.P.unsafe_seen.get(id); }

    /* ---- armor and priority ---- */
    static int penetration(const Soldier& s) { return s.squad ? 10 : s.def->pen; } /* a re-equipped soldier's weapon is not the table's */
    static bool cannot_hurt(const Soldier& s, const Cand& c)
    {
        const Armor* a = c.has_kind ? armor_of(c.kind) : nullptr;
        if (!a) return false;
        if (a->skip) return true;   /* dropships: nobody shoots them */
        if (a->legs && a->legs <= penetration(s)) return false;
        return a->av > penetration(s);
    }
    static bool prefers_heavy(const Soldier& s) { return s.hunter || s.def->prefer_heavy; }
    /* 1: heavy armor worth going for first. A Tank Hunter takes all of it; a specialist what is worth the EAT */
    static int heavy_tier(const Soldier& s, const Cand& c)
    {
        const Armor* a = c.has_kind ? armor_of(c.kind) : nullptr;
        return a && a->av >= 4 && !a->skip && (s.hunter || !a->no_eat) ? 1 : 0;
    }
    static bool near_any(const std::vector<Body>& bodies, const Cand& c, double r2)
    {
        if (!c.has_pos) return false;
        for (const auto& b : bodies) if (dist2(b.at, c.pos) < r2) return true;
        return false;
    }

    /* ---- deciding ---- */
    Request kick(Soldier& s, uint64_t hide, uint32_t block_id, uint8_t reason)
    {
        Policy& P = s.P;
        const Sight& st = s.st;
        bool deaf = st.step == layout::step_busy; /* a step in which the game does not choose again when asked */
        if (st.target != 0 && P.has_kicked && P.kicked == st.target && P.kick_reason == reason) { if (!deaf) P.ignored++; }
        else { P.has_kicked = true; P.kicked = st.target; P.ignored = 0; P.kick_reason = reason; }
        P.has_hold = true;
        P.hold_target = st.target;
        P.hold_block = block_id;
        P.hold_until = t + 0.25;
        P.hold_reason = reason;
        P.hold_deaf = deaf;
        P.last_kick = t;
        Request q;
        q.block = hide | id_mask(st, block_id);
        q.kick = true;
        q.reason = reason;
        return q;
    }
    /* off his target for any reason but safety: asked to choose again only when there is something else to pick (asked
     * with nothing to pick, the game gives him a fresh second of firing at nothing); otherwise it is only hidden */
    Request drop_target(Soldier& s, uint64_t hide, uint8_t reason)
    {
        const Sight& st = s.st;
        for (int i = 0; i < st.n; i++)
            if (st.c[i].id != st.target && open(st.c[i]) && !(hide >> i & 1)) return kick(s, hide, st.target, reason);
        Request q;
        q.block = hide;
        q.reason = reason;
        return q;
    }
    Request plan(Soldier& s, const std::vector<Body>& nearby, const std::vector<Body>& posts_now)
    {
        using namespace layout;
        Policy& P = s.P;
        Sight& st = s.st;
        uint32_t target = st.target;
        const bool full = !s.lite;
        if (P.has_kicked && target != 0 && target != P.kicked) { P.has_kicked = false; P.ignored = 0; }
        uint64_t unsafe_at_once = 0;
        if (full) {
            unsafe_at_once = unsafe_for(s, nearby, posts_now);
            for (int i = 0; i < st.n; i++) if (unsafe_at_once >> i & 1) P.unsafe_seen.set(st.c[i].id, t);
            if (st.unsafe_target) P.unsafe_seen.set(target, t);
            for (int k = 0; k < P.unsafe_seen.n;) if (t - P.unsafe_seen.v[k] >= 0.3) P.unsafe_seen.del(P.unsafe_seen.id[k]); else k++;
        } else {
            st.unsafe_target = false;
            for (int i = 0; i < st.n; i++) { st.why[i] = who_none; st.checked[i] = false; st.gap[i] = INFINITY; }
        }
        bool unsafe_target = has_id(st, unsafe_at_once, target) || (target != 0 && st.unsafe_target);
        if (target != P.on_target) { P.on_target = target; P.on_fire = 0; }
        if (target != 0 && st.synced) P.on_fire += st.dt;

        /* one pass: U unsafe (lingering 0.3 s), N armor he cannot hurt, O out of sight, D aboard a dropship */
        bool firing = st.step == step_fire;
        uint64_t U = 0, N = 0, O = 0, D = 0, Q = 0;
        double ships[max_cand][3];
        int nships = 0;
        for (int i = 0; i < st.n && full; i++) {
            const Cand& c = st.c[i];
            double seen_t, gap;
            if (P.unsafe_seen.get(c.id, &seen_t) && t - seen_t < 0.3 && (!gap_of(st, c.id, &gap) || gap < 0.3) && pickable(st, c)) U |= 1ull << i;
            if (in_play(st, c)) {
                if (cannot_hurt(s, c)) N |= 1ull << i;
                /* behind a wall or cover: hidden while it is; his target gets a short grace while he only turns to it */
                if (!c.visible && (c.id != target || firing || c.memory <= 0.6)) O |= 1ull << i;
            }
            const Armor* a = c.has_kind ? armor_of(c.kind) : nullptr;
            if (a && a->skip && a->av < 10 && c.has_pos) memcpy(ships[nships++], c.pos, sizeof ships[0]);
        }
        U = same_id(st, U); N = same_id(st, N); O = same_id(st, O);
        /* still aboard a dropship: nearby its body and well above him (not the troops it has just set down) */
        for (int i = 0; i < st.n && nships; i++) {
            const Cand& c = st.c[i];
            if (!c.has_pos || c.pos[2] < st.base[2] + 5) continue;
            const Armor* a = c.has_kind ? armor_of(c.kind) : nullptr;
            if (a && a->skip) continue;
            for (int k = 0; k < nships; k++) {
                double dx = c.pos[0] - ships[k][0], dy = c.pos[1] - ships[k][1], dz = c.pos[2] - ships[k][2];
                if (dx * dx + dy * dy <= 14 * 14 && dz >= -12 && dz <= 4) { D |= 1ull << i; break; }
            }
        }
        D = same_id(st, D);
        st.aboard = D;
        /* armor he cannot hurt is skipped only while there is something else to shoot */
        if (N) {
            bool other = false;
            for (int i = 0; i < st.n && !other; i++)
                other = st.c[i].visible && open(st.c[i]) && in_play(st, st.c[i]) && !((N | U | O | D) >> i & 1);
            if (!other) N = 0;
        }
        /* priority: heavy armor first for specialists and Tank Hunters, the closest first for everyone else. An enemy
         * right at him (8 m) comes before everything; one within 8 m of a Helldiver is never pushed back */
        if (full || s.hunter) {
            bool heavy = prefers_heavy(s);
            uint64_t close = 0;
            bool has_want = false;
            double want = 0;
            for (int i = 0; i < st.n; i++) {
                const Cand& c = st.c[i];
                if (!(c.visible && open(c)) || ((U | N | O | D) >> i & 1)) continue;
                if (c.has_pos && dist2(c.pos, st.base) < 64) close |= 1ull << i;
                else if (!close && c.has_pos && c.has_d2 && c.d2 <= 100.0 * 100.0) {
                    if (!heavy) { if (!has_want || c.d2 < want) { want = c.d2; has_want = true; } }
                    else if (c.has_kind) { int k = heavy_tier(s, c); if (!has_want || k > want) { want = k; has_want = true; } }
                }
            }
            close = same_id(st, close);
            for (int i = 0; i < st.n; i++) {
                const Cand& c = st.c[i];
                if (!c.has_pos || !pickable(st, c) || near_any(people, c, 64)) continue;
                if (close) { if (!(close >> i & 1)) Q |= 1ull << i; }
                else if (!has_want || ((U | N) >> i & 1)) continue;
                else if (!heavy) {
                    double d = sqrt(want), limit = c.id == target ? d + 4 : d + 3;
                    if (c.has_d2 && c.d2 > limit * limit) Q |= 1ull << i;
                } else if (c.has_kind && heavy_tier(s, c) < want) Q |= 1ull << i;
            }
            Q = same_id(st, Q);
        }
        /* an enemy he was steered off because it died stays hidden while its entry is still listed and not alive (up to
         * 1.5 s), so the game cannot pick the body again */
        uint64_t dead = 0;
        for (int k = 0; k < P.dead.n;) {
            uint32_t id = P.dead.id[k];
            bool alive = false;
            for (int i = 0; i < st.n; i++) if (st.c[i].id == id && st.c[i].alive) alive = true;
            if (t < P.dead.v[k] && !alive) { dead |= id_mask(st, id); k++; }
            else P.dead.del(id);
        }
        uint64_t hide = U | N | Q | O | D | dead;
        uint32_t previous = P.prev_target;
        P.prev_target = target;
        Request none;
        none.block = hide;
        if (full) {
            /* his target just died: choose again now instead of firing at the body until his timer runs out */
            const Cand* cur = st.cur >= 0 ? &st.c[st.cur] : nullptr;
            bool same_lost = P.has_lost_target && P.lost_target == target;
            if (target != 0 && !(cur && cur->alive) && t - P.lost_t >= (same_lost ? 0.2 : 0.1) && st.step != step_busy && (!same_lost || P.lost_again < 2)) {
                if (same_lost) P.lost_again++;
                else { P.has_lost_target = true; P.lost_target = target; P.lost_again = 0; }
                P.lost_t = t;
                P.lost_tries = 0;
                P.dead.set(target, t + 1.5);
                bool any = false;
                for (int i = 0; i < st.n && !any; i++) any = st.c[i].id != target && open(st.c[i]) && !(hide >> i & 1);
                if (!any) { Request q; q.block = hide | id_mask(st, target); q.reason = r_target_lost; return q; }
                return kick(s, hide | id_mask(st, target), target, unsafe_target ? r_safety : r_target_lost);
            }
            if (target == 0 && previous != 0) { P.has_lost_from = true; P.lost_from = previous; P.lost_tries = 0; }
            if (target != 0) P.has_lost_from = false;
            if (target == 0 && P.has_lost_from && st.step == step_fire && P.lost_tries < 2 && t - P.lost_t >= 0.15) {
                /* the game cleared his target but he is still in his firing step */
                uint64_t now = 0;
                bool any = false;
                if (clock_now(&now) && st.deadline > now) for (int i = 0; i < st.n && !any; i++) any = open(st.c[i]) && !(hide >> i & 1);
                P.lost_t = t;
                P.lost_tries++;
                Request q;
                q.block = hide;
                q.reason = r_target_lost;
                if (any) q.kick = true; else q.release = P.lost_from;
                return q;
            }
        }
        /* a hold for any other reason never delays a safety stop; a safety ask made in a step that ignores asks is made
         * again the moment that step ends */
        bool deaf_over = P.has_hold && P.hold_deaf && P.hold_reason == r_safety && st.step != step_busy;
        if (P.has_hold && target == P.hold_target && t < P.hold_until && !(unsafe_target && P.hold_reason != r_safety) && !deaf_over) {
            Request q;
            q.block = hide | id_mask(st, P.hold_block);
            q.reason = P.hold_reason;
            return q;
        }
        P.has_hold = false;
        if (target != 0) {
            if (unsafe_target) return kick(s, hide, target, r_safety);
            if (st.step == step_busy) return none;
            if (has_id(st, D, target)) return drop_target(s, hide, r_dropship);
            if (has_id(st, O, target)) return drop_target(s, hide, r_out_of_sight);
            if (has_id(st, N, target)) return drop_target(s, hide, r_cannot_hurt);
            if (has_id(st, Q, target) && t - P.prio_t >= 0.5) { P.prio_t = t; return drop_target(s, hide, r_priority); }
        }
        /* he stood down for someone's safety and has nothing: the moment something is safe, he chooses right away */
        if (U) P.safety_seen = t;
        if (full && target == 0 && t - P.safety_seen < 2.0 && t - P.last_kick >= 0.1)
            for (int i = 0; i < st.n; i++) if (open(st.c[i]) && !(hide >> i & 1)) return kick(s, hide, 0, r_resume);
        return none;
    }

    /* ---- his gun: the weapon in his hands and where it really points ---- */
    bool weapon_of(uint32_t id, Gun* out)
    {
        using namespace layout;
        uintptr_t wm = soft_ptr(&host, g(weapons));
        if (!wm) return false;
        Rd r(&host);
        int64_t index = map_find(r, wm + wp_map, id, 32768, true);
        if (!r.ok || index < 0 || index >= 16384) return false;
        uintptr_t rows = soft_ptr(&host, wm + wp_rows), row_at = rows ? soft_ptr(&host, rows + 8 * (uintptr_t)index) : 0;
        uint8_t row[row_size], rec[228];
        if (!row_at || !soft_read(&host, row_at, row, sizeof row) || le32(row, 8) != id) return false;
        *out = Gun{};
        out->id = id;
        out->unit = le32(row, 12);
        out->kind = le64(row, 0);
        uintptr_t records = soft_ptr(&host, wm + wp_records);
        if (records && soft_read(&host, records + (uintptr_t)index * wp_size, rec, sizeof rec)) {
            uint32_t count = le32(rec, 216), which = le32(rec, 220);
            if (count > 0 && count <= 24 && which < count) {
                uint32_t node = le32(rec, 120 + 4 * (size_t)which);
                if (node < 1024) { out->node = node; out->has_node = true; }
            }
        }
        return true;
    }
    int64_t in_hand(const Soldier& s)
    {
        using namespace layout;
        if (hand.frame != frame) {
            hand.frame = frame;
            Rd r(&host);
            hand.mgr = r.ptr(g(wielder), "wielder");
            hand.rows = r.ptr(hand.mgr + wl_rows, "wielder rows");
            hand.ok = r.ok && map_head(r, hand.mgr + wl_map, 32768, hand.head);
        }
        if (!hand.ok) return -1;
        Rd r(&host);
        int64_t index = map_probe(r, hand.head, s.id, true);
        uint32_t weapon = 0;
        if (!r.ok || index < 0 || index >= 16384 || !soft_read(&host, hand.rows + (uintptr_t)index * wl_size, &weapon, 4)) return -1;
        return weapon;
    }
    void track_gun(Soldier& s)
    {
        if (t < s.gun_next && (s.def->eat != 1 || in_hand(s) == s.gun_id)) return;
        s.gun_next = t + 0.25;
        int64_t id = in_hand(s);
        if (id != s.gun_id || (id > 0 && !s.has_gun)) {
            s.gun_id = id;
            s.has_gun = id > 0 && id <= 0xFFFFFFFFll && weapon_of((uint32_t)id, &s.gun);
        }
        if (s.def->eat < 0) return;
        /* a specialist: does he still carry the EAT? In his hands, or one of the two weapon entities made right after
         * him, still on him */
        bool has = s.has_gun && s.gun.kind == eat_type;
        for (uint32_t k = 1; k <= 2 && !has; k++) {
            Gun w;
            double mine[3], its[3];
            if (weapon_of(s.id + k, &w) && w.kind == eat_type && unit_position(s.unit, mine) && unit_position(w.unit, its) && dist2(mine, its) < 6.25) has = true;
        }
        if (has) { s.eat_seen = true; s.eat_gone = false; }
        else if (s.eat_seen && !s.eat_gone) { s.eat_gone = true; s.eat_gone_t = t; }
    }
    bool gun_pose(Soldier& s)
    {
        double at[3];
        uintptr_t pose = 0;
        return s.has_gun && s.gun.has_node && unit_position(s.gun.unit, at, &pose) && part_pose(pose, s.gun.node, s.gun_m, s.gun_axes);
    }
    int axis_of(uint64_t kind) const
    {
        for (int k = 0; k < naxes; k++) if (axes[k].kind == kind) return k;
        return -1;
    }
    /* which axis is the barrel is learned per weapon type while a soldier aims steadily at his target: 40 samples
     * spread over 30 degrees, the best axis matching 0.95 or better on average */
    void learn_barrel(uint64_t kind, const double gun_axes[3][3], const double* aim_dir)
    {
        int k = 0;
        while (k < nlearn && learn[k].kind != kind) k++;
        if (k == nlearn) {
            if (nlearn == 24) return;
            learn[nlearn++] = Learn{kind, {0, 0, 0, 0, 0, 0}, {aim_dir[0], aim_dir[1], aim_dir[2]}, 1, 0, 0};
        }
        Learn& L = learn[k];
        if (L.tries >= 5) return;
        for (int a = 0; a < 3; a++) { double c = dot3(gun_axes[a], aim_dir); L.sums[2 * a] += c; L.sums[2 * a + 1] -= c; }
        L.n++;
        L.spread = fmin(L.spread, dot3(L.d0, aim_dir));
        if (L.n < 40 || L.spread > 0.87) return;
        int best = 0;
        for (int i = 1; i < 6; i++) if (L.sums[i] > L.sums[best]) best = i;
        double mean = L.sums[best] / L.n;
        L.tries++;
        if (mean >= 0.95) {
            int a = axis_of(kind);
            if (a < 0 && naxes < 24) a = naxes++;
            if (a >= 0) { axes[a] = Axis{kind, best / 2 + 1, best % 2 == 0 ? 1 : -1, false}; say("STEER_BARREL: weapon %016llx: axis %d%s (match %.3f)", (unsigned long long)kind, axes[a].axis, axes[a].sign > 0 ? "+" : "-", mean); }
        }
        int tries = L.tries;
        L = Learn{kind, {0, 0, 0, 0, 0, 0}, {aim_dir[0], aim_dir[1], aim_dir[2]}, 1, 0, tries};
    }
    static bool stagger_step(uint32_t step)
    {
        for (uint32_t one : layout::step_stagger) if (one == step) return true;
        return false;
    }
    /* does his barrel's line (60 m, or just past his target) pass a friend? */
    bool gun_on_friend(Soldier& s)
    {
        Sight& st = s.st;
        s.staggered = stagger_step(st.step);
        if (friends.empty() && sentries.empty()) return false;
        if (st.target == 0 && !s.staggered) return false; /* no target: he is not firing */
        if (!gun_pose(s)) return false;
        int a = axis_of(s.gun.kind);
        bool aiming = st.target != 0 && st.synced && st.has_aim && !st.aboard && !s.staggered;
        double aim_dir[3];
        if (aiming && (a < 0 || axes[a].preset) && unit3(st.aim[0] - s.gun_m[0], st.aim[1] - s.gun_m[1], st.aim[2] - s.gun_m[2], aim_dir))
            learn_barrel(s.gun.kind, s.gun_axes, aim_dir);
        if (a < 0) return false;
        double barrel[3];
        for (int i = 0; i < 3; i++) barrel[i] = s.gun_axes[axes[a].axis - 1][i] * axes[a].sign;
        const double* m = s.gun_m;
        double length = 60;
        if (st.cur >= 0 && st.c[st.cur].has_pos) length = fmin(60.0, sqrt(dist2(st.c[st.cur].pos, m)) + 3);
        double far_end[3] = {m[0] + barrel[0] * length, m[1] + barrel[1] * length, m[2] + barrel[2] * length};
        for (int pass = 0; pass < 2; pass++)
            for (const Body& b : pass == 0 ? friends : sentries) {
                if (b.entity && b.entity == s.id) continue;
                double chest[3] = {b.at[0] - m[0], b.at[1] - m[1], b.at[2] + 1 - m[2]}, along = dot3(chest, barrel);
                if (along > 0.3 && along < length && segment_distance(m, far_end, b.lo, b.hi) < 0.35 + b.extra) return true;
            }
        return false;
    }
    /* between full checks: is his barrel's line, as it is now, anywhere nearby a friend (1 m more margin)? */
    bool gun_watch(Soldier& s)
    {
        if (!s.has_gun || !gun_pose(s)) return true;
        int a = axis_of(s.gun.kind);
        if (a < 0) return true;
        double barrel[3];
        for (int i = 0; i < 3; i++) barrel[i] = s.gun_axes[axes[a].axis - 1][i] * axes[a].sign;
        const double* m = s.gun_m;
        double far_end[3] = {m[0] + barrel[0] * 60, m[1] + barrel[1] * 60, m[2] + barrel[2] * 60};
        for (int pass = 0; pass < 2; pass++)
            for (const Body& b : pass == 0 ? friends : sentries) {
                if (pass == 0 && b.entity && b.entity == s.id) continue;
                double chest[3] = {b.at[0] - m[0], b.at[1] - m[1], b.at[2] + 1 - m[2]}, along = dot3(chest, barrel);
                if (along > -1 && along < 62 && segment_distance(m, far_end, b.lo, b.hi) < 1.35 + b.extra) return true;
            }
        return false;
    }
    /* what a specialist may spend the EAT on: armor 4 and up that is worth it, or a structure it destroys */
    static bool eat_worthy(const Cand& c)
    {
        if (!c.has_kind) return false;
        if (const Armor* a = armor_of(c.kind)) return a->av >= 4 && !a->skip && !a->no_eat;
        return named(eat_structures, c.kind) != nullptr;
    }
    static bool eat_in_hand(const Soldier& s) { return s.def->eat == 1 && s.has_gun && s.gun.kind == eat_type; }

    /* ---- pings: a pinged enemy's spot record is flagged, with the clock's low word at the ping ---- */
    Pinged* pinged_of(uint32_t id)
    {
        for (auto& p : pinged) if (p.used && p.id == id) return &p;
        return nullptr;
    }
    void refresh_pings(const double* me_at)
    {
        using namespace layout;
        if (t < ping_next) return;
        ping_next = t + 0.25;
        uintptr_t mgr = soft_ptr(&host, g(spotted));
        Rd r(&host);
        MapHead head;
        uint64_t now = 0;
        if (!mgr || !map_head(r, mgr + sp_map, 65536, head) || !clock_now(&now)) return;
        uintptr_t rows = soft_ptr(&host, mgr + sp_rows);
        if (!rows) return;
        // A zero slot is unused. Store id+1 in 64 bits to include both sentinel IDs.
        static_assert(max_soldiers * max_cand < 4096);
        uint64_t seen[4096] = {};
        auto slot = [&](uint32_t id) -> uint64_t& {
            unsigned i = (id * 2654435761u) >> 20;
            while (seen[i] && seen[i] != (uint64_t)id + 1) i = (i+1) & 4095;
            return seen[i];
        };
        for (auto& s : soldiers) {
            if (s.state != Soldier::live || !s.has_sight || !me_at || dist2(s.st.base, me_at) > 2500) continue;
            for (int i = 0; i < s.st.n; i++) {
                uint32_t id = s.st.c[i].id;
                auto& entry = slot(id);
                if (entry) continue;
                entry = (uint64_t)id + 1;
                Rd q(&host);
                int64_t index = map_probe(q, head, id, true);
                uint8_t row[sp_size];
                bool got = q.ok && index >= 0 && index < 65536 && soft_read(&host, rows + (uintptr_t)index * sp_size, row, sizeof row);
                Pinged* known = pinged_of(id);
                uint32_t word = got ? le32(row, 8) : 0;
                if (!(got && row[16] == 1 && word != 0)) { if (known) known->used = false; continue; }
                double age = (double)(uint32_t)((uint32_t)now - word) / 1e6;
                /* a ping seen expired is never taken again: the clock's low word comes round every 71.6 minutes */
                bool expired = false;
                for (int k = 0; k < nping_dead; k++) if (ping_dead[k].id == id && ping_dead[k].word == word) expired = true;
                if (age > 20 && !expired) {
                    if (nping_dead == 256) nping_dead = 0;
                    ping_dead[nping_dead].id = id;
                    ping_dead[nping_dead++].word = word;
                }
                if (age > 20 || expired) { if (known) known->used = false; continue; }
                if (known && known->word == word) continue;
                if (!known) for (auto& p : pinged) if (!p.used) { known = &p; break; }
                if (known) *known = Pinged{id, word, t - age, true};
            }
        }
        for (auto& p : pinged) {
            if (!p.used) continue;
            bool still = t - p.t <= 20;
            if (still) still = slot(p.id) != 0;
            if (!still) p.used = false;
        }
    }
    /* Ping Targeting: everything but the pinged enemy is hidden from him until he is on it; then only safety moves him
     * off. Not on it within 2 s (the game will not let him pick it): he gives up on that ping */
    void ping_step(Soldier& s, Request& q, const double* me_at)
    {
        Sight& st = s.st;
        int best = -1;
        if (me_at && dist2(st.base, me_at) <= 2500) {
            refresh_pings(me_at);
            bool kept = eat_in_hand(s);
            for (int i = 0; i < st.n; i++) {
                const Cand& c = st.c[i];
                Pinged* p = pinged_of(c.id);
                double skipped;
                if (!p || t - p->t > 20 || !open(c) || !c.alive || !c.visible || !c.has_pos || !c.has_d2 || c.d2 >= 100.0 * 100.0) continue;
                if (s.ping_skip.get(c.id, &skipped) && (uint32_t)skipped == p->word) continue;
                if (unsafe_now(s, c.id) || cannot_hurt(s, c) || (st.aboard >> i & 1)) continue;
                if ((c.has_kind && named(immune_structures, c.kind)) || (kept && !eat_worthy(c))) continue;
                if (best < 0 || c.d2 < st.c[best].d2) best = i;
            }
        }
        if (best < 0) {
            s.has_ping = false;
            for (int k = 0; k < s.ping_skip.n;) {
                Pinged* p = pinged_of(s.ping_skip.id[k]);
                if (!(p && p->word == (uint32_t)s.ping_skip.v[k])) s.ping_skip.del(s.ping_skip.id[k]); else k++;
            }
            return;
        }
        const Cand& c = st.c[best];
        Pinged* p = pinged_of(c.id);
        if (!(s.has_ping && s.ping_id == c.id && s.ping_word == p->word)) { s.has_ping = true; s.ping_id = c.id; s.ping_word = p->word; s.ping_t0 = t; s.ping_on = false; }
        if (st.target == c.id) {
            s.ping_on = true;
            if (q.kick && q.reason != r_safety) q.kick = false;
        } else if (!s.ping_on && t - s.ping_t0 > 2) {
            s.ping_skip.set(c.id, (double)p->word);
            s.has_ping = false;
            return;
        }
        q.block = (all_mask(st) | q.block) & ~id_mask(st, c.id);
        if (st.target != c.id) {
            if (!q.kick) { q.kick = true; q.reason = r_ping; }
            if (s.P.ignored < 1) s.P.ignored = 1;
        }
    }
    /* a specialist still carrying the EAT, with no heavy enemy in sight and nothing at his feet, goes for a structure it
     * destroys within 80 m. He gives up on it for 20 s when he is not on it within 2 s, has not drawn the EAT 6 s after
     * getting onto it, or after 20 s in all */
    void structure_step(Soldier& s, Request& q)
    {
        Sight& st = s.st;
        if (s.def->eat != 1 || s.has_ping || !s.eat_seen) { s.has_struct = false; return; }
        for (int k = 0; k < s.struct_skip.n;) if (t >= s.struct_skip.v[k]) s.struct_skip.del(s.struct_skip.id[k]); else k++;
        int best = -1;
        for (int i = 0; i < st.n; i++) {
            const Cand& c = st.c[i];
            if (!(c.alive && c.visible)) continue;
            if (c.has_kind && armor_of(c.kind) && eat_worthy(c)) { s.has_struct = false; return; } /* a heavy enemy comes first */
            bool eat_target = c.has_kind && named(eat_structures, c.kind);
            bool structure = eat_target || (c.has_kind && (named(immune_structures, c.kind) || named(other_structures, c.kind)));
            if (!structure && c.has_d2 && c.d2 < 64) { s.has_struct = false; return; }            /* so does one at his feet */
            if (eat_target && c.has_pos && c.has_d2 && c.d2 < 80.0 * 80.0 && !s.struct_skip.get(c.id) && !unsafe_now(s, c.id) && !(st.aboard >> i & 1))
                if (best < 0 || c.d2 < st.c[best].d2) best = i;
        }
        if (best < 0) { s.has_struct = false; return; }
        const Cand& c = st.c[best];
        if (!(s.has_struct && s.struct_id == c.id)) { s.has_struct = true; s.struct_id = c.id; s.struct_t0 = t; s.struct_on = false; s.struct_drawn = false; }
        if (s.has_gun && s.gun.kind == eat_type) s.struct_drawn = true;
        bool give_up = false;
        if (st.target == c.id) {
            if (!s.struct_on) { s.struct_on = true; s.struct_on_t = t; }
            give_up = !s.struct_drawn && t - s.struct_on_t > 6;
            if (q.kick && q.reason != r_safety) q.kick = false;
        } else if (!s.struct_on && t - s.struct_t0 > 2) give_up = true;
        if (give_up || t - s.struct_t0 > 20) {
            s.struct_skip.set(c.id, t + 20);
            s.has_struct = false;
            return;
        }
        q.block = (all_mask(st) | q.block) & ~id_mask(st, c.id);
        if (st.target != c.id) {
            if (!q.kick) { q.kick = true; q.reason = r_structure; }
            if (s.P.ignored < 1) s.P.ignored = 1;
        }
    }

    /* ---- steering: the writes ---- */
    void steer(Soldier& s, const Request& q)
    {
        using namespace layout;
        Sight& st = s.st;
        uint32_t ai = 0, owner = 0;
        if (!soft_read(&host, s.rec + bh_ai, &ai, 4) || ai != s.ai || !soft_read(&host, s.rec + bh_entity, &owner, 4) || owner != s.id) return; /* changed under us */
        if ((q.block || s.nhidden || q.kick || q.release) && records_current(s) != 1) return;
        apply_hidden(s, q.block);
        uint64_t now = 0;
        if ((q.kick || q.release) && !clock_now(&now)) return;
        if (q.kick) {
            stats.kicks[q.reason]++;
            /* choose again right away: only when his timer is sane (within the next second) */
            if (st.deadline > now && st.deadline - now <= 1000000) {
                if (host.write(s.rec + bh_deadline, &now, 8)) stats.writes++; else stats.write_failures++;
            }
            /* a soldier does not always choose again when asked: from the second ask for the same enemy on, his AI
             * record's target is cleared (at most every 0.5 s) */
            if (st.target != 0 && s.P.ignored >= 1 && t >= s.P.clear_t) {
                uint32_t target = 0;
                if (soft_read(&host, s.rec + bh_target, &target, 4) && target == st.target) {
                    s.P.clear_t = t + 0.5;
                    if (write32(s.rec + bh_target, 0)) stats.targets_cleared++;
                }
            }
        }
        if (q.release) {
            /* his targeting state lets go of the old target, with the game's own "none" values */
            uint32_t state[2], target = 0;
            if (soft_read(&host, s.tstate, state, 8) && soft_read(&host, s.rec + bh_target, &target, 4) && state[0] == q.release && target == 0) {
                const uint32_t none[2] = {0, 32767};
                if (host.write(s.tstate, none, 8)) stats.writes++; else stats.write_failures++;
            }
        }
    }
    /* still in his firing step with no target: the loss time in his AI record is moved back a second, so the game's own
     * check ends the firing now instead of a second later */
    void cut_loss(Soldier& s)
    {
        using namespace layout;
        Sight& st = s.st;
        Policy& P = s.P;
        if (st.target != 0 || st.step != step_fire) return;
        uint32_t ai = 0;
        uint64_t stamp = 0, now = 0;
        if (!soft_read(&host, s.rec + bh_ai, &ai, 4) || ai != s.ai || !soft_read(&host, s.rec + bh_loss, &stamp, 8) || !clock_now(&now)) return;
        if (P.has_loss_left && stamp == P.loss_left) return;
        P.has_loss_left = false;
        if (stamp > now || now - stamp >= 1000000) { P.has_loss_left = true; P.loss_left = stamp; return; } /* not from the last second */
        if (now <= 1000001 || records_current(s) != 1) return;
        uint64_t back = now - 1000001;
        if (host.write(s.rec + bh_loss, &back, 8)) stats.writes++; else stats.write_failures++;
    }

    /* one soldier, one update */
    void step(Soldier& s, const double* me_at)
    {
        Sight& st = s.st;
        if (!s.lite) {
            track_gun(s);
            /* a specialist whose EAT is gone fights like a rifleman (and as a specialist again once he has one) */
            if (s.def->eat >= 0) s.def = s.eat_gone && t - s.eat_gone_t > 1 ? &def_spent : &def_specialist;
        }
        /* only the friends that could be in his line of fire: within reach of the enemies he lists, plus a margin */
        std::vector<Body>& nearby = near_bodies;
        nearby.clear();
        double far2 = 0;
        for (int i = 0; i < st.n; i++) if (st.c[i].has_d2 && st.c[i].d2 > far2) far2 = st.c[i].d2;
        double reach = sqrt(far2) + 6;
        for (const Body& b : friends) if (dist2(b.at, st.base) <= reach * reach) nearby.push_back(b);
        Request q = plan(s, nearby, sentries);
        s.has_sight = true;
        if (s.lite) {
            if (q.kick && q.reason == r_priority) stats.hunts++;
            steer(s, q);
            return;
        }
        if (q.kick && q.reason == r_priority && s.hunter) stats.hunts++;
        /* his gun pointing at a friend (staggered, getting up, swinging round): every enemy hidden from him for that
         * moment and 0.3 s after, so he cannot fire */
        if (gun_on_friend(s)) {
            s.gun_hold = t + 0.3;
            stats.gun_blocks++;
        }
        bool holding = s.gun_hold > t;
        if (!holding) { ping_step(s, q, me_at); structure_step(s, q); }
        /* structures SEAF cannot damage at all are always hidden */
        uint64_t immune = 0;
        for (int i = 0; i < st.n; i++) if (st.c[i].has_kind && named(immune_structures, st.c[i].kind)) immune |= 1ull << i;
        if (immune) {
            q.block |= same_id(st, immune);
            if (has_id(st, q.block, st.target) && !q.kick) { q.kick = true; q.reason = r_cannot_damage; if (s.P.ignored < 1) s.P.ignored = 1; }
        }
        /* a specialist keeps the EAT for heavy armor: lighter enemies are hidden while it is in his hands */
        s.eat_out = eat_in_hand(s);
        if (s.eat_out) {
            uint64_t light = 0;
            for (int i = 0; i < st.n; i++) if (!eat_worthy(st.c[i])) light |= 1ull << i;
            light = same_id(st, light);
            q.block |= light;
            if (has_id(st, light, st.target) && !q.kick) { q.kick = true; q.reason = r_eat; if (s.P.ignored < 1) s.P.ignored = 1; }
        }
        if (holding) {
            q.block |= all_mask(st);
            if (q.reason != r_safety) q.kick = false; /* the safety's own ask still goes through */
        }
        steer(s, q);
        cut_loss(s);
    }

    /* is (px, py) nearby him (rc metres) or within 25 degrees of his line of fire? */
    static bool near_line(double px, double py, double bx, double by, double lx, double ly, double ll, double rc)
    {
        double dx = px - bx, dy = py - by, d2 = dx * dx + dy * dy;
        if (d2 < rc * rc) return true;
        if (ll <= 1e-6) return d2 < 625;
        double w = dx * lx + dy * ly;
        if (!(w > 0 && w * w > 0.821 * d2 * ll)) return false;
        if (d2 < 625) return true;
        double u = fmin(w / ll, 1.0), ex = dx - u * lx, ey = dy - u * ly;
        return ex * ex + ey * ey < 225;
    }

    /* ---- one game update ---- */
    bool mission_running()
    {
        uint8_t mode[68];
        uintptr_t at = soft_ptr(&host, g(layout::game_mode));
        return at && soft_read(&host, at, mode, sizeof mode) && le32(mode, 8) != 0 && le32(mode, 64) != 0;
    }
    /* put every mask back and forget everything about the mission */
    void leave(bool put_back)
    {
        rc.frame = -1;
        for (auto& s : soldiers) {
            if (put_back && s.nhidden) restore(s);
            s = Soldier{};
        }
        memset(troops, 0, sizeof troops);
        memset(posts, 0, sizeof posts);
        memset(units, 0, sizeof units);
        memset(pinged, 0, sizeof pinged);
        nping_dead = cursor = 0;
        me = Player{};
        nmates = 0;
        last_count = -1;
        scan_next = players_next = troops_next = posts_next = ping_next = 0;
        people.clear(); friends.clear(); sentries.clear(); troop_kept.clear();
        said_no_players = false;
        in_mission = false;
    }
    void summary()
    {
        int live = 0, hidden = 0;
        for (const auto& s : soldiers) if (s.state == Soldier::live) { live++; hidden += s.nhidden; }
        long kicks = 0;
        for (int k = 0; k < r_count; k++) kicks += stats.kicks[k];
        say("STEER: %d soldier(s) steered now (%ld in all), %d mask(s) hidden; asks %ld (safety %ld, armor %ld, priority %ld, sight %ld, ping %ld), gun blocks %ld, "
            "Tank Hunter switches %ld; writes %ld, refused %ld; read failures %ld; over budget %ld",
            live, stats.steered, hidden, kicks, stats.kicks[r_safety], stats.kicks[r_cannot_hurt] + stats.kicks[r_eat], stats.kicks[r_priority],
            stats.kicks[r_out_of_sight], stats.kicks[r_ping], stats.gun_blocks, stats.hunts, stats.writes, stats.write_failures, stats.read_failures, stats.over_budget);
    }
    void update(double now_seconds, bool mission)
    {
        using namespace layout;
        double dt = fmin(fmax(now_seconds - t, 0.0), 0.5);
        t = now_seconds;
        frame++;
        bool wanted_now = (cfg.smart || cfg.hunters) && mission && mission_running();
        if (!wanted_now) { if (in_mission) { leave(true); summary(); } return; }
        in_mission = true;
        stats.updates++;
        double began = host.clock ? host.clock() : 0;
        /* a new agent changes the count: scan then (at most twice a second), otherwise every 2 s */
        uint32_t count = 0;
        uintptr_t targ = soft_ptr(&host, g(targeting));
        bool has_count = targ && soft_read(&host, targ + tg_live, &count, 4);
        if (has_count && last_count >= 0 && (int)count < last_count) last_count = (int)count;
        if (t >= scan_next) { scan_next = t + 2.0; scan_last = t; if (!scan(-1)) return; }
        else if (has_count && last_count >= 0 && (int)count > last_count && t >= scan_last + 0.5) { scan_last = t; if (!scan(last_count)) return; }
        if (t >= summary_next) { if (summary_next > 0 && stats.steered) summary(); summary_next = t + 60; }
        if (!any_live()) return;
        if (t >= players_next) find_players();
        const double* me_at = nullptr;
        people_bodies(&me_at);
        if (people.empty() && !said_no_players) {
            said_no_players = true;
            int live = 0;
            for (const auto& s : soldiers) live += s.state == Soldier::live;
            say("STEER_PLAYERS: %d soldier(s) steered but no Helldiver was found (none alive, or the player table is not readable): "
                "until one is, friendly fire is only checked against SEAF, civilians and sentries", live);
        }
        troop_bodies(me_at);
        sentry_bodies();
        /* records moved: found again in this same update, so he is never left an update unsteered */
        bool moved = false;
        for (auto& s : soldiers) {
            if (s.state != Soldier::live || !(t >= s.check_next || s.busy == 1)) continue;
            s.check_next = t + 0.25;
            if (records_current(s) == 0) { s.moved = true; s.has_sight = false; moved = true; }
        }
        if (moved) { scan_next = t + 2.0; scan_last = t; if (!scan(-1) || !any_live()) return; }
        for (int pass = 0; pass < max_soldiers; pass++) {
            Soldier& s = soldiers[(cursor + pass) % max_soldiers];
            if (s.state != Soldier::live || s.moved) continue;
            /* each at his own pace: every update while busy, otherwise ten times a second. With no target he is checked
             * every third update; distant from every friend, every other one. A skipped soldier's AI step and target are
             * still read every update: a new one and he is checked in full at once */
            double lag = t - s.read_t + dt;
            bool skip = (s.idle && (frame + s.id) % 3 != 0 && lag < 0.07) || (!s.idle && s.distant && (frame + s.id) % 2 == 1 && lag < 0.045);
            if (skip && s.has_sight && s.busy != 0) {
                uint8_t head[28];
                if (!soft_read(&host, s.rec, head, sizeof head) || le32(head, bh_step) != s.st.step ||
                    le32(head, bh_target) != (s.st.friend_target ? s.st.friend_target : s.st.target)) skip = false;
                if (s.eat_out || (skip && !s.lite && s.def->eat == 1 && in_hand(s) != s.gun_id)) skip = false;
                if (skip && !s.idle && !s.lite && gun_watch(s)) skip = false;
            }
            if (!(!s.has_sight || t >= s.next_read || (s.busy != 0 && !skip))) continue;
            s.st.dt = s.read_t >= 0 ? fmin(t - s.read_t, 0.5) : dt;
            s.read_t = t;
            s.next_read = t + 0.1;
            const char* why = "";
            if (!read_soldier(s, &why)) {
                /* gone (killed, or his records moved): looked for again straight away */
                drop(s);
                scan_next = 0;
                continue;
            }
            bool distant = me_at != nullptr && !(s.gun_hold > t);
            if (distant) {
                Sight& st = s.st;
                const double* to = st.has_aim ? st.aim : (st.cur >= 0 && st.c[st.cur].has_pos ? st.c[st.cur].pos : nullptr);
                double lx = to ? to[0] - st.base[0] : 0, ly = to ? to[1] - st.base[1] : 0, ll = lx * lx + ly * ly;
                for (const Body& b : friends)
                    if (!(b.entity && b.entity == s.id) && near_line(b.at[0], b.at[1], st.base[0], st.base[1], lx, ly, ll, b.who == who_seaf || b.who == who_civilian ? 2 : 8)) { distant = false; break; }
                for (size_t i = 0; distant && i < sentries.size(); i++)
                    if (near_line(sentries[i].at[0], sentries[i].at[1], st.base[0], st.base[1], lx, ly, ll, 8)) distant = false;
            }
            s.distant = distant;
            step(s, me_at);
            bool busy = s.st.target != 0 || s.st.step == step_fire || s.nhidden > 0;
            for (int i = 0; i < s.st.n && !busy; i++) busy = s.st.c[i].alive || s.st.c[i].mask == blank_mask;
            s.busy = busy;
            s.idle = s.st.target == 0 && s.st.step != step_fire && !s.staggered && !(s.gun_hold > t);
            if (host.clock && host.clock() - began > cfg.budget) {
                /* out of time: the rest wait for the next update, which starts with them */
                cursor = (cursor + pass + 1) % max_soldiers;
                stats.over_budget++;
                return;
            }
        }
    }
};

}

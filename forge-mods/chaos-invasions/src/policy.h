/* Chaos Invasions 0.5.107 policy, native pins, geometry/cap/map guards, co-op sync packets, and faction helpers.
 * Pure C helpers have no engine dependencies and are directly unit-tested offline. */
#ifndef CHAOS_POLICY_H
#define CHAOS_POLICY_H

#define CHAOS_MOD_VERSION "0.5.107"
#define CHAOS_HAS_CLONE_WARS_D12_RATIO 1
#define CHAOS_D12_CW_FOREIGN_DIVISOR 2
#define CHAOS_D12_CW_FOREIGN_FLOOR 74
#define CHAOS_D12_CW_FOREIGN_CEILING 110
#define CHAOS_D12_CW_WALKING_SOFT_CEIL 460
#define CHAOS_D12_CW_NATIVE_STARVATION_FLOOR 150
#define CHAOS_D12_CW_NATIVE_REINFORCE_BATCH 12
#define CHAOS_D12_COOP_RING_MAX_M 100.0f
#define CHAOS_D12_CW_MIN_TRANSPORT_SQ 4
#define CHAOS_D12_CW_TRANSPORT_CD_S 8.0
#define CHAOS_D12_CW_TRANSPORT_GLOBAL_STAGGER_S 4.0
#define CHAOS_DIEGETIC_MIN_SHIP_BATCH 6
#define CHAOS_DIEGETIC_DRY_SPELL_SHIP_BATCH 4
#define CHAOS_DIEGETIC_DRY_SPELL_S 15.0
#define CHAOS_DIEGETIC_MIN_BREACH_BATCH 8
#define CHAOS_DIEGETIC_DRY_BREACH_BATCH 6 /* Three timed groups of at least two. */
#define CHAOS_D12_CARGO_WINDOW_TTL_S 60.0
#define CHAOS_D12_MAX_GLOBAL_CARGO_SHIPS 3u

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "clonedivers_host_options.h"

enum { CHAOS_BOTS = 0, CHAOS_SQUIDS = 1, CHAOS_BUGS = 2, CHAOS_FACTIONS = 3 };

enum {
    CHAOS_NATIVE_BUGS_BIT = 2u,
    CHAOS_NATIVE_SQUIDS_BIT = 4u,
    CHAOS_NATIVE_BOTS_BIT = 8u
};

typedef struct ChaosConfig {
    int enabled, cooldown, grace, total_cap, faction_cap, squad_size, mission_budget;
    int bots_weight, squids_weight, bugs_weight;
    int air_runs_enabled, atte_walker_support;
} ChaosConfig;

static const char* const chaos_names[] = {"droid_invasion", "squid_ships", "bug_breach"};
static const char* const chaos_faction_names[] = {"Bots", "Squids", "Bugs"};

static ChaosConfig ChaosDefaults(void)
{
    ChaosConfig c = {1, 150, 45, 12, 6, 4, 36, 100, 80, 100, 1, 1};
    return c;
}

/* Applies Clonedivers Launcher host intensity preset ("off" / "standard" / "total-war" / "ultrakill" / "clone-wars")
 * while keeping mod ContentHash identical across presets. */
static inline void ChaosApplyHostIntensity(ChaosConfig* out, const ChaosConfig* base_ini, CdChaosIntensity mode)
{
    ChaosConfig base = base_ini ? *base_ini : ChaosDefaults();
    *out = base;
    if (mode == CD_CHAOS_OFF) {
        out->enabled = 0;
    } else if (mode == CD_CHAOS_TOTAL_WAR) {
        out->enabled = 1;
        out->cooldown = 45;
        out->grace = 8;
        out->total_cap = 64;
        out->faction_cap = 40;
        out->squad_size = 20;
        out->mission_budget = 960;
        out->bots_weight = 100;
        out->squids_weight = 100;
        out->bugs_weight = 100;
    } else if (mode == CD_CHAOS_ULTRAKILL || mode == CD_CHAOS_CLONE_WARS) {
        out->enabled = 1;
        out->cooldown = 10;
        out->grace = 7;
        out->total_cap = 560;
        out->faction_cap = 380;
        out->squad_size = 24;
        out->mission_budget = 25000;
        out->bots_weight = 130;
        out->squids_weight = 110;
        out->bugs_weight = 110;
    } else {
        out->enabled = 1;
    }
}

/* Full-line, bounded integers. Reject unknown keys, overflow and trailing junk. */
static int ChaosOption(ChaosConfig* c, const char* key, int n)
{
#define OPTION(name, field, lo, hi) \
    if (!strcmp(key, name)) { if (n < (lo) || n > (hi)) return 0; c->field = n; return 1; }
    OPTION("enabled", enabled, 0, 1)
    OPTION("cooldown_seconds", cooldown, 10, 900)
    OPTION("landing_grace_seconds", grace, 6, 300)
    OPTION("total_cap", total_cap, 1, 640)
    OPTION("faction_cap", faction_cap, 1, 400)
    OPTION("squad_size", squad_size, 1, 32)
    OPTION("mission_budget", mission_budget, 1, 25000)
    OPTION("droid_weight", bots_weight, 0, 200)
    OPTION("squid_weight", squids_weight, 0, 200)
    OPTION("bug_weight", bugs_weight, 0, 200)
    OPTION("air_runs_enabled", air_runs_enabled, 0, 1)
    OPTION("atte_walker_support", atte_walker_support, 0, 1)
#undef OPTION
    return 0;
}

static int ChaosParse(ChaosConfig* c, const char* line)
{
    char key[48];
    const char* eq = strchr(line, '=');
    char* end;
    long n;
    if (!eq || eq == line || (size_t)(eq - line) >= sizeof key) return 0;
    memcpy(key, line, (size_t)(eq - line));
    key[eq - line] = 0;
    errno = 0;
    n = strtol(eq + 1, &end, 10);
    if (errno || end == eq + 1 || n < 0 || n > 25000) return 0;
    while (*end == ' ' || *end == '\r' || *end == '\n' || *end == '\t') ++end;
    return !*end && ChaosOption(c, key, (int)n);
}

typedef struct ChaosEvidence {
    int host, mission, players, native_faction, difficulty;
    int closure, resident, peers, placement, constructor, arrival, population_known;
    int live[3], total_live, mission_spawned;
} ChaosEvidence;

typedef struct ChaosClock {
    double age, next;
    unsigned attempts;
} ChaosClock;

static void ChaosReset(ChaosClock* s, const ChaosConfig* c)
{
    memset(s, 0, sizeof *s);
    s->next = (double)c->grace;
}

static int ChaosDue(ChaosClock* s, const ChaosConfig* c, double dt, int active)
{
    if (!active || !isfinite(dt) || dt < 0.0 || dt > 5.0) return 0;
    s->age += dt;
    if (s->age < s->next) return 0;
    s->next = s->age + (double)c->cooldown;
    ++s->attempts;
    return 1;
}

static inline void ChaosScheduleWaveRetry(ChaosClock* s, int is_wave_timer, int faction)
{
    if (!s || !is_wave_timer || faction == 2 || !isfinite(s->age)) return;
    double retry_at = s->age + 2.0;
    if (s->next > retry_at) s->next = retry_at;
}

/* Tech-level bands affect relative weighting. One event per cooldown, never a burst. */
static int ChaosWeight(const ChaosConfig* c, int type, int difficulty)
{
    static const int factors[3][3] = {{100, 70, 100}, {100, 100, 120}, {120, 140, 130}};
    int base[3] = {c->bots_weight, c->squids_weight, c->bugs_weight};
    if (type < 0 || type >= 3 || difficulty < 1 || difficulty > 12) return 0;
    return base[type] * factors[difficulty <= 3 ? 0 : difficulty <= 6 ? 1 : 2][type] / 100;
}

static inline int ChaosChooseEx(const ChaosConfig* c, int native, int difficulty, int allow_native, uint32_t draw)
{
    int weights[3], total = 0;
    if (native < 0 || native >= 3) return -1;
    for (int i = 0; i < 3; i++) {
        weights[i] = (!allow_native && i == native) ? 0 : ChaosWeight(c, i, difficulty);
        total += weights[i];
    }
    if (!total) return -1;
    int at = (int)(draw % (unsigned)total);
    for (int i = 0; i < 3; i++) {
        if (at < weights[i]) return i;
        at -= weights[i];
    }
    return -1;
}

static inline int ChaosChoose(const ChaosConfig* c, int native, int difficulty, uint32_t draw)
{
    return ChaosChooseEx(c, native, difficulty, 0, draw);
}

/* Population target, including native director enemies and queued arrivals.
 * Whole squads make this approximate; unavailable factions wait rather than
 * redirecting their share into another foreign faction. */
static inline int ChaosChoosePopulationTarget(int native, const int live[3], int batch, unsigned ready_mask)
{
    if (native < 0 || native >= 3 || !live || batch <= 0) return -1;
    for (int f = 0; f < 3; ++f) if (live[f] < 0) return -1;
    int64_t total = (int64_t)live[0] + live[1] + live[2] + batch;
    int chosen = -1;
    int64_t best = 0;
    for (int f = 0; f < 3; ++f) {
        int64_t deficit = total * (f == native ? 80 : 10) - (int64_t)live[f] * 100;
        if ((ready_mask & (1u << f)) && deficit > best) { chosen = f; best = deficit; }
    }
    return chosen;
}

/* Only equal positive FOREIGN maxima rotate. A larger deficit or native choice
 * remains decisive; read-only selection never records dispatch history. */
static inline int ChaosChoosePopulationTargetFair(int native, const int live[3], int batch,
                                                 unsigned ready_mask, int last_foreign)
{
    int chosen = ChaosChoosePopulationTarget(native, live, batch, ready_mask);
    if (chosen < 0 || chosen == native || chosen != last_foreign) return chosen;
    int other = 3 - native - chosen;
    if (other >= 0 && other < 3 && (ready_mask & (1u << other)) &&
        live[other] == live[chosen]) return other;
    return chosen;
}

/* A separate local count. Walking slots still include allies, transports
 * still pay their full escrow and virtual units cannot fill this deficit. */
#define CHAOS_EXTRACTION_PELICAN UINT64_C(0xEF3A4136B21592CB)
#define CHAOS_COMBAT_RADIUS_M 260.0f
#define CHAOS_COMBAT_EM_RESERVE 2400u
#define CHAOS_COMBAT_RETRY_S 2
static inline int ChaosCombatFloor(int difficulty)
{
    return difficulty == 12 ? 132 : difficulty == 11 ? 72 : 0;
}

static inline int ChaosCombatRoomFor(int difficulty, double age, uint32_t free_slots,
                                     int hostiles, const int deferred[3],
                                     uint32_t delivery_overhead, uint32_t committed_slots)
{
    int target = ChaosCombatFloor(difficulty);
    uint64_t required = (uint64_t)CHAOS_COMBAT_EM_RESERVE + delivery_overhead + committed_slots;
    if (!target || !isfinite(age) || age < 60.0 ||
        (uint64_t)free_slots <= required ||
        hostiles < 0 || !deferred) return 0;
    int64_t missing = target - hostiles;
    for (int f = 0; f < 3; ++f) {
        if (deferred[f] < 0) return 0;
        missing -= deferred[f];
    }
    if (missing <= 0) return 0;
    int batch = difficulty == 12 ? 16 : 10;
    uint64_t em_room = (uint64_t)free_slots - required;
    if ((uint64_t)batch > em_room) batch = (int)em_room;
    return missing < batch ? (int)missing : batch;
}

static inline int ChaosCombatRoom(int difficulty, double age, uint32_t free_slots,
                                  int hostiles, const int deferred[3])
{
    int64_t due = 0;
    if (!deferred) return 0;
    for (int f = 0; f < 3; ++f) {
        if (deferred[f] < 0) return 0;
        due += deferred[f];
    }
    return ChaosCombatRoomFor(difficulty, age, free_slots, hostiles, deferred,
                              1u, due > UINT32_MAX ? UINT32_MAX : (uint32_t)due);
}

/* This is a brake on new offers, never an entitlement or a reason to
 * cancel a booked passenger. Count promises against their own faction.
 * Only confirmed local opponents can support a larger foreign cohort. */
static inline int ChaosCombatLaneRoom(int tier, int native, int f, const int active[3],
                                      const int deferred[3], int room)
{
    int floor = ChaosCombatFloor(tier);
    if (!floor || (unsigned)native >= 3u || (unsigned)f >= 3u ||
        !active || !deferred || room <= 0) return 0;
    int64_t others = 0;
    for (int i = 0; i < 3; ++i) {
        if (active[i] < 0 || deferred[i] < 0) return 0;
        if (i != f) others += active[i];
    }
    if (f == native) return room;
    /* 11 foreign per 9 others gives 55% after the offer. Sparse fronts
     * can start at a quarter floor, then sustain two per other fighter
     * up to 40% of the floor when the normal share would allow less. */
    int64_t limit = 11 * others / 9;
    int64_t sparse = 2 * others;
    if (sparse < floor / 4) sparse = floor / 4;
    if (sparse > floor * 2 / 5) sparse = floor * 2 / 5;
    if (limit < sparse) limit = sparse;
    int64_t left = limit - active[f] - deferred[f];
    return left <= 0 ? 0 : left < room ? (int)left : room;
}

static inline int ChaosForeignRoom(int possible, int deferred, int room)
{
    if (possible < 0 || deferred < 0 || room <= 0) return 0;
    int64_t left = (int64_t)CHAOS_D12_CW_FOREIGN_CEILING - possible - deferred;
    return left <= 0 ? 0 : left < room ? (int)left : room;
}

/* Keep the entire liability window. Spread two same-faction hulls
 * and three shared hulls over that window, one per launch. */
static inline int ChaosCarrierWaiting(double now, double last, double global)
{
    /* Give the other faction a first approach after a dry spell. With
     * a 13 s descent, a full 20 s wait can push first contact past 90 s. */
    double gap = last == -1000.0 ? CHAOS_DIEGETIC_DRY_SPELL_S :
        CHAOS_D12_CARGO_WINDOW_TTL_S / CHAOS_D12_MAX_GLOBAL_CARGO_SHIPS;
    return (last >= 0.0 && now - last < CHAOS_D12_CARGO_WINDOW_TTL_S / 2.0) ||
           (global >= 0.0 && now - global < gap);
}

/* On a sparse D11 front, avoid adding a full timer wave on top of
 * relief already in transit. Keep the ordinary rotation with more than
 * a quarter floor of opposition beyond our own commitments. */
static inline int ChaosTierSurplus(int tier, const int active[3], int committed, int incoming, int squad)
{
    if (tier != 11 || !active || incoming < 0 || incoming > committed || squad <= 0) return 0;
    int floor = ChaosCombatFloor(11);
    int64_t local = (int64_t)active[0] + active[1] + active[2] + incoming;
    return local - committed <= floor / 4 && local + squad > floor;
}

/* A small D11 top-up must not replace a full wave due shortly. Keep
 * the timer a second clear of the new arrival and pace further top-ups
 * independently. D12 keeps the existing three-second shared cadence. */
static inline double ChaosCombatPace(ChaosClock* clock, int tier)
{
    double earliest = clock->age + (tier == 12 ? 3.0 : 1.0);
    if (clock->next < earliest) clock->next = earliest;
    return clock->age + (tier == 12 ? 3.0 : 6.0);
}

/* Prefer the least represented side vs 50/25/25. If a carrier, breach
 * or peer check is busy, remove it from this offer and try the next. */
static inline int ChaosCombatChoice(int native, const int active[3], unsigned mask)
{
    if ((unsigned)native >= 3u || !active) return -1;
    int best = -1, score = 0;
    for (int i = 0; i < 3; ++i) {
        int f = (native + i) % 3;
        if (!(mask & (1u << f))) continue;
        int weight = active[f] * (f == native ? 1 : 2);
        if (best == -1 || weight < score) { best = f; score = weight; }
    }
    return best;
}

/* Solo D12 ratio admission: unknown/unborn native actors cannot license foreign
 * actors. Promises consume their own quota; all safety/debt accounting is separate.
 * Exact equilibrium stops mod growth; native director growth remains external. */
static inline int ChaosD12RatioRoom(int native,const int known[3],const int possible[3],const int deferred[3],int faction)
{
    if(native<0 || native>=3 || faction<0 || faction>=3 || !known || !possible || !deferred)return 0;
    for(int f=0;f<3;++f)if(known[f]<0 || possible[f]<known[f] || deferred[f]<0)return 0;
    int64_t target=0;
    if(faction==native){for(int f=0;f<3;++f)if(f!=native)target+=4*((int64_t)possible[f]+deferred[f]);}
    else target=known[native]/8;
    int64_t room=target-possible[faction]-deferred[faction];
    return room<=0?0:(room>INT32_MAX?INT32_MAX:(int)room);
}
static inline int ChaosD12RatioChoose(int native,const int known[3],const int possible[3],const int deferred[3],unsigned ready,int last)
{
    int chosen=-1,best=0;
    for(int f=0;f<3;++f){int room=ChaosD12RatioRoom(native,known,possible,deferred,f);if(room>best){best=room;chosen=f;}}
    if(chosen>=0 && chosen!=native && chosen==last){int other=3-native-chosen;if(other>=0 && other<3 && ChaosD12RatioRoom(native,known,possible,deferred,other)==best && (ready&(1u<<other)))chosen=other;}
    return chosen>=0 && (ready&(1u<<chosen))?chosen:-1;
}

/* Leave additional Bot carriers to the game in the observed failure
 * cell. A held request may use an eligible physical outpost or retry. */
static inline int ChaosHoldNativeBotTransport(int native, int faction, int solo_d12, int clone_wars)
{
    return solo_d12 && clone_wars && native == CHAOS_BOTS && faction == CHAOS_BOTS;
}

/* Clone Wars D12 targets a 50/25/25 split. Below the walking soft ceiling,
 * each foreign faction gets half the known native population, with an
 * opening floor when natives are present or pending and a ceiling of 110.
 * The native side can catch up to the combined foreign commitments or
 * its own starvation floor. Above the soft ceiling the floor is disabled
 * and each foreign target falls to one third of the known native count.
 * Formation size is a separate decision and never creates quota. */
static inline int ChaosD12CloneWarsRatioRoomTier(int scaled, int native, const int known[3], const int possible[3],
                                             const int deferred[3], int faction, int walking_plus_unseen)
{
    if (native < 0 || native >= 3 || faction < 0 || faction >= 3 || !known || !possible || !deferred) return 0;
    for (int f = 0; f < 3; ++f) {
        if (known[f] < 0 || possible[f] < known[f] || deferred[f] < 0) return 0;
    }
    /* Solo Bug fronts have two foreign carrier lanes sharing three hulls
     * per minute. Use native breaches for relief without leasing extra cargo.
     * Larger squads share the same map, with more allied walkers. */
    int floor_native=scaled ? CHAOS_D12_CW_NATIVE_STARVATION_FLOOR : 70;
    int floor_foreign=scaled ? CHAOS_D12_CW_FOREIGN_FLOOR : 20;
    if(scaled==1){
        if(native==CHAOS_BUGS)floor_native=212;
        else floor_foreign+=8;
    }
    if(scaled>=2){
        floor_native-=10*(scaled-1);
        floor_foreign-=scaled+2;
    }
    int64_t target = 0;
    if (faction == native) {
        for (int f = 0; f < 3; ++f) {
            if (f != native) target += (int64_t)possible[f] + deferred[f];
        }
        if (walking_plus_unseen <= CHAOS_D12_CW_WALKING_SOFT_CEIL &&
            known[native] + deferred[native] < floor_native &&
            target < floor_native) {
            target = floor_native;
        }
    } else {
        if (walking_plus_unseen <= CHAOS_D12_CW_WALKING_SOFT_CEIL) {
            int64_t cw = known[native] / CHAOS_D12_CW_FOREIGN_DIVISOR;
            if ((known[native] > 0 || deferred[native] > 0) && cw < floor_foreign) {
                cw = floor_foreign;
            }
            if (cw > CHAOS_D12_CW_FOREIGN_CEILING) cw = CHAOS_D12_CW_FOREIGN_CEILING;
            target = cw;
        } else {
            target = known[native] / 3;
        }
    }
    int64_t room = target - possible[faction] - deferred[faction];
    return room <= 0 ? 0 : (room > INT32_MAX ? INT32_MAX : (int)room);
}

/* Only relax the fresh formation floor, never the quota or capacity.
 * Above the soft ceiling preserve the crowded-field rule. Below it, a
 * native floor can offer more native ships even with a native majority.
 * Only yield that opportunity when Bugs are short and the other foreign
 * faction cannot assemble even its smallest dry-spell ship. */
static inline int ChaosD12DryBreachAllowedTier(int scaled, int native, const int known[3], const int possible[3],
                                          const int deferred[3], int load, int room)
{
    if (!known || !possible || !deferred || (native != CHAOS_BOTS && native != CHAOS_SQUIDS) ||
        load < 0 ||
        room < CHAOS_DIEGETIC_DRY_BREACH_BATCH || room >= CHAOS_DIEGETIC_MIN_BREACH_BATCH ||
        known[native] < 30 || deferred[CHAOS_BUGS] != 0) return 0;
    if (room != ChaosD12CloneWarsRatioRoomTier(scaled, native,known,possible,deferred,CHAOS_BUGS,load)) return 0;
    int other = 1 - native;
    if (load <= CHAOS_D12_CW_WALKING_SOFT_CEIL) {
        int64_t foreign = (int64_t)possible[other] + deferred[other] + possible[CHAOS_BUGS];
        return known[native] > foreign &&
               3LL * known[CHAOS_BUGS] < (int64_t)known[native] + known[other] &&
               ChaosD12CloneWarsRatioRoomTier(scaled, native,known,possible,deferred,other,load) <
                   CHAOS_DIEGETIC_DRY_SPELL_SHIP_BATCH;
    }
    if (2LL * known[native] <= 3LL * ((int64_t)possible[other] + possible[CHAOS_BUGS])) return 0;
    for (int f = CHAOS_BOTS; f <= CHAOS_SQUIDS; ++f)
        if (ChaosD12CloneWarsRatioRoomTier(scaled, native,known,possible,deferred,f,load) >=
            CHAOS_DIEGETIC_DRY_SPELL_SHIP_BATCH) return 0;
    return 1;
}

static inline int ChaosD12CloneWarsRatioChooseTier(int scaled, int native, const int known[3], const int possible[3],
                                               const int deferred[3], unsigned ready, int last,
                                               int walking_plus_unseen)
{
    int chosen = -1, best = 0;
    /* Prioritize off-planet foreign factions whenever they have >= 4 units of room (or >= 1 if native is healthy) */
    for (int f = 0; f < 3; ++f) {
        if (f == native || !(ready & (1u << f))) continue;
        int room = ChaosD12CloneWarsRatioRoomTier(scaled, native, known, possible, deferred, f, walking_plus_unseen);
        if (room > best) {
            best = room;
            chosen = f;
        }
    }
    if (chosen >= 0 && chosen != native && chosen == last) {
        int other = 3 - native - chosen;
        if (other >= 0 && other < 3 && (ready & (1u << other))) {
            int oroom = ChaosD12CloneWarsRatioRoomTier(scaled, native, known, possible, deferred, other, walking_plus_unseen);
            if (oroom == best || (oroom >= CHAOS_D12_CW_MIN_TRANSPORT_SQ && best >= CHAOS_D12_CW_MIN_TRANSPORT_SQ)) {
                chosen = other;
                best = oroom;
            }
        }
    }
    /* Reinforce a native deficit when neither foreign lane has a full squad. */
    if ((ready & (1u << native)) && best < CHAOS_D12_CW_MIN_TRANSPORT_SQ) {
        int nroom = ChaosD12CloneWarsRatioRoomTier(scaled, native, known, possible, deferred, native, walking_plus_unseen);
        if (nroom > best) {
            chosen = native;
            best = nroom;
        }
    }
    return (chosen >= 0 && (ready & (1u << chosen))) ? chosen : -1;
}
/* Explicit Clone Wars and legacy policy callers retain their original floors. */
static inline int ChaosD12CloneWarsRatioRoom(int n,const int k[3],const int p[3],const int d[3],int f,int w)
{return ChaosD12CloneWarsRatioRoomTier(0,n,k,p,d,f,w);}
static inline int ChaosD12CloneWarsRatioChoose(int n,const int k[3],const int p[3],const int d[3],unsigned r,int l,int w)
{return ChaosD12CloneWarsRatioChooseTier(0,n,k,p,d,r,l,w);}
static inline int ChaosD12DryBreachAllowed(int n,const int k[3],const int p[3],const int d[3],int w,int r)
{return ChaosD12DryBreachAllowedTier(0,n,k,p,d,w,r);}


/* Anti-repeat foreign faction selector: boosts the alternate foreign faction 2.5x after a wave of `last_foreign`
 * so both off-planet Chaos factions rotate consistently throughout the entire mission. */
static inline int ChaosChooseForeignRotated(const ChaosConfig* c, int native, int difficulty, int last_foreign, uint32_t draw)
{
    int weights[3], total = 0;
    if (!c || native < 0 || native >= 3) return -1;
    for (int i = 0; i < 3; i++) {
        int w = (i == native) ? 0 : ChaosWeight(c, i, difficulty);
        if (w > 0 && last_foreign >= 0 && last_foreign < 3 && last_foreign != native && i != last_foreign) {
            w = (w * 5) / 2;
            if (w < 1) w = 1;
        }
        weights[i] = w;
        total += w;
    }
    if (!total) return -1;
    int at = (int)(draw % (unsigned)total);
    for (int i = 0; i < 3; i++) {
        if (at < weights[i]) return i;
        at -= weights[i];
    }
    return -1;
}

static inline int ChaosMinWaveSize(const ChaosConfig* c)
{
    if (!c) return 1;
    return (c->squad_size >= 2) ? 2 : 1;
}

static inline int ChaosEffectiveSquadSize(const ChaosConfig* c, const ChaosEvidence* e, int type)
{
    if (!c || !e || type < 0 || type >= CHAOS_FACTIONS) return 0;
    int rem_total = c->total_cap - e->total_live;
    int rem_fac = c->faction_cap - e->live[type];
    int rem_budget = c->mission_budget - e->mission_spawned;
    int sq = c->squad_size;
    if (rem_total < sq) sq = rem_total;
    if (rem_fac < sq) sq = rem_fac;
    if (rem_budget < sq) sq = rem_budget;
    return sq > 0 ? sq : 0;
}

static inline const char* ChaosRefuseSizedEx(const ChaosConfig* c, const ChaosEvidence* e, int type, int allow_native, int min_wave)
{
    if (!c->enabled) return "disabled";
    if (!e->host) return "not_host";
    if (!e->mission || !e->players) return "no_live_mission_players";
    if (e->native_faction < 0 || e->native_faction >= 3 || e->difficulty < 1 || e->difficulty > 12)
        return "mission_context_unqualified";
    if (type < 0 || type >= 3 || (!allow_native && type == e->native_faction)) return "not_foreign_faction";
    if (!e->closure) return "faction_package_closure_unqualified";
    if (!e->resident) return "faction_packages_not_resident";
    if (!e->peers) return "peer_and_late_join_barrier_unqualified";
    if (!e->population_known) return "owned_population_unknown";
    if (min_wave < 1) min_wave = 1;
    if (e->total_live < 0 || e->live[type] < 0 || e->mission_spawned < 0 ||
        c->total_cap - e->total_live < min_wave ||
        c->faction_cap - e->live[type] < min_wave)
        return "population_cap";
    if (c->mission_budget - e->mission_spawned < min_wave) return "mission_budget";
    if (!e->placement) return "all_player_clearance_and_navmesh_unqualified";
    if (!e->constructor) return "networked_enemy_constructor_unqualified";
    if (!e->arrival) return "faction_arrival_unqualified";
    return NULL;
}

static inline const char* ChaosRefuseEx(const ChaosConfig* c, const ChaosEvidence* e, int type, int allow_native)
{
    return ChaosRefuseSizedEx(c, e, type, allow_native, ChaosMinWaveSize(c));
}

static inline int ChaosNormalDesiredRoom(const int planned[3], int native, int chosen)
{
    if (!planned || native < 0 || native >= 3 || chosen < 0 || chosen >= 3) return 0;
    for (int f = 0; f < 3; ++f) if (planned[f] < 0) return 0;
    if (chosen == native) {
        int64_t deficit = -((int64_t)planned[native]);
        for (int f = 0; f < 3; ++f) if (f != native) deficit += 4 * (int64_t)planned[f];
        return deficit <= 0 ? 0 : deficit > 6 ? 6 : (int)deficit;
    }
    int desired = planned[native] / 8 + (planned[native] % 8 != 0);
    if (desired > 32) desired = 32;
    return desired > planned[chosen] ? desired - planned[chosen] : 0;
}

static inline int ChaosChooseNormalPopulationTarget(int native, const int planned[3], unsigned ready, int last_foreign)
{
    for (int f = 0; f < 3; ++f)
        if (ChaosNormalDesiredRoom(planned,native,f) <= 0) ready &= ~(1u << f);
    return ChaosChoosePopulationTargetFair(native,planned,1,ready,last_foreign);
}

/* Normal Clone Wars concurrent admission only. Source lifetime expenditure remains
 * telemetry; the copied evidence budget is explicitly current commitments. */
static inline int ChaosNormalAdaptiveAdmission(const ChaosConfig* base, const ChaosEvidence* owned,
                                               const int planned[3], int native, int chosen,
                                               ChaosConfig* admission, ChaosEvidence* committed)
{
    if (!base || !owned || !planned || !admission || !committed ||
        native < 0 || native >= 3 || chosen < 0 || chosen >= 3) return 0;
    if (owned->total_live < 0 || owned->mission_spawned < 0) return 0;
    for (int f = 0; f < 3; ++f) if (planned[f] < 0 || owned->live[f] < 0) return 0;
    *admission = *base;
    *committed = *owned;
    /* Tracking can age out a still-live far actor. Count recognized foreign
     * population conservatively against concurrent capacity, including other
     * sources, so untracking cannot create replacement headroom. */
    if (committed->total_live > 64) committed->total_live = 64;
    for (int f = 0; f < 3; ++f) if (f != native && planned[f] > committed->live[f]) {
        int extra = planned[f] - committed->live[f];
        committed->live[f] = planned[f];
        if (extra >= 64 - committed->total_live) committed->total_live = 64;
        else committed->total_live += extra;
    }
    admission->total_cap = 64;
    admission->faction_cap = chosen == native ? 6 : 32;
    admission->mission_budget = 64;
    committed->mission_spawned = committed->total_live;
    int remaining = ChaosNormalDesiredRoom(planned,native,chosen);
    if (chosen == native && remaining > 6 - owned->live[chosen]) remaining = 6 - owned->live[chosen];
    if (admission->squad_size > 4) admission->squad_size = 4;
    if (admission->squad_size > remaining) admission->squad_size = remaining;
    if (admission->squad_size <= 0) return 0;
    return ChaosEffectiveSquadSize(admission, committed, chosen);
}

static inline unsigned ChaosNormalAdmissionReadyMask(const ChaosConfig* base,const ChaosEvidence* owned,
                                                     const int planned[3],int native,unsigned ready)
{
    for(int f=0;f<3;++f) {
        ChaosConfig local;ChaosEvidence committed;
        if(ChaosNormalAdaptiveAdmission(base,owned,planned,native,f,&local,&committed)<=0)ready&=~(1u<<f);
    }
    return ready;
}

/* Normal explicit Clone Wars only: retain the configured retry/backoff but
 * revisit accepted deficits or a known balanced baseline at most every20s.
 * A smaller user cooldown stays smaller. All-zero/unknown is not equilibrium. */
static inline int ChaosNormalCatchupDelay(const ChaosConfig* c)
{
    int base=c && c->cooldown>0 ? c->cooldown : 150;
    return base<20 ? base : 20;
}
static inline int ChaosNormalPopulationBalanced(const int planned[3],int native)
{
    int64_t total=0;
    if(!planned || native<0 || native>=3)return 0;
    for(int f=0;f<3;++f){if(planned[f]<0)return 0;total+=planned[f];}
    if(total<=0)return 0;
    for(int f=0;f<3;++f)if(ChaosNormalDesiredRoom(planned,native,f)>0)return 0;
    return 1;
}

static inline const char* ChaosRefuse(const ChaosConfig* c, const ChaosEvidence* e, int type)
{
    return ChaosRefuseEx(c, e, type, 0);
}

static int ChaosFactionFromDirectorMask(uint32_t mask)
{
    if (mask == CHAOS_NATIVE_BOTS_BIT) return CHAOS_BOTS;
    if (mask == CHAOS_NATIVE_SQUIDS_BIT) return CHAOS_SQUIDS;
    if (mask == CHAOS_NATIVE_BUGS_BIT) return CHAOS_BUGS;
    return -1;
}

static uint32_t ChaosDirectorMaskFromFaction(int faction)
{
    if (faction == CHAOS_BOTS) return CHAOS_NATIVE_BOTS_BIT;
    if (faction == CHAOS_SQUIDS) return CHAOS_NATIVE_SQUIDS_BIT;
    if (faction == CHAOS_BUGS) return CHAOS_NATIVE_BUGS_BIT;
    return 0u;
}

static uint32_t ChaosCargoFactionFromFaction(int faction)
{
    if (faction == CHAOS_BOTS) return 3u;
    if (faction == CHAOS_SQUIDS) return 4u;
    if (faction == CHAOS_BUGS) return 2u;
    return 0u;
}

/* ---- Fail-closed 32-byte runtime code pins (game.dll build 25480438) ---- */

typedef struct ChaosCodePin {
    uint32_t rva;
    const char* name;
    uint8_t bytes[32];
} ChaosCodePin;

enum {
    CPIN_SELECT_ROSTER = 0,
    CPIN_SPAWN_ROSTER_ROW,
    CPIN_HAS_HEADROOM,
    CPIN_SPAWN_TRANSPORT,
    CPIN_PROJECT_ANCHOR,
    CPIN_PARTICLE_FX,
    CPIN_BREACH_BURST,
    CPIN_LOOKUP_ENTITY_PKGS,
    CPIN_PKG_REQUEST,
    CPIN_PKG_RELEASE,
    CPIN_PKGS_IDLE,
    CPIN_PASSENGER_INIT_SLOT,
    CPIN_PASSENGER_RESOLVE_CARGO,
    CPIN_PASSENGER_UNLOAD_FACTION,
    CPIN_REMOVE_ENTITY,
    CPIN_REQUEST_ENTITY_SPAWN,
    CPIN_COUNT
};

static const ChaosCodePin kChaosCodePins[CPIN_COUNT] = {
    {0x0953150u, "SelectRosterIndex",
     {0x48, 0x89, 0x5c, 0x24, 0x10, 0x44, 0x88, 0x4c, 0x24, 0x20, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41,
      0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xec, 0x40, 0x4d, 0x8b, 0xe0, 0x8b, 0xda, 0x4c, 0x8b}},
    {0x0953580u, "SpawnRosterRow",
     {0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8d, 0xac,
      0x24, 0xa8, 0xfd, 0xff, 0xff, 0x48, 0x81, 0xec, 0x58, 0x03, 0x00, 0x00, 0x44, 0x0f, 0x29, 0xbc}},
    {0x0952eb0u, "HasHeadroom",
     {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x4c,
      0x8b, 0x15, 0xa2, 0x35, 0x9d, 0x02, 0x45, 0x33, 0xc9, 0x41, 0x0f, 0xb6, 0xf0, 0x8b, 0xfa, 0x48}},
    {0x08b61f0u, "SpawnTransportEncounter",
     {0x48, 0x89, 0x5c, 0x24, 0x20, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8d,
      0xac, 0x24, 0x60, 0xf6, 0xff, 0xff, 0x48, 0x81, 0xec, 0xa0, 0x0a, 0x00, 0x00, 0x0f, 0x29, 0xb4}},
    {0x08b5c80u, "ProjectGroundAnchor",
     {0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x18, 0x55, 0x56, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48, 0x81,
      0xec, 0xe0, 0x00, 0x00, 0x00, 0x0f, 0x29, 0x70, 0xc8, 0x0f, 0x29, 0x78, 0xb8, 0x44, 0x0f, 0x29}},
    {0x13c6d30u, "TriggerParticleFx",
     {0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x08, 0x48, 0x89, 0x70, 0x18, 0x48, 0x89, 0x50, 0x10, 0x57,
      0x48, 0x81, 0xec, 0x90, 0x00, 0x00, 0x00, 0x8b, 0x94, 0x24, 0xd8, 0x00, 0x00, 0x00, 0x48, 0x8b}},
    {0x0be1340u, "TriggerBreachBurst",
     {0x4c, 0x8b, 0xdc, 0x45, 0x89, 0x43, 0x18, 0x48, 0x81, 0xec, 0x98, 0x00, 0x00, 0x00, 0x48, 0x8b,
      0x05, 0xbb, 0xac, 0xa5, 0x01, 0x48, 0x33, 0xc4, 0x48, 0x89, 0x84, 0x24, 0x80, 0x00, 0x00, 0x00}},
    {0x04f8af0u, "LookupEntityPackages",
     {0x48, 0x85, 0xc9, 0x74, 0x71, 0x48, 0x8b, 0x05, 0x9c, 0x34, 0xf7, 0x02, 0x44, 0x8b, 0xc1, 0x4c,
      0x8b, 0x90, 0xe0, 0x26, 0xf1, 0x00, 0x48, 0xb8, 0x75, 0x64, 0xcf, 0x40, 0x54, 0x3a, 0xb2, 0x67}},
    {0x12fe350u, "RefcountedPackageRequest",
     {0x45, 0x85, 0xc0, 0x0f, 0x84, 0x75, 0x01, 0x00, 0x00, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xec,
      0x38, 0x48, 0x89, 0x5c, 0x24, 0x50, 0x4c, 0x8b, 0xfa, 0x48, 0x89, 0x6c, 0x24, 0x58, 0x4c, 0x8b}},
    {0x12fe4e0u, "RefcountedPackageRelease",
     {0x45, 0x85, 0xc0, 0x0f, 0x84, 0x60, 0x01, 0x00, 0x00, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xec,
      0x38, 0x48, 0x89, 0x5c, 0x24, 0x50, 0x4c, 0x8b, 0xfa, 0x48, 0x89, 0x6c, 0x24, 0x58, 0x4c, 0x8b}},
    {0x12fe680u, "ArePackagesIdle",
     {0x48, 0x83, 0xec, 0x28, 0x48, 0x8b, 0x05, 0x7d, 0x7c, 0x02, 0x02, 0x48, 0x8b, 0x48, 0x10, 0xff,
      0x91, 0x40, 0x03, 0x00, 0x00, 0x85, 0xc0, 0x0f, 0x94, 0xc0, 0x48, 0x83, 0xc4, 0x28, 0xc3, 0xcc}},
    {0x0687e5eu, "PassengerInitSlot",
     {0x8b, 0x42, 0x08, 0x4d, 0x8b, 0xf9, 0x3b, 0x05, 0xca, 0xbd, 0xdf, 0x02, 0x4d, 0x8b, 0xe8, 0x48,
      0x8b, 0x2d, 0x4c, 0xee, 0xc9, 0x02, 0x4c, 0x8b, 0xf2, 0x74, 0x4f, 0x44, 0x8b, 0x55, 0x28, 0x33}},
    {0x0683e50u, "PassengerResolveCargo",
     {0x40, 0x53, 0x55, 0x56, 0x48, 0x81, 0xec, 0xa0, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x05, 0xae, 0x81,
      0xfb, 0x01, 0x48, 0x33, 0xc4, 0x48, 0x89, 0x84, 0x24, 0x80, 0x00, 0x00, 0x00, 0x49, 0x8b, 0x69}},
    {0x06852f0u, "PassengerUnloadFaction",
     {0x74, 0x48, 0x3b, 0xc8, 0x74, 0x48, 0xff, 0xc2, 0x41, 0x3b, 0xd1, 0x72, 0xe3, 0xb8, 0xff, 0xff,
      0xff, 0xff, 0x8b, 0xc8, 0x43, 0x8b, 0x04, 0x2c, 0x4c, 0x6b, 0xf9, 0x1c, 0x4c, 0x03, 0x7f, 0x48}},
    {0x0fdc310u, "RemoveEntity",
     {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x30, 0x3b, 0x15, 0x4c, 0x82, 0x4a, 0x02,
      0x8b, 0xda, 0x48, 0x8b, 0xf9, 0x0f, 0x84, 0xd4, 0x00, 0x00, 0x00, 0x8b, 0xca, 0xe8, 0xbe, 0xd7}},
    {0x0fd9710u, "RequestEntitySpawn",
     {0x4c, 0x8b, 0xdc, 0x49, 0x89, 0x5b, 0x10, 0x49, 0x89, 0x73, 0x20, 0x57, 0x48, 0x81, 0xec, 0xa0,
      0x00, 0x00, 0x00, 0x48, 0x8b, 0x05, 0xe6, 0x28, 0x66, 0x01, 0x48, 0x33, 0xc4, 0x48, 0x89, 0x84}},
};

typedef int (*ChaosReadCodeFn)(uintptr_t address, void* buffer, size_t size);

static int ChaosVerifyCodePins(ChaosReadCodeFn read_code, uintptr_t game_base, size_t game_size,
                               uint32_t* failed_rva, const char** failed_name)
{
    if (failed_rva) *failed_rva = 0u;
    if (failed_name) *failed_name = NULL;
    if (!read_code || !game_base || game_size < 0x3485000u) return 0;
    for (unsigned i = 0; i < CPIN_COUNT; i++) {
        uint8_t got[32];
        const ChaosCodePin* p = &kChaosCodePins[i];
        if ((size_t)p->rva + sizeof got > game_size ||
            read_code(game_base + p->rva, got, sizeof got) != 0 ||
            memcmp(got, p->bytes, sizeof got) != 0) {
            if (failed_rva) *failed_rva = p->rva;
            if (failed_name) *failed_name = p->name;
            return 0;
        }
    }
    return 1;
}

/* ---- Refcounted package map <75% guard & deduplication ---- */

static inline int ChaosRefMapInspect(const uint8_t* entries, uint32_t capacity, uint64_t empty_key,
                                     uint64_t pkg_id, uint32_t* used_out, int* already_present,
                                     uint32_t* slot_out, uint64_t* refcount_out)
{
    uint32_t used = 0;
    int present = 0;
    if (used_out) *used_out = 0;
    if (already_present) *already_present = 0;
    if (slot_out) *slot_out = 0xFFFFFFFFu;
    if (refcount_out) *refcount_out = 0ULL;
    if (!entries || capacity < 16u || capacity > 65536u || (capacity & (capacity - 1u)) != 0u ||
        pkg_id == 0ULL || pkg_id == empty_key)
        return 0;
    for (uint32_t i = 0; i < capacity; i++) {
        uint64_t key = 0;
        memcpy(&key, entries + (size_t)i * 16u, sizeof key);
        if (key != empty_key && key != 0ULL) {
            ++used;
            if (key == pkg_id && !present) {
                uint64_t rc = 0;
                memcpy(&rc, entries + (size_t)i * 16u + 8u, sizeof rc);
                present = 1;
                if (slot_out) *slot_out = i;
                if (refcount_out) *refcount_out = rc;
            }
        }
    }
    if (used_out) *used_out = used;
    if (already_present) *already_present = present;
    /* Keep ref map strictly <75% full after inserting a new package. */
    return present || ((uint64_t)(used + 1u) * 4ULL < (uint64_t)capacity * 3ULL);
}

static inline int ChaosRefMapHasHeadroom(const uint8_t* entries, uint32_t capacity, uint64_t empty_key,
                                         uint64_t pkg_id, uint32_t* used_out, int* already_present)
{
    return ChaosRefMapInspect(entries, capacity, empty_key, pkg_id, used_out, already_present, NULL, NULL);
}

/* ---- Ground anchor spatial guard (Z up in Helldivers 2 world space) ---- */

static int ChaosAnchorValidRange(const float anchor[3], const float target_player[3],
                                 const float (*living_players)[3], int living_count,
                                 float min_target_r, float max_target_r,
                                 float min_all_r, float max_abs_dz)
{
    if (!anchor || !target_player || !living_players || living_count <= 0) return 0;
    if (!isfinite(min_target_r) || min_target_r <= 0.0f) min_target_r = 38.0f;
    if (!isfinite(max_target_r) || max_target_r < min_target_r) max_target_r = 62.0f;
    if (!isfinite(min_all_r) || min_all_r <= 0.0f) min_all_r = 28.0f;
    if (!isfinite(max_abs_dz) || max_abs_dz <= 0.0f) max_abs_dz = 12.0f;
    for (int i = 0; i < 3; i++) {
        if (!isfinite(anchor[i]) || fabsf(anchor[i]) > 50000.0f) return 0;
        if (!isfinite(target_player[i]) || fabsf(target_player[i]) > 50000.0f) return 0;
    }
    if (anchor[0] == 0.0f && anchor[1] == 0.0f && anchor[2] == 0.0f) return 0;
    float dx = anchor[0] - target_player[0];
    float dy = anchor[1] - target_player[1];
    float dz = anchor[2] - target_player[2];
    float d2 = dx * dx + dy * dy;
    if (d2 < min_target_r * min_target_r || d2 > max_target_r * max_target_r || fabsf(dz) > max_abs_dz) return 0;
    for (int i = 0; i < living_count; i++) {
        float px = living_players[i][0], py = living_players[i][1], pz = living_players[i][2];
        if (!isfinite(px) || !isfinite(py) || !isfinite(pz)) continue;
        float pdx = anchor[0] - px;
        float pdy = anchor[1] - py;
        if (pdx * pdx + pdy * pdy < min_all_r * min_all_r) return 0;
    }
    return 1;
}

static int ChaosAnchorValidEx(const float anchor[3], const float target_player[3],
                              const float (*living_players)[3], int living_count,
                              float max_abs_dz)
{
    return ChaosAnchorValidRange(anchor, target_player, living_players, living_count,
                                 38.0f, 62.0f, 28.0f, max_abs_dz);
}

static inline int ChaosAnchorValid(const float anchor[3], const float target_player[3],
                                   const float (*living_players)[3], int living_count)
{
    return ChaosAnchorValidEx(anchor, target_player, living_players, living_count, 12.0f);
}

/* ---- Enemy entity classifier (sorted 64-bit resource hashes -> CHAOS_BOTS/SQUIDS/BUGS) ---- */

typedef struct ChaosEnemyEntry {
    uint64_t resource;
    uint8_t faction; /* CHAOS_BOTS=0, CHAOS_SQUIDS=1, CHAOS_BUGS=2 */
} ChaosEnemyEntry;

static const ChaosEnemyEntry kChaosEnemies[] = {
    {0x0002ba767df856f3ull, 0u}, {0x089833d2880d9e06ull, 0u}, {0x08e6ffc2474287bdull, 1u}, {0x09dfb04b2e578bc3ull, 0u},
    {0x09fe0be51a23396cull, 0u}, {0x0ab7b92b131c228cull, 2u}, {0x0adc9f9173ad8e1dull, 1u}, {0x10081acef6163ef6ull, 2u},
    {0x137988cea16458f7ull, 0u}, {0x16023e554fee830eull, 0u}, {0x1897bdd32105d2dcull, 0u}, {0x19e18b46ec55d94aull, 1u},
    {0x1a7fcdff98c664b0ull, 2u}, {0x1b5b9ac4f96b36e5ull, 0u}, {0x1e66ee1f6f7fd00eull, 0u}, {0x1f0a91729c0004e0ull, 2u},
    {0x20b9c7734daead65ull, 1u}, {0x215ce160a17be4cdull, 0u}, {0x257d805caa7e10c0ull, 0u}, {0x262351741c53ff0cull, 1u},
    {0x282eb766c1ffa6a1ull, 0u}, {0x2a12104f2853ae16ull, 0u}, {0x2cf3488c4845f8bdull, 0u}, {0x30cf04b2ec8c9bd4ull, 0u},
    {0x30f2dee2333f227aull, 0u}, {0x31bae74d2f064d8dull, 0u}, {0x32541fc4ec7c9cdcull, 2u}, {0x32cdeada234fb8dfull, 0u},
    {0x33b3e0ce8d179eecull, 0u}, {0x36aa99cce5e60146ull, 2u}, {0x3aff5fd7d5450b99ull, 2u}, {0x3d0e03e2d574e1caull, 2u},
    {0x3e0537d606438feaull, 0u}, {0x4019623142351cb6ull, 0u}, {0x44458a2c52b002fbull, 1u},
    {0x453fe22c634eb30full, 1u}, {0x49674794a165eda8ull, 0u}, {0x4e342031a9d5c4f9ull, 1u}, {0x4e97fb073bdc7a4bull, 2u},
    {0x51eea86bf6997e4eull, 2u}, {0x52018deb9ab6827eull, 0u}, {0x53d8919d7b8abd67ull, 0u}, {0x54e107dacf6929cbull, 0u},
    {0x57eed0eac346cd9dull, 0u}, {0x58b2b86c11369241ull, 0u}, {0x5ca832447445c0baull, 2u}, {0x5d142c3a73ebc634ull, 0u},
    {0x6021e22338333d88ull, 2u}, {0x604a794ec45bb820ull, 1u}, {0x611ba777783b08a2ull, 0u}, {0x63df3d07b7424588ull, 0u},
    {0x64090088502435ddull, 2u}, {0x64ba5f030b114ec1ull, 0u}, {0x672f7da17f3ba34aull, 2u}, {0x67dc32dca4f02d33ull, 1u},
    {0x6b202392f4ab605eull, 2u}, {0x6dab2eadf5d8b692ull, 0u}, {0x728421351d440ebcull, 2u}, {0x72a83e49ced6db3dull, 2u},
    {0x746a7f3beda32699ull, 0u}, {0x74e2285c01da4f71ull, 1u}, {0x78e1497571012c47ull, 1u}, {0x7acb4bd753b71de0ull, 1u},
    {0x7b48cacdbacb3881ull, 0u}, {0x7ece5304f868f6b3ull, 0u}, {0x82a87ad8d595b2baull, 0u}, {0x843d18d4b5512b63ull, 0u},
    {0x856e9710e45e760full, 0u}, {0x883401af2a98a5f6ull, 2u}, {0x8fb47dd28b398cf7ull, 0u}, {0x8fc2784308e9ba99ull, 0u},
    {0x8ff0a839830a7692ull, 2u}, {0x905809a4c28d8a45ull, 1u}, {0x9076eeed17fcee35ull, 0u}, {0x91ebd77931110afcull, 0u},
    {0x960b48a421a3faaaull, 2u}, {0x96110f9d6b010e02ull, 1u}, {0x9647b00cc3a9d36full, 0u}, {0x965eae5a51acdd4aull, 1u},
    {0x96ba14c9ebb49ce1ull, 0u}, {0x9926876b2375a1bbull, 0u}, {0x9a8a3aae287b230cull, 2u}, {0x9d8827fed763650eull, 0u},
    {0x9e2e17f2ccccafddull, 2u}, {0x9f57782f00e6ed20ull, 0u}, {0xa05bd1ec67b3ac4cull, 2u}, {0xa1f37bf2a40fbde4ull, 2u},
    {0xa35207c6f2150806ull, 2u}, {0xa381a11c07d3eb94ull, 2u}, {0xa4552f97033392f4ull, 0u}, {0xa6a68d8af177f3a1ull, 0u},
    {0xa71aafd82c6ebc92ull, 0u}, {0xaab438596f5e8fd9ull, 2u}, {0xabdb2e2a0479d8caull, 0u}, {0xac60e78435098c9dull, 1u},
    {0xae57fcdb49f74e98ull, 0u}, {0xae63e525853d7044ull, 0u}, {0xaeaef7a1851e6c9dull, 0u}, {0xaf0f9b3a163787a5ull, 0u},
    {0xaf8529d541954e88ull, 1u}, {0xb056f8fc74aba02dull, 0u}, {0xb2a6fa1e4284c7e6ull, 2u}, {0xb4ed319b39f5457bull, 0u},
    {0xb5dbc0c240c921adull, 0u}, {0xb8580cac32214fc0ull, 0u}, {0xb92435fbf60f0748ull, 0u}, {0xb940c889d77f8219ull, 0u},
    {0xbc242702fb46b7e7ull, 0u}, {0xbe39e313a1e46bb9ull, 2u}, {0xbe743b2faa3a6e26ull, 0u}, {0xc0df2a134bd15ad5ull, 1u},
    {0xc2b9eb21b06f8378ull, 0u}, {0xc626d2bb495a202dull, 0u}, {0xc6449ffd9ea3779cull, 0u}, {0xc9bcccb0a54a82a4ull, 0u},
    {0xcbb1ba3366009c3aull, 0u}, {0xcc188f0c80505c6cull, 1u}, {0xcc7022fdd172089bull, 2u}, {0xccae5264acd591b7ull, 2u},
    {0xcd28a27a79be53d5ull, 0u}, {0xd1e990baf22d5a52ull, 2u}, {0xd37e8d120d2836e3ull, 0u}, {0xd465d9c7f77a07cbull, 2u},
    {0xd522fd4748d443a5ull, 2u}, {0xd5792f6856b06ba4ull, 0u}, {0xd63fcbff0851b7afull, 1u}, {0xd8cbc4a807a6d035ull, 0u},
    {0xd9511e9f6bd62e3full, 2u}, {0xda40bb347c7447f2ull, 1u}, {0xdac7d53fe0749f5full, 1u}, {0xdb90077e76faa025ull, 0u},
    {0xdb964631be1cf501ull, 2u}, {0xdcf8e74212fbee3bull, 2u}, {0xdfbacbd977a948dcull, 2u}, {0xe0353177f1329573ull, 0u},
    {0xe2e62fdd39407fe3ull, 0u}, {0xe44ec9f9b3fe1d2aull, 0u}, {0xe683d2ca5618d74aull, 0u}, {0xe8f19a0aa958e46dull, 1u},
    {0xeacee39fa017b495ull, 2u}, {0xef04cb84d097a497ull, 2u}, {0xef570293245a17c2ull, 0u}, {0xf0b26fa9258128d3ull, 2u},
    {0xf1610ac48cdc5240ull, 1u}, {0xf196069e7e14c497ull, 1u}, {0xf22d027b37bef107ull, 1u}, {0xf540ca9d9d4a422eull, 2u},
    {0xf66d0bad8693779aull, 0u}, {0xf79cd8bb654397dfull, 2u}, {0xf8131632aa867107ull, 0u}, {0xf8b5a81a86d5d4ebull, 0u},
    {0xf96257fcae258caaull, 0u}, {0xfb9937035d652c43ull, 0u}, {0xfc8dec78be8ab47dull, 0u}, {0xfd5247653c897803ull, 2u},
    {0xfeb484ee972469f7ull, 0u}, {0xff5cc825b9571052ull, 0u},
};

static int ChaosIsKnownCorpseWrapper(uint64_t resource)
{
    return resource == 0x62928899DAC02979ull ||
           resource == 0xC6D5AF4610B26661ull ||
           resource == 0x9C311C48F9609212ull;
}

static int ChaosIsTransportResource(uint64_t resource)
{
    return resource == 0xDB90077E76FAA025ull || /* cyborg_dropship */
           resource == 0xD84FFC32A6E640A8ull || /* Automaton Dropship */
           resource == 0x74E2285C01DA4F71ull || /* illuminate_dropship */
           resource == 0x2AD2E055DAD21F6Eull;   /* illuminate_invasionship */
}

static inline int ChaosIsBotFabricatorResource(uint64_t resource)
{
    return resource == 0x4232EE48E2CFD24EULL || /* Bulk Fabricator */
           resource == 0xA8AE6952B375EF6CULL || /* Gunship Fabricator (cyborg_gunship_spawner) */
           resource == 0x5158E582FBEB26BDULL || /* spawner_factory_conscript_airborne */
           resource == 0x22CC0ED4CEB9CB68ULL || /* spawner_factory_conscript_assault */
           resource == 0xF0B98FB953B13960ULL || /* spawner_factory_conscript_base */
           resource == 0xA1A7B76B29088843ULL || /* spawner_factory_conscript_phalanx */
           resource == 0x4FB8EB356AC8553EULL;   /* spawner_factory_conscript_standard */
}

static inline int ChaosIsSquidOutpostResource(uint64_t resource)
{
    return resource == 0x2AD2E055DAD21F6EULL || /* illuminate_invasionship (parked Warp Ship) */
           resource == 0xB3C9CDB79DC17937ULL || /* il_spawner_ship (Warp Ship spawner) */
           resource == 0x7DF314C744F0D935ULL || /* il_spawner_portal (Warp Gateway) */
           resource == 0xA8B999A49716BF41ULL;   /* il_spawner_guy_staff */
}

static inline int ChaosIsWalkerResource(uint64_t resource)
{
    return resource == 0x79E4B3D2DA5E45E3ULL || /* EXO-45 Patriot (Empire AT-ST & Clones AT-TE) */
           resource == 0xC2D449ECF7FACAB1ULL || /* EXO-49 Emancipator (Clones AT-TE) */
           resource == 0x7B2326F6FD9C8069ULL || /* EXO-51 Lumberer */
           resource == 0x35DBF54F016F3624ULL || /* EXO-55 Breakthrough */
           resource == 0x058E6DC1D55C0720ULL;   /* EXO-45 alt */
}

/* Known SEAF trooper unit resource hashes (MurmurHash64A seed 0 of content/fac_super_earth/cha_seaf/cha_battlefront_seaf*).
 * All 11 variants allocate a GwNav::Bot walking-AI navigation agent and must be counted in walking_ai_slots. */
static inline int ChaosIsSeafSoldierResource(uint64_t resource)
{
    return resource == 0x75F7E96AF7DCD303ull || /* cha_battlefront_seaf */
           resource == 0x6B22AE8E5F669D4Full || /* cha_battlefront_seaf_2 */
           resource == 0xA00331F24DEEF2EEull || /* cha_battlefront_seaf_3 */
           resource == 0x548136F66F5C9B5Cull || /* cha_battlefront_seaf_4 */
           resource == 0xBCFC57848F206106ull || /* cha_battlefront_seaf_leader */
           resource == 0x78DABC7344E50234ull || /* cha_battlefront_seaf_leader_2 */
           resource == 0x14453B8FCB040099ull || /* cha_battlefront_seaf_medic */
           resource == 0x6FB1E73E00A84329ull || /* cha_battlefront_seaf_medic_2 */
           resource == 0xC47287D738BE91C3ull || /* cha_battlefront_seaf_medic_3 */
           resource == 0xBFB5C88D557595D8ull || /* cha_battlefront_seaf_specialist */
           resource == 0xA6DCC225E1263606ull;   /* cha_battlefront_seaf_specialist_2 */
}

/* Proven non-GwNav::Bot EntityManager resources (corpse wrappers, dismembered limbs, dropships/shuttles,
 * unpiloted Exosuits, and player avatars). Static map entities (fabricators, terminals, barrels, pickups,
 * crates, mines, props) are also excluded because walking_ai uses a positive AI allowlist, not a denylist. */
static inline int ChaosIsProvenNonWalkingResource(uint64_t resource)
{
    return ChaosIsKnownCorpseWrapper(resource) ||
           resource == 0xF4F37221DED4D51BULL || /* Passive Terminid breach portal */
           resource == 0x16F397CA5F51F271ULL || /* StratagemBall */
           resource == 0x10631A43E2E7F735ULL || /* StratagemBeacon timer */
           ChaosIsTransportResource(resource) ||
           resource == 0xB971B1141E1CBFACull ||
           resource == 0x49674794A165EDA8ull ||
           resource == 0x8FB47DD28B398CF7ull ||
           resource == 0xB8580CAC32214FC0ull ||
           resource == 0x3EC790806D0B0540ull || /* SEAF Pelican shuttle */
           resource == 0xA56F9F7E8CD25D04ull || /* Native 1401 SEAF Pelican */
           resource == 0xC2D449ECF7FACAB1ull || /* EXO-49 Emancipator (AT-TE) */
           resource == 0x79E4B3D2DA5E45E3ull || /* EXO-45 Patriot */
           resource == 0x058E6DC1D55C0720ull || /* EXO-45 alt */
           resource == 0x282EB766C1FFA6A1ull || /* Automaton / CIS HMP Gunship (flying aircraft) */
           resource == 0x19E18B46EC55D94Aull || /* Illuminate Stingray fighter (flying aircraft) */
           resource == 0x0BD0F9D59048E9D1ull || /* DSS Eagle Storm fighter */
           resource == 0x7DA414FB24E482DBull || /* Custom CIS Vulture Droid strafing fighter */
           resource == 0x4D1C334D294DFA97ull;   /* Player avatar */
}

static int ChaosEnemyFamily(uint64_t resource)
{
    size_t lo = 0, hi = sizeof kChaosEnemies / sizeof kChaosEnemies[0];
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (kChaosEnemies[mid].resource < resource) lo = mid + 1;
        else hi = mid;
    }
    if (lo < sizeof kChaosEnemies / sizeof kChaosEnemies[0] && kChaosEnemies[lo].resource == resource)
        return (int)kChaosEnemies[lo].faction;
    return -1;
}

/* ---- Bounded Chaos population & reservation tracker (O(1) hash-indexed for 3,000-unit theater) ---- */

#define CHAOS_MAX_TRACKED    4096
#define CHAOS_TRACKED_HT_CAP 8192u

typedef struct ChaosTrackedUnit {
    uint32_t entity;
    uint8_t faction;
    uint8_t active;
    uint8_t saw_health;
    uint8_t pad;
    double spawn_age;
} ChaosTrackedUnit;

typedef struct ChaosTracker {
    ChaosTrackedUnit units[CHAOS_MAX_TRACKED];
    uint16_t entity_ht[CHAOS_TRACKED_HT_CAP]; /* 0 = empty; slot + 1 when occupied */
    int high_water;
    int free_hint;
    int live[CHAOS_FACTIONS];
    int total_live;
    int reserved[CHAOS_FACTIONS];
    int mission_spawned;
} ChaosTracker;

typedef int (*ChaosAliveFn)(uint32_t entity, void* ctx);

static inline uint32_t ChaosTrackHash_(uint32_t entity)
{
    uint32_t h = entity * 0x9E3779B1u;
    h ^= h >> 16;
    return h & (CHAOS_TRACKED_HT_CAP - 1u);
}

static inline void ChaosTrackerRebuildHt_(ChaosTracker* t)
{
    memset(t->entity_ht, 0, sizeof t->entity_ht);
    int max_slot = -1;
    int first_free = -1;
    int limit = (t->high_water > 0 && t->high_water <= CHAOS_MAX_TRACKED) ? t->high_water : CHAOS_MAX_TRACKED;
    for (int i = 0; i < limit; i++) {
        if (!t->units[i].active) {
            if (first_free < 0) first_free = i;
            continue;
        }
        max_slot = i;
        uint32_t mask = CHAOS_TRACKED_HT_CAP - 1u;
        uint32_t idx = ChaosTrackHash_(t->units[i].entity);
        for (uint32_t p = 0; p < CHAOS_TRACKED_HT_CAP; p++) {
            uint32_t s = (idx + p) & mask;
            if (t->entity_ht[s] == 0u) {
                t->entity_ht[s] = (uint16_t)(i + 1);
                break;
            }
        }
    }
    t->high_water = max_slot + 1;
    t->free_hint = (first_free >= 0) ? first_free : t->high_water;
}

static void ChaosTrackerReset(ChaosTracker* t)
{
    memset(t, 0, sizeof *t);
}

static void ChaosTrackerRecount(ChaosTracker* t)
{
    memset(t->live, 0, sizeof t->live);
    t->total_live = 0;
    int limit = (t->high_water > 0 && t->high_water <= CHAOS_MAX_TRACKED) ? t->high_water : CHAOS_MAX_TRACKED;
    for (int i = 0; i < limit; i++) {
        if (!t->units[i].active) continue;
        int f = (int)t->units[i].faction;
        if (f >= 0 && f < CHAOS_FACTIONS) {
            ++t->live[f];
            ++t->total_live;
        }
    }
    ChaosTrackerRebuildHt_(t);
}

static void ChaosTrackerPrune(ChaosTracker* t, ChaosAliveFn alive_fn, void* ctx)
{
    int changed = 0;
    int limit = (t->high_water > 0 && t->high_water <= CHAOS_MAX_TRACKED) ? t->high_water : CHAOS_MAX_TRACKED;
    for (int i = 0; i < limit; i++) {
        if (!t->units[i].active) continue;
        if (alive_fn && !alive_fn(t->units[i].entity, ctx)) {
            t->units[i].active = 0;
            changed = 1;
        }
    }
    if (changed) ChaosTrackerRecount(t);
}

static int ChaosTrackerHasEntity(const ChaosTracker* t, uint32_t entity)
{
    if (!t || entity == 0 || entity == 0xFFFFFFFFu || t->total_live <= 0) return 0;
    uint32_t mask = CHAOS_TRACKED_HT_CAP - 1u;
    uint32_t idx = ChaosTrackHash_(entity);
    for (uint32_t p = 0; p < CHAOS_TRACKED_HT_CAP; p++) {
        uint16_t v = t->entity_ht[(idx + p) & mask];
        if (v == 0u) return 0;
        const ChaosTrackedUnit* u = &t->units[(unsigned)v - 1u];
        if (u->active && u->entity == entity) return 1;
    }
    return 0;
}

static int ChaosTrackerRecordSpawnAt(ChaosTracker* t, int faction, uint32_t entity, int consume_reservation, double now_age)
{
    if (faction < 0 || faction >= CHAOS_FACTIONS || entity == 0 || entity == 0xFFFFFFFFu) return 0;
    if (ChaosTrackerHasEntity(t, entity)) return 0;
    int start = (t->free_hint >= 0 && t->free_hint < CHAOS_MAX_TRACKED) ? t->free_hint : 0;
    for (int step = 0; step < CHAOS_MAX_TRACKED; step++) {
        int i = (start + step) % CHAOS_MAX_TRACKED;
        if (!t->units[i].active) {
            t->units[i].entity = entity;
            t->units[i].faction = (uint8_t)faction;
            t->units[i].active = 1u;
            t->units[i].saw_health = 0u;
            t->units[i].spawn_age = now_age;
            if (i + 1 > t->high_water) t->high_water = i + 1;
            t->free_hint = i + 1;
            uint32_t mask = CHAOS_TRACKED_HT_CAP - 1u;
            uint32_t idx = ChaosTrackHash_(entity);
            for (uint32_t p = 0; p < CHAOS_TRACKED_HT_CAP; p++) {
                uint32_t s = (idx + p) & mask;
                if (t->entity_ht[s] == 0u) {
                    t->entity_ht[s] = (uint16_t)(i + 1);
                    break;
                }
            }
            ++t->live[faction];
            ++t->total_live;
            if (consume_reservation && t->reserved[faction] > 0) --t->reserved[faction];
            else ++t->mission_spawned;
            return 1;
        }
    }
    return 0;
}

static inline int ChaosTrackerRecordSpawn(ChaosTracker* t, int faction, uint32_t entity, int consume_reservation)
{
    return ChaosTrackerRecordSpawnAt(t, faction, entity, consume_reservation, 0.0);
}

static void ChaosTrackerReserveWave(ChaosTracker* t, int faction, int count)
{
    if (faction < 0 || faction >= CHAOS_FACTIONS || count <= 0) return;
    t->reserved[faction] += count;
    t->mission_spawned += count;
}

static void ChaosTrackerReleaseUnusedReservations(ChaosTracker* t, int faction)
{
    if (faction < 0 || faction >= CHAOS_FACTIONS || t->reserved[faction] <= 0) return;
    t->mission_spawned -= t->reserved[faction];
    if (t->mission_spawned < 0) t->mission_spawned = 0;
    t->reserved[faction] = 0;
}

static int ChaosEffectiveLiveTotal(const ChaosTracker* t)
{
    return t->total_live + t->reserved[0] + t->reserved[1] + t->reserved[2];
}

static int ChaosEffectiveLiveFaction(const ChaosTracker* t, int faction)
{
    if (faction < 0 || faction >= CHAOS_FACTIONS) return 0;
    return t->live[faction] + t->reserved[faction];
}

/* ---- Mutual hostility ignore_mask narrowing ---- */

static uint32_t ChaosNarrowIgnoreMask(uint32_t cur_ignore, uint32_t own_mask,
                                      uint32_t all_enemy_masks, uint32_t player_mask)
{
    uint32_t foreign_enemy_masks = all_enemy_masks & ~own_mask & ~player_mask;
    return cur_ignore & ~foreign_enemy_masks;
}

/* ---- SDK 16 Co-op Sync & Peer Preload Readiness Packets ------------------------------------------------------- */

#define CHAOS_SHARE_KEY_STATE 0x4348414F53303330ULL /* "CHAOS030" */
#define CHAOS_SYNC_MAGIC      0x334F4843u           /* "CHO3" */
#define CHAOS_SYNC_VERSION    4u

#define CHAOS_MAX_PEERS            4
#define CHAOS_LATE_JOIN_HELLO_S    10.0
#define CHAOS_PEER_PREPARE_GRACE_S 120.0
#define CHAOS_PEER_PRELOAD_GRACE_S 30.0

/* Auxiliary mission-bundle residency bits carried in ChaosPeerMsg.resident_mask alongside faction bits 0..2 */
#define CHAOS_RES_MASK_EAGLE       0x08u
#define CHAOS_RES_MASK_ATTE        0x10u
#define CHAOS_RES_MASK_GUNSHIP     0x20u

enum {
    CHAOS_MSG_PEER_STATUS = 1u
};

typedef struct ChaosSharedState {
    uint32_t magic;
    uint16_t version;
    uint8_t native_faction; /* 0..2 or 0xFF */
    uint8_t landed;         /* 0 or 1 */
    uint16_t mission_spawned;
    uint16_t attempts;
    uint32_t epoch;
    int32_t cooldown_rem_ms;
    uint32_t last_wave_seq;
    uint8_t active_wave;
    uint8_t active_faction;
    uint8_t empire_mode;
    uint8_t capital_takedown_seq;
    uint8_t capital_takedown_reason;
    uint8_t reserved_pad[3];
    uint32_t gunship_net_ids[2];
    uint64_t host_peer;      /* Named LocalUser.host_peer: reject stale rows from a previous host. */
} ChaosSharedState;

typedef struct ChaosPeerMsg {
    uint32_t magic;
    uint16_t version;
    uint8_t kind;          /* CHAOS_MSG_PEER_STATUS */
    uint8_t resident_mask; /* bit f set when foreign faction f is resident */
    uint8_t in_mission;    /* 1 in HF_STATE_MISSION, 0 in PREPARE/other */
    uint8_t reserved[3];
    uint32_t epoch;
} ChaosPeerMsg;

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(ChaosSharedState) == 48, "ChaosSharedState must fit HF_SHARE_VALUE_MAX (64)");
_Static_assert(sizeof(ChaosPeerMsg) == 16, "ChaosPeerMsg fixed wire layout");
#endif

static int ChaosSharedStateValid(const ChaosSharedState* s)
{
    return s && s->magic == CHAOS_SYNC_MAGIC && s->version == CHAOS_SYNC_VERSION;
}

static int ChaosPeerMsgValid(const ChaosPeerMsg* m)
{
    return m && m->magic == CHAOS_SYNC_MAGIC && m->version == CHAOS_SYNC_VERSION &&
           m->kind == CHAOS_MSG_PEER_STATUS;
}

static uint8_t ChaosRequiredForeignMask(int native_faction)
{
    uint8_t m = 0;
    for (int f = 0; f < CHAOS_FACTIONS; f++) {
        if (f != native_faction) m |= (uint8_t)(1u << f);
    }
    return m;
}

#endif

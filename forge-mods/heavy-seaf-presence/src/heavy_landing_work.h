#ifndef CLONEDIVERS_HEAVY_LANDING_WORK_H
#define CLONEDIVERS_HEAVY_LANDING_WORK_H

#include <stdint.h>

/* Use horizontal clearance even on hills. Seated passengers travel with
 * their ship and are excluded by the collector before testing ground troops. */
constexpr float HeavyLandingRadius = 28.0f;
struct HeavyProtection {
    enum Kind { player, equipment, vehicle, objective, soldier, civilian };
    struct Body { float p[3], radius; Kind kind; };
    Body bodies[512];
    unsigned count;

    bool Add(Kind kind, const float* p, float radius) {
        if (count == sizeof bodies / sizeof bodies[0]) return false;
        bodies[count++] = {{p[0], p[1], p[2]}, radius, kind};
        return true;
    }
    bool Clear(const float* ground) const {
        unsigned troops = 0;
        for (unsigned i = 0; i < count; ++i) {
            const Body& b = bodies[i];
            const float x = ground[0] - b.p[0], y = ground[1] - b.p[1], d2 = x*x + y*y;
            if (b.kind == soldier) {
                if (d2 < 12*12 || (d2 < 24*24 && ++troops >= 3)) return false;
            } else if (d2 < HeavyLandingRadius * HeavyLandingRadius) return false;
        }
        return true;
    }
};

/* One director turn, measured on the game thread. No per-probe logging, heap
 * allocation or retained reference to the engine. All times are QPC ticks
 * until the turn has finished. A missing clock is distinct from a fast call. */
struct HeavySiteSample {
    uint64_t begin, first_probe, last_probe, native, longest, dispatch_begin, end;
    unsigned checks, misses, nonfinite, nearby, accepted, peak_index;
    int invalid;
    unsigned first, turn, recheck, outer;
    uint64_t age, generation;

    uint64_t Duration(uint64_t a, uint64_t b) {
        if (a == 0 || b < a) {
            invalid = 1;
            return 0;
        }
        return b - a;
    }

    void Probe(uint64_t before, uint64_t after, bool found, bool finite, bool separate) {
        if (!checks) first_probe = before;
        (void)Duration(checks ? last_probe : begin, before);
        const uint64_t elapsed = Duration(before, after);
        last_probe = after;
        ++checks;
        if (elapsed >= longest) {
            longest = elapsed;
            peak_index = checks;
        }
        native += elapsed;
        if (!found) ++misses;
        else if (!finite) ++nonfinite;
        else if (!separate) ++nearby;
        else ++accepted;
    }

    void Finish(uint64_t at) {
        end = at;
        (void)Duration(begin, end);
        if (checks) (void)Duration(last_probe, end);
        if (dispatch_begin) (void)Duration(checks ? last_probe : begin, dispatch_begin);
        if (dispatch_begin) (void)Duration(dispatch_begin, end);
        if (accepted > 1 || recheck > accepted || (accepted > recheck) != (dispatch_begin != 0) ||
            checks != misses + nonfinite + nearby + accepted) invalid = 1;
    }

    uint64_t Wall() const { return end >= begin ? end - begin : 0; }
    uint64_t Search() const { return checks && last_probe >= first_probe ? last_probe - first_probe : 0; }
    uint64_t Dispatch() const { return dispatch_begin && end >= dispatch_begin ? end - dispatch_begin : 0; }
    uint64_t Outside() const {
        return Wall() >= Search() + Dispatch() ? Wall() - Search() - Dispatch() : 0;
    }
};

static inline uint64_t HeavySiteUs(uint64_t ticks, uint64_t frequency)
{
    if (!frequency) return 0;
    return (ticks / frequency) * 1000000ULL + ((ticks % frequency) * 1000000ULL) / frequency;
}

/* These indices represent work still owed by a single existing squad.
 * The cursor retains no engine references or previous search results.
 * The wide profile has the center and 32 surrounding XY positions. The ordinary
 * search has the center and 16 surrounding positions. Each has five heights. */
enum { HEAVY_SITE_DEFER = 4, HEAVY_SITE_INVALIDATED = 5, HEAVY_SITE_RECHECK = 6 };
enum { HEAVY_SITE_TURN_US = 2000 };
constexpr unsigned HeavyWideProbes = 165;
constexpr unsigned HeavyOuterProbes = 32;

struct HeavySitePoint {
    unsigned ring, angle, height;
};

static inline HeavySitePoint HeavySiteAt(unsigned ordinal)
{
    const unsigned xy = ordinal / 5u;
    return HeavySitePoint{xy ? 1u + (xy - 1u) / 8u : 0u, xy ? (xy - 1u) % 8u : 0u, ordinal % 5u};
}

/* Intermediate work has no catch-up. Use the same simulation time as the
 * quarter-second service. The total cap also bounds very fast machines. */
struct HeavySiteSurveyClock {
    unsigned slices;
    float last;

    void Reset() { slices = 0; last = 0.0f; }

    bool Allow(float elapsed) {
        if (!(elapsed < 0.25f && elapsed - last >= 0.015f) || slices >= 12u) return false;
        ++slices;
        last = elapsed;
        return true;
    }
};

struct HeavySiteCursor {
    uint64_t generation, started, last;
    uint32_t owner, character, type;
    unsigned next, limit, turns;
    unsigned spread_from;
    unsigned regular_at; // One expensive leading-wave position, zero if none.
    unsigned prior_base; // Nearest-ring ordinal, never a saved position.
    bool service_only;
    bool paired_ring; // True only after an expensive, empty first terrain probe.
    bool early_lead_base;
    bool follow_prefix, early_follow_base;
    unsigned slow_lead_prefix, slow_follow_prefix;
    bool recover_frame; // Consumed on the next tick, even if regular service is due.
    int squad;
    bool wait_for_service;
    bool provisional_used;
    bool terrain_seen; // Only a full native miss qualifies for the mesa pass.

    void Clear() {
        const uint64_t version = generation + 1u;
        *this = HeavySiteCursor{};
        generation = version;
    }

    bool Pending() const { return limit && next < limit; }

    unsigned LeadOrdinal(unsigned index) const {
        // A slow first miss can precede the same long search on each
        // shuttle. Try the previous leader's expensive base on the next
        // regular service. Shift each intervening point by just one.
        if (prior_base && index) {
            if (index == 1u) return prior_base;
            const unsigned previous = slow_lead_prefix == 6u ? 4u + prior_base / 5u : prior_base;
            if (index <= previous) --index;
        }
        if (early_lead_base && index && index <= 5u)
            return index == 1u ? 5u : index - 1u;
        // The ordinary first six positions cover the center heights
        // and first 20 m base. Promoting a previous base can push the
        // sixth to turn seven. After six full-budget misses, survey
        // the other bases before raising the ring. No point moves to
        // a later ring or waits more than seven extra turns.
        if (slow_lead_prefix != 6u || index < 6u || index >= 45u) return index;
        if (index < 13u) return (index - 4u) * 5u;
        const unsigned raised = index - 13u;
        return 6u + raised + raised / 4u;
    }

    // One slow empty center can be followed by four more expensive misses
    // at the same XY. Give the nearest low neighbour one turn ahead of
    // those heights. Even an isolated raised center waits only one probe.
    void MissedLeadSite(uint64_t us) {
        if (limit != 165u || squad != 0 || type != 116u || provisional_used) return;
        if (next <= 6u && next == slow_lead_prefix + 1u && us >= HEAVY_SITE_TURN_US) {
            ++slow_lead_prefix;
            if (next == 6u && regular_at >= 6u && regular_at < 45u) {
                for (unsigned i = 6u; i < 45u; ++i)
                    if (LeadOrdinal(i) == regular_at) { regular_at = i; break; }
            }
        }
        if (next == 1u && us >= 16667u && regular_at >= 10u &&
            regular_at <= 40u && regular_at % 5u == 0u) {
            prior_base = regular_at;
            regular_at = 1u;
        }
        if (next != 1u || early_lead_base || us < 33334u) return;
        early_lead_base = true;
        // The prior timing hint identifies a point, not a turn number.
        if (!prior_base && regular_at && regular_at <= 5u)
            regular_at = regular_at == 5u ? 1u : regular_at + 1u;
    }

    // A costly follower miss can spend consecutive frames trying five
    // heights at the same XY. Try unseen bases before those heights.
    bool Outer() const { return next >= HeavyWideProbes; }

    unsigned Ordinal() const {
        if (Outer()) return next;
        if (!spread_from || next < spread_from) {
            if (early_follow_base && next && next <= 5u) return next == 1u ? 5u : next - 1u;
            // After six expensive empty turns the first follower has
            // covered 0..5 in either order. Bring forward only 10 and 15.
            // Raised points 6..9 wait two checks, 11..14 wait one.
            if (slow_follow_prefix == 6u && next >= 6u && next < 16u) {
                if (next < 8u) return (next - 4u) * 5u;
                return next < 12u ? next - 2u : next - 1u;
            }
            return LeadOrdinal(next);
        }
        // If the first neighbour already ran, exclude its base from the
        // remaining horizontal sweep, but retain every raised point.
        unsigned first_xy = (spread_from + 4u) / 5u;
        if (early_follow_base && spread_from <= 5u) first_xy = 2u;
        // Spread must skip every base already visited. The remaining
        // raised heights still form a single ordered suffix.
        if (slow_follow_prefix == 6u && spread_from >= 7u && spread_from <= 16u)
            first_xy = spread_from == 7u ? 3u : 4u;
        const unsigned bases = limit / 5u - first_xy;
        const unsigned offset = next - spread_from;
        if (paired_ring && offset < 8u) {
            // Try tangential opposites on the nearest ring, then the radial
            // and diagonal pairs. A blocked semicircle costs at most two
            // ring checks. The accepted site still needs every normal check.
            static const unsigned order[8] = {2, 6, 0, 4, 3, 7, 1, 5};
            const unsigned angle = ((unsigned)squad * 2u + order[offset]) % 8u;
            return (1u + angle) * 5u;
        }
        if (offset < bases) return (first_xy + offset) * 5u;
        const unsigned raised = spread_from - first_xy + (offset - bases);
        return (raised / 4u) * 5u + 1u + raised % 4u;
    }

    void MissedFollowup(uint64_t us, bool empty = false) {
        // Pause optional work after a single probe takes a full 60 Hz
        // frame. Regular service still retries. Resume optional work once
        // a fresh probe fits within the usual 2 ms search allowance.
        if (us >= 16667u) {
            if (!spread_from) {
                // Even a costly miss on the early neighbour owes the
                // displaced +3 m point immediately on the next turn.
                spread_from = early_follow_base && next == 2u ? 3u : next;
                paired_ring = next == 1u && empty && us >= 50000u && limit == 165u &&
                              squad > 0 && !provisional_used;
            }
            service_only = true;
        } else if (us < HEAVY_SITE_TURN_US) service_only = false;
    }

    // Only a search that an ordinary service has already started can
    // advance between services. Leave its last possible miss to that service.
    bool CanSurvey() const {
        // A provisional hit spends the only extra query for this search.
        // If validation fails, continue on scheduled turns only. This bounds
        // the total at the selected profile plus one optional recheck.
        return Pending() && next > 0 && next != regular_at && next + 1u < limit && !wait_for_service &&
               !provisional_used && !service_only;
    }

    bool Same(uint32_t host, uint32_t person, int index, uint32_t selection, bool wide) const {
        return owner == host && character == person && squad == index && type == selection &&
               (wide ? (limit == HeavyWideProbes || limit == HeavyWideProbes + HeavyOuterProbes)
                     : limit == 85u);
    }

    void BeginTurn(uint64_t now, uint32_t host, uint32_t person, int index, uint32_t selection, bool wide) {
        if (!Pending() || !Same(host, person, index, selection, wide) || now < last) {
            Clear();
            owner = host;
            character = person;
            type = selection;
            squad = index;
            limit = wide ? HeavyWideProbes : 85u;
            started = now;
        }
        wait_for_service = false;
        last = now;
        ++turns;
    }
};

/* Do not start another query after the soft time limit. A query already
 * executing cannot be preempted. A missing clock permits just one attempt.
 * Never consume a saved allowance on a later turn. */
static inline bool HeavySiteBudgetSpent(const HeavySiteSample& sample, uint64_t frequency, uint64_t now)
{
    if (!sample.checks) return false;
    // Cheap exhaustive searches still finish this frame. The finite cursor
    // bounds even a stopped timer. Never launch an extra probe on clock error.
    if (sample.invalid || !frequency || !sample.begin ||
        now < sample.begin) return true;
    return HeavySiteUs(now - sample.begin, frequency) >= HEAVY_SITE_TURN_US;
}
#endif

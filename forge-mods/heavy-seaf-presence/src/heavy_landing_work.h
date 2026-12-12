#ifndef CLONEDIVERS_HEAVY_LANDING_WORK_H
#define CLONEDIVERS_HEAVY_LANDING_WORK_H

#include <stdint.h>

/* One director turn, measured on the game thread. No per-probe logging, heap
 * allocation or retained reference to the engine. All times are QPC ticks
 * until the turn has finished. A missing clock is distinct from a fast call. */
struct HeavySiteSample {
    uint64_t begin, first_probe, last_probe, native, longest, dispatch_begin, end;
    unsigned checks, misses, nonfinite, nearby, accepted, peak_index;
    int invalid;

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
        if (accepted > 1 || (accepted != 0) != (dispatch_begin != 0) ||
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

#endif

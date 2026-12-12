#ifndef CD_FIELD_PRESSURE_OBSERVER_H
#define CD_FIELD_PRESSURE_OBSERVER_H

#include <limits.h>
#include <stdint.h>
#include <string.h>

/* Passive counters. No planner calls, object references, retries, or new sampling.
 * The two lanes measure different denominators and must never be combined. */
enum { CD_P_CHOICE, CD_P_TRANSPORT, CD_P_LANES };
enum { CD_P_WALK, CD_P_EM, CD_P_ROSTER, CD_P_LIFE, CD_P_FAMILY, CD_P_FLOORS };
enum { CD_P_UPSTREAM, CD_P_RESERVE, CD_P_HULL, CD_P_UNKNOWN, CD_P_DENIED, CD_P_ADMITTED, CD_P_CLASSES };
enum { CD_P_COMPLETE = 1, CD_P_INELIGIBLE, CD_P_BAD_TRACKER, CD_P_BAD_FAMILY, CD_P_BAD_DEBT };

typedef struct CdObservedDebt {
    int complete;
    int pending, known, visible, unseen;
    int normal, original, troops, ships;
    int weight;
} CdObservedDebt;

typedef struct CdObservedRoom {
    int status;
    int64_t floor[CD_P_FLOORS];
    CdObservedDebt debt;
    int64_t promised, tracker;
    unsigned queued, walking;
    unsigned cargo[3];
    int descriptors, roster;
} CdObservedRoom;

typedef struct CdPressureExample {
    CdObservedRoom room;
    double at;
    unsigned serial, required, available, requested, hulls, troops, extra;
} CdPressureExample;

typedef struct CdPressureLane {
    unsigned calls, kind[CD_P_CLASSES];
    unsigned binding[CD_P_FLOORS], tied, positive, without_cargo;
    unsigned need_20, need_40, other_need;
    unsigned with_unseen, unseen_alone, cargo_alone;
    unsigned admitted_hulls, issued_hulls, issued_troops;
    unsigned invalid[6];
    int overflow;
    CdPressureExample first, last;
} CdPressureLane;

typedef struct CdPressureWindow {
    CdPressureLane lane[CD_P_LANES][3];
    uint32_t epoch;
    unsigned batch, dropped;
    double since;
    int active;
} CdPressureWindow;

static void CdPressureAdd(CdPressureLane* lane, unsigned* count, unsigned n)
{
    if (*count > UINT_MAX - n) { *count = UINT_MAX; lane->overflow = 1; }
    else *count += n;
}

/* This only mirrors scalars from the existing unseen calculation. "visible"
 * is the descriptor count, not the number of confirmed live units. */
static void CdPressureDebt(CdObservedDebt* d, int pending, int owned, int visible,
                           int normal, int original, int troops, int ships)
{
    if (!d) return;
    d->pending += pending;
    d->known += owned - pending;
    d->visible += visible;
    if (owned > visible) d->unseen += owned - visible;
    d->normal += normal;
    d->original += original;
    d->troops += troops;
    d->ships += ships;
}

static void CdPressureMargins(CdObservedRoom* row, int64_t walking, int64_t descriptors,
                              int64_t roster, int64_t life, int64_t family)
{
    if (!row) return;
    row->floor[CD_P_WALK] = walking;
    row->floor[CD_P_EM] = descriptors;
    row->floor[CD_P_ROSTER] = roster;
    row->floor[CD_P_LIFE] = life;
    row->floor[CD_P_FAMILY] = family;
    row->status = row->debt.complete ? CD_P_COMPLETE : CD_P_BAD_DEBT;
}

static int64_t CdPressureLowest(const CdObservedRoom* row)
{
    int64_t floor = row->floor[0];
    for (int i=1; i<CD_P_FLOORS; ++i) if (row->floor[i]<floor) floor=row->floor[i];
    return floor;
}

/* This sensitivity holds the family limit and all other reservations fixed.
 * It cannot authorize spending a liability. Removing the indicated amount
 * from the common margins is only an arithmetic comparison. */
static int CdPressureCommonSufficient(const CdObservedRoom* row, unsigned required, int amount)
{
    return amount>0 && row->floor[CD_P_WALK] + amount >= required &&
           row->floor[CD_P_EM] + amount >= required &&
           row->floor[CD_P_ROSTER] + amount >= required &&
           row->floor[CD_P_LIFE] >= required && row->floor[CD_P_FAMILY] >= required;
}

static CdPressureLane* CdPressureSelect(CdPressureWindow* state, uint32_t epoch, double age, int lane, int faction)
{
    if (!state || lane<0 || lane>=CD_P_LANES || faction<0 || faction>=3) return NULL;
    if (state->epoch != epoch) {
        unsigned dropped = state->active ? 1u : 0u;
        memset(state,0,sizeof(*state));
        state->epoch = epoch;
        state->dropped = dropped;
    }
    if (!state->active) state->since=age;
    state->active=1;
    return &state->lane[lane][faction];
}

/* In can_transport the cooldown is tested before the active flight limit.
 * Later prerequisites (including cache suitability) are upstream exclusions. */
static int CdPressureFlightBlock(int cooldown_ready, int flights_avail)
{
    return cooldown_ready && !flights_avail ? CD_P_HULL : CD_P_UPSTREAM;
}

/* Upstream eligibility, reservation and hull tests all short circuit the
 * physical margin decision. Do not count an unevaluated gate as a refusal. */
static void CdPressureExcluded(CdPressureLane* lane, int kind)
{
    if (!lane || kind<CD_P_UPSTREAM || kind>CD_P_HULL) return;
    CdPressureAdd(lane,&lane->calls,1);
    CdPressureAdd(lane,&lane->kind[kind],1);
}

static void CdPressureMeasured(CdPressureLane* lane, const CdObservedRoom* row, double age,
                               int room, int required, int requested, int hulls, int troops, int extra)
{
    if (!lane) return;
    CdPressureAdd(lane,&lane->calls,1);
    if (!row || row->status != CD_P_COMPLETE || required<=0 || room<0 || room>560 ||
        requested<0 || hulls<0 || troops<0 || extra<0) {
        unsigned why = row && row->status>=CD_P_INELIGIBLE && row->status<=CD_P_BAD_DEBT
                     ? (unsigned)row->status : 0;
        CdPressureAdd(lane,&lane->kind[CD_P_UNKNOWN],1);
        CdPressureAdd(lane,&lane->invalid[why],1);
        return;
    }
    int64_t minimum = CdPressureLowest(row);
    int projected = minimum<=0 ? 0 : (minimum>560 ? 560 : (int)minimum);
    if (projected != room || row->debt.weight != row->debt.unseen + row->debt.normal +
                         2*row->debt.original + 2*row->debt.troops ||
        row->descriptors != row->debt.weight + 2*row->debt.ships ||
        row->roster != row->debt.weight ||
        (unsigned)row->debt.ships != row->cargo[0]+row->cargo[1]+row->cargo[2] ||
        row->promised != row->tracker + row->queued) {
        CdPressureAdd(lane,&lane->kind[CD_P_UNKNOWN],1);
        CdPressureAdd(lane,&lane->invalid[1],1);
        return;
    }
    if (required==20) CdPressureAdd(lane,&lane->need_20,1);
    else if (required==40) CdPressureAdd(lane,&lane->need_40,1);
    else CdPressureAdd(lane,&lane->other_need,1);
    if (room>=required) {
        CdPressureAdd(lane,&lane->kind[CD_P_ADMITTED],1);
        CdPressureAdd(lane,&lane->admitted_hulls,(unsigned)hulls);
        return;
    }
    CdPressureAdd(lane,&lane->kind[CD_P_DENIED],1);
    unsigned count=0;
    for (int i=0; i<CD_P_FLOORS; ++i) {
        if (row->floor[i] != minimum) continue;
        ++count;
        CdPressureAdd(lane,&lane->binding[i],1);
    }
    if (count>1u) CdPressureAdd(lane,&lane->tied,1);
    if (room>0) CdPressureAdd(lane,&lane->positive,1);
    if (!row->debt.ships && !row->debt.troops) CdPressureAdd(lane,&lane->without_cargo,1);
    if (row->debt.unseen>0) CdPressureAdd(lane,&lane->with_unseen,1);
    if (CdPressureCommonSufficient(row,(unsigned)required,row->debt.unseen))
        CdPressureAdd(lane,&lane->unseen_alone,1);
    if (CdPressureCommonSufficient(row,(unsigned)required,2*row->debt.troops))
        CdPressureAdd(lane,&lane->cargo_alone,1);
    CdPressureExample* example=&lane->last;
    example->room = *row;
    example->at=age;
    example->serial=lane->calls;
    example->required=(unsigned)required;
    example->available=(unsigned)room;
    example->requested=(unsigned)requested;
    example->hulls=(unsigned)hulls;
    example->troops=(unsigned)troops;
    example->extra=(unsigned)extra;
    if (!lane->first.serial) lane->first=*example;
}

static void CdPressureIssued(CdPressureLane* lane, unsigned troops)
{
    if (!lane) return;
    CdPressureAdd(lane,&lane->issued_hulls,1);
    CdPressureAdd(lane,&lane->issued_troops,troops);
}

static void CdPressureClose(CdPressureWindow* state, int retained)
{
    if (!state || !state->active) return;
    memset(state->lane,0,sizeof(state->lane));
    if (retained) state->dropped=0;
    else if (state->dropped<UINT_MAX) ++state->dropped;
    if (state->batch<UINT_MAX) ++state->batch;
    else state->dropped=UINT_MAX;
    state->active=0;
}

#endif

/* Native nodes are zero-based. Missing SensorEye names resolve to -1; a
 * one-node unit still has a valid root at zero. Never index before its poses. */
#ifndef CHAOS_SENSOR_NODE_GUARD_H
#define CHAOS_SENSOR_NODE_GUARD_H
typedef const float* (*UkNodePositionFn)(uint32_t, int32_t);
static const float kUkUnavailableSensorPosition[3] = {NAN, NAN, NAN};

static inline const float* UkSensorPositionChecked(UkNodePositionFn next,
    uint32_t unit, int32_t node, int alive, uint32_t count)
{
    if (!alive || !count) return kUkUnavailableSensorPosition;
    return next(unit, node >= 0 && (uint32_t)node < count ? node : 0);
}

#define UK_SENSOR_SEEN_SLOTS 256u

/* Per-unit deduplicator for CHAOS_SENSOR_NODE diagnostics: 256-slot lock-free open-addressed
 * linear-probe table (cleared on mission reset) so each unique unit missing SensorEye logs
 * strictly once per mission without overwriting colliding slots or emitting repeat heartbeats. */
static inline int UkSensorShouldLogUnit(volatile LONG seen_units[UK_SENSOR_SEEN_SLOTS],
                                        volatile LONG* unique_logged, uint32_t unit)
{
    LONG tag = (LONG)(unit ? unit : 0xFFFFFFFFu);
    uint32_t start = ((unit * 0x9E3779B1u) >> 24) & (UK_SENSOR_SEEN_SLOTS - 1u);
    for (uint32_t step = 0u; step < UK_SENSOR_SEEN_SLOTS; ++step) {
        uint32_t idx = (start + step) & (UK_SENSOR_SEEN_SLOTS - 1u);
        LONG cur = InterlockedCompareExchange(&seen_units[idx], tag, 0L);
        if (cur == 0L) {
            InterlockedIncrement(unique_logged);
            return 1;
        }
        if (cur == tag) {
            return 0;
        }
    }
    return 0;
}
#endif

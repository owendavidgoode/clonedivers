/* Build 25480438, exe+D7D040: void narrow-phase query with six pointer args.
 * Run 34 preserved NaN inverse directions below the overwritten traversal stack.
 * Invalid queries follow the native no-hit path: leave the collector unchanged.
 * Infinite inverse components are legal for zero direction components. */
#ifndef CHAOS_TREE_QUERY_GUARD_H
#define CHAOS_TREE_QUERY_GUARD_H
#define UK_TREE_QUERY_RVA 0xD7D040u

typedef void (*UkTreeQueryFn)(void*, void*, const void*, void*, void*, void*);

static inline unsigned UkTreeQueryInvalid(const void* query)
{
    if (!query) return 0x200u;
    float values[12];
    memcpy(values, (const uint8_t*)query+0x30, sizeof values);
    unsigned invalid = 0;
    for (unsigned i = 0; i < 3; ++i) {
        if (!isfinite(values[i])) invalid |= 1u << i;
        if (!isfinite(values[4+i])) invalid |= 8u << i;
        if (isnan(values[8+i])) invalid |= 64u << i;
    }
    return invalid;
}

static inline void UkTreeQueryChecked(UkTreeQueryFn next, void* shape, void* a2,
    const void* query, void* a4, void* a5, void* collector)
{
    if (!UkTreeQueryInvalid(query)) next(shape, a2, query, a4, a5, collector);
}
#endif

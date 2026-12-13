/* Match the network entity list to HellForge's 4096 EntityManager records.
 * The original ids[2048] overlap flags at 0x201c as soon as count grows.
 * Move both flag arrays into the old inline hash storage, and give the hash
 * its own 8192-slot allocation. The enclosing native object stays its size. */
#ifndef CHAOS_NETWORK_LIST_H
#define CHAOS_NETWORK_LIST_H
#include "network_list_pins.h"
#define UK_NETWORK_LIST_CTOR 0xFDD820u
#define UK_NETWORK_LIST_DTOR 0xFDD900u
#define UK_NETWORK_LIST_APPEND 0xFDDAD0u
#define UK_NETWORK_LIST_COMPONENTS 0x581320u
#define UK_NETWORK_LIST_CAPACITY 4096u
#define UK_NETWORK_LIST_MAP_SLOTS 8192u
#define UK_NETWORK_LIST_FLAG_A 0x401Cu
#define UK_NETWORK_LIST_FLAG_B 0x501Cu
#define UK_NETWORK_LIST_FLAGS 0x601Cu
#define UK_NETWORK_LIST_MAP 0xB020u

/* Compare metadata only, without dereferencing an unfamiliar table. */
static inline int UkNetworkListMatches(const uint8_t* queue, const uint64_t* entries)
{
    uintptr_t table = 0;
    uint32_t slots = 0;
    memcpy(&table, queue+UK_NETWORK_LIST_MAP, sizeof table);
    memcpy(&slots, queue+UK_NETWORK_LIST_MAP+8, sizeof slots);
    return table == (uintptr_t)entries && slots == UK_NETWORK_LIST_MAP_SLOTS;
}

/* Retire only the exact pointer we published. A replacement belongs to
 * its own publisher. Keep an already disabled queue disabled. */
static inline void UkNetworkListRetire(uint8_t* queue, const uint64_t* entries)
{
    uintptr_t table = 0;
    memcpy(&table, queue+UK_NETWORK_LIST_MAP, sizeof table);
    if (table != (uintptr_t)entries) return;
    uint32_t slots = 0;
    memcpy(&slots, queue+UK_NETWORK_LIST_MAP+8, sizeof slots);
    table = (uintptr_t)queue+0x3020u;
    memcpy(queue+UK_NETWORK_LIST_MAP, &table, sizeof table);
    if (slots > 4096u) {
        slots = 4096u;
        memcpy(queue+UK_NETWORK_LIST_MAP+8, &slots, sizeof slots);
    }
}

static inline int UkNetworkListFunctionPinned(uintptr_t base, size_t size, uintptr_t rva,
    const uint8_t* expected, size_t count, UkReadFn read_fn)
{
    uint8_t bytes[64];
    if (!base || !expected || !count || !read_fn || rva > size || count > size-rva) return 0;
    for (size_t offset = 0; offset < count;) {
        size_t part = count-offset < sizeof bytes ? count-offset : sizeof bytes;
        if (read_fn(base+rva+offset, bytes, part) || memcmp(bytes, expected+offset, part)) return 0;
        offset += part;
    }
    return 1;
}

static inline int UkNetworkListPinned(uintptr_t base, size_t size, UkReadFn read_fn)
{
    if (!base || !read_fn) return 0;
    for (size_t i = 0; i < UK_NETWORK_LIST_SITES; ++i) {
        const UkNetworkListSite* s = &kUkNetworkListSites[i];
        uint8_t code[15];
        if (s->length > sizeof code || s->offset + 4u > s->length ||
            size < s->rva + s->length || read_fn(base+s->rva, code, s->length) ||
            memcmp(code, s->code, s->length)) return 0;
    }
    return 1;
}

static inline int UkNetworkListRestore(uintptr_t base, size_t count, UkReadFn read_fn, UkWriteFn write_fn)
{
    int result = 1;
    while (count) {
        const UkNetworkListSite* s = &kUkNetworkListSites[--count];
        uint32_t got = 0;
        uintptr_t at = base+s->rva+s->offset;
        if (write_fn(at, &s->prior, 4) || read_fn(at, &got, 4) || got != s->prior) result = -2;
    }
    return result;
}

/* Boot only, after validating every instruction and before the constructors. */
static inline int UkNetworkListPatch(uintptr_t base, size_t size, UkReadFn read_fn, UkWriteFn write_fn)
{
    if (!write_fn || !UkNetworkListPinned(base, size, read_fn)) return -1;
    for (size_t i = 0; i < UK_NETWORK_LIST_SITES; ++i) {
        const UkNetworkListSite* s = &kUkNetworkListSites[i];
        uint32_t got = 0;
        uintptr_t at = base+s->rva+s->offset;
        if (write_fn(at, &s->wanted, 4) || read_fn(at, &got, 4) || got != s->wanted)
            return UkNetworkListRestore(base, i+1, read_fn, write_fn) == 1 ? -1 : -2;
    }
    return 1;
}

/* Called only after native initialization of a fresh queue. Native allocation,
 * mutex, schema and message batching remain intact. Each queue owns its map. */
static inline void UkNetworkListInitialize(uint8_t* queue, uint64_t* entries)
{
    for (size_t i = 0; i < UK_NETWORK_LIST_MAP_SLOTS; ++i) entries[i] = 0x7FFFu;
    uintptr_t table = (uintptr_t)entries;
    uint32_t slots = UK_NETWORK_LIST_MAP_SLOTS;
    memcpy(queue+UK_NETWORK_LIST_MAP, &table, sizeof table);
    memcpy(queue+UK_NETWORK_LIST_MAP+8, &slots, sizeof slots);
    queue[UK_NETWORK_LIST_FLAGS] = queue[UK_NETWORK_LIST_FLAGS+1] = 0;
}

/* The active setup path may initialize the queue without calling the outlined
 * constructor. Adopt it at native registration, under that caller's existing
 * synchronization, before another id is added. Rebuild from the authoritative
 * id list; preserve all flags and the count. No queue writes on bad input. */
static inline int UkNetworkListAdopt(uint8_t* queue, uint64_t* entries)
{
    uintptr_t table = 0;
    uint32_t count = 0, slots = 0, empty = 0, multiplier = 0;
    memcpy(&count, queue+0x18, 4);
    memcpy(&table, queue+UK_NETWORK_LIST_MAP, sizeof table);
    memcpy(&slots, queue+UK_NETWORK_LIST_MAP+8, 4);
    memcpy(&empty, queue+UK_NETWORK_LIST_MAP+12, 4);
    memcpy(&multiplier, queue+UK_NETWORK_LIST_MAP+16, 4);
    if (count > 2048u || slots != 4096u || empty != 0x7FFFu || multiplier != 2u ||
        table != (uintptr_t)queue+0x3020u || !entries) return 0;
    for (size_t i = 0; i < UK_NETWORK_LIST_MAP_SLOTS; ++i) entries[i] = empty;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t id = 0;
        memcpy(&id, queue+0x1Cu+4u*i, 4);
        if (id >= empty) return 0;
        uint32_t at = (id*multiplier) & (UK_NETWORK_LIST_MAP_SLOTS-1u);
        while ((uint32_t)entries[at] != empty) {
            if ((uint32_t)entries[at] == id) return 0;
            at = (at+1u) & (UK_NETWORK_LIST_MAP_SLOTS-1u);
        }
        entries[at] = ((uint64_t)i << 32) | id;
    }
    table = (uintptr_t)entries;
    slots = UK_NETWORK_LIST_MAP_SLOTS;
    memcpy(queue+UK_NETWORK_LIST_MAP, &table, sizeof table);
    memcpy(queue+UK_NETWORK_LIST_MAP+8, &slots, 4);
    return 1;
}
#endif

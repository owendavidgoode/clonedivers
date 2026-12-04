/* City loading exceeds the engine's 128 MiB scratch reservation. */
#ifndef CHAOS_CITY_SCRATCH_H
#define CHAOS_CITY_SCRATCH_H

#define UK_SCRATCH_RESERVE_RVA 0x63B94Du
#define UK_SCRATCH_RESERVE_BYTES 0x20000000u
static const uint8_t kUkScratchReservePin[] = {
    0xBA, 0x00, 0x00, 0x00, 0x08, /* mov edx, 128 MiB */
    0x48, 0x89, 0x43, 0x08, 0x33, 0xC9, 0x33, 0xC0,
    0x41, 0xB8, 0x00, 0x20, 0x00, 0x00, /* MEM_RESERVE */
    0x48, 0x89, 0x43, 0x10, 0x48, 0x89, 0x43, 0x18,
    0x44, 0x8D, 0x48, 0x04, 0xFF, 0x15, 0xB6, 0xAF, 0xDB, 0x00
};

/* Boot only: existing arenas must never be resized or moved. */
static inline int UltrakillPatchScratchWithOps(uintptr_t base, size_t size,
                                              UkReadFn read_fn, UkWriteFn write_fn)
{
    uint8_t code[sizeof kUkScratchReservePin];
    uint32_t prior = 0, observed = 0, wanted = UK_SCRATCH_RESERVE_BYTES;
    if (!base || !read_fn || !write_fn || size < UK_SCRATCH_RESERVE_RVA + sizeof code ||
        read_fn(base + UK_SCRATCH_RESERVE_RVA, code, sizeof code) != 0) return -1;
    memcpy(&prior, code + 1, 4);
    if (prior != 0x08000000u && prior != wanted) return -1;
    memcpy(code + 1, kUkScratchReservePin + 1, 4);
    if (memcmp(code, kUkScratchReservePin, sizeof code) != 0) return -1;
    if (prior == wanted) return 1;
    uintptr_t at = base + UK_SCRATCH_RESERVE_RVA + 1;
    if (write_fn(at, &wanted, 4) == 0 && read_fn(at, &observed, 4) == 0 && observed == wanted) return 1;
    if (write_fn(at, &prior, 4) != 0 || read_fn(at, &observed, 4) != 0 || observed != prior) return -2;
    return -1;
}
#endif

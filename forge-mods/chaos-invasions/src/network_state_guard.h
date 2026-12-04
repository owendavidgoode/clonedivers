/* Build 25480438's full-state reader can report success with a null payload. */
#ifndef CHAOS_NETWORK_STATE_GUARD_H
#define CHAOS_NETWORK_STATE_GUARD_H

#define UK_NETWORK_READ_RVA 0x34C360u
typedef struct UkNetworkState {
    const uint8_t* buffer;
    uint32_t type;
    uint32_t metadata;
} UkNetworkState;
typedef uint8_t (*UkNetworkReadFn)(void*, uint32_t, UkNetworkState*);
static const uint8_t kUkNetworkReadPin[32] = {
    0x48,0x89,0x5C,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xEC,0x20,0x48,
    0x8B,0x01,0x49,0x8B,0xF0,0x8B,0xDA,0x48,0x8B,0xF9,0xFF,0x90,0x00,0x01,0x00,0x00
};

static inline int UkNetworkReadPinned(uintptr_t base, size_t size, UkReadFn read_fn)
{
    uint8_t bytes[sizeof kUkNetworkReadPin];
    return base && read_fn && size >= UK_NETWORK_READ_RVA + sizeof bytes &&
        read_fn(base + UK_NETWORK_READ_RVA, bytes, sizeof bytes) == 0 &&
        memcmp(bytes, kUkNetworkReadPin, sizeof bytes) == 0;
}

static inline uint8_t UkNetworkStateResult(uint8_t result, const UkNetworkState* state)
{
    /* Native NetworkApplyState already exits on false, without consuming fields. */
    return result && state && !state->buffer ? 0 : result;
}
#endif

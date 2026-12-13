#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>

namespace seaf {
struct SpawnNote {
    uint32_t entity;
    uint64_t resource;
    int index;
    uint64_t at;
};

// Preserve the newest 512 observations, in arrival order. No heap work in
// the spawn callback. Only numeric observations survive a frame.
struct SpawnBatch {
    static constexpr unsigned capacity = 512;
    SpawnNote notes[capacity];
    unsigned first = 0;
    unsigned count = 0;

    void clear() { first = count = 0; }
    const SpawnNote& operator[](unsigned i) const { return notes[(first + i) % capacity]; }
    void push(SpawnNote note) {
        notes[(first + count) % capacity] = note;
        if (count == capacity) first = (first + 1) % capacity;
        else ++count;
    }
};

// Producers capture the current host mission before filtering. A callback
// delayed across a return or host change cannot enter a later mission.
// Only the game thread may open, close or take a batch.
class SpawnInbox {
    std::mutex lock;
    std::atomic<uint64_t> active{0};
    uint64_t serial = 0;
    SpawnBatch batches[2]{};
    unsigned writing = 0;
public:
    uint64_t generation() const { return active.load(); }

    void close() {
        std::lock_guard<std::mutex> guard(lock);
        active.store(0);
        for (auto& batch : batches) batch.clear();
    }

    void open() {
        std::lock_guard<std::mutex> guard(lock);
        if (++serial == 0) ++serial;
        active.store(serial);
    }

    bool push(uint64_t captured, SpawnNote note) {
        std::lock_guard<std::mutex> guard(lock);
        if (!captured || captured != generation()) return false;
        batches[writing].push(note);
        return true;
    }

    // The returned batch is private to this update. All subsequent spawns
    // go into the other buffer, including those delivered by a nested call.
    const SpawnBatch* take() {
        std::lock_guard<std::mutex> guard(lock);
        if (!batches[writing].count) return nullptr;
        const auto* out = &batches[writing];
        writing ^= 1;
        batches[writing].clear();
        return out;
    }
};

class SpawnLogBudget {
    static constexpr unsigned limit = 200;
    unsigned count = 0;
public:
    void clear() { count = 0; }
    bool admit() { if (count >= limit) return false; ++count; return true; }
    bool notify() { if (count != limit) return false; ++count; return true; }
};
}

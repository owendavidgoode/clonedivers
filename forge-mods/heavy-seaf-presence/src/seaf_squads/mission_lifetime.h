#pragma once
#include "maintenance.h"

namespace seaf {
// Game-thread callbacks may nest. A nested update must never retire
// storage while the outer update still owns references into it.
inline bool squad_tick_busy;
struct SquadTickScope {
    SquadTickScope() { squad_tick_busy = true; }
    ~SquadTickScope() { squad_tick_busy = false; }
};

// Both game-thread clients own the same backing buffers. An exit may run
// inside either client. Defer destruction until the first subsequent tick
// and leave any state already created by that tick intact for the other.
inline bool squad_buffers_retired;
inline void reset_squad_buffers(bool retired) {
    if (retired && !squad_buffers_retired) return;
    squad_buffers_retired = false;
    clear_weapon_buffers();
}
}

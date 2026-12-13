/* Passive native portals; all walking actors still pass through the shared queue governor. */
#ifndef CHAOS_BUG_BREACH_H
#define CHAOS_BUG_BREACH_H

#define CHAOS_MAX_BUG_BREACHES      4u
#define CHAOS_BREACH_ATTACH_MAX_S   6.0
#define CHAOS_BREACH_MAX_REQUESTED  28
#define CHAOS_BREACH_ATTACH_DIST_M  65.0f

typedef struct ChaosActiveBugBreach {
    uint32_t id, portal;
    double opened, completed;
    unsigned bursts, issued;
    unsigned attachment_skip_logged;
    uint8_t opening_nulls, retry_nulls;
    const char* source_status;
    int requested;
    float anchor[3];
    uint8_t creation[0x58];
} ChaosActiveBugBreach;

static ChaosActiveBugBreach g_bug_breaches[CHAOS_MAX_BUG_BREACHES];
static ChaosActiveBugBreach* g_breach_enqueue;
static double g_breach_enqueue_min_not_before;
static uint32_t g_breach_sequence;

static ChaosActiveBugBreach* ChaosFindBreach(uint32_t id)
{
    for (unsigned i = 0; i < CHAOS_MAX_BUG_BREACHES; ++i) {
        if (id && g_bug_breaches[i].id == id) return &g_bug_breaches[i];
    }
    return NULL;
}

static int ChaosBreachBurst(uintptr_t gbase, const float anchor[3])
{
    uintptr_t queue = 0;
    if (!ReadPtr(gbase + CHAOS_FX_QUEUE_RVA, &queue)) return 0;
    uint32_t invalid = ReadU32(gbase + CHAOS_INVALID_SPAWN_RVA, UINT32_MAX);
    CallTriggerParticleFx(gbase, (void*)queue, anchor, 0x7Bu, invalid);
    CallTriggerBreachBurst(gbase, (void*)queue, anchor, 0x7Bu, invalid);
    return 1;
}

/* Walk the original queue once. Unsubmitted jobs on other portals keep
 * both their identity and order. No submitted reservation is released. */
static unsigned ChaosWithdrawBreachPassengers(uint32_t id)
{
    if (!id) return 0;
    unsigned withdrawn = 0;
    unsigned count = g_spawn_queue.count;
    for (unsigned q = 0; q < count; ++q) {
        ChaosSpawnJob job;
        if (!ChaosSpawnQueuePop(&g_spawn_queue, &job)) break;
        if (job.breach_id == id) {
            ChaosPassengerRecord(&job, END_BREACH);
            ++withdrawn;
            if (job.native_variety && job.row_slot < 16u) {
                g_d12_variety_queued_mask &= (uint16_t)~(1u << job.row_slot);
                if (g_d12_variety_total > 0u) --g_d12_variety_total;
            }
            continue;
        }
        if (!ChaosSpawnQueuePush(&g_spawn_queue, &job))
            ChaosPassengerRecord(&job, END_REQUEUE);
    }
    return withdrawn;
}

static int ChaosBreachRefused(const ChaosActiveBugBreach* b)
{
    return b->opening_nulls >= 3u && b->retry_nulls >= 2u;
}

/* A session or package lookup can close a portal, recycle the same slot,
 * or replace the entire mission. Never settle against a successor. */
typedef struct ChaosBreachOwner {
    ChaosActiveBugBreach* slot;
    uint32_t epoch, id, portal;
    double opened;
    int requested;
} ChaosBreachOwner;

static ChaosBreachOwner ChaosBreachCapture(ChaosActiveBugBreach* b)
{
    ChaosBreachOwner owner = {b, g_mission_epoch, b->id, b->portal, b->opened, b->requested};
    return owner;
}

static int ChaosBreachCurrent(const ChaosBreachOwner* owner)
{
    const ChaosActiveBugBreach* b = owner->slot;
    return ChaosStreamCurrent(owner->epoch) && b->id == owner->id &&
           b->portal == owner->portal && b->opened == owner->opened &&
           b->requested == owner->requested && !ChaosBreachRefused(b);
}

static int ChaosBreachQueueCurrent(const ChaosBreachOwner* owner)
{
    return g_breach_enqueue == owner->slot && ChaosBreachCurrent(owner);
}

/* A negative result is a retired operation. Its caller must not treat
 * that as an empty opening and remove the current slot's portal. */
static int ChaosEnqueueForBreach(const ChaosBreachOwner* owner, double first,
                                 int diff, int count, const float anchor[3],
                                 const float target[3], uint8_t overflow, const struct ChaosBugTicket* ticket)
{
    if (g_breach_enqueue || !ChaosBreachCurrent(owner)) return -1;
    g_breach_enqueue = owner->slot;
    g_breach_enqueue_min_not_before = first;
    int added = ChaosQueueBreachPassengers(CHAOS_BUGS, diff, count, 0x24u, anchor, target, overflow, ticket);
    int current = ChaosBreachQueueCurrent(owner);
    if (g_breach_enqueue == owner->slot && g_breach_enqueue_min_not_before == first) {
        g_breach_enqueue = NULL;
        g_breach_enqueue_min_not_before = 0.0;
    } else current = 0;
    return current ? added : -1;
}

static void ChaosBreachNullOpening(const ChaosSpawnJob* job, uint32_t portal)
{
    /* Solo D12 Bot worlds only. Some openings recover at the second
     * scheduled burst. Require two misses at or after that burst and no
     * previous slot on this portal. Keep the existing lifetime and quota. */
    if (g_native_faction != CHAOS_BOTS || job->faction != CHAOS_BUGS ||
        job->native_variety || !job->breach_id || job->owner_epoch != g_mission_epoch ||
        job->delivery_kind != CHAOS_DELIVERY_BREACH) return;
    ChaosActiveBugBreach* b = ChaosFindBreach(job->breach_id);
    if (!b || !portal || b->portal != portal || b->issued != b->opening_nulls + 1u ||
        ChaosBreachRefused(b)) return;
    ++b->opening_nulls;
    if (job->not_before >= b->opened + 3.2) ++b->retry_nulls;
    if (ChaosBreachRefused(b)) {
        unsigned unsent = ChaosWithdrawBreachPassengers(b->id);
        hf->log(self, "CHAOS_BREACH_WITHDRAW: epoch=%u portal=%u breach=%u entered=%u unsent=%u capacity_retained=1",
                g_mission_epoch, b->portal, b->id, b->issued, unsent);
    }
}

static void ServiceChaosBugBreaches(uintptr_t gbase, int reset)
{
    static const double times[3] = {0.0, 3.2, 6.4};
    for (unsigned i = 0; i < CHAOS_MAX_BUG_BREACHES; ++i) {
        ChaosActiveBugBreach* b = &g_bug_breaches[i];
        if (!b->id) continue;
        double elapsed = clock_state.age - b->opened;
        if (!reset && elapsed >= 0.0 && elapsed < 14.0) {
            while (b->bursts < 3 && elapsed >= times[b->bursts]) {
                if (!ChaosBreachBurst(gbase, b->anchor)) break;
                ++b->bursts;
            }
            unsigned remaining = 0;
            for (unsigned q = 0; q < g_spawn_queue.count; ++q) {
                if (g_spawn_queue.jobs[(g_spawn_queue.head + q) % UK_SPAWN_QUEUE_CAP].breach_id == b->id)
                    ++remaining;
            }
            if (!remaining && b->bursts == 3 && b->completed < 0.0) b->completed = clock_state.age;
            if (b->completed < 0.0 || clock_state.age - b->completed < 2.5) continue;
        }
        uintptr_t em = 0;
        if (gbase && ReadPtr(gbase + CHAOS_ENTITIES_RVA, &em)) CallRemoveEntity(gbase, (void*)em, b->portal);
        hf->log(self, "CHAOS_BREACH_CLOSE: portal=%u issued=%u/%d elapsed=%.1fs reset=%d",
                b->portal, b->issued, b->requested, elapsed, reset);
        if (!reset && !D12OwnedScope(gbase)) {
            hf->log(self, "CHAOS_WAVE_COMPLETE: faction=bugs event=bug_breach breach=%u issued=%u requested=%d",
                    b->id, b->issued, b->requested);
        }
        (void)ChaosWithdrawBreachPassengers(b->id);
        memset(b, 0, sizeof *b);
    }
}

static int ChaosBugBreachChannelReady(uintptr_t gbase, int count)
{
    uint32_t reserve = g_em_snap.gwnav_reserve ? g_em_snap.gwnav_reserve : UK_EM_RESERVE_SLOTS;
    return Host() && g_pins_ok && g_em_snap.valid && count > 0 &&
           g_em_snap.free_slots >= reserve + 12u && g_faction_resident[CHAOS_BUGS] &&
           g_preload_built[CHAOS_BUGS] &&
           (g_native_faction != CHAOS_BUGS || g_native_breach_resident) &&
           PeersReadyForAuxMask(gbase, (uint8_t)(1u << CHAOS_BUGS));
}

static int ChaosDryBreachIdle(uint32_t epoch)
{
    double last = g_last_faction_diegetic_age[CHAOS_BUGS];
    if (!epoch || epoch != g_mission_epoch || !isfinite(clock_state.age) ||
        clock_state.age < CHAOS_DIEGETIC_DRY_SPELL_S || !isfinite(last) ||
        clock_state.age - last < CHAOS_DIEGETIC_DRY_SPELL_S ||
        (g_host_opts.chaos_intensity != CD_CHAOS_CLONE_WARS &&
         g_host_opts.theater_preset != CD_THEATER_CLONE_WARS)) return 0;
    for (unsigned i = 0; i < CHAOS_MAX_BUG_BREACHES; ++i)
        if (g_bug_breaches[i].id) return 0;
    return 1;
}

static int ChaosAdmitBugBreachCountEx(uintptr_t gbase, int count, int pre_admitted, int dry_breach)
{
    if (count <= 0) return 0;
    if (pre_admitted) return dry_breach ? 0 : count;
    if (!dry_breach && D12HostCardinalityScope(gbase)) count = D12HostRatioAdmission(gbase, CHAOS_BUGS, count);
    if (dry_breach || D12OwnedScope(gbase)) {
        count = D12RatioAdmissionEx(gbase, CHAOS_BUGS, count, dry_breach);
        if (dry_breach && count <= 0) return 0;
        uintptr_t director = 0;
        if (!ReadDirectorContext(gbase, &director, NULL, NULL)) return 0;
        int room = D12OwnedGlobalRoom(gbase, director, CHAOS_BUGS);
        if (count > room) count = room;
    }
    return count > 0 ? count : 0;
}

static int ChaosAdmitBugBreachCount(uintptr_t gbase, int count, int pre_admitted)
{
    return ChaosAdmitBugBreachCountEx(gbase,count,pre_admitted,0);
}

static int ChaosVerifyBreachSource(uintptr_t gbase, ChaosActiveBugBreach* b);

static int ChaosNearSource(const float pos[3], const float source[3], float radius, float height);

/* A cold opening can recover. While the queued jobs already provide the
 * outstanding second-burst probes, do not promise it more passengers.
 * This is not a refusal or a release of any existing job or reservation. */
static int ChaosBreachAwaitingProbes(const ChaosActiveBugBreach* b)
{
    /* A roster refusal or surplus cancellation can exhaust the first
     * subwave after just two entered NULLs. Additional orders would start
     * at 3.2s, ahead of the original retries at 3.6s. Defer only while
     * both retries are already scheduled from this verified source.
     * Do not count cancellations as misses or retire any existing work. */
    if (b->opening_nulls == 2u && b->issued == 2u && !b->retry_nulls &&
        b->requested >= CHAOS_DIEGETIC_MIN_BREACH_BATCH && b->bursts == 1u && !g_trace.active_job &&
        clock_state.age >= b->opened + 0.4 && clock_state.age < b->opened + 3.2) {
        uint32_t probe = 0;
        int pair = 0;
        /* Match the original second subwave's calculation, not later attachments. */
        for (unsigned q = 0; q < g_spawn_queue.count; ++q) {
            const ChaosSpawnJob* job = &g_spawn_queue.jobs[(g_spawn_queue.head + q) % UK_SPAWN_QUEUE_CAP];
            if (job->breach_id != b->id || job->owner_epoch != g_mission_epoch) continue;
            /* Scan the whole ring: an outstanding opening can be at its tail. */
            if (!(job->not_before >= b->opened + 3.2)) return 0;
            if (job->not_before != b->opened + 0.4 + 3.2 || !job->passenger_id || job->delay_s != 0.0f ||
                job->faction != CHAOS_BUGS || job->native_variety || job->delivery_kind != CHAOS_DELIVERY_BREACH ||
                job->drop_zone_id || job->outpost_eid || job->row_slot >= CHAOS_CURATED_PER_FACTION ||
                !g_rosters[CHAOS_BUGS][job->row_slot].valid || !g_rosters[CHAOS_BUGS][job->row_slot].row_addr ||
                !ChaosNearSource(job->pos, b->anchor, 5.0f, 1.0f)) continue;
            if (probe && probe != job->passenger_id) pair = 1;
            probe = job->passenger_id;
        }
        return pair;
    }
    if (b->opening_nulls<3 || b->issued!=b->opening_nulls || b->retry_nulls>=2) return 0;
    uint32_t first=0;
    for (unsigned q=0;q<g_spawn_queue.count;++q) {
        const ChaosSpawnJob* job=&g_spawn_queue.jobs[(g_spawn_queue.head+q)%UK_SPAWN_QUEUE_CAP];
        if (job->breach_id!=b->id || job->owner_epoch!=g_mission_epoch || !job->passenger_id ||
            job->faction!=CHAOS_BUGS || job->native_variety || job->delivery_kind!=CHAOS_DELIVERY_BREACH ||
            !(job->not_before>=b->opened+3.2 && job->not_before<b->opened+14.0)) continue;
        if (b->retry_nulls || (first && first!=job->passenger_id)) return 1;
        first=job->passenger_id;
    }
    return 0;
}

static ChaosActiveBugBreach* ChaosFindAttachableBugBreachEx(uintptr_t gbase, const float desired_anchor[3],
                                                          float max_dist_m, int skip_waiting)
{
    ChaosActiveBugBreach* best = NULL;
    float best_d2 = max_dist_m * max_dist_m;
    for (unsigned i = 0; i < CHAOS_MAX_BUG_BREACHES; ++i) {
        ChaosActiveBugBreach* b = &g_bug_breaches[i];
        if (!b->id || ChaosBreachRefused(b)) continue;
        double elapsed = clock_state.age - b->opened;
        if (elapsed < 0.0 || elapsed >= CHAOS_BREACH_ATTACH_MAX_S) continue;
        if (b->requested >= CHAOS_BREACH_MAX_REQUESTED) continue;
        float d2 = best_d2;
        if (desired_anchor) {
            float dx = b->anchor[0] - desired_anchor[0];
            float dy = b->anchor[1] - desired_anchor[1];
            d2 = dx * dx + dy * dy;
            if (!isfinite(d2) || d2 > best_d2) continue;
        }
        if (skip_waiting && ChaosBreachAwaitingProbes(b)) continue;
        /* Only a verified candidate narrows the search radius. Never move,
         * cancel or reissue passengers already promised to another source. */
        if (!ChaosVerifyBreachSource(gbase, b)) {
            if (!b->attachment_skip_logged) {
                b->attachment_skip_logged = 1u;
                hf->log(self, "CHAOS_BREACH_ATTACH_SKIP: epoch=%u portal=%u breach=%u reason=%s requested=%d issued=%u",
                        g_mission_epoch, b->portal, b->id, b->source_status, b->requested, b->issued);
            }
            continue;
        }
        best_d2 = d2;
        best = b;
    }
    return best;
}

static ChaosActiveBugBreach* ChaosFindAttachableBugBreach(uintptr_t gbase, const float desired_anchor[3], float max_dist_m)
{
    return ChaosFindAttachableBugBreachEx(gbase, desired_anchor, max_dist_m, 0);
}

static int AttachToActiveChaosBugBreachEx(uintptr_t gbase, int diff, int count,
                                          const float desired_anchor[3], const float target[3],
                                          uint8_t overflow, float max_dist_m, int pre_admitted,
                                          int allow_alternate, int* held)
{
    uint32_t epoch = g_mission_epoch;
    if (g_breach_enqueue || !ChaosStreamCurrent(epoch) || !ChaosBugBreachChannelReady(gbase, count) ||
        !ChaosStreamCurrent(epoch)) return 0;
    ChaosActiveBugBreach* b = ChaosFindAttachableBugBreach(gbase, desired_anchor, max_dist_m);
    if (!b || !ChaosStreamCurrent(epoch)) return 0;
    ChaosBreachOwner owner = ChaosBreachCapture(b);
    if (held && diff == 12 && g_native_faction == CHAOS_BOTS &&
        (g_host_opts.chaos_intensity == CD_CHAOS_CLONE_WARS ||
         g_host_opts.theater_preset == CD_THEATER_CLONE_WARS) && ChaosBreachAwaitingProbes(b)) {
        int solo = D12OwnedScope(gbase);
        if (!ChaosBreachCurrent(&owner)) { *held = 1; return 0; }
        if (solo) {
            *held = 1;
            /* Only a free placement may use another verified, open source. */
            if (!allow_alternate) return 0;
            b = ChaosFindAttachableBugBreachEx(gbase, desired_anchor, max_dist_m, 1);
            if (!b || !ChaosStreamCurrent(epoch)) return 0;
            owner = ChaosBreachCapture(b);
        }
    }
    int cap_rem = CHAOS_BREACH_MAX_REQUESTED - b->requested;
    if (cap_rem <= 0) return 0;
    if (count > cap_rem) count = cap_rem;
    count = ChaosAdmitBugBreachCount(gbase, count, pre_admitted);
    if (!ChaosBreachCurrent(&owner)) {
        if (held) *held = 1;
        return 0;
    }
    if (count <= 0) return 0;

    double elapsed = clock_state.age - b->opened;
    double next_subwave = (elapsed < 3.2) ? (b->opened + 3.2) : (b->opened + 6.4);
    double soonest = clock_state.age + 0.2;
    int added = ChaosEnqueueForBreach(&owner, soonest > next_subwave ? soonest : next_subwave,
                                      diff, count, b->anchor, target, overflow, NULL);
    if (added <= 0) {
        if (added < 0 && held) *held = 1;
        return 0;
    }

    b->requested += added;
    b->completed = -1.0;
    hf->log(self, "CHAOS_BREACH_ATTACH: portal=%u breach=%u added=%d sq=%d elapsed=%.1fs anchor=(%.1f,%.1f,%.1f)",
            b->portal, b->id, added, b->requested, elapsed, b->anchor[0], b->anchor[1], b->anchor[2]);
    return added;
}

static inline int AttachToActiveChaosBugBreach(uintptr_t gbase, int diff, int count,
                                        const float desired_anchor[3], const float target[3], uint8_t overflow)
{
    return AttachToActiveChaosBugBreachEx(gbase, diff, count, desired_anchor, target,
                                          overflow, CHAOS_BREACH_ATTACH_DIST_M, 0, 0, NULL);
}

/* Diagnostics only. Reuse the existing open line and its portal key.
 * No new world reads, target coordinates, identities or extra events.
 * A zero target can be a missing-target sentinel. Keep it unclassified. */
static unsigned g_breach_geometry_epoch, g_breach_geometry_count;
static void ChaosLogBreachOpen(const ChaosActiveBugBreach* b, const float anchor[3],
                               const float target[3], const char* route)
{
    if (g_breach_geometry_epoch != g_mission_epoch) {
        g_breach_geometry_epoch = g_mission_epoch;
        g_breach_geometry_count = 0;
    }
    if (g_breach_geometry_count >= 128u) {
        hf->log(self, "CHAOS_BREACH_OPEN: portal=%u sq=%d subwaves=3 anchor=(%.1f,%.1f,%.1f) epoch=%u breach=%u",
                b->portal, b->requested, anchor[0], anchor[1], anchor[2], g_mission_epoch, b->id);
        return;
    }
    unsigned sample = ++g_breach_geometry_count;
    double horizontal = -1.0, dz = 0.0;
    if (target && isfinite(target[0]) && isfinite(target[1]) && isfinite(target[2]) &&
        (target[0] != 0 || target[1] != 0 || target[2] != 0)) {
        double x = (double)anchor[0] - target[0];
        double y = (double)anchor[1] - target[1];
        double z = (double)anchor[2] - target[2];
        if (fabs(x) <= 4096.0 && fabs(y) <= 4096.0 && fabs(z) <= 4096.0) {
            horizontal = sqrt(x*x + y*y);
            dz = z;
        }
    }
    hf->log(self, "CHAOS_BREACH_OPEN: portal=%u sq=%d subwaves=3 anchor=(%.1f,%.1f,%.1f) epoch=%u route=%s geo=%u horizontal_m=%.1f dz_m=%.1f sample=%u breach=%u",
            b->portal, b->requested, anchor[0], anchor[1], anchor[2], g_mission_epoch, route,
            (unsigned)(horizontal >= 0.0), horizontal, dz, sample, b->id);
}

static int ChaosOpenBreachWithTicket(uintptr_t gbase, int diff, int count,
                                const float anchor[3], const float target[3],
                                uint8_t overflow, int pre_admitted, const char* log_route, uint32_t dry_epoch,
                                const struct ChaosBugTicket* ticket)
{
    const uint32_t epoch = g_mission_epoch;
    if (g_breach_enqueue || !ChaosStreamCurrent(epoch) || !ChaosBugBreachChannelReady(gbase, count) ||
        !ChaosStreamCurrent(epoch)) return 0;
    ServiceChaosBugBreaches(gbase, 0);
    if (!ChaosStreamCurrent(epoch)) return 0;
    ChaosActiveBugBreach* b = NULL;
    for (unsigned i = 0; i < CHAOS_MAX_BUG_BREACHES; ++i) {
        if (!g_bug_breaches[i].id) { b = &g_bug_breaches[i]; break; }
    }
    if (!b) return 0; /* All 4 portals busy: defer 1.05s rather than popping onto bare ground. */
    int requested = count;
    count = ChaosAdmitBugBreachCountEx(gbase, count, pre_admitted, dry_epoch != 0);
    if (!ChaosStreamCurrent(epoch) || b->id || count <= 0) return 0;
    if (dry_epoch) {
        if (!ChaosDryBreachIdle(dry_epoch) || count != requested || (unsigned)count > UK_SPAWN_QUEUE_CAP ||
            g_spawn_queue.count > UK_SPAWN_QUEUE_CAP - (unsigned)count) return 0;
        for (int i = 0; i < CHAOS_CURATED_PER_FACTION; ++i)
            if (!g_rosters[CHAOS_BUGS][i].valid || !g_rosters[CHAOS_BUGS][i].row_addr) return 0;
    }
    memset(b, 0, sizeof *b);
    b->creation[0] = 1;
    uint32_t sentinel = 0x7FFFu;
    float transform[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, anchor[0], anchor[1], anchor[2], 1};
    memcpy(b->creation + 4, &sentinel, 4);
    memcpy(b->creation + 8, transform, sizeof transform);
    CallRequestEntitySpawn(gbase, &b->portal, CHAOS_ENTITY_BUG_BREACH, b->creation);
    if (!ChaosStreamCurrent(epoch) || b->id) return 0;
    if (!b->portal || b->portal == UINT32_MAX) { memset(b, 0, sizeof *b); return 0; }
    if (++g_breach_sequence == 0) ++g_breach_sequence;
    b->id = g_breach_sequence;
    b->opened = clock_state.age;
    b->completed = -1.0;
    memcpy(b->anchor, anchor, 12);
    ChaosBreachOwner owner = ChaosBreachCapture(b);
    int added = ChaosEnqueueForBreach(&owner, 0.0, diff, count, anchor, target, overflow, ticket);
    if (added < 0) return 0;
    if (!added) {
        uintptr_t em = 0;
        if (ReadPtr(gbase + CHAOS_ENTITIES_RVA, &em) && ChaosBreachCurrent(&owner))
            CallRemoveEntity(gbase, (void*)em, owner.portal);
        if (ChaosBreachCurrent(&owner)) memset(b, 0, sizeof *b);
        return 0;
    }
    b->requested = owner.requested = added;
    --g_em_snap.free_slots;
    ++g_em_snap.live_slots;
    ServiceChaosBugBreaches(gbase, 0);
    if (!ChaosBreachCurrent(&owner)) return 0;
    ChaosLogBreachOpen(b, anchor, target, log_route);
    return ChaosBreachCurrent(&owner) ? added : 0;
}

static int OpenChaosBugBreachEx(uintptr_t gbase, int diff, int count,
                                const float anchor[3], const float target[3],
                                uint8_t overflow, int pre_admitted, const char* log_route, uint32_t dry_epoch)
{
    return ChaosOpenBreachWithTicket(gbase, diff, count, anchor, target, overflow, pre_admitted, log_route,
                                     dry_epoch, NULL);
}

static inline int OpenChaosBugBreach(uintptr_t gbase, int diff, int count,
                              const float anchor[3], const float target[3], uint8_t overflow)
{
    return OpenChaosBugBreachEx(gbase, diff, count, anchor, target, overflow, 0, "direct", 0);
}
#endif

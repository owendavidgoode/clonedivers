/* Queue tests isolate accounting from scheduling using stationary mock sources. */
static void FixtureTransform(uint32_t eid, const float pos[3])
{
    unsigned slot = eid % 32u;
    g_tm_buckets[slot].k = eid;
    g_tm_buckets[slot].v = slot;
    memcpy(g_tm_data[slot] + 0x2E0u, pos, 12u);
}

static int FixturePushJob(ChaosSpawnQueue* queue, const ChaosSpawnJob* original)
{
    ChaosSpawnJob job = *original;
    ChaosStampPassenger(&job);
    if (!job.delivery_kind && job.faction < CHAOS_BUGS) {
        job.outpost_eid = 32029u + job.faction;
        job.delivery_kind = CHAOS_DELIVERY_OUTPOST;
        FixtureTransform(job.outpost_eid, job.pos);
    }
    return ChaosSpawnQueuePush(queue, &job);
}

static int FixtureEnqueuePlatoonEx(int faction, int diff, int count, uint32_t flags,
                                   const float anchor[3], const float target[3], uint8_t overflow)
{
    uintptr_t game = GameBase(NULL), director = 0;
    if (D12OwnedScope(game) && !ReadDirectorContext(game, &director, NULL, NULL)) return 0;
    count = ChaosPeekD12FactionRoom(game, director, faction, count);
    int rows[32];
    int n = ChaosPickPlatoonRows(faction, diff, count, rows);
    uint32_t eid = 32029u + (unsigned)faction;
    FixtureTransform(eid, anchor);
    uint32_t before = g_spawn_queue.count;
    int added = ChaosEnqueueSpecificDiegeticJobs(faction, rows, n, flags, anchor, target,
                                                 overflow, 0u, CHAOS_DELIVERY_OUTPOST, 0u, eid, 0.0);
    for (uint32_t q = before; q < g_spawn_queue.count; ++q)
        g_spawn_queue.jobs[(g_spawn_queue.head + q) % UK_SPAWN_QUEUE_CAP].paced_door = 0u;
    return added;
}

static int FixtureEnqueuePlatoon(int faction, int diff, int count, uint32_t flags,
                                 const float anchor[3], const float target[3])
{
    return FixtureEnqueuePlatoonEx(faction, diff, count, flags, anchor, target, 0u);
}

static void FixtureNormalFactories(void)
{
    const uint64_t res[2] = {0x4FB8EB356AC8553EULL, 0x7DF314C744F0D935ULL};
    uintptr_t em = 0;
    if (ReadPtr((uintptr_t)g_arena_game + CHAOS_ENCOUNTER_RVA, &em)) WriteU32(em + 0x918u, 8u);
    for (unsigned f = 0; f < 2; ++f) {
        uint32_t eid = 32027u + f;
        float pos[3] = {220.0f, 200.0f, 12.0f};
        uint8_t* row = g_emgr_mem + UK_EM_DESCRIPTORS_OFF + (680u + f) * UK_EM_DESCRIPTOR_STRIDE;
        memcpy(row, &res[f], 8u);
        memcpy(row + 8, &eid, 4u);
        FixtureTransform(eid, pos);
    }
    g_em_snap.valid = 0;
}

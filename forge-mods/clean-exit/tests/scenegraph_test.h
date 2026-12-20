/* Included by test_bikeshed_guard.c. Model translations only. Native code
 * owns all pose arithmetic. Re-enter through the hook as +5B36AB does. */
typedef struct SceneCall {
    const SceneGraphCore *core;
    const int32_t *remap;
    unsigned visits, private_entries;
} SceneCall;

static float *__fastcall MockSceneTransform(float *out, const void *core, uint32_t node,
                                            const int32_t *remap, const void *blend)
{
    SceneCall *call = (SceneCall*)blend;
    const SceneGraphCore *sg = core;
    assert(call && call->remap == remap && ++call->visits <= call->core->count);
    assert(node < sg->count && !memcmp(sg, call->core, offsetof(SceneGraphCore, topology)));
    SceneEntry entry;
    memcpy(&entry, (const void*)((uintptr_t)sg->topology + node * sizeof(entry)), sizeof(entry));
    assert(sg != call->core && sg->topology != call->core->topology);
    if (memcmp(&entry, &call->core->topology[node], sizeof(entry)) != 0) {
        ++call->private_entries;
        assert((entry.type == 0 || entry.type == 2) && entry.parent == 0);
    }
    const float *local = (const float*)sg->local + node * 16u;
    memcpy(out, local, SCENE_MATRIX_BYTES);
    if (entry.type == 1) {
        float parent[16];
        assert(entry.parent < sg->count);
        assert(Detour_SceneGraph_TransformNode(parent, sg, entry.parent, remap, blend) == parent);
        out[12] += parent[12];
    } else if (entry.type == 2) {
        assert(sg->linked && entry.parent < SCENE_NODE_LIMIT);
        const float *pose = (const float*)sg->linked + entry.parent * 16u;
        out[12] += pose[12];
        out[15] = pose[15]; /* also read the last word of the selected matrix */
    } else assert(entry.type == 0);
    SetLastError(ERROR_BUSY);
    return out;
}

static void CheckScene(const SceneGraphCore *sg, uint32_t node, const int32_t *remap,
                       float translation, unsigned visits, unsigned repairs)
{
    float out[16];
    SceneCall call = {sg, remap, 0, 0};
    SceneGraphCore before = *sg;
    SetLastError(ERROR_RETRY);
    assert(Detour_SceneGraph_TransformNode(out, sg, node, remap, &call) == out);
    assert(GetLastError() == ERROR_BUSY);
    assert(call.visits == visits && call.private_entries == repairs);
    assert(out[12] == translation && out[15] == 1.0f);
    assert(!memcmp(&before, sg, sizeof(before)));
}

static void CheckSceneIdentity(const SceneGraphCore *sg, uint32_t node, const int32_t *remap)
{
    float guarded[18];
    for (unsigned i = 0; i < 18; ++i) guarded[i] = -47.0f;
    SetLastError(ERROR_RETRY);
    assert(Detour_SceneGraph_TransformNode(guarded + 1, sg, node, remap, NULL) == guarded + 1);
    assert(GetLastError() == ERROR_RETRY);
    assert(guarded[0] == -47.0f && guarded[17] == -47.0f);
    for (unsigned i = 0; i < 16; ++i) assert(guarded[i + 1] == (i % 5 == 0 ? 1.0f : 0.0f));
}

enum { SCENE_THREADS = 8, SCENE_ITERATIONS = 512 };
typedef struct SceneWorker {
    SceneGraphCore core;
    int32_t remap[152];
    HANDLE start;
} SceneWorker;

typedef struct SceneBatchCall {
    const SceneGraphCore *core;
    const void *locals;
    const SceneEntry *orig_topo;
    void *listener;
    unsigned calls, private_topos;
} SceneBatchCall;

static void __fastcall MockSceneBatch(void *core, const void *locals, const SceneEntry *topo,
                                      float *worlds, void *listener)
{
    SceneBatchCall *call = (SceneBatchCall*)listener;
    const SceneGraphCore *sg = core;
    assert(call && core == call->core && locals == call->locals && call->listener == listener);
    ++call->calls;
    if (!sg->count) return;
    assert(topo != NULL && worlds != NULL);
    if (topo != call->orig_topo) ++call->private_topos;
    for (uint32_t i = 0; i < sg->count; ++i) {
        SceneEntry e = topo[i];
        const float *local = (const float*)locals + (size_t)i * 16u;
        float *dst = worlds + (size_t)i * 16u;
        memcpy(dst, local, SCENE_MATRIX_BYTES);
        if (e.type == 1) {
            assert(e.parent < i);
            dst[12] += worlds[(size_t)e.parent * 16u + 12u];
        } else if (e.type == 2) {
            assert(sg->linked && e.parent < SCENE_NODE_LIMIT);
            const float *pose = (const float*)sg->linked + (size_t)e.parent * 16u;
            dst[12] += pose[12];
            dst[15] = pose[15];
        } else {
            assert(e.type == 0);
        }
    }
    SetLastError(ERROR_BUSY);
}

static DWORD WINAPI ReplaySceneCrash(void *arg)
{
    const SceneWorker *w = arg;
    assert(WaitForSingleObject(w->start, 5000) == WAIT_OBJECT_0);
    float batch_worlds[152][16];
    for (unsigned i = 0; i < SCENE_ITERATIONS; ++i) {
        CheckScene(&w->core, 81, w->remap, 15, 10, 1);
        SceneBatchCall bcall = {&w->core, (const void*)w->core.local, w->core.topology, &bcall, 0, 0};
        Detour_SceneGraph_TransformBatch((void*)&w->core, (const void*)w->core.local,
                                         w->core.topology, &batch_worlds[0][0], &bcall);
        assert(bcall.calls == 1 && bcall.private_topos == 1);
        assert(batch_worlds[0][12] == 6.0f && batch_worlds[81][12] == 15.0f && batch_worlds[81][15] == 1.0f);
    }
    return 0;
}

typedef struct DeepStackWorker {
    const SceneGraphCore *sg;
    const int32_t *remap;
} DeepStackWorker;

static DWORD WINAPI ConstrainedStackDeepChainThread(void *arg)
{
    const DeepStackWorker *w = (const DeepStackWorker *)arg;
    /* 4,096 descending type==1 links would consume >2.2 MiB of native stack frames
     * without the 128-hop total ancestry bound; this worker reserves only 256 KiB. */
    CheckScene(w->sg, SCENE_NODE_LIMIT - 1u, w->remap, (float)(SCENE_MAX_ANCESTRY_HOPS + 1u),
               SCENE_MAX_ANCESTRY_HOPS + 1u, 1u);
    return 0;
}

static void TestSceneGraph(void)
{
    HfApi api = {.log = MockHfLog};
    struct HfMod mod = {&api};
    g_hf = &api;
    self = &mod;
    g_orig_scene_transform = MockSceneTransform;
    g_orig_scene_batch = MockSceneBatch;
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    size_t page = info.dwPageSize;
    float (*poses)[16] = VirtualAlloc(NULL, SCENE_NODE_LIMIT * SCENE_MATRIX_BYTES,
                                      MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    int32_t *full_map = VirtualAlloc(NULL, SCENE_NODE_LIMIT * sizeof(int32_t),
                                     MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    SceneEntry *topo = VirtualAlloc(NULL, SCENE_NODE_LIMIT * sizeof(SceneEntry) + page,
                                    MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    float *linked = VirtualAlloc(NULL, (SCENE_NODE_LIMIT + 1) * SCENE_MATRIX_BYTES,
                                 MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    assert(poses && full_map && topo && linked && page >= 152 * sizeof(*topo));
    for (unsigned i = 0; i < SCENE_NODE_LIMIT; ++i)
        poses[i][12] = poses[i][15] = 1.0f;
    linked[12] = 5;
    linked[15] = 1;
    SceneWorker worker = {.core = {.count = 152, .linked = (uintptr_t)linked,
                                   .local = (uintptr_t)poses, .topology = topo}};
    SceneGraphCore *sg = &worker.core;
    int32_t *map = worker.remap;
    assert(!Detour_SceneGraph_TransformNode(NULL, sg, 0, map, NULL));
    CheckSceneIdentity(NULL, 0, map);
    CheckSceneIdentity((const SceneGraphCore *)(uintptr_t)0x1234u, 0, map);
    CheckSceneIdentity(sg, 0, NULL);
    CheckSceneIdentity(sg, 152, map);
    CheckSceneIdentity(sg, UINT32_MAX, map);
    sg->count = 0;
    CheckSceneIdentity(sg, 0, map);
    sg->count = SCENE_NODE_LIMIT + 1;
    CheckSceneIdentity(sg, 0, full_map);
    sg->count = SCENE_NODE_LIMIT;
    CheckSceneIdentity(sg, 0, map); /* 152-entry stack remap is shorter than count=4096 */
    CheckScene(sg, 0, full_map, 1, 1, 0);
    sg->count = 152;
    sg->topology = NULL;
    CheckSceneIdentity(sg, 0, map);
    sg->topology = topo;
    sg->local = 0;
    CheckSceneIdentity(sg, 0, map);
    sg->local = (uintptr_t)poses;
    map[0] = 1;
    CheckSceneIdentity(sg, 0, map); /* animated path requires a blend context */
    map[0] = 0;

    /* Guard-page / read-only output / truncated topology span protection (W1-03). */
    DWORD old;
    float *ro_out = VirtualAlloc(NULL, page, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    assert(ro_out);
    ro_out[0] = 99.0f;
    assert(VirtualProtect(ro_out, page, PAGE_READONLY, &old));
    assert(Detour_SceneGraph_TransformNode(ro_out, sg, 0, map, NULL) == ro_out && ro_out[0] == 99.0f);
    assert(VirtualFree(ro_out, 0, MEM_RELEASE));
    assert(VirtualProtect((uint8_t *)topo + page, page, PAGE_NOACCESS, &old));
    sg->count = SCENE_NODE_LIMIT;
    CheckSceneIdentity(sg, 0, full_map); /* topology span truncated at 1 page < 16 KiB */
    assert(VirtualProtect((uint8_t *)topo + page, page, PAGE_READWRITE, &old));
    sg->count = 152;
    assert(VirtualProtect(topo, page, PAGE_READWRITE | PAGE_GUARD, &old));
    CheckSceneIdentity(sg, 0, map); /* guard-page topology rejected without faulting */
    assert(VirtualProtect(topo, page, PAGE_READWRITE, &old));

    topo[0] = (SceneEntry){0, UINT16_MAX}; /* unused root parent */
    CheckScene(sg, 0, map, 1, 1, 0);
    topo[151] = (SceneEntry){1, 0};
    CheckScene(sg, 151, map, 2, 2, 0);
    for (uint32_t type = 3; type <= UINT16_MAX; type *= 255u) {
        topo[151] = (SceneEntry){(uint16_t)type, 3};
        CheckScene(sg, 151, map, 1, 1, 1);
    }
    topo[151] = (SceneEntry){1, 152};
    CheckScene(sg, 151, map, 1, 1, 1);
    topo[151].parent = UINT16_MAX;
    CheckScene(sg, 151, map, 1, 1, 1);
    topo[3] = (SceneEntry){1, 3};
    CheckScene(sg, 3, map, 1, 1, 1);
    topo[3].parent = 5;
    topo[5] = (SceneEntry){1, 3};
    CheckScene(sg, 3, map, 1, 1, 1);
    CheckScene(sg, 5, map, 2, 2, 1); /* descending edge reaches the forward cycle */
    topo[5].parent = 8;
    topo[8] = (SceneEntry){1, 5}; /* cycle not including the start */
    CheckScene(sg, 3, map, 1, 1, 1);
    topo[8].parent = 152;
    CheckScene(sg, 3, map, 1, 1, 1);
    topo[8].parent = 0;
    CheckScene(sg, 3, map, 4, 4, 0);
    for (unsigned i = 0; i <= SCENE_MAX_ANCESTRY_HOPS; ++i)
        topo[i] = (SceneEntry){1, (uint16_t)(i + 1u)};
    topo[SCENE_MAX_ANCESTRY_HOPS + 1u] = (SceneEntry){0, 0};
    CheckScene(sg, 1, map, (float)(SCENE_MAX_ANCESTRY_HOPS + 1u), SCENE_MAX_ANCESTRY_HOPS + 1u, 0);
    CheckScene(sg, 0, map, 1, 1, 1);

    /* Constrained 256 KiB worker stack test on 4,096-node descending chain (W1-01). */
    topo[0] = (SceneEntry){0, 0};
    for (unsigned i = 1; i < SCENE_NODE_LIMIT; ++i)
        topo[i] = (SceneEntry){1, (uint16_t)(i - 1u)};
    SceneGraphCore deep_sg = {.count = SCENE_NODE_LIMIT, .linked = (uintptr_t)linked,
                              .local = (uintptr_t)poses, .topology = topo};
    DeepStackWorker deep_arg = {&deep_sg, full_map};
    HANDLE deep_thread = CreateThread(NULL, 256u * 1024u, ConstrainedStackDeepChainThread,
                                      &deep_arg, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    assert(deep_thread && WaitForSingleObject(deep_thread, 5000) == WAIT_OBJECT_0);
    DWORD deep_rc = 1;
    assert(GetExitCodeThread(deep_thread, &deep_rc) && deep_rc == 0);
    CloseHandle(deep_thread);
    memset(topo, 0, 152 * sizeof(*topo));
    puts("  PASS SceneGraph inputs, writable/guard spans, internal bounds, cycles and 128-hop stack limit");

    /* Standalone non-Unit SceneGraph allows external root 0 when readable, but clamps
     * unverified parent >= 1 to parent root 0 (W1-02). */
    topo[151] = (SceneEntry){2, 0};
    CheckScene(sg, 151, map, 6, 1, 0);
    topo[151] = (SceneEntry){2, 1};
    CheckScene(sg, 151, map, 6, 1, 1);
    topo[151] = (SceneEntry){2, SCENE_NODE_LIMIT - 1};
    CheckScene(sg, 151, map, 6, 1, 1);

    /* Verified inline Unit + matching parent Unit authorizes indexed external bones < parent->nodes. */
    _Alignas(16) uint8_t child_unit[0x200] = {0}, parent_unit[0x200] = {0};
    uintptr_t saved_exe = exeBase;
    exeBase = 0x10000000u;
    uintptr_t unit_vtbl = exeBase + UNIT_VTABLE_RVA;
    memcpy(child_unit, &unit_vtbl, sizeof(unit_vtbl));
    memcpy(parent_unit, &unit_vtbl, sizeof(unit_vtbl));
    uint32_t verified_parent_nodes = SCENE_NODE_LIMIT;
    uintptr_t linked_addr = (uintptr_t)linked;
    uintptr_t parent_addr = (uintptr_t)parent_unit;
    memcpy(parent_unit + UNIT_INLINE_SG_OFFSET, &verified_parent_nodes, sizeof(verified_parent_nodes));
    memcpy(parent_unit + UNIT_WORLD_OFFSET, &linked_addr, sizeof(linked_addr));
    memcpy(child_unit + UNIT_PARENT_OFFSET, &parent_addr, sizeof(parent_addr));
    SceneGraphCore *inline_sg = (SceneGraphCore*)(child_unit + UNIT_INLINE_SG_OFFSET);
    *inline_sg = *sg;

    topo[151] = (SceneEntry){2, SCENE_NODE_LIMIT - 1};
    linked[4095*16 + 12] = 73;
    linked[4095*16 + 15] = 1;
    CheckScene(inline_sg, 151, map, 74, 1, 0); /* verified parent larger than child graph */
    topo[151].parent = SCENE_NODE_LIMIT;
    CheckScene(inline_sg, 151, map, 6, 1, 1);
    topo[151].parent = UINT16_MAX;
    CheckScene(inline_sg, 151, map, 6, 1, 1);
    topo[151].parent = 1;
    const uintptr_t bad[] = {0, 1, 0xffff, UINTPTR_MAX - 31, UINTPTR_MAX - 95};
    for (unsigned i = 0; i < ARRAYSIZE(bad); ++i) {
        inline_sg->linked = bad[i];
        memcpy(parent_unit + UNIT_WORLD_OFFSET, &bad[i], sizeof(bad[i]));
        CheckScene(inline_sg, 151, map, 1, 1, 1);
    }
    uint8_t *boundary = (uint8_t*)linked + page;
    inline_sg->linked = (uintptr_t)boundary - 96; /* parent 1 straddles two pages */
    memcpy(parent_unit + UNIT_WORLD_OFFSET, &inline_sg->linked, sizeof(inline_sg->linked));
    float *root = (float*)inline_sg->linked;
    root[12] = 7;
    root[15] = 1;
    root[28] = 11;
    root[31] = 1;
    assert(VirtualProtect(boundary, page, PAGE_READONLY, &old));
    CheckScene(inline_sg, 151, map, 12, 1, 0);
    assert(VirtualProtect(boundary, page, PAGE_NOACCESS, &old));
    CheckScene(inline_sg, 151, map, 8, 1, 1); /* do not reuse a stale positive query */
    inline_sg->linked = (uintptr_t)boundary - 32;
    memcpy(parent_unit + UNIT_WORLD_OFFSET, &inline_sg->linked, sizeof(inline_sg->linked));
    CheckScene(inline_sg, 151, map, 1, 1, 1); /* root also straddles */
    inline_sg->linked = (uintptr_t)boundary;
    memcpy(parent_unit + UNIT_WORLD_OFFSET, &inline_sg->linked, sizeof(inline_sg->linked));
    assert(VirtualProtect(boundary, page, PAGE_READWRITE | PAGE_GUARD, &old));
    CheckScene(inline_sg, 151, map, 1, 1, 1);
    assert(VirtualProtect(boundary, page, PAGE_READWRITE, &old) && (old & PAGE_GUARD));
    inline_sg->linked = (uintptr_t)linked;
    memcpy(parent_unit + UNIT_WORLD_OFFSET, &linked_addr, sizeof(linked_addr));
    exeBase = saved_exe;
    puts("  PASS SceneGraph external indices, verified Unit bounds, split spans, reprotection and guard pages");

    /* Reconstruct the nine saved R14/4 edges in crash-16580.dmp. */
    memset(topo, 0, page);
    const uint16_t path[] = {81,79,77,57,56,55,54,2,1,0};
    for (unsigned i = 1; i < ARRAYSIZE(path); ++i)
        topo[path[i-1]] = (SceneEntry){1, path[i]};
    topo[0] = (SceneEntry){2, UINT16_MAX};
    assert(VirtualProtect(topo, page, PAGE_READONLY, &old));
    g_scene_sample = g_scene_repairs = 0;
    unsigned previous = g_hf_log_count;
    for (unsigned i = 0; i < 64; ++i) {
        CheckScene(sg, 81, map, 15, 10, 1);
        LogSceneRepair();
    }
    assert(g_hf_log_count == previous + 11 && g_scene_repairs == 64);
    assert(strstr(g_last_hf_log, "SCENEGRAPH_BOUNDS_GUARD: total=64 node=0 parent=0xFFFF action=external_to_parent_root"));
    previous = g_hf_log_count;
    worker.start = CreateEventW(NULL, TRUE, FALSE, NULL);
    assert(worker.start);
    HANDLE threads[SCENE_THREADS];
    for (unsigned i = 0; i < SCENE_THREADS; ++i) {
        threads[i] = CreateThread(NULL, 0, ReplaySceneCrash, &worker, 0, NULL);
        assert(threads[i]);
    }
    SetEvent(worker.start);
    assert(WaitForMultipleObjects(SCENE_THREADS, threads, TRUE, 10000) == WAIT_OBJECT_0);
    for (unsigned i = 0; i < SCENE_THREADS; ++i) {
        DWORD rc;
        assert(GetExitCodeThread(threads[i], &rc) && rc == 0);
        CloseHandle(threads[i]);
    }
    CloseHandle(worker.start);
    assert(g_scene_repairs == 64 + 2u * SCENE_THREADS * SCENE_ITERATIONS && previous == g_hf_log_count);
    LogSceneRepair();
    LogSceneRepair();
    assert(g_hf_log_count == previous + 1 && topo[0].type == 2 && topo[0].parent == UINT16_MAX);

    /* Verify batch 2-node/3-node cycles (W1-09) + inline Unit parent-node tightening & unlinked detach (W1-02). */
    assert(VirtualProtect(topo, page, PAGE_READWRITE, &old));
    float (*batch_worlds)[16] = VirtualAlloc(NULL, SCENE_NODE_LIMIT * SCENE_MATRIX_BYTES,
                                             MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    assert(batch_worlds);
    memset(batch_worlds, 0, 152 * SCENE_MATRIX_BYTES);
    Detour_SceneGraph_TransformBatch(NULL, poses, topo, &batch_worlds[0][0], NULL);
    Detour_SceneGraph_TransformBatch(sg, NULL, topo, &batch_worlds[0][0], NULL);
    assert(batch_worlds[0][0] == 1.0f && batch_worlds[0][15] == 1.0f && batch_worlds[151][15] == 1.0f);

    /* 2-node batch cycle 0 <-> 1 and 3-node cycle 2 -> 4 -> 3 -> 2 must be broken cleanly. */
    memset(topo, 0, 152 * sizeof(*topo));
    topo[0] = (SceneEntry){1, 1};
    topo[1] = (SceneEntry){1, 0};
    topo[2] = (SceneEntry){1, 4};
    topo[3] = (SceneEntry){1, 2};
    topo[4] = (SceneEntry){1, 3};
    SceneBatchCall cyc_call = {sg, poses, topo, &cyc_call, 0, 0};
    Detour_SceneGraph_TransformBatch(sg, poses, topo, &batch_worlds[0][0], &cyc_call);
    assert(cyc_call.calls == 1 && cyc_call.private_topos == 1);
    assert(batch_worlds[0][12] == 1.0f && batch_worlds[1][12] == 2.0f);
    assert(batch_worlds[2][12] == 1.0f && batch_worlds[3][12] == 2.0f && batch_worlds[4][12] == 3.0f);

    exeBase = 0x10000000u;
    uint32_t dropship_nodes = 184u;
    memcpy(parent_unit + UNIT_INLINE_SG_OFFSET, &dropship_nodes, sizeof(dropship_nodes));
    memcpy(parent_unit + UNIT_WORLD_OFFSET, &linked_addr, sizeof(linked_addr));
    memcpy(child_unit + UNIT_PARENT_OFFSET, &parent_addr, sizeof(parent_addr));
    *inline_sg = *sg;
    memset(topo, 0, 152 * sizeof(*topo));
    linked[183u * 16u + 12u] = 21.0f;
    linked[183u * 16u + 15u] = 1.0f;
    linked[184u * 16u + 12u] = 99.0f;
    linked[184u * 16u + 15u] = 1.0f;
    topo[0] = (SceneEntry){2, 183}; /* last valid Dropship bone */
    CheckScene(inline_sg, 0, map, 22.0f, 1, 0);
    topo[0] = (SceneEntry){2, 184}; /* out-of-range for 184-node Dropship even though memory is committed */
    CheckScene(inline_sg, 0, map, 6.0f, 1, 1);
    SceneBatchCall bcall = {inline_sg, poses, topo, &bcall, 0, 0};
    Detour_SceneGraph_TransformBatch(inline_sg, poses, topo, &batch_worlds[0][0], &bcall);
    assert(bcall.calls == 1 && bcall.private_topos == 1 && batch_worlds[0][12] == 6.0f);

    /* Unlinked or mismatched inline Unit must detach locally (1.0f) instead of reading stale sg->linked (6.0f). */
    topo[0] = (SceneEntry){2, 0};
    uintptr_t null_parent = 0u;
    memcpy(child_unit + UNIT_PARENT_OFFSET, &null_parent, sizeof(null_parent));
    CheckScene(inline_sg, 0, map, 1.0f, 1, 1);
    SceneBatchCall dcall = {inline_sg, poses, topo, &dcall, 0, 0};
    Detour_SceneGraph_TransformBatch(inline_sg, poses, topo, &batch_worlds[0][0], &dcall);
    assert(dcall.calls == 1 && batch_worlds[0][12] == 1.0f);

    memcpy(child_unit + UNIT_PARENT_OFFSET, &parent_addr, sizeof(parent_addr));
    dropship_nodes = 0u; /* zero-node parent also detaches cleanly to local root */
    memcpy(parent_unit + UNIT_INLINE_SG_OFFSET, &dropship_nodes, sizeof(dropship_nodes));
    CheckScene(inline_sg, 0, map, 1.0f, 1, 1);
    exeBase = saved_exe;

    assert(VirtualFree(batch_worlds, 0, MEM_RELEASE) && VirtualFree(poses, 0, MEM_RELEASE) &&
           VirtualFree(full_map, 0, MEM_RELEASE) && VirtualFree(topo, 0, MEM_RELEASE) &&
           VirtualFree(linked, 0, MEM_RELEASE));
    g_hf = NULL;
    self = NULL;
    printf("  PASS SceneGraph crash path (%u workers x %u node+batch, Unit parent bound, batch cycles, read-only topology)\n",
           SCENE_THREADS, SCENE_ITERATIONS);
}

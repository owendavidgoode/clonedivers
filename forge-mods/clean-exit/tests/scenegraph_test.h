/* Included by test_bikeshed_guard.c. Model translations only. Native code
 * owns all pose arithmetic. Re-enter through the hook as +5B36AB does. */
typedef struct SceneCall {
    SceneBlendPose blend;
    const SceneGraphCore *core;
    const int32_t *remap;
    unsigned visits, private_entries, private_remaps;
    const SceneGraphCore *nested_sg;
    const int32_t *nested_remap;
    float nested_expected;
    unsigned nested_visits, nested_repairs;
} SceneCall;

static void CheckScene(const SceneGraphCore *sg, uint32_t node, const int32_t *remap,
                       float translation, unsigned visits, unsigned repairs);

/* Per-thread expectation context. The hook hands native a private copy of the
 * blend header (F02), so the mock cannot recover its context from that pointer. */
static _Thread_local SceneCall *t_scene_call;

static float *__fastcall MockSceneTransform(float *out, const void *core, uint32_t node,
                                            const int32_t *remap, const void *blend)
{
    const SceneGraphCore *sg = core;
    assert(sg && remap && node < sg->count);
    SceneCall *call = t_scene_call;
    const SceneBlendPose *bp = (const SceneBlendPose *)blend;
    if (call) {
        assert(bp && bp != &call->blend && !memcmp(bp, &call->blend, sizeof(*bp)));
        assert(remap != call->remap && ++call->visits <= call->core->count);
        assert(!memcmp(sg, call->core, offsetof(SceneGraphCore, topology)));
        assert(sg != call->core && sg->topology != call->core->topology);
        if (call->nested_sg && call->visits == 1u) {
            const SceneGraphCore *nsg = call->nested_sg;
            call->nested_sg = NULL;
            CheckScene(nsg, 2, call->nested_remap, call->nested_expected,
                       call->nested_visits, call->nested_repairs);
        }
    } else {
        assert(!bp && (remap[node] == 0 || remap[node] == -1));
    }

    SceneEntry entry;
    memcpy(&entry, (const void *)((uintptr_t)sg->topology + node * sizeof(entry)), sizeof(entry));
    if (call && memcmp(&entry, &call->core->topology[node], sizeof(entry)) != 0) {
        ++call->private_entries;
        assert((entry.type == 0 || entry.type == 2) && entry.parent == 0);
    }
    if (call && remap[node] != call->remap[node]) {
        ++call->private_remaps;
        assert(remap[node] == -1);
    }

    int32_t r_idx = remap[node];
    if (r_idx == 0 || r_idx == -1) {
        const float *local = (const float *)sg->local + node * 16u;
        memcpy(out, local, SCENE_MATRIX_BYTES);
    } else {
        assert(call && r_idx > 0 && (uint32_t)r_idx < bp->count);
        const float *quat  = (const float *)(bp->quats + (size_t)(uint32_t)r_idx * 16u);
        const float *trans = (const float *)(bp->trans + (size_t)(uint32_t)r_idx * 12u);
        const float *scale = (const float *)(bp->scales + (size_t)(uint32_t)r_idx * 12u);
        memset(out, 0, SCENE_MATRIX_BYTES);
        out[0] = scale[0];
        out[5] = scale[1];
        out[10] = scale[2];
        out[12] = trans[0] + quat[0] * 0.0f; /* touch quat, trans and scale spans */
        out[13] = trans[1];
        out[14] = trans[2];
        out[15] = 1.0f;
    }

    if (entry.type == 1) {
        float parent[16];
        assert(entry.parent < sg->count);
        assert(Detour_SceneGraph_TransformNode(parent, sg, entry.parent, remap, blend) == parent);
        out[12] += parent[12];
    } else if (entry.type == 2) {
        assert(sg->linked && entry.parent < SCENE_NODE_LIMIT);
        const float *pose = (const float *)sg->linked + entry.parent * 16u;
        out[12] += pose[12];
        out[15] = pose[15]; /* also read the last word of the selected matrix */
    } else {
        assert(entry.type == 0);
    }
    _mm_setcsr(_mm_getcsr() | _MM_FLUSH_ZERO_ON);
    SetLastError(ERROR_BUSY);
    return out;
}

static float *RunSceneCall(float *out, const SceneGraphCore *sg, uint32_t node,
                           const int32_t *remap, SceneCall *call)
{
    SceneCall *prev = t_scene_call;
    t_scene_call = call;
    float *res = Detour_SceneGraph_TransformNode(out, sg, node, remap, &call->blend);
    t_scene_call = prev;
    return res;
}

static void CheckScene(const SceneGraphCore *sg, uint32_t node, const int32_t *remap,
                       float translation, unsigned visits, unsigned repairs)
{
    float out[16];
    SceneCall call;
    memset(&call, 0, sizeof(call));
    call.core = sg;
    call.remap = remap;
    SceneGraphCore before = *sg;
    unsigned int orig_csr = _mm_getcsr() & ~_MM_FLUSH_ZERO_ON;
    _mm_setcsr(orig_csr);
    SetLastError(ERROR_RETRY);
    assert(RunSceneCall(out, sg, node, remap, &call) == out);
    assert(GetLastError() == ERROR_BUSY && (_mm_getcsr() & _MM_FLUSH_ZERO_ON) != 0u);
    _mm_setcsr(orig_csr);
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

enum { SCENE_THREADS = 8, SCENE_ITERATIONS = 512, SCENE_DIRTY_WORDS = (SCENE_NODE_LIMIT + 64u) / 32u };
typedef struct SceneWorker {
    SceneGraphBatchCore batch_core;
    int32_t remap[152];
    HANDLE start;
} SceneWorker;

typedef struct SceneBatchCall {
    SceneBitArray bit_listener;
    uint32_t listener_words[SCENE_DIRTY_WORDS];
    SceneGraphBatchCore *orig_core;
    const void *locals;
    const SceneEntry *orig_topo;
    int mutate_live_core;
    unsigned calls, private_topos;
} SceneBatchCall;

static void InitSceneBatchCall(SceneBatchCall *bcall, SceneGraphBatchCore *orig_core,
                               const void *locals, const SceneEntry *orig_topo)
{
    memset(bcall, 0, sizeof(*bcall));
    bcall->bit_listener.words = bcall->listener_words;
    bcall->bit_listener.num_bits = SCENE_NODE_LIMIT + 32u;
    bcall->orig_core = orig_core;
    bcall->locals = locals;
    bcall->orig_topo = orig_topo;
}

static void MarkAllDirtyWords(uint32_t *words, uint32_t count)
{
    memset(words, 0xFF, ((size_t)(count >> 5) + 1u) * sizeof(uint32_t));
}

static void __fastcall MockSceneBatch(void *core, const void *locals, const SceneEntry *topo,
                                      float *worlds, void *listener)
{
    SceneGraphBatchCore *sg = (SceneGraphBatchCore *)core;
    assert(sg != NULL);
    SceneBatchCall *call = (SceneBatchCall *)listener;
    if (call) {
        assert(core != (void *)call->orig_core && locals == call->locals);
        ++call->calls;
        if (call->mutate_live_core && call->orig_core) {
            /* Simulate concurrent worker mutating live core->count & core->linked mid-batch (R2-01). */
            call->orig_core->base.count = SCENE_NODE_LIMIT;
            call->orig_core->base.linked = 0xDEADu;
        }
    }
    uint32_t clear_words = sg->dirty_num_bits >> 5;
    if (!sg->base.count) {
        if (clear_words) memset(sg->dirty_words, 0, (size_t)clear_words * sizeof(uint32_t));
        SetLastError(ERROR_BUSY);
        return;
    }
    assert(topo != NULL && worlds != NULL && sg->dirty_words != NULL);
    if (call && topo != call->orig_topo) ++call->private_topos;

    /* Model exact native +597048..+597EB8 dirty-bit evaluation, propagation, listener OR, and clear. */
    for (uint32_t i = 0; i < sg->base.count; ++i) {
        SceneEntry e = topo[i];
        uint32_t word = (i + 1u) >> 5;
        uint32_t bit  = 1u << ((i + 1u) & 31u);
        const float *local = (const float *)locals + (size_t)i * 16u;
        float *dst = worlds + (size_t)i * 16u;
        float computed[16];

        if (e.type == 2) {
            assert(sg->base.linked && e.parent < SCENE_NODE_LIMIT);
            const float *pose = (const float *)sg->base.linked + (size_t)e.parent * 16u;
            memcpy(computed, local, SCENE_MATRIX_BYTES);
            computed[12] += pose[12];
            computed[15] = pose[15];
            if (memcmp(dst, computed, SCENE_MATRIX_BYTES) != 0) {
                memcpy(dst, computed, SCENE_MATRIX_BYTES);
                sg->dirty_words[word] |= bit;
                sg->dirty_words[0] |= 1u;
            }
        } else {
            int self_dirty = (sg->dirty_words[word] & bit) != 0u;
            if (e.type == 1) {
                assert(e.parent < i);
                uint32_t pword = ((uint32_t)e.parent + 1u) >> 5;
                uint32_t pbit  = 1u << (((uint32_t)e.parent + 1u) & 31u);
                int parent_dirty = (sg->dirty_words[pword] & pbit) != 0u;
                if (!self_dirty && !parent_dirty) continue;
                memcpy(dst, local, SCENE_MATRIX_BYTES);
                dst[12] += worlds[(size_t)e.parent * 16u + 12u];
                sg->dirty_words[word] |= bit;
                sg->dirty_words[0] |= 1u;
            } else {
                assert(e.type == 0);
                if (!self_dirty) continue; /* +59763B..+597646 skips clean type==0 roots! */
                memcpy(computed, local, SCENE_MATRIX_BYTES);
                if (memcmp(dst, computed, SCENE_MATRIX_BYTES) != 0) {
                    memcpy(dst, computed, SCENE_MATRIX_BYTES);
                    sg->dirty_words[word] |= bit;
                    sg->dirty_words[0] |= 1u;
                }
            }
        }
    }

    if (listener != NULL) {
        SceneBitArray *lba = (SceneBitArray *)listener;
        uint32_t src_words = (sg->base.count + 32u) >> 5;
        uint32_t dst_words = lba->num_bits >> 5;
        uint32_t or_words = src_words < dst_words ? src_words : dst_words;
        for (uint32_t w = 0; w < or_words; ++w)
            lba->words[w] |= sg->dirty_words[w];
    }
    if (clear_words) memset(sg->dirty_words, 0, (size_t)clear_words * sizeof(uint32_t));
    _mm_setcsr(_mm_getcsr() | _MM_FLUSH_ZERO_ON);
    SetLastError(ERROR_BUSY);
}

static DWORD WINAPI ReplaySceneCrash(void *arg)
{
    const SceneWorker *w = arg;
    assert(WaitForSingleObject(w->start, 5000) == WAIT_OBJECT_0);
    float batch_worlds[152][16];
    uint32_t thread_dirty[8];
    SceneGraphBatchCore thread_sg = w->batch_core;
    thread_sg.dirty_words = thread_dirty;
    thread_sg.dirty_num_bits = 192u;
    for (unsigned i = 0; i < SCENE_ITERATIONS; ++i) {
        CheckScene(&w->batch_core.base, 81, w->remap, 15, 10, 1);
        memset(batch_worlds, 0, sizeof(batch_worlds));
        MarkAllDirtyWords(thread_dirty, 152u);
        SceneBatchCall bcall;
        InitSceneBatchCall(&bcall, &thread_sg, (const void *)thread_sg.base.local, thread_sg.base.topology);
        unsigned int orig_csr = _mm_getcsr() & ~_MM_FLUSH_ZERO_ON;
        _mm_setcsr(orig_csr);
        Detour_SceneGraph_TransformBatch(&thread_sg, (const void *)thread_sg.base.local,
                                         thread_sg.base.topology, &batch_worlds[0][0], &bcall);
        assert((_mm_getcsr() & _MM_FLUSH_ZERO_ON) != 0u);
        _mm_setcsr(orig_csr);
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
    uint32_t *dirty_words = VirtualAlloc(NULL, page, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    assert(poses && full_map && topo && linked && dirty_words && page >= 152 * sizeof(*topo));
    for (unsigned i = 0; i < SCENE_NODE_LIMIT; ++i)
        poses[i][12] = poses[i][15] = 1.0f;
    linked[12] = 5;
    linked[15] = 1;
    SceneWorker worker = {
        .batch_core = {
            .base = {.count = 152, .linked = (uintptr_t)linked, .local = (uintptr_t)poses, .topology = topo},
            .dirty_words = dirty_words,
            .dirty_num_bits = SCENE_NODE_LIMIT + 32u
        }
    };
    SceneGraphBatchCore *bsg = &worker.batch_core;
    SceneGraphCore *sg = &bsg->base;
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
    {
        /* F15: a 152-entry remap ending exactly at a PAGE_NOACCESS page is shorter than count=4096. */
        uint8_t *short_pages = VirtualAlloc(NULL, 2 * page, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        DWORD short_old;
        assert(short_pages && VirtualProtect(short_pages + page, page, PAGE_NOACCESS, &short_old));
        int32_t *short_map = (int32_t *)(short_pages + page) - 152;
        CheckSceneIdentity(sg, 0, short_map);
        sg->count = 152;
        CheckScene(sg, 0, short_map, 1, 1, 0); /* the same array is valid for its real length */
        sg->count = SCENE_NODE_LIMIT;
        assert(VirtualFree(short_pages, 0, MEM_RELEASE));
    }
    CheckScene(sg, 0, full_map, 1, 1, 0);
    sg->count = 152;
    sg->topology = NULL;
    CheckSceneIdentity(sg, 0, map);
    sg->topology = topo;
    sg->local = 0;
    CheckSceneIdentity(sg, 0, map);
    sg->local = (uintptr_t)poses;
    {
        /* F02: an animated index without a blend context falls back to the node's local pose. */
        float no_blend[16] = {0};
        map[0] = 1;
        assert(Detour_SceneGraph_TransformNode(no_blend, sg, 0, map, NULL) == no_blend);
        assert(no_blend[12] == 1.0f && no_blend[15] == 1.0f && map[0] == 1);
        map[0] = 0;
    }

    /* R2-02: Recursive ancestor remap/blend validation (NULL blend on ancestor, negative/OOB remap,
     * truncated/guard-page quat/trans/scale spans, and valid animated blend poses). */
    topo[0] = (SceneEntry){0, 0};
    topo[1] = (SceneEntry){1, 0};
    int32_t ancestor_remap[152] = {0};
    ancestor_remap[0] = 1;
    ancestor_remap[1] = 0;
    float null_blend_out[16] = {0};
    assert(Detour_SceneGraph_TransformNode(null_blend_out, sg, 1, ancestor_remap, NULL) == null_blend_out);
    assert(null_blend_out[12] == 2.0f && null_blend_out[15] == 1.0f && ancestor_remap[0] == 1);

    uint8_t *blend_buf = VirtualAlloc(NULL, 2 * page, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    assert(blend_buf);
    float *b_quats  = (float *)blend_buf;
    float *b_trans  = (float *)(blend_buf + 256u);
    float *b_scales = (float *)(blend_buf + page - 12u); /* index 0 readable, index 1 crosses into page 2! */
    for (unsigned bi = 0; bi < 4; ++bi) {
        b_quats[bi * 4u + 3u] = 1.0f;
        b_trans[bi * 3u + 0u] = 10.0f * (float)(bi + 1u);
    }
    b_scales[0] = b_scales[1] = b_scales[2] = 1.0f;
    b_scales[3] = b_scales[4] = b_scales[5] = 1.0f;

    SceneCall anim_call;
    memset(&anim_call, 0, sizeof(anim_call));
    anim_call.blend.count  = 4u;
    anim_call.blend.quats  = (uintptr_t)b_quats;
    anim_call.blend.trans  = (uintptr_t)b_trans;
    anim_call.blend.scales = (uintptr_t)b_scales;
    anim_call.core         = sg;
    anim_call.remap        = ancestor_remap;
    ancestor_remap[0] = 1; /* trans[1].x = 20 */
    ancestor_remap[1] = 2; /* trans[2].x = 30 -> b_scales[2] still inside page 2 */
    b_scales[6] = b_scales[7] = b_scales[8] = 1.0f;
    float anim_out[16] = {0};
    assert(RunSceneCall(anim_out, sg, 1, ancestor_remap, &anim_call) == anim_out);
    assert(anim_call.visits == 2u && anim_call.private_remaps == 0u && anim_out[12] == 50.0f);

    /* Negative index != -1 (-2) and OOB index (>= blend.count) clamp cleanly to local pose (-1). */
    const int32_t bad_indices[] = {-2, INT32_MIN, 4, 999};
    for (unsigned k = 0; k < ARRAYSIZE(bad_indices); ++k) {
        ancestor_remap[0] = bad_indices[k];
        ancestor_remap[1] = 1;
        anim_call.visits = anim_call.private_remaps = 0;
        assert(RunSceneCall(anim_out, sg, 1, ancestor_remap, &anim_call) == anim_out);
        assert(anim_call.visits == 2u && anim_call.private_remaps == 1u && anim_out[12] == 21.0f);
        assert(ancestor_remap[0] == bad_indices[k]); /* caller remap array never mutated in place */
    }
    /* Truncated scale span on page 2 for ancestor index 1 clamps ancestor to local pose without faulting. */
    DWORD old;
    assert(VirtualProtect(blend_buf + page, page, PAGE_NOACCESS, &old));
    ancestor_remap[0] = 1; /* b_scales + 1*12 lies on NOACCESS page 2 */
    ancestor_remap[1] = 0; /* local pose */
    anim_call.visits = anim_call.private_remaps = 0;
    assert(RunSceneCall(anim_out, sg, 1, ancestor_remap, &anim_call) == anim_out);
    assert(anim_call.visits == 2u && anim_call.private_remaps == 1u && anim_out[12] == 2.0f);
    assert(VirtualFree(blend_buf, 0, MEM_RELEASE));
    memset(topo, 0, 4 * sizeof(*topo));

    /* Guard-page / read-only output / truncated topology span protection (W1-03). */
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
    puts("  PASS SceneGraph inputs, blend/remap validation, writable/guard spans, cycles and 128-hop stack limit");

    /* Unverified/standalone non-Unit SceneGraph lacks a proven allocation bound beyond root matrix 0:
     * e.parent == 0 succeeds, while any e.parent >= 1 (including a short 2-matrix mapped array followed by
     * readable canary memory inside the same committed page) clamps to root 0 without reading adjacent memory. */
    linked[5 * 16 + 12] = 40.0f;
    linked[5 * 16 + 15] = 1.0f;
    topo[151] = (SceneEntry){2, 0};
    CheckScene(sg, 151, map, 6, 1, 0);
    topo[151] = (SceneEntry){2, 5};
    CheckScene(sg, 151, map, 6, 1, 1);
    topo[151] = (SceneEntry){2, SCENE_NODE_LIMIT};
    CheckScene(sg, 151, map, 6, 1, 1);
    topo[151] = (SceneEntry){2, UINT16_MAX};
    CheckScene(sg, 151, map, 6, 1, 1);
    {
        float *same_page = VirtualAlloc(NULL, page, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        assert(same_page);
        memset(same_page, 0, page);
        same_page[0 * 16 + 12] = 9.0f;   /* short 2-matrix allocation: index 0..1 */
        same_page[0 * 16 + 15] = 1.0f;
        same_page[1 * 16 + 12] = 13.0f;
        same_page[1 * 16 + 15] = 1.0f;
        same_page[2 * 16 + 12] = 777.0f; /* adjacent heap canary inside the same committed page */
        same_page[2 * 16 + 15] = 1.0f;
        SceneGraphBatchCore short_bsg = *bsg;
        short_bsg.base.linked = (uintptr_t)same_page;
        topo[151] = (SceneEntry){2, 2};  /* invalid index 2 past 2-matrix allocation on same page */
        CheckScene(&short_bsg.base, 151, map, 10.0f, 1, 1);
        float short_worlds[152][16];
        memset(short_worlds, 0, sizeof(short_worlds));
        MarkAllDirtyWords(dirty_words, 152u);
        SceneBatchCall sbcall;
        InitSceneBatchCall(&sbcall, &short_bsg, poses, topo);
        Detour_SceneGraph_TransformBatch(&short_bsg, poses, topo, &short_worlds[0][0], &sbcall);
        assert(sbcall.calls == 1u && short_worlds[151][12] == 10.0f && short_worlds[151][15] == 1.0f);
        assert(VirtualFree(same_page, 0, MEM_RELEASE));
    }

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
    SceneGraphBatchCore *inline_bsg = (SceneGraphBatchCore *)(child_unit + UNIT_INLINE_SG_OFFSET);
    *inline_bsg = *bsg;
    SceneGraphCore *inline_sg = &inline_bsg->base;

    topo[151] = (SceneEntry){2, SCENE_NODE_LIMIT - 1};
    linked[4095 * 16 + 12] = 73;
    linked[4095 * 16 + 15] = 1;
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
    uint8_t *boundary = (uint8_t *)linked + page;
    inline_sg->linked = (uintptr_t)boundary - 96; /* parent 1 straddles two pages */
    memcpy(parent_unit + UNIT_WORLD_OFFSET, &inline_sg->linked, sizeof(inline_sg->linked));
    float *root = (float *)inline_sg->linked;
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

    /* R2-07: Split Unit page where Unit vtable (+0x00) and inline_sg (+0x70..+0xBF) are committed
     * while Unit parent (+0x1D0) lands on PAGE_NOACCESS -> detaches locally (1.0f), never falls through! */
    uint8_t *split_pages = VirtualAlloc(NULL, 2 * page, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    assert(split_pages);
    uint8_t *split_unit = split_pages + page - 0x100u; /* +0x00..+0xFF on page 0; +0x1D0 on page 1 */
    memcpy(split_unit, &unit_vtbl, sizeof(unit_vtbl));
    SceneGraphBatchCore *split_bsg = (SceneGraphBatchCore *)(split_unit + UNIT_INLINE_SG_OFFSET);
    *split_bsg = *bsg;
    assert(VirtualProtect(split_pages + page, page, PAGE_NOACCESS, &old));
    topo[151] = (SceneEntry){2, 0};
    CheckScene(&split_bsg->base, 151, map, 1.0f, 1, 1);
    assert(VirtualFree(split_pages, 0, MEM_RELEASE));
    exeBase = saved_exe;
    puts("  PASS SceneGraph external indices, standalone vs split-page Unit bounds, and guard pages");

    /* Reconstruct the nine saved R14/4 edges in crash-16580.dmp. */
    memset(topo, 0, page);
    const uint16_t path[] = {81,79,77,57,56,55,54,2,1,0};
    for (unsigned i = 1; i < ARRAYSIZE(path); ++i)
        topo[path[i - 1]] = (SceneEntry){1, path[i]};
    topo[0] = (SceneEntry){2, UINT16_MAX};
    assert(VirtualProtect(topo, page, PAGE_READONLY, &old));
    g_scene_sample = g_scene_repairs = 0;
    unsigned previous = atomic_load(&g_hf_log_count);
    for (unsigned i = 0; i < 64; ++i) {
        CheckScene(sg, 81, map, 15, 10, 1);
        LogSceneRepair();
    }
    assert(atomic_load(&g_hf_log_count) == previous + 11 && g_scene_repairs == 64);
    assert(strstr(g_last_hf_log, "SCENEGRAPH_BOUNDS_GUARD: total=64 node=0 parent=0xFFFF action=external_to_parent_root"));
    previous = atomic_load(&g_hf_log_count);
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
    assert(g_scene_repairs == 64 + 2u * SCENE_THREADS * SCENE_ITERATIONS && previous == atomic_load(&g_hf_log_count));
    LogSceneRepair();
    LogSceneRepair();
    assert(atomic_load(&g_hf_log_count) == previous + 1 && topo[0].type == 2 && topo[0].parent == UINT16_MAX);

    /* Batch cycles, TOCTOU live-core mutation (R2-01), zero-count guarded dirty headers (R2-01),
     * repaired dirty propagation to descendants (R2-08), and nested heap scratch Unit ownership (R2-07). */
    assert(VirtualProtect(topo, page, PAGE_READWRITE, &old));
    float (*batch_worlds)[16] = VirtualAlloc(NULL, SCENE_NODE_LIMIT * SCENE_MATRIX_BYTES,
                                             MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    assert(batch_worlds);
    memset(batch_worlds, 0, 152 * SCENE_MATRIX_BYTES);
    Detour_SceneGraph_TransformBatch(NULL, poses, topo, &batch_worlds[0][0], NULL);
    Detour_SceneGraph_TransformBatch(bsg, NULL, topo, &batch_worlds[0][0], NULL);
    assert(batch_worlds[0][0] == 0.0f && batch_worlds[0][15] == 0.0f && batch_worlds[151][15] == 0.0f);

    /* R2-01: Zero-count batch with read-only / NULL dirty_words rejects without calling native BitArray::clear;
     * zero-count batch with valid dirty_words calls native and clears dirty_words. */
    SceneGraphBatchCore zero_sg = *bsg;
    zero_sg.base.count = 0u;
    zero_sg.dirty_words = NULL;
    zero_sg.dirty_num_bits = 160u;
    SceneBatchCall zcall;
    InitSceneBatchCall(&zcall, &zero_sg, poses, topo);
    Detour_SceneGraph_TransformBatch(&zero_sg, poses, topo, &batch_worlds[0][0], &zcall);
    assert(zcall.calls == 0u);
    assert(VirtualProtect(dirty_words, page, PAGE_READONLY, &old));
    zero_sg.dirty_words = dirty_words;
    Detour_SceneGraph_TransformBatch(&zero_sg, poses, topo, &batch_worlds[0][0], &zcall);
    assert(zcall.calls == 0u);
    assert(VirtualProtect(dirty_words, page, PAGE_READWRITE, &old));
    dirty_words[0] = 0xDEADBEEFu;
    Detour_SceneGraph_TransformBatch(&zero_sg, poses, topo, &batch_worlds[0][0], &zcall);
    assert(zcall.calls == 1u && dirty_words[0] == 0u);

    /* W1-R5-01 / S-3: Truncated dirty_num_bits (count=32 requires 2 words, dirty_num_bits=32 declares 1 word)
     * preserves last good world matrices without writing dirty_words[1] into an adjacent heap object, and
     * recovers cleanly once dirty_num_bits is restored! */
    SceneGraphBatchCore trunc_dirty_sg = *bsg;
    trunc_dirty_sg.base.count = 32u;
    trunc_dirty_sg.dirty_words = dirty_words;
    trunc_dirty_sg.dirty_num_bits = 32u; /* clear_words = 1 < need_words = 2 */
    dirty_words[0] = 0u;
    dirty_words[1] = 0xDEADBEEFu; /* adjacent heap canary */
    memset(topo, 0, 32u * sizeof(*topo));
    topo[31] = (SceneEntry){2, UINT16_MAX}; /* would set bit 32 -> dirty_words[1] if not rejected */
    for (unsigned i = 0; i < 32u; ++i) batch_worlds[i][12] = -55.0f;
    SceneBatchCall tcall;
    InitSceneBatchCall(&tcall, &trunc_dirty_sg, poses, topo);
    Detour_SceneGraph_TransformBatch(&trunc_dirty_sg, poses, topo, &batch_worlds[0][0], &tcall);
    assert(tcall.calls == 0u && dirty_words[1] == 0xDEADBEEFu);
    for (unsigned i = 0; i < 32u; ++i) assert(batch_worlds[i][12] == -55.0f);
    /* Recovery: restore valid dirty_num_bits, mark only node 5 dirty (bit 6), keep topo[31] valid local root. */
    topo[31] = (SceneEntry){0, 0};
    trunc_dirty_sg.dirty_num_bits = 160u;
    memset(dirty_words, 0, 32);
    dirty_words[0] = 1u | (1u << 6); /* summary bit 0 + node 5 (bit 6) */
    InitSceneBatchCall(&tcall, &trunc_dirty_sg, poses, topo);
    Detour_SceneGraph_TransformBatch(&trunc_dirty_sg, poses, topo, &batch_worlds[0][0], &tcall);
    assert(tcall.calls == 1u && batch_worlds[5][12] == 1.0f && batch_worlds[0][12] == -55.0f && batch_worlds[31][12] == -55.0f);

    /* R2-01: Live core->count / core->linked TOCTOU mutation during native batch execution cannot escape snapshot. */
    memset(topo, 0, 152 * sizeof(*topo));
    topo[0] = (SceneEntry){2, 0};
    SceneGraphBatchCore live_mut = *bsg;
    MarkAllDirtyWords(dirty_words, 152u);
    SceneBatchCall mcall;
    InitSceneBatchCall(&mcall, &live_mut, poses, topo);
    mcall.mutate_live_core = 1;
    Detour_SceneGraph_TransformBatch(&live_mut, poses, topo, &batch_worlds[0][0], &mcall);
    assert(mcall.calls == 1u && live_mut.base.count == SCENE_NODE_LIMIT && live_mut.base.linked == 0xDEADu);
    assert(batch_worlds[0][12] == 6.0f);

    /* 2-node batch cycle 0 <-> 1 and 3-node cycle 2 -> 4 -> 3 -> 2 must be broken cleanly even with dirty_words=0! */
    memset(topo, 0, 152 * sizeof(*topo));
    topo[0] = (SceneEntry){1, 1};
    topo[1] = (SceneEntry){1, 0};
    topo[2] = (SceneEntry){1, 4};
    topo[3] = (SceneEntry){1, 2};
    topo[4] = (SceneEntry){1, 3};
    memset(dirty_words, 0, 32); /* start with all dirty bits CLEAR to prove R2-08 propagation! */
    for (unsigned i = 0; i < 6; ++i) batch_worlds[i][12] = -99.0f;
    batch_worlds[5][12] = 77.0f; /* clean untouched type==0 node 5 must be skipped, proving mock skips clean nodes! */
    SceneBatchCall cyc_call;
    InitSceneBatchCall(&cyc_call, bsg, poses, topo);
    Detour_SceneGraph_TransformBatch(bsg, poses, topo, &batch_worlds[0][0], &cyc_call);
    assert(cyc_call.calls == 1 && cyc_call.private_topos == 1);
    assert(batch_worlds[0][12] == 1.0f && batch_worlds[1][12] == 2.0f);
    assert(batch_worlds[2][12] == 1.0f && batch_worlds[3][12] == 2.0f && batch_worlds[4][12] == 3.0f);
    assert(batch_worlds[5][12] == 77.0f);
    assert((cyc_call.listener_words[0] & 0x3Fu) == 0x3Fu && dirty_words[0] == 0u);

    exeBase = 0x10000000u;
    uint32_t dropship_nodes = 184u;
    memcpy(parent_unit + UNIT_INLINE_SG_OFFSET, &dropship_nodes, sizeof(dropship_nodes));
    memcpy(parent_unit + UNIT_WORLD_OFFSET, &linked_addr, sizeof(linked_addr));
    memcpy(child_unit + UNIT_PARENT_OFFSET, &parent_addr, sizeof(parent_addr));
    *inline_bsg = *bsg;
    memset(topo, 0, 152 * sizeof(*topo));
    linked[183u * 16u + 12u] = 21.0f;
    linked[183u * 16u + 15u] = 1.0f;
    linked[184u * 16u + 12u] = 99.0f;
    linked[184u * 16u + 15u] = 1.0f;
    topo[0] = (SceneEntry){2, 183}; /* last valid Dropship bone */
    CheckScene(inline_sg, 0, map, 22.0f, 1, 0);
    topo[0] = (SceneEntry){2, 184}; /* out-of-range for 184-node Dropship even though memory is committed */
    CheckScene(inline_sg, 0, map, 6.0f, 1, 1);

    /* R2-07: Same-thread nested TransformNode (heap SceneNodeScratch) hits recursive fast-path AND preserves
     * inline Unit ownership (bone 183 allowed -> 21 + 3 = 24; bone 184 clamped -> 5 + 3 = 8). */
    SceneEntry nested_topo[4] = {{2, 183}, {1, 0}, {1, 1}, {0, 0}};
    SceneGraphCore nested_unit_sg = *inline_sg;
    nested_unit_sg.count = 4u;
    nested_unit_sg.topology = nested_topo;
    memcpy(child_unit + UNIT_INLINE_SG_OFFSET, &nested_unit_sg, sizeof(nested_unit_sg));
    topo[0] = (SceneEntry){0, 0};
    topo[1] = (SceneEntry){1, 0};
    SceneCall outer_call;
    memset(&outer_call, 0, sizeof(outer_call));
    outer_call.core = sg;
    outer_call.remap = map;
    outer_call.nested_sg = inline_sg;
    outer_call.nested_remap = map;
    outer_call.nested_expected = 24.0f;
    outer_call.nested_visits = 3u;
    outer_call.nested_repairs = 0u;
    float outer_out[16] = {0};
    assert(RunSceneCall(outer_out, sg, 1, map, &outer_call) == outer_out);
    assert(outer_call.visits == 2u && outer_out[12] == 2.0f && outer_call.nested_sg == NULL);

    nested_topo[0].parent = 184u;
    outer_call.visits = 0u;
    outer_call.nested_sg = inline_sg;
    outer_call.nested_expected = 8.0f;
    outer_call.nested_repairs = 1u;
    assert(RunSceneCall(outer_out, sg, 1, map, &outer_call) == outer_out);
    assert(outer_call.visits == 2u && outer_call.nested_sg == NULL);

    *inline_bsg = *bsg;
    memset(topo, 0, 152 * sizeof(*topo));
    topo[0] = (SceneEntry){2, 184};
    topo[1] = (SceneEntry){1, 0};
    memset(dirty_words, 0, 32);
    batch_worlds[0][12] = 99.0f;
    batch_worlds[1][12] = 100.0f;
    SceneBatchCall bcall;
    InitSceneBatchCall(&bcall, inline_bsg, poses, topo);
    Detour_SceneGraph_TransformBatch(inline_bsg, poses, topo, &batch_worlds[0][0], &bcall);
    assert(bcall.calls == 1 && bcall.private_topos == 1 && batch_worlds[0][12] == 6.0f && batch_worlds[1][12] == 7.0f);

    /* Unlinked or mismatched inline Unit must detach locally (1.0f) and propagate dirty bit to child (2.0f)
     * even when dirty_words started all-zero (R2-08)! */
    topo[0] = (SceneEntry){2, 0};
    topo[1] = (SceneEntry){1, 0};
    uintptr_t null_parent = 0u;
    memcpy(child_unit + UNIT_PARENT_OFFSET, &null_parent, sizeof(null_parent));
    CheckScene(inline_sg, 0, map, 1.0f, 1, 1);
    memset(dirty_words, 0, 32);
    batch_worlds[0][12] = 88.0f;
    batch_worlds[1][12] = 89.0f;
    SceneBatchCall dcall;
    InitSceneBatchCall(&dcall, inline_bsg, poses, topo);
    Detour_SceneGraph_TransformBatch(inline_bsg, poses, topo, &batch_worlds[0][0], &dcall);
    assert(dcall.calls == 1 && batch_worlds[0][12] == 1.0f && batch_worlds[1][12] == 2.0f);
    assert((dcall.listener_words[0] & 0x7u) == 0x7u);

    memcpy(child_unit + UNIT_PARENT_OFFSET, &parent_addr, sizeof(parent_addr));
    dropship_nodes = 0u; /* zero-node parent also detaches cleanly to local root */
    memcpy(parent_unit + UNIT_INLINE_SG_OFFSET, &dropship_nodes, sizeof(dropship_nodes));
    CheckScene(inline_sg, 0, map, 1.0f, 1, 1);
    exeBase = saved_exe;

    assert(VirtualFree(dirty_words, 0, MEM_RELEASE) && VirtualFree(batch_worlds, 0, MEM_RELEASE) &&
           VirtualFree(poses, 0, MEM_RELEASE) && VirtualFree(full_map, 0, MEM_RELEASE) &&
           VirtualFree(topo, 0, MEM_RELEASE) && VirtualFree(linked, 0, MEM_RELEASE));
    g_hf = NULL;
    self = NULL;
    printf("  PASS SceneGraph crash path (%u workers x %u node+batch, dirty propagation, nested scratch, TOCTOU)\n",
           SCENE_THREADS, SCENE_ITERATIONS);
}

/* Reconstruct crash-1520.dmp (+0x58EB98 / +0x58EDFC): 106-node CIS AAT PoseOutputContainer
 * ending right at a PAGE_NOACCESS boundary with 4-word dirty_words followed immediately by
 * non-zero heap canary words, while subsystem unit_key 0x2F94C carries 10 attached items
 * including OOB vanilla tank bones 186 (0xBA), 196 (0xC4), same-word OOB bone 115, and
 * unrepresentable 0xFFFFFFFF sentinel. Native mock executes the exact unchecked BitArray +
 * 48-byte SQT load sequence for both use_sqt==1 and use_sqt==0. */
typedef struct MockPoseItemDesc {
    uint32_t sub_idx;
    uint32_t node_idx;
    uint32_t unit_ref;
    uint32_t flags;
} MockPoseItemDesc;

static unsigned g_mock_pose_calls;
static unsigned g_mock_pose_valid_hits;
static float    g_mock_pose_accum;
static int      g_mock_pose_inject_toctou;
static uint32_t *g_mock_pose_toctou_slot;

static void __fastcall MockPoseOutputSync(void *subsys, uint32_t unit_key, const void *pose_ptr, uint8_t use_sqt)
{
    ++g_mock_pose_calls;
    if (g_mock_pose_inject_toctou && g_mock_pose_toctou_slot)
        *g_mock_pose_toctou_slot = (g_mock_pose_inject_toctou == 2) ? 0xFFFFFFFFu : 186u;
    const PoseOutputContainer *pose = (const PoseOutputContainer *)pose_ptr;
    assert(subsys && pose && pose->dirty_words);
    uint32_t active = *(const uint32_t *)((uintptr_t)subsys + 0x1E8u);
    if (!active || !pose->dirty_num_bits || !(pose->dirty_words[0] & 1u)) return;

    uint32_t mod = *(const uint32_t *)((uintptr_t)subsys + 0x1ECu);
    uint32_t cap = *(const uint32_t *)((uintptr_t)subsys + 0x1D0u);
    const PoseSubsysHashEntry *entries = *(const PoseSubsysHashEntry *const *)((uintptr_t)subsys + 0x1D8u);
    uint32_t mask = *(const uint32_t *)((uintptr_t)subsys + 0x38u);
    const MockPoseItemDesc *items = *(const MockPoseItemDesc *const *)((uintptr_t)subsys + 0x1C0u);

    uint32_t h1 = unit_key * 0x5BD1E995u;
    uint32_t h2 = (h1 ^ (h1 >> 24)) * 0x5BD1E995u;
    uint32_t idx = h2 % mod;
    if (idx == (uint32_t)POSE_HASH_CHAIN_END || entries[idx].next == POSE_HASH_EMPTY_SLOT) return;
    while (entries[idx].key != unit_key) {
        if (entries[idx].next == POSE_HASH_CHAIN_END) return;
        idx = (uint32_t)entries[idx].next;
    }
    if (idx >= cap) return;
    while (idx < cap && entries[idx].next < 0) ++idx;
    if (idx >= cap) return;

    const PoseSubsysHashEntry *e = &entries[idx];
    const uint32_t *handles = (e->count <= 2u) ? e->u.inline_handles : (const uint32_t *)e->u.handles_ptr;
    for (uint32_t i = 0; i < e->count; ++i) {
        uint32_t slot = handles[i] & mask;
        uint32_t node = items[slot].node_idx;
        /* Exact unchecked +0x58EB74 / +0x58EDD3 BitArray test & 48-byte SQT load! */
        uint32_t bit_index = node + 1u;
        uint32_t word = pose->dirty_words[bit_index >> 5];
        if ((word & (1u << (bit_index & 31u))) == 0u) continue;
        const float *sqt = (const float *)(pose->sqt_poses + (size_t)node * POSE_SQT_STRIDE_BYTES);
        g_mock_pose_accum += use_sqt ? (sqt[0] + sqt[4] + sqt[8]) : (sqt[0] + sqt[8]);
        ++g_mock_pose_valid_hits;
    }
    _mm_setcsr(_mm_getcsr() | _MM_FLUSH_ZERO_ON);
    SetLastError(ERROR_BUSY);
}

static void TestPoseOutputGuard(void)
{
    HfApi api = {.log = MockHfLog};
    struct HfMod mod = {&api};
    g_hf = &api;
    self = &mod;
    g_orig_pose_output_sync = MockPoseOutputSync;
    g_pose_repairs = 0u;
    g_pose_sample = 0ULL;

    SYSTEM_INFO info;
    GetSystemInfo(&info);
    size_t page = info.dwPageSize;

    /* Place 106 * 48 = 5,088-byte SQT pose array flush against a PAGE_NOACCESS page so any read >= 106 faults! */
    uint8_t *sqt_pages = VirtualAlloc(NULL, 3u * page, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    uint8_t *dirty_pages = VirtualAlloc(NULL, 2u * page, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    assert(sqt_pages && dirty_pages);
    DWORD old_prot = 0;
    assert(VirtualProtect(sqt_pages + 2u * page, page, PAGE_NOACCESS, &old_prot));
    uintptr_t sqt_base = (uintptr_t)(sqt_pages + 2u * page) - 106u * POSE_SQT_STRIDE_BYTES;
    for (uint32_t b = 0; b < 106u; ++b) {
        float *f = (float *)(sqt_base + (size_t)b * POSE_SQT_STRIDE_BYTES);
        f[0] = (float)(b + 1u);
        f[4] = 2.0f;
        f[8] = 3.0f;
    }

    /* 4-word (128-bit) dirty_words followed by 0xFFFFFFFF heap garbage in words 4..31 (including word 5 bit 27 for bone 186
     * and word 6 bit 5 for bone 196, plus stale 1 bits in bits 107..127 of word 3 for same-word OOB bone 115!). */
    uint32_t *raw_dirty = (uint32_t *)dirty_pages;
    memset(raw_dirty, 0xFF, 32u * sizeof(uint32_t));

    PoseOutputContainer live_pose;
    memset(&live_pose, 0, sizeof(live_pose));
    live_pose.count = 106u;
    live_pose.capacity = 106u;
    live_pose.sqt_poses = sqt_base;
    live_pose.dirty_words = raw_dirty;
    live_pose.dirty_num_bits = 128u;

    /* Build subsystem matching crash-1520.dmp: mod=11223 (0x2BD7), cap=15376 (0x3C10), mask=0x7FFF, key=0x2F94C -> bucket 9071. */
    uint8_t subsys[0x200];
    memset(subsys, 0, sizeof(subsys));
    uint32_t cap = 0x3C10u, mod_val = 0x2BD7u, mask = 0x7FFFu, active = 641u, items_cnt = 1024u;
    PoseSubsysHashEntry *table = (PoseSubsysHashEntry *)calloc(cap, sizeof(PoseSubsysHashEntry));
    MockPoseItemDesc *items = (MockPoseItemDesc *)calloc(items_cnt, sizeof(MockPoseItemDesc));
    assert(table && items);
    for (uint32_t i = 0; i < cap; ++i) table[i].next = POSE_HASH_EMPTY_SLOT;

    uint32_t unit_key = 0x0002F94Cu;
    uint32_t h1 = unit_key * 0x5BD1E995u;
    uint32_t h2 = (h1 ^ (h1 >> 24)) * 0x5BD1E995u;
    uint32_t bucket = h2 % mod_val;
    assert(bucket == 9071u);

    uint32_t handles[10] = {10, 11, 12, 13, 14, 15, 16, 17, 18, 19};
    const uint32_t test_nodes[10] = {0, 5, 42, 186, 196, 115, 105, 106, 88, 19};
    for (uint32_t i = 0; i < 10u; ++i) {
        items[10u + i].sub_idx = 600u + i;
        items[10u + i].node_idx = test_nodes[i]; /* 6 valid (<106: 0,5,42,105,88,19) + 4 OOB (186,196,115,106) */
        items[10u + i].unit_ref = 0x0022F94Cu;
        items[10u + i].flags = 1u;
    }
    table[bucket].key = unit_key;
    table[bucket].u.handles_ptr = (uintptr_t)handles;
    table[bucket].count = 10u;
    table[bucket].capacity = 16u;
    table[bucket].next = POSE_HASH_CHAIN_END;
    table[bucket].hash_cache = h2;

    uintptr_t table_ptr = (uintptr_t)table;
    uintptr_t items_ptr = (uintptr_t)items;
    memcpy(subsys + 0x38u, &mask, sizeof(mask));
    memcpy(subsys + 0x1B8u, &items_cnt, sizeof(items_cnt));
    memcpy(subsys + 0x1C0u, &items_ptr, sizeof(items_ptr));
    memcpy(subsys + 0x1D0u, &cap, sizeof(cap));
    memcpy(subsys + 0x1D8u, &table_ptr, sizeof(table_ptr));
    memcpy(subsys + 0x1E8u, &active, sizeof(active));
    memcpy(subsys + 0x1ECu, &mod_val, sizeof(mod_val));

    /* Replay both use_sqt == 1 (+0x58EB98) and use_sqt == 0 (+0x58EDFC): 6 valid bones run, all 4 OOB bones skipped! */
    g_mock_pose_calls = g_mock_pose_valid_hits = 0u;
    g_mock_pose_accum = 0.0f;
    unsigned int orig_csr = _mm_getcsr() & ~_MM_FLUSH_ZERO_ON;
    _mm_setcsr(orig_csr);
    SetLastError(ERROR_RETRY);
    Detour_PoseOutput_SyncUnit(subsys, unit_key, &live_pose, 1u);
    assert(GetLastError() == ERROR_BUSY && (_mm_getcsr() & _MM_FLUSH_ZERO_ON) != 0u);
    _mm_setcsr(orig_csr);
    Detour_PoseOutput_SyncUnit(subsys, unit_key, &live_pose, 0u);
    _mm_setcsr(orig_csr);
    assert(g_mock_pose_calls == 2u && g_mock_pose_valid_hits == 12u);
    assert(atomic_load(&g_pose_repairs) == 2u);
    /* Caller dirty_words and items were never mutated in place. */
    assert(raw_dirty[3] == 0xFFFFFFFFu && raw_dirty[5] == 0xFFFFFFFFu && items[13].node_idx == 186u);
    LogPoseRepair();
    assert(strstr(g_last_hf_log, "POSE_BOUNDS_GUARD: total=2 node=186 count=106 action=oob_bone_masked_clean") != NULL);

    /* Inline <=2 handle array + 0xFFFFFFFF unrepresentable bone sentinel (whose +1 wraps to 0 in 32-bit lea)
     * parks ONLY the bad bone at snap.count while valid bone 0 still syncs! */
    table[bucket].count = 2u;
    table[bucket].u.inline_handles[0] = 10u;
    table[bucket].u.inline_handles[1] = 13u;
    items[13].node_idx = 0xFFFFFFFFu;
    Detour_PoseOutput_SyncUnit(subsys, unit_key, &live_pose, 1u);
    assert(g_mock_pose_calls == 3u && g_mock_pose_valid_hits == 13u && atomic_load(&g_pose_repairs) == 3u);
    assert(items[13].node_idx == 0xFFFFFFFFu);
    LogPoseRepair();
    assert(strstr(g_last_hf_log, "action=unrepresentable_bone_skipped") != NULL);

    /* Word-boundary parked-bit proof (count=31 -> bit 32 in word 1; count=63 -> bit 64 in word 2, both zeroed!). */
    {
        PoseOutputContainer b31 = live_pose;
        b31.count = 31u;
        b31.capacity = 31u;
        b31.dirty_num_bits = 32u;
        Detour_PoseOutput_SyncUnit(subsys, unit_key, &b31, 1u);
        assert(g_mock_pose_calls == 4u && g_mock_pose_valid_hits == 14u && atomic_load(&g_pose_repairs) == 4u);

        PoseOutputContainer b63 = live_pose;
        b63.count = 63u;
        b63.capacity = 63u;
        b63.dirty_num_bits = 64u;
        Detour_PoseOutput_SyncUnit(subsys, unit_key, &b63, 1u);
        assert(g_mock_pose_calls == 5u && g_mock_pose_valid_hits == 15u && atomic_load(&g_pose_repairs) == 5u);
    }

    /* Inline 2 valid bones pass with 0 repairs; TLS reuse after a 200-bone unit still masks a concurrent TOCTOU bone-186 mutation! */
    items[13].node_idx = 105u;
    Detour_PoseOutput_SyncUnit(subsys, unit_key, &live_pose, 1u);
    assert(g_mock_pose_calls == 6u && g_mock_pose_valid_hits == 17u && atomic_load(&g_pose_repairs) == 5u);
    {
        uint8_t big_sqt[200u * POSE_SQT_STRIDE_BYTES];
        memset(big_sqt, 0, sizeof(big_sqt));
        PoseOutputContainer big_pose = live_pose;
        big_pose.count = 200u;
        big_pose.capacity = 200u;
        big_pose.sqt_poses = (uintptr_t)big_sqt;
        big_pose.dirty_num_bits = 224u;
        items[13].node_idx = 186u;
        Detour_PoseOutput_SyncUnit(subsys, unit_key, &big_pose, 1u);
        assert(g_mock_pose_calls == 7u && g_mock_pose_valid_hits == 19u && atomic_load(&g_pose_repairs) == 5u);
        items[13].node_idx = 105u;
        g_mock_pose_toctou_slot = &items[13].node_idx;
        g_mock_pose_inject_toctou = 2; /* concurrent 0xFFFFFFFF mutation on live items[13] mid-call! */
        Detour_PoseOutput_SyncUnit(subsys, unit_key, &live_pose, 1u);
        g_mock_pose_inject_toctou = 0;
        g_mock_pose_toctou_slot = NULL;
        /* Both valid frozen bones (0 and 105) executed cleanly despite live items[13] turning 0xFFFFFFFF! */
        assert(items[13].node_idx == 0xFFFFFFFFu);
        items[13].node_idx = 105u;
        assert(g_mock_pose_calls == 8u && g_mock_pose_valid_hits == 21u && atomic_load(&g_pose_repairs) == 5u);
    }
    Detour_PoseOutput_SyncUnit(subsys, 0x12345u, &live_pose, 1u);
    assert(g_mock_pose_calls == 8u && atomic_load(&g_pose_repairs) == 5u);

    /* Corrupted negative next on a matched key bails out instead of advancing onto an unrelated neighbor slot! */
    table[bucket + 1u].key = 0x77777u;
    table[bucket + 1u].count = 2u;
    table[bucket + 1u].u.inline_handles[0] = 10u;
    table[bucket + 1u].u.inline_handles[1] = 11u;
    table[bucket + 1u].next = POSE_HASH_CHAIN_END;
    table[bucket].next = -3; /* corrupted free-list marker on matched key */
    Detour_PoseOutput_SyncUnit(subsys, unit_key, &live_pose, 1u);
    assert(g_mock_pose_calls == 8u && atomic_load(&g_pose_repairs) == 6u);

    /* Corrupt cyclic hash chain and NULL/unreadable inputs fail closed without hanging or faulting. */
    table[bucket].key = 0x99999u;
    table[bucket].next = (int32_t)bucket; /* self-cycle */
    Detour_PoseOutput_SyncUnit(subsys, unit_key, &live_pose, 1u);
    assert(g_mock_pose_calls == 8u && atomic_load(&g_pose_repairs) == 7u);
    Detour_PoseOutput_SyncUnit(NULL, unit_key, &live_pose, 1u);
    Detour_PoseOutput_SyncUnit(subsys, unit_key, NULL, 1u);
    assert(g_mock_pose_calls == 8u && atomic_load(&g_pose_repairs) == 9u);

    free(table);
    free(items);
    assert(VirtualFree(sqt_pages, 0, MEM_RELEASE) && VirtualFree(dirty_pages, 0, MEM_RELEASE));
    g_hf = NULL;
    self = NULL;
    puts("  PASS PoseOutput bounds guard (crash-1520.dmp AAT bone 186/196, same-word OOB 115, 0xFFFFFFFF wrap, cyclic hash)");
}

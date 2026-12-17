/* Game-thread only. Keep pose history separate from the death observation/cache. */
typedef struct Actor {
    Snapshot id;
    float root[3], hand[3], forward[2];
    int raised;
} Actor;

typedef struct Gesture {
    uint64_t since, edge;
    int held;
} Gesture;

typedef struct Greeting {
    uint64_t local, other, fired, sampled, retryAt;
    Actor last[2];
    Gesture arm[2];
    int consumed;
} Greeting;

#define SALUTE_COOLDOWN_MS 8000u
static Greeting greetings[8];
static uint64_t healUntil;

static void ResetSaluteTracker(void)
{
    for (unsigned i = 0; i < 8; ++i) greetings[i].sampled = 0;
}

static void Healed(HfMod* mod, const HfHealEvent* event, void* user)
{
    (void)mod; (void)event; (void)user;
    /* A heal can arrive without a mapped peer. Suppress ambiguous exchanges too. */
    healUntil = GetTickCount64() + 3000;
    ResetSaluteTracker();
}

static int ActorPose(HfMod* mod, Actor* actor, uint32_t state)
{
    Snapshot* s = &actor->id;
    uint32_t life;
    float pos[SALUTE_AVATAR_NODES][3];
    if (!s->peer || s->peer == UINT64_MAX || !s->player || s->player == UINT32_MAX ||
        !s->network || s->network == UINT32_MAX) return 0;
    s->avatar = hf->entity_of_network(mod, s->network);
    if (!s->avatar || s->avatar == UINT32_MAX || !Life(mod, s->avatar, &life) || life ||
        !AppliedRecord(s, 1) || (state == HF_STATE_MISSION && !HandsAvailable(mod, s->avatar)) ||
        !ReadAvatarWorldPoses(mod, s->avatar, s->network, pos)) return 0;
    memcpy(actor->root, pos[AV_NODE_ROOT], sizeof actor->root);
    VecSub(pos[AV_NODE_R_HAND], pos[AV_NODE_HEAD], actor->hand);
    float x = pos[AV_NODE_R_SHOULDER][0] - pos[AV_NODE_L_SHOULDER][0];
    float y = pos[AV_NODE_R_SHOULDER][1] - pos[AV_NODE_L_SHOULDER][1];
    float span = sqrtf(x*x + y*y);
    if (span < 0.22f || span > 0.75f) return 0;
    actor->forward[0] = -y / span;
    actor->forward[1] = x / span;
    actor->raised = IsSaluteGeometry(pos);
    return 1;
}

static int Facing(const Actor* a, const Actor* b)
{
    float d[3];
    VecSub(b->root, a->root, d);
    float horizontal = sqrtf(d[0]*d[0] + d[1]*d[1]);
    return horizontal > 0.1f && VecDot(d, d) <= 8.5f*8.5f &&
        a->forward[0]*d[0] + a->forward[1]*d[1] >= 0.8f*horizontal &&
        b->forward[0]*d[0] + b->forward[1]*d[1] <= -0.8f*horizontal;
}

static int SameActor(const Snapshot* a, const Snapshot* b)
{
    return a->peer == b->peer && a->player == b->player && a->network == b->network &&
        a->avatar == b->avatar && !memcmp(a->applied, b->applied, sizeof a->applied);
}

static void SampleArm(Gesture* g, const Actor* now, const Actor* last, uint64_t ms, float dt)
{
    if (!now->raised)
    {
        g->since = 0;
        g->held = 0;
        return;
    }
    if (!last->raised || VecDist(now->hand, last->hand) > 0.25f*dt)
        g->since = ms;
    if (!g->since) g->since = ms;
    if (!g->held && ms - g->since >= 400)
    {
        g->held = 1;
        g->edge = ms;
    }
}

static int ClothesUnchanged(const Snapshot* s)
{
    return s->visual == YODA_MAX_VISUALS ?
        Unchanged(&chestProofs[0]) && Unchanged(&chestProofs[1]) : Unchanged(&proofs[s->visual]);
}

/* Only when a cue is due: the polled record must still be the applied one
 * and its kit must have exactly one entry in the full kit table. */
static int OutfitCurrent(const Snapshot* s)
{
    Snapshot now = *s;
    return AppliedArmor(&now, 1) && now.record == s->record &&
        !memcmp(now.applied, s->applied, sizeof now.applied) && ClothesUnchanged(s);
}

static int Exchange(Greeting* pair, const Actor* a, const Actor* b, uint64_t ms)
{
    const Actor* now[] = {a, b};
    uint64_t delta = ms - pair->sampled;
    int changed = !SameActor(&a->id, &pair->last[0].id) || !SameActor(&b->id, &pair->last[1].id);
    int moved = VecDist(a->root, pair->last[0].root) > 0.00035f*delta ||
                VecDist(b->root, pair->last[1].root) > 0.00035f*delta;
    if (!pair->sampled || delta > 250 || changed || moved)
        memset(pair->arm, 0, sizeof pair->arm);
    /* Lowering an arm leaves its edge eligible for a staggered reply.
     * Keep the refusal deadline for as long as those edges survive. */
    if (changed || moved || !a->raised || !b->raised) pair->consumed = 0;
    if (!pair->sampled || delta > 250 || changed || moved) pair->retryAt = 0;
    for (int i = 0; i < 2; ++i)
    {
        SampleArm(&pair->arm[i], now[i], &pair->last[i], ms, delta * 0.001f);
        pair->last[i] = *now[i];
    }
    pair->sampled = ms;
    Gesture* left = pair->arm;
    Gesture* right = left + 1;
    if (pair->consumed || (pair->retryAt && ms < pair->retryAt) ||
        (pair->fired && ms - pair->fired < SALUTE_COOLDOWN_MS)) return 0;
    if (!(left->held && right->held) &&
        !(left->edge && right->edge && ms - left->edge <= 3000 && ms - right->edge <= 3000)) return 0;
    if (!OutfitCurrent(&a->id) || !OutfitCurrent(&b->id)) { pair->retryAt = ms + 1000u; return 0; }
    return 1;
}

static void PollSalute(HfMod* mod, uint32_t state, uint64_t ms)
{
    Actor actors[YODA_SLOTS] = {0};
    int valid[YODA_SLOTS] = {0}, local = -1;
    uintptr_t players = (uintptr_t)hf_global_PlayerManager(mod), user = (uintptr_t)hf_global_LocalUser(mod);
    uint32_t count;
    Greeting* pending[YODA_SLOTS];
    unsigned replies = 0;
    uint64_t peer;
    if (!saluteAudio || ms < healUntil || (state != HF_STATE_SHIP && state != HF_STATE_MISSION) ||
        !Read(players + 0x84, &count, 4) || count < 2 || count > YODA_SLOTS ||
        !Read(user + 0xB398, &peer, 8) || !peer) goto invalid;
    for (uint32_t i = 0; i < count; ++i)
    {
        Snapshot* s = &actors[i].id;
        uintptr_t desc;
        uint32_t lifecycle;
        if (!Read(players + 0x2C8 + i*0x38, &s->peer, 8) ||
            !Read(players + 0x2E0 + i*0x38, &lifecycle, 4)) goto invalid;
        for (uint32_t j = 0; j < i; ++j)
            if (actors[j].id.peer == s->peer) goto invalid;
        if (s->peer == peer) local = (int)i;
        if (lifecycle != 3 || !Pointer(players + 0xE8 + i*8, &desc) ||
            !Read(desc + 8, &s->player, 4) || !Read(players + 0x3A8 + i*0x20, &s->network, 4)) continue;
        valid[i] = ActorPose(mod, &actors[i], state);
        for (uint32_t j = 0; j < i; ++j)
        {
            const Snapshot* other = &actors[j].id;
            if (s->player == other->player || s->network == other->network ||
                (s->avatar && s->avatar == other->avatar)) goto invalid;
        }
    }
    if (local < 0 || !valid[local]) goto invalid;
    for (uint32_t i = 0; i < count; ++i)
    {
        if ((int)i == local || !valid[i] || !Facing(&actors[local], &actors[i])) continue;
        uint64_t partner = actors[i].id.peer;
        Greeting* pair = NULL;
        for (unsigned k = 0; k < 8; ++k)
        {
            Greeting* p = &greetings[k];
            if (p->local == peer && p->other == partner) { pair = p; break; }
            if (!p->sampled && (!p->fired || ms - p->fired >= SALUTE_COOLDOWN_MS)) pair = p;
        }
        if (!pair) continue;
        if (pair->local != peer || pair->other != partner)
            *pair = (Greeting){.local = peer, .other = partner};
        if (Exchange(pair, &actors[local], &actors[i], ms)) pending[replies++] = pair;
    }
    for (unsigned k = 0; k < 8; ++k)
        if (greetings[k].sampled != ms) greetings[k].sampled = 0;
    /* Advance every pair before submitting one shared local cue. */
    if (replies)
    {
        int played = play((LPCWSTR)saluteAudio, NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT | SND_NOSTOP);
        if (played)
        {
            for (unsigned i = 0; i < replies; ++i)
            {
                Greeting* pair = pending[i];
                pair->consumed = 1;
                pair->fired = ms;
                pair->retryAt = 0;
                pair->arm[0].edge = pair->arm[1].edge = 0;
            }
        }
        else
        {
            for (unsigned i = 0; i < replies; ++i) pending[i]->retryAt = ms + 1000u;
        }
        hf->log(mod, "salute attempt avatar=%u pairs=%u result=%s", actors[local].id.avatar, replies,
                played ? "started" : "refused");
    }
    return;
invalid:
    ResetSaluteTracker();
}

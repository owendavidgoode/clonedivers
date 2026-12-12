/* Additional opt-in BFM path only. Called under the registry lock before and
 * after pose evaluation. Existing compact and remote garment paths are unchanged.
 * Roster age is separate from the SDK ship-state heartbeat. */
typedef struct {
    uint64_t observed_ms;
    int saw_company;
} mixed_scope;

static void mixed_observe(mixed_scope *s,uint32_t n) {
    s->observed_ms=0;
    if(n>1) s->saw_company=1;
}
static int mixed_sample(mixed_scope *s,const coop_registry *reg,uint32_t raw,
                        uint64_t local_peer,const uint64_t *peers,const uint32_t *networks,
                        const uint32_t *lifes,int complete,uint64_t now) {
    mixed_observe(s,raw);
    mixed_observe(s,reg->player_count);
    if(!complete || !raw || raw>COOP_MAX_PLAYERS || raw!=reg->player_count ||
       (raw>1 && !local_peer) || !now) return 0;
    unsigned locals=0;
    for(unsigned i=0;i<raw;i++) {
        const coop_player_entry *p=reg->players+i;
        if(p->slot>=raw || !p->avatar_unit || !p->avatar_handle || p->network_id==0x7FFF ||
           p->peer!=peers[p->slot] || p->network_id!=networks[p->slot] || p->life!=lifes[p->slot] ||
           (raw>1 && !p->peer) || (local_peer && !!p->local!=(p->peer==local_peer))) return 0;
        if(p->local) {
            if(p->life!=3) return 0;
            locals++;
        }
        for(unsigned j=0;j<i;j++){
            const coop_player_entry *q=reg->players+j;
            if(q->slot==p->slot || q->peer==p->peer || q->network_id==p->network_id ||
               q->avatar_handle==p->avatar_handle || q->avatar_unit==p->avatar_unit) return 0;
        }
    }
    if(locals!=1)return 0;
    s->observed_ms=now;
    return 1;
}
static int mixed_in_scope(const mixed_scope *s,const coop_registry *reg,unsigned idx,uint64_t now) {
    /* Existing tick polls every 250 ms. Allow at most one interval with jitter. */
    if(!s->observed_ms || now<s->observed_ms || now-s->observed_ms>375 ||
       idx>=COOP_MAX_TARGETS || !reg->player_count || reg->player_count>COOP_MAX_PLAYERS)return 0;
    const coop_target_slot *slot=reg->targets+idx;
    if(!slot->active || slot->garment_resource!=MIX_HEAD)return 0;
    if(slot->actor_kind==COOP_ACTOR_PREVIEW_OR_CORPSE)
        return !s->saw_company && reg->player_count==1; /* full mirror checks follow */
    if(slot->actor_kind!=COOP_ACTOR_LOCAL_PLAYER)return 0;
    for(unsigned i=0;i<reg->player_count;i++) {
        const coop_player_entry *p=reg->players+i;
        if(p->local && p->life==3 && p->avatar_unit && p->avatar_handle &&
           p->avatar_unit==slot->parent_unit && p->avatar_handle==slot->parent_handle &&
           p->avatar_gen==slot->parent_gen && p->peer==slot->peer)return 1;
    }
    return 0;
}

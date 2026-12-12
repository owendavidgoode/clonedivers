/* Inferred first-ship preview. Consumes registry facts only. Requires an affirmative first-ship
 * lifecycle signal supplied separately. Must be recomputed under registry
 * lock on both sides of a private pose calculation. Never use this for a
 * mission, co-op, respawn, or unknown/torn roster. */
typedef struct {
    uint32_t state;
    uint32_t raw_count;
    uint32_t first_ship;
    uint32_t stable;
} preview_context;

/* Monotonic gate. A mission, its preparation or leaving SHIP after it
 * started locks out previews for the rest of the process. Require two
 * consecutive SHIP ticks. Never qualify the combined role in a mission. */
enum { MIRROR_COLD, MIRROR_FIRST, MIRROR_OPEN, MIRROR_SEALED };
static int mirror_step(int gate,uint32_t state) {
    if(gate==MIRROR_SEALED)return MIRROR_SEALED;
    if(state==3u)return gate==MIRROR_COLD? MIRROR_FIRST : MIRROR_OPEN;
    return gate==MIRROR_COLD && (state<=2u || state==5u) ? MIRROR_COLD : MIRROR_SEALED;
}
/* SDK 5 = PREPARE_SHIP. Allow only before first entering SHIP.
 * Report rejection categories without any actor identifiers. */
#ifndef MIRROR_REJECT
#define MIRROR_REJECT(n) 0
#endif
static int first_ship_duplicate(const coop_registry *r, const CoopSlotCache *cc,
                                unsigned idx, preview_context context) {
    if(context.state!=3 || context.raw_count!=1 || !context.first_ship || !context.stable ||
       idx >= COOP_MAX_TARGETS || r->player_count!=1 || r->active_targets!=56 ||
       r->retirements || r->aba_rebinds || r->admissions!=56) return MIRROR_REJECT(0);
    const coop_player_entry *p=&r->players[0];
    const coop_target_slot *head=&r->targets[idx];
    if(!p->local || p->life!=3 || !p->avatar_unit || !p->avatar_handle ||
       !head->active || head->garment_resource!=MIX_HEAD || !head->parent_unit ||
       head->parent_unit==p->avatar_unit || head->actor_kind!=COOP_ACTOR_PREVIEW_OR_CORPSE ||
       !head->parent_handle || head->parent_handle==p->avatar_handle || head->peer)return MIRROR_REJECT(1);
    static const uint64_t kit[2][7]={
        {MIX_HEAD,MIX_TORSO,UINT64_C(0x4d2f00b6c4929f00),UINT64_C(0x1e25daeb99b1a917),
         UINT64_C(0x7305fdf48136c05c),UINT64_C(0x512399e005614901),UINT64_C(0xdd25333bdf5f0143)},
        {MIX_HEAD,MIX_LEAN,UINT64_C(0xf19f70af86f4cdb0),UINT64_C(0x1e25daeb99b1a917),
         UINT64_C(0x7305fdf48136c05c),UINT64_C(0x512399e005614901),UINT64_C(0xdd25333bdf5f0143)}
    };
    const coop_target_slot *first[2][7]={{NULL}};
    unsigned seen[2][7]={{0}};
    unsigned ready[2][7]={{0}};
    uintptr_t graph[2]={0};
    int body=-1;
    for(unsigned i=0;i<COOP_MAX_TARGETS;i++){
        const coop_target_slot *row=&r->targets[i];
        if(!row->active) continue;
        int b=row->actor_kind==COOP_ACTOR_PREVIEW_OR_CORPSE;
        if(!row->admit_epoch || row->garment_ordinal<1 || row->garment_ordinal>4 ||
           !row->world || !row->child_unit || !row->child_graph_handle || !row->parent_graph_handle ||
           row->parent_unit!=(b?head->parent_unit:p->avatar_unit) ||
           row->parent_handle!=(b?head->parent_handle:p->avatar_handle) ||
           row->parent_gen!=(b?head->parent_gen:p->avatar_gen) ||
           row->peer!=(b?0:p->peer) || (!b && row->actor_kind!=COOP_ACTOR_LOCAL_PLAYER))return MIRROR_REJECT(2);
        unsigned piece=0;
        for(;piece<7;piece++) {
            if(row->garment_resource==kit[0][piece] || row->garment_resource==kit[1][piece])break;
        }
        if(piece==7) return MIRROR_REJECT(3);
        if(piece==1 || piece==2) {
            int variant=row->garment_resource==kit[1][piece];
            if(body!=-1 && body!=variant)return MIRROR_REJECT(4);
            body=variant;
        }
        uint32_t kind;
        if(!cm_garment_find(row->garment_resource,&kind)||kind!=row->target_kind||
           row->node_index!=cm_mesh_node_for(kind,row->garment_ordinal))return MIRROR_REJECT(5);
        unsigned bit=1u<<(row->garment_ordinal-1);
        if(seen[b][piece]&bit)return MIRROR_REJECT(6);
        seen[b][piece]|=bit;
        const coop_target_slot *a=first[b][piece];
        if(a && (a->world!=row->world || a->parent_graph_handle!=row->parent_graph_handle || a->child_unit!=row->child_unit || a->child_gen!=row->child_gen ||
                 a->child_graph_handle!=row->child_graph_handle))return MIRROR_REJECT(7);
        if(!a)first[b][piece]=row;
        if(piece<2 && mixed_cached(cc+i,row,piece==0?18:27)) {
            if(graph[b] && graph[b]!=cc[i].parent_normal_graph)return MIRROR_REJECT(8);
            graph[b]=cc[i].parent_normal_graph;
            ready[b][piece]=1;
        }
    }
    if(body<0 || !graph[0] || !graph[1] || graph[0]==graph[1] || !mixed_cached(&cc[idx],head,18))return MIRROR_REJECT(9);
    for(unsigned b=0;b<2;b++) {
        if(!ready[b][0] || !ready[b][1])return MIRROR_REJECT(10);
        for(unsigned k=0;k<7;k++){
            const coop_target_slot *a=first[b][k];
            if(seen[b][k]!=15 || !a || a->world!=first[b][0]->world ||
               a->parent_graph_handle!=first[b][0]->parent_graph_handle ||
               a->garment_resource!=kit[body][k])return MIRROR_REJECT(11);
            for(unsigned j=0;j<7;j++) {
                if(!first[1-b][j] || first[1-b][j]->child_unit==a->child_unit)return MIRROR_REJECT(12);
                if(j!=k && first[b][j] && first[b][j]->child_unit==a->child_unit)return MIRROR_REJECT(13);
            }
        }
    }
    return 1;
}

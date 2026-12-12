/* Offline synthetic owner cross-check. No runtime integration. No host pointers. */
#include "coop_avatar_registry.h"
#include "compact_math.h"
#include <stdio.h>
#include <string.h>
#define BFM UINT64_C(0x3b695637fa81e193)
#define TORSO UINT64_C(0xa4443f91278a5c5f)
#define LEAN UINT64_C(0x088772986fca2b13)
#define MATCH(expr) do{if(!(expr)){fprintf(stderr,"line %d: %s\n",__LINE__,#expr);return 1;}}while(0)
static coop_registry reg;
#include "garment_config.h"
typedef struct CoopSlotCache {
    uint32_t admit_epoch;
    int valid;
    uintptr_t parent_normal_graph;
    uintptr_t handles_base;
    uint32_t handles_mask;
    uint32_t child_nodes;
    uint32_t mesh_node;
    uint32_t groups;
    uint32_t output_count;
    uintptr_t skin;
    uintptr_t bind;
    uintptr_t sub;
    uintptr_t pool_base;
    uintptr_t map;
    lp_group group[LP_GROUPS];
} CoopSlotCache;
#include "mixed_fit.h"
typedef mixed_pair pair;
static CoopSlotCache cache[COOP_MAX_TARGETS];
static int qualifies(const coop_registry *r, uintptr_t mesh, pair *answer) {
    const coop_target_slot* slot=coop_find_mesh(r,mesh);
    if(!slot)return 0;
    for(unsigned i=0;i<COOP_MAX_TARGETS;i++){
        const coop_target_slot* row=&r->targets[i];
        cache[i]=(CoopSlotCache){.valid=1,.admit_epoch=row->admit_epoch,.mesh_node=row->node_index,
           .child_nodes=row->garment_resource==BFM?18:27,.parent_normal_graph=1};
    }
    return mixed_match(r,cache,(unsigned)(slot-r->targets),answer);
}
static coop_mesh_probe mock(unsigned n,unsigned lod,int head){
    unsigned slot=1000u+20u*n+8u*head;
    coop_mesh_probe p={0};p.world=1;p.mesh=slot+lod;p.pool=3;p.descriptor=4;p.skin=5;
    p.child_unit=slot;p.child_unit_index=slot;p.child_unit_gen=1;
    p.parent_unit=10+n;p.parent_unit_handle=20+n;p.parent_unit_gen=1;
    p.parent_unit_resource=COOP_HUMAN_AVATAR_RESOURCE;p.parent_node_count=107;
    p.garment_resource=head?BFM:(n%2?LEAN:TORSO);p.garment_ordinal=lod;
    p.node_index=head?13+lod:12+lod;p.child_graph_handle=slot;p.parent_graph_handle=100+n;
    p.render_handle=slot+lod;p.graph=slot;p.normal_graph=slot;
    return p;
}
int main(void){
    coop_registry_init(&reg);
    coop_mesh_probe first=mock(0,1,1);
    MATCH(!mixed_register());
    int found=0;uint32_t loaded=0;char err[192];
    MATCH(lg_load_garments_file("lego-garments.json",&found,&loaded,err,sizeof err));
    MATCH(loaded==72 && found && cm_garment_count()==79);
    MATCH(mixed_register());
    uint32_t gi;
    MATCH(cm_garment_find(BFM,&gi) && !cm_garment_at(gi)->alias_count);
    for(unsigned i=1;i<=4;i++){
        const lp_ext_asset *pin=lp_asset_find_ext(BFM,i);
        MATCH(pin && pin->pin_mask==LP_PIN_ALL && pin->asset.map[0]==10 && cm_mesh_node_for(gi,i)==13+i);
    }
    coop_player_entry ps[4]={{0}};pair start,finish;
    for(unsigned i=0;i<4;i++){
        ps[i].avatar_unit=10+i;ps[i].avatar_handle=20+i;ps[i].avatar_gen=1;ps[i].peer=40+i;ps[i].local=i==0;
    }
    coop_sync_players(&reg,ps,4);
    for(unsigned i=0;i<4;i++)for(unsigned lod=1;lod<=4;lod++){
        coop_mesh_probe p=mock(i,lod,1);
        MATCH(coop_admit_mesh(&reg,&p,NULL)==(i?COOP_ACTOR_REMOTE_PLAYER:COOP_ACTOR_LOCAL_PLAYER));
        MATCH(!qualifies(&reg,p.mesh,&start));
    }
    for(unsigned i=0;i<4;i++){
        for(unsigned lod=1;lod<=4;lod++){
            coop_mesh_probe p=mock(i,lod,0);
            MATCH(coop_admit_mesh(&reg,&p,NULL)==(i?COOP_ACTOR_REMOTE_PLAYER:COOP_ACTOR_LOCAL_PLAYER));
        }
        for(unsigned other=0;other<4;other++)for(unsigned lod=1;lod<=4;lod++){
            MATCH(qualifies(&reg,mock(other,lod,1).mesh,&start)==(other<=i));
            if(other<=i)MATCH(start.peer==40+other && start.body==1000u+20u*other);
        }
    }
    MATCH(qualifies(&reg,first.mesh,&start));
    unsigned k=(unsigned)(coop_find_mesh(&reg,first.mesh)-reg.targets);
    cache[k].child_nodes=19;MATCH(!mixed_match(&reg,cache,k,&finish));
    cache[k].child_nodes=18;
    for(unsigned i=0;i<COOP_MAX_TARGETS;i++)if(reg.targets[i].garment_resource==TORSO)cache[i].parent_normal_graph++;
    MATCH(!mixed_match(&reg,cache,k,&finish));
    MATCH(qualifies(&reg,first.mesh,&finish));
    for(unsigned i=0;i<COOP_MAX_TARGETS;i++)if(reg.targets[i].garment_resource==TORSO)cache[i].admit_epoch++;
    MATCH(!mixed_match(&reg,cache,k,&finish));
    MATCH(!coop_retire_handle_world(&reg,2,1000));
    MATCH(qualifies(&reg,first.mesh,&finish)&&!memcmp(&start,&finish,sizeof(pair)));
    MATCH(coop_retire_handle_world(&reg,1,1000)==4);
    MATCH(!qualifies(&reg,first.mesh,&finish));
    coop_mesh_probe p=mock(0,1,0);
    p.world=2;MATCH(coop_admit_mesh(&reg,&p,NULL));MATCH(!qualifies(&reg,first.mesh,&finish));
    p.world=1;p.parent_graph_handle=2;MATCH(coop_admit_mesh(&reg,&p,NULL));MATCH(!qualifies(&reg,first.mesh,&finish));
    p.parent_graph_handle=100;p.parent_unit_gen=2;MATCH(coop_admit_mesh(&reg,&p,NULL));MATCH(!qualifies(&reg,first.mesh,&finish));
    p.parent_unit_gen=1;p.child_unit_gen=2;MATCH(coop_admit_mesh(&reg,&p,NULL));
    MATCH(qualifies(&reg,first.mesh,&finish)&&finish.torso_epoch!=start.torso_epoch);
    coop_mesh_probe duplicate=mock(0,2,0);duplicate.child_unit=888;
    MATCH(coop_admit_mesh(&reg,&duplicate,NULL));MATCH(!qualifies(&reg,first.mesh,&finish));
    MATCH(coop_retire_handle(&reg,duplicate.render_handle)==1);
    MATCH(qualifies(&reg,first.mesh,&start));
    first.child_unit_gen=3;MATCH(coop_admit_mesh(&reg,&first,NULL));
    MATCH(qualifies(&reg,first.mesh,&finish)&&finish.head_epoch!=start.head_epoch);
    coop_sync_players(&reg,NULL,0);
    MATCH(!qualifies(&reg,first.mesh,&finish));
    coop_sync_players(&reg,ps,4);
    MATCH(qualifies(&reg,first.mesh,&finish));
    MATCH(coop_retire_unit(&reg,10,1)==5);
    MATCH(!qualifies(&reg,first.mesh,&finish));
    MATCH(reg.active_targets==24);
    printf("4-player owner proof passed, %u admissions, %u retirements, %u ABA rebindings\n",
           reg.admissions,reg.retirements,reg.aba_rebinds);
    return 0;
}

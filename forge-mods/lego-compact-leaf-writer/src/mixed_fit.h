/* Visual fit only. No selector writes. Restrict to BFM + confirmed DP11. */
#include "pinned_data.h"
#define MIX_HEAD UINT64_C(0x3b695637fa81e193)
#define MIX_TORSO UINT64_C(0xa4443f91278a5c5f)
#define MIX_LEAN UINT64_C(0x088772986fca2b13)
typedef struct {
    uint32_t head_epoch, torso_epoch;
    uint64_t peer;
    uintptr_t body,head,parent,world,graph;
    uint32_t parent_gen, role;
} mixed_pair;
static int mixed_register(void) {
    const uint64_t torsos[]={MIX_TORSO,MIX_LEAN};
    const uint32_t meshes[]={14,15,16,17};
    const unsigned sources[]={2,3,4,5,13,14,32};
    if(cm_garment_count()!=79 || cm_garment_find(MIX_HEAD,NULL))return 0;
    for(unsigned i=0;i<2;i++) {
        uint32_t gi;
        if(!cm_garment_find(torsos[i],&gi))return 0;
        const cm_garment *body=cm_garment_at(gi);
        if(!body||body->count!=27||body->alias_count!=7)return 0;
        for(unsigned j=0;j<7;j++)
            if(body->aliases[j].source!=sources[j]||body->aliases[j].node!=20+j)return 0;
        for(unsigned j=1;j<=4;j++) {
            const lp_ext_asset *a=lp_asset_find_ext(torsos[i],j);
            if(!a||a->pin_mask!=LP_PIN_ALL||cm_mesh_node_for(gi,j)!=12+j)return 0;
        }
    }
    lp_asset shell={.resource=MIX_HEAD,.bones=1,.groups=1,.map={10},
        .bind={625918402u,1006973690u,1065352663u,3218629118u,3212836864u,651950115u,
               624981227u,2772044094u,2799420468u,3212836311u,1006973690u,3172922223u},
        .counts={1},.palette={{0}}};
    for(unsigned i=1;i<=4;i++){
        shell.ordinal=i;
        if(!lp_register_asset(&shell,LP_PIN_ALL))return 0;
    }
    /* Intentionally no generic source aliases. Only paired fast path may move the shell. */
    return cm_register_dynamic_garment(MIX_HEAD,18,0,NULL,meshes);
}
static int mixed_cached(const CoopSlotCache *cc,const coop_target_slot *row,unsigned nodes) {
    return cc->valid && cc->parent_normal_graph && cc->admit_epoch==row->admit_epoch &&
        cc->mesh_node==row->node_index && cc->child_nodes==nodes;
}
/* Call only under the existing metadata lock. Require distinct, independently pinned children. */
#include "ship_mirror.h"
static int mixed_match_in(const coop_registry* reg,const CoopSlotCache* cache,unsigned idx,
                          mixed_pair* receipt,preview_context context) {
    if(idx>=COOP_MAX_TARGETS)return 0;
    const coop_target_slot* shell=&reg->targets[idx];
    if(!shell->active||shell->garment_resource!=MIX_HEAD||!shell->parent_unit||!shell->child_unit||
       !shell->world || !shell->parent_graph_handle||!shell->admit_epoch||
       shell->garment_ordinal<1||shell->garment_ordinal>4||shell->node_index!=13+shell->garment_ordinal||
       (shell->actor_kind!=COOP_ACTOR_LOCAL_PLAYER&&shell->actor_kind!=COOP_ACTOR_REMOTE_PLAYER&&
        !first_ship_duplicate(reg,cache,idx,context))||
       !mixed_cached(&cache[idx],shell,18))return 0;
    const coop_target_slot* found=NULL;
    const coop_target_slot* identity=NULL;
    for(unsigned i=0;i<COOP_MAX_TARGETS;i++){
        const coop_target_slot* row=&reg->targets[i];
        if(!row->active||row->world!=shell->world||row->parent_unit!=shell->parent_unit||
           row->parent_handle!=shell->parent_handle||row->parent_gen!=shell->parent_gen||
           row->parent_graph_handle!=shell->parent_graph_handle||row->peer!=shell->peer||
           row->actor_kind!=shell->actor_kind)continue;
        if(row->garment_resource!=MIX_TORSO && row->garment_resource!=MIX_LEAN)continue;
        if(row->node_index!=12+row->garment_ordinal||!row->admit_epoch||!row->child_unit||
           row->child_unit==shell->child_unit||row->garment_ordinal<1||row->garment_ordinal>4)return 0;
        if(identity && (identity->child_unit!=row->child_unit||identity->child_gen!=row->child_gen||
           identity->child_graph_handle!=row->child_graph_handle||identity->garment_resource!=row->garment_resource))return 0;
        identity=row;
        if(!mixed_cached(&cache[i],row,27)||cache[i].parent_normal_graph!=cache[idx].parent_normal_graph)continue;
        if(!found||row->garment_ordinal<found->garment_ordinal)found=row;
    }
    if(!found)return 0;
    *receipt=(mixed_pair){shell->admit_epoch,found->admit_epoch,shell->peer,found->child_unit,shell->child_unit,
        shell->parent_unit,shell->world,cache[idx].parent_normal_graph,shell->parent_gen,shell->actor_kind};
    return 1;
}
_Static_assert(sizeof(mixed_pair)==64,"padding-free pair receipt");


/* Geometry matching only. The live caller also requires mixed_in_scope. */
static int mixed_match(const coop_registry* reg,const CoopSlotCache* cache,unsigned idx,mixed_pair* receipt) {
    return mixed_match_in(reg,cache,idx,receipt,(preview_context){0});
}
static int mixed_rigid(const cm_render48* p) {
    for (int i=0;i<12;++i) if (!isfinite(p->v[i])) return 0;
    const float* a=p->v;
    double det = a[0]*(a[5]*a[10]-a[6]*a[9])-a[1]*(a[4]*a[10]-a[6]*a[8])+a[2]*(a[4]*a[9]-a[5]*a[8]);
    if (!(det>0)) return 0;
    for (int i=0;i<3;++i) for (int j=i;j<3;++j) {
        double dot=0;
        for (int q=0;q<3;++q) dot+=(double)a[4*q+i]*a[4*q+j];
        if (!(fabs(dot-(i==j))<0.00001)) return 0;
    }
    return 1;
}

static int mixed_pose(const cm_render48 src[65],const cm_render48* mesh,cm_render48* result,double* dz) {
    /* BFM lower radial support points from all four distinct indexed shells. */
    static const double lower[][2]={
        {.0011007,.3110726},{.1008691,.277535},{.1044861,.2768101},{.1122991,.2752871},
        {.1187113,.2753326},{.1220096,.275693},{.1244511,.2762082},{.1296601,.2779881},
        {.1337174,.2803864},{.1344301,.2808621},{.1380259,.2835639},{.1426881,.2877282},
        {.1436099,.288688},{.1478691,.293651},{.1496511,.2965871},{.1535508,.3030303},
        {.1555078,.3087762},{.1568872,.3139733},{.1663294,.3705899}
    };
    if (!mixed_rigid(src+13)||!mixed_rigid(src+5)||!mixed_rigid(mesh))return 0;
    double c=0,h=cm_source_rest[5].v[11]-1.2409;
    for (int r=0;r<3;r++) {
        double axis=src[5].v[4*r+2];
        c+=axis*src[13].v[4*r+2];
        h+=axis*((double)src[13].v[4*r+3]-src[5].v[4*r+3]);
    }
    if (c<.49999 || c>1.00001 || h<.040 || h>.050) return 0;
    double s=sqrt(fmax(0,1-c*c)),shift=.260;
    for (unsigned i=0;i<sizeof lower/sizeof lower[0];i++)
        shift=fmin(shift,lower[i][1]+(h-.010-lower[i][0]*s)/c);
    shift=fmax(.135,shift);
    cm_render48 local,model;
    for (int i=0;i<12;i++)local.v[i]=(float)cm_native_rest[90].v[i];
    local.v[7]+=.036f;
    local.v[11]=(float)(cm_native_rest[90].v[11]-cm_source_rest[13].v[11]-shift);
    if (cm_compose(src+13,&local,&model) || cm_compose(mesh,&model,result) || !mixed_rigid(result))return 0;
    *dz=shift;
    return 1;
}

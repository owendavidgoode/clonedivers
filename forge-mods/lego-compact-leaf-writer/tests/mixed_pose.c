/* Inert single-case proof. Inputs are authenticated offline examples ONLY.
 * No runtime ownership, hooks, engine calls, game state or graph mutation. */
#include "compact_math.h"
#include "pinned_data.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <xmmintrin.h>

#define BODY0 UINT64_C(0xa4443f91278a5c5f)
#define BODY1 UINT64_C(0x088772986fca2b13)
#define BFM UINT64_C(0x3b695637fa81e193)
#define DP11 UINT32_C(0xe3aaa79d)
#define IRON UINT32_C(0x37c61642)
enum role { LOCAL=1, REMOTE, PREVIEW, CORPSE };
typedef struct {
    uint64_t torso_unit, helmet_unit;
    uint32_t owner, generation, torso_parent, torso_generation, helmet_parent, helmet_generation;
    uint32_t admission, torso_admission, ordinal, graph_count, mesh_node, body, armor, helmet;
    uint32_t role, retired, stable_pair, explicit_preview, pins, empire;
} proof;

static int eligible(const proof* p, const proof* closing) {
    if (memcmp(p,closing,sizeof *p) || !p->owner || !p->generation ||
        p->owner != p->torso_parent || p->owner != p->helmet_parent ||
        p->generation != p->torso_generation || p->generation != p->helmet_generation ||
        !p->admission || !p->torso_admission || !p->stable_pair || !p->pins || !p->empire ||
        p->retired || p->ordinal<1 || p->ordinal>4 || p->mesh_node != p->ordinal+13 ||
        p->graph_count != 18 || p->armor != DP11 || p->helmet != IRON ||
        p->helmet_unit != BFM || p->body>1 || p->torso_unit != (p->body? BODY1:BODY0)) return 0;
    return p->role==LOCAL || p->role==REMOTE;
}

#include "garment_config.h"
#include "coop_avatar_registry.h"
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
#define pose mixed_pose
#define rigid mixed_rigid
typedef struct {cm_render48 g[2][18];} image;
static int evaluate(const proof* p,const proof* closing,const cm_render48 src[2][65],
                    const image* in,image* out,double dz[2]){
    if(!eligible(p,closing) || in==out)return 0;
    image tmp=*in;
    double shift[2];
    for(int t=0;t<2;t++) {
        for(int i=0;i<18;i++) for(int j=0;j<12;j++) if(!isfinite(in->g[t][i].v[j]))return 0;
        if(!pose(src[t],&in->g[t][p->mesh_node],&tmp.g[t][10],shift+t))return 0;
    }
    *out=tmp;dz[0]=shift[0];dz[1]=shift[1];return 1;
}

static cm_workspace workspace;
static cm_rig rig;
static void tilt(cm_render48* m,double degrees){
    double a=degrees*.017453292519943295;
    for(int col=0;col<3;col++){
        float f=m->v[4+col],g=m->v[8+col];
        m->v[4+col]=(float)(cos(a)*f-sin(a)*g);
        m->v[8+col]=(float)(sin(a)*f+cos(a)*g);
    }
}
static int make_pose(double neck,double head,cm_render48 out[65]){
    cm_render48 parent[107];
    for(int i=0;i<107;i++) for(int j=0;j<12;j++) parent[i].v[j]=(float)cm_native_rest[i].v[j];
    tilt(parent+89,neck);tilt(parent+90,head);
    cm_mat4 I={{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
    return cm_solve_parent(&rig,parent,107,&I,&workspace,out);
}
#define CHECK(x) do{if(!(x)){fprintf(stderr,"failure at %d: %s\n",__LINE__,#x);return 1;}}while(0)
int main(void){
    _mm_setcsr(0x1f80);
    const double basis[9]={1,0,0,0,1,0,0,0,1};
    CHECK(!cm_prepare(&rig,basis,1,CM_NECK_AND_ARM_SHOULDER_HINGE));
    proof p={BODY0,BFM,5,31,5,31,5,31,8,9,1,18,14,0,DP11,IRON,LOCAL,0,1,0,1,1};
    double dz[2];cm_render48 src[2][65];
    image a,b;
    cm_render48 identity={{1,0,0,0,0,1,0,0,0,0,1,0}};
    for(int t=0;t<2;t++)for(int i=0;i<18;i++)a.g[t][i]=identity;
    image original=a;
    int valid=0;
    for(int neck=-35;neck<=35;neck+=5)for(int head=-60;head<=60;head+=2) {
        CHECK(!make_pose(neck,head,src[0]) && !make_pose(0,0,src[1]));
        for(unsigned body=0;body<2;body++)for(unsigned lod=1;lod<=4;lod++) {
            p.body=body;p.torso_unit=body?BODY1:BODY0;p.ordinal=lod;p.mesh_node=lod+13;
            CHECK(evaluate(&p,&p,src,&a,&b,dz));
            CHECK(dz[0]>=.135&&dz[0]<=.260&&dz[1]==.260);
            CHECK(fabs(b.g[1][10].v[11]-(1.6907500-.260))<.00001);
            CHECK(fabs(b.g[1][10].v[7]-(-.02506169+.036))<.00001);
            CHECK(!memcmp(&a,&original,sizeof a));
            for(int t=0;t<2;t++)for(int i=0;i<18;i++)if(i!=10)
                CHECK(!memcmp(&a.g[t][i],&b.g[t][i],sizeof(cm_render48)));
            valid++;
        }
    }
    image saved=b;
#define DENY(field,value) do{proof z=p;z.field=(value);CHECK(!evaluate(&z,&z,src,&a,&b,dz));CHECK(!evaluate(&p,&z,src,&a,&b,dz));CHECK(!memcmp(&saved,&b,sizeof b));}while(0)
    DENY(retired,1);DENY(helmet_parent,4);DENY(torso_parent,4);DENY(helmet_generation,30);
    DENY(torso_generation,30);DENY(role,CORPSE);DENY(role,PREVIEW);DENY(stable_pair,0);
    DENY(armor,1);DENY(helmet,0xef6d2ad3);DENY(torso_unit,BODY0);DENY(helmet_unit,UINT64_C(0x48e63f84996be394));
    DENY(helmet_unit,UINT64_C(0x3c33cf10a26cbb3e));DENY(graph_count,19);DENY(pins,0);
    DENY(ordinal,2);DENY(mesh_node,4);DENY(empire,0);
    proof changed=p;changed.torso_admission++;CHECK(!evaluate(&p,&changed,src,&a,&b,dz));
    changed=p;changed.admission++;CHECK(!evaluate(&p,&changed,src,&a,&b,dz));
    /* Math-only fixture. mixed_scope.c verifies rejection of remote live callers. */
    p.role=REMOTE;CHECK(evaluate(&p,&p,src,&a,&b,dz));
    p.role=PREVIEW;p.explicit_preview=1;CHECK(!evaluate(&p,&p,src,&a,&b,dz));
    saved=b;
    src[1][13].v[4]=NAN;CHECK(!evaluate(&p,&p,src,&a,&b,dz));CHECK(!memcmp(&saved,&b,sizeof b));
    CHECK(!make_pose(0,61,src[1]));CHECK(!evaluate(&p,&p,src,&a,&b,dz));CHECK(!memcmp(&saved,&b,sizeof b));
    printf("paired pose samples %d, 40 denied identity/temporal checks, source graph unchanged\n",valid);
    return 0;
}

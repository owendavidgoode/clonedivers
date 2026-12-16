#include "compact_math.c"
#include <stdio.h>
static unsigned checks;
#define CHECK(x) do { checks++; if(!(x)) {fprintf(stderr,"arm crouch line %d: %s\n",__LINE__,#x);return 1;} } while(0)
static void rotate(cm_render48 *p,int node,double angle) {
 double c=cos(angle),s=sin(angle),r[9]={1,0,0,0,c,-s,0,s,c},a[9],b[9];
 linear(&cm_native_rest[node],a); multiply(r,a,b);
 for(int i=0;i<3;i++) for(int j=0;j<3;j++) p[node].v[i*4+j]=(float)b[i*3+j];
}
int main(void) {
 _mm_setcsr(0x1f80);
 static cm_workspace baseline,exp,full;
 cm_rig r,b;
 const double id[9]={1,0,0,0,1,0,0,0,1};
 CHECK(cm_prepare(&b,id,1,CM_NECK_AND_ARM_SHOULDER_HINGE)==CM_OK);
 CHECK(cm_prepare(&r,id,1,CM_EXPERIMENTAL_ARM_CROUCH)==CM_OK);
 cm_mat4 h; identity(&h);
 cm_render48 parent[107],a[65],x[65],graph[128]={0},one[128],split_out[128];
 for(int i=0;i<107;i++) for(int j=0;j<12;j++) parent[i].v[j]=(float)cm_native_rest[i].v[j];
 for(int i=0;i<128;i++) graph[i].v[0]=graph[i].v[5]=graph[i].v[10]=1;
 rotate(parent,44,1.2); rotate(parent,67,-1.2);
 for(int test=0;test<4;test++) {
  double bend=test==2?0.56:1.;
  if(test) {rotate(parent,10,bend);rotate(parent,12,-bend);}
  if(test>=2) {rotate(parent,16,bend);rotate(parent,17,-bend);}
  CHECK(cm_solve_parent(&b,parent,107,&h,&baseline,a)==CM_OK);
  CHECK(cm_solve_parent(&r,parent,107,&h,&exp,x)==CM_OK);
  if(test<2) CHECK(!memcmp(a,x,sizeof x));
  double drop=baseline.world[1].v[11]-exp.world[1].v[11];
  CHECK(drop>=0 && drop<=0.04000001);
  if(test>=2) {
   CHECK(drop>0 && (test==2?drop<0.04:drop>0.03999));
   CHECK(!memcmp(a,x,48) && !memcmp(a+62,x+62,3*48));
   for(int arm=15;arm<=33;arm+=18) {
    double angle=atan2(exp.world[arm].v[9],exp.world[arm].v[5]);
    double before=atan2(baseline.world[arm].v[9],baseline.world[arm].v[5]);
    CHECK(fabs(angle-before)>0.001 && fabs(angle-before)<=0.120001);
    for(int k=3;k<12;k+=4) CHECK(fabs(exp.world[arm].v[k]-baseline.world[arm].v[k]+(k==11?drop:0))<1e-7);
   }
  }
  for(int i=0;i<65;i++) {
   CHECK(rigid(&exp.world[i],2e-6)==CM_OK);
   if(i>1) for(int j=3;j<12;j+=4) CHECK(exp.local[i].v[j]==r.local[i].v[j]);
  }
  for(unsigned g=0;g<7;g++) {
   const cm_garment *gm=cm_garment_at(g);
   cm_frame fr={parent,107,graph,gm->count,g,0,&h,&h,1};
   CHECK(cm_evaluate(&r,&fr,&full,one,128)==CM_OK);
   CHECK(cm_apply_garment(&r,g,0,graph,gm->count,&h,x,&exp,split_out,128)==CM_OK);
   CHECK(!memcmp(one,split_out,gm->count*48));
  }
  printf("pose=%d drop=%.8f\n",test,drop);
 }
 exp.world[53].v[11]=NAN;
 CHECK(arm_crouch(&r,&exp)==CM_NONFINITE);
 memcpy(a,x,sizeof a); parent[10].v[2]=NAN;
 CHECK(cm_solve_parent(&r,parent,107,&h,&exp,x)==CM_NONFINITE && !memcmp(a,x,sizeof x));
 printf("PASS %u arm/crouch assertions\n",checks);
 return 0;
}

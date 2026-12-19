/* Separate process: shared real production picker, isolated fixture state. */
#define main ChaosBaselineMain
#include "chaos_test.c"
#undef main

static unsigned RocketDraws(int faction,int diff,int intensity,unsigned seed,int mode) {
    memset(g_rosters,0,sizeof g_rosters);g_owned_alias.enabled=0;g_normal_population_dispatch=0;
    g_host_opts=cd_host_options_defaults();g_host_opts.chaos_intensity=intensity;
    for(int f=0;f<3;++f)for(int r=0;r<12;++r){
        g_rosters[f][r].valid=1;g_rosters[f][r].entity_hash=r==2?0x2A12104F2853AE16ULL:(uint64_t)(100+r);
        float w=(mode==3||(mode==2&&r==2))?0.f:1.f;
        for(int k=0;k<10;++k)memcpy(g_rosters[f][r].row_bytes+0x30u+k*4u,&w,4);
    }
    if(mode==1)g_rosters[faction][2].valid=0;
    g_prng_state=seed;unsigned rockets=0;unsigned seen=0;
    for(int n=0;n<12000;++n){uint32_t roles[6]={0};int rows[6]={-1,-1,-1,-1,-1,-1};unsigned heavy=0;
        int picked=PickRoleArrayAndRowsEx(faction,diff,6,roles,rows,1);
        CHECK(picked==(mode!=3));
        if (!picked) {
            for (int k=0;k<6;++k) CHECK(rows[k]==-1 && roles[k]==0);
            continue;
        }
        for(int k=0;k<6;++k){CHECK(rows[k]>=0&&rows[k]<12);if(rows[k]>=6)++heavy;if(rows[k]==2)++rockets;seen|=1u<<rows[k];}
        CHECK(heavy<=1);
    }
    if(!mode)CHECK((seen&0xfffu)==0xfffu);
    return rockets;
}
static void TestRocketsCandidate(void){
    unsigned baseline=RocketDraws(CHAOS_BOTS,11,CD_CHAOS_STANDARD,17,0);
    unsigned boosted=RocketDraws(CHAOS_BOTS,11,CD_CHAOS_CLONE_WARS,17,0);
    printf("actual-picker baseline=%u boosted=%u draws=72000\n",baseline,boosted);
    CHECK(boosted>baseline*14u/10u && boosted<baseline*23u/10u);
    CHECK(RocketDraws(CHAOS_BOTS,12,CD_CHAOS_ULTRAKILL,17,0)==boosted);
    CHECK(RocketDraws(CHAOS_BOTS,10,CD_CHAOS_CLONE_WARS,17,0)==RocketDraws(CHAOS_BOTS,10,CD_CHAOS_STANDARD,17,0));
    CHECK(RocketDraws(CHAOS_SQUIDS,11,CD_CHAOS_CLONE_WARS,17,0)==RocketDraws(CHAOS_SQUIDS,11,CD_CHAOS_STANDARD,17,0));
    CHECK(RocketDraws(CHAOS_BUGS,12,CD_CHAOS_CLONE_WARS,17,0)==RocketDraws(CHAOS_BUGS,12,CD_CHAOS_STANDARD,17,0));
    CHECK(RocketDraws(CHAOS_BOTS,11,CD_CHAOS_CLONE_WARS,17,1)==0);
    CHECK(RocketDraws(CHAOS_BOTS,11,CD_CHAOS_CLONE_WARS,17,2)==0);
    CHECK(RocketDraws(CHAOS_BOTS,11,CD_CHAOS_CLONE_WARS,17,3)==RocketDraws(CHAOS_BOTS,11,CD_CHAOS_STANDARD,17,3));
    printf("PASS %u actual rocket-picker checks\n",checks);
}

int main(void) {
    HfApi weight_api={.read=MockRead,.module_base=MockModuleBase};
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT,5u);
    hf=&weight_api;
     TestRocketsCandidate(); return 0; }

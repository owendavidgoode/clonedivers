#define main InheritedMain
#include "chaos_test.c"
#undef main
struct Stats {unsigned voteless,overseer,heavy,seen,hash;};
static struct Stats Draw(int faction,int diff,int intensity,unsigned seed,int mode,int allow){
 memset(g_rosters,0,sizeof g_rosters);g_owned_alias.enabled=0;g_normal_population_dispatch=0;g_host_opts=cd_host_options_defaults();g_host_opts.chaos_intensity=intensity;
 const uint64_t resources[3]={0x78E1497571012C47ULL,0x0ADC9F9173AD8E1DULL,0x44458A2C52B002FBULL};
 for(int f=0;f<3;++f)for(int r=0;r<12;++r){g_rosters[f][r].valid=!(mode==1&&r<3);g_rosters[f][r].entity_hash=(r<3&&mode!=4)?resources[r]:100u+(unsigned)r;
 float w=(mode==3||(mode==2&&r<3))?0.f:1.f;for(int k=0;k<10;++k)memcpy(g_rosters[f][r].row_bytes+0x30u+k*4u,&w,4);}
 struct Stats s={0};s.hash=2166136261u;g_prng_state=seed;
 for(int n=0;n<6000;++n){uint32_t roles[6]={0};int rows[6]={-1,-1,-1,-1,-1,-1};unsigned heavy=0;
        int picked=PickRoleArrayAndRowsEx(faction,diff,6,roles,rows,allow);
        CHECK(picked==(mode!=3));
        if (!picked) {
            for (int k=0;k<6;++k) CHECK(rows[k]==-1 && roles[k]==0);
            continue;
        }
 for(int k=0;k<6;++k){CHECK(rows[k]>=0&&rows[k]<12);unsigned r=(unsigned)rows[k];s.voteless+=r<3;s.overseer+=r>=3&&r<6;s.heavy+=r>=6;heavy+=r>=6;s.seen|=1u<<r;s.hash=(s.hash^r)*16777619u;}CHECK(heavy<=1);if(!allow||diff<7)CHECK(!heavy);}
 return s;
}
int main(void) {
    HfApi weight_api={.read=MockRead,.module_base=MockModuleBase};
    InitMockGameArenas(CHAOS_NATIVE_BUGS_BIT,5u);
    hf=&weight_api;

 struct Stats base=Draw(1,11,CD_CHAOS_STANDARD,17,0,1),boost=Draw(1,11,CD_CHAOS_CLONE_WARS,17,0,1);
 printf("VOTELESS baseline=%u overseer=%u heavy=%u; boosted=%u overseer=%u heavy=%u; draws36000\n",base.voteless,base.overseer,base.heavy,boost.voteless,boost.overseer,boost.heavy);
 CHECK(boost.voteless>base.voteless*12u/10u && boost.overseer<base.overseer*85u/100u);CHECK(boost.seen==0xfffu&&base.seen==0xfffu);
 CHECK(Draw(1,12,CD_CHAOS_ULTRAKILL,17,0,1).hash==boost.hash);
 for(int diff=1;diff<=10;++diff)CHECK(Draw(1,diff,CD_CHAOS_CLONE_WARS,19,0,1).hash==Draw(1,diff,CD_CHAOS_STANDARD,19,0,1).hash);
 for(int f=0;f<3;f+=2)CHECK(Draw(f,12,CD_CHAOS_CLONE_WARS,19,0,1).hash==Draw(f,12,CD_CHAOS_STANDARD,19,0,1).hash);
 CHECK(!Draw(1,11,CD_CHAOS_CLONE_WARS,17,1,1).voteless);CHECK(!Draw(1,11,CD_CHAOS_CLONE_WARS,17,2,1).voteless);
 for(int mode=3;mode<=4;++mode)CHECK(Draw(1,11,CD_CHAOS_CLONE_WARS,17,mode,1).hash==Draw(1,11,CD_CHAOS_STANDARD,17,mode,1).hash);
 CHECK(Draw(1,11,CD_CHAOS_CLONE_WARS,17,0,0).seen==0x3fu);
 printf("PASS %u Voteless actual picker checks\n",checks);return 0;
}

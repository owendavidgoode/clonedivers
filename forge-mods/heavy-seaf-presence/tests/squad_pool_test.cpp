// Drive the actual roster publisher with a single stock entry and no other mod.
#include "../src/seaf_squads/squad_pool.cpp"
#include <cstdio>
static unsigned checks, writes;
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr, "pool line %d: %s\n", __LINE__, #c); return 1; } } while (0)
static unsigned char director[0x52000];
static uintptr_t ai = (uintptr_t)director;
// The health component the census and the maintenance read: id -> index map at +4144, descriptor pointers at
// [+4168], 440-byte rows at [+4184] with the hit points at +20.
static unsigned char health[8192];
static uintptr_t hp = (uintptr_t)health;
static void log_stub(HfMod*,const char*,...) {}
static int read_stub(uintptr_t at,void *out,size_t n) {
    if (at == seaf::game + seaf::DIRECTOR_RVA && n == sizeof ai) memcpy(out,&ai,n);
    else if (at == seaf::game + 53634696 && n == sizeof hp) memcpy(out,&hp,n);
    else if (n <= sizeof director && at-ai <= sizeof director-n) memcpy(out,(void*)at,n);
    else if (n <= sizeof health && at-hp <= sizeof health-n) memcpy(out,(void*)at,n);
    else return 1;
    return 0;
}
// One soldier per index: his id in the map, his descriptor, his hit points. Everything lives inside `health`.
static void soldier(unsigned index,unsigned id,int points) {
    const uintptr_t map=hp+5000, list=hp+5100, table=hp+6000;
    const unsigned cap=2, empty=~0u, mult=1;
    if (!index) memset(health+5000,0xff,16);
    memcpy(health+4144,&map,8); memcpy(health+4152,&cap,4); memcpy(health+4156,&empty,4); memcpy(health+4160,&mult,4);
    memcpy(health+4168,&list,8); memcpy(health+4184,&table,8);
    memcpy(health+5000+8*index,&id,4); memcpy(health+5004+8*index,&index,4);
    seaf::Descriptor row{}; row.id=id;
    const uintptr_t at=hp+5200+32*index;
    memcpy((void*)at,&row,sizeof row); memcpy(health+5100+8*index,&at,8);
    memcpy(health+6000+index*440+20,&points,4);
}
static int write_stub(uintptr_t at,const void *p,size_t n) {
    if (n > sizeof director || at-ai > sizeof director-n) return 1;
    memcpy((void*)at,p,n); ++writes; return 0;
}
static unsigned role;
int main() {
    using namespace seaf;
    HfApi hf{};
    hf.read=read_stub; hf.write=write_stub; hf.log=log_stub;
    hf.session=[](HfMod*,HfSession* session){session->role=role;};
    api=&hf; mod=(HfMod*)&hf; game=0x10000000;
    unsigned one=1;
    memcpy(director+TAG_COUNT_RVA,&one,4); memcpy(director+TAG_LIST_RVA,&SEAF_TAG,4);
    memcpy(director+ROSTER_COUNT_RVA,&one,4);
    auto base=director+ROSTER_RVA;
    memcpy(base+0x60,&one,4); base[0xa8]=123;
    mission_at=GetTickCount64()-2000;
    role=HF_SESSION_JOINER; PoolStep(true); CHECK(!writes);
    role=HF_SESSION_HOST; PoolStep(false); CHECK(!writes);
    PoolStep(true); CHECK(writes==4 && pool.done);
    Director d{}; CHECK(read_director(d) && d.count==4 && d.tag);
    for(int i=0;i<3;++i) {
        auto entry=base+(i+1)*ENTRY_SIZE;
        unsigned rows=0, roles[6];
        CHECK(entry_rows(entry,&rows) && entry[0xa8]==123);
        entry_roles(entry,rows,roles); CHECK(identify(roles)==i);
        for(int j=0;j<6;++j) CHECK(roles[j]==squads[i].roster[j].role);
    }
    pool={}; PoolStep(true); CHECK(pool.done && writes==4);
    tracked.push_back({{},2,42,nullptr,0});
    CHECK(heavy_pool_role(42)==2 && !heavy_pool_role(43));
    pool_retired=true; CHECK(!heavy_pool_role(42));
    // rev2 P1-3: a Tank Hunter squad's native MG-43 gunner is forgotten when he dies, so the squad's role cannot
    // pass to whoever gets his entity id next and the list cannot fill with the dead.
    pool_retired=false; tracked.clear();
    Soldier gunner{}; gunner.weapon=0x587878FB76F4B9B1ull;
    soldier(0,42,100); soldier(1,43,100);       // even ids land on map slot 0, odd ones on slot 1
    tracked.push_back({gunner,2,42,nullptr,0}); tracked.push_back({gunner,2,43,nullptr,0}); live=2;
    CHECK(alive(42) && alive(43));
    for(int i=0;i<8;++i) MaintainTracked(.016f); // sliced: every entry is visited once in four frames
    CHECK(tracked.size()==2 && live==2 && heavy_pool_role(42)==2 && heavy_pool_role(43)==2);
    soldier(1,43,0);                            // killed: his health row stays, at zero
    for(int i=0;i<8;++i) MaintainTracked(.016f);
    CHECK(tracked.size()==1 && live==1 && heavy_pool_role(42)==2 && !heavy_pool_role(43));
    soldier(0,44,100);                          // removed: his row is another entity's now
    MaintainTracked(.25f);
    CHECK(tracked.empty() && !live && !heavy_pool_role(42) && !heavy_pool_role(44));
    // a list filled to its limit of 96 with dead gunners empties, so later squads are tracked again
    soldier(0,42,0);
    for(unsigned i=0;i<max_live;++i) tracked.push_back({gunner,2,42,nullptr,0});
    live=max_live;
    for(int i=0;i<8;++i) MaintainTracked(.016f);
    CHECK(tracked.empty() && !live);
    printf("PASS %u bundled roster checks\n",checks);
}

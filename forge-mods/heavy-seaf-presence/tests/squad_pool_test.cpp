// Drive the actual roster publisher with a single stock entry and no other mod.
#include "../src/seaf_squads/squad_pool.cpp"
#include <cstdio>
static unsigned checks, writes;
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr, "pool line %d: %s\n", __LINE__, #c); return 1; } } while (0)
static unsigned char director[0x52000];
static uintptr_t ai = (uintptr_t)director;
static void log_stub(HfMod*,const char*,...) {}
static int read_stub(uintptr_t at,void *out,size_t n) {
    if (at == seaf::game + seaf::DIRECTOR_RVA && n == sizeof ai) memcpy(out,&ai,n);
    else if (n <= sizeof director && at-ai <= sizeof director-n) memcpy(out,(void*)at,n);
    else return 1;
    return 0;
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
    printf("PASS %u bundled roster checks\n",checks);
}

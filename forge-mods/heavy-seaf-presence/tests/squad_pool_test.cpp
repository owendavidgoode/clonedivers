// Drive the actual roster publisher with a single stock entry and no other mod.
#include "../src/seaf_squads/squad_pool.cpp"
#include "../src/seaf_squads/delivery.h"
#include <cstdio>
static unsigned checks, writes, interrupt_roster, role, template_reads;
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr, "pool line %d: %s\n", __LINE__, #c); return 1; } } while (0)
static unsigned char director[0x52000];
static uintptr_t ai = (uintptr_t)director;
// The health component the census and the maintenance read: id -> index map at +4144, descriptor pointers at
// [+4168], 440-byte rows at [+4184] with the hit points at +20.
static unsigned char health[8192];
static uintptr_t hp = (uintptr_t)health;
static unsigned fault, reads;
static unsigned char entities[0xF33000];
static uintptr_t em = (uintptr_t)entities;
static void log_stub(HfMod*,const char*,...) {}
static int read_stub(uintptr_t at,void *out,size_t n) {
    if (at == ai + seaf::ROSTER_RVA && n == seaf::ENTRY_SIZE) {
        ++template_reads;
        if (interrupt_roster == 1) role = HF_SESSION_JOINER;
        if (interrupt_roster == 2) {
            uint32_t full = seaf::MAX_ENTRIES;
            memcpy(director + seaf::ROSTER_COUNT_RVA, &full, sizeof full);
        }
    }
    if (interrupt_roster == 3 && at == ai + seaf::ROSTER_RVA + 3 * seaf::ENTRY_SIZE)
        seaf::heavy_squad_pool_exit();
    if (at == seaf::game + CD_EM_SITE_REC8_RVA) return 1; // default layout
    if (++reads == fault) { memset(out,0xAB,n/2); return 1; }
    if (at == seaf::game + 0x346BF98 && n == sizeof em) { memcpy(out,&em,n); return 0; }
    if (n <= sizeof entities && at-em <= sizeof entities-n) { memcpy(out,(void*)at,n); return 0; }
    if (at == seaf::game + seaf::DIRECTOR_RVA && n == sizeof ai) memcpy(out,&ai,n);
    else if (at == seaf::game + 53634696 && n == sizeof hp) memcpy(out,&hp,n);
    else if (n <= sizeof director && at-ai <= sizeof director-n) {
        memcpy(out,(void*)at,n);
        // Replace a row after the scan or during the last append readback.
        if (interrupt_roster == 4 && at == ai + seaf::ROSTER_RVA + seaf::ENTRY_SIZE && !writes)
            director[seaf::ROSTER_RVA + seaf::ENTRY_SIZE + 0xa8] = 77;
        if (interrupt_roster == 5 && writes == 3 && at == ai + seaf::ROSTER_RVA + 4 * seaf::ENTRY_SIZE)
            director[seaf::ROSTER_RVA + 0xa8] = 78;
    }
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
static bool refuse_write;
static int write_stub(uintptr_t at,const void *p,size_t n) {
    if (refuse_write) return 1;
    if (n > sizeof director || at-ai > sizeof director-n) return 1;
    memcpy((void*)at,p,n); ++writes; return 0;
}
extern "C" int heavy_seaf_squads_init(const HfApi*, HfMod*);
extern "C" void heavy_squad_pool_reset_assets(void);
static int verify_pool_registration(HfApi& hf) {
    using namespace seaf;
    static unsigned subscriptions, accepted, game_reads, ready_events;
    hf.size=sizeof hf; hf.version=20;
    hf.build_id=[] { return "25480438"; };
    hf.module_base=[](const char*,size_t*) { return game; };
    hf.resource_hash=[](const char*) -> uint64_t { return 1; };
    hf.load_package=[](HfMod*,uint64_t) { return 0; };
    hf.read_code=[](uintptr_t at,void* out,size_t n) {
        for (const auto& pin : seaf_pins) if (at==game+pin.rva && n==strlen(pin.hex)/2) {
            for (size_t i=0;i<n;++i) sscanf(pin.hex+i*2,"%2hhx",(unsigned char*)out+i);
            return 0;
        }
        return 1;
    };
    hf.game_state=[](HfMod*) -> uint32_t { ++game_reads; return HF_STATE_MISSION; };
    hf.on=[](HfMod*,HfEvent,HfEventCallback,void*) {
        ++ready_events;
        tm_tick_hub_get()->run(mod,.016f,nullptr);
        return accepted ? 0 : 1;
    };
    hf.on_game_thread=[](HfMod*,HfTickCallback,void*) { return 0; };
    hf.subscribe=[](HfMod*,uint32_t kind,HfListener fn,void*,int32_t) {
        ++subscriptions;
        // The hub can run before subscribe has returned success.
        tm_tick_hub_get()->run(mod,.016f,nullptr);
        return int(accepted && kind==HF_ON_SPAWN && fn==OnSpawn);
    };
    role=HF_SESSION_HOST;
    uint32_t one=1;
    memcpy(director+ROSTER_COUNT_RVA,&one,4);
    writes=0;
    CHECK(heavy_seaf_squads_init(&hf,mod)==1 && !ready_events);
    CHECK(heavy_squad_pool_init(&hf,mod)==1 && !subscriptions);
    CHECK(!strcmp(tm_tick_role(),"waiting"));
    hf.on_game_thread=[](HfMod*,HfTickCallback,void*) { return 1; };
    CHECK(tm_tick_join(&hf,mod,[](HfMod*,float,void*){},nullptr,"later owner")==1);
    const auto* hub=tm_tick_hub_get();
    HeavyEquipBeginFrame();
    CHECK(HeavyEquipConsumeOne());
    hub->run(mod,.016f,nullptr);
    mission_at=GetTickCount64()-2000;
    hub->run(mod,.016f,nullptr);
    CHECK(!game_reads && !writes && !HeavyEquipConsumeOne()); // no second budget reset
    CHECK(heavy_seaf_squads_init(&hf,mod)==1 && ready_events==1);
    hub->run(mod,.016f,nullptr);
    CHECK(!game_reads && !writes && !HeavyEquipConsumeOne());
    CHECK(heavy_squad_pool_init(&hf,mod)==1 && subscriptions==1);
    hub->run(mod,.016f,nullptr);
    Tick(mod,.016f,nullptr); // already captured callback must also be inert
    CHECK(!game_reads && !writes);
    accepted=1;
    CHECK(!heavy_squad_pool_init(&hf,mod) && !game_reads);
    CHECK(!heavy_squad_pool_init(&hf,mod) && subscriptions==2);
    hub->run(mod,.016f,nullptr);
    mission_at=GetTickCount64()-2000;
    hub->run(mod,.016f,nullptr);
    Director active{};
    CHECK(writes==4 && read_director(active) && active.count==4 && pool.done);
    CHECK(!heavy_seaf_squads_init(&hf,mod) && !heavy_seaf_squads_init(&hf,mod) && ready_events==2);
    hub->run(mod,.016f,nullptr);
    CHECK(writes==4 && HeavyEquipConsumeOne() && !HeavyEquipConsumeOne());
    return 0;
}
int main() {
    using namespace seaf;
    const float pad[] = {-97.25f, 145.5f, -12.75f};
    float last[2]{}, min_distance=400, max_distance=0;
    unsigned sectors=0;
    for (int i=0; i<64; ++i) {
        Delivery d(pad, i%2 ? stealth_loadouts : nullptr);
        float m[16];
        memcpy(m, d.creation+8, sizeof m);
        const float* destination;
        memcpy(&destination, d.context+0x600, sizeof destination);
        CHECK(destination==d.target && !memcmp(destination,pad,12) && !memcmp(d.context+0x610,pad,12));
        CHECK(m[2]==0 && m[3]==0 && m[6]==0 && m[7]==0 && m[8]==0 && m[9]==0 && m[10]==1 && m[11]==0 && m[15]==1);
        CHECK(fabsf(m[0]*m[5]-m[1]*m[4]-1)<1e-5f && m[0]==m[5] && m[1]==-m[4]);
        const float dx=pad[0]-m[12],dy=pad[1]-m[13],dz=m[14]-pad[2];
        const float distance=sqrtf(dx*dx+dy*dy);
        CHECK(distance>=329.99f && distance<=390.01f && dz>=58 && dz<=72 && dz/distance>.17f && dz/distance<.20f);
        CHECK(fabsf(m[4]-dx/distance)<1e-5f && fabsf(m[5]-dy/distance)<1e-5f);
        CHECK(!i || last[0]*m[4]+last[1]*m[5]<-.7f);
        last[0]=m[4]; last[1]=m[5];
        min_distance=fminf(distance,min_distance);
        max_distance=fmaxf(distance,max_distance);
        sectors |= 1u << ((unsigned)((atan2f(m[5],m[4])+3.1415927f)/.78539816f) % 8);
    }
    CHECK(sectors==255 && max_distance-min_distance>54);
    float invalid[3]={0,NAN,0}, transform[16]{};
    CHECK(!next_approach(invalid,transform));
    invalid[1]=99000;
    CHECK(!next_approach(invalid,transform));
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
    hf.game_state=[](HfMod*) -> uint32_t { return HF_STATE_MISSION; };
    for (interrupt_roster=1; interrupt_roster<=3; ++interrupt_roster) {
        PoolStep(true);
        unsigned count;
        memcpy(&count,director+ROSTER_COUNT_RVA,sizeof count);
        CHECK(!pool.done && writes==(interrupt_roster==3 ? 3u : 0u));
        CHECK(count==(interrupt_roster==2 ? MAX_ENTRIES : one));
        memcpy(director+ROSTER_COUNT_RVA,&one,sizeof one);
        role=HF_SESSION_HOST;
        ResetMission(true, true);
        mission_at=GetTickCount64()-2000;
        writes=0;
    }
    for (interrupt_roster=4; interrupt_roster<=5; ++interrupt_roster) {
        uint32_t count=2;
        memcpy(director+ROSTER_COUNT_RVA,&count,sizeof count);
        memcpy(base+ENTRY_SIZE,base,ENTRY_SIZE);
        template_reads=0;
        PoolStep(true);
        CHECK(template_reads==1);
        memcpy(&count,director+ROSTER_COUNT_RVA,sizeof count);
        CHECK(count==2 && !pool.done && writes==(interrupt_roster==4 ? 0u : 3u));
        CHECK(interrupt_roster==4 ? base[ENTRY_SIZE+0xa8]==77 : base[0xa8]==78);
        base[0xa8]=123;
        pool={};
        writes=0;
    }
    interrupt_roster=0;
    for (unsigned i=1; i<MAX_ENTRIES; ++i) memcpy(base+i*ENTRY_SIZE,base,ENTRY_SIZE);
    uint32_t almost_full=MAX_ENTRIES-3;
    memcpy(director+ROSTER_COUNT_RVA,&almost_full,sizeof almost_full);
    PoolStep(true);
    Director filled{};
    CHECK(pool.done && writes==4 && read_director(filled) && filled.count==MAX_ENTRIES);
    writes=0;
    pool={};
    for (unsigned i=almost_full; i<MAX_ENTRIES; ++i) memcpy(base+i*ENTRY_SIZE,base,ENTRY_SIZE);
    for (uint32_t n : {MAX_ENTRIES, MAX_ENTRIES + 1u}) {
        memcpy(director+ROSTER_COUNT_RVA,&n,sizeof n);
        Director current{};
        CHECK(read_director(current)==(n==MAX_ENTRIES));
        PoolStep(true);
        CHECK(!writes && !pool.done);
        pool={};
    }
    memcpy(director+ROSTER_COUNT_RVA,&one,sizeof one);
    refuse_write=true;
    PoolStep(true); CHECK(pool.decided && pool.refused && !pool.done && !writes);
    pool.last=0; refuse_write=false;
    PoolStep(true); CHECK(pool.tries==1 && !writes);
    pool={};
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
    memcpy(entities+15838896,health+4144,20);
    seaf::Descriptor identities[2]={{1,42,142,242,1},{1,43,143,243,1}};
    memcpy(entities+CD_EM_DEFAULT_OFFSET,identities,sizeof identities);
    gunner.identity=identities[0];
    tracked.push_back({gunner,2,42,nullptr,0}); tracked.push_back({gunner,2,43,nullptr,0}); live=2;
    tracked.back().soldier.identity=identities[1];
    CHECK(alive(42) && alive(43));
    for(int i=0;i<8;++i) MaintainTracked(.016f); // sliced: every entry is visited once in four frames
    CHECK(tracked.size()==2 && live==2 && heavy_pool_role(42)==2 && heavy_pool_role(43)==2);
    reads=0; CHECK(presence(identities[0])==Presence::alive);
    unsigned steps=reads;
    for (unsigned i=1;i<=steps;i++) {
        reads=0; fault=i;
        MaintainTracked(.25f);
        CHECK(tracked.size()==2 && live==2 && !heavy_pool_role(42));
        fault=0; MaintainTracked(.25f);
        CHECK(heavy_pool_role(42)==2 && heavy_pool_role(43)==2);
    }
    census_add(42);
    auto now=GetTickCount64()+6000;
    reads=0; fault=1;
    CHECK(census_update(now)==1);
    fault=0; CHECK(census_update(now+2100)==1);
    for (unsigned i=1; i<=max_read_failures; ++i) {
        reads=0; fault=1;
        CHECK(census_update(now+2100*(i+1))==(i<max_read_failures ? 1 : 0));
    }
    fault=0;
    CHECK(census.empty());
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
    // Same numeric entity and positive HP, different network lifetime.
    soldier(0,42,100);
    ++identities[0].network;
    memcpy(entities+CD_EM_DEFAULT_OFFSET,identities,sizeof identities);
    tracked.push_back({gunner,2,42,nullptr,0}); live=1;
    MaintainTracked(.25f);
    CHECK(tracked.empty() && !live && !heavy_pool_role(42));
    // A transient inventory read keeps the non-gunner role. Persistent failures expire it.
    gunner.weapon=1;
    tracked.push_back({gunner,2,42,nullptr,0}); live=1;
    for (unsigned i=1; i<=max_read_failures; ++i) {
        reads=0; fault=1; MaintainTracked(.25f);
        CHECK(heavy_pool_role(42)==(i<max_read_failures ? 2 : 0));
    }
    CHECK(tracked.empty() && !live);
    if (verify_pool_registration(hf)) return 1;
    seaf::assets_ready = true;
    seaf::assets_elapsed = 12.0f;
    seaf::assets_wait = 0.5f;
    heavy_squad_pool_reset_assets();
    CHECK(!seaf::assets_ready && seaf::assets_elapsed == 0.0f && seaf::assets_wait == 0.0f);
    printf("PASS %u bundled roster checks\n",checks);
}

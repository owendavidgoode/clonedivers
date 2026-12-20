#include "steer/core.h"
#include "seaf_squads/flight.h"
#include "clonedivers_em_layout.h"
#include <cstdlib>
#include <initializer_list>
#include <memory>
#include <string>
using namespace steer;
using namespace steer::layout;
static Engine engine;
static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"steer line %d: %s\n",__LINE__,#x); exit(1); } } while(0)

// Synthetic game with real RVAs, compact component arrays and a negative EM displacement.
static uint8_t arena[56000000];
static uintptr_t base = (uintptr_t)arena;
static unsigned readIndex, failAt;
static bool valid(uintptr_t at, size_t n) { return n <= sizeof arena && at-base <= sizeof arena-n; }
static bool rd(uintptr_t at, void* out, size_t n) {
    if (!valid(at,n)) return false;
    if (++readIndex==failAt) { memcpy(out,(void*)at,n/2); return false; }
    memcpy(out,(void*)at,n); return true;
}
static bool wr(uintptr_t at, const void* p, size_t n) {
    if (!valid(at,n)) return false;
    memcpy((void*)at,p,n); return true;
}
template<class T> static void put(uintptr_t at,T v) { if (!wr(at,&v,sizeof v)) abort(); }
static void map(uintptr_t at, uintptr_t slots, uint32_t key, uint32_t value=0) {
    put(at,slots); put(at+8,1u); put(at+12,~0u); put(at+16,1u);
    put(slots,key); put(slots+4,value);
}
// ---- A whole synthetic mission, built from nothing for each case: the player slots, one SEAF soldier with every
// record update() reads, and the enemies he lists. Each case runs its own Engine.
static std::vector<std::string> lines;
static int role_now;
static unsigned said(const char* word) {
    unsigned n=0;
    for (const auto& line : lines) n += line.find(word)!=std::string::npos;
    return n;
}
struct Table {
    uintptr_t slots; uint32_t cap;
    Table(uintptr_t at, uintptr_t slots, uint32_t cap) : slots(slots), cap(cap) {
        put(at,slots); put(at+8,cap); put(at+12,~0u); put(at+16,1u);
        for (uint32_t i=0;i<cap;i++) put(slots+8*i,~0ull);
    }
    void add(uint32_t key, uint32_t value) {
        uint32_t j=key&(cap-1);
        while (le32((uint8_t*)slots,8*j)!=~0u) j=(j+1)&(cap-1);
        put(slots+8*j,key); put(slots+8*j+4,value);
    }
};
struct Enemy { uint32_t id; uint64_t kind; float x,y; };
struct Diver { uint32_t slot; bool local; float x,y; };
constexpr uint64_t rifleman=0x75f7e96af7dcd303ull, specialist=0xbfb5c88d557595d8ull, light=1;
constexpr uint64_t hulk=0x96ba14c9ebb49ce1ull, factory_strider=0x30f2dee2333f227aull, harvester=0xd63fcbff0851b7afull,
    behemoth=0xfd5247653c897803ull;
struct World {
    std::unique_ptr<Engine> e=std::make_unique<Engine>();
    uintptr_t next=base+1000000, objects=0, vt=0, first=0;
    uint32_t nenemies=0;
    uintptr_t grab(size_t n) { uintptr_t at=next; next+=(n+15)&~(size_t)15; if (next>base+20000000) abort(); return at; }
    void unit(uint32_t id, float x, float y) {
        uintptr_t obj=grab(144), pose=grab(64);
        put(objects+8*(uintptr_t)id,obj); put(obj,vt); put(obj+un_id,id); put(obj+un_pose,pose);
        put(pose+48,x); put(pose+52,y); put(pose+56,0.f);
    }
    uint32_t mask(uint32_t id) const {
        for (uint32_t i=0;i<nenemies;i++) if (le32((uint8_t*)first,80*i)==id) return le32((uint8_t*)first,80*i+76);
        abort();
    }
    // field136: the u32 after the player count, which is not a slot count. eat: the EAT-17 is in the soldier's hands.
    World(std::initializer_list<Diver> divers, uint32_t field136, uint64_t soldier, int role, bool eat,
          std::initializer_list<Enemy> enemies, uint32_t target, bool smart=true) {
        memset(arena,0,sizeof arena);
        lines.clear();
        role_now=role;
        const uint8_t r8[]={0x48,0x8D,0x80,0,0xc0,0xff,0xff}, r1[]={0x49,0x8D,0x85,0,0,0xfe,0xff};
        const uint8_t c1[]={0x8b,0xd0,0xba,0,16,0,0}, c2[]={0xf3,0,0x3d,0,16,0,0};
        auto em=cd_em_decode_sites(r8,r1,c1,c2);
        e->start({rd,wr,[](const char* line){ lines.push_back(line); },[](uint32_t){ return role_now; },nullptr},
                 {base,base,em.records_offset,em.bounded_capacity,smart,true});
        const auto mode=grab(128), timer=grab(64);
        put(base+game_mode,mode); put(mode+8,1u); put(mode+64,1u);
        put(base+layout::clock,timer); put(timer+24,30000000ull);
        // units: 100+slot the Helldivers, 200 the soldier
        const auto reg=grab(256);
        objects=grab(8*512); vt=grab(512);
        put(base+exe_units,reg); put(reg+un_count,512u); put(reg+un_objects,objects); put(reg+un_generations,grab(512));
        put(vt+un_vslot,vt+256); put(vt+256,0xc360418d48ull);
        // the Helldivers: slot -> network id -> entity row -> unit
        const auto mgr=base+30000000, erows=e->entity_rows(mgr), pm=grab(2048);
        put(base+entities,mgr); put(base+players,pm); put(pm+132,(uint32_t)divers.size()); put(pm+136,field136);
        for (uint32_t slot=0;slot<4;slot++) put(pm+936+32*slot,0x7FFFu);
        Table net(mgr+em_network_map,grab(64),8);
        for (const auto& d : divers) {
            const auto row=erows+24*(uintptr_t)d.slot;
            put(pm+936+32*d.slot,88+d.slot); net.add(88+d.slot,d.slot);
            put(row,avatar_type); put(row+8,900+d.slot); put(row+12,100+d.slot); put(row+16,88+d.slot); put(row+20,d.local?1u:2u);
            unit(100+d.slot,d.x,d.y);
        }
        // the soldier (entity 42, AI 55) at the origin
        const auto row=grab(24), list=grab(8), tg=grab(1024), bh=grab(512), pc=grab(512), rec=grab(504), per=grab(5112);
        put(row,soldier); put(row+8,42u); put(row+12,200u); put(row+20,1u); put(list,row); unit(200,0,0);
        put(base+targeting,tg); put(base+behaviours,bh); put(base+perception,pc);
        put(tg+tg_counts,1u); put(tg+tg_live,1u); put(tg+tg_rows,list); put(tg+tg_states,grab(208));
        put(bh+bh_rows,list); put(bh+bh_records,rec); put(rec+bh_ai,55u); put(rec+bh_entity,42u); put(rec+bh_target,target);
        put(pc+pc_rows,list); put(pc+pc_records,per);
        Table(tg+tg_map,grab(8),1).add(42,0); Table(bh+bh_map,grab(8),1).add(42,0); Table(pc+pc_map,grab(8),1).add(42,0);
        if (eat) {
            const auto wl=grab(256), hands=grab(464), wm=grab(256), wrow=grab(24), wlist=grab(8);
            put(base+wielder,wl); put(wl+wl_rows,hands); put(hands,500u); Table(wl+wl_map,grab(8),1).add(42,0);
            put(base+weapons,wm); put(wm+wp_rows,wlist); put(wlist,wrow); put(wm+wp_records,grab(1008));
            put(wrow,eat_type); put(wrow+8,500u); put(wrow+12,300u); Table(wm+wp_map,grab(8),1).add(500,0);
        }
        // what he sees: every enemy alive, in sight, of a faction he fights
        const auto fc=grab(74000), refs=grab(8*16);
        put(base+factions,fc); put(fc+fc_rows,refs);
        Table known(fc+fc_map,grab(8*16),16);
        put(per,1u); put(per+8,1u); put(per+784,(uint32_t)enemies.size());
        first=per+792;
        for (const auto& x : enemies) {
            const auto at=first+80*(uintptr_t)nenemies, erow=grab(24);
            put(at,x.id); put(at+4,x.x); put(at+8,x.y); put(at+48,1u); put(at+68,1.f); put(at+72,1u); put(at+76,2u);
            put(erow,x.kind); put(erow+8,x.id); put(refs+8*(uintptr_t)nenemies,erow);
            known.add(x.id,nenemies++);
        }
    }
};
// rev2 P1-2: a Helldiver in any of the four slots is a body, whatever the u32 at PlayerManager+136 holds.
static void coop() {
    const std::initializer_list<Enemy> behind={{101,light,16,0},{102,light,0,16},{103,light,-16,0},{104,light,0,-16}};
    for (uint32_t local=0;local<4;local++) for (uint32_t field136=0;field136<2;field136++) {
        World w({{0,local==0,8,0},{1,local==1,0,8},{2,local==2,-8,0},{3,local==3,0,-8}},field136,rifleman,0,false,behind,101);
        auto& e=*w.e;
        e.update(5,true);
        CHECK(e.any_live() && e.me.ok && e.me.unit==100+local && e.nmates==3 && e.people.size()==4);
        // each enemy stands behind a different Helldiver: none may be shot, and he is asked to choose again
        for (uint32_t id=101;id<=104;id++) CHECK(w.mask(id)==blank_mask);
        CHECK(e.stats.kicks[r_safety]==1 && !said("STEER_PLAYERS"));
    }
    // two players, in the first and the last slot, the host being the last
    World far({{0,false,8,0},{3,true,0,-8}},1,rifleman,0,false,behind,101);
    far.e->update(5,true);
    CHECK(far.e->me.ok && far.e->me.unit==103 && far.e->nmates==1 && far.e->mates[0].unit==100 && far.e->people.size()==2);
    CHECK(far.mask(101)==blank_mask && far.mask(104)==blank_mask);
    CHECK(far.mask(102)==2 && far.mask(103)==2); // nobody in his way there: the game's own choice stands
    // soldiers steered with no Helldiver at all: said once a mission, not once an update
    World none({},0,rifleman,0,false,behind,101);
    auto& e=*none.e;
    for (int k=0;k<5;k++) e.update(5+0.1*k,true);
    CHECK(e.any_live() && !e.me.ok && e.people.empty() && said("STEER_PLAYERS")==1);
    for (uint32_t id=101;id<=104;id++) CHECK(none.mask(id)==2);
    e.leave(false); // the next mission
    for (int k=0;k<5;k++) e.update(9+0.1*k,true);
    CHECK(said("STEER_PLAYERS")==2);
}
// rev2 P1-1: the heavies that only the Tank Hunter list knew are armor for every rule.
static void heavies() {
    for (size_t k=1;k<sizeof armor_table/sizeof armor_table[0];k++) CHECK(armor_table[k-1].type<armor_table[k].type);
    Soldier stock, squad, hunter, eat;
    stock.def=squad.def=hunter.def=&def_rifleman; eat.def=&def_specialist;
    squad.squad=1; hunter.squad=2; hunter.hunter=true;
    const uint64_t more[]={hulk,factory_strider,harvester,behemoth,
        0x31bae74d2f064d8dull,0x53d8919d7b8abd67ull /* Annihilator Tank */,0x1e66ee1f6f7fd00eull /* Hulk Obliterator */};
    for (uint64_t kind : more) {
        Cand c; c.has_kind=true; c.kind=kind;
        CHECK(armor_of(kind) && armor_of(kind)->av>=4);
        CHECK(Engine::eat_worthy(c));
        CHECK(Engine::cannot_hurt(stock,c) && !Engine::cannot_hurt(squad,c) && !Engine::cannot_hurt(hunter,c));
        CHECK(Engine::heavy_tier(hunter,c)==1 && Engine::heavy_tier(eat,c)==1);
    }
    Cand devastator; devastator.has_kind=true; devastator.kind=0xe0353177f1329573ull; // rated 2 and 4 by the two lists
    CHECK(Engine::heavy_tier(hunter,devastator)==1 && !Engine::heavy_tier(eat,devastator));
    CHECK(!Engine::cannot_hurt(stock,devastator) && !Engine::eat_worthy(devastator));
    Cand unknown; unknown.has_kind=true; unknown.kind=light;
    CHECK(!Engine::eat_worthy(unknown) && !Engine::cannot_hurt(stock,unknown) && !Engine::heavy_tier(hunter,unknown));
    const std::initializer_list<Diver> host={{0,true,-30,-30}};
    for (uint64_t kind : {hulk,factory_strider,harvester,behemoth}) {
        // a rifleman on the heavy, 15 m away, with something he can hurt behind it: the heavy waits
        World a(host,1,rifleman,0,false,{{101,kind,15,0},{102,light,40,0}},101);
        a.e->update(5,true);
        CHECK(a.e->any_live() && a.mask(101)==blank_mask && a.mask(102)==2 && a.e->stats.kicks[r_cannot_hurt]==1);
        // a specialist with the EAT drawn, on a light enemy: only the light one is hidden and he goes for the heavy
        World b(host,1,specialist,0,true,{{101,light,15,0},{102,kind,40,0}},101);
        b.e->update(5,true);
        CHECK(b.e->soldiers[0].eat_out && b.mask(101)==blank_mask && b.mask(102)==2);
        CHECK(b.e->stats.kicks[r_priority]==1 && b.e->stats.kicks[r_eat]==0);
        // already on the heavy: left on it
        World c(host,1,specialist,0,true,{{101,light,15,0},{102,kind,40,0}},102);
        c.e->update(5,true);
        long kicks=0;
        for (long n : c.e->stats.kicks) kicks+=n;
        CHECK(c.e->soldiers[0].eat_out && c.mask(101)==blank_mask && c.mask(102)==2 && kicks==0);
        // a Tank Hunter squad's specialist, the EAT drawn: the heavy is his target, never hidden with everything else
        World d(host,1,specialist,2,true,{{101,light,15,0},{102,kind,40,0}},101);
        d.e->update(5,true);
        CHECK(d.e->soldiers[0].hunter && d.e->soldiers[0].eat_out && d.mask(101)==blank_mask && d.mask(102)==2);
        CHECK(d.e->stats.kicks[r_priority]==1 && d.e->stats.hunts==1);
        // a Tank Hunter rifleman with only the Tank Hunter preference on (no Smarter SEAF rules)
        World h(host,1,rifleman,2,false,{{101,light,15,0},{102,kind,40,0}},101,false);
        h.e->update(5,true);
        CHECK(h.e->soldiers[0].hunter && h.mask(101)==blank_mask && h.mask(102)==2 && h.e->stats.hunts==1);
    }
}
static void player_recycling() {
    World w({{0,true,-10,0},{3,false,10,0}},0,rifleman,0,false,{{101,light,20,0}},101);
    Engine& e=*w.e;
    auto pm=le64(arena,players), row=e.entity_rows(le64(arena,entities))+3*row_size;
    auto reg=le64(arena,exe_units);
    auto generations=le64((uint8_t*)reg,un_generations);
    const double* mine=nullptr;
    auto bodies=[&]{ ++e.frame; e.people_bodies(&mine); };
    e.find_players(); bodies();
    CHECK(mine && e.people.size()==2);
    put(pm+132,0u); e.find_players(); bodies();
    CHECK(!mine && e.people.empty());
    put(pm+132,2u);
    put(row+16,92u); // network map still points at the recycled row
    e.find_players(); bodies();
    CHECK(mine && e.people.size()==1);
    put(row+16,91u);
    put(row,light); // remote vehicle, with the same position as the avatar
    e.find_players(); bodies();
    CHECK(e.people.size()==2 && e.people.back().hi[2]==3.8 && e.people.back().extra==1);
    Soldier s{};
    s.st.n=1; s.st.c[0].eligible=s.st.c[0].has_pos=true;
    s.st.c[0].id=101; s.st.c[0].pos[0]=20;
    s.st.muzzle[2]=6;
    CHECK(e.unsafe_for(s,e.people,{})==1);
    s.st.muzzle[2]=16;
    CHECK(!e.unsafe_for(s,e.people,{}));
    auto obj=le64((uint8_t*)w.objects,8*103);
    auto pose=le64((uint8_t*)obj,un_pose);
    e.t+=0.1; put(pose+48,12.f); bodies();
    CHECK(e.people.size()==3 && e.mates[0].has_vel);
    CHECK(fabs(e.people.back().at[0]-16)<0.001 && e.people.back().hi[2]==3.8 && e.people.back().extra==1);
    put(pose+48,10.f);
    put(generations+103,uint8_t(1)); // the old object header still matches
    bodies(); CHECK(e.people.size()==1);
    put(generations+103,uint8_t(0));
    put(row,avatar_type);
    e.t=1; e.find_players(); bodies();
    e.t+=0.1; put(pose+48,11.f); bodies();
    CHECK(e.people.size()==3 && e.mates[0].has_vel);
    e.t+=0.1; put(pose+48,-10.f); bodies();
    CHECK(e.people.size()==2 && !e.mates[0].has_vel);
    readIndex=0; e.find_players(); bodies();
    unsigned reads=readIndex;
    for (unsigned i=1;i<=reads;++i) {
        readIndex=0; failAt=i;
        e.find_players(); bodies();
        for (auto& b:e.people) CHECK(b.at[0]==10 || b.at[0]==-10);
        failAt=0; e.find_players(); bodies();
        CHECK(mine && e.people.size()==2);
    }
    e.leave(false);
    CHECK(!e.me.ok && !e.nmates && e.people.empty());
}
static void emplacements() {
    // Last relocated EM slot, absent from WeaponTargeting. A dome can
    // enclose the shooter or overlap the target from beyond it.
    auto check = [](uint64_t res, float x, float y, bool blocked, bool watch) {
        World w({},0,rifleman,0,false,{{101,light,0,20}},101);
        auto& e=*w.e;
        auto post=e.entity_rows(le64(arena,entities))+4095*row_size;
        put(post,res); put(post+8,77u); put(post+12,401u);
        w.unit(401,x,y);
        e.update(5,true);
        CHECK(e.sentries.size()==1 && e.sentries[0].entity==77);
        CHECK(w.mask(101)==(blocked?blank_mask:2));
        w.unit(402,0,0);
        auto pose=le64((uint8_t*)le64((uint8_t*)w.objects,8*402),un_pose);
        put(pose,1.f); put(pose+20,1.f); put(pose+40,1.f); put(pose+56,1.4f);
        Soldier s{};
        s.id=42; s.st.target=101; s.st.cur=0; s.st.c[0].has_pos=true; s.st.c[0].pos[1]=20;
        s.has_gun=true; s.gun=Gun{90,402,0,stock_weapons[0].type,true};
        CHECK(e.gun_on_friend(s)==blocked);
        CHECK(e.gun_watch(s)==watch);
        put(post,uint64_t(0)); e.t+=0.11; e.sentry_bodies();
        CHECK(e.sentries.empty());
    };
    check(0xed13ddc480ec6910ull,0,-10,true,true);
    check(0xed13ddc480ec6910ull,0,32,true,true);
    check(0xed13ddc480ec6910ull,14,10,true,true);
    check(0xed13ddc480ec6910ull,18,10,false,false);
    check(0x0e977c49db7604f9ull,1.7f,10,true,true);
    check(0x2b11c9e4980ec479ull,0,10,true,true);
    check(0x299c0d3dfd2f0994ull,0,10,true,true);
}
int main() {
    {
        float h[2]{};
        CHECK(!seaf::flight_heading(h, 3.99f, 0.f, .05f) && !h[0] && !h[1]);
        CHECK(seaf::flight_heading(h, 4.f, 0.f, .05f) && h[0]==1 && !h[1]);
        CHECK(seaf::flight_heading(h, 8.f, 6.f, .05f) && h[0]>.8f && h[1]>0 && h[1]<.6f);
        CHECK(seaf::flight_heading(h, -8.f, -6.f, .05f) && fabsf(h[0]+.8f)<1e-5f && fabsf(h[1]+.6f)<1e-5f);
        CHECK(!seaf::flight_heading(h, NAN, 8.f, .05f) && fabsf(h[0]+.8f)<1e-5f);
        CHECK(seaf::flight_heading(h, -40.f, 0.f, 0.f) && h[0]==-1 && !h[1]);
        for (int i=0; i<360; ++i) {
            const float theta=i*.017453293f;
            const float x=cosf(theta), y=sinf(theta);
            CHECK(seaf::flight_heading(h, 24*x, 24*y, .016f));
            CHECK(fabsf(h[0]*h[0]+h[1]*h[1]-1)<1e-5f && h[0]*x+h[1]*y>.98f);
        }
    }
    const uint8_t r8[]={0x48,0x8D,0x80,0,0xc0,0xff,0xff}, r1[]={0x49,0x8D,0x85,0,0,0xfe,0xff};
    const uint8_t c1[]={0x8b,0xd0,0xba,0,16,0,0}, c2[]={0xf3,0,0x3d,0,16,0,0};
    auto em=cd_em_decode_sites(r8,r1,c1,c2);
    CHECK(em.relocated && em.bounded_capacity==4096 && em.records_offset==-131072);
    auto& e=engine;
    e.start({rd,wr,nullptr,[](uint32_t id){return id==42?2:0;},nullptr},
            {base,0,em.records_offset,em.bounded_capacity,true,true});
    e.t=5; e.frame=1;
    const auto mgr=base+300000, pm=base+400000, row=e.entity_rows(mgr)+4095*24;
    put(base+entities,mgr); put(base+players,pm); put(pm+132,1u); put(pm+136,1u); put(pm+936,88u);
    map(mgr+em_network_map,base+128,88,4095);
    put(row,avatar_type); put(row+12,123u); put(row+16,88u); put(row+20,1u);
    e.find_players(); CHECK(e.me.ok && e.me.unit==123 && !e.me.vehicle);
    put(base+132,4096u); e.find_players(); CHECK(!e.me.ok);
    const auto tg=base+1000,bh=base+2000,pc=base+3000,rec=base+4000,per=base+5000,rows=base+16000;
    put(base+targeting,tg); put(base+behaviours,bh); put(base+perception,pc);
    put(row,0x75f7e96af7dcd303ull); put(row+8,42u); put(rows,row);
    put(tg+tg_counts,1u); put(tg+tg_live,1u); put(tg+tg_rows,rows); put(tg+tg_states,base+20000);
    put(bh+bh_rows,rows); put(bh+bh_records,rec); put(rec,55u);
    put(pc+pc_rows,rows); put(pc+pc_records,per);
    map(tg+tg_map,base+32,42); map(bh+bh_map,base+48,42); map(pc+pc_map,base+64,42);
    CHECK(e.scan(-1) && !e.any_live()); // owner mismatch
    put(rec+bh_entity,42u);
    CHECK(e.scan(-1) && e.any_live());
    auto& s=e.soldiers[0]; auto& st=s.st;
    CHECK(s.id==42 && s.ai==55 && s.hunter && s.pbase==per);
    put(per,1u); put(per+8,1u); put(per+784,2u);
    const auto first=per+792;
    for(unsigned i=0;i<2;i++) {
        auto at=first+80*i;
        put(at,101+i); put(at+4,i?40.f:15.f); put(at+48,1u);
        put(at+68,1.f); put(at+72,1u); put(at+76,2u);
    }
    auto parse=[&](){return parse_candidates((uint8_t*)per,per,st.base,[](uint32_t id){
        return EntityInfo{true,id==102?0x00bcf8247a544cdcull:1ull};
    },st.c);};
    put(first+68,0.f); CHECK(parse()==2 && !st.c[0].eligible);
    put(first+68,NAN); CHECK(parse()==-1);
    put(per+784,17u); CHECK(parse()==-1);
    put(per+784,2u); put(first+68,1.f);
    st.n=parse(); CHECK(st.n==2 && st.c[0].eligible && st.c[1].d2==1600);
    st.target=101; st.cur=0; s.has_sight=true;
    auto req=e.plan(s,{},{});
    CHECK(req.block==1 && req.kick && req.reason==r_priority);
    s.squad=0; s.hunter=false; s.P=Policy{};
    CHECK(e.cannot_hurt(s,st.c[1]));
    CHECK(e.plan(s,{},{}).block==2);
    st.c[1].kind=1; CHECK(e.plan(s,{},{}).block==2); // nearer of two vulnerable targets
    const double crossing[3]={8,0,0};
    CHECK(e.unsafe_for(s,{body_at(crossing,-1,2,0,who_mate,0)}, {})==3);
    CHECK(e.unsafe_for(s,{body_at(crossing,-1,2,0,who_seaf,s.id)}, {})==0);
    const auto sp=base+17000, ping=base+18000, timer=base+19000;
    put(base+spotted,sp); put(base+layout::clock,timer); put(timer+24,30000000ull);
    map(sp+sp_map,base+80,102); put(sp+sp_rows,ping); put(ping+8,29000000u); put(ping+16,1u);
    Request q{}; double me[3]={51,0,0};
    e.ping_step(s,q,me); CHECK(!q.kick);
    me[0]=50; st.c[1].eligible=false; e.ping_step(s,q,me); CHECK(!q.kick);
    st.c[1].eligible=true; e.ping_step(s,q,me); CHECK(q.kick && q.reason==r_ping && q.block==1);
    e.t+=1; put(ping+8,1000000u); q={}; e.ping_step(s,q,me); CHECK(!q.kick && !s.has_ping);
    st.deadline=30500000; put(rec+bh_deadline,st.deadline);
    e.steer(s,req); CHECK(s.nhidden==1 && le32((uint8_t*)first,76)==blank_mask);
    CHECK(le64((uint8_t*)rec,bh_deadline)==30000000);
    e.in_mission=true; e.update(7,false);
    CHECK(!e.any_live() && le32((uint8_t*)first,76)==2 && e.nping_dead==0);
    for(int mode=0;mode<4;mode++) {
        put(first,101u); put(first+76,2u); put(base+64,42u);
        CHECK(e.scan(-1) && e.any_live());
        st.n=parse(); e.steer(s,req); CHECK(s.nhidden==1);
        if(mode==0) put(first,999u); // enemy reused
        if(mode==1) put(base+64,77u); // component reassigned
        if(mode==3) put(row+12,999u); // soldier unit reused
        e.leave(mode!=2); // no restoration across epochs
        CHECK(le32((uint8_t*)first,76)==blank_mask);
    }
    // Exercise the complete scheduled path, including unit generation, faction
    // lookup, hunter-only mode, deadline and an in-place option change.
    put(row+12,123u); put(first+76,2u); put(rec+bh_target,101u);
    put(rec+bh_deadline,30500000ull);
    const auto mode=base+22000,reg=base+23000,obj=base+25000,vt=base+26000;
    put(base+game_mode,mode); put(mode+8,1u); put(mode+64,1u);
    e.cfg.exe=base; put(base+exe_units,reg); put(reg+un_count,124u);
    put(reg+un_objects,base+24000); put(base+24000+8*123,obj);
    put(reg+un_generations,base+27000); put(obj+un_id,123u);
    put(obj+un_pose,base+28000); put(obj,vt); put(vt+un_vslot,vt+512);
    put(vt+512,0xc360418d48ull);
    const auto fc=base+500000,refs=base+600000;
    put(base+factions,fc); put(fc+fc_rows,refs);
    map(fc+fc_map,base+256,102,1); put(fc+fc_map+8,2u);
    put(base+264,101u); put(refs,refs+128); put(refs+8,refs+256);
    put(refs+128,1ull); put(refs+136,101u);
    put(refs+256,0x00bcf8247a544cdcull); put(refs+264,102u);
    e.cfg.smart=false; e.update(12,true);
    CHECK(e.any_live() && e.stats.hunts==1 && le32((uint8_t*)first,76)==blank_mask);
    CHECK(le64((uint8_t*)rec,bh_deadline)==30000000);
    e.cfg.hunters=false; e.update(13,true);
    CHECK(!e.any_live() && le32((uint8_t*)first,76)==2);
    e.cfg.smart=true; put(row+20,2u); e.update(14,true);
    CHECK(!e.any_live()); // foreign simulation owner
    coop();
    heavies();
    emplacements();
    player_recycling();
    printf("PASS %u steering checks\n",checks);
}

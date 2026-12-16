#include "steer/core.h"
#include "clonedivers_em_layout.h"
#include <cstdlib>
using namespace steer;
using namespace steer::layout;
static Engine engine;
static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"steer line %d: %s\n",__LINE__,#x); exit(1); } } while(0)

// Synthetic game with real RVAs, compact component arrays and a negative EM displacement.
static uint8_t arena[56000000];
static uintptr_t base = (uintptr_t)arena;
static bool valid(uintptr_t at, size_t n) { return n <= sizeof arena && at-base <= sizeof arena-n; }
static bool rd(uintptr_t at, void* out, size_t n) {
    if (!valid(at,n)) return false;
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
int main() {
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
    put(row,avatar_type); put(row+12,123u); put(row+20,1u);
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
    st.ai=55; st.target=101; st.cur=0; s.has_sight=true;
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
        st.n=parse(); st.ai=55; e.steer(s,req); CHECK(s.nhidden==1);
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
    printf("PASS %u steering checks\n",checks);
}

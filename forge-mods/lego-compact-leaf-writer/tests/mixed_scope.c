#define main verify_pair_matcher
#include "mixed_owner.c"
#undef main
#include "local_scope.h"

static unsigned checks;
#define PROVE(x) do {checks++;MATCH(x);}while(0)
int main(void) {
    MATCH(verify_pair_matcher()==0);
    uint64_t peer[4]={40,41,42,43};
    uint32_t net[4]={100,101,102,103}, life[4]={3,3,3,3};
    for(unsigned n=1;n<=4;n++)for(unsigned self=0;self<n;self++){
        coop_registry_init(&reg);
        memset(cache,0,sizeof cache);
        coop_player_entry roster[4]={0};
        for(unsigned i=0;i<n;i++)roster[i]=(coop_player_entry){
            .slot=i,.network_id=net[i],.life=3,.avatar_unit=10+i,.avatar_handle=20+i,
            .avatar_gen=1,.peer=peer[i],.local=(i==self)};
        coop_sync_players(&reg,roster,n);
        mixed_scope s={0};
        PROVE(mixed_sample(&s,&reg,n,peer[self],peer,net,life,1,1000));
        PROVE(s.saw_company==(n>1));
        for(unsigned i=0;i<n;i++)for(unsigned lod=1;lod<=4;lod++)for(int head=0;head<=1;head++){
            coop_mesh_probe row=mock(i,lod,head);
            PROVE(coop_admit_mesh(&reg,&row,NULL)==(i==self?COOP_ACTOR_LOCAL_PLAYER:COOP_ACTOR_REMOTE_PLAYER));
        }
        for(unsigned i=0;i<n;i++)for(unsigned lod=1;lod<=4;lod++){
            const coop_target_slot *head=coop_find_mesh(&reg,mock(i,lod,1).mesh);
            PROVE(head!=NULL);
            unsigned idx=(unsigned)(head-reg.targets);
            mixed_pair receipt;
            /* The general matcher is symmetric. Production must additionally pass scope. */
            PROVE(qualifies(&reg,head->mesh,&receipt));
            PROVE(mixed_in_scope(&s,&reg,idx,1375)==(i==self));
            PROVE(!mixed_in_scope(&s,&reg,idx,999));
            PROVE(!mixed_in_scope(&s,&reg,idx,1376));
            if(i!=self)continue;
#define BAD(field,bad) do {uint64_t old=(field);(field)=bad;PROVE(!mixed_in_scope(&s,&reg,idx,1001));(field)=old;}while(0)
            BAD(reg.players[i].life,2);
            BAD(reg.players[i].avatar_gen,2);
            BAD(reg.players[i].avatar_unit,500);
            BAD(reg.players[i].avatar_handle,0);
            BAD(reg.targets[idx].parent_handle,0);
            BAD(reg.targets[idx].actor_kind,COOP_ACTOR_REMOTE_PLAYER);
            BAD(reg.targets[idx].peer,0);
            BAD(reg.targets[idx].active,0);
#undef BAD
        }
        unsigned idx=(unsigned)(coop_find_mesh(&reg,mock(self,1,1).mesh)-reg.targets);
#define SAMPLE(nr,local,ok) mixed_sample(&s,&reg,nr,local,peer,net,life,ok,1200)
        PROVE(!SAMPLE(n,peer[self],0));
        PROVE(!mixed_in_scope(&s,&reg,idx,1200));
        PROVE(!SAMPLE(n,500,1));
        PROVE(!SAMPLE(n-1,peer[self],1));
        PROVE(!SAMPLE(n+1,peer[self],1));
#define INVALID(field,bad) do {uint64_t old=(field);(field)=bad;PROVE(!SAMPLE(n,peer[self],1));(field)=old;}while(0)
        INVALID(reg.players[self].local,0);
        INVALID(reg.players[self].life,2);
        INVALID(reg.players[self].network_id,0x7FFF);
        INVALID(reg.players[self].slot,4);
        INVALID(net[self],500);
        INVALID(life[self],2);
        if(n>1) {
            unsigned other=(self+1)%n;
            PROVE(!SAMPLE(n,0,1));
            INVALID(reg.players[other].local,1);
            INVALID(reg.players[other].avatar_unit,roster[self].avatar_unit);
            INVALID(reg.players[other].avatar_handle,roster[self].avatar_handle);
            INVALID(reg.players[other].peer,roster[self].peer);
            INVALID(reg.players[other].network_id,net[self]);
        }
#undef INVALID
#undef SAMPLE
    }
    /* A second raw occupant without an avatar must also retire the mirror.
     * A later return to solo must continue to allow the proven live owner. */
    coop_registry_init(&reg);
    coop_player_entry p={.local=1,.peer=40,.life=3,.network_id=100,.avatar_unit=10,.avatar_handle=20,.avatar_gen=1};
    coop_sync_players(&reg,&p,1);
    coop_mesh_probe actual=mock(0,1,1),duplicate=mock(1,1,1);
    PROVE(coop_admit_mesh(&reg,&actual,NULL)==COOP_ACTOR_LOCAL_PLAYER);
    PROVE(coop_admit_mesh(&reg,&duplicate,NULL)==COOP_ACTOR_PREVIEW_OR_CORPSE);
    mixed_scope s={0};
    PROVE(mixed_sample(&s,&reg,1,40,peer,net,life,1,1000));
    PROVE(mixed_in_scope(&s,&reg,1,1010));
    PROVE(!mixed_sample(&s,&reg,2,40,peer,net,life,1,1100));
    PROVE(!mixed_in_scope(&s,&reg,0,1101));
    PROVE(mixed_sample(&s,&reg,1,40,peer,net,life,1,1250));
    PROVE(!mixed_in_scope(&s,&reg,1,1251));
    PROVE(mixed_in_scope(&s,&reg,0,1251));
    printf("%u mixed path owner and freshness checks\n",checks);
    return 0;
}

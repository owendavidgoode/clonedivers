#define main prior_owner_main
#include "mixed_owner.c"
#undef main


int main(void) {
    MATCH(prior_owner_main()==0);
    int cases=0;
    unsigned phases[]={0,1,2,5,5,3,3,3,6,4,5,3,3};
    int expected[]={0,0,0,0,0,1,2,2,3,3,3,3,3};
    int stage=MIRROR_COLD;
    for(unsigned i=0;i<sizeof phases/sizeof phases[0];i++){
        stage=mirror_step(stage,phases[i]);
        MATCH(stage==expected[i]);
    }
    MATCH(mirror_step(MIRROR_COLD,UINT32_MAX)==MIRROR_SEALED);
    MATCH(mirror_step(MIRROR_FIRST,5)==MIRROR_SEALED);
    MATCH(mirror_step(MIRROR_OPEN,5)==MIRROR_SEALED);
    MATCH(mirror_step(MIRROR_COLD,0)==MIRROR_COLD);
    MATCH(mirror_step(MIRROR_COLD,3)==MIRROR_FIRST);
    MATCH(mirror_step(MIRROR_FIRST,3)==MIRROR_OPEN);
    for(unsigned state=0; state<7; state++){
        MATCH(mirror_step(MIRROR_SEALED,state)==MIRROR_SEALED);
        MATCH(mirror_step(MIRROR_OPEN,state)==(state==3?MIRROR_OPEN:MIRROR_SEALED));
        MATCH(mirror_step(MIRROR_FIRST,state)==(state==3?MIRROR_OPEN:MIRROR_SEALED));
        if(state>=4 && state!=5)MATCH(mirror_step(MIRROR_COLD,state)==MIRROR_SEALED);
    }
    for(unsigned body=0;body<2;body++){
        coop_registry_init(&reg);
        memset(cache,0,sizeof(cache));
        coop_player_entry p={.local=1,.life=3,.peer=40,.avatar_unit=10,.avatar_handle=20,.avatar_gen=1};
        coop_sync_players(&reg,&p,1);
        const uint64_t kit[7]={
            MIX_HEAD,body?MIX_LEAN:MIX_TORSO,body?UINT64_C(0xf19f70af86f4cdb0):UINT64_C(0x4d2f00b6c4929f00),
            UINT64_C(0x1e25daeb99b1a917),UINT64_C(0x7305fdf48136c05c),UINT64_C(0x512399e005614901),UINT64_C(0xdd25333bdf5f0143)
        };
        for(unsigned person=0;person<2;person++)for(unsigned k=0;k<7;k++)for(unsigned lod=1;lod<=4;lod++){
            unsigned slot=1000+100*person+8*k;
            coop_mesh_probe row=mock(person,lod,k==0);
            row.garment_resource=kit[k];row.child_unit=row.child_graph_handle=row.child_unit_index=slot;
            row.mesh=row.render_handle=slot+lod;row.graph=row.normal_graph=slot;
            uint32_t gi;
            MATCH(cm_garment_find(kit[k],&gi));
            row.node_index=cm_mesh_node_for(gi,lod);
            MATCH(coop_admit_mesh(&reg,&row,NULL)==(person?COOP_ACTOR_PREVIEW_OR_CORPSE:COOP_ACTOR_LOCAL_PLAYER));
            unsigned i=reg.active_targets-1;
            cache[i]=(CoopSlotCache){.valid=1,.admit_epoch=reg.targets[i].admit_epoch,.mesh_node=row.node_index,
                .child_nodes=cm_garment_at(gi)->count,.parent_normal_graph=4000+person};
        }
        preview_context yes={3,1,1,1};
        for(unsigned n=0;n<4;n++){
            unsigned idx=28+n;
            mixed_pair receipt;
            MATCH(!mixed_match(&reg,cache,idx,&receipt));
            MATCH(mixed_match_in(&reg,cache,idx,&receipt,yes));
            MATCH(receipt.role==COOP_ACTOR_PREVIEW_OR_CORPSE);
            MATCH(first_ship_duplicate(&reg,cache,idx,yes));cases++;
            for(unsigned state=0;state<=6;state++){
                preview_context ctx={state,1,1,1};
                MATCH(mixed_match_in(&reg,cache,idx,&receipt,ctx)==(state==3));cases++;
            }
            MATCH(!first_ship_duplicate(&reg,cache,idx,(preview_context){3,2,1,1}));cases++;
            MATCH(!first_ship_duplicate(&reg,cache,idx,(preview_context){3,1,0,1}));cases++;
            MATCH(!first_ship_duplicate(&reg,cache,idx,(preview_context){3,1,1,0}));cases++;
#define DENY(field,newval) do { uint64_t old=(field); (field)=(newval);MATCH(!mixed_match_in(&reg,cache,idx,&receipt,yes));(field)=old;cases++;}while(0)
            DENY(reg.retirements,1);DENY(reg.aba_rebinds,1);DENY(reg.players[0].life,2);
            DENY(reg.players[0].local,0);DENY(reg.active_targets,55);DENY(reg.targets[0].active,0);
            DENY(reg.targets[11].world,5);DENY(reg.targets[13].actor_kind,COOP_ACTOR_REMOTE_PLAYER);
            DENY(reg.targets[45].parent_gen,9);DENY(reg.targets[51].garment_resource,MIX_HEAD);
            DENY(reg.targets[47].parent_graph_handle,1);DENY(reg.targets[42].child_unit,reg.targets[13].child_unit);
            DENY(reg.targets[33].garment_resource,body?MIX_TORSO:MIX_LEAN);
            DENY(cache[idx].admit_epoch,300);DENY(cache[idx].child_nodes,19);DENY(cache[idx].valid,0);
#undef DENY
        }
        MATCH(coop_retire_unit(&reg,11,1)==28);
        MATCH(!first_ship_duplicate(&reg,cache,28,yes));cases++;
    }
    printf("%d isolated preview admission cases; synthetic only, no live writes\n",cases);
    return 0;
}

/* Pure gameplay observations. This fixture has no game or SDK dependency. */
#include <stdio.h>
#include <stdlib.h>
#include "field_pressure.h"

static unsigned checks, failed;
#define TEST(v) do { ++checks; if (!(v)) { ++failed; fprintf(stderr,"failed line %d in %s\n",__LINE__, #v); } } while(0)

static CdObservedRoom fixture(int walking, int family)
{
    CdObservedRoom d={0};
    d.debt.complete=1;
    CdPressureMargins(&d,walking,1400,350,9400,family);
    return d;
}

static void envelope(void)
{
    CdPressureWindow w={0};
    TEST(!CdPressureSelect(&w,7,30.0,-1,0));
    TEST(!CdPressureSelect(&w,7,30.0,0,3));
    TEST(!w.active);
    for (int f=0;f<3;++f) {
        CdPressureLane* l=CdPressureSelect(&w,7,30.0,CD_P_TRANSPORT,f);
        CdPressureLane* c=CdPressureSelect(&w,7,30.0,CD_P_CHOICE,f);
        TEST(l && c && l!=c);
        CdPressureExcluded(l,CD_P_HULL);
        CdPressureExcluded(l,CD_P_UPSTREAM);
        CdPressureExcluded(c,CD_P_RESERVE);
        for (int need=20;need<=40;need+=20) for (int room=need-1;room<=need+1;++room) {
            CdObservedRoom d=fixture(room,400);
            CdPressureMeasured(c,&d,30.0,room,1,0,0,0,0);
            CdPressureMeasured(l,&d,31.0,room,need,2,need/20,need*3/10,0);
        }
        TEST(c->calls==7 && c->kind[CD_P_ADMITTED]==6 && c->kind[CD_P_RESERVE]==1);
        TEST(l->calls==8 && l->kind[CD_P_DENIED]==2 && l->kind[CD_P_ADMITTED]==4);
        TEST(l->kind[CD_P_HULL]==1 && l->kind[CD_P_UPSTREAM]==1);
        TEST(l->need_20==3 && l->need_40==3 && !l->other_need);
        TEST(l->positive==2 && l->binding[CD_P_WALK]==2 && !l->tied && l->without_cargo==2);
        TEST(l->first.available==19 && l->last.available==39 && l->first.serial==3 && l->last.serial==6);
        TEST(l->admitted_hulls==6 && !l->issued_hulls);
        CdPressureIssued(l,5);
        CdPressureIssued(l,4);
        TEST(l->issued_hulls==2 && l->issued_troops==9 && l->admitted_hulls==6);
    }
    TEST(w.epoch==7 && w.active && w.since==30.0);
    CdPressureClose(&w,1);
    TEST(!w.active && w.batch==1 && !w.lane[0][0].calls && !w.dropped);
    CdPressureClose(&w,1);
    TEST(w.batch==1);
    CdPressureExcluded(CdPressureSelect(&w,7,63.,CD_P_CHOICE,1),CD_P_RESERVE);
    CdPressureClose(&w,0);
    TEST(w.dropped==1 && w.batch==2);
    CdPressureExcluded(CdPressureSelect(&w,7,80.,0,2),CD_P_UPSTREAM);
    CdPressureLane* fresh=CdPressureSelect(&w,10,30.,1,0);
    TEST(w.dropped==1 && w.epoch==10 && !w.batch && !fresh->calls && !w.lane[0][2].calls);
    fresh->calls=UINT_MAX;
    CdPressureExcluded(fresh,CD_P_HULL);
    TEST(fresh->overflow && fresh->calls==UINT_MAX);
    CdPressureIssued(fresh,UINT_MAX);
    CdPressureIssued(fresh,1);
    TEST(fresh->issued_troops==UINT_MAX);
}

static void transport_precedence(void)
{
    CdPressureLane lane={0};
    const unsigned family[]={2,1,2,1,1};
    const unsigned global[]={2,3,3,2,1};
    const int ready[]={1,1,0,0,1};
    for(int i=0;i<5;++i) {
        int room=family[i]<2u && global[i]<3u;
        int blocked=CdPressureFlightBlock(ready[i],room);
        TEST(blocked==(i<2 ? CD_P_HULL : CD_P_UPSTREAM));
        CdPressureExcluded(&lane,blocked);
    }
    TEST(lane.calls==5 && lane.kind[CD_P_HULL]==2 && lane.kind[CD_P_UPSTREAM]==3);
    CdObservedRoom shortfall=fixture(19,70);
    CdPressureMeasured(&lane,&shortfall,12.,19,20,1,1,6,0);
    TEST(lane.calls==6 && lane.kind[CD_P_DENIED]==1 && lane.positive==1);
}

static void attribution(void)
{
    CdPressureLane l={0};
    CdObservedRoom d=fixture(-1,70);
    CdPressureDebt(&d.debt,11,15,1,2,1,6,1);
    CdPressureDebt(&d.debt,0,1,8,0,0,0,0);
    CdPressureDebt(&d.debt,0,2,1,0,0,0,0);
    TEST(d.debt.pending==11 && d.debt.known==7 && d.debt.visible==10);
    TEST(d.debt.unseen==15 && d.debt.original==1 && d.debt.normal==2);
    d.roster=d.debt.weight=31;
    d.descriptors=33;
    d.cargo[1]=1;
    d.tracker=8;d.queued=11;d.promised=19;
    CdPressureMeasured(&l,&d,41.,0,1,0,0,0,0);
    TEST(l.kind[CD_P_DENIED]==1 && !l.without_cargo && l.with_unseen==1);
    TEST(l.unseen_alone==1 && l.cargo_alone==1);
    d.floor[CD_P_FAMILY]=-1;
    CdPressureMeasured(&l,&d,42.,0,1,0,0,0,0);
    TEST(l.tied==1 && l.binding[CD_P_WALK]==2 && l.binding[CD_P_FAMILY]==1);
    TEST(l.unseen_alone==1 && l.cargo_alone==1);
    TEST(l.first.room.floor[4]==70 && l.last.room.floor[4]==-1);
    d.descriptors=300;
    CdPressureMeasured(&l,&d,43.,0,1,0,0,0,0);
    d.descriptors=33;d.tracker=0;
    CdPressureMeasured(&l,&d,43.,0,1,0,0,0,0);
    d.tracker=8;d.cargo[2]=1;
    CdPressureMeasured(&l,&d,43.,0,1,0,0,0,0);
    d.cargo[2]=0;
    CdPressureMeasured(&l,&d,43.,1,1,0,0,0,0);
    TEST(l.kind[CD_P_UNKNOWN]==4 && l.invalid[1]==4);
    for (int why=CD_P_INELIGIBLE;why<=CD_P_BAD_DEBT;++why) {
        d.status=why;
        CdPressureMeasured(&l,&d,44.,0,1,0,0,0,0);
        TEST(l.invalid[why]==1);
    }
    TEST(l.calls==10 && l.kind[CD_P_UNKNOWN]==8 && l.kind[CD_P_DENIED]==2);
}

static void sweep(void)
{
    for(int step=0;step<5;++step) for(int room=-32;room<=600;++room) {
        for(int requested=1;requested<=2;++requested) {
            CdPressureLane l={0};
            CdObservedRoom d=fixture(900,900);
            for (int i=0;i<5;++i) d.floor[i]=900;
            d.floor[step]=room;
            CdObservedRoom prior;
            memcpy(&prior,&d,sizeof(prior));
            int limit=room<0?0:(room>560?560:room);
            int need=requested*20;
            CdPressureMeasured(&l,&d,33.,limit,need,requested,requested,requested*6,0);
            TEST(l.calls==1 && l.kind[limit>=need?CD_P_ADMITTED:CD_P_DENIED]==1);
            TEST(l.binding[step]==(unsigned)(limit<need));
            TEST(l.positive==(unsigned)(limit>0 && limit<need));
            TEST(!l.kind[CD_P_UNKNOWN] && !l.overflow);
            TEST(!memcmp(&prior,&d,sizeof(d)));
        }
    }
}

int main(void)
{
    envelope();
    attribution();
    transport_precedence();
    sweep();
    printf("field pressure %u assertions, %u failed\n",checks,failed);
    return failed?1:0;
}

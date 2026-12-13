/* Offline G04 policy adapter. Native services are the existing test mocks.
 * Only reservation, admission, roster and source predicates are production
 * code. The world, opponent motion, timing and failure models are synthetic.
 * See tools/forge-lab/population_matrix.md for the exact model boundary. */
#define main baseline_population_main
#include "chaos_test.c"
#undef main

enum { BOT=0, SQ=1, BUG=2, SHIP=0, PORTAL=1, FACTORY=2, SERVICES=3,
       MAX_ACTORS=560, ACTIVE=900, WINDOW=300, VIEWERS=4, SPECIES=36 };
typedef struct {
    int f, lane, owner, dies;
    float x, y, speed;
} Walker;
typedef struct {
    int waiting, f, kind, viewer, unload, loss, total, mounted;
    int requested_at[32];
    unsigned ticket, source, zone;
    float pos[3];
} Delivery;
typedef struct {
    int roster[SPECIES],first, quiet, intervals[ACTIVE+1], n, visible, births, deaths, placed, no_anchor;
    int nearest[ACTIVE];
} Observer;
typedef struct {
    int pack, difficulty, native, urban, count, seed, alternate, split, episode;
    int t, grace, next, last, ship_next[3], global_cd, last_arrival[3];
    int slots[3][2], actors, allies, serial;
    int live[3], outside[3], owned[3], inflight[3], dead_descriptors[3][22];
    int asked[3], dispatch[3], arrived[3], interrupted[3], post_loss[3];
    int requests[SPECIES], births[SPECIES], by_source[3], losses[3], director, director_dead;
    int escort_added[3]; /* seats: ordinary fit, partial fit, below ship minimum */
    int dry_room, dry_added[2]; /* seats from eligible 6 and 7 member openings */
    int denied_small[3], denied_cooldown[3], denied_full[3], placement[3], attempts[3];
    int age[3], absent[3], n_full, peak_walk, peak_pending, peak_total, peak_queue, peak_credit;
    int ceiling, raw_gap[3], raw_max[3], service_gap[3], service_max[3], denied_by_view[4][3];
    int virtual_target, count_live[ACTIVE], cumulative_live[3];
    int physical_delay[64], placement_units[3], cap_fault, invalid;
    double shares[3][ACTIVE];
    Walker active[MAX_ACTORS];
    Observer viewers[VIEWERS];
    Delivery tickets[32];
} Population;
static Population s;
static FILE* events;
/* G05 offline candidate only. No launcher or production flag. */
static int experimental;
static const float pack_pos[4][2] = {{-240,-210},{240,210},{-240,210},{240,-210}};
static int smaller(int a,int b){return a<b?a:b;}
static int larger(int a,int b){return a>b?a:b;}
static int sum3(const int v[3]) {return v[0]+v[1]+v[2];}

/* Counter-keyed exogenous streams. No previous draw, pack or ratio in the key.
 * Changing one planner branch cannot shift another minute's world hazards. */
static uint32_t draw32(int stream,int index)
{
    uint32_t x=(uint32_t)s.seed*0x9e3779b9u+(uint32_t)s.episode*0x755643bbu+
               (uint32_t)s.t*0x85ebca6bu+(uint32_t)stream*0xc2b2ae35u+
               (uint32_t)index*0x27d4eb2du;
    x^=x>>16; x*=0x7feb352du; x^=x>>15; x*=0x846ca68bu; return x^(x>>16);
}
static float unit(int stream,int index) {return (float)(draw32(stream,index)>>8)*(1.f/16777216.f);}
static float view(int v,int axis){return pack_pos[v][axis]*(s.split?1.f:.025f);}
static void audit(const char* event,const Delivery* d,int row,int ordinal)
{
    if (events) fprintf(events,"%d,%d,%s,%u,%u,%d,%d,%d,%d,%d,%.2f,%.2f\n",
        s.episode,s.t,event,d->ticket,d->source,ordinal,d->kind,d->f,row,d->viewer,d->pos[0],d->pos[1]);
}
static int commitments(void) {return s.actors+s.allies+sum3(s.inflight);}
static void insert_actor(int f,int viewer,int owner,float x,float y,int key)
{
    if (s.actors>=MAX_ACTORS){s.cap_fault++;return;}
    Walker* a=&s.active[s.actors++];
    *a=(Walker){f,viewer,owner,0,x,y,1.5f+unit(16,key)*2.8f};
    /* Survival is a scenario assumption. Friendly support and additional
     * players change exposure. No kill credit or functional AI is inferred. */
    float ttl=(s.pack==0?89.f:103.f)/(1.f+.14f*(s.count-1));
    a->dies=s.t+8+(int)(-logf(.0001f+.9999f*unit(17,key))*ttl);
    ++s.live[f];
    if(owner) {++s.owned[f]; ++s.viewers[viewer].births;}
    else {++s.director; ++s.outside[f];}
}
static void environment(void)
{
    for(int f=0;f<3;f++)s.dead_descriptors[f][s.t%22]=0;
    for(int i=s.actors-1;i>=0;i--){
        Walker* a=&s.active[i];
        if(s.t>=a->dies){
            s.live[a->f]--;s.dead_descriptors[a->f][s.t%22]++;
            if(a->owner){--s.owned[a->f];s.losses[a->f]++;s.viewers[a->lane].deaths++;}
            else {s.outside[a->f]--;s.director_dead++;}
            *a=s.active[--s.actors];
            continue;
        }
        float dx=view(a->lane,0)-a->x,dy=view(a->lane,1)-a->y;
        float dist=sqrtf(dx*dx+dy*dy);
        if(dist>6.f){float r=a->speed/dist; a->x+=dx*r; a->y+=dy*r;}
    }
    /* Dec 6 native patrol rates and periodic additions, external to Chaos. */
    const float rates[]={.48f,.52f,.58f};
    int n=s.t==0 ? 40 : (unit(1,0)<rates[s.native])+(s.t%48==0?8:0);
    int native_cap=s.difficulty==12?92:74;
    for(int i=0;i<n && s.outside[s.native]<native_cap && commitments()<480;i++){
        int lane=(int)(draw32(2,i)%s.count);
        float angle=6.2831853f*unit(3,i), radius=55+150*unit(4,i);
        insert_actor(s.native,lane,0,view(lane,0)+cosf(angle)*radius,view(lane,1)+sinf(angle)*radius,i);
    }
}
static void sample(void)
{
    int t=s.t-s.grace;
    if(t<0)return;
    s.count_live[t]=s.actors;
    for(int f=0;f<3;f++){
        s.shares[f][t]=s.live[f]/(double)larger(1,s.actors);
        s.cumulative_live[f]+=s.live[f];
    }
    for(int v=0;v<s.count;v++){
        Observer* o=&s.viewers[v];
        float nearest=1e12f;
        for(int i=0;i<s.actors;i++){
            const Walker* a=&s.active[i];
            float dx=a->x-view(v,0), dy=a->y-view(v,1);
            float ds=dx*dx+dy*dy;
            if(ds<nearest)nearest=ds;
        }
        o->nearest[t]=nearest>=1e11f?-1:(int)sqrtf(nearest);
        /* Contact proxy only. In urban cells, deterministic occlusion at a
         * block face is shared across 8s, never an arrival permission. */
        int contact=nearest<=(s.urban?40.f*40.f:60.f*60.f);
        if(s.urban && nearest>18.f*18.f){
            uint32_t x=(uint32_t)(s.seed+v*71+s.episode*10007+t/8)*2654435761u;
            if(x%100<24)contact=0;
        }
        if(contact){
            if(o->first<0)o->first=t;
            else if(o->quiet>0){o->intervals[o->n++]=o->quiet;}
            o->quiet=0;
            ++o->visible;
        }else ++o->quiet;
    }
}
/* The real cargo TTL and ratio accounting run only on the solo lane. */
static int cargo_debt(void){
    if(s.difficulty!=12 || s.count>1)return 0;
    ChaosExpireD12CargoWindows(clock_state.age);
    return 2*(int)(g_d12_cargo_troops[0]+g_d12_cargo_troops[1]);
}
static int view_policy(int known[3],int possible[3],int deferred[3],int room[3])
{
    int walking=commitments()+cargo_debt();
    ChaosEvidence owned={0};
    int planned[3];
    for(int f=0;f<3;f++){
        int raw=s.live[f];
        if(s.count>1 && s.difficulty==12)
            for(int i=0;i<22;i++)raw+=s.dead_descriptors[f][i];
        known[f]=possible[f]=raw;
        deferred[f]=s.inflight[f];
        if(s.count==1 && s.difficulty==12)
            deferred[f]=larger(deferred[f],(int)D12ActiveCargoRatioTroops(f));
        planned[f]=raw+deferred[f];
        owned.live[f]=s.owned[f]+s.inflight[f];
        owned.total_live+=owned.live[f];
    }
    int ready=0;
    for(int f=0;f<3;f++){
        if(s.difficulty==11){
            ChaosConfig cfg; ChaosEvidence copy;
            room[f]=ChaosNormalAdaptiveAdmission(&config,&owned,planned,s.native,f,&cfg,&copy);
        }else{
            room[f]=s.alternate?ChaosD12RatioRoom(s.native,known,possible,deferred,f):
                ChaosD12CloneWarsRatioRoom(s.native,known,possible,deferred,f,walking);
            room[f]=smaller(room[f],config.faction_cap-s.live[f]-s.inflight[f]);
        }
        if(room[f]>0)ready|=1<<f;
    }
    s.dry_room=0;
    if(s.difficulty==12 && s.count==1 && !s.alternate && s.native!=BUG &&
       ChaosD12DryBreachAllowed(s.native,known,possible,deferred,walking,room[BUG])){
        g_last_faction_diegetic_age[BUG]=s.last_arrival[BUG];
        if(ChaosDryBreachIdle(g_mission_epoch))s.dry_room=room[BUG];
    }
    if(s.difficulty==11)return ChaosChooseNormalPopulationTarget(s.native,planned,ready,s.last);
    if(s.alternate)return ChaosD12RatioChoose(s.native,known,possible,deferred,ready,s.last);
    return ChaosD12CloneWarsRatioChoose(s.native,known,possible,deferred,ready,s.last,walking);
}

static int minimum_batch(int f){
    if(s.difficulty==11)return 1;
    if(f==BUG){
        if(s.dry_room)return s.dry_room;
        if(experimental && s.alternate && f!=s.native && !s.live[f] &&
           s.t-s.last_arrival[f]>=CHAOS_DIEGETIC_DRY_SPELL_S)
            return CHAOS_DIEGETIC_DRY_SPELL_SHIP_BATCH;
        return CHAOS_DIEGETIC_MIN_BREACH_BATCH;
    }
    return s.t-s.last_arrival[f]>=CHAOS_DIEGETIC_DRY_SPELL_S ?
        CHAOS_DIEGETIC_DRY_SPELL_SHIP_BATCH : CHAOS_DIEGETIC_MIN_SHIP_BATCH;
}
/* Model an ordinary solo surge poll, never a timer or explicit order.
 * One hull per ticket. The first min(6,original) jobs proxy its mounted
 * cargo. Only the remainder consume the 14 touchdown escort positions.
 * The real descent cutoff precedes the model's delayed actor unload. */
static int attach_escorts(int f,int requested){
    if(s.difficulty!=12 || s.count!=1 || s.alternate ||
       f==s.native || f==BUG || requested<=0 ||
       !ChaosSpareEscortScope((uintptr_t)g_arena_game,f,g_mission_epoch))return 0;
    for(int i=0;i<32;i++){
        Delivery* d=s.tickets+i;
        if(!d->waiting || d->f!=f || d->kind!=SHIP || d->waiting!=d->total)continue;
        ChaosActiveDropZone* dz=ChaosFindDropZone(d->zone);
        if(!dz || !dz->ship_bound || dz->ship_eid!=d->source || dz->cancelled ||
           dz->touchdown_verified || dz->faction!=f || !isfinite(dz->opened_age) ||
           !isfinite(dz->touchdown_age) || s.t<dz->opened_age ||
           s.t+.35>=dz->touchdown_age || !EntityAlive(d->source,NULL))continue;
        /* The driver's landing queue proxies cargo and escorts together.
         * ChaosRemainingEscortSeats() would charge mounted seats twice. */
        int spare=14-(d->total-d->mounted);
        if(spare<=0)continue;
        int want=smaller(requested,6), n=smaller(spare,want);
        int route=requested<minimum_batch(f)?2:n<want?1:0;
        int rows[32]={0};
        g_prng_state=draw32(10,f);
        CHECK(ChaosPickPlatoonRows(f,12,n,rows)==n && d->total+n<=20);
        for(int j=0;j<n;j++){
            int k=d->total+j;
            d->requested_at[k]=s.t;
            ChaosSpawnJob job={0};
            ChaosStampPassenger(&job);
            job.faction=(uint8_t)f;job.not_before=d->unload;
            memcpy(job.pos,d->pos,sizeof d->pos);
            job.delivery_kind=CHAOS_DELIVERY_DROPZONE_ESCORT;job.drop_zone_id=d->zone;
            job.row_slot=(uint8_t)rows[j];
            job.flags=(d->ticket<<10)|(i<<5)|k;
            CHECK(ChaosSpawnQueuePush(&g_spawn_queue,&job));
            CHECK(rows[j]>=0 && rows[j]<CHAOS_CURATED_PER_FACTION && g_rosters[f][rows[j]].valid);
            s.requests[f*CHAOS_CURATED_PER_FACTION+rows[j]]++;
            audit("request",d,rows[j],k);
            audit("dispatch",d,rows[j],k);
        }
        d->total+=n;d->waiting+=n;
        s.asked[f]+=n;s.dispatch[f]+=n;s.inflight[f]+=n;s.escort_added[route]+=n;
        s.last_arrival[f]=s.t;s.last=f;
        return n;
    }
    return 0;
}
static void propose(int f,int room,int* added)
{
    if(f<0 || room<1)return;
    int n=s.difficulty==12?12+(int)(draw32(7,f)%7):4;
    if(f==s.native && !s.alternate && s.difficulty==12)n=smaller(n,CHAOS_D12_CW_NATIVE_REINFORCE_BATCH);
    /* Solo Bug maps share three ship slots across both foreign factions.
     * Reuse the existing 24-seat wave budget if room is already positive. */
    if(experimental && s.difficulty==12 && s.count==1 && s.native==BUG && f!=BUG && !s.alternate)
        n=smaller(24,n+6);
    n=smaller(n,room);
    int lane=draw32(9,f)%s.count;
    int capacity=s.ceiling-commitments()-cargo_debt();
    if(capacity<minimum_batch(f)){s.denied_full[f]++;s.denied_by_view[lane][2]++;return;}
    n=smaller(capacity,n);
    if(n<minimum_batch(f)){
        *added=attach_escorts(f,n);
        if(!*added){s.denied_small[f]++;s.denied_by_view[lane][0]++;}
        return;
    }
    int kind=f==BUG?PORTAL:SHIP, free_slot=-1;
    if(kind==SHIP && s.difficulty==12){
        int busy=0;
        for(int j=0;j<2;j++)for(int k=0;k<2;k++)
            if(s.slots[j][k]>s.t)busy++;else if(f==j)free_slot=k;
        if(ChaosHoldNativeBotTransport(s.native,f,s.count==1,!s.alternate) ||
           free_slot<0 || busy>=CHAOS_D12_MAX_GLOBAL_CARGO_SHIPS ||
           (!s.alternate && (s.ship_next[f]>s.t || s.global_cd>s.t))){
            if(f==s.native && unit(14,f)<.35f)kind=FACTORY;
            else {
                *added=attach_escorts(f,n);
                if(!*added){s.denied_cooldown[f]++;s.denied_by_view[lane][1]++;}
                return;
            }
        }
    }
    int idx=0;
    while(idx<32 && s.tickets[idx].waiting)idx++;
    CHECK(idx<32);
    Delivery* d=s.tickets+idx;
    memset(d,0,sizeof *d);
    d->viewer=lane; d->kind=kind; d->f=f;
    d->ticket=++s.serial; d->source=(s.episode+1)*1000000+32*d->ticket+idx;
    float r=75+75*unit(5,f), a=6.2831853f*unit(6,f);
    d->pos[0]=view(lane,0)+r*cosf(a);d->pos[1]=view(lane,1)+r*sinf(a);d->pos[2]=5;
    int rows[32]={0};
    g_prng_state=draw32(10,f);
    CHECK(ChaosPickPlatoonRows(f,s.difficulty,n,rows)==n);
    s.attempts[kind]++;s.asked[f]+=n;
    for(int i=0;i<n;i++){
        CHECK(rows[i]>=0 && rows[i]<CHAOS_CURATED_PER_FACTION && g_rosters[f][rows[i]].valid);
        s.requests[f*CHAOS_CURATED_PER_FACTION+rows[i]]++;
        audit("request",d,rows[i],i);
    }
    if(unit(11,f)<(s.urban?.04f:.02f)){
        ++s.placement[kind];++s.viewers[lane].no_anchor;s.placement_units[f]+=n;
        for(int i=0;i<n;i++)audit("blocked",d,rows[i],i);
        return;
    }
    ++s.viewers[lane].placed;
    d->total=d->waiting=n;
    d->unload=s.t+(kind==SHIP?(f==BOT?7:13):1);
    if(kind==SHIP){
        float u=unit(12,f);
        d->loss=u<.06f?1:u<.12f?2:0;
        if(s.difficulty==12){
            if(s.count==1){
                int seats=smaller(n,6);
                d->mounted=seats;
                s.slots[f][free_slot]=s.t+CHAOS_D12_CARGO_WINDOW_TTL_S;
                g_d12_cargo_slot_until[f][free_slot]=s.slots[f][free_slot];
                g_d12_cargo_slot_troops[f][free_slot]=seats;
                g_d12_cargo_troops[f]+=seats;
                g_d12_cargo_calls[f]++;
                g_d12_cargo_ratio_seen[f]=g_d12_cargo_troops[f];
                g_d12_cargo_ratio_until[f]=s.t+CHAOS_TRANSPORT_TIMEOUT_S;
                g_d12_cargo_ratio_expired[f]=0;
            }else s.slots[f][free_slot]=d->unload;
            s.ship_next[f]=s.t+CHAOS_D12_CW_TRANSPORT_CD_S;
            s.global_cd=s.t+CHAOS_D12_CW_TRANSPORT_GLOBAL_STAGGER_S;
        }
    }
    ChaosSpawnJob job={0};
    ChaosStampPassenger(&job);
    job.faction=(uint8_t)f;job.not_before=d->unload;
    memcpy(job.pos,d->pos,sizeof d->pos);
    FixtureTransform(d->source,d->pos);
    if(kind==SHIP){
        /* Proxy the whole manifest using the actual escort touchdown gate.
         * Passenger mount callbacks require separate engine observation. */
        ChaosActiveDropZone* dz=ChaosOpenDropZone(f,d->source,0,d->pos,d->pos);
        CHECK(dz!=NULL);
        d->zone=dz->id;
        job.delivery_kind=CHAOS_DELIVERY_DROPZONE_ESCORT;job.drop_zone_id=dz->id;
    }else if(kind==FACTORY){
        job.delivery_kind=CHAOS_DELIVERY_OUTPOST;job.outpost_eid=d->source;
    }else{
        ChaosActiveBugBreach* b=NULL;
        for(int i=0;i<CHAOS_MAX_BUG_BREACHES;i++)if(!g_bug_breaches[i].id){b=g_bug_breaches+i;break;}
        CHECK(b!=NULL);
        b->id=d->ticket;b->portal=d->source;b->opened=s.t;b->bursts=1;
        memcpy(b->anchor,d->pos,sizeof d->pos);
        job.delivery_kind=CHAOS_DELIVERY_BREACH;job.breach_id=b->id;
    }
    for(int i=0;i<n;i++){
        d->requested_at[i]=s.t;
        job.row_slot=(uint8_t)rows[i];
        job.flags=(d->ticket<<10)|(idx<<5)|i;
        if(kind==PORTAL)job.not_before=d->unload+i/5;
        CHECK(ChaosSpawnQueuePush(&g_spawn_queue,&job));
        audit("dispatch",d,rows[i],i);
    }
    if(f==BUG && s.dry_room){
        CHECK(n==s.dry_room && n>=6 && n<=7);
        s.dry_added[n-6]+=n;
    }
    s.dispatch[f]+=n;s.inflight[f]+=n;*added=n;
    s.last_arrival[f]=s.t;
    if(f!=s.native)s.last=f;
}
static void deliver(void){
    ChaosSpawnJob job;
    uintptr_t game=(uintptr_t)g_arena_game;
    unsigned limit=g_spawn_queue.count;
    while(limit-- && ChaosSpawnQueuePopEligible(&g_spawn_queue,1,s.t,&job)){
        Delivery* d=s.tickets+((job.flags>>5)&31);
        int f=d->f,row=job.row_slot,idx=job.flags&31;
        CHECK(d->ticket==(job.flags>>10) && d->waiting>0 && f==job.faction && idx<d->total);
        if(job.not_before>s.t){CHECK(ChaosSpawnQueuePush(&g_spawn_queue,&job));continue;}
        ChaosActiveDropZone* dz=ChaosFindDropZone(job.drop_zone_id);
        ChaosActiveBugBreach* b=ChaosFindBreach(job.breach_id);
        int verified=ChaosJobHasPhysicalSource(game,&job);
        if(d->kind==SHIP){
            float ship[3]={0};
            verified=verified && dz && d->source==dz->ship_eid && EntityAlive(d->source,NULL) &&
                EntityPosition(game,d->source,ship) && ChaosNearSource(ship,dz->lz_pos,18.f,60.f) &&
                ship[2]>=dz->lz_pos[2]-6.f;
        }
        if(d->kind==PORTAL) verified=verified && b && d->source==b->portal && ChaosVerifyBreachSource(game,b);
        if(d->kind==FACTORY)verified=verified && d->source==job.outpost_eid;
        s.inflight[f]--;--d->waiting;
        if(!verified || d->loss==1){
            if(!verified)++s.invalid;
            ++s.interrupted[f];
            audit(verified?"pre_loss":"unverified",d,row,idx);
        }else{
            ++s.viewers[d->viewer].roster[f*CHAOS_CURATED_PER_FACTION+row];
            ++s.by_source[d->kind];++s.arrived[f];++s.births[f*CHAOS_CURATED_PER_FACTION+row];
            CHECK(d->requested_at[idx]<=s.t);
            ++s.physical_delay[smaller(63,s.t-d->requested_at[idx])];
            insert_actor(f,d->viewer,1,d->pos[0],d->pos[1],100+f*32+idx);
            if(d->loss==2)++s.post_loss[f];
            audit(d->loss==2?"birth_post_loss":"birth",d,row,idx);
        }
        if(!d->waiting){
            if(b)memset(b,0,sizeof *b);
            if(dz)memset(dz,0,sizeof *dz);
        }
    }
}
static void plan(void){
    int known[3], possible[3], deferred[3], room[3], added=0;
    int choice=view_policy(known,possible,deferred,room);
    s.peak_credit=larger(s.peak_credit,sum3(deferred)-sum3(s.inflight));
    int spare=s.ceiling-commitments()-cargo_debt();
    if(spare<=0)s.n_full++;
    for(int f=0;f<3;f++){
        int raw=room[f]>0 && spare>0 && !s.live[f];
        int capable=raw && room[f]>=minimum_batch(f) && spare>=minimum_batch(f);
        s.raw_gap[f]=raw?s.raw_gap[f]+1:0;
        s.service_gap[f]=capable?s.service_gap[f]+1:0;
        s.raw_max[f]=larger(s.raw_max[f],s.raw_gap[f]);
        s.service_max[f]=larger(s.service_max[f],s.service_gap[f]);
        s.age[f]=s.live[f]?0:s.age[f]+1;s.absent[f]=larger(s.absent[f],s.age[f]);
    }
    if(s.t<s.next)return;
    if(s.difficulty==11)s.next=s.t+ChaosNormalCatchupDelay(&config);
    else if((s.t-s.grace)%21==20)return; /* 20 polls per 21 seconds */
    if(choice<0)return;
    propose(choice,room[choice],&added);
    if(!added && s.difficulty==12 && choice!=s.native){
        int other=3-choice-s.native;
        propose(other,room[other],&added);
    }
}

static void vector(const char* label,const int* data,int len){
    printf(",\"%s\":[",label);
    for(int i=0;i<len;i++)printf("%s%d",i?",":"",data[i]);
    printf("]");
}
static int cmp_double(const void* a,const void* b){
    double x=*(const double*)a,y=*(const double*)b;
    return (x>y)-(x<y);
}
static void report(void){
    printf("{\"version\":\"%s\",\"case\":[%d,%d,%d,%d,%d,%d,%d,%d,%d]",CHAOS_MOD_VERSION,
        s.pack,s.difficulty,s.native,s.urban,s.count,s.seed,s.alternate,s.split,s.episode);
    printf(",\"grace\":%d,\"virtual_target\":%d,\"allies\":%d,\"ceiling\":%d,\"peak_walk\":%d,"
           "\"peak_commit\":%d,\"peak_queue\":%d,\"peak_credit\":%d,\"full_seconds\":%d,\"invalid\":%d,"
           "\"cap_fault\":%d,\"director\":%d,\"director_dead\":%d",
           s.grace,s.virtual_target,s.allies,s.ceiling,s.peak_walk,s.peak_total,s.peak_queue,s.peak_credit,
           s.n_full,s.invalid,s.cap_fault,s.director,s.director_dead);
#define V(a) vector(#a,s.a,sizeof s.a/sizeof(int))
    V(escort_added);V(dry_added);V(live);V(owned);V(outside);V(inflight);V(asked);V(placement_units);V(dispatch);V(arrived);V(interrupted);
    V(post_loss);V(requests);V(births);V(by_source);V(losses);V(denied_small);V(denied_cooldown);V(denied_full);
    V(placement);V(attempts);V(absent);V(raw_max);V(service_max);V(cumulative_live);V(physical_delay);
#undef V
    printf(",\"windows\":[");
    for(int i=0;i<ACTIVE;i+=WINDOW){
        int low=0;
        for(int j=i;j<i+WINDOW;j++)low+=s.count_live[j]<30;
        printf("%s[%d",i?",":"",low);
        for(int f=0;f<3;f++){
            double* w=s.shares[f]+i;
            qsort(w,WINDOW,sizeof(double),cmp_double);
            printf(",%.6f",(w[WINDOW/2-1]+w[WINDOW/2])*.5);
        }
        printf("]");
    }
    printf("],\"viewers\":[");
    for(int v=0;v<s.count;v++){
        Observer* o=s.viewers+v;
        printf("%s{\"first\":%d,\"trailing\":%d,\"visible\":%d,\"births\":%d,\"deaths\":%d,"
               "\"placed\":%d,\"blocked\":%d",v?",":"",o->first,o->quiet,o->visible,o->births,o->deaths,o->placed,o->no_anchor);
        vector("roster",o->roster,SPECIES);
        vector("denied",s.denied_by_view[v],3);
        vector("quiet",o->intervals,o->n);
        int hist[67]={0};
        for(int j=0;j<ACTIVE;j++)hist[o->nearest[j]<0?66:smaller(65,o->nearest[j]/5)]++;
        vector("nearest5m",hist,67);printf("}");
    }
    puts("]}");
}
static void simulate(int pack,int diff,int native,int urban,int count,int seed,int alternate,int split,int episode){
    memset(&s,0,sizeof s);
    s.pack=pack;s.difficulty=diff;s.native=native;s.urban=urban;s.count=count;
    s.seed=seed;s.alternate=alternate;s.split=split;s.episode=episode;
    memset(g_drop_zones,0,sizeof g_drop_zones);
    memset(g_bug_breaches,0,sizeof g_bug_breaches);
    memset(g_d12_cargo_slot_until,0,sizeof g_d12_cargo_slot_until);
    memset(g_d12_cargo_slot_troops,0,sizeof g_d12_cargo_slot_troops);
    memset(g_d12_cargo_troops,0,sizeof g_d12_cargo_troops);
    memset(g_d12_cargo_calls,0,sizeof g_d12_cargo_calls);
    memset(g_d12_cargo_ratio_until,0,sizeof g_d12_cargo_ratio_until);
    memset(g_d12_cargo_ratio_seen,0,sizeof g_d12_cargo_ratio_seen);
    memset(g_d12_cargo_ratio_expired,0,sizeof g_d12_cargo_ratio_expired);
    g_drop_zone_sequence=0;
    ChaosSpawnQueueReset(&g_spawn_queue);
    g_host_opts=cd_host_options_defaults();
    g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
    g_host_opts.loaded_from_file=1;
    g_host_opts.active_mode=pack?CD_MODE_EMPIRE:CD_MODE_CLONES;
    g_native_faction=native;g_coop_seen_in_mission=count>1;
    role=count>1?HF_SESSION_HOST:HF_SESSION_SOLO;
    alias_level[CD_LG_DIFFICULTY_OFF]=(uint8_t)diff;
    ChaosConfig defaults=ChaosDefaults();
    ChaosApplyHostIntensity(&config,&defaults,cd_effective_chaos_for_difficulty(&g_host_opts,diff));
    if(diff==12)config.faction_cap=420;
    s.virtual_target=UltrakillTargetVirtualUnitsForDiff(&g_host_opts,diff);
    s.ceiling=smaller(UltrakillTargetRealAiCap(&g_host_opts,count>1),UK_MAX_WALKING_AI_CAP-UK_DROPSHIP_WALKING_RESERVE);
    s.grace=diff==12 && count==1?30:config.grace;
    s.allies=pack?0:12;
    s.next=s.grace;s.last=-1;
    for(int v=0;v<count;v++)s.viewers[v].first=-1;
    for(s.t=0;s.t<s.grace+ACTIVE;s.t++){
        clock_state.age=s.t;
        environment();
        deliver();
        if(s.t>=s.grace)plan();
        sample();
        s.peak_walk=larger(s.peak_walk,s.actors+s.allies);
        s.peak_total=larger(s.peak_total,commitments()+cargo_debt());
        s.peak_queue=larger(s.peak_queue,g_spawn_queue.count);
        CHECK(sum3(s.inflight)==(int)g_spawn_queue.count);
        CHECK(sum3(s.live)==s.actors);
        if(commitments()+cargo_debt()>s.ceiling || (diff==11 && sum3(s.owned)+sum3(s.inflight)>64))s.cap_fault++;
    }
    report();
}

static int no_source(uint32_t unused){(void)unused;return 0;}
static void fault_cases(void){
    uintptr_t game=(uintptr_t)g_arena_game;
    ChaosSpawnJob job={0};
    ChaosStampPassenger(&job);
    float moved[3]={100,100,5};
    clock_state.age=80;
    job.pos[0]=15;job.pos[1]=28;job.pos[2]=5;
    CHECK(!ChaosJobHasPhysicalSource(game,&job));
    job.delivery_kind=CHAOS_DELIVERY_OUTPOST;job.outpost_eid=75;
    FixtureTransform(75,job.pos);
    CHECK(ChaosJobHasPhysicalSource(game,&job));
    FixtureTransform(75,moved);
    CHECK(!ChaosJobHasPhysicalSource(game,&job));
    FixtureTransform(75,job.pos);
    int (*saved_alive)(uint32_t)=g_mock.alive_override;
    g_mock.alive_override=no_source;
    CHECK(!ChaosJobHasPhysicalSource(game,&job));
    g_mock.alive_override=saved_alive;
    FixtureTransform(75+(1u<<22),job.pos);
    CHECK(!ChaosJobHasPhysicalSource(game,&job));
    ChaosActiveBugBreach* b=&g_bug_breaches[0];
    b->id=91;b->portal=88;b->opened=80;
    memcpy(b->anchor,job.pos,12);
    job.outpost_eid=0;job.faction=BUG;job.delivery_kind=CHAOS_DELIVERY_BREACH;job.breach_id=91;
    FixtureTransform(b->portal,job.pos);
    CHECK(ChaosJobHasPhysicalSource(game,&job) && ChaosVerifyBreachSource(game,b));
    FixtureTransform(b->portal,moved);
    CHECK(!ChaosVerifyBreachSource(game,b));
    g_mock.alive_override=no_source;CHECK(!ChaosVerifyBreachSource(game,b));
    g_mock.alive_override=saved_alive;
    FixtureTransform(b->portal,job.pos);
    clock_state.age=94;
    CHECK(!ChaosVerifyBreachSource(game,b));
    memset(b,0,sizeof *b);
    CHECK(!ChaosJobHasPhysicalSource(game,&job));
    puts("PASS raw, factory moved/vanished/recycled, breach moved/dead/expired/cleared");

    /* Explicit delivery failures. Test the same queue used by the matrix. */
    memset(&s,0,sizeof s);s.count=1;s.seed=13;s.difficulty=12;s.native=BUG;s.t=94;s.ceiling=546;
    ChaosSpawnQueueReset(&g_spawn_queue);
    int n=0;
    for(int i=0;!n && i<10;i++){s.seed++;propose(BOT,12,&n);}
    CHECK(n==12);s.t+=7;clock_state.age=s.t;
    s.tickets[0].loss=1;deliver();
    CHECK(s.interrupted[0]==12 && !s.actors && !sum3(s.inflight));
    s.t+=60;clock_state.age=s.t;n=0;
    for(int i=0;!n && i<10;i++){s.seed++;propose(BOT,12,&n);}
    CHECK(n==12);s.t+=7;clock_state.age=s.t;
    s.tickets[0].loss=2;deliver();deliver();
    CHECK(s.post_loss[0]==12 && s.actors==12 && !sum3(s.inflight));
    int previous=sum3(s.placement);
    for(int i=0;i<2000 && previous==sum3(s.placement);i++){
        s.seed++;
        if(unit(11,BUG)<.02f){n=0;propose(BUG,12,&n);CHECK(n==0 && !sum3(s.inflight));}
    }
    CHECK(previous<sum3(s.placement));
    puts("PASS blocked anchor, pre-touchdown loss, post-touchdown loss and duplicate drain");

    /* One proxy hull, ordinary fit then partial, no second dispatch,
     * same original loss for all passengers. Also exercise a short request. */
    s.t+=60;clock_state.age=s.t;
    n=0;
    for(int i=0;!n && i<10;i++){s.seed++;propose(BOT,12,&n);}
    CHECK(n==12);
    Delivery* flight=&s.tickets[0];flight->loss=1;
    int original=flight->unload, attempts=s.attempts[SHIP];
    unsigned issued=g_d12_cargo_calls[BOT];
    ++s.t;clock_state.age=s.t;
    CHECK(!attach_escorts(SQ,6));
    s.count=2;CHECK(!attach_escorts(BOT,6));s.count=1;
    s.alternate=1;CHECK(!attach_escorts(BOT,6));s.alternate=0;
    g_mock.alive_override=no_source;CHECK(!attach_escorts(BOT,6));g_mock.alive_override=saved_alive;
    n=0;propose(BOT,12,&n);CHECK(n==6);
    ++s.t;clock_state.age=s.t;
    n=0;propose(BOT,12,&n);CHECK(n==2 && flight->total==20 && !attach_escorts(BOT,6));
    CHECK(s.attempts[SHIP]==attempts && g_d12_cargo_calls[BOT]==issued && flight->unload==original);
    s.t=original;clock_state.age=s.t;deliver();
    CHECK(s.interrupted[BOT]==32 && !sum3(s.inflight) && !g_spawn_queue.count);
    s.t+=60;clock_state.age=s.t;n=0;
    for(int i=0;!n && i<10;i++){s.seed++;propose(BOT,12,&n);}
    CHECK(n==12);
    flight->loss=0;
    int delay6=s.physical_delay[6],delay7=s.physical_delay[7];
    ++s.t;clock_state.age=s.t;
    /* A foreign ship may also be descending on a non-Bug world. */
    s.native=g_native_faction=SQ;
    n=0;propose(BOT,2,&n);CHECK(n==2 && flight->total==14);
    s.t+=3;clock_state.age=s.t;
    CHECK(!attach_escorts(BOT,1) && flight->unload>s.t);
    s.t=flight->unload;clock_state.age=s.t;deliver();
    CHECK(!sum3(s.inflight) && !g_spawn_queue.count);
    CHECK(s.physical_delay[6]==delay6+2 && s.physical_delay[7]==delay7+12);
    puts("PASS same-flight 6+2, small 2, no extra cargo/placement, shared loss and per-seat delay");

    memset(&s,0,sizeof s);s.count=1;s.difficulty=12;s.native=g_native_faction=BOT;
    s.ceiling=546;s.t=90;clock_state.age=s.t;
    memset(g_d12_cargo_slot_until,0,sizeof g_d12_cargo_slot_until);
    memset(g_d12_cargo_slot_troops,0,sizeof g_d12_cargo_slot_troops);
    memset(g_d12_cargo_troops,0,sizeof g_d12_cargo_troops);
    memset(g_d12_cargo_calls,0,sizeof g_d12_cargo_calls);
    config.faction_cap=420;
    s.live[BOT]=60;s.live[SQ]=30;
    int known_live[3],possible_live[3],due[3],room[3];
    for(int shortfall=6;shortfall<=7;shortfall++){
        s.live[BUG]=30-shortfall;s.actors=sum3(s.live);
        s.last_arrival[BUG]=s.t-14;
        view_policy(known_live,possible_live,due,room);
        CHECK(!s.dry_room && minimum_batch(BUG)==8);
        s.last_arrival[BUG]=s.t-15;
        view_policy(known_live,possible_live,due,room);
        CHECK(s.dry_room==shortfall && minimum_batch(BUG)==shortfall);
        s.count=2;view_policy(known_live,possible_live,due,room);CHECK(!s.dry_room);s.count=1;
        s.alternate=1;view_policy(known_live,possible_live,due,room);CHECK(!s.dry_room);s.alternate=0;
    }
    puts("PASS six/seven Bug idle threshold, solo only and alternate excluded");

    memset(&g_owned_alias,0,sizeof g_owned_alias);
    g_owned_alias.enabled=1;
    CdAliasPool* p=&g_owned_alias;
    g_host_opts.loaded_from_file=1;
    g_host_opts.chaos_intensity=CD_CHAOS_CLONE_WARS;
    g_host_opts.theater_preset=CD_THEATER_CLONE_WARS;
    clock_state.age=300;
    CdAliasUnissuedCheckpoint mark=CdAliasCheckpoint(p,BOT);
    CHECK(CdAliasReserveD12(p,BOT,560,420));
    CHECK(!CdAliasCancelUnissued(p,BOT,mark,1));
    CHECK(CdAliasCancelUnissued(p,BOT,mark,0) && !CdAliasOutstanding(p));
    CHECK(!CdAliasCancelUnissued(p,BOT,mark,0));
    for(int i=0;i<420;i++){
        CHECK(CdAliasReserveD12(p,BUG,560,420));
        D12RememberNullPlan(BUG);
    }
    CHECK(!CdAliasReserveD12(p,BUG,560,420));
    for(int i=0;i<140;i++)CHECK(CdAliasReserveD12(p,BOT,560,420));
    CHECK(!CdAliasReserveD12(p,SQ,560,420));
    clock_state.age=359.999;CHECK(!D12AgedNullPlan(BUG));
    for(int i=0;i<3;i++){
        clock_state.age=300+(int[]){61,90,7200}[i];
        CHECK(D12AgedNullPlan(BUG)==420 && CdAliasOutstanding(p)==560);
        CHECK(!CdAliasReserveD12(p,SQ,560,420));
    }
    CHECK(CdAliasBirth(p,BUG,44,11)==1 && CdAliasBirth(p,BUG,44,11)==0);
    CHECK(D12AgedNullPlan(BUG)==419 && CdAliasOutstanding(p)==560);
    CdAliasHealth(p,44,0,3);CHECK(CdAliasOutstanding(p)==560);
    CdAliasDeath(p,44);CdAliasDeath(p,44);CHECK(CdAliasOutstanding(p)==559);
    CHECK(CdAliasReserveD12(p,BUG,560,420));
    CdAliasBoundary(p);
    CHECK(!D12AgedNullPlan(BUG) && CdAliasOutstanding(p)==560 && !CdAliasReserveD12(p,SQ,560,420));
    CHECK(CdAliasBirth(p,BUG,44,12)==-1 && CdAliasOutstanding(p)==560);
    CHECK(CdAliasBirth(p,BUG,44+(1u<<22),13)==1 && CdAliasOutstanding(p)==560);
    CdAliasDeath(p,44+(1u<<22));
    CHECK(CdAliasReserveD12(p,SQ,560,420) && CdAliasBirth(p,SQ,67,14)==1);
    puts("PASS 61/90/7200s NULL, 420/560 saturation, duplicate completion, unissued rollback, map boundary, generation and confirmed resumption");
    memset(p,0,sizeof *p);p->enabled=1;
    for(unsigned i=0;i<CD_ALIAS_IDENTITIES;i++){
        CHECK(CdAliasReserveD12(p,BUG,560,420));
        CHECK(CdAliasBirth(p,BUG,100+i,i)==1);
        CdAliasDeath(p,100+i);
    }
    CdAliasBoundary(p);
    CHECK(!CdAliasOutstanding(p));
#ifdef CD_ALIAS_COMPACT_AT
    CHECK(CdAliasReserveD12(p,BUG,560,420));
    CHECK(CdAliasBirth(p,BUG,100,8)==-1 && !p->blocked && p->pending[BUG]==1);
    CHECK(CdAliasBirth(p,BUG,100+(1u<<22),9)==1);
    for(unsigned i=CD_ALIAS_IDENTITIES;i<25000;++i){
        CHECK(CdAliasReserveD12(p,BUG,560,420));
        CHECK(CdAliasBirth(p,BUG,100+i,i)==1);
        CdAliasDeath(p,100+i);
        CHECK(CdAliasOutstanding(p)==1 && CdAliasFind(p,100+(1u<<22))>=0);
    }
    CHECK(CdAliasBirth(p,SQ,100,10)==-1 && p->blocked);
    memset(p,0,sizeof *p);p->enabled=1;
    CHECK(CdAliasReserveD12(p,SQ,560,420));
    for(unsigned i=1;i<=CD_ALIAS_DEATH_LIMIT;i++)CdAliasDeath(p,i);
    CHECK(!CdAliasCanReserveD12(p,BUG,560,420) && p->pending[SQ]==1);
    printf("PASS 25000 confirmed retirements, exact generation retained. OPEN finite tombstone limit %u\n",
           p->death_count);
#else
    CHECK(!CdAliasCanReserveD12(p,BUG,560,420));
    puts("OPEN exhausted after 4096 identities and deaths");
#endif
}

int main(int argc,char** argv){
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    HfApi api={0};
    api.version=20;api.size=sizeof api;api.build_id=Build;api.mod_folder=Folder;
    api.log=Log;api.set_status=Status;api.subscribe=Subscribe;api.on_game_thread=OnTick;
    api.on=OnEvent;api.session=Session;api.game_state=GameState;api.read=MockRead;api.write=MockWrite;
    api.module_base=MockModuleBase;api.read_code=MockReadCode;api.global=MockGlobal;
    api.load_package=OwnershipLoadPackage;api.function=OwnershipFunction;api.get_live=OwnershipLive;
    api.spawn_explosion=MockSpawnExplosion;api.is_authority=MockIsAuthority;api.entity_of_network=MockEntityOfNetwork;
    hf=&api;ownership_test_api=&api;self=(HfMod*)&ownership_test_api;
    InterlockedExchange(&g_phase,PHASE_ACTIVE);
    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT,12u);
    ResetMockCountersAndModState();
    D12Setup38(60);
    CHECK(CHAOS_CURATED_PER_FACTION*3==SPECIES);
    if(argc==2 && !strcmp(argv[1],"--controls")){fault_cases();return 0;}
    experimental=argc==2 && !strcmp(argv[1],"--experiment");
    if(argc>1 && !experimental){
        events=fopen(argv[1],"w");CHECK(events!=NULL);
        fprintf(events,"episode,second,event,ticket,source,ordinal,producer,faction,row,viewer,x,y\n");
    }
    int p,d,n,u,c,k,a,b,ep;
    while(scanf("%d%d%d%d%d%d%d%d%d",&p,&d,&n,&u,&c,&k,&a,&b,&ep)==9){
        CHECK((unsigned)p<2 && (d==11 || d==12) && (unsigned)n<3 && (unsigned)u<2);
        CHECK((c==1 || c==2 || c==4) && (unsigned)a<2 && (unsigned)b<2 && (unsigned)ep<2 && (unsigned)k<=1000000);
        simulate(p,d,n,u,c,k,a,b,ep);
    }
    if(events)fclose(events);
    return 0;
}

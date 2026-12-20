/* Offline policy experiment. All engine services, visibility and survival are
 * synthetic. Keep this separate from the locked population_matrix adapter. */
#define main fixture_main
#include "chaos_test.c"
#undef main

enum { MOUNTED, ESCORT_RISK, PORTAL, APRON_OPEN, DOOR, BARE_OPEN,
       ESCORT_LOW, APRON_HIDDEN, BARE_HIDDEN, CATEGORIES };
enum { TIMER, SURGE, MARCH, RELIEF };
enum { LIMIT=2400, SHIPS=CHAOS_MAX_DROP_ZONES };
typedef struct {
    int pack,d,native,urban,players,split,duration,seed,sparse;
} Case;

/* Only --monte-carlo supplies a profile. The historical controls and stdin
 * adapter keep their own inputs. Rates below are fractions of opportunities. */
typedef struct {
    const char *name;
    float doors, occlusion, drag, reject;
    int patrol_limit, bursty;
} Biome;
static const Biome biomes[] = {
    {"sparse_desert_mesa", 0, 0, 1, .02f, 12, 0},
    {"dense_jungle", .30f, .35f, .88f, .05f, 0, 0},
    {"urban", .45f, .24f, 1, .08f, 0, 0},
    {"volcanic", .08f, 0, 1, .18f, 0, 1}
};
static const Biome *biome;
enum { MC_CAP = UK_MAX_WALKING_AI_CAP - UK_DROPSHIP_WALKING_RESERVE };
typedef struct {
    int local[3], live[3], arrivals[3], histogram[MC_CAP+1];
    int deficit_seconds, crossings, last_under, swing, prior;
    int hull_attempts, hull_blocks, cooldowns, hulls, gap, last_hull[2];
    int busy[2], global_busy, probe_holds, spaced, small_holds, surplus, dispatches;
    int demands, full_demands, manifests, lost_hulls, window_peak, cargo_peak;
    int bug_peak, relief_dominant, relief_dominant_units, post_guard, scarce;
    int offers, refusals, small_offers, relief_bugs, dominant_adds, over70;
    int terrain, rejected, los, obscured, facilities, available, peak_patrol, peak_em;
} Metrics;
typedef struct {
    int n, mounted, unload, lost, escort_done;
    unsigned id;
    float height;
    int rows[32];
} Flight;
typedef struct {
    int n, next, rows[32];
} Pulse;
typedef struct {
    int near60,near120,contact,quiet,seen;
} Viewer;
typedef struct {
    Case c;
    int t, solo12, host12, allies, last, serial, cap, director, total, pending, issued;
    int live[3],owned[3],booked[3],mounted[3],dead[3],next[3],global_next;
    int peak_walk,peak_commit;
    int combat_delta[LIMIT+2][3], active[3], native_delta[LIMIT+2];
    int active_sum, relief, retry, deficit, nearby, facility;
    ChaosSpawnJob doors[128];
    int door_count;
    int expiry[LIMIT+24][4], gaps[3], longest[3], over90[3], over120[3];
    int categories[CATEGORIES], rows[36], arrived, pop_visible, high, overflow;
    int promoted, closed, lost, peak, sum, foreign, births, deaths;
    float radius, pos[4][3];
    int delta[LIMIT+2][4][2], local[4][2];
    Viewer viewers[4];
    Flight flights[SHIPS];
    Pulse pulses[CHAOS_MAX_BUG_BREACHES];
    Metrics stats;
    HfDifficultySettings row;
} World;
static World w;
static int benchmark, without_floor;
static unsigned cap_violations;
static uintptr_t game;
static int least(int x,int y){return x<y?x:y;}
static int sum(const int* a){return a[0]+a[1]+a[2];}
static void silent_log(HfMod* mod,const char* fmt,...){(void)mod;(void)fmt;}

/* Counter-based streams pair native input across all three levels. */
static unsigned draw(int stream,int index){
    unsigned x=w.c.seed*0x9e3779b9u+w.t*0x85ebca6bu+stream*0xc2b2ae35u+index*0x27d4eb2du;
    x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;return x^(x>>16);
}
static float uniform(int stream,int index){return (draw(stream,index)>>8)*0x1p-24f;}
static float distance2(const float* a,const float* b){
    float x=a[0]-b[0],y=a[1]-b[1];return x*x+y*y;
}
static int closest(const float* pos){
    int v=0;
    for(int i=1;i<w.c.players;i++)if(distance2(pos,w.pos[i])<distance2(pos,w.pos[v]))v=i;
    return v;
}
static int occluded(float d2,int viewer,int id){
    return biome ? d2>75.f*75.f && uniform(30+viewer,id)<biome->occlusion :
                   w.c.urban && uniform(30+viewer,id)<.24f;
}
static int visible(const float* pos,int id){
    for(int i=0;i<w.c.players;i++)
        if(distance2(pos,w.pos[i])<160.f*160.f &&
           !occluded(distance2(pos,w.pos[i]),i,id))return 1;
    return 0;
}
static int ring(float pos[3],float lo,float hi,float clearance,int stream,int id){
    for(int k=0;k<16;k++){
        int key=id*16+k, v=draw(stream,key)%w.c.players;
        if(stream==25 && w.c.d==11)v=(clock_state.attempts+k)%w.c.players;
        float a=6.2831853f*uniform(stream+1,key),r=lo+(hi-lo)*uniform(stream+2,key);
        pos[0]=w.pos[v][0]+r*cosf(a);pos[1]=w.pos[v][1]+r*sinf(a);pos[2]=5;
        if(pos[0]*pos[0]+pos[1]*pos[1]<=w.radius*w.radius &&
           distance2(pos,w.pos[closest(pos)])>=clearance*clearance)return 1;
    }
    return 0;
}

static int terrain_reject(void){
    if(!biome)return (int)(NextRand()%100)<(w.c.urban?4:2);
    int failed=uniform(36,++w.stats.terrain)<biome->reject;
    w.stats.rejected+=failed;
    return failed;
}

/* Straight paths end at the nearest stationary viewer. Intersect the path
 * with each viewer's disks analytically, then prefix-sum the time intervals.
 * Splits are farther apart than the longest possible approach plus 120m. */
static void approach(int f,const float* p,int end,float speed){
    int lane=closest(p);
    float dx=w.pos[lane][0]-p[0],dy=w.pos[lane][1]-p[1],len=sqrtf(dx*dx+dy*dy);
    /* The nearest viewer is also the destination. Count each hostile
     * once on entry into the union of the squad's 260m disks. */
    int begin=w.t+(int)ceilf(fmaxf(len-CHAOS_COMBAT_RADIUS_M,0.f)/speed);
    if(begin<end){w.combat_delta[begin][f]++;w.combat_delta[end][f]--;}
    if(f==w.c.native){
        int local=w.t+(int)ceilf(fmaxf(len-185.f,0.f)/speed);
        if(local<end){w.native_delta[local]++;w.native_delta[end]--;}
    }
    if(len>0){dx/=len;dy/=len;}
    for(int i=0;i<w.c.players;i++){
        if(w.c.split && i!=lane)continue;
        float x=w.pos[i][0]-p[0],y=w.pos[i][1]-p[1];
        float along=x*dx+y*dy, cross=x*dy-y*dx;
        for(int k=0;k<2;k++){
            float r=k?120.f:60.f;
            if(cross*cross>r*r)continue;
            float half=sqrtf(r*r-cross*cross);
            int begin=w.t+(int)ceilf(fmaxf(along-half,0.f)/speed);
            /* All clustered viewers lie inside both circles at path end. */
            if(begin<end){w.delta[begin][i][k]++;w.delta[end][i][k]--;}
        }
    }
}
static void birth(int f,int row,const float* pos,int category,int key){
    int owned=row>=0;
    float ttl=(w.c.pack?103.f:89.f)/(1.f+.14f*(w.c.players-1));
    int end=least(w.c.duration+1,w.t+8+(int)(-logf(.0001f+.9999f*uniform(15,key))*ttl));
    float speed=1.5f+2.8f*uniform(16,key);
    if(biome){
        speed*=biome->drag;
        int lane=closest(pos);
        float d2=distance2(pos,w.pos[lane]);
        /* Cover delays exposure on approach. It never conceals an actor
         * from the geometric combat count or frees a walking slot. */
        if(d2>75.f*75.f){
            ++w.stats.los;
            if(occluded(d2,lane,key)){
                ++w.stats.obscured;
                end=least(w.c.duration+1,end+(int)((sqrtf(d2)-75.f)/speed));
            }
        }
    }
    approach(f,pos,end,speed);
    w.expiry[end][owned?f:3]++;
    w.total++;w.live[f]++;w.births++;
    if(owned){
        CHECK(row<12 && g_rosters[f][row].valid);
        w.rows[12*f+row]++;w.owned[f]++;w.arrived++;w.stats.arrivals[f]++;
        w.booked[f]--;w.pending--;
    }else w.director++;
    w.categories[category]++;
    if(category==BARE_OPEN || category==APRON_OPEN)w.pop_visible++;
}

static void environment(void){
    for(int i=0;i<4;i++){
        int f=i==3?w.c.native:i,n=w.expiry[w.t][i];
        if(i==3)w.director-=n;else w.owned[f]-=n;
        w.live[f]-=n;w.total-=n;w.deaths+=n;w.dead[f]+=n;
        if(w.t>=22)w.dead[f]-=w.expiry[w.t-22][i];
    }
    /* G04 rates and 74 cap are scenario inputs, not engine row dumps.
     * Use actual D12 patrol row and hysteresis with ample free EM slots. */
    int cap=74,interval=48, f=w.c.native;
    /* A nearby door persists for a full 8 x 1.5 s release cycle. Virtual
     * regiments probing the same approach cannot reroll an absent door. */
    if(biome && f!=CHAOS_BUGS && w.t%12==1){
        ++w.stats.facilities;
        w.facility=uniform(42+f,0)<biome->doors;
        w.stats.available+=w.facility;
    }
    if(w.c.d==12){
        int walking=w.total+w.allies,raw=w.live[f]+w.dead[f]+w.booked[f];
        if(walking>=UK_DIRECTOR_VALVE_STOP_WALKING || raw>=240)UltrakillSyncDirectorPatrolValve(1);
        else if(walking<=UK_DIRECTOR_VALVE_RESUME_WALKING && raw<=220)UltrakillSyncDirectorPatrolValve(0);
        w.closed+=g_ultrakill.director_valve_closed;
        cap=w.row.patrol_cap[f];interval=(int)w.row.patrol_interval[f];
    }
    const float rates[]={.48f,.52f,.58f};
    int n=w.t==1?40:(uniform(1,0)<rates[f])+8*(w.t%interval==0);
    if(biome && biome->bursty && w.t>1){
        /* Paired half-interval bursts, then a longer lull at the same
         * nominal patrol frequency. The closed director valve still wins. */
        int phase=w.t%(2*interval);
        n=(uniform(1,0)<rates[f])+8*(phase==0 || phase==interval/2);
    }
    /* One in three volcanic seeds puts the squad on a remote flank:
     * a quarter of the director's usual flow reaches that front. Keep
     * the same open patrol cap, irregular bursts and 8% doors. */
    if(biome && biome->bursty && w.c.seed%3==0)
        n=w.t==1?10:(uniform(1,0)<rates[f]*.25f)+2*(n>=8);
    if(w.c.sparse){
        /* Sparse desert control: at most 12 director troops anywhere
         * on the map. All three difficulties receive identical draws. */
        cap=least(cap,12);
        n=w.t==1?12:(uniform(1,0)<.18f);
    }
    float scale=ChaosCurrentMapScale(game);
    for(int i=0;i<n && w.director<cap && w.total+w.allies+w.pending<w.cap;i++){
        float p[3];
        if(ring(p,55*scale,205*scale,0,2,i) && (!biome || !terrain_reject()))
            birth(f,-1,p,visible(p,i)?BARE_OPEN:BARE_HIDDEN,i);
    }
}

/* Descriptor budget after unrelated map props. Dead actors remain
 * charged for the same 22s as the host raw census. */
static int em_used(void){
    int slots=w.total+w.allies+sum(w.dead)+w.pending;
    for(int i=0;i<CHAOS_MAX_BUG_BREACHES;i++)slots+=g_bug_breaches[i].id!=0;
    for(int i=0;i<SHIPS;i++)slots+=w.flights[i].n!=0;
    if(w.solo12)slots+=2*(g_d12_cargo_troops[0]+g_d12_cargo_troops[1]+ChaosActiveGlobalCargoCalls());
    return slots;
}

/* G04 fixture conventions for ownership and descriptor persistence. */
typedef struct {int raw[3],deferred[3],load,choice;} Census;
static int quota(const Census* v,int f);
static Census census(void){
    Census v={0};
    v.load=w.total+w.allies+w.pending;
    if(w.solo12)v.load+=2*(g_d12_cargo_troops[0]+g_d12_cargo_troops[1]);
    for(int f=0;f<3;f++){
        v.raw[f]=w.live[f]+(w.host12?w.dead[f]:0);
        v.deferred[f]=w.booked[f];
        int extra=w.solo12?(int)D12ActiveCargoRatioTroops(f)-w.mounted[f]:0;
        if(extra>0)v.deferred[f]+=extra;
    }
    if(biome && w.c.d==12 && D12Opening(w.c.native)){
        int room[3];
        for(int f=0;f<3;f++)room[f]=quota(&v,f);
        v.choice=D12OpeningChoice(w.c.native,room,w.last);
        return v;
    }
    unsigned ready=w.solo12?D12LivingCandidates(w.c.native,12,v.raw,7):7;
    v.choice=ChaosD12CloneWarsRatioChooseTier(ChaosWarTier(),w.c.native,v.raw,v.raw,v.deferred,ready,w.last,v.load);
    return v;
}
static int quota(const Census* v,int f){
    int n=ChaosD12CloneWarsRatioRoomTier(ChaosWarTier(),w.c.native,v->raw,v->raw,v->deferred,f,v->load);
    return D12OpeningRoom(w.c.native,f,v->raw[w.c.native],v->raw[f],v->deferred[f],n);
}

/* Manifests wait in the model. On delivery use production offsets, queue,
 * passenger stamps and source validation for each ground job. */
static void enqueue(int f,const int* rows,int n,int kind,unsigned id,const float* p,double due){
    CHECK(!g_spawn_queue.count);
    int breach=kind==CHAOS_DELIVERY_BREACH;
    int accepted=ChaosEnqueueSpecificDiegeticJobs(f,rows,n,breach?0x24u:0x3cu,
        p,w.pos[closest(p)],0,0,kind,breach?id:0,breach?0:id,due);
    CHECK(accepted==n);
}
static ChaosSpawnJob take(int f,int row){
    ChaosSpawnJob j;
    CHECK(ChaosSpawnQueuePopEligible(&g_spawn_queue,1,clock_state.age,&j));
    CHECK(j.faction==f && j.row_slot==row && ChaosJobHasPhysicalSource(game,&j));
    return j;
}
static int escort_risk(float dz,int ordinal){
    int high=dz>14,overflow=ordinal>6;
    w.high+=high;w.overflow+=overflow;
    return high || overflow;
}
static void unload(void){
    for(int i=w.door_count-1;i>=0;i--){
        ChaosSpawnJob job=w.doors[i];
        if(job.not_before>w.t)continue;
        FixtureTransform(job.outpost_eid,job.target);
        CHECK(ChaosJobHasPhysicalSource(game,&job));
        int far_side=distance2(job.pos,w.pos[closest(job.target)])>distance2(job.target,w.pos[closest(job.target)]);
        int kind=far_side?DOOR:visible(job.pos,job.outpost_eid)?APRON_OPEN:APRON_HIDDEN;
        birth(job.faction,job.row_slot,job.pos,kind,3000+job.passenger_id);
        w.doors[i]=w.doors[--w.door_count];
    }
    for(int i=0;i<SHIPS;i++){
        Flight* a=w.flights+i;
        if(!a->n)continue;
        ChaosActiveDropZone* z=ChaosFindDropZone(a->id);
        CHECK(z && z->ship_bound);
        int f=z->faction;
        if(w.t<z->touchdown_age)continue;
        if(a->lost){
            if(biome && w.t<z->opened_age+CHAOS_TRANSPORT_TIMEOUT_S)continue;
            ++w.stats.lost_hulls;
            w.booked[f]-=a->n;w.pending-=a->n;w.lost+=a->n;
        }else{
            /* Descent from the sampled starting height to ground by unload.
             * Poll actual low-hover predicate at 10 Hz, integrate contact at 1 Hz. */
            int escorts=a->n-a->mounted;
            while(a->escort_done<escorts){
                float ship[3];memcpy(ship,z->lz_pos,sizeof ship);
                double now=fmax(w.t-1,z->touchdown_age);
                while(now<=w.t+.0001){
                    ship[2]=z->lz_pos[2]+a->height*fmax(0,(a->unload-now)/(a->unload-z->touchdown_age));
                    if(ChaosHoverReady(z,ship,now))break;
                    now+=.1;
                }
                if(now>w.t+.0001)break;
                CHECK(now>=z->next_escort_age);
                z->next_escort_age=now+.45;
                FixtureTransform(z->ship_eid,ship);
                CHECK(EntityAlive(z->ship_eid,NULL) && EntityPosition(game,z->ship_eid,ship));
                int k=a->mounted+a->escort_done++;
                enqueue(f,a->rows+k,1,CHAOS_DELIVERY_DROPZONE_ESCORT,z->id,z->lz_pos,z->touchdown_age);
                ChaosSpawnJob j=take(f,a->rows[k]);
                int risk=escort_risk(ship[2]-z->lz_pos[2],k+1);
                w.pop_visible+=risk && visible(j.pos,z->id+100);
                birth(f,j.row_slot,j.pos,risk?ESCORT_RISK:ESCORT_LOW,1000+i*32+k);
            }
            if(a->escort_done<escorts)continue;
            if(w.t<a->unload)continue;
            CHECK(a->mounted<=6);
            FixtureTransform(z->ship_eid,z->lz_pos);
            for(int k=0;k<a->mounted;k++)birth(f,a->rows[k],z->lz_pos,MOUNTED,1000+i*32+k);
        }
        w.mounted[f]-=a->mounted;
        memset(a,0,sizeof *a);memset(z,0,sizeof *z);
    }
    for(int i=0;i<CHAOS_MAX_BUG_BREACHES;i++){
        ChaosActiveBugBreach* b=g_bug_breaches+i;
        Pulse* a=w.pulses+i;
        if(!b->id)continue;
        while(a->next<a->n && w.t>=b->opened+.4+3.2*(a->next*3/a->n)){
            FixtureTransform(b->portal,b->anchor);
            CHECK(ChaosVerifyBreachSource(game,b));
            int k=a->next++;
            enqueue(2,a->rows+k,1,CHAOS_DELIVERY_BREACH,b->id,b->anchor,b->opened+.4+3.2*(k*3/a->n));
            ChaosSpawnJob j=take(2,a->rows[k]);
            birth(2,j.row_slot,j.pos,PORTAL,2000+i*32+k);
        }
        if(a->next==a->n)memset(b,0,sizeof *b);
    }
}

/* Mount fixture matches diegetic_spawns53_test.c:45-73. */
static const uint8_t* ship_meta(uint64_t ship){
    static uint8_t meta[16]={[8]=7};
    return ChaosIsTransportResource(ship)?meta:NULL;
}
static const uint8_t* mount_meta(uint64_t unit){
    static uint8_t light[36]={7},heavy[36];
    for(int f=0;f<2;f++)for(int r=6;r<12;r++)
        if(g_rosters[f][r].entity_hash==unit)return heavy;
    return light;
}
static void pick(int f,int n,int* rows){
    CHECK(n>0 && n<=32 && ChaosPickPlatoonRows(f,w.c.d,n,rows)==n);
}
static int ship_batch(int f,int n,int available,const float* p){
    int rows[32],cargo[32],ground[32],m=0,e=0;
    pick(f,n,rows);
    uint64_t ship=f?CHAOS_ENTITY_WARPSHIP:CHAOS_ENTITY_DROPSHIP;
    for(int k=0;k<n;k++){
        if(ChaosUnitCanMountTransport(game,ship,g_rosters[f][rows[k]].entity_hash))cargo[m++]=rows[k];
        else ground[e++]=rows[k];
    }
    if(!m){e--;cargo[m++]=0;}
    int count=(n>=7 && m>=7 && available>=2)?ChaosHullLimit(w.solo12,w.c.native):1;
    m=least(m,ChaosMountedLimit(count,e));
    e=least(e,least(4*count,6*count-m));
    n=m+e;
    int offset=0;
    for(int j=0;j<count;j++){
        int seats=count==2 && !j?(m+1)/2:m-offset;
        int escorts=count==2 && !j?e/2:e;
        int lane=closest(p);
        float lz[3];memcpy(lz,p,sizeof lz);
        if(j){
            float len=sqrtf(distance2(p,w.pos[lane]));
            lz[0]+=16*(p[1]-w.pos[lane][1])/len;
            lz[1]-=16*(p[0]-w.pos[lane][0])/len;
        }
        if(lz[0]*lz[0]+lz[1]*lz[1]>w.radius*w.radius)memcpy(lz,p,sizeof lz);
        unsigned eid=100000+(++w.serial);
        ChaosActiveDropZone* z=ChaosOpenDropZone(f,eid,seats,lz,w.pos[lane]);
        CHECK(z);
        Flight* a=w.flights+(z-g_drop_zones);
        CHECK(!a->n && seats>0 && seats<=6);
        a->id=z->id;a->mounted=seats;a->n=seats+escorts;
        a->lost=uniform(20,eid)<.06f;a->unload=w.t+(f?13:7);
        /* Unknown vertical trajectory. Sample allowed envelope at first drain. */
        a->height=60.f*uniform(21,eid);
        memcpy(a->rows,cargo+offset,seats*sizeof(int));
        memcpy(a->rows+seats,ground+e-escorts,escorts*sizeof(int));
        offset+=seats;e-=escorts;w.mounted[f]+=seats;
        if(w.solo12){
            if(biome){
                g_pending.active=g_pending.is_transport=1;
                g_pending.faction=f;
                ++w.stats.manifests;
            }
            int k=g_d12_cargo_slot_until[f][0]>0;
            CHECK(!g_d12_cargo_slot_until[f][k]);
            g_d12_cargo_slot_until[f][k]=w.t+CHAOS_D12_CARGO_WINDOW_TTL_S;
            g_d12_cargo_slot_troops[f][k]=seats;
            g_d12_cargo_troops[f]+=seats;g_d12_cargo_calls[f]++;
            g_d12_cargo_ratio_seen[f]=g_d12_cargo_troops[f];
            g_d12_cargo_ratio_until[f]=clock_state.age+CHAOS_TRANSPORT_TIMEOUT_S;
            g_d12_cargo_ratio_expired[f]=0;
        }
    }
    w.stats.hulls+=count;
    ++w.stats.dispatches;
    int gap=w.t-w.stats.last_hull[f];
    if(w.stats.last_hull[f] && gap>w.stats.gap)w.stats.gap=gap;
    w.stats.last_hull[f]=w.t;
    w.next[f]=w.t+CHAOS_D12_CW_TRANSPORT_CD_S;
    w.global_next=w.t+CHAOS_D12_CW_TRANSPORT_GLOBAL_STAGGER_S;
    return n;
}

static void apron(int f,int n,unsigned eid,const float* p,const float* site){
    int rows[32];
    pick(f,n,rows);
    enqueue(f,rows,n,CHAOS_DELIVERY_OUTPOST,eid,p,0);
    CHECK(n<=8 && w.door_count+n<=128);
    for(int i=0;i<n;i++){
        ChaosSpawnJob j;
        if(i)CHECK(!ChaosSpawnQueuePopEligible(&g_spawn_queue,1,clock_state.age+1.5*i-.01,&j));
        CHECK(ChaosSpawnQueuePopEligible(&g_spawn_queue,1,clock_state.age+1.5*i,&j));
        CHECK(j.not_before==clock_state.age+1.5*i);
        memcpy(j.target,site,sizeof j.target);
        w.doors[w.door_count++]=j;
    }
}
static int offer(int f,int n,int route,const float* anchor,const Census* v){
    if(f<0 || n<=0)return 0;
    int d12=w.c.d==12;
    if(d12){
        if(route!=RELIEF)n=least(n,quota(v,f));
        if(f!=w.c.native && w.t>=60){
            if(route==RELIEF)n=ChaosForeignRoom(v->raw[f],v->deferred[f],n);
            else if(f==CHAOS_BUGS)n=ChaosCombatLaneRoom(12,w.c.native,f,w.active,v->deferred,n);
        }
        n=least(n,config.faction_cap-w.owned[f]-w.booked[f]);
        n=least(n,w.cap-v->load);
    }
    n=least(n,config.mission_budget-w.arrived-w.pending);
    if(n<=0)return 0;
    float p[3],target[3];
    if(anchor)memcpy(p,anchor,sizeof p);else CHECK(route==SURGE);
    if(f==2){
        if(route==MARCH && !ChaosAnchorValidRange(p,w.pos[closest(p)],w.pos,w.c.players,38,275,38,42))return 0;
        if(d12 && n<CHAOS_DIEGETIC_MIN_BREACH_BATCH &&
           !(route==SURGE && w.solo12 &&
             ChaosD12DryBreachAllowedTier(ChaosWarTier(),w.c.native,v->raw,v->raw,v->deferred,v->load,n) &&
             ChaosDryBreachIdle(g_mission_epoch)))return 0;
        int i=0;
        while(i<CHAOS_MAX_BUG_BREACHES && g_bug_breaches[i].id)i++;
        if(i==CHAOS_MAX_BUG_BREACHES)return 0;
        if(route==SURGE && !FindDiegeticRingAnchor(game,w.pos,w.c.players,75,150,55,
            w.solo12 && w.c.native==0,p,target))return 0;
        if(p[0]*p[0]+p[1]*p[1]>w.radius*w.radius || terrain_reject())return 0;
        ChaosActiveBugBreach* b=g_bug_breaches+i;
        b->id=++w.serial;b->portal=200000+b->id;b->opened=w.t;b->bursts=1;
        memcpy(b->anchor,p,sizeof p);
        Pulse* a=w.pulses+i;
        a->n=n;a->next=0;pick(f,n,a->rows);
        return n;
    }
    int dry=w.t-g_last_faction_diegetic_age[f]>=CHAOS_DIEGETIC_DRY_SPELL_S;
    int small=d12 && n<(dry?CHAOS_DIEGETIC_DRY_SPELL_SHIP_BATCH:CHAOS_DIEGETIC_MIN_SHIP_BATCH);
    int available=0;
    for(int z=0;z<SHIPS;z++)available+=!g_drop_zones[z].id;
    if(route==RELIEF && available!=SHIPS)return 0; /* pending passenger manifest */
    int spare=2;
    if(d12){
        spare=least(2-(int)ChaosActiveFlightShipsForFaction(game,f),
                    (int)CHAOS_D12_MAX_GLOBAL_CARGO_SHIPS-(int)ChaosActiveFlightShipsGlobal(game));
        int cooling=w.t<w.next[f] || w.t<w.global_next;
        int held=ChaosHoldNativeBotTransport(w.c.native,f,w.solo12,1);
        if(!small && !held){
            ++w.stats.demands;
            w.stats.full_demands+=spare<=0;
        }
        if(w.solo12 && w.t>=60){
            int last=w.stats.last_hull[f];
            int global=w.stats.last_hull[1-f];
            if(global<last)global=last;
            int waiting=ChaosCarrierWaiting(w.t,last?last:-1000,global?global:-1000);
            if(waiting && !held){
                int alternate=f==w.c.native && (biome ? w.facility : !w.c.sparse);
                for(int i=0;i<SHIPS;i++){
                    ChaosActiveDropZone *z=g_drop_zones+i;
                    if(z->id && z->faction==f && w.t+.35<z->touchdown_age)alternate=1;
                }
                if(!alternate){
                    if(!small)++w.stats.probe_holds;
                    ChaosScheduleWaveRetry(&clock_state,route==TIMER,f);
                    return 0;
                }
                if(!small){
                    ++w.stats.spaced;
                    cooling=1;
                }
            }
        }
        if(!small && !held){
            w.stats.hull_attempts++;
            w.stats.cooldowns+=cooling;
            w.stats.hull_blocks+=!cooling && spare<=0;
        }
        if(cooling || held)spare=0;
    }
    spare=least(spare,available);
    if(!small && spare>0){
        if(biome && w.solo12){
            int ships=n>=7 && spare>=2 ? ChaosHullLimit(w.solo12,w.c.native) : 1;
            int cost=3*least(n,ships*6)+2*ships;
            if(v->load+cost>w.cap || em_used()+cost>3150-CHAOS_COMBAT_EM_RESERVE)return 0;
        }
        if(route==SURGE && !FindDiegeticRingAnchor(game,w.pos,w.c.players,85,175,65,0,p,target))return 0;
        if(p[0]*p[0]+p[1]*p[1]>w.radius*w.radius || terrain_reject())return 0;
        return ship_batch(f,n,w.solo12 && w.t>=60 ? 1 : spare,p);
    }
    if(route==SURGE || n<=6){
        int partial=route==SURGE && w.solo12 && ChaosSpareEscortScope(game,f,g_mission_epoch);
        for(int i=0;i<SHIPS;i++){
            Flight* a=w.flights+i;
            ChaosActiveDropZone* z=g_drop_zones+i;
            if(!a->n || z->faction!=f || w.t+.35>=z->touchdown_age ||
               (anchor && distance2(p,z->lz_pos)>95*95))continue;
            int room=least(4-(a->n-a->mounted),6-a->n),count=least(n,4);
            if(room<=0 || ((small || count>room) && !partial))continue;
            count=least(count,room);
            CHECK(a->n+count<=32);
            pick(f,count,a->rows+a->n);a->n+=count;
            return count;
        }
    }
    /* Use the biome's door probability (35% in the G04 controls).
     * The door releases individual jobs at 1.5 s intervals. */
    if(small || route==RELIEF)return 0;
    if(w.c.sparse){
        ChaosScheduleWaveRetry(&clock_state,route==TIMER,f);
        return 0;
    }
    int facility=0;
    if(f==w.c.native){
        facility=biome ? w.facility : NextRand()%100<35;
    }
    if(!facility){
        ChaosScheduleWaveRetry(&clock_state,route==TIMER,f);
        return 0;
    }
    float site[3];
    if(!ring(site,110,260,95,22,w.serial) || (route==MARCH && distance2(site,p)>90*90) ||
       (biome && terrain_reject())){
        ChaosScheduleWaveRetry(&clock_state,route==TIMER,f);
        return 0;
    }
    if(biome && w.door_count)return 0;
    int lane=closest(site);
    float d=sqrtf(distance2(site,w.pos[lane]));
    for(int k=0;k<3;k++)p[k]=site[k]-4.5f*(w.pos[lane][k]-site[k])/d;
    unsigned eid=300000+(++w.serial);
    FixtureTransform(eid,site);
    n=least(n,8);apron(f,n,eid,p,site);
    return n;
}
static int dispatch(int f,int n,int route,const float* p,const Census* v){
    int accepted=offer(f,n,route,p,v);
    if(accepted){
        if(w.c.d==12 && f!=w.c.native && w.t>=60 && (route==RELIEF || f==CHAOS_BUGS)){
            int others=sum(w.active)-w.active[f];
            int projected=w.active[f]+v->deferred[f]+accepted;
            if(9*projected>11*others){
                ++w.stats.scarce;
                if(projected>33 && (projected>52 || projected>2*others))++w.stats.post_guard;
            }
            CHECK(!w.stats.post_guard);
            CHECK(v->raw[f]+v->deferred[f]+accepted<=CHAOS_D12_CW_FOREIGN_CEILING);
        }
        if(f==CHAOS_BUGS && f!=w.c.native && w.c.d==12 &&
           w.active[f]*100>55*sum(w.active) && w.active[f]>=ChaosCombatFloor(12)/4){
            w.stats.dominant_adds++;
            if(route==RELIEF){
                ++w.stats.relief_dominant;
                w.stats.relief_dominant_units+=accepted;
            }
        }
        w.issued+=accepted;w.pending+=accepted;w.booked[f]+=accepted;
        if(f!=w.c.native)w.last=f;
        g_last_faction_diegetic_age[f]=w.t;
    }
    return accepted;
}
/* Same production target/choice and squad limits as ServiceCombatFloor.
 * Arrival still requires a successful flight or portal in this world. */
static int relieve(void){
    if(without_floor || w.retry>w.t || w.pending>=128 || ChaosD12GroundGraceActive(game))return 0;
    Census v=census();
    int n=biome ? ChaosCombatRoomFor(w.c.d,clock_state.age,3150-em_used(),sum(w.active),v.deferred,1,0) :
                  ChaosCombatRoom(w.c.d,clock_state.age,3150,sum(w.active),v.deferred);
    if(!n)return 0;
    n=least(n,least(w.cap,CHAOS_D12_CW_WALKING_SOFT_CEIL)-v.load);
    ChaosEvidence ev={.host=1,.mission=1,.players=1,.closure=1,.resident=1,.peers=1,
        .placement=1,.constructor=1,.arrival=1,.population_known=1,.native_faction=w.c.native,
        .difficulty=w.c.d,.total_live=sum(w.owned)+w.pending,.mission_spawned=w.arrived+w.pending};
    for(int i=0;i<3;i++)ev.live[i]=w.owned[i]+w.booked[i];
    if(n<CHAOS_DIEGETIC_MIN_BREACH_BATCH){
        ++w.stats.small_holds;
        w.retry=w.t+CHAOS_COMBAT_RETRY_S;
        return 0;
    }
    unsigned lanes=7;
    ++w.stats.offers;
    w.stats.small_offers+=n<CHAOS_DIEGETIC_MIN_BREACH_BATCH;
    while(lanes){
        int f=ChaosCombatChoice(w.c.native,w.active,lanes);
        CHECK(f>=0 && f<3);
        lanes&=~(1u<<f);
        int min_batch=f==CHAOS_BUGS?CHAOS_DIEGETIC_MIN_BREACH_BATCH:CHAOS_DIEGETIC_DRY_SPELL_SHIP_BATCH;
        if(ChaosRefuseSizedEx(&config,&ev,f,1,min_batch))continue;
        int size=least(n,ChaosEffectiveSquadSize(&config,&ev,f));
        size=ChaosCombatLaneRoom(w.c.d,w.c.native,f,w.active,v.deferred,size);
        if(f==w.c.native)size=least(size,CHAOS_D12_CW_NATIVE_REINFORCE_BATCH);
        float p[3];
        if(size<min_batch || !ring(p,85,175,65,25,f))continue;
        int made=dispatch(f,size,RELIEF,p,&v);
        if(made){
            CHECK(w.t>=60 && w.c.d>=11 && made<=n);
            w.relief+=made;
            if(f==CHAOS_BUGS && f!=w.c.native)w.stats.relief_bugs+=made;
            w.retry=(int)ChaosCombatPace(&clock_state,w.c.d);
            return 1;
        }
    }
    ++w.stats.refusals;
    w.retry=w.t+CHAOS_COMBAT_RETRY_S;
    return 0;
}

static void timer(void){
    Census v={0};
    int f;
    if(w.c.d==12){v=census();f=v.choice;}
    else {
        ChaosTierOpening(w.c.d,w.c.players);
        f=ChaosTierChoice(w.c.d,w.c.native,w.last,clock_state.attempts);
    }
    ChaosEvidence ev={.host=1,.mission=1,.players=1,.closure=1,.resident=1,.peers=1,
        .placement=1,.constructor=1,.arrival=1,.population_known=1,.native_faction=w.c.native,
        .difficulty=w.c.d,.total_live=sum(w.owned)+w.pending,.mission_spawned=w.arrived+w.pending};
    for(int i=0;i<3;i++)ev.live[i]=w.owned[i]+w.booked[i];
    const char* why=ChaosRefuseEx(&config,&ev,f,f==w.c.native);
    if(why && f==w.c.native){
        if(w.c.d==12 || (w.c.d==11 && w.t<60))return;
        f=ChaosChooseForeignRotated(&config,w.c.native,w.c.d,w.last,draw(26,clock_state.attempts));
        why=ChaosRefuse(&config,&ev,f);
    }
    if(why){
        if(w.c.d==12 || f==w.c.native || strcmp(why,"population_cap"))return;
        f=3-w.c.native-f;
        if(ChaosRefuse(&config,&ev,f))return;
    }
    int n=ChaosEffectiveSquadSize(&config,&ev,f);
    if(f==w.c.native)n=least(n,CHAOS_D12_CW_NATIVE_REINFORCE_BATCH);
    if(w.t>=60 && w.c.d==11 && (unsigned)f<3 && w.active[f] &&
       ChaosTierSurplus(w.c.d,w.active,ev.total_live,w.pending,n)){
        ++w.stats.surplus;
        return;
    }
    float p[3];
    if(ring(p,w.c.d==10?96:85,w.c.d==11?(clock_state.attempts<=w.c.players?95:116):175,65,25,f))dispatch(f,n,TIMER,p,&v);
}

/* Let the real service integrate, clamp, steer, expire and replenish.
 * Defer engine dispatch by withholding readiness during the march, then
 * consume eligible regiments through our physical adapter on that tick. */
static void march(void){
    memset(g_rosters_loaded,0,sizeof g_rosters_loaded);
    ServiceVirtualBattalions(game,w.c.native,12,w.pos,w.c.players,1.f);
    for(int i=0;i<3;i++)g_rosters_loaded[i]=1;
    if(ChaosD12GroundGraceActive(game))return;
    if(w.arrived+w.pending+24>config.mission_budget || w.total+w.allies+w.pending+24>w.cap)return;
    float radius=135+55*(ChaosCurrentMapScale(game)-1);
    Census v=census();
    for(int i=0;i<UK_MAX_VIRTUAL_BATTALIONS && v.choice>=0;i++){
        ChaosVirtualBattalion* b=g_ultrakill.battalions+i;
        if(!b->active || b->faction!=v.choice || distance2(w.pos[closest(b->pos)],b->pos)>=radius*radius)continue;
        float seed[3]={b->pos[0],b->pos[1],5},site[3]={0};
        uintptr_t em=0;
        CHECK(ReadPtr(game+CHAOS_ENCOUNTER_RVA,&em));
        CallProjectAnchor(game,(void*)em,site,seed);
        if(!ChaosAnchorValidRange(site,w.pos[closest(site)],w.pos,w.c.players,v.choice==2?38:65,275,v.choice==2?38:65,42))continue;
        int n=dispatch(v.choice,b->unit_count,MARCH,site,&v);
        if(n){
            CHECK(n<=b->unit_count);
            w.promoted+=n;b->unit_count-=n;
            if(!b->unit_count)b->active=0;
            if(w.arrived+w.pending+24>config.mission_budget || w.total+w.allies+w.pending+24>w.cap)break;
            v=census();
        }
    }
}
static void theater(void){
    if(!ChaosD12GroundGraceActive(game) && w.t%21!=0 && w.pending<128){
        Census v=census();int f=v.choice;
        if(f>=0){
            int n=12+NextRand()%7;
            if(f==w.c.native)n=least(n,CHAOS_D12_CW_NATIVE_REINFORCE_BATCH);
            if(!dispatch(f,n,SURGE,NULL,&v) && f!=w.c.native &&
               !dispatch(3-w.c.native-f,n,SURGE,NULL,&v))
                dispatch(w.c.native,least(n,CHAOS_D12_CW_NATIVE_REINFORCE_BATCH),SURGE,NULL,&v);
        }
    }
    march();
}

static void sample(void){
    CHECK(w.total==sum(w.live) && w.pending==sum(w.booked) && w.total==w.director+sum(w.owned));
    CHECK(w.issued==w.pending+w.lost+w.arrived && w.total+w.allies+w.pending<=w.cap);
    CHECK(w.arrived+w.pending<=config.mission_budget && w.pending>=0);
    if(w.c.d<12)CHECK(sum(w.owned)+w.pending<=config.total_cap);
    int walk=w.total+w.allies,commit=walk+w.pending;
    if(w.solo12)commit+=2*(g_d12_cargo_troops[0]+g_d12_cargo_troops[1]);
    CHECK(commit<=w.cap && w.cap<=546);
    CHECK(sum(w.active)<=w.total);
    if(biome){
        Metrics *m=&w.stats;
        for(int f=0;f<3;f++)m->live[f]+=w.live[f];
        if(w.director>m->peak_patrol)m->peak_patrol=w.director;
        CHECK(!biome->patrol_limit || w.director<=biome->patrol_limit);
        int used=em_used();
        if(used>m->peak_em)m->peak_em=used;
        if(commit>w.cap || w.cap>MC_CAP || used+CHAOS_COMBAT_EM_RESERVE>3150)++cap_violations;
        CHECK(!cap_violations && used+CHAOS_COMBAT_EM_RESERVE<=3150);
        int windows, seats;
        if(w.solo12){
            windows=(int)ChaosActiveGlobalCargoCalls();
            seats=(int)(g_d12_cargo_troops[0]+g_d12_cargo_troops[1]);
            CHECK(windows<=CHAOS_D12_MAX_GLOBAL_CARGO_SHIPS && seats<=18);
        }else{
            windows=(int)ChaosActiveFlightShipsGlobal(game);
            seats=0;
            for(int z=0;z<SHIPS;z++){
                if(g_drop_zones[z].id && w.flights[z].n>0 && !w.flights[z].lost)
                    seats+=w.flights[z].mounted;
            }
            int max_hulls=w.c.d==12?(int)CHAOS_D12_MAX_GLOBAL_CARGO_SHIPS:SHIPS;
            CHECK(windows<=max_hulls && seats<=SHIPS*12);
            for(int f=0;f<2;f++){
                int fhulls=(int)ChaosActiveFlightShipsForFaction(game,f);
                CHECK(fhulls<=(w.c.d==12?2:SHIPS));
            }
        }
        if(windows>m->window_peak)m->window_peak=windows;
        if(seats>m->cargo_peak)m->cargo_peak=seats;
        for(int f=0;f<2;f++)CHECK(g_d12_cargo_calls[f]<=2 && g_d12_cargo_troops[f]<=12);
        if(w.t>=60){
            int local=sum(w.active),under=local<ChaosCombatFloor(w.c.d);
            m->histogram[local]++;
            if(w.active[2]>m->bug_peak)m->bug_peak=w.active[2];
            if(w.solo12){
                for(int f=0;f<2;f++)m->busy[f]+=g_d12_cargo_calls[f]>=2;
                m->global_busy+=ChaosActiveGlobalCargoCalls()>=CHAOS_D12_MAX_GLOBAL_CARGO_SHIPS;
            }
            for(int f=0;f<3;f++)m->local[f]+=w.active[f];
            m->deficit_seconds+=under;
            m->over70+=w.c.native!=CHAOS_BUGS && w.active[2]*10>7*local;
            if(w.t>60){
                m->crossings+=under!=m->last_under;
                m->swing+=abs(local-m->prior);
            }
            m->last_under=under;m->prior=local;
        }
    }
    if(w.t>=60){
        int gap=ChaosCombatFloor(w.c.d)-sum(w.active);
        w.active_sum+=sum(w.active);
        if(gap>0)w.deficit+=gap;
    }
    if(walk>w.peak_walk)w.peak_walk=walk;
    if(commit>w.peak_commit)w.peak_commit=commit;
    w.sum+=w.total;w.foreign+=w.total-w.live[w.c.native];
    if(w.total>w.peak)w.peak=w.total;
    for(int f=0;f<3;f++){
        int gap=w.live[f]?0:w.gaps[f]+1;
        w.gaps[f]=gap;w.over90[f]+=gap==91;w.over120[f]+=gap==121;
        if(gap>w.longest[f])w.longest[f]=gap;
    }
    for(int i=0;i<w.c.players;i++){
        Viewer* a=w.viewers+i;
        for(int k=0;k<2;k++)w.local[i][k]+=w.delta[w.t][i][k];
        int close=w.local[i][0],nearby=w.local[i][1];
        CHECK(close>=0 && nearby>=close && nearby<=w.total);
        a->near60+=close;a->near120+=nearby;
        if(close){
            if(!benchmark && a->quiet && a->seen)printf(" %d",a->quiet);
            a->quiet=0;a->seen=1;a->contact++;
        }else a->quiet++;
    }
}
static void episode(Case c){
    memset(&w,0,sizeof w);w.c=c;w.last=-1;
    memset(&g_ultrakill,0,sizeof g_ultrakill);
    memset(g_drop_zones,0,sizeof g_drop_zones);
    memset(g_bug_breaches,0,sizeof g_bug_breaches);
    memset(&g_d12_ground_grace,0,sizeof g_d12_ground_grace);
    if(biome)memset(&g_pending,0,sizeof g_pending);
    memset(g_d12_cargo_slot_until,0,sizeof g_d12_cargo_slot_until);
    memset(g_d12_cargo_slot_troops,0,sizeof g_d12_cargo_slot_troops);
    memset(g_d12_cargo_calls,0,sizeof g_d12_cargo_calls);
    memset(g_d12_cargo_troops,0,sizeof g_d12_cargo_troops);
    memset(g_d12_cargo_ratio_until,0,sizeof g_d12_cargo_ratio_until);
    memset(g_d12_cargo_ratio_seen,0,sizeof g_d12_cargo_ratio_seen);
    memset(g_d12_cargo_ratio_expired,0,sizeof g_d12_cargo_ratio_expired);
    ChaosSpawnQueueReset(&g_spawn_queue);
    g_drop_zone_sequence=g_ground_sequence=0;
    for(int f=0;f<3;f++)g_last_faction_diegetic_age[f]=-1000;
    g_host_opts=cd_host_options_defaults();
    g_host_opts.loaded_from_file=1;
    g_host_opts.chaos_intensity=CD_CHAOS_TOTAL_WAR;
    g_host_opts.heavy_seaf=CD_HEAVY_SEAF_CONSTANT;
    g_host_opts.active_mode=c.pack?CD_MODE_EMPIRE:CD_MODE_CLONES;
    g_host_opts.target_active_units=820;g_host_opts.virtual_theater_budget=2050;
    g_host_opts.spawn_radius_min_m=55;g_host_opts.spawn_radius_max_m=365;
    g_host_opts.seaf_wave_ceiling=78;g_host_opts.map_radius_permille=920;
    role=c.players>1?HF_SESSION_HOST:HF_SESSION_SOLO;
    g_peak_players=c.players;g_native_faction=c.native;g_coop_seen_in_mission=c.players>1;
    alias_level[CD_LG_DIFFICULTY_OFF]=c.d;
    g_d12_config_active=c.d==12;
    ChaosConfig defaults=ChaosDefaults();
    ChaosApplyHostIntensity(&config,&defaults,cd_effective_chaos_for_difficulty(&g_host_opts,c.d));
    w.cap=least(UltrakillTargetRealAiCap(&g_host_opts,c.players>1),UK_MAX_WALKING_AI_CAP-UK_DROPSHIP_WALKING_RESERVE);
    if(c.d==12){
        config.total_cap=UltrakillTargetRealAiCap(&g_host_opts,0);
        config.faction_cap=config.total_cap*3/4;
        g_d12_slot.state=1;g_d12_slot.row12=&w.row;
        UltrakillApplyDifficultyRow12(&w.row,g_d12_slot.row12_baseline,&g_host_opts);
        CHECK(w.row.patrol_cap[c.native]==UK_D12_PATROL_CAP);
    }else g_d12_slot.state=0;
    ChaosScaleDefaults(&config,c.d);
    ChaosReset(&clock_state,&config);
    w.solo12=D12OwnedScope(game);w.host12=D12HostCardinalityScope(game);
    CHECK(w.solo12==(c.d==12 && c.players==1) && w.host12==(c.d==12 && c.players>1));
    CHECK(!ChaosNormalCloneWarsPopulation(c.d) && ChaosIsUltrakillActiveInMission(game)==(c.d==12));
    CHECK(config.mission_budget==(c.d==10?3600:c.d==11?10000:25000));
    uint32_t avatar=42;
    ChaosUpdateD12GroundGrace(game,&avatar,c.players);
    CdHeavySeafMode mode=cd_effective_heavy_seaf_for_difficulty(&g_host_opts,c.d);
    CHECK(mode==(c.d==12?CD_HEAVY_SEAF_CLONE_WARS:CD_HEAVY_SEAF_CONSTANT));
    w.allies=0;
    landed=1;g_last_mission_live_diff=c.d;
    memset(&g_front,0,sizeof g_front);
    g_front.native=c.native;g_front.epoch=g_mission_epoch;
    w.radius=c.d==10?390:780;
    g_ultrakill.live_radius_factor=w.radius/1024;
    float scale=c.split?w.radius/390:.025f;
    for(int i=0;i<c.players;i++){
        w.pos[i][0]=(i&1?240:-240)*scale;w.pos[i][1]=(i==1 || i==2?210:-210)*scale;
        w.pos[i][2]=5;
    }
    g_prng_state=draw(50,0)|1;
    if(!benchmark)printf("%d %d %d %d %d %d %d %d",c.pack,c.d,c.native,c.urban,c.players,c.split,c.duration,c.seed);
    for(w.t=1;w.t<=c.duration;w.t++){
        clock_state.age+=1;
        int interval=c.d==10?90:c.d==11?54:24;
        int ceiling=c.d==10?24:c.d==11?36:g_host_opts.seaf_wave_ceiling;
        if(w.t>=15)w.allies=least(ceiling,((w.t-15)/interval+1)*(c.d==10?6:12));
        environment();
        if(w.solo12)ChaosExpireD12CargoWindows(clock_state.age);
        if(w.pending)unload();
        if(biome && g_pending.active && !w.mounted[g_pending.faction]){
            g_pending.active=0;
            ChaosExpireD12CargoWindows(clock_state.age);
        }
        for(int f=0;f<3;f++){
            w.active[f]+=w.combat_delta[w.t][f];
            CHECK(w.active[f]>=0 && w.active[f]<=w.live[f]);
        }
        w.nearby+=w.native_delta[w.t];
        g_front.nearby=least(80,w.nearby);g_front.sampled=clock_state.age;
        if(biome && c.d==12 && (w.t==60 || w.t==360))
            CHECK(D12Opening(c.native)==(w.t<360));
        if(c.d==12)theater();
        relieve();
        if(ChaosDue(&clock_state,&config,0,1) && !ChaosD12GroundGraceActive(game))timer();
        sample();
    }
    if(benchmark)return;
    printf(" | %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %u",
        w.sum,w.foreign,w.peak,w.births,w.arrived,w.deaths,w.total,w.issued,w.lost,w.pending,
        w.pop_visible,w.high,w.overflow,w.promoted,w.closed,clock_state.attempts);
    for(int i=0;i<CATEGORIES;i++)printf(" %d",w.categories[i]);
    for(int i=0;i<3;i++)printf(" %d %d %d",w.longest[i],w.over90[i],w.over120[i]);
    for(int i=0;i<36;i++)printf(" %d",w.rows[i]);
    for(int i=0;i<c.players;i++){
        Viewer* a=w.viewers+i;
        printf(" %d %d %d",a->near60,a->near120,a->contact);
    }
    printf(" %d %d %d 0",w.peak_walk,w.peak_commit,w.cap);
    puts("");
}
static void combat_benchmark(int first, int count, int duration){
    benchmark=1;
    int comparisons=0;
    for(int sparse=0;sparse<2;sparse++)for(int pack=0;pack<2;pack++)
    for(int native=0;native<3;native++)for(int split=0;split<2;split++){
        int local[3]={0},relief[3]={0},control[3]={0},gap[3]={0},before[3]={0};
        for(int d=10;d<=12;d++)for(int seed=first;seed<first+count;seed++){
            Case c={pack,d,native,0,split?4:1,split,duration,seed,sparse};
            if(sparse && d>10){
                without_floor=1;episode(c);control[d-10]+=w.active_sum;before[d-10]+=w.deficit;
            }
            without_floor=0;episode(c);
            local[d-10]+=w.active_sum;relief[d-10]+=w.relief;gap[d-10]+=w.deficit;
            CHECK(!sparse || w.director<=12);
        }
        double units=count*(duration-59);
        printf("COMBAT_%s pack=%d native=%d split=%d seeds=%d local_260=%.2f,%.2f,%.2f relief=%d,%d,%d",
            sparse?"SPARSE":"DENSE",pack,native,split,count,
            local[0]/units,local[1]/units,local[2]/units,relief[0],relief[1],relief[2]);
        if(sparse)printf(" no_floor_11_12=%.2f,%.2f deficit_11=%d->%d deficit_12=%d->%d",
            control[1]/units,control[2]/units,before[1],gap[1],before[2],gap[2]);
        puts("");
        CHECK(!relief[0]);
        CHECK(local[0]<local[1] && local[1]<local[2]);
        if(sparse)for(int i=1;i<=2;i++){
            /* Native Bug portals can keep the entire episode above target.
             * Require exact noninterference there, and a strictly smaller
             * deficit AND higher local mean in every undersupplied cell. */
            if(!before[i])CHECK(!relief[i] && !gap[i] && local[i]==control[i]);
            else CHECK(relief[i]>0 && gap[i]<before[i] && local[i]>control[i]);
        }
        comparisons++;
    }
    printf("PASS %d desert D10 < D11 < D12 comparisons, %u checks\n",comparisons,checks);
}

/* Simple column names keep raw per-episode evidence available to the
 * telemetry report without serializing millions of individual observations. */
static const char mc_columns[] =
    "seed split local_sum live_sum arrived relief deficit below crossings swing "
    "offers refusals small_offers relief_bugs dominant_adds over70 "
    "hull_attempts hull_blocks cooldowns hulls max_hull_gap "
    "peak_walk peak_commit cap peak_em peak_patrol "
    "terrain rejected los obscured facilities available "
    "busy0 busy1 global_busy probe_holds spaced small_holds surplus dispatches "
    "demands full_demands manifests lost_hulls window_peak cargo_peak "
    "bug_peak relief_dominant relief_dominant_units post_guard scarce "
    "local0 local1 local2 live0 live1 live2 arrivals0 arrivals1 arrivals2 "
    "gap0 gap1 gap2 over90_0 over90_1 over90_2 over120_0 over120_1 over120_2";

static void mc_row(FILE *out, const Metrics *m){
    const int values[]={
        w.c.seed,w.c.split,w.active_sum,w.sum,w.arrived,w.relief,w.deficit,m->deficit_seconds,
        m->crossings,m->swing,m->offers,m->refusals,m->small_offers,m->relief_bugs,
        m->dominant_adds,m->over70,m->hull_attempts,m->hull_blocks,m->cooldowns,m->hulls,m->gap,
        w.peak_walk,w.peak_commit,w.cap,m->peak_em,m->peak_patrol,m->terrain,m->rejected,
        m->los,m->obscured,m->facilities,m->available,
        m->busy[0],m->busy[1],m->global_busy,m->probe_holds,m->spaced,m->small_holds,m->surplus,m->dispatches,
        m->demands,m->full_demands,m->manifests,m->lost_hulls,m->window_peak,m->cargo_peak,
        m->bug_peak,m->relief_dominant,m->relief_dominant_units,m->post_guard,m->scarce
    };
    fputc('[',out);
    for(unsigned i=0;i<sizeof values/sizeof *values;++i)fprintf(out,"%s%d",i?",":"",values[i]);
    const int *triples[]={m->local,m->live,m->arrivals,w.longest,w.over90,w.over120};
    for(unsigned i=0;i<sizeof triples/sizeof *triples;++i)
        fprintf(out,",%d,%d,%d",triples[i][0],triples[i][1],triples[i][2]);
    fputc(']',out);
}

typedef struct { int64_t local,live,arrivals; int ticks,front_ticks,runs; } Measures;

static Measures mc_cell(FILE *out,Case c,int runs,int first){
    Measures a={0};
    int histogram[MC_CAP+1]={0};
    fprintf(out,"{\"biome\":\"%s\",\"pack\":\"%s\",\"native\":%d,\"players\":%d,"
                "\"difficulty\":%d,\"seconds\":%d,\"episodes\":[\n",
            biome->name,c.pack?"empire":"clones",c.native,c.players,c.d,c.duration);
    for(int i=0;i<runs;i++){
        c.seed=first+i;
        c.split=c.players==4 && (c.urban || i%2);
        episode(c);
        CHECK(w.peak_commit<=w.cap && w.cap<=MC_CAP && MC_CAP==546);
        CHECK(w.stats.peak_em+CHAOS_COMBAT_EM_RESERVE<=3150);
        CHECK(w.active_sum==sum(w.stats.local) && w.sum==sum(w.stats.live));
        CHECK(w.arrived==sum(w.stats.arrivals));
        CHECK(!w.stats.small_offers && !w.stats.post_guard);
        CHECK(w.stats.demands==w.stats.hull_attempts+w.stats.probe_holds);
        if(c.sparse && c.d>10)CHECK(w.deficit ? w.relief>0 : !w.relief);
        /* Short spikes can follow other factions' deaths. Never let
         * a Bot front average a 70% foreign Bug majority in any seed. */
        if(c.d==12 && c.native==CHAOS_BOTS && (c.sparse || biome->bursty))
            CHECK(10LL*w.stats.local[CHAOS_BUGS]<7LL*w.active_sum);
        if(i)fputs(",\n",out);
        mc_row(out,&w.stats);
        for(int k=0;k<=MC_CAP;k++)histogram[k]+=w.stats.histogram[k];
        a.local+=w.active_sum;a.live+=w.sum;a.arrivals+=w.arrived;
        a.ticks+=c.duration;a.front_ticks+=c.duration-59;++a.runs;
    }
    fputs("],\"local_histogram\":[",out);
    int samples=0;
    for(int k=0;k<=MC_CAP;k++){
        fprintf(out,"%s%d",k?",":"",histogram[k]);
        samples+=histogram[k];
    }
    CHECK(samples==a.front_ticks);
    fputs("]}",out);
    return a;
}

static void mc_order(Measures a, Measures b){
    /* Use unrounded rates so the longer stress episodes cannot buy a pass. */
    CHECK(a.local*b.front_ticks < b.local*a.front_ticks);
    CHECK(a.live*b.ticks < b.live*a.ticks);
    CHECK(a.arrivals*b.ticks < b.arrivals*a.ticks);
}

static int monte_carlo(const char *path){
    FILE *out=fopen(path,"wb");
    if(!out){perror(path);return 1;}
    benchmark=1;
    int comparisons=0,total=0;
    fprintf(out,"{\"version\":\"" CHAOS_MOD_VERSION "\",\"columns\":\"%s\",\"profiles\":[",mc_columns);
    for(unsigned i=0;i<sizeof biomes/sizeof *biomes;++i){
        const Biome *b=biomes+i;
        fprintf(out,"%s{\"name\":\"%s\",\"outpost_probability\":%.2f,\"occlusion_probability\":%.2f,"
                    "\"speed_factor\":%.2f,\"anchor_rejection\":%.2f,\"patrol_limit\":%d,\"bursty\":%d}",
                i?",":"",b->name,b->doors,b->occlusion,b->drag,b->reject,b->patrol_limit,b->bursty);
    }
    fputs("],\"cells\":[\n",out);
    for(unsigned i=0;i<sizeof biomes/sizeof *biomes;++i)
    for(int pack=0;pack<2;pack++)for(int f=0;f<3;f++)for(int p=1;p<=4;p+=3){
        biome=biomes+i;
        Case c={pack,10,f,i==2,p,0,900,0,biome->patrol_limit!=0};
        Measures tiers[3];
        for(c.d=10;c.d<=12;c.d++){
            if(total)fputs(",\n",out);
            tiers[c.d-10]=mc_cell(out,c,90,51001+comparisons*1000);
            total+=tiers[c.d-10].runs;
        }
        c.d=12;c.duration=2400;
        fputs(",\n",out);
        Measures stress=mc_cell(out,c,10,161001+comparisons*1000);
        total+=stress.runs;
        printf("%s %d/%d/%d",biome->name,pack,f,p);
        for(int k=0;k<3;k++){
            Measures m=tiers[k];
            printf(" D%d=%.2f/%.2f/%.2f",10+k,(double)m.local/m.front_ticks,
                   (double)m.live/m.ticks,(double)m.arrivals/m.runs);
        }
        puts("");fflush(stdout);
        mc_order(tiers[0],tiers[1]);
        mc_order(tiers[1],tiers[2]);
        mc_order(tiers[1],stress);
        comparisons++;
    }
    CHECK(comparisons==48 && total==13440 && cap_violations==0);
    fprintf(out,"],\"total_runs\":%d,\"monotonic_cells_passed\":%d,"
                "\"monotonic_cells_total\":48,\"cap_violations\":%u,\"checks\":%u}\n",
            total,comparisons,cap_violations,checks);
    int failed=ferror(out);
    if(fclose(out) || failed){perror(path);return 1;}
    printf("PASS %d Monte Carlo episodes, %d groups, %u checks\n",total,comparisons,checks);
    return 0;
}

int main(int argc,char** argv){
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    HfApi api={0};
    api.version=20;api.size=sizeof api;api.build_id=Build;api.mod_folder=Folder;
    api.log=silent_log;api.set_status=Status;api.subscribe=Subscribe;api.on_game_thread=OnTick;
    api.on=OnEvent;api.session=Session;api.game_state=GameState;api.read=MockRead;api.write=MockWrite;
    api.module_base=MockModuleBase;api.read_code=MockReadCode;api.global=MockGlobal;
    api.load_package=OwnershipLoadPackage;api.function=OwnershipFunction;api.get_live=OwnershipLive;
    api.spawn_explosion=MockSpawnExplosion;api.is_authority=MockIsAuthority;api.entity_of_network=MockEntityOfNetwork;
    hf=&api;ownership_test_api=&api;self=(HfMod*)&ownership_test_api;
    InterlockedExchange(&g_phase,PHASE_ACTIVE);
    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT,12u);
    ResetMockCountersAndModState();
    D12Setup38(60);game=(uintptr_t)g_arena_game;
    g_test_ship_meta=ship_meta;g_test_mount_table=mount_meta;
    CHECK(CHAOS_CURATED_PER_FACTION==12);
    for(int i=0;i<3;i++)g_rosters_loaded[i]=1;
    if(argc==3 && !strcmp(argv[1],"--monte-carlo"))return monte_carlo(argv[2]);
    if(argc==2 && !strcmp(argv[1],"--controls")){
        w.c=(Case){0,12,0,0,1,0,900,50000};
        w.t=1;clock_state.age=1;w.pending=w.booked[0]=8;
        float site[3]={110,0,5},p[3]={114.5f,0,5};
        ChaosSpawnQueueReset(&g_spawn_queue);
        apron(0,8,300001,p,site);
        for(;w.t<=12;w.t++){clock_state.age=w.t;unload();}
        CHECK(w.categories[DOOR]==8 && !w.pending && !g_spawn_queue.count);
        puts("PASS eight far-side jobs staggered 1.5 s and verified at emergence");
        CHECK(!escort_risk(14,6) && escort_risk(14.01f,6) && escort_risk(0,7));
        p[0]=160;CHECK(!visible(p,2));p[0]=159.99f;CHECK(visible(p,2));
        puts("PASS strict height, ordinal and LOS boundaries");
        g_d12_slot.state=1;g_d12_slot.row12=&w.row;
        g_ultrakill.director_valve_closed=0;
        UltrakillSyncDirectorPatrolValve(1);
        CHECK(!w.row.patrol_cap[0] && w.row.patrol_interval[0]==9999);
        UltrakillSyncDirectorPatrolValve(0);
        CHECK(w.row.patrol_cap[0]==UK_D12_PATROL_CAP && w.row.patrol_interval[0]==UK_D12_PATROL_INTERVAL_S);
        puts("PASS closed and restored D12 patrol valve");
        memset(&w,0,sizeof w);
        memset(g_drop_zones,0,sizeof g_drop_zones);
        g_host_opts=cd_host_options_defaults();
        g_host_opts.loaded_from_file=1;
        g_host_opts.chaos_intensity=CD_CHAOS_TOTAL_WAR;
        g_host_opts.target_active_units=820;
        ChaosConfig defs=ChaosDefaults();
        ChaosApplyHostIntensity(&config,&defs,CD_CHAOS_TOTAL_WAR);
        ChaosScaleDefaults(&config,12);
        config.total_cap=UltrakillTargetRealAiCap(&g_host_opts,0);
        config.faction_cap=config.total_cap*3/4;
        w.c=(Case){0,12,2,0,1,0,900,50001,1};
        w.solo12=1;w.t=400;w.radius=780;w.cap=546;
        w.stats.last_hull[0]=390;
        for(int f=0;f<3;f++)g_last_faction_diegetic_age[f]=-1000;
        clock_state.age=400;clock_state.next=412;
        Census cv={{40,40,40},{0},120,0};
        float tp[3]={110,0,5};
        CHECK(!offer(0,8,TIMER,tp,&cv) && w.stats.probe_holds==1 && clock_state.next==402);
        clock_state.next=412;
        CHECK(!offer(0,8,RELIEF,tp,&cv) && w.stats.probe_holds==2 && clock_state.next==412);
        g_last_faction_diegetic_age[0]=395; /* non-dry: min_ship_batch == 6, so 3-seat offer is small */
        clock_state.next=412;
        CHECK(!offer(0,3,TIMER,tp,&cv) && clock_state.next==402 &&
              w.stats.demands==w.stats.probe_holds+w.stats.hull_attempts);
        w.stats.last_hull[0]=300; /* unstaggered 3-seat TIMER offer retains ordinary cooldown */
        clock_state.next=412;
        CHECK(!offer(0,3,TIMER,tp,&cv) && clock_state.next==412 &&
              w.stats.demands==w.stats.probe_holds+w.stats.hull_attempts);
        puts("PASS deferred TIMER carrier probe (8-seat and 3-seat) clamps retry to 2 s");
        return 0;
    }
    if(argc==2 && !strcmp(argv[1],"--combat-floor")){combat_benchmark(1,16,900);return 0;}
    if(argc==2 && !strcmp(argv[1],"--endurance")){combat_benchmark(17,32,2400);return 0;}
    CHECK(argc==1);
    Case c={0};
    int n;
    while((n=scanf("%d%d%d%d%d%d%d%d",&c.pack,&c.d,&c.native,&c.urban,&c.players,&c.split,&c.duration,&c.seed))==8){
        CHECK((unsigned)c.pack<2 && c.d>=10 && c.d<=12 && (unsigned)c.native<3 && (unsigned)c.urban<2);
        CHECK((c.players==1 || c.players==2 || c.players==4) && (unsigned)c.split<2 && c.split<c.players);
        CHECK((c.duration==900 || c.duration==2400) && c.seed>0);
        episode(c);
    }
    CHECK(n==EOF && !ferror(stdin));
    return 0;
}

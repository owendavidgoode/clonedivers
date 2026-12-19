/* Build 25480438: follow both native death lists and request deferred
 * removal only after the game has confirmed an owned corpse (phase 2).
 * 1.0.6-clonedivers.10: Enforces natural 15s/20s battlefield persistence and
 * >=3.5s (1.75s critical) ragdoll settle floors, gates accelerated Phase-2
 * reaping strictly above 75% EntityManager occupancy (3,072/4,096 or >=450
 * wrecks), decouples Pass 1 tracking/classification from Pass 2 Oldest +
 * Off-Screen/Far (>35m) Priority Eviction with a <28m forward view-cone
 * near-player shield in Tiers 1-3, and adds symmetric Hulk/Charger/Impaler
 * heavy wreck recognition. */
#ifndef CC_FACTORY_CLEANUP_H
#define CC_FACTORY_CLEANUP_H

#include "clonedivers_em_layout.h"
#include "kill_observer.h"
#include "health_observer.h"
#include "owned_corpse_aliases.h"

#define CC_MAX_LIVES 2048u
#define CC_UNIT_HT_SIZE 4096u
#define CC_UNIT_HT_MASK (CC_UNIT_HT_SIZE - 1u)
#define CC_MAX_WRECK_ROWS 2048u
#define CC_EM_DESC_CAP 2048u
#define CC_EM_MAX_DESC_CAP 4096u
#define CC_EM_HT_SIZE 8192u
#define CC_EM_HT_MASK (CC_EM_HT_SIZE - 1u)

#define CC_TIER1_OCCUPANCY_PCT   75u
#define CC_TIER1_TRACKED_CORPSES 450u
#define CC_TIER1_DELAY_S         10.0f

#define CC_TIER2_OCCUPANCY_PCT   82u
#define CC_TIER2_TRACKED_CORPSES 650u
#define CC_TIER2_DELAY_S         6.0f

#define CC_TIER3_OCCUPANCY_PCT   88u
#define CC_TIER3_TRACKED_CORPSES 850u
#define CC_TIER3_DELAY_S         CC_MIN_PHASE2_SETTLE_S

#define CC_CRITICAL_FREE_PCT     7u
#define CC_REPORT_INTERVAL_S     30.0

#define CC_TRANSFORM_RVA         0x3326508u
#define CC_NET_ID_NONE           0x7FFFu
#define CC_NEAR_SHIELD_RADIUS_M  28.0f
#define CC_FAR_PRIORITY_RADIUS_M 35.0f
#define CC_VIEW_CONE_MIN_DOT     (-0.15f)
#define CC_OFFSCREEN_BONUS_S     20.0f
#define CC_SPATIAL_READS_MAX     1024u
#define CC_SPATIAL_HASH_PROBES   32u
#define CC_SETTLED_POS_AGE_S     5.0f
#define CC_SETTLED_POS_REFRESH_S 3.0f

typedef struct CcFactoryLife {
    uint32_t unit,entity,stamp,row_stamp;
    uintptr_t descriptor,row_at;
    const uint8_t *row_ptr;
    uint8_t identity[24];
    float elapsed,phase2_start,last_request,next_check,retry_at,resolve_retry_at,pos_next_read;
    float pos[3];
    uint32_t checked_kind,current_kind,retry_entity,retry_kind;
    int used,classified,supported,requested,has_pos;
} CcFactoryLife;

typedef struct CcPlayerView {
    float pos[3];
    float fwd[3];
    int has_fwd;
} CcPlayerView;

/* Once-per-frame cached TransformManager (game.dll+0x3326508) hash header (+0x40)
 * and record array pointer (+0x68). Note: tm+0x48 (tm_hash_cap) is the open-addressed
 * hash-table bucket count (0 < tm_hash_cap <= 1048576), which rejects 0xFFFFFFFF
 * sentinels while bounded hf->read safely guards [tm_data + idx * 0x308u + 0x2D0u]. */
typedef struct CcTransformMap {
    uintptr_t tm;
    uintptr_t buckets;
    uintptr_t tm_data;
    uint32_t tm_hash_cap;
    uint32_t empty;
    uint32_t mult;
} CcTransformMap;

typedef struct CcEvictCandidate {
    CcFactoryLife *life;
    float score;
    float elapsed;
    int is_offscreen_or_far;
    int is_near_in_cone;
} CcEvictCandidate;

static CcFactoryLife factory_lives[CC_MAX_LIVES];
/* Keep stable slot addresses and ascending scan order. A sparse queue should
 * not have to walk all 2048 records on every pass, including on the ship. */
#define CC_LIFE_WORDS ((CC_MAX_LIVES+63u)/64u)
static uint64_t s_used_lives[CC_LIFE_WORDS];
static int s_lives_full;

/* A zero mask selects occupied slots, an all-ones mask selects holes. */
static unsigned cc_find_life_bit(unsigned start,uint64_t invert)
{
    if(start>=CC_MAX_LIVES)return CC_MAX_LIVES;
    unsigned word=start>>6;
    uint64_t bits=(s_used_lives[word]^invert)&(UINT64_MAX<<(start&63u));
    while(!bits)
    {
        if(++word>=CC_LIFE_WORDS)return CC_MAX_LIVES;
        bits=s_used_lives[word]^invert;
    }
#ifdef _MSC_VER
    unsigned long bit;
    _BitScanForward64(&bit,bits);
    return word*64u+(unsigned)bit;
#else
    return word*64u+(unsigned)__builtin_ctzll(bits);
#endif
}

static unsigned cc_next_life(unsigned start)
{return cc_find_life_bit(start,0);}

static void cc_release_life(CcFactoryLife *life)
{
    unsigned i=(unsigned)(life-factory_lives);
    s_lives_full=0;
    s_used_lives[i>>6]&=~(UINT64_C(1)<<(i&63u));
    memset(life,0,sizeof *life);
}

static CcEvictCandidate s_evict_cands[CC_MAX_LIVES];
static uint16_t factory_unit_ht[CC_UNIT_HT_SIZE];
static unsigned factory_free_cursor;
static int s_unit_ht_dirty;
static uint8_t s_initial_rows[32][64];
static uint8_t s_wreck_rows[CC_MAX_WRECK_ROWS][64];
static uint8_t s_em_desc_buf[CC_EM_MAX_DESC_CAP * 24u];
static uint16_t s_em_entity_ht[CC_EM_HT_SIZE];
static uintptr_t s_em_desc_base;
static uint32_t s_em_desc_cap = CC_EM_DESC_CAP;
static int s_em_bulk_valid;
static int s_em_index_valid;
static uint32_t s_em_empty_id;
static int s_have_em_metrics;
static int s_was_critical_exhaustion;
static uint32_t s_live_entity_count;
static uint32_t s_em_free_slots = CC_EM_MAX_DESC_CAP;
static uint32_t s_last_wreck_count;
static uint32_t s_tracked_corpses;
static unsigned s_active_reaper_tier;
static unsigned s_report_max_tier;
static unsigned s_removals_this_frame;
static unsigned s_spatial_reads_left;
static float s_effective_delay_s = (float)CC_DEFAULT_NATURAL_DECAY_S;

static uint32_t factory_stamp;
static uintptr_t factory_game,factory_registry;
static volatile LONG factory_thread;
static int factory_in_mission,factory_observing;
static unsigned factory_observed,factory_expired,removal_budget;
#define CC_RESOLVES_PER_UPDATE 16u
#define CC_READS_PER_UPDATE 256u
static unsigned factory_resolves_left,factory_reads_left=CC_READS_PER_UPDATE,factory_cursor;
static float factory_credit;
static double factory_time,factory_next_report=CC_REPORT_INTERVAL_S;
static unsigned factory_reported_observed,factory_reported_expired;
/* Process-lifetime cap; never reset by mission/world cleanup. No health inference. */
#define CC_REMOVAL_DIAGNOSTIC_LIMIT 120u
static unsigned cc_removal_diagnostic_count;
/* Queue telemetry only. Neither a native removal request nor a missed queue
 * row proves a renderer disappearance. Bound logging even on mass deaths. */
#include "queue_journal.h"
static unsigned cc_queue_diagnostics,cc_queue_this_tick;
static void cc_observe_queue(const CcFactoryLife *life,const char *event)
{
    if(!life->classified||!life->supported||!hf||!hf->log)return;
    uint64_t resource=0;memcpy(&resource,life->identity,sizeof resource);
    char tag=event[0]=='p'?'P':event[0]=='h'?'H':event[0]=='w'?'W':
             event[0]=='r'?'X':event[0]=='u'?'U':'D';
    cc_journal_add(tag,life->entity,life->unit,resource,life->checked_kind,
                   life->elapsed,life->requested?1u:0u);
    if(cc_queue_diagnostics>=120u||cc_queue_this_tick>=4u)return;
    ++cc_queue_this_tick;
    hf->log(self,"CC_QUEUE: seq=%u event=%s entity=%u unit=%u resource=%016llx native_phase=%u factory_time=%.3f queue_age=%.3f tick_ms=%llu requested=%d tier=%u delay=%.3f",
        ++cc_queue_diagnostics,event,life->entity,life->unit,(unsigned long long)resource,
        life->checked_kind,factory_time,life->elapsed,(unsigned long long)GetTickCount64(),
        life->requested,s_active_reaper_tier,s_effective_delay_s);
}
static int pending_state;
static uintptr_t pending_root,pending_list;
static uint32_t pending_count_snapshot;
static unsigned pending_checked_removals;
static uint8_t pending_bits[CC_EM_MAX_DESC_CAP/8];
typedef void (*CcQueueUpdate)(uintptr_t,float);
typedef void (*CcRemoveEntity)(uintptr_t,uint32_t);
static CcQueueUpdate original_queue_update;
static CcRemoveEntity native_remove_entity;

static uint32_t cc_u32(const void *at){uint32_t v;memcpy(&v,at,4);return v;}
static uint64_t cc_u64(const void *at){uint64_t v;memcpy(&v,at,8);return v;}
static float cc_f32(const void *at){float v;memcpy(&v,at,4);return v;}
static void cc_record_removal(uint32_t entity,uint32_t unit,uint64_t resource,uint32_t kind,float age,uint32_t index,unsigned flags,CcKillSnapshot kill,CcHealthSnapshot health,uint64_t request_tick_ms)
{
    /* Preserve the pre-request health and optional session kill observations.
     * A matching kill is not proof of a renderer change or a mission-local kill. */
    cc_journal_add('R',entity,unit,resource,kind,age,1u|(health.absent_valid?2u:0u)|
        (health.life_valid && health.life>=2u?4u:0u)|(kill.matched?8u:0u)|
        (kill.active && !kill.busy && !kill.saturated && !kill.dropped && !kill.invalid?16u:0u));
    if(cc_removal_diagnostic_count<CC_REMOVAL_DIAGNOSTIC_LIMIT){
        ++cc_removal_diagnostic_count;
        hf->log(self,"CC_REMOVE_REQUEST: seq=%u entity=%u unit=%u resource=%016llx native_phase=%u factory_time=%.3f queue_age=%.3f descriptor_index=%u identity_flags=%u requested=1 call_returned=1 result=unknown health=%s kill_event=%s kill_observer_active=%d kill_event_seen_before_request=%d kill_saturated=%d kill_dropped=%d kill_busy=%d health_reason=%s health_current=%d health_max=%d health_life=%u health_current_valid=%u health_max_valid=%u health_life_valid=%u health_identity_valid=%u health_gen_first=%u health_gen_last=%u health_index=%u health_sample_tick_ms=%llu health_finish_tick_ms=%llu request_tick_ms=%llu health_ops=%u health_update_ops_left=%u health_update_attempts=%u health_lifetime_attempts=%u",
            cc_removal_diagnostic_count,entity,unit,(unsigned long long)resource,kind,factory_time,age,index,flags,health.status,cc_kill_status(kill),kill.active,kill.matched,kill.saturated,kill.dropped,kill.busy,health.reason,health.current,health.maximum,health.life,health.current_valid,health.maximum_valid,health.life_valid,health.identity_valid,(unsigned)health.generation_first,(unsigned)health.generation_last,health.index,(unsigned long long)health.sample_tick_ms,(unsigned long long)health.finish_tick_ms,(unsigned long long)request_tick_ms,health.ops,cc_health_ops_left,cc_health_attempts_update,cc_health_attempts_total);
    }
}

static int cc_address(uintptr_t at,size_t size)
{return at>=0x10000&&at<UINT64_C(0x800000000000)&&size<=UINT64_C(0x800000000000)-at;}
static int cc_memory(uintptr_t at,void *out,size_t n)
{
    if(!cc_address(at,n))return 0;
    if(!factory_reads_left){return 0;}
    --factory_reads_left;return hf->read(at,out,n)==0;
}
static uintptr_t cc_pointer(uintptr_t at)
{uintptr_t value=0;return cc_memory(at,&value,8)&&cc_address(value,1)?value:0;}

static int cc_spatial_read(uintptr_t at,void *out,size_t n)
{
    if(!hf||!hf->read||!cc_address(at,n)||!s_spatial_reads_left)return 0;
    --s_spatial_reads_left;
    return hf->read(at,out,n)==0;
}
static uintptr_t cc_spatial_ptr(uintptr_t at)
{
    uintptr_t value=0;
    return cc_spatial_read(at,&value,8)&&cc_address(value,1)?value:0;
}
static int cc_spatial_hash_find_raw(uintptr_t buckets,uint32_t hash_cap,uint32_t empty,uint32_t mult,
                                    uint32_t key,uint32_t *val_out)
{
    if(!key||key==UINT32_MAX||!cc_address(buckets,8)||!hash_cap||hash_cap>1048576u||key==empty)return 0;
    uint32_t start=key*mult;
    uint32_t limit=hash_cap<CC_SPATIAL_HASH_PROBES?hash_cap:CC_SPATIAL_HASH_PROBES;
    for(uint32_t p=0;p<limit;++p)
    {
        uint32_t idx=(hash_cap&(hash_cap-1u))==0u?((start+p)&(hash_cap-1u)):((start+p)%hash_cap);
        uint8_t pair[8];
        if(!cc_spatial_read(buckets+(uintptr_t)idx*8u,pair,8))return 0;
        uint32_t k=cc_u32(pair);
        if(k==key){*val_out=cc_u32(pair+4);return 1;}
        if(k==empty)return 0;
    }
    return 0;
}
static int cc_spatial_hash_find(uintptr_t header,uint32_t key,uint32_t *val_out)
{
    uint8_t h[20];
    if(!key||key==UINT32_MAX||!cc_spatial_read(header,h,sizeof h))return 0;
    return cc_spatial_hash_find_raw((uintptr_t)cc_u64(h),cc_u32(h+8),cc_u32(h+12),cc_u32(h+16),key,val_out);
}
static int cc_spatial_tm_find(const CcTransformMap *tm_map,uint32_t entity,uint32_t *idx_out)
{
    if(!tm_map||!tm_map->tm)return 0;
    return cc_spatial_hash_find_raw(tm_map->buckets,tm_map->tm_hash_cap,tm_map->empty,tm_map->mult,entity,idx_out);
}

static uint32_t cc_hash_u32(uint32_t v)
{
    uint32_t x=v*0x9E3779B1u;
    x^=x>>16;
    return x;
}

static void cc_clear_factory_lives(void)
{
    cc_journal_report(1);
    unsigned first=cc_next_life(0);
    if(first<CC_MAX_LIVES||s_unit_ht_dirty)
    {
        for(unsigned i=first;i<CC_MAX_LIVES;i=cc_next_life(i+1u))
            cc_release_life(&factory_lives[i]);
        memset(factory_unit_ht,0,sizeof factory_unit_ht);
    }
    s_em_bulk_valid=0;
    s_em_index_valid=0;
    factory_free_cursor=0;
    s_unit_ht_dirty=0;
    s_have_em_metrics=0;
    s_was_critical_exhaustion=0;
    s_live_entity_count=0;
    s_em_free_slots=CC_EM_MAX_DESC_CAP;
    s_tracked_corpses=0;
    s_report_max_tier=0;
}

static void cc_unit_ht_insert(uint32_t unit,unsigned idx)
{
    uint32_t h=cc_hash_u32(unit)&CC_UNIT_HT_MASK;
    for(unsigned p=0;p<CC_UNIT_HT_SIZE;++p)
    {
        uint32_t k=(h+p)&CC_UNIT_HT_MASK;
        uint16_t cur=factory_unit_ht[k];
        if(!cur||cur==(uint16_t)(idx+1u)){factory_unit_ht[k]=(uint16_t)(idx+1u);return;}
    }
}

static void cc_rebuild_unit_ht(void)
{
    memset(factory_unit_ht,0,sizeof factory_unit_ht);
    for(unsigned i=cc_next_life(0);i<CC_MAX_LIVES;i=cc_next_life(i+1u))
    {
        if(factory_lives[i].used&&factory_lives[i].unit)
            cc_unit_ht_insert(factory_lives[i].unit,i);
    }
    s_unit_ht_dirty=0;
}

static int cc_factory_resource(uint64_t resource)
{
    /* Binary search sorted cc_targets[142] in <= 8 comparisons. */
    size_t lo=0,hi=CC_COUNT(cc_targets);
    while(lo<hi)
    {
        size_t mid=lo+(hi-lo)/2u;
        uint64_t cur=cc_targets[mid].resource;
        if(cur==resource)return 1;
        if(cur<resource)lo=mid+1u;
        else hi=mid;
    }
    for(unsigned i=0;i<CC_COUNT(cc_owned_aliases);++i)if(resource==cc_owned_aliases[i])return 1;
    for(unsigned i=0;i<CC_COUNT(cc_supplementary_heavy_wrecks);++i)if(resource==cc_supplementary_heavy_wrecks[i])return 1;
    static const uint64_t parts[]={UINT64_C(0xB971B1141E1CBFAC),UINT64_C(0x49674794A165EDA8),
        UINT64_C(0x8FB47DD28B398CF7),UINT64_C(0xB8580CAC32214FC0)};
    for(unsigned i=0;i<CC_COUNT(parts);++i)if(resource==parts[i])return 1;
    return 0;
}

static uintptr_t cc_em_base_for(uintptr_t root)
{
    return (s_em_desc_base && root==factory_registry) ? s_em_desc_base : (root+0xF32F18u);
}

static uint32_t cc_em_cap_for(uintptr_t root)
{
    uint32_t cap=(s_em_desc_base && root==factory_registry) ? s_em_desc_cap : CC_EM_DESC_CAP;
    return (cap>0u && cap<=CC_EM_MAX_DESC_CAP) ? cap : CC_EM_DESC_CAP;
}

static void cc_snapshot_em_descriptors(uintptr_t root)
{
    uintptr_t em_base=cc_em_base_for(root);
    uint32_t em_cap=cc_em_cap_for(root);
    s_em_bulk_valid=0;
    s_em_index_valid=0;
    s_have_em_metrics=0;
    s_live_entity_count=0u;
    s_em_free_slots=em_cap;
    if(!root||!em_base||!cc_memory(em_base,s_em_desc_buf,(size_t)em_cap*24u))return;
    uint32_t empty_id=UINT32_MAX;
    if(factory_game&&cc_memory(factory_game+0x348456Cu,&empty_id,4))
    {
        if(!empty_id)empty_id=UINT32_MAX;
    }
    else
    {
        empty_id=UINT32_MAX;
    }
    /* Pressure needs an exact count on every snapshot. Most frames use
     * cached identities and need no lookup table at all. */
    s_em_empty_id=empty_id;
    uint32_t live=0;
    for(unsigned idx=0;idx<em_cap;++idx)
    {
        const uint8_t *d=s_em_desc_buf+idx*24u;
        uint32_t ent=cc_u32(d+8);
        live+=(uint32_t)(cc_u64(d)!=0&&ent!=0&&ent!=UINT32_MAX&&ent!=empty_id);
    }
    s_live_entity_count=live;
    s_em_free_slots=(em_cap>live)?(em_cap-live):0u;
    s_em_bulk_valid=1;
    s_have_em_metrics=1;
}

static void cc_index_snapshot(uint32_t em_cap)
{
    memset(s_em_entity_ht,0,sizeof s_em_entity_ht);
    uint32_t empty_id=s_em_empty_id;
    for(unsigned idx=0;idx<em_cap;++idx)
    {
        const uint8_t *d=s_em_desc_buf+idx*24u;
        uint64_t res=cc_u64(d);
        uint32_t ent=cc_u32(d+8);
        if(!res||!ent||ent==UINT32_MAX||ent==empty_id)continue;
        uint32_t h=cc_hash_u32(ent)&CC_EM_HT_MASK;
        for(unsigned p=0;p<64u;++p)
        {
            uint32_t k=(h+p)&CC_EM_HT_MASK;
            if(!s_em_entity_ht[k]){s_em_entity_ht[k]=(uint16_t)(idx+1u);break;}
        }
    }
    s_em_index_valid=1;
}

static int cc_factory_descriptor(uintptr_t root,uint32_t entity,uint8_t out[24],uintptr_t *address)
{
    if(!root||!entity||entity==UINT32_MAX)return 0;
    uintptr_t em_base=cc_em_base_for(root);
    uint32_t em_cap=cc_em_cap_for(root);
    if(!em_base)return 0;
    if(s_em_bulk_valid)
    {
        if(!s_em_index_valid)cc_index_snapshot(em_cap);
        uint32_t h=cc_hash_u32(entity)&CC_EM_HT_MASK;
        for(unsigned p=0;p<64u;++p)
        {
            uint16_t slot=s_em_entity_ht[(h+p)&CC_EM_HT_MASK];
            if(!slot)break;
            unsigned idx=(unsigned)slot-1u;
            if(idx>=em_cap)continue;
            const uint8_t *d=s_em_desc_buf+idx*24u;
            if(cc_u32(d+8)==entity)
            {
                *address=em_base+24u*(uintptr_t)idx;
                memcpy(out,d,24);
                return 1;
            }
        }
    }
    uint8_t map[20];
    if(!cc_memory(root+0xF1AEB0,map,sizeof map))return 0;
    uintptr_t entries=(uintptr_t)cc_u64(map);uint32_t count=cc_u32(map+8),empty=cc_u32(map+12),mult=cc_u32(map+16);
    if(!cc_address(entries,8)||!count||count>1048576||(count&(count-1))||entity==empty)return 0;
    for(uint32_t probe=0;probe<count&&probe<128;++probe)
    {
        uint8_t row[8];
        if(!cc_memory(entries+8u*((entity*mult+probe)&(count-1)),row,8))return 0;
        if(cc_u32(row)==entity)
        {
            uint32_t index=cc_u32(row+4);if(index>=em_cap)return 0;
            *address=em_base+24u*(uintptr_t)index;
            return cc_memory(*address,out,24)&&cc_u32(out+8)==entity;
        }
        if(cc_u32(row)==empty)return 0;
    }
    return 0;
}

static CcFactoryLife *cc_factory_life(uint32_t unit,uint32_t entity)
{
    (void)entity;
    uint32_t h=cc_hash_u32(unit)&CC_UNIT_HT_MASK;
    for(unsigned p=0;p<CC_UNIT_HT_SIZE;++p)
    {
        uint16_t slot=factory_unit_ht[(h+p)&CC_UNIT_HT_MASK];
        if(!slot)break;
        CcFactoryLife *life=&factory_lives[slot-1u];
        if(life->used&&life->unit==unit)return life;
    }
    /* Old owners stay put until the scan finishes. Once full, no new slot
     * can appear before cc_release_life. Existing owners still resolve above. */
    if(s_lives_full)return NULL;
    unsigned idx=cc_find_life_bit(factory_free_cursor,UINT64_MAX);
    if(idx>=CC_MAX_LIVES&&factory_free_cursor)idx=cc_find_life_bit(0,UINT64_MAX);
    if(idx>=CC_MAX_LIVES){s_lives_full=1;return NULL;}
    CcFactoryLife *life=&factory_lives[idx];
    factory_free_cursor=(idx+1u)%CC_MAX_LIVES;
    memset(life,0,sizeof *life);
    life->used=1;
    s_used_lives[idx>>6]|=UINT64_C(1)<<(idx&63u);
    life->unit=unit;
    life->last_request=-1000.f;
    cc_unit_ht_insert(unit,idx);
    return life;
}

static int cc_corpse_wrapper(uint64_t resource)
{return resource==UINT64_C(0x62928899DAC02979)||resource==UINT64_C(0xC6D5AF4610B26661)||resource==UINT64_C(0x9C311C48F9609212);}

/* Union native membership with requests already observed this update.
 * A callback can replace a slot without changing the count or address. */
static int cc_merge_pending(uint32_t count,uint32_t em_cap)
{
    uint32_t rows[2048];
    if(count>=CC_COUNT(rows)||(count&&!cc_memory(pending_list,rows,(size_t)count*sizeof rows[0])))return 0;
    for(unsigned i=0;i<count;++i)
    {
        if(rows[i]>=em_cap)return 0;
        pending_bits[rows[i]/8]|=(uint8_t)(1u<<(rows[i]%8));
    }
    pending_count_snapshot=count;
    pending_checked_removals=s_removals_this_frame;
    return 1;
}

static int cc_factory_pending(uintptr_t root,uint32_t index)
{
    uint32_t em_cap=cc_em_cap_for(root);
    if(index>=em_cap)return -1;
    if(pending_state&&pending_root!=root)return -1;
    if(!pending_state)
    {
        uint32_t count;pending_root=root;pending_state=-1;
        if(!cc_memory(root+0xF3EF18,&count,4))return -1;
        pending_list=cc_pointer(root+0xF3EF20);
        memset(pending_bits,0,sizeof pending_bits);
        if(!pending_list||!cc_merge_pending(count,em_cap))return -1;
        pending_state=1;
    }
    if(pending_state<0)return -1;
    return (pending_bits[index/8]>>(index%8))&1;
}

/* Pass 1: Track corpse lifetimes and classify identities without spending
 * removal_budget on arbitrary factory_cursor hits. */
static CcFactoryLife *s_scan_order[CC_MAX_LIVES];
static unsigned s_scan_count;
static void cc_factory_select_row(uintptr_t at,const uint8_t row[64],float dt)
{
    uint32_t unit=cc_u32(row),entity=cc_u32(row+4),kind=cc_u32(row+8);
    if((kind!=1&&kind!=2)||!unit||!entity||entity==UINT32_MAX)return;
    float remaining=cc_f32(row+12);
    if(!isfinite(remaining)||remaining<-3600.f||remaining>3600.f)return;
    CcFactoryLife *life=cc_factory_life(unit,entity);if(!life)return;
    if(life->stamp!=factory_stamp)
    {
        if(s_scan_count>=CC_MAX_LIVES)return;
        s_scan_order[s_scan_count++]=life;
        life->stamp=factory_stamp;
        life->elapsed+=dt;
        life->row_stamp=0;
        life->current_kind=0;
        life->row_at=0;
        life->row_ptr=NULL;
    }
    /* A duplicate phase-one row cannot replace the already selected wreck
     * identity, even when the scan starts partway through the queue. */
    if(life->row_stamp==factory_stamp)
    {
        if(kind<life->current_kind)return;
        if(kind==life->current_kind)
        {
            if(life->row_ptr&&cc_u32(life->row_ptr+4)!=entity)
            {
                /* Conflicting owners in the same phase. Neither may borrow
                 * the other's age, regardless of the rotating scan cursor. */
                life->row_ptr=NULL;
                life->row_at=0;
                life->elapsed=0.f;
            }
            return;
        }
    }
    life->row_stamp=factory_stamp;
    life->current_kind=kind;
    life->row_at=at;
    life->row_ptr=row;
}

static int cc_settled(const CcFactoryLife *life)
{
    return life->elapsed>=s_effective_delay_s&&
        (s_effective_delay_s<=CC_CRITICAL_MIN_SETTLE_S||
         life->elapsed-life->phase2_start>=CC_PHASE2_VISUAL_SETTLE_S);
}

static void cc_factory_classify(uintptr_t root,CcFactoryLife *life,float dt)
{
    if(!life->row_ptr)return;
    uint32_t unit=life->unit,entity=cc_u32(life->row_ptr+4),kind=life->current_kind;
    if(!life->classified&&life->entity!=entity)
    {
        life->entity=entity;
        life->elapsed=dt;
    }
    if(life->retry_entity==entity&&life->retry_kind==kind&&life->elapsed<life->resolve_retry_at)
        return;
    int changed=!life->classified||life->entity!=entity||life->checked_kind!=kind;
    int due=kind==2&&life->supported&&(life->identity[20]&1)&&cc_settled(life)&&life->elapsed>=life->retry_at;
    if(!changed&&life->elapsed<life->next_check&&!(due&&removal_budget))return;

    uintptr_t em_base=cc_em_base_for(root);
    uint32_t em_cap=cc_em_cap_for(root);
    uintptr_t em_end=em_base+(uintptr_t)em_cap*24u;
    uint8_t identity[24];uintptr_t descriptor=life->descriptor;
    int bulk_cached=life->classified&&life->entity==entity&&descriptor&&em_base&&
        s_em_bulk_valid&&descriptor>=em_base&&descriptor<em_end&&((descriptor-em_base)%24u==0u)&&
        (memcpy(identity,s_em_desc_buf+(descriptor-em_base),24),1)&&
        cc_u32(identity+8)==entity&&cc_u32(identity+12)==unit;
    if(!bulk_cached)
    {
        if(!s_em_bulk_valid)
        {
            if(!factory_resolves_left)return;
            --factory_resolves_left;
        }
        int direct_cached=life->classified&&life->entity==entity&&descriptor&&em_base&&
            cc_memory(descriptor,identity,24)&&
            cc_u32(identity+8)==entity&&cc_u32(identity+12)==unit;
        if(!direct_cached&&(!cc_factory_descriptor(root,entity,identity,&descriptor)||cc_u32(identity+12)!=unit))
        {
            life->next_check=life->resolve_retry_at=life->elapsed+.25f;
            life->retry_entity=entity;life->retry_kind=kind;
            return;
        }
    }
    life->resolve_retry_at=0;
    int known=life->classified;
    if(known&&life->entity==entity&&memcmp(life->identity,identity,16))
    {
        cc_observe_queue(life,"descriptor_change");
        cc_release_life(life);
        s_unit_ht_dirty=1;
        return;
    }
    /* A unit handle is recycled independently of its entity. Inherit age
     * only across the recognized owned phase-one -> phase-two wrapper handoff.
     * A wrapper of the same entity remains classified on later observations. */
    int wrapper=known&&life->supported&&kind==2u&&cc_corpse_wrapper(cc_u64(identity))&&
        (life->entity==entity||life->checked_kind==1u);
    if(known&&life->entity!=entity)cc_observe_queue(life,wrapper?"handoff":"replaced");
    if(known&&life->entity!=entity&&!wrapper)
    {
        life->elapsed=dt;
        life->last_request=-1000.f;
    }
    int supported=cc_factory_resource(cc_u64(identity))||wrapper;
    if(supported&&(!known||!life->supported))++factory_observed;
    if(life->entity!=entity){life->requested=0;life->retry_at=0;life->has_pos=0;life->pos_next_read=0;}
    if(changed)
        life->phase2_start=kind==2u?life->elapsed:0.f;
    life->classified=1;life->supported=supported;life->entity=entity;life->checked_kind=kind;
    life->descriptor=descriptor;memcpy(life->identity,identity,24);
    if(changed)cc_observe_queue(life,wrapper?"wrapper":"phase");
    life->next_check=life->elapsed+(supported?(s_active_reaper_tier>=2u?0.05f:.25f):1.f);
}

/* Reads world position (+0x2E0) and Stingray unit quaternion (+0x2D0) from
 * TransformManager / UnitManager (game.dll+0x3326508, record stride 0x308)
 * using the frame-cached 20-byte TransformManager hash header. */
static int cc_read_transform_pose(const CcTransformMap *tm_map,uint32_t entity,
                                  float pos_out[3],float fwd_out[3],int *has_fwd_out)
{
    if(has_fwd_out)*has_fwd_out=0;
    if(!tm_map||!tm_map->tm||!tm_map->tm_hash_cap||!tm_map->tm_data||!entity||entity==UINT32_MAX)return 0;
    uint32_t idx=0;
    if(!cc_spatial_tm_find(tm_map,entity,&idx)||idx>=tm_map->tm_hash_cap)return 0;
    float qp[7];
    if(!cc_spatial_read(tm_map->tm_data+(uintptr_t)idx*0x308u+0x2D0u,qp,sizeof qp))return 0;
    if(!isfinite(qp[4])||!isfinite(qp[5])||!isfinite(qp[6]))return 0;
    pos_out[0]=qp[4];pos_out[1]=qp[5];pos_out[2]=qp[6];
    if(fwd_out&&has_fwd_out&&isfinite(qp[0])&&isfinite(qp[1])&&isfinite(qp[2])&&isfinite(qp[3]))
    {
        float qlen2=qp[0]*qp[0]+qp[1]*qp[1]+qp[2]*qp[2]+qp[3]*qp[3];
        if(qlen2>=0.5f&&qlen2<=1.5f)
        {
            float inv=1.0f/sqrtf(qlen2);
            float qx=qp[0]*inv,qy=qp[1]*inv,qz=qp[2]*inv,qw=qp[3]*inv;
            float fx=2.0f*(qx*qy-qw*qz);
            float fy=1.0f-2.0f*(qx*qx+qz*qz);
            float fz=2.0f*(qy*qz+qw*qx);
            float fl2=fx*fx+fy*fy+fz*fz;
            if(isfinite(fl2)&&fl2>1e-4f)
            {
                float finv=1.0f/sqrtf(fl2);
                fwd_out[0]=fx*finv;fwd_out[1]=fy*finv;fwd_out[2]=fz*finv;
                *has_fwd_out=1;
            }
        }
    }
    return 1;
}

static unsigned cc_snapshot_player_views(uintptr_t root,CcTransformMap *tm_map_out,CcPlayerView players_out[4])
{
    memset(tm_map_out,0,sizeof *tm_map_out);
    if(!factory_game||!root)return 0;
    uintptr_t pm=cc_spatial_ptr(factory_game+CC_PLAYERS_RVA);
    if(!pm)return 0;
    uint32_t pcount=0;
    if(!cc_spatial_read(pm+0x84u,&pcount,4)||pcount==0u||pcount>4u)return 0;
    uintptr_t tm=cc_spatial_ptr(factory_game+CC_TRANSFORM_RVA);
    if(!tm)return 0;
    uint8_t tm_hdr[20];
    if(!cc_spatial_read(tm+0x40u,tm_hdr,sizeof tm_hdr))return 0;
    CcTransformMap tm_map;
    memset(&tm_map,0,sizeof tm_map);
    tm_map.tm=tm;
    tm_map.buckets=(uintptr_t)cc_u64(tm_hdr);
    tm_map.tm_hash_cap=cc_u32(tm_hdr+8u);
    tm_map.empty=cc_u32(tm_hdr+12u);
    tm_map.mult=cc_u32(tm_hdr+16u);
    /* tm+0x48 (tm_hash_cap) is the open-addressed hash bucket count (power-of-two <= 1M in Build 25480438);
     * hf->read safely guards [tm_data + (uintptr_t)idx * 0x308u + 0x2D0u]. */
    if(!cc_address(tm_map.buckets,8)||tm_map.tm_hash_cap==0u||tm_map.tm_hash_cap>1048576u)return 0;
    tm_map.tm_data=cc_spatial_ptr(tm+0x68u);
    if(!tm_map.tm_data)return 0;

    uint32_t em_cap=cc_em_cap_for(root);
    uintptr_t em_base=cc_em_base_for(root);
    unsigned living=0;
    for(uint32_t i=0;i<pcount&&living<4u;++i)
    {
        uint32_t life=0,net=CC_NET_ID_NONE;
        if(!cc_spatial_read(pm+0x2E0u+0x38u*i,&life,4)||life!=CC_PLAYER_LIFE_SPAWNED)continue;
        if(!cc_spatial_read(pm+0x3A8u+0x20u*i,&net,4)||net==CC_NET_ID_NONE)continue;
        uint32_t avatar=0,slot=0;
        if(cc_spatial_hash_find(root+0xF22EC8u,net,&slot)&&slot<em_cap)
        {
            if(s_em_bulk_valid)avatar=cc_u32(s_em_desc_buf+(size_t)slot*24u+8u);
            else if(em_base)cc_spatial_read(em_base+(uintptr_t)slot*24u+8u,&avatar,4);
        }
        else if(s_em_bulk_valid)
        {
            for(uint32_t s=0;s<em_cap;++s)
            {
                const uint8_t *d=s_em_desc_buf+(size_t)s*24u;
                if((cc_u32(d+16u)&0xFFFFu)==net&&cc_u64(d)!=0ULL)
                {
                    avatar=cc_u32(d+8u);
                    break;
                }
            }
        }
        if(!avatar||avatar==UINT32_MAX)continue;
        CcPlayerView pv;
        memset(&pv,0,sizeof pv);
        if(!cc_read_transform_pose(&tm_map,avatar,pv.pos,pv.fwd,&pv.has_fwd))continue;
        players_out[living++]=pv;
    }
    if(living>0u)*tm_map_out=tm_map;
    return living;
}

static void cc_classify_corpse_view(const float pos[3],const CcPlayerView players[4],unsigned player_count,
                                    int *out_near_in_cone,int *out_offscreen_or_far)
{
    int all_offscreen_or_far=1;
    int any_near_in_cone=0;
    for(unsigned p=0;p<player_count;++p)
    {
        float dx=pos[0]-players[p].pos[0];
        float dy=pos[1]-players[p].pos[1];
        float dz=pos[2]-players[p].pos[2];
        float dist=sqrtf(dx*dx+dy*dy+dz*dz);
        float dot=1.0f;
        if(players[p].has_fwd&&dist>=0.5f)
            dot=(dx*players[p].fwd[0]+dy*players[p].fwd[1]+dz*players[p].fwd[2])/dist;
        int in_cone=(!players[p].has_fwd)||(dist<0.5f)||(dot>CC_VIEW_CONE_MIN_DOT);
        if(dist<CC_NEAR_SHIELD_RADIUS_M&&in_cone)
            any_near_in_cone=1;
        if(dist<=CC_FAR_PRIORITY_RADIUS_M&&in_cone)
            all_offscreen_or_far=0;
    }
    *out_near_in_cone=any_near_in_cone;
    *out_offscreen_or_far=all_offscreen_or_far;
}

/* A callback may shrink the dynamic wreck list without changing the queue
 * pointer or clearing the retired rows. A byte match alone cannot establish
 * that the candidate still belongs to the live range. */
static int cc_queue_contains_row(uintptr_t queue,uintptr_t row)
{
    if(row<queue+0x18u)return 0;
    uintptr_t offset=row-queue;
    if(offset<0x818u)return (offset-0x18u)%64u==0;
    if(offset<0x820u||(offset-0x820u)%64u)return 0;
    uintptr_t idx=(offset-0x820u)/64u;
    uint32_t n=0;
    return idx<CC_MAX_WRECK_ROWS&&cc_memory(queue+0x818u,&n,4)&&n<=65536u&&idx<n;
}

/* Native teardown can remove a wreck's health record before the queue row. */
static int cc_removal_health(CcFactoryLife *life,CcHealthSnapshot *sample)
{
    *sample=cc_health_removal_snapshot(hf,self,life->entity,life->identity);
    if(cc_stopped()||pending_state<0||!life->used)return 0;
    if(sample->identity_valid)
    {
        if(sample->absent_valid||(sample->current_valid&&sample->current<=0&&
           sample->life_valid&&sample->life>=2u))return 1;
    }
    else if(!sample->recovered)
    {
        life->retry_at=life->elapsed+.25f;
        life->next_check=life->retry_at;
        return 0;
    }

    /* A recovered actor must settle again before a later removal. */
    cc_release_life(life);
    s_unit_ht_dirty=1;
    return 0;
}

static int cc_removal_authorized(const CcFactoryLife *life,uint32_t stamp,uint32_t entity,uint32_t unit,int final_check)
{
    if(cc_stopped()||pending_state<0)return 0;
    int enabled=final_check ? config.enabled&&config.extra_cleanup&&cc_in_mission_now()&&cc_is_host_or_solo()
                            : cc_extra_enabled()&&cc_live_world(factory_game);
    if(enabled)
        return !cc_stopped()&&!cc_changing_state&&!cc_mission_ended&&!cc_player_change&&pending_state>=0&&life->used&&life->stamp==stamp&&
               life->entity==entity&&life->unit==unit;
    pending_state=-1;
    removal_budget=0;
    cc_clear_factory_lives();
    factory_credit=0;
    return 0;
}

static void cc_factory_try_evict(uintptr_t root,uintptr_t queue,CcFactoryLife *life)
{
    if(cc_stopped()||!life||!life->row_ptr||!life->row_at)return;
    uint32_t entity=life->entity,unit=life->unit,kind=life->current_kind;
    /* Resolution may have deferred or failed after a new row was selected.
     * Comparing that row to a fresh copy alone cannot prove it belongs to
     * the cached descriptor. Bind the entire tuple before any removal work. */
    if(life->checked_kind!=kind||cc_u32(life->row_ptr)!=unit||
       cc_u32(life->row_ptr+4)!=entity||cc_u32(life->row_ptr+8)!=kind)return;
    uintptr_t descriptor=life->descriptor;
    /* Phase 1 contributes to age; only phase 2 on SOLO/HOST may request removal. */
    if(!life->supported||kind!=2u||
       !cc_settled(life)||!native_remove_entity||!removal_budget||
       life->elapsed<life->retry_at||!(life->identity[20]&1u))return;

    uintptr_t em_base=cc_em_base_for(root);
    uint32_t em_cap=cc_em_cap_for(root);
    uintptr_t em_end=em_base+(uintptr_t)em_cap*24u;
    if(!root||!em_base||descriptor<em_base||descriptor>=em_end||(descriptor-em_base)%24u)return;
    uint32_t index=(uint32_t)((descriptor-em_base)/24u);
    int queued=cc_factory_pending(root,index);
    if(queued){life->retry_at=life->elapsed+(queued>0?1.f:.25f);life->next_check=life->retry_at;return;}

    CcHealthSnapshot health_before_request;
    if(!cc_removal_health(life,&health_before_request))return;

    uint8_t again[24],current[64];uint32_t count;
    if(!cc_memory(descriptor,again,24)||memcmp(again,life->identity,24)||
       cc_pointer(factory_game+0x346BF98)!=root||cc_pointer(factory_game+0x346D500)!=queue||
       !cc_queue_contains_row(queue,life->row_at)||
       !cc_memory(life->row_at,current,64)||memcmp(current,life->row_ptr,64)||
       !cc_memory(root+0xF3EF18,&count,4)||count>=2040u||
       count<pending_count_snapshot||count>pending_count_snapshot+s_removals_this_frame||
       cc_pointer(root+0xF3EF20)!=pending_list)
    {pending_state=-1;life->retry_at=life->elapsed+.25f;return;}

    if(cc_stopped()||pending_state<0)return;
    /* Only refresh when another candidate could actually issue a request. */
    if((pending_checked_removals!=s_removals_this_frame||count!=pending_count_snapshot)&&
       !cc_merge_pending(count,em_cap))
    {pending_state=-1;life->retry_at=life->elapsed+.25f;return;}
    if((pending_bits[index/8]>>(index%8))&1u)
    {life->retry_at=life->elapsed+1.f;life->next_check=life->retry_at;return;}
    if(cc_stopped()||pending_state<0)return;
    CcKillSnapshot kill_before_request=cc_kill_snapshot(entity);
    const float request_age=life->elapsed;
    const uint32_t request_stamp=life->stamp;
    /* The queue_update hook runs this synchronously on factory_thread.
     * HfApi has no transaction across reads, session checks and removal.
     * Finish difficulty and health reads before the read-free mission and host check. */
    if(!cc_removal_authorized(life,request_stamp,entity,unit,0))return;
    if(!cc_removal_health(life,&health_before_request))return;
    if(!cc_removal_authorized(life,request_stamp,entity,unit,1))return;
    uint64_t request_tick_ms=GetTickCount64();
    --removal_budget;
    factory_credit=fmaxf(0.f,factory_credit-1.f);
    ++s_removals_this_frame;
    native_remove_entity(root,entity);
    /* SESSION_END may have fired during the call. Keep all state resident,
     * without logging through the stopped host or issuing another request. */
    if(cc_stopped())return;
    /* Report the issued request from the verified pre-call copy. Disable
     * or authority changes can clear the owner during either callback. */
    cc_record_removal(entity,unit,cc_u64(again),kind,request_age,index,again[20],kill_before_request,health_before_request,request_tick_ms);
    if(cc_stopped()||!life->used||life->stamp!=request_stamp||life->unit!=unit||life->entity!=entity)
    {pending_state=-1;return;}
    pending_bits[index/8]|=(uint8_t)(1u<<(index%8));
    life->last_request=life->elapsed;life->retry_at=life->elapsed+1.f;life->next_check=life->retry_at;
    life->requested=1;++factory_expired;
}

/* Pass 2: Oldest + Off-Screen/Far (>35m) Priority Eviction with <28m forward
 * view-cone near-player shield in Tiers 1-3. Fails open cleanly to pure age
 * order when PlayerManager/TransformManager are unavailable (e.g. unit tests). */
static void cc_factory_evict_due(uintptr_t root,uintptr_t queue,float base_delay_s)
{
    if(!removal_budget||!native_remove_entity)return;

    unsigned cand_count=0;
    for(unsigned i=cc_next_life(0);i<CC_MAX_LIVES;i=cc_next_life(i+1u))
    {
        CcFactoryLife *life=&factory_lives[i];
        if(!life->used||life->stamp!=factory_stamp||life->row_stamp!=factory_stamp)continue;
        if(!life->classified||!life->supported||life->current_kind!=2u)continue;
        if(!(life->identity[20]&1u)||!cc_settled(life)||life->elapsed<life->retry_at)continue;
        if(!life->row_ptr||!life->row_at)continue;
        s_evict_cands[cand_count].life=life;
        s_evict_cands[cand_count].elapsed=life->elapsed;
        s_evict_cands[cand_count].score=life->elapsed;
        s_evict_cands[cand_count].is_offscreen_or_far=0;
        s_evict_cands[cand_count].is_near_in_cone=0;
        ++cand_count;
    }
    if(!cand_count)return;

    s_spatial_reads_left=CC_SPATIAL_READS_MAX;
    CcPlayerView players[4];
    CcTransformMap tm_map;
    memset(&tm_map,0,sizeof tm_map);
    unsigned player_count=0;
    int shield=s_active_reaper_tier>=1u&&s_effective_delay_s>CC_CRITICAL_MIN_SETTLE_S;
    if(cand_count>=2u||shield)
        player_count=cc_snapshot_player_views(root,&tm_map,players);

    if(player_count>0u)
    {
        for(unsigned ci=0;ci<cand_count;++ci)
        {
            CcFactoryLife *life=s_evict_cands[ci].life;
            if(!life->has_pos||life->elapsed>=life->pos_next_read)
            {
                float p[3];
                if(cc_read_transform_pose(&tm_map,life->entity,p,NULL,NULL))
                {
                    memcpy(life->pos,p,sizeof p);
                    life->has_pos=1;
                    life->pos_next_read=life->elapsed+
                        ((life->elapsed>=CC_SETTLED_POS_AGE_S)?CC_SETTLED_POS_REFRESH_S:0.5f);
                }
            }
            if(life->has_pos)
            {
                cc_classify_corpse_view(life->pos,players,player_count,
                    &s_evict_cands[ci].is_near_in_cone,&s_evict_cands[ci].is_offscreen_or_far);
                s_evict_cands[ci].score=life->elapsed+
                    (s_evict_cands[ci].is_offscreen_or_far?CC_OFFSCREEN_BONUS_S:0.0f);
            }
        }
    }

    unsigned active_cands=cand_count;
    if(shield&&player_count>0u)
    {
        float shield_age=fmaxf(base_delay_s,CC_MIN_PHASE2_SETTLE_S);
        int have_older_or_offscreen=0;
        for(unsigned ci=0;ci<cand_count;++ci)
        {
            if(!s_evict_cands[ci].is_near_in_cone||s_evict_cands[ci].elapsed>=shield_age)
            {
                have_older_or_offscreen=1;
                break;
            }
        }
        if(!have_older_or_offscreen)
        {
            for(unsigned li=cc_next_life(0);li<CC_MAX_LIVES&&s_spatial_reads_left>8u;li=cc_next_life(li+1u))
            {
                CcFactoryLife *other=&factory_lives[li];
                if(!other->used||other->stamp!=factory_stamp||!other->supported)continue;
                if(!other->has_pos)
                {
                    float p[3];
                    if(cc_read_transform_pose(&tm_map,other->entity,p,NULL,NULL))
                    {
                        memcpy(other->pos,p,sizeof p);
                        other->has_pos=1;
                        other->pos_next_read=other->elapsed+
                            ((other->elapsed>=CC_SETTLED_POS_AGE_S)?CC_SETTLED_POS_REFRESH_S:0.5f);
                    }
                }
                if(!other->has_pos)continue;
                int near_cone=0,offscreen_far=0;
                cc_classify_corpse_view(other->pos,players,player_count,&near_cone,&offscreen_far);
                if(offscreen_far){have_older_or_offscreen=1;break;}
            }
        }
        if(have_older_or_offscreen)
        {
            unsigned kept=0;
            for(unsigned ci=0;ci<cand_count;++ci)
            {
                if(s_evict_cands[ci].is_near_in_cone&&s_evict_cands[ci].elapsed<shield_age)
                    continue;
                s_evict_cands[kept++]=s_evict_cands[ci];
            }
            active_cands=kept;
        }
    }
    if(!active_cands)return;

    /* Deterministic descending Shellsort by score, then elapsed, then unit ID. */
    for(unsigned gap=active_cands/2u;gap>0u;gap/=2u)
    {
        for(unsigned i=gap;i<active_cands;++i)
        {
            CcEvictCandidate tmp=s_evict_cands[i];
            unsigned j=i;
            while(j>=gap)
            {
                const CcEvictCandidate *prev=&s_evict_cands[j-gap];
                int better=(tmp.score>prev->score)||
                    (tmp.score==prev->score&&tmp.elapsed>prev->elapsed)||
                    (tmp.score==prev->score&&tmp.elapsed==prev->elapsed&&tmp.life->unit<prev->life->unit);
                if(!better)break;
                s_evict_cands[j]=*prev;
                j-=gap;
            }
            s_evict_cands[j]=tmp;
        }
    }

    for(unsigned ci=0;ci<active_cands;++ci)
    {
        if(cc_stopped()||pending_state<0||!removal_budget||!factory_reads_left||cc_health_attempts_update>=CC_HEALTH_ATTEMPTS_PER_UPDATE)
            break;
        cc_factory_try_evict(root,queue,s_evict_cands[ci].life);
    }
}

static int cc_factory_scan(uintptr_t root,uintptr_t queue,uint32_t raw_count,float dt,float base_delay_s)
{
    /* Never abort cleanup when raw_count > 128! Clamp to CC_MAX_WRECK_ROWS (2048). */
    if(raw_count>65536u)return 0;
    uint32_t scan_count=raw_count>CC_MAX_WRECK_ROWS?CC_MAX_WRECK_ROWS:raw_count;
    if(!cc_memory(queue+0x18,s_initial_rows,sizeof s_initial_rows)||
       (scan_count&&!cc_memory(queue+0x820,s_wreck_rows,(size_t)scan_count*64u)))return 0;
    unsigned total=32u+scan_count;
    unsigned step_stride=s_active_reaper_tier>=2u?64u:CC_RESOLVES_PER_UPDATE;
    s_scan_count=0;
    for(unsigned j=0;j<total;++j)
    {
        unsigned i=(factory_cursor+j)%total;
        if(i<32u)cc_factory_select_row(queue+0x18+(size_t)i*64u,s_initial_rows[i],dt);
        else cc_factory_select_row(queue+0x820+(size_t)(i-32u)*64u,s_wreck_rows[i-32u],dt);
    }
    for(unsigned i=0;i<s_scan_count;++i)
        cc_factory_classify(root,s_scan_order[i],dt);
    factory_cursor=(factory_cursor+step_stride)%total;
    cc_factory_evict_due(root,queue,base_delay_s);
    return 1;
}

/* The game's timer already handles the automatic 20 s window. Avoid a
 * second removal at that boundary only on healthy, unmodified D12 defaults.
 * Unknown occupancy, pressure and explicit host or menu settings keep the
 * normal cleanup path. Keep credit capped and ready if pressure returns. */
static int cc_default_natural_decay(int difficulty)
{
    const CdHostOptions *h=&g_last_host_opts;
    return difficulty==12 && g_host_opts_loaded && g_last_host_opts_init &&
        (h->active_mode==CD_MODE_CLONES || h->active_mode==CD_MODE_EMPIRE) &&
        h->theater_preset==CD_THEATER_CLONE_WARS &&
        h->chaos_intensity!=CD_CHAOS_OFF && h->chaos_intensity!=CD_CHAOS_ULTRAKILL &&
        h->faster_corpse_cleanup==1 && h->corpse_delay_seconds==-1 && !h->corpse_turbo_reaper &&
        !g_session_menu_edit_mtime && g_corpse_explicit_delay==-1 && !g_corpse_turbo_reaper &&
        config.enabled==1 && config.extra_cleanup==1 && config.seconds==CC_DEFAULT_NATURAL_DECAY_S &&
        s_em_bulk_valid && s_have_em_metrics && s_active_reaper_tier==0u &&
        s_effective_delay_s==CC_THEATER_NATURAL_DECAY_S;
}

static void cc_factory_before(uintptr_t queue,float dt)
{
    cc_health_begin_update();
    cc_queue_this_tick=0;
    factory_reads_left=2048u;factory_resolves_left=CC_RESOLVES_PER_UPDATE;pending_state=0;
    removal_budget=0;s_em_bulk_valid=0;s_removals_this_frame=0;
    if(!cc_extra_enabled()||!cc_live_world(factory_game)||!isfinite(dt)||dt<0||dt>1||
       !factory_game||cc_pointer(factory_game+0x346D500)!=queue)
    {cc_clear_factory_lives();factory_credit=0;return;}
    uintptr_t registry=cc_pointer(factory_game+0x346BF98);
    if(!registry){cc_clear_factory_lives();factory_credit=0;return;}
    if(registry!=factory_registry)
    {cc_clear_factory_lives();factory_registry=registry;factory_cursor=0;}
    CdEmLayout em_layout=cd_em_resolve_hf(factory_game,hf?hf->read:NULL);
    uintptr_t next_em_base=cd_em_records_base(registry,em_layout.records_offset);
    if(next_em_base!=s_em_desc_base||em_layout.bounded_capacity!=s_em_desc_cap)
    {cc_clear_factory_lives();s_em_desc_base=next_em_base;s_em_desc_cap=em_layout.bounded_capacity;factory_cursor=0;}

    uint32_t raw_count=0;
    if(!cc_memory(queue+0x818,&raw_count,4)||raw_count>65536u)return;
    s_last_wreck_count=raw_count;

    uint32_t em_cap=cc_em_cap_for(registry);
    uint32_t critical_free=(em_cap*CC_CRITICAL_FREE_PCT)/100u;
    int sampled_difficulty=0;
    int theater=cc_theater_active_observed(&sampled_difficulty);
    if(theater||raw_count>=1u||!s_have_em_metrics||
       s_em_free_slots<critical_free||s_was_critical_exhaustion||(factory_stamp&3u)==0u)
        cc_snapshot_em_descriptors(registry);

    uint32_t active_supported=0u;
    for(unsigned i=cc_next_life(0);i<CC_MAX_LIVES;i=cc_next_life(i+1u))
        if(factory_lives[i].used&&factory_lives[i].supported)++active_supported;
    s_tracked_corpses=raw_count>active_supported?raw_count:active_supported;

    uint32_t live_entities=s_have_em_metrics?s_live_entity_count:0u;
    uint32_t em_free=s_have_em_metrics?s_em_free_slots:em_cap;
    uint32_t tracked_corpses=s_tracked_corpses;

    uint32_t tier1_live=(em_cap*CC_TIER1_OCCUPANCY_PCT)/100u;
    uint32_t tier1_free=em_cap-tier1_live;
    uint32_t tier2_live=(em_cap*CC_TIER2_OCCUPANCY_PCT)/100u;
    uint32_t tier2_free=em_cap-tier2_live;
    uint32_t tier3_live=(em_cap*CC_TIER3_OCCUPANCY_PCT)/100u;
    uint32_t tier3_free=em_cap-tier3_live;

    int explicit_delay=cc_explicit_delay_for_theater(theater);
    int explicit_nonneg_delay=(explicit_delay>=0);
    int turbo=cc_turbo_for_theater(theater);
    float base_delay_s=cc_effective_reaper_base_seconds(theater,explicit_delay);
    int critical_exhaustion=(s_em_bulk_valid&&s_have_em_metrics&&em_free<critical_free);
    unsigned max_budget=4u;
    float rate_per_s=24.f;
    if(critical_exhaustion)
    {
        s_active_reaper_tier=3u;
        s_effective_delay_s=CC_CRITICAL_MIN_SETTLE_S;
        max_budget=12u;rate_per_s=240.f;factory_resolves_left=384u;factory_reads_left=1536u;
    }
    else if((s_have_em_metrics&&(live_entities>=tier3_live||em_free<=tier3_free))||tracked_corpses>=CC_TIER3_TRACKED_CORPSES)
    {
        s_active_reaper_tier=3u;
        s_effective_delay_s=fmaxf(CC_MIN_PHASE2_SETTLE_S,
            explicit_nonneg_delay?base_delay_s:fminf(base_delay_s,CC_TIER3_DELAY_S));
        max_budget=10u;rate_per_s=120.f;factory_resolves_left=256u;factory_reads_left=1280u;
    }
    else if((s_have_em_metrics&&(live_entities>=tier2_live||em_free<=tier2_free))||tracked_corpses>=CC_TIER2_TRACKED_CORPSES)
    {
        s_active_reaper_tier=2u;
        s_effective_delay_s=fmaxf(CC_MIN_PHASE2_SETTLE_S,
            explicit_nonneg_delay?base_delay_s:fminf(base_delay_s,CC_TIER2_DELAY_S));
        max_budget=6u;rate_per_s=48.f;factory_resolves_left=128u;factory_reads_left=768u;
    }
    else if((s_have_em_metrics&&(live_entities>=tier1_live||em_free<=tier1_free))||tracked_corpses>=CC_TIER1_TRACKED_CORPSES)
    {
        s_active_reaper_tier=1u;
        s_effective_delay_s=fmaxf(CC_MIN_PHASE2_SETTLE_S,
            explicit_nonneg_delay?base_delay_s:fminf(base_delay_s,CC_TIER1_DELAY_S));
        max_budget=4u;rate_per_s=32.f;factory_resolves_left=64u;factory_reads_left=512u;
    }
    else
    {
        s_active_reaper_tier=0u;
        s_effective_delay_s=base_delay_s;
        max_budget=4u;rate_per_s=24.f;factory_resolves_left=32u;factory_reads_left=384u;
    }
    /* Turbo reaper NEVER shortens Tier 0 (<= 75% EM occupancy); only assists Tiers 1-2 above 75%. */
    if(turbo&&s_active_reaper_tier>=1u&&s_active_reaper_tier<=2u)
    {
        if(!explicit_nonneg_delay)
            s_effective_delay_s=fminf(s_effective_delay_s,fmaxf(CC_TIER2_DELAY_S,CC_MIN_PHASE2_SETTLE_S));
        if(max_budget<8u)max_budget=8u;
        if(rate_per_s<60.f)rate_per_s=60.f;
        if(factory_resolves_left<128u)factory_resolves_left=128u;
        if(factory_reads_left<768u)factory_reads_left=768u;
    }
    if(s_active_reaper_tier>s_report_max_tier)s_report_max_tier=s_active_reaper_tier;

    factory_time+=dt;
    factory_credit=fminf((float)max_budget,factory_credit+dt*rate_per_s);
    if(critical_exhaustion&&!s_was_critical_exhaustion&&factory_credit<4.f)
        factory_credit=4.f;
    s_was_critical_exhaustion=critical_exhaustion;
    if(factory_credit>=1.f&&!cc_default_natural_decay(sampled_difficulty))
        removal_budget=(unsigned)factory_credit;

    if(++factory_stamp==0){cc_clear_factory_lives();factory_stamp=1;}
    if(!cc_factory_scan(registry,queue,raw_count,dt,base_delay_s)||cc_stopped())return;
    /* A request can return to ship or lose authority without a separate
     * inactive tick. Never carry settled rows and credit into re-entry. */
    if(!cc_extra_enabled())
    {
        cc_clear_factory_lives();
        factory_credit=0;
        return;
    }
    int evicted=s_unit_ht_dirty;
    for(unsigned i=cc_next_life(0);i<CC_MAX_LIVES;i=cc_next_life(i+1u))
    {
        if(factory_lives[i].used&&factory_lives[i].stamp!=factory_stamp)
        {
            cc_observe_queue(&factory_lives[i],"unseen");
            cc_release_life(&factory_lives[i]);evicted=1;
        }
    }
    if(evicted)cc_rebuild_unit_ht();

    cc_journal_pump(0);
    if(factory_time>=factory_next_report)
    {
        cc_journal_report(0);
        factory_next_report=factory_time+CC_REPORT_INTERVAL_S;
        if(factory_observed!=factory_reported_observed||factory_expired!=factory_reported_expired)
        {
            hf->log(self,"Cleanup summary (30s): tracked=%u removed=%u (+%u) tier=%u (peak=%u) live_em=%u em_free=%u/%u wrecks=%u delay=%.2fs max_per_tick=%u turbo=%d",
                factory_observed,factory_expired,factory_expired-factory_reported_expired,
                s_active_reaper_tier,s_report_max_tier,live_entities,em_free,em_cap,
                tracked_corpses,s_effective_delay_s,max_budget,turbo);
            factory_reported_observed=factory_observed;factory_reported_expired=factory_expired;
            s_report_max_tier=s_active_reaper_tier;
        }
    }
}

static void cc_factory_update(uintptr_t queue,float dt)
{
    /* The original callback remains mandatory even when all mod work stops. */
    if(cc_stopped()||cc_changing_state){original_queue_update(queue,dt);return;}
    DWORD game_thread=(DWORD)InterlockedCompareExchange(&factory_thread,0,0);
    int own_thread=game_thread&&GetCurrentThreadId()==game_thread;
    int outer=own_thread&&!factory_observing;
    if(outer)factory_observing=1;
    /* A nested original can consume/reorder the queue under the current
     * batch. Forward it once, and resume only from a fresh outer scan. */
    else if(own_thread&&pending_state>0)pending_state=-1;
    original_queue_update(queue,dt);
    if(outer)
    {
        if(!cc_stopped())
        {
            if(factory_in_mission&&!cc_mission_ended&&!cc_player_change)
            {
                cc_factory_before(queue,dt);
                if(!cc_stopped()&&(cc_player_change||cc_mission_ended))cc_clear_factory_lives();
            }
            else
            {cc_clear_factory_lives();factory_credit=0;}
        }
        factory_observing=0;
    }
}

/* on() can replay GAME_LOADED inside initialization. Only a published
 * callback or a later business tick may consume that notification. */
static volatile LONG factory_load_pending;
static void cc_factory_consume_loaded(void)
{
    if(InterlockedCompareExchange(&cc_dispatch_publication,0,0)!=CC_DISPATCH_PUBLISHED||
       !InterlockedExchange(&factory_load_pending,0)||cc_stopped()||original_queue_update)return;
    size_t size=0;uintptr_t game=hf->module_base("game.dll",&size);
    if(!game||size!=74727424u)return;
    static const struct {uint32_t rva;const char *bytes;} pins[]={
        {0x13BE660,"4C 8B DC 53 55 56 57 41 54 48 81 EC 40 01 00 00 41 0F 29 73 C8 45 0F 29 43 A8 48 8B 05 8F D9 27"},
        {0x13BE690,"48 8D 59 24 4D 89 7B 18 44 0F 28 C1 41 BF 20 00 00 00"},
        {0x13BE710,"F3 0F 10 43 04 0F 2F C6 0F 86 0B 01 00 00"},
        {0x13BE84A,"44 39 A6 18 08 00 00 0F 86 0C 04 00 00"},
        {0x13BF30C,"45 89 67 04 41 8B DC 48 8B 35 4E 7B F6 01 4C 8B A4 24 F0 09 00 00 41 C7 47 08 02 00 00 00"},
        {0xFDC310,"48 89 5C 24 08 57 48 83 EC 30 3B 15 4C 82 4A 02"},
        {0xFDC3E6,"8B 97 18 EF F3 00 8B 40 04 48 8B 8F 20 EF F3 00 89 04 91 FF 87 18 EF F3"},
    };
    for(unsigned i=0;i<CC_COUNT(pins);++i)
        if(!hf->code_matches(game+pins[i].rva,pins[i].bytes))
        {hf->log(self,"Corpse lifecycle hook refused: native guard +%X",pins[i].rva);return;}
    if(cc_stopped())return;
    factory_game=game;
#ifdef CC_UNIT_TEST
    if(cc_test_remove_entity_override)native_remove_entity=cc_test_remove_entity_override;
    else
#endif
    native_remove_entity=(CcRemoveEntity)(game+0xFDC310);
    if(hf->hook(self,game+0x13BE660,(void *)cc_factory_update,(void **)&original_queue_update))
    {factory_game=0;native_remove_entity=NULL;hf->log(self,"Corpse lifecycle hook unavailable");return;}
    if(!cc_stopped())hf->log(self,"Corpse lifecycle hook installed; 2048-row wreck scan + >75%% 4096-EM oldest/offscreen reaper ready");
}
static void cc_factory_loaded(HfMod *mod,HfEvent event,void *user)
{
    (void)mod;(void)event;(void)user;
    if(cc_stopped())return;
    InterlockedExchange(&factory_load_pending,1);
    cc_factory_consume_loaded();
}
#endif

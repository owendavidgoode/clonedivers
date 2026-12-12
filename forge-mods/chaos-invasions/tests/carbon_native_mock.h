/* Shared native ABI fixtures; exercise real map and stride reads in production code. */
static uint8_t test_ball_mgr[0x80],test_ball_state[32*0x4C],test_ball_net[32*0x28];
static uint32_t test_ball_map[64][2];
static const uint8_t* __fastcall TestDefaultShipMeta(uint64_t hash)
{ static const uint32_t meta[3]={0,0,7}; return hash?(const uint8_t*)meta:NULL; }
static const uint8_t* __fastcall TestDefaultMountTable(uint64_t hash)
{ static const uint32_t mount[12]={7}; return hash?(const uint8_t*)mount:NULL; }
static void __fastcall TestNativeStick(void* mgr,uint32_t eid,const float* pos)
{
    (void)pos; CHECK(mgr==test_ball_mgr);
    unsigned slot=eid%32u;
    unsigned bucket=eid%64u;
    test_ball_map[bucket][0]=eid; test_ball_map[bucket][1]=slot;
    uint32_t child=eid+100000u;
    memcpy(test_ball_state+slot*0x4C+0x3C,&child,4);
    test_ball_net[slot*0x28]=1; test_ball_net[slot*0x28+1]=1;
}
static int TestAirReceipt(unsigned seq,int kind){return seq && kind!=CHAOS_SORTIE_NONE;}
static void InitCarbonNativeMocks(void)
{
    memset(test_ball_mgr,0,sizeof test_ball_mgr); memset(test_ball_map,0xFF,sizeof test_ball_map);
    uint32_t cap=64,empty=UINT32_MAX,mult=1,total=32;
    uintptr_t map=(uintptr_t)test_ball_map,state=(uintptr_t)test_ball_state,net=(uintptr_t)test_ball_net,mgr=(uintptr_t)test_ball_mgr;
    memcpy(test_ball_mgr+0x18,&total,4); memcpy(test_ball_mgr+0x30,&map,8);
    memcpy(test_ball_mgr+0x38,&cap,4); memcpy(test_ball_mgr+0x3C,&empty,4); memcpy(test_ball_mgr+0x40,&mult,4);
    memcpy(test_ball_mgr+0x50,&state,8); memcpy(test_ball_mgr+0x60,&net,8);
    memcpy(g_arena_game+CHAOS_BALL_MANAGER_RVA,&mgr,8);
    g_test_air_receipt=TestAirReceipt;
    g_test_ball_stick=TestNativeStick; g_test_ship_meta=TestDefaultShipMeta; g_test_mount_table=TestDefaultMountTable;
}

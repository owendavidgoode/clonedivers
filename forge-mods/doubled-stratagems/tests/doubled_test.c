#undef NDEBUG
#include <assert.h>
#include "../src/doubled_stratagems.c"

struct HfMod { const HfApi* api; };
static HfApi mock;
static struct HfMod mod = {&mock};
static unsigned checks, hooks, refused, removed, moved, builds, uses, hudCalls;
static unsigned bad, state = HF_STATE_MISSION;
static uint8_t difficulty;
static const uintptr_t base = 0x180000000ull, world = 0x200000000ull, level = 0x300000000ull;
static uint8_t widgets[0x37720];
static Loadout sample;
static const char* id = "25480438";
static const char* folder;
static int memFail, badSize;
#define CHECK(x) do { assert(x); ++checks; } while (0)

static const char* BuildId(void) { return id; }
static const char* Folder(HfMod* m) { return folder; }
static uint32_t State(HfMod* m) { return state; }
static void Log(HfMod* m, const char* fmt, ...) {}
static void Status(HfMod* m, const char* msg) {}
static int On(HfMod* m, HfEvent event, HfEventCallback callback, void* data)
{
    CHECK(event == HF_EVENT_GAME_LOADED);
    callback(m, event, data);
    return 0;
}
static uintptr_t Module(const char* name, size_t* size)
{
    CHECK(!strcmp(name, "game.dll"));
    *size = badSize ? 0 : 0x4744000;
    return base;
}
static int Matches(uintptr_t address, const char* expected)
{
    for (unsigned i = 0; i < sizeof pins / sizeof *pins; ++i)
        if (address == base + pins[i].rva && !strcmp(expected, pins[i].bytes)) return i+1 != bad;
    return 0;
}
static int Read(uintptr_t address, void* out, size_t size)
{
    if (memFail) return 1;
    if (address == base + CD_LG_CONTEXT_RVA) memcpy(out, &world, size);
    else if (address == world + CD_LG_CONTEXT_OFF) memcpy(out, &level, size);
    else if (address == level + CD_LG_DIFFICULTY_OFF) memcpy(out, &difficulty, size);
    else if (address == base + 0x33264F8) memcpy(out, &world, size);
    else memcpy(out, (void*)address, size);
    return 0;
}
static uintptr_t Original(uintptr_t context, Loadout* l)
{
    ++builds;
    if (l->count == 4)
    {
        memmove(l->slots+3, l->slots, 4*sizeof(Slot));
        memset(l->slots, 0, 3*sizeof(Slot));
        l->slots[0].type = 124; l->slots[1].type = 145; l->slots[2].type = 33;
        l->slots[0].state[1] = 1;
        l->count = 7;
        if (context == 1) l->slots[l->count++].type = 128;
        if (context == 2) l->count = 13;
        if (context == 3) l->slots[1].type = 0;
        if (context == 4) l->slots[4].type = 11;
    }
    return 42;
}
static uintptr_t NativeHud(uintptr_t menu, float dt, uint32_t player, float blend)
{
    CHECK(menu == (uintptr_t)widgets && dt == 1 && player == 2 && blend == 3);
    ++hudCalls;
    return 17;
}
static int Hook(HfMod* m, uintptr_t target, void* detour, void** original)
{
    if (++hooks == refused) return 1;
    if (target == base + HUD && detour == Hud) *original = NativeHud;
    else { CHECK(target == base + BUILD_LIST && detour == Build); *original = Original; }
    return 0;
}
static int Remove(HfMod* m, uintptr_t target) { CHECK(target == base + HUD); ++removed; return 0; }
static uint32_t Uses(uintptr_t mgr, int64_t peer, uint32_t type, char flag)
{
    CHECK(mgr == world && peer == 77 && !flag);
    ++uses;
    return type + 1000;
}
static void Position(uintptr_t widget, uint64_t packed)
{
    memcpy((void*)(widget+4), &packed, 8);
    ++moved;
}
static void Reset(void)
{
    memset(&sample, 0, sizeof sample);
    sample.count = 4;
    sample.peer = 77;
    for (unsigned i = 0; i < 4; ++i) sample.slots[i] = (Slot){i+18, 10+i, {9}};
    sample.slots[0].type = 118;
    sample.slots[16].type = 0xDEADBEEF;
}
static void TestGates(void)
{
    mock = (HfApi){.version=20, .size=sizeof mock, .build_id=BuildId, .game_state=State,
        .mod_folder=Folder, .on=On, .module_base=Module, .read=Read, .code_matches=Matches,
        .hook=Hook, .unhook=Remove, .log=Log, .set_status=Status};
    id = "27243501";
    CHECK(hellforge_mod_init(&mock,&mod) && !hooks);
    id = "25480438";
    CHECK(!Enabled(NULL));
    const char* enabled = folder;
    folder = ".";
    CHECK(!hellforge_mod_init(&mock,&mod) && !hooks);
    folder = enabled;
    CHECK(Enabled(folder));
    badSize = 1;
    CHECK(!hellforge_mod_init(&mock,&mod) && !armed && !hooks);
    badSize = 0;
    for (bad=1; bad <= sizeof pins / sizeof *pins; ++bad)
        CHECK(!hellforge_mod_init(&mock,&mod) && !armed && !hooks);
    bad = 0;
    for (refused=1; refused<=2; ++refused)
    {
        hooks=0;
        CHECK(!hellforge_mod_init(&mock,&mod) && !armed && hooks == refused);
    }
    CHECK(removed == 1);
    refused=hooks=0;
    CHECK(!hellforge_mod_init(&mock,&mod) && armed && hooks == 2);
    usesFor=Uses;
    position=Position;
}
static void TestBuild(void)
{
    for (int d = 0; d <= 16; ++d)
    {
        difficulty = d;
        Reset();
        Loadout vanilla = sample;
        Original(0, &vanilla);
        uses=builds=0;
        CHECK(Build(0,&sample)==42 && builds==1);
        if (d==11 || d==12)
        {
            CHECK(sample.count==11 && uses==4);
            CHECK(!memcmp(sample.slots, vanilla.slots, 7*sizeof(Slot)));
            CHECK(sample.slots[7].type == 22 && sample.slots[16].type==0xDEADBEEF);
            for (int i=7; i<11; ++i)
            {
                CHECK(sample.slots[i].uses == sample.slots[i].type+1000 && sample.slots[i].state[1]);
                for (int j=0; j<i; ++j) CHECK(sample.slots[i].type!=sample.slots[j].type);
            }
            Build(0,&sample);
            CHECK(sample.count==11 && uses==4);
        }
        else CHECK(!memcmp(&sample,&vanilla,sizeof sample) && !uses);
    }
    difficulty=11;
    for (unsigned i=2; i<=4; ++i)
    {
        Reset(); uses=0;
        Build(i,&sample);
        CHECK(!uses && sample.count==(i==2 ? 13 : 7));
    }
    Reset(); memFail=1;
    Build(0,&sample);
    CHECK(sample.count==7);
    memFail=0;
    uint32_t ids[13]={1,2,3,4,5,6,7,8,9,10,11,12}, out[4];
    CHECK(Choose(ids,4,out) && Choose(ids,12,out));
    CHECK(!Choose(ids,3,out) && !Choose(ids,13,out) && !Choose(ids,UINT32_MAX,out));
    ids[2]=150; CHECK(!Choose(ids,4,out));
    ids[2]=1; CHECK(!Choose(ids,4,out));
    Reset(); Build(1,&sample);
    CHECK(sample.count==12 && sample.slots[11].type==128);
}
static void TestHud(void)
{
    Anchors grid[8], origin={{-10,5},{0,0}};
    CHECK(!Grid(origin,NAN,30,grid) && !Grid(origin,100,0,grid));
    for (int scale=1; scale<=4; ++scale)
    {
        CHECK(Grid(origin,200*scale,40*scale,grid));
        for (int i=0; i<8; ++i)
        {
            CHECK(grid[i].open.x==210*scale*(i%4) && grid[i].open.y==-45*scale*(i/4));
            CHECK(grid[i].closed.x==grid[i].open.x-10 && grid[i].closed.y==grid[i].open.y+5);
            for (int j=0; j<i; ++j)
                CHECK(fabsf(grid[i].open.x-grid[j].open.x)>=200*scale ||
                      fabsf(grid[i].open.y-grid[j].open.y)>=40*scale);
        }
    }
    uintptr_t menu=(uintptr_t)widgets;
    for (unsigned i=0; i<16; ++i)
    {
        uintptr_t w=Widget(menu,i);
        float rect[6]={200,40,0,0,1,1};
        memcpy((void*)(w+12),rect,sizeof rect);
        Entry e={.visible=1,.slot=i,.type=sample.slots[i].type,
                 .anchors={{-10,-50*(float)i},{0,-50*(float)i}}};
        memcpy((void*)(w+DISPLAY),&e,sizeof e);
        memcpy((void*)(w+4),&e.anchors.open,sizeof(Point));
    }
    static uint8_t before[sizeof widgets];
    memcpy(before,widgets,sizeof widgets);
    difficulty=10; CHECK(Hud(menu,1,2,3)==17 && !moved);
    difficulty=12; state=HF_STATE_SHIP; Hud(menu,1,2,3);
    CHECK(!moved && !memcmp(before,widgets,sizeof widgets));
    state=HF_STATE_MISSION;
    widgets[FIRST+5*STRIDE+DISPLAY]=0;
    Hud(menu,1,2,3); CHECK(!moved);
    memcpy(widgets,before,sizeof widgets);
    Hud(menu,1,2,3); CHECK(moved==7 && hudCalls==4);
    for (int i=0; i<16; ++i)
    {
        uintptr_t w=Widget(menu,i);
        if (i<3 || i>=11) CHECK(!memcmp((void*)w,before+(w-menu),STRIDE));
        else {
            Point pos;
            memcpy(&pos,(void*)(w+4),8);
            CHECK(pos.x==210*((i-3)%4) && pos.y==-150-45*((i-3)/4));
        }
    }
    memcpy(before,widgets,sizeof widgets);
    Hud(menu,1,2,3); CHECK(moved==7 && !memcmp(before,widgets,sizeof widgets));
}
int main(int argc, char** argv)
{
    CHECK(argc==2);
    folder=argv[1];
    TestGates();
    TestBuild();
    TestHud();
    printf("PASS: %u checks, %zu pins, D1-D10 unchanged, D11/D12 bonuses and two-row HUD\n",
           checks, sizeof pins / sizeof *pins);
    return 0;
}

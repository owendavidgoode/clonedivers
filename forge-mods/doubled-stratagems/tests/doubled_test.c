#undef NDEBUG
#include <assert.h>
#include <stdarg.h>
#include "../src/doubled_stratagems.c"

struct HfMod { const HfApi* api; };
static HfApi mock;
static HfStateListener onState;
static int Subscribe(HfMod* m, uint32_t kind, HfListener fn, void* user, int32_t priority)
{
    if (kind!=HF_ON_STATE) return 0;
    onState=(HfStateListener)fn;
    return 1;
}
static struct HfMod mod = {&mock};
static unsigned checks, installed, refused, removed, moved, builds, hudCalls;
static unsigned bad, state = HF_STATE_MISSION;
static uint8_t difficulty;
static const uintptr_t base = 0x180000000ull, world = 0x200000000ull, level = 0x300000000ull;
static uint8_t widgets[0x37720];
static Loadout sample;
static const char* id = "25480438";
static int memFail, badSize;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #x); exit(1); } ++checks; } while (0)
#define COUNT(a) (sizeof(a)/sizeof(*(a)))

static const char* BuildId(void) { return id; }
static uint32_t State(HfMod* m) { return state; }
static unsigned diagnostics;
static char lines[4][640];
static void Log(HfMod* m, const char* fmt, ...)
{
    if (strncmp(fmt, "mission build ", 14)) return;
    CHECK(diagnostics < 4);
    va_list args;
    va_start(args, fmt);
    int len = vsnprintf(lines[diagnostics], sizeof lines[0], fmt, args);
    va_end(args);
    CHECK(len > 0 && (size_t)len < sizeof lines[0]);
    puts(lines[diagnostics++]);
}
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
/* Offline evidence for leaving the scalar booster path alone. No runtime
 * hook or dependency on these functions, including the RPC senders. */
static const Pin boosterPins[] = {
    {0x189ADCE, "41 83 FB 04 72 BF 41 BB FF FF FF FF"},
    {0x146E6DC, "8B 87 AC 58 16 00 BD 15 00 00 00 3B C5 0F 42 E8 44 8B C5 E8 0C 71 40 FF"},
    {0x146E742, "B9 24 91 50 5D C7 44 24 40 06 00 00 00"},
    {0x146E765, "E8 C6 FC 76 FF 48 8D 8F E8 20 06 00 8B D6 E8 C8 55 42 00"},
    {0x18D4760, "39 19 74 10 FF C0 48 83 C1 04 83 F8 04 72 F1"},
    {0x875886, "B9 C5 61 C0 71 E8 A0 8B 36 00"},
    {0x8759C9, "48 C1 E1 06 89 AC 19 8C 0A 00 00"},
    {0x87541B, "41 83 FF 04 0F 83 8F 01 00 00"},
    {0x875511, "44 8B C0 49 C1 E0 06 43 8B 84 18 8C 0A 00 00 43 89 04 BE"},
    {0x875568, "41 8B 80 30 01 00 00"},
    {0x856D68, "39 10 74 37 41 FF C0 48 83 C0 08 45 3B C1 72 F0"},
    {0x856D8B, "48 05 8C 0A 00 00 39 10 74 0E FF C1 48 83 C0 40 41 3B C8 72 F1"},
    {0x13626F5, "41 8B 84 24 30 01 00 00"},
    {0x136270A, "83 FB 15 72 F1 BB 15 00 00 00 41 8B 84 24 34 01 00 00"},
    {0x1362DCB, "E8 A0 B9 88 FF"},
    {0xBEEEF6, "B9 6D DB 53 C9 E8 30 F5 FE FF"},
    {0xBF1709, "B9 63 33 CD DC E8 1D CD FE FF"},
    {0xBE0865, "B9 20 61 82 1C C7 44 24 30 01"},
    {0xBECB84, "B9 AE 7C E7 B2 E8 A2 18 FF FF"},
    {0x6AE37D, "83 FA 06 72 EE"},
    {0x5DBF7F, "41 FF 86 88 07 00 00"}
};

/* The capture is game.dll's mapped code segment, starting at RVA 1000.
 * Do not treat a packed file or the mock below as binary verification. */
static void CheckText(const char* path)
{
    FILE* f = fopen(path, "rb");
    CHECK(f && !fseek(f,0,SEEK_END) && ftell(f)==34667155);
    unsigned bytes=0;
    for (unsigned i=0; i<COUNT(pins)+COUNT(boosterPins); ++i)
    {
        Pin pin=i<COUNT(pins) ? pins[i] : boosterPins[i-COUNT(pins)];
        CHECK(pin.rva>=0x1000 && fseek(f,pin.rva-0x1000,SEEK_SET)==0);
        const char* p=pin.bytes;
        for (unsigned j=0; *p; ++j)
        {
            char* end;
            unsigned long expected=strtoul(p, &end, 16);
            CHECK(end==p+2 && (!*end || *end==' ') && expected<=255);
            int actual=fgetc(f);
            if (actual!=(int)expected)
                fprintf(stderr,"game.dll+%X expected %02lX read %02X\n",pin.rva+j,expected,actual);
            CHECK(actual==(int)expected);
            ++bytes;
            p=*end ? end+1 : end;
        }
    }
    uint32_t limit,lookupLimit;
    CHECK(!fseek(f,0x189631B-0x1000,SEEK_SET) && fread(&limit,4,1,f)==1);
    CHECK(!fseek(f,0x11F24C6-0x1000,SEEK_SET) && fread(&lookupLimit,4,1,f)==1);
    CHECK(limit>=2 && limit<=4096 && limit==lookupLimit);
    CHECK(!fclose(f));
    printf("25480438 game.dll %zu windows, %u bytes, registry=%u verified against %s\n",
           COUNT(pins)+COUNT(boosterPins), bytes, limit, path);
}

static int32_t selection[5]={-1,0,0,-1,0};
static uint8_t mouse[2];
static uint32_t typeLimit=256, lookupLimit=256;
static int Read(uintptr_t address, void* out, size_t size)
{
    if (memFail) return 1;
    if (address == base + CD_LG_CONTEXT_RVA) memcpy(out, &world, size);
    else if (address == world + CD_LG_CONTEXT_OFF) memcpy(out, &level, size);
    else if (address == level + CD_LG_DIFFICULTY_OFF) memcpy(out, &difficulty, size);
    else if (address == base+0x347CEE8 || address == base+0x347CF18) memcpy(out, &world, size);
    else if (address == world+0x17A298) memcpy(out, selection, size);
    else if (address == world+0xE1AD4) memcpy(out, mouse, size);
    else if (address == base+0x189631B) memcpy(out, &typeLimit, size);
    else if (address == base+0x11F24C6) memcpy(out, &lookupLimit, size);
    else memcpy(out, (void*)address, size);
    return 0;
}

static unsigned scenario;
static const uint32_t objectives[4]={70,19,11,28};
static void Original(Loadout* l)
{
    ++builds;
    if (l->count > PICK_LIMIT || (l->count && l->slots[0].type==124)) return;
    unsigned prefix = (scenario==5 || scenario==8 || scenario>=9) ? 5 : 3;
    /* BUILD_LIST prepends native records, preserving all 0x30 bytes per pick. */
    memmove(l->slots+prefix, l->slots, l->count*sizeof(Slot));
    memset(l->slots, 0, prefix*sizeof(Slot));
    l->slots[0].type=124; l->slots[1].type=145; l->slots[2].type=33;
    if (prefix==5) l->slots[3].type=l->slots[4].type=128;
    if (scenario==8) l->slots[4].type=HF_STRATAGEM_CALL_IN_DESTROYER;
    if (scenario>=9) l->slots[4].type=105;
    for (unsigned j=0; j<prefix; ++j) l->slots[j].state[1]=1;
    l->count+=prefix;
    if (scenario==1 || scenario==5) l->slots[l->count++]=(Slot){128,8,{0,1,22}};
    if (scenario==2) l->count=13;
    if (scenario==3) l->slots[1].type=0;
    if (scenario==4) l->slots[4].type=11;
    if (scenario==6)
        while (l->count<12) { l->slots[l->count]=(Slot){5000+l->count,1,{0,1}}; ++l->count; }
    if (scenario==7) ++difficulty;
    if (scenario==14) /* Captured D12 provider order, da5bbb9b at 19:08:18.239 */
    {
        l->slots[l->count++]=(Slot){28,UINT32_MAX,{0,1}};
        l->slots[l->count++]=(Slot){42,UINT32_MAX,{0,1}};
    }
    else if (scenario>=9)
    {
        l->slots[l->count++]=(Slot){49,8,{0,1,22}};
        /* Post-BUILD_LIST providers run before B4EEC0 returns. */
        for (unsigned i=0; i<scenario-9 && i<4; ++i)
            l->slots[l->count++]=(Slot){objectives[i],UINT32_MAX,{0,1}};
    }
}
static void Run(unsigned context, Loadout* list)
{
    scenario=context;
    Build(list);
}

static uintptr_t NativeHud(uintptr_t menu, float dt, uint32_t player, float blend)
{
    CHECK(menu == (uintptr_t)widgets && dt == 1 && player == 2);
    ++hudCalls;
    return 17;
}
static int Hook(HfMod* m, uintptr_t target, void* detour, void** original)
{
    unsigned i=installed++;
    CHECK(i<COUNT(hooks) && target==base+hooks[i].rva && detour==hooks[i].detour);
    unsigned pin=0;
    while (pin<COUNT(pins) && pins[pin].rva!=hooks[i].rva) ++pin;
    CHECK(pin<COUNT(pins) && strlen(pins[pin].bytes)>=14);
    if (installed==refused) return 1;
    if (target==base+HUD) *original=NativeHud;
    else if (target==base+DISPATCH) *original=Original;
    return 0;
}
static int Remove(HfMod* m, uintptr_t target)
{
    CHECK(removed+1<installed && target==base+hooks[installed-2-removed].rva);
    ++removed;
    return 0;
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
    for (unsigned i = 0; i < PICK_LIMIT; ++i) sample.slots[i] = (Slot){i+18, 10+i, {9}};
    sample.slots[0].type = 118;
    memcpy(sample.slots+MAX_SLOTS, "players[31].", 12);
}
static void TestGates(void)
{
    mock = (HfApi){.version=20, .size=sizeof mock, .build_id=BuildId, .game_state=State,
        .on=On, .subscribe=Subscribe, .module_base=Module, .read=Read, .code_matches=Matches,
        .hook=Hook, .unhook=Remove, .log=Log, .set_status=Status};
    id = "27243501";
    CHECK(hellforge_mod_init(&mock,&mod) && !installed);
    id = "25480438";
    badSize = 1;
    CHECK(!hellforge_mod_init(&mock,&mod) && !armed && !installed);
    badSize = 0;
    for (bad=1; bad <= sizeof pins / sizeof *pins; ++bad)
        CHECK(!hellforge_mod_init(&mock,&mod) && !armed && !installed);
    bad = 0;
    for (refused=1; refused<=COUNT(hooks); ++refused)
    {
        installed=removed=0;
        CHECK(!hellforge_mod_init(&mock,&mod) && !armed && installed == refused && removed==refused-1);
    }
    refused=installed=0;
    CHECK(!hellforge_mod_init(&mock,&mod) && armed && installed == COUNT(hooks));
    position=Position;
}

static void ChangeLiveDuringBuild(Loadout* staged)
{
    Original(staged);
    sample.slots[0].type=183;
}

static void TestDiagnostics(void)
{
    difficulty=12;
    Reset();
    dispatchOriginal=ChangeLiveDuringBuild;
    Run(0,&sample);
    dispatchOriginal=Original;
    CHECK(sample.count==4 && sample.slots[0].type==183);
    CHECK(diagnostics==1 && strstr(lines[0],"before=4 native=7 after=4 live_diff=12 first=0 types=[183,19,20,21]"));

    loggedBuilds=diagnostics=0;
    Reset(); sample.count=1; sample.slots[0].type=183;
    Run(0,&sample);
    CHECK(strstr(lines[0],"before=1 native=4 after=4 live_diff=12 first=3 types=[124,145,33,183]"));
    Reset(); sample.count=8; Run(13,&sample);
    CHECK(strstr(lines[1],"before=8 native=18 after=16 live_diff=12 first=3"));
    CHECK(sample.slots[4].type==19 && sample.slots[13].type==19 && sample.slots[13].state[1]);
    Reset(); sample.count=32;
    for (int i=0; i<MAX_SLOTS; ++i) sample.slots[i].type=UINT32_MAX;
    Run(0,&sample);
    CHECK(strstr(lines[2],"4294967295]"));
    Reset(); memFail=1; Run(0,&sample); memFail=0;
    CHECK(strstr(lines[3],"before=-1 native=0 after=-1"));
    for (int i=0; i<10; ++i) { Reset(); Run(0,&sample); }
    CHECK(diagnostics==4);
}

static void TestBuild(void)
{
    for (difficulty=0; difficulty<=16; ++difficulty)
    for (unsigned n=0; n<=PICK_LIMIT; ++n)
    for (scenario=0; scenario<=9; ++scenario)
    {
        if (scenario==7) continue;
        Reset(); sample.count=n;
        uint32_t ids[PICK_LIMIT]={150,10000,118,UINT32_MAX,22,101,121,183,64};
        for (unsigned i=0; i<n; ++i) sample.slots[i].type=ids[i];
        Loadout native=sample;
        Original(&native);
        builds=0;
        Build(&sample);
        if (memcmp(&sample,&native,sizeof sample))
            fprintf(stderr,"Mismatch D%u, %u picks, scenario %u\n", difficulty, n, scenario);
        CHECK(builds==1 && !memcmp(&sample,&native,sizeof sample));
        CHECK(!memcmp(sample.slots+MAX_SLOTS,"players[31].",12) && sample.peer==77);
        /* No fallback grants, including empty picks and malformed prefixes. */
        if (scenario==0)
        {
            CHECK(sample.count==3+n);
            for (unsigned i=0; i<n; ++i)
            {
                Slot* slot=sample.slots+3+i;
                CHECK(slot->type==ids[i] && slot->uses==10+i && slot->state[0]==9 && !slot->state[1]);
            }
            Build(&sample);
            CHECK(builds==2 && !memcmp(&sample,&native,sizeof sample));
        }
    }
    difficulty=11;
    Reset(); Run(7,&sample); CHECK(difficulty==12 && sample.count==7);
    Reset(); sample.slots[0].type=0; Run(0,&sample); CHECK(sample.count==7);
    Reset(); memFail=1; Run(0,&sample); memFail=0; CHECK(sample.count==7);
    Reset(); sample.count=1; sample.slots[0].type=128;
    Loadout picks=sample;
    Run(5,&sample);
    CHECK(FindPicks(&sample,&picks)==5 && sample.count==7 && sample.slots[5].uses==10);
    CHECK(sample.slots[3].type==128 && sample.slots[4].type==128 && sample.slots[6].state[2]==22);
    sample.slots[5].type=0;
    CHECK(!FindPicks(&sample,&picks));
    sample.count=UINT32_MAX;
    CHECK(!FindPicks(&sample,&picks));
}

static uintptr_t Card(unsigned i) { return Widget((uintptr_t)widgets,i); }
static Point Current(unsigned i)
{
    Point xy;
    memcpy(&xy,(void*)(Card(i)+4),sizeof xy);
    return xy;
}

/* Reproduce both native grant-first passes and the animation endpoints.
 * +0x0C is intentionally narrower than the measured label+arrows at +0x36FC. */
static void FillHud(float width, float step, float tucked)
{
    memset(widgets,0,sizeof widgets);
    float y=0;
    for (int grant=1; grant>=0; --grant)
    for (unsigned i=0; i<16; ++i)
    {
        if (sample.slots[i].state[1]!=grant) continue;
        Entry e={.visible=i<sample.count,.slot=i,.type=i<sample.count ? sample.slots[i].type : 0,
                 .width=width, .anchors={{403,y},{tucked,y}}};
        memcpy((void*)(Card(i)+DISPLAY),&e,sizeof e);
        memcpy((void*)(Card(i)+4),&e.anchors.open,sizeof(Point));
        if (e.visible) y+=step;
    }
    moved=hudCalls=0;
}

static void MakeHud(unsigned picks, unsigned context, float width, float step, float tucked)
{
    Reset(); sample.count=picks;
    sample.slots[0].type=183;
    Run(context,&sample);
    FillHud(width,step,tucked);
}

static void TestHud(void)
{
    const uintptr_t menu=(uintptr_t)widgets;
    difficulty=12;
    MakeHud(8,1,200,-50,0);
    static uint8_t before[sizeof widgets];
    memcpy(before,widgets,sizeof widgets);
    difficulty=10; CHECK(Hud(menu,1,2,1)==17 && !moved);
    difficulty=12; state=HF_STATE_SHIP; Hud(menu,1,2,1);
    CHECK(!moved && !memcmp(before,widgets,sizeof widgets));
    state=HF_STATE_MISSION;
    widgets[FIRST+5*STRIDE+DISPLAY]=0;
    Hud(menu,1,2,1); CHECK(!moved);
    memcpy(widgets,before,sizeof widgets);
    Hud(menu,1,2,1); CHECK(moved==9 && hudCalls==4);
    for (unsigned i=0; i<16; ++i)
    {
        uintptr_t w=Card(i);
        if (i<3 || i>=12) CHECK(!memcmp((void*)w,before+(w-menu),STRIDE));
        else {
            Point pos=Current(i);
            CHECK(pos.x==403 && pos.y==-50*(float)i);
            CHECK(!memcmp((void*)(w+DISPLAY),before+(w-menu)+DISPLAY,sizeof(Entry)));
        }
    }
    memcpy(before,widgets,sizeof widgets);
    Hud(menu,1,2,1); CHECK(!memcmp(before,widgets,sizeof widgets));
    moved=0;
    Hud(menu,1,2,NAN); CHECK(!moved);
    widgets[FIRST+4*STRIDE+DISPLAY+offsetof(Entry,type)]^=1;
    Hud(menu,1,2,1); CHECK(!moved);
    MakeHud(8,0,200,0,0); Hud(menu,1,2,1); CHECK(!moved);
    MakeHud(8,0,NAN,50,0); Hud(menu,1,2,1); CHECK(!moved);
    MakeHud(8,0,0,50,0); Hud(menu,1,2,1); CHECK(!moved);
    MakeHud(8,0,4096,50,0); Hud(menu,1,2,1); CHECK(!moved);
    MakeHud(5,0,270,-58,0);
    /* Native SOS hidden: prefix=2 (rows 0..1), picks=5 (rows 2..6), all at x=403. */
    widgets[FIRST+STRIDE+DISPLAY]=0;
    Anchors second={{403,-58},{0,-58}};
    memcpy((void*)(Card(2)+DISPLAY+offsetof(Entry,anchors)),&second,sizeof second);
    Hud(menu,1,2,1);
    CHECK(moved==5 && Current(3).y==-116 && Current(4).y==-174 && Current(6).y==-290 && Current(7).y==-348);
    CHECK(Current(3).x==403 && Current(4).x==403 && Current(7).x==403);
    /* With prefix=5, picks=5 (rows 5..9), trailing=1 (row 10), all at x=403. */
    MakeHud(5,5,270,-58,0);
    Hud(menu,1,2,1);
    CHECK(moved==6 && Current(5).y==-290 && Current(6).y==-348 && Current(9).y==-522 && Current(10).y==-580);
    CHECK(Current(5).x==403 && Current(6).x==403 && Current(9).x==403 && Current(10).x==403);
}

static void SetReveal(unsigned idx, float rev)
{
    memcpy((void*)(Card(idx)+DISPLAY+offsetof(Entry,reveal)),&rev,4);
}

static void TestSlide(void)
{
    for (unsigned p=0; p<=5; ++p)
    for (int sign=-1; sign<=1; sign+=2)
    {
        float step=sign*58.0f, tucked=sign<0 ? 0 : -403;
        MakeHud(p+4,8,270,step,tucked);
        CHECK(sample.slots[4].type==HF_STRATAGEM_CALL_IN_DESTROYER);
        unsigned prefix=5;
        unsigned added=4, first=prefix, suffix=first+p, last=suffix+added-1;
        /* Five grants include Call In Star Destroyer. Animate a four-card
         * suffix with up to five other player choices ahead of it. */
        SetReveal(0,1);
        SetReveal(suffix+1,1);
        Hud((uintptr_t)widgets,1,2,0);
        CHECK(Current(0).x==403 && Current(0).y==0);
        CHECK(Current(suffix+1).x==403 && Current(suffix+1).y==step);
        CHECK(Current(suffix).x==tucked);
        SetReveal(last,1);
        Hud((uintptr_t)widgets,1,2,0);
        CHECK(Current(last).x==403 && Current(last).y==2*step);

        /* All rows stack monotonically in one vertical column without crossing. */
        SetReveal(suffix-1,1);
        for (int frame=0; frame<=32; ++frame)
        {
            float blend=(frame<=16 ? frame : 32-frame)/16.0f;
            if (blend==1)
                for (unsigned i=0; i<prefix; ++i)
                    memcpy((void*)(Card(i)+4),(void*)(Card(i)+DISPLAY+offsetof(Entry,anchors)),sizeof(Point));
            Hud((uintptr_t)widgets,1,2,blend);
            for (unsigned i=0; i<suffix+added; ++i)
            {
                Point pos=Current(i);
                unsigned closed=(i>0)+(i>=suffix)+(i>suffix+1);
                float t=(i==0 || i==suffix-1 || i==suffix+1 || i==last) ? 1.0f : blend;
                CHECK(pos.x==t*403+(1-t)*tucked);
                CHECK(pos.y==((1-blend)*(float)closed+blend*(float)i)*step);
            }
        }
        for (int f=0; f<=16; ++f)
        {
            float reveal=f/16.0f;
            SetReveal(first-1,reveal);
            Hud((uintptr_t)widgets,1,2,0);
            CHECK(Current(first-1).x==403*reveal+tucked*(1-reveal));
            CHECK(Current(suffix+1).y==step*((p ? 2 : 1)+reveal));
            CHECK(Current(last).y==Current(suffix+1).y+step);
        }
        SetReveal(suffix+2,NAN);
        moved=0;
        Hud((uintptr_t)widgets,1,2,0.5f);
        CHECK(!moved);
    }
}

static void TestTrailingGrant(void)
{
    for (unsigned picks=1; picks<=5; ++picks)
    {
        MakeHud(picks+4,1,200,-50,0);
        unsigned suffix=3+picks, grant=suffix+4;
        SetReveal(suffix-1,1);
        SetReveal(grant,1);
        Hud((uintptr_t)widgets,1,2,0);
        CHECK(Current(suffix-1).y==0 && Current(grant).y==-50 && Current(grant).x==403);
        Hud((uintptr_t)widgets,1,2,1);
        CHECK(Current(grant).y==Current(suffix-1).y-250 && Current(grant).x==403);
        Hud((uintptr_t)widgets,1,2,0.5f);
        CHECK(Current(grant).x==403 && Current(grant).y==-25*(float)(grant+1));
        SetReveal(suffix,1);
        for (int f=0; f<=16; ++f)
        {
            Hud((uintptr_t)widgets,1,2,f/16.0f);
            Point pick=Current(suffix-1), extra=Current(suffix), tail=Current(grant);
            CHECK(pick.x==403 && extra.x==403 && tail.x==403);
            CHECK(pick.y-extra.y>=50 && extra.y-tail.y>=50);
            if (f==12) CHECK(tail.y==(0.25f*2.0f+0.75f*(float)grant)*(-50.0f));
        }
    }
}

/* One teammate can have the same first six picks. Regranting that
 * peer cannot evict a longer plan or change its hidden-card checks. */
static void Picks(int64_t peer, unsigned n)
{
    static const uint32_t picks[PICK_LIMIT]={19,20,118,22,101,121,34,183,64};
    Reset(); sample.count=n; sample.peer=peer;
    for (unsigned i=0; i<n; ++i) sample.slots[i].type=picks[i];
    Run(0,&sample);
    CHECK(sample.count==3+n);
}

static void TestPeerPlans(void)
{
    const uintptr_t menu=(uintptr_t)widgets;
    difficulty=12;
    Picks(77,8);
    Loadout local=sample;
    for (unsigned i=0; i<9; ++i) Picks(78,6);
    for (unsigned i=0; i<9; ++i) CHECK(sample.slots[i].type==local.slots[i].type);
    FillHud(200,-50,0);
    Hud(menu,1,2,1);
    CHECK(moved==6 && Current(4).x==403 && Current(5).x==403 && Current(8).y==-400);
    sample=local;
    FillHud(200,-50,0);
    widgets[FIRST+10*STRIDE+DISPLAY]=0;
    Hud(menu,1,2,1);
    CHECK(!moved);
    FillHud(200,-50,0);
    Hud(menu,1,2,1);
    CHECK(moved==8);
    for (unsigned i=3; i<11; ++i)
    {
        Point pos=Current(i);
        CHECK(pos.x==403 && pos.y==-50*(float)i);
    }
    Picks(77,0);
    FillHud(200,-50,0);
    Hud(menu,1,2,1);
    CHECK(!moved);
    Picks(77,8);
    /* Eight other peers do retire the oldest plan. Use disjoint types. */
    for (int64_t peer=79; peer<87; ++peer)
    {
        Reset(); sample.count=1; sample.peer=peer; Run(0,&sample);
    }
    sample=local;
    FillHud(200,-50,0);
    Hud(menu,1,2,1);
    CHECK(!moved);
    Picks(77,8);
    FillHud(200,-50,0);
    Hud(menu,1,2,1);
    CHECK(moved==8);
}

/* SDK 20 example player picks, plus the three mission grants. */
static void TestCodes(void)
{
    static const struct { uint32_t type; const char* code; } table[] = {
        {118,"RRU"}, {22,"DDLRLR"}, {101,"DLDUUD"}, {121,"DURRU"},
        {34,"RRLD"}, {134,"DUUDU"}, {74,"RRDU"}, {44,"DURDR"},
        {66,"DURL"}, {43,"DULRLR"}, {4,"RDLUU"}, {83,"RRR"},
        {137,"DURULU"}, {124,"UDRLU"}, {33,"DDUR"}, {145,"UDRU"}
    };
    for (unsigned n=1; n<=PICK_LIMIT; ++n)
    {
        Reset(); sample.count=n;
        for (unsigned k=0; k<n; ++k) sample.slots[k].type=table[k].type;
        Run(0,&sample);
        for (unsigned k=0; k<n; ++k) CHECK(sample.slots[k+3].type==table[k].type);
    }
    for (unsigned i=0; i<13; ++i)
    for (unsigned j=0; j<sizeof table / sizeof *table; ++j)
    {
        if (i==j) continue;
        const char *a=table[i].code, *b=table[j].code;
        CHECK(strncmp(a,b,strlen(a)) && strncmp(a,b,strlen(b)));
    }
}

static void TestTransitions(void)
{
    const uintptr_t menu=(uintptr_t)widgets;
    HfStateEvent leave={.from=HF_STATE_MISSION,.to=HF_STATE_SHIP};
    for (unsigned low=1; low<=10; ++low)
    for (unsigned picks=0; picks<=PICK_LIMIT; ++picks)
    {
        difficulty=12;
        MakeHud(picks,0,240,-58,0);
        Hud(menu,1,2,1);
        CHECK(moved==picks);
        CHECK(onState);
        onState(&mod,&leave,NULL);
        difficulty=low;
        MakeHud(picks,0,240,-58,0);
        Hud(menu,1,2,1);
        CHECK(sample.count==3+picks && !moved);
        onState(&mod,&leave,NULL);
        difficulty=12;
        /* An identical sequence on reentry has no plan until dispatch. */
        Reset(); sample.count=picks; sample.slots[0].type=183;
        scenario=0;
        Original(&sample);
        FillHud(240,-58,0);
        Hud(menu,1,2,1);
        CHECK(!moved);
        MakeHud(picks,0,240,-58,0);
        for (unsigned i=3; i<sample.count; ++i)
        {
            widgets[FIRST+i*STRIDE+DISPLAY]=0;
            Hud(menu,1,2,1);
            CHECK(!moved);
            widgets[FIRST+i*STRIDE+DISPLAY]=1;
        }
        Hud(menu,1,2,1);
        CHECK(moved==picks);
    }
}

/* E3-B DEERA D12 Geological Survey, game.dll+11E83AB. Include a pick
 * matching the free FRV and all four post-BUILD_LIST objectives. */
static void TestMixedMissionObjectiveHeadroom(void)
{
    for (difficulty=11; difficulty<=12; ++difficulty)
    for (unsigned p=4; p<=PICK_LIMIT; ++p)
    for (unsigned extras=0; extras<=4; ++extras)
    for (unsigned duplicate=0; duplicate<2; ++duplicate)
    {
        Reset(); sample.count=p;
        const uint32_t ids[]={duplicate ? 105u : 118u,10,126,150,22,121,101,183,44};
        for (unsigned i=0; i<p; ++i) sample.slots[i]=(Slot){ids[i],3+i,{0,0}};
        Loadout input=sample;
        builds=0;
        Run(9+extras,&sample);
        unsigned requested=5+p+1+extras;
        unsigned expected=requested>16 ? 16 : requested;
        unsigned rearm=(p+extras+4<=16);
        unsigned start=expected-p-rearm-extras;
        CHECK(builds==1 && sample.count==expected && FindPicks(&sample,&input)==start);
        CHECK(!memcmp(sample.slots+start,input.slots,p*sizeof(Slot)));
        CHECK(!memcmp(sample.slots+MAX_SLOTS,input.slots+MAX_SLOTS,16*sizeof(Slot)));
        if (rearm) CHECK(sample.slots[start+p].type==49 && sample.slots[start+p].state[2]==22);
        else CHECK(p==9 && extras==4 && start==3);
        for (unsigned i=0; i<extras; ++i)
            CHECK(sample.slots[start+p+rearm+i].type==objectives[i] && sample.slots[start+p+rearm+i].uses==UINT32_MAX);
        if (start>=4) CHECK(sample.slots[3].type==128);
        if (start==5) CHECK(sample.slots[4].type==105);
        FillHud(240,-50,0);
        Hud((uintptr_t)widgets,1,2,1);
        CHECK(moved==expected-start);
        for (unsigned i=0; i<expected; ++i) CHECK(Current(i).x==403 && Current(i).y==-50*(float)i);
    }
}

static void TestMissionSoak(void)
{
    HfStateEvent leave={.from=HF_STATE_MISSION,.to=HF_STATE_SHIP};
    unsigned before=checks;
    for (unsigned n=8; n<=PICK_LIMIT; ++n)
    for (unsigned i=0; i<64; ++i) {
        difficulty=10+i%3;
        Reset();
        sample.peer=77+(i%2);
        sample.count=n;
        Run(0,&sample);
        int active=difficulty!=10;
        CHECK(sample.count==3+n);
        for (unsigned p=0; p<n; ++p)
            CHECK(sample.slots[p+3].uses==10+p && sample.slots[p+3].state[0]==9);
        Loadout local=sample;
        if (active) {
            Picks(79,6);
            unsigned char spectator[sizeof sample];
            memcpy(spectator,&sample,sizeof sample);
            FillHud(200,-50,0);
            CHECK(Hud((uintptr_t)widgets,1,2,1)==17 && moved==6);
            /* Spectator swap temporarily hides a pick in the shorter list. */
            FillHud(200,-50,0);
            Entry hidden;
            memcpy(&hidden,(void*)(Card(6)+DISPLAY),sizeof hidden);
            hidden.visible=0;
            memcpy((void*)(Card(6)+DISPLAY),&hidden,sizeof hidden);
            CHECK(Hud((uintptr_t)widgets,1,2,0.5f)==17 && !moved);
            CHECK(!memcmp(spectator,&sample,sizeof sample));
        }
        sample=local;
        FillHud(200,-50,0);
        Hud((uintptr_t)widgets,1,2,1);
        CHECK(moved==(active ? n : 0));
        onState(&mod,&leave,NULL);
        FillHud(200,-50,0);
        Hud((uintptr_t)widgets,1,2,1);
        CHECK(!moved);
    }
    printf("Mission soak: %u checks\n", checks-before);
}

/* A presenter, the native list/peer views, and the two independent input
 * paths. Native mocks deliberately know only four columns. */
static _Alignas(16) uint8_t presenter[0x273A00];
static uintptr_t strip, root, wrapper;
static Panel* panel;
static Loadout* local;
static uint8_t info[256][0x108];
static int made, dropped, attached, refreshed, echoes, packedRows, sounds, bindings;
static int unlocked, confirm, direction, mx, my, clicks, destroys;
static uint32_t booster, mission;
static Point At(uintptr_t p, unsigned off)
{
    Point xy;
    memcpy(&xy,(void*)(p+off),sizeof xy);
    return xy;
}
static void Size(uintptr_t p, uint64_t size)
{
    CHECK(p==root || p==wrapper || p==(uintptr_t)panel);
    memcpy((void*)(p+12),&size,8);
}
static void Align(uintptr_t p, uint64_t alignment)
{
    CHECK(p>=(uintptr_t)prep.extra && p<(uintptr_t)(prep.extra+EXTRA_COUNT));
    CHECK(!alignment);
}
static void Make(PickCard* c, uintptr_t arg, uint8_t small)
{
    CHECK(!small && !arg && c==&prep.extra[made%5] && !c->type);
    ++made;
    uint64_t size=XY(80,80);
    memcpy(c->node+12,&size,sizeof size);
}
static void Attach(Panel* parent, PickCard* c)
{
    CHECK(parent==panel && c==&prep.extra[attached%5]);
    memcpy(c->node+0xF0,&parent,sizeof parent);
    ++attached;
}
static void Drop(PickCard* c)
{
    CHECK(c==&prep.extra[4-dropped%5] && !memcmp(c->node+0xF0,&panel,sizeof panel));
    ++dropped;
}
static void Destroy(uintptr_t p)
{
    if (p==root) CHECK(!prep.owner && made==dropped);
    ++destroys;
}
static void Refresh(PickCard* c) { ++refreshed; }
static void Set(PickCard* c, uint32_t type)
{
    CHECK(type<typeLimit && At((uintptr_t)c,12).x==80);
    c->type=type;
}
static uintptr_t Info(uint32_t type)
{
    CHECK(type<typeLimit && type<COUNT(info));
    return (uintptr_t)info[type];
}
static uint32_t Resolve(uint32_t id)
{
    return id>1000 && id<1000+typeLimit ? id-1000 : 0;
}
static unsigned focusCalls;
static void Focus(Panel* p, int col)
{
    ++focusCalls;
    CHECK(p==panel && col>=-1 && col<12); /* -1 deselects even a local strip */
    if (p->focus==col) return; /* 1895785 */
    if ((unsigned)p->focus<COLUMNS) p->cards[p->focus].flags&=~2;
    if (p->focus!=-1) p->previous=p->focus;
    p->focus=col;
    if ((unsigned)col<COLUMNS) p->cards[col].flags|=2;
}
static void NativeBind(Panel* p, Loadout* l, uint8_t editable, uint8_t force)
{
    ++bindings;
    if (!force && p->list==l && p->local==editable) return;
    p->list=l;
    p->local=editable;
    if (p==panel) Size((uintptr_t)p,XY(480,editable ? 253 : 140));
    p->hover=-1;
    for (unsigned i=0; i<4; ++i)
    {
        p->cards[i].type=l && i<l->count ? l->slots[i].type : 0;
        p->cards[i].flags=i>=(unsigned)unlocked ? DISABLED : 0;
    }
    if (p==panel) Focus(p,editable ? 0 : -1);
}
static uint8_t Hit(PickCard* card)
{
    Point at=At((uintptr_t)card,4), size=At((uintptr_t)card,12);
    int hit=!(card->flags & DISABLED) && mx>=at.x && my>=at.y &&
            mx<at.x+size.x && my<at.y+size.y;
    if (hit) card->flags|=HOVERED;
    else card->flags&=~HOVERED;
    return hit;
}
static void NativeTick(Panel* p, float dt, uint8_t busy)
{
    CHECK(dt==1);
    p->hover=-1;
    if (!busy && !mouse[1] && mouse[0])
    {
        for (unsigned i=0; i<4; ++i) if (Hit(&p->cards[i])) p->hover=i;
        Point b=At((uintptr_t)p+BOOSTER,4);
        float right=WIDTH+b.x;
        if (p->hover==-1 && mx>=right-80 && mx<right && my>=b.y && my<b.y+80) p->hover=4;
    }
}
static int Direction(uintptr_t input)
{
    CHECK(input==71);
    int d=direction;
    direction=0; /* an analog repeat is consumed */
    return d;
}
static int NativeNav(Panel* p, uintptr_t input, uintptr_t arg, uint8_t enabled)
{
    CHECK(input==71 && arg==23);
    int d=enabled ? Direction(input) : 0;
    if (d==2 && p->focus>=5) { Focus(p,p->focus<=7 ? 0 : 4); return 3; }
    if (d==3 && p->focus==4) { Focus(p,3); return 3; }
    if (!confirm) return 0;
    if (mouse[0] && (unsigned)p->hover<5) { Focus(p,p->hover); return 2; }
    return !mouse[0] && (unsigned)p->focus<5;
}
static void Sound(uintptr_t unused, uint32_t sound)
{
    CHECK(sound==0xDD84AE45);
    ++sounds;
}
static void NativeCommit(uintptr_t s, unsigned col, uint32_t id)
{
    if (s==strip && col<4)
    {
        Set(&panel->cards[col],Resolve(id));
        ++echoes;
    }
}
static void NativePack(Panel* p, Loadout* l)
{
    ++packedRows;
    memset(l->slots,0,0x600);
    l->count=0;
    for (unsigned i=0; i<4; ++i)
    {
        uint32_t t=p->cards[i].type;
        if (t) l->slots[l->count++]=(Slot){t,100+t+(unsigned)l->peer,{1,0,33}};
    }
}
static int NativeReady(uintptr_t s, uintptr_t input)
{
    CHECK(s==strip && input==71);
    unsigned required=4, have=0;
    for (unsigned i=0; i<4; ++i)
    {
        if (panel->cards[i].type) ++have;
        else if (panel->cards[i].flags & DISABLED) --required;
    }
    if (required>(unsigned)unlocked) required=unlocked;
    ++clicks;
    return have>=required ? 4 : 5;
}

static void SelectStrip(unsigned stripIndex)
{
    CHECK(stripIndex < 4);
    strip=(uintptr_t)presenter+0x53A78+(uintptr_t)stripIndex*0x1EE18;
    root=strip+0x5958;
    wrapper=root+0x110;
    panel=(Panel*)(strip+0x5B78);
    CHECK((uintptr_t)panel==(uintptr_t)presenter+0x595F0+(uintptr_t)stripIndex*0x1EE18);
}

static void MockUi(void)
{
    ui.make=Make; ui.attach=Attach; ui.drop=Drop;
    ui.size=Size; ui.anchor=ui.pivot=Align;
    ui.set=Set; ui.refresh=Refresh; ui.focus=Focus;
    ui.resolve=Resolve; ui.info=Info; ui.sound=Sound;
    ui.direction=Direction; ui.hit=Hit;
    bindOriginal=NativeBind; teardownOriginal=Destroy; tickOriginal=NativeTick;
    navOriginal=NativeNav; commitOriginal=NativeCommit; packOriginal=NativePack;
    readyOriginal=NativeReady;
    for (unsigned i=1; i<COUNT(info); ++i) info[i][0x80]=2;
    SelectStrip(0);
}

static void Prepare(unsigned peerIndex)
{
    CHECK(!prep.owner && made==dropped && attached==made);
    local=(Loadout*)(presenter+0x10+peerIndex*0x9F0);
    memset(local,0,sizeof *local);
    memset(panel,0,sizeof *panel);
    local->peer=100+peerIndex;
    panel->focus=panel->hover=-1;
    for (unsigned i=0; i<4; ++i)
    {
        uint64_t size=XY(80,80);
        memcpy(panel->cards[i].node+12,&size,8);
    }
    for (unsigned i=0; i<4; ++i) position((uintptr_t)&panel->cards[i], XY(30+85*i,30));
    position((uintptr_t)panel+BOOSTER, XY(-35,30));
    booster=0x1357BDF; mission=0xCAFE;
    memcpy(local->prefix+0x130,&booster,4);
    memcpy(panel->prefix+0x8EBC,&booster,4);
    memcpy(panel->prefix+0x1AE4,&mission,4);
    selection[0]=0; selection[3]=42; selection[4]=difficulty;
    mx=my=-1;
    mouse[0]=mouse[1]=confirm=direction=0;
    unlocked=9;
    presenter[0x273990]=0;
    presenter[0x2818]=10;
    presenter[0x27F9]=0;
}
static void Geometry(void)
{
    CHECK(prep.owner==panel && panel->local && panel->list==local);
    CHECK(!memcmp(panel->prefix+0x8EBC,&booster,4) && !memcmp(panel->prefix+0x1AE4,&mission,4));
    CHECK(At((uintptr_t)panel,12).x==480 && At((uintptr_t)panel,12).y==338);
    CHECK(At(wrapper,12).y==338 && At(root,12).y==298);
    CHECK(!prep.row || !prep.fifth);
    Point b=At((uintptr_t)panel+BOOSTER,4);
    CHECK(WIDTH+b.x-80==At((uintptr_t)Cell(4),4).x && b.y==30);
    CHECK(!memcmp(local->prefix+0x130,&booster,4));
    for (unsigned i=0; i<9; ++i)
    {
        PickCard* c=Cell(i);
        Point p=At((uintptr_t)c,4), size=At((uintptr_t)c,12);
        CHECK(p.x==30+85*(i%5) && p.y==(i<5 ? 115 : 30));
        CHECK(size.x==80 && size.y==80);
    }
}
static void Close(void)
{
    Teardown(root);
    CHECK(!prep.owner && made==dropped && made==attached);
}

static int MoveCursor(int d)
{
    mouse[0]=confirm=0;
    direction=d;
    int action=Navigate(panel,71,23,1);
    CHECK(!direction);
    return action;
}
static void Click(unsigned i)
{
    mouse[0]=1;
    mx=70+85*(i%5);
    my=i<5 ? 155 : 70;
    Tick(panel,1,0);
    int col=i==4 ? 3 : (int)(i%5);
    CHECK(panel->hover==col && prep.row==i/5);
    CHECK(&panel->cards[col]==Cell(i) && (Cell(i)->flags & HOVERED));
    confirm=1;
    CHECK(Navigate(panel,71,23,1)==2 && panel->focus==col);
    confirm=0;
}
static void Pick(uint32_t type)
{
    CHECK((unsigned)panel->focus<4);
    presenter[0x273990]=1;
    Commit(strip,panel->focus,type+1000);
    presenter[0x273990]=0;
    /* 189D254/26C: both the peer snapshot and live loadout are packed. */
    Loadout snapshot={.peer=local->peer};
    memset(snapshot.prefix,0xA5,sizeof snapshot.prefix);
    memset(snapshot.tail,0x5A,sizeof snapshot.tail);
    Loadout original=snapshot;
    Pack(panel,&snapshot);
    CHECK(!memcmp(snapshot.prefix,original.prefix,sizeof original.prefix));
    CHECK(!memcmp(snapshot.tail,original.tail,sizeof original.tail) && snapshot.peer==original.peer);
    CHECK(!memcmp(local->prefix+0x130,&booster,4));
    Pack(panel,local);
    CHECK(snapshot.count==local->count && snapshot.count<=9);
    CHECK(!memcmp(snapshot.slots,local->slots,sizeof snapshot.slots));
}
static void TestNavigation(void)
{
    for (unsigned d=11; d<=12; ++d)
    for (unsigned stripIndex=0; stripIndex<4; ++stripIndex)
    for (unsigned peerIndex=0; peerIndex<4; ++peerIndex)
    {
        SelectStrip(stripIndex);
        difficulty=d;
        Prepare(peerIndex);
        Bind(panel,local,1,0);
        Geometry();
        CHECK(panel->focus==0 && !prep.row);
        int firstEcho=echoes;
        int firstPack=packedRows;
        for (unsigned row=0; row<2; ++row)
        {
            unsigned beforeFocus=focusCalls;
            CHECK(prep.row==row && panel->focus==0 && MoveCursor(3)==4);
            CHECK(focusCalls==beforeFocus+1 && panel->focus==-1 && panel->previous==0 && prep.row==row);
            CHECK(!(Cell(5*row)->flags & 2));
            Focus(panel,0); /* presenter brings focus back after visiting a peer */
            for (unsigned i=0; i<(row ? 4u : 5u); ++i)
            {
                unsigned ordinal=5*row+i;
                CHECK(panel->focus==(i==4 ? 3 : (int)i) && (Cell(ordinal)->flags & 2));
                confirm=1;
                CHECK(Navigate(panel,71,23,1)==1);
                Pick(30+ordinal);
                CHECK(local->count==ordinal+1);
                CHECK(Ready(strip,71)==(local->count<4 ? 5 : 4));
                if (i<3) CHECK(MoveCursor(4)==3);
                if (ordinal==3) CHECK(prep.fifth && panel->focus==3 && !panel->cards[3].type);
            }
            if (!row)
            {
                CHECK(MoveCursor(4)==5 && prep.fifth && panel->focus==-1);
                CHECK(panel->previous==3 && !(Cell(4)->flags & 2));
                Focus(panel,3);
                for (int i=4; i; --i) CHECK(MoveCursor(3)==3);
                CHECK(MoveCursor(2)==3 && prep.row==1 && panel->focus==0);
            }
        }
        CHECK(echoes==firstEcho+4 && packedRows==firstPack+54);
        CHECK(MoveCursor(2)==0); /* let 189BDC0 move to Ready */
        CHECK(MoveCursor(1)==3 && prep.row==0 && panel->focus==3);
        CHECK(MoveCursor(1)==3 && panel->focus==5);
        CHECK(MoveCursor(2)==3 && panel->focus==0);
        CHECK(MoveCursor(3)==4 && panel->focus==-1 && panel->previous==0);
        Focus(panel,3);
        CHECK(MoveCursor(4)==3 && panel->focus==3 && prep.fifth);
        CHECK(MoveCursor(2)==3 && panel->focus==4 && prep.row && !prep.fifth);
        CHECK(MoveCursor(4)==5 && panel->focus==-1 && panel->previous==4);
        Focus(panel,4);
        CHECK(MoveCursor(3)==3 && panel->focus==3 && prep.row);
        CHECK(MoveCursor(4)==3 && panel->focus==4 && prep.row);
        CHECK(MoveCursor(1)==3 && panel->focus==3 && prep.fifth);
        CHECK(MoveCursor(3)==3 && panel->focus==3 && !prep.fifth && !prep.row);
        direction=2;
        CHECK(!Navigate(panel,71,23,0) && !prep.row && direction==2);
        direction=0;
        for (unsigned i=0; i<4; ++i)
        {
            Focus(panel,i);
            CHECK(MoveCursor(2)==3 && prep.row && panel->focus==(int)i);
            CHECK(MoveCursor(1)==3 && !prep.row && panel->focus==(int)i);
        }
        Geometry();
        for (unsigned i=0; i<9; ++i)
        {
            CHECK(local->slots[i].type==30+i && local->slots[i].uses==130+i+local->peer);
            CHECK(local->slots[i].state[2]==33);
        }
        /* Duplicate actions across banks must not clear or alias the target. */
        Loadout before=*local;
        Click(8); Pick(30);
        Click(1); Pick(36);
        Click(4); Pick(38);
        Click(7); Pick(34);
        Click(5); Pick(999);
        CHECK(!memcmp(&before,local,sizeof before));
        Click(8); Pick(183);
        CHECK(local->count==9 && local->slots[8].type==183 && local->slots[3].type==33);
        Geometry();
        /* Dispatch, native grants and the in-mission Ctrl list, end to end. */
        sample=*local;
        Close();
        Run(13,&sample);
        CHECK(sample.count==16 && !memcmp(sample.slots+3,local->slots,9*sizeof(Slot)));
        FillHud(270,-48,0);
        Hud((uintptr_t)widgets,1,2,1);
        CHECK(moved==13);
        for (unsigned i=0; i<16; ++i)
            CHECK(Current(i).x==403 && Current(i).y==-48*(float)i);
    }
    CHECK(sounds && refreshed && destroys && clicks);
}

/* 66F0B2 resets the peer history. 66F28E would write excess records
 * over index 15. Recreate the type and mission-group projection consumed
 * by the HUD, including native use-count lookup for non-overrides. */
static void ThroughHistory(void)
{
    sample=*local;
    Run(13,&sample);
    CHECK(sample.count<=16);
    Loadout history={.peer=local->peer};
    for (unsigned i=0; i<sample.count; ++i)
    {
        Slot* src=&sample.slots[i];
        if (!src->type) continue;
        unsigned index=history.count>=16 ? 15 : history.count;
        Slot* dst=&history.slots[index];
        dst->type=src->type;
        dst->uses=src->state[0] ? src->uses : 1000+src->type;
        dst->state[1]=src->state[1];
        history.count=index+1;
    }
    CHECK(history.count==sample.count);
    unsigned rearm=local->count<9;
    unsigned start=history.count-local->count-4-rearm;
    CHECK(start>=3 && start<=5);
    for (unsigned i=0; i<local->count; ++i)
    {
        Slot* pick=&history.slots[start+i];
        CHECK(pick->type==local->slots[i].type && pick->uses==local->slots[i].uses);
        CHECK(!pick->state[1]);
    }
    if (rearm) CHECK(history.slots[history.count-5].type==49);
    for (unsigned i=0; i<4; ++i) CHECK(history.slots[history.count-4+i].type==objectives[i]);
    sample=history;
    FillHud(270,-48,0);
    Hud((uintptr_t)widgets,1,2,1);
    CHECK(moved==history.count-start);
    for (unsigned i=0; i<history.count; ++i)
        CHECK(Current(i).x==403 && Current(i).y==-48*(float)i);
}

static void TestMouseAndReady(void)
{
    unsigned before=checks;
    static const unsigned order[9]={7,3,5,1,8,4,0,6,2};
    for (difficulty=11; difficulty<=12; ++difficulty)
    for (unsigned mask=0; mask<512; ++mask)
    {
        Prepare(0);
        Bind(panel,local,1,0);
        unsigned n=0;
        for (unsigned i=0; i<9; ++i)
        {
            unsigned k=order[i];
            if (!(mask & (1u<<k))) continue;
            Click(k);
            Pick(70+k);
            CHECK(local->count==++n);
        }
        unsigned row=prep.row;
        Bind(panel,local,1,1);
        CHECK(prep.row==row);
        Geometry();
        for (int bank=0; bank<2; ++bank)
        {
            Loadout copy=*local;
            CHECK(Ready(strip,71)==(n>=4 ? 4 : 5));
            CHECK(!memcmp(&copy,local,sizeof copy));
            unsigned j=0;
            for (unsigned i=0; i<9; ++i)
            {
                uint32_t type=Cell(i)->type;
                if (!(mask & (1u<<i))) { CHECK(!type); continue; }
                CHECK(type==70+i && local->slots[j].type==type);
                CHECK(local->slots[j++].uses==type+200);
            }
            CHECK(j==n);
            Activate(!prep.row,0);
        }
        if (n>=4) ThroughHistory();
        Close();
    }
    SelectStrip(0);
    /* Shuffled co-op lobby fixtures (matching dedicated-melee-slot melee_picker_test.py:323-333):
     * Verify non-local peer cards on other strips stay 4-column while shuffled local strip binds 5+4. */
    static const unsigned kShuffled[][2] = {{1, 3}, {2, 0}, {3, 1}};
    for (unsigned s = 0; s < COUNT(kShuffled); ++s)
    {
        unsigned localStrip = kShuffled[s][0], localPeer = kShuffled[s][1];
        SelectStrip(localStrip);
        difficulty = 12;
        Prepare(localPeer);
        Bind(panel, local, 1, 0);
        Geometry();
        for (unsigned otherIdx = 0; otherIdx < 4; ++otherIdx)
        {
            if (otherIdx == localStrip) continue;
            Panel* remotePanel = (Panel*)((uintptr_t)presenter + 0x595F0 + (uintptr_t)otherIdx * 0x1EE18);
            Loadout* remoteList = (Loadout*)(presenter + 0x10 + ((localPeer + 1 + otherIdx) % 4) * 0x9F0);
            Bind(remotePanel, remoteList, 0, 1);
            CHECK(prep.owner == panel && prep.presenter == (uintptr_t)presenter);
        }
        for (unsigned pickIdx = 0; pickIdx < 9; ++pickIdx)
        {
            Click(pickIdx);
            Pick(30 + pickIdx);
        }
        CHECK(local->count == 9 && Ready(strip, 71) == 4);
        Close();
    }
    SelectStrip(0);
    printf("Mouse and Ready: 512 masks x 2 difficulties, %u checks\n",checks-before);
}

/* Native 146E619 scans only the four resident cards for a free slot. */
static int NextNativePick(void)
{
    for (int col=0; col<4; ++col)
        if (!panel->cards[col].type && !(panel->cards[col].flags & DISABLED)) return col;
    return -1;
}

static void TestUpperCorner(void)
{
    for (difficulty=11; difficulty<=12; ++difficulty)
    for (unsigned first=0; first<5; ++first)
    {
        Prepare(3);
        Bind(panel,local,1,1);
        Click(first);
        unsigned logical=first;
        for (unsigned n=0; n<5; ++n)
        {
            Pick(60+logical);
            int next=NextNativePick();
            CHECK(local->count==n+1);
            if (n==4) { CHECK(next==-1); break; }
            CHECK(next>=0);
            Focus(panel,next);
            logical=next+(prep.fifth && next==3);
        }
        for (unsigned i=0; i<5; ++i) CHECK(local->slots[i].type==60+i);
        for (int i=0; i<10; ++i)
        {
            /* Last pixels, the exact 5-unit gutter, and first pixels of both targets. */
            Click(4);
            mx=370; my=115; Tick(panel,1,0);
            CHECK(prep.fifth && panel->hover==3);
            mx=449; my=194; Tick(panel,1,0);
            CHECK(prep.fifth && panel->hover==3);
            for (my=110; my<115; ++my) { Tick(panel,1,0); CHECK(panel->hover==-1); }
            for (mx=365; mx<370; ++mx) { Tick(panel,1,0); CHECK(panel->hover==-1); }
            mx=370; my=109; Tick(panel,1,0);
            CHECK(panel->hover==4);
            confirm=1;
            CHECK(Navigate(panel,71,23,1)==2 && panel->focus==4);
            CHECK(MoveCursor(1)==3 && prep.fifth && panel->focus==3);
            CHECK(MoveCursor(2)==3 && !prep.fifth && prep.row && panel->focus==4);
            CHECK(MoveCursor(3)==3 && panel->focus==3);
            Click(3);
            CHECK(!prep.fifth && !prep.row && Cell(3)->type==63 && Cell(4)->type==64);
            Focus(panel,9);
            CHECK(MoveCursor(2)==3 && panel->focus==3 && prep.fifth);
        }
        Click(4);
        Pick(98);
        CHECK(local->count==5 && local->slots[3].type==63 && local->slots[4].type==98);
        Bind(panel,local,1,1);
        Geometry();
        selection[4]=10;
        Tick(panel,1,0);
        CHECK(!prep.owner && At((uintptr_t)panel+BOOSTER,4).x==-35 && At((uintptr_t)panel,12).y==253);
        CHECK(local->count==4 && local->slots[3].type==63 && !local->slots[4].type);
        Loadout stock={0};
        Pack(panel,&stock);
        CHECK(stock.count==4 && stock.slots[3].type==63);
        Close();
    }
    SelectStrip(0);
    /* Shuffled co-op lobby fixtures (matching dedicated-melee-slot melee_picker_test.py:323-333):
     * Verify non-local peer cards on other strips stay 4-column while shuffled local strip binds 5+4. */
    static const unsigned kShuffled[][2] = {{1, 3}, {2, 0}, {3, 1}};
    for (unsigned s = 0; s < COUNT(kShuffled); ++s)
    {
        unsigned localStrip = kShuffled[s][0], localPeer = kShuffled[s][1];
        SelectStrip(localStrip);
        difficulty = 12;
        Prepare(localPeer);
        Bind(panel, local, 1, 0);
        Geometry();
        for (unsigned otherIdx = 0; otherIdx < 4; ++otherIdx)
        {
            if (otherIdx == localStrip) continue;
            Panel* remotePanel = (Panel*)((uintptr_t)presenter + 0x595F0 + (uintptr_t)otherIdx * 0x1EE18);
            Loadout* remoteList = (Loadout*)(presenter + 0x10 + ((localPeer + 1 + otherIdx) % 4) * 0x9F0);
            Bind(remotePanel, remoteList, 0, 1);
            CHECK(prep.owner == panel && prep.presenter == (uintptr_t)presenter);
        }
        for (unsigned pickIdx = 0; pickIdx < 9; ++pickIdx)
        {
            Click(pickIdx);
            Pick(30 + pickIdx);
        }
        CHECK(local->count == 9 && Ready(strip, 71) == 4);
        Close();
    }
    SelectStrip(0);
    difficulty=11;
    Prepare(0);
    unlocked=3;
    Bind(panel,local,1,1);
    CHECK(Cell(4)->flags & DISABLED);
    mouse[0]=1; mx=410; my=155;
    Tick(panel,1,0);
    CHECK(panel->hover==-1 && !prep.fifth);
    Focus(panel,4);
    CHECK(MoveCursor(1)==3 && panel->focus==5 && !prep.fifth);
    Close();
}

static void TestChangeOperation(void)
{
    for (unsigned low=1; low<=10; ++low)
    for (difficulty=11; difficulty<=12; ++difficulty)
    for (unsigned n=1; n<=9; ++n)
    {
        Prepare(2);
        Bind(panel,local,1,0);
        for (unsigned i=0; i<n; ++i) { Click(8-i); Pick(45-i); }
        Loadout before=*local;
        selection[4]=low;
        if (low%2) Tick(panel,1,0);
        else Bind(panel,local,1,0);
        CHECK(!prep.owner && At((uintptr_t)panel+BOOSTER,4).x==-35);
        CHECK(local->count==(n<4 ? n : 4));
        CHECK(!memcmp(local->prefix,before.prefix,sizeof before.prefix));
        CHECK(!memcmp(local->tail,before.tail,sizeof before.tail) && local->peer==before.peer);
        for (unsigned i=0; i<COLUMNS; ++i)
        {
            CHECK(panel->cards[i].type==before.slots[i].type);
            CHECK(local->slots[i].type==before.slots[i].type);
        }
        for (unsigned i=4; i<9; ++i) CHECK(!local->slots[i].type);
        Close();
    }
    SelectStrip(0);
    /* Shuffled co-op lobby fixtures (matching dedicated-melee-slot melee_picker_test.py:323-333):
     * Verify non-local peer cards on other strips stay 4-column while shuffled local strip binds 5+4. */
    static const unsigned kShuffled[][2] = {{1, 3}, {2, 0}, {3, 1}};
    for (unsigned s = 0; s < COUNT(kShuffled); ++s)
    {
        unsigned localStrip = kShuffled[s][0], localPeer = kShuffled[s][1];
        SelectStrip(localStrip);
        difficulty = 12;
        Prepare(localPeer);
        Bind(panel, local, 1, 0);
        Geometry();
        for (unsigned otherIdx = 0; otherIdx < 4; ++otherIdx)
        {
            if (otherIdx == localStrip) continue;
            Panel* remotePanel = (Panel*)((uintptr_t)presenter + 0x595F0 + (uintptr_t)otherIdx * 0x1EE18);
            Loadout* remoteList = (Loadout*)(presenter + 0x10 + ((localPeer + 1 + otherIdx) % 4) * 0x9F0);
            Bind(remotePanel, remoteList, 0, 1);
            CHECK(prep.owner == panel && prep.presenter == (uintptr_t)presenter);
        }
        for (unsigned pickIdx = 0; pickIdx < 9; ++pickIdx)
        {
            Click(pickIdx);
            Pick(30 + pickIdx);
        }
        CHECK(local->count == 9 && Ready(strip, 71) == 4);
        Close();
    }
    SelectStrip(0);
}

static void TestCapturedDispatch(void)
{
    /* Five grants, the original eight plus one, then two objective entries.
     * Exercise every combination of hidden SOS, bonus and objective cards. */
    const uint32_t picks[9]={9,144,22,10,73,92,32,23,44};
    const uint32_t prefix[5]={124,145,33,128,105};
    const unsigned optional[]={1,3,4,14,15};
    CHECK(BUILD_CAP==12 && MAX_SLOTS-BUILD_CAP==4 && MAX_SLOTS-PICK_LIMIT==7);
    for (difficulty=11; difficulty<=12; ++difficulty)
    {
        Reset();
        sample.count=9;
        for (unsigned i=0; i<9; ++i) sample.slots[i]=(Slot){picks[i],i+1,{1,0}};
        Run(14,&sample);
        CHECK(sample.count==16);
        for (unsigned i=0; i<5; ++i) CHECK(sample.slots[i].type==prefix[i]);
        for (unsigned i=0; i<9; ++i) CHECK(sample.slots[5+i].type==picks[i]);
        CHECK(sample.slots[14].type==28 && sample.slots[15].type==42);
        for (unsigned mask=0; mask<32; ++mask)
        {
            FillHud(361,-58,0);
            for (unsigned k=0; k<COUNT(optional); ++k)
                if (mask & (1u<<k)) widgets[FIRST+optional[k]*STRIDE+DISPLAY]=0;
            unsigned row=0;
            for (unsigned i=0; i<5; ++i)
            {
                if (!widgets[FIRST+i*STRIDE+DISPLAY]) continue;
                Point p={403,-58*(float)row++};
                memcpy((void*)(Card(i)+4),&p,sizeof p);
                memcpy((void*)(Card(i)+DISPLAY+offsetof(Entry,anchors)),&p,sizeof p);
            }
            SetReveal(0,1);
            SetReveal(13,1);
            Hud((uintptr_t)widgets,1,2,1);
            row=0;
            for (unsigned i=0; i<16; ++i)
            {
                if (!widgets[FIRST+i*STRIDE+DISPLAY]) continue;
                CHECK(Current(i).x==403 && Current(i).y==-58*(float)row++);
            }
            CHECK(row>=11 && row<=16);
            Hud((uintptr_t)widgets,1,2,0);
            CHECK(Current(13).x==403 && Current(13).y==-58);
        }
    }
}

static void TestLifecycle(void)
{
    for (difficulty=0; difficulty<=15; ++difficulty)
    {
        Prepare(0);
        Bind(panel,local,1,0);
        CHECK(!!prep.owner==(difficulty==11 || difficulty==12));
        int calls=bindings;
        Tick(panel,1,0);
        CHECK(calls==bindings);
        if (!prep.owner)
        {
            int count=packedRows;
            Pack(panel,local);
            CHECK(packedRows==count+1);
        }
        Close();
    }
    SelectStrip(0);
    /* Shuffled co-op lobby fixtures (matching dedicated-melee-slot melee_picker_test.py:323-333):
     * Verify non-local peer cards on other strips stay 4-column while shuffled local strip binds 5+4. */
    static const unsigned kShuffled[][2] = {{1, 3}, {2, 0}, {3, 1}};
    for (unsigned s = 0; s < COUNT(kShuffled); ++s)
    {
        unsigned localStrip = kShuffled[s][0], localPeer = kShuffled[s][1];
        SelectStrip(localStrip);
        difficulty = 12;
        Prepare(localPeer);
        Bind(panel, local, 1, 0);
        Geometry();
        for (unsigned otherIdx = 0; otherIdx < 4; ++otherIdx)
        {
            if (otherIdx == localStrip) continue;
            Panel* remotePanel = (Panel*)((uintptr_t)presenter + 0x595F0 + (uintptr_t)otherIdx * 0x1EE18);
            Loadout* remoteList = (Loadout*)(presenter + 0x10 + ((localPeer + 1 + otherIdx) % 4) * 0x9F0);
            Bind(remotePanel, remoteList, 0, 1);
            CHECK(prep.owner == panel && prep.presenter == (uintptr_t)presenter);
        }
        for (unsigned pickIdx = 0; pickIdx < 9; ++pickIdx)
        {
            Click(pickIdx);
            Pick(30 + pickIdx);
        }
        CHECK(local->count == 9 && Ready(strip, 71) == 4);
        Close();
    }
    SelectStrip(0);
    difficulty=0;
    Prepare(2);
    Bind(panel,local,1,1); CHECK(!prep.owner);
    selection[4]=11;
    lookupLimit=100;
    Tick(panel,1,0); CHECK(!prep.owner);
    lookupLimit=typeLimit;
    Tick(panel,1,0); Geometry();
    Close();
    Prepare(2);
    selection[4]=12;
    Bind(panel,local,0,1); CHECK(!prep.owner);
    presenter[0x27F9]=1;
    Bind(panel,local,1,1); CHECK(!prep.owner);
    presenter[0x27F9]=0;
    Bind(panel,&sample,1,1); CHECK(!prep.owner);
    local->count=1;
    local->slots[0].type=typeLimit;
    Bind(panel,local,1,1); CHECK(!prep.owner);
    local->slots[0].type=22; info[22][0x80]=0;
    Bind(panel,local,1,1); CHECK(!prep.owner);
    info[22][0x80]=2;
    local->count=2; local->slots[1].type=22;
    Bind(panel,local,1,1); CHECK(!prep.owner);
    local->count=10;
    for (unsigned i=0; i<10; ++i) local->slots[i].type=20+i;
    Bind(panel,local,1,1); CHECK(!prep.owner);
    local->count=9;
    Bind(panel,local,1,1);
    Geometry();
    for (unsigned i=0; i<9; ++i) CHECK(Cell(i)->type==20+i);
    int first=made;
    Bind(panel,local,1,0);
    CHECK(made==first);
    Panel* other=(Panel*)((uintptr_t)panel+0x1EE18);
    Bind(other,local,0,1);
    Loadout remote={.peer=999};
    Pack(other,&remote);
    CHECK(remote.count==4 && local->count==9 && remote.peer==999);
    Teardown((uintptr_t)other-0x220);
    CHECK(prep.owner==panel && made==first);
    /* LG can still refer to the prior D10 during D12's launch; once D12
     * arrives in mission, the saved LayoutPlan must still lay out the vertical HUD. */
    difficulty=10;
    sample=*local;
    Run(13,&sample);
    CHECK(sample.count==16 && !memcmp(sample.slots+3,local->slots,9*sizeof(Slot)));
    difficulty=12;
    FillHud(240,-50,0);
    Hud((uintptr_t)widgets,1,2,1);
    CHECK(moved==13);
    for (unsigned i=0; i<16; ++i) CHECK(Current(i).x==403 && Current(i).y==-50*(float)i);
    difficulty=0;
    Click(6); Pick(183);
    Bind(panel,NULL,0,1);
    CHECK(!prep.owner && made==dropped && At((uintptr_t)panel->cards,4).y==30);
    Bind(panel,local,1,1);
    CHECK(Cell(6)->type==183);
    selection[4]=10;
    Bind(panel,local,1,0);
    CHECK(!prep.owner && At((uintptr_t)panel,12).y==253);
    difficulty=11;
    Prepare(1);
    unlocked=2;
    Bind(panel,local,1,1);
    CHECK(prep.extra[2].flags & DISABLED);
    Click(0); Pick(44);
    CHECK(Ready(strip,71)==5);
    Click(6); Pick(66);
    CHECK(Ready(strip,71)==4);
    mouse[0]=1;
    mx=200; my=150; Tick(panel,1,0);
    CHECK(panel->hover==-1 && prep.row);
    mx=115; Tick(panel,1,1);
    CHECK(panel->hover==-1 && prep.row);
    panel->cards[0].flags |= PICKING;
    Tick(panel,1,0);
    CHECK(panel->hover==-1 && prep.row && (prep.extra[0].flags & PICKING));
    panel->cards[0].flags &= ~PICKING;
    mouse[1]=1; Tick(panel,1,0); CHECK(panel->hover==-1 && prep.row);
    mouse[1]=0; mx=111; Tick(panel,1,0); CHECK(panel->hover==-1 && prep.row);
    mx=115; Tick(panel,1,0); CHECK(panel->hover==1 && !prep.row);
    CHECK(Ready(strip,71)==4);
    Close();
    Prepare(0);
    Bind(panel,local,1,0);
    for (unsigned group=0x100000; group<=0x400000; group<<=1)
    {
        memcpy(info[57]+0x104,&group,4);
        memcpy(info[58]+0x104,&group,4);
        Click(0); Pick(57);
        Click(7); Pick(58); /* Replace the same exclusive class, across rows. */
        CHECK(local->count==1 && Cell(0)->type==58 && !Cell(7)->type);
    }
    Click(6); Pick(62);
    local->count=0;
    for (unsigned i=0; i<4; ++i) Commit(strip,i,0);
    Pack(panel,local);
    CHECK(!local->count);
    Close();
}

int main(int argc, char** argv)
{
    if (argc < 2) { fprintf(stderr,"Expected mapped game.dll code from RVA 0x1000\n"); return 2; }
    for (int i=1; i<argc; ++i) CheckText(argv[i]);
    TestGates();
    TestDiagnostics();
    TestBuild();
    TestHud();
    TestSlide();
    TestTrailingGrant();
    TestPeerPlans();
    TestCodes();
    TestTransitions();
    TestMixedMissionObjectiveHeadroom();
    TestMissionSoak();
    TestCapturedDispatch();
    MockUi();
    TestNavigation();
    TestUpperCorner();
    TestChangeOperation();
    TestMouseAndReady();
    TestLifecycle();
    CHECK(diagnostics==4);
    printf("PASS: %u checks, %zu pins, D1-D10 unchanged, D11/D12 5+4 Drop Prep and vertical HUD\n",
           checks, COUNT(pins));
    return 0;
}

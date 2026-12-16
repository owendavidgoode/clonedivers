#undef NDEBUG
#include <assert.h>
#include <stdarg.h>
#include "../src/doubled_stratagems.c"

struct HfMod { const HfApi* api; };
static HfApi mock;
static HfListener onState;
static int Subscribe(HfMod* m, uint32_t kind, HfListener fn, void* user, int32_t priority)
{
    if (kind!=HF_ON_STATE) return 0;
    onState=fn;
    return 1;
}
static struct HfMod mod = {&mock};
static unsigned checks, hooks, refused, removed, moved, builds, uses, hudCalls;
static unsigned bad, state = HF_STATE_MISSION;
static uint8_t difficulty;
static const uintptr_t base = 0x180000000ull, world = 0x200000000ull, level = 0x300000000ull;
static uint8_t widgets[0x37720];
static Loadout sample;
static const char* id = "25480438";
static int memFail, badSize;
#define CHECK(x) do { assert(x); ++checks; } while (0)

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
    if (l->count <= 4)
    {
        unsigned prefix = context == 5 ? 5 : 3;
        memmove(l->slots+prefix, l->slots, l->count*sizeof(Slot));
        memset(l->slots, 0, prefix*sizeof(Slot));
        l->slots[0].type = 124; l->slots[1].type = 145; l->slots[2].type = 33;
        if (prefix == 5) l->slots[3].type = l->slots[4].type = 128;
        for (unsigned j=0; j<prefix; ++j) l->slots[j].state[1] = 1;
        l->count += prefix;
        if (context == 1 || context == 5) l->slots[l->count++] = (Slot){128, 8, {0,1,22}};
        if (context == 2) l->count = 13;
        if (context == 3) l->slots[1].type = 0;
        if (context == 4) l->slots[4].type = 11;
        if (context == 6)
            while (l->count < 12) { l->slots[l->count].type = 5000+l->count; ++l->count; }
        if (context == 7) ++difficulty;
    }
    return 42;
}
static uintptr_t NativeHud(uintptr_t menu, float dt, uint32_t player, float blend)
{
    CHECK(menu == (uintptr_t)widgets && dt == 1 && player == 2);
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
    CHECK(mgr == world && peer == sample.peer && !flag);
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
        .on=On, .subscribe=Subscribe, .module_base=Module, .read=Read, .code_matches=Matches,
        .hook=Hook, .unhook=Remove, .log=Log, .set_status=Status};
    id = "27243501";
    CHECK(hellforge_mod_init(&mock,&mod) && !hooks);
    id = "25480438";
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
    CHECK(Choose(ids,3,out) && !Choose(ids,2,out) && !Choose(ids,13,out) && !Choose(ids,UINT32_MAX,out));
    ids[2]=150; CHECK(Choose(ids,4,out));
    ids[2]=1; CHECK(Choose(ids,4,out));
    ids[2]=0; CHECK(!Choose(ids,4,out));
    Reset(); Build(1,&sample);
    CHECK(sample.count==12 && sample.slots[11].type==128);
}
static void TestDiagnostics(void)
{
    difficulty=12;
    Reset(); sample.count=1; sample.slots[0].type=183;
    Build(0,&sample);
    CHECK(strstr(lines[0],"before=1 after=4 live_diff=12 types=[124,145,33,183] granted at=4"));
    CHECK(strstr(lines[0],"bonus=[118,22,101,121] total=8"));
    Reset(); Build(2,&sample);
    CHECK(strstr(lines[1],"before=4 after=13 live_diff=12") && strstr(lines[1],"skip: HUD capacity"));
    Reset(); sample.count=5; Build(0,&sample);
    CHECK(sample.count==5 && strstr(lines[2],"skip: pick count"));
    Reset(); sample.count=32;
    for (int i=0; i<32; ++i) sample.slots[i].type=UINT32_MAX;
    Build(0,&sample);
    CHECK(strstr(lines[3],"4294967295] skip: pick count"));
    for (int i=0; i<10; ++i) { Reset(); Build(0,&sample); }
    CHECK(diagnostics==4);
}

static void TestPicks(void)
{
    for (difficulty=11; difficulty<=12; ++difficulty)
    for (unsigned p=0; p<=4; ++p)
    for (unsigned c=0; c<=6; ++c)
    {
        if (c>=2 && c<=4) continue;
        Reset(); sample.count=p;
        uint32_t ids[4]={150,10000,118,UINT32_MAX};
        for (unsigned i=0; i<p; ++i) sample.slots[i].type=ids[i];
        Loadout native=sample;
        Original(c,&native);
        uses=builds=0;
        CHECK(Build(c,&sample)==42 && builds==1 && uses==4);
        unsigned at=p ? (c==5 ? 5 : 3)+p : native.count;
        CHECK(sample.count==native.count+4 && sample.count<=16);
        CHECK(!memcmp(sample.slots,native.slots,at*sizeof(Slot)));
        CHECK(!memcmp(sample.slots+at+4,native.slots+at,(native.count-at)*sizeof(Slot)));
        CHECK(sample.slots[16].type==0xDEADBEEF && sample.peer==77);
        for (unsigned k=at; k<at+4; ++k)
        {
            CHECK(sample.slots[k].uses==sample.slots[k].type+1000);
            CHECK(sample.slots[k].state[1]==1 && !sample.slots[k].state[0]);
            for (unsigned j=0; j<sample.count; ++j)
                if (k!=j) CHECK(sample.slots[k].type!=sample.slots[j].type);
        }
    }
    /* Nine pool collisions plus the standard three still leave four choices. */
    uint32_t full[12]={124,145,33,118,22,101,121,34,134,74,44,66}, out[4];
    CHECK(Choose(full,12,out));
    for (unsigned k=0; k<4; ++k)
        for (unsigned j=0; j<12; ++j) CHECK(out[k]!=full[j]);
    difficulty=11; Reset(); uses=0; Build(7,&sample);
    CHECK(!uses && sample.count==7);
    Reset(); sample.slots[0].type=0; Build(0,&sample);
    CHECK(!uses && sample.count==7);
}

static void TestRepeatedGrant(void)
{
    Reset(); sample.count=1;
    sample.slots[0].type=128;
    Build(5,&sample);
    CHECK(sample.count==11 && sample.slots[5].uses==10 && sample.slots[5].state[0]==9);
    CHECK(sample.slots[3].type==128 && sample.slots[4].type==128);
    CHECK(sample.slots[6].type==118 && sample.slots[10].state[2]==22);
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
    Build(context,&sample);
    FillHud(width,step,tucked);
}

static void TestHud(void)
{
    const uintptr_t menu=(uintptr_t)widgets;
    difficulty=12;
    MakeHud(4,1,200,-50,0);
    static uint8_t before[sizeof widgets];
    memcpy(before,widgets,sizeof widgets);
    difficulty=10; CHECK(Hud(menu,1,2,1)==17 && !moved);
    difficulty=12; state=HF_STATE_SHIP; Hud(menu,1,2,1);
    CHECK(!moved && !memcmp(before,widgets,sizeof widgets));
    state=HF_STATE_MISSION;
    widgets[FIRST+5*STRIDE+DISPLAY]=0;
    Hud(menu,1,2,1); CHECK(!moved);
    memcpy(widgets,before,sizeof widgets);
    Hud(menu,1,2,1); CHECK(moved==8 && hudCalls==4);
    for (unsigned i=0; i<16; ++i)
    {
        uintptr_t w=Card(i);
        if (i<3 || i>=11) CHECK(!memcmp((void*)w,before+(w-menu),STRIDE));
        else {
            Point pos=Current(i);
            CHECK(pos.x==(i<7 ? 403 : 615.5f) && pos.y==-150-50*(float)((i-3)%4));
            CHECK(!memcmp((void*)(w+DISPLAY),before+(w-menu)+DISPLAY,sizeof(Entry)));
        }
    }
    memcpy(before,widgets,sizeof widgets);
    Hud(menu,1,2,1); CHECK(!memcmp(before,widgets,sizeof widgets));
    moved=0;
    Hud(menu,1,2,NAN); CHECK(!moved);
    widgets[FIRST+4*STRIDE+DISPLAY+offsetof(Entry,type)]^=1;
    Hud(menu,1,2,1); CHECK(!moved);
    MakeHud(4,0,200,0,0); Hud(menu,1,2,1); CHECK(!moved);
    MakeHud(4,0,NAN,50,0); Hud(menu,1,2,1); CHECK(!moved);
    MakeHud(1,0,270,-58,0);
    /* Native SOS hidden: prefix=2, picks=1 -> col1_rows=3 (<4), so bonus_row0 clamps to 0. */
    widgets[FIRST+STRIDE+DISPLAY]=0;
    Anchors second={{403,-58},{0,-58}};
    memcpy((void*)(Card(2)+DISPLAY+offsetof(Entry,anchors)),&second,sizeof second);
    Hud(menu,1,2,1);
    CHECK(moved==5 && Current(3).y==-116 && Current(4).y==0 && Current(6).y==-116 && Current(7).y==-174);
    CHECK(Current(3).x==403 && Current(4).x==687.5f);
    /* With prefix=5 and picks=1 -> col1_rows=6 -> bonus_row0=2 (flush bottom row 5 == -290). */
    MakeHud(1,5,270,-58,0);
    Hud(menu,1,2,1);
    CHECK(moved==5 && Current(5).y==-290 && Current(6).y==-116 && Current(9).y==-290);
    CHECK(Current(5).x==403 && Current(6).x==687.5f && Current(9).x==687.5f);
}

static void SetReveal(unsigned idx, float rev)
{
    memcpy((void*)(Card(idx)+DISPLAY+offsetof(Entry,reveal)),&rev,4);
}

static void TestSlide(void)
{
    for (unsigned p=0; p<=4; ++p)
    for (int sign=-1; sign<=1; sign+=2)
    {
        float step=sign*58.0f, tucked=sign<0 ? 0 : -403, pitch=270+14.5f;
        MakeHud(p,5,270,step,tucked);
        unsigned prefix=p ? 5 : 6;
        unsigned col1_rows=prefix+p;
        unsigned bonus_row0=col1_rows>=4 ? col1_rows-4 : 0;
        unsigned first=prefix, bonus=first+p;
        /* Case A: Bonus 0 on cooldown (reveal=1.0), paired Col-1 row hidden (paired_reveal=0).
         * At blend=0 (Ctrl closed), bonus hugs left margin (403); as blend 0->1, glides to 403+pitch. */
        SetReveal(bonus, 1.0f);
        for (int frame=0; frame<=8; ++frame)
        {
            float blend=frame<=4 ? frame*.25f : (8-frame)*.25f;
            Hud((uintptr_t)widgets,1,2,blend);
            for (unsigned p_i=0; p_i<p; ++p_i)
            {
                Point pos=Current(first+p_i);
                CHECK(pos.x==403*blend + tucked*(1-blend));
                CHECK(pos.y==step*(float)(prefix+p_i));
            }
            for (unsigned b=0; b<4; ++b)
            {
                Point pos=Current(bonus+b);
                unsigned r=bonus_row0+b;
                CHECK(pos.y==step*(float)r);
                if (b==0) CHECK(pos.x==403 + blend*pitch);
                else {
                    CHECK(pos.x==(403+blend*pitch)*blend + tucked*(1-blend));
                    if (!blend) CHECK(pos.x==tucked);
                }
            }
        }
        /* Case B: Partial bonus reveal (0.75) while paired Col-1 row is hidden (0). */
        SetReveal(bonus, 0.75f);
        Hud((uintptr_t)widgets,1,2,0.0f);
        CHECK(Current(bonus).x==403*0.75f + tucked*0.25f);
        /* Case C: Ctrl closed (blend=0), BOTH paired Col-1 row and Bonus b on cooldown (reveal=1).
         * Test b=0 (paired with prefix or pick row bonus_row0) and b=3 (paired with bottom row col1_rows-1). */
        for (unsigned b=0; b<4; b+=3)
        {
            MakeHud(p,5,270,step,tucked);
            unsigned r=bonus_row0+b;
            /* Map visual Col-1 row r back to widget slot index (prefix rows are 0..prefix-1 here). */
            unsigned col1_slot=r;
            SetReveal(col1_slot, 1.0f);
            SetReveal(bonus+b, 1.0f);
            Hud((uintptr_t)widgets,1,2,0.0f);
            if (col1_slot >= first) CHECK(Current(col1_slot).x==403);
            CHECK(Current(bonus+b).x==403+pitch && Current(bonus+b).y==step*(float)r);
            /* Partial paired_reveal=0.5 shifts bonus halfway to Column 2 while closed. */
            SetReveal(col1_slot, 0.5f);
            Hud((uintptr_t)widgets,1,2,0.0f);
            CHECK(Current(bonus+b).x==403+0.5f*pitch);
        }
    }
}

static void TestViewport(void)
{
    /* Project the same logical HUD at 720p height. DPI scales both the
     * viewport and the cards. HUD scaling affects only the cards. */
    static const int widths[]={1280,1152,1680,2560,960};
    for (unsigned a=0; a<sizeof widths/sizeof *widths; ++a)
    for (int dpi=100; dpi<=200; dpi+=25)
    for (int hud=75; hud<=150; hud+=25)
    for (unsigned p=0; p<=4; ++p)
    {
        float scale=34.5f/58 * hud/100 * dpi/100;
        float width=240*58/34.5f;
        MakeHud(p,0,width,-58,0);
        Hud((uintptr_t)widgets,1,2,1);
        CHECK(moved==p+4);
        Point last=Current(6+p);
        CHECK(last.x-403>width);
        CHECK((29*dpi/100.0f)+(last.x-403+width)*scale<widths[a]*dpi/100.0f);
        CHECK((48*dpi/100.0f)+(58-last.y)*scale<720*dpi/100.0f);
    }
    /* Project the measured 58-unit pitch onto the D12 screenshot's 34.5 px
     * spacing and 29 px left margin. Include wider cards at both resolutions. */
    for (unsigned pixels=1280; pixels<=1920; pixels+=640)
    for (unsigned p=0; p<=4; ++p)
    for (int width=162; width<=240; width+=78)
    {
        float ratio=pixels/1280.0f, scale=34.5f*ratio/58.0f;
        float card=width*ratio;
        MakeHud(p,0,card/scale,-58,0);
        Hud((uintptr_t)widgets,1,2,1);
        unsigned col1_rows=3+p;
        unsigned bonus_row0=col1_rows>=4 ? col1_rows-4 : 0;
        Point top=Current(3+p);
        float right=29*ratio+(top.x-403)*scale+card;
        CHECK(right<0.45f*pixels);
        CHECK(48*ratio-Current(6+p).y*scale+34.5f*ratio<720*ratio);
        for (unsigned b=0; b<4; ++b)
        {
            unsigned r=bonus_row0+b;
            Point bon=Current(3+p+b);
            CHECK(bon.y==-58.0f*(float)r);
            if (r>=3 && r<col1_rows)
            {
                Point left=Current(r);
                CHECK(left.y==bon.y && left.x==403);
                CHECK((bon.x-left.x)*scale>card);
            }
        }
    }
}

/* A teammate's two picks plus bonuses can be an exact prefix of the local
 * four picks plus bonuses. Each HUD must resolve to its own boundary. */
static void Picks(int64_t peer, unsigned n)
{
    static const uint32_t picks[4]={19,20,118,22};
    Reset(); sample.count=n; sample.peer=peer;
    for (unsigned i=0; i<n; ++i) sample.slots[i].type=picks[i];
    Build(0,&sample);
    CHECK(sample.count==7+n);
}

static void TestPeerPlans(void)
{
    const uintptr_t menu=(uintptr_t)widgets;
    difficulty=12;
    Picks(77,4);
    Loadout local=sample;
    /* The teammate is granted last, and again on eight later builds. */
    for (unsigned i=0; i<9; ++i) Picks(78,2);
    for (unsigned i=0; i<9; ++i) CHECK(sample.slots[i].type==local.slots[i].type);
    FillHud(200,-50,0);
    Hud(menu,1,2,1);
    CHECK(moved==6 && Current(4).x==403 && Current(5).x==615.5f && Current(8).y==-200);
    sample=local;
    FillHud(200,-50,0);
    Hud(menu,1,2,1);
    CHECK(moved==8);
    for (unsigned i=3; i<11; ++i)
    {
        Point pos=Current(i);
        CHECK(pos.x==(i<7 ? 403 : 615.5f) && pos.y==-150-50*(float)((i-3)%4));
    }
    /* Eight other peers do retire the oldest plan; the HUD then stays native. */
    for (int64_t peer=79; peer<87; ++peer) Picks(peer,1);
    sample=local;
    FillHud(200,-50,0);
    Hud(menu,1,2,1);
    CHECK(!moved);
    Picks(77,4);
    FillHud(200,-50,0);
    Hud(menu,1,2,1);
    CHECK(moved==8);
}

/* https://divershub.app/database/stratagems, 113 published inputs (95 equipment,
 * 18 mission). Zero marks extra codes without a confirmed SDK 20 mapping.
 * Only compare against bonuses: vanilla aliases do not compete with them. */
static void TestCodes(void)
{
    static const struct { uint32_t type; const char* code; } table[] = {
        {81,"DLULLD"}, {25,"DLDUUR"}, {0,"DLLUDL"}, {141,"DLRUD"}, {68,"DRDULL"},
        {87,"DLULUU"}, {14,"DRUURU"}, {114,"DLRRU"}, {51,"DLRRD"}, {100,"DLRLU"},
        {147,"DDLUR"}, {16,"DDLUD"}, {39,"DDLUL"}, {75,"DDUDD"}, {112,"DLUDU"},
        {80,"DLULD"}, {127,"DLULUU"}, {131,"DRULR"}, {130,"DLRRL"}, {0,"DLRDD"},
        {63,"DLDUL"}, {149,"DDULR"}, {13,"DLDUUL"}, {110,"DLRDUU"}, {92,"DLDUR"},
        {32,"DLUDD"}, {99,"DLDRUL"}, {6,"DLUDR"}, {89,"DURDD"}, {45,"DLULR"},
        {54,"DUULR"}, {56,"DRDULR"}, {113,"DRDLUR"}, {97,"DDUDR"}, {61,"DLUDL"},
        {140,"URUL"}, {3,"URDDD"}, {18,"URDR"}, {65,"URDDR"}, {126,"URLR"},
        {133,"URDU"}, {38,"URUD"}, {30,"URR"}, {136,"RRDLRD"}, {125,"RDUULDD"},
        {83,"RRR"}, {34,"RRLD"}, {41,"RRDR"}, {4,"RDLUU"}, {107,"RDURD"},
        {106,"RRDLRU"}, {118,"RRU"}, {58,"RUDDR"}, {74,"RRDU"}, {21,"RDRDRD"},
        {137,"DURULU"}, {104,"DURULR"}, {8,"DURDUU"}, {66,"DURL"}, {52,"DURDL"},
        {23,"DURDUR"}, {117,"DURRD"}, {44,"DURDR"}, {121,"DURRU"}, {53,"DURRL"},
        {9,"DULRRR"}, {59,"DRDLR"}, {144,"DULRRL"}, {22,"DDLRLR"}, {119,"DLUR"},
        {46,"DLLR"}, {12,"DLUU"}, {139,"DLLD"}, {73,"DULURD"}, {2,"DULURL"},
        {57,"DULULL"}, {115,"DULURR"}, {142,"DULURU"}, {101,"DLDUUD"}, {31,"DRUUU"},
        {24,"DLRDLR"}, {134,"DUUDU"}, {55,"DUUDLR"}, {96,"DLDDUL"}, {43,"DULRLR"},
        {67,"DULRUU"}, {27,"LDRULDD"}, {10,"LDRULDU"}, {91,"LDRURLU"}, {88,"LDRLRDU"},
        {105,"LDRDRDU"}, {26,"LDLLDUR"}, {135,"LDRLDUU"}, {50,"UDRDLDULR"}, {1,"LDRDLDUDU"},
        {123,"UUDDLRLR"}, {71,"UUDDRD"}, {29,"ULRDUU"}, {49,"UULUR"}, {0,"LUDRDD"},
        {42,"DULDURDU"}, {5,"RRLL"}, {70,"DDLRDD"}, {124,"UDRLU"}, {0,"LRUUU"},
        {33,"DDUR"}, {28,"RUUD"}, {19,"UULRDD"}, {145,"UDRU"}, {79,"DDDDDUU"},
        {11,"DUDU"}, {0,"UDUDUD"}, {128,"LRUUU"},
    };
    _Static_assert(sizeof table / sizeof *table == 113, "directional code inventory");
    uint32_t types[12]={124,145,33}, out[4];
    /* Block the first choice successively to exercise all 13 reachable types. */
    for (unsigned n=3; n<=12; ++n)
    {
        CHECK(Choose(types,n,out));
        for (unsigned k=0; k<(n==12 ? 4u : 1u); ++k)
        {
            const char* code=NULL;
            for (unsigned j=0; j<113; ++j)
                if (table[j].type==out[k]) { CHECK(!code); code=table[j].code; }
            CHECK(code && *code);
            for (unsigned j=0; j<113; ++j)
            {
                if (table[j].type==out[k]) continue;
                const char* pick=table[j].code;
                CHECK(strncmp(code,pick,strlen(code)) && strncmp(pick,code,strlen(pick)));
            }
        }
        if (n<12) types[n]=out[0];
    }
}

static void TestTransitions(void)
{
    const uintptr_t menu=(uintptr_t)widgets;
    HfStateEvent leave={.from=HF_STATE_MISSION,.to=HF_STATE_SHIP};
    for (unsigned low=1; low<=10; ++low)
    for (unsigned picks=0; picks<=4; ++picks)
    {
        difficulty=12;
        MakeHud(picks,0,240,-58,0);
        Hud(menu,1,2,1);
        CHECK(moved==picks+4);
        CHECK(onState);
        onState(&mod,&leave.info,NULL);
        difficulty=low;
        MakeHud(picks,0,240,-58,0);
        Hud(menu,1,2,1);
        CHECK(sample.count==3+picks && !moved);
        onState(&mod,&leave.info,NULL);
        difficulty=12;
        /* Same types in native grants before the new peer gets any bonuses. */
        Reset(); sample.count=picks; sample.slots[0].type=183;
        Original(0,&sample);
        uint32_t types[12], bonus[4];
        for (unsigned j=0; j<sample.count; ++j) types[j]=sample.slots[j].type;
        CHECK(Choose(types,sample.count,bonus));
        for (unsigned j=0; j<4; ++j) sample.slots[sample.count++]=(Slot){bonus[j],1,{0,1}};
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
        CHECK(moved==picks+4);
    }
}

int main(void)
{
    TestGates();
    TestDiagnostics();
    TestBuild();
    TestPicks();
    TestRepeatedGrant();
    TestHud();
    TestSlide();
    TestViewport();
    TestPeerPlans();
    TestCodes();
    TestTransitions();
    CHECK(diagnostics==4);
    printf("PASS: %u checks, %zu pins, D1-D10 unchanged, D11/D12 bonuses and two-column HUD\n",
           checks, sizeof pins / sizeof *pins);
    return 0;
}

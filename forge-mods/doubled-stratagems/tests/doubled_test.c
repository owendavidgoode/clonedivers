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
        unsigned prefix = (context == 5 || context == 8) ? 5 : 3;
        memmove(l->slots+prefix, l->slots, l->count*sizeof(Slot));
        memset(l->slots, 0, prefix*sizeof(Slot));
        l->slots[0].type = 124; l->slots[1].type = 145; l->slots[2].type = 33;
        if (prefix == 5) l->slots[3].type = l->slots[4].type = 128;
        if (context == 8) l->slots[4].type = HF_STRATAGEM_CALL_IN_DESTROYER;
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
    memcpy(sample.mid, "players[31].", 12);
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
            CHECK(sample.slots[7].type == 22 && !memcmp(sample.mid, "players[31].", 12));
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
    CHECK(Choose(ids,4,4,out) && Choose(ids,8,4,out) && Choose(ids,10,2,out) && Choose(ids,11,1,out));
    CHECK(Choose(ids,3,4,out) && !Choose(ids,2,4,out) && !Choose(ids,12,1,out) && !Choose(ids,9,4,out) && !Choose(ids,UINT32_MAX,1,out));
    ids[2]=150; CHECK(Choose(ids,4,4,out));
    ids[2]=1; CHECK(Choose(ids,4,4,out));
    ids[2]=0; CHECK(!Choose(ids,4,4,out));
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
    for (int i=0; i<MAX_SLOTS; ++i) sample.slots[i].type=UINT32_MAX;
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
        if (native.count >= BUILD_CAP)
        {
            CHECK(Build(c,&sample)==42 && builds==1 && !uses && sample.count==native.count);
            CHECK(!memcmp(sample.mid, "players[31].", 12));
            continue;
        }
        unsigned want = BUILD_CAP - native.count;
        if (want > 4) want = 4;
        CHECK(Build(c,&sample)==42 && builds==1 && uses==want);
        unsigned at=p ? (c==5 ? 5 : 3)+p : native.count;
        CHECK(sample.count==native.count+want && sample.count<=BUILD_CAP);
        CHECK(!memcmp(sample.slots,native.slots,at*sizeof(Slot)));
        CHECK(!memcmp(sample.slots+at+want,native.slots+at,(native.count-at)*sizeof(Slot)));
        CHECK(!memcmp(sample.mid, "players[31].", 12) && sample.peer==77);
        for (unsigned k=at; k<at+want; ++k)
        {
            CHECK(sample.slots[k].uses==sample.slots[k].type+1000);
            CHECK(sample.slots[k].state[1]==1 && !sample.slots[k].state[0]);
            for (unsigned j=0; j<sample.count; ++j)
                if (k!=j) CHECK(sample.slots[k].type!=sample.slots[j].type);
        }
    }
    /* Nine pool collisions with 3 slots free still leave 3 distinct choices; 8 collisions leave 4. */
    uint32_t full8[8]={124,145,33,118,22,101,121,34}, out[4];
    CHECK(Choose(full8,8,4,out));
    for (unsigned k=0; k<4; ++k)
        for (unsigned j=0; j<8; ++j) CHECK(out[k]!=full8[j]);
    uint32_t full11[11]={124,145,33,118,22,101,121,34,134,74,44};
    CHECK(Choose(full11,11,1,out) && out[0]!=124);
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
    Hud(menu,1,2,1); CHECK(moved==9 && hudCalls==4);
    for (unsigned i=0; i<16; ++i)
    {
        uintptr_t w=Card(i);
        if (i<3 || i>=12) CHECK(!memcmp((void*)w,before+(w-menu),STRIDE));
        else if (i==11) CHECK(Current(i).x==403 && Current(i).y==-350);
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
    CHECK(moved==6 && Current(5).y==-290 && Current(6).y==-116 && Current(9).y==-290 && Current(10).y==-348);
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
        MakeHud(p,8,270,step,tucked);
        CHECK(sample.slots[4].type==HF_STRATAGEM_CALL_IN_DESTROYER);
        unsigned prefix=5;
        unsigned added = BUILD_CAP - (prefix + p);
        if (added > 4) added = 4;
        unsigned col1_rows=prefix+p;
        unsigned bonus_row0=col1_rows>=added ? col1_rows-added : 0;
        unsigned first=prefix, bonus=first+p, lastB=bonus+added-1;
        /* Five grants include Call In Star Destroyer. Four picks grant 3 bonuses (12 total). */
        SetReveal(0,1);
        SetReveal(bonus+1,1);
        Hud((uintptr_t)widgets,1,2,0);
        CHECK(Current(0).x==403 && Current(0).y==0);
        CHECK(Current(bonus+1).x==403 && Current(bonus+1).y==step);
        CHECK(Current(bonus).x==tucked);
        SetReveal(lastB,1);
        Hud((uintptr_t)widgets,1,2,0);
        CHECK(Current(lastB).x==403 && Current(lastB).y==2*step);

        /* The last bonus shares its open row with the last pick (or grant). */
        SetReveal(bonus-1,1);
        for (int frame=0; frame<=32; ++frame)
        {
            float blend=(frame<=16 ? frame : 32-frame)/16.0f;
            /* NativeHud is a stub. Restore the grant positions the original
             * supplies at full open, where Layout leaves them untouched. */
            if (blend==1)
                for (unsigned i=0; i<prefix; ++i)
                    memcpy((void*)(Card(i)+4),(void*)(Card(i)+DISPLAY+offsetof(Entry,anchors)),sizeof(Point));
            Hud((uintptr_t)widgets,1,2,blend);
            for (unsigned i=0; i<bonus+added; ++i)
            {
                Point pos=Current(i);
                unsigned r=i<bonus ? i : bonus_row0+i-bonus;
                unsigned closed=(i>0)+(i>=bonus)+(i>bonus+1);
                float rows=fmaxf(0,2*blend-1);
                float t=(i==0 || i==bonus-1 || i==bonus+1 || i==lastB) ? 1 : rows;
                float x=403+(i>=bonus ? fminf(1,2*blend)*pitch : 0);
                CHECK(pos.x==t*x+(1-t)*tucked);
                CHECK(pos.y==step*(closed*(1-rows)+r*rows));
            }
        }
        for (int f=0; f<=16; ++f)
        {
            float reveal=f/16.0f;
            SetReveal(first-1,reveal);
            Hud((uintptr_t)widgets,1,2,0);
            CHECK(Current(first-1).x==403*reveal+tucked*(1-reveal));
            CHECK(Current(bonus+1).y==step*((p ? 2 : 1)+reveal));
            CHECK(Current(lastB).y==Current(bonus+1).y+step);
        }
        SetReveal(bonus+2,NAN);
        moved=0;
        Hud((uintptr_t)widgets,1,2,0.5f);
        CHECK(!moved);
    }
}

static void TestTrailingGrant(void)
{
    for (unsigned picks=1; picks<=4; ++picks)
    {
        MakeHud(picks,1,200,-50,0);
        unsigned bonus=3+picks, grant=bonus+4;
        SetReveal(bonus-1,1);
        SetReveal(grant,1);
        Hud((uintptr_t)widgets,1,2,0);
        CHECK(Current(bonus-1).y==0 && Current(grant).y==-50 && Current(grant).x==403);
        Hud((uintptr_t)widgets,1,2,1);
        CHECK(Current(grant).y==Current(bonus-1).y-50 && Current(grant).x==403);
        Hud((uintptr_t)widgets,1,2,0.5f);
        CHECK(Current(grant).x==403 && Current(grant).y==-25*(float)(bonus+1));
        SetReveal(bonus,1);
        for (int f=0; f<=16; ++f)
        {
            Hud((uintptr_t)widgets,1,2,f/16.0f);
            Point pick=Current(bonus-1), extra=Current(bonus), tail=Current(grant);
            CHECK(tail.x==403 && pick.y-tail.y>=50);
            CHECK(extra.x-pick.x>=200 || fabsf(extra.y-pick.y)>=50);
            CHECK(extra.x-tail.x>=200 || fabsf(extra.y-tail.y)>=50);
            if (f==12) CHECK(tail.y==-25*(float)(bonus+2));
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
    Picks(77,0);
    Reset();
    const uint32_t reroll[] = {118,22,101,121};
    for (unsigned i=0; i<4; ++i) sample.slots[i].type=reroll[i];
    Build(6,&sample);
    CHECK(sample.count==12);
    FillHud(200,-50,0);
    Hud(menu,1,2,1);
    CHECK(!moved);
    Picks(77,4);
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

/* SDK 20 bonus pool in selection order, plus the three mission grants. */
static void TestCodes(void)
{
    static const struct { uint32_t type; const char* code; } table[] = {
        {118,"RRU"}, {22,"DDLRLR"}, {101,"DLDUUD"}, {121,"DURRU"},
        {34,"RRLD"}, {134,"DUUDU"}, {74,"RRDU"}, {44,"DURDR"},
        {66,"DURL"}, {43,"DULRLR"}, {4,"RDLUU"}, {83,"RRR"},
        {137,"DURULU"}, {124,"UDRLU"}, {33,"DDUR"}, {145,"UDRU"}
    };
    uint32_t types[12]={124,145,33}, out[4];
    for (unsigned n=3; n<BUILD_CAP; ++n)
    {
        unsigned want = BUILD_CAP - n > 4 ? 4 : BUILD_CAP - n;
        CHECK(Choose(types,n,want,out));
        for (unsigned k=0; k<want; ++k) CHECK(out[k]==table[n-3+k].type);
        types[n]=out[0];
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
        CHECK(Choose(types,sample.count,4,bonus));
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

/* Regression for E3-B DEERA D12 Geological Survey mixed mission crash (game.dll+0x11e83ab):
 * native BUILD_LIST has 10 slots [124,145,33,128,105, 105,10,126,150, 49], then post-BUILD_LIST
 * objective setup appends 4 objective stratagems [70, 19, 11, 28]. Grant() must cap BUILD_LIST
 * output at 12 (granting 2 bonuses) so post-BUILD_LIST objectives land in slots[12..15] (<=16)
 * without overflowing into Loadout.mid (+0x488) or dropping objective stratagems. */
static void TestMixedMissionObjectiveHeadroom(void)
{
    difficulty=12;
    Reset();
    sample.count=4;
    const uint32_t picks4[4]={105,10,126,150};
    for (unsigned i=0; i<4; ++i) sample.slots[i]=(Slot){picks4[i], 3, {0,0}};
    /* context 5 prepends 5 mission globals [124,145,33,128,128] and appends 1 trailing [128] -> n=10 */
    uses=builds=0;
    CHECK(Build(5,&sample)==42 && builds==1 && uses==2 && sample.count==12);
    CHECK(sample.slots[9].type==118 && sample.slots[10].type==22 && sample.slots[11].type==128);
    /* Simulate post-BUILD_LIST D12 mixed Geological Survey appending 4 objective stratagems */
    const uint32_t obj[4]={70, 19, 11, 28};
    for (unsigned i=0; i<4; ++i) sample.slots[sample.count++]=(Slot){obj[i], 0xffffffffu, {0,1}};
    CHECK(sample.count==16 && !memcmp(sample.mid, "players[31].", 12));
    FillHud(240,-50,0);
    Hud((uintptr_t)widgets,1,2,1);
    /* 5 prefix + 4 picks = 9 col1 rows; 2 bonuses align to rows 7..8 (-350, -400);
     * 5 trailing native+objective entries stack at rows 9..13 (-450 .. -650) in col1. */
    CHECK(moved==11);
    CHECK(Current(8).x==403 && Current(8).y==-400);
    CHECK(Current(9).x==655.5f && Current(9).y==-350);
    CHECK(Current(10).x==655.5f && Current(10).y==-400);
    CHECK(Current(11).x==403 && Current(11).y==-450);
    CHECK(Current(15).x==403 && Current(15).y==-650);
}

static void TestMissionSoak(void)
{
    HfStateEvent leave={.from=HF_STATE_MISSION,.to=HF_STATE_SHIP};
    unsigned before=checks;
    for (unsigned i=0; i<64; ++i) {
        difficulty=10+i%3;
        Reset();
        sample.peer=77+(i%2);
        uses=0;
        CHECK(Build(0,&sample)==42);
        unsigned bonus=difficulty==10 ? 0 : 4;
        CHECK(sample.count==7+bonus && uses==bonus);
        Loadout local=sample;
        if (bonus) {
            Picks(79,2);
            unsigned char spectator[sizeof sample];
            memcpy(spectator,&sample,sizeof sample);
            FillHud(200,-50,0);
            CHECK(Hud((uintptr_t)widgets,1,2,1)==17 && moved==6);
            /* Spectator swap temporarily hides a bonus in the shorter list. */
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
        CHECK(moved==(bonus ? 8 : 0));
        onState(&mod,&leave.info,NULL);
        FillHud(200,-50,0);
        Hud((uintptr_t)widgets,1,2,1);
        CHECK(!moved);
    }
    printf("Mission soak: %u checks\n", checks-before);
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
    TestTrailingGrant();
    TestPeerPlans();
    TestCodes();
    TestTransitions();
    TestMixedMissionObjectiveHeadroom();
    TestMissionSoak();
    CHECK(diagnostics==4);
    printf("PASS: %u checks, %zu pins, D1-D10 unchanged, D11/D12 bonuses and two-column HUD\n",
           checks, sizeof pins / sizeof *pins);
    return 0;
}

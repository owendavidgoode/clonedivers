/* The native presenter only owns four cards. Index 4 means booster and
 * 5..11 mean mission cards. Keep those indices intact for the picker,
 * tooltips, focus, and the peer strip. The five extra widgets are real
 * children. Never copy their intrusive links or index native cards[4]. */
enum {
    STRIP_PANEL = 0x5B78, STRIP_STRIDE = 0x1EE18, PRESENTER_PANEL = 0x53A78 + STRIP_PANEL,
    MODE_PANEL = 0x220, WRAPPER = 0x110, HOVERED = 1, DISABLED = 4, PICKING = 8,
    COLUMNS = 4, TOP_COUNT = COLUMNS+1, EXTRA_COUNT = PICK_LIMIT-COLUMNS,
    BOOSTER = 0x8AF8, PITCH = 85, WIDTH = 480, HEIGHT = 253
};
_Static_assert(PICK_LIMIT == TOP_COUNT+COLUMNS && 2*30+4*PITCH+80 == WIDTH, "5+4 layout");
typedef struct {
    uint8_t node[0x1288];
    uint16_t flags, pad;
    uint32_t type;
    uint8_t tail[0x18];
} PickCard;
typedef struct {
    uint8_t prefix[0x8EC0];
    PickCard cards[COLUMNS];
    Loadout* list;
    int hover, focus, previous, modifier;
    uint8_t local;
} Panel;
_Static_assert(sizeof(PickCard) == 0x12A8 && offsetof(Panel, cards[0].type) == 0xA14C &&
               offsetof(Panel, list) == 0xD960 && offsetof(Panel, focus) == 0xD96C &&
               offsetof(Panel, local) == 0xD978 && PRESENTER_PANEL == 0x595F0, "Hellpod panel");

static void (*bindOriginal)(Panel*, Loadout*, uint8_t, uint8_t);
static void (*teardownOriginal)(uintptr_t);
static void (*tickOriginal)(Panel*, float, uint8_t);
static int (*navOriginal)(Panel*, uintptr_t, uintptr_t, uint8_t);
static void (*commitOriginal)(uintptr_t, unsigned, uint32_t);
static void (*packOriginal)(Panel*, Loadout*);
static int (*readyOriginal)(uintptr_t, uintptr_t);

static struct {
    void (*make)(PickCard*, uintptr_t, uint8_t);
    void (*drop)(PickCard*);
    PositionFn size, anchor, pivot;
    void (*attach)(Panel*, PickCard*);
    void (*set)(PickCard*, uint32_t);
    void (*refresh)(PickCard*);
    uint8_t (*hit)(PickCard*);
    void (*focus)(Panel*, int);
    int (*direction)(uintptr_t);
    void (*sound)(uintptr_t, uint32_t);
    uint32_t (*resolve)(uint32_t);
    uintptr_t (*info)(uint32_t);
} ui;

/* UI thread only. extra[0..3] is the other row. extra[4] and the top
 * row's last native widget trade places to expose either right-hand pick
 * to the stock four-column picker. scratch only supplies types to PACK. */
static struct {
    Panel* owner;
    uintptr_t presenter;
    unsigned row, fifth;
    uint64_t boosterPosition;
    _Alignas(16) PickCard extra[EXTRA_COUNT];
    _Alignas(16) Panel scratch;
} prep;

static uint64_t XY(float x, float y)
{
    Point p = {x, y};
    uint64_t xy;
    memcpy(&xy, &p, sizeof xy);
    return xy;
}

/* 1895B1A/12D1FB0: lookup matches id AND difficulty at record +3C.
 * The selected operation is available before the level generator exists. */
static int PrepDifficulty(void)
{
    uintptr_t op;
    int32_t selection[5];
    if (!api->read(game+0x347CEE8, &op, sizeof op) && op >= 65536 &&
        !api->read(op+0x17A298, selection, sizeof selection) &&
        selection[0] >= 0 && selection[3] >= 0 && selection[4] >= 1 && selection[4] <= 15)
        return selection[4];
    return cd_read_live_mission_difficulty(api->read, game);
}

static PickCard* Row(unsigned row)
{
    return row == prep.row ? prep.owner->cards : prep.extra;
}

/* Logical indices are 0..4 above 5..8, independent of focus or hover. */
static PickCard* Cell(unsigned i)
{
    if (i >= TOP_COUNT) return Row(1) + (i-TOP_COUNT);
    if (i == COLUMNS-prep.fifth) return &prep.extra[COLUMNS];
    return Row(0) + (i == COLUMNS ? COLUMNS-1 : i);
}

static void PlaceGrid(void)
{
    for (unsigned i=0; i<PICK_LIMIT; ++i)
        position((uintptr_t)Cell(i), XY(30 + (i%TOP_COUNT)*PITCH, i<TOP_COUNT ? 30+PITCH : 30));
}

static void Resize(Panel* panel, float height)
{
    uintptr_t root = (uintptr_t)panel - MODE_PANEL;
    ui.size((uintptr_t)panel, XY(WIDTH, height));
    /* 189C852 sizes the wrapper and the equipment button's parent
     * BEFORE binding. Do not resize the alternate equipment view. */
    int mode;
    if (!api->read(root+0x15EC0, &mode, sizeof mode) && !mode)
    {
        ui.size(root+WRAPPER, XY(WIDTH, height));
        ui.size(root, XY(WIDTH, height-40));
    }
}

static void SetCard(PickCard* card, uint32_t type)
{
    if (card->type != type) ui.set(card, type);
}

static void Flags(PickCard* card, unsigned mask, unsigned bits)
{
    uint16_t flags = (uint16_t)((card->flags & ~mask) | (bits & mask));
    if (flags == card->flags) return;
    card->flags = flags;
    ui.refresh(card);
}

static void Activate(unsigned row, unsigned fifth)
{
    if (prep.row == row && prep.fifth == fifth) return;
    uint32_t types[PICK_LIMIT];
    for (unsigned i=0; i<PICK_LIMIT; ++i) types[i] = Cell(i)->type;
    prep.row = row;
    prep.fifth = fifth;
    prep.owner->hover = -1;
    for (unsigned i=0; i<PICK_LIMIT; ++i)
    {
        PickCard* card = Cell(i);
        SetCard(card, types[i]);
        Flags(card, HOVERED, 0);
    }
    PlaceGrid();
}

static void Detach(int destroying)
{
    Panel* panel = prep.owner;
    if (!destroying)
    {
        Activate(0, 0);
        for (unsigned i=0; i<COLUMNS; ++i)
            position((uintptr_t)&panel->cards[i], XY(30+i*PITCH, 30));
        position((uintptr_t)panel+BOOSTER, prep.boosterPosition);
        Resize(panel, HEIGHT);
    }
    prep.owner = NULL;
    for (unsigned i=EXTRA_COUNT; i; --i) ui.drop(&prep.extra[i-1]);
    memset(&prep, 0, sizeof prep);
}

static void Teardown(uintptr_t root)
{
    if (prep.owner && root+MODE_PANEL == (uintptr_t)prep.owner) Detach(1);
    teardownOriginal(root);
}

/* For a restored profile, validate the native selection flag and bounds
 * before passing any type to the game's unchecked icon lookup. */
static int SelectedTypes(const Loadout* list, uint32_t types[PICK_LIMIT])
{
    /* HellForge rewrites both cmp immediates when it adds a type. Never
     * hard-code the capture's registry length into the profile path. */
    uint32_t limit, lookupLimit;
    if (list->count > PICK_LIMIT || api->read(game+0x189631B, &limit, sizeof limit) ||
        api->read(game+0x11F24C6, &lookupLimit, sizeof lookupLimit) ||
        limit != lookupLimit || limit < 2 || limit > 4096) return 0;
    for (unsigned i=0; i<list->count; ++i)
    {
        uint32_t type = list->slots[i].type;
        uint8_t flags;
        if (!type || type >= limit) return 0;
        uintptr_t data = ui.info(type);
        if (data < 65536 || api->read(data+0x80, &flags, 1) || !(flags & 2)) return 0;
        for (unsigned j=0; j<i; ++j) if (types[j] == type) return 0;
        types[i] = type;
    }
    return 1;
}

static void PreserveHoles(uint32_t types[PICK_LIMIT], unsigned count)
{
    uint32_t saved[PICK_LIMIT];
    unsigned n = 0;
    for (unsigned i=0; i<PICK_LIMIT; ++i)
    {
        saved[i] = Cell(i)->type;
        if (!saved[i]) continue;
        if (n >= count || saved[i] != types[n++]) return;
    }
    if (n == count) memcpy(types, saved, sizeof saved);
}

static uintptr_t LocalPresenter(Panel* panel, Loadout* list)
{
    for (unsigned stripIndex = 0; stripIndex < 4; ++stripIndex)
    {
        uintptr_t delta = PRESENTER_PANEL + (uintptr_t)stripIndex * STRIP_STRIDE;
        if ((uintptr_t)panel < delta + 65536) break;
        uintptr_t presenter = (uintptr_t)panel - delta;
        if ((uintptr_t)list < presenter + 0x10) continue;
        uintptr_t offset = (uintptr_t)list - (presenter + 0x10);
        if (offset < 4*sizeof(Loadout) && !(offset % sizeof(Loadout)))
        {
            uint8_t bypass;
            return !api->read(presenter+0x27F9, &bypass, 1) && !bypass ? presenter : 0;
        }
    }
    return 0;
}

static void Bind(Panel* panel, Loadout* list, uint8_t local, uint8_t force)
{
    if (!Armed() || (prep.owner && prep.owner != panel))
    {
        bindOriginal(panel, list, local, force);
        return;
    }
    int bind = force || panel->list != list || panel->local != local;
    uintptr_t presenter = local && list ? LocalPresenter(panel, list) : 0;
    int difficulty = presenter ? PrepDifficulty() : 0;
    int enable = Active(difficulty);
    if (prep.owner && panel->list == list && difficulty > 0 && !enable)
    {
        /* An operation can change without recreating the panel. Use the
         * native bind to compact holes, then retire our extra records so
         * Ready cannot launch with invisible picks on a stock difficulty. */
        Detach(0);
        bindOriginal(panel, list, local, 1);
        if (list->count > COLUMNS && list->count <= PICK_LIMIT) packOriginal(panel, list);
        return;
    }
    if (prep.owner && (!enable || panel->list != list)) Detach(0);
    if (!enable || (prep.owner && !bind))
    {
        bindOriginal(panel, list, local, force);
        return;
    }

    uint32_t types[PICK_LIMIT] = {0};
    if (!SelectedTypes(list, types))
    {
        if (prep.owner) Detach(0);
        bindOriginal(panel, list, local, force);
        return;
    }
    /* A forced stock refresh compacts the first four. Retain holes and
     * the cursor row if the snapshot is still our exact sequence. */
    if (prep.owner) PreserveHoles(types, list->count);
    bindOriginal(panel, list, local, force);
    if (!prep.owner)
    {
        prep.owner = panel;
        prep.presenter = presenter;
        memcpy(&prep.boosterPosition, panel->prefix+BOOSTER+4, sizeof prep.boosterPosition);
        for (unsigned i=0; i<EXTRA_COUNT; ++i)
        {
            PickCard* card = &prep.extra[i];
            ui.make(card, 0, 0);
            position((uintptr_t)card, XY(30+i*PITCH, i==COLUMNS ? 30+PITCH : 30));
            ui.anchor((uintptr_t)card, 0);
            ui.pivot((uintptr_t)card, 0);
            ui.attach(panel, card);
        }
        api->log(self, "Drop Prep 5+4 peer=%lld", (long long)list->peer);
    }
    for (unsigned i=0; i<PICK_LIMIT; ++i)
        SetCard(Cell(i), types[i]);
    for (unsigned i=0; i<EXTRA_COUNT; ++i)
        Flags(&prep.extra[i], DISABLED, panel->cards[i<COLUMNS ? i : COLUMNS-1].flags);
    PlaceGrid();
    /* 1894959 anchors the 80-unit booster at the right edge with a
     * 35-unit inset. Match the top square's 30-unit inset on this view. */
    position((uintptr_t)panel+BOOSTER, XY(-30,30));
    Resize(panel, HEIGHT+PITCH);
}

static void Tick(Panel* panel, float dt, uint8_t busy)
{
    tickOriginal(panel, dt, busy);
    if (!Armed()) return;
    /* On a late join the operation can arrive after the only local bind.
     * Native ignores an unchanged, unforced list at 1895A6B. */
    if ((!prep.owner || prep.owner == panel) && panel->local && panel->list && !busy &&
        !(panel->cards[0].flags & PICKING))
    {
        int difficulty = PrepDifficulty();
        if (!prep.owner && Active(difficulty)) Bind(panel, panel->list, 1, 0);
        else if (prep.owner && difficulty > 0 && !Active(difficulty)) Bind(panel, panel->list, 1, 1);
    }
    if (prep.owner != panel) return;
    uintptr_t input;
    uint8_t mode[2];
    int mouse = !busy && !(panel->cards[0].flags & PICKING) && panel->hover < 0 &&
        !api->read(game+0x347CF18, &input, sizeof input) && input >= 65536 &&
        !api->read(input+0xE1AD4, mode, sizeof mode) && mode[0] && !mode[1];
    for (unsigned i=0; i<EXTRA_COUNT; ++i)
    {
        PickCard* extra = &prep.extra[i];
        unsigned col = i<COLUMNS ? i : COLUMNS-1;
        Flags(extra, DISABLED|PICKING, panel->cards[col].flags);
        if (mouse && ui.hit(extra))
        {
            if (i == COLUMNS) Activate(0, !prep.fifth);
            else Activate(!prep.row, 0);
            panel->hover = (int)col;
            Flags(&panel->cards[col], HOVERED, HOVERED);
            mouse = 0;
        }
        Flags(extra, HOVERED, 0);
    }
}

static int Navigate(Panel* panel, uintptr_t input, uintptr_t arg, uint8_t enabled)
{
    if (!Armed() || prep.owner != panel || !enabled || (panel->cards[0].flags & PICKING))
        return navOriginal(panel, input, arg, enabled);
    int col = panel->focus;
    if ((unsigned)col > COLUMNS)
    {
        int result = navOriginal(panel, input, arg, enabled);
        if (col >= 5 && result == 3)
        {
            if ((unsigned)panel->focus < COLUMNS) Activate(0, 0);
            else if (panel->focus == COLUMNS && !(Cell(COLUMNS)->flags & DISABLED))
            {
                /* 189529D sends Down from the right-hand grants to the
                 * booster. Stop at the new upper square first. */
                Activate(0, 1);
                ui.focus(panel, COLUMNS-1);
            }
        }
        return result;
    }
    /* A native focus of 4 always means the lower booster. The upper
     * square uses focus 3 with fifth set. Read analog repeat only once. */
    unsigned row = col == COLUMNS ? 1 : prep.row;
    if (col == COLUMNS-1 && prep.fifth) col = COLUMNS;
    int dir = ui.direction(input);
    if (dir < 1 || dir > 4 || (dir == 2 && row))
        return navOriginal(panel, input, arg, 0); /* confirm or down to READY UP */
    ui.sound(0, 0xDD84AE45);
    if (dir == 1 && !row) { ui.focus(panel, 5); return 3; }
    if (dir == 1 || dir == 2)
    {
        row = !row;
        if (!row && col == COLUMNS && (Cell(COLUMNS)->flags & DISABLED))
        {
            ui.focus(panel, 5);
            return 3;
        }
    }
    else
    {
        int step = dir == 3 ? -1 : 1;
        do col += step;
        while ((unsigned)col < (row ? COLUMNS : TOP_COUNT) &&
               (Cell(row*TOP_COUNT+col)->flags & DISABLED));
        if ((unsigned)col > COLUMNS)
        {
            /* 18951A5 / 1895114 deselect the old peer before changing
             * strips. Otherwise a second card can remain highlighted. */
            ui.focus(panel, -1);
            return col < 0 ? 4 : 5;
        }
    }
    Activate(row, !row && col == COLUMNS);
    ui.focus(panel, prep.fifth ? COLUMNS-1 : col);
    return 3;
}

/* The picker already filters the packed list at 18D1977. Check both rows
 * again on commit. Mirror 146E30D's mutually exclusive traits even when
 * the previously selected member lives on the other row. */
static unsigned Exclusive(uint32_t type)
{
    if (!type) return 0;
    uintptr_t data = ui.info(type);
    uint32_t traits;
    return data >= 65536 && !api->read(data+0x104, &traits, sizeof traits)
        ? traits & 0x700000 : 0;
}

static void Commit(uintptr_t strip, unsigned col, uint32_t stable)
{
    Panel* panel = (Panel*)(strip+STRIP_PANEL);
    if (!Armed() || panel != prep.owner || !prep.presenter || col >= COLUMNS)
    {
        commitOriginal(strip, col, stable);
        return;
    }
    uintptr_t presenter = prep.presenter;
    uint8_t open;
    unsigned mode;
    if (api->read(presenter+0x273990, &open, 1) ||
        api->read(presenter+0x2818, &mode, sizeof mode)) return;
    int picking = open && mode == 10;
    unsigned index = col;
    uint32_t type = ui.resolve(stable);
    if (stable && !type) return;
    if (picking)
    {
        if (panel->cards[col].flags & DISABLED) return;
        index += prep.row*TOP_COUNT + (prep.fifth && col == COLUMNS-1);
        unsigned group = Exclusive(type);
        for (unsigned i=0; i<PICK_LIMIT && type; ++i)
        {
            uint32_t old = Cell(i)->type;
            if (old == type) return;
            if (group && (group & Exclusive(old))) index = i;
        }
    }
    else if (!stable && !panel->list->count)
    {
        SetCard(Cell(TOP_COUNT+col), 0); /* 147055F: fresh lobby reset */
        if (col == COLUMNS-1) SetCard(Cell(COLUMNS), 0);
    }

    /* The incremental echo at BE0800 has only four column IDs. Never
     * alias an extra pick to one of them. 146E604 sends the full list. */
    PickCard* target = Cell(index);
    if (index < COLUMNS && target == &panel->cards[index]) commitOriginal(strip, index, stable);
    else SetCard(target, type);

    /* 146E619 scans four native cells after PACK and closes on a full
     * row. Expose an empty fourth/fifth before that scan, in either order. */
    if (picking && type && !prep.row && !prep.extra[COLUMNS].type &&
        !(panel->cards[COLUMNS-1].flags & DISABLED))
    {
        for (unsigned i=0; i<COLUMNS; ++i)
            if (!panel->cards[i].type && !(panel->cards[i].flags & DISABLED)) return;
        Activate(0, !prep.fifth);
    }
}

static void Pack(Panel* panel, Loadout* list)
{
    if (!Armed() || panel != prep.owner)
    {
        packOriginal(panel, list);
        return;
    }
    /* 18966A0 clears 0x600 bytes and reads only four type words. Feed
     * 4+4+1 in reading order, keeping native use counts and the full
     * 0x30-byte records without ever editing live widgets for packing. */
    Loadout batch = {.peer = list->peer};
    Slot picks[PICK_LIMIT];
    unsigned n = 0;
    for (unsigned first=0; first<PICK_LIMIT; first+=COLUMNS)
    {
        for (unsigned i=0; i<COLUMNS; ++i)
            prep.scratch.cards[i].type = first+i<PICK_LIMIT ? Cell(first+i)->type : 0;
        packOriginal(&prep.scratch, &batch);
        if (batch.count > COLUMNS || batch.count > PICK_LIMIT-n) return;
        memcpy(picks+n, batch.slots, batch.count*sizeof(Slot));
        n += batch.count;
    }
    memset(list->slots, 0, sizeof list->slots);
    memcpy(list->slots, picks, n*sizeof(Slot));
    list->count = n;
}

static int Ready(uintptr_t strip, uintptr_t input)
{
    Panel* panel = (Panel*)(strip+STRIP_PANEL);
    if (!Armed() || prep.owner != panel) return readyOriginal(strip, input);
    /* The unrolled check at 189C2D2 counts occupied and disabled-empty
     * cards, then asks for min(4 - disabled, unlocked). Expose actual
     * picks from the other row only for the duration of that check. */
    unsigned borrowed = 0, other = 0;
    for (unsigned i=0; i<COLUMNS; ++i)
    {
        PickCard* card = &panel->cards[i];
        if (card->type || (card->flags & DISABLED)) continue;
        while (other < EXTRA_COUNT && !prep.extra[other].type) ++other;
        if (other == EXTRA_COUNT) break;
        card->type = prep.extra[other++].type;
        borrowed |= 1u << i;
    }
    int result = readyOriginal(strip, input);
    for (unsigned i=0; i<COLUMNS; ++i)
        if (borrowed & (1u << i)) panel->cards[i].type = 0;
    return result;
}

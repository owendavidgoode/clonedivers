/* The native presenter only owns four cards. Index 4 means booster and
 * 5..11 mean mission cards. Keep those indices intact for the picker,
 * tooltips, focus, and the peer strip. The second row owns real children
 * of the same panel, not copies of widgets with intrusive links. */
enum {
    STRIP_PANEL = 0x5B78, PRESENTER_PANEL = 0x53A78 + STRIP_PANEL,
    MODE_PANEL = 0x220, WRAPPER = 0x110, HOVERED = 1, DISABLED = 4, PICKING = 8,
    COLUMNS = 4, PITCH = 85, WIDTH = 480, HEIGHT = 253
};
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

/* The UI thread owns this state from local bind to unbind/destruction.
 * The prefix lets the stock packer read the extra four types at +A14C. */
static struct {
    Panel* owner;
    unsigned row;
    _Alignas(16) Panel extra;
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

static Panel* Row(unsigned row)
{
    return row == prep.row ? prep.owner : &prep.extra;
}

static void Place(Panel* panel, unsigned row)
{
    for (unsigned i=0; i<COLUMNS; ++i)
        position((uintptr_t)&panel->cards[i], XY(30 + i*PITCH, row ? 30 : 30+PITCH));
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

/* Only the active row is addressed by native focus/confirmation. Move the
 * two sets of nodes and exchange their contents, leaving the logical grid
 * stationary. The focused widget follows the cursor to the same column. */
static void SwitchRow(void)
{
    Panel* panel = prep.owner;
    for (unsigned i=0; i<COLUMNS; ++i)
    {
        PickCard *a = &panel->cards[i], *b = &prep.extra.cards[i];
        uint32_t type = a->type;
        SetCard(a, b->type);
        SetCard(b, type);
        Flags(a, HOVERED, 0);
        Flags(b, HOVERED, 0);
    }
    panel->hover = -1;
    prep.row ^= 1;
    Place(panel, prep.row);
    Place(&prep.extra, prep.row ^ 1);
}

static void Detach(int destroying)
{
    Panel* panel = prep.owner;
    if (!destroying)
    {
        if (prep.row) SwitchRow();
        Place(panel, 1);
        Resize(panel, HEIGHT);
    }
    prep.owner = NULL;
    for (unsigned i=COLUMNS; i; --i) ui.drop(&prep.extra.cards[i-1]);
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
        saved[i] = Row(i/COLUMNS)->cards[i%COLUMNS].type;
        if (!saved[i]) continue;
        if (n >= count || saved[i] != types[n++]) return;
    }
    if (n == count) memcpy(types, saved, sizeof saved);
}

static int LocalPanel(Panel* panel, Loadout* list)
{
    uintptr_t presenter = (uintptr_t)panel - PRESENTER_PANEL;
    uintptr_t offset = (uintptr_t)list - (presenter+0x10);
    uint8_t bypass;
    return offset < 4*sizeof(Loadout) && !(offset % sizeof(Loadout)) &&
           !api->read(presenter+0x27F9, &bypass, 1) && !bypass;
}

static void Bind(Panel* panel, Loadout* list, uint8_t local, uint8_t force)
{
    if (!Armed() || (prep.owner && prep.owner != panel))
    {
        bindOriginal(panel, list, local, force);
        return;
    }
    int bind = force || panel->list != list || panel->local != local;
    int enable = local && list && LocalPanel(panel, list) && Active(PrepDifficulty());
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
        for (unsigned i=0; i<COLUMNS; ++i)
        {
            PickCard* card = &prep.extra.cards[i];
            ui.make(card, 0, 0);
            position((uintptr_t)card, XY(30+i*PITCH, 30));
            ui.anchor((uintptr_t)card, 0);
            ui.pivot((uintptr_t)card, 0);
            ui.attach(panel, card);
        }
        api->log(self, "Drop Prep 2x4 peer=%lld", (long long)list->peer);
    }
    for (unsigned i=0; i<PICK_LIMIT; ++i)
        SetCard(&Row(i/COLUMNS)->cards[i%COLUMNS], types[i]);
    for (unsigned i=0; i<COLUMNS; ++i)
        Flags(&prep.extra.cards[i], DISABLED, panel->cards[i].flags);
    Place(panel, prep.row);
    Place(&prep.extra, prep.row ^ 1);
    Resize(panel, HEIGHT+PITCH);
}

static void Tick(Panel* panel, float dt, uint8_t busy)
{
    tickOriginal(panel, dt, busy);
    if (!Armed()) return;
    /* On a late join the operation can arrive after the only local bind.
     * Native ignores an unchanged, unforced list at 1895A6B. */
    if (!prep.owner && panel->local && panel->list && !busy &&
        !(panel->cards[0].flags & PICKING) && Active(PrepDifficulty()))
        Bind(panel, panel->list, 1, 0);
    if (prep.owner != panel) return;
    uintptr_t input;
    uint8_t mode[2];
    int mouse = !busy && !(panel->cards[0].flags & PICKING) && panel->hover < 0 &&
        !api->read(game+0x347CF18, &input, sizeof input) && input >= 65536 &&
        !api->read(input+0xE1AD4, mode, sizeof mode) && mode[0] && !mode[1];
    for (unsigned i=0; i<COLUMNS; ++i)
    {
        PickCard* extra = &prep.extra.cards[i];
        Flags(extra, DISABLED|PICKING, panel->cards[i].flags);
        if (mouse && ui.hit(extra))
        {
            SwitchRow();
            panel->hover = (int)i;
            Flags(&panel->cards[i], HOVERED, HOVERED);
            break;
        }
        Flags(extra, HOVERED, 0);
    }
}

static int Navigate(Panel* panel, uintptr_t input, uintptr_t arg, uint8_t enabled)
{
    if (!Armed() || prep.owner != panel || !enabled || (panel->cards[0].flags & PICKING))
        return navOriginal(panel, input, arg, enabled);
    int col = panel->focus;
    if ((unsigned)col >= COLUMNS)
    {
        int result = navOriginal(panel, input, arg, enabled);
        if (col >= 5 && (unsigned)panel->focus < COLUMNS && prep.row) SwitchRow();
        return result;
    }
    /* 178E020 also consumes analog repeat. Read it once. Stock horizontal
     * edges are previous peer (4) and booster (column 4), never slot 5. */
    int dir = ui.direction(input);
    if (!dir || (dir == 2 && prep.row))
        return navOriginal(panel, input, arg, 0); /* confirm or down to READY UP */
    ui.sound(0, 0xDD84AE45);
    if ((dir == 1 && prep.row) || dir == 2) SwitchRow();
    else if (dir == 1) ui.focus(panel, 5);
    else
    {
        int step = dir == 3 ? -1 : 1;
        do col += step;
        while ((unsigned)col < COLUMNS && (panel->cards[col].flags & DISABLED));
        if (col < 0) return 4;
        ui.focus(panel, col);
    }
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
    if (!Armed() || panel != prep.owner || col >= COLUMNS)
    {
        commitOriginal(strip, col, stable);
        return;
    }
    uintptr_t presenter = (uintptr_t)panel - PRESENTER_PANEL;
    uint8_t open;
    unsigned mode;
    if (api->read(presenter+0x273990, &open, 1) ||
        api->read(presenter+0x2818, &mode, sizeof mode)) return;
    int picking = open && mode == 10;
    unsigned row = picking ? prep.row : 0;
    uint32_t type = ui.resolve(stable);
    if (stable && !type) return;
    if (picking)
    {
        if (panel->cards[col].flags & DISABLED) return;
        unsigned group = Exclusive(type);
        for (unsigned i=0; i<PICK_LIMIT && type; ++i)
        {
            uint32_t old = Row(i/COLUMNS)->cards[i%COLUMNS].type;
            if (old == type) return;
            if (group && (group & Exclusive(old)))
            {
                row = i/COLUMNS;
                col = i%COLUMNS;
            }
        }
    }
    else if (!stable && !panel->list->count)
        SetCard(&Row(1)->cards[col], 0); /* 147055F: fresh lobby reset */

    /* The incremental echo at BE0800 has only four column IDs. Never
     * alias a lower pick to one of them. 146E604 sends the full list. */
    if (!row && !prep.row) commitOriginal(strip, col, stable);
    else SetCard(&Row(row)->cards[col], type);
}

static void Pack(Panel* panel, Loadout* list)
{
    if (!Armed() || panel != prep.owner)
    {
        packOriginal(panel, list);
        return;
    }
    /* 18966A0 clears 0x600 bytes each time. Pack independently so the
     * second row cannot erase the first. Let native compute uses for both. */
    Loadout lower = {.peer = list->peer};
    packOriginal(Row(0), list);
    packOriginal(Row(1), &lower);
    if (list->count > COLUMNS || lower.count > COLUMNS) return;
    memcpy(list->slots + list->count, lower.slots, lower.count*sizeof(Slot));
    list->count += lower.count;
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
        while (other < COLUMNS && !prep.extra.cards[other].type) ++other;
        if (other == COLUMNS) break;
        card->type = prep.extra.cards[other++].type;
        borrowed |= 1u << i;
    }
    int result = readyOriginal(strip, input);
    for (unsigned i=0; i<COLUMNS; ++i)
        if (borrowed & (1u << i)) panel->cards[i].type = 0;
    return result;
}

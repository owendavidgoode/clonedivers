#pragma once

/* Game-thread snapshots only. No entity pointers survive a native call. */
static bool HeavyVehicle(uint64_t type)
{
    switch (type) {
    case HF_ENTITY_EXO45_PATRIOT_EXOSUIT:
    case 0x058E6DC1D55C0720ULL: // alternate Patriot
    case HF_ENTITY_EXO49_EMANCIPATOR_EXOSUIT:
    case HF_ENTITY_EXO51_LUMBERER_EXOSUIT:
    case HF_ENTITY_EXO55_BREAKTHROUGH_EXOSUIT:
    case 0xcc21c7ffd3ebefb9ULL: // M-102 FRV
    case HF_ENTITY_M103_SUPPLY_FRV:
    case HF_ENTITY_M104_INCINERATOR_FRV:
    case HF_ENTITY_TD110_MAELSTROM:
    case HF_ENTITY_TD220_BASTION_MK_XVI:
        return true;
    default: return false;
    }
}

static bool HeavyObjective(uint64_t type)
{
    switch (type) {
    case HF_ENTITY_RAISE_FLAG_OF_SUPER_EARTH:
    case HF_ENTITY_SEAF_ARTILLERY_TERMINAL:
    case HF_ENTITY_SEAF_MOBILE_RADAR_BUTTON:
    case HF_ENTITY_STRATAGEM_JAMMER_TERMINAL:
    case HF_ENTITY_ESTABLISH_COMMUNICATION_UPLINK:
    case HF_ENTITY_UPLOAD_DATA_VIA_LOCAL_RELAY:
    case HF_ENTITY_RELAY_TOWER:
    case 0x8504aad5d6404d79ULL: // Cyborg terminal
        return true;
    default: return false;
    }
}

static int HeavyIndex(uintptr_t map, uint32_t id, uint32_t& index)
{
    uintptr_t table;
    uint32_t meta[3];
    if (!ApiRd(map, &table, 8) || !ApiRd(map + 8, meta, 12)) return -1;
    return HeavyMapLookupChecked(table, meta[0], meta[1], meta[2], id, &index);
}

static bool HeavyPosition(uintptr_t game, const HeavyMotionView* motion, const HeavyActor& a, float p[3])
{
    if (motion && motion->Read(a.id, p, nullptr)) return true;
    // Static emplacements need not have MotionComponent. Bypass the steering
    // frame cache, including when the user has turned steering off.
    if (!brain.cfg.exe || brain.cfg.game != game || !a.unit || a.unit == UINT32_MAX) return false;
    steer::Rd r(&brain.host);
    uint8_t head[144];
    if (!brain.unit_object(r, a.unit, head, true) || !r.ok) return false;
    const auto pose = (uintptr_t)steer::le64(head, steer::layout::un_pose);
    return steer::user_ptr(pose) && ApiRd(pose + 48, p, 12) && Finite3(p);
}

// Missing seat evidence protects the soldier from both landing and removal.
static int HeavyRiding(uintptr_t game, uint32_t id)
{
    uintptr_t rides, rows;
    uint32_t index, seat;
    if (!ApiRd(game + 0x3326A88u, &rides, 8) || rides < 0x10000) return -1;
    const int found = HeavyIndex(rides + 0x18, id, index);
    if (found != 1) return found;
    if (index >= 65536 || !ApiRd(rides + 0x38, &rows, 8) || rows < 0x10000 ||
        !ApiRd(rows + index * 8u, &seat, 4)) return -1;
    return seat != 0x7FFFu;
}

struct HeavyPlayers {
    uint32_t ids[4];
    float pos[4][3];
    unsigned count;
};

static bool HeavyReadPlayers(uintptr_t game, uintptr_t factory, uintptr_t players, uint32_t invalid,
                             uint32_t capacity, const HeavyActor* actors, const HeavyMotionView* motion,
                             HeavyPlayers& living)
{
    // Count is not the last occupied slot. Network ID zero is a valid peer.
    for (unsigned i = 0; i < 4; ++i) {
        uint32_t life, net, index;
        if (!ApiRd(players + 0x2E0 + 0x38*i, &life, 4)) return false;
        if (life != 3) continue;
        if (!ApiRd(players + 0x3A8 + 0x20*i, &net, 4) || net == 0x7FFF || net == UINT32_MAX ||
            HeavyIndex(factory + 0xF22EC8, net, index) != 1 || index >= capacity) return false;
        const auto& a = actors[index];
        if (!a.id || a.id == invalid || a.id == UINT32_MAX || a.network != net ||
            !HeavyPosition(game, motion, a, living.pos[living.count])) return false;
        living.ids[living.count++] = a.id;
    }
    return true;
}

static bool HeavyCollectProtection(uintptr_t game, HeavyProtection& scene, bool posts_only)
{
    scene.count = 0;
    const LONG revision = InterlockedCompareExchange(&g_protection_revision, 0, 0);
    const uint64_t epoch = g_wave_epoch;
    static HeavyActor actors[CD_EM_MAX_CAPACITY];
    uintptr_t factory, players;
    uint32_t invalid, count;
    if (!game || !g_api || !ApiRd(game + 0x346BF98u, &factory, 8) || factory < 0x10000 ||
        !ApiRd(game + 0x348456Cu, &invalid, 4) ||
        !ApiRd(game + 0x3326468u, &players, 8) || players < 0x10000 ||
        !ApiRd(players + 0x84u, &count, 4) || !count || count > 4) return false;
    const CdEmLayout layout = cd_em_resolve_hf(game, g_api->read);
    const auto base = cd_em_records_base(factory, layout.records_offset);
    if (!base || !layout.capacity || layout.bounded_capacity != layout.capacity ||
        !ApiRd(base, actors, layout.capacity * sizeof *actors)) return false;

    HeavyMotionView view;
    const auto* motion = view.Open(game, false) ? &view : nullptr;

    HeavyPlayers living{};
    if (!HeavyReadPlayers(game, factory, players, invalid, layout.capacity, actors, motion, living)) return false;
    for (unsigned i = 0; i < living.count; ++i)
        if (!scene.Add(HeavyProtection::player, living.pos[i], 3.0f)) return false;

    float p[3];
    for (uint32_t i = 0; i < layout.capacity; ++i) {
        const auto& a = actors[i];
        if (!a.type || !a.id || a.id == invalid || a.id == UINT32_MAX) continue;
        HeavyProtection::Kind kind;
        float radius;
        if (const auto* post = steer::sentry_of(a.type)) {
            if (post->skip) continue;
            kind = HeavyProtection::equipment;
            radius = post->radius + 1.5f;
        } else if (HeavyVehicle(a.type)) {
            kind = HeavyProtection::vehicle;
            radius = 6;
        } else if (posts_only) {
            continue;
        } else if (HeavyObjective(a.type)) {
            kind = HeavyProtection::objective;
            radius = 3;
        } else if (HeavyIsSeafSoldierResource(a.type)) {
            if (HeavyRiding(game, a.id) == 1) continue;
            kind = HeavyProtection::soldier;
            radius = 2;
        } else if (steer::is_civilian(a.type)) {
            kind = HeavyProtection::civilian;
            radius = 2;
        } else continue;
        if (!HeavyPosition(game, motion, a, p)) {
            // Retired slots can briefly retain a resource after losing both
            // motion and pose. Only a confirmed removal can excuse that row.
            uint32_t live;
            if (HeavyIndex(factory + 0xF1AEB0, a.id, live) == 0) continue;
            return false;
        }
        if (!scene.Add(kind, p, radius)) return false;
    }
    return epoch == g_wave_epoch && revision == InterlockedCompareExchange(&g_protection_revision, 0, 0);
}

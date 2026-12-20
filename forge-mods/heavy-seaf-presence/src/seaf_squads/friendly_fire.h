#pragma once

// The native hit and pellet callbacks may run outside the director tick.
// Publish only a bounded world view and positions. Resolve each full ID from
// the current maps at the hit, including the weapon's current wielder.
enum class HeavySide { unknown, hostile, player, equipment, transport, trooper, walker, air };

static HeavySide HeavySideOf(uint64_t type)
{
    if (type == steer::avatar_type) return HeavySide::player;
    if (CaSeafResource(type)) return HeavySide::trooper;
    if (HeavyIsShootableSeafLaatResource(type)) return HeavySide::transport;
    if (type == HF_ENTITY_PELICAN_TURRET) return HeavySide::air;
    if (type == HF_ENTITY_EXO49_EMANCIPATOR_EXOSUIT) return HeavySide::walker;
    if (HeavyVehicle(type) || steer::sentry_of(type) || type == HF_ENTITY_SH32_SHIELD_GENERATOR_PACK)
        return HeavySide::equipment;
    return HeavyIsKnownEnemyResource(type) ? HeavySide::hostile : HeavySide::unknown;
}

struct HeavyDamageWorld {
    uintptr_t game, factory;
    CdEmLayout layout;
    uint32_t invalid;
    LONG revision;
    bool forgive;

    bool Current() const {
        uintptr_t em;
        return game && factory && ApiRd(game + 0x346BF98, &em, 8) && em == factory;
    }

    HeavySide Actor(uint32_t key, bool network, bool weapon = false) const {
        if (key == UINT32_MAX || (network ? key == 0x7FFF : (!key || key == invalid))) return HeavySide::unknown;
        uint32_t index;
        if (HeavyIndex(factory + (network ? 0xF22EC8 : 0xF1AEB0), key, index) != 1 ||
            index >= layout.bounded_capacity) return HeavySide::unknown;
        HeavyActor a;
        const uintptr_t slot = cd_em_record_at(factory, layout.records_offset, index);
        if (!slot || !ApiRd(slot, &a, sizeof a) || (network ? a.network : a.id) != key ||
            !a.type || !a.id || a.id == invalid || a.id == UINT32_MAX) return HeavySide::unknown;
        // A network slot alone can outlive its entity during recycling.
        uint32_t reverse;
        if (network && (HeavyIndex(factory + 0xF1AEB0, a.id, reverse) != 1 || reverse != index))
            return HeavySide::unknown;
        const HeavySide direct = HeavySideOf(a.type);
        if (!weapon || direct != HeavySide::unknown) return direct;
        uintptr_t wieldable, owners;
        uint32_t wi, owner;
        if (ApiRd(game + 0x3326730, &wieldable, 8) && wieldable >= 0x10000 &&
            HeavyIndex(wieldable + 0x18, a.id, wi) == 1 && wi < 65536 &&
            ApiRd(wieldable + offsetof(HfWieldableManager, wielders), &owners, 8) && owners >= 0x10000 &&
            ApiRd(owners + wi*4, &owner, 4) && owner && owner != a.id)
            return Actor(owner, false);
        return HeavySide::unknown;
    }

    bool PlayerCredit(uint64_t peer) const {
        uintptr_t players;
        uint32_t count;
        if (!peer || peer == UINT64_MAX || !ApiRd(game + 0x3326468, &players, 8) || players < 0x10000 ||
            !ApiRd(players + 0x84, &count, 4) || !count || count > 4) return false;
        for (unsigned i = 0; i < 4; ++i) {
            uint64_t id;
            if (ApiRd(players + 0x2C8 + i*0x38, &id, 8) && id == peer) return true;
        }
        return false;
    }

    bool Prevent(const HfDamageEvent& hit) const {
        using Side = HeavySide;
        // Leave scripts, flat damage, drowning and bleed-out alone.
        if (hit.kind > 6 || !Current()) return false;
        const Side target = Actor(hit.target, false);
        if (target == Side::hostile || target == Side::unknown || target == Side::air) return false;
        const Side dealer = Actor(hit.dealer, true, true);
        const Side owner = hit.owner == hit.dealer ? dealer : Actor(hit.owner, true, true);
        if (dealer == Side::hostile || owner == Side::hostile) return false;
        auto from = [&](Side which) { return dealer == which || owner == which; };
        if (target == Side::trooper || target == Side::transport)
            return forgive && (from(Side::player) || from(Side::equipment) || from(Side::walker) ||
                               PlayerCredit(hit.creditor));
        // A called-in trooper or shuttle can retain the thrower's network
        // owner. Its actual gun is still friendly. Direct player hits pass.
        if (dealer == Side::player) return false;
        if (from(Side::trooper) || from(Side::transport) || from(Side::air)) return true;
        // An occupied EXO-49 is also the AT-TE model. Only zero-credit,
        // non-player support fire has the autonomous walker's exemption.
        return from(Side::walker) && owner != Side::player && !hit.creditor;
    }
};

static SRWLOCK g_friendly_lock = SRWLOCK_INIT;
static HeavyDamageWorld g_damage_world;
static HeavyProtection g_gun_scene;
static bool g_gun_scene_valid;
static HfFn_ProduceDamage g_produce_damage;
static HfFn_RealizePellet g_realize_pellet;
static bool g_damage_pre_ready;
static volatile LONG g_hits_stopped, g_queued_stopped, g_pellets_stopped;

static HeavyDamageWorld HeavyCurrentWorld()
{
    AcquireSRWLockShared(&g_friendly_lock);
    HeavyDamageWorld world = g_damage_world;
    ReleaseSRWLockShared(&g_friendly_lock);
    return world;
}

// Do not create a new source of fire if the engine refused a damage hook
// or the published entity maps belong to a different mission.
static bool HeavyFireProtectionReady(uintptr_t game, uintptr_t factory)
{
    const auto world = HeavyCurrentWorld();
    return g_damage_pre_ready && g_produce_damage && world.game == game &&
        world.factory == factory && world.Current() &&
        world.revision == InterlockedCompareExchange(&g_protection_revision, 0, 0);
}

// 25480438 ProduceDamage +0x129DD30. Do not queue the hit or its statuses.
// Leave the caller's DamageValues, creditor, stats and kill accounting intact.
static void HeavyProduceDamage(uint64_t unused, float* values, void* hit, uint32_t key)
{
    const auto world = HeavyCurrentWorld();
    uint8_t data[0x118];
    if (world.game && ApiRd((uintptr_t)hit, data, sizeof data)) {
        HfDamageEvent d{};
        memcpy(&d.kind, data, 4);
        memcpy(&d.target, data + 0x20, 4);
        memcpy(&d.dealer, data + 0x84, 4);
        memcpy(&d.owner, data + 0x104, 4);
        memcpy(&d.creditor, data + 0x110, 8);
        if (world.Prevent(d)) {
            InterlockedIncrement(&g_hits_stopped);
            return;
        }
    }
    g_produce_damage(unused, values, hit, key);
}

// The consuming machine also sees damage already queued or sent by a peer.
static void HeavyDamagePre(HfMod*, HfDamagePreEvent* event, void*)
{
    if (!event || event->damage.info.kind != HF_ON_DAMAGE_PRE ||
        event->damage.info.size < sizeof *event || event->cancel ||
        !HeavyCurrentWorld().Prevent(event->damage)) return;
    event->damage.amount = 0;
    event->cancel = 1;
    InterlockedIncrement(&g_queued_stopped);
}

// 25480438 RealizePellet +0x615940. Use the actual muzzle even if the AI
// swings its barrel after steering, or the player has disabled steering.
static void HeavyRealizePellet(void* manager, uint32_t index, uint32_t type, const uint8_t* transform,
                               uint32_t owner, float s6, uint32_t s7, uint8_t s8,
                               float s9, float s10, float s11, uint8_t s12)
{
    const auto world = HeavyCurrentWorld();
    const auto shooter = world.Current() ? world.Actor(owner, false, true) : HeavySide::unknown;
    // Pelican-1 shares the air turret. LAAT bursts already check the lane at dispatch.
    if (shooter == HeavySide::trooper || shooter == HeavySide::transport) {
        float from[3], dir[3];
        double unit[3];
        bool clear = false;
        if (transform && ApiRd((uintptr_t)transform + 0x30, from, 12) && Finite3(from) &&
            ApiRd((uintptr_t)transform + 0x10, dir, 12) && Finite3(dir) &&
            steer::unit3(dir[0], dir[1], dir[2], unit)) {
            for (int i = 0; i < 3; ++i) dir[i] = (float)unit[i];
            AcquireSRWLockShared(&g_friendly_lock);
            clear = g_gun_scene_valid && g_damage_world.factory == world.factory &&
                    HeavyLaneClear(from, dir, g_gun_scene) &&
                    g_damage_world.revision == InterlockedCompareExchange(&g_protection_revision, 0, 0);
            ReleaseSRWLockShared(&g_friendly_lock);
        }
        if (!clear) {
            InterlockedIncrement(&g_pellets_stopped);
            return;
        }
    }
    g_realize_pellet(manager, index, type, transform, owner, s6, s7, s8, s9, s10, s11, s12);
}

struct HeavyShieldEdit {
    uint64_t resource;
    HfField field;
    float stock, desired;
    bool owned = false;
};

// D12 stats-values.tsv, ShieldComponentData records 12 and 10. Preserve
// normal enemy damage. Only touch exact stock fields, never shared records.
static HeavyShieldEdit g_shield_edits[] = {
    {HF_ENTITY_FX12_SHIELD_GENERATOR_RELAY, HF_FIELD(Shield, durability), 4000, 12000},
    {HF_ENTITY_FX12_SHIELD_GENERATOR_RELAY, HF_FIELD(Shield, recharge_rate), 400, 800},
    {HF_ENTITY_FX12_SHIELD_GENERATOR_RELAY, HF_FIELD(Shield, broken_recharge_delay), 45, 12},
    {HF_ENTITY_SH32_SHIELD_GENERATOR_PACK, HF_FIELD(Shield, durability), 150, 300},
    {HF_ENTITY_SH32_SHIELD_GENERATOR_PACK, HF_FIELD(Shield, recharge_rate), 150, 300},
    {HF_ENTITY_SH32_SHIELD_GENERATOR_PACK, HF_FIELD(Shield, broken_recharge_delay), 12, 8}
};

static void HeavyShieldStats(bool enable)
{
    if (!g_api || !g_api->get_live || !g_api->set_live) return;
    for (auto& edit : g_shield_edits) {
        if (!enable && !edit.owned) continue;
        HfLiveValue v{};
        if (!g_api->get_live(g_mod, edit.resource, &edit.field, &v) || v.now.type != HF_TYPE_F32) continue;
        if (edit.owned) {
            if (v.now.number != edit.desired) edit.owned = false;
            else if (!enable && g_api->set_live(g_mod, edit.resource, &edit.field, nullptr, 0)) edit.owned = false;
            continue;
        }
        if (!enable || v.mod || v.base.type != HF_TYPE_F32 ||
            v.base.number != edit.stock || v.now.number != edit.stock) continue;
        HfValue next = HF_F32(edit.desired);
        const int applied = g_api->set_live(g_mod, edit.resource, &edit.field, &next, 0);
        if (!applied) continue;
        edit.owned = true;
        const bool confirmed = g_api->get_live(g_mod, edit.resource, &edit.field, &v) &&
            v.now.type == HF_TYPE_F32 && v.now.number == edit.desired;
        Log("SEAF_SHIELD: resource=%016llx offset=%u value=%.0f applies=%d readback=%d",
            (unsigned long long)edit.resource, (unsigned)edit.field.offset, edit.desired, applied, confirmed);
        if (!confirmed && g_api->set_live(g_mod, edit.resource, &edit.field, nullptr, 0)) edit.owned = false;
    }
}

static bool g_friendly_enabled;
static void HeavyInstallProtection(const char* build)
{
    if (!build || strcmp(build, "25480438") || g_api->version < 20 ||
        g_api->size < offsetof(HfApi, hook_function) + sizeof g_api->hook_function) return;
    g_damage_pre_ready = g_api->subscribe && hf_on_damage_pre(g_mod, HeavyDamagePre, nullptr, 10) == 0;
    const bool hit = g_api->hook_function &&
        hf_hook_ProduceDamage(g_mod, HeavyProduceDamage, &g_produce_damage, 10) == 0;
    const bool pellet = g_api->hook_function &&
        hf_hook_RealizePellet(g_mod, HeavyRealizePellet, &g_realize_pellet, 10) == 0;
    g_friendly_enabled = true;
    Log("SEAF_PROTECTION: build=25480438 ProduceDamage=%d damage_pre=%d RealizePellet=%d",
        hit, g_damage_pre_ready, pellet);
}

static void HeavyProtectionEnd()
{
    AcquireSRWLockExclusive(&g_friendly_lock);
    g_damage_world = {};
    g_gun_scene_valid = false;
    ReleaseSRWLockExclusive(&g_friendly_lock);
    HeavyShieldStats(false);
}

static void HeavyProtectionTick(bool mission, bool host, float dt)
{
    if (!g_friendly_enabled) return;
    static float refresh, stats, report;
    static bool last_host;
    auto old = HeavyCurrentWorld();
    if (!mission) {
        if (old.game) HeavyProtectionEnd();
        else HeavyShieldStats(false);
        return;
    }
    const float elapsed = dt > 0 && dt < 2 ? dt : .016f;
    stats -= elapsed;
    report -= elapsed;
    refresh -= elapsed;
    const LONG revision = InterlockedCompareExchange(&g_protection_revision, 0, 0);
    if (refresh > 0 && host == last_host && old.game && old.revision == revision) return;
    refresh = .10f;
    const uint64_t epoch = g_wave_epoch;
    const uintptr_t game = g_api->module_base("game.dll", nullptr);
    HeavyDamageWorld world{};
    HeavyProtection scene;
    bool valid = false;
    if (game && ApiRd(game + 0x346BF98, &world.factory, 8) && world.factory >= 0x10000 &&
        ApiRd(game + 0x348456C, &world.invalid, 4)) {
        world.game = game;
        world.revision = revision;
        world.layout = cd_em_resolve_hf(game, g_api->read);
        world.forgive = host && OptionsForgiveness(cd_read_live_mission_difficulty(g_api->read, game));
        valid = HeavyCollectProtection(game, scene, true);
    }
    if (epoch != g_wave_epoch) return;
    AcquireSRWLockExclusive(&g_friendly_lock);
    g_damage_world = world;
    g_gun_scene_valid = valid;
    if (valid) {
        g_gun_scene.count = scene.count;
        memcpy(g_gun_scene.bodies, scene.bodies, scene.count * sizeof scene.bodies[0]);
    }
    ReleaseSRWLockExclusive(&g_friendly_lock);
    if (stats <= 0 || !old.game || host != last_host || old.forgive != world.forgive ||
        old.revision != revision) {
        stats = 1;
        last_host = host;
        HeavyShieldStats(world.forgive);
    }
    if (report <= 0 || (world.game && !old.game)) {
        report = 30;
        Log("SEAF_PROTECTION: hit_hook=%d pre=%d pellet_hook=%d forgiveness=%d scene=%d hits=%ld queued=%ld pellets=%ld",
            g_produce_damage != nullptr, g_damage_pre_ready, g_realize_pellet != nullptr, world.forgive, valid,
            InterlockedExchange(&g_hits_stopped, 0), InterlockedExchange(&g_queued_stopped, 0),
            InterlockedExchange(&g_pellets_stopped, 0));
    }
}

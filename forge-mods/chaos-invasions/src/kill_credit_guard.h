/* Defense-in-depth kill-credit & friendly-fire Traitor guard (SDK 20).
 *
 * Strips false local-player `creditor` attribution at both ConsumeDamageEvent
 * (before ApplyDamage / status buildup / friendly-fire SEAF Traitor counting)
 * and KillDispatch (before HF_ON_KILL / mission kill stats) when damage or death
 * originates from:
 *   1. NPC SEAF soldiers or their child weapons (including autonomous friendly
 *      air/orbital payloads emitted from SEAF actors), unless wielded by a player;
 *   2. Enemy actors, enemy weapons, or entities carrying HF_TAG_NO_KILL_CREDIT;
 *   3. Chaos's unoccupied autonomous AT-TE support walker (preserving credit
 *      whenever a player boards or stands within boarding range, or calls in
 *      their own walker);
 *   4. Unattributed status/bleed-out ticks (dealer == 0 / 0x7FFF / UINT32_MAX,
 *      kind == 2) on victims with no recent player-attributed damage or player
 *      fire/gas hazard deployment.
 *
 * Preserves 100% of legitimate player primary/secondary/support/scavenged weapon
 * kills, melee, grenades, player sentries/Guard Dogs, player Eagles/Orbitals,
 * player fire/gas/bleed DoT kills, and player-piloted vehicles. */
#ifndef CD_KILL_CREDIT_GUARD_H
#define CD_KILL_CREDIT_GUARD_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "hellforge_mod.h"
#include "hellforge_components.h"
#include "hellforge_content.h"
#include "autonomous_emitters.h"

#define CD_KC_SPAWN_SLOTS   4096u
#define CD_KC_SPAWN_PROBES  4u
#define CD_KC_DAMAGE_SLOTS  256u
#define CD_KC_PLAYER_HIT_WINDOW_S    60.0
#define CD_KC_PLAYER_HAZARD_WINDOW_S 25.0

typedef struct CdKcSpawnEntry {
    uint32_t entity;
    uint32_t seq;
    uint64_t resource;
    uint8_t player_wielded;
    uint8_t npc_or_enemy;
} CdKcSpawnEntry;

typedef struct CdKcDamageEntry {
    uint32_t target;
    double age;
} CdKcDamageEntry;

typedef struct CdKillCreditGuard {
    CdKcSpawnEntry spawns[CD_KC_SPAWN_SLOTS];
    CdKcDamageEntry player_hits[CD_KC_DAMAGE_SLOTS];
    double last_player_hazard_age;
    uint32_t spawn_seq;
    uint32_t hit_cursor;
    uint32_t stripped_damage;
    uint32_t stripped_kills;
    uint32_t preserved_kills;
} CdKillCreditGuard;

typedef int (*CdKcEnemyResourceFn)(uint64_t resource);

static inline void CdKcReset(CdKillCreditGuard* g)
{
    if (!g) return;
    memset(g, 0, sizeof *g);
    g->last_player_hazard_age = -1000.0;
}

static inline int CdKcRead(const HfApi* api, uintptr_t at, void* out, size_t size)
{
    return api && api->read && at >= 0x10000u && api->read(at, out, size) == 0;
}

static inline int CdKcHashQuery(const HfApi* api, uintptr_t at, uint32_t entity, uint32_t* index)
{
    uint8_t h[20];
    uint64_t buckets = 0;
    uint32_t cap = 0, empty = 0, mult = 0;
    if (!CdKcRead(api, at, h, sizeof h)) return -1;
    memcpy(&buckets, h, 8);
    memcpy(&cap, h + 8, 4);
    memcpy(&empty, h + 12, 4);
    memcpy(&mult, h + 16, 4);
    if (buckets < 0x10000u || !cap || cap > 1048576u) return -1;
    uint32_t start = entity * mult, limit = cap < 128u ? cap : 128u;
    for (uint32_t n = 0; n < limit; ++n) {
        uint32_t pair[2];
        if (!CdKcRead(api, (uintptr_t)buckets + (uintptr_t)((start + n) % cap) * 8u, pair, 8)) return -1;
        if (pair[0] == entity) {
            if (pair[1] == UINT32_MAX) return -1;
            *index = pair[1];
            return 1;
        }
        if (pair[0] == empty) return 0;
    }
    return -1;
}

static inline int CdKcMissionAuthority(const HfApi* api, HfMod* mod)
{
    if (!api || !mod || !api->game_state || !api->session) return 0;
    if (api->game_state(mod) != HF_STATE_MISSION) return 0;
    HfSession s;
    memset(&s, 0, sizeof s);
    s.role = UINT32_MAX;
    api->session(mod, &s);
    return s.role == HF_SESSION_SOLO || s.role == HF_SESSION_HOST;
}

static inline CdKcSpawnEntry* CdKcFindSpawn(CdKillCreditGuard* g, uint32_t entity)
{
    if (!g || !entity || entity == UINT32_MAX || entity == 0x7FFFu) return NULL;
    uint32_t base = (entity * 2654435761u) & (CD_KC_SPAWN_SLOTS - 1u);
    for (uint32_t p = 0; p < CD_KC_SPAWN_PROBES; ++p) {
        CdKcSpawnEntry* e = &g->spawns[(base + p) & (CD_KC_SPAWN_SLOTS - 1u)];
        if (e->entity == entity) return e;
    }
    return NULL;
}

static inline CdKcSpawnEntry* CdKcUpsertSpawn(CdKillCreditGuard* g, uint32_t entity, uint64_t resource)
{
    if (!g || !entity || entity == UINT32_MAX || entity == 0x7FFFu) return NULL;
    CdKcSpawnEntry* existing = CdKcFindSpawn(g, entity);
    if (existing) {
        if (resource && existing->resource && resource != existing->resource) {
            /* A different known resource is a replacement. Its predecessor's
             * wielder and hit history cannot identify the new actor. */
            existing->player_wielded = 0u;
            existing->npc_or_enemy = 0u;
            for (unsigned i = 0; i < CD_KC_DAMAGE_SLOTS; ++i) {
                if (g->player_hits[i].target == entity) {
                    g->player_hits[i].target = 0u;
                    break;
                }
            }
        }
        if (resource) existing->resource = resource;
        existing->seq = ++g->spawn_seq;
        return existing;
    }
    uint32_t base = (entity * 2654435761u) & (CD_KC_SPAWN_SLOTS - 1u);
    CdKcSpawnEntry* victim = &g->spawns[base];
    for (uint32_t p = 0; p < CD_KC_SPAWN_PROBES; ++p) {
        CdKcSpawnEntry* cand = &g->spawns[(base + p) & (CD_KC_SPAWN_SLOTS - 1u)];
        if (!cand->entity) {
            victim = cand;
            break;
        }
        if (cand->seq < victim->seq) victim = cand;
    }
    memset(victim, 0, sizeof *victim);
    victim->entity = entity;
    victim->resource = resource;
    victim->seq = ++g->spawn_seq;
    return victim;
}

static inline uint64_t CdKcResolveResource(CdKillCreditGuard* g, const HfApi* api, HfMod* mod, uint32_t entity)
{
    if (!entity || entity == UINT32_MAX || entity == 0x7FFFu) return 0ULL;
    CdKcSpawnEntry* tracked = CdKcFindSpawn(g, entity);
    if (tracked && tracked->resource) return tracked->resource;
    if (!api || !mod || !api->global) return 0ULL;
    HfHealthManager* hm = hf_global_HealthManager(mod);
    uint32_t hi = 0, hcount = 0, named = 0;
    uintptr_t descriptors = 0, descriptor = 0;
    uint8_t d[16];
    uint64_t resource = 0ULL;
    if (!hm || CdKcHashQuery(api, (uintptr_t)hm + 0x1030u, entity, &hi) != 1 ||
        !CdKcRead(api, (uintptr_t)hm + offsetof(HfHealthManager, count), &hcount, 4) ||
        hi >= hcount || hcount > 1048576u ||
        !CdKcRead(api, (uintptr_t)hm + offsetof(HfHealthManager, descriptors), &descriptors, 8) ||
        !CdKcRead(api, descriptors + (uintptr_t)hi * 8u, &descriptor, 8) ||
        !CdKcRead(api, descriptor, d, sizeof d)) {
        return 0ULL;
    }
    memcpy(&resource, d, 8);
    memcpy(&named, d + 8, 4);
    if (named != entity) return 0ULL;
    if (tracked && resource) tracked->resource = resource;
    return resource;
}

static inline int CdKcIsPlayerEntity(const HfApi* api, HfMod* mod, uint32_t entity, uint64_t resource)
{
    if (!entity || entity == UINT32_MAX || entity == 0x7FFFu) return 0;
    if (resource == 0x4D1C334D294DFA97ULL) return 1;
    if (!api || !mod || !api->global) return 0;
    HfPlayerManager* players = hf_global_PlayerManager(mod);
    uint32_t count = 0;
    if (!players || !CdKcRead(api, (uintptr_t)players + offsetof(HfPlayerManager, count), &count, 4) ||
        !count || count > 4u) {
        return 0;
    }
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t net = 0x7FFFu;
        if (api->entity_of_network &&
            CdKcRead(api, (uintptr_t)players + 0x3A8u + 0x20u * i, &net, 4) &&
            net != 0x7FFFu) {
            uint32_t avatar = api->entity_of_network(mod, net);
            if (avatar == entity) return 1;
        }
        uintptr_t slot_ptr = 0;
        uint32_t player_ent = 0;
        if (CdKcRead(api, (uintptr_t)players + 0xE8u + 8u * i, &slot_ptr, 8) &&
            slot_ptr >= 0x10000u &&
            CdKcRead(api, slot_ptr + 8u, &player_ent, 4) &&
            player_ent == entity) {
            return 1;
        }
    }
    return 0;
}

static inline int CdKcResolveWielder(const HfApi* api, HfMod* mod, uint32_t entity, uint32_t* out_wielder)
{
    *out_wielder = 0u;
    if (!api || !mod || !api->global || !entity || entity == UINT32_MAX || entity == 0x7FFFu) return 0;
    HfWieldableManager* wm = hf_global_WieldableManager(mod);
    uint32_t wi = 0, wielder = 0;
    uintptr_t wielders = 0;
    if (!wm) return 0;
    int q = CdKcHashQuery(api, (uintptr_t)wm + 0x18u, entity, &wi);
    if (q != 1 || wi >= 1048576u) return 0;
    if (!CdKcRead(api, (uintptr_t)wm + offsetof(HfWieldableManager, wielders), &wielders, 8) ||
        !CdKcRead(api, wielders + (uintptr_t)wi * 4u, &wielder, 4)) {
        return 0;
    }
    if (wielder == UINT32_MAX || wielder == 0x7FFFu) wielder = 0u;
    *out_wielder = wielder;
    return 1;
}

static inline int CdKcHasEnemyOrNoCredit(const HfApi* api, HfMod* mod, uint32_t entity,
                                         uint64_t resource, CdKcEnemyResourceFn is_enemy_res)
{
    if (resource && is_enemy_res && is_enemy_res(resource)) return 1;
    if (!api || !mod || !api->global || !entity || entity == UINT32_MAX || entity == 0x7FFFu) return 0;
    HfFactionManager* fm = hf_global_FactionManager(mod);
    if (fm) {
        uint32_t fi = 0, mask = 0;
        uintptr_t masks = 0;
        if (CdKcHashQuery(api, (uintptr_t)fm + 0x12050u, entity, &fi) == 1 &&
            fi < 1048576u &&
            CdKcRead(api, (uintptr_t)fm + offsetof(HfFactionManager, masks), &masks, 8) &&
            CdKcRead(api, masks + (uintptr_t)fi * 4u, &mask, 4)) {
            if ((mask & 0xEu) != 0u && (mask & 1u) == 0u) return 1;
        }
    }
    HfTagManager* tm = hf_global_TagManager(mod);
    if (tm) {
        uint32_t ti = 0;
        uintptr_t tags = 0;
        uint64_t tag = 0;
        if (CdKcHashQuery(api, (uintptr_t)tm + 0x18u, entity, &ti) == 1 &&
            ti < 1048576u &&
            CdKcRead(api, (uintptr_t)tm + offsetof(HfTagManager, tags), &tags, 8) &&
            CdKcRead(api, tags + (uintptr_t)ti * 8u, &tag, 8)) {
            if ((tag & HF_TAG_NO_KILL_CREDIT) != 0u) return 1;
        }
    }
    return 0;
}

/* +1 = player/player-wielded; -1 = NPC SEAF / enemy / NO_KILL_CREDIT / unoccupied auto AT-TE; 0 = neutral (player sentry/stratagem/grenade) */
static inline int CdKcClassifyEntity(CdKillCreditGuard* g, const HfApi* api, HfMod* mod,
                                     uint32_t entity, uint32_t unoccupied_atte,
                                     CdKcEnemyResourceFn is_enemy_res)
{
    if (!entity || entity == UINT32_MAX || entity == 0x7FFFu) return 0;
    uint64_t res = CdKcResolveResource(g, api, mod, entity);
    if (CdKcIsPlayerEntity(api, mod, entity, res)) return 1;

    uint32_t wielder = 0u;
    int is_wieldable = CdKcResolveWielder(api, mod, entity, &wielder);
    uint64_t wielder_res = (wielder && wielder != entity) ? CdKcResolveResource(g, api, mod, wielder) : res;

    if (wielder && wielder != entity && CdKcIsPlayerEntity(api, mod, wielder, wielder_res)) {
        CdKcSpawnEntry* entry = CdKcUpsertSpawn(g, entity, res);
        if (entry) {
            entry->player_wielded = 1u;
            entry->npc_or_enemy = 0u;
        }
        return 1;
    }

    if (unoccupied_atte && (entity == unoccupied_atte || wielder == unoccupied_atte)) {
        return -1;
    }

    int root_npc = CaSeafResource(res) || CdKcHasEnemyOrNoCredit(api, mod, entity, res, is_enemy_res);
    int wielder_npc = (wielder && wielder != entity) &&
                      (CaSeafResource(wielder_res) || CdKcHasEnemyOrNoCredit(api, mod, wielder, wielder_res, is_enemy_res));
    if (root_npc || wielder_npc) {
        CdKcSpawnEntry* entry = CdKcUpsertSpawn(g, entity, res);
        if (entry) {
            entry->npc_or_enemy = 1u;
            entry->player_wielded = 0u;
        }
        return -1;
    }

    CdKcSpawnEntry* entry = CdKcFindSpawn(g, entity);
    if (entry) {
        if (entry->player_wielded && !entry->npc_or_enemy) return 1;
        if (entry->npc_or_enemy) return -1;
    }
    (void)is_wieldable;
    return 0;
}

static inline void CdKcOnSpawn(CdKillCreditGuard* g, const HfApi* api, HfMod* mod,
                               uint32_t entity, uint64_t resource, CdKcEnemyResourceFn is_enemy_res)
{
    if (!g || !entity || entity == UINT32_MAX || entity == 0x7FFFu) return;
    CdKcSpawnEntry* entry = CdKcUpsertSpawn(g, entity, resource);
    if (!entry) return;
    (void)CdKcClassifyEntity(g, api, mod, entity, 0u, is_enemy_res);
}

static inline void CdKcRecordPlayerHit(CdKillCreditGuard* g, uint32_t target, double now_age)
{
    if (!g || !target || target == UINT32_MAX || target == 0x7FFFu) return;
    for (unsigned i = 0; i < CD_KC_DAMAGE_SLOTS; ++i) {
        if (g->player_hits[i].target == target) {
            g->player_hits[i].age = now_age;
            return;
        }
    }
    CdKcDamageEntry* slot = &g->player_hits[g->hit_cursor++ & (CD_KC_DAMAGE_SLOTS - 1u)];
    slot->target = target;
    slot->age = now_age;
}

static inline int CdKcTargetPlayerDamaged(const CdKillCreditGuard* g, uint32_t target, double now_age)
{
    if (!g || !target || target == UINT32_MAX || target == 0x7FFFu) return 0;
    for (unsigned i = 0; i < CD_KC_DAMAGE_SLOTS; ++i) {
        if (g->player_hits[i].target == target &&
            now_age >= g->player_hits[i].age &&
            (now_age - g->player_hits[i].age) <= CD_KC_PLAYER_HIT_WINDOW_S) {
            return 1;
        }
    }
    return 0;
}

static inline void CdKcObserveExplosion(CdKillCreditGuard* g, const HfApi* api, HfMod* mod,
                                        uint32_t source, uint32_t owner, uint64_t creditor,
                                        uint32_t unoccupied_atte, double now_age,
                                        CdKcEnemyResourceFn is_enemy_res)
{
    if (!g || creditor == 0ULL || !CdKcMissionAuthority(api, mod)) return;
    int s_cls = source ? CdKcClassifyEntity(g, api, mod, source, unoccupied_atte, is_enemy_res) : 0;
    int o_cls = (owner && owner != source) ? CdKcClassifyEntity(g, api, mod, owner, unoccupied_atte, is_enemy_res) : 0;
    if (s_cls == -1 || o_cls == -1) return;
    g->last_player_hazard_age = now_age;
}

static inline int CdKcShouldStripDamage(CdKillCreditGuard* g, const HfApi* api, HfMod* mod,
                                        uint32_t target, uint32_t kind, uint32_t element,
                                        uint32_t dealer_eid, uint32_t owner_eid, uint64_t creditor,
                                        uint32_t unoccupied_atte, double now_age,
                                        CdKcEnemyResourceFn is_enemy_res)
{
    if (!g || creditor == 0ULL || !CdKcMissionAuthority(api, mod)) return 0;
    uint32_t d = (dealer_eid == UINT32_MAX || dealer_eid == 0x7FFFu) ? 0u : dealer_eid;
    uint32_t o = (owner_eid == UINT32_MAX || owner_eid == 0x7FFFu) ? 0u : owner_eid;
    uint64_t target_res = CdKcResolveResource(g, api, mod, target);
    if (CdKcIsPlayerEntity(api, mod, target, target_res)) return 0;

    int d_cls = d ? CdKcClassifyEntity(g, api, mod, d, unoccupied_atte, is_enemy_res) : 0;
    int o_cls = (o && o != d) ? CdKcClassifyEntity(g, api, mod, o, unoccupied_atte, is_enemy_res) : 0;

    if (d_cls == 1 || o_cls == 1) {
        CdKcRecordPlayerHit(g, target, now_age);
        if (kind == 4u || element == 1u || element == 5u) g->last_player_hazard_age = now_age;
        return 0;
    }
    if (d_cls == -1 || o_cls == -1) {
        ++g->stripped_damage;
        return 1;
    }
    if (!d && !o && kind == 2u) {
        int hazard_ok = (element == 1u || element == 5u) &&
                        now_age >= g->last_player_hazard_age &&
                        (now_age - g->last_player_hazard_age) <= CD_KC_PLAYER_HAZARD_WINDOW_S;
        /* A recent hazard may establish credit. An actorless tick supported
         * only by earlier damage cannot restart that damage's 60 s window. */
        if (hazard_ok) {
            CdKcRecordPlayerHit(g, target, now_age);
            return 0;
        }
        if (CdKcTargetPlayerDamaged(g, target, now_age)) return 0;
        ++g->stripped_damage;
        return 1;
    }
    CdKcRecordPlayerHit(g, target, now_age);
    if (kind == 4u || element == 1u || element == 5u) g->last_player_hazard_age = now_age;
    return 0;
}

static inline int CdKcShouldStripKill(CdKillCreditGuard* g, const HfApi* api, HfMod* mod,
                                      uint32_t victim, uint32_t dealer_eid, uint32_t kind,
                                      uint32_t element, uint64_t creditor,
                                      uint32_t unoccupied_atte, double now_age,
                                      CdKcEnemyResourceFn is_enemy_res)
{
    if (!g || creditor == 0ULL || !CdKcMissionAuthority(api, mod)) return 0;
    uint32_t d = (dealer_eid == UINT32_MAX || dealer_eid == 0x7FFFu) ? 0u : dealer_eid;
    uint64_t victim_res = CdKcResolveResource(g, api, mod, victim);
    if (CdKcIsPlayerEntity(api, mod, victim, victim_res)) return 0;

    int d_cls = d ? CdKcClassifyEntity(g, api, mod, d, unoccupied_atte, is_enemy_res) : 0;
    if (d_cls == 1) {
        ++g->preserved_kills;
        return 0;
    }
    if (d_cls == -1) {
        ++g->stripped_kills;
        return 1;
    }
    if (!d) {
        int hazard_ok = (kind == 2u && (element == 1u || element == 5u)) &&
                        now_age >= g->last_player_hazard_age &&
                        (now_age - g->last_player_hazard_age) <= CD_KC_PLAYER_HAZARD_WINDOW_S;
        if (CdKcTargetPlayerDamaged(g, victim, now_age) || hazard_ok) {
            ++g->preserved_kills;
            return 0;
        }
        ++g->stripped_kills;
        return 1;
    }
    ++g->preserved_kills;
    return 0;
}

#endif /* CD_KILL_CREDIT_GUARD_H */

/* Where game build 25480438 keeps what the SEAF steering reads. Every game.dll global below except `spotted` is
 * also named by the HellForge SDK for this build (hellforge_globals.h); tools/verify_steer_layout.py checks this file
 * against the SDK headers and the game files' PE stamps. The record fields follow Smarter SEAF 1.1.0's built-in layout
 * for the same build and the layouts this mod already uses (seaf_squads/engine.h). */
#pragma once
#include <stdint.h>
namespace steer { namespace layout {

/* game.dll: each a pointer to the object (RVA; SDK name) */
constexpr uint32_t game_mode   = 0x33266A0; /* GameMode: +8 mode, +64 mission */
constexpr uint32_t players     = 0x3326468; /* PlayerManager: +132 count, +936 + 32 i a Helldiver's network id (0x7FFF: empty), i 0..3 */
constexpr uint32_t entities    = 0x346BF98; /* the entity manager: network id map, entity rows */
constexpr uint32_t targeting   = 0x3326D30; /* WeaponTargeting: every AI agent */
constexpr uint32_t behaviours  = 0x3326740; /* BehaviourManager */
constexpr uint32_t perception  = 0x3326548; /* PerceptionManager */
constexpr uint32_t factions    = 0x3326CB8; /* FactionManager: every entity by id */
constexpr uint32_t clock       = 0x3326348; /* Clock: +24 now, microseconds */
constexpr uint32_t weapons     = 0x3326CE0; /* WeaponDatas */
constexpr uint32_t wielder     = 0x3326420; /* WielderManager */
constexpr uint32_t spotted     = 0x3326450; /* the spot (ping) records; not named by the SDK */
/* helldivers2.exe */
constexpr uint32_t exe_units   = 0x1A100F0; /* UnitRegistry */

/* PE TimeDateStamp / SizeOfImage of the two modules */
constexpr uint32_t game_stamp = 1790161983u, game_image = 74727424u;
constexpr uint32_t exe_stamp = 1790149348u, exe_image = 60719104u;

/* an id -> index map: slots* +0, capacity +8, empty key +12, hash multiplier +16; 8-byte {key, value} slots */

/* entity manager: a row is 24 bytes {type u64, id u32, unit u32, network u32, flags u32 (bits 0-1 == 1: run by this game)}.
 * The rows moved in HellForge 0.5 (4,096 of them, behind the Game block): their place comes from
 * clonedivers_em_layout.h, never from a fixed offset. */
constexpr uint32_t em_network_map = 15871688;
constexpr uint32_t row_size = 24;

/* targeting: counts at +308 (+0 slots, +12 in use), entity row pointers at [+360], map at +336, 208-byte states at
 * [+376] {target u32 +0, second id u32 +4 (32767: none), aim point 3 x f32 +20} */
constexpr uint32_t tg_counts = 308, tg_map = 336, tg_rows = 360, tg_states = 376, tg_state_size = 208, tg_live = 320;

/* behaviours: map +64, entity row pointers [+88], records [+96] of 504 bytes {AI id u32 +0, AI step u32 +8,
 * target u32 +24, flags u32 +96, entity u32 +104, engaged u8 +120, selection deadline u64 +152 (clock time),
 * target loss time u64 +408} */
constexpr uint32_t bh_map = 64, bh_rows = 88, bh_records = 96, bh_size = 504;
constexpr uint32_t bh_ai = 0, bh_step = 8, bh_target = 24, bh_flags = 96, bh_entity = 104, bh_engaged = 120, bh_deadline = 152, bh_loss = 408;
/* AI steps of a SEAF soldier */
constexpr uint32_t step_busy = 10, step_fire = 12;
constexpr uint32_t step_stagger[] = {11, 13, 17, 18, 19};

/* perception: map +48, entity row pointers [+72], records [+80] of 5112 bytes. A record: faction count u32 +0 and
 * 8-byte faction entries from +8; three groups of up to 16 candidates (count, entries) and three single candidates.
 * A candidate is 80 bytes {entity u32 +0, position 3 x f32 +4, in sight u8 +48, memory f32 +64, score f32 +68,
 * flags u32 +72 (bit 0: live), faction mask u32 +76} */
constexpr uint32_t pc_map = 48, pc_rows = 72, pc_records = 80, pc_size = 5112, pc_read = 4888;
constexpr uint32_t pc_groups[3][2] = {{784, 792}, {2072, 2080}, {3360, 3368}};
constexpr uint32_t pc_singles[3] = {4648, 4728, 4808};
constexpr uint32_t cand_size = 80, cand_pos = 4, cand_sight = 48, cand_memory = 64, cand_score = 68, cand_flags = 72, cand_mask = 76;

/* factions: map +73808, entity row pointers [+73832] */
constexpr uint32_t fc_map = 73808, fc_rows = 73832;

/* unit registry: objects [+136], count +152, generations [+160]; a unit: id u32 +8, pose* +136 (64-byte matrices,
 * translation at +48); its vtable's slot 29 is `lea rax,[rcx+60h]; ret` */
constexpr uint32_t un_objects = 136, un_count = 152, un_generations = 160, un_id = 8, un_pose = 136, un_vslot = 232;

/* weapons: map +48, entity row pointers [+72], 1008-byte records [+88] {muzzle parts u32[] +120, count +216, index +220} */
constexpr uint32_t wp_map = 48, wp_rows = 72, wp_records = 88, wp_size = 1008;
/* wielder: map +48, 464-byte rows [+96] starting with the entity in hand */
constexpr uint32_t wl_map = 48, wl_rows = 96, wl_size = 464;
/* spot records: map +32, 24-byte rows [+64] {clock low word at the ping u32 +8, pinged u8 +16} */
constexpr uint32_t sp_map = 32, sp_rows = 64, sp_size = 24;

}}

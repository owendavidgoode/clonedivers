/* AT-ST Pilot Cab Seat Lift, Child-Weapon Chin/Cheek Mount Solver & Mesh Suppression (v0.2.14).
 *
 * Raises any Helldiver avatar (0x4D1C334D294DFA97) mounted in an admitted 106-node S2c AT-ST
 * from native attach_driver (s2c=39, Z=2.68m dangling between the walker shins) into the
 * retargeted 2.28x armored head cab (s2c=32 cockpit, Z~6.52m), AND lifts all 8 pinned child
 * weapon Units across EXO-45/49/51/55 onto the 2.28x AT-ST Twin Chin Blasters (Z=6.453m) and
 * Right/Left Cheek Weapon Pods (Z=7.140m / 7.264m) on both the 60 Hz game thread and pre-render
 * CameraStep so game.dll's turret solver converges bolts onto the 3P aim point. */
#ifndef ATST_PILOT_SEAT_H
#define ATST_PILOT_SEAT_H

#include "atst_code_pins.h"
#include "atst_policy.h"
#include "atst_walker_registry.h"

#include <stddef.h>
#include <stdint.h>

#define AT_HELLDIVER_AVATAR_ID       0x4D1C334D294DFA97ULL
#define AT_HELLDIVER_NODES           107u
#define AT_S2C_COCKPIT_NODE          32u
#define AT_S2C_ATTACH_DRIVER_NODE    39u

/* Pinned child weapon Unit resource IDs across EXO-45, EXO-49, EXO-51, and EXO-55: */
#define AT_WPN_EXO45_LEFT_GATLING_ID 0x824B7E0C4C879EB5ULL
#define AT_WPN_EXO45_RIGHT_ROCKET_ID 0x08F6089289C83D22ULL
#define AT_WPN_EXO49_RIGHT_AC_ID     0xFF9878576A4C543BULL
#define AT_WPN_EXO49_LEFT_AC_ID      0xE5F64DCC3BFE9DD1ULL
#define AT_WPN_EXO51_RIGHT_FLAME_ID  0x17C5D12D8D5DEE2CULL
#define AT_WPN_EXO51_LEFT_CANNON_ID  0x0736BEE2D6328726ULL
#define AT_WPN_EXO55_RIGHT_WPN_ID    0xDF51FE8D62F294BEULL
#define AT_WPN_EXO55_LEFT_WPN_ID     0x65489809A8181B96ULL
#define AT_WEAPON_PIN_COUNT          8u

/* Cab-local offset relative to retargeted s2c=32 cockpit ([0.0, -1.1271, 6.6710]):
 *   pilot root -> [0.00, -1.077, 6.521], pelvis -> [0.00, -1.10, 7.49], head -> [0.00, -1.10, 8.07],
 *   centered inside the armored AT-ST cab (X: +-1.77m, Y: -3.38..+1.42m, Z: 5.87..8.64m). */
#define AT_PILOT_CAB_OFFSET_X        0.00f
#define AT_PILOT_CAB_OFFSET_Y        0.05f
#define AT_PILOT_CAB_OFFSET_Z       (-0.15f)
#define AT_PILOT_WAIST_MODEL_Z       0.95f

#define AT_MAX_PILOT_SLOTS           8u
#define AT_MAX_WEAPON_SLOTS          (AT_MAX_WALKERS * 4u) /* 32 child weapon mount slots */
#define AT_MAX_PILOT_CHILDREN        32u
#define AT_MAX_UNIT_MESH_ENTRIES     16u
#define AT_MAX_PILOT_HIDE_MESHES     64u
#define AT_PILOT_MESH_HT_SIZE        128u
#define AT_PILOT_MESH_HT_MASK        (AT_PILOT_MESH_HT_SIZE - 1u)

typedef void (*at_set_local_pose_fn)(uint32_t unit_ref, int32_t node, const float pose[16]);
typedef void (*at_update_unit_fn)(uintptr_t world, uintptr_t unit);
typedef uintptr_t (*at_main_world_fn)(void);
typedef uintptr_t (*at_lookup_unit_fn)(uint32_t unit_ref);
typedef uintptr_t (*at_unit_graph_fn)(uintptr_t unit);
typedef void (*at_camera_step_fn)(void *app);
typedef uint64_t (*at_camera_sub_step_fn)(void *rcx, void *rdx, void *r8, uint64_t r9, void *arg5);

typedef struct {
    uint64_t resource_id;
    float ox;
    float oy;
    float oz;
    float muzzle[3];             /* Center of the weapon-local +Y bore(s). */
    uint8_t hide_skinned;        /* 1 for skinned EXO-51/55 buried weapon meshes (17c5, df51, 6548) */
    uint8_t zero_unskinned_0736; /* 1 for unskinned 0736 (zero-scale local_poses[3] & local_poses[22]) */
} at_weapon_mount_pin;

typedef struct {
    uintptr_t mesh;
    uint8_t hide_all;
    uint8_t walker_slot;
    uint8_t pad[2];
    uint32_t walker_epoch;
    uint64_t mask_lo;
    uint64_t mask_hi;
} at_pilot_hide_entry;

typedef struct {
    uint8_t active;
    uint8_t has_written;
    uint32_t avatar_ref;
    uintptr_t avatar_unit;
    uintptr_t walker_unit;
    uintptr_t world;
    float last_base_pose[16];
    float last_written_pose[16];
} at_pilot_slot;

typedef struct {
    uint8_t active;
    uint8_t has_written;
    uint8_t has_zeroed_0736;
    uint32_t weapon_ref;
    uint64_t resource_id;
    uintptr_t weapon_unit;
    uintptr_t walker_unit;
    uintptr_t world;
    float last_base_pose[16];
    float last_written_pose[16];
    float attached_translation[3];
    float last_base_pose_3[16];
    float last_base_pose_22[16];
} at_weapon_slot;

typedef int (*at_camera_aim_fn)(uintptr_t world, uintptr_t walker, float target[3]);

typedef struct {
    uintptr_t (*health_manager)(void);
    at_ground_ray_fn (*ground_query)(void);
    uint32_t grounded_feet;
    at_camera_aim_fn camera_aim; /* Writer-owned callback or test override, never a borrowed DLL export. */
    at_set_local_pose_fn set_local_pose;
    at_update_unit_fn update_unit;
    at_main_world_fn main_world;
    at_lookup_unit_fn lookup_unit;
    at_unit_graph_fn unit_graph_override; /* Optional hook for unit tests without live vtable */
    uintptr_t last_world;
    at_pilot_slot slots[AT_MAX_PILOT_SLOTS];
    at_weapon_slot weapon_slots[AT_MAX_WEAPON_SLOTS];
    volatile uint32_t active_mount_count;
    volatile uint32_t pending_restore_count;
    volatile uint32_t mounts_armed;
    volatile uint32_t camera_step_tid;
    uint32_t lifted_frames;
    uint32_t weapon_lifted_frames;
    uint32_t converged_frames;
    uint32_t wrecks;
    uint32_t hidden_leaf_calls;
} at_pilot_state;

/** Return 1 if resource_id is one of the 32 Compact LEGO hips / left_leg / right_leg garments. */
int at_is_lego_lower_garment(uint64_t resource_id);

/** Return 1 if resource_id is any of the 79 Compact LEGO garments (including upper body). */
int at_is_any_lego_garment(uint64_t resource_id);

/** Look up pinned s2c=32 cockpit mount offset & buried-mesh suppression rule for a child weapon Unit. */
const at_weapon_mount_pin *at_find_weapon_mount_pin(uint64_t resource_id);

int at_converge_weapon(const at_weapon_mount_pin *pin, const float parent[16],
                       const float target[3], float pose[16]);

/** Compute the lifted local pose[16] at s2c=32 cockpit local offset (ox, oy, oz) for a child mounted on walker_world_64[attach_node]. */
int at_pilot_compute_cab_local_pose(
    const at_rig *rig,
    const float walker_world_64[AT_S2C_NODES][16],
    uint32_t attach_node,
    float ox,
    float oy,
    float oz,
    const float base_local_pose[16],
    float out_local_pose[16]);

/** Collapse lower-body/cape palette entries in 5B2990 output buffer dst[0..count-1] to cab waist point. */
uint32_t at_pilot_collapse_leaf_output(
    void *dst,
    const void *palette,
    const void *map,
    uint32_t count,
    int hide_all,
    uint64_t mask_lo,
    uint64_t mask_hi,
    at_safe_read_fn read_fn,
    void *read_user);

#endif /* ATST_PILOT_SEAT_H */

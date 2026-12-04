-- Standalone Lua 5.1 fixture; no game process, memory, engine writes or hooks.
local source = assert(arg[1], 'probe source required')
local world, level = {}, {}
local unstable = false
local root = {1, 2, 3}
local unit = {}
local function pose() return { position = root, x = {1,0,0}, y = {0,1,0}, z = {0,0,1} } end
stingray = {
    Application = { main_world = function() return world end },
    World = {
        levels = function() return {unstable and {} or level} end,
        units = function() return {unit} end,
        units_by_resource = function() return {} end,
        debug_camera_pose = function() return pose() end,
    },
    Level = { pose = function() return pose() end },
    Matrix4x4 = {
        translation = function(p) return p.position end,
        x = function(p) return p.x end, y = function(p) return p.y end, z = function(p) return p.z end,
    },
    Vector3 = { x = function(v) return v[1] end, y = function(v) return v[2] end, z = function(v) return v[3] end },
    IdString64 = { from_hex = function(h) return h end },
    Unit = {
        alive = function() return true end,
        num_scene_graph_items = function() return 1 end,
        debug_name = function() return '#ID[fixture]' end,
        world_position = function() return root end,
        id = function() return 42 end,
        num_cameras = function() return 1 end,
        camera = function(_, i) assert(i == 1); return {} end,
    },
    Camera = { world_pose = function() return pose() end },
}
local function sample() return assert(loadfile(source))() end
local first = sample()
assert(first.version == 2 and first.world_serial == 1 and first.levels[1].serial == 1)
assert(first.world_equality_usable and first.levels[1].equality_usable)
assert(first.cameras[1].pose.position[1] == 1 and first.world_unit_count == 1)
assert(first.last_render_camera_pose.position[1] == 1)
assert(first.resource_census[1].count == 1)
local second = sample()
assert(second.sample == 2 and second.world_serial == 1 and second.levels[1].serial == 1)
root = {4, 5, 6}
assert(sample().cameras[1].pose.position[1] == 4)
level = {}
assert(sample().levels[1].serial == 2)
world = {}
local changed = sample()
assert(changed.world_serial == 2 and changed.levels[1].serial == 3)
unstable = true
local unavailable = sample()
assert(not unavailable.levels[1].equality_usable and unavailable.levels[1].serial == nil)
print('PASS bridge probe V2: stable equality, world/level changes, unusable equality, camera pose, bounded census')

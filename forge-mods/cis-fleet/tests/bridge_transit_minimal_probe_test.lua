local source = assert(arg[1], 'probe source required')
local world, level, camera_x = {}, {}, 1
local units = {{id = 'aa', x = 10}, {id = 'bb', x = 20}}
local function p(x) return {position = {x, 2, 3}, x = {1,0,0}, y = {0,1,0}, z = {0,0,1}} end
stingray = {
    Application = {main_world = function() return world end},
    World = {
        levels = function() return {level} end,
        debug_camera_pose = function() return p(camera_x) end,
        units_by_resource = function() return units end,
        time = function() return 123 end,
    },
    Level = {pose = function() return p(0) end},
    Matrix4x4 = {translation = function(v) return v.position end,
        x = function(v) return v.x end, y = function(v) return v.y end, z = function(v) return v.z end},
    Vector3 = {x = function(v) return v[1] end, y = function(v) return v[2] end, z = function(v) return v[3] end},
    IdString64 = {from_hex = function(v) return v end},
    Unit = {
        alive = function() return true end, id = function(u) return '#ID[' .. u.id .. ']' end,
        num_scene_graph_items = function() return 1 end,
        world_position = function(u) return {u.x, 2, 3} end,
        world_pose = function(u) return p(u.x) end,
    },
}
local function sample() return assert(loadfile(source))() end
local first = sample()
assert(first.world_serial == 1 and first.levels[1].serial == 1)
assert(first.native_capital_count == 2 and #first.capitals == 2)
assert(first.capitals[1].id == 'aa' and first.capitals[1].camera_relative[1] == 9)
camera_x = 5
units = {units[2], units[1]}
local second = sample()
assert(second.capitals[1].id == 'aa' and second.capitals[1].camera_relative[1] == 5)
units = {units[1]}
assert(sample().capitals[1].present == false)
world = {}
local changed = sample()
assert(changed.world_serial == 2 and #changed.capitals == 1 and changed.capitals[1].id == 'bb')
print('PASS minimal transit probe: stable identities, fixed native IDs, reordered units, camera-relative motion, disappeared anchors, world reset')

-- Run with the installed game's Lua VM (or tools/clonewars_v23/run_fleet_test.py).
-- No game process or game memory is used.
local source = assert((arg and arg[1]) or rawget(_G, 'CIS_FLEET_SOURCE_PATH'), 'source path required')
local frame, game, available, spawned, destroyed, updates = 0, 3, true, 0, 0, 0
local custom_filter = nil
local world = {}
local worlds = { world }
local logs = {}

local function check(v, message)
    assert(v, message or 'check failed')
end

local function id_ok(id)
    check(type(id) == 'table' and id.frame == frame, 'retained a frame-temporary IdString64')
end

-- Rotate local +Y = (0, 1, 0) by axis-angle Rodrigues formula to verify 3D tangent alignment.
local function rotate_plus_y(quat)
    local ax, ay, az = quat.axis[1], quat.axis[2], quat.axis[3]
    local ang = quat.angle
    local ca, sa = math.cos(ang), math.sin(ang)
    local dot_av = ay
    local rx = (-az) * sa + ax * dot_av * (1.0 - ca)
    local ry = ca + ay * dot_av * (1.0 - ca)
    local rz = ax * sa + az * dot_av * (1.0 - ca)
    return rx, ry, rz
end

local hf = {
    hellforge_lua_info = function(i) i.build = '25480438'; i.bridge = 3; i.sdk = 20; return 1 end,
    hellforge_lua_game_state = function() return game end,
    hellforge_lua_mod = function() return {} end,
    hellforge_lua_log = function(_, text) logs[#logs + 1] = text end,
}

package.loaded.ffi = {
    cdef = function() end,
    load = function() return hf end,
    new = function() return {} end,
    sizeof = function() return 32 end,
    string = function(s) return s end,
}

local getenv = os.getenv
os.getenv = function(k)
    if k == 'HELLFORGE_MODLOADER' then return 'fixture' end
    return getenv(k)
end

stingray = {
    IdString64 = {
        from_hex = function(h)
            check(type(h) == 'string' and #h == 16, 'invalid hex id ' .. tostring(h))
            return { hex = h, frame = frame }
        end,
    },
    Vector3 = function(x, y, z)
        check(x == x and y == y and z == z, 'NaN Vector3')
        return { x, y, z }
    end,
    Quaternion = {
        axis_angle = function(axis, angle)
            check(type(axis) == 'table' and angle == angle, 'invalid Quaternion.axis_angle')
            local n2 = axis[1] * axis[1] + axis[2] * axis[2] + axis[3] * axis[3]
            check(math.abs(n2 - 1.0) < 1e-4, 'Quaternion axis not normalized')
            return { axis = axis, angle = angle }
        end,
    },
    Matrix4x4 = {
        from_quaternion_position = function(q, p)
            return { rotation = q, position = p }
        end,
    },
    Application = {
        main_world = function() return world end,
        worlds = function() return worlds end,
        can_get = function(kind, id)
            check(kind == 'unit', 'unexpected can_get type')
            id_ok(id)
            if not available then return false end
            if custom_filter then return custom_filter(id.hex) end
            return true
        end,
    },
    Unit = {
        alive = function(u) return u.alive end,
        num_scene_graph_items = function() return 14 end,
        set_local_position = function(u, node, p)
            check(node == 1, 'Lua root index must be one')
            u.position = p
        end,
        set_local_rotation = function(u, node, q)
            check(node == 1, 'Lua root index must be one')
            u.rotation = q
        end,
    },
    World = {
        spawn_unit = function(w, id, pose)
            id_ok(id)
            check(w == world, 'wrong world')
            spawned = spawned + 1
            return { alive = true, resource = id.hex, position = pose.position, rotation = pose.rotation }
        end,
        destroy_unit = function(w, u)
            check(w == world, 'destroyed a stale world')
            check(u.alive, 'double destroy')
            u.alive = false
            destroyed = destroyed + 1
        end,
        update_unit = function(w, u)
            check(w == world and u.alive, 'updated stale unit')
            updates = updates + 1
        end,
    },
}

local original_calls = 0
update = function(dt, marker)
    original_calls = original_calls + 1
    return 'original', nil, marker
end
shutdown = function(marker)
    return 'shutdown', marker
end

check(dofile(source) == true, 'load')
local installed = update
check(dofile(source) == true and update == installed, 'duplicate load wrapped update twice')

local function run(count, dt)
    local step = dt or 0.1
    for _ = 1, count do
        frame = frame + 1
        local a, b, c = update(step, 'marker')
        check(a == 'original' and b == nil and c == 'marker', 'lost original returns')
    end
end

-- 1. Unavailable resources never spawn
available = false
run(40)
check(spawned == 0, 'spawned missing resources')

-- 2. Ship bridge orbit formation (43 pooled units: 4 Rep + 5 CIS + 12 fighters + 16 bolts + 6 flashes)
available = true
run(2)
check(spawned == 43 and ClonediversCisFleet.count == 43, 'unexpected ship formation size: ' .. tostring(spawned))
check(ClonediversCisFleet.scene == 'ship', 'expected ship scene')
check(#ClonediversCisFleet.orbital_origins.friendly == 0 and #ClonediversCisFleet.orbital_origins.enemy == 0,
    'ship scene must not export surface orbital_origins')

local seen_hex = {}
for _, row in ipairs(ClonediversCisFleet.units) do
    seen_hex[row.hex] = (seen_hex[row.hex] or 0) + 1
end
check((seen_hex['1d3164c519d7b0c1'] or 0) == 2, 'missing ship Acclamators')
check((seen_hex['7dcb6f44af36ada1'] or 0) == 2, 'missing ship Venators')
check((seen_hex['552a186dd607b6a8'] or 0) == 2, 'missing ship Lucrehulks')
check((seen_hex['0f3f333c23700d53'] or 0) >= 1, 'missing ship Providence')
check((seen_hex['ca136dae685558c3'] or 0) == 6, 'missing ship ARC-170s')
check((seen_hex['bb81ac6eceb5273a'] or 0) == 6, 'missing ship Vultures')
check((seen_hex['75b8932f980dd39c'] or 0) == 8, 'missing ship blue bolts')
check((seen_hex['07e40fd5ccb24748'] or 0) == 8, 'missing ship red bolts')
check((seen_hex['e455b055ad9dcf33'] or 0) == 6, 'missing ship hull flashes')

run(60)
check(spawned == 43 and updates > 500, 'ship formation leaked units or failed to animate')

for _, f in ipairs(ClonediversCisFleet.fighters) do
    local p = f.phase0 + ClonediversCisFleet.elapsed * f.omega * f.dir
    local vx = -f.rx * math.sin(p) * f.dir
    local vy =  f.ry * math.cos(p) * f.dir
    local vz =  2.0 * f.rz * math.cos(2.0 * p + f.zphase) * f.dir
    local vlen = math.sqrt(vx * vx + vy * vy + vz * vz)
    local fx, fy, fz = rotate_plus_y(f.row.unit.rotation)
    local dot = (fx * vx + fy * vy + fz * vz) / vlen
    check(dot > 0.9999, 'fighter not aligned to 3D velocity tangent: ' .. tostring(dot))
end

local active_bolts_seen = 0
for _, b in ipairs(ClonediversCisFleet.bolts) do
    if b.row.active then
        active_bolts_seen = active_bolts_seen + 1
        local dx, dy, dz = b.ex - b.sx, b.ey - b.sy, b.ez - b.sz
        local dlen = math.sqrt(dx * dx + dy * dy + dz * dz)
        local rx, ry, rz = rotate_plus_y(b.row.unit.rotation)
        local dot = (rx * dx + ry * dy + rz * dz) / dlen
        check(dot > 0.9999, 'bolt not aligned to 3D firing vector: ' .. tostring(dot))
    end
end
check(active_bolts_seen >= 4, 'expected active broadside bolts in flight')

-- 3. Transition teardown
game = 6
run(1)
check(destroyed == 43 and ClonediversCisFleet.count == 0, 'prepare transition cleanup failed')

-- 4. Surface mission skybox battle (48 pooled units) + Item #7 array & hash orbital_origins contract
game = 4
available = false
run(40)
check(spawned == 43, 'spawned unavailable surface resources')

available = true
run(2)
check(spawned == 43 + 48 and ClonediversCisFleet.count == 48 and ClonediversCisFleet.scene == 'surface',
    'surface skybox formation missing or wrong size')

local orig = ClonediversCisFleet.orbital_origins
check(#orig.friendly == 5 and #orig.enemy == 5, 'expected 5 friendly and 5 enemy orbital_origins')

local expected_friendly = {
    { -560.0,  620.0,  820.0, 'venator' },
    { -980.0,  220.0,  780.0, 'acclamator' },
    { -140.0,  960.0,  860.0, 'acclamator' },
    { -920.0,  880.0, 1080.0, 'venator' },
    { -520.0, 1180.0, 1160.0, 'acclamator' },
}
local expected_enemy = {
    {  760.0,  -720.0,  980.0, 'lucrehulk' },
    {  560.0,  -320.0,  800.0, 'providence' },
    {  180.0,  -820.0,  840.0, 'providence' },
    { 1120.0,  -180.0, 1180.0, 'lucrehulk' },
    {  920.0, -1120.0, 1220.0, 'providence' },
}
local function verify_origin_sync()
    for i, exp in ipairs(expected_friendly) do
        local o = ClonediversCisFleet.orbital_origins.friendly[i]
        check(o.kind == exp[4], 'friendly orbital_origins kind mismatch')
        check(o[1] == o.x and o[2] == o.y and o[3] == o.z, 'friendly orbital_origins array/hash desync')
        check(math.abs(o.x - exp[1]) < 15.0 and math.abs(o.y - exp[2]) < 15.0 and math.abs(o.z - exp[3]) < 10.0,
            'friendly orbital_origins drifted off anchor')
    end
    for i, exp in ipairs(expected_enemy) do
        local o = ClonediversCisFleet.orbital_origins.enemy[i]
        check(o.kind == exp[4], 'enemy orbital_origins kind mismatch')
        check(o[1] == o.x and o[2] == o.y and o[3] == o.z, 'enemy orbital_origins array/hash desync')
        check(math.abs(o.x - exp[1]) < 15.0 and math.abs(o.y - exp[2]) < 15.0 and math.abs(o.z - exp[3]) < 10.0,
            'enemy orbital_origins drifted off anchor')
    end
end
verify_origin_sync()

-- 5. Full 30.8-minute mission endurance check: zero unit leaks, hull flashes fire, all altitudes valid
local spawns_at_surface_start = spawned
local flashes_observed = 0
for step_idx = 1, 18500 do
    run(1, 0.1)
    if step_idx % 50 == 0 then
        for _, fl in ipairs(ClonediversCisFleet.flashes) do
            if fl.row.active then
                flashes_observed = flashes_observed + 1
                check(fl.row.unit.position[3] >= 700.0, 'active surface flash too low')
            else
                check(fl.row.unit.position[3] == -25000.0, 'inactive flash not parked')
            end
        end
    end
end
verify_origin_sync()
check(spawned == spawns_at_surface_start and ClonediversCisFleet.count == 48,
    'unit leak detected over 30-min mission simulation')
check(flashes_observed > 20, 'broadside hull flashes did not fire over mission')

for _, row in ipairs(ClonediversCisFleet.units) do
    local z = row.unit.position[3]
    if row.role == 'capital' then
        local rxy = math.sqrt(row.unit.position[1] ^ 2 + row.unit.position[2] ^ 2)
        check(z >= 750.0 and z <= 1350.0, 'surface capital ship out of altitude band: ' .. tostring(z))
        check(rxy >= 550.0 and rxy <= 1500.0, 'surface capital ship out of radial band: ' .. tostring(rxy))
    elseif row.role == 'fighter' then
        check(z >= 500.0, 'surface fighter below safe skybox floor: ' .. tostring(z))
    elseif row.active then
        check(z >= 700.0, 'active surface VFX below upper skybox')
    else
        check(z == -25000.0, 'inactive pooled VFX not parked cleanly')
    end
end

-- 6. Single dead capital pruning in surface mode
ClonediversCisFleet.friendly_caps[2].row.unit.alive = false
run(20)
check(#ClonediversCisFleet.friendly_caps == 4 and #ClonediversCisFleet.orbital_origins.friendly == 4,
    'dead friendly capital was not pruned from friendly_caps and orbital_origins')
for i = 1, 4 do
    local o = ClonediversCisFleet.orbital_origins.friendly[i]
    check(o[1] == o.x and o[2] == o.y and o[3] == o.z, 'post-prune orbital_origins array/hash desync')
end

-- 7. State-4 world-loss clears stale orbital_origins immediately; surface fallback sets resolved kind
worlds = {}
local destroyed_before_world_loss = destroyed
run(2)
check(destroyed == destroyed_before_world_loss, 'destroyed units on vanished world')
check(ClonediversCisFleet.world == nil and ClonediversCisFleet.count == 0, 'world-loss did not clear state')
check(#ClonediversCisFleet.orbital_origins.friendly == 0 and #ClonediversCisFleet.orbital_origins.enemy == 0,
    'state-4 world-loss left stale orbital_origins')

-- Rearm in state 4 under fallback-only resources (only base Providence + Vulture available)
custom_filter = function(h)
    return h == '0f3f333c23700d53' or h == 'bb81ac6eceb5273a'
end
world = {}
worlds = { world }
run(35)
check(ClonediversCisFleet.scene == 'surface' and ClonediversCisFleet.count == 26,
    'surface fallback formation failed: ' .. tostring(ClonediversCisFleet.count))
check(#ClonediversCisFleet.orbital_origins.friendly == 5 and #ClonediversCisFleet.orbital_origins.enemy == 5,
    'surface fallback orbital_origins count mismatch')
for i = 1, 5 do
    local fo = ClonediversCisFleet.orbital_origins.friendly[i]
    local eo = ClonediversCisFleet.orbital_origins.enemy[i]
    check(fo.kind == 'providence' and eo.kind == 'providence', 'surface fallback kind did not reflect actual spawned providence')
    check(fo[1] == fo.x and eo[1] == eo.x, 'surface fallback array/hash desync')
end
custom_filter = nil

-- 8. Direct return to ship (same world) cleans surface orbital_origins and rearms ship
local destroyed_before_ship_return = destroyed
game = 3
run(35)
check(destroyed == destroyed_before_ship_return + 26 and ClonediversCisFleet.count == 43,
    'did not rearm cleanly on return to ship')
check(ClonediversCisFleet.scene == 'ship' and #ClonediversCisFleet.orbital_origins.friendly == 0,
    'failed to clear surface orbital_origins on return to ship')

-- 9. Shutdown cleanup and return preservation
local total_spawned_before_shutdown = spawned
local destroyed_before_shutdown = destroyed
local a, b = shutdown('marker')
check(a == 'shutdown' and b == 'marker' and destroyed == destroyed_before_shutdown + 43,
    'shutdown cleanup or returns failed')
run(40)
check(spawned == total_spawned_before_shutdown, 'respawned after shutdown')
check(original_calls > 18650, 'original update callback not preserved')

-- 10. Partial spawn fault cleans up its own units without retry storm and propagates original errors
ClonediversCisFleet = nil
local fail_original = false
update = function()
    if fail_original then error('original callback sentinel') end
    return 'original', nil, 'marker'
end
shutdown = function() end
local real_nodes = stingray.Unit.num_scene_graph_items
stingray.Unit.num_scene_graph_items = function() return 0 end
check(dofile(source) == true, 'fault fixture load')
local before_spawn, before_destroy = spawned, destroyed
run(40)
check(spawned == before_spawn + 1 and destroyed == before_destroy + 1, 'partial spawn leaked')
run(40)
check(spawned == before_spawn + 1, 'fault caused retry storm')
check(ClonediversCisFleet.status:find('stopped:', 1, true) == 1, 'fault status absent')
fail_original = true
local ok, err = pcall(update, 0.1)
check(not ok and tostring(err):find('original callback sentinel', 1, true), 'swallowed original error')
stingray.Unit.num_scene_graph_items = real_nodes

print('CIS fleet v0.3.1: ship+surface battle, array+hash orbital_origins, world-loss/dead-cap pruning, 30-min zero-leak pool, fallbacks, and lifecycle tests PASSED')

-- Run with tools/clonewars_v23/run_fleet_test.py (standalone lua51.dll, zero game launch).
-- Verifies EmpireDivers Galactic Civil War skybox battle fleet (bridge + planetary surface),
-- green/red turbolaser broadsides, ClonediversEmpireFleet/ClonediversCisFleet orbital_origins,
-- chaos-invasions native_origins ISD isolation, swept-sphere separation, and handle retirement.
local source = assert((arg and arg[1]) or rawget(_G, 'CIS_FLEET_SOURCE_PATH'), 'source path required')
local frame, game, available, spawned, destroyed, updates = 0, 3, true, 0, 0, 0

-- Simulate live Empire pack residency: Clone Wars-only units (Acclamator, Lucrehulk, blue bolt) are absent.
local clones_only = {
    ['1d3164c519d7b0c1'] = true,
    ['552a186dd607b6a8'] = true,
    ['75b8932f980dd39c'] = true,
}
local custom_filter = function(h)
    return not clones_only[h]
end

local world = {}
local worlds = { world }
local live_units = {}
local camera_is_identity = false
local logs = {}

local function check(v, message)
    assert(v, message or 'check failed')
end

local function id_ok(id)
    check(type(id) == 'table' and id.frame == frame, 'retained a frame-temporary IdString64')
end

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
    Vector3 = setmetatable({
        x = function(v) return v[1] end,
        y = function(v) return v[2] end,
        z = function(v) return v[3] end,
    }, {
        __call = function(_, x, y, z)
            check(x == x and y == y and z == z, 'NaN Vector3')
            return { x, y, z }
        end,
    }),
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
        translation = function(m) return m.t end,
        x = function(m) return m.rx end,
        y = function(m) return m.ry end,
        z = function(m) return m.rz end,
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
            local u = { alive = true, resource = id.hex, position = pose.position, rotation = pose.rotation }
            live_units[#live_units + 1] = u
            return u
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
        units_by_resource = function(w, id)
            id_ok(id)
            check(w == world, 'wrong world in units_by_resource')
            local out = {}
            for _, u in ipairs(live_units) do
                if u.alive and u.resource == id.hex then
                    out[#out + 1] = u
                end
            end
            return out
        end,
        debug_camera_pose = function(w)
            check(w == world, 'wrong world in debug_camera_pose')
            if camera_is_identity then
                return { t = { 0, 0, 0 }, rx = { 1, 0, 0 }, ry = { 0, 1, 0 }, rz = { 0, 0, 1 } }
            end
            return { t = { 0, -18, 4 }, rx = { 1, 0, 0 }, ry = { 0, 1, 0 }, rz = { 0, 0, 1 } }
        end,
    },
}

local native_bridge_isds = {}
local function seed_native_bridge_isds()
    native_bridge_isds = {}
    for i = 1, 4 do
        local u = { alive = true, resource = '0c6567f9e37920e1', position = { i * 300, 1800, 0 } }
        native_bridge_isds[i] = u
        live_units[#live_units + 1] = u
    end
end
seed_native_bridge_isds()

local original_calls = 0
update = function(dt, marker)
    original_calls = original_calls + 1
    return 'empire_ok', nil, marker
end
shutdown = function(marker)
    return 'shutdown', marker
end

check(dofile(source) == true, 'load')
check(ClonediversCisFleet ~= nil and ClonediversEmpireFleet == ClonediversCisFleet,
    'ClonediversEmpireFleet must alias ClonediversCisFleet')

local function run(count, dt)
    local step = dt or 0.1
    for _ = 1, count do
        frame = frame + 1
        local a, b, c = update(step, 'marker')
        check(a == 'empire_ok' and b == nil and c == 'marker', 'lost original returns')
    end
end

-- 1. Empire bridge orbit formation (41 pooled units: 2 Imp + 5 Reb + 12 fighters + 16 bolts + 6 flashes)
run(42)
local fleet = ClonediversEmpireFleet
check(fleet.faction == 'empire', 'expected auto-detected empire faction, got ' .. tostring(fleet.faction))
check(spawned == 41 and fleet.count == 41, 'unexpected Empire ship formation size: ' .. tostring(spawned))
check(fleet.scene == 'ship', 'expected ship scene')
check(#fleet.orbital_origins.friendly == 0 and #fleet.orbital_origins.enemy == 0,
    'ship scene must not export surface orbital_origins')

local seen_hex = {}
for _, row in ipairs(fleet.units) do
    seen_hex[row.hex] = (seen_hex[row.hex] or 0) + 1
end
check((seen_hex['7dcb6f44af36ada1'] or 0) == 1, 'expected 1 Imperial Star Destroyer (VISTA)')
check((seen_hex['a6e55e5b6b12aa51'] or 0) == 1, 'expected 1 Imperial Arquitens light cruiser')
check((seen_hex['4c82726f875b9786'] or 0) == 2, 'expected 2 Rebel MC80 cruisers')
check((seen_hex['2067c43d7bdd4e29'] or 0) == 2, 'expected 2 Rebel Nebulon-B frigates')
check((seen_hex['b5b7b1e6fbdd3401'] or 0) == 1, 'expected 1 Rebel CR90 corvette')
check((seen_hex['35a7202c9be00ec8'] or 0) == 6, 'expected 6 Imperial TIE/LN fighters')
check((seen_hex['f3186bffd461a874'] or 0) == 6, 'expected 6 Rebel X-Wing fighters')
check((seen_hex['1f6ba1253df23db4'] or 0) == 8, 'expected 8 Imperial green turbolaser bolts')
check((seen_hex['07e40fd5ccb24748'] or 0) == 8, 'expected 8 Rebel red turbolaser bolts')
check((seen_hex['e455b055ad9dcf33'] or 0) == 6, 'expected 6 hull impact flashes')

-- Verify enemy units NEVER use friendly ISD resources scanned by chaos-invasions native_origins
for _, c in ipairs(fleet.enemy_caps) do
    check(c.row.hex ~= '7dcb6f44af36ada1' and c.row.hex ~= '0c6567f9e37920e1',
        'enemy capital used friendly ISD resource hex: ' .. tostring(c.row.hex))
end

--Measured 3D yaw-invariant swept-sphere clearance across ALL 7 ships (21 pairs)
local gcw_bounds = {
    isd       = { radius = 132.5336, minZ = -3.44, maxZ = 63.88 },
    arquitens = { radius = 128.4176, minZ = -15.0, maxZ = 42.0  },
    mc80      = { radius = 244.4877, minZ = -45.0, maxZ = 55.0  },
    nebulon   = { radius = 140.1151, minZ = -62.0, maxZ = 38.5  },
    cr90      = { radius =  77.2373, minZ = -16.0, maxZ = 16.0  },
}
local function check_gcw_clearance()
    local caps = {}
    for _, group in ipairs({ fleet.friendly_caps, fleet.enemy_caps }) do
        for _, c in ipairs(group) do
            check(gcw_bounds[c.kind] ~= nil, 'missing bounds for GCW hull ' .. tostring(c.kind))
            caps[#caps + 1] = c
        end
    end
    check(#caps == 7, 'expected all 7 GCW capital ships')
    local drift_pad = 2.0 * math.sqrt(8.5 ^ 2 + 8.5 ^ 2 + 4.0 ^ 2)
    for i = 1, #caps do
        for j = i + 1, #caps do
            local a, b = caps[i], caps[j]
            local ba, bb = gcw_bounds[a.kind], gcw_bounds[b.kind]
            local d = math.sqrt((a.ax - b.ax) ^ 2 + (a.ay - b.ay) ^ 2 + (a.az - b.az) ^ 2)
            local sphere_gap = d - ba.radius - bb.radius - drift_pad
            check(sphere_gap > 50.0, string.format(
                'GCW hull pair %s/%s swept-sphere gap too tight: %.2f m', a.kind, b.kind, sphere_gap))
        end
    end
end
check_gcw_clearance()

run(60)
check(spawned == 41 and updates > 500, 'Empire bridge formation leaked units or failed to animate')

for _, f in ipairs(fleet.fighters) do
    local p = f.phase0 + fleet.elapsed * f.omega * f.dir
    local vx = -f.rx * math.sin(p) * f.dir
    local vy =  f.ry * math.cos(p) * f.dir
    local vz =  2.0 * f.rz * math.cos(2.0 * p + f.zphase) * f.dir
    local vlen = math.sqrt(vx * vx + vy * vy + vz * vz)
    local fx, fy, fz = rotate_plus_y(f.row.unit.rotation)
    local dot = (fx * vx + fy * vy + fz * vz) / vlen
    check(dot > 0.9999, 'GCW fighter not aligned to 3D velocity tangent: ' .. tostring(dot))
end

local green_active, red_active = 0, 0
for _, b in ipairs(fleet.bolts) do
    if b.row.active then
        if b.side == 'friendly' then
            check(b.row.hex == '1f6ba1253df23db4', 'friendly bolt must be green')
            green_active = green_active + 1
        else
            check(b.row.hex == '07e40fd5ccb24748', 'enemy bolt must be red')
            red_active = red_active + 1
        end
        local dx, dy, dz = b.ex - b.sx, b.ey - b.sy, b.ez - b.sz
        local dlen = math.sqrt(dx * dx + dy * dy + dz * dz)
        local rx, ry, rz = rotate_plus_y(b.row.unit.rotation)
        local dot = (rx * dx + ry * dy + rz * dz) / dlen
        check(dot > 0.9999, 'GCW bolt not aligned to 3D firing vector: ' .. tostring(dot))
    end
end
check(green_active >= 2 and red_active >= 2, 'expected both green and red broadside bolts in flight')

-- 2. Bridge FTL cut & arrival lifecycle in Empire mode (outgoing 4 ISDs replaced during identity-camera cut)
for _, u in ipairs(native_bridge_isds) do u.alive = false end
seed_native_bridge_isds()
camera_is_identity = true
run(5)
check(fleet.count == 0 and fleet.bridge_lifecycle.mode == 'retired', 'Empire bridge did not retire on FTL cut')
camera_is_identity = false
run(80)
check(fleet.count == 41 and fleet.scene == 'ship' and fleet.bridge_lifecycle.mode == 'tracking',
    'Empire bridge formation did not rebuild after FTL arrival')

-- 3. Planetary surface skybox (game == 4, 45 pooled units) + chaos-invasions orbital_origins contract
game = 4
run(40)
check(fleet.scene == 'surface' and fleet.count == 45, 'Empire surface formation missing or wrong size')
check_gcw_clearance()

local orig = ClonediversEmpireFleet.orbital_origins
check(orig == ClonediversCisFleet.orbital_origins, 'ClonediversEmpireFleet.orbital_origins desynced')
check(#orig.friendly == 2 and #orig.enemy == 5, 'expected 2 friendly and 5 enemy Empire orbital_origins')

local expected_friendly = {
    { -560.0,  620.0,  820.0, 'isd' },
    { -920.0,  880.0, 1080.0, 'arquitens' },
}
local expected_enemy = {
    {  780.0,  -740.0,  980.0, 'mc80' },
    {  560.0,  -300.0,  800.0, 'nebulon' },
    {  180.0,  -860.0,  840.0, 'nebulon' },
    { 1240.0,   580.0, 1180.0, 'mc80' },
    {  940.0, -1080.0, 1220.0, 'cr90' },
}
local function verify_empire_origins()
    for i, exp in ipairs(expected_friendly) do
        local o = ClonediversEmpireFleet.orbital_origins.friendly[i]
        check(o.kind == exp[4], 'friendly Empire kind mismatch: ' .. tostring(o.kind))
        check(o[1] == o.x and o[2] == o.y and o[3] == o.z, 'friendly array/hash desync')
        check(math.abs(o.x - exp[1]) < 15.0 and math.abs(o.y - exp[2]) < 15.0 and math.abs(o.z - exp[3]) < 10.0,
            'friendly Empire origin drifted off anchor')
    end
    for i, exp in ipairs(expected_enemy) do
        local o = ClonediversEmpireFleet.orbital_origins.enemy[i]
        check(o.kind == exp[4], 'enemy Empire kind mismatch: ' .. tostring(o.kind))
        check(o[1] == o.x and o[2] == o.y and o[3] == o.z, 'enemy array/hash desync')
        check(math.abs(o.x - exp[1]) < 15.0 and math.abs(o.y - exp[2]) < 15.0 and math.abs(o.z - exp[3]) < 10.0,
            'enemy Empire origin drifted off anchor')
    end
end
verify_empire_origins()

-- Verify chaos-invasions menu_bridge.lua native_origins scan finds our live friendly VISTA ISD
local vista_isds = stingray.World.units_by_resource(world, stingray.IdString64.from_hex('7dcb6f44af36ada1'))
check(#vista_isds == 1 and vista_isds[1].position[3] > 800.0,
    'chaos-invasions native_origins must see exactly 1 live friendly VISTA ISD overhead')

-- 4. 30.8-minute surface endurance check (zero unit leaks, flashes fire, safe altitude/radial bands)
local spawns_at_surface_start = spawned
local flashes_observed = 0
for step_idx = 1, 18500 do
    run(1, 0.1)
    if step_idx % 50 == 0 then
        for _, fl in ipairs(fleet.flashes) do
            if fl.row.active then
                flashes_observed = flashes_observed + 1
                check(fl.row.unit.position[3] >= 700.0, 'active surface flash too low')
            else
                check(fl.row.unit.position[3] == -25000.0, 'inactive flash not parked')
            end
        end
    end
end
verify_empire_origins()
check(spawned == spawns_at_surface_start and fleet.count == 45, 'Empire unit leak over 30-min simulation')
check(flashes_observed > 20, 'Empire broadside hull flashes did not fire')

for _, row in ipairs(fleet.units) do
    local z = row.unit.position[3]
    if row.role == 'capital' then
        local rxy = math.sqrt(row.unit.position[1] ^ 2 + row.unit.position[2] ^ 2)
        check(z >= 750.0 and z <= 1350.0, 'Empire surface capital out of altitude band: ' .. tostring(z))
        check(rxy >= 550.0 and rxy <= 1500.0, 'Empire surface capital out of radial band: ' .. tostring(rxy))
    elseif row.role == 'fighter' then
        check(z >= 500.0, 'Empire surface fighter below safe skybox floor: ' .. tostring(z))
    elseif row.active then
        check(z >= 700.0, 'Empire active surface VFX below upper skybox')
    else
        check(z == -25000.0, 'Empire inactive pooled VFX not parked cleanly')
    end
end

-- 4b. Empire Galactic Civil War Capital-Ship Takedowns (ISD/Arquitens broadside splashes Rebel Nebulon-B / CR90)
check(fleet.trigger_takedown(1, 'outpost') == true, 'Empire takedown #1 should start')
check(fleet.takedown ~= nil and (fleet.takedown.cap.kind == 'nebulon' or fleet.takedown.cap.kind == 'cr90'),
    'Empire takedown #1 should target Rebel escort frigate/corvette first')
run(40, 0.1)
check(#ClonediversEmpireFleet.orbital_origins.enemy == 4, 'doomed Rebel hull not withdrawn from orbital_origins')
run(30, 0.1)
check(fleet.last_shockwave ~= nil and fleet.last_shockwave.faction == 'empire' and fleet.last_shockwave.seq == 1,
    'Empire Stage 3 shockwave missing')
run(45, 0.1)
check(fleet.takedown == nil and fleet.takedowns_completed == 1 and #fleet.enemy_caps == 4,
    'Empire takedown #1 completion state mismatch')
check(spawned == spawns_at_surface_start and fleet.count == 45, 'Empire takedown leaked Stingray units')

-- 5. Dead-hull pruning + Empire fallback safety (enemy fallback never uses ISD hexes)
fleet.friendly_caps[1].row.unit.alive = false
run(3)
check(#fleet.friendly_caps == 1 and #ClonediversEmpireFleet.orbital_origins.friendly == 1,
    'dead Imperial ISD not pruned from orbital_origins')
check(ClonediversEmpireFleet.orbital_origins.friendly[1].kind == 'arquitens',
    'surviving friendly origin should be arquitens')

worlds = {}
run(2)
check(fleet.world == nil and fleet.count == 0 and #ClonediversEmpireFleet.orbital_origins.enemy == 0,
    'world loss did not clear Empire orbital_origins')

-- Fallback check: only ISD + TIE fighter + native static Automaton ship available (authored Rebel ships absent)
custom_filter = function(h)
    return h == '7dcb6f44af36ada1' or h == 'f62538008a0edc18' or h == '0f3f333c23700d53' or h == 'bb81ac6eceb5273a'
end
world = {}
worlds = { world }
live_units = {}
run(40)
check(fleet.faction == 'empire' and fleet.scene == 'surface' and fleet.count == 23,
    'Empire fallback formation failed: ' .. tostring(fleet.count))
check(#fleet.orbital_origins.friendly == 2 and #fleet.orbital_origins.enemy == 5,
    'Empire fallback orbital_origins count mismatch')
for _, c in ipairs(fleet.friendly_caps) do
    check(c.kind == 'isd' and c.row.hex == '7dcb6f44af36ada1', 'friendly fallback should resolve to ISD')
end
for _, c in ipairs(fleet.enemy_caps) do
    check(c.kind == 'providence' and c.row.hex == '0f3f333c23700d53',
        'enemy fallback must resolve to 0f3f333c23700d53, never friendly ISD')
end

local sa, sb = shutdown('done')
check(sa == 'shutdown' and sb == 'done' and fleet.count == 0, 'Empire shutdown cleanup failed')

print('Empire Galactic Civil War skybox fleet: bridge+surface, green/red broadsides, orbital_origins + native_origins safety, swept clearance, 30-min zero-leak endurance, and bridge FTL lifecycle PASSED')

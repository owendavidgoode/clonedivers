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

-- 2. Ship bridge orbit formation (41 pooled units: 2 Rep + 5 CIS + 12 fighters + 16 bolts + 6 flashes)
available = true
run(2)
check(spawned == 41 and ClonediversCisFleet.count == 41, 'unexpected ship formation size: ' .. tostring(spawned))
check(ClonediversCisFleet.scene == 'ship', 'expected ship scene')
check(#ClonediversCisFleet.orbital_origins.friendly == 0 and #ClonediversCisFleet.orbital_origins.enemy == 0,
    'ship scene must not export surface orbital_origins')

local seen_hex = {}
for _, row in ipairs(ClonediversCisFleet.units) do
    seen_hex[row.hex] = (seen_hex[row.hex] or 0) + 1
end
check((seen_hex['1d3164c519d7b0c1'] or 0) == 1, 'expected exactly one bridge Acclamator')
check((seen_hex['7dcb6f44af36ada1'] or 0) == 1, 'expected one ship Venator')
check((seen_hex['552a186dd607b6a8'] or 0) == 2, 'missing ship Lucrehulks')
check((seen_hex['0f3f333c23700d53'] or 0) >= 1, 'missing ship Providence')
check((seen_hex['ca136dae685558c3'] or 0) == 6, 'missing ship ARC-170s')
check((seen_hex['bb81ac6eceb5273a'] or 0) == 6, 'missing ship Vultures')
check((seen_hex['75b8932f980dd39c'] or 0) == 8, 'missing ship blue bolts')
check((seen_hex['07e40fd5ccb24748'] or 0) == 8, 'missing ship red bolts')
check((seen_hex['e455b055ad9dcf33'] or 0) == 6, 'missing ship hull flashes')

run(60)
check(spawned == 41 and updates > 500, 'ship formation leaked units or failed to animate')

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



-- Conservative swept geometry envelopes: sphere invariant under ALL yaw angles;
-- z intervals include +/-4m drift. Proof covers authored hulls only, not native fallbacks.
local authored_bounds = {acclamator={radius=259.27624052350035,minZ=-35.0,maxZ=114.0},lucrehulk={radius=439.3953314300068,minZ=-135.0,maxZ=134.0}}
local function check_authored_clearance()
    local caps = {}
    for _, group in ipairs({ClonediversCisFleet.friendly_caps,ClonediversCisFleet.enemy_caps}) do
        for _, c in ipairs(group) do if authored_bounds[c.kind] then caps[#caps+1]=c end end
    end
    check(#caps == 3, 'expected one Acclamator and two Lucrehulks')
    for i=1,#caps do for j=i+1,#caps do
        local a,b=caps[i],caps[j]
        local ba,bb=authored_bounds[a.kind],authored_bounds[b.kind]
        local d=math.sqrt((a.ax-b.ax)^2+(a.ay-b.ay)^2+(a.az-b.az)^2)
        local sphere_gap=d-ba.radius-bb.radius-2*math.sqrt(8.5^2+8.5^2+4^2)
        local zgap=math.max((a.az+ba.minZ-4)-(b.az+bb.maxZ+4),(b.az+bb.minZ-4)-(a.az+ba.maxZ+4))
        check(math.max(sphere_gap,zgap)>0, 'authored swept hull separation unproven')
    end end
end
check_authored_clearance()

-- Candidate regression: finite-action varied-dt continuity while broadside bolts fire.
local function check_continuity()
    for i = 1, 3000 do
        local dt = ({0.016, 0.033, 0.1, 0.2})[(i % 4) + 1]
        local old = {}
        for _, caps in ipairs({ClonediversCisFleet.friendly_caps, ClonediversCisFleet.enemy_caps}) do
            for _, c in ipairs(caps) do old[c] = {c.x,c.y,c.z,c.yaw} end
        end
        run(1, dt)
        for c,p in pairs(old) do
            check(c.rx == 0 and c.ry == 0, 'discrete recoil returned')
            local distance = math.sqrt((c.x-p[1])^2+(c.y-p[2])^2+(c.z-p[3])^2)
            check(distance <= 1.4 * dt + 0.000001, 'capital pose discontinuity')
            check(math.abs(c.yaw-p[4]) <= 0.00155*dt+0.000001, 'capital yaw discontinuity')
        end
    end
end
check_continuity()

-- 3. Transition teardown
game = 6
run(1)
check(destroyed == 41 and ClonediversCisFleet.count == 0, 'prepare transition cleanup failed')

-- 4. Surface mission skybox battle (45 pooled units) + Item #7 array & hash orbital_origins contract
game = 4
available = false
run(40)
check(spawned == 41, 'spawned unavailable surface resources')

available = true
run(2)
check(spawned == 41 + 45 and ClonediversCisFleet.count == 45 and ClonediversCisFleet.scene == 'surface',
    'surface skybox formation missing or wrong size')

check_authored_clearance()
check_continuity()
local orig = ClonediversCisFleet.orbital_origins
check(#orig.friendly == 2 and #orig.enemy == 5, 'expected 2 friendly and 5 enemy orbital_origins')

local acclamators = 0
for _,row in ipairs(ClonediversCisFleet.units) do
    if row.hex == '1d3164c519d7b0c1' then acclamators = acclamators + 1 end
end
check(acclamators == 1 and orig.friendly[2].kind == 'acclamator', 'surface duplicate or missing origin')
local expected_friendly = {
    { -560.0,  620.0,  820.0, 'venator' },
    { -920.0,  880.0, 1080.0, 'acclamator' },
}
local expected_enemy = {
    {  760.0,  -720.0,  980.0, 'lucrehulk' },
    {  560.0,  -320.0,  800.0, 'providence' },
    {  180.0,  -820.0,  840.0, 'providence' },
    { 1250.0,   600.0, 1180.0, 'lucrehulk' },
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
check(spawned == spawns_at_surface_start and ClonediversCisFleet.count == 45,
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

-- 5b. Objective Skybox Capital-Ship Takedown set-piece (3 stages, zero spawn/destroy churn, >=2 surviving caps)
check(type(ClonediversCisFleet.trigger_takedown) == 'function', 'missing trigger_takedown API')
check(ClonediversCisFleet.trigger_takedown(1, 'outpost') == true, 'takedown #1 should start on surface')
check(ClonediversCisFleet.trigger_takedown(1, 'duplicate') == false, 'duplicate takedown seq must be rejected')
check(ClonediversCisFleet.takedown ~= nil and ClonediversCisFleet.takedown.cap.kind == 'providence',
    'Clones takedown #1 must target a CIS Providence escort before Lucrehulk flagships')
run(40, 0.1) -- 4.0s -> Stage 2 (listing + origins pruned + 1:1 caps[i].origin == origins[i] preserved)
check(#ClonediversCisFleet.enemy_caps == 4 and #ClonediversCisFleet.orbital_origins.enemy == 4,
    'doomed CIS cruiser must be withdrawn from enemy_caps and orbital_origins together in Stage 2')
for idx = 1, #ClonediversCisFleet.enemy_caps do
    check(ClonediversCisFleet.enemy_caps[idx].origin == ClonediversCisFleet.orbital_origins.enemy[idx],
        'Stage 2 1:1 menu_bridge origin index pairing broken at slot ' .. tostring(idx))
end
check(ClonediversCisFleet.last_shockwave == nil, 'shockwave must not fire before Stage 3 core detonation')
run(30, 0.1) -- 7.0s -> Stage 3 (core detonation + shockwave published)
check(ClonediversCisFleet.last_shockwave ~= nil and ClonediversCisFleet.last_shockwave.seq == 1
    and ClonediversCisFleet.last_shockwave.eta_s >= 1.2, 'Stage 3 must publish delayed shockwave metadata')
run(45, 0.1) -- 11.5s -> cruiser sunk & parked at HIDE_Z
check(ClonediversCisFleet.takedown == nil and ClonediversCisFleet.takedowns_completed == 1, 'takedown #1 did not complete')
check(#ClonediversCisFleet.enemy_caps == 4 and #ClonediversCisFleet.orbital_origins.enemy == 4,
    'completed takedown must leave 4 active enemy caps and origins')
check(spawned == spawns_at_surface_start and ClonediversCisFleet.count == 45,
    'capital takedown must use zero runtime spawn_unit/destroy_unit calls')
-- Drain remaining allowed takedowns (#2 and #3) via cumulative jump (simulating late joiner receiving seq=3 directly)
-- and verify both sequential takedowns execute and >= 2 enemy hulls always remain in formation
check(ClonediversCisFleet.trigger_takedown(3, 'extraction') == true, 'cumulative takedown jump to #3 should start #2 immediately')
check(ClonediversCisFleet.target_takedown_seq == 3 and ClonediversCisFleet.last_takedown_seq == 2,
    'cumulative jump to seq=3 must advance last_takedown_seq to 2 while queuing target_takedown_seq=3')
run(110, 0.1) -- finishes #2 and auto-engages #3!
check(ClonediversCisFleet.takedown ~= nil and ClonediversCisFleet.last_takedown_seq == 3,
    'completing #2 must automatically engage queued takedown #3')
run(110, 0.1) -- finishes #3
check(#ClonediversCisFleet.enemy_caps == 2 and #ClonediversCisFleet.orbital_origins.enemy == 2,
    '3 takedowns must leave exactly 2 surviving CIS capital ships')
check(ClonediversCisFleet.trigger_takedown(4, 'overflow') == false,
    'takedown #4 must be refused so skybox battle never empties out')

-- 6. Retire the first friendly hull one tick before an incoming streak
-- arrives. Determine the destination independently from the two widely
-- separated authored anchors, not from the implementation's target field.
local fleet = ClonediversCisFleet
local lost, survivor = fleet.friendly_caps[1], fleet.friendly_caps[2]
local function near_hull(x, y, hull)
    return (x-hull.ax)^2 + (y-hull.ay)^2 < 190^2
end
local incoming, outgoing, other, fading
for _ = 1, 100 do
    run(1)
    incoming, outgoing, other, fading = nil, nil, nil, nil
    for _, b in ipairs(fleet.bolts) do
        if b.row.active then
            if b.side == 'enemy' and near_hull(b.ex,b.ey,lost) and b.t+0.1 >= b.dur then incoming = b end
            if b.side == 'enemy' and near_hull(b.ex,b.ey,survivor) and b.t+0.1 < b.dur then other = b end
            if b.side == 'friendly' and near_hull(b.sx,b.sy,lost) and b.t+0.1 < b.dur then outgoing = b end
        end
    end
    for _, fl in ipairs(fleet.flashes) do
        if fl.timer > 0.1 and near_hull(fl.x,fl.y,lost) then fading = fl end
    end
    if incoming and outgoing and other and fading then break end
end
check(incoming and outgoing and other and fading, 'missing simultaneous destination-loss and source-loss controls')
local px,py,pz = incoming.ex,incoming.ey,incoming.ez
local departure, unaffected = outgoing.t, other.t
local ox,oy,oz = outgoing.ex,outgoing.ey,outgoing.ez
lost.row.unit.alive = false
run(1)
for _, fl in ipairs(fleet.flashes) do
    check(not fl.row.active or fl.x~=px or fl.y~=py or fl.z~=pz, 'impact appeared on a retired destination')
    check(not fl.row.active or not near_hull(fl.x,fl.y,lost), 'old flash remained on missing hull')
end
check(not incoming.row.active and not incoming.target and incoming.row.unit.position[3] == -25000,
      'cancelled effect not parked and detached')
check(outgoing.row.active and outgoing.t > departure, 'source loss cancelled an already launched effect')
check(other.row.active and other.t > unaffected and other.target == survivor.row,
      'array compaction changed an unrelated destination')
local function outgoing_arrived()
    for _, fl in ipairs(fleet.flashes) do
        if fl.row.active and fl.x==ox and fl.y==oy and fl.z==oz then return true end
    end
end
local arrived = false
for _ = 1, 4 do
    run(1)
    arrived = arrived or outgoing_arrived()
end
check(incoming.row.active and incoming.target == survivor.row and near_hull(incoming.ex,incoming.ey,survivor),
      'reused effect did not bind a fresh destination')
for _ = 1, 35 do
    run(1)
    arrived = arrived or outgoing_arrived()
end
check(arrived, 'launched effect lost its surviving destination after source loss')
check(#ClonediversCisFleet.friendly_caps == 1 and #ClonediversCisFleet.orbital_origins.friendly == 1,
    'dead friendly capital was not pruned from friendly_caps and orbital_origins')
for i = 1, 1 do
    local o = ClonediversCisFleet.orbital_origins.friendly[i]
    check(o[1] == o.x and o[2] == o.y and o[3] == o.z, 'post-prune orbital_origins array/hash desync')
end

-- Empty one side completely. Outgoing effects finish but no new launches
-- are possible. An expired or cancelled pool entry owns no target.
survivor.row.unit.alive = false
run(50)
for _, pool in ipairs({fleet.bolts, fleet.flashes}) do
    for _, fx in ipairs(pool) do
        check(not fx.row.active and not fx.target and fx.row.unit.position[3] == -25000,
              'empty formation retained an effect or destination')
    end
end
check(spawned == spawns_at_surface_start, 'cancellation increased the pool')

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
check(ClonediversCisFleet.scene == 'surface' and ClonediversCisFleet.count == 23,
    'surface fallback formation failed: ' .. tostring(ClonediversCisFleet.count))
check(#ClonediversCisFleet.orbital_origins.friendly == 2 and #ClonediversCisFleet.orbital_origins.enemy == 5,
    'surface fallback orbital_origins count mismatch')
for _, group in ipairs({ClonediversCisFleet.orbital_origins.friendly, ClonediversCisFleet.orbital_origins.enemy}) do
    for _, o in ipairs(group) do
        check(o.kind == 'providence', 'fallback kind not actual Providence')
        check(o[1] == o.x, 'fallback array/hash desync')
    end
end
custom_filter = nil

-- 8. Direct return to ship (same world) cleans surface orbital_origins and rearms ship
local destroyed_before_ship_return = destroyed
game = 3
run(35)
check(destroyed == destroyed_before_ship_return + 23 and ClonediversCisFleet.count == 41,
    'did not rearm cleanly on return to ship')
check(ClonediversCisFleet.scene == 'ship' and #ClonediversCisFleet.orbital_origins.friendly == 0,
    'failed to clear surface orbital_origins on return to ship')

-- Recycle the same world handle after an abrupt loss on alternate missions.
for cycle = 1, 64 do
    local start, retired = spawned, destroyed
    game = 4
    run(35)
    check(fleet.scene == 'surface' and fleet.count == 45 and spawned == start + 45)
    check(destroyed == retired + 41 and #fleet.orbital_origins.enemy == 5)
    if cycle % 2 == 0 then
        worlds = {}
        run(2)
        check(not fleet.world and fleet.count == 0 and destroyed == retired + 41)
        worlds = {world}
    else
        retired = retired + 45
    end
    game = 3
    run(35)
    check(fleet.scene == 'ship' and fleet.count == 41 and spawned == start + 86)
    check(destroyed == retired + 41 and not next(fleet.orbital_origins.enemy)
        and not next(fleet.orbital_origins.friendly))
end

-- 9. Shutdown cleanup and return preservation
local total_spawned_before_shutdown = spawned
local destroyed_before_shutdown = destroyed
local old_bolts, old_flashes = fleet.bolts, fleet.flashes
local a, b = shutdown('marker')
check(a == 'shutdown' and b == 'marker' and destroyed == destroyed_before_shutdown + 41,
    'shutdown cleanup or returns failed')
for _, pool in ipairs({old_bolts, old_flashes}) do
    for _, fx in ipairs(pool) do check(not fx.target, 'retired scene retained a destination') end
end
run(40)
check(spawned == total_spawned_before_shutdown, 'respawned after shutdown')
for _,row in ipairs(ClonediversCisFleet.units) do check(row.hex~='1d3164c519d7b0c1','Acclamator retained after shutdown') end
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

ClonediversCisFleet = nil
update, shutdown = function() return 'original', nil, 'marker' end, function() end
local real_alive, throw_once = stingray.Unit.alive, true
stingray.Unit.alive = function(unit)
    if throw_once then throw_once = false; error('first alive read') end
    return real_alive(unit)
end
before_spawn, before_destroy = spawned, destroyed
check(dofile(source) == true, 'alive fault fixture load')
run(40)
check(not throw_once and spawned == before_spawn + 1 and destroyed == before_destroy + 1, 'provisional handle leaked')
check(not next(ClonediversCisFleet.orbital_origins.friendly) and not next(ClonediversCisFleet.orbital_origins.enemy))
shutdown()
check(destroyed == before_destroy + 1, 'duplicate provisional destroy')
stingray.Unit.alive = real_alive

print('Isolated single-Acclamator fleet: ship+surface battle, array+hash orbital_origins, world-loss/dead-cap pruning, 30-min zero-leak pool, fallbacks, and lifecycle tests PASSED')

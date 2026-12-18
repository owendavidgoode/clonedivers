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

local original_update, original_shutdown = update, shutdown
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

-- Supported reference APIs are mocked here; no game, hooks or memory.
local REF = '0c6567f9e37920e1'
local native, camera_identity, query_fault, unstable, include_owned = {}, true, false, false, true
local query_calls, serial = 0, 0
local function replacement(count)
    local result = {}
    for i = 1, count or 4 do serial = serial + 1; result[i] = {alive=true, serial=serial} end
    return result
end
native = replacement(4)
local vector = stingray.Vector3
stingray.Vector3 = setmetatable({x=function(v) return v[1] end, y=function(v) return v[2] end,
    z=function(v) return v[3] end}, {__call=function(_, ...) return vector(...) end})
local camera_x = 7
stingray.Matrix4x4.translation = function(p) return p.position end
stingray.Matrix4x4.x = function(p) return p.right end
stingray.Matrix4x4.y = function(p) return p.forward end
stingray.Matrix4x4.z = function(p) return p.up end
stingray.World.debug_camera_pose = function()
    return {position=camera_identity and {0,0,0} or {camera_x,13,21},
            right={1,0,0},forward={0,1,0},up={0,0,1}}
end
stingray.Unit.id = function() error('Unit.id must not be used') end
stingray.World.units_by_resource = function(_, id)
    id_ok(id); check(id.hex==REF,'unexpected reference resource'); query_calls=query_calls+1
    if query_fault then error('reference API fixture fault') end
    local output = {}
    for _,u in ipairs(native) do output[#output+1] = unstable and {alive=true} or u end
    if include_owned then
        for _,row in ipairs(ClonediversCisFleet.units) do
            if row.hex==REF and row.unit.alive then output[#output+1]=row.unit end
        end
    end
    return output
end
local function mode() return ClonediversCisFleet.bridge_lifecycle.mode end
local function count() return ClonediversCisFleet.count end
local function fresh()
    game=0;run(2);query_fault=false;unstable=false;include_owned=true
    native=replacement(4);camera_identity=false;camera_x=7;custom_filter=nil
    game=3;run(45)
    check(count()==41 and mode()=='tracking','fresh bridge failed')
end

-- Startup identity does not arm or prevent the ordinary three-second creation.
run(45)
check(count()==41 and mode()=='unarmed','startup identity suppressed the bridge')
camera_identity=false;run(10)
check(mode()=='tracking' and ClonediversCisFleet.bridge_lifecycle.references==4,'reference baseline not armed')
local baseline_spawn, baseline_destroy=spawned,destroyed
local q0=query_calls
for i=1,100 do camera_x=i%11+1;run(1)end
check(spawned==baseline_spawn and destroyed==baseline_destroy and count()==41,'camera orbit rebuilt formation')
check(query_calls-q0<=82,'reference polling exceeded four Hz')
-- Camera identity alone is never a transit detector.
camera_identity=true;run(20)
check(count()==41 and spawned==baseline_spawn,'camera-only change suppressed fleet')
camera_identity=false;run(5)
-- Partial disappearance refreshes a qualified baseline without hiding anything.
native[1]=replacement(1)[1];run(5)
check(count()==41 and spawned==baseline_spawn and mode()=='tracking','partial loss hid fleet')
-- Simultaneous generation replacement retires only our 41 cosmetic units.
native=replacement(4);camera_identity=true;run(5)
check(count()==0 and destroyed==baseline_destroy+41 and mode()=='retired','replacement did not retire formation')
run(120)
check(count()==0 and spawned==baseline_spawn,'respawned during identity-camera cinematic')
-- Resource count is already nonzero, but only the stable bridge camera resumes it.
camera_identity=false;run(20)
check(count()==0 and mode()=='settling','resumed before stable camera interval')
run(20)
check(count()==41 and spawned==baseline_spawn+41 and mode()=='tracking','arrival did not rebuild once')
check(ClonediversCisFleet.bridge_lifecycle.generation==1,'generation evidence lost')
-- Repeated travel uses fixed-size pools/reference sets, without runtime growth.
local function single_acclamator()
    local found
    for _,row in ipairs(ClonediversCisFleet.units) do
        if row.hex == '1d3164c519d7b0c1' then
            check(not found and row.unit.alive, 'duplicate or stale Acclamator')
            found = row.unit
        end
    end
    return assert(found, 'missing Acclamator on arrival')
end
local escort = single_acclamator()
for trip=2,11 do
    native=replacement(4);camera_identity=true;run(45)
    check(count()==0 and not escort.alive,'repeated transit retained escort')
    camera_identity=false;run(40)
    check(count()==41 and mode()=='tracking','repeated arrival not restored')
    escort = single_acclamator()
    check(spawned-destroyed==41,'repeated lifecycle leaked units')
    check(ClonediversCisFleet.bridge_lifecycle.references==4,'reference set grew')
    check(ClonediversCisFleet.bridge_lifecycle.generation==trip,'generation counter incorrect')
end
-- Empty/unstable reference data conservatively preserves current behavior.
local held=spawned
native={};run(10)
check(count()==41 and spawned==held and mode()=='unarmed','empty census permanently hid fleet')
native=replacement(4);unstable=true;run(10)
check(count()==41 and mode()=='unarmed','ambiguous equality hid fleet')
unstable=false;run(10);check(mode()=='tracking','did not rearm after ambiguity')
-- A census gap alone never proves travel. Returning original handles must
-- leave the formation intact, even when the camera is still identity.
fresh()
local saved, kept = native, spawned
camera_identity=true;native={};run(2,0.25)
native=saved;run(2,0.25)
check(count()==41 and spawned==kept,'transient empty census triggered travel')
-- A partial loss breaks the simultaneous-disappearance condition.
native={saved[1]};run(1,0.25)
native=replacement(4);run(1,0.25)
check(count()==41 and spawned==kept,'partial reference loss triggered travel')

-- On an ordinary camera, a sparse sample disarms tracking as before.
fresh()
local normal = spawned
camera_identity=true;native={};run(1,0.25)
camera_identity=false;run(1,0.25)
native=replacement(4);run(1,0.25)
check(count()==41 and spawned==normal and mode()=='tracking','gap retained stale references after camera recovery')

-- A cut can arrive in stages. Neither sparse sample is a replacement
-- set. Once four new references agree in both reads, retire exactly once.
fresh()
local pre_cut = spawned
camera_identity=true;native={};run(1,0.25)
native=replacement(2);run(1,0.25)
check(count()==41 and spawned==pre_cut,'sparse observations alone suppressed the fleet')
native[3],native[4]=replacement(1)[1],replacement(1)[1];run(1,0.25)
check(count()==0 and mode()=='retired',
      'lost the outgoing generation during a sparse cut: '..count()..' units in '..mode())
run(16,0.25)
check(count()==0 and spawned==pre_cut,'sparse cut rebuilt during the cinematic')
camera_identity=false;run(12,0.25)
check(count()==0 and mode()=='settling','sparse cut credited time before stable arrival')
run(1,0.25)
check(count()==41 and spawned==pre_cut+41 and ClonediversCisFleet.bridge_lifecycle.generation==1,
      'sparse cut did not yield a single settled replacement')

-- A retired render handle can be reused by a new native reference.
-- The old row no longer owns it, including during formation teardown.
fresh()
local old_row = ClonediversCisFleet.friendly_caps[1].row
old_row.unit.alive=false;run(1,0)
check(old_row.retired,'missing retired-handle precondition')
local reused, stamp = old_row.unit, {101,102,103}
reused.alive,reused.resource,reused.position=true,REF,stamp
native=replacement(3);native[4]=reused
camera_identity=true;run(1,0.25)
check(count()==0 and mode()=='retired',
      'retired row hid a replacement reference: '..count()..' units in '..mode())
check(reused.alive and reused.position==stamp,'teardown touched a reused native reference')
camera_identity=false;run(13,0.25)
check(count()==41 and mode()=='tracking','reused reference blocked settled arrival')

-- A parked renderer can disappear between salvos. If its handle is
-- recycled, neither an impact nor scene cleanup may touch the new unit.
fresh()
local parked
for _,fl in ipairs(ClonediversCisFleet.flashes) do
    if fl.timer==0 and not fl.row.active then parked=fl.row.unit;break end
end
check(parked,'missing parked impact control')
parked.alive=false;run(1,0)
local parked_stamp = {104,105,106}
parked.alive,parked.position=true,parked_stamp
local pre_salvo = spawned
run(90,0.1)
local moved=parked.position~=parked_stamp
game=0;run(1)
check(not moved and parked.alive and spawned==pre_salvo,
      'parked renderer reuse: moved='..tostring(moved)..', destroyed='..tostring(not parked.alive))
fresh()

-- A truncated API result disables only the heuristic; loops remain bounded.
native=replacement(257);run(10)
check(count()==41 and mode()=='unsupported','truncation hid fleet')
-- An observer exception after retirement must restore ordinary formation.
fresh();native=replacement(4);camera_identity=true;run(5)
check(count()==0,'fault precondition not retired')
query_fault=true;run(45)
check(count()==41 and mode()=='unsupported','observer error permanently hid retired fleet')
check(not ClonediversCisFleet.status:find('stopped:',1,true),'observer error stopped the mod')
-- Nonfinite camera values are unsupported, not an infinite cinematic wait.
fresh();camera_x=0/0;run(10)
check(count()==41 and mode()=='unsupported','nonfinite camera hid fleet')
-- Owned alternate Venators must be identifiable in both reference queries.
fresh();game=0;run(2);custom_filter=function(h)return h~='7dcb6f44af36ada1'end
include_owned=false;game=3;run(45)
check(count()==41 and mode()=='unsupported','owned exclusion ambiguity hid fleet')
-- Surface scene and orbital origin behavior remain under the original lifecycle.
include_owned=true;custom_filter=nil;game=4;run(45)
check(count()==45 and ClonediversCisFleet.scene=='surface','surface formation changed')
check(#ClonediversCisFleet.orbital_origins.friendly==2 and #ClonediversCisFleet.orbital_origins.enemy==5,'surface origins changed')
game=3;native=replacement(4);camera_identity=false;run(45)
check(count()==41 and #ClonediversCisFleet.orbital_origins.friendly==0,'return from surface changed')
-- Same-state world replacement discards reference state; no stale-world dereference.
local old_units=ClonediversCisFleet.units
world={};worlds={world};native=replacement(4);run(45)
check(count()==41 and mode()=='tracking','world replacement did not rearm')
check(ClonediversCisFleet.bridge_lifecycle.generation==0,'world replacement kept stale reference generation')
-- A one-second update ending at the first valid camera observation cannot
-- count the preceding cinematic second toward the arrival interval.
native=replacement(4);camera_identity=true;run(6,1)
check(count()==0 and mode()=='retired','coarse travel precondition')
camera_identity=false;run(3,1)
check(count()==0 and mode()=='settling','credited time before the first stable camera sample')
run(1,1)
check(count()==41 and mode()=='tracking','missed three full observed arrival seconds')

-- At a confirmed cut, arrival checks must keep running even when the
-- cinematic ends before the ordinary new-scene warmup would have elapsed.
native=replacement(4);camera_identity=true;run(1,0.25)
check(count()==0 and mode()=='retired','short travel precondition')
camera_identity=false;run(12,0.25)
check(count()==0 and mode()=='settling','short travel settled early')
run(1,0.25)
check(count()==41 and mode()=='tracking','short travel applied a second warmup')

-- A known retired formation is not an unarmed startup. Missing reference
-- results during the identity-camera interval must not create a new fleet.
native=replacement(4);camera_identity=true;run(1,0.25)
check(count()==0 and mode()=='retired','sparse travel precondition')
local before_sparse=spawned
native={};run(16,0.25)
check(count()==0 and mode()=='retired' and spawned==before_sparse,'empty census revived a retired fleet in transit')
native=replacement(2);run(4,0.25)
check(count()==0 and mode()=='retired' and spawned==before_sparse,'partial census revived a retired fleet in transit')
native=replacement(4);camera_identity=false;run(8,0.25)
check(count()==0 and mode()=='settling','sparse arrival settled early')
camera_identity=true;native=replacement(1);run(1,0.25)
check(count()==0 and mode()=='retired','interrupted arrival revived fleet')
native=replacement(4);camera_identity=false;run(12,0.25)
check(count()==0 and mode()=='settling','interrupted arrival kept stale timing')
run(1,0.25)
check(count()==41 and mode()=='tracking' and spawned==before_sparse+41,'sparse arrival missed a single rebuild')

-- Post-cut sparse live-camera race (N2): after a long transit, returning with
-- fewer than four candidates must not immediately respawn, and must still
-- require three observed stable seconds once all four references appear.
fresh()
local before_long_sparse=spawned
native=replacement(4);camera_identity=true;run(1,0.25)
check(count()==0 and mode()=='retired','long-transit sparse precondition')
run(16,0.25)
camera_identity=false;native=replacement(2);run(1,0.25)
check(count()==0 and mode()=='retired' and spawned==before_long_sparse,
      'long transit sparse live camera immediately respawned fleet')
native=replacement(4);run(12,0.25)
check(count()==0 and mode()=='settling','long transit 2->4 arrival settled early')
run(1,0.25)
check(count()==41 and mode()=='tracking' and spawned==before_long_sparse+41,
      'long transit 2->4 arrival missed a single settled rebuild')

-- Short transition with an immediate sparse poll must also stay retired and
-- verify three full stable seconds after four references arrive.
fresh()
local before_short_sparse=spawned
native=replacement(4);camera_identity=true;run(1,0.25)
camera_identity=false;native=replacement(2);run(1,0.25)
check(count()==0 and mode()=='retired','short transit sparse poll disarmed waiting state')
native=replacement(4);run(12,0.25)
check(count()==0 and mode()=='settling','short transit 2->4 arrival spawned at ordinary warmup')
run(1,0.25)
check(count()==41 and mode()=='tracking' and spawned==before_short_sparse+41,
      'short transit 2->4 arrival did not rebuild after three stable seconds')

-- Permanently sparse live-camera samples after a confirmed cut fall back after
-- an observed three-second grace (both fine and coarse steps), then can rearm.
fresh()
local before_perm_sparse=spawned
native=replacement(4);camera_identity=true;run(1,0.25)
run(16,0.25)
camera_identity=false;native=replacement(2);run(12,0.25)
check(count()==0 and mode()=='retired' and spawned==before_perm_sparse,
      'persistent sparse fell back before three observed seconds')
run(1,0.25)
check(count()==41 and mode()=='unarmed' and spawned==before_perm_sparse+41,
      'persistent sparse did not fall back after three-second grace')
native=replacement(4);run(1,0.25)
check(count()==41 and mode()=='tracking' and spawned==before_perm_sparse+41,
      'persistent sparse fallback did not rearm cleanly')

fresh()
native=replacement(4);camera_identity=true;run(6,1)
check(count()==0 and mode()=='retired','coarse sparse precondition')
camera_identity=false;native=replacement(2);run(3,1)
check(count()==0 and mode()=='retired','coarse sparse credited preceding cinematic second')
run(1,1)
check(count()==41 and mode()=='unarmed','coarse persistent sparse missed bounded fallback')

-- Sparse dip during settling clears stale stability progress without immediate
-- respawn, and flapping 4/2 samples still hit the bounded fallback.
fresh()
local before_dip=spawned
native=replacement(4);camera_identity=true;run(1,0.25)
run(16,0.25)
camera_identity=false;native=replacement(4);run(8,0.25)
check(count()==0 and mode()=='settling','settling dip precondition')
native=replacement(2);run(1,0.25)
check(count()==0 and mode()=='retired' and spawned==before_dip,
      'sparse dip during settling immediately respawned fleet')
native=replacement(4);run(12,0.25)
check(count()==0 and mode()=='settling','sparse dip during settling kept stale stable timing')
run(1,0.25)
check(count()==41 and mode()=='tracking' and spawned==before_dip+41,
      'recovery after settling sparse dip missed single rebuild')

fresh()
local before_flap=spawned
native=replacement(4);camera_identity=true;run(1,0.25)
run(16,0.25)
camera_identity=false
for _=1,12 do
    native=replacement(4);run(1,0.25)
    native=replacement(2);run(1,0.25)
end
check(count()==0 and mode()=='retired' and spawned==before_flap,
      'flapping 4/2 fell back before bounded sparse grace')
native=replacement(4);run(1,0.25)
native=replacement(2);run(1,0.25)
check(count()==41 and mode()=='unarmed' and spawned==before_flap+41,
      'flapping 4/2 caused indefinite blackout')

-- Camera interruption during sparse grace resets the grace window cleanly.
fresh()
local before_cam_int=spawned
native=replacement(4);camera_identity=true;run(1,0.25)
run(16,0.25)
camera_identity=false;native=replacement(2);run(12,0.25)
check(count()==0 and mode()=='retired','camera interruption precondition')
camera_identity=true;run(1,0.25)
check(count()==0 and mode()=='retired','camera interruption during sparse grace revived fleet')
camera_identity=false;run(12,0.25)
check(count()==0 and mode()=='retired' and spawned==before_cam_int,
      'camera interruption carried stale sparse grace timing')
run(1,0.25)
check(count()==41 and mode()=='unarmed' and spawned==before_cam_int+41,
      'camera interruption blocked bounded sparse fallback')

-- A short full census breaks consecutive sparse time. Neither the preceding
-- sparse interval nor the incomplete full arrival can qualify a rebuild.
fresh()
native=replacement(4);camera_identity=true;run(17,0.25)
camera_identity=false;native=replacement(2);run(12,0.25)
native=replacement(4);run(4,0.25)
native=replacement(2);run(1,0.25)
check(count()==0 and mode()=='retired','single dip reused stale sparse grace')

-- Repeated brief camera dropouts cannot keep a sparse live bridge empty.
fresh()
native=replacement(4);camera_identity=true;run(17,0.25)
native=replacement(2)
for _=1,6 do
    camera_identity=false;run(5,0.25)
    camera_identity=true;run(1,0.25)
end
camera_identity=false;run(1,0.25)
check(count()==41,'camera flicker starved sparse fallback')

-- Mostly full arrivals with occasional gaps also need a bounded fallback.
fresh()
native=replacement(4);camera_identity=true;run(17,0.25)
camera_identity=false
for _=1,3 do
    native=replacement(2);run(1,0.25)
    native=replacement(4);run(10,0.25)
end
check(count()==41,'mostly full but intermittent census starved fallback')

-- Reset (world replacement) and ordinary sparse startup/tracking controls.
fresh()
native=replacement(4);camera_identity=true;run(1,0.25)
run(16,0.25)
camera_identity=false;native=replacement(2);run(4,0.25)
check(count()==0 and mode()=='retired','reset sparse precondition')
world={};worlds={world};run(1,0.25)
check(count()==41 and mode()=='unarmed' and ClonediversCisFleet.bridge_lifecycle.generation==0,
      'world reset during sparse grace did not clear waiting state')

game=0;run(2);native=replacement(2);camera_identity=false;game=3;run(45)
check(count()==41 and mode()=='unarmed','ordinary sparse startup was delayed or suppressed')
fresh()
local held_sparse=spawned
native=replacement(2);run(1,0.25)
check(count()==41 and spawned==held_sparse and mode()=='unarmed',
      'ordinary sparse tracking control did not preserve formation')
fresh()

-- Lose an effect before its destination expires. Zero elapsed time isolates
-- renderer loss from ordinary expiration and endpoint cancellation.
local fleet=ClonediversCisFleet
local flash, streak
for _=1,80 do
    run(1)
    for _,fl in ipairs(fleet.flashes) do if fl.timer>0.1 then flash=fl;break end end
    for _,b in ipairs(fleet.bolts) do if b.row.active then streak=b;break end end
    if flash and streak then break end
end
check(flash and streak,'missing active effect controls')
local fighter=fleet.fighters[1].row.unit
local hull=fleet.friendly_caps[1].row.unit
flash.row.unit.alive=false
run(1,0)
check(not flash.target and not flash.row.active and flash.timer==0,'dead impact renderer retained a destination')
fighter.alive,hull.alive,streak.row.unit.alive=false,false,false
run(1,0)
check(not streak.target and not streak.row.active,'dead moving effect retained a destination')
local retired={flash.row.unit,streak.row.unit,fighter,hull}
local marker={0,0,0}
for _,u in ipairs(retired) do u.alive,u.position=true,marker end

-- One remaining renderer must receive the last valid impact of every
-- update, even when a dead row would have won round-robin selection.
local survivor
for _,fl in ipairs(fleet.flashes) do
    if fl~=flash and not survivor then survivor=fl
    elseif fl~=flash then fl.row.unit.alive=false end
end
local before,arrivals=spawned,0
for _=1,120 do
    local expected
    for _,b in ipairs(fleet.bolts) do
        if b.row.active and b.target and b.target.active and b.t+0.05>=b.dur then expected=b end
    end
    run(1,0.05)
    if expected then
        arrivals=arrivals+1
        check(survivor.row.active and survivor.x==expected.ex and survivor.y==expected.ey and survivor.z==expected.ez,
              'dead impact slot swallowed an arrival while a renderer survived')
    end
end
check(arrivals>=6 and spawned==before,'insufficient arrivals or unbounded pool replacement')
game=0;run(1)
for _,u in ipairs(retired) do
    check(u.alive and u.position==marker,'a retired handle was moved or destroyed after reuse')
end
fresh()

-- Abort during transit or arrival and reuse the same bridge world immediately.
for cycle=1,64 do
    local before_abort=spawned
    native=replacement(4);camera_identity=true;run(1,0.25)
    if cycle%2==0 then
        camera_identity=false;native=replacement(4);run(2,0.25)
        check(mode()=='settling','arrival did not start')
    end
    check(count()==0 and spawned==before_abort,'formation survived transit')
    game=0;run(1)
    native=replacement(4);camera_identity=false;game=3;run(45)
    check(count()==41 and mode()=='tracking' and spawned==before_abort+41,
          'redeployment did not produce exactly one bridge formation')
end

-- Shutdown during retirement stays stopped and preserves original return values.
native=replacement(4);camera_identity=true;run(5);check(count()==0,'shutdown precondition')
local spawns_before=spawned
local a,b=shutdown('marker')
check(a=='shutdown' and b=='marker','shutdown return changed')
run(45);check(spawned==spawns_before and count()==0,'shutdown respawned retired scene')

-- A transition can interrupt the read-only world census. Never retry a
-- destructor, even when the next ownership check is also interrupted.
local function teardown(scene, exiting, faults, gone, reject)
    local app, api = stingray.Application, stingray.World
    local read, destroy = app.worlds, api.destroy_unit
    update, shutdown, ClonediversCisFleet = original_update, original_shutdown, nil
    game, camera_identity, native = scene, false, replacement(4)
    check(dofile(source), 'teardown fixture load')
    run(45)
    local n, prior = count(), destroyed
    check(n==(scene==3 and 41 or 45), 'teardown formation incomplete')
    local reads, calls, attempted = 0, 0, {}
    app.worlds=function()
        reads=reads+1
        if faults[reads] then
            error('world census interrupted')
        end
        return gone and {} or read()
    end
    api.destroy_unit=function(w,u)
        calls=calls+1
        check(not attempted[u], 'repeated destruction')
        attempted[u]=true
        if reject and calls==1 then error('destructor interrupted') end
        return destroy(w,u)
    end
    if exiting then
        local a,b=shutdown('done')
        check(a=='shutdown' and b=='done','shutdown result changed')
    else game=0;run(1) end
    shutdown('again')
    app.worlds,api.destroy_unit=read,destroy
    local origins=ClonediversCisFleet.orbital_origins
    check(count()==0 and not ClonediversCisFleet.world and #origins.friendly+#origins.enemy==0,
          'former formation still published')
    print('retire scene='..scene..' reads='..reads..' attempts='..calls..' released='..(destroyed-prior)..'/'..n)
    return reads,calls,destroyed-prior
end
local a1,b1,c1=teardown(3,false,{true},false,false)
local a2,b2,c2=teardown(4,true,{true},false,false)
local a3,b3,c3=teardown(4,false,{true},true,false)
local a4,b4,c4=teardown(3,true,{true,true},false,false)
local a5,b5,c5=teardown(3,false,{[2]=true},false,true)
local a6,b6,c6=teardown(3,false,{},true,false)
local a7,b7,c7=teardown(3,false,{true,false,true},false,true)
check(a1==2 and b1==41 and c1==41 and a2==2 and b2==45 and c2==45,'recoverable census stranded render units')
check(a3==2 and b3==0 and c3==0 and a4==2 and b4==0 and c4==0,'unconfirmed world touched')
check(a5==3 and b5==41 and c5==40,'replayed a destructor or stranded its peers')
check(a6==1 and b6==0 and c6==0,'retried a confirmed missing world')
check(a7==3 and b7==1 and c7==0,'retried more than once in one teardown')
print('PASS bridge lifecycle candidate: startup/orbit, camera-only and partial ambiguity, same-world replacement, stable-camera arrival, eleven trips/zero growth, API fallback/errors, ownership exclusion, surface/world cleanup and return preservation')

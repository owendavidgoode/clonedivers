-- HD2-Addon: mods/clonedivers/cis_fleet
-- Included only in the Clones all-droids/mixed-droids appearance shard.
-- Cosmetic scene units; no damage, AI director, or network spawn calls.
if rawget(_G, 'ClonediversCisFleet') then return true end
local s = assert(rawget(_G, 'stingray'), 'Stingray is unavailable')
local ffi = require('ffi')
pcall(ffi.cdef, [[
typedef struct { uint32_t size, bridge, sdk, ready; const char* build; const char* logs; } ClonesFleetInfo;
int hellforge_lua_info(ClonesFleetInfo*);
uint32_t hellforge_lua_game_state(void);
void* hellforge_lua_mod(const char*);
void hellforge_lua_log(void*, const char*);
]])
local dll = os.getenv('HELLFORGE_MODLOADER')
if not dll then return true end
local hf = ffi.load(dll)
local info = ffi.new('ClonesFleetInfo')
info.size = ffi.sizeof(info)
if hf.hellforge_lua_info(info) == 0 or info.build == nil or ffi.string(info.build) ~= '25480438'
    or info.bridge < 3 or info.sdk < 16 then return true end
local mod = hf.hellforge_lua_mod('clonedivers.cis-fleet')
if mod == nil then return true end
local state = {revision='0.1.0', status='waiting', units={}, count=0, world=nil, elapsed=0}
rawset(_G, 'ClonediversCisFleet', state)
local function log(text)
    state.status = text
    hf.hellforge_lua_log(mod, text)
end
-- IdString64 values from Stingray are frame-temporary; retain hex strings only.
local capital_hex, fighter_hex = '0f3f333c23700d53', 'bb81ac6eceb5273a'
local formations = {
    {-850,1800,-220,-1.0}, {500,1400,-150,1.15}, {1500,2600,-300,2.4},
}
local function world_exists(world)
    if not world then return false end
    for _, current in ipairs(s.Application.worlds()) do if current == world then return true end end
    return false
end
local function clear()
    -- Never dereference units from a world the engine has already destroyed.
    if world_exists(state.world) then
        for _, row in ipairs(state.units) do
            if s.Unit.alive(row.unit) then s.World.destroy_unit(state.world,row.unit) end
        end
    end
    state.units, state.world, state.count = {}, nil, 0
end
local function spawn(world, resource, x,y,z, angle, orbit)
    local pose=s.Matrix4x4.from_quaternion_position(s.Quaternion.axis_angle(s.Vector3(0,0,1),angle),s.Vector3(x,y,z))
    local unit=s.World.spawn_unit(world,resource,pose)
    assert(unit and s.Unit.alive(unit), 'CIS scenery spawn failed')
    state.units[#state.units+1]={unit=unit,orbit=orbit}
    state.count=#state.units
    -- Lua node numbers are one-based. Native UnitNodeWorldPosition uses zero.
    assert(s.Unit.num_scene_graph_items(unit)>0, 'CIS scenery has no root')
end
local last_state, settle, poll = 0, 0, 0
local dead = false
local function tick(dt)
    if dead then return end
    dt=tonumber(dt) or 0
    if dt < 0 or dt > 1 then dt=0 end
    state.elapsed=state.elapsed+dt
    local game=hf.hellforge_lua_game_state()
    if game ~= 3 then
        if state.world then clear();log('scene cleared on ship exit') end
        last_state,settle,poll=game,0,0
        return
    end
    if last_state ~= 3 then settle=0;last_state=3 end
    settle=settle+dt
    if settle < 3 then return end
    poll=poll+dt
    if poll < .1 then return end
    poll=0
    local world=s.Application.main_world()
    if not world or not world_exists(world) then return end
    if state.world and state.world ~= world then clear();settle=0;return end
    if not state.world then
        local capital=s.IdString64.from_hex(capital_hex)
        local fighter=s.IdString64.from_hex(fighter_hex)
        -- can_get checks the engine resource manager; never spawn an unavailable resource.
        if not s.Application.can_get('unit',capital) or not s.Application.can_get('unit',fighter) then return end
        state.world=world
        for _,p in ipairs(formations) do spawn(world,capital,p[1],p[2],p[3],p[4]) end
        for i=1,6 do
            local phase=(i-1)*math.pi/3
            spawn(world,fighter,math.cos(phase)*450,800+math.sin(phase)*180,-45+i*8,phase,i)
        end
        log('ship formation ready: 3 Providence, 6 Vulture units')
    end
    for _,row in ipairs(state.units) do
        if row.orbit and s.Unit.alive(row.unit) then
            local phase=(row.orbit-1)*math.pi/3+state.elapsed*.035
            s.Unit.set_local_position(row.unit,1,s.Vector3(math.cos(phase)*450,800+math.sin(phase)*180,-45+row.orbit*8))
            s.Unit.set_local_rotation(row.unit,1,s.Quaternion.axis_angle(s.Vector3(0,0,1),-phase))
            s.World.update_unit(world,row.unit)
        end
    end
end
local previous=rawget(_G,'update')
if type(previous) ~= 'function' then log('stopped: no update callback');return true end
-- Preserve every original return value: pcall must remain the final argument.
rawset(_G,'update',function(dt,...)
    local function finish(ok,...)
        if not ok then error((...),0) end
        local fine,err=pcall(tick,dt)
        if not fine then dead=true;pcall(clear);log('stopped: '..tostring(err)) end
        return ...
    end
    return finish(pcall(previous,dt,...))
end)
local shutdown=rawget(_G,'shutdown')
if type(shutdown)=='function' then rawset(_G,'shutdown',function(...) dead=true;pcall(clear);return shutdown(...) end) end
log('waiting for Clones ship scene')
return true

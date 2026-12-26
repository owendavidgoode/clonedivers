-- HD2-Addon: mods/clonedivers/cis_fleet
-- Included in Clones droid appearance shards and Empire skybox vista shards.
-- Cosmetic scene render units; zero EntityManager gameplay entities, damage, or network calls.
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

local state = {
    revision = '0.5.0',
    faction = 'clones',
    status = 'waiting',
    units = {},
    count = 0,
    world = nil,
    scene = nil,
    elapsed = 0,
    friendly_caps = {},
    enemy_caps = {},
    fighters = {},
    bolts = {},
    flashes = {},
    orbital_origins = { friendly = {}, enemy = {} },
    takedown = nil,
    last_takedown_seq = 0,
    takedowns_completed = 0,
    last_shockwave = nil,
}
rawset(_G, 'ClonediversCisFleet', state)
rawset(_G, 'ClonediversEmpireFleet', state)
local bridge_watch

local function log(text)
    state.status = text
    hf.hellforge_lua_log(mod, text)
end

-- IdString64 values from Stingray are frame-temporary; retain hex strings only.
local HEX = {
    venator = '7dcb6f44af36ada1',
    venator_alt = '0c6567f9e37920e1',
    isd_ftl = 'a2df9742247e4d2d',
    acclamator = '1d3164c519d7b0c1',
    lucrehulk = '552a186dd607b6a8',
    providence = {
        '0f3f333c23700d53',
        '8632d5a8ded8ce5b',
        'bc33d5d03df85297',
        '99cb7f36f9a951f9',
    },
    arc170 = 'ca136dae685558c3',
    vulture = 'bb81ac6eceb5273a',
    arquitens = 'a6e55e5b6b12aa51',
    mc80 = '4c82726f875b9786',
    nebulon = '2067c43d7bdd4e29',
    cr90 = 'b5b7b1e6fbdd3401',
    tie_ln = '35a7202c9be00ec8',
    tie_fighter = 'f62538008a0edc18',
    tie_bomber = '81787742b65c43f4',
    tie_1647 = '16474112801385b6',
    xwing = 'f3186bffd461a874',
    bolt_blue = '75b8932f980dd39c',
    bolt_green = '1f6ba1253df23db4',
    bolt_red = '07e40fd5ccb24748',
    hull_flash = 'e455b055ad9dcf33',
}

local HIDE_Z = -25000.0
local BOLT_SPEED = 1350.0
local BOLTS_PER_SIDE = 8
local FLASH_POOL_SIZE = 6

local clones_scenes = {
    -- Bridge orbit (game state 3, MissionId == 0): Republic escort on port/bow trading
    -- broadsides with CIS Lucrehulks and Providence dreadnoughts across the front viewport.
    [3] = {
        name = 'ship',
        friendly = {
            { x = -1180.0, y = 1950.0, z = -60.0,  yaw = -0.68, kind = 'venator' },
            { x = -1450.0, y = 1350.0, z =  120.0, yaw = -0.75, kind = 'acclamator' },
        },
        enemy = {
            { x =  680.0, y = 1920.0, z = -40.0,  yaw = 2.38, kind = 'lucrehulk' },
            { x =  240.0, y = 1420.0, z = -165.0, yaw = 2.15, kind = 'providence', variant = 1 },
            { x =  980.0, y = 1480.0, z = -190.0, yaw = 2.48, kind = 'providence', variant = 2 },
            { x =  420.0, y = 2480.0, z =  110.0, yaw = 2.25, kind = 'providence', variant = 3 },
            { x = 1980.0, y = 2380.0, z =   85.0, yaw = 2.55, kind = 'lucrehulk' },
        },
        fighter_pairs = 6,
        cx = -40.0,
        cy = 1080.0,
        rx = 420.0,
        ry = 220.0,
        z_base = -55.0,
        z_step = 18.0,
        rz = 28.0,
        omega = 0.22,
    },
    -- Planetary mission skybox (game state 4, MissionId ~= 0): elevated overhead battle lines
    -- (z = 780..1220 m, radial 645..1450 m) matching chaos-invasions Item #7 orbital origins.
    [4] = {
        name = 'surface',
        export_origins = true,
        friendly = {
            { x = -560.0, y =  620.0, z =  820.0, yaw = -2.28, kind = 'venator' },
            { x = -920.0, y =  880.0, z = 1080.0, yaw = -2.32, kind = 'acclamator' },
        },
        enemy = {
            { x =  760.0, y = -720.0, z =  980.0, yaw = 0.82, kind = 'lucrehulk' },
            { x =  560.0, y = -320.0, z =  800.0, yaw = 1.10, kind = 'providence', variant = 1 },
            { x =  180.0, y = -820.0, z =  840.0, yaw = 0.52, kind = 'providence', variant = 2 },
            { x = 1250.0, y =  600.0, z = 1180.0, yaw = 1.25, kind = 'lucrehulk' },
            { x =  920.0, y = -1120.0, z = 1220.0, yaw = 0.72, kind = 'providence', variant = 3 },
        },
        fighter_pairs = 8,
        cx = 40.0,
        cy = 60.0,
        rx = 460.0,
        ry = 340.0,
        z_base = 600.0,
        z_step = 24.0,
        rz = 38.0,
        omega = 0.25,
    },
}

local empire_scenes = {
    -- Empire bridge orbit (game state 3): Imperial Star Destroyer + Arquitens light cruiser escort
    -- trading green/red turbolaser broadsides with Rebel MC80 cruisers, Nebulon-B frigates & CR90 corvette.
    [3] = {
        name = 'ship',
        friendly = {
            { x = -1180.0, y = 1950.0, z = -60.0,  yaw = -0.68, kind = 'isd' },
            { x = -1450.0, y = 1350.0, z =  120.0, yaw = -0.75, kind = 'arquitens' },
        },
        enemy = {
            { x =  680.0, y = 1920.0, z = -40.0,  yaw = 2.38, kind = 'mc80' },
            { x =  220.0, y = 1400.0, z = -165.0, yaw = 2.15, kind = 'nebulon' },
            { x = 1040.0, y = 1440.0, z = -190.0, yaw = 2.48, kind = 'nebulon' },
            { x =  420.0, y = 2480.0, z =  110.0, yaw = 2.25, kind = 'cr90' },
            { x = 1920.0, y = 2360.0, z =   85.0, yaw = 2.55, kind = 'mc80' },
        },
        fighter_pairs = 6,
        cx = -40.0,
        cy = 1080.0,
        rx = 420.0,
        ry = 220.0,
        z_base = -55.0,
        z_step = 18.0,
        rz = 28.0,
        omega = 0.22,
    },
    -- Empire planetary mission skybox (game state 4): Imperial ISD + Arquitens vs Rebel task force,
    -- publishing live orbital_origins (and spawning live 7dcb6f44af36ada1 ISD for chaos-invasions native_origins).
    [4] = {
        name = 'surface',
        export_origins = true,
        friendly = {
            { x = -560.0, y =  620.0, z =  820.0, yaw = -2.28, kind = 'isd' },
            { x = -920.0, y =  880.0, z = 1080.0, yaw = -2.32, kind = 'arquitens' },
        },
        enemy = {
            { x =  780.0, y =  -740.0, z =  980.0, yaw = 0.82, kind = 'mc80' },
            { x =  560.0, y =  -300.0, z =  800.0, yaw = 1.10, kind = 'nebulon' },
            { x =  180.0, y =  -860.0, z =  840.0, yaw = 0.52, kind = 'nebulon' },
            { x = 1240.0, y =   580.0, z = 1180.0, yaw = 1.25, kind = 'mc80' },
            { x =  940.0, y = -1080.0, z = 1220.0, yaw = 0.72, kind = 'cr90' },
        },
        fighter_pairs = 8,
        cx = 40.0,
        cy = 60.0,
        rx = 460.0,
        ry = 340.0,
        z_base = 600.0,
        z_step = 24.0,
        rz = 38.0,
        omega = 0.25,
    },
}

local rng_state = 0x5A17C3D9
local function next_rand()
    rng_state = (rng_state * 1664525 + 1013904223) % 4294967296
    return rng_state / 4294967296.0
end

-- Map local +Y (0, 1, 0) onto arbitrary 3D direction (dx, dy, dz) via single axis-angle.
local function dir_quat(dx, dy, dz)
    local len = math.sqrt(dx * dx + dy * dy + dz * dz)
    if len < 1e-6 then
        return s.Quaternion.axis_angle(s.Vector3(0, 0, 1), 0.0)
    end
    local ux, uy, uz = dx / len, dy / len, dz / len
    if uy > 1.0 then uy = 1.0 elseif uy < -1.0 then uy = -1.0 end
    local cx, cz = uz, -ux
    local slen = math.sqrt(cx * cx + cz * cz)
    if slen < 1e-6 then
        return s.Quaternion.axis_angle(s.Vector3(0, 0, 1), uy >= 0.0 and 0.0 or math.pi)
    end
    return s.Quaternion.axis_angle(s.Vector3(cx / slen, 0.0, cz / slen), math.acos(uy))
end

local function yaw_quat(yaw)
    return s.Quaternion.axis_angle(s.Vector3(0, 0, 1), yaw)
end

-- Compose intrinsic Z-X-Y (yaw about +Z, pitch about local +X, roll about local +Y)
-- into a single normalized axis-angle call supported by Stingray's minimal Lua bridge.
local function roll_pitch_yaw_quat(roll, pitch, yaw)
    local cy, sy = math.cos(yaw * 0.5), math.sin(yaw * 0.5)
    local cp, sp = math.cos(pitch * 0.5), math.sin(pitch * 0.5)
    local cr, sr = math.cos(roll * 0.5), math.sin(roll * 0.5)
    -- qz = (cy, 0, 0, sy), qx = (cp, sp, 0, 0), qy = (cr, 0, sr, 0)
    -- qzx = qz * qx = (cy*cp, cy*sp, -sy*sp, sy*cp)
    local w0, x0, y0, z0 = cy * cp, cy * sp, -sy * sp, sy * cp
    -- q = qzx * qy
    local w = w0 * cr - y0 * sr
    local x = x0 * cr + z0 * sr
    local y = w0 * sr + y0 * cr
    local z = z0 * cr - x0 * sr
    if w < 0.0 then
        w, x, y, z = -w, -x, -y, -z
    end
    local slen = math.sqrt(x * x + y * y + z * z)
    if slen < 1e-6 then
        return s.Quaternion.axis_angle(s.Vector3(0, 0, 1), 0.0)
    end
    local angle = 2.0 * math.atan2(slen, w)
    return s.Quaternion.axis_angle(s.Vector3(x / slen, y / slen, z / slen), angle)
end

local function world_exists(world)
    if not world then return false end
    for _, current in ipairs(s.Application.worlds()) do
        if current == world then return true end
    end
    return false
end

-- A parked effect is reusable. A handle already observed dead is not.
local function live_row(row)
    if row.retired then return false end
    if s.Unit.alive(row.unit) then return true end
    row.retired, row.active = true, false
    return false
end

local function retire_unit(world, row)
    if live_row(row) then s.World.destroy_unit(world, row.unit) end
end

local function clear(preserve_bridge_watch)
    -- Detach before calling the engine. Even a failed teardown must withdraw
    -- the old scene's origins and must not replay an uncertain destroy.
    local world, units = state.world, state.units
    for _, b in ipairs(state.bolts) do b.target = nil end
    for _, fl in ipairs(state.flashes) do fl.target = nil end
    state.units = {}
    state.friendly_caps = {}
    state.enemy_caps = {}
    state.fighters = {}
    state.bolts = {}
    state.flashes = {}
    state.orbital_origins = { friendly = {}, enemy = {} }
    state.takedown = nil
    state.last_takedown_seq = 0
    state.target_takedown_seq = 0
    state.pending_takedown_reason = nil
    state.takedowns_completed = 0
    state.last_shockwave = nil
    state.world = nil
    state.count = 0
    state.scene = nil
    state.active_scene_spec = nil
    if bridge_watch and not preserve_bridge_watch then bridge_watch:reset(nil) end

    if not world then return end
    -- One interrupted world query must not orphan the entire detached pool.
    -- Retry only this read, at most once per teardown. A confirmed absence
    -- ends cleanup immediately and an uncertain destroy is never repeated.
    local retried = false
    local function present()
        if retried then return world_exists(world) end
        local ok, found = pcall(world_exists, world)
        if ok then return found end
        retried = true
        return world_exists(world)
    end
    if not present() then return end
    local failure
    for _, row in ipairs(units) do
        local ok, err = pcall(retire_unit, world, row)
        if not ok then
            failure = failure or err or 'skybox unit retirement failed'
            -- One rejected handle should not strand its peers. Recheck the
            -- world before touching another unit after a binding failure.
            local known, found = pcall(present)
            if not known or not found then break end
        end
    end
    if failure then error(failure, 0) end
end

local function can_spawn_hex(hex_list)
    for i = 1, #hex_list do
        local entry = hex_list[i]
        local h = type(entry) == 'table' and entry[1] or entry
        local k = type(entry) == 'table' and entry[2] or nil
        local id = s.IdString64.from_hex(h)
        if s.Application.can_get('unit', id) then
            return id, h, k
        end
    end
    return nil, nil, nil
end

local function spawn_raw(world, id, hex, x, y, z, quat, role, active)
    local pose = s.Matrix4x4.from_quaternion_position(quat, s.Vector3(x, y, z))
    local unit = s.World.spawn_unit(world, id, pose)
  assert(unit, 'Skybox unit spawn failed')
    local row = { unit = unit, hex = hex, role = role, active = active }
    state.units[#state.units + 1] = row
    state.count = #state.units
  assert(live_row(row), 'Skybox unit spawn failed')
    -- Lua node numbers are one-based. Native UnitNodeWorldPosition uses zero.
    assert(s.Unit.num_scene_graph_items(unit) > 0, 'Skybox unit has no root')
    return row
end

local function detect_faction()
    local forced = rawget(_G, 'CLONEDIVERS_FLEET_FACTION')
    if forced == 'empire' or forced == 'clones' then
        return forced
    end
    if can_spawn_hex({ HEX.lucrehulk, HEX.acclamator, HEX.bolt_blue }) ~= nil then
        return 'clones'
    end
    if can_spawn_hex({
        HEX.mc80, HEX.nebulon, HEX.cr90, HEX.arquitens,
        HEX.tie_ln, HEX.xwing, HEX.bolt_green,
        HEX.tie_fighter, HEX.tie_bomber, HEX.isd_ftl,
    }) ~= nil then
        return 'empire'
    end
    return 'clones'
end

local function resolve_capital_candidates(spec)
    local fallback_prov = HEX.providence[1]
    if spec.kind == 'venator' then
        return {
            { HEX.venator, 'venator' },
            { HEX.venator_alt, 'venator' },
            { fallback_prov, 'providence' },
        }
    elseif spec.kind == 'acclamator' then
        -- Only the second escort slot owns this hull. Never use it as a fallback.
        return {
            { HEX.acclamator, 'acclamator' },
            { HEX.venator, 'venator' },
            { fallback_prov, 'providence' },
        }
    elseif spec.kind == 'lucrehulk' then
        return {
            { HEX.lucrehulk, 'lucrehulk' },
            { fallback_prov, 'providence' },
        }
    elseif spec.kind == 'isd' then
        return {
            { HEX.venator, 'isd' },
            { HEX.venator_alt, 'isd' },
            { HEX.isd_ftl, 'isd' },
            { fallback_prov, 'providence' },
        }
    elseif spec.kind == 'arquitens' then
        -- Only the Imperial escort slot owns Arquitens; fall back to ISD, never Rebel hulls.
        return {
            { HEX.arquitens, 'arquitens' },
            { HEX.isd_ftl, 'isd' },
            { HEX.venator, 'isd' },
            { fallback_prov, 'providence' },
        }
    elseif spec.kind == 'mc80' then
        -- Enemy hulls must NEVER fall back to 7dcb6f44af36ada1 or 0c6567f9e37920e1,
        -- which chaos-invasions native_origins scans as friendly Imperial Star Destroyers.
        return {
            { HEX.mc80, 'mc80' },
            { fallback_prov, 'providence' },
        }
    elseif spec.kind == 'nebulon' then
        return {
            { HEX.nebulon, 'nebulon' },
            { fallback_prov, 'providence' },
        }
    elseif spec.kind == 'cr90' then
        return {
            { HEX.cr90, 'cr90' },
            { fallback_prov, 'providence' },
        }
    else
        local v = spec.variant or 1
        local picked = HEX.providence[v] or fallback_prov
        if picked == fallback_prov then
            return { { fallback_prov, 'providence' } }
        end
        return { { picked, 'providence' }, { fallback_prov, 'providence' } }
    end
end

local flash_cursor = 0
local function trigger_flash(world, target, x, y, z)
    local n = #state.flashes
    for _ = 1, n do
        flash_cursor = (flash_cursor % n) + 1
        local fl = state.flashes[flash_cursor]
        if live_row(fl.row) then
            fl.x, fl.y, fl.z = x, y, z
            fl.timer = 0.34
            fl.target = target
            fl.row.active = true
            local q = dir_quat(next_rand() - 0.5, next_rand() - 0.5, next_rand() - 0.5)
            s.Unit.set_local_position(fl.row.unit, 1, s.Vector3(x, y, z))
            s.Unit.set_local_rotation(fl.row.unit, 1, q)
            s.World.update_unit(world, fl.row.unit)
            return
        end
        fl.target, fl.timer, fl.row.active = nil, 0, false
    end
end

local function hull_offset_world(cap, along_span, beam_span, z_lo, z_hi)
    local along = (next_rand() * 2.0 - 1.0) * along_span
    local across = (next_rand() * 2.0 - 1.0) * beam_span
    local up = z_lo + next_rand() * (z_hi - z_lo)
    local sy, cy = math.sin(cap.yaw), math.cos(cap.yaw)
    -- Local +Y = (-sin(yaw), cos(yaw)), local +X = (cos(yaw), sin(yaw))
    local wx = cap.x + across * cy - along * sy
    local wy = cap.y + across * sy + along * cy
    local wz = cap.z + up
    return wx, wy, wz
end

local function launch_bolt(bolt)
    local src_list = bolt.side == 'friendly' and state.friendly_caps or state.enemy_caps
    local dst_list = bolt.side == 'friendly' and state.enemy_caps or state.friendly_caps
    if #src_list == 0 or #dst_list == 0 then return false end
    local si = math.min(#src_list, math.floor(next_rand() * #src_list) + 1)
    local src = src_list[si]
    local dst = nil
    local td = state.takedown
    if bolt.side == 'friendly' and td and td.cap and not td.cap.sunk and td.elapsed < 6.5
        and live_row(td.cap.row) and next_rand() < 0.78 then
        dst = td.cap
    else
        local di = math.min(#dst_list, math.floor(next_rand() * #dst_list) + 1)
        dst = dst_list[di]
        if dst and dst.sunk then return false end
    end
    -- A launched streak no longer depends on its source. Keep the exact
    -- destination row, since dead hulls are removed by compacting the list.
    bolt.target = dst.row
    local sx, sy, sz = hull_offset_world(src, 135.0, 48.0, -8.0, 28.0)
    local ex, ey, ez = hull_offset_world(dst, 155.0, 58.0, -14.0, 34.0)
    local dx, dy, dz = ex - sx, ey - sy, ez - sz
    local dist = math.sqrt(dx * dx + dy * dy + dz * dz)
    if dist < 20.0 then dist = 20.0 end
    bolt.sx, bolt.sy, bolt.sz = sx, sy, sz
    bolt.ex, bolt.ey, bolt.ez = ex, ey, ez
    bolt.dur = dist / BOLT_SPEED
    bolt.t = 0.0
    bolt.delay = 0.0
    bolt.row.active = true
    -- Cosmetic capital recoil intentionally omitted: direct impulses visibly snap hulls.
    -- Broadside cadence/bolts remain unchanged; slow analytic drift remains continuous.
    return true
end

local function build_scene_formation(world, game)
    local faction = detect_faction()
    local is_empire = (faction == 'empire')
    local scene = (is_empire and empire_scenes or clones_scenes)[game]
    if not scene then return false end

    local friendly_fighter_cands, enemy_fighter_cands, friendly_bolt_cands
    if is_empire then
        friendly_fighter_cands = { HEX.tie_ln, HEX.tie_fighter, HEX.tie_bomber, HEX.tie_1647, HEX.vulture }
        enemy_fighter_cands = { HEX.xwing, HEX.arc170, HEX.vulture }
        friendly_bolt_cands = { HEX.bolt_green, HEX.bolt_blue }
        if not can_spawn_hex({ HEX.venator, HEX.venator_alt, HEX.isd_ftl, HEX.arquitens, HEX.providence[1] })
            or not can_spawn_hex({ HEX.mc80, HEX.nebulon, HEX.cr90, HEX.providence[1] })
            or not can_spawn_hex(friendly_fighter_cands)
            or not can_spawn_hex(enemy_fighter_cands) then
            return false
        end
    else
        -- Verify core Clone Wars skybox resources before allocating formation
        local base_prov = s.IdString64.from_hex(HEX.providence[1])
        local base_vult = s.IdString64.from_hex(HEX.vulture)
        if not s.Application.can_get('unit', base_prov) or not s.Application.can_get('unit', base_vult) then
            return false
        end
        friendly_fighter_cands = { HEX.arc170, HEX.vulture }
        enemy_fighter_cands = { HEX.vulture }
        friendly_bolt_cands = { HEX.bolt_blue }
    end

    state.faction = faction
    state.world = world
    state.scene = scene.name
    state.active_scene_spec = scene
    state.orbital_origins = { friendly = {}, enemy = {} }
    state.takedown = nil
    state.last_takedown_seq = 0
    state.target_takedown_seq = 0
    state.pending_takedown_reason = nil
    state.takedowns_completed = 0
    state.last_shockwave = nil
    rng_state = scene.export_origins and 0x71E3A91B or 0x5A17C3D9
    flash_cursor = 0

    local function spawn_capital_group(specs, dst_caps, dst_origins)
        for i, spec in ipairs(specs) do
            local id, hex, resolved_kind = can_spawn_hex(resolve_capital_candidates(spec))
            assert(id ~= nil, 'Missing skybox capital ship resource')
            resolved_kind = resolved_kind or spec.kind
            local row = spawn_raw(world, id, hex, spec.x, spec.y, spec.z, yaw_quat(spec.yaw), 'capital', true)
            local origin_entry = nil
            if dst_origins then
                -- Populate both 1-based array slots (for chaos-invasions menu_bridge.lua)
                -- and named hash keys (x, y, z, yaw, kind).
                origin_entry = {
                    spec.x,
                    spec.y,
                    spec.z,
                    x = spec.x,
                    y = spec.y,
                    z = spec.z,
                    yaw = spec.yaw,
                    kind = resolved_kind,
                }
                dst_origins[#dst_origins + 1] = origin_entry
            end
            dst_caps[#dst_caps + 1] = {
                row = row,
                ax = spec.x,
                ay = spec.y,
                az = spec.z,
                ayaw = spec.yaw,
                x = spec.x,
                y = spec.y,
                z = spec.z,
                yaw = spec.yaw,
                rx = 0.0,
                ry = 0.0,
                phase = i * 1.37 + (dst_origins and 0.4 or 1.9),
                kind = resolved_kind,
                origin = origin_entry,
            }
        end
    end

    spawn_capital_group(scene.friendly, state.friendly_caps, scene.export_origins and state.orbital_origins.friendly or nil)
    spawn_capital_group(scene.enemy, state.enemy_caps, scene.export_origins and state.orbital_origins.enemy or nil)

    -- Dogfighting starfighter wings: ARC-170s vs Vultures (Clones) or TIE/LNs vs X-Wings (Empire)
    for i = 1, scene.fighter_pairs do
        local base_phase = (i - 1) * (2.0 * math.pi / scene.fighter_pairs)
        local z_lane = scene.z_base + i * scene.z_step
        for _, fspec in ipairs({
            { side = 'friendly', cands = friendly_fighter_cands, dp = -0.16, roff = 24.0 },
            { side = 'enemy',    cands = enemy_fighter_cands,    dp =  0.00, roff =  0.0 },
        }) do
            local fid, fhex = can_spawn_hex(fspec.cands)
            assert(fid ~= nil, 'Missing skybox fighter resource')
            local dir = (i % 2 == 0) and -1.0 or 1.0
            local p0 = base_phase + fspec.dp * dir
            local rx = scene.rx + fspec.roff + (i % 3) * 35.0
            local ry = scene.ry + fspec.roff + ((i + 1) % 3) * 28.0
            local zp = i * 0.85
            local fx = scene.cx + rx * math.cos(p0)
            local fy = scene.cy + ry * math.sin(p0)
            local fz = z_lane + scene.rz * math.sin(2.0 * p0 + zp)
            local vx = -rx * math.sin(p0) * dir
            local vy =  ry * math.cos(p0) * dir
            local vz =  2.0 * scene.rz * math.cos(2.0 * p0 + zp) * dir
            local frow = spawn_raw(world, fid, fhex, fx, fy, fz, dir_quat(vx, vy, vz), 'fighter', true)
            state.fighters[#state.fighters + 1] = {
                row = frow,
                side = fspec.side,
                phase0 = p0,
                dir = dir,
                rx = rx,
                ry = ry,
                z0 = z_lane,
                rz = scene.rz,
                zphase = zp,
                omega = scene.omega * (0.92 + (i % 4) * 0.06),
            }
        end
    end

    -- Pooled ship-to-ship broadside turbolaser bolts (zero runtime spawn/destroy churn)
    local friendly_bolt_id, friendly_bolt_hex = can_spawn_hex(friendly_bolt_cands)
    local red_id, red_bolt_hex = can_spawn_hex({ HEX.bolt_red })
    if friendly_bolt_id and red_id then
        for i = 1, BOLTS_PER_SIDE do
            for _, bspec in ipairs({
                { side = 'friendly', hex = friendly_bolt_hex },
                { side = 'enemy',    hex = red_bolt_hex },
            }) do
                local bid = s.IdString64.from_hex(bspec.hex)
                local brow = spawn_raw(
                    world, bid, bspec.hex, 0.0, 0.0, HIDE_Z, yaw_quat(0.0), 'bolt', false
                )
                local b = {
                    row = brow,
                    side = bspec.side,
                    sx = 0.0, sy = 0.0, sz = HIDE_Z,
                    ex = 0.0, ey = 0.0, ez = HIDE_Z,
                    dur = 1.0,
                    t = 0.0,
                    delay = (i - 1) * 0.14 + (bspec.side == 'enemy' and 0.07 or 0.0),
                }
                if b.delay <= 0.001 and launch_bolt(b) then
                    local q = dir_quat(b.ex - b.sx, b.ey - b.sy, b.ez - b.sz)
                    s.Unit.set_local_position(brow.unit, 1, s.Vector3(b.sx, b.sy, b.sz))
                    s.Unit.set_local_rotation(brow.unit, 1, q)
                    s.World.update_unit(world, brow.unit)
                end
                state.bolts[#state.bolts + 1] = b
            end
        end
    end

    -- Pooled hull impact flashes
    local flash_id, flash_hex = can_spawn_hex({ HEX.hull_flash })
    if flash_id then
        for _ = 1, FLASH_POOL_SIZE do
            local fid = s.IdString64.from_hex(flash_hex)
            local flrow = spawn_raw(
                world, fid, flash_hex, 0.0, 0.0, HIDE_Z, yaw_quat(0.0), 'flash', false
            )
            state.flashes[#state.flashes + 1] = {
                row = flrow,
                x = 0.0, y = 0.0, z = HIDE_Z,
                timer = 0.0,
            }
        end
    end

    if is_empire then
        log(string.format(
            '%s GCW battle ready: %d Imperial caps, %d Rebel caps, %d fighters, %d bolts, %d flashes (%d total)',
            scene.name, #state.friendly_caps, #state.enemy_caps, #state.fighters,
            #state.bolts, #state.flashes, state.count
        ))
    else
        log(string.format(
            '%s battle ready: %d Republic caps, %d CIS caps, %d fighters, %d bolts, %d flashes (%d total)',
            scene.name, #state.friendly_caps, #state.enemy_caps, #state.fighters,
            #state.bolts, #state.flashes, state.count
        ))
    end
    return true
end

local function sync_origins_from_caps(caps, origins_list)
    if not origins_list then return end
    local out_i = 0
    for i = 1, #caps do
        local c = caps[i]
        if c.origin and not c.sunk and not c.doomed then
            out_i = out_i + 1
            origins_list[out_i] = c.origin
        end
    end
    for k = out_i + 1, #origins_list do
        origins_list[k] = nil
    end
end

local function engage_next_takedown()
    local target = state.target_takedown_seq or 0
    if target <= state.last_takedown_seq then return false end
    if not state.world or state.scene ~= 'surface' or state.takedown ~= nil then return false end
    if #state.friendly_caps == 0 or #state.enemy_caps <= 2 then return false end

    local escorts, flagships = {}, {}
    for i = 1, #state.enemy_caps do
        local c = state.enemy_caps[i]
        if not c.sunk and not c.doomed and live_row(c.row) then
            if c.kind == 'lucrehulk' or c.kind == 'mc80' then
                flagships[#flagships + 1] = c
            else
                escorts[#escorts + 1] = c
            end
        end
    end
    if (#escorts + #flagships) <= 2 then return false end
    local next_seq = state.last_takedown_seq + 1
    local pool = (#escorts > 0) and escorts or flagships
    local picked = pool[1 + ((next_seq - 1) % #pool)]
    if not picked then return false end

    state.last_takedown_seq = next_seq
    local reason = tostring(state.pending_takedown_reason or 'objective')
    local dist = math.sqrt(picked.x * picked.x + picked.y * picked.y + picked.z * picked.z)
    state.takedown = {
        seq = next_seq,
        reason = reason,
        cap = picked,
        elapsed = 0.0,
        dur = 10.5,
        flash_accum = 0.0,
        origins_pruned = false,
        core_detonated = false,
        roll_sign = ((next_seq % 2) == 1) and 1.0 or -1.0,
        start_x = picked.x,
        start_y = picked.y,
        start_z = picked.z,
        start_yaw = picked.yaw,
        dist = dist,
    }
    log(string.format(
        'capital takedown #%d engaged: focusing fire on %s (reason=%s)',
        next_seq, tostring(picked.kind), reason
    ))
    return true
end

function state.trigger_takedown(seq, reason)
    seq = tonumber(seq) or 0
    if seq <= 0 then return false end
    if seq > 3 then seq = 3 end
    local prev_target = state.target_takedown_seq or 0
    if seq <= prev_target and seq <= state.last_takedown_seq then return false end
    if not state.world or state.scene ~= 'surface' then return false end
    if seq > prev_target then
        state.target_takedown_seq = seq
        state.pending_takedown_reason = tostring(reason or 'objective')
    end
    return engage_next_takedown()
end

local function step_takedown(world, scene, dt)
    local td = state.takedown
    if not td then
        engage_next_takedown()
        return
    end
    local c = td.cap
    if not c or c.sunk or not live_row(c.row) then
        if c then
            c.sunk, c.doomed, c.origin = true, true, nil
            c.row.active = false
        end
        sync_origins_from_caps(state.enemy_caps, scene.export_origins and state.orbital_origins.enemy or nil)
        state.takedown = nil
        return
    end

    td.elapsed = td.elapsed + dt
    td.flash_accum = td.flash_accum + dt
    local e = td.elapsed

    if e < 3.2 then
        -- Stage 1 (0..3.2s): Focused allied broadsides rake the enemy cruiser's spine.
        local t = state.elapsed
        c.x = c.ax + math.sin(t * 0.11 + c.phase) * 8.5
        c.y = c.ay + math.cos(t * 0.09 + c.phase) * 8.5
        c.z = c.az + math.sin(t * 0.14 + c.phase) * 4.0
        c.yaw = c.ayaw + math.sin(t * 0.07 + c.phase) * 0.022
        td.start_x, td.start_y, td.start_z, td.start_yaw = c.x, c.y, c.z, c.yaw
        s.Unit.set_local_position(c.row.unit, 1, s.Vector3(c.x, c.y, c.z))
        s.Unit.set_local_rotation(c.row.unit, 1, yaw_quat(c.yaw))
        s.World.update_unit(world, c.row.unit)
        if c.origin then
            c.origin[1], c.origin[2], c.origin[3] = c.x, c.y, c.z
            c.origin.x, c.origin.y, c.origin.z = c.x, c.y, c.z
            c.origin.yaw = c.yaw
        end
        if td.flash_accum >= 0.22 then
            td.flash_accum = 0.0
            local fx, fy, fz = hull_offset_world(c, 145.0, 44.0, -6.0, 28.0)
            trigger_flash(world, c.row, fx, fy, fz)
        end
        return
    end

    -- Entering Stage 2+: withdraw doomed cruiser from BOTH state.enemy_caps and
    -- state.orbital_origins.enemy simultaneously so menu_bridge.lua's 1:1 index
    -- pairing (caps[i].origin == list[i]) stays invariant on every frame!
    if not td.origins_pruned then
        td.origins_pruned = true
        c.doomed = true
        c.origin = nil
        local w_idx = 0
        for i = 1, #state.enemy_caps do
            local ec = state.enemy_caps[i]
            if ec ~= c and not ec.sunk and not ec.doomed then
                w_idx = w_idx + 1
                state.enemy_caps[w_idx] = ec
            end
        end
        for k = w_idx + 1, #state.enemy_caps do
            state.enemy_caps[k] = nil
        end
        sync_origins_from_caps(state.enemy_caps, scene.export_origins and state.orbital_origins.enemy or nil)
    end

    if e < 6.5 then
        -- Stage 2 (3.2..6.5s): Bow-to-stern secondary magazine explosions + progressive list & bow-down pitch.
        local p2 = (e - 3.2) / 3.3
        local s2 = p2 * p2 * (3.0 - 2.0 * p2)
        local roll = td.roll_sign * 0.49 * s2
        local pitch = -0.31 * s2
        c.x = td.start_x + td.roll_sign * 14.0 * s2
        c.y = td.start_y - 10.0 * s2
        c.z = td.start_z - 55.0 * s2
        c.yaw = td.start_yaw + td.roll_sign * 0.09 * s2
        s.Unit.set_local_position(c.row.unit, 1, s.Vector3(c.x, c.y, c.z))
        s.Unit.set_local_rotation(c.row.unit, 1, roll_pitch_yaw_quat(roll, pitch, c.yaw))
        s.World.update_unit(world, c.row.unit)
        if td.flash_accum >= 0.14 then
            td.flash_accum = 0.0
            local sweep = (1.0 - 2.0 * p2) * 145.0
            local sy, cy = math.sin(c.yaw), math.cos(c.yaw)
            local across = (next_rand() * 2.0 - 1.0) * 36.0
            local fx = c.x + across * cy - sweep * sy
            local fy = c.y + across * sy + sweep * cy
            local fz = c.z + 6.0 + (next_rand() * 2.0 - 1.0) * 18.0
            trigger_flash(world, c.row, fx, fy, fz)
        end
        return
    end

    -- Stage 3 (6.5..10.5s): Amidships reactor detonation, delayed shockwave telemetry, and plunge out of formation.
    if not td.core_detonated then
        td.core_detonated = true
        for k = -1, 1 do
            local sy, cy = math.sin(c.yaw), math.cos(c.yaw)
            local along = k * 34.0
            trigger_flash(world, c.row, c.x - along * sy, c.y + along * cy, c.z + 8.0)
        end
        local eta = math.max(1.2, math.min(4.5, td.dist / 343.0))
        state.last_shockwave = {
            seq = td.seq,
            reason = td.reason,
            kind = c.kind,
            faction = state.faction,
            dist = td.dist,
            eta_s = eta,
            triggered_at = state.elapsed,
        }
        log(string.format(
            'capital takedown #%d splash: %s core detonation (dist=%.0fm, shockwave_eta=%.2fs)',
            td.seq, tostring(c.kind), td.dist, eta
        ))
    end

    if e < td.dur then
        local p3 = (e - 6.5) / (td.dur - 6.5)
        local roll = td.roll_sign * (0.49 + 0.42 * p3)
        local pitch = -0.31 - 0.32 * p3
        c.x = td.start_x + td.roll_sign * (14.0 + 28.0 * p3)
        c.y = td.start_y - (10.0 + 22.0 * p3)
        c.z = td.start_z - 55.0 - 420.0 * p3 * p3
        c.yaw = td.start_yaw + td.roll_sign * (0.09 + 0.14 * p3)
        s.Unit.set_local_position(c.row.unit, 1, s.Vector3(c.x, c.y, c.z))
        s.Unit.set_local_rotation(c.row.unit, 1, roll_pitch_yaw_quat(roll, pitch, c.yaw))
        s.World.update_unit(world, c.row.unit)
        if td.flash_accum >= 0.28 and c.z >= 710.0 then
            td.flash_accum = 0.0
            local fx, fy, fz = hull_offset_world(c, 90.0, 32.0, -8.0, 20.0)
            if fz >= 705.0 then trigger_flash(world, c.row, fx, fy, fz) end
        end
        return
    end

    -- Park retired cruiser cleanly at HIDE_Z so pooled handle remains owned for scene teardown.
    c.sunk = true
    c.row.active = false
    c.x, c.y, c.z = 0.0, 0.0, HIDE_Z
    s.Unit.set_local_position(c.row.unit, 1, s.Vector3(0.0, 0.0, HIDE_Z))
    s.Unit.set_local_rotation(c.row.unit, 1, yaw_quat(0.0))
    s.World.update_unit(world, c.row.unit)
    state.takedowns_completed = state.takedowns_completed + 1
    state.takedown = nil
    engage_next_takedown()
end

local function update_caps(world, caps, origins_list, t, decay)
    local write_i = 0
    local pruned = false
    local td_cap = state.takedown and state.takedown.cap or nil
    for i = 1, #caps do
        local c = caps[i]
        local u = c.row.unit
        if not c.sunk and live_row(c.row) then
            write_i = write_i + 1
            caps[write_i] = c
            if c ~= td_cap then
                c.rx = c.rx * decay
                c.ry = c.ry * decay
                c.x = c.ax + math.sin(t * 0.11 + c.phase) * 8.5 + c.rx
                c.y = c.ay + math.cos(t * 0.09 + c.phase) * 8.5 + c.ry
                c.z = c.az + math.sin(t * 0.14 + c.phase) * 4.0
                c.yaw = c.ayaw + math.sin(t * 0.07 + c.phase) * 0.022
                s.Unit.set_local_position(u, 1, s.Vector3(c.x, c.y, c.z))
                s.Unit.set_local_rotation(u, 1, yaw_quat(c.yaw))
                s.World.update_unit(world, u)
                if c.origin then
                    c.origin[1], c.origin[2], c.origin[3] = c.x, c.y, c.z
                    c.origin.x, c.origin.y, c.origin.z = c.x, c.y, c.z
                    c.origin.yaw = c.yaw
                end
            end
        else
            c.row.active = false
            pruned = true
        end
    end
    for k = write_i + 1, #caps do
        caps[k] = nil
    end
    if pruned and origins_list then
        sync_origins_from_caps(caps, origins_list)
    end
end

local function step_simulation(world, scene, dt)
    local t = state.elapsed
    local decay = math.exp(-dt * 3.2)

    -- 1. Active capital-ship takedown set-piece + station-keeping drift + orbital_origins sync
    step_takedown(world, scene, dt)
    update_caps(world, state.friendly_caps, scene.export_origins and state.orbital_origins.friendly or nil, t, decay)
    update_caps(world, state.enemy_caps, scene.export_origins and state.orbital_origins.enemy or nil, t, decay)

    -- 2. Dogfighting ARC-170 & Vulture pursuit orbits
    for i = 1, #state.fighters do
        local f = state.fighters[i]
        local u = f.row.unit
        if live_row(f.row) then
            local p = f.phase0 + t * f.omega * f.dir
            local sp, cp = math.sin(p), math.cos(p)
            local fx = scene.cx + f.rx * cp
            local fy = scene.cy + f.ry * sp
            local fz = f.z0 + f.rz * math.sin(2.0 * p + f.zphase)
            local vx = -f.rx * sp * f.dir
            local vy =  f.ry * cp * f.dir
            local vz =  2.0 * f.rz * math.cos(2.0 * p + f.zphase) * f.dir
            s.Unit.set_local_position(u, 1, s.Vector3(fx, fy, fz))
            s.Unit.set_local_rotation(u, 1, dir_quat(vx, vy, vz))
            s.World.update_unit(world, u)
        end
    end

    -- 3. Active hull impact flashes
    for i = 1, #state.flashes do
        local fl = state.flashes[i]
        -- Observe deaths while parked too. A recycled handle must not
        -- be moved on the next salvo or destroyed on scene teardown.
        local alive = live_row(fl.row)
        if fl.timer > 0.0 then
            fl.timer = fl.timer - dt
            if not alive or fl.timer <= 0.0 or not fl.target or not fl.target.active then
                fl.timer = 0.0
                fl.target = nil
                fl.row.active = false
                if alive then
                    s.Unit.set_local_position(fl.row.unit, 1, s.Vector3(0.0, 0.0, HIDE_Z))
                    s.World.update_unit(world, fl.row.unit)
                end
            end
        end
    end

    -- 4. Continuous broadside turbolaser salvos
    for i = 1, #state.bolts do
        local b = state.bolts[i]
        local u = b.row.unit
        if live_row(b.row) then
            if b.delay > 0.0 then
                b.delay = b.delay - dt
                if b.delay <= 0.0 then
                    if launch_bolt(b) then
                        local q = dir_quat(b.ex - b.sx, b.ey - b.sy, b.ez - b.sz)
                        s.Unit.set_local_position(u, 1, s.Vector3(b.sx, b.sy, b.sz))
                        s.Unit.set_local_rotation(u, 1, q)
                        s.World.update_unit(world, u)
                    else
                        b.delay = 0.25
                        b.row.active = false
                    end
                end
            else
                b.t = b.t + dt
                local target_active = b.target and b.target.active
                if not target_active or b.t >= b.dur then
                    if target_active then
                        trigger_flash(world, b.target, b.ex, b.ey, b.ez)
                        if b.side == 'friendly' and state.takedown and state.takedown.elapsed < 6.5 then
                            b.delay = 0.03 + next_rand() * 0.09
                        else
                            b.delay = 0.06 + next_rand() * 0.28
                        end
                    else
                        b.delay = 0.25
                    end
                    b.target = nil
                    b.row.active = false
                    s.Unit.set_local_position(u, 1, s.Vector3(0.0, 0.0, HIDE_Z))
                    s.World.update_unit(world, u)
                else
                    local frac = b.t / b.dur
                    local px = b.sx + (b.ex - b.sx) * frac
                    local py = b.sy + (b.ey - b.sy) * frac
                    local pz = b.sz + (b.ez - b.sz) * frac
                    -- Both launch paths set the root rotation. This straight
                    -- segment keeps the same endpoints until the next launch.
                    s.Unit.set_local_position(u, 1, s.Vector3(px, py, pz))
                    s.World.update_unit(world, u)
                end
            end
        elseif b.target then
            b.target, b.row.active, b.delay = nil, false, 0.25
        end
    end
end

-- Measured scene-lifecycle heuristic, NOT a named FTL API. In the owned .07
-- capture native references were replaced at the external cinematic cut while
-- this world's debug-camera matrix was identity; bridge camera returned later.
-- Only our cosmetic bridge formation is retired. No native/player attachment.
local function make_bridge_watch()
    local REF_HEX, REF_LIMIT, SCAN_LIMIT = '0c6567f9e37920e1', 4, 256
    local POLL_INTERVAL, STABLE_INTERVAL = 0.25, 3.0
    local live_wait
    local refs, arrival_refs, watched_world, elapsed, stable, sparse = {}, {}, nil, 0, 0, nil
    local notified = {}
    local report = { mode = 'unarmed', generation = 0, references = 0,
                     camera_available = false, scan_limit = SCAN_LIMIT }
    state.bridge_lifecycle = report
    local observer = {}
    local function diagnostic(reason)
        report.diagnostic = reason
        if not notified[reason] then
            notified[reason] = true
            pcall(hf.hellforge_lua_log, mod, 'bridge lifecycle: ' .. reason)
        end
    end
    function observer:reset(world)
        live_wait = nil
        refs, arrival_refs, watched_world, elapsed, stable, sparse = {}, {}, world, 0, 0, nil
        report.mode, report.references, report.camera_available = 'unarmed', 0, false
        report.generation, report.diagnostic = 0, nil
        notified = {}
    end
    local function contains(list, unit)
        for i = 1, math.min(#list, SCAN_LIMIT) do if list[i] == unit then return true end end
        return false
    end
    local function camera_available(world)
        local pose = s.World.debug_camera_pose(world)
        local vectors = {s.Matrix4x4.translation(pose), s.Matrix4x4.x(pose),
                         s.Matrix4x4.y(pose), s.Matrix4x4.z(pose)}
        local identity = {{0,0,0}, {1,0,0}, {0,1,0}, {0,0,1}}
        local same = true
        local components = {}
        for i = 1, 4 do
            local vector = assert(vectors[i], 'missing camera vector')
            local values = {s.Vector3.x(vector), s.Vector3.y(vector), s.Vector3.z(vector)}
            components[i] = values
            for j = 1, 3 do
                local value = values[j]
                if type(value) ~= 'number' or value ~= value or value == math.huge or value == -math.huge then
                    error('non-finite camera pose')
                end
                if value ~= identity[i][j] then same = false end
            end
        end
        local r, f, u = components[2], components[3], components[4]
        local determinant = r[1]*(f[2]*u[3]-f[3]*u[2]) - r[2]*(f[1]*u[3]-f[3]*u[1]) + r[3]*(f[1]*u[2]-f[2]*u[1])
        if determinant == 0 then error('singular camera pose') end
        return not same -- observed identity correlation, not a guaranteed engine sentinel
    end
    local function observe(world, own)
        if not s.World.units_by_resource or not s.World.debug_camera_pose then error('reference API unavailable') end
        if #own > 64 then error('owned census exceeds bounded bridge population') end
        local list = s.World.units_by_resource(world, s.IdString64.from_hex(REF_HEX))
        local repeated = s.World.units_by_resource(world, s.IdString64.from_hex(REF_HEX))
        if #list > SCAN_LIMIT or #repeated > SCAN_LIMIT then error('reference census truncated') end
        local function ours(unit)
            for _, row in ipairs(own) do
                if not row.retired and row.unit == unit then return true end
            end
            return false
        end
        for _, row in ipairs(own) do
            if row.hex == REF_HEX and live_row(row) and
               (not contains(list, row.unit) or not contains(repeated, row.unit)) then
                error('owned reference exclusion ambiguous')
            end
        end
        local candidates = {}
        for i = 1, math.min(#list, SCAN_LIMIT) do
            local unit = list[i]
            if #candidates < REF_LIMIT and s.Unit.alive(unit) and not ours(unit) and contains(repeated, unit) and
               not contains(candidates, unit) then candidates[#candidates + 1] = unit end
        end
        local function presence(known)
            local present, absent = 0, 0
            for _, unit in ipairs(known) do
                local a, b = contains(list, unit), contains(repeated, unit)
                if a ~= b then error('reference query equality ambiguous') end
                if a and s.Unit.alive(unit) and not ours(unit) then present = present + 1
                elseif not a and not b then absent = absent + 1 end
            end
            return present, absent
        end
        local present, absent = presence(refs)
        local arrival_present = presence(arrival_refs)
        return {candidates = candidates, camera = camera_available(world), present = present,
                absent = absent, arrival_present = arrival_present}
    end
    function observer:waiting()
        return report.mode == 'retired' or report.mode == 'settling'
    end
    function observer:allow(world, own, dt)
        if watched_world ~= world then self:reset(world) end
        if report.mode == 'unsupported' then return true end
        elapsed = elapsed + dt
        if elapsed < POLL_INTERVAL then return not self:waiting() end
        local step = elapsed
        elapsed = 0
        local ok, sample = pcall(observe, world, own)
        if not ok then
            -- A broken/unsupported observer must never permanently suppress the fleet.
            refs, arrival_refs, stable, sparse = {}, {}, 0, nil
            report.mode, report.references = 'unsupported', 0
            diagnostic('observer unavailable or ambiguous; preserving ordinary formation')
            return true
        end
        report.camera_available = sample.camera
        -- A sparse census cannot initiate retirement. Once a cut is confirmed,
        -- it cannot undo retirement while the cinematic camera is still up.
        if self:waiting() and not sample.camera then
            arrival_refs, stable, sparse = {}, 0, nil
            report.mode = 'retired'
            return false
        end
        -- After the first sparse arrival, allow one grace interval and one
        -- full settling interval. Count only live polls. A camera dropout
        -- restarts continuous evidence but cannot keep extending this limit.
        if self:waiting() and live_wait then
            live_wait = live_wait + step
            if live_wait >= 2 * STABLE_INTERVAL then
                refs, arrival_refs, stable, sparse = {}, {}, 0, nil
                report.mode, report.references = 'unarmed', 0
                diagnostic('arrival census unresolved; resuming ordinary formation')
                return true
            end
        end
        if #sample.candidates < REF_LIMIT then
            -- After a confirmed cut, give a sparse live-camera census a bounded
            -- observed grace before falling back to ordinary formation creation.
            if self:waiting() then
                arrival_refs, stable = {}, 0
                report.mode = 'retired'
                live_wait = live_wait or 0
                if sparse == nil then
                    sparse = 0
                    return false
                end
                sparse = sparse + step
                if sparse < STABLE_INTERVAL then return false end
            elseif not sample.camera and sample.absent == REF_LIMIT then
                -- Both reads can lose the whole outgoing set before the new
                -- ships stream in. Keep its four identities during that gap,
                -- but require a full replacement set before retiring anything.
                return true
            end
            -- No qualified replacement set: do not infer travel from an empty query.
            refs, arrival_refs, stable, sparse = {}, {}, 0, nil
            report.mode, report.references = 'unarmed', 0
            diagnostic('insufficient validated native references; preserving ordinary formation')
            return true
        end
        if self:waiting() then
            sparse = nil
            local present = sample.arrival_present
            if #arrival_refs == 0 then
                -- This is the first confirmed arrival sample. Its preceding
                -- interval was unobserved or still in transit.
                arrival_refs, stable = sample.candidates, 0
                report.mode = 'settling'
                return false
            end
            if present ~= REF_LIMIT then
                -- Do not wait indefinitely on an ambiguous continuously-changing set.
                refs, arrival_refs, stable, sparse = {}, {}, 0, nil
                report.mode, report.references = 'unsupported', 0
                diagnostic('replacement references unstable; preserving ordinary formation')
                return true
            end
            stable = stable + step
            if stable < STABLE_INTERVAL then return false end
            refs, arrival_refs, stable, sparse = arrival_refs, {}, 0, nil
            report.mode, report.references = 'tracking', #refs
            diagnostic('stable bridge presentation restored; rebuilding cosmetic formation')
            return true
        end
        if #refs == REF_LIMIT then
            local present, absent = sample.present, sample.absent
            if absent == REF_LIMIT then
                refs, arrival_refs, stable, sparse = {}, {}, 0, nil
                report.mode, report.references = 'retired', 0
                live_wait = nil
                report.generation = report.generation + 1
                diagnostic('validated native generation replaced; retiring cosmetic bridge formation')
                return false
            end
            if present == REF_LIMIT then return true end
            -- Partial disappearance is not the observed simultaneous generation cut.
            refs = sample.camera and sample.candidates or {}
            report.mode = #refs == REF_LIMIT and 'tracking' or 'unarmed'
            report.references = #refs
            diagnostic('partial native reference loss; preserving ordinary formation')
            return true
        end
        if sample.camera then
            refs = sample.candidates
            report.mode, report.references = 'tracking', #refs
        end
        return true -- identity at startup never prevents normal bridge creation
    end
    return observer
end
bridge_watch = make_bridge_watch()

local last_state, settle, poll = 0, 0, 0
local dead = false
local function tick(dt)
    if dead then return end
    dt = tonumber(dt) or 0
    if dt ~= dt or dt < 0 or dt > 1 then dt = 0 end
    state.elapsed = state.elapsed + dt
    local game = hf.hellforge_lua_game_state()
    local base_scene = clones_scenes[game]
    if not base_scene then
        if state.world then
            clear()
            log('scene cleared on level transition')
        elseif last_state ~= game then
            bridge_watch:reset(nil)
        end
        last_state, settle, poll = game, 0, 0
        return
    end
    if last_state ~= game then
        if state.world then clear() else bridge_watch:reset(nil) end
        settle, poll, last_state = 0, 0, game
    end
    settle = settle + dt
    -- On a confirmed cut, observe arrival during the ordinary scene warmup.
    -- Only the observer can run early. Formation creation stays gated below.
    if settle < 3 and not bridge_watch:waiting() then return end

    -- Validate world existence first; if an active world disappeared or changed, clear immediately
    -- so stale orbital_origins are never left exposed during same-state world transitions.
    local world = s.Application.main_world()
    if (state.world and world ~= state.world) or not world_exists(world) then
        if state.world then
            clear()
            settle = 0
        end
        return
    end

    if base_scene.name == 'ship' and not bridge_watch:allow(world, state.units, dt) then
        if state.world then
            clear(true) -- retain observer across same-world native scene replacement
            settle, poll = 0, 0
            log('cosmetic bridge formation retired for native scene lifecycle')
        end
        return
    end

    if not state.world then
        if settle < 3 then return end
        poll = poll + dt
        if poll < 0.1 then return end
        poll = 0
        if not build_scene_formation(world, game) then return end
    end

    step_simulation(world, state.active_scene_spec or base_scene, dt)
end

local previous = rawget(_G, 'update')
if type(previous) ~= 'function' then
    log('stopped: no update callback')
    return true
end
local function finish(dt, ok, ...)
    if not ok then error((...), 0) end
    local fine, err = pcall(tick, dt)
    if not fine then
        dead = true
        pcall(clear)
        log('stopped: ' .. tostring(err))
    end
    return ...
end

-- Preserve every original return value: pcall must remain the final argument.
rawset(_G, 'update', function(dt, ...)
    return finish(dt, pcall(previous, dt, ...))
end)

local shutdown = rawget(_G, 'shutdown')
if type(shutdown) == 'function' then
    rawset(_G, 'shutdown', function(...)
        dead = true
        pcall(clear)
        return shutdown(...)
    end)
end

log('waiting for Star Wars ship or surface scene')
return true

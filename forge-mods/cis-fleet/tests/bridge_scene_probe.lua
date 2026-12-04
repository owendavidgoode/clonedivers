-- Read-only game observation, one-shot, for before/during/after bridge travel.
-- Run through the existing QA Lua evaluator; never installs an update hook.
-- Numeric transforms are copied immediately: engine vectors are frame-temporary.
-- Only this diagnostic's small Lua cache changes; no engine data or scene changes.
local s = assert(rawget(_G, 'stingray'), 'Stingray unavailable')
local world = s.Application.main_world()
local result = { version = 2, world = tostring(world), levels = {}, ship_anchors = {},
    cameras = {}, resource_census = {}, unit_samples = {}, api_surface = {} }
if not world then return result end
if s.World.time then result.world_time = s.World.time(world) end
if s.World.delta_time then result.world_delta_time = s.World.delta_time(world) end
-- Enumerate exposed Lua API names only; never query guessed Flow/data keys.
for _, namespace in ipairs({'Level', 'DynamicData', 'Application', 'World', 'Unit'}) do
    local names = {}
    if type(s[namespace]) == 'table' then
        for name, value in pairs(s[namespace]) do
            if type(name) == 'string' and (name:find('flow') or name:find('data') or
                name:find('property') or name:find('time') or name:find('level')) then
                names[#names + 1] = name .. ':' .. type(value)
            end
        end
    end
    table.sort(names)
    result.api_surface[namespace] = names
end
local cache = rawget(_G, '__ClonediversBridgeProbeV2')
if not cache then
    cache = { world = nil, levels = {}, world_serial = 0, level_serial = 0, sample = 0 }
    rawset(_G, '__ClonediversBridgeProbeV2', cache)
end
cache.sample = cache.sample + 1
result.sample = cache.sample
-- Establish equality works on two independently returned handles before using it
-- as an identity signal. tostring(World/Level) gives only generic type labels.
result.world_equality_usable = world == s.Application.main_world()
if result.world_equality_usable then
    if cache.world ~= world then
        cache.world_serial = cache.world_serial + 1
        cache.levels = {}
    end
    result.world_serial = cache.world_serial
    cache.world = world
end
local function xyz(v)
    return { s.Vector3.x(v), s.Vector3.y(v), s.Vector3.z(v) }
end
local function pose_axes(pose)
    local row = { position = xyz(s.Matrix4x4.translation(pose)) }
    if s.Matrix4x4.x and s.Matrix4x4.y and s.Matrix4x4.z then
        row.right = xyz(s.Matrix4x4.x(pose))
        row.forward = xyz(s.Matrix4x4.y(pose))
        row.up = xyz(s.Matrix4x4.z(pose))
    end
    return row
end
-- Official World API: the last camera used to render this world. Unlike the
-- first eight camera-bearing units below, this is not an arbitrary scene camera.
if s.World.debug_camera_pose and s.Matrix4x4.translation then
    result.last_render_camera_pose = pose_axes(s.World.debug_camera_pose(world))
end
if s.World.levels then
    local levels = s.World.levels(world)
    local repeated = s.World.levels(world)
    local next_levels = {}
    for _, level in ipairs(levels) do
        local row = { identity = tostring(level) }
        local usable = false
        for _, second in ipairs(repeated) do if level == second then usable = true; break end end
        row.equality_usable = usable
        if usable and result.world_equality_usable then
            local serial
            for _, previous in ipairs(cache.levels) do
                if previous.level == level then serial = previous.serial; break end
            end
            if not serial then
                cache.level_serial = cache.level_serial + 1
                serial = cache.level_serial
            end
            row.serial = serial
            next_levels[#next_levels + 1] = { level = level, serial = serial }
        end
        if s.Level and s.Level.pose and s.Matrix4x4.translation then
            row.pose = pose_axes(s.Level.pose(level))
        end
        result.levels[#result.levels + 1] = row
    end
    cache.levels = next_levels
end
if s.World.units_by_resource then
    -- Existing scene/exterior resource from the authored pack's exemption list.
    local id = s.IdString64.from_hex('8cca2384fdbe9dc0')
    for _, unit in ipairs(s.World.units_by_resource(world, id)) do
        if s.Unit.alive(unit) and s.Unit.num_scene_graph_items(unit) > 0 then
            result.ship_anchors[#result.ship_anchors + 1] = {
                identity = tostring(unit),
                position = xyz(s.Unit.world_position(unit, 1)),
            }
        end
    end
end
-- Bounded supported metadata census finds actual bridge/camera resources instead
-- of assuming the exterior model exists in this scene. Never dereference old units.
if s.World.units and s.Unit.debug_name and s.Unit.num_cameras then
    local units = s.World.units(world)
    result.world_unit_count = #units
    result.scan_limit = 4096
    result.scan_truncated = #units > result.scan_limit
    local counts, sampled = {}, {}
    for i = 1, math.min(#units, result.scan_limit) do
        local unit = units[i]
        if s.Unit.alive(unit) then
            local label = s.Unit.debug_name(unit)
            counts[label] = (counts[label] or 0) + 1
            local node_count = s.Unit.num_scene_graph_items(unit)
            if not sampled[label] and #result.unit_samples < 32 and node_count > 0 then
                sampled[label] = true
                local row = { resource = label, nodes = node_count,
                    position = xyz(s.Unit.world_position(unit, 1)) }
                if s.Unit.id then row.unit_id_label = tostring(s.Unit.id(unit)) end
                result.unit_samples[#result.unit_samples + 1] = row
            end
            local camera_count = s.Unit.num_cameras(unit)
            if camera_count > 0 and s.Unit.camera and s.Camera and #result.cameras < 8 then
                local row = { resource = label, cameras = camera_count }
                if s.Unit.id then row.unit_id_label = tostring(s.Unit.id(unit)) end
                local camera = s.Unit.camera(unit, 1)
                if s.Camera.world_pose and s.Matrix4x4.translation then
                    row.pose = pose_axes(s.Camera.world_pose(camera))
                elseif s.Camera.world_position then
                    row.position = xyz(s.Camera.world_position(camera))
                end
                result.cameras[#result.cameras + 1] = row
            end
        end
    end
    for resource, count in pairs(counts) do
        result.resource_census[#result.resource_census + 1] = { resource = resource, count = count }
    end
    table.sort(result.resource_census, function(a, b)
        return a.count == b.count and a.resource < b.resource or a.count > b.count
    end)
    while #result.resource_census > 64 do table.remove(result.resource_census) end
end
local fleet = rawget(_G, 'ClonediversCisFleet')
if fleet then
    result.fleet = { scene = fleet.scene, count = fleet.count, status = fleet.status }
end
result.limitations = 'Serials are meaningful only when equality_usable is true; compare a new stable-orbit V2 baseline. Unit ID labels may be generic. Resource census is bounded, not a travel-state variable.'
return result

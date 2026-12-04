-- One-shot supported API observation. Root runs before / visibly during / after FTL.
-- No engine writes or callback installation. Only a bounded diagnostic Lua cache changes.
local s = assert(rawget(_G, 'stingray'), 'Stingray unavailable')
local w = s.Application.main_world()
local result = {version = 1, native_capital_resource = '0c6567f9e37920e1', capitals = {}, levels = {}}
if not w then result.no_world = true; return result end
local c = rawget(_G, '__ClonediversMinimalTransitProbe')
if not c then
    c = {world = nil, world_serial = 0, levels = {}, level_serial = 0, ids = {}, samples = 0}
    rawset(_G, '__ClonediversMinimalTransitProbe', c)
end
c.samples = c.samples + 1
result.sample = c.samples
result.world_equality_usable = w == s.Application.main_world()
if result.world_equality_usable then
    if w ~= c.world then
        c.world_serial = c.world_serial + 1
        c.levels, c.ids = {}, {}
    end
    c.world = w
    result.world_serial = c.world_serial
end
local function xyz(v) return {s.Vector3.x(v), s.Vector3.y(v), s.Vector3.z(v)} end
local function pose(p)
    local row = {position = xyz(s.Matrix4x4.translation(p))}
    if s.Matrix4x4.x and s.Matrix4x4.y and s.Matrix4x4.z then
        row.right, row.forward, row.up = xyz(s.Matrix4x4.x(p)), xyz(s.Matrix4x4.y(p)), xyz(s.Matrix4x4.z(p))
    end
    return row
end
if s.World.time then result.world_time = s.World.time(w) end
if s.World.debug_camera_pose then result.last_render_camera_pose = pose(s.World.debug_camera_pose(w)) end
if s.World.levels then
    local levels, repeated, next_levels = s.World.levels(w), s.World.levels(w), {}
    for _, level in ipairs(levels) do
        local row = {equality_usable = false}
        for _, other in ipairs(repeated) do if level == other then row.equality_usable = true; break end end
        if row.equality_usable and result.world_equality_usable then
            for _, previous in ipairs(c.levels) do if level == previous.level then row.serial = previous.serial; break end end
            if not row.serial then c.level_serial = c.level_serial + 1; row.serial = c.level_serial end
            next_levels[#next_levels + 1] = {level = level, serial = row.serial}
        end
        if s.Level and s.Level.pose then row.pose = pose(s.Level.pose(level)) end
        result.levels[#result.levels + 1] = row
    end
    c.levels = next_levels
end
if s.World.units_by_resource and s.Unit.id then
    -- This resource is observed resident (154 instances) in the actual V2 baseline.
    local units = s.World.units_by_resource(w, s.IdString64.from_hex(result.native_capital_resource))
    result.native_capital_count = #units
    result.capital_scan_limit = 256
    result.capital_scan_truncated = #units > result.capital_scan_limit
    local by_id, ids = {}, {}
    for i = 1, math.min(#units, result.capital_scan_limit) do
        local unit = units[i]
        if s.Unit.alive(unit) then
            -- Consume the frame-temporary IdString64 immediately; retain only its text.
            local value = s.Unit.id(unit)
            local label = value and tostring(value) or nil
            local id = label and (label:match('#ID%[([0-9a-fA-F]+)%]') or label) or nil
            if id and id ~= '0' and id ~= 'nil' and not by_id[id] then
                by_id[id] = unit
                ids[#ids + 1] = id
            end
        end
    end
    result.capitals_with_ids = #ids
    if #c.ids == 0 then
        table.sort(ids)
        for i = 1, math.min(#ids, 8) do c.ids[#c.ids + 1] = ids[i] end
    end
    for _, id in ipairs(c.ids) do
        local unit = by_id[id]
        local row = {id = id, present = unit ~= nil}
        if unit and s.Unit.num_scene_graph_items(unit) > 0 then
            row.position = xyz(s.Unit.world_position(unit, 1))
            if s.Unit.world_pose then row.pose = pose(s.Unit.world_pose(unit, 1)) end
            local camera = result.last_render_camera_pose
            if camera then
                row.camera_relative = {row.position[1] - camera.position[1],
                    row.position[2] - camera.position[2], row.position[3] - camera.position[3]}
            end
        end
        result.capitals[#result.capitals + 1] = row
    end
end
local fleet = rawget(_G, 'ClonediversCisFleet')
if fleet then result.fleet = {scene = fleet.scene, count = fleet.count, status = fleet.status} end
result.limits = 'Diagnostic only; no transit threshold, visibility change or travel-state inference. Selected IDs stay fixed until world changes. Equality serials are usable only when explicitly true.'
return result

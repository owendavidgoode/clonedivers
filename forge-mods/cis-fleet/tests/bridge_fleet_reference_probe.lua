-- One-shot read-only supported pose observation; no callback or engine mutation.
-- Root labels before / visibly-during / settled-after externally with screenshots.
local s = assert(rawget(_G, 'stingray'), 'Stingray unavailable')
local w = s.Application.main_world()
local out = {version = 1, owned = {}, native = {}, resources = {}, levels = {}, scan_limit = 256, native_limit = 8, owned_limit = 64}
if not w then out.no_world = true; return out end
local c = rawget(_G, '__ClonediversFleetReferenceProbe')
if not c then c = {world = nil, world_serial = 0, samples = 0}; rawset(_G, '__ClonediversFleetReferenceProbe', c) end
c.samples = c.samples + 1; out.sample = c.samples
out.world_equality_usable = w == s.Application.main_world()
if out.world_equality_usable then
    if w ~= c.world then
        c.world_serial = c.world_serial + 1
        c.native, c.native_initialized, c.owned, c.fleet_units = {}, false, {}, nil
        c.owned_generation = 0
    end
    c.world = w; out.world_serial = c.world_serial
end
local function xyz(v) return {s.Vector3.x(v), s.Vector3.y(v), s.Vector3.z(v)} end
local function pose(p)
    local r = {position = xyz(s.Matrix4x4.translation(p))}
    if s.Matrix4x4.x and s.Matrix4x4.y and s.Matrix4x4.z then
        r.right, r.forward, r.up = xyz(s.Matrix4x4.x(p)), xyz(s.Matrix4x4.y(p)), xyz(s.Matrix4x4.z(p))
    end
    return r
end
local function contains(list, unit)
    for i = 1, math.min(#list, out.scan_limit) do if list[i] == unit then return true end end
    return false
end
local function sample_unit(unit, row)
    row.alive = s.Unit.alive(unit)
    if not row.alive then return end
    row.nodes = s.Unit.num_scene_graph_items(unit)
    if row.nodes < 1 then return end
    row.world_position = xyz(s.Unit.world_position(unit, 1))
    if s.Unit.world_pose then row.world_pose = pose(s.Unit.world_pose(unit, 1)) end
    if s.Unit.local_pose then row.local_pose = pose(s.Unit.local_pose(unit, 1)) end
    if out.camera then
        row.camera_relative = {}
        for i = 1, 3 do row.camera_relative[i] = row.world_position[i] - out.camera.position[i] end
    end
end
if s.World.time then out.world_time = s.World.time(w) end
if s.World.debug_camera_pose then out.camera = pose(s.World.debug_camera_pose(w)) end
if s.World.levels and s.Level and s.Level.pose then
    local levels, repeated = s.World.levels(w), s.World.levels(w)
    for i = 1, math.min(#levels, 8) do
        out.levels[i] = {index = i, equality_usable = contains(repeated, levels[i]), pose = pose(s.Level.pose(levels[i]))}
    end
    out.levels_truncated = #levels > 8
end
local fleet = rawget(_G, 'ClonediversCisFleet')
local owned = {}
if fleet then
    out.fleet = {scene = fleet.scene, status = fleet.status, count = fleet.count, world_matches = fleet.world == w}
    if fleet.world == w then
        if c.fleet_units ~= fleet.units then
            c.fleet_units = fleet.units; c.owned = {}; c.owned_generation = (c.owned_generation or 0) + 1
        end
        out.owned_generation = c.owned_generation
        local caps = {}
        for _, list in ipairs({fleet.friendly_caps or {}, fleet.enemy_caps or {}}) do
            for _, cap in ipairs(list) do caps[#caps + 1] = cap end
        end
        for i = 1, math.min(#fleet.units, out.owned_limit) do
            local item = fleet.units[i]
            local row = {index = i, resource = item.hex, role = item.role, active = item.active}
            sample_unit(item.unit, row)
            for _, cap in ipairs(caps) do
                if cap.row and cap.row.unit == item.unit then
                    row.fixed_anchor = {cap.ax, cap.ay, cap.az}
                    row.computed_position = {cap.x, cap.y, cap.z}; break
                end
            end
            owned[#owned + 1] = {unit = item.unit, resource = item.hex}
            out.owned[#out.owned + 1] = row
        end
        out.owned_truncated = #fleet.units > out.owned_limit
    end
end
local function is_owned(unit)
    for _, item in ipairs(owned) do if item.unit == unit then return true end end
    return false
end
if s.World.units_by_resource and out.world_equality_usable then
    local current = {}
    for _, hex in ipairs({'0c6567f9e37920e1', '0f3f333c23700d53'}) do
        local list = s.World.units_by_resource(w, s.IdString64.from_hex(hex))
        local repeated = s.World.units_by_resource(w, s.IdString64.from_hex(hex))
        local rr = {resource = hex, count = #list, truncated = #list > out.scan_limit, owned_exclusion_usable = not out.owned_truncated}
        -- Prove each known same-resource Lua handle can be recognized in the query.
        for _, item in ipairs(owned) do
            if item.resource == hex and s.Unit.alive(item.unit) and (not contains(list, item.unit) or not contains(repeated, item.unit)) then
                rr.owned_exclusion_usable = false
            end
        end
        current[hex] = {list = list, repeated = repeated, report = rr}
        out.resources[#out.resources + 1] = rr
        if not c.native_initialized and rr.owned_exclusion_usable then
            local chosen = 0
            for i = 1, math.min(#list, out.scan_limit) do
                local unit = list[i]
                if chosen < 4 and #c.native < out.native_limit and s.Unit.alive(unit) and not is_owned(unit) and contains(repeated, unit) then
                    c.native[#c.native + 1] = {unit = unit, resource = hex, serial = #c.native + 1}
                    chosen = chosen + 1
                end
            end
        end
    end
    c.native_initialized = true -- Never silently replace vanished baseline handles.
    for _, item in ipairs(c.native) do
        local query = current[item.resource]
        local row = {serial = item.serial, resource = item.resource,
            present = contains(query.list, item.unit), repeated_query_present = contains(query.repeated, item.unit),
            owned_exclusion_usable = query.report.owned_exclusion_usable, matches_owned = is_owned(item.unit)}
        row.continuity_usable = row.present and row.repeated_query_present and row.owned_exclusion_usable and not row.matches_owned
        if row.continuity_usable then sample_unit(item.unit, row) end
        out.native[#out.native + 1] = row
    end
end
out.limits = 'Diagnostic only. No Unit.id, FTL flag, threshold, engine writes or callback. Cache stores bounded handles only until world change. Native continuity requires all explicit flags; vanished baseline handles are not rebound. Own generation changes invalidate own continuity.'
return out

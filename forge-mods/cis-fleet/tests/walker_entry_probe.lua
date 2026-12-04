-- One-shot read-only boarding-anchor observation through existing Lua APIs.
-- Exact node names are present in the actual Patriot/AT-TE BONES resource.
-- No hooks, new native addresses, input, mount requests or transforms are written.
local s = assert(rawget(_G, 'stingray'), 'Stingray unavailable')
local world = s.Application.main_world()
local result = {walkers = {}, anchor_source = 'authored BONES: interact_enter',
    note = 'Node pose is an authored anchor, not proof interaction eligibility or a clear path.'}
if not world then result.no_world = true; return result end
local function xyz(v) return {s.Vector3.x(v), s.Vector3.y(v), s.Vector3.z(v)} end
if s.World.time then result.world_time = s.World.time(world) end
if s.World.debug_camera_pose then
    result.last_render_camera = xyz(s.Matrix4x4.translation(s.World.debug_camera_pose(world)))
end
-- Optional helper already used by root's screenshot receipts. It is unchanged.
if type(agent) == 'table' and agent.controls and agent.controls.inspect then
    local ok, observation = pcall(agent.controls.inspect)
    if ok and type(observation) == 'table' then result.player_position = observation.position
    else result.player_observation_unavailable = tostring(observation) end
end
for _, resource in ipairs({'79e4b3d2da5e45e3', 'c2d449ecf7facab1'}) do
    local units = s.World.units_by_resource(world, s.IdString64.from_hex(resource))
    for _, unit in ipairs(units) do
        if s.Unit.alive(unit) then
            local count = s.Unit.num_scene_graph_items(unit)
            local row = {resource = resource, nodes = count, anchors = {}}
            if s.Unit.id then row.id = tostring(s.Unit.id(unit)) end
            if count > 0 then row.root_position = xyz(s.Unit.world_position(unit, 1)) end
            for _, name in ipairs({'interact_enter', 'cockpit', 'cockpit_rotator'}) do
                if s.Unit.has_node(unit, name) then
                    local node = s.Unit.node(unit, name)
                    local anchor = {node = node}
                    -- Lua node numbers are one-based; never pass zero to a pose API.
                    if type(node) == 'number' and node >= 1 and node <= count then
                        anchor.position = xyz(s.Unit.world_position(unit, node))
                        if name == 'interact_enter' and result.player_position then
                            local p, a = result.player_position, anchor.position
                            row.entry_delta = {a[1] - p[1], a[2] - p[2], a[3] - p[3]}
                            row.entry_horizontal_distance = math.sqrt(row.entry_delta[1]^2 + row.entry_delta[2]^2)
                            row.entry_distance = math.sqrt(row.entry_horizontal_distance^2 + row.entry_delta[3]^2)
                        end
                    else anchor.pose_refused = 'node outside one-based scene graph' end
                    row.anchors[name] = anchor
                end
            end
            result.walkers[#result.walkers + 1] = row
        end
    end
end
table.sort(result.walkers, function(a,b) return (a.entry_distance or math.huge) < (b.entry_distance or math.huge) end)
return result

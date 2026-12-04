local source = assert(arg[1])
local world, level, camera_x = {}, {}, 1
local own = {x=10}; local private = {x=20}; local native_a={x=100}; local native_b={x=200}
local lists={['0c6567f9e37920e1']={own,native_a},['0f3f333c23700d53']={native_b}}
local unstable=false
local function pose(x) return {position={x,2,3},x={1,0,0},y={0,1,0},z={0,0,1}} end
ClonediversCisFleet={world=world,scene='ship',count=2,status='ready',units={
 {unit=own,hex='0c6567f9e37920e1',role='capital',active=true},
 {unit=private,hex='1d3164c519d7b0c1',role='capital',active=true}},friendly_caps={},enemy_caps={}}
ClonediversCisFleet.friendly_caps={{row=ClonediversCisFleet.units[1],ax=10,ay=2,az=3,x=10,y=2,z=3}}
stingray={Application={main_world=function()return world end},
 World={time=function()return 123 end,levels=function()return{level}end,debug_camera_pose=function()return pose(camera_x)end,
 units_by_resource=function(_,hex)
  if not unstable then return lists[hex]end
  local output={};for i,u in ipairs(lists[hex])do output[i]={x=u.x}end;return output
 end},Level={pose=function()return pose(0)end},
 Vector3={x=function(v)return v[1]end,y=function(v)return v[2]end,z=function(v)return v[3]end},
 Matrix4x4={translation=function(p)return p.position end,x=function(p)return p.x end,y=function(p)return p.y end,z=function(p)return p.z end},
 IdString64={from_hex=function(v)return v end},
 Unit={alive=function(u)return not u.dead end,id=function()error('Unit.id forbidden')end,
 num_scene_graph_items=function()return 1 end,world_position=function(u)return{u.x,2,3}end,
 world_pose=function(u)return pose(u.x)end,local_pose=function(u)return pose(u.x)end}}
local function sample()return assert(loadfile(source))()end
local first=sample()
assert(first.world_serial==1 and #first.owned==2 and #first.native==2)
assert(first.native[1].world_position[1]==100 and first.native[1].continuity_usable)
assert(first.owned[1].fixed_anchor[1]==10 and first.owned[1].computed_position[1]==10)
-- Same references reordered; preserve native serial rather than changing by index.
lists['0c6567f9e37920e1']={native_a,own};camera_x=21;native_a.x=300
local moved=sample()
assert(moved.native[1].serial==1 and moved.native[1].world_position[1]==300)
assert(moved.native[1].camera_relative[1]==279 and moved.owned[1].world_position[1]==10)
assert(moved.owned_generation==first.owned_generation)
-- Vanished native does not silently rebind to a replacement in the same slot.
lists['0c6567f9e37920e1']={own,{x=999}}
local gone=sample();assert(not gone.native[1].present and not gone.native[1].world_position)
-- World changes reset baselines; unreadable equality gives no qualified native handles.
world={};ClonediversCisFleet.world=world;unstable=true
local uncertain=sample()
assert(uncertain.world_serial==2 and #uncertain.native==0)
assert(not uncertain.resources[1].owned_exclusion_usable)
-- More than64 own units cannot produce a falsely qualified native exclusion.
world={};ClonediversCisFleet.world=world;unstable=false
for i=3,65 do ClonediversCisFleet.units[i]={unit={x=i},hex='1d3164c519d7b0c1',role='capital'}end
local capped=sample();assert(capped.owned_truncated and #capped.owned==64 and #capped.native==0)
print('PASS fleet reference probe: direct own handles, no Unit.id, native exclusion/equality, reorder continuity, disappearance without rebind, world reset, uncertain equality and bounded own census')

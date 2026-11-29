-- Run with the installed game's Lua VM. No game process or game memory is used.
local source=assert(arg[1],'source path required')
local frame,game,available,spawned,destroyed,updates=0,3,true,0,0,0
local world={};local worlds={world};local logs={}
local function check(v,message) assert(v,message) end
local function id_ok(id) check(id.frame==frame,'retained a frame-temporary IdString64') end
local hf={
 hellforge_lua_info=function(i) i.build='25480438';i.bridge=3;i.sdk=20;return 1 end,
 hellforge_lua_game_state=function() return game end,
 hellforge_lua_mod=function() return {} end,
 hellforge_lua_log=function(_,text) logs[#logs+1]=text end,
}
package.loaded.ffi={cdef=function() end,load=function() return hf end,new=function() return {} end,
 sizeof=function() return 32 end,string=function(s) return s end}
local getenv=os.getenv;os.getenv=function(k) if k=='HELLFORGE_MODLOADER' then return 'fixture' end;return getenv(k) end
stingray={
 IdString64={from_hex=function(h) return {hex=h,frame=frame} end},
 Vector3=function(x,y,z) return {x,y,z} end,
 Quaternion={axis_angle=function(axis,angle) return angle end},
 Matrix4x4={from_quaternion_position=function(q,p) return {rotation=q,position=p} end},
 Application={main_world=function() return world end,worlds=function() return worlds end,
  can_get=function(_,id) id_ok(id);return available end},
 Unit={alive=function(u) return u.alive end,num_scene_graph_items=function() return 14 end,
  set_local_position=function(u,node,p) check(node==1,'Lua root index must be one');u.position=p end,
  set_local_rotation=function(_,node) check(node==1,'Lua root index must be one') end},
 World={spawn_unit=function(w,id,pose) id_ok(id);check(w==world,'wrong world');spawned=spawned+1;
   return {alive=true,resource=id.hex,position=pose.position} end,
  destroy_unit=function(w,u) check(w==world,'destroyed a stale world');check(u.alive,'double destroy');u.alive=false;destroyed=destroyed+1 end,
  update_unit=function(w,u) check(w==world and u.alive,'updated stale unit');updates=updates+1 end},
}
local original_calls=0
update=function(dt,marker) original_calls=original_calls+1;return 'original',nil,marker end
shutdown=function(marker) return 'shutdown',marker end
check(dofile(source)==true,'load')
local installed=update
check(dofile(source)==true and update==installed,'duplicate load wrapped update twice')
local function run(count)
 for i=1,count do frame=frame+1;local a,b,c=update(.1,'marker');check(a=='original' and b==nil and c=='marker','lost original returns') end
end
available=false;run(40);check(spawned==0,'spawned missing resources')
available=true;run(2);check(spawned==9 and ClonediversCisFleet.count==9,'formation size')
run(100);check(spawned==9 and updates>0,'duplicate formation or no movement')
game=6;run(1);check(destroyed==9 and ClonediversCisFleet.count==0,'prepare transition cleanup')
game=4;run(40);check(spawned==9,'spawned bridge formation in mission')
game=3;run(35);check(spawned==18,'did not rearm on next ship')
world={};worlds={world};run(2);check(destroyed==9,'dereferenced old world')
run(35);check(spawned==27,'did not rearm on world replacement')
local a,b=shutdown('marker');check(a=='shutdown' and b=='marker' and destroyed==18,'shutdown cleanup or returns')
run(40);check(spawned==27,'respawned after shutdown')
check(original_calls>200,'original update not preserved')
-- A partial spawn must clean up its own units and stop retrying; it must not
-- swallow the game's original callback errors.
ClonediversCisFleet=nil
local fail_original=false
update=function() if fail_original then error('original callback sentinel') end;return 'original',nil,'marker' end
shutdown=function() end
local real_nodes=stingray.Unit.num_scene_graph_items
stingray.Unit.num_scene_graph_items=function() return 0 end
check(dofile(source)==true,'fault fixture load')
local before_spawn,before_destroy=spawned,destroyed
run(40)
check(spawned==before_spawn+1 and destroyed==before_destroy+1,'partial spawn leaked')
run(40);check(spawned==before_spawn+1,'fault caused retry storm')
check(ClonediversCisFleet.status:find('stopped:',1,true)==1,'fault status absent')
fail_original=true
local ok,err=pcall(update,.1)
check(not ok and tostring(err):find('original callback sentinel',1,true),'swallowed original error')
stingray.Unit.num_scene_graph_items=real_nodes
print('CIS fleet: resource lifetime, bounds, transitions, cleanup, idempotence and callback tests passed')

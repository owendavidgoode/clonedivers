#!/usr/bin/env python3
"""Exercise the shipped Chaos 0.5.108 Lua bridge with the standalone LuaJIT DLL (zero game launch)."""
from __future__ import annotations

import ctypes
import hashlib
import json
import os
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
QA_DLL = Path('C:/Users/goode/Clonedivers-QA/qa/r22-24/HellForge/game/bin/lua51.dll')
LAB_DLL = Path('D:/ClaudeWork/clonedivers-lab/hang-integration-reviewed-astra/inputs/lua-vm/lua51.dll')
DLL = (Path(os.environ['CHAOS_LUA51_PATH']) if os.environ.get('CHAOS_LUA51_PATH')
       else QA_DLL if QA_DLL.exists()
       else LAB_DLL if LAB_DLL.exists() else Path('D:/HellForge/game/bin/lua51.dll'))


def main() -> int:
    lib = ctypes.CDLL(str(DLL))
    lib.luaL_newstate.restype = ctypes.c_void_p
    lib.luaL_openlibs.argtypes = [ctypes.c_void_p]
    lib.luaL_loadstring.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.luaL_loadstring.restype = ctypes.c_int
    lib.lua_pcall.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int]
    lib.lua_pcall.restype = ctypes.c_int
    lib.lua_tolstring.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.POINTER(ctypes.c_size_t)]
    lib.lua_tolstring.restype = ctypes.c_char_p
    lib.lua_close.argtypes = [ctypes.c_void_p]

    source = (ROOT / 'src/menu_bridge.lua').read_text(encoding='utf-8')
    harness = r'''
local checks=0
local function check(v) checks=checks+1; assert(v,'menu check '..checks..' (harness line '..debug.getinfo(2,'l').currentline..')') end
local text='session=123\nenabled=1\ncooldown_seconds=150\nlanding_grace_seconds=45\ntotal_cap=12\nfaction_cap=6\nsquad_size=4\nmission_budget=36\ndroid_weight=100\nsquid_weight=80\nbug_weight=100\nair_runs_enabled=1\natte_walker_support=1\n'
local specs,values,callbacks={},{},{}
local writes=0
local skybox_writes=0
local skybox_text=''
local allow_skybox_io=false
local allow_sortie_io=false
local sortie_text=nil
local receipt_text=''
local old_calls=0
local function env()
    local e={}
    for k,v in pairs(_G) do e[k]=v end
    e._G=e
    e.os={getenv=function(k) check(k=='LOCALAPPDATA'); return 'X:/fixture' end}
    e.io={open=function(path,mode)
        if allow_sortie_io and path=='X:/fixture/Clonedivers/ChaosAirReceipt.values' then
            check(mode=='wb')
            return {write=function(_,text) receipt_text=text return true end,close=function()return true end}
        end
        if allow_sortie_io and path=='X:/fixture/Clonedivers/ChaosAirSorties.values' then
            check(mode=='rb')
            if sortie_text==nil then return nil end
            return {read=function(_,n) check(n==4096); return sortie_text end,close=function() end}
        end
        if allow_skybox_io and path=='X:/fixture/Clonedivers/ChaosSkyboxOrigins.values' then
            check(mode=='wb'); skybox_writes=skybox_writes+1; skybox_text=''
            return {write=function(_,...)
                for i=1,select('#',...) do skybox_text=skybox_text..tostring(select(i,...)) end
            end,close=function() end}
        end
        check(path=='X:/fixture/Clonedivers/ChaosInvasions.values')
        if mode=='rb' then
            return {read=function(_,n) check(n==2048); return text end,close=function() end}
        end
        check(mode=='wb'); writes=writes+1; text=''
        return {write=function(_,...)
            for i=1,select('#',...) do text=text..tostring(select(i,...)) end
        end,close=function() end}
    end}
    e.ModOptionsMenu={
        register_option=function(id,s) check(not specs[id]); specs[id]=s; return true end,
        set=function(id,v) values[id]=v end,
        on_change=function(id,cb) callbacks[id]=cb end,
    }
    e.update=function() old_calls=old_calls+1 end
    return e
end
local e=env()
e.shutdown=function() end
local chunk=assert(loadstring(SOURCE,'chaos-menu')); setfenv(chunk,e); chunk()
local once=e.update; chunk(); check(e.update==once)
e.update()
local n=0; for _ in pairs(specs) do n=n+1 end
check(n==12); check(old_calls==1)
check(specs['chaos_invasions.enabled'].label=='ENABLE CHAOS INVASIONS')
check(specs['chaos_invasions.enabled'].mod=='Chaos Invasions')
check(specs['chaos_invasions.enabled'].mod_id=='clonedivers.chaos-invasions')
check(specs['chaos_invasions.enabled'].default==true)
check(values['chaos_invasions.enabled']==true)
check(specs['chaos_invasions.air_runs_enabled'].type=='toggle' and values['chaos_invasions.air_runs_enabled']==true)
check(specs['chaos_invasions.atte_walker_support'].type=='toggle' and values['chaos_invasions.atte_walker_support']==true)
check(specs['chaos_invasions.cooldown_seconds'].min==10 and specs['chaos_invasions.cooldown_seconds'].max==900)
check(specs['chaos_invasions.landing_grace_seconds'].min==6 and specs['chaos_invasions.landing_grace_seconds'].max==300)
check(specs['chaos_invasions.squad_size'].max==32 and specs['chaos_invasions.mission_budget'].max==25000)
check(values['chaos_invasions.cooldown_seconds']==150)
check(values['chaos_invasions.landing_grace_seconds']==45)
check(values['chaos_invasions.squad_size']==4)
check(values['chaos_invasions.mission_budget']==36)
check(values['chaos_invasions.squid_weight']==80)
check(not specs['chaos_invasions.enabled'].description:find('BLOCKED',1,true))
callbacks['chaos_invasions.enabled'](false)
check(text:find('enabled=0',1,true)~=nil); check(writes==1)
callbacks['chaos_invasions.cooldown_seconds']('chaos_invasions.cooldown_seconds',10)
check(text:find('cooldown_seconds=10',1,true)~=nil); check(writes==2)
callbacks['chaos_invasions.landing_grace_seconds'](6)
check(text:find('landing_grace_seconds=6',1,true)~=nil); check(writes==3)
callbacks['chaos_invasions.air_runs_enabled'](false)
check(text:find('air_runs_enabled=0',1,true)~=nil); check(writes==4)
callbacks['chaos_invasions.atte_walker_support'](false)
check(text:find('atte_walker_support=0',1,true)~=nil); check(writes==5)
local before=text
callbacks['chaos_invasions.cooldown_seconds'](9)
callbacks['chaos_invasions.landing_grace_seconds'](5)
callbacks['chaos_invasions.total_cap'](641)
callbacks['chaos_invasions.squad_size'](2.5)
callbacks['chaos_invasions.bug_weight'](0/0)
check(text==before and writes==5)
text=text:gsub('session=123','session=456')
callbacks['chaos_invasions.enabled'](true)
check(writes==5)
local other=env(); other.ModOptionsMenu=nil
chunk=assert(loadstring(SOURCE,'chaos-menu-absent')); setfenv(chunk,other); chunk(); other.update()
check(old_calls==2 and skybox_writes==0)
allow_skybox_io=true
local alive=true
local poses={[42]={-560,620,820},[43]={760,-720,980},[44]={-611,621,821}}
e.stingray={Application={worlds=function() return {'fleet_world'} end, main_world=function() return 'fleet_world' end},
            Unit={alive=function(u) return u~=nil and alive end,
                num_scene_graph_items=function() return 1 end,
                world_position=function(u,i) assert(i==1) return poses[u] end},
            Vector3={x=function(p) return p[1] end,y=function(p) return p[2] end,z=function(p) return p[3] end}}
local function fleet_fixture()
    local v={-560,620,820,kind='venator'}
    local l={760,-720,980,kind='lucrehulk'}
    e.ClonediversCisFleet={scene='surface',world='fleet_world',orbital_origins={friendly={v},enemy={l}},
        friendly_caps={{origin=v,kind=v.kind,row={unit=42}}},enemy_caps={{origin=l,kind=l.kind,row={unit=43}}}}
end
fleet_fixture()
other.stingray=e.stingray
other.ClonediversCisFleet=e.ClonediversCisFleet
other.update()
check(skybox_writes==1 and skybox_text:find('session=456',1,true))
skybox_writes=0
e.update()
check(skybox_writes==1 and skybox_text:find('session=123\ngeneration=1\n',1,true))
check(skybox_text:find('f=-560.00,620.00,820.00,venator,1\n',1,true))
check(skybox_text:find('e=760.00,-720.00,980.00,lucrehulk,2\ncomplete=2\n',1,true))
-- Deliberately stale formation coordinates must lose to the actual world pose.
e.ClonediversCisFleet.orbital_origins.friendly[1][1]=-300
poses[42][1]=-610
for _=1,3 do e.update(.25);check(skybox_writes==1) end
e.update(.25)
check(skybox_writes==2 and skybox_text:find('f=-610.00,620.00,820.00,venator,1\n',1,true))
alive=false
for _=1,4 do e.update(.25) end
check(skybox_writes==3 and skybox_text=='session=123\n')
alive=true
fleet_fixture()
e.update()
check(skybox_writes==4 and skybox_text:find('generation=2\n',1,true))
check(skybox_text:find('venator,3\n',1,true))
e.ClonediversCisFleet.friendly_caps[1].row.unit=44
for _=1,4 do e.update(.25) end
check(skybox_text:find('f=-611.00,621.00,821.00,venator,5\n',1,true))
poses[44]=nil
for _=1,4 do e.update(.25) end
check(not skybox_text:find('venator',1,true) and skybox_text:find('lucrehulk,4',1,true))
e.ClonediversCisFleet.friendly_caps[1].row.unit=43
for _=1,4 do e.update(.25) end
check(skybox_text=='session=123\n')
e.ClonediversCisFleet.friendly_caps[1].row.unit=42
e.ClonediversCisFleet.world='new_world'
e.stingray.Application={worlds=function() return {'new_world'} end,main_world=function() return 'new_world' end}
e.update(.01)
check(skybox_text:find('generation=3\n',1,true) and skybox_text:find('venator,6',1,true))
e.stingray.Unit.world_position=nil
for _=1,4 do e.update(.25) end
check(skybox_text=='session=123\n')
local skybox_before_clear=skybox_writes
e.ClonediversCisFleet=nil
e.update()
check(skybox_writes==skybox_before_clear and skybox_text=='session=123\n')
for _=1,200 do e.update() end
check(skybox_writes==skybox_before_clear)
-- Crash-proof 3D low-altitude aircraft dive sorties: Stingray World.spawn_unit + 1-based scene-graph spline animation
local spawned,destroyed,moves,rotations={},0,0,0
local live={}
local main_world='W1'
local worlds_list={'W1'}
local next_unit_nodes=3
local sortie_opens=0
local stale_touches=0
local function is_listed(w) for _,x in ipairs(worlds_list) do if x==w then return true end end return false end
local RESIDENT={fb909f602a347374=true,['4e401cc877093220']=true,['5da3526b21f1dc24']=true}
local orig_open=e.io.open
e.io.open=function(p,m)
    if p=='X:/fixture/Clonedivers/ChaosAirSorties.values' then sortie_opens=sortie_opens+1 end
    return orig_open(p,m)
end
e.stingray={
    Vector3=setmetatable({},{__call=function(_,x,y,z) return {x,y,z} end}),
    Quaternion=setmetatable({from_elements=function(x,y,z,w)
        check(math.abs(x*x+y*y+z*z+w*w-1)<1e-3); return {x,y,z,w} end},
        {__call=function(_,x,y,z,w) return {x,y,z,w} end}),
    Matrix4x4={from_quaternion_position=function(q,p) return {q=q,p=p} end},
    IdString64={from_hex=function(h) check(type(h)=='string' and #h==16); return {id64=h} end},
    Application={
        main_world=function() return main_world end,
        worlds=function() local out={} for i,x in ipairs(worlds_list) do out[i]=x end return out end,
        -- Real engine re-hashes a plain string as a NAME: only IdString64 objects resolve to resident units
        can_get=function(kind,h) check(kind=='unit')
            return type(h)=='table' and RESIDENT[h.id64]==true end,
    },
    World={
        spawn_unit=function(w,h,pose)
            if not is_listed(w) then stale_touches=stale_touches+1 end
            check(w==main_world and type(h)=='table' and h.id64 and type(pose)=='table' and pose.p and pose.q)
            local u={hash=h.id64,w=w,pos=pose.p,nodes=next_unit_nodes}
            spawned[#spawned+1]=u; live[u]=true; return u end,
        destroy_unit=function(w,u) if not is_listed(w) then stale_touches=stale_touches+1 end
            check(live[u]==true); destroyed=destroyed+1; live[u]=nil end,
    },
    Unit={
        alive=function(u) if not is_listed(u.w) then stale_touches=stale_touches+1 end return live[u]==true end,
        num_scene_graph_items=function(u) if not is_listed(u.w) then stale_touches=stale_touches+1 end return u.nodes end,
        -- Stingray Lua Unit scene-graph nodes are 1-based (passing 0 faults SceneGraph with index=-1!)
        set_local_position=function(u,n,p) check(type(n)=='number' and n>=1); moves=moves+1; u.pos=p end,
        set_local_rotation=function(u,n,q) check(type(n)=='number' and n>=1); rotations=rotations+1; u.rot=q end,
    },
}
local packets={}
local markers={created=0,freed=0,blue=0,red=0,delivered=0}
e.stingray.Color=function(a,r,g,b)return {a,r,g,b}end
e.stingray.World.create_line_object=function(w,through)
    assert(w==main_world and through==false);markers.created=markers.created+1;return {w=w}
end
e.stingray.World.destroy_line_object=function(w,l)
    if not is_listed(w) then stale_touches=stale_touches+1 end
    assert(l.w==w);markers.freed=markers.freed+1
end
e.stingray.LineObject={
    reset=function(l) l.count=0 end,
    add_line=function(l,c,a,b)
        assert(is_listed(l.w))
        if c[1]==0 then
            assert(c[2]==0 and c[3]==0 and c[4]==0 and a[3]==-5000 and b[3]==-5000)
            l.count=l.count+1;l.hide=true;return
        end
        assert(c[1]==255 or c[1]==210);l.hide=false
        if l.count%25==0 then
            assert(c[1]==255 and b[3]-a[3]>=86 and b[3]-a[3]<=90 and a[1]==b[1] and a[2]==b[2])
            if c[2]>c[4] then markers.red=markers.red+1;markers.rxyz=a
            else markers.blue=markers.blue+1;markers.bxyz=a end
        else
            assert(c[1]==210 and math.abs(b[3]-a[3])<=44.001)
        end
        l.count=l.count+1
    end,
    dispatch=function(w,l)
        assert(w==l.w and w==main_world and l.count<=200 and l.count%25==0)
        packets[l]=not l.hide
        markers.delivered=markers.delivered+1
    end
}
allow_sortie_io=true
-- Session handshake, skybox and aircraft work with no options menu.
other.stingray=e.stingray
other.io.open=e.io.open
sortie_text='session=456\nstate=4\ns=1,arc170,-170.0,0.0,66.0,0.0,0.0,42.0,150.0,0.0,68.0,1.75\n'
for _=1,6 do other.update(1/60) end
check(#spawned==1 and sortie_opens>0)
sortie_text='session=456\nstate=0\n'
other.update(1/60)
check(destroyed==1)
spawned,destroyed,moves,rotations,live,sortie_opens={},0,0,0,{},0
markers={created=0,freed=0,blue=0,red=0,delivered=0}
sortie_text=nil
e.update(1/60)
check(#spawned==0)
sortie_text='session=123\nstate=4\n'..
    's=1,arc170,-170.0,0.0,66.0,0.0,0.0,42.0,150.0,0.0,68.0,1.75\n'..
    's=2,vulture,0.0,-170.0,66.0,0.0,0.0,42.0,0.0,150.0,68.0,1.75\n'..
    's=3,ywing,170.0,0.0,64.0,0.0,0.0,46.0,-150.0,0.0,68.0,1.95\n'
for _=1,6 do e.update(1/60) end
check(#spawned==3)
check(not receipt_text:find('visual='))
check(markers.blue>0 and markers.red>0 and markers.blue==2*markers.red)
check(markers.bxyz[3]==10 and markers.rxyz[3]==8)
check(markers.created==1 and markers.delivered>0)
check(spawned[1].hash=='fb909f602a347374')
check(spawned[2].hash=='5da3526b21f1dc24')
check(spawned[3].hash=='4e401cc877093220') -- Y-Wing falls back to the resident stock Eagle-1 BTL-B unit
for _=1,25 do e.update(1/60) end
check(receipt_text=='session=123\nvisual=1,arc170\nvisual=2,vulture\nvisual=3,ywing\ncomplete\n')
check(moves>=75 and rotations>=75) -- 3 aircraft x 26 animated frames each (1-based node=1)
local p1=spawned[1].pos
check(p1[1]>-170 and p1[1]<150 and p1[3]<66 and p1[3]>30) -- diving along the low-altitude spline
check(#spawned==3) -- already-seen seqs never respawn
for _=1,120 do e.update(1/60) end
check(receipt_text=='session=123\ncomplete\n')
for _,lit in pairs(packets) do check(not lit) end
check(destroyed==3) -- each aircraft auto-destroys after dur_s
check(#spawned==3)
-- Zero-node unit (num_scene_graph_items <= 0) is destroyed immediately on spawn and never passed to set_local_position
local moves_before_zero=moves
next_unit_nodes=0
sortie_text='session=123\nstate=4\ns=4,arc170,-170.0,0.0,66.0,0.0,0.0,42.0,150.0,0.0,68.0,5.0\n'
for _=1,6 do e.update(1/60) end
check(#spawned==4 and destroyed==4 and live[spawned[4]]==nil and moves==moves_before_zero)
next_unit_nodes=3
-- A new seq spawns; a truncated header (no state= line) is NOT authoritative; state=0 tears down immediately
sortie_text='session=123\nstate=4\ns=5,arc170,-170.0,0.0,66.0,0.0,0.0,42.0,150.0,0.0,68.0,5.0\n'
for _=1,6 do e.update(1/60) end
check(#spawned==5 and live[spawned[5]]==true)
sortie_text='session=123\n'
for _=1,12 do e.update(1/60) end
check(destroyed==4 and live[spawned[5]]==true)
sortie_text=''
for _=1,12 do e.update(1/60) end
check(destroyed==4 and live[spawned[5]]==true)
sortie_text='session=123\nstate=0\n'
for _=1,6 do e.update(1/60) end
check(destroyed==5 and live[spawned[5]]==nil)
for _,lit in pairs(packets) do check(not lit) end
-- World switch while old world still exists: aircraft destroyed in their (listed) world
sortie_text='session=123\nstate=4\ns=6,vulture,0.0,-170.0,66.0,0.0,0.0,42.0,0.0,150.0,68.0,5.0\n'
for _=1,6 do e.update(1/60) end
check(#spawned==6 and live[spawned[6]]==true)
worlds_list={'W1','W2'}
main_world='W2'
e.update(1/60)
check(destroyed==6 and stale_touches==0)
-- World destroyed WHILE ClonediversCisFleet.world still holds stale 'W2' and main_world==nil:
-- world_exists(s, w) rejects 'W2' BEFORE w~=active_sortie_world, dropping handles with ZERO native touches!
sortie_text='session=123\nstate=4\ns=7,arc170,-170.0,0.0,66.0,0.0,0.0,42.0,150.0,0.0,68.0,5.0\n'
for _=1,12 do e.update(1/60) end
check(#spawned==7 and live[spawned[7]]==true and spawned[7].w=='W2')
e.ClonediversCisFleet={world='W2'}
worlds_list={}
main_world=nil
sortie_text='session=123\nstate=4\ns=8,arc170,-170.0,0.0,66.0,0.0,0.0,42.0,150.0,0.0,68.0,5.0\n'
for _=1,12 do e.update(1/60) end
check(destroyed==6 and #spawned==7 and stale_touches==0 and live[spawned[7]]==true)
e.ClonediversCisFleet=nil
-- Stale session token is ignored
worlds_list={'W3'}
main_world='W3'
sortie_text='session=999\nstate=4\ns=9,arc170,-170.0,0.0,66.0,0.0,0.0,42.0,150.0,0.0,68.0,5.0\n'
for _=1,12 do e.update(1/60) end
check(#spawned==7)
-- Fail closed: no IdString64.from_hex, or no can_get -> zero spawns (never an unverified resource)
local saved_ids=e.stingray.IdString64
e.stingray.IdString64=nil
sortie_text='session=123\nstate=4\ns=10,arc170,-170.0,0.0,66.0,0.0,0.0,42.0,150.0,0.0,68.0,1.75\n'
for _=1,12 do e.update(1/60) end
check(#spawned==7)
e.stingray.IdString64=saved_ids
local saved_can_get=e.stingray.Application.can_get
e.stingray.Application.can_get=nil
sortie_text='session=123\nstate=4\ns=11,arc170,-170.0,0.0,66.0,0.0,0.0,42.0,150.0,0.0,68.0,1.75\n'
for _=1,12 do e.update(1/60) end
check(#spawned==7)
e.stingray.Application.can_get=saved_can_get
-- Malformed durations and non-resident units are refused without spawning
e.stingray.Application.can_get=function() return false end
sortie_text='session=123\nstate=4\ns=12,arc170,-170.0,0.0,66.0,0.0,0.0,42.0,150.0,0.0,68.0,1.75\ns=13,vulture,0,0,60,0,0,40,1,1,60,99.0\np=1,blue,10,20,12,2.5\n'
for _=1,12 do e.update(1/60) end
check(#spawned==7)
e.stingray.Application.can_get=saved_can_get
-- 0.5.51: 8 concurrent extended climb-out sorties (9th capped cleanly) + 175 m/s Vulture spline;
-- legacy p= blue/red cylinder pillar commands are completely ignored (zero fake cylinder pillars spawned!).
RESIDENT['75b8932f980dd39c']=true
RESIDENT['07e40fd5ccb24748']=true
local scales=0
e.stingray.Unit.set_local_scale=function(u,n,sc)
    scales=scales+1; u.scale=sc
end
local before_50=#spawned
local destroyed_50=destroyed
local batch={'session=123\nstate=4\n'}
batch[#batch+1]='s=21,vulture,-310.0,0.0,147.0,0.0,0.0,46.0,460.0,0.0,257.0,4.40\n'
for idx=2,9 do
    batch[#batch+1]=string.format('s=%d,arc170,-420.0,0.0,172.0,0.0,0.0,48.0,650.0,0.0,292.0,4.20\n',20+idx)
end
batch[#batch+1]='p=2,blue,120.0,240.0,12.0,2.50\np=3,red,-80.0,140.0,15.0,3.65\n'
sortie_text=table.concat(batch)
for _=1,6 do e.update(1/60) end
-- Exactly 8 aircraft spawned (9th aircraft capped at 8, ZERO fake cylinder pillars spawned, ZERO scale calls!)
check(#spawned==before_50+8 and scales==0)
for idx=before_50+1,#spawned do
    check(spawned[idx].hash~='75b8932f980dd39c' and spawned[idx].hash~='07e40fd5ccb24748')
end
check(spawned[before_50+1].hash=='5da3526b21f1dc24')
-- Advance 3.0s (180 frames): 4.40s Vulture and 4.20s ARC-170 climb-out fighters are still climbing skyward!
for _=1,180 do e.update(1/60) end
local climb_v=spawned[before_50+1]
local climb_a=spawned[before_50+2]
check(live[climb_v]==true and climb_v.pos[1]>40 and climb_v.pos[3]>90)
check(live[climb_a]==true and climb_a.pos[1]>100 and climb_a.pos[3]>100)
-- Advance another 1.6s (96 frames): all 8 aircraft finish & clean up cleanly!
for _=1,96 do e.update(1/60) end
check(destroyed==destroyed_50+8)
for _=1,65 do e.update(1/60) end
check(stale_touches==0 and markers.created==markers.freed+1)
local function trial(seq,kind)
    sortie_text='session=123\nstate=4\ns='..seq..','..kind..',-420,0,172,448,-336.2,98.7,650,0,292,4.20\n'
    for _=1,32 do e.update(1/60) end
end
local dispatch=e.stingray.LineObject.dispatch
trial(31,'arc170')
check(receipt_text:find('visual=31,arc170') and markers.bxyz[1]==448 and markers.bxyz[2]==-336.2)
check(math.abs(markers.bxyz[3]-62.7)<0.001)
e.stingray.LineObject.dispatch=function(w,l)
    if l.hide then return dispatch(w,l) end
    return false
end
e.update(1/60)
check(not receipt_text:find('visual=') and not live[spawned[#spawned]])
trial(32,'vulture')
check(not receipt_text:find('visual=') and not live[spawned[#spawned]])
e.stingray.LineObject.dispatch=nil
trial(33,'arc170')
check(not receipt_text:find('visual=') and not live[spawned[#spawned]])
e.stingray.LineObject.dispatch=dispatch
trial(34,'vulture')
check(receipt_text:find('visual=34,vulture'))
sortie_text='session=123\nstate=0\n'
e.update(1/60)
check(not receipt_text:find('visual=') and not live[spawned[#spawned]] and stale_touches==0)
RESIDENT['f62538008a0edc18']=true
RESIDENT['81787742b65c43f4']=true
local blue_before,red_before=markers.blue,markers.red
trial(35,'tie_fighter')
check(spawned[#spawned].hash=='f62538008a0edc18' and receipt_text:find('visual=35,tie_fighter'))
trial(36,'tie_bomber')
check(spawned[#spawned].hash=='81787742b65c43f4' and receipt_text:find('visual=36,tie_bomber'))
check(markers.red==red_before and markers.blue>blue_before)
sortie_text='session=123\nstate=0\n'
e.update(1/60)
check(not receipt_text:find('visual=') and stale_touches==0)
for obj,lit in pairs(packets) do if is_listed(obj.w) then check(not lit) end end
-- Distinct overlapping markers. Cancelling a red command must not suppress blue.
local function both()
    sortie_text='session=123\nstate=4\ns=37,arc170,-420,0,172,448,-336.2,98.7,650,0,292,4.20\ns=38,vulture,-310,0,172,448,-336.2,96.7,460,0,292,4.40\n'
end
both()
for _=1,36 do e.update(1/60) end
local blue,red=spawned[#spawned-1],spawned[#spawned]
check(live[red] and live[blue] and receipt_text:find('visual=37,arc170') and receipt_text:find('visual=38,vulture'))
local count=#spawned
sortie_text=sortie_text:gsub('s=38,[^\n]+','cancel=38')
local r0,b0=markers.red,markers.blue
for _=1,12 do e.update(1/60) end
check(live[blue] and not live[red] and #spawned==count)
check(markers.red==r0 and markers.blue>b0)
check(not receipt_text:find('visual=38,') and receipt_text:find('visual=37,arc170'))
sortie_text='session=123\nstate=4\ncancel=37\ncancel=38\n'
local f0=markers.freed
for _=1,20 do e.update(1/60) end
check(not live[blue] and markers.freed==f0 and not receipt_text:find('visual='))
for obj,lit in pairs(packets) do if is_listed(obj.w) then check(not lit) end end
-- An incoming pass during the clear interval immediately takes the same list.
local c0=markers.created
trial(39,'vulture')
check(receipt_text:find('visual=39,vulture') and markers.created==c0)
sortie_text='session=123\nstate=4\ncancel=37\ncancel=38\ncancel=39\n'
for _=1,52 do e.update(1/60) end
check(markers.freed==f0 and not live[spawned[#spawned]])
for obj,lit in pairs(packets) do if is_listed(obj.w) then check(not lit) end end
for _=1,15 do e.update(1/60) end
check(markers.freed==f0+1 and stale_touches==0)
-- Replacing an aircraft in the same frame keeps a count of one but must
-- change the receipt immediately, even inside its normal 200 ms heartbeat.
trial(40,'arc170')
check(receipt_text:find('visual=40,arc170'))
sortie_text=sortie_text..'s=41,vulture,-420,0,172,448,-336.2,98.7,650,0,292,4.20\n'
e.update(0.05)
e.update(0.21)
check(receipt_text:find('visual=40,arc170') and not receipt_text:find('visual=41,'))
sortie_text=sortie_text:gsub('s=40,[^\n]+','cancel=40')
e.update(0.10)
check(not receipt_text:find('visual=40,') and receipt_text:find('visual=41,vulture'))
sortie_text='session=123\nstate=0\n'
e.update(1/60)
-- The engine can explicitly refuse a transform without throwing. No
-- visible acknowledgement may outlive the last valid frame.
trial(42,'arc170')
check(receipt_text:find('visual=42,arc170'))
local old_pos=e.stingray.Unit.set_local_position
e.stingray.Unit.set_local_position=function() return false end
e.update(1/60)
check(not receipt_text:find('visual=') and not live[spawned[#spawned]])
e.stingray.Unit.set_local_position=old_pos
sortie_text='session=123\nstate=0\n'
e.update(1/60)
-- A failed world enumeration is inconclusive. Withdraw the visual, never
-- touch the aircraft while uncertain, and retire it on confirmed ownership.
trial(43,'arc170')
local waiting=spawned[#spawned]
check(receipt_text:find('visual=43,arc170') and live[waiting])
local worlds=e.stingray.Application.worlds
local moves_before=moves
e.stingray.Application.worlds=function() error('world list temporarily unavailable') end
e.update(1/60)
check(not receipt_text:find('visual=') and live[waiting] and moves==moves_before)
e.stingray.Application.worlds=worlds
sortie_text='session=123\nstate=0\n'
for _=1,7 do e.update(1/60) end
check(not live[waiting] and stale_touches==0)
-- A failed write to clear the receipt must be retried, including in idle frames.
trial(44,'vulture')
check(receipt_text:find('visual=44,vulture'))
local open_before=e.io.open
local refused=0
e.io.open=function(p,m)
    if p=='X:/fixture/Clonedivers/ChaosAirReceipt.values' then
        return {write=function() refused=refused+1; return nil,'fixture refused' end,close=function()return true end}
    end
    return open_before(p,m)
end
sortie_text='session=123\nstate=0\n'
e.update(1/60)
check(refused>0 and not live[spawned[#spawned]])
e.io.open=open_before
e.update(1/60)
check(not receipt_text:find('visual='))
-- Each explicit engine refusal retires only the affected visual. A
-- throwing vector conversion cannot abort compaction of the active table.
local rotate=e.stingray.Unit.set_local_rotation
local upload=e.stingray.World.update_unit
local vector=e.stingray.Vector3
for id=45,47 do
    trial(id,'arc170')
    check(receipt_text:find('visual='..id..',arc170'))
    if id==45 then e.stingray.Unit.set_local_rotation=function() return false end end
    if id==46 then e.stingray.World.update_unit=function() return false end end
    if id==47 then e.stingray.Vector3=function() error('spline temporarily invalid') end end
    e.update(1/60)
    check(not live[spawned[#spawned]] and not receipt_text:find('visual='))
    e.stingray.Unit.set_local_rotation=rotate
    e.stingray.World.update_unit=upload
    e.stingray.Vector3=vector
    sortie_text='session=123\nstate=0\n'
    e.update(1/60)
end
-- After a transient exception the bridge still owns the aircraft. Withdraw
-- immediately and retry retirement only while that world is still present.
trial(49,'arc170')
local actor49=spawned[#spawned]
local alive_ok=e.stingray.Unit.alive
local prior_moves=moves
e.stingray.Unit.alive=function() error('alive unavailable') end
e.update(1/60)
check(live[actor49] and moves==prior_moves and not receipt_text:find('visual='))
e.stingray.Unit.alive=alive_ok
for _=1,12 do e.update(1/60) end
check(not live[actor49] and stale_touches==0 and moves==prior_moves,'actor lost on transient alive failure')
-- Retry a refused release after state change without renewing the receipt.
trial(50,'vulture')
local actor50=spawned[#spawned]
local destroy_ok=e.stingray.World.destroy_unit
local release_calls=0
e.stingray.World.destroy_unit=function() release_calls=release_calls+1 return false end
sortie_text='session=123\nstate=0\n'
e.update(1/60)
check(live[actor50] and release_calls==1 and not receipt_text:find('visual='))
e.stingray.World.destroy_unit=destroy_ok
for _=1,12 do e.update(1/60) end
check(not live[actor50] and stale_touches==0,'refused destroy leaked')
-- A persistent write error must not schedule a disk write every frame.
trial(51,'vulture')
local open_ok=e.io.open
local attempts=0
e.io.open=function(p,m)
    if p=='X:/fixture/Clonedivers/ChaosAirReceipt.values' then
        attempts=attempts+1
        return nil,'fixture unavailable'
    end
    return open_ok(p,m)
end
sortie_text='session=123\nstate=0\n'
for _=1,120 do e.update(1/60) end
print('two seconds / write attempts '..attempts)
assert(attempts>=2 and attempts<=22,'two seconds / write attempts '..attempts)
e.io.open=open_ok
for _=1,12 do e.update(1/60) end
check(not receipt_text:find('visual='))
-- Apply the original eight-unit limit to active and unreleased actors
-- together, even if all eight have been rejected repeatedly.
local function batch(start)
    local commands={'session=123\nstate=4\n'}
    for i=0,7 do commands[#commands+1]='s='..(start+i)..',vulture,-420,0,172,448,-336.2,98.7,650,0,292,4.20\n' end
    sortie_text=table.concat(commands)
    for _=1,32 do e.update(1/60) end
end
local n0=#spawned
batch(52)
check(#spawned==n0+8 and receipt_text:find('visual=59,vulture'))
local refuse_release=e.stingray.World.destroy_unit
e.stingray.World.destroy_unit=function()return false end
sortie_text='session=123\nstate=0\n'
for _=1,3 do e.update(1/60) end
check(not receipt_text:find('visual='))
batch(60)
check(#spawned==n0+8 and not receipt_text:find('visual='))
e.stingray.World.destroy_unit=refuse_release
for _=1,12 do e.update(1/60) end
for j=1,8 do check(not live[spawned[n0+j]]) end
check(stale_touches==0)
-- Refusing a clear leaves the previous packet visible, even after destroy.
-- Reuse just one list and start a fresh clean interval after recovery.
do
    local function idle(n)
        sortie_text='session=123\nstate=0\n'
        for _=1,n do e.update(1/60) end
    end
    idle(90)
    local made,freed=markers.created,markers.freed
    local deny,attempts,tracked=true,0,{}
    e.stingray.LineObject.dispatch=function(w,l)
        tracked[l]=true
        if deny and l.hide then
            attempts=attempts+1
            if attempts%2==0 then error('clear unavailable') end
            return false
        end
        return dispatch(w,l)
    end
    for i=68,71 do
        trial(i,'vulture')
        check(receipt_text:find('visual='..i..',vulture'))
        idle(120)
        check(not receipt_text:find('visual=') and not live[spawned[#spawned]])
    end
    local refused=attempts
    deny=false
    idle(30)
    deny=true
    idle(1)
    deny=false
    idle(42)
    local early=markers.freed-freed
    local get_worlds=e.stingray.Application.worlds
    e.stingray.Application.worlds=function() return nil end
    idle(1)
    e.stingray.Application.worlds=get_worlds
    idle(40)
    local interrupted=markers.freed-freed
    idle(30)
    local lit=0
    for l in pairs(tracked) do if packets[l] then lit=lit+1 end end
    check(markers.created==made+1 and markers.freed==freed+1 and lit==0)
    check(refused>=8 and refused<=88 and attempts==refused+1)
    check(early==0 and interrupted==0 and stale_touches==0)
    e.stingray.LineObject.dispatch=dispatch
end
-- A world vanishing during an inconclusive interval drops handles without
-- calling the engine on a retired world. Release is never attempted twice.
trial(72,'vulture')
local missing=spawned[#spawned]
local before_world_loss=destroyed
local world_list=e.stingray.Application.worlds
e.stingray.Application.worlds=function() return nil end
e.update(1/60)
check(live[missing] and not receipt_text:find('visual='))
worlds_list={}
main_world=nil
e.stingray.Application.worlds=world_list
for _=1,5 do e.update(1/60) end
check(destroyed==before_world_loss and live[missing] and stale_touches==0)
-- Permanent denial in the next world must not accumulate line lists or
-- defer shutdown. The old world's vanished list is never touched again.
do
    local made,freed=markers.created,markers.freed
    worlds_list={'W4'}
    main_world='W4'
    local calls=0
    e.stingray.LineObject.dispatch=function(w,l)
        if l.hide then calls=calls+1; return false end
        return dispatch(w,l)
    end
    trial(73,'arc170')
    check(receipt_text:find('visual=73,arc170'))
    sortie_text='session=123\nstate=0\n'
    for _=1,600 do e.update(1/60) end
    check(markers.created==made+1 and markers.freed==freed and calls>=80 and calls<=103)
    e.shutdown()
    e.shutdown()
    local final=calls
    for _=1,30 do e.update(1/60) end
    check(markers.freed==freed+1 and calls==final and stale_touches==0)
end
-- Destroy rejection must not leak one warning list per pass. A raised
-- destroy has unknown side effects and must never replay the handle.
do
    local engine=e.stingray
    e=env()
    e.shutdown=function() end
    e.stingray=engine
    e.stingray.LineObject.dispatch=dispatch
    specs,values,callbacks={},{},{}
    text=text:gsub('session=456','session=123')
    worlds_list={'W3'}
    main_world='W3'
    local reload=assert(loadstring(SOURCE,'chaos-menu')); setfenv(reload,e); reload()
    local function idle(n)
        sortie_text='session=123\nstate=0\n'
        for _=1,n do e.update(1/60) end
    end
    local W=e.stingray.World
    local destroy=W.destroy_line_object
    -- The last visible packet belongs to the list, not the aircraft.
    -- A temporary loss of the main world cannot prove that packet cleared.
    do
        local stranded,early,attempts=0,0,{}
        for i=1,3 do
            local packet,denied=nil,false
            local made,freed=markers.created,markers.freed
            attempts[i]=0
            e.stingray.LineObject.dispatch=function(w,l)
                if not l.hide then packet=l end
                if l.hide and (denied or (i==2 and w~=main_world)) then return false end
                return dispatch(w,l)
            end
            W.destroy_line_object=function(w,l)
                attempts[i]=attempts[i]+1
                if i~=1 and w~=main_world then return false end
                return destroy(w,l)
            end
            trial(i,'vulture')
            check(packet and packets[packet] and receipt_text:find('visual='..i..',vulture'))
            if i==1 then main_world=nil
            else worlds_list={'W3','other'}; main_world='other' end
            idle(i==2 and 4 or 90)
            check(not receipt_text:find('visual=') and not live[spawned[#spawned]])
            main_world='W3'; worlds_list={'W3'}
            denied=true
            idle(18)
            denied=false
            idle(46)
            if markers.freed~=freed then early=early+1 end
            idle(36)
            if packets[packet] then stranded=stranded+1 end
            check(stale_touches==0 and markers.created==made+1)
            if i==3 then
                -- A refused list at the retry limit remains reusable by a new marker.
                trial(4,'arc170')
                check(receipt_text:find('visual=4,arc170') and markers.created==made+1)
                W.destroy_line_object=destroy
                idle(90)
            end
            check(markers.freed==freed+1)
        end
        print('owner return: stranded='..stranded..' early='..early..' attempts='..table.concat(attempts,','))
        check(stranded==0 and early==0)
        check(attempts[1]==1 and attempts[2]==2 and attempts[3]==4)
        W.destroy_line_object=destroy
        e.stingray.LineObject.dispatch=dispatch
    end
    local made,freed=markers.created,markers.freed
    local attempts,first,other=0,nil,0
    W.destroy_line_object=function(w,l)
        attempts=attempts+1
        if not first then first=l elseif first~=l then other=other+1 end
        return false
    end
    for i=72,75 do
        trial(i,'arc170')
        check(receipt_text:find('visual='..i..',arc170'))
        idle(180)
    end
    print('refused retirement over 4 cycles: created='..(markers.created-made)..' freed='..(markers.freed-freed)..' attempts='..attempts)
    check(markers.created==made+1 and markers.freed==freed and other==0 and not packets[first])
    check(attempts==16 and not receipt_text:find('visual='))
    idle(180)
    check(attempts==16)
    trial(76,'vulture')
    idle(62)
    check(attempts==17)
    W.destroy_line_object=destroy
    idle(20)
    check(markers.freed==freed+1 and markers.created==made+1)
    -- On a world change the old list remains owned until confirmed absent
    -- or released. No marker acknowledgements on the wrong world.
    trial(77,'vulture')
    attempts=0
    W.destroy_line_object=function() attempts=attempts+1; return false end
    worlds_list={'W3','W3b'}
    main_world='W3b'
    idle(4)
    check(attempts==1 and not receipt_text:find('visual='))
    local get=e.stingray.Application.worlds
    e.stingray.Application.worlds=function() return nil end
    idle(10)
    check(attempts==1 and markers.freed==freed+1)
    W.destroy_line_object=nil
    e.stingray.Application.worlds=get
    idle(10)
    check(attempts==1 and markers.freed==freed+1)
    W.destroy_line_object=destroy
    idle(20)
    check(markers.freed==freed+2)
    -- A binding may raise after consuming the list. Neither reset nor
    -- destruction can safely be attempted on that handle again.
    local uncertain,touches=nil,0
    local reset=e.stingray.LineObject.reset
    e.stingray.LineObject.reset=function(l)
        if l==uncertain then touches=touches+1 end
        return reset(l)
    end
    W.destroy_line_object=function(w,l)
        if l==uncertain then touches=touches+1 end
        uncertain=l
        destroy(w,l)
        error('after destroy')
    end
    trial(78,'arc170')
    idle(180)
    check(uncertain and markers.freed==freed+3)
    trial(79,'vulture')
    check(not receipt_text:find('visual=') and markers.created==made+3 and touches==0)
    worlds_list={'W3c'}
    main_world='W3c'
    W.destroy_line_object=destroy
    trial(80,'arc170')
    check(receipt_text:find('visual=80,arc170') and markers.created==made+4 and touches==0)
    idle(90)
    check(markers.freed==freed+4 and stale_touches==0)
    e.stingray.LineObject.reset=reset
    -- After capped refusals, shutdown gets one final opportunity.
    attempts=0
    W.destroy_line_object=function(w,l)
        attempts=attempts+1
        if attempts<=4 then return false end
        return destroy(w,l)
    end
    trial(81,'vulture')
    idle(180)
    check(attempts==4 and markers.freed==freed+4)
    e.shutdown()
    e.shutdown()
    idle(10)
    check(attempts==5 and markers.freed==freed+5 and stale_touches==0)
end
-- Standalone Empire and native Venator providers. Observe existing
-- units only. Only an accepted, current-hull pulse can draw a streak.
do
    text=text:gsub('session=%d+','session=123')
    allow_sortie_io,allow_skybox_io=true,true
    for _,kind in ipairs({'isd','venator'}) do
        local t=env()
        t.ModOptionsMenu=nil
        local shutdowns=0
        t.shutdown=function() shutdowns=shutdowns+1 end
        local u={alive=true}
        local lit,cleared,tip,last_z,scans=0,0,0,math.huge,0
        local vec=setmetatable({x=function(p)return p[1]end,y=function(p)return p[2]end,z=function(p)return p[3]end},
                               {__call=function(_,x,y,z)return {x,y,z}end})
        t.stingray={Vector3=vec,Color=function(...)return {...}end,Quaternion={},
            IdString64={from_hex=function(h)return {h}end},
            Application={worlds=function()return {'surface'}end,main_world=function()return 'surface' end},
            World={units_by_resource=function(w,h)
                check(w=='surface' and (h[1]=='7dcb6f44af36ada1' or h[1]=='0c6567f9e37920e1'))
                scans=scans+1
                return {u,u}
            end,create_line_object=function(w,through)check(w=='surface' and not through)return {}end,
            destroy_line_object=function()end},
            Unit={alive=function(a)return a.alive end,num_scene_graph_items=function()return 1 end,
                  world_position=function(a,node)check(a==u and node==1)return vec(700,300,910)end},
            LineObject={reset=function(l)l.n=0 end,add_line=function(l,c,a,b)
                if c[1]==0 then l.hidden=true return end
                l.n=l.n+1
                if l.n==1 then
                    check(a[3]<=last_z and a[3]>=10 and b[3]>=a[3] and b[3]-a[3]<25)
                    check(math.abs((a[1]-100)*1.5-(a[3]-10))<0.001)
                    last_z=a[3]
                    if a[3]==10 then tip=tip+1 end
                else
                    check(c[1]==235 and ((kind=='isd' and c[3]>c[4]) or (kind=='venator' and c[4]>c[3])))
                end
            end,dispatch=function(w,l)
                if l.hidden then cleared=cleared+1 else check(l.n==5) lit=lit+1 end
            end}}
        local function tick(n)for _=1,n do t.update(1/60) end end
        local body='session=123\nstate=4\nhulls='..kind..'\n'
        sortie_text=body
        local f=assert(loadstring(SOURCE,'native-hulls'))
        setfenv(f,t);f()
        tick(8)
        check(skybox_text:find('generation=1\nf=700.00,300.00,910.00,'..kind..',1\ncomplete=1\n',1,true))
        check(scans==2 and lit==0)
        sortie_text=body..'o=1,2,1,100,200,10\n'
        tick(10)
        check(lit==0)
        sortie_text=body..'o=2,1,1,100,200,10\n'
        tick(16)
        check(lit>=4 and lit<=6 and tip>0 and cleared>0)
        local seen=lit
        sortie_text=body
        tick(8)
        sortie_text=body..'o=2,1,1,100,200,10\n'
        tick(8)
        u.alive=false
        sortie_text=body..'o=3,1,1,100,200,10\n'
        tick(80)
        check(lit==seen and skybox_text=='session=123\n')
        t.shutdown()
        check(shutdowns==1)
    end
    -- Skybox capital-ship takedown command forwarding to ClonediversCisFleet.trigger_takedown
    do
        local t=env()
        t.ModOptionsMenu=nil
        t.shutdown=function()end
        local td_calls={}
        local world_ref={'SURFACE_W'}
        t.stingray={
            Vector3=function(x,y,z)return {x,y,z}end,
            Quaternion={},
            Application={
                worlds=function()return {world_ref}end,
                main_world=function()return world_ref end,
            },
            World={},
            Unit={alive=function()return true end},
        }
        t.ClonediversCisFleet={
            world=world_ref,
            scene='surface',
            last_takedown_seq=0,
            trigger_takedown=function(seq,reason)
                td_calls[#td_calls+1]={seq,reason}
                t.ClonediversCisFleet.last_takedown_seq=seq
                return true
            end,
        }
        sortie_text='session=123\nstate=4\ntakedown=1,1\n'
        local f=assert(loadstring(SOURCE,'takedown-bridge'))
        setfenv(f,t);f()
        local function tick_td(n) for _=1,n do t.update(0.05) end end
        tick_td(8)
        check(#td_calls==1 and td_calls[1][1]==1 and td_calls[1][2]=='outpost')
        tick_td(12)
        check(#td_calls==1)
        sortie_text='session=123\nstate=4\ntakedown=2,3\n'
        tick_td(8)
        check(#td_calls==2 and td_calls[2][1]==2 and td_calls[2][2]=='extraction')
        t.shutdown()
    end
end
return checks
'''
    program = 'local SOURCE=' + json.dumps(source) + '\n' + harness
    state = lib.luaL_newstate()
    if not state:
        raise MemoryError('luaL_newstate failed')
    try:
        lib.luaL_openlibs(state)
        rc = lib.luaL_loadstring(state, program.encode('utf-8'))
        if not rc:
            rc = lib.lua_pcall(state, 0, 1, 0)
        value = lib.lua_tolstring(state, -1, None)
        message = value.decode('utf-8', errors='replace') if value else '(no result)'
        if rc:
            raise RuntimeError(message)
        count = int(message)
    finally:
        lib.lua_close(state)

    out_dir = ROOT / 'build'
    out_dir.mkdir(parents=True, exist_ok=True)
    proof = {
        'passed': True,
        'checks': count,
        'version': '0.5.108',
        'runtime': str(DLL),
        'runtime_sha256': hashlib.sha256(DLL.read_bytes()).hexdigest(),
        'source_sha256': hashlib.sha256(source.encode()).hexdigest(),
        'io_mocked': True,
        'game_launched': False,
    }
    (out_dir / 'menu-tests.json').write_text(json.dumps(proof, indent=2) + '\n', encoding='utf-8')
    print(f'PASS {count} LuaJIT menu checks (0.5.108); mocked IO; no game launch')
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)

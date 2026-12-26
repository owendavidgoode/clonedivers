-- HD2-Addon: mods/clonedivers/chaos_invasions
-- Session menu bridge via ModOptionsMenu + %LOCALAPPDATA%/Clonedivers/ChaosInvasions.values
-- Plus crash-proof Stingray World.spawn_unit 3D low-altitude aircraft dive sorties (ChaosAirSorties.values)
if rawget(_G,'ClonediversChaosBridgeLoaded') then return end
rawset(_G,'ClonediversChaosBridgeLoaded',true)
local rows = {
    {'enabled','ENABLE CHAOS INVASIONS',1,0,1,'Toggle cross-faction Chaos waves during missions (150s default cooldown, 45s landing grace).'},
    {'cooldown_seconds','EVENT COOLDOWN (SECONDS)',150,10,900,'Seconds between foreign Chaos waves after landing grace expires.'},
    {'landing_grace_seconds','LANDING GRACE (SECONDS)',45,6,300,'Initial seconds after landing before the first Chaos wave can trigger.'},
    {'total_cap','CHAOS POPULATION CAP (EXCLUDES SEAF)',12,1,640,'Maximum living Chaos-spawned foreign enemies across all invader factions.'},
    {'faction_cap','CHAOS CAP PER INVADER FACTION',6,1,400,'Maximum living Chaos-spawned enemies allowed for a single foreign faction.'},
    {'squad_size','UNITS PER EVENT',4,1,32,'Enemies dispatched per Chaos swarm cluster, Dropship, Warp Ship, or Terminid breach.'},
    {'mission_budget','MAXIMUM CHAOS UNITS PER MISSION',36,1,25000,'Total Chaos enemies allowed across an entire mission.'},
    {'droid_weight','DROID INVASION WEIGHT',100,0,200,'Relative weight for Automaton / CIS Dropship & Swarm invasions when mission faction is not Bots.'},
    {'squid_weight','SQUID SHIP WEIGHT',80,0,200,'Relative weight for Illuminate / Covenant invasions when mission faction is not Squids.'},
    {'bug_weight','BUG BREACH WEIGHT',100,0,200,'Relative weight for Terminid Swarm invasions when mission faction is not Bugs.'},
    {'air_runs_enabled','TACTICAL AIR & GUNSHIP RUNS (D11/D12)',1,0,1,'Enable periodic friendly Eagle Storm fighter runs and enemy gunship strafing runs on Difficulty 11 & 12.'},
    {'atte_walker_support','AUTONOMOUS REPUBLIC AT-TE SUPPORT (D12 CLONES)',1,0,1,'Deploy an autonomous outer-perimeter Republic AT-TE fire-support walker prototype on Level 12 Clone Wars.'},
}
local SORTIE_UNITS = {
    arc170      = {'fb909f602a347374', 'ca136dae685558c3', '4e401cc877093220'},
    ywing       = {'21f2f1745df2d0b9', '4e401cc877093220'},
    vulture     = {'5da3526b21f1dc24', 'bb81ac6eceb5273a'},
    tie_fighter = {'f62538008a0edc18', '4e401cc877093220'},
    tie_bomber  = {'81787742b65c43f4', '4e401cc877093220'},
}
local base = os and os.getenv and os.getenv('LOCALAPPDATA')
local path = base and (base .. '/Clonedivers/ChaosInvasions.values')
local skybox_path = base and (base .. '/Clonedivers/ChaosSkyboxOrigins.values')
local air_sorties_path = base and (base .. '/Clonedivers/ChaosAirSorties.values')
local active_session = nil
local skybox_tick = 0
local last_skybox_payload = nil
local sortie_poll_tick = 0
local last_sortie_seq = 0
local last_sortie_session,last_sortie_raw
local active_sortie_world = nil
local active_sorties = {}
local hull_request,last_pulse,bolts=nil,0,{}
local last_takedown_seq,pending_takedown_seq,pending_takedown_reason=0,0,1
-- Each surface spawn creates a distinct origins table and one persistent
-- entry per living capital. Neither array position nor mesh identifies a hull.
local world_exists
local origin_set, origin_world
local generation, next_hull = 0, 0
local hull_ids = {}
local function clear_origins()
    if origin_set or origin_world then
        origin_set,origin_world=nil,nil
        hull_ids={}
    end
end
local function read_hull_pose(s,unit)
    if not s.Unit.alive(unit) or s.Unit.num_scene_graph_items(unit)<1 then return end
    local p=s.Unit.world_position(unit,1)
    return s.Vector3.x(p),s.Vector3.y(p),s.Vector3.z(p)
end
-- A duplicated unit (including a unit claimed by both sides) has no reliable owner.
local function count_hulls(caps,seen)
    if type(caps)~='table' then return end
    for i=1,math.min(#caps,8) do
        local cap=caps[i]
        local unit=cap and cap.row and cap.row.unit
        if unit then seen[unit]=(seen[unit] or 0)+1 end
    end
end
local function format_origin_list(prefix, list, caps, s, out, present, seen)
    if type(list)~='table' or type(caps)~='table' then return 0 end
    local count=0
    for i=1,math.min(#list,8) do
        local entry,cap=list[i],caps[i]
        local unit=cap and cap.row and cap.row.unit
        if type(entry)=='table' and cap and cap.origin==entry and unit and
           cap.kind==entry.kind and seen[unit]==1 and not present[entry] then
            local ok,x,y,z=pcall(read_hull_pose,s,unit)
            local kind=entry.kind
            if ok and type(x)=='number' and type(y)=='number' and type(z)=='number' and
               math.abs(x)<50000 and math.abs(y)<50000 and z>100 and z<20000 and
               ((prefix=='f' and kind=='venator') or
                (prefix=='e' and (kind=='lucrehulk' or kind=='providence'))) then
                local old=hull_ids[entry]
                if not old or old.unit~=unit or old.kind~=kind or old.side~=prefix then
                    next_hull=next_hull+1
                    old={id=next_hull,unit=unit,kind=kind,side=prefix}
                end
                present[entry]=old
                out[#out+1]=string.format('%s=%.2f,%.2f,%.2f,%s,%d\n',prefix,x,y,z,kind,old.id)
                count=count+1
            end
        end
    end
    return count
end
local function write_skybox_payload(payload)
    local f=io.open(skybox_path,'wb')
    if not f then return end
    f:write(payload)
    f:close()
    last_skybox_payload=payload
end
-- Both packs replace these native Super Destroyer units. The Empire
-- pack has no CIS formation script. Observe existing surface hulls only,
-- never instantiate a skybox unit or keep a frame-local IdString64.
local function native_origins(s,w,kind,header)
    if origin_set~=kind or origin_world~=w then
        clear_origins()
        generation=generation+1
        origin_set,origin_world=kind,w
    end
    local rows={header,'generation='..generation..'\n'}
    local seen,found={},{}
    for _,hex in ipairs({'7dcb6f44af36ada1','0c6567f9e37920e1'}) do
        local units=s.World.units_by_resource(w,s.IdString64.from_hex(hex))
        if type(units)=='table' and #units<=256 then
            for _,u in ipairs(units) do
                if not seen[u] then
                    seen[u]=true
                    local ok,x,y,z=pcall(read_hull_pose,s,u)
                    if ok and type(x)=='number' and type(y)=='number' and type(z)=='number' and
                       math.abs(x)<50000 and math.abs(y)<50000 and z>100 and z<20000 then
                        local cap=hull_ids[u]
                        if not cap then
                            next_hull=next_hull+1
                            cap={unit=u,id=next_hull,kind=kind,side='f'}
                        end
                        found[u]=cap
                        rows[#rows+1]=string.format('f=%.2f,%.2f,%.2f,%s,%d\n',x,y,z,kind,cap.id)
                    end
                end
                if #rows>=10 then break end
            end
        end
        if #rows>=10 then break end
    end
    hull_ids=found
    if #rows==2 then return header end
    rows[#rows+1]='complete='..(#rows-2)..'\n'
    return table.concat(rows)
end
local function sync_skybox_origins(dt)
    if not skybox_path or not active_session then return end
    local fleet=rawget(_G,'ClonediversCisFleet')
    local s=rawget(_G,'stingray')
    local origins=type(fleet)=='table' and fleet.scene=='surface' and fleet.orbital_origins
    local header='session='..tostring(active_session)..'\n'
    if hull_request and (hull_request=='isd' or type(origins)~='table') then
        skybox_tick=skybox_tick+dt
        if origin_set==hull_request and origin_world==active_sortie_world and skybox_tick<1 then return end
        skybox_tick=0
        local w=active_sortie_world
        if world_exists(s,w) and s.Application.main_world()==w then
            local ok,payload=pcall(native_origins,s,w,hull_request,header)
            if ok then write_skybox_payload(payload) return end
        end
        clear_origins()
        if last_skybox_payload~=header then write_skybox_payload(header) end
        return
    end
    if type(origins)~='table' or not fleet.world then
        clear_origins()
        if last_skybox_payload and last_skybox_payload~=header then write_skybox_payload(header) end
        return
    end
    skybox_tick=skybox_tick+dt
    if origin_set==origins and origin_world==fleet.world and skybox_tick<1.0 then return end
    skybox_tick=0
    if not world_exists(s,fleet.world) or s.Application.main_world()~=fleet.world then
        clear_origins()
        if last_skybox_payload~=header then write_skybox_payload(header) end
        return
    end
    if origin_set~=origins or origin_world~=fleet.world then
        generation=generation+1
        origin_set,origin_world=origins,fleet.world
        hull_ids={}
    end
    local lines={header,'generation='..generation..'\n'}
    local present,seen={},{}
    count_hulls(fleet.friendly_caps,seen)
    count_hulls(fleet.enemy_caps,seen)
    local nf=format_origin_list('f',origins.friendly,fleet.friendly_caps,s,lines,present,seen)
    local ne=format_origin_list('e',origins.enemy,fleet.enemy_caps,s,lines,present,seen)
    hull_ids=present
    if nf+ne==0 then
        if last_skybox_payload~=header then write_skybox_payload(header) end
        return
    end
    lines[#lines+1]='complete='..(nf+ne)..'\n'
    write_skybox_payload(table.concat(lines))
end
local function make_flight_quat(s, vx, vy, vz, bank_rad)
    local flen=math.sqrt(vx*vx+vy*vy+vz*vz)
    local fx,fy,fz=0,1,0
    if flen>1e-4 then fx,fy,fz=vx/flen,vy/flen,vz/flen end
    local rx,ry,rz=fy,-fx,0
    local rlen=math.sqrt(rx*rx+ry*ry)
    if rlen>1e-4 then rx,ry=rx/rlen,ry/rlen else rx,ry,rz=1,0,0 end
    local ux=ry*fz-rz*fy
    local uy=rz*fx-rx*fz
    local uz=rx*fy-ry*fx
    if bank_rad~=0 then
        local cr,sr=math.cos(bank_rad),math.sin(bank_rad)
        rx,ry,rz,ux,uy,uz = rx*cr+ux*sr, ry*cr+uy*sr, rz*cr+uz*sr, ux*cr-rx*sr, uy*cr-ry*sr, uz*cr-rz*sr
    end
    local m00,m01,m02=rx,fx,ux
    local m10,m11,m12=ry,fy,uy
    local m20,m21,m22=rz,fz,uz
    local tr=m00+m11+m22
    local qx,qy,qz,qw
    if tr>0 then
        local q=math.sqrt(tr+1)*2
        qw=0.25*q; qx=(m21-m12)/q; qy=(m02-m20)/q; qz=(m10-m01)/q
    elseif m00>m11 and m00>m22 then
        local q=math.sqrt(1+m00-m11-m22)*2
        qw=(m21-m12)/q; qx=0.25*q; qy=(m01+m10)/q; qz=(m02+m20)/q
    elseif m11>m22 then
        local q=math.sqrt(1+m11-m00-m22)*2
        qw=(m02-m20)/q; qx=(m01+m10)/q; qy=0.25*q; qz=(m12+m21)/q
    else
        local q=math.sqrt(1+m22-m00-m11)*2
        qw=(m10-m01)/q; qx=(m02+m20)/q; qy=(m12+m21)/q; qz=0.25*q
    end
    local qn=math.sqrt(qx*qx+qy*qy+qz*qz+qw*qw)
    if qn>1e-6 then qx,qy,qz,qw=qx/qn,qy/qn,qz/qn,qw/qn else qx,qy,qz,qw=0,0,0,1 end
    if type(s.Quaternion.from_elements)=='function' then
        return s.Quaternion.from_elements(qx,qy,qz,qw)
    end
    return s.Quaternion(qx,qy,qz,qw)
end
-- A world handle is only touched while Application.worlds() still lists it (mirrors cis_fleet.lua world_exists);
-- without that API we fail closed and never dereference possibly-destroyed native handles.
world_exists=function(s, w)
    if w==nil then return false end
    -- nil means no trustworthy enumeration. Only a valid list proves absence.
    if type(s)~='table' or type(s.Application)~='table' or type(s.Application.worlds)~='function' then
        return nil
    end
    local ok,list=pcall(s.Application.worlds)
    if not ok or type(list)~='table' then return nil end
    for _,x in pairs(list) do if x==w then return true end end
    return false
end
-- One frame-local drawing list per world, never an entity, projectile or stratagem.
-- World ownership is checked every frame. Never touch a retired world's handles.
local lines,lines_world
local parked_time,park_retry=0,0
local release_tries,release_delay,release_unknown=0,0,false
local function park_lines(s)
    if not lines or release_unknown or not world_exists(s,lines_world) then return false end
    local L=s.LineObject
    if L.reset(lines)==false then return false end
    -- A non-empty replacement forces a fresh packet for this list.
    -- No actor or resource. Transparent 1 cm segments parked below the deck.
    local clear=s.Color(0,0,0,0)
    local a,b=s.Vector3(0,0,-5000),s.Vector3(0.01,0,-5000)
    for i=1,25 do if L.add_line(lines,clear,a,b)==false then return false end end
    return L.dispatch(lines_world,lines)~=false
end
local function release_lines(s,final,no_main)
    if not lines then return end
    local listed=world_exists(s,lines_world)
    if listed==nil then return end
    if listed then
        -- Losing the main world briefly is not a handoff. A non-main
        -- list can refuse the blank packet and retain its old marker.
        if no_main then return end
        -- Refusal leaves the list ours. Limit each retirement to four
        -- attempts spaced 100 ms apart, plus the final shutdown attempt.
        if release_unknown or (not final and (release_delay>0 or release_tries>=4)) then return end
        if type(s.World)~='table' or type(s.World.destroy_line_object)~='function' then return end
        if release_tries==0 then pcall(park_lines,s) end
        if not world_exists(s,lines_world) then return end
        release_tries,release_delay=release_tries+1,0.1
        local ok,released=pcall(s.World.destroy_line_object,lines_world,lines)
        -- Unlike aircraft, line lists have no liveness query. A throw can
        -- follow destruction. Never touch that handle again or replace it
        -- while its world could still own the list.
        if not ok then release_unknown=true; return end
        if released==false then return end
    end
    lines,lines_world=nil,nil
    release_tries,release_delay,release_unknown=0,0,false
    parked_time,park_retry=0,0
end
-- Only scalar offsets survive the frame. Adjacent ring segments share one
-- vertex within this dispatch, never a frame-temporary Vector3 across frames.
local ring_x,ring_y={},{}
for i=0,16 do
    local angle=i*math.pi/8
    ring_x[i],ring_y[i]=math.cos(angle),math.sin(angle)
end
-- A pulse exists only after the host observed one new orbital explosion.
-- Revalidate its live hull, then retain scalars for at most 100 ms. The
-- streak travels down the last part of the real hull-to-ground vector.
local function read_pulses(s,w,raw)
    for seq,gen,id,x,y,z in raw:gmatch('\no=(%d+),(%d+),(%d+),([%d%.%-]+),([%d%.%-]+),([%d%.%-]+)%f[%c]') do
        seq,x,y,z=tonumber(seq),tonumber(x),tonumber(y),tonumber(z)
        if seq and seq>last_pulse then
            last_pulse=seq
            if #bolts<3 and origin_world==w and generation==tonumber(gen) and
               x and y and z and math.abs(x)<5000 and math.abs(y)<5000 and math.abs(z)<2000 then
                for _,cap in pairs(hull_ids) do
                    if cap.id==tonumber(id) then
                        local ok,hx,hy,hz=pcall(read_hull_pose,s,cap.unit)
                        if ok and hx and hy and hz and hz-z>=80 then
                            local dx,dy,dz=hx-x,hy-y,hz-z
                            local len=math.sqrt(dx*dx+dy*dy+dz*dz)
                            if len<50000 and dx*dx+dy*dy>25 then
                                bolts[#bolts+1]={x=x,y=y,z=z,dx=dx/len,dy=dy/len,dz=dz/len,
                                    travel=math.min(225,len-12),age=0,kind=cap.kind}
                            end
                        end
                        break
                    end
                end
            end
        end
    end
end
local function draw_warnings(s,w,dt)
    for i=#bolts,1,-1 do
        local b=bolts[i]
        b.age=b.age+dt
        if b.age>0.10 or origin_world~=w then table.remove(bolts,i) end
    end
    if lines and (release_unknown or lines_world~=w) then return #active_sorties==0 end
    if #active_sorties==0 and #bolts==0 then
        -- A refused handoff may return this list to its owner without
        -- ever parking it. Finish the normal blank interval even when
        -- the destroy budget is exhausted. Never reset that budget here.
        if release_tries>0 and parked_time>=1 then
            if release_delay<=0 and release_tries<4 then release_lines(s) end
            return true
        end
        -- A destroyed line list can leave its last submitted packet visible.
        -- Replace that packet on the same handle for one second before retirement.
        if lines then
            park_retry=park_retry-dt
            if park_retry>0 then return true end
            local ok,blanked=pcall(park_lines,s)
            if not ok or not blanked then
                -- Retiring on refusal can strand the last visible packet.
                -- Retry on this list only. A new warning reuses it immediately.
                parked_time,park_retry=0,0.1
                return true
            end
            parked_time=parked_time+dt
            if parked_time>=1 then release_lines(s) end
        end
        return true
    end
    parked_time,park_retry=0,0
    local L=s.LineObject
    if not L or type(L.reset)~='function' or type(L.dispatch)~='function' or
       type(L.add_line)~='function' or type(s.World.create_line_object)~='function' or
       type(s.World.destroy_line_object)~='function' or not s.Color then return false end
    if not lines then
        lines=s.World.create_line_object(w,false)
        lines_world=w
    end
    if not lines or lines_world~=w or L.reset(lines)==false then return false end
    -- A new same-world marker can reuse an explicitly refused list.
    release_tries,release_delay=0,0
    for _,b in ipairs(bolts) do
        local head=b.travel*math.max(0,1-b.age/0.08)
        local tail=head+math.min(24,b.travel-head)*math.min(1,(0.10-b.age)*50)
        local glow=b.kind=='isd' and s.Color(235,64,255,110) or
            (b.kind=='venator' and s.Color(235,108,203,255) or s.Color(235,255,82,35))
        for i=0,4 do
            local dx,dy=0,0
            if i>0 then dx,dy=ring_x[i*4]*0.11,ring_y[i*4]*0.11 end
            local tip=s.Vector3(b.x+b.dx*head+dx,b.y+b.dy*head+dy,b.z+b.dz*head)
            local rear=s.Vector3(b.x+b.dx*tail,b.y+b.dy*tail,b.z+b.dz*tail)
            if L.add_line(lines,i==0 and s.Color(255,255,249,226) or glow,tip,rear)==false then return false end
        end
    end
    for _,a in ipairs(active_sorties) do
        local red=a.kind=='vulture'
        local color=red and s.Color(210,255,49,17) or s.Color(210,46,159,255)
        local core=red and s.Color(255,255,201,172) or s.Color(255,193,236,255)
        local x,y,z=a.tx,a.ty,a.tz
        -- Keep the light column stationary. Four tapered edges cover the full
        -- height, with no endpoint flicker or spokes crossing through the core.
        local top=s.Vector3(x,y,z+88)
        if L.add_line(lines,core,s.Vector3(x,y,z),top)==false then return false end
        local r=0.28+0.72*math.max(0,1-a.elapsed/a.dur)
        local prev=s.Vector3(x+r,y,z+0.06)
        for i=0,15 do
            local point=s.Vector3(x+ring_x[i+1]*r,y+ring_y[i+1]*r,z+0.06)
            if L.add_line(lines,color,prev,point)==false then return false end
            prev=point
            if i%4==0 then
                local dx,dy=ring_x[i],ring_y[i]
                local foot=s.Vector3(x+dx*0.12,y+dy*0.12,z)
                local mid=s.Vector3(x+dx*0.085,y+dy*0.085,z+44)
                local tip=s.Vector3(x+dx*0.05,y+dy*0.05,z+88)
                if L.add_line(lines,color,foot,mid)==false then return false end
                if L.add_line(lines,color,mid,tip)==false then return false end
            end
        end
    end
    return L.dispatch(w,lines)~=false
end

local receipt_path=base and (base..'/Clonedivers/ChaosAirReceipt.values')
local receipt_age,receipt_rows=0,0
-- Retain at most eight scalar identities. The actor table must never be kept
-- alive by this cache. One arrival and one cancellation can share a frame.
local receipt_ids,receipt_kinds,receipt_pending={},{},false
local receipt_delay,receipt_attempted=0,false
local function publish_air_receipt(dt)
    if receipt_pending and (receipt_attempted or receipt_delay>0) then return end
    local count,changed=0,receipt_pending
    for _,a in ipairs(active_sorties) do
        if a.visual then
            count=count+1
            if receipt_ids[count]~=a.seq or receipt_kinds[count]~=a.kind then changed=true end
        end
    end
    receipt_age=receipt_age+dt
    if not receipt_path or not active_session or
       (not changed and count==receipt_rows and (count==0 or receipt_age<0.2)) then return end
    local body={'session='..tostring(active_session)..'\n'}
    for _,a in ipairs(active_sorties) do
        if a.visual then body[#body+1]=string.format('visual=%d,%s\n',a.seq,a.kind) end
    end
    body[#body+1]='complete\n'
    -- Retry the next update once, then at most every 100 ms on persistent
    -- storage failures. Never write a cached body after an identity change.
    receipt_delay=receipt_pending and 0.1 or 0
    receipt_attempted,receipt_pending=true,true
    local file=io.open(receipt_path,'wb')
    if not file then return end
    local ok,written=pcall(file.write,file,table.concat(body))
    local closed,flushed=pcall(file.close,file)
    if not ok or not written or not closed or not flushed then return end
    local row=0
    for _,a in ipairs(active_sorties) do
        if a.visual then
            row=row+1
            receipt_ids[row],receipt_kinds[row]=a.seq,a.kind
        end
    end
    for i=count+1,receipt_rows do receipt_ids[i],receipt_kinds[i]=nil,nil end
    receipt_age,receipt_rows,receipt_pending=0,count,false
    receipt_delay,receipt_attempted=0,false
end
-- A rejected release or an inconclusive liveness query does not transfer
-- ownership. Retiring units and active units share the eight-slot maximum.
-- Only a newly confirmed world may be touched on the next service.
local retiring={}
local function release_aircraft(s,w,u,known_alive)
    if not known_alive then
        local listed=world_exists(s,w)
        if listed~=true then return listed==false end
        local ok,alive=pcall(s.Unit.alive,u)
        if not ok then return false end
        if not alive then return true end
    end
    local ok,released=pcall(s.World.destroy_unit,w,u)
    return ok and released~=false
end
local function defer_aircraft(w,u)
    retiring[#retiring+1]={world=w,unit=u,delay=0}
end
local function retry_releases(s,dt)
    for i=#retiring,1,-1 do
        local item=retiring[i]
        item.delay=item.delay-dt
        if item.delay<=0 then
            if release_aircraft(s,item.world,item.unit) then table.remove(retiring,i)
            else item.delay=0.1 end
        end
    end
end
local function destroy_all_sortie_units(s)
    bolts={}
    hull_request=nil
    if #active_sorties>0 then
        for i=1,#active_sorties do
            local a=active_sorties[i]
            if a and a.world and a.unit and type(s)=='table' and type(s.World)=='table' and type(s.Unit)=='table' and
               not release_aircraft(s,a.world,a.unit) then
                defer_aircraft(a.world,a.unit)
            end
        end
        active_sorties={}
        publish_air_receipt(0)
    end
end
-- Resource IDs must be IdString64 objects (cis_fleet.lua: IdString64.from_hex); a raw hex string would be
-- re-hashed as a resource NAME. Fail closed (nil) when from_hex or can_get is unavailable.
local function pick_resident_unit_from(s, cands)
    if type(cands)~='table' then return nil end
    local ids=(type(s.IdString64)=='table') and s.IdString64 or nil
    local from_hex=ids and ids.from_hex or nil
    local can_get=(type(s.Application)=='table') and s.Application.can_get or nil
    if type(from_hex)~='function' or type(can_get)~='function' then return nil end
    for i=1,#cands do
        local ok_id,id=pcall(from_hex,cands[i])
        if ok_id and id~=nil then
            local ok,avail=pcall(can_get,'unit',id)
            if ok and avail==true then return id end
        end
    end
    return nil
end
local function pick_resident_sortie_unit(s, kind)
    if not SORTIE_UNITS[kind] then return nil end
    return pick_resident_unit_from(s, SORTIE_UNITS[kind])
end
local function spawn_checked_unit(s, w, unit_hash, pos, rot)
    local ok,unit=false,nil
    if type(s.Matrix4x4)=='table' and type(s.Matrix4x4.from_quaternion_position)=='function' then
        local ok_p,pose=pcall(s.Matrix4x4.from_quaternion_position,rot,pos)
        if ok_p and pose~=nil then ok,unit=pcall(s.World.spawn_unit,w,unit_hash,pose) end
    end
    if not ok or not unit then
        ok,unit=pcall(s.World.spawn_unit,w,unit_hash,pos,rot)
    end
    if not ok or not unit then return nil end
    if type(s.Unit.num_scene_graph_items)=='function' then
        local ok_n,n_items=pcall(s.Unit.num_scene_graph_items,unit)
        if not ok_n or type(n_items)~='number' or n_items<=0 then
            if not release_aircraft(s,w,unit,true) then defer_aircraft(w,unit) end
            return nil
        end
    end
    return unit
end
local function spawn_sortie_aircraft(s, w, cmd)
    local unit_hash=pick_resident_sortie_unit(s,cmd.kind)
    if not unit_hash then return nil end
    local cx=2*cmd.xm-0.5*(cmd.x0+cmd.x1)
    local cy=2*cmd.ym-0.5*(cmd.y0+cmd.y1)
    local cz=2*cmd.zm-0.5*(cmd.z0+cmd.z1)
    local pos=s.Vector3(cmd.x0,cmd.y0,cmd.z0)
    local rot=make_flight_quat(s,2*(cx-cmd.x0),2*(cy-cmd.y0),2*(cz-cmd.z0),0)
    local unit=spawn_checked_unit(s,w,unit_hash,pos,rot)
    if not unit then return nil end
    -- Stingray's Lua Unit scene-graph bindings are 1-based (cis_fleet.lua); never pass 0.
    return {
        world=w,unit=unit,node=1,seq=cmd.seq,kind=cmd.kind,
        tx=cmd.xm,ty=cmd.ym,tz=cmd.zm-(cmd.kind=='vulture' and 34 or 36),frames=0,
        x0=cmd.x0,y0=cmd.y0,z0=cmd.z0,cx=cx,cy=cy,cz=cz,x1=cmd.x1,y1=cmd.y1,z1=cmd.z1,
        dur=cmd.dur,elapsed=0,bank=((cmd.seq%2)==0 and 0.36 or -0.36),
    }
end
-- Keep the entire transform inside one protected call. Void engine calls
-- return nil on success. An explicit refusal cannot attest a rendered pass.
local function move_sortie(s,a)
    local u=a.elapsed/a.dur
    local om=1-u
    local px=om*om*a.x0+2*om*u*a.cx+u*u*a.x1
    local py=om*om*a.y0+2*om*u*a.cy+u*u*a.y1
    local pz=om*om*a.z0+2*om*u*a.cz+u*u*a.z1
    local vx=2*om*(a.cx-a.x0)+2*u*(a.x1-a.cx)
    local vy=2*om*(a.cy-a.y0)+2*u*(a.y1-a.cy)
    local vz=2*om*(a.cz-a.z0)+2*u*(a.z1-a.cz)
    local pos=s.Vector3(px,py,pz)
    local rot=make_flight_quat(s,vx,vy,vz,a.bank*math.sin(u*math.pi))
    if s.Unit.set_local_position(a.unit,a.node,pos)==false then return false end
    if s.Unit.set_local_rotation(a.unit,a.node,rot)==false then return false end
    return type(s.World.update_unit)~='function' or s.World.update_unit(a.world,a.unit)~=false
end
local function suspend_sorties()
    bolts={}
    parked_time=0
    for _,a in ipairs(active_sorties) do a.cancelled,a.visual=true,false end
    publish_air_receipt(0)
end
local function service_air_sorties(dt)
    receipt_attempted=false
    receipt_delay=receipt_delay-dt
    if release_delay>0 then release_delay=release_delay-dt end
    local s=rawget(_G,'stingray')
    if not air_sorties_path or type(s)~='table' or type(s.World)~='table' or
       type(s.Unit)~='table' or (type(s.Vector3)~='table' and type(s.Vector3)~='function') or
       type(s.Quaternion)~='table' then
        suspend_sorties()
        return
    end
    if #retiring>0 then retry_releases(s,dt) end
    local w=nil
    if type(s.Application)=='table' and type(s.Application.main_world)=='function' then
        local ok_w,mw=pcall(s.Application.main_world)
        if ok_w and mw then w=mw end
    end
    if not w then
        local fleet=rawget(_G,'ClonediversCisFleet')
        if type(fleet)=='table' and fleet.world then w=fleet.world end
    end
    -- Between idle polls there is no handle to touch. Keep validating every
    -- active/parking frame, every poll and every main-world change.
    if w and w==active_sortie_world and #active_sorties==0 and #bolts==0 and not lines
       and receipt_rows==0 and not receipt_pending and sortie_poll_tick%6~=0 then
        sortie_poll_tick=sortie_poll_tick+1
        return
    end
    local listed=world_exists(s,w or active_sortie_world)
    if listed==nil then
        -- Never dereference unverified handles. Keep the existing bounded
        -- list only until a later update can safely retire or discard them.
        suspend_sorties()
        return
    end
    if not listed then w=nil end
    if lines and w~=lines_world then release_lines(s,false,not w) end
    if w~=active_sortie_world then
        destroy_all_sortie_units(s)
        active_sortie_world=w
        last_takedown_seq,pending_takedown_seq=0,0
    end
    if not w then
        if receipt_pending then publish_air_receipt(0) end
        return
    end
    sortie_poll_tick=sortie_poll_tick+1
    if #active_sorties>0 or #bolts>0 or (sortie_poll_tick%6)==1 then
        if active_session~=last_sortie_session then
            destroy_all_sortie_units(s)
            last_sortie_session=active_session
            last_sortie_seq,last_pulse=0,0
            last_takedown_seq,pending_takedown_seq=0,0
            last_sortie_raw=nil
        end
        local f=(active_session~=nil) and io.open(air_sorties_path,'rb') or nil
        if f then
            local raw=f:read(4096) or ''
            f:close()
            if raw~=last_sortie_raw then
                local f_sess=tonumber(raw:match('^session=(%d+)\n'))
                local f_state=tonumber(raw:match('\nstate=(%d+)\n'))
                -- Only a complete header with a matching registered session token and an explicit state= line is authoritative.
                if f_sess and f_state and f_sess==active_session then
                    if f_state~=4 then
                        destroy_all_sortie_units(s)
                        last_takedown_seq,pending_takedown_seq=0,0
                    else
                        local feed=raw:match('\nhulls=([a-z]+)\n')
                        hull_request=(feed=='venator' or feed=='isd') and feed or nil
                        local td_s,td_r=raw:match('\ntakedown=(%d+),(%d+)\n')
                        if td_s then
                            local ts=tonumber(td_s)
                            if ts and ts>last_takedown_seq then
                                pending_takedown_seq=ts
                                pending_takedown_reason=tonumber(td_r) or 1
                            end
                        end
                        read_pulses(s,w,raw)
                        for serial in raw:gmatch('\ncancel=(%d+)%f[%D]') do
                            local id=tonumber(serial)
                            for _,a in ipairs(active_sorties) do
                                if a.seq==id then a.cancelled=true end
                            end
                        end
                        for seq_s,kind,x0,y0,z0,xm,ym,zm,x1,y1,z1,dur in raw:gmatch(
                            's=(%d+),([%w_]+),([%-%d%.]+),([%-%d%.]+),([%-%d%.]+),([%-%d%.]+),([%-%d%.]+),([%-%d%.]+),([%-%d%.]+),([%-%d%.]+),([%-%d%.]+),([%-%d%.]+)') do
                            local seq=tonumber(seq_s)
                            local d=tonumber(dur)
                            if seq and d and d>=0.4 and d<=8.0 and seq>last_sortie_seq then
                                last_sortie_seq=seq
                                if #active_sorties+#retiring<8 then
                                    local spawned=spawn_sortie_aircraft(s,w,{
                                        seq=seq,kind=kind,
                                        x0=tonumber(x0) or 0,y0=tonumber(y0) or 0,z0=tonumber(z0) or 60,
                                        xm=tonumber(xm) or 0,ym=tonumber(ym) or 0,zm=tonumber(zm) or 35,
                                        x1=tonumber(x1) or 0,y1=tonumber(y1) or 0,z1=tonumber(z1) or 60,
                                        dur=d,
                                    })
                                    if spawned then active_sorties[#active_sorties+1]=spawned end
                                end
                            end
                        end
                    end
                end
                last_sortie_raw=raw
            end
        end
        if pending_takedown_seq>last_takedown_seq then
            local fleet=rawget(_G,'ClonediversCisFleet')
            if type(fleet)=='table' and fleet.world==w and fleet.scene=='surface'
               and type(fleet.trigger_takedown)=='function' then
                local rmap={[1]='outpost',[2]='escalation',[3]='extraction'}
                local ok_td,started=pcall(fleet.trigger_takedown,pending_takedown_seq,rmap[pending_takedown_reason] or 'objective')
                if ok_td and (started or (tonumber(fleet.last_takedown_seq) or 0)>=pending_takedown_seq or (tonumber(fleet.target_takedown_seq) or 0)>=pending_takedown_seq) then
                    last_takedown_seq=pending_takedown_seq
                end
            end
        end
    end
    local keep=1
    for i=1,#active_sorties do
        local a=active_sorties[i]
        a.elapsed=a.elapsed+dt
        local ok_a,alive=pcall(s.Unit.alive,a.unit)
        if not ok_a then
            defer_aircraft(a.world,a.unit)
        elseif not alive then
            -- already destroyed by engine
        elseif a.cancelled or a.elapsed>=a.dur then
            if not release_aircraft(s,a.world,a.unit,true) then defer_aircraft(a.world,a.unit) end
        else
            local ok_move,valid=pcall(move_sortie,s,a)
            if ok_move and valid then
                active_sorties[keep]=a
                keep=keep+1
            else
                if not release_aircraft(s,a.world,a.unit,true) then defer_aircraft(a.world,a.unit) end
            end
        end
    end
    for j=#active_sorties,keep,-1 do active_sorties[j]=nil end
    local ok,drew=pcall(draw_warnings,s,w,dt)
    if not ok or not drew then
        if lines and lines_world==w then pcall(park_lines,s) end
        destroy_all_sortie_units(s)
        return
    end
    for _,a in ipairs(active_sorties) do
        a.frames=a.frames+1
        a.visual=a.frames>=3 and a.elapsed>=0.35
    end
    publish_air_receipt(dt)
end
local function read()
    if not path then return nil end
    local f = io.open(path,'rb')
    if not f then return nil end
    local text = f:read(2048) or ''
    f:close()
    local values = {}
    for key,value in text:gmatch('([%w_]+)=(%d+)') do values[key]=tonumber(value) end
    if not values.session then return nil end
    for _,row in ipairs(rows) do
        local n=values[row[1]]
        if not n or n<row[4] or n>row[5] then return nil end
    end
    return values
end
local registered=false
local function step()
    if registered then return end
    local menu=rawget(_G,'ModOptionsMenu')
    local ready=type(menu)=='table' and type(menu.register_option)=='function' and
                type(menu.on_change)=='function' and type(menu.set)=='function'
    if active_session and not ready then return end
    local initial=read()
    if not initial then return end
    local session=initial.session
    active_session=session
    if not ready then return end
    registered=true
    for _,row in ipairs(rows) do
        local key,label,default,lo,hi,description=unpack(row)
        local id='chaos_invasions.'..key
        local toggle=(key=='enabled' or key=='air_runs_enabled' or key=='atte_walker_support')
        local default_value=default
        if toggle then default_value=default~=0 end
        local ok=menu.register_option(id,{
            mod='Chaos Invasions',mod_id='clonedivers.chaos-invasions',
            type=toggle and 'toggle' or 'slider',label=label,
            default=default_value,min=lo,max=hi,step=1,
            description=description,
        })
        if ok then
            local value=initial[key]
            if toggle then value=value~=0 end
            menu.set(id,value)
            menu.on_change(id,function(first,second)
                local value=first
                if first==id then value=second end
                if type(value)=='boolean' then value=value and 1 or 0 end
                if type(value)~='number' or value~=value or value<lo or value>hi or value%1~=0 then return end
                local current=read()
                if not current or current.session~=session then return end
                current[key]=value
                local f=io.open(path,'wb')
                if not f then return end
                f:write('session=',tostring(session),'\n')
                for _,r in ipairs(rows) do f:write(r[1],'=',tostring(current[r[1]]),'\n') end
                f:close()
            end)
        end
    end
end
local loader=rawget(_G,'CowboyBingusModLoader')
if type(loader)=='table' and type(loader.after_startup)=='function' then loader.after_startup(step) end
local previous=rawget(_G,'update')
local stopped=false
update=function(...)
    if stopped then
        if type(previous)=='function' then return previous(...) end
        return
    end
    local dt=select(1,...)
    if type(dt)~='number' or dt~=dt or dt<=0 or dt>0.25 then dt=1/60 end
    if not registered then pcall(step) end
    pcall(sync_skybox_origins,dt)
    pcall(service_air_sorties,dt)
    if type(previous)=='function' then return previous(...) end
end
local shutdown=rawget(_G,'shutdown')
if type(shutdown)=='function' then
    rawset(_G,'shutdown',function(...)
        if not stopped then
            stopped=true
            -- A shutdown during an active pass has no later update to retire
            -- the list, release the aircraft or withdraw the visual receipt.
            local s=rawget(_G,'stingray')
            pcall(release_lines,s,true)
            receipt_delay,receipt_attempted=0,false
            pcall(destroy_all_sortie_units,s)
            if receipt_pending then pcall(publish_air_receipt,0) end
            if type(s)=='table' and s.World and s.Unit then pcall(retry_releases,s,1) end
            retiring={}
            active_sortie_world=nil
            clear_origins()
        end
        return shutdown(...)
    end)
end

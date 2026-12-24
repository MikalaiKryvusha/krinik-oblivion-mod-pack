-- Center the main viewport on the hero for the user-confirmed photo.
local M={}
local shutter=require("shutter")
local dir="ue4ss/Mods/KrinikOblivionCharacterSaver/"
local busy=false
local function valid(o) return o and o:IsValid() end
local function log(s) print("[KrinikOblivionCharacterSaver] "..s.."\n") end
local function frame(pc,hero)
    assert(valid(hero) and valid(hero.Mesh),"No head mesh")
    local gs=StaticFindObject("/Script/Engine.Default__GameplayStatics")
    assert(hero.Mesh:DoesSocketExist(FName("head")),"No head socket")
    local head=hero.Mesh:GetSocketLocation(FName("head"))
    local pos=hero:K2_GetActorLocation()
    assert(math.abs(head.Z-pos.Z)>10 and math.abs(head.Z-pos.Z)<200,"Head socket")
    local d=hero:GetActorForwardVector()
    local t=hero:GetActorRightVector()
    local fw={X=d.X*.966+t.X*.259,Y=d.Y*.966+t.Y*.259}
    -- Project a face envelope from the eye sockets, allowing for the muzzle and forehead.
    -- Preserve the reference framing for an ordinary 6.6 cm eye span.
    local dist=105
    local basis="body"
    local left,right=FName("FACIAL_L_Eye"),FName("FACIAL_R_Eye")
    if hero.Mesh:DoesSocketExist(left) and hero.Mesh:DoesSocketExist(right) then
        local a,b=hero.Mesh:GetSocketLocation(left),hero.Mesh:GetSocketLocation(right)
        local span=math.sqrt((a.X-b.X)^2+(a.Y-b.Y)^2+(a.Z-b.Z)^2)
        local across=math.sqrt((b.X-a.X)^2+(b.Y-a.Y)^2)
        if across>1 then
            basis="eyes"
            t={X=(b.X-a.X)/across,Y=(b.Y-a.Y)/across}
            d={X=t.Y,Y=-t.X}
            fw={X=d.X*.966+t.X*.259,Y=d.Y*.966+t.Y*.259}
        end
        local lift=(a.Z+b.Z)/2-head.Z
        local dx,dy=(a.X+b.X)/2-head.X,(a.Y+b.Y)/2-head.Y
        local depth=dx*fw.X+dy*fw.Y
        local side=math.abs(dx*fw.Y-dy*fw.X)
        local radius=math.max(side+1.6*span,math.abs(lift)+1.55*span)
        dist=math.max(dist,depth+span+radius/(.84*math.tan(math.rad(13.5))))
    else
        dist=126
    end
    local loc={X=head.X+fw.X*dist,Y=head.Y+fw.Y*dist,Z=head.Z+dist*10/105}
    local gaze=math.deg(math.atan(d.Y,d.X))
    local camera=math.deg(math.atan(fw.Y,fw.X))
    print(("[KrinikOblivionCharacterSaver] portrait basis=%s face=%.2f camera=%.2f offset=%.2f distance=%.2f\n"):format(
        basis,gaze,camera,(camera-gaze+180)%360-180,dist))
    local rot={Yaw=math.deg(math.atan(-fw.Y,-fw.X)),Roll=0,Pitch=-6.5}
    local xf={Rotation={X=0,Y=0,Z=0,W=1},Translation=loc,Scale3D={X=1,Y=1,Z=1}}
    return gs,xf,loc,rot
end

local function exists(path)
    local f=io.open(path,"rb")
    if not f then return false end
    f:close()
    return true
end
-- The timer of the game thread. ExecuteWithDelay calls Lua on a thread of UE4SS while the hooks run in the same state, KUMM bug 281.
-- [TESTED: 24 December 2026 · portraits, a refusal and a cancelled one in the character editor · KUMM testcases/reports/2026-12-24_komp046_lua281.md]
local function after(ms,fn,fail)
    ExecuteInGameThreadWithDelay(ms,function()
        local ok,err=pcall(fn)
        if not ok then fail(err) end
    end)
end

function M.take(menu,active,complete,failed)
    if busy then return failed("portrait busy") end
    local pc=menu:GetOwningPlayer()
    local hero=pc:K2_GetPawn()
    local old=pc:GetViewTarget()
    assert(valid(hero) and valid(hero.Mesh) and valid(old),"No active character")
    local grab=assert(package.loadlib(dir.."Scripts/viewport.dll","capture"))
    local savedOpacity=menu:GetRenderOpacity()
    local enabled=menu:GetIsEnabled()
    local original=hero.Mesh.RelativeRotation
    local pose={Pitch=original.Pitch,Roll=original.Roll,Yaw=original.Yaw}
    local camera,look,move,turned,finished
    local token=tostring(os.time())..tostring(math.floor(os.clock()*1000)%1000000)
    local name=dir.."Presets/capture-"..token
    local request=dir.."Presets/capture.request"
    local function restore()
        -- Unwind each change independently so a disappearing actor cannot strand the controls.
        if valid(pc) then
            if valid(old) and valid(camera) then
                pcall(function() pc:SetViewTargetWithBlend(old,0,0,0,false) end)
            end
            if look then pcall(function() pc:SetIgnoreLookInput(false) end) end
            if move then pcall(function() pc:SetIgnoreMoveInput(false) end) end
        end
        if turned and valid(hero) then
            pcall(function() hero.Mesh:K2_SetRelativeRotation(pose,false,{},true) end)
        end
        if valid(camera) then pcall(function() camera:K2_DestroyActor() end) end
        if valid(menu) then
            pcall(function() menu:SetRenderOpacity(savedOpacity) end)
            pcall(function() menu:SetIsEnabled(enabled) end)
        end
        busy=false
        log("view restored")
    end
    -- The library writes on a thread of its own. After a cancelled export its picture is still on the way and would stay
    -- in the folder of the presets, seen on 24 December 2026. So it is met there and removed. [NOT-TESTED in the game]
    local sent=false
    local function sweep(left)
        local met=os.remove(name..".png") or os.remove(name..".failed")
        if not met and left>0 then after(50,function() sweep(left-1) end,log) end
    end
    local function fail(err)
        if finished then return end
        finished=true
        restore()
        if sent then sweep(40) end
        failed(err)
    end
    local function current()
        if finished then return nil end
        if not valid(pc) or not valid(hero) or not valid(menu) or active()~=menu
            or pc:K2_GetPawn():GetAddress()~=hero:GetAddress() then
            fail("editor changed")
            return nil
        end
        return menu
    end
    local attempts=0
    local function poll()
        if not current() then return end
        local f=io.open(name..".png","rb")
        if f then
            local raw=f:read("*a")
            f:close()
            os.remove(name..".png")
            finished=true
            restore()
            local ok,err=pcall(complete,raw)
            if not ok then failed(err) end
            return
        end
        attempts=attempts+1
        if exists(name..".failed") or attempts>=40 then return fail("viewport unavailable") end
        after(25,poll,fail)
    end
    local function shoot(_,retries)
        if not current() then return end
        assert(valid(camera) and pc:GetViewTarget():GetAddress()==camera:GetAddress(),"Camera changed")
        local f=assert(io.open(request,"wb"))
        local ok=f:write(token)
        assert(f:close() and ok,"Cannot prepare capture")
        local launched,err=pcall(grab)
        os.remove(request)
        assert(launched,err)
        sent=true
        log("primary capture, blink retries="..retries)
        after(30,poll,fail)
    end
    local function aim()
        if not current() then return end
        local gs,xf,loc,rot=frame(pc,hero)
        camera=gs:BeginDeferredActorSpawnFromClass(pc,StaticFindObject("/Script/Engine.CameraActor"),xf,1,nil,1)
        assert(valid(camera),"Camera unavailable")
        camera=gs:FinishSpawningActor(camera,xf,1)
        assert(camera:K2_TeleportTo(loc,rot),"Camera placement failed")
        local c=camera.CameraComponent
        if valid(old.CameraComponent) then
            c.PostProcessSettings=old.CameraComponent.PostProcessSettings
            c.PostProcessBlendWeight=old.CameraComponent.PostProcessBlendWeight
        end
        c.bConstrainAspectRatio=false
        local size=StaticFindObject("/Script/UMG.Default__WidgetLayoutLibrary"):GetViewportSize(menu)
        local aspect=math.max(1,size.X/math.max(1,size.Y))
        c.FieldOfView=math.deg(2*math.atan(math.tan(math.rad(13.5))*aspect))
        pc:SetViewTargetWithBlend(camera,0,0,0,false)
        menu:SetRenderOpacity(0)
        after(210,function() shutter.request(current,shoot,fail) end,fail)
    end
    busy=true
    local ok,err=pcall(function()
        pc:SetIgnoreLookInput(true)
        look=true
        pc:SetIgnoreMoveInput(true)
        move=true
        menu:SetIsEnabled(false)
        -- The editor's preview mesh can turn separately from the actor. Return it to the
        -- prison portrait pose, but keep the world actor, position and gameplay heading intact.
        if math.abs(pose.Yaw+90)>.05 then
            hero.Mesh:K2_SetRelativeRotation({Pitch=pose.Pitch,Roll=pose.Roll,Yaw=-90},false,{},true)
            turned=true
        end
        after(turned and 90 or 15,aim,fail)
    end)
    if not ok then fail(err) end
end
return M

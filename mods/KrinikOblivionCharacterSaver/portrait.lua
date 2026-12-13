-- Capture the playable character with a temporary portrait camera. No viewpoint or HUD changes.
local M={}
local function valid(o) return o and o:IsValid() end
function M.take(menu,folder,filename)
    local pc=menu:GetOwningPlayer()
    local hero=pc:K2_GetPawn()
    assert(valid(hero) and valid(hero.Mesh),"No head mesh")
    local gs=StaticFindObject("/Script/Engine.Default__GameplayStatics")
    local lib=StaticFindObject("/Script/Engine.Default__KismetRenderingLibrary")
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
    local cls=StaticFindObject("/Script/Engine.SceneCapture2D")
    assert(valid(cls),"No capture class")
    local a=gs:BeginDeferredActorSpawnFromClass(pc,cls,xf,1,nil,1)
    assert(valid(a),"No camera")
    local light
    local ok,err=pcall(function()
        local capture=a.CaptureComponent2D
        assert(valid(capture),"Capture component missing")
        capture.bCaptureEveryFrame=false
        capture.bCaptureOnMovement=false
        a=gs:FinishSpawningActor(a,xf,1)
        a:K2_TeleportTo(loc,rot)
        capture=a.CaptureComponent2D
        capture.FOVAngle=27
        local settings=capture.PostProcessSettings
        settings.bOverride_AutoExposureBias=true
        settings.AutoExposureBias=-3.95
        settings.bOverride_ColorGamma=true
        settings.ColorGamma={X=1,Y=1,Z=1,W=1.06}
        settings.bOverride_AutoExposureMethod=true
        settings.AutoExposureMethod=2
        settings.bOverride_AutoExposureApplyPhysicalCameraExposure=true
        settings.AutoExposureApplyPhysicalCameraExposure=false
        settings.bOverride_LocalExposureHighlightContrastScale=true
        settings.LocalExposureHighlightContrastScale=0.4
        settings.bOverride_BloomIntensity=true
        settings.BloomIntensity=0
        capture.PostProcessBlendWeight=1
        capture.bAlwaysPersistRenderingState=true
        capture.CaptureSource=8
        capture.PrimitiveRenderMode=2
        capture:ShowOnlyActorComponents(hero,true)
        local texture=lib:CreateRenderTarget2D(pc,512,512,3,{R=0.1,G=0.08,B=0.05,A=1},false,false)
        assert(valid(texture),"No target")
        capture.TextureTarget=texture
        local right=t
        local fill={X=head.X+fw.X*55+right.X*28,Y=head.Y+fw.Y*55+right.Y*28,Z=head.Z+24}
        local transform={Rotation={X=0,Y=0,Z=0,W=1},Translation=fill,Scale3D={X=1,Y=1,Z=1}}
        light=gs:BeginDeferredActorSpawnFromClass(pc,StaticFindObject("/Script/Engine.PointLight"),transform,1,nil,1)
        local cp=light.LightComponent
        cp:SetMobility(2)
        cp:SetCastShadows(false)
        cp:SetIntensity(1600)
        cp:SetLightColor({R=1,G=.82,B=.65,A=1},false)
        light=gs:FinishSpawningActor(light,transform,1)
        capture:CaptureScene()
        lib:ExportRenderTarget(pc,texture,folder,filename)
    end)
    if valid(light) then light:K2_DestroyActor() end
    if valid(a) then a:K2_DestroyActor() end
    assert(ok,err)
end
return M
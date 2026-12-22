-- Actor-local material repair for native effects and the player's Chameleon overlay.
-- Register only on status transitions. No per-frame inventory or world scans.
local chameleon = require("KrinikOblivionChameleon")
local base = "/Game/Dev/PairingActors/BPC_StatusEffect.BPC_StatusEffect_C:"
local primitive = "Primitive_6_227053014800D8A1E6F7BE99328BE691"
local index = "DataIndex_5_6B9AA00A499B4E4B25F30E833F308E55"
local effects = "InvisibilityMID_26_5C082F41464FA354245263A3F8E9BF2D"
local originals = "SavedMaterialInterface_24_FDE583B44997A6594DC4F48B6C28DD33"
local function live(o) return o and o:IsValid() end
local function same(a,b) return live(a) and live(b) and a:GetAddress()==b:GetAddress() end
local function path(o) return (o:GetFullName():gsub("^%S+ ","")) end
local function log(s) print("[KrinikStatus] "..s.."\n") end
local function find(s) return StaticFindObject(s) end
local function owner(c)
    if live(c.PawnOwner) then return c.PawnOwner end
    local actor=c:GetOwner()
    if not live(actor) then return end
    local pawn=actor:GetAttachParentActor()
    if not live(pawn) or not pawn:IsA(find("/Script/Altar.VPairedPawn")) then return end
    local slots=pawn.WeaponsPairingComponent
    if live(slots) and (same(slots.WeaponActor,actor) or same(slots.QuiverActor,actor) or
        same(slots.ShieldActor,actor)) then return pawn end
end

-- Only replace missing or known effect materials. An unrelated active material belongs to the game.
local function reset(c)
    local data=c.ComponentInvisibilityData
    for i=1,#c.PrimitiveData do
        local row=c.PrimitiveData[i]
        local mesh,n=row[primitive],row[index]+1
        if live(mesh) and n>0 and n<=#data then
            local saved,mids=data[n][originals],data[n][effects]
            for j=1,mesh:GetNumMaterials() do
                local worn=mesh:GetMaterial(j-1)
                local mid=j<=#mids and mids[j]
                if not live(worn) or same(mid,worn) then
                    local original=j<=#saved and saved[j]
                    if not live(original) or same(original,mid) then
                        local skin=mesh:IsA(find("/Script/Engine.SkinnedMeshComponent"))
                        local asset
                        if skin then asset=mesh:GetSkinnedAsset() else asset=mesh.StaticMesh end
                        if live(asset) then
                            local list=skin and asset.Materials or asset.StaticMaterials
                            if list and j<=#list then original=list[j].MaterialInterface end
                        end
                    end
                    if live(original) and not same(original,mid) then
                        mesh:SetMaterial(j-1,original)
                        if j<=#saved then saved[j]=original end
                    end
                end
            end
        end
    end
end

local function state(pawn)
    local top=pawn.HighestPriorityStatusEffect
    if not live(top) or not live(top.StatusEffectForm) then return nil,0 end
    if pawn:IsPlayerControlled() and top.StatusEffectForm:GetFName():ToString()=="Default__BP_effectChameleon_C" then
        local av=pawn.ActorValuesPairingComponent
        if live(av) then return top,av:GetIntModifiedActorValue(46) end
    end
    return top,0
end

local pending,stats={},{}
local function run(label,fn,...)
    local t=os.clock()
    local ok,err=pcall(fn,...)
    local ms=(os.clock()-t)*1000
    local v=stats[label] or {0,0,0}
    stats[label]=v
    v[1],v[2],v[3]=v[1]+1,v[2]+ms,math.max(ms,v[3])
    if not ok then log(label.." error "..tostring(err)) end
    if v[1]==1 or ms>2 or label=="settle" then
        log(("%s calls=%d total=%.3f worst=%.3f"):format(label,v[1],v[2],v[3]))
    end
end

local slots={WeaponActor="CallTextureEffectBroadcastStartOnWeapon",
             ShieldActor="CallTextureEffectBroadcastStartOnShield",
             QuiverActor="CallTextureEffectBroadcastStartOnQuiver"}
local function repair(c,top,strength)
    if c.MaterialSwitchIsFading or c.MaterialSwitch_EffectIsStarting then return end
    if strength>0 or not top or not c.ApplyMaterialSwitch then reset(c) return end
    if same(c.Form,top.StatusEffectForm) and c["Status Effect Value"]==top.StatusEffectValue then
        c["Apply All MID Data"](c)
        c["Set Fade Value On All Material Switch MIDs"](c,1.0)
    end
end

local sent={}
local function refresh(pawn)
    if not live(pawn) then return end
    local body=pawn.StatusEffectComponent
    if not live(body) then return end
    local top,strength=state(pawn)
    repair(body,top,strength)
    local pairing=pawn.WeaponsPairingComponent
    if live(pairing) then
        local shared=top and top.bIsPresentOnWeapons~=0 and top.bIsPresentOnWeapons~=false and top or nil
        for key,method in pairs(slots) do
            local actor=pairing[key]
            if live(actor) and same(actor:GetAttachParentActor(),pawn) then
                local c=actor:GetComponentByClass(body:GetClass())
                if live(c) then
                    -- OverlayMaterial alone is insufficient on late equipment. The native effect
                    -- component must enter the same form before the item can draw the layer.
                    local missing=shared and not same(c.Form,shared.StatusEffectForm)
                    local id=c:GetAddress()
                    if not missing then sent[id]=nil end
                    if missing and not c.MaterialSwitchIsFading and not c.MaterialSwitch_EffectIsStarting then
                        local token=shared:GetAddress()
                        if sent[id]~=token then
                            sent[id]=token
                            ExecuteInGameThreadWithDelay(2500,function()
                                if sent[id]==token then sent[id]=nil end
                            end)
                            local old=pairing.WantedStatusEffect
                            pairing.WantedStatusEffect=shared
                            local ok,err=pcall(function()
                                if key=="WeaponActor" then pairing[method](pairing,actor)
                                else pairing[method](pairing,actor,true) end
                            end)
                            pairing.WantedStatusEffect=old
                            if not ok then log(tostring(err)) end
                        end
                    else repair(c,shared,strength) end
                end
            end
        end
    end
    if pawn:IsPlayerControlled() then chameleon(pawn,strength) end
end

local lastSlots,revision=nil,0
local function followEquipment(pawn,key)
    if not pawn:IsPlayerControlled() then return end
    local _,strength=state(pawn)
    if strength<=0 then lastSlots=nil return end
    local gear=pawn.WeaponsPairingComponent
    if not live(gear) then return end
    local function address(o) return live(o) and o:GetAddress() or 0 end
    local signature=table.concat({key,address(gear.WeaponActor),address(gear.ShieldActor),address(gear.QuiverActor)},":")
    if signature==lastSlots then return end
    lastSlots=signature
    revision=revision+1
    local expected=revision
    -- Build 1.512.105.0 removed the newly attached item's overlay after 1.52–1.54 s.
    -- Re-read this owner once after that transition. Newer gear supersedes this request.
    ExecuteInGameThreadWithDelay(1600,function()
        if expected~=revision or not lastSlots then return end
        local current=find(key)
        if not live(current) or not current:IsPlayerControlled() then return end
        local _,value=state(current)
        if value>0 then run("attachment",refresh,current) end
    end)
end

local function schedule(pawn)
    local key=path(pawn)
    if pending[key] then return end
    pending[key]=true
    ExecuteInGameThreadWithDelay(150,function()
        pending[key]=nil
        run("settle",function()
            local current=find(key)
            if live(current) then
                refresh(current)
                followEquipment(current,key)
            end
        end)
    end)
end

local function event(ctx,label)
    local c=ctx:get()
    if not live(c) then return end
    local pawn=owner(c)
    if not pawn then return end
    local _,strength=state(pawn)
    if label=="Apply All MID Data" then
        if strength>0 then reset(c) end
        return
    end
    if label=="OnStatusEffectStart" and c.MaterialSwitch_EffectIsStarting then reset(c) end
    if label=="OnStatusEffectEnd" and pawn:IsPlayerControlled() and same(c,pawn.StatusEffectComponent) then
        chameleon(pawn,0)
    elseif label=="OnStatusEffectStart" and strength>0 and same(c,pawn.StatusEffectComponent) then
        chameleon(pawn,strength)
    end
    schedule(pawn)
end

local hooks={"OnStatusEffectStart","OnStatusEffectEnd","MaterialSwitchFadeFinished",
             "Create Invisibility Data For Component","Apply All MID Data"}
local function arm()
    for i=#hooks,1,-1 do
        local label=hooks[i]
        if live(find(base..label)) then
            RegisterHook(base..label,function(ctx) run(label,event,ctx,label) end)
            table.remove(hooks,i)
        end
    end
    if #hooks>0 then ExecuteInGameThreadWithDelay(2500,arm) else log("hooks ready") end
end
ExecuteInGameThread(arm)
RegisterHook("/Script/Altar.VPairedPawn:OnShieldChanged",function(ctx)
    local p=ctx:get()
    if live(p) and live(p.HighestPriorityStatusEffect) then schedule(p) end
end)
RegisterHook("/Script/Altar.VAltarPlayerController:SwitchPOV",function(ctx)
    local pc=ctx:get()
    if live(pc) and pc:IsLocalPlayerController() then
        local p=pc:K2_GetPawn()
        if live(p) then schedule(p) end
    end
end)

-- Load is the only point where effects may already exist without a local transition.
RegisterHook("/Script/Altar.VLevelChangeData:OnFadeToGameBeginEventReceived",function()
    ExecuteInGameThreadWithDelay(3000,function()
        run("load",function()
            local engine=FindFirstOf("GameEngine")
            local list={}
            find("/Script/Engine.Default__GameplayStatics"):GetAllActorsOfClass(
                engine.GameViewport.World,find("/Script/Altar.VPairedPawn"),list)
            for _,entry in ipairs(list) do
                local boxed,value=pcall(function() return entry:get() end)
                local p=boxed and value or entry
                if live(p) and (p:IsPlayerControlled() or live(p.HighestPriorityStatusEffect)
                    or (live(p.StatusEffectComponent) and #p.StatusEffectComponent.PrimitiveData>0)) then
                    run("loaded actor",refresh,p)
                end
            end
            log("after load: "..#list)
        end)
    end)
end)
return true

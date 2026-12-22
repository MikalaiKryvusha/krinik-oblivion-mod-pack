-- Actor-local material repair for native effects and the player's Chameleon overlay.
-- Register only on status transitions. No per-frame inventory or world scans.
local chameleon = require("KrinikOblivionChameleon")
local marks = require("KrinikFirstPersonMarks")
local base = "/Game/Dev/PairingActors/BPC_StatusEffect.BPC_StatusEffect_C:"
local primitive = "Primitive_6_227053014800D8A1E6F7BE99328BE691"
local index = "DataIndex_5_6B9AA00A499B4E4B25F30E833F308E55"
local effects = "InvisibilityMID_26_5C082F41464FA354245263A3F8E9BF2D"
local originals = "SavedMaterialInterface_24_FDE583B44997A6594DC4F48B6C28DD33"
local chameleonForm = "Default__BP_effectChameleon_C"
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

-- The material the slot had before the effect, or the one of the model when that is lost too.
local function restore(mesh,j,mid,saved)
    local known=j<=#saved
    local original=known and saved[j]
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
        if known then saved[j]=original end
    end
end

-- Only replace missing or known effect materials. An unrelated active material belongs to the game.
-- A call into the game costs tens of microseconds, a property read a few, and a dressed person has
-- dozens of slots. The game puts effect materials into OverrideMaterials, so a slot beyond that list
-- never holds one. Read each fact once and ask GetMaterial only when the entry is empty or dead.
local function reset(c)
    local rows=c.PrimitiveData
    local count=#rows
    if count==0 then return end
    local data=c.ComponentInvisibilityData
    local entries=#data
    for i=1,count do
        local row=rows[i]
        local mesh,n=row[primitive],row[index]+1
        if live(mesh) and n>0 and n<=entries then
            local entry=data[n]
            local mids,override=entry[effects],mesh.OverrideMaterials
            local known=#mids
            for j=1,#override do
                local worn=override[j]
                local alive=live(worn)
                if not alive then
                    worn=mesh:GetMaterial(j-1)
                    alive=live(worn)
                end
                local mid=j<=known and mids[j]
                if not alive or (live(mid) and mid:GetAddress()==worn:GetAddress()) then
                    restore(mesh,j,mid,entry[originals])
                end
            end
        end
    end
end

-- The native component stores at BeginPlay whether its pawn is of the player's class. Only that one
-- pawn is asked by a call, everybody else costs a property read.
local function hero(pawn,body)
    return body.IsPlayerCharacter and pawn:IsPlayerControlled()
end

local function state(pawn)
    local top=pawn.HighestPriorityStatusEffect
    if not live(top) or not live(top.StatusEffectForm) then return nil,0 end
    if top.StatusEffectForm:GetFName():ToString()==chameleonForm and pawn:IsPlayerControlled() then
        local av=pawn.ActorValuesPairingComponent
        if live(av) then return top,av:GetIntModifiedActorValue(46) end
    end
    return top,0
end

-- The log gets errors, each new worst time and one summary a minute. In combat the events come
-- from every creature with an effect, so a line per call would write a file on the game thread.
local pending,stats,since={},{},os.clock()
local function run(label,fn,...)
    local t=os.clock()
    local ok,err=pcall(fn,...)
    local ms=(os.clock()-t)*1000
    local v=stats[label] or {0,0,0}
    stats[label]=v
    v[1],v[2]=v[1]+1,v[2]+ms
    if not ok then log(label.." error "..tostring(err)) end
    if ms>v[3] then
        v[3]=ms
        if ms>=2 then log(("%s new worst %.0f ms, call %d"):format(label,ms,v[1])) end
    end
    if os.clock()-since>=60 then
        since=os.clock()
        for name,row in pairs(stats) do
            log(("cost %s calls=%d total=%.0f worst=%.0f ms"):format(name,row[1],row[2],row[3]))
        end
    end
end

local slots={WeaponActor="CallTextureEffectBroadcastStartOnWeapon",
             ShieldActor="CallTextureEffectBroadcastStartOnShield",
             QuiverActor="CallTextureEffectBroadcastStartOnQuiver"}
local repairing=false
local function repair(c,top,strength)
    if c.MaterialSwitchIsFading or c.MaterialSwitch_EffectIsStarting then return end
    if strength>0 or not top or not c.ApplyMaterialSwitch then reset(c) return end
    if same(c.Form,top.StatusEffectForm) and c["Status Effect Value"]==top.StatusEffectValue then
        -- This native function is hooked below. The answer to our own call is known: do nothing.
        repairing=true
        local ok,err=pcall(function() c["Apply All MID Data"](c) end)
        repairing=false
        if not ok then error(err,0) end
        c["Set Fade Value On All Material Switch MIDs"](c,1.0)
    end
end

local sent={}
-- One worn item: bring a late one into the pawn's effect, otherwise repair its own materials.
local function refreshGear(pawn,key,top,strength)
    local pairing,body=pawn.WeaponsPairingComponent,pawn.StatusEffectComponent
    if not live(pairing) or not live(body) then return end
    local actor=pairing[key]
    if not live(actor) or not same(actor:GetAttachParentActor(),pawn) then return end
    local c=actor:GetComponentByClass(body:GetClass())
    if not live(c) then return end
    local shared=top and top.bIsPresentOnWeapons~=0 and top.bIsPresentOnWeapons~=false and top or nil
    -- OverlayMaterial alone is insufficient on late equipment. The native effect
    -- component must enter the same form before the item can draw the layer.
    local missing=shared and not same(c.Form,shared.StatusEffectForm)
    local id=c:GetAddress()
    if not missing then sent[id]=nil end
    if not missing or c.MaterialSwitchIsFading or c.MaterialSwitch_EffectIsStarting then
        repair(c,shared,strength)
        return
    end
    local token=shared:GetAddress()
    if sent[id]==token then return end
    sent[id]=token
    ExecuteInGameThreadWithDelay(2500,function()
        if sent[id]==token then sent[id]=nil end
    end)
    local method,old=slots[key],pairing.WantedStatusEffect
    pairing.WantedStatusEffect=shared
    local ok,err=pcall(function()
        if key=="WeaponActor" then pairing[method](pairing,actor)
        else pairing[method](pairing,actor,true) end
    end)
    pairing.WantedStatusEffect=old
    if not ok then log(tostring(err)) end
end

-- Returns the Chameleon strength for the hero and nothing for everybody else.
local function refresh(pawn,key)
    if not live(pawn) then return end
    local body=pawn.StatusEffectComponent
    if not live(body) then return end
    local top,strength=state(pawn)
    repair(body,top,strength)
    if hero(pawn,body) then
        for slot in pairs(slots) do refreshGear(pawn,slot,top,strength) end
        chameleon(pawn,strength)
        -- The effect has just written custom depth back, the marks for the reflections share it.
        marks(pawn)
        return strength
    end
    -- In a fight several creatures change effects at once. Their gear follows one item per frame, each
    -- time from the live pawn, so body, weapon, shield and quiver never add up to one long frame.
    local pairing=pawn.WeaponsPairingComponent
    if not live(pairing) then return end
    local frame=0
    for slot in pairs(slots) do
        if live(pairing[slot]) then
            key,frame=key or path(pawn),frame+1
            ExecuteInGameThreadAfterFrames(frame,function()
                run("gear",function()
                    local current=find(key)
                    if live(current) then refreshGear(current,slot,state(current)) end
                end)
            end)
        end
    end
end

local lastSlots,revision=nil,0
local function followEquipment(pawn,key,strength)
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

-- Weakness, silence and drain only lay OverlayMaterial over a creature, and the game takes it off itself.
-- A body that never switched its materials and carries no gear needs no repair after them.
local function untouched(c,pawn)
    if c.ApplyMaterialSwitch or #c.PrimitiveData>0 then return false end
    local gear=pawn.WeaponsPairingComponent
    if live(gear) and (live(gear.WeaponActor) or live(gear.ShieldActor) or live(gear.QuiverActor)) then return false end
    return not hero(pawn,c)
end

-- One transition of a dressed person sends an event per mesh in one frame. The address answers the
-- repeats, the full name is built once. Neither outlives the 150 ms.
local function schedule(pawn,c)
    local id=pawn:GetAddress()
    if pending[id] or (c and untouched(c,pawn)) then return end
    pending[id]=true
    local key=path(pawn)
    ExecuteInGameThreadWithDelay(150,function()
        pending[id]=nil
        run("settle",function()
            local current=find(key)
            if live(current) then
                local strength=refresh(current,key)
                if strength then followEquipment(current,key,strength) end
            end
        end)
    end)
end

local function event(ctx,label)
    if repairing then return end
    local c=ctx:get()
    if not live(c) then return end
    local pawn=owner(c)
    if not pawn then return end
    if label=="Apply All MID Data" then
        local _,strength=state(pawn)
        if strength>0 then reset(c) end
        return
    end
    if label=="OnStatusEffectStart" then
        if c.MaterialSwitch_EffectIsStarting then reset(c) end
        if same(c,pawn.StatusEffectComponent) then
            local _,strength=state(pawn)
            if strength>0 then chameleon(pawn,strength) end
        end
    elseif label=="OnStatusEffectEnd" and same(c,pawn.StatusEffectComponent) and hero(pawn,c) then
        chameleon(pawn,0)
    end
    schedule(pawn,c)
end

-- The game hides its material swap behind a dissolve: dither 1, 2, 3 on every mesh, then 0.
-- Under our Chameleon the hero keeps the original materials, so only the dissolve would be seen
-- and the hero vanished for a few frames at the end of the start. Undo each step in the same frame.
-- Creatures, invisibility and every other effect keep the native transition.
local function keepSolid(ctx,scale)
    if scale:get()==0 then return end
    local c=ctx:get()
    if not live(c) or not live(c.Form) or c.Form:GetFName():ToString()~=chameleonForm then return end
    local pawn=owner(c)
    if pawn and pawn:IsPlayerControlled() then c:SetDitherScaleOnAllComponents(0.0) end
end

local handlers={SetDitherScaleOnAllComponents=keepSolid}
for _,label in ipairs({"OnStatusEffectStart","OnStatusEffectEnd","MaterialSwitchFadeFinished",
                       "Create Invisibility Data For Component","Apply All MID Data"}) do
    handlers[label]=function(ctx) event(ctx,label) end
end
local function arm()
    for label,handler in pairs(handlers) do
        if live(find(base..label)) then
            RegisterHook(base..label,function(...) run(label,handler,...) end)
            handlers[label]=nil
        end
    end
    if next(handlers) then ExecuteInGameThreadWithDelay(2500,arm) else log("hooks ready") end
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

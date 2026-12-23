-- The amulet stays on the chest of the hero. After a load, a door or a fast travel the game forgets how far the amulet has to follow the shirt,
-- and it sinks into the chest. [NOT-TESTED]
-- The idea and the place of the fault come from Amulet Position Fix by LinnuteeInnovations, Nexus 5865. The code is ours.
--
-- The game keeps two numbers for it: the shirt says the right one (AmuletChestSnappingAlpha, for a woman AmuletFemaleChestSnappingAlpha), the
-- animation of the amulet holds the one in use (ChestSnappingAlpha). The game's own UpdateChestSnappingAlpha brings the second to the first.
--
-- Work (EFFICIENT_CODE §1): trigger, the three events the game sends when a part of a body has changed. They come for everybody near the hero,
-- so the first step is one comparison of addresses, and the hero is asked once a world, not searched for on every event. No timer.
local HERO = nil      -- the address of the hero of this world, never the object itself
local pending = false

local function valid(o) return o and o:IsValid() end
local function log(s) print("[KrinikOblivionTweaks] amulet: " .. s .. "\n") end

local function hero()
    local pc = require("UEHelpers").GetPlayerController()
    local pawn = valid(pc) and pc.Pawn
    if not valid(pawn) or not pawn:IsA("/Script/Altar.VOblivionPlayerCharacter") then return end   -- on a horse the pawn is the horse
    HERO = pawn:GetAddress()
    return pawn
end

local function part(pawn, slot)
    local holder = pawn[slot]
    local actor = valid(holder) and holder.ChildActor
    return valid(actor) and actor or nil
end

local function repair()
    pending = false
    local pawn = hero()
    if not pawn or pawn.bIsUsingFirstPersonMesh then return end
    local amulet, shirt = part(pawn, "AmuletChildActorComponent"), part(pawn, "UpperBodyChildActorComponent")
    if not amulet or not shirt or amulet.bIgnoreChestSnapping or shirt.bShouldHideAmulet then return end
    local mesh = amulet.RootSkeletalMeshComponent
    local anim = valid(mesh) and mesh:GetAnimInstance()
    if not valid(anim) then return end
    local want = pawn:GetSex() == 1 and shirt.AmuletFemaleChestSnappingAlpha or shirt.AmuletChestSnappingAlpha
    local now = anim.ChestSnappingAlpha
    if type(want) ~= "number" or type(now) ~= "number" or math.abs(want - now) < 1e-4 then return end
    amulet:UpdateChestSnappingAlpha(want)
    log(string.format("%.3f instead of %.3f", want, now))
end

-- Several events come together when the hero changes: one repair after them, two frames later, when the new parts stand.
local function soon()
    if pending then return end
    pending = true
    ExecuteInGameThreadAfterFrames(2, function()
        local ok, err = pcall(repair)
        if not ok then pending = false; log("failed: " .. tostring(err)) end
    end)
end

-- The part itself or its owner is the hero.
local function mine(object)
    if not HERO then return hero() ~= nil end
    if object:GetAddress() == HERO then return true end
    local parent = object.GetAttachParentActor and object:GetAttachParentActor()
    return valid(parent) and parent:GetAddress() == HERO
end

local function changed(context)
    if pending then return end
    local object = context:get()
    if valid(object) and mine(object) then soon() end
end

RegisterHook("/Script/Altar.VPairedCharacter:OnBodyPartPropertiesChanged", function() end, changed)
RegisterHook("/Script/Altar.VModularBodyPartBase:OnAttachToLeaderComponent", function() end, changed)
RegisterHook("/Script/Altar.VModularBodyPartBase:OnAttachedToPhenotype", function() end, changed)
RegisterHook("/Script/Engine.PlayerController:ClientRestart", function() HERO = nil; soon() end)
soon()

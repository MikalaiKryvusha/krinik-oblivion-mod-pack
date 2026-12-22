-- Local visual only. Native actor values, spell duration and detection stay with the game.
local collect = require("KrinikPlayerMeshes")
local shader = "MIC_StatusEffect_Chameleon_PlayerOnly"
local prefix = "KOMPChameleon_"
local nextId = 0
local previous = {}
local function valid(o) return o and o:IsValid() end
local function name(o) return o:GetFName():ToString() end
local function owned(m)
    return valid(m) and name(m):match("^"..prefix.."%d+$") and valid(m.Parent) and name(m.Parent)==shader
end

-- Keep only paths, never a live reference to a component that may be destroyed on equip.
local function clearMissing(current)
    for path in pairs(previous) do
        if not current[path] then
            local c = StaticFindObject(path)
            if valid(c) and owned(c.OverlayMaterial) then c:SetOverlayMaterial(nil) end
        end
    end
    previous = current
end

local function update(pawn, strength)
    if strength <= 0 then
        clearMissing({})
        return
    end
    local meshes = collect(pawn, false)
    if not meshes then return end
    local overlay
    for _,c in ipairs(meshes) do
        if owned(c.OverlayMaterial) then overlay=c.OverlayMaterial break end
    end
    if not overlay then
        local parent = StaticFindObject("/Game/Art/FX/_Shared/Materials/_Master/"..shader.."."..shader)
        local lib = StaticFindObject("/Script/Engine.Default__KismetMaterialLibrary")
        if not valid(parent) or not valid(lib) then return end
        nextId = nextId+1
        overlay = lib:CreateDynamicMaterialInstance(pawn,parent,FName(prefix..nextId),0)
        if not owned(overlay) then return end
    end
    local fraction = math.sqrt(math.min(strength,100)/100)
    overlay:SetScalarParameterValue(FName("Blend Value"),1.0)
    overlay:SetScalarParameterValue(FName("SpellStrength"),1-0.55*fraction)
    overlay:SetScalarParameterValue(FName("MaxRefraction"),1+0.035*fraction)
    local current = {}
    for _,c in ipairs(meshes) do
        -- About 0.1 s before the effect starts the engine dissolves every mesh by 0.05 per percent of
        -- strength. The body kept it for half a second under our layer and looked almost gone.
        if c.DitherScale~=0 then c:SetDitherScale(0.0) end
        local mat = c.OverlayMaterial
        if not valid(mat) or owned(mat) then
            if not valid(mat) or mat:GetAddress()~=overlay:GetAddress() then c:SetOverlayMaterial(overlay) end
            current[c:GetFullName():gsub("^%S+ ","")] = true
        end
    end
    clearMissing(current)
end
return update

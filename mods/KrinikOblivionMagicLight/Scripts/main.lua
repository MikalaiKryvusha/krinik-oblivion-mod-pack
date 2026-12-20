-- KrinikOblivionMagicLight — the run-time half of the spell light (hotfix 0.4.1; the name is Nikolai's, 2026-12-20 13:16).
--
-- The pak KrinikOblivionMagicLight_P sets every value that is class data (the bases BP_Spell_Casting / _Projectile / _AreaEffect and the
-- BPCI_Spell_* children, tools/pack050/spell_light_pak.py). Two things are not class data, because the game learns them only at the cast:
--   1. the cast type (`Casting Type`, EVCastType Self 0 / Touch 1 / Target 2, stored by BP_Spell at OnStartPlay). Nikolai approved a hand
--      light by cast type: on oneself 1500 lm for 0.6 s (02:43 «на себя заклинания проверил, нравится»), by touch 1500 lm for 0.9 s so the
--      hand lights the target at the contact (03:00–03:08), at a target the pak's 250 lm for 0.35 s; and a touch flash 5000 lm on 8 m.
--   2. the frost fog: a frost hit with an area takes the fog branch (`IsFogProjectile`, set in OnStartPlay), whose tick holds the light at full
--      until the fog ends (02:28 «лед, слишком долго на стене светится»); clearing the flag after OnStartPlay keeps the fog and gives the
--      light the flash path.
-- So this mod writes three or four variables of a spell effect one frame after its birth; the effect's own tick reads them from then on.
--
-- Efficient code (KUMM EFFICIENT_CODE §1): trigger — the birth of a spell effect actor (NotifyOnNewObject on the native base, one callback
-- per effect; casts only); inputs — the effect's class and cast type; N — one actor per callback; static — the value tables; budget — a few
-- property writes per cast, nothing per frame; measurement — the count and the worst call go to UE4SS.log once a minute while effects come.
-- Rule (KUMM bug 202): nothing here loads, saves or waits; the work is deferred one frame out of the construction callback.
-- [NOT-TESTED]

local TAG = "[KrinikOblivionMagicLight] "
local VERSION = "1.0.0"   -- every Krinik mod is 1.0.0 in 0.4.1 (Nikolai 2026-12-19 22:12, plan 139); the builder writes version.json later
local SPELL_NATIVE = "/Script/Altar.VMagicSpellVFXBlueprint"
local LM = 625 / (4 * math.pi)   -- unitless per lumen of a point light (UE ULocalLightComponent::GetUnitsConversionFactor)
local CAST_SELF, CAST_TOUCH = 0, 1
-- {lm, radius cm, fade-out s, lifetime s, fade-in s or nil}: the probe's SELF_HAND, TOUCH_HAND, TOUCH_HIT (KUMM probes51.lua).
local SELF_HAND = {1500, 1000, 0.3, 0.6}
local TOUCH_HAND = {1500, 1000, 0.4, 0.9}
local TOUCH_HIT = {5000, 800, 0.2, 0.3, 0.005}
local KINDS = {BP_Spell_Casting_C = {kind = "hand", light = "Casting Light"}, BP_Spell_AreaEffect_C = {kind = "hit", light = "Impact Light"},
    BP_Spell_HitEffect_C = {kind = "struck"}}
-- Nikolai 2026-12-20 13:27 «для касаний молгией, огнем и льдем сдлеаем всмышки как вспышки при попадании в стену соответствующих зарядов»:
-- a touch strikes through BP_Spell_HitEffect, which has no lamp (run 51, 03:01). For these three schools the mod gives the hit effect a
-- point light shaped like the projectile's wall flash {lm, radius cm, fade-in s, fade-out s} (the pak's AreaEffect values).
local TOUCH_FLASH = {
    ShockDamage = {10000, 2000, 0.005, 0.06},
    FireDamage = {8000, 1200, 0.05, 0.8},
    FrostDamage = {9000, 1200, 0.05, 1.2},
}
local FIRE_LIGHT = {R = 1.0, G = 0.279, B = 0.141, A = 1.0}   -- the world's fire colour, linear (the pak's FIRE_LIGHT)
local FADE_STEPS = 6
local SUMMARY_S = 60

local function log(s) print(TAG .. s .. "\n") end
local function valid(o) return o ~= nil and o:IsValid() end

local kindCache = {}   -- class full name → kind entry or false; spell classes are few and never change
local function kindOf(obj)
    local cls = obj:GetClass()
    local key = cls:GetFullName()
    local cached = kindCache[key]
    if cached ~= nil then return cached or nil end
    local found = false
    for _ = 1, 8 do
        if not valid(cls) then break end
        local k = KINDS[cls:GetFName():ToString()]
        if k then found = k; break end
        cls = cls:GetSuperStruct()
    end
    kindCache[key] = found
    return found or nil
end

local function apply(obj, k, v)
    obj["Light Intensity"] = v[1] * LM
    obj["Light Fade Out Duration"] = v[3]
    obj["Light Lifetime"] = v[4]
    if v[5] then
        obj["Light Fade In Duration"] = v[5]
        obj["Light Delay"] = 0
    end
    local c = obj[k.light]
    if valid(c) then c:SetAttenuationRadius(v[2]) end
end

local pointClass
local function touchFlash(obj)
    local cls = obj:GetClass():GetFName():ToString()
    local v, school
    for name, values in pairs(TOUCH_FLASH) do
        if cls:find(name, 1, true) then v, school = values, name end
    end
    if not v then return end
    pointClass = valid(pointClass) and pointClass or StaticFindObject("/Script/Engine.PointLightComponent")
    if not valid(pointClass) or not valid(obj.RootComponent) then return end
    local identity = {Rotation = {X = 0, Y = 0, Z = 0, W = 1}, Translation = {X = 0, Y = 0, Z = 0}, Scale3D = {X = 1, Y = 1, Z = 1}}
    local light = obj:AddComponentByClass(pointClass, false, identity, true)
    if not valid(light) then return end
    local colour = FIRE_LIGHT
    if school ~= "FireDamage" then
        local c = obj["Form MainColor"]   -- the spell form's own colour, as the projectile's flash takes it (copied into a plain table)
        colour = {R = c.R, G = c.G, B = c.B, A = 1.0}
    end
    light:SetMobility(2)
    light:SetAttenuationRadius(v[2])
    light:SetLightColor(colour, true)
    light:SetCastShadows(false)
    light:SetIntensity(0)
    obj:FinishAddComponent(light, false, identity)
    light:K2_AttachToComponent(obj.RootComponent, FName("None"), 2, 2, 1, false)
    -- Up over the fade-in, then down in FADE_STEPS steps over the fade-out; the light goes with the effect if the effect ends first.
    local peak = v[1] * LM
    ExecuteInGameThreadWithDelay(math.max(1, math.floor(v[3] * 1000)), function()
        if not valid(light) then return end
        light:SetIntensity(peak)
        for i = 1, FADE_STEPS do
            ExecuteInGameThreadWithDelay(math.floor(v[4] * 1000 * i / FADE_STEPS), function()
                if not valid(light) then return end
                if i < FADE_STEPS then light:SetIntensity(peak * (1 - i / FADE_STEPS))
                elseif valid(obj) then light:K2_DestroyComponent(obj) end
            end)
        end
    end)
end

local count, worst, total, since = 0, 0, 0, os.clock()
local function settle(obj, k)
    local t0 = os.clock()
    if not valid(obj) then return end
    local cast = obj["Casting Type"]
    if k.kind == "struck" then
        if cast == CAST_TOUCH then touchFlash(obj) end
    elseif k.kind == "hand" and cast == CAST_SELF then
        apply(obj, k, SELF_HAND)
    elseif cast == CAST_TOUCH then
        apply(obj, k, k.kind == "hand" and TOUCH_HAND or TOUCH_HIT)
    end
    if k.kind == "hit" and obj["IsFogProjectile"] then obj["IsFogProjectile"] = false end
    local dt = os.clock() - t0
    count, total = count + 1, total + dt
    if dt > worst then worst = dt end
    if os.clock() - since >= SUMMARY_S then
        log(string.format("cost: %d effects, %.3f ms in all, worst %.3f ms", count, total * 1000, worst * 1000))
        count, worst, total, since = 0, 0, 0, os.clock()
    end
end

NotifyOnNewObject(SPELL_NATIVE, function(obj)
    if obj:GetFName():ToString():sub(1, 9) == "Default__" then return end
    local k = kindOf(obj)
    if not k then return end
    -- `Casting Type` arrives with OnStartPlay; one frame later the effect is set up and its tick has not used the light yet.
    ExecuteInGameThreadAfterFrames(1, function() settle(obj, k) end)
end)

log("version " .. VERSION .. " loaded: hand light by cast type, touch flash, frost fog as a flash")

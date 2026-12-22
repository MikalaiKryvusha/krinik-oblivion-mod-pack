-- Marks the hero's first-person models for KrinikOblivionSSRFix, so that hands and weapons stop blocking the
-- reflections on water. A mark is custom depth with one reserved stencil value. The plugin recognises the draws by it.
--
-- One rule decides: a model that hangs under the hero's "First Person Root" is marked, every other model is not. The
-- game itself moves weapon, shield, quiver and torch from that root to the body when the view changes, so the rule
-- covers the view as well. Hidden parts are marked too, they cost nothing until the game shows them (a nocked arrow).
--
-- Events, Steam 1.512.105.0, OblivionRemastered researches/132_instances.md, 22 December:
-- VWeapon:OnAttachmentUpdate runs when an item is put on, drawn, sheathed, and at every change of the view.
-- OnTorchVisibilityChanged does the same for the torch, OnBodyPartPropertiesChanged for sleeves, gauntlets and rings.
-- SwitchPOV is no help: the game's own calls do not pass the hook.
--
-- Material effects (invisibility, Chameleon) use custom depth on the same models. They switch it on, keep the value they
-- found and write it back at the end. KrinikStatus calls this module after every such change, see `release`.
--
-- Work: nothing at all without the plugin. With it one event costs a few reads, a change of gear or view walks the
-- hero's models once in the next frame. No timer.
-- [NOT-TESTED] in the game. Without it: KUMM testcases/tools/komp_ssr_marks.lua.
local collect = require("KrinikPlayerMeshes")
local MARK = 243                             -- `marker` in recording.hpp of KrinikOblivionSSRFix
local PLUGIN = "KrinikOblivionSSRFix.dll"

local function live(o) return o and o:IsValid() end
local function path(o) return (o:GetFullName():gsub("^%S+ ", "")) end
local function log(s) print("[KrinikFirstPersonMarks] " .. s .. "\n") end

-- A request by bare name finds a DLL only when the process has already loaded it from its own folder. The function
-- answers how many of its arguments to give back: true comes back once the plugin has its Direct3D methods.
local function pluginWorks()
    local works = package.loadlib(PLUGIN, "firstPersonMarks")
    return works ~= nil and works(true) == true
end

local cost = {n = 0, sum = 0, worst = 0, since = os.clock()}
local function timed(fn, ...)
    local t = os.clock()
    local ok, err = pcall(fn, ...)
    local now = os.clock()
    local ms = (now - t) * 1000
    cost.n, cost.sum, cost.worst = cost.n + 1, cost.sum + ms, math.max(cost.worst, ms)
    if not ok then log("error " .. tostring(err)) end
    if now - cost.since >= 60 then
        log(("cost calls=%d total=%.0f worst=%.0f ms"):format(cost.n, cost.sum, cost.worst))
        cost.n, cost.sum, cost.worst, cost.since = 0, 0, 0, now
    end
end

-- Paths only, never a reference to a component that the game may destroy with the item.
-- stencil: the value before the mark. ours: custom depth was off and has been switched on here.
local known = {}

local function mark(c, key)
    local before = known[key]
    if not before then
        -- A mark without a record was left by an earlier copy of this script.
        before = {stencil = 0, ours = c.CustomDepthStencilValue == MARK}
        known[key] = before
    end
    if c.CustomDepthStencilValue ~= MARK then
        before.stencil = c.CustomDepthStencilValue
        c:SetCustomDepthStencilValue(MARK)
    end
    if not c.bRenderCustomDepth then
        before.ours = true
        c:SetRenderCustomDepth(true)
    end
end

local function effectRuns(pawn)
    local body = pawn.StatusEffectComponent
    return live(pawn.HighestPriorityStatusEffect)
        or live(body) and (body.MaterialSwitchIsFading or body.MaterialSwitch_EffectIsStarting)
end

local function worn(c, pawn)
    local actor = c:GetOwner()
    if not live(actor) then return false end
    local hero = pawn:GetAddress()
    if actor:GetAddress() == hero then return true end
    local holder = actor:GetAttachParentActor()
    return live(holder) and holder:GetAddress() == hero
end

-- An effect that began under the mark has kept "custom depth on" and writes it back at its end, even much later and in
-- the third person. The record of a worn model therefore stays, and every later call switches custom depth off again
-- as soon as no effect needs it.
local function release(c, key, pawn, effect)
    local before = known[key]
    if c.CustomDepthStencilValue == MARK then c:SetCustomDepthStencilValue(before.stencil) end
    local mine = worn(c, pawn)
    if before.ours and c.bRenderCustomDepth and not (mine and effect) then c:SetRenderCustomDepth(false) end
    if not mine then known[key] = nil end
end

local armed = false
local shown = -1
local function update(pawn)
    if not live(pawn) or not pawn:IsPlayerControlled() then return end
    local marked, count = {}, 0
    for _, c in ipairs(collect(pawn, true, true) or {}) do
        local key = path(c)
        marked[key], count = true, count + 1
        mark(c, key)
    end
    local effect
    for key in pairs(known) do
        if not marked[key] then
            local c = StaticFindObject(key)
            if live(c) then
                if effect == nil then effect = effectRuns(pawn) or false end
                release(c, key, pawn, effect)
            else
                known[key] = nil
            end
        end
    end
    if count ~= shown then
        shown = count
        log("marked " .. count)
    end
end

-- A change of the view reports every item by itself. One pass in the next frame serves them all.
local waiting = false
local function queue(pawn)
    if waiting then return end
    waiting = true
    local key = path(pawn)
    ExecuteInGameThreadAfterFrames(1, function()
        waiting = false
        timed(function() update(StaticFindObject(key)) end)
    end)
end

local meshClass
local function gear(context, target)
    local mesh = target:get()
    if not live(mesh) then return end
    local pawn = mesh:GetOwner()
    if not live(pawn) or not pawn:IsPlayerControlled() then return end
    -- Drawing and sheathing keep the item on the same mesh, then its mark is already right.
    local first = pawn.FirstPersonSkeletalMeshComponent
    local wanted = live(first) and first:GetAddress() == mesh:GetAddress()
    local item = context:get():GetComponentByClass(meshClass)
    if live(item) and (item.CustomDepthStencilValue == MARK) == wanted then return end
    queue(pawn)
end

local function dressed(context)
    local pawn = context:get()
    if live(pawn) and pawn:IsPlayerControlled() then queue(pawn) end
end

local function arm()
    if not pluginWorks() then
        log("build 1, no reflection plugin, nothing to do")
        return
    end
    meshClass = StaticFindObject("/Script/Engine.MeshComponent")
    RegisterHook("/Script/Altar.VWeapon:OnAttachmentUpdate", function(...) timed(gear, ...) end)
    RegisterHook("/Script/Altar.VPairedPawn:OnTorchVisibilityChanged", function(...) timed(dressed, ...) end)
    RegisterHook("/Script/Altar.VPairedCharacter:OnBodyPartPropertiesChanged", function(...) timed(dressed, ...) end)
    armed = true
    log("build 1, the reflection plugin works")
end

-- The first hero of the session decides. A plugin that is missing or refused this game never appears later.
local decided = false
RegisterHook("/Script/Engine.PlayerController:ClientRestart", function(context)
    if not decided then
        decided = true
        timed(arm)
    end
    if not armed then return end
    timed(function()
        local controller = context:get()
        if not live(controller) or not controller:IsLocalPlayerController() then return end
        local pawn = controller:K2_GetPawn()
        if live(pawn) then queue(pawn) end
    end)
end)

return function(pawn)
    if armed then timed(update, pawn) end
end

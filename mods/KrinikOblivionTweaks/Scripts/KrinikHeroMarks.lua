-- Marks the hero and everything he wears for KrinikOblivionSSRFix, so that his figure and his weapons stop blocking the
-- reflections on water. A mark is custom depth with one reserved stencil value. The plugin recognises the draws by it.
--
-- One rule: every model of the hero carries the mark, in the first and in the third person, shown or hidden. A hidden
-- model costs nothing until the game shows it (a nocked arrow, the body after a change of the view), so neither the view
-- nor drawing a weapon needs any work. A thing that leaves the hero gets its old values back.
--
-- Events, Steam 1.512.105.0, OblivionRemastered researches/132_instances.md, 22 December:
-- VWeapon:OnAttachmentUpdate runs when an item is put on, drawn, sheathed, and at every change of the view.
-- OnTorchVisibilityChanged does the same for the torch, OnBodyPartPropertiesChanged for clothes and rings.
--
-- Material effects (invisibility, Chameleon) use custom depth on the same models and write it at their end. KrinikStatus
-- calls this module after every such change.
--
-- Work: nothing at all without the plugin. With it one event costs a few reads, a new item walks the hero's models once
-- in the next frame. No timer.
-- [NOT-TESTED] in the game. Without it: KUMM testcases/tools/komp_ssr_marks.lua.
local collect = require("KrinikPlayerMeshes")
local MARK = 243                             -- `marker` in recording.hpp of KrinikOblivionSSRFix
local PLUGIN = "KrinikOblivionSSRFix.dll"

local function live(o) return o and o:IsValid() end
local function path(o) return (o:GetFullName():gsub("^%S+ ", "")) end
local function log(s) print("[KrinikHeroMarks] " .. s .. "\n") end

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

local function release(c, before)
    if c.CustomDepthStencilValue == MARK then c:SetCustomDepthStencilValue(before.stencil) end
    if before.ours then c:SetRenderCustomDepth(false) end
end

local armed = false
local shown = -1
local function update(pawn)
    if not live(pawn) or not pawn:IsPlayerControlled() then return end
    local marked, count = {}, 0
    for _, c in ipairs(collect(pawn, false, true) or {}) do
        local key = path(c)
        marked[key], count = true, count + 1
        mark(c, key)
    end
    for key, before in pairs(known) do
        if not marked[key] then
            local c = StaticFindObject(key)
            if live(c) then release(c, before) end
            known[key] = nil
        end
    end
    if count ~= shown then
        shown = count
        log("marked " .. count)
    end
end

-- Several items may change at once. One pass in the next frame serves them all.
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
local function item(pawn, actor)
    if not live(pawn) or not live(actor) or not pawn:IsPlayerControlled() then return end
    -- Drawing, sheathing and the view only move an item, its mark stays right.
    local c = actor:GetComponentByClass(meshClass)
    if not live(c) or c.CustomDepthStencilValue ~= MARK then queue(pawn) end
end

local function gear(context, target)
    local mesh = target:get()
    if live(mesh) then item(mesh:GetOwner(), context:get()) end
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
    RegisterHook("/Script/Altar.VPairedPawn:OnTorchVisibilityChanged", function(context, torch)
        timed(function() item(context:get(), torch:get()) end)
    end)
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

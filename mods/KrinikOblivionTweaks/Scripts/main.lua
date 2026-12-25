-- KrinikOblivionTweaks: native camera and interface adjustments.
--
-- FPS counter (Nikolai 2026-12-19 20:51 and 20:59, plan 139, hotfix 0.4.1): the game's counter changes too often and flickers; show the
-- average over each 0.5 s, the number only, moved a little away from the top and the right edge, aligned to the right.
-- How the game draws it (research 0.4.1 FPS counter, KUMM games/OblivionRemastered map): the widget WBP_BasicDebugInfo (native
-- AltarGraphicsSettingsDebugInfo) holds two text blocks; its native tick writes FText «FPS: {0}» into the block its FPSTextBlock property
-- points to, every Altar.GraphicsOptions.DebugInfoRefreshFrequency frames (default 5), and only while that block is visible.
-- The mod points FPSTextBlock at a text block outside the widget tree (never visible, so the native tick skips the FPS text and still serves
-- VRAM), writes the average into the widget's own visible block «FPS» every 0.5 s, and moves the widget's box once when it is created.
-- The game's on/off setting (Altar.GraphicsOptions.ShowFPS, the settings menu) shows and hides whatever FPSTextBlock points to (run 46:
-- ShowFPS 0 collapsed the detached block while «FPS» stayed on screen). The tick therefore copies that block's visibility onto «FPS»:
-- the game decides, the visible number follows within one period (Nikolai 2026-12-20 01:14: the counter must still switch on and off in the
-- game's settings).
--
-- Work (EFFICIENT_CODE §1): trigger — the widget's creation (layout and the re-pointing, once) and a 0.5 s timer (the update period the owner
-- asked for); inputs — the engine frame counter, real time and the game's visibility decision; per tick one validity check, three reads, at
-- most one SetVisibility and one SetText; budget well under 0.05 ms per 0.5 s, read from the minute log line.
-- [NOT-TESTED]
local WIDGET = "/Game/UI/AltarDebug/WBP_BasicDebugInfo.WBP_BasicDebugInfo_C"
local PERIOD_MS = 500            -- the owner's period: one update and one average per half second
local INSET_RIGHT = 8            -- Slate units from the right edge of the screen (the game's own layout keeps the box flush to it);
local INSET_TOP = 5              -- from the top edge. Nikolai 2026-12-20 01:17 «меньше отступы» · «в раза 3» after 24/16 on the 4K frame
local STOCK_X, STOCK_Y = 400, 0  -- the box position in WBP_BasicDebugInfo (CanvasPanelSlot_2, anchor top-right, alignment 5 on width 100)
local LOG_EVERY_S = 60           -- self-measurement: one log line a minute (HOUSE_RULES rule 7)

local function valid(o) return o and o:IsValid() end
local function log(s) print("[KrinikOblivionTweaks] " .. s .. "\n") end

-- CenteredCamera also supplies AST_Sprinting. Edit only the local camera's
-- instantiated sprint state, after the game has resolved the asset overrides.
-- Never write the current FOV, aim zoom, spring arm or transition timing.
local function adjustSprint(state)
    if not valid(state) then return end
    local path = state:GetFullName()
    if not path:find(".BP_AltarPlayerCameraManager_C_", 1, true)
        or not path:find(".State Machine.AST_Sprinting_C_", 1, true) then return end
    local data = state.CameraSettings
    local first = data.FirstPersonCameraSettingData
    local close = data.ThirdPersonCameraSettingDataClose
    local far = data.ThirdPersonCameraSettingDataFar
    local a, b, c = first.DesiredOffsetToAddFieldOfView, close.DesiredOffsetToAddFieldOfView,
        far.DesiredOffsetToAddFieldOfView
    if a == 0 and b == 0 and c == 0 then return end
    if a ~= 4.5 or b ~= 3 or c ~= 3 then
        log("Unknown sprint FOV profile, left unchanged")
        return
    end
    first.DesiredOffsetToAddFieldOfView = 0.0
    close.DesiredOffsetToAddFieldOfView = 0.0
    far.DesiredOffsetToAddFieldOfView = 0.0
    log("Sprint FOV offsets cleared")
end

local sprintPending = false
local function queueSprint()
    if sprintPending then return end
    sprintPending = true
    -- Construction precedes attachment. Resolve objects on the game thread
    -- without carrying any Unreal references across frames or world changes.
    ExecuteInGameThreadAfterFrames(3, function()
        sprintPending = false
        for _, state in ipairs(FindAllOf("ASP_CameraSettings_C") or {}) do
            local ok, err = pcall(adjustSprint, state)
            if not ok then log("Sprint state unavailable: " .. tostring(err)) end
        end
    end)
end
NotifyOnNewObject("/Game/Dev/StateMachine/Camera/AST_Sprinting.AST_Sprinting_C", queueSprint)
RegisterHook("/Script/Engine.PlayerController:ClientRestart", queueSprint)
-- Also cover a developer reload after the camera was created.
queueSprint()

local system = StaticFindObject("/Script/Engine.Default__KismetSystemLibrary")
local gameplay = StaticFindObject("/Script/Engine.Default__GameplayStatics")

local counter = {widget = nil, text = nil, frames = nil, time = nil}
local cost = {n = 0, sum = 0, worst = 0, since = os.clock()}

-- One-time setup of a new counter widget: the box moves away from the corner, and the native writer gets an off-tree target.
local DETACHED = "KrinikDetachedFPS"

local function adopt(w)
    if not valid(w) or not valid(w.FPS) or not valid(w.WidgetTree) then return false end
    local text = w.FPS
    local box = text:GetParent()
    local slot = valid(box) and box.Slot
    if valid(slot) then
        -- Absolute, so a live restart of the mod (or adopting twice) never moves the box further.
        slot:SetPosition({X = STOCK_X - INSET_RIGHT, Y = STOCK_Y + INSET_TOP})
    end
    if not (valid(w.FPSTextBlock) and w.FPSTextBlock:GetFName():ToString() == DETACHED) then
        local detached = StaticConstructObject(StaticFindObject("/Script/UMG.TextBlock"), w.WidgetTree, FName(DETACHED))
        -- Start from the game's current decision; from now on the game writes its on/off into this block.
        detached:SetVisibility(text:GetVisibility())
        w.FPSTextBlock = detached
    end
    -- The native tick may already have written «FPS: N» once; keep the number until the first average arrives.
    local first = text:GetText():ToString():match("(%d+)")
    if first then text:SetText(FText(first)) end
    counter.widget, counter.text, counter.frames, counter.time = w, text, nil, nil
    log("FPS counter adopted: average every " .. PERIOD_MS .. " ms, inset " .. INSET_RIGHT .. "/" .. INSET_TOP)
    return true
end

local function tick()
    local t0 = os.clock()
    local w, text = counter.widget, counter.text
    if not valid(w) or not valid(text) then counter.widget = nil; return end
    local decided = w.FPSTextBlock
    if valid(decided) and decided:GetAddress() ~= text:GetAddress() then
        local want = decided:GetVisibility()
        if text:GetVisibility() ~= want then text:SetVisibility(want) end
    end
    if not text:IsVisible() then counter.frames = nil; return end
    local frames = system:GetFrameCount()
    local now = gameplay:GetRealTimeSeconds(w)
    if counter.frames and now > counter.time then
        local fps = (frames - counter.frames) / (now - counter.time)
        text:SetText(FText(tostring(math.floor(fps + 0.5))))
    end
    counter.frames, counter.time = frames, now
    local dt = (os.clock() - t0) * 1000
    cost.n, cost.sum = cost.n + 1, cost.sum + dt
    if dt > cost.worst then cost.worst = dt end
    if os.clock() - cost.since >= LOG_EVERY_S then
        log(string.format("FPS counter cost: %d calls, sum %.3f ms, worst %.3f ms", cost.n, cost.sum, cost.worst))
        cost.n, cost.sum, cost.worst, cost.since = 0, 0, 0, os.clock()
    end
end

NotifyOnNewObject(WIDGET, function()
    -- The creation event arrives before Construct binds FPSTextBlock: adopt a few frames later, on the game thread.
    ExecuteInGameThreadAfterFrames(3, function()
        for _, w in ipairs(FindAllOf("WBP_BasicDebugInfo_C") or {}) do
            if valid(w) and w.FPSTextBlock ~= nil and valid(w.FPS) and w.FPSTextBlock:GetAddress() == w.FPS:GetAddress() then
                local ok, err = pcall(adopt, w)
                if not ok then log("adopt failed: " .. tostring(err)) end
            end
        end
    end)
end)

-- A widget created before this mod loaded (a live restart of the mod, which also finds it already adopted): adopt it now.
ExecuteInGameThread(function()
    for _, w in ipairs(FindAllOf("WBP_BasicDebugInfo_C") or {}) do
        if valid(w) and valid(w.FPS) and valid(w.FPSTextBlock) and (w.FPSTextBlock:GetAddress() == w.FPS:GetAddress()
            or w.FPSTextBlock:GetFName():ToString() == DETACHED) then
            local ok, err = pcall(adopt, w)
            if not ok then log("adopt failed: " .. tostring(err)) end
        end
    end
end)

-- In the game thread as everything else of this mod. LoopAsync, here until build 10, calls Lua on a thread of UE4SS while the hooks below run in
-- the game thread. Both share one Lua state without a lock, and the game can fall inside UE4SS, its issue 1180, KUMM bug 281.
LoopInGameThreadWithDelay(PERIOD_MS, function()
    local ok, err = pcall(tick)
    if not ok then log("tick failed: " .. tostring(err)) end
end)

require("KrinikCameraDistance")
require("KrinikStatus")
require("KrinikArrows")
log("loaded")

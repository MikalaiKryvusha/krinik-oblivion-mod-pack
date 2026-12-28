-- One camera distance for every way the hero moves, set with the mouse wheel.
--
-- The game has two third-person views and about twenty camera states (standing, sneaking, aiming, riding).
-- Each state brings its own near and far arm length, so the camera pulls in and out when the hero draws a
-- bow or starts to sneak. Apply the player's distance when a state sends its settings. The game
-- keeps doing the rest: the smooth move, the walls behind the hero, the shoulder offset.
--
-- Facts read in the running game, Steam 1.512.105.0, OblivionRemastered researches/NEW_camera_wheel.md:
-- MouseWheelUpInput runs once per notch, in both directions, and not while the inventory is open. The game
-- switches its views inside it unless the view is locked. The middle button and the right stick arrive as
-- TogglePOVInput_Released. A state copies its lengths from its parameter
-- object when it is entered. The arm itself cannot be written, the game sets it again every frame.
-- Read in the game file on 24 December 2026: the wheel changes the view and nothing else, no held thing and no
-- telekinesis (0x488a9c0). On a horse neither the wheel nor the button leads into the first person.
--
-- Work: one state per notch or native settings change. No polling and no retained state pointers.
-- [TESTED: 2026-12-25, KUMM testcases/reports/2026-12-25_camera_wheel.md, w0044: motion, menu and mapped action]
-- [NOT-TESTED] physical button, gamepad, foreground frame time and live reload. Offline: 22 cases.
local MIN, MAX = 100, 1000      -- units behind the hero; the game's far view is 310
local FACTOR = 1.15             -- one notch changes the distance by 15 %, so near and far feel alike
local MOVE_S = 0.3              -- how long the camera travels after a notch
local RIDING_MIN = 320          -- closer than this the game never shows a rider
local REST_MS = 2000            -- the distance is stored after the wheel has rested
local FILE = "ue4ss/Mods/KrinikOblivionCamera/camera_distance.txt"
local LEGACY = "ue4ss/Mods/KrinikOblivionTweaks/camera_distance.txt"
local FIRST, CLOSE, FAR = 0, 1, 2         -- EVPlayerPOVType
local NOTCH = 120               -- one notch of the wheel in the input value

local function valid(o) return o and o:IsValid() end
local function log(s) print("[KrinikCameraDistance] " .. s .. "\n") end
local library = StaticFindObject("/Script/EnhancedInput.Default__EnhancedInputLibrary")

local function stored(path)
    local f, _, code = io.open(path, "rb")
    if not f then return nil, code == 2 end
    local text = f:read(17)
    if not f:close() or not text or #text > 16 then return end
    local n = tonumber(text:match("^%s*(%d+)%s*$") or "")
    if n and n >= MIN and n <= MAX then return n end
end

-- Windows rename does not replace a destination. Keep the last complete value
-- across the two renames, including a process exit between them.
local PREVIOUS, NEXT = FILE .. ".prev", FILE .. ".new"
local function save(value)
    local f = io.open(NEXT, "wb")
    if not f then return false end
    local text = ("%.0f"):format(value)
    local ok = f:write(text)
    if not f:close() or not ok or stored(NEXT) ~= tonumber(text) then
        os.remove(NEXT)
        return false
    end
    local _, absent = stored(FILE)
    if not absent then
        os.remove(PREVIOUS)
        if not os.rename(FILE, PREVIOUS) then os.remove(NEXT) return false end
    end
    if not os.rename(NEXT, FILE) then
        if not absent then os.rename(PREVIOUS, FILE) end
        os.remove(NEXT)
        return false
    end
    os.remove(PREVIOUS)
    return true
end
-- The launcher owns the old scripts, but the distance belongs to the player.
-- Keep it for rollback. A failed migration can retry on the next launch.
local distance, missing = stored(FILE)
if missing then
    local previous, absent = stored(PREVIOUS)
    distance = previous
    if absent then distance = stored(LEGACY) end  -- TEMP_MIGRATION 2026-12-28 | pack 0.6.0 | from Tweaks camera_distance.txt | import the old distance only after both current copies are missing | remove when no supported upgrade reads the Tweaks path
    if distance and not save(distance) then log("Distance import deferred") end
end
distance = distance or 310

local cost = {n = 0, sum = 0, worst = 0, events = 0, other = 0, native = 0, switches = 0}
local function timed(label, fn, ...)
    local t = os.clock()
    local ok, err = pcall(fn, ...)
    local ms = (os.clock() - t) * 1000
    if label == "wheel" then
        cost.n, cost.sum, cost.worst = cost.n + 1, cost.sum + ms, math.max(cost.worst, ms)
    else
        cost.events, cost.other = cost.events + 1, math.max(cost.other, ms)
    end
    if not ok then log(label .. " error " .. tostring(err)) end
end

local function write(data, length)
    local now = data.DesiredArmLength
    -- Zero means a dialogue, persuasion or a state not entered yet.
    if now > 0 and now ~= length then data.DesiredArmLength = length end
end

local function setLength(settings, length)
    write(settings.ThirdPersonCameraSettingDataClose, length)
    write(settings.ThirdPersonCameraSettingDataFar, length)
end

local function currentState(machine)
    local state = machine.StateMachineInstance
    -- Machines are nested: camera, action, horse or bow, then the state itself.
    for _ = 1, 5 do
        if not valid(state) then return end
        if state:GetFName():ToString():sub(1, 4) == "AST_" then return state end
        state = state.CurrentState
    end
end

local function lengthFor(state, requested)
    local value = requested or distance
    return state:GetFName():ToString():find("OnHorse", 1, true) and math.max(value, RIDING_MIN) or value
end

-- OnEntered sends a copy to the manager. Update the incoming row as well
-- as the active state, without changing inactive parameters or a dialogue.
local player, sending
local function incoming(context, row)
    local manager = context:get()
    local controller = player
    if not valid(manager) or not valid(controller) or not controller:IsLocalPlayerController() then return end
    local owned = controller.PlayerCameraManager
    if not valid(owned) or manager:GetAddress() ~= owned:GetAddress() then return end
    local machine = manager.StateMachineComponent
    if not valid(machine) then return end
    local state = currentState(machine)
    if not state then return end
    local length = lengthFor(state)
    setLength(state.CameraSettings, length)
    setLength(row:get(), length)
end
RegisterHook("/Script/Altar.VAltarPlayerCameraManager:SetCurrentCameraSetting", function(context, row)
    if not sending then timed("settings", incoming, context, row) end
end)

-- The game takes the lengths only when settings are sent. Sent twice for the same state they jump. The
-- override of the time gives the game's own smooth move, also from the middle of a running one.
local function send(manager, row)
    manager:SetCurrentCameraSetting(row)
end
local function apply(controller, seconds, requested)
    player = controller
    local manager = controller.PlayerCameraManager
    local machine = valid(manager) and manager.StateMachineComponent
    if not valid(machine) then return end
    local state = currentState(machine)
    if not state then return end
    if seconds then manager:OverrideTransitionDuration(seconds) end
    setLength(state.CameraSettings, lengthFor(state, requested))
    -- Our own row already holds the chosen length. Skip the synchronous
    -- notification and clear the guard even if the native call fails.
    sending = true
    local ok, err = pcall(send, manager, state.CameraSettings)
    sending = false
    if not ok then
        if valid(state) then setLength(state.CameraSettings, lengthFor(state)) end
        error(err)
    end
    return true
end

-- One timer of the game thread, every notch sets it back. The timers of the other thread of UE4SS damage the memory of Lua,
-- KUMM bug 281. So the frame that writes these few bytes waits for the disk, once after a turn: its time is logged.
local resting
local function store()
    local t = os.clock()
    local f = save(distance)
    log(("distance %.0f%s, %d wheel calls, %.0f ms, worst %.0f ms, file %.0f ms, %d other calls max %.0f ms, %d native max %.0f ms"):format(distance, f and "" or " not stored",
        cost.n, cost.sum, cost.worst, (os.clock() - t) * 1000, cost.events, cost.other, cost.switches, cost.native))
    cost.n, cost.sum, cost.worst, cost.events, cost.other = 0, 0, 0, 0, 0
    cost.switches, cost.native = 0, 0
end
local function storeAfterRest()
    resting = resting or MakeActionHandle()
    RetriggerableExecuteInGameThreadWithDelay(resting, REST_MS, store)
end

-- A notch forward is positive and brings the camera closer.
local function turn(controller, notches)
    local pov = controller.POV
    if pov > FAR then return end
    if pov == FIRST then return end
    -- A notch starts from what the player sees. A rider is shown farther away than a near distance kept from the road.
    local nearest = controller:IsHorseRiding() and RIDING_MIN or MIN
    local now = math.max(distance, nearest)
    if notches > 0 and now <= nearest then
        if nearest == MIN then controller:SwitchPOV(FIRST, true) end
        return
    end
    local wanted = math.min(MAX, math.max(nearest, now / FACTOR ^ notches))
    if wanted == distance then return end
    -- Commit only once the engine has accepted the request. A rejected
    -- endpoint must remain reachable by repeating that notch.
    if apply(controller, MOVE_S, wanted) then
        distance = wanted
        storeAfterRest()
    end
end

-- The game's button goes from first person to the near view, to the far view and back. Both views behind the hero have
-- one distance here, so one press of three would show nothing. A rider has no first person, his press stays without an answer.
local function toggle(controller)
    if controller.POV > FAR or controller:IsHorseRiding() then return end
    controller:SwitchPOV(controller.POV == FIRST and CLOSE or FIRST, true)
end

-- The view stays locked only while the game handles this one input. A lock of the game's own, in a
-- dialogue or a scene, means that the input is not ours.
local function take(name, label, act, read)
    local ours, value, nativeStart
    RegisterHook("/Script/Altar.VEnhancedAltarPlayerController:" .. name, function(context, input)
        ours, nativeStart = nil, nil
        local controller = context:get()
        if not controller:IsLocalPlayerController() or controller.bIsPOVChangeLocked then return end
        if read then
            value = read(input)
            -- The original wheel already knows how to exit first person and
            -- enter it from Close. Both third-person views have our length.
            if controller.POV == FIRST or
               (controller.POV == CLOSE and value > 0 and distance <= MIN and not controller:IsHorseRiding()) then
                nativeStart = os.clock()
                return
            end
        end
        ours = true
        controller.bIsPOVChangeLocked = true
    end, function(context)
        if nativeStart then
            cost.switches = cost.switches + 1
            cost.native = math.max(cost.native, (os.clock() - nativeStart) * 1000)
            nativeStart = nil
            return
        end
        if not ours then return end
        ours = nil
        local controller = context:get()
        controller.bIsPOVChangeLocked = false
        timed(label, act, controller, value)
    end)
end
take("MouseWheelUpInput", "wheel", turn, function(v) return library:Conv_InputActionValueToAxis1D(v:get()) / NOTCH end)
-- TogglePOVInput_Pressed is an empty function, the game changes the view when the button is let go.
take("TogglePOVInput_Released", "button", toggle)

-- A load, a death and a new game bring a new camera with the game's own lengths.
local queued = false
local function adopt(context)
    -- Accept the restart's local controller immediately. The next state may
    -- arrive before the deferred settings pass can see the new manager.
    local nextPlayer = context and context:get()
    if valid(nextPlayer) and nextPlayer:IsLocalPlayerController() then player = nextPlayer end
    if queued then return end
    queued = true
    local attempts = 0
    local function refresh()
        attempts = attempts + 1
        local applied
        timed("new camera", function()
            local controller = valid(player) and player or FindFirstOf("BP_AltarPlayerController_C")
            if valid(controller) and controller:IsLocalPlayerController() then applied = apply(controller) end
        end)
        if not applied and attempts < 3 then
            ExecuteInGameThreadAfterFrames(3, refresh)
        else
            queued = false
        end
    end
    ExecuteInGameThreadAfterFrames(3, refresh)
end
RegisterHook("/Script/Engine.PlayerController:ClientRestart", adopt)
adopt()

-- Removing a dialogue light rig broadcasts ActivateWeaponShadows even when the
-- player is still in first person. Use its native inverse on the same actor.
local function equipmentShadow(context)
    if not valid(player) or not player:IsLocalPlayerController() or player.POV ~= FIRST then return end
    local pawn = player:K2_GetPawn()
    if not valid(pawn) then return end
    local body = pawn.Mesh
    if not valid(body) or (body.CastShadow and (body.bCastHiddenShadow or
        (body:IsVisible() and not body.bHiddenInGame))) then return end
    local gear, actor = pawn.WeaponsPairingComponent, context:get()
    if not valid(gear) or not valid(actor) then return end
    local quiver = gear.QuiverActor
    if not valid(quiver) or actor:GetAddress() ~= quiver:GetAddress() then
        local weapon = gear.WeaponActor
        if not valid(weapon) or actor:GetAddress() ~= weapon:GetAddress() then return end
        local bow = StaticFindObject("/Script/Altar.VWeapon_Bow")
        if not valid(bow) or not actor:IsA(bow) then return end
    end
    actor:DeactivateWeaponShadows()
end
RegisterHook("/Script/Altar.VWeapon:ActivateWeaponShadows", function() end, function(context)
    timed("dialogue weapon shadows", equipmentShadow, context)
end)
log(("build 9, distance %.0f"):format(distance))
return true

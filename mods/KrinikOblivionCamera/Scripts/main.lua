-- Distance and sprint field of view share the player's active camera.
local function valid(o) return o and o:IsValid() end
local function log(s) print("[KrinikOblivionCamera] " .. s .. "\n") end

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

require("KrinikCameraDistance")

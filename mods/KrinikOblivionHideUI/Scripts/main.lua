-- KrinikOblivionHideUI: Delete hides the interface of the game, the next press brings it back.
-- The idea and the key come from HideUI by Tewix (Nexus Mods 2417). That script calls a function which game 1.512 no longer has.
--
-- Only the gameplay layer and the frame counter become transparent. Menus, dialogues, fades and loading screens have layers of their own.
-- VAltarHud:ToggleHUDVisibility hides all layers at once, VUIStateSubsystem:SetGlobalVisibility is reset by the game at every door.
-- The state is the opacity of the layer itself. A layer the game builds anew is visible, so the next press hides it.
-- Work is done on the key press only.
-- [TESTED: 2026-12-22 · KUMM testcases/reports/2026-12-22_komp_hideui263.md]
local function log(text) print("[KrinikOblivionHideUI] " .. text .. string.char(10)) end
local function valid(o) return o and o:IsValid() end

local function toggle()
    local started = os.clock()
    local hud = FindFirstOf("VAltarHud")
    -- The cursor is out in every menu and dialogue. Delete belongs to their text fields.
    if not valid(hud) or not valid(hud.PlayerOwner) or hud.PlayerOwner.bShowMouseCursor then return end
    local layout = hud:GetPrimaryGameLayout()
    local layer = valid(layout) and layout.GameStack
    if not valid(layer) then return log("no interface to hide") end
    local opacity = layer:GetRenderOpacity() > 0.01 and 0 or 1
    layer:SetRenderOpacity(opacity)
    local counter = FindFirstOf("AltarGraphicsSettingsDebugInfo")
    if valid(counter) then counter:SetRenderOpacity(opacity) end
    log(("%s, %.0f ms"):format(opacity == 0 and "hidden" or "shown", (os.clock() - started) * 1000))
end

RegisterKeyBind(Key.DEL, function() ExecuteInGameThread(toggle) end)

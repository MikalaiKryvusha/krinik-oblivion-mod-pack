-- The menu «Графика» over the running game, called by the row «Настроить в игре» of the page of graphics.
-- [TESTED: 24 December 2026 · KUMM testcases/reports/2026-12-24_komp046_menu_hand.md]
-- The page of graphics stays the page of the game. From the press of the button to the return its own list stands at the left edge, narrower and lighter:
-- the number, the mouse, the arrows, the typed number and what «Применить изменения» keeps are the work of the game and stay its work.
-- Everything this file changes on a widget it writes down first, and the return puts it back in the opposite order.
-- Events start and stop everything. A fade runs only while something fades. While the menu is open ten looks a second ask whether the world is free.
-- With the menu closed nothing of this file works.
-- The menu opens at any moment, in a fight too, and an attack does not close it: the player chooses a safe place, [OWNER] 24 December 2026 12:19 Minsk.
local Menu = {
    fade = 0.6,       -- seconds the menu needs to give way to the row in use, and to come back
    turn = 0.3,       -- seconds the page needs to go before the menu comes, and the other way round
    hold = 5000,      -- milliseconds the menu stays away after the last step, [OWNER] 24 December 2026 14:04 Minsk
    scale = 0.74,     -- the size of the list, 1 = the page of the game
    width = 850,      -- the width of the list before the scale, the page of the game has 935
    left = 23, top = 58, bottom = 1000, -- its place on a screen 1080 high
    lit = 0.82,       -- how dense the light plate of the row in use is. The other rows have no plate
    veil = 0.82,      -- how dark the left edge of the screen is, for the words without a plate
    reach = 850,      -- how far the dark edge reaches into the screen
    -- What the row in use does, the panel of the page, at the bottom beside the list, [OWNER] 24 December 2026 14:04 Minsk.
    about = {left = 665, bottom = 30, width = 580, height = 265, scale = 0.8, veil = 0.7, reach = 360},
    log = function(s) print("[KrinikOblivionGraphics] " .. s .. "\n") end,
}
local COLLAPSED, HIDDEN, NO_MOUSE, SEEN = 1, 2, 3, 4 -- ESlateVisibility: Collapsed, Hidden, HitTestInvisible, SelfHitTestInvisible
local BUTTON, HEADING = "WBP_Modern_Settings_ButtonWidget_C", "WBP_Modern_Settings_CategoryLabelWidget_C"
local GRASS, LIMIT = "grass.DensityScale", "Altar.GraphicsOptions.FrameRateLimit"
-- The rows the world does not answer to: the window, the way the picture is made, the counters. Keys of the table of words, so the language does not matter.
local OTHERS = {
    "WindowMode", "DisplayResolution", "SelectMonitor", "ResolutionScale", "V-Sync", "FrameRateLimit", "ShowFPS", "ShowVRAM", "PerformanceQuality", "AutosetQuality",
    "AntiAliasing", "UpscalingTechnique", "DLSSMode", "DLSSSharpness", "DLSSFrameGeneration", "DLSSStreamlineReflexMode", "FSR3Mode", "FSR3Sharpness",
    "FSR3FrameGeneration", "XeSSMode",
}
local WORDS = "/Game/Localization/StringTables/ST_AltarDynamicTexts.ST_AltarDynamicTexts"

local session         -- the open menu, nil while it is closed
local holding         -- the one delayed call that brings the menu back after a step

local function valid(o) return o and o:IsValid() end
local function class(o) return o:GetClass():GetFName():ToString() end
local function stopHolding() if holding then CancelDelayedAction(holding) end end
-- The window this page of settings stands in. Windows of earlier visits stay in memory for a while, without the box and the camera.
local function window(menu)
    for _, w in ipairs(FindAllOf("WBP_ModernMenu_Player_C") or {}) do
        if valid(w) and valid(w.SettingsMenu) and w.SettingsMenu:GetAddress() == menu:GetAddress() then return w end
    end
end
-- The common layer below all windows, with `Blur` and the dark band of the top in it.
local function under()
    local ui = FindFirstOf("VAltarUISubsystem")
    local layout = valid(ui) and ui:GetPrimaryGameLayout()
    return valid(layout) and layout or nil
end

-- Changes with a way back.
local function put(s, back, go)
    go()
    s.undo[#s.undo + 1] = back
end
local function set(s, w, name, value)
    if not valid(w) then return end
    local was = w["Get" .. name](w)
    put(s, function() if valid(w) then w["Set" .. name](w, was) end end, function() w["Set" .. name](w, value) end)
end
local function place(s, w, offsets, anchors, alignment)
    local slot = valid(w) and w.Slot
    if not valid(slot) then return end
    local o, a, l = slot:GetOffsets(), slot:GetAnchors(), slot:GetAlignment()
    local was = {{Left = o.Left, Top = o.Top, Right = o.Right, Bottom = o.Bottom},
        {Minimum = {X = a.Minimum.X, Y = a.Minimum.Y}, Maximum = {X = a.Maximum.X, Y = a.Maximum.Y}}, {X = l.X, Y = l.Y}}
    local function lay(to)
        slot:SetAnchors(to[2])
        slot:SetAlignment(to[3])
        slot:SetOffsets(to[1])
    end
    put(s, function() if valid(slot) then lay(was) end end, function() lay({offsets, anchors, alignment}) end)
end
local function transform(s, w, to, pivot)
    if not valid(w) then return end
    local t, p = w.RenderTransform, w.RenderTransformPivot
    local was = {Translation = {X = t.Translation.X, Y = t.Translation.Y}, Scale = {X = t.Scale.X, Y = t.Scale.Y}, Shear = {X = t.Shear.X, Y = t.Shear.Y}, Angle = t.Angle}
    local at = {X = p.X, Y = p.Y}
    put(s, function() if valid(w) then w:SetRenderTransformPivot(at) w:SetRenderTransform(was) end end,
        function() w:SetRenderTransformPivot(pivot) w:SetRenderTransform(to) end)
end
local function undo(s)
    for n = #s.undo, 1, -1 do
        local ok, err = pcall(s.undo[n])
        if not ok then Menu.log("return: " .. tostring(err)) end
    end
    s.undo = {}
end

local function rows(s)
    local list = {}
    for n = 0, s.list:GetChildrenCount() - 1 do list[#list + 1] = s.list:GetChildAt(n) end
    return list
end
local function cvar(row)
    return class(row) == "WBP_Modern_Settings_SliderWidget_C" and row.Slider.SettingData.CVAR:ToString() or nil
end
-- The names of the rows that stay on the page, in the language of the game.
local function others()
    local texts, names = StaticFindObject("/Script/Engine.Default__KismetTextLibrary"), {}
    for _, key in ipairs(OTHERS) do names[texts:TextFromStringTable(FName(WORDS), "LOC_AD_Settings_SettingTitle_" .. key):ToString()] = true end
    return names
end

-- The dark left edge: a picture of our own with the soft gradient of the footer, turned by a quarter. It stands in the background of the page, which has
-- no work in the window of the player, so it lies behind the words and fades with them.
local function veil(s)
    local ground = s.menu.MainMenuBackground
    local soft = StaticFindObject("/Game/Art/UI/Common/T_FooterGradient.T_FooterGradient")
    if not valid(ground) or not valid(soft) then return end
    for n = 0, ground:GetChildrenCount() - 1 do set(s, ground:GetChildAt(n), "Visibility", COLLAPSED) end
    set(s, ground, "Visibility", NO_MOUSE)
    local function shade(density, offsets, angle, anchors)
        local picture = StaticConstructObject(StaticFindObject("/Script/UMG.Image"), s.menu.WidgetTree)
        put(s, function() if valid(picture) then picture:RemoveFromParent() end end, function()
            picture:SetBrushFromTexture(soft, false)
            picture:SetColorAndOpacity({R = 0, G = 0, B = 0, A = density})
            local slot = ground:AddChildToCanvas(picture)
            if anchors then slot:SetAnchors(anchors) end
            slot:SetOffsets(offsets)
            picture:SetRenderTransformAngle(angle)
        end)
        s.veils[#s.veils + 1] = picture
    end
    s.veils = {}
    shade(Menu.veil, {Left = Menu.reach / 2 - 1200, Top = 540 - Menu.reach / 2, Right = 2400, Bottom = Menu.reach}, 90)
    -- And one along the lower edge, for the words about the row.
    shade(Menu.about.veil, {Left = 0, Top = -Menu.about.reach, Right = 0, Bottom = Menu.about.reach}, 0, {Minimum = {X = 0, Y = 1}, Maximum = {X = 1, Y = 1}})
end

-- The list of the page becomes the menu. Nobody sees this moment, the page has faded away.
local function layout(s)
    local menu, page = s.menu, s.page
    -- The left half of the page and the box with the list have no names of their own, the title stands in them.
    local box = menu.PageTitle:GetParent():GetParent():GetParent()
    local half = box:GetParent()
    for _, w in ipairs({menu.Header, menu.version, menu.SSDWarning, menu.PageIcon, page.modern_header, page.modern_footer}) do
        set(s, w, "Visibility", COLLAPSED)
    end
    place(s, half, {Left = Menu.left, Top = Menu.top, Right = Menu.width, Bottom = (Menu.bottom - Menu.top) / Menu.scale},
        {Minimum = {X = 0, Y = 0}, Maximum = {X = 0, Y = 0}}, {X = 0, Y = 0})
    transform(s, half, {Translation = {X = 0, Y = 0}, Scale = {X = Menu.scale, Y = Menu.scale}, Shear = {X = 0, Y = 0}, Angle = 0}, {X = 0, Y = 0})
    -- The right half of the page, a box with the panel in it. The game fills it with the words about the row that has the light.
    local a = Menu.about
    s.about = menu.DetailsSwitcher:GetParent():GetParent()
    place(s, s.about, {Left = a.left, Top = -a.bottom, Right = a.width / a.scale, Bottom = a.height / a.scale}, {Minimum = {X = 0, Y = 1}, Maximum = {X = 0, Y = 1}}, {X = 0, Y = 1})
    transform(s, s.about, {Translation = {X = 0, Y = 0}, Scale = {X = a.scale, Y = a.scale}, Shear = {X = 0, Y = 0}, Angle = 0}, {X = 0, Y = 1})
    local wide = box.WidthOverride
    put(s, function() if valid(box) then box:SetWidthOverride(wide) end end, function() box:SetWidthOverride(Menu.width) end)
    -- The keys of the menu stand below the list. The footer of the page itself has no work in the window of the player.
    transform(s, menu.PageTitle, {Translation = {X = 0, Y = 0}, Scale = {X = 1.2, Y = 1.2}, Shear = {X = 0, Y = 0}, Angle = 0}, {X = 0, Y = 0.5})
    set(s, menu.Footer, "Visibility", SEEN)
    local keys = menu.Footer.BA_Box:GetParent()
    set(s, keys:GetChildAt(0), "Visibility", COLLAPSED)                            -- the line above the keys
    set(s, keys:GetParent():GetParent():GetChildAt(0), "Visibility", COLLAPSED)    -- the dark band behind them
    place(s, menu.Footer, {Left = 20, Top = 0, Right = 540, Bottom = 74}, {Minimum = {X = 0, Y = 1}, Maximum = {X = 0, Y = 1}}, {X = 0, Y = 1})
    put(s, function() if valid(menu) then menu:ClearFooter() end end, function()
        menu:ClearFooter()
        for _, action in ipairs({"SettingMenu_Reset", "Generic_Back"}) do
            local input = s.actions[action]
            if valid(input) then menu.Footer:AddInputHint(input, false, false, FText("")) end
        end
    end)
    local away, heading, empty = others(), nil, true
    for _, row in ipairs(rows(s)) do
        if class(row) == HEADING then
            if heading and empty then set(s, heading, "Visibility", COLLAPSED) end
            heading, empty = row, true
        elseif class(row) == BUTTON or cvar(row) == LIMIT or away[row:GetSettingRow().Name:ToString()] then
            set(s, row, "Visibility", COLLAPSED)
        else
            empty = false
            local plate = row.WidgetTree.RootWidget:GetChildAt(0):GetChildAt(0)
            if valid(plate) and plate:GetFName():ToString() == "Background" then set(s, plate, "RenderOpacity", 0) end
            set(s, row.FocusBackground, "RenderOpacity", Menu.lit)
        end
    end
    if heading and empty then set(s, heading, "Visibility", COLLAPSED) end
    veil(s)
end

-- The row that has the light: the mouse over a row chooses it, this is the same call.
local function choose(s, row)
    if not valid(row) then return end
    s.menu.PageSwitcher:GetCurrentWidget():OnChildHovered(row)
    row:SetFocus()
end
local function find(s, test)
    for _, row in ipairs(rows(s)) do if test(row) then return row end end
end

-- Everything that gives way to the row in use: w = widget, id = address, base = its own opacity, mouse = its own visibility, k = how much of it shows.
local function collect(s)
    local found = {}
    local function add(w)
        if valid(w) and w:GetVisibility() ~= COLLAPSED then found[#found + 1] = {w = w, id = w:GetAddress(), base = w:GetRenderOpacity(), mouse = w:GetVisibility(), k = 1} end
    end
    add(s.menu.PageTitle)
    add(s.menu.Footer)
    add(s.about)
    for _, picture in ipairs(s.veils) do add(picture) end
    for _, row in ipairs(rows(s)) do add(row) end
    found.bar = s.list.ScrollBarVisibility
    return found
end
local function parts(s)
    if not s.parts or not (s.row or s.loop) then s.parts = collect(s) end
    return s.parts
end

local function soft(k) return k * k * (3 - 2 * k) end
local function toward(k, goal, by) return goal < k and math.max(goal, k - by) or math.min(goal, k + by) end
local function whole(s, k)
    for _, w in ipairs({s.menu, s.page.modern_header, s.page.modern_footer}) do if valid(w) then w:SetRenderOpacity(k) end end
end
-- One picture of a fade. The time comes from the clock, so few frames a second make no longer fade. A frame counts a tenth of a second at the most: behind one that has
-- stood longer the fade goes on where it was and does not jump, it ends later by what the frame took more.
local function step(s)
    if not valid(s.menu) then return Menu.drop() end
    local t = os.clock()
    local by = math.min(0.1, t - s.at)
    s.at = t
    local moving = false
    if s.k ~= s.goal then
        s.k = toward(s.k, s.goal, by / Menu.turn)
        whole(s, soft(s.k))
        moving = true
        if s.k == s.goal and s.after then
            local after = s.after
            s.after = nil
            after(s)
            if session ~= s then return end
        end
    end
    for _, p in ipairs(s.parts or {}) do
        local goal = (s.row and p.id ~= s.row) and 0 or 1
        if p.k ~= goal then
            p.k = toward(p.k, goal, by / Menu.fade)
            if valid(p.w) then p.w:SetRenderOpacity(p.base * soft(p.k)) end
            moving = true
        end
    end
    if not moving then
        CancelDelayedAction(s.loop)
        s.loop = nil
        -- As long as the mouse holds the handle, what has gone is not drawn any more, it keeps its place. `shut` gives it back before it fades in.
        -- After a step by a key it stays in the way of the arrows: they could not go to a hidden row.
        for _, p in ipairs(s.held and s.parts or {}) do
            if p.k == 0 and valid(p.w) then p.w:SetVisibility(HIDDEN) end
        end
    end
end
local function run(s)
    if s.loop then return end
    s.at = os.clock()
    s.loop = LoopInGameThreadAfterFrames(1, function()
        local ok, err = pcall(step, s)
        if not ok then
            Menu.log("fade: " .. tostring(err))
            Menu.drop()
        end
    end)
end
local function turn(s, goal, after)
    s.goal, s.after = goal, after
    if s.k == goal and after then s.after = nil after(s) end
    if session == s then run(s) end
end

-- While the rest is away nobody can click what he does not see. `row` = the one that stays, nil gives everything back.
local function shut(s, row)
    for _, p in ipairs(s.parts) do
        if valid(p.w) and p.mouse ~= HIDDEN then p.w:SetVisibility((row and p.id ~= row) and NO_MOUSE or p.mouse) end
    end
    s.list:SetScrollBarVisibility(row and HIDDEN or s.parts.bar)
end
local function away(s, row)
    if s.row ~= row then
        s.row = row
        shut(s, row)
    end
    run(s)
end
local function back()
    local s = session
    if not s or not s.row then return end
    stopHolding()
    s.row, s.held = nil, nil
    shut(s)
    run(s)
end
-- The row a slider or a setting belongs to: the child of the list, by address.
local function owner(s, widget)
    local id = widget:GetAddress()
    for _, p in ipairs(parts(s)) do
        if p.id == id then return id end
        local ok, slider = pcall(function() return p.w.Slider end)
        if ok and valid(slider) and slider:GetAddress() == id then return p.id end
    end
end

-- The world behind the window. The game has laid layers over it that hold it still, and the camera stands in a box far below the map, before the figure
-- of the hero and a blurred picture of the world. `EnableInventoryCamera(false)` of the box gives the camera, the colours, the fog and the water back.
-- The way INTO the box takes time: its flag says yes at once, the camera goes in when the picture is made, the water is switched off a frame later. So the
-- camera is asked and not the flag, and it is fetched when it was in the box at three looks in a row, then the way in is over.
-- 🔴 The layers go off and back with `false`. With `true` the old core gets a 4 into its stack of menus, and no menu opens any more, KUMM bug 289.
-- The camera is read as a property: while a window is open the first function called in a tick waits for the old core, 8 to 11 ms, a property costs 0.03.
local LOOKS = 3
local function box(w)
    local b = w and valid(w.player_render) and w.player_render.BoxBP
    return valid(b) and b or nil
end
local function blur(strength)
    local layer = under()
    if layer and valid(layer.Blur) then layer.Blur:SetBlurStrength(strength) end
end
local function band(s, density)
    local layer = under()
    local top = layer and valid(layer.Blur) and layer.Blur:GetChildAt(0):GetChildAt(0)
    if not valid(top) then return end
    s.top = s.top or top:GetRenderOpacity()
    top:SetRenderOpacity(density or s.top)
end
local function live(s)
    s.box = valid(s.box) and s.box or box(s.page)
    if not s.box or not valid(s.hands) then return end
    local target = s.hands.PlayerCameraManager.ViewTarget.Target
    s.inside = valid(target) and target:GetAddress() == s.box:GetAddress() and (s.inside or 0) + 1 or 0
    if s.inside >= LOOKS then
        s.inside, s.layers = 0, s.layers or {}
        s.box.bIsInventoryCameraActive = true -- without it the call below does nothing
        s.box:EnableInventoryCamera(false)
        blur(0)
        band(s, 0)
    end
    if not s.layers then return end
    local names = {}
    s.freeze.FreezeStack:ForEach(function(_, layer) names[#names + 1] = layer:get().Name:ToString() end)
    for _, name in ipairs(names) do
        s.freeze:UnFreeze(FName(name), false)
        s.layers[#s.layers + 1] = name
    end
end
-- On the way out a call that refuses is told and passed over. An error here would leave the session half closed, and the settings locked for good.
local function try(call, ...)
    local ok, err = pcall(call, ...)
    if not ok then Menu.log("way out: " .. tostring(err)) end
end
local function stand(s)
    for _, name in ipairs(s.layers or {}) do try(s.freeze.Freeze, s.freeze, FName(name), false) end
    s.frozen, s.layers = s.layers ~= nil, nil
    if s.top then try(band, s) end
end

-- The page is laid out as a menu as soon as it has gone and the world lives behind it.
local function arrive(s)
    if not s.gone or not s.layers then return end
    s.gone = false
    layout(s)
    s.parts = nil
    choose(s, find(s, function(row) return cvar(row) == GRASS end))
    turn(s, 1)
end
local function watch(s)
    s.watch = LoopInGameThreadWithDelay(100, function()
        if session ~= s then return CancelDelayedAction(s.watch) end
        local ok, err = pcall(function()
            if s.leaving then return end
            if not valid(s.menu) then return Menu.drop() end
            live(s)
            arrive(s)
        end)
        if not ok then
            Menu.log("world: " .. tostring(err))
            Menu.drop()
        end
    end)
end

-- The button. In the title menu there is no window of the player and no world.
function Menu.open(row)
    if session then return end
    local menu
    for _, m in ipairs(FindAllOf("WBP_Modern_SettingsMenu_C") or {}) do if valid(m) and m.IsInPlayerMenu and m:IsActivated() then menu = m end end
    local page = menu and window(menu)
    if not page then return end
    local panel = menu.PageSwitcher:GetSwitcher():GetActiveWidget()
    local s = {menu = menu, page = page, list = panel:GetScrollBox(), hands = FindFirstOf("VAltarPlayerController"),
        freeze = FindFirstOf("VFreezeInMenuSubsystem"), undo = {}, k = 1, goal = 1, at = 0, button = row, actions = {}}
    if not valid(s.freeze) or not valid(s.list) then return end
    for name, path in pairs(Menu.inputs) do s.actions[name] = StaticFindObject(path) end
    session = s
    -- The lock of the page: Escape and the keys of the tabs do nothing of their own now, the module hears them.
    s.lock = menu.bIsSettingsLocked
    menu.bIsSettingsLocked = true
    watch(s)
    turn(s, 0, function() s.gone = true arrive(s) end)
end
local function unlock(s) if valid(s.menu) then s.menu.bIsSettingsLocked = s.lock end end
-- Back to the page of graphics, as the game had it.
function Menu.close()
    local s = session
    if not s or s.leaving then return end
    s.leaving = true
    stopHolding()
    stand(s)
    turn(s, 0, function()
        undo(s)
        for _, p in ipairs(s.parts or {}) do if valid(p.w) and p.k ~= 1 then p.w:SetRenderOpacity(1) end end
        s.parts, s.row, s.held = nil, nil, nil
        if s.frozen and valid(s.box) then s.box:EnableInventoryCamera(true) end
        if valid(s.button) then
            choose(s, s.button)
            s.list:ScrollWidgetIntoView(s.button, false, 1, 0)
        end
        turn(s, 1, function()
            -- The same press of Escape may reach the page once more in this frame. Until the page has its lock back the menu counts as open: a press of
            -- the button in between would take our lock for the one of the page and leave it on for good.
            ExecuteInGameThreadAfterFrames(3, function()
                if session ~= s then return end
                session = nil
                unlock(s)
            end)
        end)
    end)
end
-- The window goes or something went wrong: everything gets its own look back at once.
function Menu.drop()
    local s = session
    if not s then return end
    session = nil
    stopHolding()
    if s.loop then CancelDelayedAction(s.loop) end
    CancelDelayedAction(s.watch)
    local ok, err = pcall(function()
        if s.parts and s.row then shut(s) end
        for _, p in ipairs(s.parts or {}) do if valid(p.w) and p.k ~= 1 then p.w:SetRenderOpacity(p.base) end end
        undo(s)
        whole(s, 1)
        unlock(s)
    end)
    if not ok then Menu.log("drop: " .. tostring(err)) end
    if valid(s.menu) and s.menu:IsActivated() and valid(s.page) and s.page:IsActivated() then
        stand(s)
        if valid(s.box) then s.box:EnableInventoryCamera(true) end
    else
        -- When the window itself closes, the game wants the world to run and its own camera, both are there already. Only the blur has to be its own again.
        ExecuteInGameThreadWithDelay(1000, function() if not session then blur(10) if s.top then band(s) end end end)
    end
end

local function open() return session and not session.leaving and session.k == 1 and session.goal == 1 and session or nil end
-- The mouse takes the handle or presses the track: the rest is away as long as the button is down.
function Menu.grab(slider)
    local s = open()
    local row = s and owner(s, slider)
    if not row then return end
    stopHolding()
    s.held = true
    away(s, row)
end
function Menu.release() back() end
-- The game lights the row the player works in. A preset and our own code change other rows too, those are not lit.
local function lit(row)
    local light = row.FocusBackground
    return valid(light) and light:GetVisibility() ~= COLLAPSED
end
-- One step by an arrow, a key, a typed number or a gamepad: away for the hold, every further step starts it anew.
function Menu.step(row)
    local s = open()
    if not s or s.held or not lit(row) then return end
    row = owner(s, row)
    if not row then return end
    away(s, row)
    holding = holding or MakeActionHandle()
    RetriggerableExecuteInGameThreadWithDelay(holding, Menu.hold, back)
end
-- Another row gets the light while the rest is away: the player wants to see it.
function Menu.focus(row)
    local s = open()
    if s and s.row and not s.held and owner(s, row) ~= s.row then back() end
end
-- Escape, or the button «Назад» of a gamepad: first the menu comes back, then it leads to the page. While the handle is held too: should the end of a pull ever be lost,
-- this is the way out.
function Menu.escape()
    local s = open()
    if not s then return end
    if s.row then back() else Menu.close() end
end
function Menu.active() return session ~= nil end

return Menu

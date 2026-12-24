-- The page of graphics over the living world. [NOT-TESTED in the game]
-- The page of the game stays what it is, nothing is built beside it. While a row is in use its neighbours fade, afterwards they come back.
-- Events of the game start and stop everything. A fade runs only while something fades. As long as the page is open, ten looks a second ask whether the
-- hero is safe and whether the world is free, `watch` below. With the page closed nothing of this file works.
local View = {
    fade = 0.3,      -- seconds of one fade
    hold = 3000,     -- milliseconds the menu stays away after the last step
    plate = 0.72,    -- how dense the dark plate behind a row is over the living world, 1 = as in the game
    shade = 0.3,     -- how much the menu darkens the world behind it, for the text that has no plate. It goes with the menu
    log = function(s) print("[KrinikOblivionGraphics] " .. s .. "\n") end,
}
local GRAPHICS = 3   -- the number of the page in the window of the player: saves, game, sound, graphics
local COLLAPSED, HIDDEN, NO_MOUSE = 1, 2, 3 -- ESlateVisibility: Collapsed, Hidden, HitTestInvisible

local session        -- the open view: menu, hands of the player, parts, row in use, loop. nil while the page is closed
local holding        -- the one delayed call that brings the menu back

local function valid(o) return o and o:IsValid() end
-- The window this page of settings stands in. Windows of earlier visits stay in memory for a while, without the box and the camera.
local function window(menu)
    if not valid(menu) then return end
    for _, w in ipairs(FindAllOf("WBP_ModernMenu_Player_C") or {}) do
        if valid(w) and valid(w.SettingsMenu) and w.SettingsMenu:GetAddress() == menu:GetAddress() then return w end
    end
end
local function stopHolding() if holding then CancelDelayedAction(holding) end end

-- The common layer below all windows: `Blur` with the dark band of the top in it, `WBP_BackgroundWidget`, an empty picture over the whole screen.
local function under()
    local ui = FindFirstOf("VAltarUISubsystem")
    local layout = valid(ui) and ui:GetPrimaryGameLayout()
    return valid(layout) and layout
end
local function scroll(settings)
    local panel = settings.PageSwitcher:GetSwitcher():GetActiveWidget()
    local list = valid(panel) and panel:GetScrollBox()
    return valid(list) and list
end

-- Everything that gives way: w = widget, id = address, base = its own opacity, mouse = its own visibility, k = how much of it shows, 0 to 1.
local function collect(settings)
    local found = {}
    local function add(w)
        if valid(w) then
            found[#found + 1] = {w = w, id = w:GetAddress(), base = w:GetRenderOpacity(), mouse = w:GetVisibility(), k = 1}
        end
    end
    local player = window(settings)
    if player then add(player.modern_header) add(player.modern_footer) end
    local layer = under()
    if layer then add(layer.Blur) add(layer.WBP_BackgroundWidget) end
    for _, name in ipairs({"Header", "PageIcon", "PageTitle", "SSDWarning", "DetailsSwitcher", "Footer", "Version"}) do add(settings[name]) end
    local list = scroll(settings)
    if list then
        for i = 0, list:GetChildrenCount() - 1 do add(list:GetChildAt(i)) end
        found.list, found.bar = list, list.ScrollBarVisibility
    end
    return found
end
-- At rest the page belongs to the game: it may lock a row or build the rows anew. So the parts are asked for each time something begins.
local function parts()
    if not session.parts or not (session.row or session.loop) then session.parts = collect(session.menu) end
    return session.parts
end

-- One picture of a fade. The time comes from the clock, so a long frame makes no longer fade. Soft at both ends, as in the mockup.
local function step()
    local s = session
    if not valid(s.menu) then return View.close() end
    local t = os.clock()
    local by = math.min(0.1, t - s.at) / View.fade
    s.at = t
    local moving = false
    for _, p in ipairs(s.parts) do
        local goal = (s.row and p.id ~= s.row) and 0 or 1
        if p.k ~= goal then
            p.k = goal < p.k and math.max(goal, p.k - by) or math.min(goal, p.k + by)
            if valid(p.w) then p.w:SetRenderOpacity(p.base * p.k * p.k * (3 - 2 * p.k)) end
            moving = moving or p.k ~= goal
        end
    end
    if not moving then
        CancelDelayedAction(s.loop)
        s.loop = nil
        -- As long as the mouse holds the handle, what has gone is not drawn any more, it keeps its place. `shut` gives it back before it fades in.
        -- After a step by a key it stays in the way of the arrows: they could not go to a hidden row.
        for _, p in ipairs(s.held and s.parts or {}) do
            if p.k == 0 and valid(p.w) and p.mouse ~= COLLAPSED then p.w:SetVisibility(HIDDEN) end
        end
    end
end
local function run()
    if session.loop then return end
    session.at = os.clock()
    session.loop = LoopInGameThreadAfterFrames(1, function()
        local ok, err = pcall(step)
        if not ok then
            View.log("fade: " .. tostring(err))
            View.close()
        end
    end)
end

-- While the menu is away nobody can click what he does not see, and the page is locked by the flag of the game itself: Escape and the keys of the
-- tabs do nothing then. `row` = the one that stays, nil gives everything back.
local function shut(s, row)
    for _, p in ipairs(s.parts) do
        if valid(p.w) and p.mouse ~= COLLAPSED and p.mouse ~= HIDDEN then p.w:SetVisibility((row and p.id ~= row) and NO_MOUSE or p.mouse) end
    end
    if valid(s.parts.list) then s.parts.list:SetScrollBarVisibility(row and HIDDEN or s.parts.bar) end
    if not valid(s.menu) then return end
    if row and s.lock == nil then s.lock = s.menu.bIsSettingsLocked end
    if s.lock ~= nil then s.menu.bIsSettingsLocked = row and true or s.lock end
    if not row then s.lock = nil end
end

local function away(row)
    if session.row ~= row then
        session.row = row
        shut(session, row)
    end
    run()
end
function View.back()
    if not session or not session.row then return end
    stopHolding()
    session.row, session.held = nil, nil
    shut(session)
    run()
end

-- The row a slider or a setting belongs to: the child of the list, by address.
local function owner(widget)
    local id = widget:GetAddress()
    for _, p in ipairs(parts()) do
        if p.id == id then return id end
        local ok, slider = pcall(function() return p.w.Slider end)
        if ok and valid(slider) and slider:GetAddress() == id then return p.id end
    end
end

-- The mouse takes the handle or presses the track: away as long as the button is down.
function View.grab(slider)
    if not session then return end
    local row = owner(slider)
    if not row then return end
    stopHolding()
    session.held = true
    away(row)
end
function View.release() View.back() end

-- The game lights the row the player works in. A preset and our own code change other rows too, those are not lit.
local function lit(row)
    local light = row.FocusBackground
    return valid(light) and light:GetVisibility() ~= COLLAPSED
end

-- One step by an arrow, a key, a typed number or a gamepad: away for the hold, every further step starts it anew.
function View.step(row)
    if not session or session.held or not lit(row) then return end
    row = owner(row)
    if not row then return end
    away(row)
    holding = holding or MakeActionHandle()
    RetriggerableExecuteInGameThreadWithDelay(holding, View.hold, View.back)
end

-- Another row gets the light while the menu is away: the player wants to see it.
function View.focus(row)
    if session and session.row and not session.held and owner(row) ~= session.row then View.back() end
end
-- Escape or the key of a tab while the menu is away: the lock has kept the page open, the menu comes back at once.
function View.key()
    if session and not session.held then View.back() end
end

-- The world behind the window. The game has laid layers over it that hold it still, and the camera stands in a box far below the map, before the figure
-- of the hero and a blurred picture of the world. `EnableInventoryCamera(false)` of the box gives the camera, the colours, the fog and the water back.
-- The way INTO the box takes time: its flag says yes at once, the camera goes in when the picture is made, the water is switched off a frame later. Who
-- calls the camera out in between gets the flag «no», and the rest of the way in happens all the same: one sees the world from below, without water.
-- So the camera is asked and not the flag, and it is fetched when it was in the box at three looks in a row, then the way in is over.
-- Seen in the game on 24 December 2026, KUMM testcases/TC_komp_transparent166.md, P1 to P6 and V17.
local LOOKS = 3
local function box(w)
    local b = w and valid(w.player_render) and w.player_render.BoxBP
    return valid(b) and b or nil
end
local function blur(strength)
    local layer = under()
    if layer and valid(layer.Blur) then layer.Blur:SetBlurStrength(strength) end
end
local function shade(density)
    local layer = under()
    local picture = layer and valid(layer.WBP_BackgroundWidget) and layer.WBP_BackgroundWidget.WidgetTree.RootWidget
    if valid(picture) then picture:SetColorAndOpacity({R = 0, G = 0, B = 0, A = density}) end
end
-- The plate is the first picture in every kind of row. A heading of a group has none.
local function plates(s, density)
    s.list = s.list or (valid(s.menu) and scroll(s.menu))
    local list = s.list
    if not valid(list) then return end
    for i = 0, list:GetChildrenCount() - 1 do
        local ok, plate = pcall(function() return list:GetChildAt(i).WidgetTree.RootWidget:GetChildAt(0):GetChildAt(0) end)
        if ok and valid(plate) and plate:GetFName():ToString() == "Background" then plate:SetRenderOpacity(density) end
    end
end
-- One look: is there anything of the game over the world? The layers come one by one, and a slow machine makes the picture late, so this is asked for as
-- long as the page is open.
local function live(s)
    s.box = valid(s.box) and s.box or box(window(s.menu))
    if not s.box or not valid(s.hands) then return end
    local target = s.hands:GetViewTarget()
    s.inside = valid(target) and target:GetAddress() == s.box:GetAddress() and (s.inside or 0) + 1 or 0
    if s.inside >= LOOKS then
        s.inside, s.layers = 0, s.layers or {}
        s.box.bIsInventoryCameraActive = true -- without it the call below does nothing
        s.box:EnableInventoryCamera(false)
        blur(0)
        shade(View.shade)
        plates(s, View.plate)
    end
    if not s.layers then return end -- the camera is still the one of the game, so the world stands as well
    local names = {}
    s.freeze.FreezeStack:ForEach(function(_, layer) names[#names + 1] = layer:get().Name:ToString() end)
    for _, name in ipairs(names) do
        s.freeze:UnFreeze(FName(name), false)
        s.layers[#s.layers + 1] = name
    end
end
-- Another page of the same window: the world stands behind it as the game had it. When the window itself closes, the game wants the world to run
-- and its own camera, both are there already. Only the strength of the blur has to be the one of the game again, after the window is gone.
local function still(s)
    if not s.layers then return end
    plates(s, 1)
    shade(0)
    local w = window(s.menu)
    if not w or not w:IsActivated() or w.IsPlayerMenuClosing then
        ExecuteInGameThreadWithDelay(1000, function() if not session then blur(10) end end)
        return
    end
    for _, name in ipairs(s.layers) do s.freeze:Freeze(FName(name), false) end
    if valid(s.box) then s.box:EnableInventoryCamera(true) end
end

-- The hero stands there and nobody steers him. So the page becomes the still one of the game as soon as somebody takes him for his target, or when he
-- loses health by anything else: poison, fire, no air. The set is kept by the old core, no event of the game comes with it, KUMM game map, «Who fights
-- the hero». A world that stands still changes neither number, so the page stays still until the next visit.
-- Both are properties of Unreal. GetIntModifiedActorValue asks the old core and waits for it, 12.7 ms on average and 47 at worst, run r9b.
local function danger(s)
    if not valid(s.hands) then return false end
    if #s.hands.HostileAIs > 0 then return true end
    if not valid(s.hud) then return false end
    local before = s.health
    s.health = s.hud.HealthBarValue -- the bar of the HUD, the share that is left
    return before ~= nil and s.health < before - 0.001
end

-- Ten looks a second while the page is open: at the hero, then at the world.
local function watch(s)
    s.watch = LoopInGameThreadWithDelay(100, function()
        if session ~= s then return CancelDelayedAction(s.watch) end
        local ok, err = pcall(function()
            if not valid(s.menu) or danger(s) then View.close() else live(s) end
        end)
        if not ok then
            View.log("world: " .. tostring(err))
            View.close()
        end
    end)
end

function View.open(menu)
    local s = {menu = menu, hands = FindFirstOf("VAltarPlayerController"), hud = FindFirstOf("VHUDMainViewModel"), freeze = FindFirstOf("VFreezeInMenuSubsystem")}
    if not valid(s.freeze) or danger(s) then return end
    session = s
    watch(s)
end

-- The page leaves: everything gets its own look back at once, whatever was going on.
function View.close()
    local s = session
    if not s then return end
    session = nil
    stopHolding()
    if s.loop then CancelDelayedAction(s.loop) end
    CancelDelayedAction(s.watch)
    local ok, err = pcall(still, s)
    if not ok then View.log("world: " .. tostring(err)) end
    if not s.parts then return end
    if s.row then shut(s) end
    for _, p in ipairs(s.parts) do
        if p.k ~= 1 and valid(p.w) then p.w:SetRenderOpacity(p.base) end
    end
end
function View.active() return session ~= nil end
-- The menu has given way, the page is locked: the keys of the game do nothing but bring it back.
function View.away() return session ~= nil and session.row ~= nil end

-- The page the player stands on. Only the window of the player has a world behind it, the title screen has none.
function View.page(menu, number)
    if number == GRAPHICS and menu.IsInPlayerMenu then
        if not session or session.menu:GetAddress() ~= menu:GetAddress() then
            View.close()
            View.open(menu)
        end
    else
        View.close()
    end
end

-- The page that stands on the screen. The model of the menu names the page of the last visit until the player chooses one, so the switcher is asked.
function View.look(menu)
    if session or not menu:IsActivated() then return end
    View.page(menu, menu.PageSwitcher:GetSwitcher():GetActiveWidgetIndex())
end

return View

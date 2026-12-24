-- The page of graphics over the living world. [NOT-TESTED in the game]
-- The page of the game stays what it is, nothing is built beside it. While a row is in use its neighbours fade, afterwards they come back.
-- Events of the game start and stop everything. A loop runs only while something fades, at rest nothing of this file works.
local View = {
    fade = 0.3,      -- seconds of one fade
    hold = 3000,     -- milliseconds the menu stays away after the last step
    log = function(s) print("[KrinikOblivionGraphics] " .. s .. "\n") end,
}
local GRAPHICS = 1   -- the number of the page in the settings of the game
local COLLAPSED, HIDDEN, NO_MOUSE = 1, 2, 3 -- ESlateVisibility: Collapsed, Hidden, HitTestInvisible

local session        -- the open view: menu, parts, row in use, loop. nil while the page is closed
local holding        -- the one delayed call that brings the menu back

local function valid(o) return o and o:IsValid() end
local function stopHolding() if holding then CancelDelayedAction(holding) end end

-- Everything that gives way: w = widget, id = address, base = its own opacity, mouse = its own visibility, k = how much of it shows, 0 to 1.
local function collect(settings)
    local found = {}
    local function add(w)
        if valid(w) then
            found[#found + 1] = {w = w, id = w:GetAddress(), base = w:GetRenderOpacity(), mouse = w:GetVisibility(), k = 1}
        end
    end
    local player = FindFirstOf("WBP_ModernMenu_Player_C")
    if valid(player) then add(player.modern_header) add(player.modern_footer) end
    for _, name in ipairs({"Header", "PageIcon", "PageTitle", "SSDWarning", "DetailsSwitcher", "Footer", "Version"}) do add(settings[name]) end
    local panel = settings.PageSwitcher:GetSwitcher():GetActiveWidget()
    local list = valid(panel) and panel:GetScrollBox()
    if valid(list) then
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

function View.open(menu) session = {menu = menu} end

-- The page leaves: everything gets its own look back at once, whatever was going on.
function View.close()
    local s = session
    if not s then return end
    session = nil
    stopHolding()
    if s.loop then CancelDelayedAction(s.loop) end
    if not s.parts then return end
    if s.row then shut(s) end
    for _, p in ipairs(s.parts) do
        if p.k ~= 1 and valid(p.w) then p.w:SetRenderOpacity(p.base) end
    end
end
function View.active() return session ~= nil end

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

return View

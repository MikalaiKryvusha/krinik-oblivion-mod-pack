-- KrinikOblivionDifficultySettings, the menu half: the slider shows -100 to 100 while the game keeps its own number from 0 to 5.
-- [NOT-TESTED in the game] No frame polling, no cached widgets. Everything runs when the row is built or moved.
--
-- The track works in numbers of its own, 1000 for -100 to 1200 for +100. The game sends the same call ApplyNewValue for a
-- moved slider and for Reset with the stock default 2, and only a number that cannot be a stored one tells them apart.
local slider = "WBP_Modern_Settings_Slider_C"
local asset = "/Game/UI/Modern/MenuLayer/Settings/SettingsWidgets/SliderWidget/WBP_Modern_Settings_Slider." .. slider
local setting = "Altar.GameDamageDealtDifficulty"
local low, high, step, middle = 1000, 1200, 5, 1100

-- Where the six steps of the game stand on the scale: Novice, Apprentice, Adept, Journeyman, Expert, Master. The same
-- numbers divided by 50 are `line` in difficulty.cpp. Between two steps both halves of the mod go in a straight line.
local places = {-100, -50, 0, 30, 50, 100}
local function shown(stored)
    if not (stored > 0) then return places[1] end
    if stored >= #places-1 then return places[#places] end
    local i = math.floor(stored)
    return places[i+1] + (places[i+2]-places[i+1])*(stored-i)
end
local function stored(place)
    for i = 1, #places-1 do
        if place <= places[i+1] then
            return math.max(0, i-1 + (place-places[i])/(places[i+1]-places[i]))
        end
    end
    return #places-1
end
local function track(n) return middle+shown(n) end
local function snapped(x)
    return math.max(low, math.min(high, math.floor((x-low)/step+0.5)*step+low))
end

local function ours(s)
    return s and s:IsValid() and s:GetClass():GetFName():ToString() == slider and s.SettingData.CVAR:ToString() == setting
end
local function current()
    return StaticFindObject("/Script/Engine.Default__KismetSystemLibrary"):GetConsoleVariableFloatValue(setting)
end
local function label(s)
    local box = s.EditableText
    if not box or not box:IsValid() then return end
    local place = math.floor(shown(current())+0.5)
    local value = FText(place > 0 and "+"..place or tostring(place))
    box.LastText = value
    box:GetEditableText():SetText(value)
end

-- Before the native handler draws the handle and sends the value on.
local function moved(s, v)
    if ours(s) then v:set(snapped(v:get())) end
end
local function settled(s)
    if not ours(s) then return end
    s:SetValue(track(current()))
    label(s)
end
-- The first build of the row brings the stored number, a later one can bring the track's own.
local function built(s, lo, hi, by, start)
    if not ours(s) then return end
    lo:set(low)
    hi:set(high)
    by:set(step)
    local n = start:get()
    start:set(n >= low and snapped(n) or track(n))
end
-- What the game applies and saves. It keeps four digits, that is less than 0.01 of a place on the scale.
local function applied(w, v)
    if w:GetClass():GetFName():ToString() ~= "WBP_Modern_Settings_SliderWidget_C" or not ours(w.Slider) then return end
    local n = v:get()
    if n >= low then v:set(stored(snapped(n)-middle)) end
end
local function drawn(s)
    if ours(s) then label(s) end
end

if KrinikDifficultyTest then return {shown=shown, stored=stored, track=track, snapped=snapped, moved=moved, built=built, applied=applied} end

local calls, total, worst, last = 0, 0, 0, os.clock()
local function guarded(fn)
    return function(ctx, ...)
        local start = os.clock()
        local ok, err = pcall(fn, ctx:get(), ...)
        local spent = os.clock()-start
        calls, total, worst = calls+1, total+spent, math.max(worst, spent)
        if start-last >= 60 then
            print(("[KrinikOblivionDifficultySettings] callbacks=%d total=%.3fms worst=%.3fms\n"):format(calls, total*1000, worst*1000))
            calls, total, worst, last = 0, 0, 0, start
        end
        if not ok then print("[KrinikOblivionDifficultySettings] "..tostring(err).."\n") end
    end
end
RegisterHook("/Script/Altar.VAltarNavigableSlider:HandleOnValueChanged", guarded(moved), guarded(settled))
RegisterHook("/Script/Altar.VModernSettingWidget:ApplyNewValue", guarded(applied))
RegisterHook("/Script/Altar.VAltarNavigableSlider:InitializeSlider", guarded(built))

-- The blueprint of the row is loaded with the page, later than this script, and again after it was unloaded.
local installed, queued = {}, false
local function bind()
    for _, suffix in ipairs({":SyncEditableText", ":SetSliderProperties"}) do
        local fn = StaticFindObject(asset..suffix)
        if fn and fn:IsValid() and installed[suffix] ~= fn:GetAddress() then
            RegisterHook(asset..suffix, guarded(drawn))
            installed[suffix] = fn:GetAddress()
        end
    end
end
NotifyOnNewObject(asset, function()
    if queued then return end
    queued = true
    ExecuteInGameThreadAfterFrames(2, function()
        queued = false
        bind()
        -- The first row can be built before its functions are hooked.
        for _, row in ipairs(FindAllOf("WBP_Modern_Settings_SliderWidget_C") or {}) do
            local ok, err = pcall(function() if row:IsValid() and ours(row.Slider) then settled(row.Slider) end end)
            if not ok then print("[KrinikOblivionDifficultySettings] "..tostring(err).."\n") end
        end
    end)
end)
ExecuteInGameThread(bind)

-- Native controls for KrinikOblivionGraphics. No frame polling or cached widgets.
local slider = "WBP_Modern_Settings_Slider_C"
local asset = "/Game/UI/Modern/MenuLayer/Settings/SettingsWidgets/SliderWidget/WBP_Modern_Settings_Slider." .. slider
local limit = "Altar.GraphicsOptions.FrameRateLimit"
local minCap = 30
local view = require("view")
local nanite = "r.Nanite.MaxPixelsPerEdge"
local lights = "r.LightMaxDrawDistanceScale"
local settings = {
    ["grass.DensityScale"]=true, ["foliage.DensityScale"]=true,
    ["grass.CullDistanceScale"]=true, ["r.ViewDistanceScale"]=true,
    ["r.LightMaxDrawDistanceScale"]=true, ["r.Nanite.MaxPixelsPerEdge"]=true,
    ["r.Shadow.DistanceScale"]=true, ["r.Shadow.Virtual.SMRT.RayCountDirectional"]=true,
    ["r.SkylightIntensityMultiplier"]=true, ["r.Color.Mid"]=true,
    ["r.EyeAdaptation.LensAttenuation"]=true,
    [limit]=true,
}
local function spec(s)
    if not s or not s:IsValid() or s:GetClass():GetFName():ToString() ~= slider then return end
    local name=s.SettingData.CVAR:ToString()
    if not settings[name] then return end
    local range=s.SettingData.ScrollbarValueProperties
    if range.StepSize<=0 or range.MinValue>=range.MaxValue then return end
    return range,name
end
local function snap(s, v)
    local bounds,name=spec(s)
    if not bounds then return end
    local n=v:get()
    local lo,hi,step=bounds.MinValue,bounds.MaxValue,bounds.StepSize
    local x=math.floor((n-lo)/step+0.5)*step+lo
    x=math.floor(x*100+0.5)/100
    -- The native handler draws the handle from this input, before dispatch.
    if name==limit then
        v:set(math.min(hi+step,math.max(minCap,x)))
        return
    end
    -- The game truncates to MaximumFractionalDigits after conversion to a
    -- float. Keep 1.05f from becoming 1.04 without crossing a decimal step.
    -- Clamp before correcting decimal precision so an overshoot at the
    -- bottom endpoint cannot send 0.649999976 as 0.64.
    x=math.max(lo,x)
    if step < 1 and x < hi then x=x+0.00001 end
    v:set(math.min(hi,math.max(lo,x)))
end
local function position(bounds,n)
    if n==0 then return bounds.MaxValue+bounds.StepSize end
    -- Do not silently rewrite an old positive cap when opening the menu.
    return math.max(minCap,math.min(n,bounds.MaxValue))
end
-- Initialize once. Reinitializing from the widget's display value during
-- the deferred layout pass would turn the final stop into a legacy cap.
local function initCap(s,lo,hi,step,start)
    local bounds,name=spec(s)
    if name~=limit then return end
    lo:set(minCap)
    hi:set(bounds.MaxValue+bounds.StepSize)
    start:set(position(bounds,start:get()))
end
local function applyCap(w,v)
    if w:GetClass():GetFName():ToString()~="WBP_Modern_Settings_SliderWidget_C" then return end
    local bounds,name=spec(w.Slider)
    if name==limit and v:get()==bounds.MaxValue+bounds.StepSize then v:set(0) end
end
-- The English menu font has no infinity sign. It comes from Roboto, the font of the engine that is always loaded, in
-- both languages alike. The digits in the same box keep the menu font. Only the drawing is scaled, the row and the
-- track keep their size.
local sign = {font="/Engine/EngineFonts/Roboto.Roboto", face="Bold", scale=1.2}
local digits = {font="/Game/UI/CommonStyle/Fonts/Font_Robinson_Localized.Font_Robinson_Localized", face="Medium", scale=1.0}
local function dress(box, look)
    if not box or not box:IsValid() then return end
    local font=box.WidgetStyle.Font
    if font.TypefaceFontName:ToString()==look.face then return end
    local object=StaticFindObject(look.font)
    if not object or not object:IsValid() then return end
    font.FontObject=object
    font.TypefaceFontName=FName(look.face)
    box:SetFont(font)
    box:SetRenderScale({X=look.scale,Y=look.scale})
end
local function label(s, n, name)
    if s.EditableText and s.EditableText:IsValid() then
        if name==limit then dress(s.EditableText:GetEditableText(),n==0 and sign or digits) end
        if name==limit and n==0 then
            local value=FText("∞")
            s.EditableText.LastText=value
            s.EditableText:GetEditableText():SetText(value)
            return
        end
        -- The stock text box truncates decimal precision. Correct only its
        -- display copy of e.g. 0.65f, which converts to 0.649999976.
        s.EditableText:UpdateTextNumber(n+0.00001)
    end
end
-- The grass is sown anew at every change of its density or its distance: one frame of a quarter to three quarters of a second, and 0.4 GB until the engine tidies up.
-- Measured in the game on 24 December 2026, KUMM testcases/TC_komp_transparent166.md, V18. So while the hand moves only the row shows the new number,
-- and the world gets it when the hand has rested for a moment or lets go.
local sown={["grass.DensityScale"]=true,["grass.CullDistanceScale"]=true}
local REST=200          -- milliseconds
local waiting           -- the number the world does not have yet: row, slider, value, name
local resting           -- the one delayed call that hands it on
local passing=false     -- our own call is under way, the game takes its number as it is
local function wanted(s) return waiting and waiting.slider:GetAddress()==s:GetAddress() and waiting.value or nil end
-- The game's own call, so that the number, the engine and the saved setting stay equal.
local function hand(row,s,x,name)
    passing=true
    local ok,err=pcall(row.ApplyNewValue,row,x,false,false)
    passing=false
    if not ok then error(err) end
    s:SetValue(x)
    label(s,x,name)
end
local function sow()
    local w=waiting
    waiting=nil
    if not w or not w.row:IsValid() then return end
    local parent=w.row:GetParent()
    if parent and parent:IsValid() then hand(w.row,w.slider,w.value,w.name) end
end
local function rested()
    local ok,err=pcall(sow)
    if not ok then print("[KrinikOblivionGraphics] "..tostring(err).."\n") end
end
-- A row that already holds the number leaves the engine alone, so the call of the game goes on with the number the row has.
-- A row of an earlier visit has no parent and hands on the zero of its lost record, the lower end of the track. It gets the number of the engine.
local function keep(w,v)
    if w:GetClass():GetFName():ToString()~="WBP_Modern_Settings_SliderWidget_C" then return end
    local bounds,name=spec(w.Slider)
    if not bounds then return end
    local parent=w:GetParent()
    if not parent or not parent:IsValid() then
        if name~=limit then v:set(StaticFindObject("/Script/Engine.Default__KismetSystemLibrary"):GetConsoleVariableFloatValue(name)) end
        return
    end
    if not sown[name] then return end
    local now,n=w:GetCurrentWidgetValue(),v:get()
    if waiting and not wanted(w.Slider) then sow() end
    if waiting and math.abs(waiting.value-n)<0.001 then v:set(now) return end
    waiting=nil
    if math.abs(now-n)<0.001 then return end
    waiting={row=w,slider=w.Slider,value=n,name=name}
    v:set(now)
    resting=resting or MakeActionHandle()
    RetriggerableExecuteInGameThreadWithDelay(resting,REST,rested)
end
-- The game has drawn the number of the row, the hand wants to see its own.
local function show(w)
    if passing or not waiting or w:GetAddress()~=waiting.row:GetAddress() then return end
    waiting.slider:SetValue(waiting.value)
    label(waiting.slider,waiting.value,waiting.name)
end
local function sync(s)
    local bounds, name=spec(s)
    if not bounds then return end
    local kept=wanted(s)
    if kept then
        s:SetValue(kept)
        label(s,kept,name)
        return
    end
    local k=StaticFindObject("/Script/Engine.Default__KismetSystemLibrary")
    local n=k:GetConsoleVariableFloatValue(name)
    if n < bounds.MinValue-0.001 or n > bounds.MaxValue+0.001 then return end
    s:SetValue(name==limit and position(bounds,n) or n)
    label(s,n,name)
end
-- The game leaves the engine alone when the row already holds the number, so the variable is set directly.
local function force(k, s, name, n)
    k:ExecuteConsoleCommand(s,name.." "..string.format("%.2f",n),nil,true)
end
-- The rows on the page. Pages of earlier visits stay in memory for a while without a parent. They still answer to a
-- changed variable, with the zero of their lost row, so nothing here may touch them.
local function rows()
    local list={}
    for _,row in ipairs(FindAllOf("WBP_Modern_Settings_SliderWidget_C") or {}) do
        local parent=row:IsValid() and row:GetParent()
        if parent and parent:IsValid() then list[#list+1]=row end
    end
    return list
end
-- A quality level sets several variables of its group in the engine and tells only its own row. The sliders of those
-- variables take the new value through the game's own call, so the number, the engine and the saved setting stay equal.
-- The last choice of the player wins. A level outside a track (shrubs 0, Nanite 2) moves the slider to the nearest end.
-- The distance of lights belongs to the pack: the slider keeps its value and puts it back into the engine. The same
-- holds for all sliders when no other level was chosen, as after Reset, which applies the old level once more.
local function follow(chosen)
    local k=StaticFindObject("/Script/Engine.Default__KismetSystemLibrary")
    for _,row in ipairs(rows()) do
        local s=row.Slider
        local bounds,name=spec(s)
        if bounds and name~=limit then
            local shown,n=s.SettingData.Value,k:GetConsoleVariableFloatValue(name)
            local x=chosen and name~=lights and math.max(bounds.MinValue,math.min(n,bounds.MaxValue)) or shown
            if math.abs(x-shown)>0.001 then
                hand(row,s,x,name)
            elseif math.abs(x-n)>0.001 then
                force(k,s,name,x)
            end
        end
    end
end
-- One pass, two frames later, serves all groups that a preset changes. nil: no pass is waiting.
local pending
local function followSoon(other)
    if pending~=nil then pending=pending or other return end
    pending=other
    ExecuteInGameThreadAfterFrames(2,function()
        local chosen=pending
        pending=nil
        local ok,err=pcall(follow,chosen)
        if not ok then print("[KrinikOblivionGraphics] "..tostring(err).."\n") end
    end)
end
local function levelChanged(w,v)
    local class=w:GetClass():GetFName():ToString()
    if class~="WBP_Modern_Settings_StepsWidget_C" and class~="WBP_Modern_Settings_PresetsWidget_C" then return end
    followSoon(math.abs(w:GetCurrentWidgetValue()-v:get())>=0.5)
end
-- Reset puts the number of the row back and can leave the engine at the one the hand has chosen, seen in run r9b with pack 0.4.5 as well. So the engine
-- takes the numbers of the rows afterwards. A number that still waits for the hand is dropped, and the row shows its own again.
-- While the menu is away the page is locked and the game resets nothing: the number of the hand is a step like any other.
local function reset()
    if view.away() then return sow() end
    local w=waiting
    waiting=nil
    if w and w.row:IsValid() then
        local x=w.row:GetCurrentWidgetValue()
        w.slider:SetValue(x)
        label(w.slider,x,w.name)
    end
    followSoon(false)
end
local function syncLabel(s)
    local bounds,name=spec(s)
    if not name then return end
    local n=wanted(s) or s.SettingData.Value
    if name==limit and n==bounds.MaxValue+bounds.StepSize then n=0 end
    label(s,n,name)
end
local function layout(s)
    local bounds, name=spec(s)
    if not bounds then return end
    if name==limit then
        local k=StaticFindObject("/Script/Engine.Default__KismetSystemLibrary")
        label(s,k:GetConsoleVariableFloatValue(name),name)
        return
    end
    -- The stock spacer is 57 Slate units wide. A two-decimal label exceeds
    -- that width, so the adjacent track resizes during mouse capture.
    local text=s.EditableText
    if text and text:IsValid() then
        local parent=text:GetParent()
        local spacer=parent and parent:IsValid() and parent:GetChildAt(0)
        if spacer and spacer:IsValid() and spacer:GetFName():ToString()=="SizeSpacer" then
            spacer:SetSize({X=84,Y=1})
            text.Slot:SetHorizontalAlignment(0)
        end
    end
    if name==nanite and s.Slider and s.Slider:IsValid() then
        -- Separate native layers draw the thumb and receive input.
        local handle=s.Handle:GetParent()
        if handle and handle:IsValid() and handle:GetFName():ToString()=="HandlePanel" then
            for _,part in ipairs({s.Slider,handle}) do
                part:SetRenderTransformPivot({X=0.5,Y=0.5})
                part:SetRenderScale({X=-1.0,Y=1.0})
            end
            s.Slider:SetStepSize(-bounds.StepSize)
            s.SliderStepSize=-bounds.StepSize
        end
    end
    if name==lights then
        local k=StaticFindObject("/Script/Engine.Default__KismetSystemLibrary")
        local n=s.SettingData.Value
        if n>=bounds.MinValue and n<=bounds.MaxValue and math.abs(k:GetConsoleVariableFloatValue(name)-n)>0.001 then
            force(k,s,name,n)
        end
    end
    label(s, s.SettingData.Value,name)
end

local calls,total,worst,last=0,0,0,os.clock()
local function guarded(fn)
    return function(ctx, ...)
        local start=os.clock()
        local ok, err=pcall(fn,ctx:get(),...)
        local elapsed=os.clock()-start
        calls,total,worst=calls+1,total+elapsed,math.max(worst,elapsed)
        if start-last>=60 then
            print(("[KrinikOblivionGraphics] callbacks=%d total=%.3fms worst=%.3fms\n"):format(calls,total*1000,worst*1000))
            calls,total,worst,last=0,0,0,start
        end
        if not ok then print("[KrinikOblivionGraphics] "..tostring(err).."\n") end
    end
end

-- The native mouse path ignores the step when dragging. Quantize at the
-- existing input event and let the game apply and save the value itself.
RegisterHook("/Script/Altar.VAltarNavigableSlider:HandleOnValueChanged",guarded(snap),guarded(sync))
RegisterHook("/Script/Altar.VModernSettingWidget:ApplyNewValue",guarded(function(w,v)
    if passing then return end
    applyCap(w,v)
    levelChanged(w,v)
    keep(w,v)
    view.step(w)
end),guarded(show))
RegisterHook("/Script/Altar.VAltarNavigableSlider:InitializeSlider",guarded(initCap))

-- The settings table of the game knows one default per slider, the number of the High level. A player who comes from a
-- pack without the sliders would get it on every quality level. So once, at the start, the sliders that still hold their
-- default take the number of the player's own level. Numbers of game 1.512, lowest level first, measured in the game.
-- Shrubs 0 and Nanite 2 of the Low level lie outside the tracks, the nearest end stands for them as in follow().
local levels = {
    ["grass.DensityScale"]={"FoliageQuality","0.40","0.40","0.80","1.00"},
    ["foliage.DensityScale"]={"FoliageQuality","0.10","0.40","0.80","1.00"},
    ["grass.CullDistanceScale"]={"ViewDistanceQuality","0.80","0.80","1.00","1.00"},
    ["r.ViewDistanceScale"]={"ViewDistanceQuality","0.20","0.50","0.80","1.00"},
    ["r.Nanite.MaxPixelsPerEdge"]={"EffectsQuality","1.50","1.50","1.50","1.00"},
    ["r.Shadow.DistanceScale"]={"ShadowQuality","0.60","0.70","0.85","1.00"},
    ["r.Shadow.Virtual.SMRT.RayCountDirectional"]={"ShadowQuality","4","4","4","16"},
}
-- The mark lies among the saved settings and goes to the disk with them. Until then the next start repeats the step.
local mark = "KrinikOblivionGraphics.Levels"
local adopted = false
local function adoptLevels()
    if adopted then return end
    local s=FindFirstOf("AltarGameUserSetting")
    if not s or not s:IsValid() then return end
    local saved,default=s.SavedSettings,s.DefaultSavedSettings
    local function read(map,key) return map:Contains(key) and map:Find(key):get():ToString() or nil end
    if read(saved,mark) then adopted=true return end
    local changes={}
    for name,row in pairs(levels) do
        local level,now=read(saved,"Altar.GraphicsOptions."..row[1]),read(saved,name)
        -- Not known yet, as on the very first start of the game. A later call decides.
        if not level or not now then return end
        local wanted=row[(tonumber(level) or 9)+2]
        if wanted and wanted~=now and now==read(default,name) then changes[#changes+1]=name.." "..wanted end
    end
    for _,command in ipairs(changes) do s:AddOrUpdateSettingsToSave({ConsoleCommand=command}) end
    s:AddOrUpdateSettingsToSave({ConsoleCommand=mark.." 1"})
    if #changes>0 then s:ApplyAltarCVARSettings(false) end
    adopted=true
    print("[KrinikOblivionGraphics] sliders set from the quality levels: "..#changes.."\n")
end
local function adopt()
    local ok,err=pcall(adoptLevels)
    if not ok then print("[KrinikOblivionGraphics] "..tostring(err).."\n") end
end

-- The transparent view: the handle is taken and let go, another row gets the light, a key of the window, the page changes or closes.
local page = "/Game/UI/Modern/MenuLayer/Settings/WBP_Modern_SettingsMenu.WBP_Modern_SettingsMenu_C"
local kinds = "/Game/UI/Modern/MenuLayer/Settings/SettingsWidgets/"
local captured = ":BndEvt__WBP_Modern_%s_Slider_K2Node_ComponentBoundEvent_%s__DelegateSignature"
local events = {
    [asset..":SyncEditableText"]=syncLabel,
    [asset..":SetSliderProperties"]=layout,
    [asset..captured:format("Settings_Slider","3_OnMouseCaptureBeginEvent")]=view.grab,
    [asset..captured:format("HorizontalSlider","1_OnMouseCaptureEndEvent")]=function() sow() view.release() end,
    [page..":NavigateToPage"]=function(menu,number) sow() view.page(menu,number:get()) end,
    [page..":BP_OnDeactivated"]=function() waiting=nil view.close() end,
}
local window = "/Game/UI/Legacy/GameMenuLayer/WBP_ModernMenu_Player.WBP_ModernMenu_Player_C:InpActEvt_IA_UI_Specific_"
local pressed = "_K2Node_EnhancedInputActionEvent_"
for _,key in ipairs({"Common_NextMenu"..pressed.."1","Common_PreviousMenu"..pressed.."0","PlayerMenu_CloseMenu"..pressed.."2"}) do
    events[window..key]=view.key
end
for _,key in ipairs({"Common_NextTab"..pressed.."0","Common_PreviousTab"..pressed.."1","SettingMenu_Apply"..pressed.."6"}) do
    events[page..":InpActEvt_IA_UI_Specific_"..key]=function() sow() view.key() end
end
for _,key in ipairs({"SettingMenu_Reset"..pressed.."7","SettingMenu_ResetAll"..pressed.."2","SettingMenu_ResetAll"..pressed.."3",
    "SettingMenu_ResetAll"..pressed.."4"}) do
    events[page..":InpActEvt_IA_UI_Specific_"..key]=function() reset() view.key() end
end
for _,kind in ipairs({"Slider","Steps","Presets"}) do
    local folder=kind=="Presets" and "PresetWidget" or kind.."Widget"
    local name="WBP_Modern_Settings_"..kind.."Widget"
    events[kinds..folder.."/"..name.."."..name.."_C:OnFocus"]=view.focus
end
-- The hooks come with the first page of a start, after its events. So the page that is open now is asked once.
local function openPage()
    for _,menu in ipairs(FindAllOf("WBP_Modern_SettingsMenu_C") or {}) do
        if menu:IsValid() then view.look(menu) end
    end
end

local installed={}
local function bind()
    for name,callback in pairs(events) do
        local fn=StaticFindObject(name)
        if fn and fn:IsValid() and installed[name]~=fn:GetAddress() then
            RegisterHook(name,guarded(callback))
            installed[name]=fn:GetAddress()
        end
    end
end
local queued=false
local function queue()
    if queued then return end
    queued=true
    ExecuteInGameThreadAfterFrames(2,function()
        queued=false
        bind()
        -- The first construction can precede Blueprint hook registration.
        for _,row in ipairs(rows()) do
            local ok,err=pcall(layout,row.Slider)
            if not ok then print("[KrinikOblivionGraphics] "..tostring(err).."\n") end
        end
        local ok,err=pcall(openPage)
        if not ok then print("[KrinikOblivionGraphics] "..tostring(err).."\n") end
    end)
end
NotifyOnNewObject(asset,queue)
ExecuteInGameThread(function() adopt() bind() end)
-- For a player who starts the game for the first time: the levels are known at the latest in the world.
RegisterHook("/Script/Altar.VLevelChangeData:OnFadeToGameBeginEventReceived",adopt)

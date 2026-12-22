-- Native controls for KrinikOblivionGraphics. No frame polling or cached widgets.
local slider = "WBP_Modern_Settings_Slider_C"
local asset = "/Game/UI/Modern/MenuLayer/Settings/SettingsWidgets/SliderWidget/WBP_Modern_Settings_Slider." .. slider
local limit = "Altar.GraphicsOptions.FrameRateLimit"
local minCap = 30
local nanite = "r.Nanite.MaxPixelsPerEdge"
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
-- The sign for "no limit" is twice as big as the digits, which share the box. Only the drawing is scaled, so the row
-- and the track keep their size. It grows from the edge the text is aligned to: 0 left, 1 centre, 2 right.
local function enlarge(box, on)
    if not box or not box:IsValid() then return end
    box:SetRenderTransformPivot({X=({[0]=0.0,[2]=1.0})[box.Justification] or 0.5,Y=0.5})
    box:SetRenderScale(on and {X=2.0,Y=2.0} or {X=1.0,Y=1.0})
end
local function label(s, n, name)
    if s.EditableText and s.EditableText:IsValid() then
        if name==limit then enlarge(s.EditableText:GetEditableText(),n==0) end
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
local function sync(s)
    local bounds, name=spec(s)
    if not bounds then return end
    local k=StaticFindObject("/Script/Engine.Default__KismetSystemLibrary")
    local n=k:GetConsoleVariableFloatValue(name)
    if n < bounds.MinValue-0.001 or n > bounds.MaxValue+0.001 then return end
    s:SetValue(name==limit and position(bounds,n) or n)
    label(s,n,name)
end
local function syncLabel(s)
    local bounds,name=spec(s)
    if not name then return end
    local n=s.SettingData.Value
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
    if name=="r.LightMaxDrawDistanceScale" then
        local k=StaticFindObject("/Script/Engine.Default__KismetSystemLibrary")
        local n=s.SettingData.Value
        if n>=bounds.MinValue and n<=bounds.MaxValue and math.abs(k:GetConsoleVariableFloatValue(name)-n)>0.001 then
            k:ExecuteConsoleCommand(s,name.." "..string.format("%.1f",n),nil,true)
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
RegisterHook("/Script/Altar.VModernSettingWidget:ApplyNewValue",guarded(applyCap))
RegisterHook("/Script/Altar.VAltarNavigableSlider:InitializeSlider",guarded(initCap))

local installed={}
local function bind()
    for suffix,callback in pairs({[":SyncEditableText"]=syncLabel,[":SetSliderProperties"]=layout}) do
        local name=asset..suffix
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
        for _,s in ipairs(FindAllOf(slider) or {}) do
            local ok,err=pcall(layout,s)
            if not ok then print("[KrinikOblivionGraphics] "..tostring(err).."\n") end
        end
    end)
end
NotifyOnNewObject(asset,queue)
ExecuteInGameThread(bind)

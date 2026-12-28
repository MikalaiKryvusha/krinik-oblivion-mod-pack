-- Native controls for KrinikOblivionGraphics. No frame polling or cached widgets.
local slider = "WBP_Modern_Settings_Slider_C"
local asset = "/Game/UI/Modern/MenuLayer/Settings/SettingsWidgets/SliderWidget/WBP_Modern_Settings_Slider." .. slider
local limit = "Altar.GraphicsOptions.FrameRateLimit"
local minCap = 30
local menu = require("menu")
local plants = require("plants")
local actions = "/Game/Dev/Input/UserInterface/InputActions/"
menu.inputs = {
    Generic_Back=actions.."Generic/IA_UI_Generic_Back.IA_UI_Generic_Back",
    SettingMenu_Reset=actions.."Specific/SettingMenu/IA_UI_Specific_SettingMenu_Reset.IA_UI_Specific_SettingMenu_Reset",
}
local nanite = "r.Nanite.MaxPixelsPerEdge"
local lights = "r.LightMaxDrawDistanceScale"
local water = require("WaterRays")
-- The distance of the fog is no number of the engine, the script of Dynamic Fog Control reads it from a shared variable.
local fog = "KrinikOblivionGraphics.FogDistance"
-- Two more names of our own. foliage.CullDistanceScale is asked while plants are loaded and belongs to a quality level, with plants.lua it would count twice. The bias
-- of the textures is negative and has two owners, see `sharpen`.
local shrubs = "KrinikOblivionGraphics.ShrubDistance"
local textures = "KrinikOblivionGraphics.TextureSharpness"
-- A smaller number means finer work here, so these tracks run from right to left.
local mirrored = {[nanite]=true, ["r.VolumetricFog.GridPixelSize"]=true}
-- Every slider of ours, those too whose row still waits in WAITING of graphics_sliders.py: a name without a row costs nothing.
local settings = {
    ["grass.DensityScale"]=true, ["foliage.DensityScale"]=true,
    ["grass.CullDistanceScale"]=true, ["r.ViewDistanceScale"]=true,
    ["r.LightMaxDrawDistanceScale"]=true, ["r.Nanite.MaxPixelsPerEdge"]=true,
    ["r.Shadow.DistanceScale"]=true, ["r.Shadow.Virtual.SMRT.RayCountDirectional"]=true,
    ["r.SkylightIntensityMultiplier"]=true, ["r.Color.Mid"]=true,
    ["r.EyeAdaptation.LensAttenuation"]=true,
    ["r.Shadow.Virtual.SMRT.RayCountLocal"]=true, ["r.VolumetricCloud.ViewRaySampleMaxCount"]=true, ["r.MotionBlur.Scale"]=true, [fog]=true,
    [shrubs]=true, [textures]=true, ["fx.Niagara.QualityLevel"]=true, ["r.VolumetricFog.GridPixelSize"]=true,
    [limit]=true,
}
-- How sharp the textures are, 0 to 2. The engine adds r.ViewTextureMipBias.Offset to the bias of the scaled picture and holds the sum above .Min, less is sharper. It asks both in
-- every frame while the picture is scaled in time. FSR3 has numbers of its own: it writes them once, in the frame it goes on, and when it goes off it writes back what
-- stood there before, OblivionRemastered researches/132_instances.md. So `again` asks this hand once more behind every such moment, and it writes only what differs.
-- On 1 nothing is written until the slider has been moved: the picture is the one without us, also for a player with a number of his own in Engine.ini.
-- [NOT-TESTED in the game, model KUMM testcases/tools/komp_hands182.lua]
local SHARPER = 1.3     -- what one whole number of the slider moves the bias: 1.0 at 0, -0.3 at 1, -1.6 at 2
local sharpened = false
local function sharpen(n)
    if n==1 and not sharpened then return end
    local player=FindFirstOf("PlayerController")
    if not player or not player:IsValid() then return end     -- a command needs one. At the start there is none, the entry into the world asks again
    local k=StaticFindObject("/Script/Engine.Default__KismetSystemLibrary")
    local fsr=k:GetConsoleVariableFloatValue("r.FidelityFX.FSR3.Enabled")>0 and k:GetConsoleVariableFloatValue("r.FidelityFX.FSR3.AdjustMipBias")>0
    local more=SHARPER*(1-n)
    -- The floor goes down with the sharp half of the track, else a picture scaled from half its size would not get sharper any more.
    for name,x in pairs({["r.ViewTextureMipBias.Offset"]=(fsr and -1 or -0.3)+more,["r.ViewTextureMipBias.Min"]=(fsr and -2.585 or -2)+math.min(0,more)}) do
        if math.abs(k:GetConsoleVariableFloatValue(name)-x)>0.002 then k:ExecuteConsoleCommand(player,name.." "..string.format("%.3f",x),nil,true) end
    end
    sharpened=true
end
-- Numbers no engine knows. The game keeps them with the saved settings like all others, and a hand of ours makes each of them true: at the start, when the player
-- moves the slider and when the game takes the number back. A new one needs its line here and nothing else. 1 is the world without us.
local hands = {
    [fog]=function(n) ModRef:SetSharedVariable(fog,n) end,
    [shrubs]=plants.set,
    [textures]=sharpen,
}
local held = {}
local function act(name,n)
    held[name]=n
    hands[name](n)
end
-- The scaling of the picture may have changed, or a world was entered: FSR3 may have written over the numbers of the textures.
local function again()
    if not held[textures] then return end
    local ok,err=pcall(sharpen,held[textures])
    if not ok then print("[KrinikOblivionGraphics] "..tostring(err).."\n") end
end
local function engine(k,name)
    if hands[name] then return held[name] or 1 end
    return k:GetConsoleVariableFloatValue(name)
end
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
-- Measured in the game on 24 December 2026, KUMM testcases/TC_komp_transparent166.md, V18. So in the transparent menu only the row shows the new number
-- while the hand moves, and the world gets it when the hand has rested for a moment or lets go. The page of graphics works as before, its world stands.
local sown={["grass.DensityScale"]=true,["grass.CullDistanceScale"]=true}
local REST=200          -- milliseconds
local waiting           -- the number the world does not have yet: row, slider, value, name
local resting           -- the one delayed call that hands it on
local passing=false     -- our own call is under way, the game takes its number as it is
local resetting=false   -- the game puts a row back to its default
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
-- An error stays in here: the menu has to hear of the hand, of Escape and of the other page all the same.
local function sow()
    local w=waiting
    waiting=nil
    if not w then return end
    local ok,err=pcall(function()
        local parent=w.row:IsValid() and w.row:GetParent()
        if parent and parent:IsValid() then hand(w.row,w.slider,w.value,w.name) end
    end)
    if not ok then print("[KrinikOblivionGraphics] "..tostring(err).."\n") end
end
-- A row that already holds the number leaves the engine alone, so the call of the game goes on with the number the row has.
local function keep(w,v)
    if resetting or not menu.active() or w:GetClass():GetFName():ToString()~="WBP_Modern_Settings_SliderWidget_C" then return end
    local bounds,name=spec(w.Slider)
    if not bounds or not sown[name] then return end
    local now,n=w:GetCurrentWidgetValue(),v:get()
    if waiting and not wanted(w.Slider) then sow() end
    if waiting and math.abs(waiting.value-n)<0.001 then v:set(now) return end
    waiting=nil
    if math.abs(now-n)<0.001 then return end
    waiting={row=w,slider=w.Slider,value=n,name=name}
    v:set(now)
    resting=resting or MakeActionHandle()
    RetriggerableExecuteInGameThreadWithDelay(resting,REST,sow)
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
    local n=engine(k,name)
    if n < bounds.MinValue-0.001 or n > bounds.MaxValue+0.001 then return end
    s:SetValue(name==limit and position(bounds,n) or n)
    label(s,n,name)
end
-- The game leaves the engine alone when the row already holds the number, so the variable is set directly.
local function force(k, s, name, n)
    if hands[name] then return act(name,n) end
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
-- A number typed into the field of a slider. The game was made for whole numbers there: it writes the number into the record and moves the handle only when the
-- whole part changes, so 1.4 stood in the row of the grass and the world kept 0.8, KUMM bug 295. The field speaks once, at Enter or when it loses the focus.
-- The row gets the number by the game's own call, as from an arrow. The frame limit has whole numbers and stays with the game.
-- The Russian game writes 0,8 into the field and takes only 0.8 out of it, a number with a comma is thrown away. So what the player types is looked at in the field
-- itself, letter by letter.
local withComma
local function typing(field)
    withComma=nil
    if not spec(field:GetOuter():GetOuter()) then return end
    local whole,part=field:GetEditableText():GetText():ToString():match("^%s*(%d*),(%d+)%s*$")
    withComma=whole and tonumber((whole=="" and "0" or whole).."."..part)
end
local function typed(s,n)
    local bounds,name=spec(s)
    if not bounds or name==limit then return end
    local x=withComma or n:get()
    withComma=nil
    snap(s,{get=function() return x end,set=function(_,to) x=to end})
    local row=s:GetOuter():GetOuter()   -- the tree of the row, the row
    if row:GetClass():GetFName():ToString()~="WBP_Modern_Settings_SliderWidget_C" then return end
    if math.abs((wanted(s) or row:GetCurrentWidgetValue())-x)>0.001 then row:ApplyNewValue(x,false,false) end
    s:SetValue(x)
    label(s,x,name)
    s.EditableText:StopEditText()   -- else the arrows and R go on writing into the field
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
            local shown,n=s.SettingData.Value,engine(k,name)
            local x=chosen and name~=lights and math.max(bounds.MinValue,math.min(n,bounds.MaxValue)) or shown
            if math.abs(x-shown)>0.001 then
                hand(row,s,x,name)
            elseif math.abs(x-n)>0.001 then
                force(k,s,name,x)
            end
        end
    end
end
-- The switch of the water among the rows with fixed choices, known by the command of its first choice.
local unread=false -- one line in the log is enough
local function isWater(w)
    -- The elements of an array inside a returned struct come wrapped, without get() every field is nil.
    local ok,command=pcall(function() return w:GetSettingRow().StepProperties.Steps[1]:get().Command.ConsoleCommand:ToString() end)
    if not ok and not unread then
        unread=true
        print("[KrinikOblivionGraphics] a row of the page cannot be read: "..tostring(command).."\n")
    end
    return ok and command:sub(1,#water.key)==water.key
end
-- One pass, two frames later, serves all groups that a preset changes. nil: no pass is waiting.
local pending
local function followSoon(other)
    if pending~=nil then pending=pending or other return end
    pending=other
    ExecuteInGameThreadAfterFrames(2,function()
        local chosen=pending
        pending=nil
        local ok,err=pcall(function() follow(chosen) water.follow() end)
        if not ok then print("[KrinikOblivionGraphics] "..tostring(err).."\n") end
        again()
    end)
end
-- How often the row of the water has been answered. A step back that waits for its frames belongs to one click: the player may have clicked once more by then,
-- and the card may have said yes to that.
local wishes = 0
local function levelChanged(w,v)
    local class=w:GetClass():GetFName():ToString()
    if class~="WBP_Modern_Settings_StepsWidget_C" and class~="WBP_Modern_Settings_PresetsWidget_C" then return end
    if class=="WBP_Modern_Settings_StepsWidget_C" and isWater(w) then
        wishes=wishes+1
        local mine=wishes
        if not water.choose(v:get()>=0.5) then
            -- No rays in this card, or no answer to this click: the row goes back to «off» through the game's own way, which saves it too.
            ExecuteInGameThreadAfterFrames(2,function()
                if mine==wishes and w:IsValid() then w.StepsBox:SelectSteps(0,false) end
            end)
        end
        return
    end
    followSoon(math.abs(w:GetCurrentWidgetValue()-v:get())>=0.5)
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
    if mirrored[name] and s.Slider and s.Slider:IsValid() then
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

-- The blur has its switch in the game, a row of its own, and we never touch that one.
local function own(w,n)
    if w:GetClass():GetFName():ToString()~="WBP_Modern_Settings_SliderWidget_C" then return end
    local _,name=spec(w.Slider)
    if name and hands[name] then act(name,n) end
end
-- The native mouse path ignores the step when dragging. Quantize at the
-- existing input event and let the game apply and save the value itself.
RegisterHook("/Script/Altar.VAltarNavigableSlider:HandleOnValueChanged",guarded(snap),guarded(sync))
-- Our button is the one without a command of the game. Its press comes through the same door as every number.
local button = "WBP_Modern_Settings_ButtonWidget_C"
local function opens(w)
    return w:GetClass():GetFName():ToString()==button and #w:GetSettingRow().ButtonProperties.Commands==0
end
RegisterHook("/Script/Altar.VModernSettingWidget:ApplyNewValue",guarded(function(w,v)
    if passing then return end
    if opens(w) then return menu.open(w) end
    applyCap(w,v)
    own(w,v:get())
    levelChanged(w,v)
    keep(w,v)
    menu.step(w)
end),guarded(show))
RegisterHook("/Script/Altar.VAltarNavigableSlider:InitializeSlider",guarded(initCap))
-- A reset empties the record of the row, its slider hands on the lower end of the track for that, then the default comes, all of it through the door above.
-- Read line by line in run g1. So nothing is kept back meanwhile: kept back, the row of the grass ended at 0.20. A number that still waits for the hand is dropped.
RegisterHook("/Script/Altar.VModernSettingWidget:RevertSettingToDefault",guarded(function() resetting,waiting=true,nil end),guarded(function() resetting=false end))
-- A choice works at once and is kept by «Apply Changes». The game takes it back through these three when the player leaves without it or resets. The switch of the water
-- and a number the engine does not know have to hear of it from us.
local function takenBack(w)
    if w:GetClass():GetFName():ToString()=="WBP_Modern_Settings_StepsWidget_C" and isWater(w) then water.choose(w:GetCurrentWidgetValue()>=0.5) end
    own(w,w:GetCurrentWidgetValue())
end
for _,name in ipairs({"RevertSettingToDefault","RevertSettingToLastChange","RevertSettingToSavedState"}) do
    RegisterHook("/Script/Altar.VModernSettingWidget:"..name,function() end,guarded(takenBack))
end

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
    ["r.Shadow.Virtual.SMRT.RayCountLocal"]={"ShadowQuality","4","4","4","8",since=2},
    ["fx.Niagara.QualityLevel"]={"EffectsQuality","0","1","2","3",since=3},
    ["r.VolumetricFog.GridPixelSize"]={"ShadowQuality","8","8","16","8",since=3},
}
-- The file beside the script says two things. Its first four bytes are the mark of that one start. 2: the rows up to pack 0.4.6 have been set. 3: by 0.4.7. A row is
-- set once, by the first pack that has it, `since`. Packs 0.4.2 to 0.4.5 kept the mark among the saved settings, and the game throws a name without a row of its own away
-- at the next load. So every start was the first one, and a slider on its default, R sets it too, got the number of the level back. KUMM bug 301.
-- The lines behind it are what our sliders held after the first start and when the page of settings was left the last time: name, number, level of its group. The game loses
-- numbers in two ways and puts the default there: a player who plays without the pack loses all of ours, a name without a row is not kept, and a first game that ends in a
-- crash has not written its settings yet. The mark alone said «set», and they stood on the numbers of High for ever. KUMM bug 301, case L5.
-- GAP: R on a slider and a crash before the page is left bring the number of before back.
local mark = "ue4ss/Mods/KrinikOblivionGraphics/levels.txt"
local MARK = 3
local written = ""      -- the file as it is
local unpublished       -- .new is the only copy until the rename succeeds
local function publish()
    if not os.rename(mark..".new",mark) then return false end
    written,unpublished=unpublished,nil
    return true
end
local adopted = false
local function saves()
    local s=FindFirstOf("AltarGameUserSetting")
    if s and s:IsValid() then return s,s.SavedSettings,s.DefaultSavedSettings end
end
local function read(map,key) return map:Contains(key) and map:Find(key):get():ToString() or nil end
local function same(a,b) return a==b or tonumber(a)~=nil and tonumber(a)==tonumber(b) end
local function marked()
    local primary=io.open(mark,"rb")
    local f=primary or io.open(mark..".new","rb")
    if not f then return 0,{} end
    written=f:read("a") or ""
    f:close()
    if not primary then unpublished=written end
    local done,kept=tonumber(written:sub(1,4)) or 0,{}
    -- Since 3 there are lines behind the mark, and the last one is closed. The script up to build 40 wrote over the old file: one that broke off gives its whole lines, half a line has no third word, the
    -- rows it lost take the quality levels as on a first start. GAP: a file cut exactly behind a line cannot be told from a whole one.
    local whole=done<3 or #written>5 and written:sub(-1)=="\n"  -- TEMP_MIGRATION 2026-12-28 | pack 0.6.0 | from pre-3 levels.txt markers without rows | accept a bare mark without reinitializing existing sliders | remove when supported marker files all have rows and truncation checks remain
    for name,number,level in written:gmatch("\n(%S+) (%S+) (%S+)") do kept[name]={number=number,level=level} end
    if not whole then print("[KrinikOblivionGraphics] the file of the sliders broke off, what it lost takes the quality levels\n") done=0 end
    return done,kept
end
-- The whole file or the one before: a game that goes down while it writes leaves the old numbers standing.
local function put(text)
    local fresh=mark..".new"
    local f=io.open(fresh,"wb")
    if not f then return false end
    local good=f:write(text)
    good=f:close() and good
    if not good then os.remove(fresh) return false end
    local removed,_,errno=os.remove(mark)
    if not removed and errno~=2 then return false end  -- only ENOENT is safe on the first write
    unpublished=text
    return publish()
end
-- After the first start and whenever the page of settings has been left: the game has saved by then what it saves.
local function remember()
    if not adopted then return end
    if unpublished and not publish() then
        print("[KrinikOblivionGraphics] the recovered sliders are still in levels.txt.new\n")
        return
    end
    local s,saved,default=saves()
    if not s then return end
    local names={}
    for name in pairs(settings) do if name~=limit and default:Contains(name) and saved:Contains(name) then names[#names+1]=name end end
    if #names==0 and (tonumber(written:sub(1,4)) or 0)>=MARK then return end
    table.sort(names)
    for i,name in ipairs(names) do names[i]=name.." "..read(saved,name).." "..(levels[name] and read(saved,"Altar.GraphicsOptions."..levels[name][1]) or "-") end
    local text=("%-4d\n"):format(MARK)..table.concat(names,"\n").."\n"     -- the blanks: the script of 0.4.6 reads a number in the first four bytes
    if text==written then return end
    if not put(text) then print("[KrinikOblivionGraphics] the numbers of the sliders cannot be written\n") return end
end
local function adoptLevels()
    if adopted then return end
    local s,saved,default=saves()
    if not s then return end
    local done,kept=marked()
    local changes={}
    for name in pairs(settings) do
        local row,was=levels[name],kept[name]
        -- The defaults come out of the table of the page, all rows at once. A name that is not among them has no row, so nobody waits for its number.
        if (was or row and done<(row.since or 1)) and (default:Contains(name) or not default:Contains("grass.DensityScale")) then
            local level,now=row and read(saved,"Altar.GraphicsOptions."..row[1]),read(saved,name)
            -- Not known yet, as on the very first start of the game. A later call decides.
            if row and not level or not now then return end
            -- His own number comes back, or that of the level when he has chosen another one meanwhile.
            local wanted=was and (not row or was.level==level) and was.number or row and row[(tonumber(level) or 9)+2]
            if wanted and not same(wanted,now) and same(now,read(default,name)) then changes[#changes+1]=name.." "..wanted end
        end
    end
    for _,command in ipairs(changes) do s:AddOrUpdateSettingsToSave({ConsoleCommand=command}) end
    adopted=true
    remember()
    if #changes>0 then s:ApplyAltarCVARSettings(false) end
    if #changes>0 or done<MARK then print("[KrinikOblivionGraphics] sliders set from the quality levels or the last game: "..#changes.."\n") end
end
-- The choice of the player from the last game. Once, as soon as the saved settings are known and the game has said whether the card can do it.
-- Without an answer his choice stays and the next world asks again, only a «no» of the card is written over it. KUMM bug 315.
local wet = false
local function startWater()
    if wet then return end
    local s,saved=saves()
    if not s or not saved:Contains(water.key) then return end
    if read(saved,water.key)~="1" then wet=true return end
    local stands=water.choose(true)
    wet=stands~=nil
    if stands==false then s:AddOrUpdateSettingsToSave({ConsoleCommand=water.key.." 0"}) end
end
-- The numbers of the last game that no engine knows, each once, as soon as the saved settings have it.
local unheard = {}
for name in pairs(hands) do unheard[name]=true end
local function startOwn()
    if not next(unheard) then return end
    local s,saved=saves()
    if not s then return end
    for name in pairs(unheard) do
        if saved:Contains(name) then
            unheard[name]=nil
            act(name,tonumber(read(saved,name)) or 1)
        end
    end
end
local function adopt()
    local ok,err=pcall(function() adoptLevels() startOwn() startWater() end)
    if not ok then print("[KrinikOblivionGraphics] "..tostring(err).."\n") end
end

-- The page of settings is gone, by «Применить», by «Сбросить» or with its window. What it took back it has taken back by now, FSR3 hears of it in the next frame.
local function left()
    local ok,err=pcall(remember)
    if not ok then print("[KrinikOblivionGraphics] "..tostring(err).."\n") end
    ExecuteInGameThreadAfterFrames(2,again)
end
-- The transparent menu: the handle is taken and let go, another row gets the light, Escape, R, the page changes or closes.
local page = "/Game/UI/Modern/MenuLayer/Settings/WBP_Modern_SettingsMenu.WBP_Modern_SettingsMenu_C"
local kinds = "/Game/UI/Modern/MenuLayer/Settings/SettingsWidgets/"
local captured = ":BndEvt__WBP_Modern_%s_Slider_K2Node_ComponentBoundEvent_%s__DelegateSignature"
-- T held resets every setting of the page, those the menu does not show too, the resolution among them. The page asks its own flag when the key is let go.
local function keepOthers(m) if menu.active() then m.bNeedReset=false end end
local events = {
    [asset..":SyncEditableText"]=syncLabel,
    [asset..":SetSliderProperties"]=layout,
    [asset..":BndEvt__WBP_Modern_CharacterCreation_Slider_EditableText_K2Node_ComponentBoundEvent_1_OnNumberChanged__DelegateSignature"]=typed,
    ["/Script/VCommonUIEnhancedInputNavigation.VNavigableEditableText:HandleOnValueChanged"]=typing,
    [asset..captured:format("Settings_Slider","3_OnMouseCaptureBeginEvent")]=menu.grab,
    [asset..captured:format("HorizontalSlider","1_OnMouseCaptureEndEvent")]=function() sow() menu.release() end,
    [page..":ProcessBackAction"]=function() sow() menu.escape() end,
    [page..":InpActEvt_IA_UI_Specific_SettingMenu_ResetAll_K2Node_EnhancedInputActionEvent_3"]=keepOthers,
    [page..":BP_OnDeactivated"]=function() waiting=nil left() menu.drop() end,
    -- A holder of grass, ferns and weeds comes with its cell. The blueprint is loaded with the first world, not before.
    ["/Game/Art/DoubleDressing/BP_DressingSwitcher.BP_DressingSwitcher_C:ReceiveBeginPlay"]=plants.arrive,
}
for _,kind in ipairs({"Slider","Steps","Presets"}) do
    local folder=kind=="Presets" and "PresetWidget" or kind.."Widget"
    local name="WBP_Modern_Settings_"..kind.."Widget"
    events[kinds..folder.."/"..name.."."..name.."_C:OnFocus"]=menu.focus
end
-- The title menu has the same page and no world behind it, so our button is not there.
local function titleMenu()
    local title=false
    for _,m in ipairs(FindAllOf("WBP_Modern_SettingsMenu_C") or {}) do
        if m:IsValid() and m:IsActivated() and not m.IsInPlayerMenu then title=true end
    end
    if not title then return end
    for _,row in ipairs(FindAllOf(button) or {}) do
        if row:IsValid() and row:GetParent():IsValid() and opens(row) then row:SetVisibility(1) end
    end
end

-- There the game has chosen our row before it was hidden, and the panel at the right explains a button nobody sees. The next row takes the light.
local GRAPHICS=2    -- its number in the title menu, which has no page of saves
local function titleRow(m,number)
    if m.IsInPlayerMenu or number:get()~=GRAPHICS then return end
    ExecuteInGameThreadAfterFrames(3,function()
        local ok,err=pcall(function()
            local panel=m:IsValid() and m.PageSwitcher:GetCurrentWidget()
            local row=panel and panel:GetFocusedElement()
            if not row or not row:IsValid() or not opens(row) then return end
            local list=row:GetParent()
            panel:OnChildHovered(list:GetChildAt(list:GetChildIndex(row)+1))
        end)
        if not ok then print("[KrinikOblivionGraphics] "..tostring(err).."\n") end
    end)
end
events[page..":NavigateToPage"]=function(m,number) sow() menu.drop() titleRow(m,number) end

-- The hint of the key is 40 wide and its place 32: with the light the button got narrower and its word jumped, KUMM bug 297. Our row gives it 40 from the start.
local function ourButton()
    for _,row in ipairs(FindAllOf(button) or {}) do
        if row:IsValid() and row:GetParent():IsValid() and opens(row) then row.HintKey:GetParent():GetChildAt(0):SetSize({X=40,Y=32}) end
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
        local ok,err
        bind()
        -- The first construction can precede Blueprint hook registration.
        for _,row in ipairs(rows()) do
            ok,err=pcall(layout,row.Slider)
            if not ok then print("[KrinikOblivionGraphics] "..tostring(err).."\n") end
        end
        -- Building the page the game applies the quality levels once more, and after them no slider that stands on the default of its table. Its row kept the number
        -- and the engine had the one of the level, 4 and 8 for the lamps on Ultra, until the next start. So the engine gets the numbers of the rows. KUMM bug 301.
        ok,err=pcall(follow,false)
        if not ok then print("[KrinikOblivionGraphics] "..tostring(err).."\n") end
        -- With the window of the settings the game writes all its saved settings into the engine once more, the trace of the screen among them, KUMM bug 298.
        ok,err=pcall(water.follow)
        if not ok then print("[KrinikOblivionGraphics] "..tostring(err).."\n") end
        again()
        ok,err=pcall(ourButton)
        if not ok then print("[KrinikOblivionGraphics] "..tostring(err).."\n") end
        ok,err=pcall(titleMenu)
        if not ok then print("[KrinikOblivionGraphics] "..tostring(err).."\n") end
    end)
end
NotifyOnNewObject(asset,queue)
-- The other holder of plants, the shrubs, twigs and leaves. It has no blueprint that begins to play.
NotifyOnNewObject("/Script/Foliage.InstancedFoliageActor",plants.coming)
ExecuteInGameThread(function() adopt() bind() end)
-- A world has been entered. For a player who starts the game for the first time the levels are known here at the latest, the plants of the world have the distances
-- of the game, and the blueprint that holds them is there to be heard. The rays need the far land of every new world, WaterRays.lua.
RegisterHook("/Script/Altar.VLevelChangeData:OnFadeToGameBeginEventReceived",guarded(function()
    adopt()
    bind()
    plants.enter()
    again()
    water.world()
end))

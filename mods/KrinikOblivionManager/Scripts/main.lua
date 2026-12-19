-- Krinik Oblivion Mod Pack: native main-menu wordmark and feedback action.
local source = debug.getinfo(1, "S").source:gsub("^@", ""):gsub("/", "\\")
local mod = assert(source:match("^(.*)\\[^\\]+\\[^\\]+$"))
local wrapper = "/Game/UI/Modern/Prefabs/Buttons/WBP_MainMenu_Button_Wrapper.WBP_MainMenu_Button_Wrapper_C"
local clicked = wrapper .. ":BndEvt__WBP_MainMenu_Button_Wrapper_WBP_MainMenu_Button_K2Node_ComponentBoundEvent_0_CommonButtonBaseClicked__DelegateSignature"
local screen="/Game/UI/Legacy/MenuLayer/WBP_LegacyMenu_Main.WBP_LegacyMenu_Main_C"
local active, hooked, bound, lastError
local function valid(obj) return obj and obj:IsValid() end
local function log(s) print("[KrinikOblivionManager] " .. s .. "\n") end
-- The native keyboard hint may contain the literal key name None while
-- the only usable mapping is a controller shoulder. Keep its layout slot.
local hintClass="/Game/UI/Modern/Prefabs/WBP_ModernPrefab_ControllerInputHint.WBP_ModernPrefab_ControllerInputHint_C"
local hintHook,hidden=nil,{}
local function syncHint(ctx)
    local hint=ctx:get()
    if not valid(hint) then return end
    local side=hint:GetFName():ToString()
    if side~="ToggleButton_Right" and side~="ToggleButton_Left" then return end
    local id=hint:GetFullName()
    if not id:find(".WBP_ModernMenu_Player_C_",1,true) then return end
    local box,label=hint.KeyboardOverlay,hint.InputKeyText
    if not valid(box) or not valid(label) or not valid(label.text_block) then return end
    local previous=hidden[id]
    if label.text_block:GetText():ToString()=="None" then
        if not previous then hidden[id]=box:GetRenderOpacity() end
        if box:GetRenderOpacity()~=0 then box:SetRenderOpacity(0) end
    elseif previous then
        box:SetRenderOpacity(previous)
        hidden[id]=nil
    end
end
local function bindHints()
    local path=hintClass..":SetInputBrush"
    local fn=StaticFindObject(path)
    if valid(fn) and hintHook~=fn:GetAddress() then
        RegisterHook(path,syncHint)
        hintHook=fn:GetAddress()
    end
end
RegisterHook("/Script/Altar.VMainMenuViewModel:LoadInstanceOfLevels",bindHints)
local function english()
    local ok,lang=pcall(function()
        local intl=StaticFindObject("/Script/Engine.Default__KismetInternationalizationLibrary")
        return intl:GetCurrentLanguage():ToString():lower()
    end)
    if ok and type(lang)=="string" then
        if lang:match("^ru") then return false end
        if lang:match("^en") then return true end
    end
    local pak = mod .. "\\..\\..\\..\\..\\..\\Content\\Paks\\~mods\\SFRusTranslation_P.pak"
    local f=io.open(pak,"rb")
    if f then f:close();return false end
    return true
end
local function label(en, unavailable)
    if unavailable then return en and "Use launcher feedback" or "Отзыв в лаунчере" end
    return en and "Feedback" or "Отзыв"
end
local function openFeedback(button)
    -- The feedback application already activates the open window via its single-instance mutex.
    -- Windows paths cannot contain quotes. Reject command expansion characters as well.
    local function unavailable(reason)
        log(reason)
        if valid(button) then
            active.unavailable=true
            button:SetButtonText(FText(label(english(),true)))
        end
    end
    if mod:find('[%%!^"\r\n]') then unavailable("Unsupported launcher path");return end
    local helper=mod.."\\Feedback\\KrinikOblivionFeedback.exe"
    local file=io.open(helper,"rb")
    if not file then unavailable("Feedback executable missing");return end
    file:close()
    local system=StaticFindObject("/Script/Engine.Default__KismetSystemLibrary")
    local saved=system:GetProjectSavedDirectory():ToString():gsub("[/\\]+$","")
    if saved:find('[%%!^"\r\n]') then unavailable("Unsupported saved directory");return end
    local ok, pipe=pcall(io.popen,'start "" /b "'..helper..'" --saved "'..saved..'"'..(english() and " --en" or ""))
    if ok and pipe then ExecuteWithDelay(1500,function() pcall(function() pipe:close() end) end)
    else unavailable("Could not start feedback") end
end
local function place(root,widget,w,h,x,y)
    local slot=root:AddChildToCanvas(widget)
    slot:SetAnchors({Minimum={X=0,Y=0},Maximum={X=0,Y=0}})
    slot:SetAlignment({X=0,Y=0})
    slot:SetPosition({X=x,Y=y})
    slot:SetSize({X=w,Y=h})
    slot:SetZOrder(70)
end
-- The KOMP logo stands beside the game's own title from the "Press any key"
-- screen on (owner, 19 December 2026). On that screen the stock Logo is hidden
-- at every start and the onboarding title page fades the title in through its
-- ColorAndOpacity.A (fades122, EXP-0669); after the press the stock Logo is
-- shown. Follow whichever of the two is visible. The page class is checked
-- once per page object, not every tick.
-- [TESTED: 2026-12-19 · title page, key press, Settings, Mods, exit dialog in game · KUMM testcases/reports/2026-12-19_komp_logo050.md]
local function logoOpacity(owner,onboarding)
    local source=owner.Logo
    if not valid(source) or not source:IsVisible() then
        if not valid(onboarding) or not onboarding:IsVisible() then return 0 end
        source=onboarding:GetCurrentPage()
        if not valid(source) or not source:IsVisible() then return 0 end
        local page=source:GetAddress()
        if active.titlePage~=page then
            active.titlePage=page
            active.isTitle=source:GetClass():GetFName():ToString()=="WBP_Modern_Onboarding_TitleScreen_C"
        end
        if not active.isTitle then return 0 end
    end
    local alpha=source.ColorAndOpacity.A
    if type(alpha)~="number" then alpha=alpha:get() end
    return math.max(0,math.min(1,alpha*source:GetRenderOpacity()))
end

-- Both the stock logo and the native button row are children of ButtonPanel.
-- Attach a single group to that same panel. It inherits the engine's fades,
-- visibility and clipping, including the New Game transition into Bink.
-- Child 0 is the logo, child 1 the version line, child 2 the feedback button.
local function addImage(tree,parent,owner,name,file,w,h,x,y)
    local render=StaticFindObject("/Script/Engine.Default__KismetRenderingLibrary")
    local texture=render:ImportFileAsTexture2D(owner,mod.."\\"..file)
    if not valid(texture) then error("Cannot load "..file) end
    local image=StaticConstructObject(StaticFindObject("/Script/UMG.Image"),tree,FName(name))
    image:SetBrushFromTexture(texture,false)
    image:SetVisibility(3)
    place(parent,image,w,h,x,y)
end

local function attach(owner,panel)
    local tree=panel:GetOuter()
    local cls=StaticFindObject(wrapper)
    if not valid(cls) then return end
    if not hooked then
        RegisterHook(clicked,function(context)
            local w=context:get()
            if not active or not active.shown or active.blocked or active.mods or not valid(w) then return end
            if w:GetAddress()==active.button then openFeedback(w) end
        end)
        hooked=true
    end
    local group,index
    for i=0,panel:GetChildrenCount()-1 do
        local c=panel:GetChildAt(i)
        if c:GetFName():ToString()=="KrinikManagerPanel" then group=c;index=i;break end
    end
    if not group then
        group=StaticConstructObject(StaticFindObject("/Script/UMG.CanvasPanel"),tree,FName("KrinikManagerPanel"))
        group:SetVisibility(1)
        addImage(tree,group,owner,"KrinikManagerLogo","logo.png",380,168,0,0)
        addImage(tree,group,owner,"KrinikManagerVersion","version.png",160,36,110,167)
        local ui=StaticFindObject("/Script/UMG.Default__WidgetBlueprintLibrary")
        local button=ui:Create(owner,cls,owner:GetOwningPlayer())
        if not valid(button) then error("Cannot create feedback button") end
        place(group,button,190,42,95,206)
        -- Each part fades on its own; the group itself stays opaque.
        for i=0,2 do group:GetChildAt(i):SetRenderOpacity(0) end
        place(panel,group,380,250,42,38)
        index=panel:GetChildrenCount()-1
    end
    -- A group reused after a mod restart may still carry the old whole-group fade.
    group:SetRenderOpacity(1)
    local button=group:GetChildAt(2)
    button:SetButtonText(FText(label(english())))
    active={panel=panel:GetAddress(),index=index,button=button:GetAddress(),refresh=true}
    log("Main-menu logo, version and feedback ready")
end

-- MSPR 1.1.2 mounts its own ScaleBox outside the stock menu stack.
-- Identify its signature only on layout changes. No scene scans, persistent
-- UObject wrappers, file reads or timers in the steady-state menu path.
local function findModsSlot(root,count)
    for i=count-1,0,-1 do
        local box=root:GetChildAt(i)
        if valid(box) and box:GetClass():GetFName():ToString()=="ScaleBox" then
            local size=box:GetChildAt(0)
            if valid(size) and size:GetClass():GetFName():ToString()=="SizeBox" then
                local body=size:GetChildAt(0)
                if valid(body) and body:GetClass():GetFName():ToString()=="CanvasPanel" and body:GetChildrenCount()>3 then
                    local title=body:GetChildAt(3)
                    if title:GetClass():GetFName():ToString()=="SizeBox" then
                        local line=title:GetChildAt(0)
                        if valid(line) and line:GetClass():GetFName():ToString()=="TextBlock" then
                            local text=line:GetText():ToString()
                            if text=="Моды" or text=="Mods" then return i end
                        end
                    end
                end
            end
        end
    end
end

local function syncMods(owner)
    local root=owner:GetOuter():GetOuter().WidgetTree.RootWidget
    if not valid(root) then return end
    local count=root:GetChildrenCount()
    if active.children~=count then
        active.slot=findModsSlot(root,count)
        active.children=count
    end
    local box=active.slot and root:GetChildAt(active.slot)
    local opened=valid(box) and box:IsVisible() or false
    if opened==active.mods then return end
    if opened then owner:PlayAnimationForward(owner.StartButtonsFade,1.0,false)
    elseif active.mods then owner:PlayAnimationReverse(owner.StartButtonsFade,1.0,false) end
    active.mods=opened
end

local function sync(owner)
    if not valid(owner) or not owner:IsVisible() then return end
    local panel=owner.ButtonPanel
    if not valid(panel) then return end
    if not active or active.panel~=panel:GetAddress() or active.index>=panel:GetChildrenCount() then
        attach(owner,panel)
        if not active or active.panel~=panel:GetAddress() then return end
    end
    if owner.MainMenuStarted and panel:IsVisible() then syncMods(owner) end
    local row=owner.ButtonLayout
    -- Confirmation dialogs dim ButtonPanel themselves. IsNewGameLocked
    -- is already true in the dialog and must not hide our group early.
    -- Returning from a world can reconstruct the row without onboarding.
    local onboarding=owner.OnboardingMenu
    local shown=owner.MainMenuStarted and panel:IsVisible()
        and valid(row) and row:IsVisible() and not (valid(onboarding) and onboarding:IsVisible())
    -- The version line and the button fade in with the native row after a key
    -- press; the logo follows the game's logo, also before the press.
    local opacity=shown and row:GetRenderOpacity() or 0
    -- A failure in the logo source must not stop the version and the button.
    local ok,logo=pcall(logoOpacity,owner,onboarding)
    if not ok then
        if active.logoError~=tostring(logo) then active.logoError=tostring(logo);log(active.logoError) end
        logo=0
    end
    local blur=owner.BG_Blur_BlockMouseInputWhileInAnotherMenu
    local blocked=valid(blur) and blur:IsVisible() or false
    local visible=opacity>0
    if active.opacity==opacity and active.logo==logo and not active.refresh and active.blocked==blocked then return end
    local group=panel:GetChildAt(active.index)
    if not valid(group) or group:GetFName():ToString()~="KrinikManagerPanel" then active=nil;return end
    if active.logo~=logo then group:GetChildAt(0):SetRenderOpacity(logo);active.logo=logo end
    if active.opacity~=opacity then
        group:GetChildAt(1):SetRenderOpacity(opacity)
        group:GetChildAt(2):SetRenderOpacity(opacity)
        active.opacity=opacity
    end
    local any=visible or logo>0
    if active.shown~=visible or active.any~=any or active.blocked~=blocked then
        -- Only the logo on screen: nothing in the group takes the mouse.
        group:SetVisibility(any and ((blocked or not visible) and 3 or 4) or 1)
        active.shown=visible
        active.any=any
        active.blocked=blocked
        active.refresh=visible
    end
    if active.refresh then
        local button=group:GetChildAt(2)
        button:SetButtonText(FText(label(english(),active.unavailable)))
        active.refresh=false
    end
end

local function bind()
    if bound or not valid(StaticFindObject(screen..":Tick")) then return end
    if valid(StaticFindObject(screen..":Construct")) then
        RegisterHook(screen..":Construct",function() active=nil end)
    end
    RegisterHook(screen..":Tick",function(context)
        local ok,err=pcall(sync,context:get())
        if not ok and tostring(err)~=lastError then lastError=tostring(err);log(lastError) end
    end)
    bound=true
end
-- On packaged UE4SS 3.0.1 the initial lookup can precede Blueprint
-- loading and the per-class notification may never arrive. Keep one
-- pending startup check at a time. Stop as soon as the menu owns Tick.
local retries = 600
local function bindAtStartup()
    if bound then return end
    bind()
    if bound then return end
    if retries == 0 then log("Menu Tick unavailable during startup") return end
    retries = retries - 1
    ExecuteWithDelay(100,function() ExecuteInGameThread(bindAtStartup) end)
end
NotifyOnNewObject(screen,function() if not bound then ExecuteInGameThread(bind) end end)
ExecuteInGameThread(ExecuteInGameThreadAfterFrames and bind or bindAtStartup)

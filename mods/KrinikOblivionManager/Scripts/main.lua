-- Krinik Oblivion Mod Pack: native main-menu wordmark and feedback action.
local source = debug.getinfo(1, "S").source:gsub("^@", ""):gsub("/", "\\")
local mod = assert(source:match("^(.*)\\[^\\]+\\[^\\]+$"))
local wrapper = "/Game/UI/Modern/Prefabs/Buttons/WBP_MainMenu_Button_Wrapper.WBP_MainMenu_Button_Wrapper_C"
local clicked = wrapper .. ":BndEvt__WBP_MainMenu_Button_Wrapper_WBP_MainMenu_Button_K2Node_ComponentBoundEvent_0_CommonButtonBaseClicked__DelegateSignature"
local screen="/Game/UI/Legacy/MenuLayer/WBP_LegacyMenu_Main.WBP_LegacyMenu_Main_C"
local active, hooked, bound, lastError
local buttons={}
local function valid(obj) return obj and obj:IsValid() end
local function log(s) print("[KrinikOblivionManager] " .. s .. "\n") end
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
-- The onboarding page animates its tint, not its RenderOpacity. After the
-- hand-off the visible native wordmark is a different widget. Leave the
-- prompt's independent exit animation and the button fade to the game.
local function logoOpacity(owner)
    local source=owner.Logo
    if not valid(source) or not source:IsVisible() then
        local onboarding=owner.OnboardingMenu
        if not valid(onboarding) or not onboarding:IsVisible() then return 0 end
        source=onboarding:GetCurrentPage()
        if not valid(source) or not source:IsVisible()
            or source:GetClass():GetFName():ToString()~="WBP_Modern_Onboarding_TitleScreen_C" then
            return 0
        end
    end
    local alpha=source.ColorAndOpacity.A
    if type(alpha)~="number" then alpha=alpha:get() end
    return math.max(0,math.min(1,alpha*source:GetRenderOpacity()))
end
local function syncBrand(owner,image,row,button)
    local logo=logoOpacity(owner)
    if active.logoOpacity~=logo then
        image:SetRenderOpacity(logo)
        active.logoOpacity=logo
    end
    local opacity=row:IsVisible() and row:GetRenderOpacity() or 0
    if active.opacity==opacity then return end
    if opacity>0 and (not active.opacity or active.opacity==0) then active.refresh=true end
    button:SetRenderOpacity(opacity)
    button:SetVisibility(opacity>0 and 4 or 1)
    active.opacity=opacity
end
local function attach(owner,panel,row)
    local tree=panel:GetOuter()
    local cls=StaticFindObject(wrapper)
    if not valid(cls) then return end
    if not hooked then
        RegisterHook(clicked,function(context)
            local w=context:get()
            if not valid(w) or not active or not active.opacity or active.opacity<=0 then return end
            local parent=w:GetParent()
            if valid(parent) and parent:GetAddress()==active.panel and w:GetFullName()==active.name
                and buttons[active.name]==active.root then openFeedback(w) end
        end)
        hooked=true
    end
    -- A world transition can change the full object path without replacing
    -- this canvas. Reuse its direct children, including on a menu rebuild.
    local image,button,buttonIndex,imageIndex
    for i=0,panel:GetChildrenCount()-1 do
        local child=panel:GetChildAt(i)
        if valid(child) then
            if child:GetFName():ToString()=="KrinikManagerLogo" then
                image=child
                imageIndex=i
            elseif child:IsA(cls) and buttons[child:GetFullName()]==owner:GetFName():ToString() then
                button=child
                buttonIndex=i
            end
        end
    end
    if not image then
        local render=StaticFindObject("/Script/Engine.Default__KismetRenderingLibrary")
        local texture=render:ImportFileAsTexture2D(owner,mod.."\\logo.png")
        if not valid(texture) then error("Cannot load logo.png") end
        image=StaticConstructObject(StaticFindObject("/Script/UMG.Image"),tree,FName("KrinikManagerLogo"))
        image:SetBrushFromTexture(texture,false)
        image:SetRenderOpacity(0)
        image:SetVisibility(3)
        place(panel,image,380,168,42,38)
        imageIndex=panel:GetChildrenCount()-1
    end
    if not button then
        local ui=StaticFindObject("/Script/UMG.Default__WidgetBlueprintLibrary")
        button=ui:Create(owner,cls,owner:GetOwningPlayer())
        if not valid(button) then error("Cannot create feedback button") end
        button:SetVisibility(1)
        button:SetRenderOpacity(0)
        place(panel,button,190,42,137,212)
        buttonIndex=panel:GetChildrenCount()-1
        buttons[button:GetFullName()]=owner:GetFName():ToString()
    end
    local lang=english()
    button:SetButtonText(FText(label(lang)))
    active={root=owner:GetFName():ToString(),name=button:GetFullName(),panel=panel:GetAddress(),
            index=buttonIndex,imageIndex=imageIndex,children=panel:GetChildrenCount(),nextLanguageCheck=os.clock()+0.5}
    syncBrand(owner,image,row,button)
    log("Main-menu logo and feedback button ready")
end

-- Keep only simple values across frames. No async game-object work.
local function sync(owner)
    if not valid(owner) or not owner:IsVisible() then return end
    local panel,row=owner.MainMenuCanvas,owner.ButtonLayout
    if not valid(panel) or not valid(row) then return end
    if not active or active.root~=owner:GetFName():ToString() or active.panel~=panel:GetAddress()
        or active.children~=panel:GetChildrenCount() then
        attach(owner,panel,row)
        return
    end
    local button=panel:GetChildAt(active.index)
    local image=panel:GetChildAt(active.imageIndex)
    if not valid(button) or button:GetFullName()~=active.name
        or not valid(image) or image:GetFName():ToString()~="KrinikManagerLogo" then
        attach(owner,panel,row)
        return
    end
    syncBrand(owner,image,row,button)
    if active.refresh or os.clock() >= active.nextLanguageCheck then
        active.refresh=false
        active.nextLanguageCheck=os.clock()+0.5
        local en=english()
        local expected=label(en,active.unavailable)
        local inner=button.WBP_MainMenu_Button
        local line=valid(inner) and inner.button_long_text
        local text=line and valid(line) and line.text_block
        if text and valid(text) and text:GetText():ToString()~=expected then
            button:SetButtonText(FText(expected))
        end
    end
end

local function bind()
    if bound or not valid(StaticFindObject(screen..":Tick")) then return end
    RegisterHook(screen..":Tick",function(context)
        local ok,err=pcall(sync,context:get())
        if not ok and tostring(err)~=lastError then lastError=tostring(err);log(lastError) end
    end)
    bound=true
end
NotifyOnNewObject(screen,function() if not bound then ExecuteInGameThread(bind) end end)
ExecuteInGameThread(bind)

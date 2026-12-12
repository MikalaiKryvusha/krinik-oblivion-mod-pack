-- Krinik Oblivion Mod Pack: native main-menu wordmark and feedback action.
local source = debug.getinfo(1, "S").source:gsub("^@", ""):gsub("/", "\\")
local mod = assert(source:match("^(.*)\\[^\\]+\\[^\\]+$"))
local wrapper = "/Game/UI/Modern/Prefabs/Buttons/WBP_MainMenu_Button_Wrapper.WBP_MainMenu_Button_Wrapper_C"
local clicked = wrapper .. ":BndEvt__WBP_MainMenu_Button_Wrapper_WBP_MainMenu_Button_K2Node_ComponentBoundEvent_0_CommonButtonBaseClicked__DelegateSignature"
local active, hooked, watching, queued, lastError, wanted
local pending=true
local function valid(obj) return obj and obj:IsValid() end
local function log(s) print("[KrinikOblivionManager] " .. s .. "\n") end
local function displayed(node)
    local widget=StaticFindObject("/Script/UMG.Widget")
    local user=StaticFindObject("/Script/UMG.UserWidget")
    for _=1,80 do
        if not valid(node) or not node:IsA(widget) or not node:IsVisible() then return false end
        local parent=node:GetParent()
        if not valid(parent) then
            if node:IsA(user) and node:IsInViewport() then return true end
            local tree=node:GetOuter()
            parent=valid(tree) and tree:GetOuter()
        end
        node=parent
    end
    return false
end
local function locate()
    for _, panel in ipairs(FindAllOf("CanvasPanel") or {}) do
        if valid(panel) and panel:GetFullName():find("PersistentLevel.",1,true) and panel:GetFName():ToString()=="MainMenuCanvas" and
           panel:GetFullName():match("WBP_LegacyMenu_Main_C_%d+%.WidgetTree_%d+%.MainMenuCanvas$") and
           (not wanted or panel:GetOuter():GetOuter():GetAddress()==wanted) and displayed(panel) then return panel end
    end
end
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
local function openFeedback()
    -- The feedback application already activates the open window via its single-instance mutex.
    -- Windows paths cannot contain quotes. Reject command expansion characters as well.
    local function unavailable(reason)
        log(reason)
        if active and valid(active.button) then active.button:SetButtonText(FText(english() and "Use launcher feedback" or "Отзыв в лаунчере")) end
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
local function childNamed(panel,name)
    for i=0,panel:GetChildrenCount()-1 do
        local child=panel:GetChildAt(i)
        if valid(child) and child:GetFName():ToString()==name then return child end
    end
end
local function syncFeedback()
    local item=active
    if not item or not valid(item.button) or not valid(item.row) then return end
    local opacity=item.row:IsVisible() and item.row:GetRenderOpacity() or 0
    if item.opacity==opacity then return end
    item.button:SetRenderOpacity(opacity)
    item.button:SetVisibility(opacity>0 and 4 or 1)
    item.opacity=opacity
end
local function attach(panel)
    local tree=panel:GetOuter()
    local owner=tree:GetOuter()
    local cls=StaticFindObject(wrapper)
    if not valid(cls) then return end
    local buttonPanel=childNamed(panel,"ButtonPanel")
    local row=valid(buttonPanel) and childNamed(buttonPanel,"ButtonLayout")
    if not valid(row) then return end
    if not hooked then
        RegisterHook(clicked,function(context)
            local w=context:get()
            if valid(w) and active and active.opacity and active.opacity>0 and valid(active.button) and w:GetAddress()==active.button:GetAddress() then openFeedback() end
        end)
        hooked=true
    end
    local ui=StaticFindObject("/Script/UMG.Default__WidgetBlueprintLibrary")
    local render=StaticFindObject("/Script/Engine.Default__KismetRenderingLibrary")
    local texture=render:ImportFileAsTexture2D(owner,mod.."\\logo.png")
    if not valid(texture) then error("Cannot load logo.png") end
    local image=StaticConstructObject(StaticFindObject("/Script/UMG.Image"),tree,FName("KrinikManagerLogo"))
    image:SetBrushFromTexture(texture,false)
    image:SetVisibility(3)
    local button=ui:Create(owner,cls,owner:GetOwningPlayer())
    if not valid(button) then error("Cannot create feedback button") end
    button:SetVisibility(1)
    button:SetRenderOpacity(0)
    place(panel,image,380,168,42,38)
    place(panel,button,190,42,137,212)
    local lang=english()
    button:SetButtonText(FText(lang and "Feedback" or "Отзыв"))
    active={root=panel,button=button,image=image,en=lang,row=row}
    syncFeedback()
    log("Main-menu logo and feedback button ready")
end
local function enqueue()
    if queued then return end
    queued=true
    ExecuteInGameThread(function()
        local ok,err=pcall(function()
            local panel=locate()
            if not valid(panel) then return end
            if active and valid(active.root) and active.root:GetAddress()==panel:GetAddress() and valid(active.button) then pending=false;return end
            attach(panel)
            if active and not watching then
                local cls=panel:GetOuter():GetOuter():GetClass():GetFullName():match("^[^ ]+ (.+)$")
                if cls then
                    NotifyOnNewObject(cls,function(instance)
                        wanted=instance:GetAddress()
                        pending=true
                    end)
                    watching=true
                end
            end
            if active and watching then pending=false end
        end)
        if not ok and tostring(err)~=lastError then lastError=tostring(err);log(lastError) end
        queued=false
    end)
end
LoopAsync(900,function()
    if pending then enqueue() end
end)
-- Follow the native menu animation, including its initial zero and intermediate frames.
local syncQueued=false
LoopAsync(20,function()
    if not active or syncQueued then return end
    syncQueued=true
    ExecuteInGameThread(function()
        local ok=pcall(syncFeedback)
        if not ok then active=nil;pending=true end
        syncQueued=false
    end)
end)
-- The game can change its text language without recreating the main menu.
LoopAsync(2500,function()
    if not active or queued then return end
    queued=true
    ExecuteInGameThread(function()
        local ok=pcall(function()
            if not valid(active.root) or not valid(active.button) then active=nil;pending=true;return end
            local en=english()
            if en~=active.en then
                active.button:SetButtonText(FText(en and "Feedback" or "Отзыв"))
                active.en=en
            end
        end)
        if not ok then active=nil;pending=true end
        queued=false
    end)
end)

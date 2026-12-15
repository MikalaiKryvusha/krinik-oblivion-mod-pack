local target
-- Keep only identities of models whose native flag we changed. An editor
-- can be reopened after another instance briefly became the target.
local changed={}
local function hasRussian(s)
    for _,c in utf8.codes(s) do
        if (c>=0x410 and c<=0x44f) or c==0x401 or c==0x451 then return true end
    end
    return false
end

-- The native whitespace check can classify "Я Я" as a blank value.
-- Re-evaluate the condition for each edit, including deletion and paste.
-- Only change this specific editor model, keeping the other checks intact.
local function checkName(ctx,value)
    if not target then return end
    local vm=ctx:get()
    if not vm or not vm:IsValid() or vm:GetAddress()~=target.address
        or vm:GetFullName()~=target.name then return end
    local check=vm:ShouldCheckForWhiteSpaceOnly()
    local russian=hasRussian(value:get():ToString())
    if russian and check then
        changed[target.address]=target.name
        vm:SetShouldCheckForWhiteSpaceOnly(false)
    elseif not russian and changed[target.address]==target.name then
        changed[target.address]=nil
        if not check then vm:SetShouldCheckForWhiteSpaceOnly(true) end
    end
end

local function allowRussian(m)
    local box=m.PageSwitcher.OverviewPage.PlayerNameEditableText
    local vm=box.VAltarEditableTextViewModel
    if not vm or not vm:IsValid() then return false end
    local address,name=vm:GetAddress(),vm:GetFullName()
    if not target or target.address~=address or target.name~=name then
        target={address=address,name=name}
    end
    local available,seen={},{}
    local function append(x)
        if not seen[x] then
            available[#available+1]=FString(x)
            seen[x]=true
        end
    end
    vm.ValidCharactersStrings:ForEach(function(_,v) append(v:get():ToString()) end)
    local original=#available
    for code=0x410,0x44f do append(utf8.char(code)) end
    append("Ё")
    append("ё")
    if #available~=original then vm:SetValidCharacters(available) end
    return true
end
local class="WBP_Modern_CharacterCreationMenu_C"
local path="/Game/UI/Modern/GameMenuLayer/CharacterCreation/"..class:sub(1,-3).."."..class
local pending=false
local bound
local function ensure(m)
    if not m or not m:IsValid() then return false end
    local ok,ready=pcall(allowRussian,m)
    if ok and ready then
        print("[KrinikOblivionRussianNames] Cyrillic alphabet ready\n")
        return true
    end
    return false
end
-- NewObject precedes construction of the UMG tree. Do not retain the widget
-- across frames. Retry only when an editor exists but is still being built.
local function start(attempt)
    if pending then return end
    pending=true
    ExecuteInGameThreadAfterFrames(3,function()
        pending=false
        -- Page entry is the backstop for an editor built after the first pass.
        local go=StaticFindObject(path..":GoToPage")
        if go and go:IsValid() and bound~=go:GetAddress() then
            RegisterHook(path..":GoToPage",function(ctx) ensure(ctx:get()) end)
            bound=go:GetAddress()
        end
        local retry=false
        for _,m in ipairs(FindAllOf(class) or {}) do
            if m:IsValid() and not ensure(m) then retry=true end
        end
        if retry and attempt<4 then start(attempt+1) end
    end)
end
RegisterHook("/Script/Altar.VAltarEditableTextViewModel:SetUserInputText",checkName)
NotifyOnNewObject(path,function() start(1) end)

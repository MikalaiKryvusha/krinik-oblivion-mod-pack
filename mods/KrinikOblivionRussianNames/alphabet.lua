local targets={}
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
    if not next(targets) then return end
    local vm=ctx:get()
    if not vm or not vm:IsValid() then return end
    local address=vm:GetAddress()
    local target
    for _,identity in pairs(targets) do
        if identity.address==address and identity.name==vm:GetFullName() then
            target=identity
            break
        end
    end
    if not target then return end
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

local function allowRussian(class,box)
    local vm=box.VAltarEditableTextViewModel
    if not vm or not vm:IsValid() then return false end
    local address,name=vm:GetAddress(),vm:GetFullName()
    targets[class]={address=address,name=name}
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

-- Character creation and custom class creation can coexist. Each editor owns
-- its pending construction retry and its page hook. Never retain a UWidget.
local function watch(folder,class,entry,field)
    local path="/Game/UI/Modern/GameMenuLayer/"..folder.."/"..class:sub(1,-3).."."..class
    local page=path..":"..entry
    local pending,bound=false,nil
    local function prepare(m)
        return allowRussian(class,field(m))
    end
    local function ensure(m)
        if not m or not m:IsValid() then return false end
        local ok,ready=pcall(prepare,m)
        if ok and ready then
            print("[KrinikOblivionRussianNames] Cyrillic alphabet ready "..class.."\n")
            return true
        end
        return false
    end
    local function start(attempt)
        if pending then return end
        pending=true
        ExecuteInGameThreadAfterFrames(3,function()
            pending=false
            local go=StaticFindObject(page)
            if go and go:IsValid() and bound~=go:GetAddress() then
                RegisterHook(page,function(ctx) ensure(ctx:get()) end)
                bound=go:GetAddress()
            end
            local retry=false
            for _,m in ipairs(FindAllOf(class) or {}) do
                if m:IsValid() and not ensure(m) then retry=true end
            end
            if retry and attempt<4 then start(attempt+1) end
        end)
    end
    NotifyOnNewObject(path,function() start(1) end)
end

RegisterHook("/Script/Altar.VAltarEditableTextViewModel:SetUserInputText",checkName)
watch("SkillAndClassMenus/SkillsMenu/CustomClass","WBP_Modern_SkillsMenu_CustomClassWidget_C",
    "SetClassOverviewLayout",function(m) return m.EditableText end)
watch("CharacterCreation","WBP_Modern_CharacterCreationMenu_C",
    "GoToPage",function(m) return m.PageSwitcher.OverviewPage.PlayerNameEditableText end)

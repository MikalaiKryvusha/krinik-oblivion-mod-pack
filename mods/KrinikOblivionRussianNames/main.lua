local function allowRussian(m)
    local box=m.PageSwitcher.OverviewPage.PlayerNameEditableText
    local vm=box.VAltarEditableTextViewModel
    if not vm or not vm:IsValid() then return false end
    local available,seen={},{}
    local function append(x)
        if not seen[x] then
            available[#available+1]=FString(x)
            seen[x]=true
        end
    end
    vm.ValidCharactersStrings:ForEach(function(_,v) append(v:get():ToString()) end)
    if not seen["ё"] then
        for code=0x410,0x44f do append(utf8.char(code)) end
        append("Ё")
        append("ё")
        vm:SetValidCharacters(available)
    end
    return true
end
local class="WBP_Modern_CharacterCreationMenu_C"
local pending=false
local function start()
    if pending then return end
    pending=true
    local ready=false
    local tries=0
    LoopAsync(350,function()
        if tries>=36 or ready then pending=false;return true end
        tries=tries+1
        ExecuteInGameThread(function()
            for _,m in ipairs(FindAllOf(class) or {}) do
                if m:IsValid() and m.PageSwitcher:IsValid() and m.PageSwitcher.OverviewPage:IsValid() then
                    local ok,res=pcall(allowRussian,m)
                    if ok and res and not ready then
                        ready=true
                        print("[KrinikOblivionRussianNames] Cyrillic alphabet ready\n")
                    end
                end
            end
        end)
        return false
    end)
end
NotifyOnNewObject("/Game/UI/Modern/GameMenuLayer/CharacterCreation/"..class:sub(1,-3).."."..class,function() start() end)
start()

-- Appearance data only. Do not retain actor references across loads or editor sessions.
local json = require("dkjson")
local M={}
local base64=require("character64")
local assets={"FaceBaseMesh","Hair","Beard","Mustache","EyeMaterial","Eyebrows"}
local maps={"FaceMorphValuesMap","SkinParametersMap","SkinColorsMapL"}
local base={FaceBaseMesh="/Script/Engine.SkeletalMesh",EyeMaterial="/Script/Engine.MaterialInterface"}
local function valid(o) return o and o:IsValid() end
-- One line per import step: the last line before a stall names the step (bug 199).
local function trace(text) print("[KrinikOblivionCharacterSaver] import: "..text.."\n") end
local function actor()
    local a=FindFirstOf("BP_OblivionPlayerCharacter_C")
    assert(valid(a) and valid(a.Race) and valid(a.PhenotypeData),"No player phenotype")
    return a,a.PhenotypeData
end
local directory="ue4ss/Mods/KrinikOblivionCharacterSaver/Presets/"
local function validName(name)
    local len=utf8.len(name)
    if not len or len<1 or len>24 or name:match("^ ") or name:match(" $") then return false end
    for _,v in utf8.codes(name) do
        if not (v>=0x410 and v<=0x44f or v==1025 or v==1105 or v<128 and string.char(v):match("^[%w_ %-]$")) then return false end
    end
    local upper=name:upper()
    return not (upper=="CON" or upper=="AUX" or upper=="NUL" or upper=="PRN" or upper:match("^COM%d$") or upper:match("^LPT%d$"))
end
M.validName=validName
local function cp(s)
    local a={}
    for _,v in utf8.codes(s) do
        if v>127 then v=v==1025 and 168 or v==1105 and 184 or v-0x410+192 end
        a[#a+1]=string.char(v)
    end
    return table.concat(a)
end
local function readable(file)
    local f=io.open(file,"rb")
    if not f then return false end
    f:close()
    return true
end
-- UE4SS on Windows may use the local narrow CRT for io.open.
local marker=directory.."Я.txt"
local native=readable(marker)
local localRussian=not native and readable(cp(marker))
local function path(name)
    assert(validName(name),"Invalid preset name")
    assert(native or localRussian or not name:find("[\128-\255]"),"Unsupported system encoding")
    return directory..(localRussian and cp(name) or name)..".json"
end
function M.exists(name)
    return name~=nil and readable(path(name))
end
function M.files()
    local items={}
    local list=IterateGameDirectories().Game.Binaries.Win64.ue4ss.Mods.KrinikOblivionCharacterSaver.Presets
    for _,f in pairs(list.__files) do
        local n=f.__name:match("^(.*)%.json$")
        if n and validName(n) and M.exists(n) then items[#items+1]=n end
    end
    table.sort(items)
    return items
end
local function read(name)
    local f=assert(io.open(path(name),"rb"))
    local text=f:read(4194305)
    f:close()
    assert(text and #text<=4194304,"Invalid file")
    return text
end
function M.data(name)
    local raw=read(name)
    local obj,pos,err=json.decode(raw)
    assert(not err and type(obj)=="table" and not raw:sub(pos):find("%S"),"Invalid JSON")
    return obj,raw
end
function M.remove(name,original)
    assert(original and read(name)==original,"File changed")
    assert(os.remove(path(name)))
end
local function temporary()
    return StaticFindObject("/Script/Engine.Default__KismetSystemLibrary"):GetProjectDirectory():ToString().."Binaries/Win64/"..directory
end
local function png(data)
    assert(data:sub(1,8)=="\137PNG\r\n\26\n" and data:sub(13,16)=="IHDR","PNG expected")
    local w,h=string.unpack(">I4I4",data,17)
    assert(w==512 and h==512 and #data<=2097152,"Invalid portrait dimensions")
    local e=assert(data:find("\0\0\0\0IEND\174B\96\130",25,true))
    return data:sub(1,e+11)
end
function M.preview(menu,encoded)
    local bytes=png(base64.decode(encoded))
    local file=temporary()..("preview-%d.png"):format(math.floor(os.clock()*100000))
    assert(not readable(file))
    local f=assert(io.open(file,"wb"))
    f:write(bytes)
    f:close()
    local lib=StaticFindObject("/Script/Engine.Default__KismetRenderingLibrary")
    local ok,tex=pcall(function() return lib:ImportFileAsTexture2D(menu,file) end)
    os.remove(file)
    assert(ok and valid(tex),"Image unavailable")
    return tex
end
local function color(c) return {R=c.R,G=c.G,B=c.B,A=c.A} end
local function snapshot(a,p)
    local data={APIVersion="v2",Race=a.Race:GetFullName(),Sex=a.Sex,SenescenceLevel=p.SenescenceLevel}
    for _,field in ipairs(assets) do
        local obj=p[field]
        if valid(obj) then data[field]=obj:GetFullName():match("^%S+ (.+)$") end
    end
    for _,field in ipairs(maps) do
        local result={}
        p[field]:ForEach(function(k,v)
            local value=v:get()
            result[k:get():ToString()]=field=="SkinColorsMapL" and color(value) or value
        end)
        data[field]=result
    end
    assert(next(data.FaceMorphValuesMap),"Empty morph set")
    return data
end
function M.save(n,menu,raw)
    assert(not M.exists(n),"Occupied preset")
    local data=snapshot(actor())
    local vm=menu.VRaceSexMenuViewModel
    data.Name=menu.PageSwitcher.OverviewPage.PlayerNameEditableText:GetTextValue():ToString()
    data.OriginIndex=vm:GetCurrentArchetype()
    vm.ArchetypesProperties:ForEach(function(i,val)
        if i==data.OriginIndex+1 then data.Origin=val:get().Name:ToString() end
    end)
    data.RaceLabel=menu.PageSwitcher.RacePage.WBP_RacePage_BodyScrollbox.RaceLabel.text_block:GetText():ToString()
    data.PortraitPNG=base64.encode(png(raw))
    data.ModName="KrinikOblivionCharacterSaver"
    data.CreatedOn=os.date("%Y-%m-%d")
    local encoded=json.encode(data,{indent=true})
    local target=path(n)
    assert(not M.exists(n),"Occupied preset")
    local f=assert(io.open(target..".tmp","wb"))
    local ok,err=f:write(encoded)
    local closed=f:close()
    assert(ok and closed,err)
    assert(not M.exists(n),"Occupied preset")
    assert(os.rename(target..".tmp",target))
end
local function number(v)
    assert(type(v)=="number" and math.abs(v)<=10000,"Invalid slider")
    return v
end
-- The hero's race (full name, as saved in presets) and sex.
function M.current()
    local a=actor()
    return a.Race:GetFullName(),a.Sex
end
-- True while the hero's race or sex still differs from the selected file (the editor rebuilds the hero first).
function M.mismatch(n,original)
    local data,raw=M.data(n)
    assert(raw==original,"Selected file has changed")
    local race,sex=M.current()
    return data.Race~=race or data.Sex~=sex
end
function M.load(n,menu,original)
    local data,raw=M.data(n)
    assert(raw==original,"Selected file has changed")
    local a,p=actor()
    local old=snapshot(a,p)
    if data.Race~=old.Race or data.Sex~=old.Sex then return false end
    local changes={}
    for _,field in ipairs(maps) do
        local fields=data[field]
        assert(type(fields)=="table","Missing "..field)
        for key,value in pairs(fields) do
            local prior=old[field][key]
            assert(prior~=nil,"Unknown property")
            if field=="SkinColorsMapL" then
                local different=false
                for _,c in ipairs({"R","G","B","A"}) do
                    if math.abs(number(value[c])-prior[c])>1e-6 then different=true end
                end
                if different then changes[#changes+1]={field,key,color(value)} end
            elseif math.abs(number(value)-prior)>1e-6 then
                changes[#changes+1]={field,key,value}
            end
        end
    end
    trace(("%s: %d value changes"):format(n,#changes))
    local look={}
    for _,field in ipairs(assets) do
        local target=data[field]
        if target and target~=old[field] then
            assert(type(target)=="string" and target:match("^/Game/[%w_/]+%.[%w_]+$"),"Invalid asset")
            -- An asset the game already holds is taken as it is; only a missing one is loaded, on this later game-thread
            -- pass (bug 199: LoadAsset inside the click hung the game; EXP-0059: a failed synchronous load can abort later).
            -- [NOT-TESTED]
            local obj=StaticFindObject(target)
            if valid(obj) then
                trace("found "..field.." "..target)
            else
                trace("load "..field.." "..target)
                obj=LoadAsset(target)
                trace("loaded "..field)
            end
            -- After a race change a slot can be empty (eyes in bug 199, run 9): then check against the slot's base class.
            local cls=valid(p[field]) and p[field]:GetClass() or (base[field] and StaticFindObject(base[field]))
                or (valid(p.Hair) and p.Hair:GetClass())
            assert(valid(obj) and valid(cls) and obj:IsA(cls),"Incompatible "..field)
            look[field]=obj
        end
    end
    local age=number(data.SenescenceLevel)
    assert(age>=0 and age<=100,"Age outside range")
    -- All engine writes occur together, on the UI event's game thread.
    trace("write assets and values")
    for field,obj in pairs(look) do p[field]=obj end
    for _,change in ipairs(changes) do p[change[1]]:Add(FName(change[2]),change[3]) end
    p.SenescenceLevel=age
    if data.OriginIndex==0 or data.OriginIndex==1 then
        local vm=menu.VRaceSexMenuViewModel
        trace("origin "..tostring(data.OriginIndex))
        if data.OriginIndex~=vm:GetCurrentArchetype() then vm:UpdateArchetype(data.OriginIndex) end
    end
    -- The name comes from the file as it is: an empty name clears the field (owner, 19 December 20:38).
    if type(data.Name)=="string" and (utf8.len(data.Name) or 31)<=30 then
        trace("name ["..data.Name.."]")
        local page=menu.PageSwitcher.OverviewPage
        local box=page.PlayerNameEditableText
        box:SetUserInputText(FText(data.Name))
        -- An empty name reaches the model («Имя не может быть пустым») but the field kept showing the old name (bug 199,
        -- run 19); clearing the inner text box shows the hint, as when the player erases the name. [NOT-TESTED]
        box:GetEditableText():SetText(FText(data.Name))
        if data.Name=="" or box.VAltarEditableTextViewModel:GetUserInputTextValidityCode()==0 then
            page:BndEvt__WBP_Modern_CharacterCreation_OverviewPage_PlayerNameEditableText_K2Node_ComponentBoundEvent_0_OnValueCommittedDelegate__DelegateSignature(FText(data.Name))
        end
    end
    trace("refresh")
    a:RefreshAppearance(15)
    trace("done")
    return true
end
return M

-- Prepare a life from a compiled, fixed creature profile. No engine handles,
-- pairing callbacks or game objects belong to the preparation step.
local function integer(n,lo,hi)
    assert(math.type(n)=="integer" and lo<=n and n<=hi,"invalid birth field")
    return n
end

local function form(id)
    return integer(id,1,0xffffffff)
end

-- Profiles use plain data. Isolate the original, every retry and every sibling.
local function copy(t)
    if type(t)~="table" then return t end
    assert(getmetatable(t)==nil,"expected plain data")
    local out={}
    for k,v in pairs(t) do out[k]=copy(v) end
    return out
end

local function array(t)
    assert(type(t)=="table","missing profile field")
    local count=0
    for k in pairs(t) do integer(k,1,#t); count=count+1 end
    assert(count==#t,"sparse birth list")
    return t
end

-- A slot is a fixed leaf or a prevalidated list. Repeated entries retain
-- their weight. Reject unsupported modes instead of silently flattening them.
local function validate(slot,kind,depth,catalog)
    assert(depth<32 and type(slot)=="table","invalid birth list")
    if slot.choices then
        assert(form(slot.id) and slot.kind==kind.."List" and slot.allEligible==true)
        assert(slot.tag==(kind=="spell" and "LVSP" or "LVLI") and slot.count==1 and slot.flags==3)
        integer(slot.none,0,100)
        local entries=array(slot.choices)
        assert(#entries>0,"empty source list")
        for _,e in ipairs(entries) do
            integer(e.minimum,0,0xffff)
            validate(e.value,kind,depth+1,catalog)
        end
    else
        assert(slot.kind==kind,"unresolved birth choice")
        assert(catalog[form(slot.id)]==kind,"wrong birth reference type")
        integer(slot.count,1,0xffff)
        if kind=="spell" then assert(slot.count==1) end
    end
end

local function resolve(slots,level,draw)
    local result={}
    for _,slot in ipairs(slots) do
        while slot and slot.choices do
            if slot.none>0 and draw(100)<=slot.none then slot=nil;break end
            local eligible={}
            for _,e in ipairs(slot.choices) do
                if e.minimum<=level then eligible[#eligible+1]=e.value end
            end
            slot=#eligible>0 and eligible[draw(#eligible)] or nil
        end
        if slot then result[#result+1]={id=slot.id,count=slot.count,tag=slot.tag} end
    end
    return result
end

-- The offline compiler and the independent source reader produce plain data.
-- Compare ordered edges, including duplicate items, ranks and nested chances.
-- The catalog is only the compiler's type index. Check it independently below.
local function matchSource(value,source,root)
    if type(source)~="table" then
        assert(value==source,"profile differs from winning record")
        return
    end
    assert(type(value)=="table" and getmetatable(value)==nil and getmetatable(source)==nil,"invalid profile")
    for k,v in pairs(source) do matchSource(value[k],v,false) end
    for k in pairs(value) do
        assert(source[k]~=nil or (root and k=="catalog"),"unexpected profile entry")
    end
end

local function validateProfile(growth,role,source)
    assert(type(source)=="table" and source.id==form(role.id),"missing independent source")
    matchSource(role,source,true)
    assert(role.automatic==false and role.equipment=="none","unsupported creature rules")
    local catalog=role.catalog
    assert(type(catalog)=="table" and getmetatable(catalog)==nil,"invalid catalog")
    assert(catalog[role.id]=="CREA","missing source template")
    assert(#array(role.behavior)==12,"missing AI data")
    for _,v in ipairs(role.behavior) do integer(v,0,255) end
    assert(catalog[form(role.combatStyle)]=="CSTY","missing combat style")
    assert(#array(role.attributes)==8,"missing attributes")
    for _,n in ipairs(role.attributes) do integer(n,0,255) end
    integer(role.soul,0,0xffff)
    integer(role.attack,0,0xffff)
    for _,id in ipairs(array(role.packages)) do assert(catalog[form(id)]=="PACK") end
    assert(#array(role.ranks)==#array(role.factions),"incomplete factions")
    for i,id in ipairs(role.factions) do
        assert(catalog[form(id)]=="FACT")
        integer(role.ranks[i],-128,127)
    end
    -- An explicitly scriptless template says false. A missing field is incomplete.
    if role.script~=false then assert(catalog[form(role.script)]=="SCPT") end
    for _,group in ipairs({"inventory","spells","death"}) do
        for _,slot in ipairs(array(role[group])) do
            validate(slot,group=="spells" and "spell" or "item",0,catalog)
        end
    end
    -- Validate coefficients even if the request will fail before the first roll.
    growth.at(role,role.anchor)
end

local function prepare(growth,life,nextUID,draw)
    local request,role=life.request,life.role
    local parent=request.parent
    local cursor=0
    local function pick(n)
        cursor=cursor+1
        local saved=life.rolls[cursor]
        if saved then
            assert(saved.bound==n,"inconsistent roll sequence")
            return saved.value
        end
        local value=integer(draw(n),1,n)
        life.rolls[cursor]={bound=n,value=value}
        return value
    end
    local face=pick(100)-1
    local stats=growth.creature(role,parent,face)
    local level=stats.level
    local inventory=resolve(role.inventory,level,pick)
    local spells=resolve(role.spells,level,pick)
    local death=resolve(role.death,level,pick)
    return {
        uid=integer(nextUID(),1,math.maxinteger),species=role.id,point=request.point,
        generation=request.generation,member=request.member,parent=parent,face=face,level=level,
        health=stats.health,magicka=stats.magicka,fatigue=stats.fatigue,
        combat=stats.combat,magic=stats.magic,stealth=stats.stealth,
        attack=role.attack==0 and 0 or math.max(1,role.attack+level-role.anchor),
        attributes=copy(role.attributes),soul=role.soul,packages=copy(role.packages),
        script=role.script,factions=copy(role.factions),ranks=copy(role.ranks),
        behavior=copy(role.behavior),combatStyle=role.combatStyle,inventory=inventory,
        spells=spells,equipment={},death=death
    }
end

-- One manager per campaign. The constructor receives a snapshot of a
-- completed decision. Publication must be idempotent on UID. Its failure
-- may occur after the engine has already accepted the instance.
return function(growth,profiles,nextUID,draw,construct,publish,sources)
    local lives={}
    local verified={}
    return function(request)
        assert(type(request)=="table" and getmetatable(request)==nil,"expected plain request")
        local species=form(request.species)
        assert(request.ordinary==true,"ineligible assignment")
        integer(request.parent,1,growth.MAX_LEVEL)
        local key=("%x/%x/%x"):format(form(request.point),
            integer(request.generation,1,0xffffffff),integer(request.member,1,0xffff))
        local life=lives[key]
        if not life then
            if not verified[species] then
                local profile=assert(profiles[species],"unknown species")
                assert(profile.id==species,"ineligible assignment")
                validateProfile(growth,profile,sources[species])
                verified[species]=copy(profile)
            end
            life={role=verified[species],request={ordinary=true,species=request.species,
                parent=request.parent,point=request.point,generation=request.generation,
                member=request.member},rolls={}}
            lives[key]=life
        end
        assert(species==life.request.species,"different encounter")
        if life.published then return life.actor end
        assert(not life.busy,"reentrant birth")
        life.busy=true
        local ok,err=pcall(function()
            if not life.init then
                life.init=prepare(growth,life,nextUID,draw)
                life.role,life.rolls=nil,nil
            end
            local init=life.init
            if not life.actor then
                life.actor=assert(construct(copy(init)),"creation refused")
            end
            assert(publish(life.actor,init.uid)==true,"placement refused")
            life.published=true
            life.init=nil
        end)
        life.busy=false
        if not ok then error(err,0) end
        return life.actor
    end
end

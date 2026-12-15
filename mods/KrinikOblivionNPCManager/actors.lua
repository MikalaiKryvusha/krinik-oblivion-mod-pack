-- One object per life. The engine handle may be replaced when a cell reloads.
-- The save owns the UID sequence, so separate saves cannot modify each other.
local Actor = {}
Actor.__index = Actor

local function unsigned(text)
    local n=tonumber(text)
    assert(math.type(n)=="integer" and n>=0 and tostring(n)==text,"invalid actor field")
    return n
end

local function key(ref)
    assert(math.type(ref)=="integer" and ref>0 and ref<=0xffffffff)
    return ("KOMP:actor:%08x"):format(ref)
end

local function construct(manager,uid,species,stats)
    return setmetatable({
        uid=uid, species=species, level=stats.level, health=stats.health,
        maxHealth=stats.health, effectiveMaxHealth=stats.health,
        magicka=stats.magicka, fatigue=stats.fatigue,
        combat=stats.combat, magic=stats.magic, stealth=stats.stealth,
        manager=manager
    },Actor)
end

local function decimal(n)
    assert(type(n)=="number" and n>=0 and n<=0xffffffff,"invalid health value")
    return ("%.9g"):format(n) -- round-trip an SDK float
end

local function record(a,health,ref,maximum)
    return table.concat({a.uid,a.species,a.level,decimal(health),a.maxHealth,
        a.magicka,a.fatigue,a.combat,a.magic,a.stealth,ref or a.ref,
        decimal(maximum or a.effectiveMaxHealth)},"|")
end

function Actor:birthRecord()
    assert(not self.ref,"actor already in world")
    return record(self,self.health,"@")
end

-- A report from TES replaces the last observation. Spell effects may move
-- the bar above or below the generated baseline without changing that baseline.
function Actor:observeHealth(current,maximum)
    assert(self.ref and self.manager.live[self.ref]==self,"inactive actor")
    assert(maximum>0 and current>=0 and current<=maximum,"invalid health sample")
    if current~=self.health or maximum~=self.effectiveMaxHealth then
        self.manager:write(key(self.ref),record(self,current,nil,maximum))
        self.health,self.effectiveMaxHealth=current,maximum
    end
end

function Actor:changeHealth(delta)
    assert(self.ref and self.manager.live[self.ref]==self,"inactive actor")
    if self.health==0 then return 0 end
    assert(math.type(delta)=="integer" and delta>=-0xffffffff and delta<=0xffffffff)
    local nextValue=math.max(0,math.min(self.health+delta,self.effectiveMaxHealth))
    self:observeHealth(nextValue,self.effectiveMaxHealth)
    return nextValue
end

local Manager={}
Manager.__index=Manager

function Manager.new(growth,store)
    return setmetatable({growth=growth,store=store,live={},byUID={}},Manager)
end

function Manager:write(k,v)
    self.store.save(k,v)
    assert(self.store.read(k)==v,"actor save readback failed")
end

-- Complete construction before requesting a world reference. No per-level forms.
function Manager:create(role,parent,face)
    assert(math.type(role.id)=="integer" and role.id>0 and role.id<=0xffffffff)
    local stats=self.growth.creature(role,parent,face)
    local uid=unsigned(self.store.read("KOMP:lastUID") or "0")+1
    assert(uid>0,"invalid UID sequence")
    assert(not self.byUID[uid],"duplicate UID")
    self:write("KOMP:lastUID",tostring(uid))
    local actor=construct(self,uid,role.id,stats)
    self.byUID[uid]=actor
    return actor
end

function Manager:attach(actor,ref)
    assert(self.byUID[actor.uid]==actor and not actor.ref,"actor already in world")
    local k=key(ref)
    local existing=self.store.read(k)
    local row=record(actor,actor.health,ref)
    -- A save can have written the completed TES birth before Lua receives it.
    assert(not self.live[ref] and (not existing or existing==row),"occupied reference")
    if not existing then self:write(k,row) end
    actor.ref=ref
    self.live[ref]=actor
    return actor
end

function Manager:restore(ref,species)
    if self.live[ref] then
        assert(self.live[ref].species==species,"different species at reference")
        return self.live[ref]
    end
    local raw=self.store.read(key(ref))
    if not raw then return nil end
    local t={}
    for v in (raw.."|"):gmatch("([^|]*)|") do
        if #t==3 or #t==11 then
            local n=tonumber(v)
            assert(decimal(n)==v,"invalid saved health")
            t[#t+1]=n
        else
            t[#t+1]=unsigned(v)
        end
    end
    if #t==11 then t[12]=t[5] end
    assert(#t==12 and t[11]==ref and t[1]>0 and t[2]==species and t[3]>=1 and t[3]<=self.growth.MAX_LEVEL
           and t[5]>0 and t[5]<=0xffffffff and t[12]>0 and t[4]<=t[12],"invalid actor record")
    local prior=self.byUID[t[1]]
    if prior then
        assert(prior.ref==ref and prior.species==species,"duplicate UID")
        self.live[ref]=prior
        return prior
    end
    local a=construct(self,t[1],species,{level=t[3],health=t[5],magicka=t[6],
        fatigue=t[7],combat=t[8],magic=t[9],stealth=t[10]})
    a.ref,a.health,a.effectiveMaxHealth=ref,t[4],t[12]
    self.byUID[a.uid]=a
    self.live[ref]=a
    return a
end

-- Unload retains the record. Only a confirmed end of life frees the reference.
function Manager:unload(ref)
    self.live[ref]=nil
end

function Manager:retire(actor,release)
    assert(actor.ref and self.live[actor.ref]==actor,"inactive actor")
    local k=key(actor.ref)
    self.store.remove(k)
    assert(not self.store.read(k),"actor record still present")
    if release then
        local ok,released=pcall(release)
        if not ok or not released then
            self:write(k,record(actor,actor.health))
            error("level release failed")
        end
    end
    self:unload(actor.ref)
    self.byUID[actor.uid]=nil
end

return Manager

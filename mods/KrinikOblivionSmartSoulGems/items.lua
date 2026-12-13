-- One namespace per playthrough, one snapshot per save. Stacks are a presentation detail.
-- The caller supplies permanent item type keys (source plugin + local id), never array offsets.
local Ledger = {}
Ledger.__index = Ledger
local function token(s)
    assert(type(s)=="string" and #s>0 and not s:find("[%c|]"), "invalid ledger key")
    return s
end

function Ledger.new(namespace)
    return setmetatable({namespace=token(namespace),next=1,items={},owners={},events={}},Ledger)
end

local function attach(self,row)
    local group=self.owners[row.owner] or {}
    self.owners[row.owner]=group
    group[row.id]=row
    self.items[row.id]=row
end

function Ledger:add(owner,form,count,initialCharge)
    token(owner)
    token(form)
    assert(math.type(count)=="integer" and count>0 and count<=1000000)
    if initialCharge==nil then initialCharge=0 end
    assert(math.type(initialCharge)=="integer" and initialCharge>=0)
    local keys={}
    for i=1,count do
        local id=self.namespace..":"..self.next
        attach(self,{id=id,serial=self.next,owner=owner,form=form,charge=initialCharge})
        keys[i]=id
        self.next=self.next+1
    end
    return keys
end

function Ledger:move(id,from,to)
    local row=assert(self.items[id],"unknown item")
    assert(row.owner==from and token(to),"owner changed")
    self.owners[from][id]=nil
    row.owner=to
    attach(self,row)
end

function Ledger:remove(id,owner)
    local row=assert(self.items[id],"unknown item")
    assert(row.owner==owner,"owner changed")
    self.owners[owner][id]=nil
    self.items[id]=nil
end

-- Deterministic data-only codec. Never execute a saved file as Lua.
function Ledger:encode()
    local lines={}
    for _,r in pairs(self.items) do
        lines[#lines+1]=table.concat({"I",r.serial,r.owner,r.form,r.charge},"|")
    end
    for event in pairs(self.events) do lines[#lines+1]="E|"..token(event) end
    table.sort(lines)
    table.insert(lines,1,table.concat({"K1",self.namespace,self.next,#lines},"|"))
    return table.concat(lines,"\n").."\n"
end

function Ledger.decode(bytes,namespace)
    local ns,seq,size,pos=bytes:match("^K1|([^|\n]+)|(%d+)|(%d+)\n()")
    assert(ns==namespace,"wrong save namespace")
    local self=Ledger.new(ns)
    self.next=assert(math.tointeger(seq))
    assert(self.next>0)
    local n=0
    for line in bytes:sub(pos):gmatch("([^\n]+)\n") do
        n=n+1
        local e=line:match("^E|([^|]+)$")
        if e then
            assert(not self.events[token(e)])
            self.events[e]=true
        else
            local num,owner,form,charge=line:match("^I|(%d+)|([^|]+)|([^|]+)|(%d+)$")
            num=assert(math.tointeger(num))
            local id=ns..":"..num
            assert(num>0 and num<self.next and not self.items[id])
            attach(self,{id=id,serial=num,form=token(form),owner=token(owner),charge=assert(math.tointeger(charge))})
        end
    end
    assert(n==tonumber(size) and self:encode()==bytes,"bad snapshot")
    return self
end
return Ledger

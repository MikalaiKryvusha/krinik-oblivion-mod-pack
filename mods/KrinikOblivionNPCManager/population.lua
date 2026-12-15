-- Serialized TES requests. The game thread does no waiting and schedules
-- another callback only while a result is outstanding.
return function(Manager,growth,store,submit,collect,later,report,release)
    local self={manager=Manager.new(growth,store)}
    local queue,first,last={},1,0
    local busy=false
    local pump

    local function accept(q,line)
        local id,lvl,hp,maximum=line:match("^(%x+) level=(%d+) hp=([^/]+)/([^ ]+)")
        local ref,level,current,max=tonumber(id or "",16),tonumber(lvl),tonumber(hp),tonumber(maximum)
        assert(ref and ref>=0xff000000 and ref<=0xffffffff and current and max,line)
        local a=q.actor
        if q.ref~=0 then assert(ref==q.ref,"unexpected reference") end
        if not a then return end
        assert(level==a.level,"unexpected level "..line)
        if q.ref==0 then
            assert(current==max and max==a.maxHealth,"invalid birth "..line)
            self.manager:attach(a,ref)
        else
            -- TES owns damage. Don't replay it or reissue a modifier after loading.
            a:observeHealth(current,max)
        end
    end

    local function complete(q,line)
        busy=false
        if q.manager==self.manager then
            local ok,err=pcall(accept,q,line)
            report(ok,ok and line or tostring(err),q.actor)
        end
        pump()
    end
    pump=function()
        if busy or first>last then return end
        local q=queue[first]
        queue[first]=nil
        first=first+1
        busy=true
        local a=q.actor
        local row=q.ref==0 and a:birthRecord() or nil
        if submit(q.ref,q.species,a and a.level or 0,q.initial,q.target,q.distance,row)~="queued" then
            later(function() complete(q,"error refused") end)
            return
        end
        local warned=false
        local function poll()
            local line=collect()
            if line=="blocked" then
                if not warned then
                    warned=true
                    report(false,"birth waiting for storage",a)
                end
                later(poll,60)
            elseif line then complete(q,line) else later(poll) end
        end
        later(poll)
    end
    local function enqueue(a,id,base,initial,distance)
        last=last+1
        queue[last]={manager=self.manager,actor=a,ref=id,species=base,initial=initial or 0,
            target=initial and a.maxHealth or 0,distance=distance or 0}
        pump()
    end

    function self:place(role,parent,face,distance)
        assert(math.type(distance)=="integer" and distance>=-10000 and distance<=10000)
        local a=self.manager:create(role,parent,face)
        enqueue(a,0,role.id,role.health,distance)
        return a
    end
    function self:restore(id,base)
        local a=self.manager:restore(id,base)
        if a then enqueue(a,id,base) end
        return a
    end
    function self:inspect(id,base)
        enqueue(self.manager.live[id],id,base)
    end
    function self:loading()
        self.manager=Manager.new(growth,store)
        queue,first,last={},1,0
        -- Drain an in-flight reply but discard it, even for an identical RefID.
    end
    function self:idle() return not busy and first>last end
    -- Only a confirmed end of life releases the binding. Unpairing alone
    -- also happens on a routine sector change.
    function self:retire(a)
        assert(self:idle() and a.ref and self.manager.live[a.ref]==a,"inactive or pending actor")
        self.manager:retire(a,function()
            return release(a.ref,a.species,a.level)=="released"
        end)
    end
    return self
end

-- All accumulated soul energy uses reference units at Intelligence 100.
-- Changing attributes affects the altar, never the saved inventory.
local M={}
local limit={120,160,240,400,800}
local types={}
for tier,id in ipairs({"023D67","023D69","015B8B","015B8C","015B8E"}) do
    types["Oblivion.esm:"..id]={tier=tier}
end
types["Oblivion.esm:000192"]={tier=5,black=true}
types["Oblivion.esm:000193"]={tier=5,reusable=true}

local function scaled(value,intelligence)
    assert(type(intelligence)=="number" and intelligence>=0 and intelligence<math.huge)
    -- Mirror the natural logarithm around the nominal capacity at 100.
    local delta=intelligence-100
    local change=50*math.log(1+math.abs(delta)/50)
    local s=100+(delta<0 and -change or change)
    return math.floor(value*s/100+0.5)
end

function M.details(book,id,intelligence)
    local stone=assert(book.items[id],"unknown stone")
    local spec=assert(types[stone.form],"not a refillable gem")
    local cap=limit[spec.tier]
    assert(math.type(stone.charge)=="integer" and stone.charge>=0 and stone.charge<=cap)
    return scaled(stone.charge,intelligence),scaled(cap,intelligence),cap-stone.charge
end

-- Event IDs are scoped to a save and stable across duplicate notifications.
-- Apply the proposed delta only when the caller can commit it as one inventory operation.
function M.catch(book,event,tier,black)
    assert(type(event)=="string" and #event>0 and not event:find("[%c|]"))
    assert(type(black)=="boolean" and limit[tier],"invalid soul")
    if book.events[event] then return nil,"already credited" end
    local candidates={}
    for _,item in pairs(book.owners.player or {}) do
        local spec=types[item.form]
        if spec and (not black or spec.black) then
            local _,_,free=M.details(book,item.id,100)
            if free>0 then
                candidates[#candidates+1]={item=item,free=free,black=spec.black or false}
            end
        end
    end
    table.sort(candidates,function(a,b)
        local partialA,partialB=a.item.charge>0,b.item.charge>0
        if partialA~=partialB then return partialA end
        if a.black~=b.black then return not a.black end
        if a.free~=b.free then
            -- Complete partial stones, otherwise prefer a single fitting empty gem.
            if not partialA and (a.free>=limit[tier])~=(b.free>=limit[tier]) then
                return a.free>=limit[tier]
            end
            return a.free<b.free
        end
        return a.item.serial<b.item.serial
    end)
    local rest=limit[tier]
    local deltas={}
    for _,candidate in ipairs(candidates) do
        if rest==0 then break end
        local amount=math.min(rest,candidate.free)
        local item=candidate.item
        deltas[#deltas+1]={id=item.id,before=item.charge,amount=amount}
        rest=rest-amount
    end
    return {book=book,event=event,changes=deltas,remainder=rest,amount=limit[tier],black=black}
end

function M.commit(book,plan)
    assert(book==plan.book,"snapshot changed")
    if book.events[plan.event] then return false end
    local left=plan.amount
    local seen={}
    for _,d in ipairs(plan.changes) do
        local r=assert(book.items[d.id],"stone gone")
        local _,_,free=M.details(book,d.id,100)
        assert(not seen[d.id] and r.owner=="player" and r.charge==d.before and
               (not plan.black or types[r.form].black) and math.type(d.amount)=="integer" and
               d.amount>0 and d.amount<=free,"stale capture")
        seen[d.id]=true
        left=left-d.amount
    end
    assert(left==plan.remainder and left>=0,"energy mismatch")
    for _,d in ipairs(plan.changes) do book.items[d.id].charge=d.before+d.amount end
    book.events[plan.event]=true
    return #plan.changes>0
end

function M.use(book,id,intelligence)
    local r=assert(book.items[id])
    local power=M.details(book,id,intelligence)
    assert(r.owner=="player" and r.charge>0,"not usable")
    if types[r.form].reusable then r.charge=0 else book:remove(id,"player") end
    return power
end
-- Build UI groups without changing persistent identity or merging two charged instances.
-- The inventory adapter must provide the vanilla stack discriminator (ownership etc.).
function M.rows(book,owner,stackKey)
    local result,empty={},{}
    for _,r in pairs(book.owners[owner] or {}) do
        if types[r.form] then
            local row
            if r.charge==0 and not types[r.form].reusable then
                local variant=stackKey and stackKey(r.id) or "default"
                local bins=empty[r.form] or {}
                empty[r.form]=bins
                row=bins[variant]
                if not row then
                    row={form=r.form,charge=0,ids={}}
                    bins[variant]=row
                    result[#result+1]=row
                end
            else
                row={form=r.form,charge=r.charge,ids={}}
                result[#result+1]=row
            end
            row.ids[#row.ids+1]=r.id
        end
    end
    local function earlier(a,b) return book.items[a].serial<book.items[b].serial end
    for _,row in ipairs(result) do table.sort(row.ids,earlier) end
    table.sort(result,function(a,b) return earlier(a.ids[1],b.ids[1]) end)
    return result
end
return M

-- KOMP. Actor::GetLevel returns a signed short. Multiplication and all
-- derived values use wider Lua integers, including on the last valid level.
local M = { MAX_LEVEL = 32767 }

local function checkLevel(n)
    assert(math.type(n)=="integer" and n>=1 and n<=M.MAX_LEVEL,"invalid actor level")
    return n
end

function M.level(parent,face)
    assert(math.type(face)=="integer" and face>=0 and face<100,"face outside 0..99")
    local rolled=(checkLevel(parent)*face+79)//80
    return math.max(1,math.min(rolled,M.MAX_LEVEL))
end

function M.at(role,level)
    checkLevel(level)
    local a=checkLevel(role.anchor)
    -- Validate the unsigned source fields before multiplication or allocation.
    for _,key in ipairs({"health","magicka","fatigue","combat","magic","stealth"}) do
        local n=role[key]
        assert(math.type(n)=="integer" and n>=0 and n<=0xffff,key)
    end
    assert(role.health>0,"invalid health")
    local delta=2*(role.automatic and level or level-a)
    return {
        level=level,
        health=math.max(1,role.health*(2*level+3)//(2*a+3)),
        magicka=role.magicka*level//a,
        fatigue=role.fatigue*(3*level+17)//(3*a+17),
        combat=math.max(0,role.combat+delta),
        magic=math.max(0,role.magic+delta),
        stealth=math.max(0,role.stealth+delta)
    }
end

function M.creature(role,parent,face)
    return M.at(role,M.level(parent,face))
end

return M

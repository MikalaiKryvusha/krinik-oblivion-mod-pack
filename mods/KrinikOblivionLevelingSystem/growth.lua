-- KOMP spawn-time model. Quantities crossing a save boundary use decimal text.
-- An actor has one rolled level. A species supplies the parameters, never its name.
local M = {}

local function positive(n)
    if math.type(n) == "integer" and n > 0 then return tostring(n) end
    assert(type(n) == "string" and n:match("^[1-9]%d*$"), "positive integer level required")
    return n
end

-- floor((n * mul + add) / div), bounded below by zero. The factors come
-- from one source record. No conversion of a huge level to a float.
local function linear(n, mul, add, div)
    if mul == 0 then return "0" end
    if #n <= 18 then
        local x = tonumber(n)
        if x <= (math.maxinteger - math.max(0,add)) // mul then
            return tostring(math.max(0,(x*mul+add)//div))
        end
    end
    local digits, carry = {}, add
    for i = #n, 1, -1 do
        carry = carry + (n:byte(i)-48) * mul
        digits[i] = carry % 10
        carry = carry // 10
    end
    if carry < 0 then return "0" end
    local head = carry // div
    carry = carry % div
    for i = 1, #digits do
        carry = carry*10 + digits[i]
        digits[i] = string.char(48 + carry // div)
        carry = carry % div
    end
    local value = (tostring(head)..table.concat(digits)):gsub("^0+","")
    return value == "" and "0" or value
end

function M.level(parent, face)
    parent = positive(parent)
    assert(math.type(face) == "integer" and face >= 0 and face < 100, "face outside 0..99")
    return face == 0 and "1" or linear(parent,face,79,80)
end

function M.at(role, level)
    level = positive(level)
    local a = role.anchor
    for _,key in ipairs({"anchor","health","magicka","fatigue","combat","magic","stealth"}) do
        local v = role[key]
        assert(math.type(v) == "integer" and v >= 0 and v <= 0xffffffff, key)
    end
    assert(a >= 1 and role.health > 0, "missing source anchor")
    local shift = role.automatic and 0 or 2*a
    local health = linear(level,2*role.health,3*role.health,2*a+3)
    return {
        level=level,
        health=health == "0" and "1" or health,
        magicka=linear(level,role.magicka,0,a),
        fatigue=linear(level,3*role.fatigue,17*role.fatigue,3*a+17),
        combat=linear(level,2,role.combat-shift,1),
        magic=linear(level,2,role.magic-shift,1),
        stealth=linear(level,2,role.stealth-shift,1)
    }
end

function M.creature(role, parent, face)
    return M.at(role, M.level(parent,face))
end

return M

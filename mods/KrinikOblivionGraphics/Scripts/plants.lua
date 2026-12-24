-- How far shrubs, ferns and small plants are seen, the slider «Дальность кустов». [NOT-TESTED in the game, model KUMM testcases/tools/komp_plants182.lua]
-- The engine has no live number for it: foliage.CullDistanceScale is asked while plants are loaded, by a part of them, and never above 1. So each group of plants gets its own
-- distance times the slider, by the call of the engine for it, SetCullDistances. OblivionRemastered researches/132_instances.md, chapter on the weathers.
--
-- A group carries its own distance itself, no list is kept. All 1523 kinds of plants of the game have one of four distances, and the levels Low and Medium load a part of them at 0.8.
-- A number we write ends with the place of the own one in OWN, 1 to 8, so many centimetres, the numbers of the game end with 0. So a group that has been
-- unloaded, one that lies at an old address and a script that has been started anew are all read alike. A distance that is not in OWN belongs to somebody else and stays.
--
-- Trigger: the slider has come to rest, a world was entered, a holder of plants begins to play or is being made. Nothing looks at anything in between, and with the slider on 1
-- nothing works here. This game loads on a second thread, our UE4SS keeps what is made there and tells it in the game thread (30afe5ff, LuaMod.cpp from line 6669).
-- Work: `hand` or `world` calls of the engine in a frame, a call is about 16 us, so a pass over 2700 groups takes ten frames for the hand and is spread thin on a journey.
local Plants = {
    rest = 200,       -- milliseconds the slider has to stand still
    quiet = 1000,     -- milliseconds without a new holder before those of the engine are looked through: they are told of when they are made, their groups come later
    hand = 250,       -- calls in a frame after the slider has moved or a world was entered
    world = 20,       -- calls in a frame on a journey
}
local OWN = {7500, 10000, 15000, 20000, 6000, 8000, 12000, 16000}
local GROUP = "/Script/Foliage.FoliageInstancedStaticMeshComponent"
-- Two kinds of actors hold the groups. The first one belongs to the game, begins to play with a blueprint and has the grass and the ferns, the second one is the engine's, with the shrubs.
local DRESSING, FOLIAGE = "/Script/Altar.VDressingSwitcher", "/Script/Foliage.InstancedFoliageActor"

local factor = 1            -- what the player wants
local laid = 1              -- what the last pass over the whole world has brought
local holders, groups = {}, {}   -- still to be opened, still to be laid
local loop, speed, told
local resting, silent       -- the delayed calls

local function valid(o) return o and o:IsValid() end
-- A list of the engine hands its entries over wrapped, the list of a function's own answer sometimes bare.
local function bare(entry)
    local ok, o = pcall(function() return entry:get() end)
    return ok and o or entry
end
local function own(now)
    local place = now % 10
    if place > 0 then return OWN[place], place end
    for n, distance in ipairs(OWN) do if distance == now then return distance, n end end
end
-- The number a group has to have, from the one it has.
function Plants.goal(now, x)
    local distance, place = own(now)
    if not distance then return now end
    return x == 1 and distance or math.floor(distance * x / 10 + 0.5) * 10 + place
end

local function step()
    local left = speed
    while left > 0 do
        local group = table.remove(groups)
        if group then
            if valid(group) then
                local now = group.InstanceEndCullDistance
                local to = Plants.goal(now, factor)
                if to ~= now then
                    group:SetCullDistances(group.InstanceStartCullDistance, to)
                    left = left - 1
                else
                    left = left - 0.1
                end
            end
        else
            local holder = table.remove(holders)
            if not holder then
                CancelDelayedAction(loop)
                loop = nil
                return
            end
            if valid(holder) then
                for _, entry in ipairs(holder:K2_GetComponentsByClass(StaticFindObject(GROUP))) do groups[#groups + 1] = bare(entry) end
                left = left - 1
            end
        end
    end
end
local function run(calls)
    speed = loop and math.max(speed, calls) or calls
    loop = loop or LoopInGameThreadAfterFrames(1, function()
        local ok, err = pcall(step)
        -- A group that refuses is left as it is, the pass goes on to its end. One line for a pass, not one for each group.
        if ok or told then return end
        told = true
        print("[KrinikOblivionGraphics] plants: " .. tostring(err) .. "\n")
    end)
end
local function look(kind)
    local engine, found = FindFirstOf("GameEngine"), {}
    local world = valid(engine) and valid(engine.GameViewport) and engine.GameViewport.World
    if not valid(world) then return end
    StaticFindObject("/Script/Engine.Default__GameplayStatics"):GetAllActorsOfClass(world, StaticFindObject(kind), found)
    for _, entry in ipairs(found) do holders[#holders + 1] = bare(entry) end
end
local function everything()
    laid, told, holders, groups = factor, nil, {}, {}
    look(DRESSING)
    look(FOLIAGE)
    run(Plants.hand)
end

-- The slider. A pull gives a number at every step, the world gets the one the hand rests on.
function Plants.set(x)
    factor = x
    if factor == laid then return end
    resting = resting or MakeActionHandle()
    RetriggerableExecuteInGameThreadWithDelay(resting, Plants.rest, function() if factor ~= laid then everything() end end)
end
-- A world has been entered, its plants have the distances of the game.
function Plants.enter() if factor ~= 1 then everything() end end
-- A holder of the engine is being made. A cell can take long to come, so a holder of the game that begins to play in it asks for this look once more.
function Plants.coming()
    if factor == 1 then return end
    silent = silent or MakeActionHandle()
    RetriggerableExecuteInGameThreadWithDelay(silent, Plants.quiet, function()
        if factor == 1 then return end
        look(FOLIAGE)
        run(Plants.world)
    end)
end
-- A holder of the game begins to play.
function Plants.arrive(holder)
    if factor == 1 then return end
    holders[#holders + 1] = holder
    run(Plants.world)
    Plants.coming()
end
return Plants

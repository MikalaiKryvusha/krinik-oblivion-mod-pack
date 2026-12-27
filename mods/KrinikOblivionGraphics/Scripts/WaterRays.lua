-- Reflections in the water by hardware rays, a row of the Graphics page, off by default. KUMM plan 143.
-- The game takes the reflection from the finished picture. What the bow covers or what lies beyond the edge of the screen
-- is missing in the water. With the option on, rays look for it in the world itself and the picture is not used.
-- Numbers and the way to them: researches/132_instances.md, «water by hardware rays». [TESTED: 2026-12-27 · build 39 in the game,
-- KUMM testcases/reports/2026-12-27_komp_perf210.md. Build 40, a question to the card that breaks off, is tested without the game alone]
local M = {}
-- The game keeps the choice under this name among its saved settings. The engine does not know it.
M.key = "KrinikOblivionGraphics.WaterRays"
local rays = "r.Lumen.HardwareRayTracing"
-- The player's own switch of the game for the whole light, the row «Lumen Hardware RT».
local own = "Altar.GraphicsOptions.EnableHardwareRaytracing"
local level = "Altar.GraphicsOptions.ReflectionQuality"
local R, S, G = "r.Lumen.Reflections.", "r.LumenScene.", "r.RayTracing.Geometry."
local reflections = {
    {R.."Allow",1},                       -- 0 on the two lower levels of reflection quality
    {R.."ScreenTraces",0}, {R.."DistantScreenTraces",0}, {R.."SampleSceneColorAtHit",0},
    {rays..".LightingMode",2},            -- material and light where the ray hits, otherwise far forests are black
    {R.."DownsampleFactor",2}, {R.."MaxRoughnessToTrace",0.1}, {R.."MaxRoughnessToTraceForFoliage",0},
    -- 1.3 km hold the true land, 3 km the far shore of a river and the mountains. Four times the length, or a ray ends before them.
    {"r.RayTracing.Culling.Radius",300000}, {"r.Lumen.TraceDistanceScale",4},
    -- A tree is smaller than the 2 degrees of the game from 700 m on and would be left out.
    {G.."InstancedStaticMeshes.CullClusterRadius",150000}, {G.."InstancedStaticMeshes.CullAngle",1},
    {"r.RayTracing.AsyncBuild",1}, {R.."AsyncCompute",1}, {G.."Landscape.FractionalLODUpdateThreshold",0.5},
}
-- Five other parts of the light follow the common switch by themselves. The water does not need them, they stay as they are.
local others = {}
for _,part in ipairs({"r.Lumen.ScreenProbeGather.", S.."DirectLighting.", S.."Radiosity.", "r.Lumen.RadianceCache.", "r.Lumen.TranslucencyVolume."}) do
    others[#others+1]={part.."HardwareRayTracing",0}
end
-- Rays see simplified trees, and 25 of 44 kinds have lost their leaves in them. OblivionPerfFix puts them back while a tree loads,
-- RayTracedLeavesFix, 2.1.0 on. Up to build 38 the rays got the true trees instead, r.RayTracing.Nanite.Mode 1: the same speed, 0.6 to
-- 1.4 GB more of the card, KUMM testcases/reports/2026-12-27_komp_perf210.md.
-- What a level of reflection quality writes itself, Scalability.ini of game 1.512. The two lower ones leave the other two names alone.
local levels = {
    [0]={{R.."Allow",0}}, [1]={{R.."Allow",0}},
    [2]={{R.."Allow",1},{R.."DownsampleFactor",2},{R.."MaxRoughnessToTraceForFoliage",0.2}},
    [3]={{R.."Allow",1},{R.."DownsampleFactor",1},{R.."MaxRoughnessToTraceForFoliage",0.4}},
}
-- The video driver hung twice when the ray world was changed under running rays, with the true trees of those days. Every change still
-- happens between two pauses without rays. Frames, the menu may be open.
local pause = 30

local goal, on, busy, able = false, false, false, nil
local late = false -- a level was chosen or a new world came while the switch was at work
local before, light = {}, 0

local function log(text) print("[KrinikOblivionGraphics] water by rays: "..text.."\n") end
local function system() return StaticFindObject("/Script/Engine.Default__KismetSystemLibrary") end
local function get(name) return system():GetConsoleVariableFloatValue(name) end
local function set(name, value)
    system():ExecuteConsoleCommand(FindFirstOf("Engine"),name.." "..("%.6g"):format(value),nil,true)
end
local function write(list)
    for _,row in ipairs(list) do
        if before[row[1]]==nil then before[row[1]]=get(row[1]) end
        set(row[1],row[2])
    end
end
local step, restore
local was = 0       -- the rays as they are without the water: they may be the player's own light. A way that fails gives them back
local mine = false  -- the rays run for the water alone
local torn = false  -- a way failed and its writes could not be taken back either, so «off» has to try once more
local function try(fn, ...)
    local ok,err=pcall(fn,...)
    if not ok then log(tostring(err)) end
    return ok
end
-- The rays have to stand still when their world changes, that hung the video driver twice. Within the pause the player may give the light
-- of the game over to rays, its page writes the variable at once. Then they go off again and the pause begins anew.
-- KUMM testcases/reports/2026-12-25_komp050_review3.md, finding 2.
local function quiet(frames, fn)
    ExecuteInGameThreadAfterFrames(frames,function()
        local asked,run=pcall(get,rays)
        if asked and run==0 then return fn() end
        try(function()
            if get(own)~=0 then was=1 end
            set(rays,0)
        end)
        quiet(pause,fn)
    end)
end
-- A way that breaks off in the middle has written a part of its values. They go back as with «off», between two pauses without rays.
-- KUMM testcases/reports/2026-12-25_komp050_review2.md, finding 1.
local function after(wait, fn)
    wait(pause,function()
        if try(fn) then return end
        local failed=goal
        busy=true
        try(set,rays,0)
        quiet(pause,function()
            torn=not try(restore)
            if not torn then on,mine=false,false end
            ExecuteInGameThreadAfterFrames(pause,function()
                busy=false
                try(set,rays,was)
                -- Another choice came meanwhile. The same one is not tried again by itself.
                if goal~=failed then step() end
            end)
        end)
    end)
end

-- The game answers «no» on every card while the variable is 0, so it is asked with 1. Both changes fall into one frame.
-- nil: the question broke off and the card has said nothing, the next one asks anew. Only an answer is kept. KUMM bug 315.
local function capable()
    if able~=nil then return able end
    local was=get(rays)
    if was==0 then set(rays,1) end
    local asked,answer=pcall(function()
        return StaticFindObject("/Script/Altar.Default__VDebugGraphicsSettingWidget"):IsHardwareRayTracingSupportedByHardware()
    end)
    if was==0 and not try(set,rays,0) then set(rays,0) end      -- left at 1 it would pass for the light of the player
    if not asked then log("the game did not say whether the video card traces rays: "..tostring(answer)) return nil end
    able=answer==true
    log("the video card "..(able and "traces rays" or "does not trace rays").." ("..tostring(answer)..")")
    return able
end

-- Beyond the loaded land the game draws one coarse copy for 508 m, and rays keep it for hits farther than a near ray reaches. Under
-- a far forest the water showed the sky instead of the shore, and snow mountains were missing. As near ones the drawn copies are seen,
-- and those the game hides under the true land leave the ray world, they had made far water brown.
-- One pass over about 225 pieces, at a click and when a new world came. Called without rays only. Returns how many were changed.
local function land(near, count)
    local class,changed=StaticFindObject("/Script/Engine.StaticMeshComponent"),0
    for _,copy in ipairs(FindAllOf("WorldPartitionHLOD") or {}) do
        local mesh=copy:IsValid() and copy:GetComponentByClass(class)
        if mesh and mesh:IsValid() and mesh.bRayTracingFarField==near then
            changed=changed+1
            if not count then
                mesh.bRayTracingFarField=not near
                -- Twice within one frame: the picture stays, the model enters the world of the rays anew.
                local shown=mesh.bVisible
                mesh:SetVisibility(not shown,false)
                mesh:SetVisibility(shown,false)
            end
        end
    end
    return changed
end

function restore()
    for name,value in pairs(before) do set(name,value) end
    land(false)
    -- The level may have changed since then.
    for _,row in ipairs(levels[math.floor(get(level)+0.5)] or {}) do set(row[1],row[2]) end
end

function step()
    if busy or on==goal and not torn then return end
    local want,began=goal,os.clock()
    was=mine and (get(own)~=0 and 1 or 0) or get(rays)
    set(rays,0)
    busy=true
    after(quiet,function()
        light=get(own)
        if want then
            write(reflections)
            land(true)
            if light==0 then write(others) end
        else
            restore()
        end
        after(ExecuteInGameThreadAfterFrames,function()
            if want or light~=0 then set(rays,1) end
            on,busy,mine,torn=want,false,want and light==0,false
            log(("%s, reflection level %d, light by rays %d, %.2f s of work and waiting"):format(want and "on" or "off",get(level),light,os.clock()-began))
            if late then late=false M.follow() M.world() end
            step()
        end)
    end)
end

-- true: the choice stands. false: the card has no rays, nil: the game did not say, with both everything stays as it was.
function M.choose(value)
    if value then
        local card=capable()
        if not card then return card end
    end
    goal=value
    step()
    return true
end

-- After a door, a journey or a load. A new world brings new copies of the land, then the way is gone once more, as for «on».
function M.world()
    if busy then late=true return end
    if not on then return end
    local began=os.clock()
    local new=land(true,true)
    if new==0 then return end
    log(("%d far pieces of land are new, %.1f ms to find them"):format(new,(os.clock()-began)*1000))
    on=false
    step()
end

-- After a quality level or the light of the game was changed on the page.
function M.follow()
    if busy then late=true return end
    if next(before)==nil then return end
    if on and (get(own)~=light or get(rays)==0) then
        -- The whole light went over to rays or came back. The five parts get their own values first, then the way begins anew.
        for _,row in ipairs(others) do
            if before[row[1]]~=nil then set(row[1],before[row[1]]) end
        end
        on=false
        step()
    elseif on then
        write(reflections)
    else
        for _,row in ipairs(levels[math.floor(get(level)+0.5)] or {}) do set(row[1],row[2]) end
    end
end

return M

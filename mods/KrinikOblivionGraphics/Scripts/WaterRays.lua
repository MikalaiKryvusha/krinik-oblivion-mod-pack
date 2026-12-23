-- Reflections in the water by hardware rays, a row of the Graphics page, off by default. KUMM plan 143.
-- The game takes the reflection from the finished picture. What the bow covers or what lies beyond the edge of the screen
-- is missing in the water. With the option on, rays look for it in the world itself and the picture is not used.
-- Numbers and the way to them: researches/132_instances.md, «water by hardware rays». [TESTED: 2026-12-23 · KUMM testcases/reports/2026-12-23_komp_water_switch.md]
local M = {}
-- The game keeps the choice under this name among its saved settings. The engine does not know it.
M.key = "KrinikOblivionGraphics.WaterRays"
local rays = "r.Lumen.HardwareRayTracing"
-- The player's own switch of the game for the whole light, the row «Lumen Hardware RT».
local own = "Altar.GraphicsOptions.EnableHardwareRaytracing"
local level = "Altar.GraphicsOptions.ReflectionQuality"
local R, S, G, N = "r.Lumen.Reflections.", "r.LumenScene.", "r.RayTracing.Geometry.", "r.RayTracing.Nanite."
local reflections = {
    {R.."Allow",1},                       -- 0 on the two lower levels of reflection quality
    {R.."ScreenTraces",0}, {R.."DistantScreenTraces",0}, {R.."SampleSceneColorAtHit",0},
    {rays..".LightingMode",2},            -- material and light where the ray hits, otherwise far forests are black
    {R.."DownsampleFactor",2}, {R.."MaxRoughnessToTrace",0.1}, {R.."MaxRoughnessToTraceForFoliage",0},
    {"r.RayTracing.Culling.Radius",130000}, -- as far as the true land is loaded, behind it the water turns brown
    {"r.RayTracing.AsyncBuild",1}, {R.."AsyncCompute",1}, {G.."Landscape.FractionalLODUpdateThreshold",0.5},
}
-- Five other parts of the light follow the common switch by themselves. The water does not need them, they stay as they are.
local others = {}
for _,part in ipairs({"r.Lumen.ScreenProbeGather.", S.."DirectLighting.", S.."Radiosity.", "r.Lumen.RadianceCache.", "r.Lumen.TranslucencyVolume."}) do
    others[#others+1]={part.."HardwareRayTracing",0}
end
-- Rays see simplified trees, and 25 of 44 kinds have lost their leaves in them. So they get the true ones in a coarse form. The
-- limit comes first: without it the card builds everything in one frame. The mode is never set back before the exit of the game.
local meshes = {{N.."CutError",40}, {N.."MaxBuiltPrimitivesPerFrame",43000}, {N.."Mode",1}, {N.."ForceUpdateVisible",1}}
-- What a level of reflection quality writes itself, Scalability.ini of game 1.512. The two lower ones leave the other two names alone.
local levels = {
    [0]={{R.."Allow",0}}, [1]={{R.."Allow",0}},
    [2]={{R.."Allow",1},{R.."DownsampleFactor",2},{R.."MaxRoughnessToTraceForFoliage",0.2}},
    [3]={{R.."Allow",1},{R.."DownsampleFactor",1},{R.."MaxRoughnessToTraceForFoliage",0.4}},
}
-- With true meshes the video driver hung twice when the ray world was changed under running rays. So every change happens
-- between two pauses without rays. Frames, the menu may be open.
local pause = 30

local goal, on, busy, ready, able = false, false, false, false, nil
local late = false -- a level was chosen while the switch was at work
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
local function after(frames, fn)
    ExecuteInGameThreadAfterFrames(frames,function()
        local ok,err=pcall(fn)
        if not ok then busy=false log(tostring(err)) end
    end)
end

-- The game answers «no» on every card while the variable is 0, so it is asked with 1. Both changes fall into one frame.
local function capable()
    if able~=nil then return able end
    local was=get(rays)
    if was==0 then set(rays,1) end
    local asked,answer=pcall(function()
        return StaticFindObject("/Script/Altar.Default__VDebugGraphicsSettingWidget"):IsHardwareRayTracingSupportedByHardware()
    end)
    if was==0 then set(rays,0) end
    able=asked and answer==true
    log("the video card "..(able and "traces rays" or "does not trace rays").." ("..tostring(answer)..")")
    return able
end

local function restore()
    for name,value in pairs(before) do set(name,value) end
    -- The level may have changed since then.
    for _,row in ipairs(levels[math.floor(get(level)+0.5)] or {}) do set(row[1],row[2]) end
end

local function step()
    if busy or on==goal then return end
    busy=true
    local want,began=goal,os.clock()
    set(rays,0)
    after(pause,function()
        light=get(own)
        if want then
            if not ready then
                for _,row in ipairs(meshes) do set(row[1],row[2]) end
                ready=true
            end
            write(reflections)
            if light==0 then write(others) end
        else
            restore()
        end
        after(pause,function()
            if want or light~=0 then set(rays,1) end
            on,busy=want,false
            log(("%s, reflection level %d, light by rays %d, %.2f s of work and waiting"):format(want and "on" or "off",get(level),light,os.clock()-began))
            if late then late=false M.follow() end
            step()
        end)
    end)
end

-- true: the choice stands. false: the card has no rays, everything stays as it was.
function M.choose(value)
    if value and not capable() then return false end
    goal=value
    step()
    return true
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

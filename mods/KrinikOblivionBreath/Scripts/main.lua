-- KrinikOblivionBreath, build 2. UE4SS 4.0, game-thread events only. [NOT-TESTED] in game, KUMM bugs/336_komp_breath_black_squares.md.
-- The steam of hot food, white and soft. The fog of build 1, NS_se09breathactivate_vfx_Idle, painted black and grey plates.
-- The steam needs seconds to grow, so every breath starts WARM steps of a sixtieth old.
local CLOUD = "/Game/Art/FX/Environment/NS_WispySmoke_Food"
local WARM, SIZE, EMIT, LIFE = 40, 0.8, 700, 2200
local DROPS = "/Game/Art/FX/Environment/NS_Static_DrippingWater_01"
local PERIOD, RADIUS, LIMIT = 3200, 1200, 6
local statistics = {snow=0, rain=0, storm=0, pulses=0, queries=0, breath=0, wet=0, faults=0}
local warned, hooks = {}, {}
local function log(s) print("[KrinikOblivionBreath] " .. s .. "\n") end
local function warn(tag, message)
    statistics.faults = statistics.faults + 1
    if not warned[tag] then
        warned[tag] = true
        log(tag .. ": " .. tostring(message))
    end
end
local function safe(tag, fn, ...)
    local ok, result = pcall(fn, ...)
    if ok then return result end
    warn(tag, result)
end
local function valid(obj) return obj and obj:IsValid() end
local function same(a, b)
    return valid(a) and valid(b) and a:GetAddress() == b:GetAddress()
end
local function dispose(c)
    if valid(c) then c:K2_DestroyComponent(c) end
end
local function clear(batch)
    for _, c in ipairs(batch) do safe("detach", dispose, c) end
end

local function fresh()
    return {clouds={}, drops={}, snow=false, rain=false, storm=false, water=false}
end
local state = fresh()
local function reset()
    local old = state
    state = fresh()
    clear(old.clouds)
    clear(old.drops)
    if old.ready then
        log(("callbacks snow=%d rain=%d storm=%d pulses=%d queries=%d breath=%d wet=%d faults=%d")
            :format(statistics.snow, statistics.rain, statistics.storm, statistics.pulses,
                    statistics.queries, statistics.breath, statistics.wet, statistics.faults))
    end
end
local function later(s, delay, fn)
    ExecuteInGameThreadWithDelay(delay, function()
        if state == s then safe("delayed", fn, s) end
    end)
end

-- Own only spawned components. A late stop never acts on a replacement batch.
local function expire(s, key, emit, lifetime)
    local batch = s[key]
    if #batch == 0 then return end
    later(s, emit, function()
        if batch ~= s[key] then return end
        for _, c in ipairs(batch) do
            safe("stop", function() if valid(c) then c:Deactivate() end end)
        end
    end)
    later(s, lifetime, function()
        if batch ~= s[key] then return end
        s[key] = {}
        clear(batch)
    end)
end
local function asset(s, path)
    if valid(s[path]) then return s[path] end
    local full = path .. "." .. path:match("[^/]+$")
    local value = StaticFindObject(full)
    if not valid(value) then value = LoadAsset(full) end
    if not valid(value) then warn(path, "asset unavailable") return end
    s[path] = value
    return value
end

local function alive(p)
    if not valid(p) or p.bHidden or p:IsDead() then return false end
    local paired = p.OblivionActorStatePairingComponent
    if valid(paired) and paired.bIsSwimming then return false end
    if p:IsA("/Script/Altar.VPairedCharacter") then
        local dock = p.DockingPairingComponent
        if valid(dock) then
            local mode = dock:GetSitSleepState()
            if mode >= 6 and mode <= 10 then return false end
        end
    end
    return true
end
local function socket(mesh, choices)
    if not valid(mesh) then return end
    for _, key in ipairs(choices) do
        local bone = FName(key)
        if mesh:DoesSocketExist(bone) then return bone end
    end
end
local function tune(c, wet)
    if wet then
        c:SetVariableBool(FName("User.WaterRipple_Enabled"), false)
        c:SetVariableFloat(FName("User.WaterSplash_Size_Scale"), 0)
        c:SetVariableFloat(FName("User.WaterSplash_Drops_Size_Scale"), 0)
        c:SetVariableFloat(FName("User.WaterDrop_Size_Scale"), 0.32)
        c:SetVariableFloat(FName("User.WaterDrop_LoopDelay_Min"), 0.20)
        c:SetVariableFloat(FName("User.WaterDrop_LoopDelay_Max"), 0.55)
    else
        c:SetRelativeScale3D({X=SIZE,Y=SIZE,Z=SIZE})
    end
    c:Activate(true)
    if not wet then c:AdvanceSimulation(WARM, 1/60) end
end
local function attach(s, p, wet)
    if not alive(p) then return end
    local human = p:IsA("/Script/Altar.VPairedCharacter")
    if not human and not p:IsHorse() then return end
    local mesh = p.Mesh
    local bone
    if wet then
        bone = socket(mesh, human and {"spine_05","spine_04"} or {"Spine3_M","Spine2_M"})
    else
        bone = socket(mesh, human and {"head","Head_Socket"} or {"mouthStart_M","Head_M"})
    end
    if not bone then warn("socket", "no compatible attachment") return end
    local system = asset(s, wet and DROPS or CLOUD)
    if not valid(system) or state ~= s then return end
    local lib = StaticFindObject("/Script/Niagara.Default__NiagaraFunctionLibrary")
    if not valid(lib) then warn("Niagara","library unavailable") return end
    local offset = {X=0,Y=0,Z=0}
    if not wet and human then offset = {X=0,Y=12,Z=-3} end
    local c = lib:SpawnSystemAttached(system, mesh, bone, offset, {Pitch=0,Yaw=0,Roll=0},
                                      0, true, false, 0, true)
    if not valid(c) then return end
    local ok, err = pcall(tune, c, wet)
    if not ok or state ~= s then
        safe("rollback", dispose, c)
        if not ok then warn("parameters",err) end
        return
    end
    local batch = wet and s.drops or s.clouds
    batch[#batch+1] = c
    local key = wet and "wet" or "breath"
    statistics[key] = statistics[key] + 1
end

-- One local collision query per breath, no world enumeration. The mount
-- can have collision disabled while ridden, so include it independently.
local function nearby(s, hero)
    local pos = hero:K2_GetActorLocation()
    local seen = {[hero:GetAddress()]=true}
    local group = {}
    local function consider(p)
        if not valid(p) or seen[p:GetAddress()] then return end
        seen[p:GetAddress()] = true
        if not alive(p) or not (p:IsA("/Script/Altar.VPairedCharacter") or p:IsHorse()) then return end
        local x = p:K2_GetActorLocation()
        local d = (x.X-pos.X)^2 + (x.Y-pos.Y)^2 + (x.Z-pos.Z)^2
        if d <= RADIUS*RADIUS then group[#group+1] = {pawn=p,d=d} end
    end
    safe("mount", function() consider(hero:GetHorse()) end)
    safe("overlap", function()
        local lib = StaticFindObject("/Script/Engine.Default__KismetSystemLibrary")
        local class = StaticFindObject("/Script/Altar.VPairedPawn")
        if not valid(lib) or not valid(class) then return end
        local out = {}
        statistics.queries = statistics.queries + 1
        lib:SphereOverlapActors(hero,pos,RADIUS,{2},class,{},out)
        -- The array holds wrappers, the actor comes by get().
        for _, e in ipairs(out) do safe("candidate", function() consider(e:get()) end) end
    end)
    table.sort(group,function(a,b) return a.d < b.d end)
    for i=1,math.min(#group,LIMIT) do safe("nearby",attach,s,group[i].pawn,false) end
end

local function player(s)
    if not s.ready or not valid(s.pc) then return end
    local hero = s.pc:K2_GetPawn()
    if not valid(hero) or not hero:IsA("/Script/Altar.VOblivionPlayerCharacter") then return end
    local world = hero:GetWorld()
    if not valid(world) then return end
    local level = world:GetFName():ToString()
    if level == "L_PersistentDungeon" or level == "L_SeamlessTransition" then return end
    if not world:GetFullName():find("/Game/Maps/World/",1,true) then return end
    return hero, level
end

local function pulse(s)
    s.pending = false
    local hero, level = player(s)
    if not hero or not (s.snow or level=="L_BrumaWorld" or level=="L_PalePassWorld") then
        clear(s.clouds)
        s.clouds = {}
        return
    end
    statistics.pulses = statistics.pulses + 1
    s.pending = true
    later(s, PERIOD, pulse)
    if s.water or not alive(hero) then return end
    local gameplay = StaticFindObject("/Script/Engine.Default__GameplayStatics")
    if valid(gameplay) and gameplay:IsGamePaused(hero) then return end
    if #s.clouds ~= 0 then return end
    safe("hero",attach,s,hero,false)
    safe("pawns",nearby,s,hero)
    expire(s,"clouds",EMIT,LIFE)
end
local function request(s)
    if s.ready and not s.pending then
        s.pending = true
        later(s,100,pulse)
    end
end
local function drip(s)
    if not s.ready or s.wetting or #s.drops>0 then return end
    s.wetting = true
    local attempts = 0
    local function try()
        s.wetting = false
        local hero = player(s)
        if not hero or s.water or s.rain or s.storm then return end
        -- The exit notification may precede the paired swimming flag.
        local pair = hero.OblivionActorStatePairingComponent
        if valid(pair) and pair.bIsSwimming and attempts < 2 then
            attempts = attempts + 1
            s.wetting = true
            later(s,350,try)
            return
        end
        safe("drops",attach,s,hero,true)
        expire(s,"drops",3400,5100)
    end
    later(s,350,try)
end
local function weather(kind, value, initial)
    if type(value) ~= "number" or value ~= value then return end
    if not initial then statistics[kind] = statistics[kind]+1 end
    local s = state
    if not s.ready then return end
    local on = value > (s[kind] and 0.01 or 0.03)
    if on == s[kind] then return end
    s[kind] = on
    if kind=="snow" then
        request(s)
    elseif not on and not s.rain and not s.storm then
        drip(s)
    end
end

local function bind(path, fn)
    if hooks[path] then return end
    local ok,err = pcall(RegisterHook,path,function(...)
        safe(path,fn,...)
    end)
    if ok then hooks[path]=true else warn(path,err) end
end
local function water(ctx, entered)
    local s=state
    if not s.ready or not valid(s.pc) or not same(ctx:get(),s.pc:K2_GetPawn()) or s.water==entered then return end
    s.water=entered
    if entered then
        clear(s.clouds)
        clear(s.drops)
        s.clouds,s.drops={},{}
    else
        drip(s)
        request(s)
    end
end
local function wet(ctx) water(ctx,true) end
local function dry(ctx) water(ctx,false) end
local function ready(s)
    local pc = FindFirstOf("BP_AltarPlayerController_C")
    if not valid(pc) or not pc:IsLocalPlayerController() or not valid(pc:K2_GetPawn()) then
        s.tries = (s.tries or 0)+1
        if s.tries<4 then later(s,750,ready) end
        return
    end
    s.pc,s.ready=pc,true
    local bp="/Game/Dev/PlayerBlueprints/BP_OblivionPlayerCharacter.BP_OblivionPlayerCharacter_C:"
    bind(bp.."OnEnterWaterSurface",wet)
    bind(bp.."OnExitWaterSurface",dry)
    local hero = pc:K2_GetPawn()
    local pair = hero.OblivionActorStatePairingComponent
    s.water = valid(pair) and pair.bIsSwimming or false
    -- A load may start in a steady storm, before the next intensity change.
    local sky = FindFirstOf("BP_WeatherControl_C")
    if valid(sky) and same(sky:GetWorld(),hero:GetWorld()) then
        weather("snow",sky["Snow Intensity"],true)
        weather("rain",sky["Rain Intensity"],true)
        weather("storm",sky["Thunderstorm Intensity"],true)
    end
    request(s)
end
local function load()
    reset()
    later(state,500,ready)
end
for method, key in pairs({SetRainIntensity="rain",SetSnowIntensity="snow",SetThunderstormIntensity="storm"}) do
    bind("/Script/Altar.VWeatherAudioPlayer:"..method,function(_,intensity) weather(key,intensity:get()) end)
end
bind("/Script/Engine.PlayerController:ClientRestart",load)
bind("/Script/Altar.VLevelChangeData:OnFadeToBlackBeginEventReceived",reset)
bind("/Script/Altar.VLevelChangeData:OnFadeToGameBeginEventReceived",load)
bind("/Script/Altar.VEnhancedAltarPlayerController:OnLoadFinished",load)
ExecuteInGameThread(load)
log("registration attempted")
return statistics

-- KrinikOblivionBreath. UE4SS 4.0, game-thread events only.
-- Live coverage and limits: KUMM testcases/reports/2027-01-01_coord58.md, 2027-01-01_coord61.md and bug 336.
-- The native cloud has a room-sized spawn volume by default. Confine it
-- to a mouth and let the existing particles disperse after emission stops.
local CLOUD = "/Game/Art/FX/Environment/NS_Static_GasCloud_01"
-- Puffs live 3.1 s and ignore a change of colour once they are born. Ending the
-- component earlier cuts them off in one frame, bug 336, so LIFE outlasts the last one.
local EMIT, LIFE = 520, 3900
local PERSON = {reach=19, down=3, size=0.095, rate=15, warm=20}
local FIRST = {reach=65, down=15, size=0.12, rate=28, warm=30}
local HORSE = {reach=9, down=5, size=0.145, rate=22, warm=25}
local NOSE = "facial_c_skin_nosetip_jnt"
local FALL = 72
local DROPS = "/Game/Art/FX/Environment/NS_Static_DrippingWater_01"
local PERIOD, RADIUS, LIMIT = 4000, 1200, 6
-- The system also holds one still veil, born with it and gone with it. Born unseen it
-- never shows. The puffs born after it take the colour of their moment, up to DENSE.
local SWELL, STEP, DENSE = 8, 50, 1.6
local function colour(alpha) return {R=0.90,G=0.96,B=1,A=alpha} end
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
        if mesh:DoesSocketExist(bone) then return bone, key end
    end
end
local function tune(c, puff)
    if not puff then
        c:SetVariableBool(FName("User.WaterRipple_Enabled"), false)
        c:SetVariableFloat(FName("User.WaterSplash_Size_Scale"), 0)
        c:SetVariableFloat(FName("User.WaterSplash_Drops_Size_Scale"), 0)
        c:SetVariableFloat(FName("User.WaterDrop_Size_Scale"), 0.32)
        c:SetVariableFloat(FName("User.WaterDrop_Emissive_add"), 0.18)
        c:SetVariableVec3(FName("User.WaterDrop_SourcePos"), {X=0,Y=0,Z=FALL})
        c:SetVariableFloat(FName("User.WaterDrop_LoopDelay_Min"), 0.16)
        c:SetVariableFloat(FName("User.WaterDrop_LoopDelay_Max"), 0.31)
    else
        c:SetVariableVec3(FName("User.SystemLocation"), {X=8,Y=8,Z=4})
        c:SetVariableLinearColor(FName("User.SystemMainColor"), colour(0))
        c:SetVariableFloat(FName("User.SystemSize"), puff.size)
        c:SetVariableFloat(FName("User.SystemSpawnRate"), puff.rate)
    end
    c:Activate(true)
    if puff then c:AdvanceSimulation(puff.warm, 1/60) end
end
local function attach(s, p, wet)
    if not alive(p) then return end
    local human = p:IsA("/Script/Altar.VPairedCharacter")
    if not human and not p:IsHorse() then return end
    local mesh = p.Mesh
    local bone, puff, key
    if wet then
        bone = socket(mesh, {"hand_r_anchor","hand_r","spine_05","spine_04"})
    elseif human then
        bone = socket(mesh, {"head","Head_Socket"})
        -- The cloud fades near the eye. Only the player's own first-person
        -- view needs a longer reach, below the crosshair.
        puff = same(p,s.pc:K2_GetPawn()) and s.pc.POV == 0 and FIRST or PERSON
    else
        bone, key = socket(mesh, {NOSE,"mouthStart_M","Head_M"})
        puff = HORSE
    end
    if not bone then warn("socket", "no compatible attachment") return end
    local system = asset(s, wet and DROPS or CLOUD)
    if not valid(system) or state ~= s then return end
    local lib = StaticFindObject("/Script/Niagara.Default__NiagaraFunctionLibrary")
    if not valid(lib) then warn("Niagara","library unavailable") return end
    -- KeepWorldPosition converts the initial world point to the socket's axes.
    -- For dripping water the origin is the bottom of the fall, not the source.
    local pos = mesh:GetSocketLocation(bone)
    local dir = wet and p:GetActorRightVector() or p:GetActorForwardVector()
    local reach, down = wet and 4 or puff.reach, wet and FALL or puff.down
    if puff == HORSE and key ~= NOSE then
        reach, down = 51, 24
    end
    local offset = {X=pos.X+reach*dir.X,Y=pos.Y+reach*dir.Y,Z=pos.Z-down}
    local c = lib:SpawnSystemAttached(system, mesh, bone, offset, {Pitch=0,Yaw=0,Roll=0},
                                      1, true, false, 0, true)
    if not valid(c) then return end
    local ok, err = pcall(tune, c, puff)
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

local function swell(s)
    local batch = s.clouds
    if #batch == 0 then return end
    for i=1,SWELL do
        later(s, i*STEP, function()
            if batch ~= s.clouds then return end
            local shade = colour(DENSE*i/SWELL)
            for _, c in ipairs(batch) do
                safe("swell", function() if valid(c) then c:SetVariableLinearColor(FName("User.SystemMainColor"), shade) end end)
            end
        end)
    end
end
local function emitClouds(s,hero)
    safe("hero",attach,s,hero,false)
    safe("pawns",nearby,s,hero)
    swell(s)
    expire(s,"clouds",EMIT,LIFE)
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
    -- Include the overlap and all Niagara setup. Report on existing events
    -- only, never schedule work solely to gather timing.
    local start = os.clock()
    emitClouds(s,hero)
    local now = os.clock()
    local ms = (now-start)*1000
    s.since = s.since or start
    s.calls = (s.calls or 0)+1
    s.total = (s.total or 0)+ms
    s.worst = math.max(s.worst or 0,ms)
    if now-s.since >= 60 then
        log(("cloud setup calls=%d total_ms=%.3f worst_ms=%.3f faults=%d")
            :format(s.calls,s.total,s.worst,statistics.faults))
        s.since,s.calls,s.total,s.worst = now,0,0,0
    end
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

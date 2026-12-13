-- Phase changes and local diagnostic breadcrumbs. No ticks, full actor scans or clock writes.
local source = debug.getinfo(1,"S").source:gsub("^@",""):gsub("/","\\")
local scripts = assert(source:match("^(.*)\\[^\\]+$"))
local win = scripts .. "\\..\\..\\..\\..\\"
local update, reason = package.loadlib(scripts .. "\\stage.dll","update")
local reload = package.loadlib(scripts .. "\\stage.dll","reload")
local trace = win .. "KrinikOblivionSession.log"
local function rotate()
    local f = io.open(trace,"rb")
    if not f then return end
    f:close()
    os.remove(trace .. ".2")
    os.rename(trace .. ".1",trace .. ".2")
    os.rename(trace,trace .. ".1")
end
local function write(message)
    local f=io.open(trace,"ab")
    if not f then return end
    f:write(os.date("%Y-%m-%d %H:%M:%S "),message,"\r\n")
    f:close()
end
rotate()
local plugins=io.open(win .. "..\\..\\Content\\Dev\\ObvData\\Data\\Plugins.txt","rb")
write("start " .. (update and "stage=ready" or tostring(reason)))
if plugins then
    write("plugins " .. plugins:read("a"):gsub("[\r\n]+"," | "))
    plugins:close()
end

local player, clock
local function context()
    if not player or not player:IsValid() then player=FindFirstOf("VAltarPlayerController") end
    if not player or not player:IsValid() then return "no-player" end
    local pawn=player:GetPlayerCharacter()
    if not pawn or not pawn:IsValid() then return "no-pawn" end
    if not clock or not clock:IsValid() then clock=FindFirstOf("ATMSubsystem") end
    local hour=clock and clock:IsValid() and clock:GetTime() or -1
    local p=pawn:K2_GetActorLocation()
    return string.format("world=%s xyz_cm=%.0f,%.0f,%.0f hour=%.3f",pawn:GetFullName():match("([^/]+):") or "?",p.X,p.Y,p.Z,hour)
end

local lastReport, pendingLoad
local queued, last, lastAt, total, worst = false, nil, 0, 0, 0
local function event(key)
    if key=="map" or key=="VLevelChangeData:OnFadeToGameBegin" then pendingLoad=true end
    if queued then return end
    queued=true
    ExecuteInGameThread(function()
        queued=false
        local start=os.clock()
        local refresh=pendingLoad and reload or update
        pendingLoad=false
        if refresh then refresh() end
        -- Never log message text, character names, screenshot contents or save paths.
        if key~=last or start-lastAt>1 then
            local ok,str=pcall(context)
            write(key .. " " .. (ok and str or "context-unavailable"))
            last,lastAt=key,start
        end
        local delta=os.clock()-start
        total=total+delta
        worst=math.max(worst,delta)
        if total>0 and start-(lastReport or 0)>=60 then
            write(string.format("callback total_ms=%.3f peak_ms=%.3f",1000*total,1000*worst))
            lastReport,total,worst=start,0,0
        end
    end)
end
RegisterLoadMapPostHook(function()
    player,clock=nil,nil
    event("map")
end)
for _,hook in ipairs({
    "VLevelChangeData:OnFadeToBlackBegin", "VLevelChangeData:OnFadeToGameBegin",
    "VLevelChangeData:OnFadeToGameEnd", "VHUDSubtitleViewModel:AddNotification",
    "VMapMenuViewModel:SetActiveQuestData","VMessageMenuViewModel:SetMessage",
    "VAltarTelemetrySubsystem:OnSaveStarted","VAltarTelemetrySubsystem:OnSaveComplete",
    "VDoor:OnPlayerTeleportationRequested"
}) do
    local ok=pcall(RegisterHook,"/Script/Altar."..hook,function() event(hook) end)
    if not ok then write("unavailable "..hook) end
end
event("initial")

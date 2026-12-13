-- A screenshot records a single pose. Only an active blink defers the confirmed export.
local M={}
local function blinking(menu)
    local pc=menu:GetOwningPlayer()
    if not pc or not pc:IsValid() then return false end
    local hero=pc:K2_GetPawn()
    if not hero or not hero:IsValid() then return false end
    local meshes=hero:K2_GetComponentsByClass(StaticFindObject("/Script/Engine.SkeletalMeshComponent"))
    for _,item in ipairs(meshes) do
        local mesh=item:get()
        if mesh and mesh:IsValid() and mesh:GetClass():GetFName():ToString()=="VHumanoidHeadComponent" then
            return mesh:GetMorphTarget(FName("Blink"))>0.05
        end
    end
    return false
end

-- Pass just the request token across frames. No cached pawn, mesh or texture references.
function M.request(active,ready,failed)
    local remaining=6
    local function step()
        local menu=active()
        if not menu then return end
        local supported,closed=pcall(blinking,menu)
        if supported and closed then
            if remaining==0 then return failed("blink") end
            remaining=remaining-1
            ExecuteWithDelay(65,function()
                ExecuteInGameThread(function()
                    local ok,err=pcall(step)
                    if not ok then failed(err) end
                end)
            end)
            return
        end
        ready(menu,6-remaining)
    end
    local ok,err=pcall(step)
    if not ok then failed(err) end
end
return M

-- Local-player geometry, independent of effect material creation.
-- Resolve at ownership and POV events. Never retain UObject wrappers across frames.
-- firstOnly: only what hangs under the first-person root. everything: also parts that are hidden now, the first-person
-- arms in any view, and the torch.
local function currentMeshes(pawn, firstOnly, everything)
    local function live(o) return o and o:IsValid() end
    if not live(pawn) or not pawn:IsPlayerControlled() then return nil, "no player" end
    local pairing=pawn.WeaponsPairingComponent
    if not live(pairing) then return nil, "no equipment" end
    local mesh=StaticFindObject("/Script/Engine.MeshComponent")
    if not live(mesh) then return nil, "no mesh class" end
    local result,seen,added={},{},{}
    local owner=pawn:GetAddress()
    local function inView(c)
        if not firstOnly then return true end
        -- Match the camera root on the player, not any item or its material.
        for _=1,32 do
            if not live(c) then return false end
            if c:GetFName():ToString()=="First Person Root" then
                local actor=c:GetOwner()
                return live(actor) and actor:GetAddress()==owner
            end
            c=c:GetAttachParent()
        end
        return false
    end
    local function include(c)
        if not live(c) or added[c:GetAddress()] then return end
        local shown=everything or c:IsVisible() and not c.bHiddenInGame
        if shown and c.bRenderInMainPass and inView(c) then
            added[c:GetAddress()]=true
            result[#result+1]=c
        end
    end
    local function collect(actor)
        if not live(actor) or seen[actor:GetAddress()] then return end
        if actor:GetAddress()~=owner then
            local holder=actor:GetAttachParentActor()
            if not live(holder) or holder:GetAddress()~=owner then return end
        end
        seen[actor:GetAddress()]=true
        for _,entry in ipairs(actor:K2_GetComponentsByClass(mesh)) do
            include(entry:get())
        end
    end
    collect(pawn)
    -- The native body list includes modular clothing actors but omits the
    -- first-person arms on 1.512.105.0. Walk the player's own attached
    -- modular actors for those pieces. Never include unrelated attachments.
    for _,entry in ipairs(pawn:GetAllVisibleMeshComponents(false)) do
        local c=entry:get()
        if live(c) then
            local actor=c:GetOwner()
            if live(actor) then
                local parent=actor:GetAttachParentActor()
                if actor:GetAddress()==owner or (live(parent) and parent:GetAddress()==owner) then include(c) end
            end
        end
    end
    if firstOnly or everything then
        local body=StaticFindObject("/Script/Altar.VModularBodyPartBase")
        if live(body) then
            local children={}
            pawn:GetAttachedActors(children,true,false)
            for _,entry in ipairs(children) do
                local actor=entry:get()
                if live(actor) and actor:IsA(body) then collect(actor) end
            end
        end
    end
    -- Use the native slot references. Armor
    -- and the drawn arrow are pawn components, not separate inventory scans.
    for _,slot in ipairs({"WeaponActor","ShieldActor","QuiverActor"}) do collect(pairing[slot]) end
    if everything then collect(pairing.TorchActor) end
    if #result==0 then return nil, "no visible player meshes" end
    return result
end
return currentMeshes

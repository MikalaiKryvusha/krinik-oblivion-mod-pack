-- Pairing may precede the save system. Queue IDs only. Once the world is
-- ready, repeated pairings rebind the saved level, without rolling again.
return function(assign, reset)
    local pending, live = {}, false
    local function loading()
        pending, live = {}, false
        reset()
    end
    local function pair(id, base)
        if live then
            local batch = pending
            assign(id,base)
            batch[id] = nil
        else
            pending[id] = base
        end
    end
    local function ready()
        local batch, failure = pending, nil
        live = true
        for id,base in pairs(batch) do
            if pending ~= batch then break end
            local ok,reason = pcall(pair,id,base)
            if not ok then failure = failure or reason end
        end
        if failure then error(failure) end
    end
    return pair,loading,ready
end

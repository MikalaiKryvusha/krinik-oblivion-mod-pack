-- Shared SDK save namespace with the TES birth writer. Only absence can mean
-- this save has no actor. A failed read must never cause a fresh birth.
return function(storage)
    return {
        read=function(key)
            local value=assert(storage(0,key),"actor storage unavailable")
            if value~="absent" then return value end
        end,
        save=function(key,value)
            assert(storage(1,key,value)=="saved","actor write failed")
        end,
        remove=function(key)
            assert(storage(2,key)=="removed","actor removal failed")
        end
    }
end

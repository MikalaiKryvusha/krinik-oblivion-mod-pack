-- The saved number belongs to this life. Applying stats and gear is separate:
-- restoring a level must never heal a wounded actor or issue a second outfit.
return function(growth, hooks)
    return function(ref, role, parent, roll)
        local key = ("KOLS:%08x:%08x"):format(role.id,ref)
        local level = hooks.read(key)
        local restored = level ~= nil
        if not restored then
            level = tostring(growth.level(parent,roll()))
            hooks.save(key,level)
            if hooks.read(key) ~= level then return nil,"level not saved" end
        end
        local stats = growth.at(role,tonumber(level))
        local bound, reason = hooks.bind(ref,role.id,level)
        if not bound then return nil,reason end
        return stats, restored and "level restored" or "level assigned"
    end
end

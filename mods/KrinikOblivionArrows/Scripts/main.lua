-- Arrows lie for ten real minutes, 600 s in place of 90. After Longer Arrow Duration by AniHVX, Nexus 3787. [NOT-TESTED in the game]
--
-- An arrow that has hit something is taken away at the age of min(age at the hit + ArrowDurationAfterCollideFor..., fArrowAgeMax). Unreal sends the first number
-- with every hit, VAmmunition:OnBounce, the old engine holds it to the second, 666B2B0 of 1.512.105.0. Both are 90 in the game, so both have to change. The second
-- one is a setting of the plugin KrinikOblivionArrows.esp, the first ones are written here. ArrowLifeDuration, the number other mods set, has no reader in the
-- code of the game. An arrow in the hero keeps its 1 s, an arrow in a head goes at once: that is the game's own.
--
-- Work: two numbers written once at the start. The game reads them itself at each hit.
local LIE_S = 600
local SETTINGS = "/Script/Altar.Default__VOblivionRuntimeSettings"
local PLACES = {{"ArrowDurationAfterCollideForEnv", "ground and walls"}, {"ArrowDurationAfterCollideForPawns", "bodies"}}

local function log(s) print("[KrinikOblivionArrows] " .. s .. "\n") end

ExecuteInGameThread(function()
    local settings = StaticFindObject(SETTINGS)
    if not settings or not settings:IsValid() then
        log("Arrows: the settings are not there, arrows go after the game's 90 s")
        return
    end
    local parts = {}
    for i, place in ipairs(PLACES) do
        local field, name = place[1], place[2]
        local before = settings[field]
        settings[field] = LIE_S
        parts[i] = string.format("%s %.0f s, now %.0f s", name, before, settings[field])
    end
    log("Arrows lie: " .. table.concat(parts, " · "))
end)

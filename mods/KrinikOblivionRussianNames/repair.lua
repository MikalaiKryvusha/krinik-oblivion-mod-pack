-- Two repairs for Russian text, in both editions and every language: a save whose hero has a Russian name loads, and no letter from 0x80 up
-- can bring the game down in the text of a menu. main.cpp says what the library changes.
-- tools/pack050/names.py makes Scripts/main.lua from this file, with Russian text alphabet.lua follows in it.
-- The path starts at the folder of the game's exe, so Russian letters in the path of the game do not matter.
-- The library answers with its own argument, or with nothing when it does not know this version of the game.
for name,what in pairs({repair="Saves of a hero with a Russian name",glyph="Letters in the old fonts"}) do
    local change,answer=package.loadlib([[ue4ss\Mods\KrinikOblivionRussianNames\Scripts\KrinikOblivionRussianNames.dll]],name)
    if change then answer=change("ready") or "unknown version of the game, nothing changed" end
    print("[KrinikOblivionRussianNames] "..what..": "..tostring(answer).."\n")
end

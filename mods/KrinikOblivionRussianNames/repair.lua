-- Loading a save whose hero has a Russian name, in both editions and every language. main.cpp says what the library changes.
-- tools/pack050/names.py makes Scripts/main.lua from this file, with Russian text alphabet.lua follows in it.
-- The path starts at the folder of the game's exe, so Russian letters in the path of the game do not matter.
-- The library answers with its own argument, or with nothing when it does not know this version of the game.
do
    local repair,answer=package.loadlib([[ue4ss\Mods\KrinikOblivionRussianNames\Scripts\KrinikOblivionRussianNames.dll]],"repair")
    if repair then answer=repair("ready") or "unknown version of the game, nothing changed" end
    print("[KrinikOblivionRussianNames] Saves of a hero with a Russian name: "..tostring(answer).."\n")
end

-- keep the build machine's folder names out of the released file
add_cxflags("/d1trimfile:" .. os.projectdir():gsub("/", "\\") .. "\\", { force = true })
add_shflags("/PDBALTPATH:ShowAllActiveQuestMarkersOnMap.pdb", { force = true })

-- include subprojects
includes("lib/commonlibob64")

-- set project constants
set_project("ShowAllActiveQuestMarkersOnMap")
set_version("0.9.4")
set_license("GPL-3.0")
set_languages("c++23")
set_warnings("allextra")

-- add common rules
add_rules("mode.debug", "mode.releasedbg")
add_rules("plugin.vsxmake.autoupdate")

-- define targets
target("ShowAllActiveQuestMarkersOnMap")
    add_rules("commonlibob64.plugin", {
        name = "ShowAllActiveQuestMarkersOnMap",
        author = "ShowAllActiveQuestMarkersOnMap",
        description = "Map markers for every current quest"
    })

    -- add src files
    add_files("src/**.cpp")
    add_headerfiles("src/**.h")
    add_includedirs("src")
    set_pcxxheader("src/pch.h")

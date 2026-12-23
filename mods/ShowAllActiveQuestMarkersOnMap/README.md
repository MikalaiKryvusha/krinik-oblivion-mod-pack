# Show All Active Quest Markers on Map

A mod for Oblivion Remastered (Steam, 1.512.105). It shows map markers for every quest you're on, not just the one you're tracking, and lets you see and switch quests without opening the journal.

To just play with the mod, download it from [Nexus Mods](https://www.nexusmods.com/oblivionremastered/mods/5886). This page is the source code.

## Changed for Krinik Oblivion Mod Pack
This folder holds version 0.9.4 by SmcBoyardee, commit 1326e35 of the [original repository](https://github.com/SmcBoyardee/ShowAllActiveQuestMarkersOnMap), with three changes of 23 and 24 December 2026 by Krinik:
- In a Russian game the objective is the end of the Russian journal entry, whole sentences of it. The short objectives of the original are English. In an English game they stay.
- `OtherQuests` is 0 by default, the compass shows the tracked quest only.
- Once a minute the log says how long the work for the compass takes, apart from the search of the game itself.

The pack also ships its own `ShowAllActiveQuestMarkersOnMap.ini`. One value there differs from the table below: `QuestNames` is 0, because the name beside the compass costs 0.2 ms in every frame. The markers and names on the map stay on.

The library `lib/commonlibob64` is not copied here: commit 3e5ee4f of [CommonLibOB64](https://github.com/libxse/commonlibob64).

## Features
**On the world map and local map**
- Markers for all your current quests.
- Hover over a marker to see the quest's name and a short objective.
- Click a marker to track that quest. Click it again to stop tracking it.
- The tracked quest's marker has a gold outline, and can be made bigger.
- Where markers overlap, the label lists every quest there and each click moves on to the next one.

**While playing**
- The compass shows the quest's name next to the distance.
- Your other quests show on the compass as faint markers.
- Press `]` or `[` to switch to the next or previous quest that has a marker. Its name and objective appear on the screen.

## Settings
Every feature can be turned on or off in `ShowAllActiveQuestMarkersOnMap.ini`, next to the plugin in `OblivionRemastered\Binaries\Win64\OBSE\Plugins`. Restart the game after changing it.

| Setting | Default | What it does |
|---|---|---|
| `AllQuestsOnWorldMap` | 1 | Markers for all your quests on the world map |
| `AllQuestsOnLocalMap` | 1 | The same on the local map |
| `HoverLabels` | 1 | The quest's name when you hover over its marker |
| `HoverObjectives` | 1 | Its objective too |
| `GoldOutline` | 1 | Gold outline on the tracked quest's marker |
| `TrackedMarkerSize` | 100 | Size of that marker in percent, 50 to 200. Try 115 or 135 to make it stand out more |
| `ClickToTrack` | 1 | Click a marker to track its quest |
| `ClickAgainToStop` | 1 | Click the tracked quest's marker to stop tracking it |
| `OverlappingMarkers` | 1 | List overlapping quests and click through them |
| `QuestNames` | 1 | Quest names on the compass |
| `OtherQuests` | 0 | Your other quests on the compass, faintly |
| `OtherQuestsOpacity` | 45 | How visible those are, 10 to 100 |
| `NextQuest`, `PreviousQuest` | `]`, `[` | Keys to switch quests. Leave empty for none |
| `ShowMessage` | 1 | Show the quest's name when you switch with a key |
| `MessageObjective` | 1 | Its objective too |

## Requirements
- [OBSE64](https://www.nexusmods.com/oblivionremastered/mods/282)
- [Address Library for OBSE Plugins](https://www.nexusmods.com/oblivionremastered/mods/4475)

## Building it yourself
You need Windows, Git, Visual Studio 2022 Build Tools (C++) and [XMake](https://xmake.io) 3.0 or later. Use a short folder path, because long ones can make the build fail.

    git clone --recurse-submodules https://github.com/SmcBoyardee/ShowAllActiveQuestMarkersOnMap
    cd ShowAllActiveQuestMarkersOnMap
    xmake f -y -p windows -a x64 -m releasedbg
    xmake build -y

The result is `build/windows/x64/releasedbg/ShowAllActiveQuestMarkersOnMap.dll`.

## Changing an objective
The short objectives are in `src/ShortObjectives.h`, one line per journal entry.

## AI disclosure
The code and the objectives were written with AI (Claude).

## Credits
Built with [CommonLibOB64](https://github.com/libxse/commonlibob64) and started from its [plugin template](https://github.com/libxse/commonlibob64-template), both by the libxse team.

## License
GPL-3.0, with the exceptions in `EXCEPTIONS`.

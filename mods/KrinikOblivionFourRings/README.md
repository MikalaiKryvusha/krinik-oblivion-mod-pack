# KrinikOblivionFourRings

Full, English and Russian. The hero wears four rings, two on each hand, and every one of them shows on a finger of its own: from behind, from the hero's own eyes and on the figure in the inventory. A fifth ring is refused, the four stay on, and a line on the screen says so.

Packs up to 0.4.6 had [Unlimited Rings Redux](https://www.nexusmods.com/oblivionremastered/mods/2457) by Mandrasath for this. This mod replaces it and shares no code with it. Leave Redux out.

## Build

Use the Mainspring SDK API 39 headers, Visual Studio 2022 x64 with C++ tools and Python 3.11 or later. Run this command from the pack source root, passing the build number and timestamp assigned to this version.

```powershell
python -B -I -X utf8 github/mods/KrinikOblivionFourRings/build.py <sdk-include-directory> _work/fourrings --build 4 --stamp 2026-12-25T19:47:54+03:00
```

The Full recipe installs the library under `OblivionRemastered/Binaries/Win64/MSPR/mods` and its version file under `KrinikOblivionFourRings/` in that directory. Oblivion Remastered 1.512.105.0 from Steam only: on another build of the game the mod steps aside, and the game keeps its two rings.

## Behavior

The game marks a worn ring on the item itself, one mark for the right hand and one for the left. The save keeps these marks, and nothing in it counts them. Before it puts a ring on, the game asks one question: does this hand have a ring? The mod answers that question for two rings on a hand. Everything after it, the mark, the enchantment and taking the ring off, is the game's own work.

Unreal shows a ring in a slot of the body. The mod adds two slots to the hero and to the figure in the inventory, and hangs the model of the second ring on the bone of its finger. Gloves that hide the rings of the game hide these two as well.

The game loses its own rings in three ways: a third ring hangs on the wrong hand, a ring that is taken off takes the model of another one with it, and a change of the view leaves the hero's own hands bare. With the mod the rings that are worn and the rings that are seen are the same.

There is no timer, no work in a frame, no command of the console, no changed record and no setting. The mod works when a ring goes on or off, when the outfit is put on again and when a part of the body changes.

Which of two rings on a hand sits on which finger is a short text in the save. A save made with the mod loads without it. A save of the packs up to 0.4.6 has all its rings on the right hand, the mod moves two of them to the left one.

`rules.hpp` holds the rules without any engine in it, `test_rules.cpp` walks them through sixteen states of the two hands.

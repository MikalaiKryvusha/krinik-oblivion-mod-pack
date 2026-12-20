# KrinikOblivionSlowMotion

Full 0.4.1 · English and Russian. A player kill or knockout slows time to 10% for 0.7 seconds. A new hit during the effect does not stack a second slowdown. This mod replaces the UE4SS KillSlowMotion script. Leave that script disabled.

## Build

Use the Mainspring SDK API 39 headers, Visual Studio 2022 x64 with C++ tools and Python 3.11 or later. Run this command from the pack source root, passing the build number and timestamp assigned to this version.

```powershell
python -B -I -X utf8 github/mods/KrinikOblivionSlowMotion/build.py <sdk-include-directory> _work/slowmotion --build 2 --stamp 2026-12-20T14:37:15+03:00
```

The Full recipe installs the library under `OblivionRemastered/Binaries/Win64/MSPR/mods` and its version file under `KrinikOblivionSlowMotion/` in that directory. The runtime on the test stand is Mainspring Loader 0.6.0 API 40.

## Behavior

The simulation supplies player credit. Completed kills arrive in KILL AFTER. Essential targets also reach KILL BEFORE. A transition from awake to unconscious on the same actor at the end of the simulation update confirms a knockout. Oblivion Remastered 1.512.105.0 reported state 6 for these knockouts. Check that value against the game's IsUnconscious after an engine update.

The Unreal thread applies the change and restores normal time on the first frame after the deadline, unless another system has changed the speed. Effects from a previous world are discarded.

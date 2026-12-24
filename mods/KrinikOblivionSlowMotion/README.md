# KrinikOblivionSlowMotion

Full, English and Russian. Time slows to 10% while the shortcut wheel is open, and for 0.7 seconds after a kill or a knockout of the player. Both causes share one owner of the speed: the world goes on at its own pace when the last of them is over, and they do not add up. This mod replaces the UE4SS scripts KillSlowMotion and SlowMotionShortcutWheel. Leave both out.

The idea of the slow wheel is that of Xorberax, [Slow Motion Shortcut Wheel](https://www.nexusmods.com/oblivionremastered/mods/1201). None of its code is used.

## Build

Use the Mainspring SDK API 39 headers, Visual Studio 2022 x64 with C++ tools and Python 3.11 or later. Run this command from the pack source root, passing the build number and timestamp assigned to this version.

```powershell
python -B -I -X utf8 github/mods/KrinikOblivionSlowMotion/build.py <sdk-include-directory> _work/slowmotion --build 2 --stamp 2026-12-20T14:37:15+03:00
```

The Full recipe installs the library under `OblivionRemastered/Binaries/Win64/MSPR/mods` and its version file under `KrinikOblivionSlowMotion/` in that directory. The runtime on the test stand is Mainspring Loader 0.6.0 API 40.

## Behavior

The simulation supplies player credit. Completed kills arrive in KILL AFTER. Essential targets also reach KILL BEFORE. A transition from awake to unconscious on the same actor at the end of the simulation update confirms a knockout. Oblivion Remastered 1.512.105.0 reported state 6 for these knockouts. Check that value against the game's IsUnconscious after an engine update.

The Unreal thread applies the change and restores normal time on the first frame after the deadline, unless another system has changed the speed. Effects from a previous world are discarded.

The wheel is heard through the two functions the game itself calls for it, `QuickMenuInput_Pressed` and `QuickMenuInput_Released`, whatever key the player uses. While it is open, health, magicka and fatigue come back at a tenth as well. The rule MSPR_RULE_REGEN does that, no setting of the game is written. A save loaded with the wheel open starts at the normal speed.

`speed_owner.hpp` holds the rule of the two causes without any engine in it. `python -B -I -X utf8 test_speed_owner.py` walks it through thirteen cases and through four broken versions.

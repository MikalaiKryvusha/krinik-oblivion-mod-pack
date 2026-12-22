# KrinikOblivionSSRFix

Development source, not part of any released pack. Oblivion Remastered Steam 1.512.105.0, x64, Direct3D 12, OBSE64.

First-person models block the reflections on water, because the reflection ray stops at the nearest surface on the screen, and the engine never draws what is behind the models. The plugin changes the order of a few steps of the frame. The engine then draws the world behind the models with its own calls, and only the water ray reads it. The visible picture keeps its values.

## How it works

1. The depth draws of the models go to a texture of the plugin. Nanite sees the world without them.
2. After the Nanite depth the plugin keeps the depth of the covered pixels and puts the models into the scene depth.
3. Nanite shades the covered pixels in its usual calls. The plugin keeps these colors, and the model draws that were moved behind Nanite cover them again.
4. The water trace gets the depth, the motion and the last finished color of the world, without the models.

If the frame does not have the inspected order, the plugin changes nothing. Another game version does not load it.

## State on 22 December 2026

- Works in the game at one place, overcast weather, bow raised in a block: the island stays in the water in its own colors, no flicker, bow and hands unchanged by eye.
- Costs 1.2 ms per frame there on a GeForce RTX 5070 Ti at 2564×1444, and 220 MB of video memory. Too much for players, not optimized yet.
- Not run: other gear, towns, interiors, sun, night, rain, other resolutions, frame generation. No independent review yet.
- Proven on the stand: every visible texture is bit for bit equal to a frame without the plugin, and the hidden layer is bit for bit equal to a frame that never had the models.
- The light on the hidden world comes from visible surfaces at a similar distance and with a similar slope. Within 4 percent on the stand.
- An unexpected order of the frame does not change the picture. The plugin gives up its layer in that frame. Known limit: when the Nanite depth disappears from one frame to the next, the passes between depth and color miss the models once.
- The models must be marked with custom depth stencil 243. The mod does not do this yet. The developer remote does it in tests.

## Build and test

Visual Studio 2022 C++ tools, Windows SDK 10.0.26100, MinHook 1.3.4 with include, lib and share/minhook/copyright.

    ./build.ps1 -OutputDir ./build -MinHook D:/libs/minhook-1.3.4 -Fixture
    ./build/fixture.exe
    ./build/fixture.exe plain
    ./build/fixture.exe warp
    ./build.ps1 -OutputDir ./build -MinHook D:/libs/minhook-1.3.4

The stand draws a small frame in the order of the game and compares every texture. The first mode uses the debug layer, plain runs without it, warp uses the software adapter. Never install FixtureFix.dll. -Diagnostic adds dumps of one frame.

The plugin writes KrinikOblivionSSRFix.log next to itself once a minute: frames in the known order, hidden layers, replaced traces, CPU and GPU time.

## Files

| File | Content |
|---|---|
| gpu.hpp | Ring of short command lists, GPU time |
| hidden_layer.hpp, .hlsl | The two steps that build the hidden layer |
| hidden_light.hpp, .hlsl | Finished color with the hidden world in it |
| world_depth.hpp, .hlsl | Depth and pyramid for the water ray |
| recording.hpp | Observers of the game's command recording |
| submission.hpp | Joins the notes and sets the order |
| fixture.cpp | The stand |

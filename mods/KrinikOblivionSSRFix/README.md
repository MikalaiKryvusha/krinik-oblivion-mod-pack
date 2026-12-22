# KrinikOblivionSSRFix

Development source, not part of any released pack. Oblivion Remastered Steam 1.512.105.0, x64, Direct3D 12, OBSE64.

First-person models block the reflections on water, because the reflection ray stops at the nearest surface on the screen. The plugin gives the water trace a depth without these models. The visible picture, lighting and antialiasing keep their own inputs.

## State on 22 December 2026

- Works in the game: trees reflected below a raised bow, no flicker in the last recorded pair.
- Known defect: where the bow covers the source itself, the water shows the color of the bow. Not ready for players.
- The models must be marked with custom depth stencil 243. The mod does not do this yet. The developer remote does it in tests.
- Another game version: the plugin does not load and the game renders as usual.

## Build and test

Visual Studio 2022 C++ tools, Windows SDK 10.0.26100, MinHook 1.3.4 with include, lib and share/minhook/copyright.

    ./build.ps1 -OutputDir ./build -MinHook D:/libs/minhook-1.3.4 -Fixture
    ./build/fixture.exe
    ./build/fixture.exe plain
    ./build/fixture.exe warp
    ./build.ps1 -OutputDir ./build -MinHook D:/libs/minhook-1.3.4

The stand compares every depth value and pyramid level with a CPU reference. The first mode uses the debug layer, plain runs without it, warp uses the software adapter. Never install FixtureFix.dll. -Diagnostic adds one-frame dumps of the depth and of the trace result.

The plugin writes KrinikOblivionSSRFix.log next to itself once a minute: replaced traces, frames without a mask, CPU and GPU time.

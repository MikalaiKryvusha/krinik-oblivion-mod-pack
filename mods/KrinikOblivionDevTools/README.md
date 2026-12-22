# KrinikOblivionDevTools

Developer-only graphics diagnostics for KOMP Full on Oblivion Remastered Steam 1.512.105.0, x64 Direct3D 12 and OBSE64. The recorder observes command submissions through documented graphics interfaces. It never copies texture content or replaces shaders. No capture starts automatically. The mod is separate from player packages.

## Build and install

Use Visual Studio 2022 C++ tools, Windows SDK 10.0.26100, Python 3.11+ and MinHook 1.3.4. From this folder in PowerShell, select the MinHook install prefix containing include, lib and share/minhook/copyright. Use a local development installation while the game is closed.

    ./build.ps1 -OutputDir ./build -MinHook D:/libs/minhook-1.3.4 -Fixture
    python -B test.py ./build
    ./build.ps1 -OutputDir ./build -MinHook D:/libs/minhook-1.3.4

Copy only KrinikOblivionDevTools.dll and KrinikOblivionDevTools-MinHook.txt to OblivionRemastered/Binaries/Win64/OBSE/Plugins under the game root. Never install FixtureTools.dll. To remove, exit the game, disarm and remove the two installed files. Do not remove any other plugin.

## Capture

Run the first command before starting the game. Replace the sample game path and PID with the actual values. A request expires in five minutes and is consumed once. A regular launch without a request creates no recording or hooks. If the launcher is already running, arm before pressing Play.

    python -B devtools.py arm D:/Games/Oblivion/Oblivion_Remastered
    python -B devtools.py status 12345
    python -B devtools.py capture 12345 lake.kdt --ms 75
    python -B devtools.py cancel 12345
    python -B devtools.py disarm D:/Games/Oblivion/Oblivion_Remastered

Status 2 means ready. Status 1 means waiting for device creation. Negative status indicates unavailable instrumentation. No mapping usually indicates an unarmed or incorrect process. Disarm affects only the next boot. Exit the game to unload active instrumentation. Cancel clears an abandoned request after the capturing controller exits. The controller has exclusive ownership while active. A capacity error requires a shorter capture or a fresh process for an exhausted definition table. Never use an incomplete capture to infer a missing draw.

The 64 MiB event buffer, 8 MiB pipeline definitions and 8 MiB descriptor cache exist only when armed. A burst can fill in under a second. Capture starts and ends between arbitrary CPU calls. A command list without both Reset and Close is excluded from submission reconstruction. Use multiple complete spans. Capture files contain process-local object identifiers including addresses. Keep them private. Do not compare identifiers between processes.

Use the controller from this build with KDT format 2. It rejects earlier experimental files. A queue with different submitter threads or a reused pipeline address within a sample can make attribution ambiguous. Retry on a stable scene. The controller rejects overlapping writers and preserves existing output files. The optional per-resource analysis is limited to observed D3D12 descriptor operations, register space zero and 32 entries per range. Do not infer the absence of a render pass from an unknown shader or an empty binding.

## Analysis

    python -B devtools.py analyze lake.kdt --draws lake.csv
    python -B shaders.py global.ushaderbytecode inspected.json shaders.json
    python -B devtools.py analyze lake.kdt --shaders shaders.json --draws named.csv
    python -B correlate.py tagged.kdt lake.kdt shaders.json 224 bow.json
    python -B water.py shaders.json tagged.kdt 224 lake.kdt blocked.kdt

The optional inspected JSON contains the archive SHA-256 and shaders with an offset, SHA-256, entry and index. The KUMM archive reader is testcases/tools/komp_water264.py. Shader labels come from exact DXBC container IDs. Bindings use reflected root ranges and CPU descriptor observations. Unwritten slots and ranges outside the active shader's declared inputs are not evidence. GPU addresses may be reused. The report contains CPU submission order within a queue, not GPU execution times or a cross-queue total order. Indirect commands identify a submitted pipeline, not the number of GPU executions.

For a control capture, the KOMP developer stand assigns temporary custom-depth stencils to visible player components. Check the actual tag map, compare the same index buffer, index count, first index and base vertex within a session, then verify all original flags. Identical meshes may share these fields. Water verification is specific to the inspected 1.512.105.0 permutations. An unexpected permutation, missing marker, changed session or absent linkage requires fresh evidence.

## Русский

Инструмент разработчика для диагностики отрисовки. Без команды arm лаунчер запускает игру в обычном режиме. Запрос действует пять минут и рассчитан на один запуск. Для короткой записи нужен номер процесса игры. Команда capture сохраняет команды отрисовки в файл KDT. Команда analyze разбирает его после записи. Если буфер переполнился, сократите длительность и повторите запись. Для отключения обработчиков закройте игру. Файлы KDT содержат адреса объектов процесса. Храните их локально.

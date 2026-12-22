param(
    [Parameter(Mandatory)][string]$OutputDir,
    [string]$MinHook=(Join-Path $PSScriptRoot '../../../_library/minhook-1.3.4'),
    [switch]$Fixture,
    [switch]$Diagnostic
)
$ErrorActionPreference='Stop'
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) {throw 'Visual Studio C++ tools required'}
$env:Path=(Split-Path $vswhere)+';'+$env:Path
Import-Module (Join-Path $vs 'Common7/Tools/Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
$root=(Resolve-Path -LiteralPath $MinHook).Path
$out=(New-Item -ItemType Directory -Force -Path $OutputDir).FullName
Push-Location $out
try {
    $entries=[ordered]@{uncover='cs world_depth';reduce='cs world_depth';furthest='cs world_depth';screen='vs hidden_layer';world='ps hidden_layer';models='ps hidden_layer';keep='ps hidden_layer';restore='ps hidden_layer';forget='ps hidden_layer';survey='cs hidden_light';collect='cs hidden_light';relight='cs hidden_light'}
    foreach($entry in $entries.Keys) {
        $stage,$file=$entries[$entry] -split ' '
        & fxc.exe /nologo /T "${stage}_5_1" /E $entry /O3 /WX /Qstrip_debug /Qstrip_reflect "/Fh$entry.h" "$PSScriptRoot/$file.hlsl"
        if($LASTEXITCODE){throw "Shader $entry failed"}
    }
    $flags=@('/nologo','/std:c++20','/utf-8','/EHsc','/O2','/MT','/W4','/WX',"/I$root/include","/I$out")
    if($Diagnostic){$flags+='/DSSR_DIAGNOSTIC'}
    $name='KrinikOblivionSSRFix'
    if($Fixture){$flags+='/DSSR_FIXTURE';$name='FixtureFix'}
    & cl.exe @flags /LD "/Fe:$name.dll" "$PSScriptRoot/main.cpp" "$PSScriptRoot/vtable.cpp" "$root/lib/minhook.x64.lib" dxguid.lib d3d12.lib /link /Brepro
    if($LASTEXITCODE){throw 'Plugin build failed'}
    Copy-Item -LiteralPath "$root/share/minhook/copyright" -Destination "$name-MinHook.txt" -Force
    if($Fixture){
        & cl.exe @flags /Fe:fixture.exe "$PSScriptRoot/fixture.cpp" d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib /link /Brepro
        if($LASTEXITCODE){throw 'Fixture build failed'}
    }
    Get-FileHash "$name.dll"
} finally {Pop-Location}

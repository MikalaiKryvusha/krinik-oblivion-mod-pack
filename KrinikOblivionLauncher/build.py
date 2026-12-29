# Сборка лаунчера Krinik Oblivion Mod Pack компилятором C# из Visual Studio против .NET Framework 4.x — как лаунчер Conan
# (ConanExiles/_config/release/build-docs.py, build_launcher). .NET Framework 4.8 встроен в Windows 10/11: игроку ставить нечего, EXE весит
# мегабайты, а не 124 МБ самодостаточного .NET 10 с WebView2 (слово Николая 2026-12-11 19:46, эпик 78 §3).
# Запуск: python -I -X utf8 build.py  → bin/KrinikOblivionLauncher_<версия>.exe (имя задал Николай 2026-12-11 20:34)
# Эффективность: сборка запускается вручную, один проход по списку исходников; число файлов — десяток.
# [TESTED: 2026-12-21 · komp159_assets.py, private builds and embedded skin check]
import os
import re
import runpy
import tempfile
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
VSWHERE = Path(r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe")
FRAMEWORK_DIR = Path(r"C:\Windows\Microsoft.NET\Framework64\v4.0.30319")
REFERENCES = ("System.dll", "System.Core.dll", "System.Drawing.dll", "System.Windows.Forms.dll", "System.Web.Extensions.dll",
              "System.IO.Compression.dll", "System.IO.Compression.FileSystem.dll", "System.Net.Http.dll", "System.Numerics.dll")
SOURCES = sorted(HERE.glob("*.cs"))
RES_DIR = HERE / "res"
ICON = RES_DIR / "app.ico"
CSC_TIMEOUT_S = 300


def fail(text):
    print(text, file=sys.stderr)
    sys.exit(1)


def find_csc():
    if VSWHERE.exists():
        out = subprocess.run([str(VSWHERE), "-latest", "-products", "*", "-property", "installationPath"],
                             capture_output=True, text=True).stdout.strip()
        for root in out.splitlines():
            csc = Path(root) / "MSBuild" / "Current" / "Bin" / "Roslyn" / "csc.exe"
            if csc.exists():
                return csc
    fail("C# compiler of Visual Studio (MSBuild\\Current\\Bin\\Roslyn\\csc.exe) not found")


def version(field="LauncherVersion"):
    # Номер лаунчера — одна строка BuildInfo.g.cs (LauncherVersion): имя EXE и окно берут его оттуда.
    m = re.search(field + r'\s*=\s*"([0-9]+\.[0-9]+\.[0-9]+)"', (HERE / "BuildInfo.g.cs").read_text(encoding="utf-8-sig"))
    if not m:
        fail(f"BuildInfo.g.cs has no {field}")
    return m.group(1)


def check_resources():
    """Validate the generator's outputs using the launcher's Windows image decoder."""
    jobs = runpy.run_path(str(HERE / "make_res.py"))["JOBS"]
    names = [name for _, name, _ in jobs]
    missing = [name for name in names if not (RES_DIR / name).is_file() or not (RES_DIR / name).stat().st_size]
    if missing:
        fail("Missing or empty launcher resources: " + ", ".join(missing) + ". Run make_res.py.")
    # One Windows PowerShell process for the entire inventory, before writing any build output.
    check = r"""
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
foreach ($name in $env:KOMP_BUILD_IMAGES.Split('|')) {
    $stream = $image = $null
    try {
        $stream = [IO.File]::OpenRead((Join-Path $PWD $name))
        if ($name.EndsWith('.ico')) { $image = [Drawing.Icon]::new($stream) }
        else { $image = [Drawing.Image]::FromStream($stream, $false, $true) }
    } catch {
        [Console]::Error.WriteLine("Invalid launcher resource: " + $name)
        exit 1
    } finally {
        if ($image) { $image.Dispose() }
        if ($stream) { $stream.Dispose() }
    }
}
"""
    result = subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", check],
                            env=dict(os.environ, KOMP_BUILD_IMAGES="|".join(names)), cwd=RES_DIR, timeout=60)
    if result.returncode:
        fail("Launcher image check failed. Run make_res.py to regenerate required assets.")


def main():
    # Keep test-only code and its executable out of the default release build.
    if sys.argv[1:] not in ([], ["--debug"]):
        fail("usage: build.py [--debug]")
    debug = sys.argv[1:] == ["--debug"]
    check_resources()
    v = version()
    suffix = "_debug" if debug else ""
    out = HERE / "bin" / f"KrinikOblivionLauncher_{v}{suffix}.exe"
    out.parent.mkdir(parents=True, exist_ok=True)
    refs = [f"-r:{FRAMEWORK_DIR / d}" for d in REFERENCES]
    # Картинки и шрифты окна встраиваются в exe под именем «res.<файл>»: игроку — один файл.
    res = [f"-resource:{p},res.{p.name}" for p in sorted(RES_DIR.glob("*")) if p.is_file()]
    res.append(f"-resource:{HERE / 'Cyrodiil.txt'},res.Cyrodiil.txt")
    # Offline copy for the installed pack.
    guide = HERE.parent / "docs" / "guide" / f"Krinik_Oblivion_Mod_Pack_{version('PackVersion')}_guide.pdf"
    if not guide.is_file():
        fail(f"guide PDF not found: {guide}")
    res.append(f"-resource:{guide},res.guide.pdf")
    icon = [f"-win32icon:{ICON}"]
    args = [str(find_csc()), "-nologo", "-target:winexe", "-langversion:latest", "-optimize+", "-deterministic", "-utf8output",
            f"-out:{out}", *icon, *refs, *res, *map(str, SOURCES)]
    if debug:
        args.append("-define:DEBUG")
    with tempfile.TemporaryDirectory(dir=out.parent) as temp:
        manager = Path(temp) / "manager"
        runpy.run_path(str(HERE.parent / "pack/build-manager.py"))["build"](manager)
        for file in sorted((manager / "Feedback").iterdir()):
            args.append(f"-resource:{file},res.{file.name}")
        r = subprocess.run(args, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=CSC_TIMEOUT_S)
    if r.returncode != 0:
        fail("csc:\n" + r.stdout + r.stderr)
    if r.stdout.strip():
        print(r.stdout.strip())
    print(f"launcher: {out} ({out.stat().st_size // 1024} KB), version {v}")


if __name__ == "__main__":
    main()

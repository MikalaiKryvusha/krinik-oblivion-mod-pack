from pathlib import Path
import tempfile
import subprocess

def build(source, scratch):
    """Compile the private x64 viewport helper with the same toolchain as NPCManager."""
    locator=Path("C:/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe")
    vs=subprocess.check_output([locator,"-latest","-products","*","-requires",
        "Microsoft.VisualStudio.Component.VC.Tools.x86.x64","-property","installationPath"],text=True).strip()
    vc=Path(vs)/"VC/Auxiliary/Build/vcvars64.bat"
    if not vc.is_file():
        raise FileNotFoundError(vc)
    with tempfile.TemporaryDirectory(dir=scratch) as tmp:
        folder=Path(tmp)
        (folder/"viewport.cpp").write_bytes(source.read_bytes())
        (folder/"compile.cmd").write_text(f'@call "{vc}" >nul || exit /b 1\n'
            'cl /nologo /std:c++20 /utf-8 /EHsc /O2 /MT /LD /W4 /WX /Fe:viewport.dll viewport.cpp /link /Brepro\n',"ascii")
        subprocess.run(["cmd.exe","/d","/c","compile.cmd"],cwd=folder,check=True)
        return (folder/"viewport.dll").read_bytes()

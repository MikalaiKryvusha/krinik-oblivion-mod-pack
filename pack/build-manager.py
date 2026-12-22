"""Build the KOMP UE4SS mod into a new directory, without including test tools."""
import argparse
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import runpy

ROOT = Path(__file__).resolve().parents[1]
NAME = "KrinikOblivionManager"


def build(destination, pack_version=None):
    dest = destination.resolve()
    if dest.exists():
        raise FileExistsError(dest)
    dest.parent.mkdir(parents=True, exist_ok=True)
    source = ROOT / "mods" / NAME
    with tempfile.TemporaryDirectory(dir=dest.parent) as temp:
        mod = Path(temp) / NAME
        (mod / "Scripts").mkdir(parents=True)
        shutil.copyfile(source / "Scripts/main.lua", mod / "Scripts/main.lua")
        shutil.copyfile(source / "logo.png", mod / "logo.png")
        (mod / "enabled.txt").touch()
        (mod / "Feedback").mkdir()
        shutil.copyfile(ROOT / "feedback/KrinikOblivionFeedback.exe.config",
                        mod / "Feedback/KrinikOblivionFeedback.exe.config")
        read_version = runpy.run_path(str(ROOT / "KrinikOblivionLauncher/build.py"))["version"]
        # The unchanged reporter has its own version. A launcher-only release must
        # not change the assembly shared by all four editions (plan 149).
        version = "0.4.0"
        label = runpy.run_path(str(ROOT / "pack/version_label.py"))["for_release"]
        (mod / "version.png").write_bytes(label(pack_version or read_version("PackVersion")))
        info = Path(temp) / "Version.cs"
        info.write_text('using System.Reflection;\n[assembly: System.Runtime.Versioning.TargetFramework(".NETFramework,Version=v4.8")]\n'
                        '[assembly: AssemblyVersion("' + version + '.0")]\n'
                        '[assembly: AssemblyProduct("Krinik Oblivion Mod Pack")]\n'
                        '[assembly: AssemblyTitle("Krinik Oblivion Feedback")]\n', encoding="utf-8")
        fx = Path(os.environ["SystemRoot"]) / "Microsoft.NET/Framework64/v4.0.30319"
        sdk = subprocess.check_output(["dotnet", "--version"], text=True).strip()
        listing = subprocess.check_output(["dotnet", "--list-sdks"], text=True).splitlines()
        directory = next(line.split("[", 1)[1].rstrip("]") for line in listing if line.startswith(sdk + " ["))
        csc = Path(directory) / sdk / "Roslyn/bincore/csc.dll"
        refs = ["mscorlib", "System", "System.Core", "System.Xml", "System.Windows.Forms", "System.Drawing",
                "System.IO.Compression", "System.IO.Compression.FileSystem"]
        # A Windows checkout may use CRLF. Embed the manifest with the release's LF bytes.
        manifest = Path(temp) / "feedback.manifest"
        manifest.write_bytes((ROOT / "feedback/feedback.manifest").read_bytes().replace(b"\r\n", b"\n"))
        subprocess.run(["dotnet", str(csc), "/nologo", "/target:winexe", "/langversion:5", "/codepage:65001",
                        "/noconfig", "/nostdlib+", "/deterministic+", "/pathmap:" + str(Path(temp)) + "=/generated",
                        "/optimize+", "/out:" + str(mod / "Feedback/KrinikOblivionFeedback.exe"),
                        "/win32icon:" + str(ROOT / "launcher/Komp.Launcher.ico"),
                        "/win32manifest:" + str(manifest),
                        # Бумага и плашка окна отзыва — те же картинки и имена ресурсов, что в лаунчере (FeedbackWindow.LoadImage).
                        "/resource:" + str(ROOT / "KrinikOblivionLauncher/res/panel-ivory.png") + ",res.panel-ivory.png",
                        "/resource:" + str(ROOT / "KrinikOblivionLauncher/res/plate-primary.png") + ",res.plate-primary.png",
                        "/resource:" + str(ROOT / "KrinikOblivionLauncher/res/plate-square.png") + ",res.plate-square.png",
                        *["/reference:" + str(fx / (name + ".dll")) for name in refs],
                        "FeedbackReport.cs", "FeedbackWindow.cs", "ManagerEntry.cs", str(info)],
                       cwd=ROOT / "feedback", check=True)
        mod.rename(dest)


if __name__ == "__main__":
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("destination", type=Path)
    build(args.parse_args().destination)

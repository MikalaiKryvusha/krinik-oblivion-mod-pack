"""Build the Full-only Mainspring DLL from source. The checksums of the game code come from the game itself.

build.py <SDK include folder> <game exe> <output folder> --build N --stamp <ISO time> [--test]
"""
import argparse
import datetime as dt
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
NAME = "KrinikOblivionDifficultySettings"
EXE = (0xf19077a4, 0x9e1e000)  # Steam 1.512.105.0
# Code that reads and fills the tables: a hit, the filling, a magic effect. The first bytes of a function may already
# belong to another hook, so only the parts the mod relies on are summed. Another game build has to be read again.
PARTS = {(0x65a857a, 0x65a862a): 0x7a22b3c1, (0x65a873f, 0x65a87a6): 0x8ddaaddb, (0x65a7e57, 0x65a7f01): 0x28dd29ee}


def sections(exe):
    with exe.open("rb") as f:
        head = f.read(4096)
    pe = struct.unpack_from("<I", head, 0x3c)[0]
    count, opt = struct.unpack_from("<H", head, pe + 6)[0], struct.unpack_from("<H", head, pe + 20)[0]
    if (struct.unpack_from("<I", head, pe + 8)[0], struct.unpack_from("<I", head, pe + 24 + 56)[0]) != EXE:
        raise ValueError("Unverified runtime")
    return [struct.unpack_from("<IIII", head, pe + 24 + opt + i * 40 + 8) for i in range(count)]


def read(exe, begin, end):
    for _, va, size, raw in sections(exe):
        if va <= begin and end <= va + size:
            with exe.open("rb") as f:
                f.seek(raw + begin - va)
                return f.read(end - begin)
    raise ValueError(f"No bytes at {begin:#x}")


def checksum(data):
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    return value


def build(sdk, exe, output, number, stamp, test=False):
    if not 0 < number <= 65535 or stamp.tzinfo is None:
        raise ValueError("A positive 16-bit build number and a timestamp with UTC offset are required")
    for item in ("msprsdk", "msprsdk_rules"):
        if not (sdk / (item + ".h")).is_file():
            raise FileNotFoundError(item)
    for part, pin in PARTS.items():
        if checksum(read(exe, *part)) != pin:
            raise ValueError(f"The damage code changed at {part[0]:#x}, read it again")
    vswhere = Path("C:/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe")
    vs = subprocess.check_output([vswhere, "-latest", "-products", "*", "-requires",
        "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"], text=True).strip()
    vc = Path(vs) / "VC/Auxiliary/Build/vcvars64.bat"
    tag = stamp.isoformat(timespec="seconds")
    output.mkdir(parents=True, exist_ok=True)
    # A helper of the compiler can hold the folder for a moment after the build.
    with tempfile.TemporaryDirectory(dir=output, ignore_cleanup_errors=True) as temp:
        work = Path(temp)
        (work / "krinik_manifest.hpp").write_bytes((HERE.parent / "common/krinik_manifest.hpp").read_bytes())
        (work / "difficulty.cpp").write_bytes((HERE / "difficulty.cpp").read_bytes())
        lines = [f"#define KOMP_BUILD {number}", f'#define KOMP_TIME "{tag}"', "#define KOMP_PARTS " + ",".join(f"{{{a:#x},{b:#x},{s:#x}u}}" for (a, b), s in PARTS.items())]
        (work / "build_info.h").write_text("\n".join(lines) + "\n", "ascii")
        (work / "compile.cmd").write_text(f'@call "{vc}" >nul || exit /b 1\n'
            f'cl /nologo /std:c++20 /utf-8 /EHsc /O2 /MT /LD /W4 /WX {"/DKOMP_TEST" if test else ""} /external:I"{sdk.resolve()}" '
            f"/external:W0 /Fe:{NAME}.dll difficulty.cpp /link /Brepro\n", "ascii")
        subprocess.run(["cmd.exe", "/d", "/c", r".\compile.cmd"], cwd=work, check=True,
                       env={**os.environ, "VSCMD_SKIP_SENDTELEMETRY": "1"})
        body = (work / (NAME + ".dll")).read_bytes()
    (output / (NAME + ".dll")).write_bytes(body)
    meta = dict(name=NAME, version="1.0.0", build=number, builtAt=tag, sha256=hashlib.sha256(body).hexdigest())
    (output / "version.json").write_text(json.dumps(meta, indent=2) + "\n", "utf-8")
    return meta


if __name__ == "__main__":
    args = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("sdk", "exe", "output"):
        args.add_argument(name, type=Path)
    args.add_argument("--build", type=int, required=True)
    args.add_argument("--stamp", type=dt.datetime.fromisoformat, required=True)
    args.add_argument("--test", action="store_true")
    a = args.parse_args()
    print(build(a.sdk, a.exe, a.output, a.build, a.stamp, a.test))

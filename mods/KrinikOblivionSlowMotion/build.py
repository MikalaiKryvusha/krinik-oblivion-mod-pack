"""Build the Full-only Mainspring DLL from source. Pass the same build stamp to both languages."""
import argparse
import datetime as dt
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
NAME = 'KrinikOblivionSlowMotion'


def build(sdk, output, number, stamp):
    if not 0 < number <= 65535 or stamp.tzinfo is None:
        raise ValueError("A positive 16-bit build number and a timestamp with UTC offset are required")
    for item in ('msprsdk', 'msprsdk_ue', 'msprsdk_scene', 'msprsdk_rules', 'msprsdk_save'):
        if not (sdk / (item + '.h')).is_file():
            raise FileNotFoundError(item)
    vswhere = Path('C:/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe')
    vs = subprocess.check_output([vswhere, '-latest', '-products', '*', '-requires',
        'Microsoft.VisualStudio.Component.VC.Tools.x86.x64', '-property', 'installationPath'], text=True).strip()
    vc = Path(vs) / 'VC/Auxiliary/Build/vcvars64.bat'
    if not vc.is_file():
        raise FileNotFoundError(vc)
    tag = stamp.isoformat(timespec='seconds')
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as temp:
        work = Path(temp)
        (work / "krinik_manifest.hpp").write_bytes((HERE.parent / "common/krinik_manifest.hpp").read_bytes())
        for name in ('slow_motion.cpp', 'speed_owner.hpp'):
            (work/name).write_bytes((HERE/name).read_bytes())
        (work/'build_info.h').write_text(f'#define KOMP_BUILD {number}\n#define KOMP_TIME "{tag}"\n', 'ascii')
        (work/'compile.cmd').write_text(f'@call "{vc}" >nul || exit /b 1\n'
            f'cl /nologo /std:c++20 /utf-8 /EHsc /O2 /MT /LD /W4 /WX /external:I"{sdk.resolve()}" '
            f'/external:W0 /Fe:{NAME}.dll slow_motion.cpp /link /Brepro\n', 'ascii')
        subprocess.run(['cmd.exe','/d','/c',r'.\compile.cmd'], cwd=work, check=True)
        body = (work / (NAME + '.dll')).read_bytes()
    target = output / (NAME + '.dll')
    target.write_bytes(body)
    meta = dict(name=NAME,version='1.1.0',build=number,builtAt=tag,sha256=hashlib.sha256(body).hexdigest())
    (output/'version.json').write_text(json.dumps(meta,indent=2)+'\n','utf-8')
    print(target, meta)
    return meta


if __name__ == '__main__':
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument('sdk', type=Path)
    args.add_argument('output', type=Path)
    args.add_argument('--build', type=int, required=True)
    args.add_argument('--stamp', type=dt.datetime.fromisoformat, required=True)
    a = args.parse_args()
    build(a.sdk, a.output, a.build, a.stamp)

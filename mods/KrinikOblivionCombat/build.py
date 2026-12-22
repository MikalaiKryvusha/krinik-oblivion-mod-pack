"""Build the Full-only Mainspring DLL from source. Pass the same build stamp to both languages."""
import argparse
import datetime as dt
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
NAME = 'KrinikOblivionCombat'
SOURCES = ('combat.cpp', 'rules.hpp')


def build(sdk, output, number, stamp, test=False):
    if not 0 < number <= 65535 or stamp.tzinfo is None:
        raise ValueError('A positive 16-bit build number and a timestamp with UTC offset are required')
    for item in ('msprsdk', 'msprsdk_ue', 'msprsdk_rules'):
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
        for item in SOURCES:
            (work / item).write_bytes((HERE / item).read_bytes())
        (work / 'build_info.h').write_text(f'#define KOMP_BUILD {number}\n#define KOMP_TIME "{tag}"\n', 'ascii')
        option = '/DKOMP_COMBAT_TEST' if test else ''
        (work / 'compile.cmd').write_text(f'@call "{vc}" >nul || exit /b 1\n'
            f'cl /nologo /std:c++20 /utf-8 /EHsc /O2 /MT /LD /W4 /WX /external:I"{sdk.resolve()}" '
            f'/external:W0 {option} /Fe:{NAME}.dll combat.cpp /link /Brepro\n', 'ascii')
        subprocess.run(['cmd.exe', '/d', '/c', r'.\compile.cmd'], cwd=work, check=True)
        body = (work / (NAME + '.dll')).read_bytes()
    target = output / (NAME + '.dll')
    target.write_bytes(body)
    meta = dict(name=NAME, version='1.0.0', build=number, builtAt=tag, sha256=hashlib.sha256(body).hexdigest())
    if test:
        meta['test'] = True
    (output / 'version.json').write_text(json.dumps(meta, indent=2) + '\n', 'utf-8')
    print(target, meta)
    return meta


if __name__ == '__main__':
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument('sdk', type=Path)
    args.add_argument('output', type=Path)
    args.add_argument('--build', type=int, required=True)
    args.add_argument('--stamp', type=dt.datetime.fromisoformat, required=True)
    args.add_argument('--test', action='store_true', help='mirror check of the detection formula in the log')
    a = args.parse_args()
    build(a.sdk, a.output, a.build, a.stamp, a.test)

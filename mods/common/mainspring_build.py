"""Build one Mainspring DLL of the pack from source. The build.py of each module names its files, the rest is here."""
import argparse
import datetime as dt
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

COMMON = Path(__file__).resolve().with_name('krinik_mspr.hpp')


def build(folder, name, main, version, sdk, output, number, stamp):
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
        for item in (folder / main, *sorted(folder.glob('*.hpp')), COMMON, COMMON.with_name('krinik_manifest.hpp')):
            (work / item.name).write_bytes(item.read_bytes())
        (work / 'build_info.h').write_text(f'#define KOMP_BUILD {number}\n#define KOMP_TIME "{tag}"\n', 'ascii')
        (work / 'compile.cmd').write_text(f'@call "{vc}" >nul || exit /b 1\n'
            f'cl /nologo /std:c++20 /utf-8 /EHsc /O2 /MT /LD /W4 /WX /external:I"{sdk.resolve()}" '
            f'/external:W0 /Fe:{name}.dll {main} /link /Brepro\n', 'ascii')
        subprocess.run(['cmd.exe', '/d', '/c', r'.\compile.cmd'], cwd=work, check=True)
        body = (work / (name + '.dll')).read_bytes()
    target = output / (name + '.dll')
    target.write_bytes(body)
    meta = dict(name=name, version=version, build=number, builtAt=tag, sha256=hashlib.sha256(body).hexdigest())
    (output / 'version.json').write_text(json.dumps(meta, indent=2) + '\n', 'utf-8')
    print(target, meta)
    return meta


def command(build, text):
    args = argparse.ArgumentParser(description=text)
    args.add_argument('sdk', type=Path)
    args.add_argument('output', type=Path)
    args.add_argument('--build', type=int, required=True)
    args.add_argument('--stamp', type=dt.datetime.fromisoformat, required=True)
    a = args.parse_args()
    build(a.sdk, a.output, a.build, a.stamp)

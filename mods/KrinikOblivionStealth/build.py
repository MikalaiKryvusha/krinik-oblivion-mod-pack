"""Build KrinikOblivionStealth, hiding and attacks from hiding, from source: build.py <SDK headers> <output> --build <number> --stamp <time with offset>"""
from pathlib import Path
import runpy

HERE = Path(__file__).resolve().parent
COMMON = runpy.run_path(str(HERE.parent / 'common/mainspring_build.py'))


def build(sdk, output, number, stamp):
    return COMMON['build'](HERE, HERE.name, 'stealth.cpp', '1.0.0', sdk, output, number, stamp)


if __name__ == '__main__':
    COMMON['command'](build, __doc__)

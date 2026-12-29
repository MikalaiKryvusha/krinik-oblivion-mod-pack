"""Build the Anvil pier placement component of Outer Suburbs for Full."""
from pathlib import Path
import runpy

HERE = Path(__file__).resolve().parent
COMMON = runpy.run_path(str(HERE.parent / "common/mainspring_build.py"))


def build(sdk, output, number, stamp):
    return COMMON["build"](HERE, HERE.name, "quay.cpp", "1.0.0", sdk, output, number, stamp)


if __name__ == "__main__":
    COMMON["command"](build, __doc__)

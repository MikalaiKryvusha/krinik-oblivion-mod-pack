"""The owner of the speed through its walks, the real one and five broken ones. No game is started: python -B -I -X utf8 test_speed_owner.py

@guard test_speed_owner
THREAT: the world stays at a tenth, or the wheel and a kill undo each other. PROVED-AGAINST: five broken owners below, each must be seen.
GAP: that the game tells the module the key, the kill and the load. ON-REAL-PATH: NOT YET, KUMM testcases/TC_komp_wheel_slow.md
"""
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
BROKEN = {
    "a refused frame subscription is ignored": ("if (!world.watch()) return false;", "(void)world.watch();"),
    "a cause that goes takes the other one with it": ("causes &= ~static_cast<unsigned>(cause); settle();", "(void)cause; causes = 0; settle();"),
    "the end of a kill does not look at the wheel": ("causes &= ~static_cast<unsigned>(Kill);\n", "causes = 0;\n"),
    "a load does not let the world go": ("void stop() { causes = 0; settle(); }", "void stop() {}"),
    "the way back is tried once": ("if (held && !causes && world.giveBack()) held = false;", "if (held && !causes) { world.giveBack(); held = false; }"),
}


def environment():
    """What vcvars64 sets, asked once: it takes longer than the compiler itself."""
    where = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio/Installer/vswhere.exe"
    found = subprocess.check_output([where, "-latest", "-products", "*", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"])
    vc = Path(found.decode("utf8", "replace").strip()) / "VC/Auxiliary/Build/vcvars64.bat"
    said = subprocess.check_output(f'cmd.exe /d /s /c ""{vc}" >nul && set"').decode("oem", "replace")
    return dict(line.split("=", 1) for line in said.splitlines() if "=" in line[1:])


class Owner(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.env = environment()
        cls.cl = shutil.which("cl.exe", path=next(v for k, v in cls.env.items() if k.upper() == "PATH"))
        text = (HERE / "speed_owner.hpp").read_text("utf8")
        for name, (old, _) in BROKEN.items():
            assert text.count(old) == 1, "the place of this breakage is not there: " + name
        headers = {"": text, **{name: text.replace(old, new) for name, (old, new) in BROKEN.items()}}
        with ThreadPoolExecutor(3) as pool:
            cls.walks = dict(zip(headers, pool.map(cls.walk, headers.values())))

    @classmethod
    def walk(cls, header):
        with tempfile.TemporaryDirectory() as folder:
            work = Path(folder)
            (work / "speed_owner.hpp").write_text(header, "utf8", newline="\n")
            shutil.copy(HERE / "test_speed_owner.cpp", work)
            done = subprocess.run([cls.cl, "/nologo", "/std:c++20", "/utf-8", "/EHsc", "/W4", "/WX", "/Fe:walk.exe", "test_speed_owner.cpp"], cwd=work, env=cls.env, capture_output=True)
            if done.returncode:
                return "it does not compile", done.stdout.decode("oem", "replace")
            ran = subprocess.run([work / "walk.exe"], capture_output=True, timeout=20)
            return ran.returncode, ran.stdout.decode("utf8", "replace")

    def test_every_walk_ends_right(self):
        code, said = self.walks[""]
        self.assertEqual((code, said.strip()), (0, "every walk ends right"))

    def test_a_broken_owner_is_seen(self):
        for name in BROKEN:
            with self.subTest(name):
                code, said = self.walks[name]
                self.assertEqual(code, 1, said)
                print(name, "->", said.count("FAIL"), "steps wrong")


if __name__ == "__main__":
    unittest.main()

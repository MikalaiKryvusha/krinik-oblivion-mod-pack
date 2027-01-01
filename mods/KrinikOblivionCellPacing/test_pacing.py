"""The plugin on a private copy of the image of the game, and its allowance over simulated frames. No game runs.

  python -B -X utf8 test_pacing.py [folder for the built DLL]

@guard KrinikOblivionCellPacing
THREAT:         a village of a mod is made in one frame, or its things never come
PROVED-AGAINST: a limit for each queue of its own, the mutation in test_shared, and a spoiled byte at every place
GAP:            the queues here are numbers, the order and the contents of the real ones are the game's
ON-REAL-PATH:   laps of 1 January 2027 round the Imperial City, KUMM testcases/reports/2027-01-01_coord57.md
"""
import ctypes
import runpy
import struct
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
GAME = Path("D:/Games/Oblivion/Oblivion_Remastered")
NAME = "KrinikOblivionCellPacing"
OFFS, ONS = (0x4881C39, 0x4881E58), (0x4881C5B, 0x4881E7A)


def image():
    """The sections of the executable where Windows would put them, relocated by nobody: the plugin reads code bytes and one pointer."""
    raw = (GAME / "OblivionRemastered/Binaries/Win64/OblivionRemastered-Win64-Shipping.exe").read_bytes()
    pe = struct.unpack_from("<I", raw, 0x3C)[0]
    count, optional = struct.unpack_from("<H", raw, pe + 6)[0], struct.unpack_from("<H", raw, pe + 20)[0]
    size = struct.unpack_from("<I", raw, pe + 24 + 56)[0]
    k = ctypes.WinDLL("kernel32")
    k.VirtualAlloc.restype, k.VirtualAlloc.argtypes = ctypes.c_void_p, [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_uint, ctypes.c_uint]
    base = k.VirtualAlloc(None, size, 0x3000, 0x40)
    for i in range(count):
        virtual, address, length, at = struct.unpack_from("<4I", raw, pe + 24 + optional + 40 * i + 8)
        ctypes.memmove(base + address, raw[at:at + min(length, virtual)], min(length, virtual))
    ctypes.c_uint64.from_address(base + 0x7B026B0 + 0x28).value = base + 0x4590E60  # the loader of Windows would have relocated it
    return base, size


class Pacing(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        poison = runpy.run_path(str(ROOT / "tools/pack050/poison.py"))
        body = poison["build"](GAME, fixture=True, name=NAME, macro="KOMP_FIXTURE")
        cls.folder = Path(tempfile.mkdtemp(dir=ROOT / "_work"))
        (cls.folder / "fixture.dll").write_bytes(body)
        cls.dll = ctypes.CDLL(str(cls.folder / "fixture.dll"))
        cls.dll.testCopy.argtypes, cls.dll.testCopy.restype = [ctypes.c_void_p, ctypes.c_size_t], ctypes.c_uint
        cls.dll.testNext.argtypes, cls.dll.testNext.restype = [ctypes.c_double], ctypes.c_uint
        cls.dll.testRan.argtypes, cls.dll.testRan.restype = [ctypes.c_double, ctypes.c_double, ctypes.c_bool], None
        cls.dll.testAfter.argtypes, cls.dll.testAfter.restype = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_ubyte], None

    def test_unknown_code_changes_nothing(self):
        base, size = image()
        for at in (*OFFS, *ONS, 0x4590E66, 0x4590E7D, 0x458F42D, 0x45910B4, 0x45910FE, 0x4593930, 0x4881C55, 0xA1D36B):
            byte = ctypes.c_ubyte.from_address(base + at)
            byte.value ^= 1
            before = [bytes((ctypes.c_ubyte * 15).from_address(base + a)) for a in (*OFFS, *ONS)]
            self.assertNotEqual(self.dll.testCopy(base, size), 0, hex(at))
            self.assertEqual(before, [bytes((ctypes.c_ubyte * 15).from_address(base + a)) for a in (*OFFS, *ONS)])
            byte.value ^= 1

    def test_places(self):
        base, size = image()
        self.assertEqual(self.dll.testCopy(base, size), 0)
        targets = []
        for a in (*OFFS, *ONS):
            code = bytes((ctypes.c_ubyte * 15).from_address(base + a))
            self.assertEqual(code[:7], bytes.fromhex("498bcc488bd3e8"))
            self.assertEqual(code[11:], b"\x90" * 4)
            to = base + a + 11 + struct.unpack_from("<i", code, 7)[0]
            stub = bytes((ctypes.c_ubyte * 14).from_address(to))
            self.assertEqual(stub[:6], bytes.fromhex("ff2500000000"))
            targets.append(struct.unpack_from("<Q", stub, 6)[0])
        self.assertEqual((targets[0], targets[2]), (targets[1], targets[3]))
        self.assertNotEqual(targets[0], targets[2])
        self.assertEqual(self.dll.testCopy(base, size), OFFS[0])                    # a second plugin of the kind finds the places taken

    def test_deleted_queue(self):
        """The game deletes a queue whose last command was the end before the second call comes, answer 4. Nothing of it may be written."""
        base, size = image()
        self.assertEqual(self.dll.testCopy(base, size), 0)
        said = []
        call = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_bool)(lambda _, on: said.append(on))
        table = (ctypes.c_void_p * 20)(*[ctypes.cast(call, ctypes.c_void_p).value] * 20)
        manager = (ctypes.c_void_p * 1)(ctypes.addressof(table))
        for answer, limit in ((4, 0x11111111), (3, 3), (2, 3)):
            queue = (ctypes.c_uint * 38)(*[0x11111111] * 38)
            self.dll.testAfter(ctypes.addressof(manager), ctypes.addressof(queue), answer)
            self.assertEqual(list(queue), [0x11111111] * 32 + [limit] + [0x11111111] * 5, answer)
        self.assertEqual(said, [True] * 3)

    def play(self, queues, frame=1000 / 60, shared=True, start=None):
        """queues: lists of milliseconds, one for each thing. The runner goes over all of them twice a frame, as the game does. Returns the
        work of each frame and the seconds until everything was there. start: the clock goes on from there, the allowance stays as it is."""
        if start is None:
            self.dll.testReset()
        now, work, queues = start or 1000.0, [], [list(q) for q in queues]
        while any(queues) and len(work) < 6000:
            done = 0.0
            for _ in range(2):
                for q in queues:
                    if not q:
                        continue
                    allowed, took = (self.dll.testNext(now) if shared else 3), 0.0
                    while q and took <= allowed and (allowed or not shared):
                        took += q.pop(0)
                    now += took
                    done += took
                    if shared:
                        self.dll.testRan(now, took, bool(q))
            now += max(frame, 12 + done) - done
            work.append(done)
        return work, len(work) * frame / 1000

    def test_shared(self):
        village = [[0.6] * 250 for _ in range(7)]                                   # 1750 things, seven cells at once, a second of work
        work, seconds = self.play(village)
        self.assertLess(max(work), 9)
        self.assertLess(seconds, 6)
        self.assertGreater(max(self.play(village, shared=False)[0]), 40)            # a limit for each queue adds up, twice a frame

    def test_long_thing_is_paid_back(self):
        work, _ = self.play([[0.6] * 40 + [30.0] + [0.6] * 200])
        at = work.index(max(work))
        self.assertLess(sum(work[at + 1:at + 3]), 2)

    def test_everything_comes(self):
        for frame in (1000 / 144, 1000 / 60, 1000 / 25):
            _, seconds = self.play([[0.6] * 3000], frame)
            self.assertLess(seconds, 8, frame)                                      # 1.8 s of work, hurried after two seconds

    def test_pause(self):
        """A village behind a quiet time costs no more than the first one. Build 1 took the pause for a wait: 12.6 ms after 5 s, 18.6 after 12."""
        village = [[0.6] * 200]
        for pause in (400, 5000, 12000, 60000):
            first, seconds = self.play(village)                                     # from the beginning every time
            work, _ = self.play(village, start=1000 + seconds * 1000 + pause)
            self.assertLessEqual(max(work[:5]), max(first[:5]) + 0.7, pause)

    def test_quiet_world(self):
        self.dll.testReset()
        for i in range(500):
            self.assertGreaterEqual(self.dll.testNext(1000.0 + i * 16), 1)          # an empty queue takes nothing away
            self.dll.testRan(1000.0 + i * 16, 0.0, False)


if __name__ == "__main__":
    if len(sys.argv) > 1:
        out = Path(sys.argv.pop(1))
        out.mkdir(parents=True, exist_ok=True)
        (out / f"{NAME}.dll").write_bytes(runpy.run_path(str(ROOT / "tools/pack050/poison.py"))["build"](GAME, name=NAME))
        print("built", out / f"{NAME}.dll")
    unittest.main()

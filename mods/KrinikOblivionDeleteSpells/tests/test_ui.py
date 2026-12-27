"""Exercise UI callbacks and the native deletion protocol without starting TES or UE."""
from pathlib import Path
import argparse
import os
import shutil
import subprocess
import tempfile
import re

ROOT = Path(__file__).resolve().parents[1]
HEADER = """inline bool canStart = false;
inline int asked = -1, requests = 0, cancels = 0;
inline std::string spelling;
inline int nativeStarts = 0;
inline bool nativeOK = true;
inline bool promptActive = false;
inline std::string observedPrompt;
inline int promptId=0, permitted=0, revocations=0;
inline std::string expectedText;
int questionTicket() { return promptActive ? promptId : 0; }
void revokeQuestion(const char*) { promptActive=false; ++revocations; permitted=0; }
bool authorizeQuestion(int token,const std::string& value) {
    if (token!=questionTicket() || value!=expectedText) return false;
    permitted=token;
    return true;
}
bool wantsQuestion() { return promptActive; }
bool renderQuestion(const std::string& value, MsprFText&) {
    if (value.empty() && observedPrompt.empty()) return false;
    observedPrompt=value;
    if (value=="KrinikSpellPrompt") return true;
    revokeQuestion("wrong marker");
    return false;
}
bool checkDeleteBuild() { return canStart; }
bool initDelete() { ++nativeStarts; return canStart && nativeOK; }
void cancelSpell() { ++cancels; }
void requestSpell(int index, const char* text) { asked = index; spelling = text; ++requests; }
"""


def check_sites(image):
    """Compare every native entry before running the guard mutations."""
    import pefile
    with pefile.PE(str(image), fast_load=True) as pe:
        if pe.FILE_HEADER.TimeDateStamp != 0xf19077a4 or pe.OPTIONAL_HEADER.SizeOfImage != 0x9e1e000:
            raise ValueError("unrecognized game build")
        sites = re.findall(r"\{(0x[0-9a-f]+),\{(0x[0-9a-f,x]+)\}\}", (ROOT / "delete.hpp").read_text("utf8"))
        if len(set(rva for rva, _ in sites)) != 16:
            raise ValueError("incomplete address check")
        for rva, stock in sites:
            if pe.get_data(int(rva, 16), 8) != bytes(int(v, 16) for v in stock.split(",")):
                raise ValueError("unrecognized code at " + rva)
        for rva, name in [(0x6774440, "hoverCode"), (0x677cad0, "closeCode")]:
            nums = re.search(name + r"\[\]=\{([^}]+)", (ROOT / "delete.hpp").read_text("utf8"))
            if not nums or pe.get_data(rva,16) != bytes(int(v,0) for v in nums.group(1).split(",")):
                raise ValueError("unrecognized " + name)
        print("matched sixteen native sites and two hook prologues")


def run(sdk, work, common, mutate=False):
    vswhere = Path("C:/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe")
    vs = subprocess.check_output([vswhere, "-latest", "-products", "*", "-requires",
                                  "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                                  "-property", "installationPath"], text=True).strip()
    vc = Path(vs) / "VC/Auxiliary/Build/vcvars64.bat"
    if not vc.is_file():
        raise FileNotFoundError(vc)
    with tempfile.TemporaryDirectory(dir=work.resolve()) as folder:
        scratch = Path(folder)
        for src in (ROOT / "magic.cpp", ROOT / "selection.hpp", common / "krinik_mspr.hpp",
                    ROOT / "tests/test_magic.cpp"):
            shutil.copyfile(src, scratch / src.name)
        (scratch / "delete.hpp").write_text(HEADER, "ascii")
        for header in common.glob("krinik_manifest.hpp"):
            shutil.copyfile(header, scratch / header.name)
        (scratch / "build_info.h").write_text('#define KOMP_BUILD 1\n#define KOMP_TIME "2026-12-27T00:00:00+03:00"\n', "ascii")
        (scratch / "test.cmd").write_text(
            f'@call "{vc}" >nul || exit /b 1\n'
            f'cl /nologo /std:c++20 /utf-8 /EHsc /O2 /MT /W4 /WX /external:I"{sdk.resolve()}" '
            '/external:W0 test_magic.cpp || exit /b 1\n'
            '.\\test_magic.exe || exit /b 1\n'
            f'cl /nologo /std:c++20 /utf-8 /EHsc /O2 /MT /W4 /WX /external:I"{sdk.resolve()}" '
            '/external:W0 test_delete.cpp || exit /b 1\n'
            '.\\test_delete.exe\n', "ascii")
        # The UI test includes a stub first. The protocol test uses the real header.
        shutil.copyfile(ROOT / "delete.hpp", scratch / "real_delete.hpp")
        native = (ROOT / "tests/test_delete.cpp").read_text("utf8")
        (scratch / "test_delete.cpp").write_text(native.replace('"delete.hpp"', '"real_delete.hpp"'), "utf8")
        env = dict(os.environ, TEMP=folder, TMP=folder)
        subprocess.run(["cmd.exe", "/d", "/c", r".\test.cmd"], cwd=scratch, check=True, env=env)
        if not mutate:
            return
        mutations = (
            ("if (displayed.exchange(0)!=serial)", "if (false)", "safe && reset"),
            ("if (!dialog || dialog!=window || Native::messageTile()!=ownTile)", "if (false)", "safe && reset"),
            ("if (input.empty() && !rendered)", "if (false)", "Job::stage==Stage::asking && !Job::displayed"),
            ("if (waits>=maxFrames)", "if (true)", "Job::stage==Stage::waiting"),
            ("!Native::owns(dialog,discard)", "false", "Job::stage == Stage::idle"),
            ("visible.empty() || visible!=question", "visible.empty()", "!Job::authorize"),
            ("id==0x136", "id==0x135", "Job::stage == Stage::idle"),
            ("if (!yes)", "if (false)", "Job::stage == Stage::idle"),
            ("if (origin!=0x677dfcd)", "if (false)", "!Engine::verifyChoice"),
            ("if (choice!=1)", "if (false)", "!Engine::verifyChoice"),
            ("currentSpellIndex()!=index", "false", "Job::stage == Stage::idle"),
            ('if (resolve<Native>(fieldAt<void*>(pair,0),index)!=original) return refused("show spell identity");',
             'if (false) return refused("show spell identity");', "Job::stage == Stage::idle"),
            ('if (resolve<Native>(fieldAt<void*>(pair,0),index)!=original) return refused("apply spell identity");',
             'if (false) return refused("apply spell identity");', "Job::stage == Stage::idle"),
            ("!original.names(text)", "false", "Job::stage == Stage::idle"),
            ("revision==selectedRevision", "true", "Job::stage == Stage::idle"),
            ("if (replacedInPlace)", "if (false)", "Job::stage == Stage::idle"),
        )
        header = (ROOT / "delete.hpp").read_text("utf8")
        for before, after, expect in mutations:
            if header.count(before) != 1:
                raise ValueError("missing target " + before)
            (scratch / "real_delete.hpp").write_text(header.replace(before, after), "utf8")
            (scratch / "mutant.cmd").write_text(f'@call "{vc}" >nul || exit /b 1\n'
                f'cl /nologo /std:c++20 /utf-8 /EHsc /O2 /MT /external:I"{sdk.resolve()}" '
                '/external:W0 test_delete.cpp || exit /b 1\n.\\test_delete.exe\n', "ascii")
            result = subprocess.run(["cmd.exe", "/d", "/c", r".\mutant.cmd"], cwd=scratch,
                                    env=env, capture_output=True, timeout=90)
            if result.returncode != 2 or b"FAIL " + expect.encode() not in result.stderr:
                raise ValueError((before, result.returncode, result.stdout[-300:], result.stderr[-300:]))
            print("rejected broken guard", before)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sdk", type=Path)
    parser.add_argument("work", type=Path)
    parser.add_argument("--common", type=Path, default=ROOT.parent / "common")
    parser.add_argument("--mutate", action="store_true")
    parser.add_argument("--image", type=Path)
    args = parser.parse_args()
    if args.image:
        check_sites(args.image)
    run(args.sdk, args.work, args.common, args.mutate)

# make_res.py — the launcher window's pictures in formats .NET Framework reads (it reads no WebP; KUMM HOUSE_RULES 37: JPEG 95 and PNG).
# The look is the KOMP 0.2.0 window Nikolai called beautiful (2026-12-11 22:16, plan 84 step 5a): the wallpaper, the white logo and the
# «ivory» plates of github/design/assets. build.py embeds every file of res/ as «res.<name>».
# Run: python -I -X utf8 make_res.py   (needs ImageMagick «magick» in PATH)
# Six answers (KUMM researches/efficient-code): trigger — a manual run when a source picture changes; inputs — the files named below;
# N — one conversion per file; static — everything; budget — seconds; measurement — the printed sizes. [NOT-TESTED]
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent                      # OblivionRemastered
ASSETS = HERE.parent / "design" / "assets"
RES = HERE / "res"

# (source, res name, magick options): the wallpaper is opaque — JPEG 95; plates and the logo keep their alpha — PNG.
JOBS = [
    (ROOT / "art" / "wallpapers" / "KOMP_Wallpaper_1_v1_digitalart_4K_3840x2160.png", "wallpaper.jpg", ["-quality", "95"]),
    (ROOT / "art" / "logos" / "KOMP_Logo_White_v1.png", "logo-pack.png", []),
    (ASSETS / "engraved-divider.webp", "divider.png", []),
    # Stable source artwork for both programs. Re-encoding these on each run
    # embeds fresh PNG timestamps into the unchanged feedback executable.
    (ASSETS / "windows/plate-primary.png", "plate-primary.png", None),
    (ASSETS / "ivory-secondary-action.webp", "plate-secondary.png", []),
    (ASSETS / "windows/plate-square.png", "plate-square.png", None),
    (ASSETS / "ivory-window-language.webp", "plate-language.png", []),
    (ASSETS / "ivory-window-version.webp", "plate-version.png", []),
    (ASSETS / "windows/panel-ivory.png", "panel-ivory.png", None),
    # Значок окна и exe — тот же, что у лаунчера 0.2.0 (Николай 2026-12-11 22:29 «нет иконки утверженной»); копируется как есть.
    (HERE.parent / "launcher" / "Komp.Launcher.ico", "app.ico", None),
]


def main():
    if not shutil.which("magick"):
        sys.exit("ImageMagick «magick» not found in PATH")
    RES.mkdir(exist_ok=True)
    for src, name, opts in JOBS:
        if not src.exists():
            sys.exit("missing source: %s" % src)
        out = RES / name
        if opts is None:
            shutil.copyfile(src, out)
            print("%-20s %8d KB  <- %s (copied)" % (name, out.stat().st_size // 1024, src.name))
            continue
        r = subprocess.run(["magick", str(src), *opts, str(out)], capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit("magick failed on %s: %s" % (src.name, r.stderr[-300:]))
        print("%-20s %8d KB  <- %s" % (name, out.stat().st_size // 1024, src.name))


if __name__ == "__main__":
    main()

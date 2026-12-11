"""Build local Windows launcher and Fixed Vanilla ZIPs from this checkout."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parents[1]
PACK = ROOT / "pack/fixed-0.1.0"
PROJECT = ROOT / "launcher/Komp.Launcher.csproj"


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def bundle(folder, target, files):
    with tempfile.NamedTemporaryFile(dir=target.parent, suffix=".zip", delete=False) as handle:
        temporary = Path(handle.name)
    try:
        with zipfile.ZipFile(temporary, "w", zipfile.ZIP_DEFLATED, compresslevel=5) as archive:
            for name in sorted(files):
                archive.write(folder / name, name)
        with zipfile.ZipFile(temporary) as archive:
            if set(archive.namelist()) != files or archive.testzip() is not None:
                raise ValueError(f"Archive verification failed: {target.name}")
        temporary.replace(target)
    finally:
        temporary.unlink(missing_ok=True)


def build(output, archives, offline):
    catalog = json.loads((PACK / "catalog.json").read_text(encoding="utf-8"))
    version = catalog["release"]
    files = {"catalog.json", "README.md"}
    files.update(p.relative_to(PACK).as_posix() for p in (PACK / "licenses").glob("*.txt"))
    for item in catalog["artifacts"].values():
        if "entry" not in item:
            relative = "payload/" + item["source"]
            if digest(PACK / relative) != item["sha256"]:
                raise ValueError(f"Invalid packaged file {relative}")
            files.add(relative)
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="komp-publish-", dir=output) as temp:
        publish = Path(temp)
        subprocess.run(["dotnet", "publish", str(PROJECT), "-c", "Release", "-r", "win-x64",
                        "--self-contained", "true", "-p:PublishSingleFile=true", "-p:RestoreLockedMode=true", "-o", str(publish)], check=True)
        launcher_version = subprocess.check_output(['dotnet', 'msbuild', str(PROJECT), '-getProperty:Version'], text=True).strip()
        if {p.name for p in publish.iterdir()} != {f'KrinikOblivion_{launcher_version}.exe'}:
            raise ValueError('Expected the versioned standalone launcher executable')
        launcher = output / f"KOMP-Launcher-{launcher_version}-win-x64.zip"
        bundle(publish, launcher, {p.relative_to(publish).as_posix() for p in publish.rglob("*") if p.is_file()})
        if offline:
            complete = output / f"KOMP-Fixed-{version}-Offline-win-x64.zip"
            with tempfile.NamedTemporaryFile(dir=output, delete=False) as handle:
                temporary = Path(handle.name)
            try:
                with zipfile.ZipFile(temporary, "w", allowZip64=True) as zip_out:
                    for p in sorted(publish.rglob("*")):
                        if p.is_file():
                            zip_out.write(p, p.relative_to(publish).as_posix(), zipfile.ZIP_DEFLATED)
                    for name in sorted(files):
                        zip_out.write(PACK / name, name, zipfile.ZIP_DEFLATED)
                    for name, archive in catalog["archives"].items():
                        original = archives / name
                        if not original.is_file() or digest(original) != archive["sha256"]:
                            raise ValueError(f"Original archive required: {name} ({archive['url']})")
                        zip_out.write(original, "payload/" + name, zipfile.ZIP_STORED)
                with zipfile.ZipFile(temporary) as check:
                    if check.testzip() is not None:
                        raise ValueError("Offline bundle failed CRC verification")
                temporary.replace(complete)
            finally:
                temporary.unlink(missing_ok=True)
    pack = output / f"KOMP-Pack-{version}.zip"
    with tempfile.TemporaryDirectory(prefix="komp-pack-", dir=output) as temp:
        source = Path(temp) / ("Krinik_Oblivion_" + version.replace(".", "_"))
        source.mkdir()
        for name in files:
            dest = source / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(PACK / name, dest)
        for name, archive in catalog["archives"].items():
            if archive.get("bundled"):
                original = archives / name
                if not original.is_file() or digest(original) != archive["sha256"]:
                    raise ValueError(f"Original archive required: {name} ({archive['url']})")
                relative = "payload/" + name
                shutil.copyfile(original, source / relative)
                files.add(relative)
        bundle(source, pack, files)
        subprocess.run([sys.executable, "-I", str(ROOT / "pack/make_manifest.py"), str(source),
                        "--tag", "v" + version, "--version", version,
                        "--out", str(output / ("files-" + version))], check=True)
    products = [launcher, pack]
    if offline:
        products.append(complete)
    sums = "".join(f"{digest(p)}  {p.name}\n" for p in products)
    (output / "SHA256SUMS.txt").write_text(sums, encoding="ascii")
    print(sums, end="")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--archives", type=Path, required=True, help="directory with the pinned original archives")
    parser.add_argument("--offline", action="store_true", help="build a local all-in-one ZIP with the supplied author archives")
    args = parser.parse_args()
    build(args.output.resolve(), args.archives.resolve(), args.offline)

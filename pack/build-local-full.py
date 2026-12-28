"""Assemble the private four-profile December 10 candidate from pinned local inputs."""
import argparse
import hashlib
import json
import os
import re
import runpy
from pathlib import Path
import shutil
import subprocess
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parent
FIXED = ROOT / "fixed-0.1.0"
LOCK = ROOT / "full-0.1.0/snapshot.json"
ORDER = "OblivionRemastered/Content/Dev/ObvData/Data/Plugins.txt"


def copy_checked(source, dest, size, digest):
    dest.parent.mkdir(parents=True, exist_ok=True)
    if dest.exists():
        with source.open("rb") as reader:
            if source.stat().st_size != size or hashlib.file_digest(reader, "sha256").hexdigest() != digest:
                raise ValueError(f"Unexpected repeated input: {source.name}")
        return
    with source.open("rb") as reader, dest.open("xb") as writer:
        actual = hashlib.sha256()
        while chunk := reader.read(1024 * 1024):
            writer.write(chunk)
            actual.update(chunk)
    if dest.stat().st_size != size or actual.hexdigest() != digest:
        raise ValueError(f"Unexpected content: {source.name}")


def snapshot_payload(game, payload, item):
    src = game / item["path"]
    digest, size = item["sha256"], item["bytes"]
    if item["path"].endswith("/RabbitsRealLightsAndLandscapes/scripts/main.lua"):
        # The remaster's ExecuteConsoleCommand requires a fourth (write-to-log) argument.
        patched_digest = "2f28d0e697c63854f1b77bfe28cf098dfb32b8c24f74c453c0bf1975a6f423e0"
        data = src.read_bytes()
        actual = hashlib.sha256(data).hexdigest()
        if actual == digest:
            data = re.sub(rb'(?m)^(\s*ksl:ExecuteConsoleCommand\(engine, "[^"\r\n]+", nil)\)', rb'\1, true)', data)
        if hashlib.sha256(data).hexdigest() != patched_digest:
            raise ValueError(f"Unexpected lighting script: {src}")
        dest = payload / "full" / patched_digest
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data)
        return dest.relative_to(payload).as_posix(), len(data), patched_digest
    source = "full/" + digest
    copy_checked(src, payload / source, size, digest)
    return source, size, digest


def assemble(out, game, archives, map_archive, launcher):
    snap = json.loads(LOCK.read_text(encoding="utf-8"))
    base_recipe = (FIXED / "catalog.json").read_bytes()
    catalog = json.loads(base_recipe)
    # TEMP_MIGRATION 2026-12-28 | pack 0.1.0 | from earlier Fixed and Full 0.1.0 recipes | publish predecessor digests for same-version upgrades | remove when no supported local revision needs those predecessor lists
    catalog["fixedBaseRecipe"] = hashlib.sha256(base_recipe).hexdigest()
    catalog["previousRecipe"] = hashlib.sha256((ROOT / "compat/dec10-010/catalog.json").read_bytes()).hexdigest()
    catalog["previousRecipes"] = [hashlib.sha256((ROOT / "compat/manager-010/catalog.json").read_bytes()).hexdigest(),
                                  "a0819d14c02ed1e5a9f845d45dbfa0e8b0779cca8a0588629b441e87ed96fea3",
                                  "9e1f1ed63dc23674ab85cabc1e18ea771d3536c9ddcc8ca9d2c2a89c7250b793",
                                  "c50d7091849ce25f193413f209b29f999353d94d05dfc83826528f2fd6bfbf80"]
    catalog["previousRecipes"].extend(['5bced81a928d3b94f1fd3c45da315df76c4dbaae8aad420f32f5a6154af9ee0d', 'd211f2e42f0e1072202747e6d6d9dac51d1a63c48b61c566d20abd4a109ff3d9'])
    if snap["release"] != catalog["release"]:
        raise ValueError("Base and overlay releases differ")
    expected_exe = "KrinikOblivion_" + subprocess.check_output(
        ["dotnet", "msbuild", str(ROOT.parent / "launcher/Komp.Launcher.csproj"), "-getProperty:Version"],
        text=True).strip() + ".exe"
    if launcher.name != expected_exe or not launcher.is_file():
        raise ValueError(f"Expected {expected_exe}")
    version = expected_exe.removeprefix("KrinikOblivion_").removesuffix(".exe")
    resource = subprocess.check_output(["powershell", "-NoProfile", "-Command",
        "(Get-Item -LiteralPath $env:KOMP_BUILD_LAUNCHER).VersionInfo.ProductVersion"],
        env=dict(os.environ, KOMP_BUILD_LAUNCHER=str(launcher.resolve())), text=True).strip()
    if resource.split("+", 1)[0] != version:
        raise ValueError(f"Launcher version resource does not match {expected_exe}")
    shutil.copyfile(launcher, out / expected_exe)
    shutil.copyfile(LOCK.parent / "README.md", out / "README.md")
    guides = out / "docs/guide"
    guides.mkdir(parents=True)
    for language in ("RU", "EN"):
        filename = f"KOMP-{snap['release']}-{language}.pdf"
        shutil.copyfile(ROOT.parent / "docs/guide" / filename, guides / filename)
    release_notes = ROOT.parent / "docs/releases" / (snap["release"] + ".md")
    (out / "docs/releases").mkdir()
    shutil.copyfile(release_notes, out / "docs/releases" / release_notes.name)
    shutil.copytree(FIXED / "licenses", out / "licenses")
    payload = out / "payload"
    for item in catalog["artifacts"].values():
        if "entry" not in item:
            copy_checked(FIXED / "payload" / item["source"], payload / item["source"], item["size"], item["sha256"])
    for name, archive in catalog["archives"].items():
        copy_checked(archives / name, payload / name, archive["size"], archive["sha256"])

    extras = {"ru": [], "en": []}
    manager = out / "payload/manager"
    runpy.run_path(str(ROOT / "build-manager.py"))["build"](manager, catalog["release"])
    for path in sorted(manager.rglob("*")):
        if not path.is_file():
            continue
        rel = path.relative_to(manager).as_posix()
        key = "manager/" + rel
        with path.open("rb") as stream:
            digest = hashlib.file_digest(stream, "sha256").hexdigest()
        catalog["artifacts"][key] = dict(
            path="OblivionRemastered/Binaries/Win64/ue4ss/Mods/KrinikOblivionManager/" + rel,
            source=key, size=path.stat().st_size, sha256=digest, original=None)
        for ids in extras.values():
            ids.append(key)
    for item in snap["files"]:
        rel = item["path"]
        source, size, digest = snapshot_payload(game, payload, item)
        key = "full/" + rel
        catalog["artifacts"][key] = dict(path=rel, source=source, size=size,
                                         sha256=digest, original=item.get("original"))
        for language in ([item["language"]] if "language" in item else extras):
            extras[language].append(key)

    entry = snap["englishMap"]
    with map_archive.open("rb") as f:
        if hashlib.file_digest(f, "sha256").hexdigest() != entry["archiveSha256"]:
            raise ValueError("Incorrect English map archive")
    data = subprocess.check_output([str(Path(os.environ["SystemRoot"]) / "System32/tar.exe"),
                                    "-xOf", str(map_archive), entry["path"]])
    if len(data) != entry["bytes"] or hashlib.sha256(data).hexdigest() != entry["sha256"]:
        raise ValueError("Incorrect English map input")
    (payload / "full-map-en.json").write_bytes(data)
    catalog["artifacts"]["full-map-en"] = dict(path=entry["path"], source="full-map-en.json",
        size=len(data), sha256=entry["sha256"], original=None)
    extras["en"].append("full-map-en")

    for base in list(catalog["profiles"]):
        language = base["language"]
        order_key = "order-full-" + language
        old_order = next(catalog["artifacts"][k] for k in base["artifacts"] if catalog["artifacts"][k]["path"] == ORDER)
        names = snap["plugins"][language]
        content = ("\r\n".join(names) + "\r\n").encode("utf-8")
        filename = order_key + ".txt"
        (payload / filename).write_bytes(content)
        catalog["artifacts"][order_key] = dict(path=ORDER, source=filename, size=len(content),
            sha256=hashlib.sha256(content).hexdigest(), original=old_order["original"])
        ids = [k for k in base["artifacts"] if catalog["artifacts"][k]["path"] != ORDER]
        catalog["profiles"].append(dict(id="full", language=language, plugins=names,
            artifacts=ids + extras[language] + [order_key], voice=base["voice"], launch="obse", preparation="full-dec10-maps"))
    (out / "catalog.json").write_text(json.dumps(catalog, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def archive_bundle(bundle, destination):
    with zipfile.ZipFile(destination, "x", allowZip64=True) as archive:
        for item in sorted(bundle.rglob("*")):
            if item.is_file():
                compression = zipfile.ZIP_DEFLATED if item.suffix.lower() in {".exe", ".txt", ".json"} else zipfile.ZIP_STORED
                archive.write(item, item.relative_to(bundle).as_posix(), compress_type=compression)
    with zipfile.ZipFile(destination) as archive:
        if bad := archive.testzip():
            raise ValueError(f"ZIP verification failed: {bad}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("game", "archives", "map-archive", "launcher", "output"):
        parser.add_argument("--" + name, required=True, type=Path)
    args = parser.parse_args()
    dest = args.output.resolve()
    if dest.exists():
        parser.error("Choose a new output directory")
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent, prefix="komp-full-") as temp:
        bundle = Path(temp) / "bundle"
        bundle.mkdir()
        assemble(bundle, args.game, args.archives, args.map_archive, args.launcher)
        if dest.suffix.lower() == ".zip":
            packed = Path(temp) / "offline.zip"
            archive_bundle(bundle, packed)
            packed.rename(dest)
        else:
            bundle.rename(dest)
    print(dest)


if __name__ == "__main__":
    main()

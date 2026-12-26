"""Produce a complete X.Y.0 or a single cumulative patch from verified full exports.

Keep the output separate from the complete local staging directory. Only upload
the output after comparing the base with the retained public release inventory.
"""
import argparse
import hashlib
import html
import json
from pathlib import Path
import re
import shutil
import tempfile
import zipfile


def units(manifest):
    """Transport identity includes the name, length and entire unit digest."""
    result = {}
    paths = set()
    for row in manifest["files"]:
        name = row["path"]
        if (not name or name.casefold() in paths or "\\" in name or ":" in name or
                any(part in ("", ".", "..") for part in name.split("/")) or
                row["size"] < 0 or not re.fullmatch("[a-f0-9]{64}", row["sha256"])):
            raise ValueError(f"Bad or duplicate file path: {name}")
        paths.add(name.casefold())
    if not any(row["path"] == "catalog.json" for row in manifest["files"]):
        raise ValueError("Missing catalog")
    groups = {g["asset"]: g for g in manifest["groups"]}
    if len(groups) != len(manifest["groups"]):
        raise ValueError("Duplicate group")
    for entry in manifest["files"]:
        if sum(k in entry for k in ("asset", "group", "parts")) != 1:
            raise ValueError("Ambiguous unit")
        pieces = [groups[entry["group"]]] if "group" in entry else entry.get("parts", [entry])
        if not pieces or ("parts" in entry and sum(p["size"] for p in pieces) != entry["size"]):
            raise ValueError("Invalid split")
        for piece in pieces:
            name = piece["asset"]
            identity = (piece["size"], piece["sha256"])
            if (not re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9._-]*", name) or
                    name.lower() in ("manifest.json", "cumulative.json") or
                    not 0 <= identity[0] < 2**31 or not re.fullmatch("[a-f0-9]{64}", identity[1]) or
                    result.setdefault(name, identity) != identity):
                raise ValueError(f"Bad or conflicting unit {name}")
    if len(set(n.lower() for n in result)) != len(result):
        raise ValueError("Case collision")
    return result


def plan(base_bytes, target):
    """Always compare to the series root, even when intermediate releases exist."""
    version = target["version"]
    if not re.fullmatch(r"(?:0|[1-9]\d*)(?:\.(?:0|[1-9]\d*)){2}", version):
        raise ValueError("Expected stable X.Y.Z")
    def check(m, v):
        if (m["format"] != 1 or "base" in m or m["version"] != v or m["tag"] != "v" + v or
                m["root"] != "Krinik_Oblivion_Mod_Pack_" + v.replace(".", "_")):
            raise ValueError(f"Expected standalone {v}")
    check(target, version)
    wanted = units(target)
    if version.endswith(".0"):
        if base_bytes is not None:
            raise ValueError("A full release cannot depend on a base")
        return target
    if not base_bytes:
        raise ValueError("A patch needs the complete X.Y.0 manifest")
    base = json.loads(base_bytes)
    check(base, version.rsplit(".", 1)[0] + ".0")
    previous = units(base)
    catalog, = [f for f in target["files"] if f["path"] == "catalog.json"]
    local = {catalog.get("asset"), catalog.get("group")} | {p["asset"] for p in catalog.get("parts", [])}
    reused = sorted(n for n, value in wanted.items() if n not in local and previous.get(n) == value)
    return dict(target, format=2, base=dict(tag=base["tag"], sha256=hashlib.sha256(base_bytes).hexdigest(),
                                           assets=reused))


def verify(folder, required):
    for name, (size, digest) in required.items():
        path = folder / name
        if not path.is_file() or path.is_symlink() or path.stat().st_size != size:
            raise ValueError(f"Missing or incomplete {name}")
        with path.open("rb") as stream:
            if hashlib.file_digest(stream, "sha256").hexdigest() != digest:
                raise ValueError(f"Corrupt {name}")


def check_destination(path):
    """Mirror Komp.CheckArtifactPath before producing player-facing assets."""
    if (not path.startswith(("OblivionRemastered/", "MagicLoader/", "KrinikOblivionModPack/")) or
            path.casefold() == "oblivionremastered/binaries/win64/oblivionremastered-win64-shipping.exe"):
        raise ValueError(f"Outside the managed game paths: {path}")
    for part in path.split("/"):
        stem = part.partition(".")[0].rstrip().upper()
        if (not part or part.endswith((" ", ".")) or re.search(r'[\x00-\x1f<>:"\\|?*]', part) or
                "~" in part and part != "~mods" or
                re.fullmatch(r"CON|PRN|AUX|NUL|CONIN\$|CONOUT\$|(?:COM|LPT)[1-9¹²³]", stem)):
            raise ValueError(f"Invalid Windows destination: {path}")


def validate_catalog(folder, manifest):
    """Match the actual staged catalog to the final payload, including voice variants."""
    files = {f["path"]: f for f in manifest["files"]}
    row = files["catalog.json"]
    if "group" in row:
        with zipfile.ZipFile(folder / row["group"]) as archive:
            raw = archive.read("catalog.json")
    elif "asset" in row:
        raw = (folder / row["asset"]).read_bytes()
    else:
        raw = b"".join((folder / p["asset"]).read_bytes() for p in row["parts"])
    if len(raw) != row["size"] or hashlib.sha256(raw).hexdigest() != row["sha256"]:
        raise ValueError("Invalid catalog bytes")
    catalog = json.loads(raw)
    if catalog.get("release") != manifest["version"] or not catalog.get("profiles"):
        raise ValueError("Wrong catalog release or missing profiles")
    fingerprint = catalog.get("executableSha256", "")
    if not re.fullmatch("[a-f0-9]{64}", fingerprint):
        raise ValueError("Invalid catalog game fingerprint")
    for item in catalog["artifacts"].values():
        check_destination(item["path"])
    profiles = catalog["profiles"] + catalog.get("voiceVariants", [])
    expected = {(e, lang, voice) for e in ("fixed", "full") for lang in ("ru", "en")
                for voice in ("original", "SynthVoiceRu")}
    actual = {(p.get("id"), p.get("language"), p.get("voice")) for p in profiles}
    if (actual != expected or len(profiles) != len(expected) or len(catalog["profiles"]) != 4 or
            any((p["language"] == "ru") != (p["voice"] == "SynthVoiceRu") for p in catalog["profiles"])):
        raise ValueError("Invalid catalog profile matrix")
    ops = required_operations(catalog)
    for profile in profiles:
        destinations = set()
        if not profile.get("artifacts"):
            raise ValueError("Empty catalog profile")
        for key in profile["artifacts"]:
            item = catalog["artifacts"].get(key)
            entry = files.get(item["source"]) if item else None
            if (not entry or item["source"] != "payload/" + item["sha256"] or
                    entry["size"] != item["size"] or entry["sha256"] != item["sha256"]):
                raise ValueError(f"Missing or mismatched catalog payload: {key}")
            dest = item["path"].casefold()
            if dest in destinations:
                raise ValueError(f"Duplicate catalog destination: {dest}")
            destinations.add(dest)
        if (profile["id"] == "full" and "mspr.quickbar.setBooleanOnce" in ops and
                "oblivionremastered/binaries/win64/mspr/mods/msprquickbar.dll" not in destinations):
            raise ValueError("Missing catalog dependency for Quickbar")
        launch = (profile.get("launch") or "OblivionRemastered.exe").casefold()
        if not launch.endswith(".exe") or launch != "oblivionremastered.exe" and launch not in destinations:
            raise ValueError("Invalid catalog launch entry")
    return catalog


def verify_members(manifest, full, base):
    """Check assembled content using the staged files and the actual inherited units."""
    grouped = {}
    inherited = set(manifest.get("base", {}).get("assets", []))
    for row in manifest["files"]:
        if "group" in row:
            grouped.setdefault(row["group"], []).append(row)
        elif "parts" in row:
            assembled = hashlib.sha256()
            for part in row["parts"]:
                asset = part["asset"]
                folder = base if asset in inherited else full
                with (folder / asset).open("rb") as stream:
                    while block := stream.read(1024 * 1024):
                        assembled.update(block)
            if assembled.hexdigest() != row["sha256"]:
                raise ValueError(f"Invalid assembled file: {row['path']}")
    for name, rows in grouped.items():
        folder = base if name in inherited else full
        with zipfile.ZipFile(folder / name) as archive:
            members = archive.namelist()
            if len(members) != len(set(members)):
                raise ValueError(f"Duplicate member in {name}")
            for row in rows:
                try:
                    info = archive.getinfo(row["path"])
                except KeyError as error:
                    raise ValueError(f"Missing member in {name}") from error
                with archive.open(info) as stream:
                    if info.file_size != row["size"] or hashlib.file_digest(stream, "sha256").hexdigest() != row["sha256"]:
                        raise ValueError(f"Invalid member in {name}")


def required_operations(catalog):
    """Derive transport prerequisites directly from the validated recipe."""
    required = {"voiceVariants"} if catalog.get("voiceVariants") else set()
    for profile in catalog.get("profiles", []) + catalog.get("voiceVariants", []):
        switches = profile.get("launchArguments", [])
        if (not isinstance(switches, list) or len(switches) > 8 or
                any(not isinstance(s, str) or not re.fullmatch(r"-[a-zA-Z][a-zA-Z0-9_-]{0,62}", s) for s in switches) or
                len(set(s.lower() for s in switches)) != len(switches)):
            raise ValueError("Invalid launch switches")
    ids, targets = set(), set()
    edits = catalog.get("configEdits", [])
    if not isinstance(edits, list) or len(edits) > 256:
        raise ValueError("Invalid catalog operations")
    immutable = {a["path"].casefold() for a in catalog.get("artifacts", {}).values()}
    for edit in edits:
        if not isinstance(edit, dict):
            raise ValueError("Invalid catalog operation")
        identifier, op = edit.get("id"), edit.get("operation")
        config, section, key = (edit.get(k) for k in ("config", "section", "key"))
        if not isinstance(identifier, str) or not re.fullmatch(r"[a-z0-9][a-z0-9.-]{0,95}", identifier) or identifier in ids:
            raise ValueError("Invalid or repeated configuration edit ID")
        ids.add(identifier)
        if op == "setBooleanOnce":
            if (len(edit) != 6 or edit.get("edition") != "full" or config != "mspr.quickbar" or
                    key not in ("bHideSheathed", "bNumbers") or type(edit.get("value")) is not int or edit["value"] not in (0, 1)):
                raise ValueError(f"Unsupported catalog operation: {identifier}")
            required.add("mspr.quickbar.setBooleanOnce")
        else:
            if (len(edit) != 7 or op not in ("defaultIni", "setIniOnce") or edit.get("edition") not in ("fixed", "full") or
                    not isinstance(config, str) or not re.fullmatch(r"OblivionRemastered/Binaries/Win64/(?:MSPR/config/|OBSE/Plugins/|ue4ss/Mods/[A-Za-z0-9_-]+/)[A-Za-z0-9_][A-Za-z0-9_.-]{0,95}\.ini", config) or
                    config.casefold() in immutable or config.lower() == "oblivionremastered/binaries/win64/mspr/config/mspr.quickbar.ini" or
                    any(not isinstance(n, str) or not re.fullmatch(r"[A-Za-z0-9_][A-Za-z0-9_ .:-]{0,95}", n) or n.endswith(" ") for n in (section, key)) or
                    not isinstance(edit.get("value"), str) or not re.fullmatch(r"[A-Za-z0-9_+.,-]{1,128}", edit["value"])):
                raise ValueError(f"Unsupported INI operation: {identifier}")
            check_destination(config)
            required.add("ini.v1")
        target = (edit["edition"], config.lower(), (section or "").lower(), key.lower())
        if target in targets:
            raise ValueError(f"Multiple writers for {config} {key}")
        targets.add(target)
    return sorted(required)


def voice_authors(catalog):
    """Whose Russian voices each edition holds. The launcher shows the name before it has loaded the catalogue, so the list carries it too."""
    names = catalog.get("voiceAuthors")
    if names is None:
        return {}
    if (not isinstance(names, dict) or set(names) != {"fixed", "full"} or
            any(not isinstance(n, str) or not re.fullmatch(r"[^\x00-\x1f\x7f-\x9f]{1,40}", n) for n in names.values())):
        raise ValueError("Invalid names of the voices")
    return {"voiceAuthors": names}


def release_notes(body, manifest):
    """Convert the single legacy discovery marker, retaining language and voice metadata."""
    header = re.compile(r"<!-- krinik-game: (\d+(?:\.\d+){1,3}) sha256:([a-f0-9]{64}) -->")
    if not header.match(body) or "krinik-series:" in body.lower() or body.lower().count("krinik-game:") != 1:
        raise ValueError("Missing or ambiguous source marker")
    if manifest["format"] != 1:
        # Format 3 needs no pin: every piece in its list carries its own digest (pieces.py).
        pin = " base:" + manifest["base"]["sha256"] if manifest["format"] == 2 else ""
        body = header.sub(rf"<!-- krinik-series: {manifest['format']} game:\1 sha256:\2{pin} -->", body, count=1)
        if re.search(r"krinik-game:", body, re.I):
            raise ValueError("Legacy launcher can discover this patch")
    return body


def check_release_content(catalog, notes):
    """Reject trial leftovers at delivery time, without restricting local composition."""
    guide = f"KrinikOblivionModPack/Krinik_Oblivion_Mod_Pack_{catalog['release']}_guide.pdf"
    problems = []
    for profile in catalog["profiles"] + catalog.get("voiceVariants", []):
        paths = [catalog["artifacts"][key]["path"] for key in profile["artifacts"]]
        found = [path for path in paths if path.casefold().endswith("_guide.pdf")]
        if found != [guide]:
            variant = "/".join(profile[k] for k in ("id", "language", "voice"))
            problems.append(f"{variant} expected {guide}, found {found}")
    text = html.unescape(notes).casefold()
    text = re.sub(r"<br\s*/?>", " ", text)
    text = re.sub(r"<[^>]*>|[*_`~]", "", text)
    if re.search(r"\b(?:тестов|пробн)\w*\s+сборк\w*\b|\bсборка\s+пока\s+не\s+вышла\b", text):
        problems.append("RU test-build marker")
    if re.search(r"\b(?:test|trial)[\s-]+build\b|\bthis build has not been released\b", text):
        problems.append("EN test-build marker")
    if re.search(r"<!--\s*draft\s*:", notes, re.I):
        problems.append("draft release notes")
    if problems:
        raise ValueError("Release content: " + " | ".join(problems))


def stage(full, base, out, notes=None):
    if out.exists() or any(out.resolve().is_relative_to(d.resolve()) for d in (full, base) if d):
        raise ValueError("Choose a fresh output directory outside both inputs")
    target = json.loads((full / "manifest.json").read_bytes())
    original = (base / "manifest.json").read_bytes() if base else None
    final = plan(original, target)
    catalog = validate_catalog(full, final)
    required = required_operations(catalog)
    if "requiredOperations" in final and final["requiredOperations"] != required:
        raise ValueError("The manifest and catalog operations differ")
    names = voice_authors(catalog)
    if final.get("voiceAuthors", names.get("voiceAuthors")) != names.get("voiceAuthors"):
        raise ValueError("The manifest and the catalog name other voices")
    final = dict(final, requiredOperations=required, **names)
    notes_out = out.with_name(out.name + ".notes.md")
    body = notes.read_text("utf8") if notes else ""
    check_release_content(catalog, body)
    if notes:
        if notes_out.exists():
            raise ValueError(f"Existing release notes: {notes_out}")
        text = release_notes(body, final)
        marker = f'<!-- krinik-game: {catalog["gameVersion"]} sha256:{catalog["executableSha256"]} -->'
        if not body.startswith(marker) or "<!-- krinik-voice: independent -->" not in body:
            raise ValueError("Release notes do not identify the catalog game and voice choices")
        if notes.resolve().is_relative_to(out.resolve()):
            raise ValueError("Store release notes outside the asset directory")
    inherited = set(final.get("base", {}).get("assets", []))
    all_units = units(final)
    send = {k:v for k,v in all_units.items() if k not in inherited}
    if len(send) >= 1000:
        raise ValueError("Too many release assets")
    if base:
        verify(base, {k:all_units[k] for k in inherited})
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as tmp:
        folder = Path(tmp) / "publish"
        folder.mkdir()
        for name in send:
            if (full / name).is_symlink():
                raise ValueError(name)
            shutil.copyfile(full / name, folder / name)
        verify(folder, send)
        verify_members(final, folder, base)
        meta = json.dumps(final, ensure_ascii=False, separators=(",", ":")).encode()
        (folder / ("cumulative.json" if base else "manifest.json")).write_bytes(meta)
        if notes:
            with notes_out.open("x", encoding="utf8", newline="\n") as stream:
                stream.write(text)
        try:
            folder.rename(out)
        except OSError:
            if notes:
                notes_out.unlink()
            raise
    print(final["tag"], "reuse", len(inherited), "upload", len(send)+1, "assets",
          sum(v[0] for v in send.values())+len(meta), "bytes including", len(meta), "metadata")
    return final


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("full", type=Path)
    cli.add_argument("out", type=Path)
    cli.add_argument("--base", type=Path)
    cli.add_argument("--notes", type=Path, required=True, help="Local full notes to adapt into <output>.notes.md")
    args = cli.parse_args()
    stage(args.full, args.base, args.out, args.notes)

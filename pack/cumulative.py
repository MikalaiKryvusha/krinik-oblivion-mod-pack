"""Produce a complete X.Y.0 or a single cumulative patch from verified full exports.

Keep the output separate from the complete local staging directory. Only upload
the output after comparing the base with the retained public release inventory.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import tempfile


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


def release_notes(body, manifest):
    """Convert the single legacy discovery marker, retaining language and voice metadata."""
    header = re.compile(r"<!-- krinik-game: (\d+(?:\.\d+){1,3}) sha256:([a-f0-9]{64}) -->")
    if not header.match(body) or "krinik-series:" in body.lower():
        raise ValueError("Missing or ambiguous source marker")
    if manifest["format"] == 2:
        body = header.sub(r"<!-- krinik-series: 2 game:\1 sha256:\2 base:" +
                          manifest["base"]["sha256"] + " -->", body, count=1)
        if re.search(r"krinik-game:", body, re.I):
            raise ValueError("Legacy launcher can discover this patch")
    return body


def stage(full, base, out, notes=None):
    if out.exists() or any(out.resolve().is_relative_to(d.resolve()) for d in (full, base) if d):
        raise ValueError("Choose a fresh output directory outside both inputs")
    target = json.loads((full / "manifest.json").read_bytes())
    original = (base / "manifest.json").read_bytes() if base else None
    final = plan(original, target)
    notes_out = out.with_name(out.name + ".notes.md")
    if notes:
        if notes_out.exists():
            raise ValueError(f"Existing release notes: {notes_out}")
        text = release_notes(notes.read_text("utf8"), final)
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
        if base:
            meta = json.dumps(final, ensure_ascii=False, separators=(",", ":")).encode()
            (folder / "cumulative.json").write_bytes(meta)
        else:
            meta = (full / "manifest.json").read_bytes()
            (folder / "manifest.json").write_bytes(meta)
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

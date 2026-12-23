"""A pack release made of its news. Everything older is named by the release where it already lies.

    python -B -I -X utf8 pack/pieces.py stage <export folder> <new folder> --version 0.4.5 --notes <text.md> [--cache <folder>]
    python -B -I -X utf8 pack/pieces.py check <staged folder>
    python -B -I -X utf8 pack/pieces.py needed

stage   writes only the files GitHub does not have yet, cumulative.json (format 3) and <new folder>.notes.md, the text with the mark for the
        launcher. Nothing is uploaded.
check   compares the staged list with the live releases: every piece in its release, by name, size and SHA-256. Run it right before a publication
        and once more after it. Exit 1 on any difference.
needed  says for every pack release which other releases take pieces from it. Run it before a release or one of its files is deleted or replaced.
--feed  names a saved list of releases or an address, for tests. Without it the live list comes from gh.

The contract of format 3 is in CUMULATIVE.md.
"""
import argparse
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.request
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from cumulative import release_notes, required_operations, units, validate_catalog, verify, verify_members, voice_authors  # noqa: E402
from make_manifest import PART, SMALL, link, safe, sha256_file, walk, write_group, write_parts  # noqa: E402

REPO = "MikalaiKryvusha/krinik-oblivion-mod-pack"
LISTS = ("cumulative.json", "manifest.json")
# An archive of small files is taken again while at least this share of its bytes is in use: a clean install downloads it whole.
ALIVE = 0.5
# A release is named as a source only when it saves at least this much. Less goes up again, so that no list holds a release of gigabytes for a trifle.
WORTH = 16_000_000


def number(tag) -> tuple | None:
    m = re.fullmatch(r"v(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)", tag)
    return tuple(map(int, m.groups())) if m else None


def fetch(asset):
    """The bytes of one file of a release, checked against its digest."""
    url = asset["browser_download_url"]
    if url.startswith("http://127.0.0.1:"):
        with urllib.request.urlopen(url, timeout=30) as answer:
            raw = answer.read()
    else:
        raw = subprocess.run(["gh", "api", "-H", "Accept: application/octet-stream", asset["url"]], check=True, capture_output=True).stdout
    if len(raw) != asset["size"] or "sha256:" + hashlib.sha256(raw).hexdigest() != asset["digest"]:
        raise ValueError(f"{asset['name']} came with other bytes than GitHub names")
    return raw


class Shelves:
    """The published packs: what lies in each and what each one's list says."""

    def __init__(self, feed=None, cache=None):
        if feed is None:
            pages = json.loads(subprocess.run(["gh", "api", "--paginate", "--slurp", f"repos/{REPO}/releases?per_page=100"],
                                              check=True, capture_output=True).stdout)
            rows = [r for page in pages for r in page]
        elif str(feed).startswith("http://127.0.0.1:"):
            with urllib.request.urlopen(str(feed), timeout=30) as answer:
                rows = json.loads(answer.read())
        else:
            rows = json.loads(Path(feed).read_text("utf8"))
        self.cache = Path(cache) if cache else None
        # The launcher sees the same: no drafts, no previews, only files that are up in full.
        self.releases = {r["tag_name"]: r for r in rows if number(r["tag_name"]) and not r.get("draft") and not r.get("prerelease")}
        self.files = {t: {a["name"]: a for a in r["assets"] if a.get("state", "uploaded") == "uploaded"} for t, r in self.releases.items()}
        self.lists = {}

    def bytes_of(self, tag, name):
        asset = self.files[tag][name]
        kept = self.cache / (asset["digest"][7:23] + "-" + name) if self.cache else None
        if kept and kept.is_file() and "sha256:" + sha256_file(kept) == asset["digest"]:
            return kept.read_bytes()
        raw = fetch(asset)
        if kept:
            kept.parent.mkdir(parents=True, exist_ok=True)
            kept.write_bytes(raw)
        return raw

    def list_of(self, tag):
        """The parsed list of a release, None when it has none (the archives of 0.1.0 to 0.3.0)."""
        if tag not in self.lists:
            name = next((n for n in LISTS if n in self.files[tag]), None)
            self.lists[tag] = json.loads(self.bytes_of(tag, name).decode("utf-8-sig")) if name else None
        return self.lists[tag]

    def holds(self, tag, name, size, digest):
        found = self.files.get(tag, {}).get(name)
        return found is not None and (found["size"], found["digest"]) == (size, "sha256:" + digest)


def sources_of(manifest):
    """Tag → names of the pieces the release takes from it."""
    if manifest is None or manifest["format"] == 1:
        return {}
    return {manifest["base"]["tag"]: manifest["base"]["assets"]} if manifest["format"] == 2 else manifest["sources"]


def problems(manifest, own, shelves):
    """What the launcher would refuse, Delivery.Resolve in Python. `own` are the names in the release itself."""
    every, found, taken = units(manifest), [], {}
    for tag, names in sources_of(manifest).items():
        if number(tag) is None or number(tag) >= number(manifest["tag"]):
            found.append(f"{tag} is no earlier release")
        for name in names:
            if name in taken:
                found.append(f"{name} is named twice")
            taken[name] = tag
            if name not in every:
                found.append(f"{name} is not in the list")
            elif not shelves.holds(tag, name, *every[name]):
                found.append(f"{name} does not lie in {tag}")
    found += [f"{n} lies in the release and is taken from {taken[n]}" for n in sorted(own & taken.keys())]
    found += [f"{n} lies nowhere" for n in sorted(every.keys() - own - taken.keys())]
    found += [f"{n} is not in the list" for n in sorted(own - every.keys() - {"cumulative.json"})]
    return found


def consumers_of(catalog):
    """Source file → the variants that need it."""
    result = defaultdict(set)
    for p in catalog["profiles"] + catalog.get("voiceVariants", []):
        for key in p["artifacts"]:
            result[catalog["artifacts"][key]["source"]].add((p["id"], p["language"], p["voice"]))
    return {source: tuple(sorted(who)) for source, who in result.items()}


def take_known(files, consumers, shelves, tags):
    """Give every file a piece that lies in one of the releases `tags`. Returns the archives of small files in use and the files nobody has yet."""
    whole, parts, archives = {}, {}, {}
    for tag in tags:
        known = shelves.list_of(tag)
        if known is None:
            continue
        for entry in known["files"]:
            if "asset" in entry:
                whole.setdefault(entry["sha256"], entry["asset"])
            elif "parts" in entry:
                parts.setdefault(entry["sha256"], entry["parts"])
        for group in known["groups"]:
            members = {e["path"]: e["sha256"] for e in known["files"] if e.get("group") == group["asset"]}
            archives.setdefault(group["asset"], (group, members))
    lying = {(n, a["size"], a["digest"][7:]) for t in tags for n, a in shelves.files[t].items()}
    small, new = [], []
    for entry in files:
        if entry["path"] == "catalog.json":
            continue
        name = whole.get(entry["sha256"])
        cut = parts.get(entry["sha256"])
        if entry["size"] < SMALL:
            small.append(entry)
        elif name and (name, entry["size"], entry["sha256"]) in lying:
            entry["asset"] = name
        elif cut and all((p["asset"], p["size"], p["sha256"]) in lying for p in cut):
            entry["parts"] = cut
        else:
            new.append(entry)
    used = []
    # The archive that serves the most bytes first, so that a file which lies in two of them comes from the better one.
    alive = lambda members: [e for e in small if "group" not in e and members.get(e["path"]) == e["sha256"]]  # noqa: E731
    for group, members in sorted(archives.values(), key=lambda g: (-sum(e["size"] for e in alive(g[1])), g[0]["asset"])):
        if (group["asset"], group["size"], group["sha256"]) not in lying:
            continue
        audience = defaultdict(list)
        for entry in alive(members):
            audience[consumers[entry["path"]]].append(entry)
        if not audience:
            continue
        # One audience for one archive: a variant must not download it for a single file.
        chosen = max(audience.values(), key=lambda rows: (sum(e["size"] for e in rows), rows[0]["path"]))
        if sum(e["size"] for e in chosen) < ALIVE * group["size"]:
            continue
        for entry in chosen:
            entry["group"] = group["asset"]
        used.append(group)
    return used, new, [e for e in small if "group" not in e]


def choose_sources(wanted, shelves, tags):
    """The fewest releases that hold all wanted pieces: the one with the most bytes first. Of equals the one that other lists hold already,
    then the newer: the newest pack stays on GitHub anyway, for the launchers that cannot read this list."""
    held = {source for t in tags for source in sources_of(shelves.list_of(t))}
    left, result = dict(wanted), {}
    while left:
        saved, _, _, best = max(((sum(size for n, (size, digest) in left.items() if shelves.holds(t, n, size, digest)), t in held, number(t), t)
                                 for t in tags), default=(0, False, (), ""))
        if not saved:
            raise ValueError("No release holds " + ", ".join(sorted(left)[:3]))
        result[best] = sorted(n for n, unit in left.items() if shelves.holds(best, n, *unit))
        left = {n: unit for n, unit in left.items() if n not in result[best]}
    return {t: result[t] for t in tags if t in result}


def reuse(hashed, consumers, shelves, tags):
    """The files with their known pieces and the releases that hold them, without a release that is not worth its place in the list."""
    while True:
        files = [dict(e) for e in hashed]
        groups, big, small = take_known(files, consumers, shelves, tags)
        known = [e for e in files if "asset" in e or "parts" in e]
        wanted = units({"files": [{"path": "catalog.json", "size": 0, "sha256": "0" * 64, "asset": "catalog"}, *known], "groups": []})
        wanted.pop("catalog")
        wanted.update({g["asset"]: (g["size"], g["sha256"]) for g in groups})
        sources = choose_sources(wanted, shelves, tags)
        saved = {t: sum(wanted[n][0] for n in names) for t, names in sources.items()}
        poor = min(saved, key=lambda t: saved[t], default=None)
        if poor is None or saved[poor] >= WORTH:
            return files, groups, big, small, sources
        tags = [t for t in tags if t != poor]


def stage(export, out, version, notes, shelves):
    export, out, notes = Path(export).resolve(), Path(out).resolve(), Path(notes).resolve()
    tag, target = "v" + version, number("v" + version)
    notes_out = out.with_name(out.name + ".notes.md")
    if target is not None and target[2] == 0:
        raise ValueError(f"{version} is a full release, cumulative.py makes it, without a base")
    if target is None or export.name != "Krinik_Oblivion_Mod_Pack_" + version.replace(".", "_"):
        raise ValueError(f"The folder {export.name} is not the pack {version}")
    if out.exists() or notes_out.exists() or out.is_relative_to(export):
        raise ValueError("Choose a new folder outside the export")
    if tag in shelves.releases:
        raise ValueError(f"{tag} is public already")
    rows = walk(str(export))
    with ThreadPoolExecutor(6) as pool:
        digests = list(pool.map(sha256_file, [full for _, full in rows]))
    files = [{"path": path, "size": os.path.getsize(full), "sha256": sha, "_src": full} for (path, full), sha in zip(rows, digests)]
    catalog = json.loads((export / "catalog.json").read_bytes())
    consumers = consumers_of(catalog)
    loose = [e["path"] for e in files if e["path"] != "catalog.json" and e["path"] not in consumers]
    if loose:
        raise ValueError(f"Not in the catalogue: {loose[:3]}")
    # Only from the own series, back to its full X.Y.0: the releases before that one may be deleted.
    earlier = [t for t in sorted(shelves.releases, key=number) if number(t)[:2] == target[:2] and number(t) < target]
    files, groups, big, small, sources = reuse(files, consumers, shelves, earlier)
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as tmp:
        folder = Path(tmp) / "publish"
        folder.mkdir()
        for entry in big:
            stem = f"{entry['sha256'][:16]}-{safe(Path(entry['path']).name)}"
            if entry["size"] < PART:
                link(entry["_src"], str(folder / stem), set(), entry["sha256"])
                entry["asset"] = stem
            else:
                entry["parts"] = write_parts(entry["_src"], stem, str(folder), entry["size"], entry["sha256"])
        fresh = defaultdict(list)
        for entry in small:
            fresh[consumers[entry["path"]]].append(entry)
        # The recipe goes alone: every update of every variant needs it.
        for members in [[e for e in files if e["path"] == "catalog.json"], *(fresh[k] for k in sorted(fresh))]:
            group = write_group([(e["path"], e["_src"], e["sha256"]) for e in members], str(folder))
            for entry in members:
                entry["group"] = group["asset"]
            groups.append(group)
        for entry in files:
            entry.pop("_src")
        final = {"format": 3, "version": version, "tag": tag, "root": export.name, "files": files, "groups": groups,
                 "requiredOperations": required_operations(catalog), **voice_authors(catalog)}
        every, own = units(final), {p.name for p in folder.iterdir()}
        final["sources"] = sources
        wrong = problems(final, own, shelves)
        if wrong:
            raise ValueError("; ".join(wrong[:5]))
        verify(folder, {n: every[n] for n in own})
        # Look into every archive, the ones taken from GitHub too: the list says what is inside.
        holder = {n: t for t, names in final["sources"].items() for n in names}
        inside = Path(tmp) / "inside"
        inside.mkdir()
        for group in groups:
            if group["asset"] in own:
                os.link(folder / group["asset"], inside / group["asset"])
            else:
                (inside / group["asset"]).write_bytes(shelves.bytes_of(holder[group["asset"]], group["asset"]))
        verify_members({"files": [e for e in files if "group" in e]}, inside, inside)
        validate_catalog(folder, final)
        meta = json.dumps(final, ensure_ascii=False, separators=(",", ":")).encode()
        (folder / "cumulative.json").write_bytes(meta)
        body = notes.read_text("utf8")
        mark = f'<!-- krinik-game: {catalog["gameVersion"]} sha256:{catalog["executableSha256"]} -->'
        if not body.startswith(mark) or "<!-- krinik-voice: independent -->" not in body:
            raise ValueError("The text does not begin with the marks of the game and of the voices")
        text = release_notes(body, final)
        if len(own) >= 1000:
            raise ValueError("Too many files for one release")
        folder.rename(out)
        try:
            notes_out.write_text(text, "utf8", newline="\n")
        except OSError:
            shutil.rmtree(out)
            raise
    weight = sum(p.stat().st_size for p in out.iterdir())
    print(f"{tag}: {len(own) + 1} files, {weight} bytes to upload, {len(meta)} of them the list")
    for source, names in final["sources"].items():
        print(f"  from {source}: {len(names)} files, {sum(every[n][0] for n in names)} bytes")
    return final


def check(folder, shelves):
    folder = Path(folder)
    manifest = json.loads((folder / "cumulative.json").read_bytes())
    own = {p.name for p in folder.iterdir()}
    wrong = problems(manifest, own, shelves)
    live = shelves.files.get(manifest["tag"])
    if live is not None:
        wrong += [f"{manifest['tag']} is public and its files differ: {n}" for n in sorted(own ^ live.keys())]
        wrong += [f"other bytes in {manifest['tag']}: {n}" for n in sorted(own & live.keys())
                  if (live[n]["size"], live[n]["digest"]) != ((folder / n).stat().st_size, "sha256:" + sha256_file(folder / n))]
    print("\n".join(wrong) or f"{manifest['tag']}: every piece is in its place, sources {', '.join(manifest['sources']) or 'none'}")
    return not wrong


def needed(shelves):
    """Mark and sweep, only the marking: a release may go when no list names it and no launcher sees it as the newest."""
    users, newest = defaultdict(list), {}
    for tag in sorted(shelves.releases, key=number):
        known = shelves.list_of(tag)
        for source, names in sources_of(known).items():
            if names:
                users[source].append(tag)
        for kind in range(known["format"] if known else 1, 4):
            newest[kind] = tag
    readers = {1: "launchers 0.4", 2: "launchers 0.5.0 to 0.5.4", 3: "launchers from 0.5.5"}
    for tag in sorted(shelves.releases, key=number):
        why = [f"{u} takes pieces from it" for u in users[tag]] + [f"the newest pack for {readers[k]}" for k, t in newest.items() if t == tag]
        print(f"{tag} {sum(a['size'] for a in shelves.files[tag].values()) / 1e6:,.0f} MB: {', '.join(why) or 'no other release needs it'}")
    return {t: users[t] for t in shelves.releases}


def main():
    cli = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    todo = cli.add_subparsers(dest="action", required=True)
    make = todo.add_parser("stage")
    make.add_argument("export", type=Path)
    make.add_argument("out", type=Path)
    make.add_argument("--version", required=True)
    make.add_argument("--notes", type=Path, required=True)
    look = todo.add_parser("check")
    look.add_argument("folder", type=Path)
    for command in (make, look, todo.add_parser("needed")):
        command.add_argument("--feed")
        command.add_argument("--cache", type=Path)
    args = cli.parse_args()
    shelves = Shelves(args.feed, args.cache)
    if args.action == "stage":
        stage(args.export, args.out, args.version, args.notes, shelves)
    elif args.action == "needed":
        needed(shelves)
    else:
        return 0 if check(args.folder, shelves) else 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

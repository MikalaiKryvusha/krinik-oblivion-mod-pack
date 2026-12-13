"""Compile shared TES4 encounter lists. Only writes through the Full pack builder."""
from collections import Counter
from functools import lru_cache
import json
import math
from pathlib import Path
import shutil
import struct
import subprocess

NAME = "KrinikOblivionNPCManager.esp"
SETTINGS = Path(__file__).with_name("settings.json")
CRISIS = "937986a9f6aeac939d82bb96b6ef6a7479c69c7e28a7f4362505e336b43e4c5b"
STAGES = ("before", "heir", "shrine", "paradise", "finale")
BOUNDS = {"wolves": 8, "boars": 5, "deer": 10, "bears": 3, "strong": 3, "daedra": 3}
SPECIES = {
    0x1E5F6: "wolves", 0x6E912: "wolves", 0x37669: "wolves",
    0x97A17: "boars", 0x3154F: "deer", 0x31550: "deer",
    0x97A15: "bears", 0x97A16: "bears", 0x1E5FA: "strong", 0xC20D: "strong",
}
# Slots in the generated plugin: Oblivion, Knights, ORWO, Dangerous Waters, self.
WILD = 0x02000000
WATER = 0x03000000
LOCAL = 0x04000000
DREMORA, BEAST = 0x01000ED3, 0x010015A7
ENTRY = struct.Struct("<H2xIH2x")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def entries(rows):
    return [ENTRY.unpack(v) for t, v in rows if t == b"LVLO"]


def label(rows):
    return dict(rows)[b"EDID"].rstrip(b"\0").decode("ascii")


def distribution(kind, config):
    """Integer Gaussian weights, including rare endpoints. 200 slots give 0.5% resolution."""
    lo, hi = config["min"], config["max"]
    mu, sigma = config["center"], config["sigma"]
    require(lo == 1 and hi == BOUNDS[kind] and lo <= mu <= hi and 0 < sigma <= hi,
            "Invalid group settings: " + kind)
    weights = [math.exp(-0.5 * ((n - mu) / sigma) ** 2) for n in range(lo, hi + 1)]
    total = sum(weights)
    require(total > 0, "Empty distribution")
    target = [200 * w / total for w in weights]
    slots = [max(1, math.floor(w)) for w in target]
    while sum(slots) != 200:
        step = 1 if sum(slots) < 200 else -1
        i = max((i for i in range(hi) if slots[i] + step > 0),
                key=lambda j: step * (target[j] - slots[j]))
        slots[i] += step
    return slots


def compile_lists(world, wild_blob, water_blob, crisis_blob, settings, phase):
    index = world["index"]
    rates = settings["daedraPercent"]
    require(phase in STAGES and set(rates) == set(STAGES) and
            all(type(n) is int and 0 <= n <= 100 for n in rates.values()), "Invalid stage or chance")
    rates_by_count = {k: distribution(k, settings["groups"][k]) for k in BOUNDS}
    num, den = settings["waterFraction"]
    require(type(num) is int and type(den) is int and 0 < num < den <= 64, "Invalid water share")
    for blob, expected in ((wild_blob, ["Oblivion.esm", "Knights.esp"]),
                           (water_blob, ["Oblivion.esm", world["WILD"]]),
                           (crisis_blob, ["Oblivion.esm"])):
        masters = [v.rstrip(b"\0").decode() for k, v in index(blob, b"TES4")[0] if k == b"MAST"]
        require(masters == expected, "Source master order changed")
    wild, water, crisis = [index(b, b"LVLC") for b in (wild_blob, water_blob, crisis_blob)]
    habitats = {i for i, r in wild.items() if label(r).startswith("LL1Wilderness")}
    pools = {i for i, r in wild.items() if label(r).startswith("LL0Water")}
    require(len(habitats) == 11 and set(crisis) == habitats | {DREMORA, BEAST}, "Unexpected Crisis lists")
    require(len(pools) == 8 and set(water) == pools, "Unexpected water lists")
    require(set(index(water_blob, b"CREA")) == {WILD + n for n in (0x800, 0x801, 0x802)},
            "Missing private water creatures")
    records = {}
    next_id = 0x800

    def emit(tag, choices, chance=0, flags=3, override=None):
        nonlocal next_id
        require(choices and len(choices) <= 200, "Invalid list size: " + tag)
        if override is None:
            override = LOCAL + next_id
            next_id += 1
            tag = f"KrinikNPC{tag}_{override & 0xFFFFFF:04X}"
        require(override not in records, "Duplicate list")
        records[override] = [(b"EDID", tag.encode("ascii") + b"\0"),
                             (b"LVLD", bytes([chance])), (b"LVLF", bytes([flags]))] + [
            (b"LVLO", ENTRY.pack(*row)) for row in sorted(choices, key=lambda x: x[0])]
        return override

    @lru_cache(None)
    def group(actor, kind):
        require(actor < 0x01000000, "Only stock creatures may use a species rule")
        counts = rates_by_count[kind]
        return emit(kind, [(1, actor, n) for n, weight in enumerate(counts, 1)
                           for _ in range(weight)])

    # Copy only the two new Crisis pools, not the author's 11 competing wilderness overrides.
    # Their native rank thresholds stay attached to the group, not each member.
    guests = {}
    for key in (DREMORA, BEAST):
        rows = crisis[key]
        require(dict(rows)[b"LVLD"] == b"\0" and min(entries(rows))[0] == 1, "Unexpected guest gaps")
        require(all(count == 1 for _, _, count in entries(rows)), "Unexpected Crisis pack count")
        guests[key] = emit("Dremora" if key == DREMORA else "Beasts",
                           [(level, group(actor, "daedra"), 1) for level, actor, _ in entries(rows)],
                           flags=dict(rows)[b"LVLF"][0])

    @lru_cache(None)
    def invaders(keys):
        return emit("Crisis", [(1, guests[key], 1) for key in keys])

    @lru_cache(None)
    def choose(native, count, visitor):
        # Each selector rolls once, AFTER all original empty branches. A nested group
        # of four wolves cannot produce four independent rolls for a Daedra group.
        p = rates[phase]
        return emit("Choice", [(1, native, count)] * (100 - p) + [(1, visitor, 1)] * p)

    @lru_cache(None)
    def regular(key):
        if key in SPECIES:
            return group(key, SPECIES[key])
        if key == 0x343C9:  # LL0Deer100, two doe entries and one stag in Oblivion.esm.
            return emit("Deer100", [(1, regular(0x31550), 1)] * 2 + [(1, regular(0x3154F), 1)])
        if key < WILD:
            return key
        # Rebuild the managed animal lists privately. Road and quest references to
        # the source lists keep the original behaviour. Preserve species weights.
        rows = wild[key]
        if not any(actor in SPECIES for _, actor, _ in entries(rows)):
            return key
        return emit("Wild", [(level, regular(actor), 1 if actor in SPECIES else count)
                             for level, actor, count in entries(rows)],
                    flags=dict(rows)[b"LVLF"][0])

    visiting = set()

    @lru_cache(None)
    def branch(key, visitor):
        require(key not in visiting, "Cycle in ORWO lists")
        if key < WILD:
            return choose(regular(key), 1, visitor)
        rows = wild[key]
        children = entries(rows)
        if dict(rows)[b"LVLD"] == b"\0" and not any(i >= WILD for _, i, _ in children):
            return choose(regular(key), 1, visitor)
        visiting.add(key)
        require(all(n == 1 for _, _, n in children), "Ambiguous nested group size")
        result = emit("Chance", [(lvl, branch(i, visitor), 1) for lvl, i, _ in children],
                      dict(rows)[b"LVLD"][0], dict(rows)[b"LVLF"][0])
        visiting.remove(key)
        return result

    for key in sorted(habitats):
        rows = wild[key]
        # Crisis repeats the same role weights at level 10 in some biomes.
        # Rank scaling lives in the two guest pools; do not double the invasion rate.
        roles = Counter(actor for lvl, actor, _ in entries(crisis[key]) if actor in guests and lvl == 1)
        require(roles[BEAST] and all(actor < 0x01000000 or actor in roles
                                   for _, actor, _ in entries(crisis[key])), "Missing Crisis role")
        visitor = invaders(tuple(sorted(roles.elements())))
        require(all(count == 1 for _, _, count in entries(rows)), "Unexpected habitat count")
        emit(label(rows), [(level, branch(actor, visitor), 1) for level, actor, _ in entries(rows)],
             dict(rows)[b"LVLD"][0], dict(rows)[b"LVLF"][0], key)

    for key in sorted(pools):
        rows = wild[key]
        # Extract the private variants from the prepared water plugin, sorting out
        # duplicates which represented its old 25% share. Keep young:giant at 2:1.
        extras = Counter(actor for _, actor, _ in entries(water[key]) if actor >> 24 == 2)
        require(extras and set(extras) <= {WILD + i for i in (0x800, 0x801, 0x802)}, "Water IDs")
        divisor = math.gcd(*extras.values())
        additions = [(1, WATER + (actor & 0xFFFFFF), 1) for actor, weight in sorted(extras.items())
                     for _ in range(weight // divisor)]
        ordinary = entries(rows)
        emit(label(rows), ordinary * ((den - num) * len(additions)) + additions * (num * len(ordinary)),
             dict(rows)[b"LVLD"][0], dict(rows)[b"LVLF"][0], key)

    result = world["plugin"](["Oblivion.esm", "Knights.esp", world["WILD"], world["WATER"]],
                             {b"LVLC": records}, next_id)
    require(index(result, b"LVLC") == records, "TES4 round trip")
    return result


def build(world, read, source, phase):
    archive = source(309, CRISIS, "7z")
    crisis = subprocess.check_output([shutil.which("7z") or r"C:\Program Files\7-Zip\7z.exe",
                                      "x", "-so", str(archive), "*.esp", "-r"])
    return compile_lists(world, read(world["WILD"]), read(world["WATER"]), crisis,
                         json.loads(SETTINGS.read_bytes()), phase)

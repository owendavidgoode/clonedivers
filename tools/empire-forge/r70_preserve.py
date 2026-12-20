"""Audit r70 against the actual selector, camera, torso and aircraft runtime gates."""
from __future__ import annotations

from pathlib import Path
import re
from uuid import uuid4

import r70_assets as A
import r70_finish as F
import r70_roster as O
from r70_assets import MAT, TEX, UNIT, P, V, garments, require
from stage_and_verify_r55 import parse_tie_pins
from audit_pack_audio_content import R65_LOW_MAIN, R65_LOW_PINS, SHELL_ARCHIVE

MODS = A.TOOLS.parent / "forge-mods"
TIE = MODS / "empire-tie-switch/src"
YODA = MODS / "empire-lego-yoda"
PARTS = ("main", "stream", "gpu")


def selected(profile: str) -> dict:
    selection = P.read(A.EMPIRE / "clonedivers-export.json")["Selection"]
    options = selection["Options"]
    rows = [r for r in P.read(A.CATALOG)["pack"]["files"] if "empire" in r["modes"] and
            profile in r.get("textureProfiles", [profile]) and options.get(r.get("option"), True)
            and not options.get(r.get("unlessOption"), False)]
    chosen = {r["name"]: r for r in rows}
    require(len(chosen) == len(rows), "Ambiguous r69 selection")
    if profile == "full":
        require({name: row["sha256"] for name, row in chosen.items()} ==
                {row["Name"]: row["Sha256"] for row in selection["Files"]}, "Selection mismatch")
    return chosen


def rebuild(ref: Path, target: Path, profile: str, rows: dict) -> None:
    """Reproduce missing triplets from the Full bytes and check catalog equality."""
    with ref.open("rb") as source:
        header = source.read(72)
    converted = V.archive(ref)
    for key, value in converted.items():
        if key[1] == TEX:
            parts = value.parts()
            if V.check(parts)["layers"] == 1:
                converted[key] = P.Generated(F.tier(parts, profile))
    P.write_archive(target, header, converted, stream_alignment=64)
    for suffix in P.SUFFIXES:
        path = target.with_name(target.name + suffix)
        require(V.digest(path) == rows[path.name]["sha256"], f"Rebuild mismatch {path}")


class Tier:
    """Load actual r69 providers in patch order, keeping missing unrelated blobs explicit."""
    def __init__(self, profile: str, scratch: Path):
        self.profile = profile
        self.scratch = scratch
        self.pack = {}
        self.missing = []
        self.rebuilt = []
        self.providers = {}
        self.rows = selected(profile)
        self.originals = {row["sha256"]: A.EMPIRE / name for name, row in selected("full").items()}

    def __enter__(self):
        self.scratch.mkdir()
        try:
            self.load()
        except BaseException:
            self.close()
            raise
        return self

    def __exit__(self, *_):
        self.close()

    def close(self):
        for path in self.scratch.iterdir():
            require(path.name.startswith("9ba626afa44a3aa3.patch_"), path)
            path.unlink()
        self.scratch.rmdir()

    def stream(self, name: str, main: Path) -> Path:
        """Mixed-droid Potato uses different UNIT buffers. Reconstruct only its texture stream."""
        key = name + ".stream"
        original = V.archive(A.EMPIRE / name)
        target = self.scratch / key
        with target.open("xb") as out:
            for row in P.directory(main):
                if not row[8]:
                    continue
                require(row[1] == TEX and out.tell() <= row[3], "Unexpected droid stream")
                data = F.tier(original[row[:2]].parts(), self.profile)[1]
                require(len(data) == row[8], "Reconstructed stream extent")
                out.seek(row[3])
                out.write(data)
            tail = self.rows[key]["size"] - out.tell()
            require(0 <= tail < 64, "Unexpected stream padding")
            out.write(bytes(tail))
        require(V.digest(target) == self.rows[key]["sha256"], "Potato stream mismatch")
        self.rebuilt.append(key)
        return target

    def load(self):
        for name in sorted(self.rows):
            if not P.MAIN.fullmatch(name):
                continue
            names = [name + suffix for suffix in P.SUFFIXES]
            files = [self.locate(n) for n in names]
            if self.profile == "potato256" and not files[1] and files[0] and self.rows[names[1]]["size"]:
                require(V.digest(files[0]) == self.rows[name]["sha256"], name)
                files[1] = self.stream(name, files[0])
            if any(p is None and self.rows[n]["size"] for n, p in zip(names, files)):
                if self.profile != "potato256" or name.endswith(".patch_1049"):
                    target = self.scratch / name
                    rebuild(A.EMPIRE / name, target, self.profile, self.rows)
                    self.rebuilt.append(name)
                    files = [self.scratch / n for n in names]
                else:
                    self.missing.extend(n for n, p in zip(names, files) if not p and self.rows[n]["size"])
            if not files[0]:
                row = self.rows[name]
                require(name == SHELL_ARCHIVE and self.profile == "potato256" and
                        (row["size"], row["sha256"]) == R65_LOW_MAIN, "Unknown missing shell archive")
                continue
            require(V.digest(files[0]) == self.rows[name]["sha256"], name)
            for entry in P.directory(files[0]):
                self.pack[entry[:2]] = P.Resource(files[0], entry, tuple(files))
                self.providers[entry[:2]] = name

    def locate(self, name: str) -> Path | None:
        row = self.rows[name]
        sha = row["sha256"]
        path = self.originals.get(sha, A.BLOBS / sha)
        if path.is_file():
            require(path.stat().st_size == row["size"], path)
            return path
        return None


def at_tier(profile: str) -> Tier:
    return Tier(profile, A.STAGE / ("readback-" + uuid4().hex))


def torso_rows():
    header = (YODA / "src/assets.h").read_text(encoding="utf-8")
    pattern = (r"\{0x([\da-fA-F]+)u,\s*([01]),\s*0x([\da-fA-F]+)ull,\s*" +
               r",\s*".join([r'"([a-f0-9]{64})"'] * 4) + r"\}")
    rows = [(int(k, 16), int(b), int(n, 16), [(a, g), (a2, g2)])
            for k, b, n, a, g, a2, g2 in re.findall(pattern, header)]
    require(len(rows) == 4, "Built-in LEGO torso registry changed")
    for r in P.read(YODA / "yoda-torsos.json")["torsos"]:
        rows.append((int(r["kit"], 16), r["body"], int(r["unit"], 16),
                     [(r["main_sha256"], r["gpu_sha256"])]))
    require(len(rows) == 26, "Extended torso registry changed")
    return rows


def fingerprints(ref) -> tuple:
    cpu, _, gpu = ref.parts()
    return P.sha(cpu), P.sha(gpu)


def label(key: A.Key) -> str:
    return "%016x.%016x" % key


def audit(tier: Tier, delta: A.Archive, kits: dict, clones: A.Archive) -> dict:
    current = parse_tie_pins(TIE / "repaired_streamed_assets.h")
    legacy = {row[:3] for row in parse_tie_pins(TIE / "assets.h")}
    require(len(legacy) == 135 and len(current) == 174 and legacy <= {r[:3] for r in current},
            "TIE registry identity drift")
    aircraft = []
    registry = 0
    column = list(F.PROFILES).index(tier.profile)
    for n, t, part, digests in current:
        key = n, t
        require(key not in delta, f"TIE override {label(key)}")
        ref = tier.pack[key]
        sha = P.sha(ref.parts()[part])
        output = P.sha(delta.get(key, ref).parts()[part])
        require(output == sha == digests[column], f"TIE {label(key)} {PARTS[part]}")
        baseline = (n, t, part) in legacy
        registry += int(baseline)
        aircraft.append(dict(key=label(key), part=PARTS[part], sha256=sha, patch=tier.providers[key],
                             originalIdentity=baseline, expected=digests[column], merged=output))

    camera = garments.pins()
    rigs = {}
    for name, spec in camera.items():
        key = int(name, 16), UNIT
        empire = spec["faction"] == "empire"
        ref = (tier.pack if empire else clones)[key]
        garments.compact(ref.parts()[0], spec)
        sha, gpu = fingerprints(ref)
        row = dict(faction=spec["faction"], nodes=spec["node_count"], main=sha, gpu=gpu)
        if key in delta:
            require(not empire, f"Empire LEGO override {name}")
            main = delta[key].parts()[0]
            nodes = garments.unit(main)["nodes"]
            require(nodes != spec["node_count"] and P.sha(main) != sha, f"Clones rig collision {name}")
            require(nodes == garments.unit(tier.pack[key].parts()[0])["nodes"], "Changed Empire graph")
            row.update(empireNodes=nodes, empireMain=P.sha(main))
        rigs[name] = row

    torsos = []
    for kit, body, n, pairs in torso_rows():
        key = n, UNIT
        empire = camera[f"{n:016x}"]["faction"] == "empire"
        if empire:
            require(key not in delta, "Empire torso override")
        elif key in delta:
            require(fingerprints(delta[key]) not in pairs, "Accidental Yoda activation on Empire")
        ref = (tier.pack if empire else clones)[key]
        actual = fingerprints(ref)
        merged = fingerprints(delta.get(key, ref)) if empire else actual
        require(merged == actual and actual in pairs, f"Torso pair {n:016x}")
        built_in = len(pairs) == 2
        registry += int(built_in)
        torsos.append(dict(kit=f"{kit:08x}", body=body, unit=f"{n:016x}", main=actual[0], gpu=actual[1],
                           faction="empire" if empire else "clonedivers", builtIn=built_in,
                           merged=dict(main=merged[0], gpu=merged[1]), acceptedPair=pairs.index(actual)))
    keep = O.protected(kits)
    frozen = {(n, UNIT) for k in keep for n in A.units(kits[k])}
    for key in list(frozen):
        for _, _, mat in A.draws(V.cpu(tier.pack[key])):
            frozen.add((mat, MAT))
            if (mat, MAT) in tier.pack:
                frozen.update((tex, TEX) for _, tex in V.textures(V.cpu(tier.pack[mat, MAT])))
    require(not frozen.intersection(delta), "Replaced a frozen kit or its dependency")
    known = frozen | {(n, t) for n, t, _, _ in current} | {(int(n, 16), UNIT) for n in camera}
    for file in tier.missing:
        if P.MAIN.fullmatch(file):
            require(file == SHELL_ARCHIVE and not R65_LOW_PINS.keys() & (known | set(delta)),
                    "Missing relay shell could mask a pinned or generated resource")
    require(registry == 139, "Missing aircraft or built-in Yoda pins")
    return dict(profile=tier.profile, registry139=dict(matched=registry, tieIdentities=len(legacy),
                builtInTorsoPairs=sum(t["builtIn"] for t in torsos),
                note="Original TIE part identities checked with the active repaired header's per-tier SHA-256."),
                activeTieParts=aircraft, torsoPairs=torsos, compactRigs=rigs,
                protectedKits=sorted(keep), excludedDependencies=sorted(map(label, frozen)),
                byteExactRebuilds=tier.rebuilt, unavailableBaseFiles=tier.missing)

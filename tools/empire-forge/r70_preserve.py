"""Audit r72 against the actual selector, camera, torso and aircraft runtime gates."""
from __future__ import annotations

from pathlib import Path
import re
import struct
from uuid import uuid4

import r70_assets as A
import r70_finish as F
import r70_roster as O
import visual_asset_audit as visual
from r70_assets import MAT, TEX, UNIT, P, V, garments, require, table, u
from imperial_pack import groups
from stage_and_verify_r55 import parse_tie_pins
from audit_pack_audio_content import R65_LOW_MAIN, R65_LOW_PINS, SHELL_ARCHIVE

MODS = A.TOOLS.parent / "forge-mods"
TIE = MODS / "empire-tie-switch/src"
YODA = MODS / "empire-lego-yoda"
PARTS = ("main", "stream", "gpu")


def selected(profile: str) -> dict:
    return A.base_rows(profile)


def source_index(pack: dict) -> dict[str, Path]:
    """Use only pinned blobs. A local export may reflect another selection or build."""
    return {r["sha256"]: A.BLOBS / r["sha256"] for r in pack["files"]
            if r["size"] and (A.BLOBS / r["sha256"]).is_file()}


def rebuild(ref: Path, target: Path, profile: str, rows: dict) -> None:
    """Reproduce missing triplets from the Full bytes and check catalog equality."""
    converted = A.pooled_archive(ref.name, selected("full"))
    with next(iter(converted.values())).companions[0].open("rb") as source:
        header = source.read(72)
    shell = ref.name == SHELL_ARCHIVE and profile == "potato256"
    if shell:
        require((rows[ref.name]["size"], rows[ref.name]["sha256"]) == R65_LOW_MAIN and
                converted.keys() == R65_LOW_PINS.keys(), "Unexpected relay shell")
    for key, value in converted.items():
        if shell:
            converted[key] = P.Generated(relay_shell(key, value.parts()))
        elif key[1] == TEX:
            parts = value.parts()
            if V.check(parts)["layers"] == 1:
                converted[key] = P.Generated(F.tier(parts, profile))
    P.write_archive(target, header, converted, stream_alignment=64)
    for suffix in P.SUFFIXES:
        path = target.with_name(target.name + suffix)
        require(V.digest(path) == rows[path.name]["sha256"], f"Rebuild mismatch {path}")


def relay_shell(key: A.Key, parts: tuple):
    """Recreate r65's two low-tier texture aliases and sorted package dependencies."""
    raw, stream, gpu = parts
    aliases = {0xC7EAB4E6F8545F4C: 0x01B69618B141C700, 0x371EF38CF24B6CC2: 0x5B1A898B6F24EA19}
    if key[1] == MAT:
        for old, new in aliases.items():
            raw = raw.replace(struct.pack("<Q", old), struct.pack("<Q", new))
    elif key[1] == 0xAD9C6D9ED1E5E77A:
        entries = list(struct.iter_unpack("<QQ", raw[16:])) + [(TEX, n) for n in aliases.values()]
        raw = (raw[:8] + struct.pack("<I", len(entries)) + raw[12:16] +
               b"".join(struct.pack("<QQ", *entry) for entry in sorted(entries)))
    require(P.sha(raw) == R65_LOW_PINS[key], "Relay shell payload mismatch")
    return raw, stream, gpu


def potato_donor(name: str, catalog: Path, option: str | None = None):
    """Read a different selection's original triplet, checking all three catalog hashes."""
    rows = {r["name"]: r for r in P.read(catalog)["pack"]["files"]
            if r.get("option") == option and "potato256" in r.get("textureProfiles", ["potato256"])}
    paths = []
    for suffix in P.SUFFIXES:
        row = rows[name + suffix]
        path = A.BLOBS / row["sha256"]
        require(path.stat().st_size == row["size"] and V.digest(path) == row["sha256"], path)
        paths.append(path)
    return {r[:2]: P.Resource(paths[0], r, tuple(paths)) for r in P.directory(paths[0])}


def compact_lego(large: tuple, reduced: bytes) -> bytes:
    """Reuse only the shared rendered LODs. The helper vertex and boxes belong to the target."""
    raw, _, gpu = large
    layouts = table(raw, 92)
    helper, = groups(raw, table(raw, 100)[2])
    require(len(layouts) == 6 and u(raw, layouts[0] + 356) == 56 and helper[4] == 0,
            "Unexpected empty LEGO helper")
    vertex = 56 * helper[1]
    start, finish = (u(raw, layouts[i] + 416) for i in (1, 3))
    require(finish - start == 1216 and len(reduced) == 485078, "Compact LEGO layout changed")
    return gpu[vertex:vertex + 56] + bytes(8) + gpu[start:finish] + reduced[1280:]


def lego_gpu(name: str):
    # Both factions use the same rendered mesh in these four selectors. Prove
    # equality before borrowing its Potato LODs. Never write either donor.
    source = "9ba626afa44a3aa3.patch_37"
    model = 0x39C1C13436C0E208, UNIT
    data = A.PROJECT / "HellForge/game/data"
    rows = [r for r in P.read(A.CLONES_R52)["pack"]["files"] if r["name"] in {source + s for s in P.SUFFIXES}]
    for row in rows:
        if "full" in row.get("textureProfiles", ("full",)):
            P.verify_source(data / row["name"], row)
    clones = V.archive(data / source)
    low = {r["name"]: r for r in rows if "potato256" in r.get("textureProfiles", ("potato256",))}
    if (A.BLOBS / low[source + ".gpu_resources"]["sha256"]).is_file():
        reduced = potato_donor(source, A.CLONES_R52)[model].parts()[2]
    else:
        # The unified pool carries the compact Clones MAIN but omits its GPU. Reconstruct
        # its shared draws from four separately pinned Empire selectors, keeping the
        # original Clones helper. The assembled triplet must still match the catalog SHA.
        main = A.BLOBS / low[source]["sha256"]
        P.verify_source(main, low[source])
        entry, = (r for r in P.directory(main) if r[:2] == model)
        raw = V.cpu(P.Resource(main, entry, (main, None, None)))
        small = A.pooled_archive(name, selected("potato256"))
        copies = [r.parts()[2] for k, r in small.items() if k[1] == UNIT and r.row[9] == entry[9]]
        require(len(copies) == 4 and len({g[1280:] for g in copies}) == 1, "LEGO selector disagreement")
        reduced = compact_lego(clones[model].parts(), copies[0])
        require(P.sha(reduced) == "896832c9ba54eda4fbff2983e11494f61ce2f5c4dab5ecb9ec62d7155213d201"
                and visual.check_draws(raw, reduced) and not visual.unit(raw)["errors"], "Compact Clones donor")
    require(compact_lego(clones[model].parts(), reduced) == reduced, "LEGO donor round trip")

    def visible(parts):
        raw, _, gpu = parts
        return gpu[u(raw, table(raw, 92)[3] + 416):]

    reference = visible(clones[model].parts())
    result = {}
    for key, ref in A.pooled_archive(name, selected("full")).items():
        if not ref.row[9]:
            continue
        parts = ref.parts()
        if key[1] == TEX:
            result[key] = F.tier(parts, "potato256")[2]
        elif key[1] == UNIT and len(table(parts[0], 92)) == 6 and visible(parts) == reference:
            result[key] = compact_lego(parts, reduced)
        else:
            result[key] = parts[2]
    return result


class Tier:
    """Load the selected base in patch order, keeping missing unrelated blobs explicit."""
    def __init__(self, profile: str, scratch: Path):
        self.profile = profile
        self.scratch = scratch
        self.pack = {}
        self.missing = []
        self.files = {}
        self.rebuilt = []
        self.providers = {}
        self.rows = selected(profile)
        self.originals = source_index({"files": list(self.rows.values())})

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
        original = A.pooled_archive(name, selected("full"))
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

    def potato_gpu(self, name: str, main: Path) -> Path:
        key = name + ".gpu_resources"
        if name.endswith("_1041"):
            parts = lego_gpu(name)
        else:
            parts = {k: r.parts()[2] for k, r in potato_donor(name, A.R71, "droids").items()}
        target = self.scratch / key
        with target.open("xb") as out:
            for row in P.directory(main):
                if row[9]:
                    payload = parts[row[:2]]
                    require(len(payload) == row[9] and out.tell() <= row[4], "Potato GPU span")
                    out.seek(row[4])
                    out.write(payload)
            tail = self.rows[key]["size"] - out.tell()
            require(0 <= tail < 64, "Potato GPU padding")
            out.write(bytes(tail))
        require(V.digest(target) == self.rows[key]["sha256"], f"Potato GPU mismatch {name}")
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
            if (self.profile == "potato256" and files[0] and not files[2] and
                    name.endswith((".patch_1041", ".patch_1044"))):
                require(V.digest(files[0]) == self.rows[name]["sha256"], name)
                files[2] = self.potato_gpu(name, files[0])
            if any(p is None and self.rows[n]["size"] for n, p in zip(names, files)):
                if self.profile != "potato256" or name.endswith(".patch_1049") or name == SHELL_ARCHIVE:
                    target = self.scratch / name
                    rebuild(Path(name), target, self.profile, self.rows)
                    self.rebuilt.append(name)
                    files = [self.scratch / n for n in names]
                else:
                    self.missing.extend(n for n, p in zip(names, files) if not p and self.rows[n]["size"])
            require(files[0] and V.digest(files[0]) == self.rows[name]["sha256"], name)
            self.files.update((n, p) for n, p in zip(names, files) if p is not None)
            for entry in P.directory(files[0]):
                self.pack[entry[:2]] = P.Resource(files[0], entry, tuple(files))
                self.providers[entry[:2]] = name
        require(all(n.endswith((".patch_1045.gpu_resources", ".patch_1047.gpu_resources"))
                    for n in self.missing), f"Unavailable base files {self.missing}")

    def verify_sources(self) -> dict:
        """All available source bytes, including the companion files for protected gear."""
        verified = {}
        for name, row in self.rows.items():
            if name in self.missing:
                continue
            digest = row["sha256"]
            if not row["size"]:
                require(digest == P.sha(b""), name)
            elif not P.MAIN.fullmatch(name):  # Main files passed this check before parsing.
                require(V.digest(self.files[name]) == digest, f"Empire source mismatch {name}")
            verified[name] = digest
        return verified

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


def eweb_pins() -> dict[A.Key, str]:
    header = (TIE / "asset_gate.h").read_text("utf-8")
    constants = dict(re.findall(r"#define (EWEB_\w+) (0x[\da-f]+)ull", header))
    rows = header.split("static const Asset ewebAssets[] = {", 1)[1].split("};", 1)[0]
    pattern = r'\{(EWEB_\w+|0x[\da-f]+ull),\s*(0x[\da-f]+)ull,\s*0,\s*ALL_TIERS\("([\da-f]{64})"\)\}'
    pins = {(int(constants.get(n, n.removesuffix("ull")), 16), int(t, 16)): digest
            for n, t, digest in re.findall(pattern, rows)}
    require(len(pins) == rows.count("ALL_TIERS") == 6, "Changed E-Web pin table")
    return pins


def label(key: A.Key) -> str:
    return "%016x.%016x" % key


def protected_bytes(tier: Tier, frozen: set, native: A.Native):
    """Verify the original files supplying the untouched kits, including all their GPU parts."""
    sources, hashes = tier.verify_sources(), {}
    for key in sorted(frozen):
        if key in tier.pack:
            ref = tier.pack[key]
            source = tier.providers[key]
            require(all(source + suffix in sources for suffix in P.SUFFIXES), f"Protected source {source}")
            parts = ref.parts()
        else:
            source = "native"
            parts = native.parts(key)
        hashes[label(key)] = dict(source=source, **{k: P.sha(v) for k, v in zip(PARTS, parts) if v})
    return dict(verifiedBaseFiles=sources, resources=hashes)


def audit(tier: Tier, delta: A.Archive, kits: dict, clones: A.Archive, native: A.Native) -> dict:
    eweb = {}
    for key, digest in eweb_pins().items():
        require(key not in delta and P.sha(V.cpu(tier.pack[key])) == digest, f"E-Web pin {label(key)}")
        eweb[label(key)] = digest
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
    require(registry == 139, "Missing aircraft or built-in Yoda pins")
    return dict(profile=tier.profile, registry139=dict(matched=registry, tieIdentities=len(legacy),
                builtInTorsoPairs=sum(t["builtIn"] for t in torsos),
                note="Original TIE part identities checked with the active repaired header's per-tier SHA-256."),
                activeTieParts=aircraft, ewebPins=eweb, torsoPairs=torsos, compactRigs=rigs,
                protectedKits=sorted(keep), excludedDependencies=sorted(map(label, frozen)),
                protectedBytes=protected_bytes(tier, frozen, native),
                byteExactRebuilds=tier.rebuilt, unavailableBaseFiles=tier.missing)

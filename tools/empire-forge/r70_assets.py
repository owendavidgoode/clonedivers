"""Read the build-25480438 selector map and the Empire base through patch 1066."""
from __future__ import annotations

import importlib
import json
from pathlib import Path
import sys

import empire_port as P
import visuals_v25 as V
from visuals_v25 import MAT, TEX, UNIT, cpu, require, u

TOOLS = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(TOOLS / "forge-lab"), str(TOOLS)]
import garment_audit as garments
from visual_asset_audit import table

PROJECT = Path.home() / "Clonedivers-QA/project"
EMPIRE = PROJECT / "HellForge/mods/empire-2f0469be18ac4acb8f0601fc33e4e061"
CLONES = PROJECT / "HellForge/mods/commandos-b42be6e37075472d936fb4f57cc5bc0a"
LAB = PROJECT / "clonedivers-lab"
FORGE = PROJECT / "empire-forge"
CATALOG = TOOLS.parent / "Clonedivers/Resources/hellforge-empire-r69.json"
R70 = CATALOG.with_name("hellforge-empire-r70.json")
R71 = CATALOG.with_name("hellforge-empire-r71.json")
CLONES_R52 = CATALOG.with_name("hellforge-clones-r52.json")
BASE_LAST = 1066
CAPTURE = Path("D:/PlaytestCaptures/playtest-20261219-1242")
SESSION = PROJECT / "HellForge/logs/sessions/da5bbb9bf4024f138b182f1bff2ada64"
STAGE = Path("D:/v255-staging/empire-r72")
PREVIOUS = STAGE.parent / "empire-r71"
BLOBS = STAGE.parent / "unified-blob-pool"
Key = tuple[int, int]
Archive = dict[Key, P.Resource]
Parts = tuple[bytes, bytes, bytes]


def save(path: Path, obj: object) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(obj, indent=2, ensure_ascii=False, allow_nan=False) + "\n",
                    encoding="utf-8", newline="\n")


def info(path: Path) -> dict:
    return dict(path=path.relative_to(STAGE).as_posix(), bytes=path.stat().st_size, sha256=V.digest(path))


def patch_number(name: str) -> int:
    return int(name.split(".patch_", 1)[1].split(".", 1)[0])


def read_pack(folder: Path, max_patch: int | None = None) -> Archive:
    resources = {}
    files = [p for p in folder.iterdir() if P.MAIN.fullmatch(p.name)
             and (max_patch is None or patch_number(p.name) <= max_patch)]
    for path in sorted(files, key=lambda p: patch_number(p.name)):
        resources.update(V.archive(path))
    require(resources, folder)
    return resources


def base_rows(profile: str, folder: Path | None = None) -> dict[str, dict]:
    """Select the matching catalog before truncating. r70 also changed 1036, 1038 and 1063."""
    if folder is None:
        pack = P.read(R71)["pack"]
        require((pack["version"], pack["gameBuild"]) == ("2026.12.20-r71", "25480438"), "Wrong r71 base")
        enabled = {o["id"] for o in pack["options"] if o["default"]}
        rows = [r for r in pack["files"] if patch_number(r["name"]) <= BASE_LAST
                and "empire" in r["modes"] and profile in r.get("textureProfiles", [profile])
                and ("option" not in r or r["option"] in enabled) and r.get("unlessOption") not in enabled]
        chosen = {r["name"]: r for r in rows}
        require(chosen and len(chosen) == len(rows), f"Empty or ambiguous r71 selection {profile}")
        return chosen
    export = P.read(folder / "clonedivers-export.json")["Selection"]
    catalog = {"2026.12.20-r69": CATALOG, "2026.12.20-r70": R70, "2026.12.20-r71": R71}.get(export["Version"])
    require(catalog and (export["Mode"], export["GameBuild"], export["Texture"]) ==
            ("empire", "25480438", "full"), "Expected Empire r69, r70 or r71 Full")
    require(V.digest(catalog) == export["ManifestSha256"].lower(), "Empire manifest mismatch")
    options = export["Options"]
    rows = [r for r in P.read(catalog)["pack"]["files"] if patch_number(r["name"]) <= BASE_LAST
            and "empire" in r["modes"] and profile in r.get("textureProfiles", [profile])
            and options.get(r.get("option"), True) and not options.get(r.get("unlessOption"), False)]
    chosen = {r["name"]: r for r in rows}
    require(chosen and len(chosen) == len(rows), f"Empty or ambiguous Empire selection {profile}")
    if profile == "full":
        actual = [r for r in export["Files"] if patch_number(r["Name"]) <= BASE_LAST]
        require(len(actual) == len(rows) and
                {r["Name"]: (r["Size"], r["Sha256"].lower()) for r in actual} ==
                {name: (r["size"], r["sha256"]) for name, r in chosen.items()}, "Selection mismatch")
    return chosen


def pooled_archive(name: str, rows: dict[str, dict], fallback: Path | None = None) -> Archive:
    """Retain the logical patch name while reading all three lanes by catalog digest."""
    paths = []
    for suffix in P.SUFFIXES:
        row = rows[name + suffix]
        path = BLOBS / row["sha256"]
        if row["size"]:
            if fallback and not path.is_file():
                path = fallback / row["name"]
            P.verify_source(path, row)
        else:
            require(row["sha256"] == P.sha(b""), "Incorrect empty companion")
        paths.append(path if row["size"] else None)
    result = {}
    for entry in P.directory(paths[0]):
        require(all(entry[2+i] + entry[7+i] <= rows[name+s]["size"] for i, s in enumerate(P.SUFFIXES)),
                f"Invalid {name} resource extent")
        result[entry[:2]] = P.Resource(Path(name), entry, tuple(paths))
    return result


def r69(folder: Path | None = None) -> Archive:
    rows = base_rows("full", folder)
    if folder is None:
        resources = {}
        for name in sorted((k for k in rows if P.MAIN.fullmatch(k)), key=patch_number):
            resources.update(pooled_archive(name, rows))
        return resources
    files = {p.name for p in folder.iterdir() if ".patch_" in p.name and patch_number(p.name) <= BASE_LAST}
    require(files == rows.keys(), "Unexpected Empire base file selection")
    for name, row in rows.items():
        path = folder / name
        require(path.stat().st_size == row["size"] and V.digest(path) == row["sha256"], path)
    return read_pack(folder, max_patch=BASE_LAST)


def selectors(resources: Archive, lab: Path = LAB) -> dict:
    parser = importlib.import_module("rc-voice-labels")
    bank = {}
    for (_, kind), resource in resources.items():
        if kind == P.TEXT:
            bank.update(parser.parse_strings(cpu(resource))[0])
    kits = garments.selector_map(lab)
    for probe in P.read(lab / "kit-probe.json")["values"][0]["kits"]:
        row = kits[f"{probe[0]:08x}"]
        require(row["name_upper"] == probe[3], "Uppercase key mismatch")
        row.update(description_key=probe[5], title=bank.get(probe[3]),
                   display=bank.get(probe[4]), description=bank.get(probe[5]))
    return kits


def units(kit: dict, body: int | None = None) -> set[int]:
    return {int(p["unit"], 16) for p in kit["pieces"] if p["slot"] != 1 and
            (body is None or p["body_type"] in (body, 3))}


def bindings(raw: bytes) -> dict[int, int]:
    at = u(raw, 112)
    return dict(V.table(raw, at, at + 4)) if at else {}


def draws(raw: bytes) -> list[tuple[int, int, int]]:
    """Return mesh offset, group offset and bound material for every nonempty draw."""
    names = bindings(raw)
    result = []
    for mesh in table(raw, 100):
        if not u(raw, mesh + 36):
            continue
        for i in range(u(raw, mesh + 120)):
            group = mesh + u(raw, mesh + 124) + 24 * i
            if u(raw, group + 16):
                slot = u(raw, group)
                require(slot < u(raw, mesh + 104), "Material slot outside mesh")
                thin = u(raw, mesh + u(raw, mesh + 108) + 4 * slot)
                result.append((mesh, group, names[thin]))
    return result


def describe(kits: dict, chosen: set[str], pack: Archive, native: Native) -> dict:
    """Normalize the many-to-many kit, UNIT, active material and TEX references."""
    details: dict = {"kits": {}, "units": {}, "materials": {}, "textures": {}, "nativeProviders": {}}

    def fallback(name: int, kind: int):
        providers = native.providers((name, kind))
        require(providers, f"Unresolved dependency {name:016x}.{kind:016x}")
        details["nativeProviders"][f"{name:016x}.{kind:016x}"] = [
            row["archive"] for row in providers]
    for identity in sorted(chosen):
        row = kits[identity]
        item = {k: v for k, v in row.items() if k != "empire_names"}
        item["pieces"] = [p for p in row["pieces"] if p["slot"] != 1]
        details["kits"][identity] = item
        for name in sorted(units(row)):
            ref = pack[name, UNIT]
            raw = cpu(ref)
            mats = sorted({mat for _, _, mat in draws(raw)})
            details["units"][f"{name:016x}"] = {
                "patch": ref.path.name, "materials": [f"{h:016x}" for h in mats],
                "mainSha256": P.sha(raw), "gpuBytes": ref.row[9]}
            for h in mats:
                key = f"{h:016x}"
                if key in details["materials"]:
                    continue
                source = pack.get((h, MAT))
                if source:
                    main = cpu(source)
                else:
                    fallback(h, MAT)
                    main = native.parts((h, MAT))[0]
                textures = V.textures(main)
                details["materials"][key] = {
                    "patch": source.path.name if source else None, "mainSha256": P.sha(main),
                    "textures": [{"slot": f"{s:08x}", "hash": f"{t:016x}" if t else None}
                                 for s, t in textures]}
                for _, t in textures:
                    if not t:
                        continue  # The native parent declares optional, unbound samplers.
                    tex = pack.get((t, TEX))
                    if not tex:
                        fallback(t, TEX)
                    details["textures"][f"{t:016x}"] = tex.path.name if tex else None
    return details


class Native:
    """Resolve read-only build-25480438 fallback dependencies from the pinned archive index."""
    def __init__(self):
        import functools

        self.index = P.read(FORGE / "clones/verification/native-index-25480438.json")
        self.reader = importlib.import_module("hd2-native-archives").NativeSlim(PROJECT / "HellForge/game/data")
        self.reader.chunk = functools.lru_cache(48)(self.reader.chunk)
        self._mains = {}

    def providers(self, key: Key) -> list[dict]:
        return self.index.get(f"{key[0]:016x}.{key[1]:016x}", [])

    def mains(self, kind: int) -> dict[Key, bytes]:
        """Read one effective MAIN per native ID, in archive order, once per run."""
        if kind not in self._mains:
            providers = [rows[0] for name, rows in self.index.items() if name.endswith(f".{kind:016x}")]
            result = {}
            for p in sorted(providers, key=lambda p: (p["archive"], p["row"][2])):
                row = p["row"]
                key = row[0], kind
                require(row[1] == kind and self.providers(key)[0] == p, "Native index identity")
                data = self.reader.read(p["archive"], row[2], row[7])
                require(len(data) == row[7], f"Truncated native MAIN {key}")
                result[key] = data
            self._mains[kind] = result
        return self._mains[kind]

    def parts(self, key: Key) -> Parts:
        rows = self.providers(key)
        require(rows, f"Missing {key[0]:016x}.{key[1]:016x}")
        row = rows[0]["row"]
        return tuple(self.reader.read(rows[0]["archive"] + suffix, row[2 + i], row[7 + i])
                     for i, suffix in enumerate(P.SUFFIXES))

"""Build and catalog the seven offline Empire r72 visual shards with EmpireBC."""
from __future__ import annotations

import argparse
from functools import cache
from pathlib import Path
import shutil

import r70_assets as A
from r70_assets import P, V, TEX, UNIT, require
import r70_finish as finish
import r70_fleet as fleet
import r70_labels as labels
import r72_bridge as bridge
import r72_officer as officer

PACK = "9ba626afa44a3aa3.patch_"
BASE = "46f55636ccbb8ce95ac60bbc00ef7f2845afab90"
VERSION = "2026.12.20-r72"
URL = f"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{VERSION}-files/"
AUDIO = A.STAGE.parent / "release-assets/pack-2026.12.20-r71-files"
VISUAL = A.STAGE / "visual-manifest.json"
CANDIDATE = A.STAGE / "hellforge-empire-r72.json"
SHARDS = (1072, 1073, 1074, 1075, 1081, 1082, 1083)
AUDIO_SLOTS = frozenset({1076, 1077, 1078, 1079, 1080, 1084, 1085, 1086})
DOTNET = A.PROJECT.parent / "toolchains/dotnet8-sdk-8.0.428/sdk/dotnet.exe"
CODEC = A.STAGE.parent / "w4-codec/EmpireBC.dll"
# These kits own Empire units whose names are also used for unrelated compact
# Clones rigs. Keep the whole kits together in the Empire-only supplement.
EMPIRE_ONLY = {"a45385cd", "c1611ac9", "ae5978b1", "ed2350ca", "d2a83ca7", "f5cb7633",
               "5d0d8002", "0b66fc55"}


def folder(profile: str, optional: bool = False) -> Path:
    return (A.STAGE / "optional-title" if optional else A.STAGE) / profile


def write(path: Path, header: bytes, files: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    P.write_archive(path, header, files, stream_alignment=64)
    output = V.archive(path)
    require(output.keys() == files.keys() and
            all(row.parts() == files[key].parts() for key, row in output.items()),
            f"Archive round trip failed {path}")


@cache
def inherited_urls() -> dict[str, str]:
    """The published baseline is r70. Some unchanged bytes moved to new slots in r71."""
    require(V.digest(A.R70) == "c1c5c7430bd2fb617c59571e0fb3be71e7cd37f792620c6d556e4b22670633b7",
            "Unexpected Empire r70 catalog")
    return {r["sha256"]: r["url"] for r in P.read(A.R70)["pack"]["files"]}


def delivery_url(digest: str) -> str:
    return inherited_urls().get(digest, URL + digest)


def source_rows() -> list[dict]:
    """Pin r71 including mixed selectors. A staged visual row alone cannot authorize a new gate."""
    require(V.digest(A.R71) == "acefc8447d64b6481b2ffdd2350345761a78cbead42fa3cb66e0b53a70722ab9",
            "Unexpected Empire r71 catalog")
    pack = P.read(A.R71)["pack"]
    rows = P.read(A.PREVIOUS / "visual-manifest.json")["files"]["empire"]
    require(len(rows) == 153 and [{k: v for k, v in r.items() if v is not None} for r in rows]
            == [r for r in pack["files"] if A.patch_number(r["name"]) in SHARDS], "r71 handoff drift")
    return [dict(r, url=delivery_url(r["sha256"])) for r in rows]


def variant(row: dict) -> bool:
    return A.patch_number(row["name"]) in (1082, 1083) and row.get("option") not in ("covenant", "droids")


def build(dotnet=DOTNET, codec=CODEC):
    """Compile the two affected archives. Pin and carry every other visual lane exactly."""
    A.STAGE.mkdir(parents=True, exist_ok=True)
    (A.STAGE / "blobs").mkdir(exist_ok=True)
    rows = source_rows()
    variants = []
    for row in rows:
        if variant(row):
            path = A.PREVIOUS / "blobs" / row["sha256"]
            P.verify_source(path, row)
            variants.append(row)
        else:
            profile, = row["textureProfiles"]
            number = A.patch_number(row["name"])
            dest = folder(profile, number == 1075) / row["name"]
            source = A.PREVIOUS / dest.relative_to(A.STAGE)
            P.verify_source(source, row)
            if number not in (1074, 1075):
                dest.parent.mkdir(parents=True, exist_ok=True)
                if not dest.exists() or V.digest(dest) != row["sha256"]:
                    shutil.copyfile(source, dest)
    for name in ("armory-edits", "option-skin-audit", "pelican-skin-audit", "aat-wreck-audit",
                 "ship-motion-audit", "beacon-audit", "title-audit"):
        shutil.copyfile(A.PREVIOUS / (name + ".json"), A.STAGE / (name + ".json"))
    pack = A.r69()
    updates = labels.updates(pack, A.selectors(pack))
    bank = labels.resource(pack, updates)
    A.save(A.STAGE / "localization-updates.json", updates)
    native = A.Native()
    full = pack | V.archive(A.PREVIOUS / "full" / (PACK + "1074"))
    with finish.codec(dotnet, codec) as proc:
        changes = fleet.vista_resources(native, full, proc)
        art = bridge.resources(native, full, proc)
    require(not changes.keys() & art.keys(), "Bridge and fleet key collision")
    changes.update(art)
    changes[officer.ADMIRAL, UNIT] = officer.resource(native, full)
    resources = changes | {labels.BANK: bank}
    A.save(A.STAGE / "verification/r72-resources.json", {
        "base": BASE, "baseCatalogSha256": V.digest(A.R71),
        "resources": [{"id": "%016x.%016x" % k, "patch": 1075 if k == labels.BANK else 1074,
                       "fullBytes": list(map(len, v.parts())),
                       "replaces": "r71" if k in full else "native" if native.providers(k) else "private"}
                      for k, v in sorted(resources.items())],
        "officer": officer.check(changes[officer.ADMIRAL, UNIT].parts(), full[officer.ADMIRAL, UNIT].parts()[0]),
        "text": labels.verify_bank(V.cpu(pack[labels.BANK]), bank.parts()[0], updates)})
    print(f"Validated r71 sources, built {len(changes)} fleet and bridge resources plus TEXT", flush=True)
    for profile in finish.PROFILES:
        tier = {k: P.Generated(finish.tier(v.parts(), profile)) if k[1] == TEX else v
                for k, v in changes.items()}
        for number, edits in ((1074, tier), (1075, {labels.BANK: bank})):
            path = folder(profile, number == 1075) / (PACK + str(number))
            source = A.PREVIOUS / path.relative_to(A.STAGE)
            old = V.archive(source)
            expected = {(fleet.VISTA, UNIT), fleet.VISTA_EMITTER} if number == 1074 else {labels.BANK}
            require(old.keys() & edits.keys() == expected, f"Unexpected patch_{number} collision")
            with source.open("rb") as handle:
                header = handle.read(72)
            write(path, header, old | edits)
        print(f"{profile}  1074 and 1075 read back", flush=True)
    return variants


def shards() -> list[dict]:
    return [A.info(folder(profile, number == 1075) / (PACK + str(number) + ext))
            for profile in finish.PROFILES for number in SHARDS for ext in P.SUFFIXES]


def manifests(files: list[dict], variants: list[dict]) -> None:
    """Preserve r71 ordering, modes, option gates and W5 audio while publishing no files."""
    catalog = P.read(A.R71)
    pack = catalog["pack"]
    require((pack["version"], pack["gameBuild"]) == ("2026.12.20-r71", "25480438"), "Wrong base catalog")
    rows = source_rows()
    require(variants == [r for r in rows if variant(r)], "Selector variant drift")
    primary = {}
    for info in files:
        path = A.STAGE / info["path"]
        primary[path.name, path.parent.name] = path, info["sha256"]
    require(len(primary) == 105, "Missing primary visual lanes")
    visual = []
    for row in rows:
        if variant(row):
            digest = row["sha256"]
            path = A.PREVIOUS / "blobs" / digest
        else:
            path, digest = primary[row["name"], row["textureProfiles"][0]]
        if A.patch_number(row["name"]) not in (1074, 1075):
            require(digest == row["sha256"], f"Unrelated visual change {row['name']}")
        dest = A.STAGE / "blobs" / digest
        if not dest.exists():
            shutil.copyfile(path, dest)
        result = dict(row, sha256=digest, size=path.stat().st_size, url=delivery_url(digest))
        P.verify_source(dest, result)
        visual.append(result)
    A.save(VISUAL, dict(gameBuild=pack["gameBuild"], bases={"empire": pack["version"]},
                        versions={"empire": VERSION}, textureProfiles=list(finish.PROFILES),
                        root="blobs", files={"empire": visual}))
    index, audio, changed = {}, [], {}
    old = inherited_urls()
    replacements = iter(visual)
    for i, source in enumerate(pack["files"]):
        number = A.patch_number(source["name"])
        if number in SHARDS:
            row = {k: v for k, v in next(replacements).items() if v is not None}
            require(row["name"] == source["name"], "Visual order changed")
            path = A.STAGE / "blobs" / row["sha256"]
        else:
            row = dict(source, url=delivery_url(source["sha256"]))
            path = (AUDIO if number in AUDIO_SLOTS else A.BLOBS) / row["sha256"]
            if number in AUDIO_SLOTS:
                audio.append(row)
        pack["files"][i] = row
        digest = row["sha256"]
        if not row["size"]:
            require(digest == P.sha(b""), "Bad empty companion")
            path = A.STAGE / "blobs" / digest
        P.verify_source(path, row)
        if digest not in old:
            # The r72 delta includes the pinned W5 bytes previously staged under r71.
            # Keep the source read-only and make every new hash available in blobs/.
            dest = A.STAGE / "blobs" / digest
            if path != dest:
                if not dest.exists():
                    shutil.copyfile(path, dest)
                P.verify_source(dest, row)
                path = dest
            target = changed.setdefault(digest, dict(sha256=digest, size=row["size"], files=[]))
            target["files"].append(dict(name=row["name"], profile=row.get("textureProfiles", ["audio"])[0]))
        index[digest] = str(path)
    expected = {PACK + str(n) + suffix for n in AUDIO_SLOTS for suffix in P.SUFFIXES}
    require(len(audio) == 24 and {r["name"] for r in audio} == expected, "Incomplete W5 audio")
    require({A.patch_number(r["name"]) for r in pack["files"]} == set(range(1000, 1087)), "Patch gap")
    pack["version"] = VERSION
    pack["notes"] = pack["notes"].replace("Localization 0.2.25", "Localization 0.2.26")
    pack["totalSize"] = sum(r["size"] for r in pack["files"])
    A.save(CANDIDATE, catalog)
    A.save(A.STAGE / "verification/blob-index.json", index)
    A.save(A.STAGE / "delta-blobs.json", dict(base=A.R70.name, target=CANDIDATE.name,
           sha256=V.digest(CANDIDATE), bytes=sum(r["size"] for r in changed.values()), blobs=list(changed.values())))
    print(f"{len(index)} catalog digests  {len(changed)} new blobs  {len(audio)} pinned W5 lanes", flush=True)


def refresh_labels_only() -> None:
    """Update only localization-updates.json, patch_1075 TEXT, blobs, and manifests without touching 1072..1074/1081..1083."""
    pack = A.r69()
    kits = A.selectors(pack)
    with (A.PREVIOUS / "optional-title/full" / (PACK + "1075")).open("rb") as fp:
        header = fp.read(72)
    upd = labels.updates(pack, kits)
    bank = labels.resource(pack, upd)
    A.save(A.STAGE / "localization-updates.json", upd)
    existing = {}
    for profile in finish.PROFILES:
        cur = V.archive(folder(profile, True) / (PACK + "1075"))
        existing[profile] = {k: P.Generated(v.parts()) for k, v in cur.items() if k != labels.BANK}
        require(len(existing[profile]) == 2, f"Expected LOGO and BACKDROP in {profile} 1075")
    prev_repeat = P.read(A.STAGE / "verification/repeat.json")
    variants = prev_repeat["selectorVariants"]
    non_title_before = [r for r in shards() if A.patch_number(Path(r["path"]).name) != 1075]
    for profile in finish.PROFILES:
        write(folder(profile, True) / (PACK + "1075"), header, existing[profile] | {labels.BANK: bank})
    first = shards()
    manifests(first, variants)
    catalogs = V.digest(VISUAL), V.digest(CANDIDATE)
    for profile in finish.PROFILES:
        write(folder(profile, True) / (PACK + "1075"), header, existing[profile] | {labels.BANK: bank})
    second = shards()
    require(first == second and len(second) == 105, "Non-deterministic 1075 label refresh")
    require([r for r in second if A.patch_number(Path(r["path"]).name) != 1075] == non_title_before,
            "Unexpected change outside patch_1075")
    manifests(second, variants)
    require(catalogs == (V.digest(VISUAL), V.digest(CANDIDATE)), "Different manifests on 1075 repeat")
    A.save(A.STAGE / "verification/repeat.json", dict(
        independentRebuild=True, identical=len(second), bytes=sum(p["bytes"] for p in second),
        codecSha256=prev_repeat["codecSha256"], archiveFiles=second, selectorVariants=variants,
        identicalSelectorFiles=len(variants), visualManifestSha256=catalogs[0], catalogSha256=catalogs[1]))
    print("Byte-identical refresh of patch_1075 TEXT and both manifests", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dotnet", type=Path, default=DOTNET)
    parser.add_argument("--codec", type=Path, default=CODEC)
    parser.add_argument("--repeat", action="store_true", help="Rebuild all profiles and record byte equality")
    parser.add_argument("--labels-only", action="store_true", help="Refresh only patch_1075 TEXT and manifests")
    args = parser.parse_args()
    if args.labels_only:
        refresh_labels_only()
        raise SystemExit(0)
    variants = build(args.dotnet, args.codec)
    first = shards()
    require(len(first) == 105 and len(variants) == 33, "Incomplete visual build")
    manifests(first, variants)
    if args.repeat:
        catalogs = V.digest(VISUAL), V.digest(CANDIDATE)
        repeated = build(args.dotnet, args.codec)
        second = shards()
        require(first == second and len(second) == 105 and variants == repeated, "Different output on repeat build")
        manifests(second, repeated)
        require(catalogs == (V.digest(VISUAL), V.digest(CANDIDATE)), "Different manifests on repeat")
        A.save(A.STAGE / "verification/repeat.json", dict(independentRebuild=True, identical=len(first),
               bytes=sum(p["bytes"] for p in first), codecSha256=V.digest(args.codec), archiveFiles=first,
               selectorVariants=variants, identicalSelectorFiles=len(variants),
               visualManifestSha256=catalogs[0], catalogSha256=catalogs[1]))
        print(f"Byte-identical rebuild of {len(first)} shard files and both manifests", flush=True)

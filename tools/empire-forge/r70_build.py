"""Build and catalog the seven offline Empire r71 visual shards with EmpireBC."""
from __future__ import annotations

import argparse
from pathlib import Path
import shutil
from uuid import uuid4

import r70_assets as A
from r70_assets import P, V, TEX, UNIT, require
import r70_beacon as beacon
import r70_field as field
import r70_finish as finish
import r70_fleet as fleet
import r70_labels as labels
import r70_motion as motion
import r70_roster as roster
import r70_storm as storm
import r70_title as title
import r71_aat_wreck as aat_wreck
import r71_pelican as pelican

PACK = "9ba626afa44a3aa3.patch_"
BASE = "a031518f7e5f53ed3274587929eb65a5bda489f2"
VERSION = "2026.12.20-r71"
URL = f"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{VERSION}-files/"
AUDIO = A.STAGE.parent / "empire-audio-r71/audio-manifest.json"
VISUAL = A.STAGE / "visual-manifest.json"
CANDIDATE = A.STAGE / "hellforge-empire-r71.json"
SHARDS = (1072, 1073, 1074, 1075, 1081, 1082, 1083)
AUDIO_SLOTS = frozenset({1076, 1077, 1078, 1079, 1080, 1084, 1085, 1086})
DOTNET = A.PROJECT.parent / "toolchains/dotnet8-sdk-8.0.428/sdk/dotnet.exe"
CODEC = A.STAGE / "bc/EmpireBC.dll"
# These kits own Empire units whose names are also used for unrelated compact
# Clones rigs. Keep the whole kits together in the Empire-only supplement.
EMPIRE_ONLY = {"a45385cd", "c1611ac9", "ae5978b1", "ed2350ca", "d2a83ca7", "f5cb7633",
               "5d0d8002", "0b66fc55"}


def folder(profile: str, optional: bool = False) -> Path:
    return (A.STAGE / "optional-title" if optional else A.STAGE) / profile


def write(profile: str, shards: dict, header: bytes, optional: bool = False):
    dest = folder(profile, optional)
    dest.mkdir(parents=True, exist_ok=True)
    allowed = {PACK + str(i) + ext for i in shards for ext in P.SUFFIXES}
    require({p.name for p in dest.iterdir()} <= allowed, f"Unexpected files in {dest}")
    contents = set()
    for number, group in shards.items():
        require(group and not contents.intersection(group), f"Duplicate key in {number}")
        contents.update(group)
        files = {}
        for key, item in group.items():
            # Title and AAT payloads already contain each profile's exact mip split.
            if key[1] == TEX and number not in (1075, 1081):
                files[key] = P.Generated(finish.tier(item.parts(), profile))
            else:
                files[key] = item
        target = dest / (PACK + str(number))
        P.write_archive(target, header, files, stream_alignment=64)
        output = V.archive(target)
        require(output.keys() == files.keys() and
                all(row.parts() == files[key].parts() for key, row in output.items()),
                f"Archive round trip failed {target}")


def store(path: Path, profile: str | None, digest: str) -> dict:
    blob = A.STAGE / "blobs" / digest
    if not blob.exists():
        shutil.copyfile(path, blob)
    size = path.stat().st_size
    row = dict(name=path.name, size=size, sha256=digest, url=URL + digest if size else "", modes=["empire"])
    if profile:
        row["textureProfiles"] = [profile]
    P.verify_source(blob, row)
    return row


def variant(number: int, profile: str | None, header: bytes, resources: dict, gate: dict) -> list[dict]:
    """The same target filename can select different bytes. Store alternatives by digest only."""
    root = A.STAGE / ("selector-" + uuid4().hex)
    root.mkdir()
    try:
        path = root / (PACK + str(number))
        P.write_archive(path, header, resources, stream_alignment=64)
        actual = V.archive(path)
        require(actual.keys() == resources.keys() and all(actual[k].parts() == v.parts()
                for k, v in resources.items()), f"Option round trip {number} {profile} {gate}")
        paths = [root / (path.name + suffix) for suffix in P.SUFFIXES]
        return [{**store(p, profile, V.digest(p)), **gate} for p in paths]
    finally:
        require(root.resolve().parent == A.STAGE, "Unexpected selector scratch")
        shutil.rmtree(root)


def build(dotnet=DOTNET, codec=CODEC):
    pack = A.r69()
    kits = A.selectors(pack)
    clones = A.read_pack(A.CLONES)
    native = A.Native()
    with (A.EMPIRE / (PACK + "1001")).open("rb") as fp:
        header = fp.read(72)
    animation, movement = motion.resources(native, pack)
    A.save(A.STAGE / "ship-motion-audit.json", movement)
    A.save(A.STAGE / "beacon-audit.json", beacon.audit(native, pack))
    updates = labels.updates(pack, kits)
    bank = labels.resource(pack, updates)
    A.save(A.STAGE / "localization-updates.json", updates)
    (A.STAGE / "blobs").mkdir(exist_ok=True)
    catalog = P.read(A.R70)["pack"]
    # The third 1043 row is audio-only. Match its unlessOption gate without
    # injecting enemies or duplicating audio (same empty-package convention as Clones).
    package = motion.murmur64("package")
    noop = motion.murmur64("empire/r71/native-squids"), package
    require(noop not in pack and not native.providers(noop), "Occupied native-squids placeholder")
    empty = V.cpu(pack[0x7ED1F941859987B4, package])[:8] + bytes(8)
    variants = variant(1082, None, header, {noop: P.Generated((empty, b"", b""))}, {"unlessOption": "covenant"})
    option_audit = {}
    with finish.codec(dotnet, codec) as proc:
        ships, geometry = fleet.resources(native, pack, proc)
        A.save(A.STAGE / "ship-geometry-audit.json", geometry)
        pelican_tiers, pelican_audit = pelican.pelican_resources(native, A.R70, A.BLOBS)
        A.save(A.STAGE / "pelican-skin-audit.json", pelican_audit)
        print("Fleet and aircraft built", flush=True)
        aat_tiers, aat_audit = aat_wreck.build_aat_wreck_tiers(native, proc, A.R70, A.CLONES_R52, A.BLOBS)
        A.save(A.STAGE / "aat-wreck-audit.json", aat_audit)
        print("AAT verified for both droid selectors", flush=True)
        r = roster.Roster(pack, kits, finish.Finishes(pack, proc))
        r.kx_and_scout()
        r.helmets(clones)
        storm.base_uniform(r)
        storm.specialists(r)
        storm.marshals(r)
        storm.demolition(r)
        storm.field_armor(r)
        field.weather(r)
        field.red_guard(r)
        field.clones(r)
        field.jump(r)
        require(not r.changes.keys() & r.finish.created.keys(), "Material collision")
        for key in r.finish.created:
            require(not native.providers(key), f"Unexpected native collision {key}")
        delta = {**r.changes, **r.finish.created}
        exclusive = set()
        for key in r.changes:
            require(key[1] == UNIT, "Unexpected shared resource override")
            owners = r.owners[key[0]]
            if owners & EMPIRE_ONLY:
                require(owners <= EMPIRE_ONLY, "Cross-kit split")
                exclusive.add(key)
            elif r.edits[key[0]]["clonesOnlyNodeCount"]:
                raise ValueError(f"Unexpected shared camera identity {key[0]:016x}")
        # Read back the exact Full geometry before making its portrait.
        for profile in finish.PROFILES:
            changes = {**delta, **(r.compact if profile == "potato256" else {})}
            aircraft = pelican_tiers[profile]
            fleet_shard = {**ships, **animation, **aircraft}
            require(len(fleet_shard) == len(ships) + len(animation) + len(aircraft), "Fleet key collision")
            options, option_audit[profile] = {}, {}
            for option, units in pelican.option_units(profile, catalog, A.BLOBS).items():
                compacted, option_audit[profile][option] = pelican.compact_archive(units)
                number = 1082 if option.endswith("covenant") else 1083
                if option.startswith("mixed-"):
                    variants.extend(variant(number, profile, header, compacted, {"option": option}))
                else:
                    options[number] = compacted
            write(profile, {1072: {k: v for k, v in changes.items() if k not in exclusive},
                            1073: {k: v for k, v in changes.items() if k in exclusive},
                            1074: fleet_shard, 1081: aat_tiers[profile], **options}, header)
            print(f"{profile}  {len(changes)} armory  {len(fleet_shard)} fleet  {len(aat_tiers[profile])} AAT",
                  flush=True)
        final = {**pack, **A.read_pack(folder("full"))}
        optional, info = title.resources(native, final, clones, kits, proc)
        for profile in finish.PROFILES:
            write(profile, {1075: {**optional[profile], labels.BANK: bank}}, header, True)
    A.save(A.STAGE / "option-skin-audit.json", option_audit)
    A.save(A.STAGE / "title-audit.json", info)
    A.save(A.STAGE / "armory-edits.json", {
        "base": BASE, "protected": sorted(r.frozen),
        "units": {f"{n:016x}": row for n, row in sorted(r.edits.items())},
        "private": {"%016x.%016x" % k: v for k, v in sorted(r.finish.names.items())}})
    print(f"{len(r.edits)} garment units  {len(r.compact)} compact profiles  {len(exclusive)} isolated resources")
    return variants


def shards() -> list[dict]:
    return [A.info(folder(profile, number == 1075) / (PACK + str(number) + ext))
            for profile in finish.PROFILES for number in SHARDS for ext in P.SUFFIXES]


def manifests(files: list[dict], variants: list[dict]) -> None:
    """Copy immutable payloads by digest. Keep title placement independent of option gating."""
    catalog = P.read(A.R70)
    pack = catalog["pack"]
    require((pack["version"], pack["gameBuild"]) == ("2026.12.20-r70", "25480438"), "Wrong base catalog")
    visual = []
    for info in files:
        path = A.STAGE / info["path"]
        row = store(path, path.parent.name, info["sha256"])
        number = A.patch_number(path.name)
        if number in pelican.OPTIONS:
            option, _ = pelican.OPTIONS[number]
            gates = ({"option": option, "unlessOption": "mixed-" + option},)
        else:
            gates = aat_wreck.GATES if number == 1081 else ({"option": None},)
        visual.extend({**row, **gate} for gate in gates)
    visual.extend(variants)
    visual.sort(key=lambda row: A.patch_number(row["name"]))
    A.save(VISUAL, dict(gameBuild=pack["gameBuild"], bases={"empire": pack["version"]},
                        versions={"empire": VERSION}, textureProfiles=list(finish.PROFILES),
                        root="blobs", files={"empire": visual}))

    audio = []
    if AUDIO.is_file():
        try:
            manifest = P.read(AUDIO)
            rows_audio = manifest["files"]["empire"]
            expected = {PACK + str(n) + suffix for n in AUDIO_SLOTS for suffix in P.SUFFIXES}
            require(manifest["bases"]["empire"] == pack["version"] and manifest["versions"]["empire"] == VERSION
                    and manifest["gameBuild"] == pack["gameBuild"]
                    and manifest["textureProfiles"] == list(finish.PROFILES)
                    and len(rows_audio) == len(expected) and {r["name"] for r in rows_audio} == expected,
                    "Audio slots or base")
            for row in rows_audio:
                if row["size"]:
                    P.verify_source(AUDIO.parent / "blobs" / row["sha256"], row)
                else:
                    require(row["sha256"] == P.sha(b""), "Empty audio companion")
            audio = rows_audio
        except (OSError, ValueError, KeyError) as exc:
            print(f"Skipping concurrent audio-manifest.json in local candidate ({exc})", flush=True)
            audio = []
    # Serialize the null gate as an absent key in the release catalog, as in r70.
    # visual_asset_audit selects unconditional draws by key absence.
    for row in visual:
        if row.get("option") is None:
            row.pop("option", None)
    # The r71 audio manifest is additive. Preserve all existing audio through 1071.
    retained = [r for r in pack["files"] if A.patch_number(r["name"]) not in SHARDS]
    require(all(A.patch_number(r["name"]) <= 1071 for r in retained), "Unexpected base slot")
    pack["files"] = retained + sorted(visual + audio, key=lambda r: A.patch_number(r["name"]))
    pack["version"] = VERSION
    pack["notes"] = pack["notes"].replace("Star Wars Localization 0.2.24", "Star Wars Localization 0.2.25")
    pack["statusNotes"] = pack["statusNotes"].replace("EmpireDivers 2.5.4", "EmpireDivers 2.5.5")
    require("0.2.25" in pack["notes"] and "2.5.5" in pack["statusNotes"], "Stale catalog release notes")
    pack["totalSize"] = sum(r["size"] for r in pack["files"])
    A.save(CANDIDATE, catalog)


def refresh_labels_only() -> None:
    """Update only localization-updates.json, patch_1075 TEXT, blobs, and manifests without touching 1072..1074/1081..1083."""
    pack = A.r69()
    kits = A.selectors(pack)
    with (A.EMPIRE / (PACK + "1001")).open("rb") as fp:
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
        write(profile, {1075: {**existing[profile], labels.BANK: bank}}, header, True)
    first = shards()
    manifests(first, variants)
    catalogs = V.digest(VISUAL), V.digest(CANDIDATE)
    for profile in finish.PROFILES:
        write(profile, {1075: {**existing[profile], labels.BANK: bank}}, header, True)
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

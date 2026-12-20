"""Build offline Empire r70 deltas with the repo's compiled EmpireBC codec."""
from __future__ import annotations

import argparse
from pathlib import Path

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

PACK = "9ba626afa44a3aa3.patch_"
BASE = "2b3839fd1c760d46007de37ce0d438c9d3fc9ee3"
DOTNET = A.PROJECT.parent / "toolchains/dotnet8-sdk-8.0.428/sdk/dotnet.exe"
CODEC = A.STAGE / "bc/bin/EmpireBC/release/EmpireBC.dll"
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
            if key[1] == TEX and not optional:
                files[key] = P.Generated(finish.tier(item.parts(), profile))
            else:
                files[key] = item
        target = dest / (PACK + str(number))
        P.write_archive(target, header, files, stream_alignment=64)
        output = V.archive(target)
        require(output.keys() == files.keys() and
                all(row.parts() == files[key].parts() for key, row in output.items()),
                f"Archive round trip failed {target}")


def build(dotnet=DOTNET, codec=CODEC):
    pack = A.r69()
    kits = A.selectors(pack)
    clones = A.read_pack(A.CLONES)
    native = A.Native()
    with (A.EMPIRE / (PACK + "1001")).open("rb") as fp:
        header = fp.read(72)
    ships, geometry = fleet.resources(native, pack)
    animation, movement = motion.resources(native, pack)
    A.save(A.STAGE / "ship-geometry-audit.json", geometry)
    A.save(A.STAGE / "ship-motion-audit.json", movement)
    A.save(A.STAGE / "beacon-audit.json", beacon.audit(native, pack))
    A.save(A.STAGE / "localization-updates.json", labels.updates(pack, kits))
    with finish.codec(dotnet, codec) as proc:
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
            write(profile, {1074: {k: v for k, v in changes.items() if k not in exclusive},
                            1075: {k: v for k, v in changes.items() if k in exclusive},
                            1076: {**ships, **animation}}, header)
            print(f"{profile}  {len(changes)} armory resources  {len(ships) + len(animation)} fleet", flush=True)
        final = {**pack, **A.read_pack(folder("full"))}
        optional, info = title.resources(native, final, clones, kits, proc)
        for profile, payload in optional.items():
            write(profile, {1077: payload}, header, True)
    A.save(A.STAGE / "title-audit.json", info)
    A.save(A.STAGE / "armory-edits.json", {
        "base": BASE, "protected": sorted(r.frozen),
        "units": {f"{n:016x}": row for n, row in sorted(r.edits.items())},
        "private": {"%016x.%016x" % k: v for k, v in sorted(r.finish.names.items())}})
    print(f"{len(r.edits)} garment units  {len(r.compact)} compact profiles  {len(exclusive)} isolated resources")


def shards():
    return [A.info(p) for profile in finish.PROFILES for flag in (False, True)
            for p in sorted(folder(profile, flag).glob("*.patch_*"))]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dotnet", type=Path, default=DOTNET)
    parser.add_argument("--codec", type=Path, default=CODEC)
    parser.add_argument("--repeat", action="store_true", help="Rebuild all profiles and record byte equality")
    args = parser.parse_args()
    build(args.dotnet, args.codec)
    if args.repeat:
        first = shards()
        build(args.dotnet, args.codec)
        require(first == shards() and len(first) == 60, "Different output on repeat build")
        A.save(A.STAGE / "verification/repeat.json", dict(independentRebuild=True, identical=len(first),
               bytes=sum(p["bytes"] for p in first), codecSha256=V.digest(args.codec), archiveFiles=first))
        print(f"Byte-identical rebuild of {len(first)} shards", flush=True)

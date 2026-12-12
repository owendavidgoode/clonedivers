"""Check the writer's eight visual fixtures against actual selected UNIT graphs."""
import argparse
import json
import math
from pathlib import Path
import re
import struct

from visual_asset_audit import ROOT, ENTRY, UNIT, WALKERS, digest, u32, unit

WRITER = ROOT / "forge-mods/empire-atst-writer"
WRECK = "8cc7dc99dd5c9a87"
WRECK_HASH = "19a60bd7687f7d0cfc2516b622dfe509920d26fa44714e2489f5d739476d993a"
# Ordered as in test_all_8_child_weapon_mounts_and_buried_mesh_suppression.
CENTERS = [range(13, 40, 2), (21,), (24, 26), (23, 25), (43,), (14,), (41,), (15,)]


def selected(index, row, key):
    data = Path(index[row["source"]]).read_bytes()
    if digest(data) != row["source"]:
        raise ValueError("archive hash mismatch")
    for n in range(u32(data, 8)):
        entry = ENTRY.unpack_from(data, 72 + 32*u32(data, 4) + 80*n)
        if entry[:2] == (int(key, 16), UNIT):
            blob = data[entry[2]:entry[2]+entry[7]]
            if digest(blob) != row["sha256"]:
                raise ValueError("unit hash mismatch")
            return blob
    raise ValueError("missing " + key)


def poses(data):
    base = u32(data, 52)
    n = u32(data, base)
    return [struct.unpack_from("<16f", data, base+16+64*(n+i)) for i in range(n)]


def check_camera_rigs(directory, index):
    # The two camera mods locate the pelvis by name. A shadow copy of the
    # original graph can precede the active graph in a patched UNIT.
    result = {}
    for side, nodes, pelvis in (("empire", 106, 12), ("clonedivers", 198, 13)):
        files = sorted(directory.glob(side+"-*.json"))
        if len(files) != 5:
            raise ValueError("expected five " + side + " receipts")
        for file in files:
            units = json.loads(file.read_bytes())["units"]
            rigs = {}
            for key, name in WALKERS.items():
                data = selected(index, units[key], key)
                graph = poses(data)
                names = u32(data, 52) + 16 + len(graph)*132
                hits = [i for i in range(len(graph)) if u32(data, names + 4*i) == 0x9B115563]
                if len(graph) != nodes or hits != [pelvis]:
                    raise ValueError("unexpected pelvis in " + file.stem + " " + key)
                height = graph[pelvis][14] - graph[0][14]
                if not math.isclose(height, 2.0632844, abs_tol=.0005):
                    raise ValueError("unexpected shared pelvis height in " + file.stem + " " + key)
                rigs[name] = dict(nodes=nodes, pelvis=pelvis, heightM=height)
            result[file.stem] = rigs
    return result


def check_tier(units, index):
    header = (WRITER / "src/atst_pilot_seat.h").read_text()
    ids = dict(re.findall(r"#define (AT_WPN_EXO\w+_ID)\s+0x([0-9A-F]+)ULL", header))
    fixture = (WRITER / "tests/test_empire_atst_writer.c").read_text()
    cases = re.findall(r"{ (AT_WPN_EXO\w+_ID),\s+(\d+)u,\s+(\d+)u, { ([^}]+) }, { ([^}]+) }", fixture)
    source = (WRITER / "src/atst_pilot_seat.c").read_text()
    pins = dict(re.findall(r"{ (AT_WPN_EXO\w+_ID),\s+([-+.\d,f ]+), [01]u,", source))
    if len(cases) != 8 or set(pins) != set(ids) or WRECK in units:
        raise ValueError("unexpected visual mapping or new wreck override")
    result = {}
    for i, (symbol, attach, nodes, local, target) in enumerate(cases):
        key = ids[symbol].lower()
        walker = list(WALKERS)[i//2]
        graph = poses(selected(index, units[walker], walker))
        child = poses(selected(index, units[key], key))
        if len(child) != int(nodes) or len(graph) != 106:
            raise ValueError("stale fixture node count " + key)
        points = [child[j][12:15] for j in CENTERS[i]]
        center = [sum(axis)/len(points) for axis in zip(*points)]
        if math.dist(center, list(map(float, local.split(",")))) > .0005:
            raise ValueError("stale fixture center " + key)
        pin = list(map(float, pins[symbol].replace("f", "").split(",")))
        # Authored rest, no recoil. Only the cockpit translation is retargeted.
        socket = graph[int(attach)]
        offset = [sum(center[j] * socket[4*j+k] for j in range(3)) for k in range(3)]
        visual = [2.28 * graph[32][12+k] + pin[k] + offset[k] for k in range(3)]
        error = math.dist(visual, list(map(float, target.split(","))))
        if error > .002:
            raise ValueError("rest drift " + key)
        # Geometric sensitivity only. The relative articulation of the child
        # against its visual socket is not known from a static archive.
        result[key] = dict(body=WALKERS[walker], nodes=len(child), restErrorM=error,
                           markerSpreadRadiusM=max(math.dist(center, p) for p in points),
                           relativePitch20ChordM=2*math.hypot(*offset[1:])*math.sin(math.radians(10)))
    return result


def audit(directory, index, wreck):
    data = wreck.read_bytes()
    if digest(data) != WRECK_HASH:
        raise ValueError("unknown wreck")
    info = unit(data)
    graph = poses(data)
    info["meshTranslations"] = {node: graph[node][12:15] for node, _ in info["meshes"]}
    files = sorted(directory.glob("empire-*.json"))
    if len(files) != 5:
        raise ValueError("expected five visual_asset_audit Empire receipts")
    return dict(stockWreck=info, cameraRigs=check_camera_rigs(directory, index),
                tiers={file.stem: check_tier(json.loads(file.read_bytes())["units"], index)
                       for file in files}, liveVerified=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("index", type=Path)
    parser.add_argument("wreck", type=Path)
    args = parser.parse_args()
    print(json.dumps(audit(args.directory, json.loads(args.index.read_bytes()), args.wreck), indent=2))

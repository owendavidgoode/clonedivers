"""Routing evidence for the Wwise v154 offline gate. No runtime mixer assumptions."""
from collections import defaultdict
import gzip
import hashlib
import json
import struct
from pathlib import Path


def fingerprint(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True, separators=(",", ":")).encode()).hexdigest()


def competing_hirc(banks, stock=None):
    """Compare complete Action and Event definitions across winning banks only."""
    definitions = defaultdict(dict)
    for bid, (patch, _, _, graph) in banks.items():
        for _, kind, oid, payload in graph["objects_list"]:
            if kind in (3, 4):
                definitions[kind, oid][bid] = (patch, payload)

    conflicts = []
    for (kind, oid), owners in sorted(definitions.items()):
        if len({payload for _, payload in owners.values()}) > 1:
            # The native v154 Play records can differ in their trailing bank
            # reference. Require an exact per-provider match AND equal targets,
            # properties and bank type. Never normalize an edited reference.
            inherited = kind == 3 and stock is not None and all(
                len(p) >= 18 and p[:2] == b"\x03\x04" and bid in stock
                and stock[bid][2]["kinds"].get(oid) == kind
                and stock[bid][2]["payloads"].get(oid) == p
                for bid, (_, p) in owners.items()
            ) and len({p[:-8] + p[-4:] for _, p in owners.values()}) == 1
            conflicts.append({
                "nativePlayAlias": inherited,
                "kind": "action" if kind == 3 else "event",
                "id": f"{oid:08x}",
                "providers": [{"bank": f"{bid:016x}", "patch": patch,
                               "sha256": hashlib.sha256(payload).hexdigest()}
                              for bid, (patch, payload) in sorted(owners.items())],
            })
    return conflicts


def competing_nodes(banks: dict, *, streams: dict | None = None,
                    sounds_only: bool = False, with_definitions: bool = False) -> dict:
    """Compare the global audio-node index by OID, including cross-kind aliases.

    Streams are globally resolved by (source, localized). When supplied, their
    values are the complete winning WEM digests, never the prefetch digest.
    Keep the full definitions for byte-wise comparisons against an older stack.
    """
    definitions = defaultdict(dict)
    external = defaultdict(set)
    for _, _, media, graph in banks.values():
        for s in graph["sounds_by_oid"].values():
            if (s["plugin"] & 15 == 1 and not s["stype"] and s["src_id"] not in media
                    and s["cache_id"] not in media):
                external[s["src_id"]]
    if external:
        for _, _, media, _ in banks.values():
            for mid in media.keys() & external.keys():
                external[mid].add(hashlib.sha256(media[mid]).hexdigest())
    for bid, (_, _, media, graph) in banks.items():
        if not sounds_only:
            for oid, kind in graph["kinds"].items():
                if kind in (5, 6, 7, 9):
                    definitions[oid][bid] = (kind, graph["payloads"][oid])
        for oid, s in graph["sounds_by_oid"].items():
            src, cache = s["src_id"], s["cache_id"]
            recording = None
            if s["plugin"] & 15 == 1:
                if s["stype"]:
                    key = src, bool(s["bits"] & 1)
                    recording = streams[key] if streams is not None else key
                else:
                    mid = cache if cache and cache in media else src
                    if mid in media:
                        recording = hashlib.sha256(media[mid]).hexdigest()
                    else:
                        owners = external[mid]
                        recording = next(iter(owners)) if len(owners) == 1 else tuple(sorted(owners))
            definitions[oid][bid] = (s["plugin"], s["stype"], src, cache, s["mem_size"],
                                     recording, graph["payloads"][oid])
    return {oid: owners if with_definitions else sorted(owners)
            for oid, owners in sorted(definitions.items())
            if len(set(owners.values())) > 1}


def competing_sounds(banks: dict, *, streams: dict | None = None) -> dict[int, list[int]]:
    """Compare just the kind-2 definitions in the winning banks."""
    return competing_nodes(banks, streams=streams, sounds_only=True)


def bus_route(graph, oid):
    """Follow the same v154 NodeBaseParams parent chain used by the HIRC parser."""
    seen = set()
    while oid:
        if oid in seen:
            raise ValueError(f"Cyclic HIRC parent at {oid}")
        seen.add(oid)
        if oid not in graph["payloads"]:
            return {"externalParent": oid}
        if oid in graph["buses"] and graph["buses"][oid]:
            return {"override": graph["buses"][oid], "owner": oid}
        if oid not in graph["buses"]:
            return {"unresolvedParent": oid}
        oid = graph["parent_of"].get(oid)
    return {"inherited": True}


def check_media_ranges(chunks):
    previous_end = 0
    seen = set()
    for mid, start, count in sorted(struct.iter_unpack("<III", chunks.get(b"DIDX", b"")), key=lambda row: row[1]):
        if mid in seen or not count or start < previous_end or start + count > len(chunks.get(b"DATA", b"")):
            raise ValueError(f"Duplicate, empty, overlapping or out-of-range media {mid}")
        previous_end = start + count
        seen.add(mid)


def unique_receipt_fields(pairs):
    fields = dict(pairs)
    if len(fields) != len(pairs):
        raise ValueError("Duplicate launcher receipt field")
    return fields


def verify_launcher_export(catalog, folder, selection_entries):
    """An export must actually carry the ordered MAIN and attached stream bytes."""
    feed = json.loads(catalog.read_bytes())["pack"]
    receipt = json.loads((folder / "clonedivers-export.json").read_bytes(), object_pairs_hook=unique_receipt_fields)
    s = receipt["Selection"]
    if (type(receipt["Format"]) is not int or receipt["Format"] != 1
            or s["ManifestSha256"] != hashlib.sha256(catalog.read_bytes()).hexdigest()
            or s["GameBuild"] != "25480438" or s["Version"] != feed["version"]):
        raise ValueError("Launcher receipt is for a different catalog or game")
    opts = s["Options"]
    flags = {"empire", "commandos", "droids", "mixed-droids", "covenant", "mixed-covenant", "aimpoints"}
    if (s["Mode"] not in ("clonedivers", "commandos", "empire")
            or s["Texture"] not in ("full", "lighter", "reduced1024", "reduced512", "potato256")
            or not isinstance(opts, dict) or opts.keys() - flags
            or any(type(v) is not bool for v in opts.values())
            or any(opts.get(k, False) != (s["Mode"] == k) for k in ("empire", "commandos"))
            or any(opts.get("mixed-" + k) and not opts.get(k) for k in ("droids", "covenant"))):
        raise ValueError("Launcher option mismatch")
    expected = selection_entries(feed, s["Texture"], s["Mode"], {k for k, v in opts.items() if v})
    want = {f["name"]: (f["size"], f["sha256"]) for f in expected}
    actual = {f["Name"]: (f["Size"], f["Sha256"]) for f in s["Files"]}
    if (not want or actual != want or any(type(f["Size"]) is not int for f in s["Files"])
            or len(actual) != len(s["Files"]) or len(want) != len(expected)
            or set(want) != {f.name for f in folder.iterdir() if ".patch_" in f.name.lower()}):
        raise ValueError("Launcher selection, attached files or effective numbering differs from the pinned catalog")
    for name, (size, digest) in want.items():
        path = folder / name
        if path.is_symlink() or path.stat().st_size != size:
            raise ValueError(f"Launcher size or symlink mismatch: {name}")
        if not name.endswith(".gpu_resources"):
            with path.open("rb") as fp:
                if hashlib.file_digest(fp, "sha256").hexdigest() != digest:
                    raise ValueError(f"Launcher audio hash mismatch: {name}")
    return {"mode": s["Mode"], "texture": s["Texture"], "options": opts, "files": len(want),
            "catalogSha256": s["ManifestSha256"]}


class Routing:
    def __init__(self):
        self.owners = defaultdict(list)
        self.banks = {}
        self.events = defaultdict(list)
        self.embedded = defaultdict(dict)

    def owner(self, kind, rid, patch, payload):
        key = f"{kind}/{rid:016x}"
        if any(previous == patch for previous, _ in self.owners[key]):
            raise ValueError(f"Two providers for {key} inside {patch}")
        self.owners[key].append([patch, hashlib.sha256(payload).hexdigest()])

    def bank(self, bid, name, patch, graph, sounds, states, events):
        key = f"{bid:016x}"
        event_rows = {}
        for eid, leaves in events.items():
            self.events[eid].append(key)
            event_rows[eid] = {"actions": graph["events"].get(eid, []), "sounds": sorted(leaves)}
        for oid, sound in sounds.items():
            sound.update(state=states[oid], bus=bus_route(graph, oid))
            if "embedded" in sound and "sha256" in sound:
                self.embedded[sound["embedded"]][key] = (sound["sha256"], sound["state"])
        self.banks[key] = {"name": name, "winner": patch, "events": event_rows, "sounds": sounds}

    def report(self, output):
        duplicates = {m: owners for m, owners in self.embedded.items()
                      if len({d for d, state in owners.values()}) > 1}
        mixed = {m: owners for m, owners in duplicates.items()
                 if len({state in ("SILENT_MUTE", "STOCK_SILENT") for d, state in owners.values()}) > 1}
        duplicate_events = {e: b for e, b in self.events.items() if len(b) > 1}
        proof = {"banks": self.banks, "providersInPatchOrder": self.owners, "duplicateEvents": duplicate_events,
                 "differentEmbeddedMedia": duplicates, "mixedSilence": mixed}
        digest = fingerprint(proof)
        summary = {"sha256": digest, "distinctEventIds": len(self.events), "duplicateEventIds": len(duplicate_events),
                   "overriddenResources": sum(len(v) > 1 for v in self.owners.values()),
                   "differentEmbeddedIds": len(duplicates), "mixedSilenceIds": len(mixed),
                   "runtimeAliasResolution": "unverified", "mixerOutput": "unverified"}
        if output:
            output.mkdir(exist_ok=True, parents=True)
            path = output / (digest + ".json.gz")
            with gzip.open(path, "wt", compresslevel=2, encoding="utf-8") as out:
                json.dump(proof, out, separators=(",", ":"))
            summary["file"] = str(path)
        return summary


ROUTING_CLASSIFIER = "wrapped-native-v1"


def expected_routes(raw, catalogs, selectors):
    """Match one reviewed Clones manifest and one Empire manifest, without unioning alternatives."""
    def require(ok, detail):
        if not ok:
            raise ValueError(f"Invalid route allowlist: {detail}")

    def digest(value):
        return (isinstance(value, str) and len(value) == 64
                and all(c in "0123456789abcdef" for c in value))

    def unique(pairs):
        row = dict(pairs)
        require(len(row) == len(pairs), "duplicate field")
        return row

    doc = json.loads(raw, object_pairs_hook=unique)
    require(isinstance(doc, dict) and set(doc) == {"format", "classifier", "gameBuild", "clones", "empire"}
            and type(doc["format"]) is int and doc["format"] == 2
            and doc["classifier"] == ROUTING_CLASSIFIER and doc["gameBuild"] == "25480438",
            "expected format 2 for wrapped-native-v1, build 25480438")
    require(len(catalogs) == 2 and len(set(catalogs)) == 2, "one catalog per faction required")
    known = set()
    expected = {}
    for faction in ("clones", "empire"):
        selected = None
        require(isinstance(doc[faction], list), faction)
        for group in doc[faction]:
            require(isinstance(group, dict) and set(group) == {"catalogs", "routes"}
                    and isinstance(group["catalogs"], list) and group["catalogs"]
                    and isinstance(group["routes"], list), "catalog group")
            for manifest in group["catalogs"]:
                require(digest(manifest) and manifest not in known, "invalid or repeated manifest")
                known.add(manifest)
            profile = {}
            hashes = set()
            for row in group["routes"]:
                require(isinstance(row, dict) and set(row) == {"sha256", "selectors"}
                        and digest(row["sha256"]) and row["sha256"] not in hashes
                        and isinstance(row["selectors"], list) and row["selectors"], "route")
                hashes.add(row["sha256"])
                for key in row["selectors"]:
                    require(isinstance(key, str) and key not in profile, "invalid or repeated selector")
                    profile[key] = row["sha256"]
            require(profile.keys() == selectors[faction], f"{faction} selector coverage")
            if set(catalogs).intersection(group["catalogs"]):
                require(selected is None, f"multiple {faction} variants")
                selected = profile
        require(selected is not None, f"missing or unreviewed {faction} catalog")
        expected.update(selected)
    return expected


def compare_routes(expected, current):
    """The gate never learns new winners by automatically extending its baseline."""
    mismatches = []
    for selector in sorted(set(expected) | set(current)):
        old, new = expected.get(selector), current.get(selector)
        if not old or not new or old != new:
            mismatches.append({"selector": selector, "expected": old, "actual": new})
    return mismatches

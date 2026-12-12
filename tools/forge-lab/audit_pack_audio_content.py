"""Audit presentation winners against the verified selector stacks. No game or playback."""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict
import csv
from functools import cache
import gzip
import hashlib
import importlib
import json
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
V = importlib.import_module("verify-wwise-audibility")

MOVIE = 0xC4038098EC6384AB, 0x5EE65304478F8DB5
INTRO_AUDIO = 0x27D6E984491581B2, V.STREAM
INTRO_BANK = 0xE8C7DA3561BEE799, V.BANK
RELAY_BANK = 0xE8A04C9D4EC99F36, V.BANK
HMG_BANK = 0x9FBB55F24F28CA7B, V.BANK
PICKER = 0x7C7587B563F10985, 0x0D972BAB10B40FD3
SLOTS = (1849445015, 1048652091, 2441287808, 3149181118)
TUNED = (343577731, 29742087, 16176572, 32541924, 430289425)
MATERIAL = 0xEAC0B497876ADEDF
PARTICLES = 0xA8193123526FAD64
GONK = 0xC6A87C428FD3C7A3, 0xE0A48D0BE9A7453F
GONK_GPU = {"default": "68011b6f086c7ae65bb58dbb6beaff1fbd6cf372ee2f799a1b2038b2b1525efb",
            "potato256": "46067f7b6fb7fdc6e8feb0ae82c07a9377b7c2d2eeae07620f457c20bd24a14b"}
ATMOSPHERE = {
    1035: "75d1c00b5c56d62fece16eb37016078c5fbde09fcb7e75496be8a3a6d6f1a1ad",
    1048: "64cd27dbe3e56486d6a5e9ebf34b21136c46a2d4a55e26af4971626c5ade50eb",
}
EWEB = 0xB77455620B3FE7ED, PARTICLES
EWEB_LOADOUT = 0x68E80476C1C602F5, 0xAD9C6D9ED1E5E77A
SHARED_GREEN = 0x0534FF3653CC0CEE, PARTICLES
DOME = {
    0x438301BC21965F45: (1772, {12092: 0x4D66532712E63799, 23328: 0x2186E5B4FC0374BE, 26064: 0x2186E5B4FC0374BE}),
    0xBDAB1D123CB4B577: (1264, {8036: 0x288933897138A1F0, 5784: 0x7AA7D0DDCF913278}),
}
TINTS = {0x4D66532712E63799: 1484, 0x2186E5B4FC0374BE: 1292, 0x288933897138A1F0: 704, 0x7AA7D0DDCF913278: 712}
CRIMSON = {k: V.murmur64(f"content/empire_r58/fx12/materials/{k:016x}_crimson") for k in TINTS}
# Hash the logical BINK and WEM extents, excluding alignment and adjacent assets.
FILM = {
    False: ("df091b53441b89214c294f9c043a04ba87745a7ac73816fe1776e1fa5ffe2368",
            "00789904829540e7039af011c627f3a84ee4034f890f2a7b08386950acc867d8"),
    True: ("90fc8df0abfee0891ed6329b0ee2c3fd6e9ebf5b33b97d4ca498e9b742ec849e",
           "b05caa1f74ece061ba042caa6e00ef46c1b3c4683ee26230014e0c1e21387af2"),
}


def require(value, message):
    if not value:
        raise ValueError(message)


def voice_list(proof, peaks, destination, mode):
    """Keep event aliases, native fallbacks and distinct silent states visible to reviewers."""
    counts = Counter()
    with gzip.open(destination, "wt", encoding="utf-8", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(("mode", "bank", "owner", "sound", "media", "eventIds", "bus", "stream", "streamOwner",
                         "state", "sha256", "peakPCM16", "listening"))
        for key, bank in proof["banks"].items():
            name = bank["name"]
            if not (V.is_vo_or_exertion_bank(name, int(key, 16)) or "seaf" in name.lower()):
                continue
            events = defaultdict(list)
            for event, row in bank["events"].items():
                for oid in row["sounds"]:
                    events[oid].append(event)
            for oid, sound in bank["sounds"].items():
                if sound["state"] == "NON_MEDIA":
                    continue
                counts[sound["state"]] += 1
                digest = sound["sha256"]
                writer.writerow((mode, name, bank["winner"], oid, sound["source"], " ".join(map(str, events[int(oid)])),
                                 json.dumps(sound["bus"]), sound.get("stream"), sound.get("owner"),
                                 sound["state"], digest, peaks[digest], "pending"))
    return counts


def hmg_events(bank, empire):
    chunks = V.A.chunks(bank)
    graph = V.B.parse_hirc_v154(chunks[b"HIRC"])
    media = V.A.media(chunks)
    ids = [*TUNED, 780946295]
    aliases = {mid: {key for key, raw in media.items() if raw == media[mid]} for mid in ids}
    events = defaultdict(list)
    direct = defaultdict(list)
    for eid in graph["events"]:
        leaves = V.B.event_media_sounds(eid, graph["events"], graph["play_actions"],
                                         graph["children_of"], graph["sounds_by_oid"])
        mids = {graph["sounds_by_oid"][oid]["src_id"] for oid in leaves}
        for mid in ids:
            if mid in mids:
                direct[mid].append(f"{eid:08x}")
            if mids & aliases[mid]:
                events[mid].append(f"{eid:08x}")
    if not empire:
        require(all(direct[mid] == ["825e6711"] for mid in TUNED), "Tuned HMG event changed")
        require(direct[780946295] == ["91cfe70a"], "Separate HMG event changed")
        require(sum(len(aliases[k]) for k in TUNED) == 21, "HMG variant alias count changed")
    return {mid: dict(sha256=V.sha256_bytes(media[mid]), directEvents=direct[mid], sharedWaveformEvents=events[mid],
                      aliases=sorted(aliases[mid])) for mid in ids}


def validate_dome(resources, empire):
    colors = {}
    for particle, (offset, links) in DOME.items():
        raw = resources[particle, PARTICLES]
        colors[f"{particle:016x}"] = struct.unpack_from("<3f", raw, offset)
        for off, material in links.items():
            target = CRIMSON[material] if empire else material
            require(struct.unpack_from("<Q", raw, off)[0] == target, f"Wrong dome material {particle:x}/{off}")
            colors[f"{target:016x}"] = struct.unpack_from("<3f", resources[target, MATERIAL], TINTS[material])
    for key, (red, green, blue) in colors.items():
        require(red > max(blue, green) if empire else blue > max(red, green), f"Wrong dome tint {key}")
    return colors


def selection_summary(resources, empire):
    movie, audio = resources[MOVIE], resources[INTRO_AUDIO]
    require((V.sha256_bytes(movie), V.sha256_bytes(audio)) == FILM[empire], "Movie/audio pair changed")
    frames, num, den = struct.unpack_from("<I", movie, 8)[0], *struct.unpack_from("<II", movie, 28)
    graph = V.B.parse_hirc_v154(V.A.chunks(resources[INTRO_BANK])[b"HIRC"])
    intro = graph["sounds_by_oid"][628788775]
    require(intro["src_id"] == 193288922 and intro["bits"] & 1 and intro["stype"] in (1, 2),
            "Intro sound route changed")
    data = resources[PICKER]
    n, lang = struct.unpack_from("<II", data, 8)
    require(lang == 0x03F97B57, "Wrong text language")
    keys = struct.unpack_from(f"<{n}I", data, 16)
    offsets = struct.unpack_from(f"<{n}I", data, 16+4*n)
    text = {k: data[o:data.index(b"\0", o)].decode("utf-8") for k, o in zip(keys, offsets)}
    labels = [text[k] for k in SLOTS]
    require(V.sha256_bytes(resources[RELAY_BANK]) == "f2aec2edce8c9f35cc02a8dc053d58080d236820fecb1a742a01e183cd37c4de",
            "Relay calibration bank changed")
    return dict(movieSeconds=frames*den/num, filmPair=FILM[empire], domeRGB=validate_dome(resources, empire),
                archiveVoicePicker=labels, needsSlot4Bridge=empire and "death trooper" in labels[3].lower(),
                recruitmentTextPresent=bool(text.get(0xE7E443A0)), hmg=hmg_events(resources[HMG_BANK], empire))


def catalog_content(entry, roots, peaks, out):
    path = Path(entry["catalog"])
    require(V.sha256_bytes(path.read_bytes()) == entry["catalogSha256"], "Changed catalog")
    pack = json.loads(path.read_bytes())["pack"]
    empire = any("empire" in f["modes"] for f in pack["files"])
    prefix = "empire" if empire else "clones"
    wanted = {MOVIE, INTRO_AUDIO, INTRO_BANK, RELAY_BANK, HMG_BANK, PICKER}
    wanted.update((k, PARTICLES) for k in DOME)
    wanted.update((k, MATERIAL) for k in (*CRIMSON.values(), *TINTS))
    mains = {f["sha256"]: f["size"] for f in pack["files"] if f["name"].split("_")[-1].isdigit()}
    paths = V.resolve_blob_index(mains, roots)
    cover = set()
    require_delta = empire and entry["version"].endswith("-r60")
    if empire:
        for sha in ATMOSPHERE.values():
            require(sha in paths, "Missing atmospheric palette")
            cover.update(r[:2] for r in V.parse_directory(paths[sha]) if r[1] in (PARTICLES, MATERIAL))
    wanted.update(cover)
    wanted.update((GONK, EWEB, EWEB_LOADOUT, SHARED_GREEN))
    tables = {}
    for sha in mains:
        p = paths[sha]
        with p.open("rb") as file:
            require(hashlib.file_digest(file, "sha256").hexdigest() == sha, f"MAIN changed: {sha}")
        tables[sha] = [r for r in V.parse_directory(p) if r[:2] in wanted]

    selectors, streams, stack_index = {}, {}, {}
    for tier, mode, opts in V.enumerate_180_selectors(empire):
        selector = f"{tier}/{mode}/{','.join(sorted(opts))}"
        files = V.selection_entries(pack, tier, mode, opts)
        require(V.selection_digest(files) == entry["selectionHashes"][selector], f"Changed selection {selector}")
        by_name = {f["name"]: f for f in files}
        chosen = {}
        for f in sorted((f for f in files if f["name"].split("_")[-1].isdigit()),
                        key=lambda x: int(x["name"].split("_")[-1])):
            for row in tables[f["sha256"]]:
                key = row[:2]
                if key == GONK:
                    src = by_name[f["name"] + ".gpu_resources"]
                    streams[src["sha256"]] = src["size"]
                    ref = src["sha256"], row[4], row[9]
                elif key in (MOVIE, INTRO_AUDIO):
                    src = by_name[f["name"] + ".stream"]
                    streams[src["sha256"]] = src["size"]
                    ref = src["sha256"], row[3], row[8]
                else:
                    ref = f["sha256"], row[2], row[7]
                chosen[key] = ref, f["name"]
        if empire:
            owners = Counter(int(chosen[k][1].split("_")[-1]) for k in cover)
            require(owners == {1035: 174, 1048: 46, 1049: 2}, "Unexpected atmospheric effect winner")
            require(all(by_name[chosen[k][1]]["sha256"] == ATMOSPHERE[i]
                        for k in cover if (i := int(chosen[k][1].split("_")[-1])) in ATMOSPHERE),
                    "Changed atmospheric patch")
        require((EWEB in chosen) == require_delta and (EWEB_LOADOUT in chosen) == require_delta,
                "Missing or cross-mode E-Web appearance patch")
        sig = tuple(sorted(chosen.items()))
        key = stack_index.setdefault(sig, len(stack_index))
        selectors[selector] = {"content": key}
    paths.update(V.resolve_blob_index(streams, roots))

    @cache
    def read_extent(sha, offset, count):
        with paths[sha].open("rb") as f:
            f.seek(offset)
            data = f.read(count)
        require(len(data) == count, f"Truncated extent {sha}")
        return data

    evidence = {}
    for sig, key in stack_index.items():
        raw = {k: read_extent(*ref) for k, (ref, owner) in sig}
        if require_delta:
            require(V.sha256_bytes(raw[EWEB_LOADOUT]) == "7e9c0e41bf5b7c158ed23a70e0e1678bb8070bcdff05288e2d207073194ff0c0"
                    and V.sha256_bytes(raw[EWEB]) == "20c746fddd887a9cbcb47ecd5e24326997d0d69dfc85bbac8039add29300059b"
                    and V.sha256_bytes(raw[SHARED_GREEN]) == "f0e602df9b25cf35f80c7dd3c07739d572f3bcc2f99d14aaf39a391f984be8f6",
                    "E-Web or green ship effect differs")
        for selector, row in selectors.items():
            if row["content"] == key:
                tier = selector.split("/")[0]
                require(V.sha256_bytes(raw[GONK]) == GONK_GPU.get(tier, GONK_GPU["default"]),
                        "Wrong Gonk geometry")
        sources = {f"{k[0]:016x}": {"patch": owner, "sha256": V.sha256_bytes(raw[k])} for k, (ref, owner) in sig}
        evidence[key] = dict(selection_summary(raw, empire), winners=sources, privateEweb=require_delta,
                             atmosphereOwners=owners if empire else {}, gonkGeometry=V.sha256_bytes(raw[GONK]))
    coverage = {}
    for i, stack in enumerate(entry["stackReports"]):
        modes = {s.split("/")[1] for s in stack["selectors"]}
        require(len(modes) == 1, "Mode ambiguous for voice evidence")
        mode = modes.pop()
        name = f"{prefix}-{mode}-{i}-voices.csv.gz"
        with gzip.open(stack["routing"]["file"]) as file:
            proof = json.load(file)
        # Recreate integer HIRC keys before canonical serialization.
        for table in ("duplicateEvents", "differentEmbeddedMedia", "mixedSilence"):
            proof[table] = {int(k): v for k, v in proof[table].items()}
        for bank in proof["banks"].values():
            integer_keys = ("events", "sounds")
            for table in integer_keys:
                bank[table] = {int(k): v for k, v in bank[table].items()}
        require(V.R.fingerprint(proof) == stack["routing"]["sha256"], "Routing evidence changed")
        coverage[name] = voice_list(proof, peaks, out / name, mode)
        for selector in stack["selectors"]:
            selectors[selector]["lineList"] = name
    require(len(selectors) == 180 and all("lineList" in x for x in selectors.values()), "Missing selector evidence")
    return dict(selectors=selectors, variants=evidence, voiceInventory=coverage)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--peak-cache", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--blob-root", type=Path, action="append", required=True)
    args = parser.parse_args()
    audit = json.loads(args.audit.read_bytes())
    require(audit["passed"] and audit["selectionCompared"] and audit["routesCompared"]
            and len(audit["catalogs"]) == 2, "Run the complete pinned routing gate first")
    args.out.mkdir(parents=True, exist_ok=False)
    peaks = json.loads(args.peak_cache.read_bytes())
    reports = {}
    for catalog in audit["catalogs"]:
        report = catalog_content(catalog, args.blob_root, peaks, args.out)
        reports[catalog["version"]] = report
        print(catalog["version"], len(report["selectors"]), "selectors", len(report["variants"]), "variants", flush=True)
    (args.out / "content.json").write_text(json.dumps({"packs": reports, "runtimeAccepted": False}, indent=2),
                                           encoding="utf-8")


if __name__ == "__main__":
    main()

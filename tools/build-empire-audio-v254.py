#!/usr/bin/env python3
"""Build public Empire r70 audio and option-scoped shared Clones r52 deltas.

Supply full mixed-Covenant staged folders, their verify-wwise-audibility routing
proofs, a full Covenant MAIN, the old Empire r58 walker MAIN, and native data.
No downloads or launcher changes. Only the generated public-patches tree and
the manifest belong to the pack integrator. The evidence stays under checks.
"""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict
import gzip
import hashlib
import json
from pathlib import Path
import shutil
import struct

import numpy as np

import empire_audio_dsp as dsp
from empire_audio_bank import (
    BANK, STREAM, Bank, Sources, audit, decode_many, digest, native, pcm, port,
    require, sha, stem, write_patch,
)

WALKER = 0x9F67023D6191941C
BREACHER = 0xA2FB7A70E94C3D06
FLAK = 0x23E2D49F1F225F4A
LUMBERER = 0x060523EB94ED119F
STANDARD = 0xB7CC016F2537E3D3
HELMET = (STANDARD, 0x53A22F7DBF2BD5EC, 0xF7BC312CED087BDF, 0x6C91A47B88D26638,
          0x0A39096A51AE9E86, 0x498646C6A1FFBA95, 0x017F8B366AF141F8)
BOT_WEAPONS = 0x2F052F3AD5A1D42B
INTERCEPTOR = 0x4BAFB87E5BDFE2DA
PARITY = {BOT_WEAPONS: 63, 0x4D19345D84E25BEB: 1,
          0x3543B29A8A90B1BE: 1, 0x55C14C4B194BCE0F: 32}
CHARGER = 0xFAFD5068DF5226EA
BROOD = 0x8E60678F8EA7F27B
TITAN = 0x8B232BACF26726E4
IMPALER = 0x96C79E5F5C1CF3AA
VO_BUSES = {1875240947, 4292825214, 1633982068, 4076598933, 2849867024}
CHAMPIONS = (0x24CD2C3FA86D7619, 0x2998F17BD495F6FA, 0x56C2454FE7F3F1EA)
CORRUPTED = 0xC9F4C271A6105AFA
OBSERVER = 0xD8B809D8749C06C0
ORPHANS = {67709269, 301409482, 617282282, 761342160}
OLD_MUTE = "0844978a8c57c04817c2e5a1475a9f7c36e753e0a3f8ff1c98b6b1504f83c82d"
# Preserve attack telegraphs and loud alarms. Other buses carry equipment,
# beams, jetpacks, shields, detonation warnings and melee impacts.
PROTECTED = {
    CHAMPIONS[0]: {1400766473, 4247589547, 366444508},
    CHAMPIONS[1]: {2303152612, 1536530422, 4006691103},
    CHAMPIONS[2]: {1474293346, 3211720544, 3809203353},
    CORRUPTED: {1248026003, 1271643040, 2265243598, 3060752310},
    OBSERVER: {1850960214, 472360182},
}
COV_BUSES = {
    **{bid: VO_BUSES for bid in CHAMPIONS},
    CORRUPTED: {4098236263, 964688044, 4167032817, 2944913714, 2156045830},
    OBSERVER: {2913445730, 3524619173, 2835385839},
}


def routing(path, *, complete=False):
    with gzip.open(path, "rt", encoding="utf-8") as f:
        proof = json.load(f)

    # JSON stringifies numeric keys. Restore the classifier's numeric sort
    # order before checking the digest used to name the compressed proof.
    def numeric(rows):
        return {int(key): value for key, value in rows.items()}

    normalized = proof.copy()
    for key in ("duplicateEvents", "differentEmbeddedMedia", "mixedSilence"):
        normalized[key] = numeric(proof[key])
    normalized["banks"] = {
        k: dict(v, events=numeric(v["events"]), sounds=numeric(v["sounds"]))
        for k, v in proof["banks"].items()
    }
    require(path.name == audit.R.fingerprint(normalized) + ".json.gz", "Routing proof drift")
    return proof if complete else proof["banks"]


def compare(empire, clones):
    """Compare what actually plays, including source remaps and shared streams."""
    rows = {}
    for key in sorted(empire.keys() | clones.keys()):
        left = empire.get(key, {}).get("sounds", {})
        right = clones.get(key, {}).get("sounds", {})
        stats = Counter()
        missing = []
        for oid in sorted(left.keys() | right.keys(), key=int):
            target, donor = left.get(oid, {}), right.get(oid, {})
            state, src = target.get("state", "ABSENT"), donor.get("state", "ABSENT")
            stats[f"{src}->{state}"] += 1
            if donor.get("sha256") and donor["sha256"] == target.get("sha256"):
                stats["identicalWEM"] += 1
            elif src == "CUST_AUD" and state in ("VAN_AUD", "ABSENT", "STOCK_SILENT", "SILENT_MUTE"):
                missing.append(int(oid))
        rows[key] = dict(name=(clones.get(key) or empire[key])["name"],
                         clones=len(right), empire=len(left), counts=dict(stats), port=missing)
    return rows


def port_sfx(emp, clo, before, donor, diff):
    banks, streams = {}, {}
    wanted = {int(k, 16): len(v["port"]) for k, v in diff.items() if v["port"]}
    require(wanted == PARITY, f"Review new donor differences before porting {wanted}")
    for bid in wanted:
        key = f"{bid:016x}"
        base, src = Bank(emp.get(bid)), Bank(clo.get(bid))
        edits, bank_streams = {}, {}
        for oid in diff[key]["port"]:
            source = src.wem(oid, clo)
            require(sha(source) == donor[key]["sounds"][str(oid)]["sha256"], f"Donor drift {oid}")
            if key in before:
                require(sha(base.wem(oid, emp)) == before[key]["sounds"][str(oid)]["sha256"],
                        f"Empire drift {oid}")
            require(src.events[oid] == base.events[oid] and src.bus(oid) == base.bus(oid),
                    f"Incompatible donor event or mix bus {oid}")
            if base.sounds[oid]["stype"] == 0:
                edits[oid] = source
            else:
                require(src.sid(oid) == base.sid(oid), "Incompatible donor stream")
                bank_streams[base.sid(oid)] = source
        moves = {}
        if bid == BOT_WEAPONS:
            # These exact sounds are also loaded by the interceptor bank.
            # Reuse its authored IDs only when the donor agrees on both ID and bytes.
            interceptor = Bank(emp.get(INTERCEPTOR))
            for oid in edits.keys() & interceptor.sounds.keys():
                require(src.key(oid) == interceptor.key(oid) and edits[oid] == interceptor.wem(oid),
                        f"Inconsistent interceptor sound {oid}")
                moves[oid] = src.key(oid)
            require(len(moves) == 13, "Shared interceptor coverage drift")
        banks[bid] = base.rebuild(edits, bank_streams, emp, relocate=moves)
        streams.update(bank_streams)
    require(len(streams) == 28, "Cutscene stream coverage drift")
    return banks, streams


def radio(emp, before):
    streams, banks, rendered, stats = {}, {}, {}, {}
    for bid in HELMET:
        bank = Bank(emp.get(bid))
        route = before[f"{bid:016x}"]["sounds"]
        for oid, sound in bank.sounds.items():
            if sound["stype"] == 0:  # preserves the separate authored death cue
                require(bid == STANDARD, "Unexpected embedded player line")
                continue
            sid = bank.sid(oid)
            source = bank.wem(oid, emp)
            key = sha(source)
            require(key == route[str(oid)]["sha256"], f"Voice proof drift {oid}")
            if key not in rendered:
                rate, x = pcm(source)
                require(rate == dsp.RATE, "Unexpected combat voice sample rate")
                y, click = dsp.helmet(x, int(key[:16], 16))
                rendered[key] = dsp.encode(y), click
            wem, click = rendered[key]
            require(streams.setdefault(sid, wem) == wem, "Inconsistent shared voice")
            stats[f"{sid:016x}"] = dict(input=key, output=sha(wem), clickFrames=click)
        if any(j["stype"] == 1 for j in bank.sounds.values()):
            banks[bid] = bank.rebuild({}, streams, emp)
        print(f"Helmet {bid:016x}, {len(streams)} streams, {len(rendered)} unique", flush=True)
    require(len(streams) == 5363 and set(banks) == {STANDARD}, "Player/squad bank drift")
    return banks, streams, stats


def walker_media_id(oid):
    key = hashlib.sha256(f"walker-v254/{oid}".encode()).digest()
    return 0x30000000 | (int.from_bytes(key[:4], "little") & 0x0FFFFFFF)


def walkers(emp, historical, work):
    base = Bank(emp.get(WALKER))
    old = Bank(historical.get(WALKER))
    require(sha(old.raw) == "2832842449b0d7bb167bb8e5031fb6618b6bf4526668a33fd6ed20d5948e3ea9",
            "Expected historical r58 walker")
    require(sha(base.raw) == "1f55d7963ea93699721915de347e8585767222fa123fee6d4385a3432f39fb35",
            "Expected r69 walker")
    steps = {o for o in base.sounds if base.graph["parent_of"].get(o) in (291966728, 210442576)}
    require(len(steps) == 36, "Walker stride coverage drift")
    # Never import r58's muted secondary layers. Only use its audible recordings.
    originals = decode_many({o: old.wem(o) for o in steps | {54378840, 16742999}}, work)
    motors = decode_many({o: base.wem(o) for o in steps}, work)
    layers = {345304010: "near", 788343173: "near", 205190163: "far", 587145691: "cycling",
              977111876: "echo", 883401063: "burst", 744338063: "burst",
              857692956: "echo", 111028941: "echo"}
    shared, banks, ledger = {}, {}, {}
    for bid, count in ((WALKER, 97), (BREACHER, 41), (FLAK, 5), (LUMBERER, 5)):
        bank = Bank(emp.get(bid))
        edits, roles, moves = {}, {}, {}
        for oid in sorted(bank.sounds):
            parent = bank.graph["parent_of"].get(oid)
            role = "stride" if oid in steps else layers.get(parent)
            if not role:
                continue
            if oid not in shared:
                if role == "stride":
                    y = dsp.stride(originals[oid], motors[oid], oid)
                else:
                    anchor = 16742999 if role == "burst" else 54378840
                    y = dsp.cannon(originals[anchor], role, oid)
                shared[oid] = dsp.encode(y)
            edits[oid] = shared[oid]
            roles[oid] = role
            # Keep the shared FRV rocket event unchanged. Isolate only walker
            # media IDs also used by unrelated banks, including muted layers.
            if parent in (883401063, 587145691, 205190163, 977111876) or oid == 1034348183:
                moves[oid] = walker_media_id(oid)
        require(len(edits) == count, f"Walker coverage drift {bid:016x}")
        banks[bid] = bank.rebuild(edits, relocate=moves)
        ledger[f"{bid:016x}"] = roles
    return banks, ledger


def ranseq(bank, parent):
    """Read the fixed tail of a v154 CAkRanSeqCntr with a complete playlist."""
    children = set(bank.graph["children_of"][parent])
    payload = bank.graph["payloads"][parent]
    require(bank.graph["kinds"][parent] == 5 and children, f"Invalid pool {parent}")
    # The graph omits non-media children. Two corrupted pools also schedule
    # authored silence sources (plugin 0x650002), which must stay in the playlist.
    for n in range(len(children), len(payload) // 12):
        start = len(payload) - 12 - n * 12
        avoid, transition, random, mode, flags, count = struct.unpack_from("<HBBBBI", payload, start)
        if count != n or struct.unpack_from("<H", payload, start + 10 + 4*n)[0] != n:
            continue
        members = set(struct.unpack_from(f"<{n}I", payload, start + 10))
        playlist = list(struct.iter_unpack("<II", payload[start + 12 + 4*n:]))
        if len(members) != n or not children <= members or members != {i for i, _ in playlist}:
            continue
        for oid in members - children:
            sound = bank.graph["sounds_by_oid"][oid]
            require(sound["plugin"] == 0x650002 and sound["mem_size"] == 0,
                    f"Unknown non-media child {oid}")
        require(all(weight > 0 for _, weight in playlist) and mode == 0 and random in (0, 1),
                f"Unexpected random mode or weight {parent}")
        return dict(avoid=avoid, shuffle=bool(random), transition=transition, flags=flags,
                    members=n, weights=sorted({weight for _, weight in playlist}))
    raise ValueError(f"Unknown random/sequence playlist {parent}")


def creatures(emp, work):
    banks, ledger = {}, {}
    for bid, expected in ((CHARGER, 66), (BROOD, 77), (TITAN, 34), (IMPALER, 22)):
        bank = Bank(emp.get(bid))
        stock = Bank(emp.baseline.resource(bid, BANK))
        native_takes = {sha(w) for w in stock.media.values()}
        groups = defaultdict(list)
        for oid, j in bank.sounds.items():
            if j["stype"] != 0:
                continue
            if bid in (CHARGER, BROOD):
                # Preserve the r69 native Charger substitutions, including sibling
                # recordings under different media IDs. Do not touch foley or music.
                if bank.bus(oid) not in VO_BUSES:
                    continue
                # Three original siblings now play identical takes in the same
                # pool as the restored substitutions. Vary only their originals.
                sibling = bid == CHARGER and oid in (44891809, 745853060, 856113486)
                if not sibling and (sha(bank.wem(oid)) in native_takes or
                                    audit.same_embedded_recording(bank.wem(oid), stock.wem(oid))):
                    continue
            elif bank.bus(oid) != 3884533340:
                continue
            groups[bank.graph["parent_of"][oid]].append(oid)
        sources = {o: bank.wem(o) for group in groups.values() for o in group}
        require(len(sources) == expected, f"Roar coverage drift {bid:016x}")
        samples = decode_many(sources, work)
        edits, details = {}, {}
        for parent, ids in groups.items():
            desc = ranseq(bank, parent)
            ids.sort(key=lambda o: sha(struct.pack("<I", o)))
            # Reserve each existing take once. For duplicates choose a different
            # call from the same species, preferring similar lengths and buses.
            used = {sources[o] for o in ids}
            seen, leads = set(), []
            cents = np.linspace(-166, 128, len(ids))
            for i, oid in enumerate(ids):
                primary = oid
                if sources[oid] in seen:
                    choices = [o for o in samples if sources[o] not in used]
                    def distance(o):
                        duration = len(samples[o]) / len(samples[oid])
                        return (abs(1 - duration) + .15 * (bank.bus(oid) != bank.bus(o)), o)
                    if choices:
                        primary = min(choices, key=distance)
                        used.add(sources[primary])
                seen.add(sources[oid])
                leads.append(primary)
                alt = [o for o in ids if sources[o] != sources[primary]]
                if not alt:
                    alt = [o for o in samples if sources[o] != sources[primary]]
                other = alt[i % len(alt)]
                y = dsp.roar(samples[oid], samples[primary], samples[other], float(cents[i]), oid)
                edits[oid] = dsp.encode(y)
            require(len({sha(edits[o]) for o in ids}) == len(ids), f"Duplicate roar in {parent}")
            details[parent] = dict(**desc, ids=ids, events=sorted(bank.events[ids[0]]),
                                   originalTakes=len({sources[i] for i in ids}),
                                   renderedTakes=len(ids), leadIds=leads, cents=cents.tolist())
        banks[bid] = bank.rebuild(edits)
        ledger[f"{bid:016x}"] = details
    return banks, ledger


def click_slots(groups):
    """Distribute 70% across random pools with stable selection by Wwise media ID."""
    totals = Counter()
    priority = []
    for parent, ids in groups.items():
        totals[parent] = len(ids) * 7 // 10
        priority.append((-(7 * len(ids) % 10), min(ids), parent))
    target = (7 * sum(map(len, groups.values())) + 5) // 10
    for _, _, parent in sorted(priority)[:target - sum(totals.values())]:
        totals[parent] += 1
    chosen = set()
    for parent, ids in groups.items():
        # A cache ID can be shared between sounds. Keep linked slots together.
        weights = Counter(ids)
        ordered = sorted(weights, key=lambda mid: hashlib.sha256(struct.pack("<I", mid)).digest())
        left = totals[parent]
        for mid in ordered:
            if weights[mid] <= left:
                chosen.add(mid)
                left -= weights[mid]
        require(left == 0, f"Could not meet quota for shared IDs in pool {parent}")
    return chosen


def covenant(emp, full, work):
    banks, ledger, shared = {}, {}, {}
    expected = {**{k: 135 for k in CHAMPIONS}, CORRUPTED: 338, OBSERVER: 70}
    for bid, total in expected.items():
        bank = Bank(full.get(bid))
        if bid in CHAMPIONS:
            require(bank.raw == emp.get(bid), "Mixed and full Covenant banks diverged")
        stock = Bank(emp.baseline.resource(bid, BANK))
        groups = defaultdict(list)
        slots, protected = {}, []
        for oid, j in bank.sounds.items():
            if j["stype"] != 0 or bank.bus(oid) not in COV_BUSES[bid]:
                continue
            if audit.same_embedded_recording(bank.wem(oid), stock.wem(oid)):
                continue
            if bank.events[oid] & PROTECTED[bid]:
                protected.append(oid)
                continue
            parent = bank.graph["parent_of"][oid]
            require(bank.graph["kinds"][parent] == 5 and bank.events[oid], "Unexpected bark route")
            mid = bank.key(oid)
            groups[parent].append(mid)
            slots[oid] = mid
        require(len(slots) == total, f"Unexpected bark count {bid:016x}")
        clicks = click_slots(groups)
        samples = decode_many({mid: bank.media[mid] for mid in slots.values() if mid not in clicks}, work)
        edits = {}
        for oid, mid in slots.items():
            if mid in clicks:
                y = dsp.shield(mid)
            else:
                y = samples[mid] * 10 ** (-4 / 20)
            rendered = dsp.encode(y)
            require(shared.setdefault(mid, rendered) == rendered, f"Shared bark conflict {mid}")
            edits[oid] = rendered
        muted = [oid for oid, mid in slots.items() if mid in clicks]
        require(len(muted) == (7 * total + 5) // 10, "Bark quota drift")
        # Four old verbal slots are remapped to siblings in this bank. Repair
        # only the stranded mute payloads, preserving those authored remaps.
        restore = {}
        if bid == CORRUPTED:
            for mid in ORPHANS:
                require(sha(bank.media[mid]) == OLD_MUTE, f"Unexpected orphan recording {mid}")
                restore[mid] = stock.media[mid]
        banks[bid] = bank.rebuild(edits, orphan_media=restore)
        ledger[f"{bid:016x}"] = dict(clicks=sorted(muted), lower=sorted(set(slots)-set(muted)),
                                     restoredUnused=sorted(restore),
                                     protected=sorted(protected), pools=len(groups))
    return banks, ledger


def save(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n", encoding="utf-8")


def write_role(out, role, banks, streams, empire_start, clones_start):
    """Emit locally, with names kept distinct from the selector's compacted slots."""
    offsets = {"empire": 0, "creatures": 1, "champions": 2, "fullCovenant": 3}
    i = offsets[role]
    base = out / "public-patches"
    main = base / "empire" / stem(empire_start + i)
    write_patch(main, banks, streams)
    selectors = {}
    if i >= 2:
        selectors["option"] = "covenant"
    if i == 3:
        selectors["unlessOption"] = "mixed-covenant"
    result = {"empire": [], "clones": []}
    for suffix in port.SUFFIXES:
        path = Path(str(main) + suffix)
        row = dict(name=path.name, sha256=digest(path), size=path.stat().st_size, **selectors)
        if not row["size"]:
            row["url"] = ""
        result["empire"].append(dict(**row, modes=["empire"]))
        if i:
            copy = base / "clones" / (stem(clones_start + i - 1) + suffix)
            copy.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, copy)
            require(digest(copy) == row["sha256"], "Shared copy drift")
            result["clones"].append(dict(row, name=copy.name, modes=["clonedivers", "commandos"]))
    return result


def build(args):
    data = native(args.native_data, args.native_index)
    emp = Sources.folder(args.empire, data)
    clo = Sources.folder(args.clones, data)
    before, donor = routing(args.empire_routes), routing(args.clones_routes)
    for sources, proof, folder, version in (
        (emp, before, args.empire, "2026.12.20-r69"),
        (clo, donor, args.clones, args.clones_revision),
    ):
        descriptor = folder / "clonedivers-export.json"
        if descriptor.exists():
            selection = dsp.voices.read(descriptor)["Selection"]
            require(selection["Version"] == version and selection["GameBuild"] == "25480438",
                    f"Incorrect export version {folder}")
        require({f"{k:016x}" for k, kind in sources.rows if kind == BANK} == proof.keys(),
                "Routing proof does not describe the supplied folders")
    checks = args.out / "checks"
    files = {"empire": [], "clones": []}

    def emit(role, banks, streams=None):
        rows = write_role(args.out, role, banks, streams or {}, args.empire_start, args.clones_start)
        for mode in rows:
            files[mode].extend(rows[mode])
        print(f"{role}: {len(banks)} banks, {len(streams or {})} streams", flush=True)

    diff = compare(before, donor)
    save(checks / "bank-diff.json", diff)
    sfx, effects = port_sfx(emp, clo, before, donor, diff)
    walk, walker_log = walkers(emp, Sources([args.historical_walker]), checks)
    helmets, voices, voice_log = radio(emp, before)
    require(not voices.keys() & effects.keys(), "Voice and SFX stream collision")
    emit("empire", walk | sfx | helmets, effects | voices)
    save(checks / "walker.json", walker_log)
    save(checks / "helmet.json", voice_log)
    monsters, roar_log = creatures(emp, checks)
    emit("creatures", monsters)
    save(checks / "creatures.json", roar_log)
    cov, chatter_log = covenant(emp, Sources([args.covenant]), checks)
    emit("champions", {bid: cov[bid] for bid in CHAMPIONS})
    emit("fullCovenant", {bid: cov[bid] for bid in (CORRUPTED, OBSERVER)})
    save(checks / "chatter.json", chatter_log)
    manifest = dict(gameBuild="25480438", textureProfiles=list(audit.PROFILES),
                    root="public-patches", versions={"empire": "2026.12.20-r70", "clones": "2026.12.20-r52"},
                    bases={"empire": "2026.12.20-r69", "clones": "2026.12.20-r51"},
                    donorFolderRevision=args.clones_revision,
                    roles=["empire", "creatures", "champions", "fullCovenant"], files=files)
    save(args.out / "audio-manifest.json", manifest)


def arguments():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("native-data", "native-index", "empire", "clones", "empire-routes",
                 "clones-routes", "historical-walker", "covenant", "out"):
        p.add_argument("--" + name, type=Path, required=True)
    p.add_argument("--clones-revision", required=True)
    p.add_argument("--empire-start", type=int, default=1068)
    p.add_argument("--clones-start", type=int, default=58)
    return p.parse_args()


if __name__ == "__main__":
    build(arguments())

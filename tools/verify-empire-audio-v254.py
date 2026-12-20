#!/usr/bin/env python3
"""Read back and decode every public v254 WEM, then compare the effective routes."""
from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import importlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import uuid
import zipfile

import numpy as np

import empire_audio_dsp as dsp
from empire_audio_bank import (
    BANK, STREAM, Bank, Sources, audit, decode_many, digest, native, pcm, port,
    rebase, require, sha,
)

build = importlib.import_module("build-empire-audio-v254")
read = dsp.voices.read


def check_archive(path):
    sizes = [Path(str(path) + suffix).stat().st_size for suffix in port.SUFFIXES]
    layout = audit.P.inspect_path(path, tuple(sizes[1:]))
    require(layout["passed"], f"Invalid Stingray archive {layout['issues']}")
    seen = set()
    end = 0
    with path.open("rb") as f, Path(str(path) + ".stream").open("rb") as stream:
        for row in audit.parse_directory(path):
            key = row[:2]
            require(key not in seen and row[1] in (BANK, STREAM) and not row[9], "Unexpected resource")
            seen.add(key)
            # The archive writer aligns even the trailing zero-length bank parts.
            padding = -end % 256
            stream.seek(end)
            require(row[3] == end + padding and stream.read(padding) == bytes(padding),
                    f"Invalid alignment or padding {row[0]:016x}")
            end = row[3]
            if row[1] == BANK:
                require(row[7] and not row[8], "Invalid bank section")
                continue
            require(row[7] == 12 and row[8], "Stream extent")
            f.seek(row[2])
            wrapper = struct.unpack("<III", f.read(12))
            require(wrapper == (0x78A3F4A5, 0, row[8]), "Stream wrapper mismatch")
            end = row[3] + row[8]
            require(end <= sizes[1], f"Missing stream offset {row[0]:016x}")
    require(end == sizes[1] and not sizes[2], "Unused or truncated companion data")
    return seen


def check_manifest(out):
    doc = read(out / "audio-manifest.json")
    root = out / "public-patches"
    expected = set()
    require(doc["root"] == root.name and doc["textureProfiles"] == list(audit.PROFILES), "Tier coverage")
    require(doc["files"]["clones"] and len(doc["files"]["empire"]) == 12, "Unexpected roles")
    summaries = {}
    for faction, entries in doc["files"].items():
        require(faction in ("empire", "clones"), "Unexpected patch directory")
        keys = set()
        for entry in entries:
            path = root / faction / entry["name"]
            require(path.parent == root / faction and path not in expected, "Duplicate or unsafe path")
            expected.add(path)
            require(path.stat().st_size == entry["size"] and digest(path) == entry["sha256"],
                    f"Hash mismatch {path}")
            if port.MAIN.fullmatch(path.name):
                fresh = check_archive(path)
                require(not fresh & keys, "Repeated resources across overlays")
                keys |= fresh
        for tier, mode, opts in audit.enumerate_180_selectors(faction == "empire"):
            selected = [e for e in entries if audit.entry_selected(e, tier, mode, opts)]
            count = 1 + (faction == "empire") + ("covenant" in opts)
            count += "covenant" in opts and "mixed-covenant" not in opts
            require(selected == entries[:count*3], "Wrong conditional overlay")
        summaries[faction] = dict(files=len(entries), banks=sum(k == BANK for _, k in keys),
                                  streams=sum(k == STREAM for _, k in keys), selections=180)
    require({p for p in root.rglob("*") if p.is_file()} == expected, "Unexpected public file")
    require([i["sha256"] for i in doc["files"]["empire"][3:]] ==
            [i["sha256"] for i in doc["files"]["clones"]], "Unmatched shared patch")
    return summaries


def check_bank(base, bank, overlay, original, work, decoded, restored=None, relocate=None):
    """Reverse the only permitted HIRC edits and compare every remaining byte."""
    relocate = relocate or {}
    moved = {base.key(o): mid for o, mid in relocate.items()}
    require(len(moved) == len(set(moved.values())) == len(relocate) and
            set(moved.values()).isdisjoint(base.media), "Invalid relocation")
    require(base.chunks.keys() == bank.chunks.keys() and base.raw[:4] == bank.raw[:4] and
            base.raw[8:16] == bank.raw[8:16] and
            [moved.get(k, k) for k in base.media] == list(bank.media), "Bank shape")
    for tag, chunk in base.chunks.items():
        if tag not in (b"HIRC", b"DIDX", b"DATA"):
            require(bank.chunks[tag] == chunk, f"Changed bank chunk {tag}")
    require(base.sounds.keys() == bank.sounds.keys(), "Sound set changed")
    hirc = bytearray(bank.chunks[b"HIRC"])
    changed, prefixes = set(), set()
    for oid, sound in bank.sounds.items():
        key = bank.key(oid)
        if sound["stype"] == 0:
            w = bank.wem(oid)
            require(len(w) == sound["mem_size"], f"HIRC memory extent {oid}")
            if w != base.wem(oid):
                changed.add(oid)
        else:
            sid = bank.sid(oid)
            pool = overlay if (sid, STREAM) in overlay.rows else original
            w = pool.get(sid, STREAM)
            if sound["stype"] == 1:
                prefix = bank.media[key]
                require(len(prefix) == sound["mem_size"] and w.startswith(prefix),
                        f"Stale prefetch {oid}, {sid:016x}")
                prefixes.add(key)
        require(rebase.wem_plugin_for_payload(w) == sound["plugin"], f"Codec {oid}")
        off = sound["offset"]
        if oid in relocate:
            require(oid in changed and sound["src_id"] == sound["cache_id"] == key == relocate[oid],
                    f"Unexpected source/cache ID {oid}")
            hirc[off+14:off+22] = base.chunks[b"HIRC"][off+14:off+22]
        for field in (9, 22):
            if field == 22 and sound["stype"] != 0:
                continue
            start = off + field
            hirc[start:start+4] = base.chunks[b"HIRC"][start:start+4]
    require(hirc == base.chunks[b"HIRC"], "Unexpected routing, gain or other HIRC change")
    whole = {m: w for m, w in bank.media.items() if m not in prefixes}
    edited_keys = {bank.key(o) for o in changed}
    restored = restored or {}
    referenced = {j[k] for j in bank.sounds.values() for k in ("src_id", "cache_id")}
    require(not referenced & restored.keys(), "Restored orphan has live references")
    require(not referenced & moved.keys(), "Stale relocated reference")
    for mid, wem in whole.items():
        if mid in restored:
            require(sha(base.media[mid]) == build.OLD_MUTE and wem == restored[mid],
                    f"Invalid orphan restore {mid}")
        elif mid not in edited_keys:
            require(base.media[mid] == wem, f"Unrelated DIDX change {mid}")
    check_media(whole, work, decoded)
    return changed, len(whole), len(prefixes)


def check_media(whole, work, decoded):
    # Decode even unreferenced whole DIDX media. Only exact SHA duplicates share results.
    todo = {sha(w): w for w in whole.values() if sha(w) not in decoded}
    items = list(todo.items())
    for i in range(0, len(items), 48):
        chunk = dict(items[i:i+48])
        for key, samples in decode_many(chunk, work).items():
            peak = float(np.max(np.abs(samples)))
            require(np.isfinite(peak) and peak * 32768 > rebase.SILENT_PEAK_THRESHOLD,
                    f"Silent media {key}")
            decoded[key] = peak


def check_relocations(baseline, emp, donor, full, overlay, records):
    """Derive permitted ID moves from actual cross-bank use, independent of the builder's pool list."""
    originals, edited, rendered = {}, {}, {}
    for label, roles in records["walker"].items():
        bid = int(label, 16)
        bank = Bank(emp.get(bid))
        originals[bid] = {int(o): bank.key(int(o)) for o in roles}
        final = Bank(overlay.get(bid))
        for oid, mid in originals[bid].items():
            edited.setdefault(mid, set()).add(bid)
            content = final.key(oid), sha(final.wem(oid))
            require(rendered.setdefault(mid, content) == content, f"Conflicting walker layers {mid}")
        require(not any(bank.graph["parent_of"].get(o) == 289823011 for o in originals[bid]),
                "Shared FRV rocket sound selected")
    owners = {mid: set() for mid in edited}
    reserved = set()

    def inspect(bid, raw, donor_only=False):
        chunks = audit.A.chunks(raw)
        ids = {mid for mid, _, _ in struct.iter_unpack("<III", chunks.get(b"DIDX", b""))}
        graph = rebase.parse_hirc_v154(chunks.get(b"HIRC", bytes(4)))
        for sound in graph["sounds_by_oid"].values():
            if sound["plugin"] & 15 == 1:
                ids.update((sound["src_id"], sound["cache_id"]))
        reserved.update(ids)
        if not donor_only:
            for mid in ids & owners.keys():
                owners[mid].add(bid)

    native_count = 0
    for key, locations in baseline.index.items():
        bid, kind = (int(k, 16) for k in key.split("."))
        if kind == BANK:
            for item in locations:
                row = item["row"]
                inspect(bid, baseline.native.read(item["archive"], row[2], row[7]))
                native_count += 1
    for source in (emp, full, donor):
        for bid, kind in source.rows:
            if kind == BANK:
                inspect(bid, source.get(bid), source is donor)
    moves = {bid: {oid: build.walker_media_id(oid) for oid, mid in group.items() if owners[mid] - edited[mid]}
             for bid, group in originals.items()}
    fresh = [mid for group in moves.values() for mid in group.values()]
    require(len(set(fresh)) == len(fresh) == 36 and reserved.isdisjoint(fresh), "Walker ID collision")
    other = Bank(emp.get(build.INTERCEPTOR))
    bots = Bank(donor.get(build.BOT_WEAPONS))
    shared = set(records["bank-diff"][f"{build.BOT_WEAPONS:016x}"]["port"]) & other.sounds.keys()
    require(len(shared) == 13 and all(bots.key(o) == other.key(o) and bots.wem(o) == other.wem(o)
                                      for o in shared), "Conflicting interceptor audio")
    moves[build.BOT_WEAPONS] = {oid: other.key(oid) for oid in shared}
    return moves, dict(nativeBankCopies=native_count, reservedIds=len(reserved), isolated=len(fresh),
                       sharedIdentical=len(shared), destinations={f"{b:016x}": m for b, m in moves.items() if m})


def extent(values):
    return [round(float(f(values)), 6) for f in (min, max)]


def verify_radio(overlay, emp, stats):
    measured = set()
    errors, levels, times, band_ratio = [], [], [], []
    for label, row in stats.items():
        sid = int(label, 16)
        w0, w1 = emp.get(sid, STREAM), overlay.get(sid, STREAM)
        require(sha(w0) == row["input"] and sha(w1) == row["output"] and w0 != w1, "Radio identity")
        times.append(row["clickFrames"] / 48)
        if row["output"] in measured:
            continue
        measured.add(row["output"])
        r0, x = pcm(w0)
        r1, y = pcm(w1)
        require(r0 == r1 == dsp.RATE and len(x) == len(y) and x.ndim == y.ndim == 1, "Line length drift")
        errors.append(abs(dsp.lufs(x) - dsp.lufs(y)))
        levels.append(dsp.true_peak(y))
        spectrum = abs(np.fft.rfft(y * np.hanning(len(y)))) ** 2
        hz = np.fft.rfftfreq(len(y), 1 / r1)
        band_ratio.append(spectrum[(hz >= 320) & (hz <= 3400)].sum() / spectrum.sum())
    require(len(stats) == 5363 and max(errors) < .15 and max(levels) < .95, "Voice levels")
    require(min(times) >= 12 and max(times) <= 22 and np.median(band_ratio) > .9, "Helmet passband")
    return dict(streams=len(stats), distinct=len(measured), clickMs=extent(times),
                worstLU=round(max(errors), 5), truePeak=max(levels), medianInBand=float(np.median(band_ratio)))


def check_effects(bid, base, bank, edits, records, donor, work):
    label = f"{bid:016x}"
    if bid in build.PARITY:
        expected = set(records["bank-diff"][label]["port"])
        src = Bank(donor.get(bid))
        for oid in expected:
            if bank.sounds[oid]["stype"] == 0:
                require(bank.wem(oid) == src.wem(oid), "Donor WEM mismatch")
        require(edits == {o for o in expected if src.sounds[o]["stype"] == 0}, "Unexpected SFX")
        return dict(ported=len(expected))
    if bid == build.STANDARD:
        require(not edits, "Authored death cue was changed")
        return {}
    level = []
    peak = []
    unique = set()
    for oid in edits:
        w = bank.wem(oid)
        rate, samples = pcm(w)
        require(rate == dsp.RATE, "Output rate mismatch")
        if sha(w) not in unique:
            peak.append(dsp.true_peak(samples))
            unique.add(sha(w))
    require(max(peak) < .999, "Clipped effect")
    result = dict(truePeak=max(peak), distinct=len(unique))
    if label in records["walker"]:
        require(edits == set(map(int, records["walker"][label])), "Walker coverage")
        level = [dsp.lufs(pcm(bank.wem(o))[1]) for o in edits]
        require(min(level) >= -14 and max(level) <= -11, f"Walker levels {extent(level)}")
        result.update(lufs=extent(level), roles=dict(Counter(records["walker"][label].values())))
    elif label in records["creatures"]:
        groups = records["creatures"][label]
        require(edits == {o for rec in groups.values() for o in rec["ids"]}, "Creature coverage")
        for parent, rec in groups.items():
            pool = bank.graph["children_of"][int(parent)]
            require(build.ranseq(bank, int(parent))["members"] == len(pool), "Unknown creature child")
            require(len({bank.wem(o) for o in pool}) == len(pool), f"Duplicate take {parent}")
            require(rec["avoid"] >= 1 and len(set(rec["leadIds"])) == len(rec["ids"]), "Roar selection")
        result.update(randomPools=len(groups), edited=len(edits))
    else:
        rec = records["chatter"][label]
        clicks, lower = set(rec["clicks"]), set(rec["lower"])
        require(not clicks & lower and edits == clicks | lower, "Chatter coverage")
        require(len(clicks) == (len(edits)*7+5)//10, "Chatter percentage")
        parents = set()
        for oid in edits:
            require(not bank.events[oid] & build.PROTECTED[bid] and bank.bus(oid) in build.COV_BUSES[bid],
                    "Combat telegraph or unrelated bus changed")
            parents.add(bank.graph["parent_of"][oid])
        non_media = 0
        for parent in parents:
            pool = set(bank.graph["children_of"][parent])
            desc = build.ranseq(bank, parent)
            require(pool <= edits and len(desc["weights"]) == 1, f"Unexpected vocal pool {parent}")
            require(abs(10 * len(pool & clicks) - 7 * len(pool)) < 10, f"Unbalanced pool {parent}")
            non_media += desc["members"] - len(pool)
        require(non_media == (12 if bid == build.CORRUPTED else 0), "Non-media source drift")
        ms = [len(pcm(bank.wem(o))[1])/48 for o in clicks]
        require(min(ms) >= 70 and max(ms) <= 150, "Click duration")
        samples = decode_many({o: base.wem(o) for o in lower}, work)
        for oid, x in samples.items():
            y = pcm(bank.wem(oid))[1]
            require(x.shape == y.shape, "Bark timing changed")
            level.append(10 * np.log10(np.mean(y*y) / np.mean(x*x)))
        require(max(abs(v+4) for v in level) < .01, "Bark attenuation")
        result.update(clicks=len(clicks), lower=len(lower), protected=len(rec["protected"]),
                      vocalPools=len(parents), preservedSilenceObjects=non_media,
                      attenuationDB=extent(level), clickMs=extent(ms))
    return result


def proof_by_options(report, version, expected=()):
    doc = read(report)
    require(doc["passed"] and len(doc["catalogs"]) == 1, "Expected one passing catalog")
    catalog = doc["catalogs"][0]
    path = Path(catalog["catalog"])
    require(catalog["version"] == version and digest(path) == catalog["catalogSha256"],
            "Stale catalog audit")
    entries = read(path)["pack"]["files"]
    for row in expected:
        matches = [e for e in entries if e["name"] == row["name"]]
        require(len(matches) == 1 and all(matches[0].get(k) == v for k, v in row.items()),
                f"Audited catalog does not include {row['name']}")
    require(catalog["selectorTierCombinationsChecked"] == 180, "Incomplete selector audit")
    result = {}
    for stack in catalog["stackReports"]:
        require(stack["passed"] and not any(stack["counts"].values()), "Wwise gate failed")
        key = tuple(sorted(stack["selectors"]))
        route = stack["routing"]
        require(Path(route["file"]).name == route["sha256"] + ".json.gz", "Stale route receipt")
        result[key] = build.routing(Path(route["file"]), complete=True)
    return result


def covenant_mode(selector):
    opts = selector.split("/")[-1].split(",")
    return "mixed" if "mixed-covenant" in opts else "full" if "covenant" in opts else "off"


def check_shared(left, right, empire, mode):
    """Match the winning shared banks, including all protected takes, in both factions."""
    bids = {build.CHARGER, build.BROOD, build.TITAN, build.IMPALER}
    if mode != "off":
        bids.update(build.CHAMPIONS)
    if mode == "full":
        bids.update((build.CORRUPTED, build.OBSERVER))
    shared = {f"{b:016x}" for b in bids}
    require(left.keys() <= right.keys() and right.keys() - left.keys() <= shared, "Clones bank drift")
    for key in shared:
        require(right[key]["sounds"] == empire[key]["sounds"] and
                right[key]["events"] == empire[key]["events"], f"Unmatched shared bank {key}")
    for key, bank in left.items():
        require(bank["events"] == right[key]["events"], f"Clones event drift {key}")
        if key not in shared:
            require(bank["sounds"] == right[key]["sounds"], f"Unrelated Clones audio changed {key}")
    gaps = {k: v["port"] for k, v in build.compare(empire, left).items() if v["port"]}
    require(not gaps, f"Remaining Clones donor gaps {gaps}")
    return len(shared)


def verify_clones(before, after, empire, manifest):
    old = proof_by_options(before, manifest["bases"]["clones"])
    new = proof_by_options(after, manifest["versions"]["clones"], manifest["files"]["clones"])
    original = {selector: key for key in old for selector in key}
    counterparts = {covenant_mode(key[0]): report["banks"] for key, report in empire.items()}
    require(len(original) == 180 and original.keys() == {s for key in new for s in key},
            "Incomplete Clones selector coverage")
    results = []
    for key, report in new.items():
        matches = Counter((original[s], covenant_mode(s)) for s in key)
        for (previous, mode), count in matches.items():
            total = check_shared(old[previous]["banks"], report["banks"], counterparts[mode], mode)
            results.append(dict(combos=count, mode=mode, matchedBanks=total))
    return results


def verify_routes(before, after, records, manifest, moves):
    old = proof_by_options(before, manifest["bases"]["empire"])
    new = proof_by_options(after, manifest["versions"]["empire"], manifest["files"]["empire"])
    require(old.keys() == new.keys(), "Selector grouping changed")
    output = []
    for key in old:
        left, right = old[key]["banks"], new[key]["banks"]
        collisions = {}
        for issue in ("mixedSilence", "differentEmbeddedMedia"):
            a, b = old[key][issue], new[key][issue]
            require(b.keys() <= a.keys(), f"New {issue} IDs {sorted(b.keys() - a.keys())[:5]}")
            for mid, owners in b.items():
                require(all(a[mid].get(k) == v for k, v in owners.items()), f"New {issue} owner {mid}")
            collisions[issue] = dict(before=len(a), after=len(b))
        require(left.keys() <= right.keys() and right.keys() - left.keys() ==
                {"3543b29a8a90b1be", "8b232bacf26726e4", "96c79e5f5c1cf3aa"}, "Unexpected bank set")
        changed, preserved = {}, 0
        for label, bank in left.items():
            result = right[label]
            require(bank["events"] == result["events"] and bank["sounds"].keys() == result["sounds"].keys(),
                    f"Event graph drift {label}")
            bid = int(label, 16)
            expected = set(records["bank-diff"].get(label, {}).get("port", []))
            if bid in build.HELMET:
                expected = {int(i) for i, j in bank["sounds"].items() if j.get("stream")}
            if label in records["walker"]:
                expected = set(map(int, records["walker"][label]))
            if label in records["creatures"]:
                expected = {o for rec in records["creatures"][label].values() for o in rec["ids"]}
            if label in records["chatter"] and result["winner"] != bank["winner"]:
                rec = records["chatter"][label]
                expected = set(rec["clicks"] + rec["lower"])
            actual = set()
            for oid, row in bank["sounds"].items():
                updated = result["sounds"][oid]
                destination = moves.get(bid, {}).get(int(oid))
                for field in ("bus", "type", "source", "cache", "stream", "embedded"):
                    value = row.get(field)
                    if destination and field in ("source", "cache", "embedded"):
                        value = destination
                    require(value == updated.get(field), f"Route drift {label}/{oid}/{field}")
                if row.get("sha256") != updated.get("sha256"):
                    actual.add(int(oid))
                    require(updated["state"] == "CUST_AUD", f"Inaudible change {label}/{oid}")
                elif row.get("sha256"):
                    preserved += 1
            require(actual == expected, f"Unexpected edits {label} {sorted(actual ^ expected)[:5]}")
            if actual:
                changed[bank["name"]] = len(actual)
        output.append(dict(selector=key[0], combos=len(key), unchangedSoundHashes=preserved,
                           changes=changed, collisions=collisions))
    return output, new


def package(out, cli):
    """One deterministic, self-contained cosmetic delta per Covenant selection."""
    doc = read(out / "audio-manifest.json")
    dist = out / "dist"
    dist.mkdir(exist_ok=True)
    receipts = {}
    for faction, rows in doc["files"].items():
        title = "EmpireDivers" if faction == "empire" else "Clonedivers"
        version = doc["versions"][faction]
        for label, opts in (("off", set()), ("mixed", {"covenant", "mixed-covenant"}),
                            ("full", {"covenant"})):
            name = f"{title}-{version}-audio-covenant-{label}"
            path = dist / (name + ".zip")
            entries = [e for e in rows if audit.entry_selected(e, "full", rows[0]["modes"][0], opts)]
            meta = dict(Version=1, Guid=str(uuid.uuid5(uuid.NAMESPACE_URL, name)),
                        Name=f"{title} {version} audio delta (Covenant {label})",
                        Description=f"Offline candidate for build 25480438. Requires {doc['bases'][faction]}. "
                                    "Use one matching Covenant selection. All texture tiers.", Options=[])
            manifest = (json.dumps(meta, indent=2) + "\n").encode()
            with zipfile.ZipFile(path, "w") as archive:
                for filename in ["manifest.json"] + [e["name"] for e in entries]:
                    info = zipfile.ZipInfo(filename, (2026, 12, 20, 0, 0, 0))
                    info.create_system = 0
                    info.external_attr = 32
                    info.compress_type = zipfile.ZIP_DEFLATED
                    if filename == "manifest.json":
                        archive.writestr(info, manifest)
                    else:
                        source = out / "public-patches" / faction / filename
                        with source.open("rb") as src, archive.open(info, "w") as dst:
                            shutil.copyfileobj(src, dst, 1024 * 1024)
            with zipfile.ZipFile(path) as archive:
                require(len(archive.namelist()) == 1 + len(entries) and
                        archive.read("manifest.json") == manifest, "Incorrect cosmetic manifest")
                for row in entries:
                    with archive.open(row["name"]) as f:
                        require(hashlib.file_digest(f, "sha256").hexdigest() == row["sha256"],
                                f"Packed payload drift {row['name']}")
            result = subprocess.run([str(cli.resolve()), "mod-hash", "--mod", str(path.resolve())],
                                    cwd=dist, capture_output=True, check=True)
            receipt = json.loads(result.stdout)
            require(receipt["id"] == "pack." + meta["Guid"] and receipt["files"] == len(entries) + 1
                    and len(receipt["hash"]) == 64, f"Invalid CLI receipt for {name}")
            file_sha = digest(path)
            path.with_suffix(".zip.sha256").write_bytes(f"{file_sha}  {path.name}\n".encode())
            build.save(path.with_suffix(".mod-hash.json"), receipt)
            receipts[path.name] = dict(bytes=path.stat().st_size, sha256=file_sha, modHash=receipt["hash"])
            print(f"{path.name} {file_sha}", flush=True)
    build.save(dist / "receipts.json", receipts)


def verify(args):
    out, checks = args.out, args.out / "checks"
    summary = dict(archives=check_manifest(out), banks={})
    baseline = native(args.native_data, args.native_index)
    emp = Sources.folder(args.empire, baseline)
    donor = Sources.folder(args.clones, baseline)
    full = Sources([args.covenant], baseline)
    overlay = Sources.folder(out / "public-patches" / "empire")
    records = {name: read(checks / (name + ".json"))
               for name in ("helmet", "creatures", "walker", "bank-diff", "chatter")}
    moves, summary["mediaIds"] = check_relocations(baseline, emp, donor, full, overlay, records)
    whole, prefixes, decoded = 0, 0, {}
    for bid, kind in sorted(overlay.rows):
        if kind != BANK:
            continue
        source = full if bid in build.PROTECTED else emp
        base, bank = Bank(source.get(bid)), Bank(overlay.get(bid))
        restored = {}
        if bid == build.CORRUPTED:
            stock = Bank(baseline.resource(bid, BANK))
            restored = {k: stock.media[k] for k in build.ORPHANS}
        edits, count, prefetched = check_bank(base, bank, overlay, emp, checks, decoded, restored, moves.get(bid))
        whole += count
        prefixes += prefetched
        data = check_effects(bid, base, bank, edits, records, donor, checks)
        summary["banks"][f"{bid:016x}"] = dict(name=baseline.bank_names[bid], whole=count,
                                               prefixes=prefetched, **data)
        print(f"{baseline.bank_names[bid]}: {count} whole, {prefetched} prefixes", flush=True)
    radio = {int(label, 16) for label in records["helmet"]}
    streams = {sid for sid, kind in overlay.rows if kind == STREAM}
    donor_bank = Bank(donor.get(0x55C14C4B194BCE0F))
    movie = {donor_bank.sid(o) for o in records["bank-diff"]["55c14c4b194bce0f"]["port"]
             if donor_bank.sounds[o]["stype"] == 1}
    require(streams == radio | movie and len(movie) == 28, "Unexpected streams")
    for sid in movie:
        require(overlay.get(sid, STREAM) == donor.get(sid, STREAM), "Cutscene stream drift")
    check_media({sid: overlay.get(sid, STREAM) for sid in streams}, checks, decoded)
    summary.update(wholeEmbedded=whole, prefixes=prefixes, streams=len(streams), uniqueDecoded=len(decoded),
                   silent=0, truncated=0, missingOffsets=0, minimumPeak=min(decoded.values()))
    summary["radio"] = verify_radio(overlay, emp, records["helmet"])
    manifest = read(out / "audio-manifest.json")
    summary["routeComparison"], empire = verify_routes(args.before, args.after, records, manifest, moves)
    require(bool(args.clones_before) == bool(args.clones_after), "Supply both Clones catalog proofs")
    summary["clonesCatalogComparison"] = None
    if args.clones_before:
        summary["clonesCatalogComparison"] = verify_clones(args.clones_before, args.clones_after, empire, manifest)
    summary["passed"] = True
    build.save(checks / "verified-public.json", summary)
    print(f"Verified {len(decoded)} distinct WEMs and {prefixes} prefixes", flush=True)
    if args.cli:
        package(out, args.cli)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, help="Package the verified public files and record offline mod-hash")
    parser.add_argument("--clones-before", type=Path, help="Full verify-wwise-audibility r51 catalog report")
    parser.add_argument("--clones-after", type=Path, help="Full verify-wwise-audibility r52 catalog report")
    for name in ("native-data", "native-index", "empire", "clones", "covenant", "out", "before", "after"):
        parser.add_argument("--" + name, type=Path, required=True)
    verify(parser.parse_args())

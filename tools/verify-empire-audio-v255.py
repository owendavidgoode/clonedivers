#!/usr/bin/env python3
"""Read back the Empire r71 patch stack and its pinned, offline 25480438 references.

Run verify-wwise-audibility.py with both catalogs, native data and index, and
--route-dir OUT/checks/routes. Use OUT/checks/base-catalogs.json for r70/r52
and OUT/checks/candidate-wwise.json for r71/r52. This verifier binds both
reports to their exact catalogs and checks the audio beyond Wwise preflight.
"""
from __future__ import annotations

from collections import Counter, defaultdict
import hashlib
import importlib
import math
from pathlib import Path
import struct
import subprocess
import uuid

import numpy as np

from empire_audio_bank import (
    BANK, STREAM, Bank, Sources, audit, digest, mapped_payload, mapped_routes, pcm, port, rebase,
    require, sha, stem, vgmstream_cli,
)
import empire_audio_dsp as dsp

v = importlib.import_module("build-empire-audio-v255")
old = v.OLD
check_archive = importlib.import_module("verify-empire-audio-v254").check_archive
PEAK = .89125
CANDIDATE = "hellforge-empire-r71-audio-candidate.json"
ROLES = ["laser-walkers", "weapons", "automaton", "voices", "cutscenes"]
SHARDED_ROLES = [*ROLES, *(r for r, _ in v.WEAPONS_OVERFLOW)]
BEAM_EVENTS = {649950616, 828944125, 1295456650, 4052169717}
ORIGINAL_PCM = {19625795, 249513067, 257574760, 340517659, 371446860, 382251566, 459528178,
                761045213, 767085837, 821218100, 876988183, 891282242, 979576664}
CREATURES = {old.CHARGER: 66, old.BROOD: 77, old.TITAN: 34, old.IMPALER: 22}
COVENANT = {**{key: 135 for key in old.CHAMPIONS}, old.CORRUPTED: 338, old.OBSERVER: 70}


def bounds(numbers) -> list:
    numbers = list(numbers)
    return [min(numbers), max(numbers)] if numbers else []


def limits(rows) -> dict:
    rows = list(rows)
    require(rows, "Empty level group")
    result = dict(wems=len(rows), rmsDb=bounds(r["rmsDb"] for r in rows))
    if all("lufs" in r for r in rows):
        peak = max(r["truePeak"] for r in rows)
        result.update(lufs=bounds(r["lufs"] for r in rows), truePeak=peak,
                      dBTP=round(20. * math.log10(max(1.e-12, peak)), 5))
        if all("truePeak16x" in r for r in rows):
            result.update(truePeak4x=max(r["truePeak4x"] for r in rows),
                          truePeak16x=max(r["truePeak16x"] for r in rows),
                          truePeak32xFft=max(r["truePeak32xFft"] for r in rows))
    return result


def verify_catalog(args) -> tuple[Sources, dict]:
    root = args.out
    manifest = v.load(root / "audio-manifest.json")
    pack = v.load(root / "checks" / CANDIDATE)
    base = v.load(v.CATALOG)
    require(manifest["gameBuild"] == v.GAME and manifest["versions"] == {"empire": v.VERSION}
            and manifest["bases"] == {"empire": v.OLD_VERSION}
            and manifest["roles"] in (ROLES, SHARDED_ROLES)
            and manifest["root"] == "public-patches" and manifest["textureProfiles"] == list(audit.PROFILES)
            and set(manifest["files"]) == {"empire"}, "Unexpected fragment")
    files = manifest["files"]["empire"]
    target = base["pack"]
    target["files"].extend(files)
    target["version"] = v.VERSION
    target["totalSize"] = sum(r["size"] for r in target["files"])
    require(base == pack, "Non-additive candidate")
    offsets = [*range(len(ROLES)), *(off for _, off in v.WEAPONS_OVERFLOW)] if manifest["roles"] == SHARDED_ROLES else list(range(len(ROLES)))
    expected = [stem(args.empire_start+off)+suffix for off in offsets for suffix in port.SUFFIXES]
    folder = root / "public-patches/empire"
    require([r["name"] for r in files] == expected and sorted(p.name for p in folder.iterdir()) ==
            sorted(expected) and args.empire_start >= 1076, "Wrong public triplets")
    require({p for p in (root / "public-patches").rglob("*") if p.is_file()} ==
            {folder / name for name in expected}, "Unexpected public file")
    for selector in audit.enumerate_180_selectors(True):
        require(all(audit.entry_selected(entry, *selector) for entry in files), "Missing audio selection")
    blobs = {r["sha256"] for r in files if r["size"]}
    require(blobs == {p.name for p in (root / "blobs").iterdir()}, "Untracked or missing blobs")
    rows = set()
    for f in files:
        path = folder / f["name"]
        size, h = path.stat().st_size, digest(path)
        require(f == dict(name=path.name, size=size, sha256=h, modes=["empire"],
                          url=v.planned_url(h, size)), f"Fragment mismatch {path}")
        if size:
            require(digest(root / "blobs" / h) == h, f"Blob mismatch {h}")
        if port.MAIN.fullmatch(path.name):
            keys = check_archive(path)
            require(rows.isdisjoint(keys), f"Competing resource in {path}")
            rows.update(keys)
    return Sources.folder(folder), dict(manifestSha256=digest(root / "audio-manifest.json"),
                                        catalogSha256=digest(root / "checks" / CANDIDATE),
                                        bytes=sum(r["size"] for r in files), blobs=sorted(blobs),
                                        resources=len(rows))


def provider(src, overlay: Sources) -> Sources:
    winning = Sources([], src.baseline)
    winning.rows = src.emp.rows | overlay.rows
    return winning


def structure(before: Bank, after: Bank, oid_map: dict[int, int] | None = None) -> str:
    """Prove forward graph equivalence and reverse every typed leaf reference."""
    oid_map = oid_map or {}
    before.check_graph(after, oid_map)
    reverse = {new: old for old, new in oid_map.items()}
    one, two = before.graph, after.graph
    require({k: val for k, val in before.chunks.items() if k not in (b"HIRC", b"DIDX", b"DATA")} ==
            {k: val for k, val in after.chunks.items() if k not in (b"HIRC", b"DIDX", b"DATA")},
            "Unplanned bank metadata edit")
    audit.R.check_media_ranges(after.chunks)
    masked = hashlib.sha256()
    for oid, payload in one["payloads"].items():
        new = oid_map.get(oid, oid)
        other = mapped_payload(two, new, reverse) if reverse else two["payloads"][new]
        if oid in before.sounds:
            payload = payload[4:5] + payload[17:]
            other = other[4:5] + other[17:]
        require(payload == other, f"Changed event, container, routing, state or RTPC on {oid}")
        masked.update(struct.pack("<IBI", oid, one["kinds"][oid], len(payload)))
        masked.update(payload)
    return masked.hexdigest()


def check_link(bank: Bank, oid: int, w: bytes) -> None:
    j = bank.sounds[oid]
    require(j["plugin"] == rebase.wem_plugin_for_payload(w), f"Codec mismatch on {oid}")
    require(len(w) == 8 + struct.unpack_from("<I", w, 4)[0], f"RIFF extent on {oid}")
    if not j["stype"]:
        require(j["mem_size"] == len(w) and bank.key(oid) in bank.media, f"Embedded extent on {oid}")
    elif j["stype"] == 1:
        n = j["mem_size"]
        require(0 < n <= len(w) and bank.media[bank.key(oid)] == w[:n], f"Stale prefetch on {oid}")
    else:
        # Type 2 has no DIDX prefix. Its authored streaming hint is not
        # the WEM extent. The Stingray wrapper owns the full length.
        require(j["stype"] == 2, f"Unexpected stream type on {oid}")


def check_fresh(before: Bank, after: Bank, reg, bid: int,
                fixed: dict[int, Bank] | None = None) -> dict[int, int]:
    """Reconstruct embedded and streaming allocations from the decoded bank."""
    groups = after.embedded_groups()
    fresh = after.media.keys() - before.media.keys()
    caches, prefixes, moved = set(), set(), {}
    require(before.sounds.keys() == after.sounds.keys(), f"Re-keyed CAkSound in {bid:016x}")
    for oid, j in after.sounds.items():
        if not j["stype"]:
            continue
        old = before.sounds[oid]
        require(j["src_id"] == old["src_id"] and before.sid(oid) == after.sid(oid)
                and j["mem_size"] == old["mem_size"], f"Changed stream source or hint {oid}")
        cache = j["cache_id"]
        if cache == old["cache_id"]:
            continue
        require(old["cache_id"] and cache and cache not in reg.ids and cache not in reg.created
                and cache not in caches, f"Invalid fresh stream cache {bid:016x}/{oid}")
        caches.add(cache)
        if j["stype"] == 1:
            require(cache in fresh and after.key(oid) == cache, f"Missing moved prefetch {oid}")
            prefixes.add(cache)
        else:
            require(cache not in after.media, f"Unexpected type-2 DIDX {oid}")
    require(fresh <= groups.keys() | prefixes and fresh.isdisjoint(reg.ids | reg.cache_ids)
            and caches.isdisjoint(groups), f"Unlinked or reused new media in {bid:016x}")
    reg.cache_ids.update(caches)
    reg.created.update(fresh | caches)
    for mid, ids in groups.items():
        for oid in ids:
            j = after.sounds[oid]
            if fixed and oid in fixed:
                anchor = fixed[oid]
                require(after.graph["payloads"][oid] == anchor.graph["payloads"][oid]
                        and mid == before.key(oid) == anchor.key(oid) and after.media[mid] == anchor.wem(oid),
                        f"Protected sound mismatch {bid:016x}/{oid}")
            elif mid in fresh:
                require(j["src_id"] == j["cache_id"] == mid, f"Source/cache alias on {oid}")
                moved[oid] = mid
            else:
                require(mid == before.key(oid) and after.media.get(mid) == before.media.get(mid)
                        and before.graph["payloads"][oid] == after.graph["payloads"][oid],
                        f"In-place modification to shared media on {oid}")
    return moved


def stream_owners(src, overlay, current) -> dict:
    """Catch shared type-2 aliases even when their second bank was not a render source."""
    delta = {sid for sid, kind in overlay.rows if kind == STREAM}
    owners = defaultdict(list)
    for bid in sorted(src.names):
        bank = Bank(current.get(bid))
        for oid, j in bank.sounds.items():
            if j["stype"] and bank.sid(oid) in delta:
                sid = bank.sid(oid)
                check_link(bank, oid, current.get(sid, STREAM))
                owners[sid].append(dict(bank=f"{bid:016x}", name=src.names[bid], sound=oid,
                                        plugin=j["plugin"], type=j["stype"]))
    require(delta == owners.keys(), "Unreferenced stream in delta")
    sfx = Bank(current.get(v.CINEMA_SFX))
    base = Bank(src.emp.get(v.CINEMA_SFX))
    structure(base, sfx)
    require(sfx.media == base.media and sfx.sid(1022151709) in delta,
            "Unplanned non-dialogue cinematic modification")
    changed = {o for o in sfx.sounds if base.graph["payloads"][o] != sfx.graph["payloads"][o]}
    require(changed == {1022151709}, "Wrong shared cinematic sound")
    shared = {f"{sid:016x}": rows for sid, rows in owners.items() if len(rows) > 1}
    return dict(streams=len(owners), bankIdentities=len(src.names), shared=shared,
                soundReferences=sum(map(len, owners.values())))


def loop_test(w: bytes, work: Path) -> dict:
    rate, x = pcm(w)
    points = v.loop_points(w)
    require(points is not None, "Infinite PCM sound lacks smpl")
    first, stop = points
    require(rate == 48000 and 0 < first < stop < len(x) and stop-first >= 1.5*rate,
            "Bad PCM sustain loop boundaries")
    jump = float(np.max(abs(x[first]-x[stop-1])))
    interior = float(np.max(abs(np.diff(x[first:stop], axis=0))))
    release = float(np.max(abs(x[first]-x[stop])))
    require(jump <= 1/32768 and release <= 1/32768 and jump <= interior, "Loop splice")
    loop = x[first:stop]
    # Sliding windows include every possible offset, including the wrap.
    power = np.mean(loop.reshape(len(loop), -1)**2, axis=1)
    floor = 10.*math.log10(max(1.e-24, float(dsp.ndimage.uniform_filter1d(
        power, rate//10, mode="wrap").min())))
    require(floor > -26., f"Sustain dropout during extended hold {floor:.3f} dB")
    cli = vgmstream_cli()
    require(cli, "Set VGMSTREAM_CLI to a local vgmstream-cli binary")
    path = work / f"loop-{uuid.uuid4().hex}.wem"
    try:
        path.write_bytes(w)
        info = subprocess.run([str(cli), "-m", str(path)],
                              check=True, capture_output=True, text=True).stdout
        require(f"loop start: {first} samples" in info and f"loop end: {stop} samples" in info,
                f"Decoder did not recognize loop {first}..{stop}: {info[:450]}")
    finally:
        path.unlink(missing_ok=True)
    return dict(start=first, endExclusive=stop, wrapDelta=jump, releaseDelta=release, maxAdjacentDelta=interior,
                loopSeconds=len(loop)/rate, holdSeconds=6*len(loop)/rate, minimum100msRmsDb=round(floor, 5),
                vgmstreamLoop=True)


def measure_wem(w: bytes, samples: np.ndarray, *, changed: bool = False, full_peak: bool = False) -> dict:
    row = v.metrics(samples)
    lu = dsp.lufs(samples)
    row.update(size=len(w), plugin=rebase.wem_plugin_for_payload(w),
               recording=v.normalized_recording(w), decoded=v.decoded_sha(samples),
               lufs=round(lu, 5) if math.isfinite(lu) else -240.)
    row["truePeak"] = row["truePeak4x"] = float(dsp.peak_envelope(samples, 4).max())
    if row["plugin"] == rebase.PLUGIN_PCM or changed or full_peak:
        row["truePeak16x"] = dsp.true_peak(samples)
        row["truePeak32xFft"] = dsp.fft_true_peak(samples)
        row["rev1ShortPeak"] = float(dsp.short_envelope(samples).max())
        row["truePeak"] = max(row["truePeak4x"], row["truePeak16x"], row["truePeak32xFft"])
    if changed:
        peak = max(row["truePeak"], row["rev1ShortPeak"])
        require(peak <= PEAK, f"True peak exceeded on {sha(w)}: {peak}")
    return row


def measure(src, current: Sources, ids: list[int]) -> dict:
    # An unmodified r70 Vorbis WEM can move to a different bank. Meter these
    # transfers at full resolution as well, independently of the PCM renders.
    copied = set()
    for bid in ids:
        original, candidate = Bank(src.emp.get(bid)), Bank(current.get(bid))
        for oid, j in candidate.sounds.items():
            if j["plugin"] == 0x40001 and not j["stype"] and candidate.wem(oid) != original.wem(oid):
                copied.add(sha(candidate.wem(oid)))
    def items():
        for bid in ids:
            for p in (src.stock, src.emp, src.clo, current):
                yield from v.complete(Bank(p.get(bid)), p)

    cyborg = Bank(src.emp.get(v.CYBORG))
    taunts = (w for w in cyborg.media.values() if sha(w) in v.TAUNTS)
    spoken = v.VoiceIndex({h: v.voice_features(w, x) for h, w, x in
                           v.decoded(taunts, src.checks, src.args.workers)})
    require(spoken.features.keys() == v.TAUNTS, "Missing reference taunt")
    def analyze(item: tuple) -> tuple[str, dict]:
        h, w, samples = item
        # Use the quantized decode, never floating-point values from the renderer.
        row = measure_wem(w, samples, full_peak=h in copied)
        if np.min(abs(spoken.frames - len(samples))) <= max(4800, round(.08*len(samples))):
            hit = spoken.compare(h, v.voice_features(w, samples))
            if hit["match"]:
                row["tauntMatch"] = hit["native"]
        return h, row

    levels = {}
    for h, row in v.parallel(analyze, v.decoded(items(), src.checks, src.args.workers), src.args.workers):
        levels[h] = row
        if len(levels) % 5000 == 0:
            print(f"Read back {len(levels)} unique SFX recordings", flush=True)
    return levels


def shared_media(mid: int, group: dict, owners: dict) -> None:
    require(len(set(group.values())) == 1 and owners.keys() == group.keys()
            and len(set().union(*owners.values())) == 1,
            f"Noncanonical shared media {mid}")


def collisions(src, current, ids: list[int], levels: dict, reg, banks: dict) -> tuple[dict, dict]:
    """Check every winning bank, including native-only banks absent from patch reports."""
    external = {}

    def inspect(provider):
        all_media = defaultdict(dict)
        references = defaultdict(lambda: defaultdict(set))
        cache_refs = {}
        targets = set()
        custom = set()
        for bid in sorted(src.names):
            label = f"{bid:016x}"
            chunks = v.audio.chunks(provider.get(bid))
            for mid, w in v.audio.media(chunks).items():
                all_media[mid][label] = sha(w)
                if mid in reg.external:
                    require(mid not in reg.conflicts and all_media[mid][label] == reg.digests[mid],
                            f"External DIDX changed {label}/{mid}")
                    if provider is current:
                        external[mid] = w
            if provider is current:
                g = rebase.parse_hirc_v154(chunks.get(b"HIRC", bytes(4)))
                for oid, sound in g["sounds_by_oid"].items():
                    for mid in {sound["src_id"], sound["cache_id"]} & reg.created:
                        if mid in reg.cache_ids:
                            require(sound["stype"] in (1, 2) and mid == sound["cache_id"]
                                    and mid != sound["src_id"] and mid not in cache_refs,
                                    f"Reused stream cache {mid}")
                            cache_refs[mid] = (label, sound["stype"])
                        else:
                            require(not sound["stype"], f"Stream uses fresh embedded ID {mid}")
                            references[mid][label].add((oid, g["payloads"][oid]))
            if bid not in ids:
                continue
            bank, stock = Bank(provider.get(bid)), Bank(src.stock.get(bid))
            targets.update(bank.media)
            for mid, owners in bank.embedded_groups().items():
                if any(not audit.same_embedded_recording(bank.media[mid], stock.wem(
                        banks[label]["sounds"][o]["previousOid"] if provider is current else o, src.stock))
                       for o in owners):
                    custom.add(mid)
        shared = 0
        if provider is current:
            require(references.keys() == reg.created - reg.cache_ids and cache_refs.keys() == reg.cache_ids,
                    "Missing fresh media or stream cache reference")
            for mid, (owner, stype) in cache_refs.items():
                require(all_media[mid].keys() == ({owner} if stype == 1 else set()),
                        f"Wrong stream cache ownership {mid}")
            for mid, owners in references.items():
                require(all_media[mid].keys() == owners.keys(), f"Unowned fresh media {mid}")
                if len(owners) > 1:
                    shared_media(mid, all_media[mid], owners)
                    shared += 1
        different, mixed, competing = {}, {}, {}
        for mid in sorted(targets):
            group = all_media[mid]
            if len(set(group.values())) < 2:
                continue
            different[mid] = group
            if mid in custom:
                competing[mid] = group
            states = {levels[h]["silent"] for h in group.values() if h in levels}
            if states == {True, False}:
                mixed[mid] = group
        return dict(differentEmbeddedMedia=different, customConflicts=competing, mixedSilence=mixed,
                    distinctMedia=len(targets), customMedia=len(custom), sharedFreshMedia=shared,
                    streamCaches=len(cache_refs),
                    prefetchCaches=sum(t == 1 for _, t in cache_refs.values())), all_media

    (original, prior), (final, active) = inspect(src.emp), inspect(current)
    require(external.keys() == reg.external and all(prior[m] == active[m] for m in reg.external),
            "Changed external media ownership")
    for mid, owners in active.items():
        if len(set(owners.values())) > 1:
            require(owners.items() <= prior[mid].items(), f"New or changed DIDX conflict {mid}")
    print(f"Effective media hazards: {len(original['customConflicts'])} -> "
          f"{len(final['customConflicts'])} custom, {len(original['mixedSilence'])} -> "
          f"{len(final['mixedSilence'])} mixed", flush=True)
    require(not final["differentEmbeddedMedia"] and not final["customConflicts"] and not final["mixedSilence"],
            f"Remaining media hazard {list(final['differentEmbeddedMedia'])[:6]}, "
            f"{list(final['mixedSilence'])[:6]}")
    return dict(r70=original, r71=final), external


def concentration(slots: dict, levels: dict) -> dict:
    """Report raw, recording and 48 kHz PCM reuse by actual HIRC slots."""
    result = {}
    for key in ("sha256", "recording", "decoded"):
        groups = defaultdict(list)
        for oid, h in slots.items():
            group = h if key == "sha256" else levels[h][key] or levels[h]["decoded"]
            groups[group].append(oid)
        top = max(map(len, groups.values()), default=0)
        repeated = max((len(g) for g in groups.values() if len(g) > 1), default=0)
        result[key] = dict(unique=len(groups), maxCount=top, slots=len(slots),
                           maxRepeatedCount=repeated,
                           maxRepeatedShare=round(repeated / max(1, len(slots)), 8),
                           overTwoPercent={h: sorted(g) for h, g in groups.items()
                                           if len(g) > 1 and 50*len(g) > len(slots)})
    return result


def bot_diversity(bank: Bank, slots: dict, levels: dict) -> dict:
    checked, sizes = Counter(), {}
    for kind, parent, pool in v.bot_pools(bank):
        checked[kind] += 1
        duplicates = v.bot_duplicates(pool, slots, levels)
        require(not duplicates, f"Duplicate Automaton recordings in {parent}: {sorted(duplicates)}")
        if parent in (36940572, 867469420):
            sizes[parent] = len(pool)
    return dict(random=checked[5], switches=checked[6], events=checked[4],
                duplicateSiblings=0, duplicateEventVoices=0, uniqueByPool=sizes)


def bot_details(bid, original, candidate, bank, levels, roles) -> dict:
    before, after = concentration(original, levels), concentration(candidate, levels)
    pools = bot_diversity(bank, candidate, levels)
    if bid == v.CYBORG:
        require(pools["uniqueByPool"] == {36940572: 12, 867469420: 55}, "Cyborg elite pool coverage")
    require(not v.TAUNTS.intersection(candidate.values()) and
            not any("tauntMatch" in levels[h] for h in candidate.values()),
            f"Repeated taunt remains {bid:016x}")
    for basis, result in after.items():
        require(not result["overTwoPercent"], f"High {basis} reuse in {bid:016x}")
    # The interceptor flamethrower has fewer than 50 slots and no dialogue.
    if len(candidate) < 50:
        require(all(bank.bus(oid) not in old.VO_BUSES for oid in candidate) and
                len(set(candidate.values())) == len(candidate), "Short bank has VO or repetition")
    clicks = [levels[candidate[o]] for o in candidate if roles[o] == "comm"]
    similar = 0
    if clicks:
        env, spec = map(np.stack, zip(*(dsp.speech_print(pcm(bank.wem(o))[1])
                                       for o in candidate if roles[o] == "comm")))
        pairs = ((env @ env.T) > .8) & ((spec @ spec.T) > .7)
        similar = int(pairs.sum(axis=1).max())
        require(similar*50 <= len(candidate), "Too many similar nonverbal cues")
    for row in clicks:
        require(-18 <= 20*math.log10(row["truePeak"]) <= -14, "Droid comm level")
    return dict(r70=before, r71=after, pools=pools,
                removedTauntSlots=sum(h in v.TAUNTS for h in original.values()),
                maxSimilarComms=similar, survivingTauntMatches=0,
                replacementComms=len(clicks), machineVariations=sum(x == "machine" for x in roles.values()),
                commPeakDb=bounds(round(20*math.log10(r["truePeak"]), 5) for r in clicks))


def event_rows(bank: Bank, stock: Bank, hashes: dict, levels: dict, *, detailed=False,
               oid_map: dict[int, int] | None = None) -> dict:
    result = {}
    for event, actions in bank.graph["events"].items():
        paths, opaque = audit.event_routes(bank.graph, event)
        endpoints = sorted(paths)
        require(set(endpoints) <= hashes.keys(), f"Unlinked event {event}")
        if opaque or not endpoints:
            native_paths, native_opaque = mapped_routes(stock.graph, event, oid_map or {})
            require(opaque == native_opaque and paths == native_paths, f"Introduced opaque Play {event}")
        rows = [levels[hashes[o]] for o in endpoints]
        silent = [o for o in endpoints if levels[hashes[o]]["silent"]]
        require(not silent, f"Silent event branch {event}/{silent[:4]}")
        rec = dict(actions=actions, sounds=endpoints, silent=silent,
                   kind="media" if rows else "nativeOpaquePlay" if opaque else "control",
                   inheritedOpaqueActions=sorted(opaque),
                   rmsDb=bounds(r["rmsDb"] for r in rows),
                   truePeak=max((r["truePeak"] for r in rows), default=None))
        if detailed:
            rec["routes"] = {o: sorted(chains) for o, chains in paths.items()}
            rec["actionPayloads"] = {a: bank.graph["payloads"][a].hex() for a in actions}
        result[event] = rec
    return result


def mastered(w: bytes, row: dict, *, rms: bool = True) -> None:
    channels = row["channels"]
    require(row["plugin"] == rebase.PLUGIN_PCM and row["truePeak"] <= PEAK
            and (not rms or row["rmsDb"] > -22) and not row["silent"], "Unmastered recording")
    require(struct.unpack_from("<I", w, 24)[0] == 48000 and
            struct.unpack_from("<I", w, 40)[0] == {1: 0x4101, 2: 0x3102}[channels],
            "Bad channel configuration")


def rtpc_table(data: bytes, offset: int) -> tuple[list, int]:
    """v154 RTPC block, restricted to the LAS-98's one-byte parameter IDs."""
    count = struct.unpack_from("<H", data, offset)[0]
    require(count <= 32, "Unexpected RTPC count")
    offset += 2
    curves = []
    for _ in range(count):
        rid, kind, acc, param, cid, scale, n = struct.unpack_from("<IBBBIBH", data, offset)
        require(rid and cid and kind <= 4 and 0 < acc <= 6 and param < 128 and scale <= 4 and
                0 < n <= 64, "Unexpected RTPC header")
        offset += 14
        points = [struct.unpack_from("<ffI", data, offset+12*i) for i in range(n)]
        require(all(math.isfinite(x) and math.isfinite(y) and mode <= 9 for x, y, mode in points),
                "Malformed RTPC point")
        offset += 12*n
        curves.append(dict(id=rid, type=kind, accumulate=acc, parameter=param, curve=cid,
                           scale=scale, points=points))
    return curves, offset


def rtpc_tail(data: bytes, end: int) -> list:
    # Effects, positioning, aux and State chunks vary in length. The final
    # table must terminate exactly at the type-specific boundary. Reject
    # ambiguous, partial and unsupported tables instead of guessing a length.
    found = []
    for at in range(13, end-1):
        if not data[at] or data[at+1]:
            continue
        try:
            rows, stop = rtpc_table(data, at)
        except (ValueError, struct.error):
            continue
        if stop == end:
            found.append(rows)
    require(len(found) == 1 or not found and data[end-2:end] == bytes(2), "Ambiguous RTPC boundary")
    return found[0] if found else []


def laser_parameters(bank: Bank, oid: int) -> dict:
    graph = bank.graph
    kind, data = graph["kinds"][oid], graph["payloads"][oid]
    if kind == 2:
        return dict(rtpcs=rtpc_tail(data, len(data)))
    if kind == 5:
        pool = old.ranseq(bank, oid)
        # Loop modifiers, transition parameters and playlist fields precede
        # paired 4-byte child IDs and 8-byte weighted playlist rows.
        return dict(pool=pool, rtpcs=rtpc_tail(data, len(data)-30-12*pool["members"]))
    known = set(graph["children_of"].get(oid, []))
    choices = []
    for at in range(15, len(data)-4):
        n = struct.unpack_from("<I", data, at)[0]
        if not n or not len(known) <= n <= len(known)+2 or at+4+4*n > len(data):
            continue
        children = struct.unpack_from(f"<{n}I", data, at+4)
        # The Play tree intentionally omits motion plug-ins with no WEM.
        if (known <= set(children) and len(set(children)) == n and
                all(graph["sounds_by_oid"].get(o, {}).get("plugin") == 0x830402
                    for o in set(children)-known)):
            choices.append((at, children))
    require(len(choices) == 1, f"Ambiguous child array {oid}")
    at, children = choices[0]
    offset = at+4+4*len(children)
    result = dict(declaredChildren=children)
    if kind == 6:
        at -= 10
        group_type, group, default, flags = struct.unpack_from("<BIIB", data, at)
        switches = {}
        n = struct.unpack_from("<I", data, offset)[0]
        offset += 4
        for _ in range(n):
            key, count = struct.unpack_from("<II", data, offset)
            offset += 8
            switches[key] = struct.unpack_from(f"<{count}I", data, offset)
            offset += 4*count
        num = struct.unpack_from("<I", data, offset)[0]
        require(num == len(children) and default in switches and
                set().union(*switches.values()) == set(children), "Incomplete switch")
        offset += 4 + 13*num
        result.update(switchType=group_type, group=group, default=default, flags=flags, switches=switches)
    elif kind == 9:
        n = struct.unpack_from("<I", data, offset)[0]
        offset += 4
        layers = []
        for _ in range(n):
            layer_id = struct.unpack_from("<I", data, offset)[0]
            params, offset = rtpc_table(data, offset+4)
            rid, source_type, count = struct.unpack_from("<IBI", data, offset)
            offset += 9
            fades = {}
            for _ in range(count):
                target, points = struct.unpack_from("<II", data, offset)
                offset += 8
                require(target in children and points <= 64, "Invalid layer association")
                fades[target] = [struct.unpack_from("<ffI", data, offset+12*i) for i in range(points)]
                offset += points*12
            layers.append(dict(id=layer_id, rtpcs=params, source=rid, type=source_type, fades=fades))
        result.update(layers=layers, continuous=data[offset])
        offset += 1
    require(offset == len(data), f"Unconsumed container data on {oid}")
    return dict(**result, rtpcs=rtpc_tail(data, at))


def laser_details(base, bank, levels, roles, oid_map, loops) -> dict:
    reverse = {new: old for old, new in oid_map.items()}
    require(len(bank.graph["events"]) == 36 and len(bank.sounds) == 276 and len(base.media) == 239
            and bank.media.keys() == bank.embedded_groups().keys(),
            "LAS-98 coverage")
    old_pcm = {o for o, j in base.sounds.items() if j["plugin"] == rebase.PLUGIN_PCM}
    mapped = {oid_map.get(o, o) for o in ORIGINAL_PCM}
    require(old_pcm == ORIGINAL_PCM and set().union(*(bank.events[o] for o in mapped)) == BEAM_EVENTS,
            "Original laser route changed")
    for owners in base.embedded_groups().values():
        require(len({sha(bank.wem(oid_map.get(o, o))) for o in owners}) == 1, "Laser alias audio drift")
    nodes, configs = {}, Counter()
    for oid, kind in bank.graph["kinds"].items():
        if kind in (5, 6, 7, 9) or oid in bank.sounds:
            previous = reverse.get(oid, oid)
            props = bank.properties(oid)
            nodes[oid] = dict(kind=kind, parent=bank.graph["parent_of"].get(oid),
                              properties=props, children=sorted(bank.graph["children_of"].get(oid, [])),
                              **laser_parameters(bank, oid),
                              parametersSha256=sha(bank.graph["payloads"][oid][18 if kind == 2 else 0:]))
            require(props == base.properties(previous), f"Changed NodeBaseParams on {oid}")
            if kind != 2:
                continue
            w = bank.wem(oid)
            channels = struct.unpack_from("<H", w, 22)[0]
            require(channels == struct.unpack_from("<H", base.wem(previous), 22)[0], "Laser channel drift")
            configs[f"{struct.unpack_from('<I', w, 40)[0]:04x}"] += 1
            require((props.get(74) == 0) == bool(v.loop_points(w)), f"Loop metadata on {oid}")
            if props.get(74) == 0:
                require(loops[oid]["role"] == roles[oid] and loops[oid]["loopSeconds"] >= 2,
                        "LAS-98 sustain coverage")
    require(len(loops) == 12 and {row["role"] for row in loops.values()} ==
            {"beam", "warning", "charge", "drive", "heat"}, "Sustain coverage")
    curves = [(oid, r) for oid, n in nodes.items() for r in n["rtpcs"]]
    heat = [(oid, r) for oid, r in curves if r["id"] == 3218930162]
    require(len(curves) == 235 and len(heat) == 6 and
            any(oid == 290401210 and r["parameter"] == 1 and r["points"][-1][:2] == (1., 600.)
                for oid, r in heat), "Unexpected beam or heat control")
    return dict(**limits(levels[sha(w)] for w in bank.media.values()), originalPcm=sorted(old_pcm),
                mappedPcm=sorted(mapped), authoredWems=len(base.media),
                rtpcCurves=len(curves), heatController=3218930162, heatCurves=heat,
                originalEvents=sorted(BEAM_EVENTS), speakerConfigsBySound=dict(configs),
                objectCounts=dict(Counter(bank.graph["kinds"].values())), nodes=nodes, loops=loops)


def klaxon_test(w: bytes) -> list:
    """Confirm that the alternating tones survive mastering above the debris."""
    rate, x = pcm(w)
    if x.ndim == 2:
        x = x.mean(axis=1)
    proof = []
    for start, hz in ((.13, 670), (.49, 470), (.90, 670), (1.24, 470)):
        part = x[round(start*rate):round((start+.17)*rate)]
        spectrum = np.abs(np.fft.rfft(part * np.hanning(len(part))))
        freq = np.fft.rfftfreq(len(part), 1/rate)
        band = np.flatnonzero(abs(freq-hz) <= 25)
        best = int(band[np.argmax(spectrum[band])])
        reference = np.median(spectrum[(freq >= 400) & (freq <= 850)])
        presence = float(spectrum[best] / max(reference, 1.e-8))
        require(presence > 4., "Masked damage warning")
        proof.append(dict(hz=round(float(freq[best]), 2), bandRatio=round(presence, 2)))
    return proof


def missile_gain(old_level: float, new: dict) -> float:
    require(new["lufs"] >= old_level and new["truePeak"] <= PEAK,
            f"Missile loudness or true peak regression {old_level} -> {new['lufs']}")
    return round(new["lufs"] - old_level, 5)


def walker_details(banks: dict, levels: dict) -> dict:
    tracks, all_roles, gain = defaultdict(list), defaultdict(list), defaultdict(list)
    total, calibrated, events = 0, 0, 0
    for bid in sorted(v.WALKERS):
        row = banks[f"{bid:016x}"]
        events += len(row["events"])
        for s in row["sounds"].values():
            total += 1
            role = s["role"]
            new = levels[s["sha256"]]
            all_roles[role].append(new)
            if role in v.CALIBRATED.values() or role == "barrel":
                old_level = levels[s["empireR70"]]["lufs"]
                delta = round(new["lufs"]-old_level, 5)
                require(5. <= delta <= 6., f"Walker gain {role}: {delta}")
                if role != "barrel":
                    calibrated += 1
                s["loudnessGainLU"] = delta
                gain[role].append(delta)
            if role == "missile":
                old_level = levels[s["empireR70"]]["lufs"]
                delta = missile_gain(old_level, new)
                s["loudnessGainLU"] = delta
                gain[role].append(delta)
            # Splitting a shared DIDX row must preserve the sound of every
            # authored track, including aliases under different parents.
            key = bid, s["previousMedia"]
            require(tracks.setdefault(key, new) == new, "Walker alias audio drift")
    slots = [s for bid in v.WALKERS for s in banks[f"{bid:016x}"]["sounds"].values()]
    require(Counter(s["parent"] for s in slots if s["role"] == "missile") ==
            {268902746: 6, 641200248: 4, 792311051: 6, 848851973: 6}
            and Counter(s["parent"] for s in slots if s["role"] == "shared-frv") ==
            {289823011: 8, 387881568: 18}, "Missile/FRV inventory")
    require((total, calibrated, events, len(tracks)) == (1568, 148, 80, 1195), "Walker inventory")
    require(all_roles.keys() >= {"stride", "hydraulics", "servo", "missile", "boot", "traverse",
                                 "engine", "critical", "collapse", "flak", "barrel", "near", "far"},
            "Walker coverage")
    targets = {"near": (-8., -6.8), "barrel": (-8., -6.8), "stride": (-8.5, -7.2),
               "hydraulics": (-8.5, -7.2), "servo": (-8.5, -7.2), **{role: (-9.5, -8.) for role in
                                              ("burst", "far", "cycling", "echo")}}
    for role, (low, high) in targets.items():
        require(all(low <= r["lufs"] <= high for r in all_roles[role]), f"Walker level on {role}")
    return dict(**limits(r for r in tracks.values() if r["plugin"] == rebase.PLUGIN_PCM),
                authoredWems=len(tracks), sounds=total, masteredSlots=total-len(all_roles["shared-frv"]),
                sharedFrvSlots=len(all_roles["shared-frv"]), events=events, calibratedR70=calibrated,
                roles={role: dict(slots=len(rows), rmsDb=bounds(r["rmsDb"] for r in rows),
                                  lufs=bounds(r["lufs"] for r in rows),
                                  gainLU=bounds(gain[role])) for role, rows in all_roles.items()})


def signature_protection(name: str, before: dict, after: dict, levels: dict,
                         loop_repairs: set[int] | None = None, *, custom: set[int] | None = None) -> int:
    if not name.startswith(("stratagems_eagle", "stratagems_orbital")):
        return 0
    audible = [o for o, h in before.items() if (custom is None or o in custom)
               and not levels[h]["silent"] and o not in (loop_repairs or set())]
    require(all(before[o] == after[o] for o in audible), f"Changed active TIE or orbital cue {name}")
    return len(audible)


def audit_bank(src, current, reg, bid: int, levels: dict, ledger: dict, anchors: dict) -> dict:
    name = src.names[bid]
    label = f"{bid:016x}"
    stock, base, donor, bank = (Bank(p.get(bid)) for p in (src.stock, src.emp, src.clo, current))
    require(base.sounds.keys() == stock.sounds.keys() == donor.sounds.keys(),
            f"Unreconciled bank hierarchy {name}")
    require(not bid == v.FRV or base.raw == bank.raw, "FRV modified")
    # No leaf renames or edits to ancestor lists, even on otherwise private paths.
    graph_hash = structure(base, bank)
    fixed = {o: anchor for key, anchor in anchors.items() if bid != key
             for o in anchor.sounds.keys() & bank.sounds.keys()}
    moved = check_fresh(base, bank, reg, bid, fixed)
    record = ledger.get(label, {})
    require(not record.get("oidMap"), f"Unexpected leaf mapping on {name}")
    if label in ledger:
        require(ledger[label]["input"] == sha(base.raw) and ledger[label]["output"] == sha(bank.raw),
                f"Stale edit record {name}")
    else:
        require(base.raw == bank.raw, f"Undocumented bank edit {name}")
    roles = {o: record.get("roles", {}).get(str(o), "inherited")
             if not j["stype"] else "stream" for o, j in base.sounds.items()}
    for key, anchor in anchors.items():
        if bid != key:
            for oid in anchor.sounds.keys() & bank.sounds.keys():
                require(not record or roles[oid] == v.FIXED[key], f"Incorrect protected role {name}/{oid}")
                roles[oid] = v.FIXED[key]
    inherited, active, rows = {}, {}, {}
    original_custom = set()
    loops, loop_repairs = {}, set()
    ancestors = [o for o, kind in bank.graph["kinds"].items()
                 if kind in (5, 6, 7, 9) and bank.properties(o).get(0x4A) == 0]
    require(not ancestors or bid == v.FRV, f"Unexpected inherited loop count on {name}/{ancestors}")
    extra = Counter()
    for oid, j in bank.sounds.items():
        previous = oid
        w = bank.wem(oid, current)
        check_link(bank, oid, w)
        raw, original, clone = (b.wem(previous, p) for b, p in
                                ((stock, src.stock), (base, src.emp), (donor, src.clo)))
        nv, r70, r52, target = map(sha, (raw, original, clone, w))
        inherited[oid], active[oid] = r70, target
        row = levels[target]
        custom = not audit.same_embedded_recording(w, raw)
        if not audit.same_embedded_recording(original, raw):
            original_custom.add(oid)
        require(not row["silent"], f"Silent sound {name}/{oid}")
        if levels[r70]["silent"]:
            extra["silentSlotsHealed"] += 1
        if target != r70:
            extra["changedSlots"] += 1
            if not j["stype"] and oid not in fixed:
                require(oid in moved, f"Media changed without isolation {name}/{oid}")
            if j["plugin"] == rebase.PLUGIN_PCM:
                require("truePeak32xFft" in row and max(row["truePeak"], row["rev1ShortPeak"]) <= PEAK,
                        f"Post-quantization peak on {name}/{oid}: {row['truePeak']}")
                mastered(w, row, rms=bid == v.LAS or bid in v.WALKERS)
            else:
                # Verify the original, unprocessed Vorbis winner by OID and hash
                # after all banks are available, including the protected owners.
                require(j["plugin"] == 0x40001 and not j["stype"], f"New compressed render {name}/{oid}")
                extra["copiedVorbisSlots"] += 1
        if bid != v.FRV and bank.properties(oid).get(0x4A) == 0 and j["plugin"] == rebase.PLUGIN_PCM:
            require(row["truePeak"] <= PEAK, f"Sustain true peak on {name}/{oid}")
            loops[oid] = dict(role=roles[oid], previousOid=previous, events=sorted(bank.events[oid]),
                              sha256=target, truePeak=row["truePeak"], **loop_test(w, src.checks))
            if (name.startswith(("stratagems_eagle", "stratagems_orbital")) and target != r70
                    and base.sounds[previous]["plugin"] == rebase.PLUGIN_PCM
                    and base.properties(previous).get(0x4A) == 0 and v.loop_points(original) is None):
                x = pcm(original)[1]
                require(w == dsp.sustain(x, max(-16.2, dsp.lufs(x))), "Unrelated signature edit")
                loop_repairs.add(oid)
        if bid in v.WALKERS and oid in fixed:
            require(fixed[oid] is anchors[v.FRV] and roles[oid] == "shared-frv"
                    and bank.graph["parent_of"][oid] in (289823011, 387881568)
                    and j["plugin"] == 0x40001, f"Non-FRV walker exclusion {oid}")
        elif bid == v.LAS or bid in v.WALKERS:
            require(custom and target != r70 and oid in moved and j["plugin"] == rebase.PLUGIN_PCM,
                    f"Unconverted signature sound {name}/{oid}")
            if bid in v.WALKERS:
                require(roles[oid] == v.walker_role(bid, base, oid), f"Wrong walker role {oid}")
        if v.is_weapon(name) and not custom and oid not in fixed:
            require(audit.same_embedded_recording(clone, raw) or levels[r52]["silent"],
                    f"Unported Clones cue {name}/{oid}")
        if custom:
            extra["custom"] += 1
        oldsound = base.sounds[previous]
        rows[oid] = dict(role=roles[oid], parent=bank.graph["parent_of"].get(oid), bus=bank.bus(oid),
                         previousOid=previous, previousMedia=base.key(previous),
                         source=j["src_id"], cache=j["cache_id"], plugin=j["plugin"], type=j["stype"],
                         memory=j["mem_size"], fresh=oid in moved, custom=custom,
                         stream=f"{bank.sid(oid):016x}" if j["stype"] else None,
                         previousSource=oldsound["src_id"], previousCache=oldsound["cache_id"],
                         previousPlugin=oldsound["plugin"], previousMemory=oldsound["mem_size"],
                         rmsDb=row["rmsDb"], sha256=target, native=nv, empireR70=r70, clonesR52=r52)
        if bid in v.WALKERS and roles[oid] == "critical":
            rows[oid]["warningTones"] = klaxon_test(w)
    prefetch = {bank.key(o) for o, j in bank.sounds.items() if j["stype"] == 1}
    didx = {m: sha(w) for m, w in bank.media.items() if m not in prefetch and w[:4] != b"PLUG"}
    silent = [m for m, h in didx.items() if levels[h]["silent"]]
    require(not silent, f"Collateral mute {name}/{silent[:4]}")
    events = event_rows(bank, stock, active, levels, detailed=(bid == v.LAS or bid in v.WALKERS))
    protected = signature_protection(name, inherited, active, levels, loop_repairs, custom=original_custom)
    result = dict(name=name, native=sha(stock.raw), empireR70=sha(base.raw), clonesR52=sha(donor.raw),
                  sha256=sha(bank.raw), hierarchySha256=graph_hash, sounds=rows, events=events,
                  didx=didx, prefetch=sorted(prefetch), relocatedSlots=len(moved), oidMap={},
                  copiedVorbisSlots=extra["copiedVorbisSlots"],
                  sustainLoops=loops, protectedLoopRepairs=sorted(loop_repairs),
                  uniqueWems=len(set(active.values())), protectedSlots=protected,
                  silentSlotsHealed=extra["silentSlotsHealed"], changedSlots=extra["changedSlots"],
                  customSlots=extra["custom"], eventKinds=dict(Counter(x["kind"] for x in events.values())))
    if bid == v.LAS:
        result["laser"] = laser_details(base, bank, levels, roles, {}, loops)
    if bid in (v.LAS, 0xAAE2D70CFD27DBC8):
        result["beamLayer"] = bank.graph["payloads"][342299124].hex()
    if v.is_bot(name):
        result["repetition"] = bot_details(bid, inherited, active, bank, levels, roles)
    return result


def timeline(x: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Full 20 ms frames, anchored at sample zero including lead-in and tail."""
    mono = x if x.ndim == 1 else x.mean(axis=1)
    width = 960
    blocks = mono[:len(mono)//width*width].reshape(-1, width)
    require(len(blocks) >= 2, "Short anchored dialogue")
    band_power = []
    for start in range(0, len(blocks), 256):
        freq = np.fft.rfft(blocks[start:start+256] * np.hanning(width))[:, 6:66]
        band_power.append((abs(freq)**2).reshape(-1, 10, 6).sum(axis=2))
    energy = np.concatenate(band_power)
    total = energy.sum(axis=1)
    floor = max(float(total.max()) * 1.e-6, 1.e-15)
    level = np.log(total + floor)
    shape = np.log(energy + .1*floor)
    shape -= shape.mean(axis=1, keepdims=True)
    return level, shape


def aligned(reference: tuple, x: np.ndarray) -> dict:
    def correlate(a, b):
        n = min(len(a), len(b))
        a, b = a[:n], b[:n]
        a = (a-a.mean(axis=0)).ravel()
        b = (b-b.mean(axis=0)).ravel()
        return float((a @ b)/max(1.e-9, np.linalg.norm(a)*np.linalg.norm(b)))

    env, spec = timeline(x)
    e = correlate(reference[0], env)
    s = correlate(reference[1], spec)
    return dict(envelope=round(e, 6), spectrum=round(s, 6), match=e > .86 and s > .72)


def command_controls(src, current, result: dict) -> dict:
    """Check the original time base even where filtering changes active-speech trims."""
    from scipy import signal

    command = {sid for sid, kind in src.local.rows if kind == STREAM}
    close = {int(k[1:], 16) for bank in result["empire"].values() for k, r in bank.items()
             if k.startswith("s") and abs(r.get("routeFrameDelta", 10**9)) <= 960}
    bandpass = signal.butter(3, (300, 3400), btype="bandpass", fs=48000, output="sos")
    routes = {}
    for batch in v.batches((sid, src.stock.get(sid, STREAM)) for sid in sorted(command | close)):
        stock = dict(batch)
        for sid, x in v.decode_many(stock, src.checks).items():
            ref = timeline(x)
            w = current.get(sid, STREAM)
            y = v.decode_many({sid: w}, src.checks)[sid]
            row = dict(native=sha(stock[sid]), frames=len(x), public=aligned(ref, y))
            if sid in command:
                # Both altered positives are generated in memory using native audio only.
                filtered = signal.sosfilt(bandpass, x)
                scale = max(1.e-6, float(np.quantile(abs(filtered), .997)))
                radio = .74 * np.tanh(filtered * (1.52/scale))
                row.update(local=aligned(ref, pcm(src.local.get(sid, STREAM))[1]),
                           reencoded=aligned(ref, pcm(dsp.encode(.77*x))[1]),
                           radio=aligned(ref, pcm(dsp.encode(radio))[1]))
            routes[f"{sid:016x}"] = row
    stats = dict(commands=len(command), otherCloseRoutes=len(close - command),
                 publicMatches=sum(r["public"]["match"] for r in routes.values()),
                 localMatches=sum(r["local"]["match"] for r in routes.values() if "local" in r),
                 detectedPCM=sum(r["reencoded"]["match"] for r in routes.values() if "reencoded" in r),
                 detectedRadio=sum(r["radio"]["match"] for r in routes.values() if "radio" in r))
    v.save(src.checks / "command-controls.json",
           dict(**stats, sampleRate=48000, pcmGain=.77, radioPassHz=[300, 3400], routes=routes), compact=True)
    require(not stats["publicMatches"] and not stats["localMatches"], "Native timeline in VO")
    require(stats["detectedPCM"] == stats["detectedRadio"] == len(command) == 970,
            "Undetected re-encoded or filtered command")
    return stats


def local_provenance(src, current, local_rows: dict) -> dict:
    """Test the 151 DSP fallbacks against both possible source recordings."""
    rows = {}
    for sid, kind in sorted(src.local.rows):
        local = src.local.get(sid, kind)
        public = src.emp.get(sid, kind)
        require(public == current.get(sid, kind), f"Changed private overlay target {sid:016x}")
        a, b = pcm(local), pcm(public)
        require(a[0] == b[0] == 48000, "Private comparison rate")
        env, spec = dsp.speech_print(a[1])
        ref_env, ref_spec = dsp.speech_print(b[1])
        e, s = float(env @ ref_env), float(spec @ ref_spec)
        ref = local_rows[f"s{sid:016x}"]
        delta = len(a[1]) - len(b[1])
        require(not delta and ref["routeFrameDelta"] != 0 and not ref["match"],
                f"Unverified command stream {sid:016x}")
        rows[f"{sid:016x}"] = dict(local=sha(local), empireR70=sha(public), delta=delta,
                                   envelope=round(e, 6), spectrum=round(s, 6),
                                   publicDspMatch=e > .82 and s > .72,
                                   nativeDelta=ref["routeFrameDelta"], nativeMatch=ref["match"],
                                   nativeEnvelope=ref["routeEnvelope"], nativeSpectrum=ref["routeSpectrum"])
    count = sum(r["publicDspMatch"] for r in rows.values())
    require(count == 151 and len(rows) - count == 819, "Local source split changed")
    proof = dict(publicDspMatches=count, otherUnchanged=len(rows)-count, nativeMatches=0,
                 nativeEqualDurations=0, publicEqualDurations=len(rows))
    v.save(src.checks / "local-correlation.json", dict(**proof, streams=rows), compact=True)
    return proof


def voice_proof(src, overlay, current, reg) -> tuple[dict, v.VoiceIndex, dict]:
    index, result = v.inspect_voices(src, {"empire": current, "local": src.local})
    v.save(src.checks / "voice-output.json", result, compact=True)
    local = v.check_local(src, current, result)
    local["provenance"] = local_provenance(src, current, result["local"]["local"])
    controls = command_controls(src, current, result)
    prior = v.load(src.checks / "voice-input.json")
    require(prior["local"] == result["local"], "Local read-only control changed")
    casting = v.load(src.checks / "casting.json")
    records = v.public_library(src.args.corpus)
    require(casting["catalogSha256"] == v.VO_LIB_SHA, "Wrong recording attestation")
    cast = v.Casting(src.args.corpus, records, index)
    def unique_pcm():
        seen = set()
        for _, _, w in v.voice_media(current, src.ids(v.is_voice)):
            h = sha(w)
            if h not in seen and rebase.wem_plugin_for_payload(w) == rebase.PLUGIN_PCM:
                seen.add(h)
                yield h, w

    def read_pcm(item: tuple) -> tuple:
        h, w = item
        return h, measure_wem(w, pcm(w)[1])

    public_pcm = {}
    for h, row in v.parallel(read_pcm, unique_pcm(), src.args.workers):
        public_pcm[h] = row
        if len(public_pcm) % 1000 == 0:
            print(f"Measured {len(public_pcm)} public VO PCM decodes", flush=True)
    take_ids = sorted({t["take"] for changes in casting["changes"].values() for r in changes.values()
                       for t in r.get("cast", [])})
    require(set(take_ids) <= records.keys(), "Invalid source take")
    rendered = dict(zip(take_ids, v.parallel(cast.render, take_ids, src.args.workers), strict=True))
    private = {r["sha256"] for r in result["local"]["local"].values()}
    # Include nonverbal SFX banks, orphaned rows and stream-only patches in the private check.
    for rid, kind in overlay.rows:
        raw = overlay.get(rid, kind)
        parts = [raw] if kind == STREAM else v.audio.media(v.audio.chunks(raw)).values()
        require(not any(sha(w) in private for w in parts), f"Private recording in {rid:016x}")
    counts, used, assets, summary = Counter(), Counter(), {}, {}
    cache_moves = {}
    for bid in src.ids(v.is_voice):
        label = f"{bid:016x}"
        name = src.names[bid]
        base, bank = Bank(src.emp.get(bid)), Bank(current.get(bid))
        structure(base, bank)
        check_fresh(base, bank, reg, bid)
        before, after = prior["empire"].get(label, {}), result["empire"].get(label, {})
        changes = casting["changes"].get(label, {})
        require(changes.keys() == {key for key, r in before.items() if r["match"]},
                f"Missing voice cures {name}")
        require(not any(r["match"] for r in after.values()), f"Retained native voice {name}")
        require(all(r["recording"] and r["decoded"] for r in after.values()), f"Missing print {name}")
        emitted, retired = set(), set()
        for oid, j in bank.sounds.items():
            w = bank.wem(oid, current)
            check_link(bank, oid, w)
            if j["stype"]:
                require(bank.sid(oid) == base.sid(oid), f"Voice stream ID changed {name}/{oid}")
                if j["cache_id"] != base.sounds[oid]["cache_id"]:
                    cache_moves.setdefault(label, {})[str(oid)] = j["cache_id"]
                    counts["isolatedStreamCaches"] += 1
                    if j["stype"] == 1:
                        counts["relocatedPrefetches"] += 1
                        require(base.key(oid) not in bank.media and bank.key(oid) == j["cache_id"],
                                f"Stale voice prefetch {name}/{oid}")
        for key, r in before.items():
            if key not in changes:
                require(after[key]["sha256"] == r["sha256"], f"Unplanned voice change {name}/{key}")
                emitted.add(key)
                continue
            rec = changes[key]
            if rec["action"] == "dropOrphan":
                require(key.startswith("e") and int(key[1:]) not in reg.external and key not in after,
                        f"Deleted referenced VO {name}/{key}")
                retired.add(key)
                counts["orphanDIDX"] += 1
                continue
            oid = rec["sounds"][0]
            actual_key = f'e{rec["media"]}' if "media" in rec else key
            emitted.add(actual_key)
            w = bank.wem(oid, current)
            require(sha(w) == rec["sha256"] == after[actual_key]["sha256"] and
                    all(bank.wem(o, current) == w for o in rec["sounds"]), f"Bad cast route {key}")
            if bid == v.SPEAKERS:
                require(not rec["cast"] and w == dsp.encode(dsp.transceiver(r["frames"], oid)),
                        "Nonverbal speaker drift")
            else:
                require(rec["cast"], f"Missing source for {key}")
            rate, x = pcm(w)
            row = dict(**public_pcm[sha(w)], sha256=sha(w))
            mastered(w, row, rms=False)
            require(abs(row["lufs"] + 19) <= .1, f"Bad dialogue level {name}/{key} {row['lufs']}")
            end = 0
            for take in rec["cast"]:
                h, first = take["take"], take["frame"]
                require(h in records and h in cast.pools[take["role"]], f"Invalid role {h}")
                y = rendered[h]
                require(end <= first and first+len(y) <= len(x), "Voice timeline overlap or clipping")
                end = first+len(y)
                if bid == v.CINEMA:
                    part = x[first:end].mean(axis=1)
                    similarity = float((part @ y) / (np.linalg.norm(part)*np.linalg.norm(y)))
                    require(similarity > .8, f"Unverified cutscene take {key}/{h}: {similarity}")
                else:
                    require(dsp.encode(y) == w and first == 0, "Unverified public dialogue")
                used[h] += 1
            if bid == v.CINEMA:
                require(len(x) == r["frames"] and x.ndim == 2 and rate == 48000, "Cutscene timing")
                counts["timedCinematics"] += 1
            counts["streams" if key.startswith("s") else "embedded"] += 1
            assets[f"{label}/{actual_key}"] = row
        require(emitted == after.keys(), f"Untracked assets in {name}")
        summary[name] = dict(bank=label, input=len(before), output=len(after), actions=len(changes),
                             retired=len(retired), nativeMatches=0,
                             prefetch=sum(j["stype"] == 1 for j in bank.sounds.values()),
                             embedded=len(bank.embedded_groups()), slots=len(bank.sounds))
    counts.update(dict(attestedCorpus=len(records), usedTakes=len(used), utterances=sum(used.values()),
                       nativeUnique=len(index.keys), publicEntries=sum(len(b) for b in result["empire"].values()),
                       publicUnique=len({r["sha256"] for b in result["empire"].values() for r in b.values()}),
                       inputMatches=sum(bool(r["match"]) for b in prior["empire"].values() for r in b.values())))
    require(casting["streamCaches"] == cache_moves and counts["isolatedStreamCaches"] == 54
            and counts["relocatedPrefetches"] == 15, "Voice cache receipt mismatch")
    require(len(summary) == 28 and counts["nativeUnique"] == 10900 and counts["publicEntries"] == 9597 and
            counts["timedCinematics"] == 73 and counts["orphanDIDX"] == 263, "Voice coverage")
    require(all(f.normalized for f in index.features.values()), "Unnormalized native recording")
    summary = dict(banks=summary, counts=dict(counts), local=local, nativeMatches=0, controls=controls,
                   replacements=limits(assets.values()), catalogSha256=v.VO_LIB_SHA,
                   method="48 kHz raw/RIFF/PCM, direct route and duration-bounded envelope + spectral motion")
    v.save(src.checks / "voice-checks.json", dict(**summary, assets=assets, takes=dict(used),
                                                  allPcm=public_pcm))
    print(f"Verified {counts['publicEntries']} public VO entries, {len(used)} attested source takes, "
          f"{local['streams']} isolated local streams", flush=True)
    return summary, index, assets


def catalog_gate(path: Path, catalogs: tuple[Path, Path]) -> tuple[dict, dict]:
    proof = v.load(path)
    require(proof["passed"] and proof["gameBuild"] == v.GAME and not proof["comparisonIssues"] and
            len(proof["catalogs"]) == 2, f"Unsuccessful Wwise proof {path}")
    for cat, item in zip(catalogs, proof["catalogs"], strict=True):
        require(item["catalogSha256"] == digest(cat) and item["version"] == v.load(cat)["pack"]["version"]
                and item["passed"] and item["exactStreamCoverage"] and not item["contiguityErrors"]
                and not item["preflightErrors"] and not any(item["aggregateIssueCounts"].values()),
                f"Invalid Wwise gate {cat}")
        selectors = []
        for report in item["stackReports"]:
            require(report["passed"] and not any(report["counts"].values()), f"Failed audio stack {cat}")
            selectors.extend(report["selectors"])
        require(set(selectors) == item["selectionHashes"].keys() and
                len(selectors) == len(set(selectors)) == item["selectorTierCombinationsChecked"] == 180,
                f"Selector coverage {cat}")
    return tuple(proof["catalogs"])


def read_routes(checks: Path, item: dict) -> dict:
    return old.routing(checks / "routes" / (item["routing"]["sha256"] + ".json.gz"), complete=True)


def choice(selector: str, family: str) -> str:
    active = selector.split("/")[-1].split(",")
    return "off" if family not in active else "mixed" if "mixed-"+family in active else "full"


def donor_coverage(checks: Path, control: dict, banks: dict) -> dict:
    """Validate every selector's audible Clones upgrades against the actual Empire winner."""
    inventory, stacks = set(), []
    parallel = {}
    for item in control["stackReports"]:
        donor = read_routes(checks, item)["banks"]
        active = set()
        for label, bank in banks.items():
            if not v.is_weapon(bank["name"]):
                continue
            for key, route in donor.get(label, {}).get("sounds", {}).items():
                if route["state"] != "CUST_AUD":
                    continue
                oid = int(key)
                actual = bank["sounds"][oid]
                require(actual["previousOid"] == oid and actual["clonesR52"] == route["sha256"],
                        f"Clones upgrade missing or changed on {label}/{key}")
                if not actual["custom"]:
                    # The native grenade layer is shared with an unindexed bank.
                    # Its five r52 takes also play in two parallel random pools
                    # of this same event. Prove the actual hashes in both pools.
                    require(label == "1172ff880bcdeae9" and actual["role"] == "shared-native"
                            and actual["parent"] == 926677282 and actual["empireR70"] == route["sha256"],
                            f"Unported Clones slot {label}/{oid}")
                    event = bank["events"][3775926642]["sounds"]
                    matches = {o: bank["sounds"][o]["parent"] for o in event
                               if bank["sounds"][o]["sha256"] == route["sha256"] and bank["sounds"][o]["custom"]}
                    require(oid in event and set(matches.values()) == {908407656, 1036126251},
                            f"Missing simultaneous grenade donor branches {oid}")
                    parallel[oid] = dict(bank=label, event=3775926642, sha256=route["sha256"], matches=matches)
                active.add((label, oid, route["sha256"]))
        inventory.update(active)
        stacks.append(dict(route=item["routing"]["sha256"], selectors=len(item["selectors"]),
                           audibleWeaponUpgrades=len(active)))
    require(len(inventory) == 2756 and parallel.keys() == {42189880, 188042330, 261167522, 309407741, 439319655},
            "Unexpected Clones upgrade coverage")
    return dict(stacks=stacks, distinctUpgrades=len(inventory), sameSlot=len(inventory)-len(parallel),
                protectedSlotsWithParallelTakes=parallel, missingAtOriginalOid=len(parallel),
                missingAtEvent=0)


def winning_banks(src, current, winners: dict, cache: dict) -> tuple[dict, dict, set]:
    """Include native fallback banks and only the winners of this selector stack."""
    parsed, streams, unbound = {}, {}, set()
    for bid in sorted(src.names):
        key = f"bank/{bid:016x}"
        expected = winners.get(key)
        if (bid, expected) not in cache:
            raw = (current if expected else src.stock).get(bid)
            if expected and sha(raw) != expected:
                require(bid in COVENANT, f"Unresolved winner {key}")
                raw = covenant_bank(src, bid, expected).raw
            require(not expected or sha(raw) == expected, f"Stale winner {key}")
            b = Bank(raw)
            cache[bid, expected] = (expected or "native", None, b.media, b.graph)
        parsed[bid] = cache[bid, expected]
        for oid, s in parsed[bid][3]["sounds_by_oid"].items():
            if not s["stype"] or s["plugin"] & 15 != 1:
                continue
            source = s["src_id"], bool(s["bits"] & 1)
            if source not in streams:
                sid = v.stream_id(*source)
                h = winners.get(f"stream/{sid:016x}")
                if not h:
                    if not src.baseline.has_resource(sid, STREAM):
                        require(not expected and src.names[bid] == "?", f"Missing stream {sid:016x}")
                        unbound.add(oid)
                        streams[source] = None
                        continue
                    if sid not in cache:
                        cache[sid] = sha(src.stock.get(sid, STREAM))
                    h = cache[sid]
                streams[source] = h
    require(len(parsed) == 437, "Incomplete winning-bank scope")
    require(len(unbound) == 2 and all(sum(o in b[3]["sounds_by_oid"] for b in parsed.values()) == 1
                                     for o in unbound), "Unresolved shared native stream")
    return parsed, streams, unbound


def hirc_conflicts(parsed: dict, streams: dict) -> dict:
    """Keep payloads and resolved recordings, not just counts or competing IDs."""
    conflicts = {}
    for oid, owners in audit.R.competing_nodes(parsed, streams=streams, with_definitions=True).items():
        kinds = {parsed[b][3]["kinds"][oid] for b in owners}
        require(len(kinds) == 1, f"Cross-kind audio node alias {oid}: {kinds}")
        conflicts[kinds.pop(), oid] = owners
    # Keep even native Play aliases. Their bank-specific trailer must not change.
    for row in audit.R.competing_hirc(parsed):
        kind = 3 if row["kind"] == "action" else 4
        oid = int(row["id"], 16)
        conflicts[kind, oid] = {int(p["bank"], 16): p["sha256"] for p in row["providers"]}
    return conflicts


def native_dependencies(src, parsed: dict, conflicts: dict, sfx: set, modified: set) -> dict:
    """Verify pre-existing partial container lists against the actual native bank.

    All providers must retain their exact authored bytes. If different versions
    are played by events, these are competing routes, not partial dependencies.
    """
    native = {}
    for (kind, oid), owners in conflicts.items():
        if kind not in (5, 6, 9) or not (sfx | modified).intersection(owners):
            continue
        played, hashes = set(), {}
        for bid, (_, payload) in owners.items():
            stock = v.audio.chunks(src.stock.get(bid))
            graph = rebase.parse_hirc_v154(stock[b"HIRC"])
            require(graph["kinds"][oid] == kind and graph["payloads"][oid] == payload,
                    f"Non-native partial container {bid:016x}/{oid}")
            hashes[f"{bid:016x}"] = sha(payload)
            graph = parsed[bid][3]
            if any((oid, kind) in chain for ev in graph["events"]
                   for paths in audit.event_routes(graph, ev)[0].values() for _, chain in paths):
                played.add(payload)
        require(len(played) <= 1, f"Competing playable containers {oid}")
        native[oid] = dict(kind=kind, owners=hashes, playedVersions=len(played),
                           sfx=bool(sfx.intersection(owners)))
    return native


def compare_conflicts(before: dict, after: dict, sfx: set, modified: set,
                      native: dict | None = None) -> dict:
    changed = [key for key, owners in after.items() if before.get(key) != owners]
    require(not changed, f"New or changed HIRC conflicts {changed[:6]}")
    inherited, partials = {}, native or {}
    for (kind, oid), owners in after.items():
        if kind in (2, 5, 6, 9):
            if kind != 2 and oid in partials:
                require(partials[oid]["kind"] == kind and partials[oid]["playedVersions"] <= 1
                        and partials[oid]["owners"] == {f"{b:016x}": sha(p) for b, (_, p) in owners.items()},
                        f"Invalid native partial proof {kind}/{oid}")
                continue
            require(owners.keys().isdisjoint(sfx), f"Competing SFX kind {kind} OID {oid}")
            if owners.keys() & modified:
                # Unrelated foley/terminal and cinematic logo pairs are frozen
                # per owner, including external WEM and stream content.
                require(kind == 2, f"Competing edited container {kind}/{oid}")
                inherited[oid] = sorted(f"{b:016x}" for b in owners)
    def counts(rows):
        return {k: sum(kind == k for kind, _ in rows) for k in (2, 3, 4, 5, 6, 7, 9)}
    return dict(r70=counts(before), r71=counts(after), resolved=counts(before.keys() - after.keys()),
                newOrChanged=len(changed), nativePartialContainers=partials,
                rawSfxConflicts=counts({k for k, d in after.items() if sfx.intersection(d)}),
                rawModifiedBankConflicts=counts({k for k, d in after.items() if modified.intersection(d)}),
                inheritedNonSfxInModifiedBanks=inherited)


def cache_proof(before: dict, after: dict, streams: dict, reg) -> dict:
    """Reconstruct collision groups with the old IDs and the final full streams."""
    old_groups, groups, moves = defaultdict(dict), defaultdict(dict), {}
    for bid, (_, _, media, graph) in after.items():
        for oid, j in graph["sounds_by_oid"].items():
            if j["stype"] not in (1, 2) or j["plugin"] & 15 != 1:
                continue
            old = before[bid][3]["sounds_by_oid"][oid]
            source = j["src_id"], bool(j["bits"] & 1)
            require(source == (old["src_id"], bool(old["bits"] & 1)) and j["stype"] == old["stype"],
                    f"Changed stream route {bid:016x}/{oid}")
            definition = j["stype"], j["plugin"], streams[source]
            original, cache = old["cache_id"], j["cache_id"]
            if original:
                old_groups[original][bid, oid] = definition
            if cache:
                groups[cache][bid, oid] = definition
            if cache != original:
                require(cache in reg.cache_ids and (cache in media) == (j["stype"] == 1),
                        f"Stream cache allocation error {bid:016x}/{oid}")
                moves[bid, oid] = cache
    collisions = {c: d for c, d in groups.items() if len(set(d.values())) > 1}
    require(not collisions, f"Conflicting winning stream caches {list(collisions)[:8]}")
    isolated = {c: d for c, d in old_groups.items() if len(set(d.values())) > 1}
    require(moves.keys() == {owner for d in isolated.values() for owner in d}
            and len(set(moves.values())) == len(moves) and set(moves.values()) == reg.cache_ids,
            "Incomplete or excessive stream cache isolation")
    return dict(nonzero=len(groups), conflicts=0, priorConflicts=len(isolated), isolated=len(moves),
                byBank=dict(Counter(f"{b:016x}" for b, _ in moves)),
                types=dict(Counter(t for g in isolated.values() for t, _, _ in g.values())))


def sound_proof(src, current, original: dict, winners: dict, banks: dict, cache: dict, reg, modified: set) -> dict:
    before, old_streams, _ = winning_banks(src, src.emp, original, cache)
    parsed, streams, unbound = winning_banks(src, current, winners, cache)
    sfx = {int(label, 16) for label in banks}
    require(len(sfx) == 229 and sfx <= parsed.keys(), "Missing SFX winner")
    old = hirc_conflicts(before, old_streams)
    new = hirc_conflicts(parsed, streams)
    partials = native_dependencies(src, parsed, new, sfx, modified)
    proof = compare_conflicts(old, new, sfx, modified, partials)
    require({o for o, r in partials.items() if r["sfx"]} == {585331212, 99066087, 534625007, 752174962}
            and {o for o, r in partials.items() if not r["sfx"]} == {772577820, 829154585, 643059313},
            "Unexpected native partial container inventory")
    require(proof["inheritedNonSfxInModifiedBanks"].keys() == {
            267960687, 337200457, 463164433, 122621019, 136061755, 496712006, 594967807, 639090748, 940383317},
            "Unexpected inherited sound conflict in a modified bank")
    caches = cache_proof(before, parsed, streams, reg)
    require(caches["priorConflicts"] == 27 and caches["isolated"] == 54 and caches["types"] == {1: 15, 2: 39}
            and caches["byBank"] == {f"{old_bid:016x}": count for old_bid, count in
                ((v.OLD.STANDARD, 36), (v.CIVIL_FX, 16), (v.CIVIL, 2))}, "Stream cache coverage")
    inherited = {oid: [src.names[b] for b in owners] for (kind, oid), owners in new.items() if kind == 2}
    internal = sum(len(sfx.intersection(owners)) > 1 for (kind, _), owners in new.items() if kind == 2)
    return dict(competingSounds229=internal, competingSounds437=proof["rawSfxConflicts"][2],
                hirc=proof, streamCaches=caches,
                unboundNativeOnly=sorted(unbound), unrelatedCompetingSounds=len(inherited),
                winningBanks=len(parsed), inheritedNonSfx=inherited,
                soundDefinitions=sum(len(b[3]["sounds_by_oid"]) for b in parsed.values()))


def selector_proof(src, overlay, reg, banks) -> tuple[dict, dict]:
    before, clones = catalog_gate(src.checks / "base-catalogs.json", (v.CATALOG, v.CLONES))
    after, control = catalog_gate(src.checks / "candidate-wwise.json", (src.checks / CANDIDATE, v.CLONES))
    require(clones["selectionHashes"] == control["selectionHashes"] and
            [s["routing"]["sha256"] for s in clones["stackReports"]] ==
            [s["routing"]["sha256"] for s in control["stackReports"]], "Clones control changed")
    maps = {tuple(sorted(s["selectors"])): s for s in before["stackReports"]}
    require(len(maps) == len(after["stackReports"]) == 3, "Unexpected audio partition")
    touched = {("bank" if typ == BANK else "stream")+f"/{rid:016x}": sha(overlay.get(rid, typ))
               for rid, typ in overlay.rows}
    full = {}
    cache = {}
    current = provider(src, overlay)
    report, droid_counts = [], Counter()
    checked_banks = set(banks) | {f"{bid:016x}" for bid in src.ids(v.is_voice)}
    for item in after["stackReports"]:
        selectors = tuple(sorted(item["selectors"]))
        old_item = maps[selectors]
        left, right = (read_routes(src.checks, r) for r in (old_item, item))
        def winners(data):
            return {key: row[-1][-1] for key, row in data["providersInPatchOrder"].items()}

        original, final = winners(left), winners(right)
        require(original | touched == final, "Selector changed resources outside the delta")
        for label in checked_banks:
            name = "bank/" + label
            if name in original:
                require(original[name] == sha(src.emp.get(int(label, 16))), f"Unseen base variant {name}")
            if name in final and label in banks:
                require(final[name] == banks[label]["sha256"], f"Unseen bank variant {name}")
        for name, group in right["differentEmbeddedMedia"].items():
            require(not group.keys() & checked_banks and int(name) not in reg.created,
                    f"Cross-bank conflict {name}")
        require(not right["mixedSilence"], "Remaining mixed-silence hazard")
        droids = Counter(choice(sel, "droids") for sel in selectors)
        covenant = {choice(sel, "covenant") for sel in selectors}
        require(len(covenant) == 1 and set(droids) == {"off", "mixed", "full"}, "Mode coverage")
        mode = covenant.pop()
        droid_counts.update(droids)
        if mode == "full":
            full = final
        for bid in COVENANT:
            if mode == "full" or mode == "mixed" and bid in old.CHAMPIONS:
                require(f"bank/{bid:016x}" in final, "Missing Covenant provider")
        others = {src.names[int(label, 16)] for g in right["differentEmbeddedMedia"].values() for label in g}
        modified = {bid for bid, typ in overlay.rows if typ == BANK}
        checked = sound_proof(src, current, original, final, banks, cache, reg, modified)
        report.append(dict(covenant=mode, droids=dict(droids), selectors=selectors,
                           **checked,
                           r70=old_item["routing"]["sha256"], r71=item["routing"]["sha256"],
                           inheritedOpaquePlays=len(item["nativeOpaquePlays"]),
                           differentEmbeddedMedia=0, mixedSilence=0,
                           unrelatedDifferences=len(right["differentEmbeddedMedia"]),
                           unrelatedBanks=sorted(others)))
    require(full and droid_counts == {"off": 60, "mixed": 60, "full": 60}, "Missing droid selections")
    require({r["covenant"] for r in report} == {"off", "mixed", "full"}, "Missing Covenant stack")
    keep = ("catalogSha256", "selectorTierCombinationsChecked", "uniqueAudioStacksAudited",
            "uniqueMainTripletsPreflightChecked", "uniqueStreamBlobsHashed", "aggregateIssueCounts",
            "contiguityErrors", "preflightErrors")
    return dict(stacks=report, droids=dict(droid_counts), donor=donor_coverage(src.checks, control, banks),
                catalogs={c["version"]: {k: c[k] for k in keep} for c in (after, control)}), full


def covenant_bank(src, bid: int, h: str) -> Bank:
    materialized = src.emp.get(bid)
    if sha(materialized) == h:
        return Bank(materialized)
    for path in v.catalog_mains(src).values():
        for row in audit.parse_directory(path):
            if row[:2] == (bid, BANK):
                with path.open("rb") as f:
                    f.seek(row[2])
                    raw = f.read(row[7])
                if sha(raw) == h:
                    return Bank(raw)
    raise ValueError(f"Unresolved Covenant bank {bid:016x}")


def protected_chatter(bid: int, bank: Bank, stock: Bank) -> dict:
    groups, slots, protected = defaultdict(list), {}, []
    for oid, j in bank.sounds.items():
        if j["stype"] or bank.bus(oid) not in old.COV_BUSES[bid]:
            continue
        if audit.same_embedded_recording(bank.wem(oid), stock.wem(oid)):
            continue
        if bank.events[oid] & old.PROTECTED[bid]:
            protected.append(oid)
            continue
        mid = bank.key(oid)
        groups[bank.graph["parent_of"][oid]].append(mid)
        slots[oid] = mid
    chosen = old.click_slots(groups)
    clicks = [o for o, mid in slots.items() if mid in chosen]
    require(len(slots) == COVENANT[bid] and len(clicks) == (7*len(slots)+5)//10 and
            all(bank.media[mid] == dsp.encode(dsp.shield(mid)) for mid in chosen), "Covenant quota")
    return dict(slots=len(slots), clicks=len(clicks), protected=len(protected), pools=len(groups))


def protected_creatures(bid: int, bank: Bank, stock: Bank) -> dict:
    native = {sha(w) for w in stock.media.values()}
    pools = defaultdict(list)
    for oid, j in bank.sounds.items():
        if j["stype"]:
            continue
        h = sha(bank.wem(oid))
        if bid in (old.CHARGER, old.BROOD):
            if bank.bus(oid) not in old.VO_BUSES or h in native:
                continue
        elif bank.bus(oid) != 3884533340:
            continue
        require(h not in native and not audit.same_embedded_recording(bank.wem(oid), stock.wem(oid)),
                f"Stock roar {oid}")
        pools[bank.graph["parent_of"][oid]].append(h)
    unique = set().union(*pools.values())
    require(len(unique) == sum(map(len, pools.values())) == CREATURES[bid], "Repeated creature roar")
    return dict(slots=len(unique), pools=len(pools), unique=len(unique))


def enemy_controls(src, current, winners, index) -> dict:
    report = {}
    ids = src.ids(lambda n: n.startswith(("illuminates_", "bugs_")))
    require(len(ids) == 24, "Enemy reference scope")
    for bid in ids:
        label = f"{bid:016x}"
        bank, stock = Bank(current.get(bid)), Bank(src.stock.get(bid))
        require(bank.raw == src.emp.get(bid), "Creature or Covenant regression")
        row = dict(name=src.names[bid], materialized=sha(bank.raw), slots=len(bank.sounds),
                   events=len(bank.graph["events"]))
        variants = [bank]
        if bid in COVENANT:
            full = covenant_bank(src, bid, winners["bank/"+label])
            row.update(full=sha(full.raw), chatter=protected_chatter(bid, full, stock))
            if bank.raw != full.raw:
                variants.append(full)
        if bid in CREATURES:
            row["roars"] = protected_creatures(bid, bank, stock)
        for variant in variants:
            for oid, j in variant.sounds.items():
                if j["stype"]:
                    sid = variant.sid(oid)
                    require(current.get(sid, STREAM) == src.emp.get(sid, STREAM),
                            f"Changed enemy stream {sid}")
            for w in v.complete(variant, current):
                require(sha(w) not in index.exact and v.normalized_recording(w) not in index.normalized,
                        f"Native human VO in enemy bank {label}")
        report[label] = row
    return report


def group_counts(rows: list[dict]) -> dict:
    sounds = [s for b in rows for s in b["sounds"].values()]
    kinds = Counter(e["kind"] for b in rows for e in b["events"].values())
    return dict(banks=len(rows), events=sum(kinds.values()), eventKinds=dict(kinds), slots=len(sounds),
                didx=sum(len(b["didx"]) for b in rows), prefetch=sum(len(b["prefetch"]) for b in rows),
                streams=len({s["stream"] for s in sounds if s["stream"]}),
                uniqueActiveRecordings=len({s["sha256"] for s in sounds}),
                customSlots=sum(b["customSlots"] for b in rows),
                changedSlots=sum(b["changedSlots"] for b in rows),
                relocatedSlots=sum(b["relocatedSlots"] for b in rows),
                healedSilentSlots=sum(b["silentSlotsHealed"] for b in rows),
                protectedSlots=sum(b["protectedSlots"] for b in rows),
                minRmsDb=min(s["rmsDb"] for s in sounds),
                silentEvents=sum(bool(e["silent"]) for b in rows for e in b["events"].values()))


def peer_proof(src, current, reg, banks: dict, ledger: dict, levels: dict, external: dict) -> dict:
    """Derive the peer closure from actual fresh SFX sources, without walking peer-only edges."""
    scope = {int(k, 16) for k in banks}
    expected = defaultdict(dict)
    for bank in banks.values():
        for oid, s in bank["sounds"].items():
            if s["fresh"]:
                for bid in reg.owners[oid] - scope:
                    expected[bid][oid] = s
    require({f"{b:016x}" for b in expected} == ledger.keys() - banks.keys()
            and not expected.keys() & v.FIXED.keys(), "Unexpected peer sync scope")
    report = {}
    known = {h: m["silent"] for h, m in levels.items()}
    for bid, synced in sorted(expected.items()):
        label, name = f"{bid:016x}", src.names[bid]
        base, bank = Bank(src.emp.get(bid)), Bank(current.get(bid))
        record = ledger[label]
        weapon_stems = {stem(src.args.empire_start + off) for off in (1, *(o for _, o in v.WEAPONS_OVERFLOW))}
        require(current.rows[bid, BANK][0].name in weapon_stems
                and record["peerSync"] and record["input"] == sha(base.raw) and record["output"] == sha(bank.raw)
                and not record["streams"] and not record["dropped"]
                and set(map(int, record["roles"])) == synced.keys(), f"Invalid peer receipt {name}")
        graph = structure(base, bank)
        moved = check_fresh(base, bank, reg, bid)
        require(moved.keys() == synced.keys(), f"Missing or excessive peer sync {name}")
        untouched = base.sounds.keys() - moved.keys()
        retired = {base.key(o) for o in moved} - {base.key(o) for o in untouched} - reg.external
        retained = base.media.keys() - retired
        require(bank.media.keys() == retained | set(moved.values())
                and all(base.media[k] == bank.media[k] for k in retained)
                and all(base.graph["payloads"][o] == bank.graph["payloads"][o] for o in untouched),
                f"Unrelated peer modification {name}")
        for o, s in synced.items():
            require(moved[o] == s["source"] == s["cache"] and sha(bank.wem(o)) == s["sha256"]
                    and not known[s["sha256"]], f"Incorrect or silent synced sound {name}/{o}")
        slots, unmeasured = {}, {}
        for oid, j in bank.sounds.items():
            mid = bank.key(oid)
            if not j["stype"] and mid not in bank.media:
                w = external[mid]
                require(j["plugin"] == rebase.wem_plugin_for_payload(w) and len(w) == j["mem_size"],
                        f"Bad external peer link {name}/{oid}")
            else:
                w = bank.wem(oid, current)
                check_link(bank, oid, w)
                if j["stype"]:
                    require(w == base.wem(oid, src.emp), f"Changed peer stream {name}/{oid}")
            h = slots[oid] = sha(w)
            if h not in known:
                unmeasured[h] = w
        for h, _, x in v.decoded(unmeasured.values(), src.checks, src.args.workers):
            known[h] = v.metrics(x)["silent"]
        quiet = {o: h for o, h in slots.items() if known[h]}
        require(quiet.keys() <= untouched and len(quiet) == {"foley_player": 2, "foley_seafs": 88}.get(name, 0),
                f"Unexpected inherited quiet peer sound {name}")
        if quiet:
            stock = Bank(src.stock.get(bid))
            for oid in quiet:
                original, native = base.wem(oid, src.emp), stock.wem(oid, src.stock)
                if original != native:
                    pair = v.decode_many({"base": original, "stock": native}, src.checks)
                    require(np.array_equal(pair["base"], pair["stock"]),
                            f"Quiet peer differs from native audio {name}/{oid}")
        report[label] = dict(name=name, hierarchySha256=graph, sha256=sha(bank.raw), slots=len(slots),
                             synced=moved, silentSynced=0, inheritedQuiet=quiet, nativeQuietMatches=len(quiet),
                             preservedExternalRows=len(reg.external & bank.media.keys()),
                             externalReferences=sum(bank.key(o) in reg.external for o in bank.sounds))
    return report


def sfx_proof(src, overlay, current, reg) -> dict:
    ids = src.ids(lambda n: v.is_weapon(n) or v.is_bot(n))
    levels = measure(src, current, ids)
    ledger = v.load(src.checks / "edits.json")
    anchors = {b: Bank(src.emp.get(b)) for b in v.FIXED}
    emitted = {bid for bid, typ in overlay.rows if typ == BANK}
    require(not emitted & v.FIXED.keys() and emitted - set(src.ids(v.is_voice)) - {v.CINEMA_SFX}
            == {int(label, 16) for label in ledger}, "Untracked SFX bank or protected provider")
    banks = {f"{bid:016x}": audit_bank(src, current, reg, bid, levels, ledger, anchors) for bid in ids}
    originals = {(oid, s["empireR70"]) for b in banks.values() for oid, s in b["sounds"].items()}
    for bank in banks.values():
        for oid, s in bank["sounds"].items():
            if s["plugin"] == 0x40001 and s["sha256"] != s["empireR70"]:
                require((oid, s["sha256"]) in originals, f"Unverified Vorbis transfer {oid}")
    clashes, external = collisions(src, current, ids, levels, reg, banks)
    peers = peer_proof(src, current, reg, banks, ledger, levels, external)
    require(len(peers) == 9 and sum(len(p["synced"]) for p in peers.values()) == 1298,
            "Incomplete canonical peer coverage")
    bots = [b for b in banks.values() if v.is_bot(b["name"])]
    weapons = [b for b in banks.values() if v.is_weapon(b["name"])]
    require(len(bots) == 15 and len(weapons) == 215, "Incomplete SFX coverage")
    names = {b["name"] for b in weapons}
    require({"wep_laser_pulse_cannon", "wep_scythe", "wep_sickle", "las_7", "wep_laser_cannon",
             "wep_laser_charge_rifle", "wep_las13_trident", "wep_hotshot_laser_rifle",
             "wep_smg_laser_blaster", "stratagems_guard_dog", "stratagems_orbital_laser",
             "stratagems_sentry_laser_cannon"} <= names, "Missing energy weapon")
    laser = banks[f"{v.LAS:016x}"]["laser"]
    bot_stats = group_counts(bots)
    bot_stats.update(maxRepeatedShare=max(m["maxRepeatedShare"] for b in bots
                                          for m in b["repetition"]["r71"].values()),
                     maxSimilarComms=max(b["repetition"]["maxSimilarComms"] for b in bots),
                     pools={k: sum(b["repetition"]["pools"][k] for b in bots) for k in
                            ("events", "random", "switches", "duplicateSiblings", "duplicateEventVoices")},
                     elite=banks[f"{v.CYBORG:016x}"]["repetition"]["pools"]["uniqueByPool"],
                     suppressedTauntSlots=sum(b["repetition"]["removedTauntSlots"] for b in bots),
                     machineVariations=sum(b["repetition"]["machineVariations"] for b in bots),
                     replacementComms=sum(b["repetition"]["replacementComms"] for b in bots))
    require(bot_stats["suppressedTauntSlots"] == 130, "Cyborg bark inventory")
    required = {"wep_laser_cannon": 12, "stratagems_sentry_laser_cannon": 6, "las_7": 6,
                "wep_combat_walker_flamethrower": 3, "stratagems_orbital_gatling_barrage": 2,
                "stratagems_sentry_machine_gun": 4, "stratagems_sentry_gatling": 4, "wep_minigun": 15}
    counts = {b["name"]: len(b["sustainLoops"]) for b in banks.values() if b["sustainLoops"]}
    require(counts == required and {b["name"]: sorted(b["protectedLoopRepairs"]) for b in weapons
                                   if b["protectedLoopRepairs"]} ==
            {"stratagems_orbital_gatling_barrage": [135546231, 649999137]}
            and sum(b["protectedSlots"] for b in weapons) == 485, "Loop or signature coverage")
    loops = [r for bank in banks.values() for r in bank["sustainLoops"].values()]
    report = dict(weapons=group_counts(weapons), automaton=bot_stats, total=group_counts(list(banks.values())),
                  sustain=dict(counts=counts, checked=len(loops), missing=0, loopAncestors=0,
                               maxWrapDelta=max(r["wrapDelta"] for r in loops),
                               minimum100msRmsDb=min(r["minimum100msRmsDb"] for r in loops)),
                  laser={k: laser[k] for k in
                         ("wems", "authoredWems", "rmsDb", "lufs", "truePeak", "truePeak4x",
                          "truePeak16x", "truePeak32xFft", "dBTP")},
                  walker=walker_details(banks, levels),
                  peerSync=dict(banks=len(peers), slots=sum(len(r["synced"]) for r in peers.values()),
                                silentSynced=0, inheritedQuiet=sum(len(r["inheritedQuiet"]) for r in peers.values()),
                                externalMediaPreserved=len(external)),
                  conflicts={k: {key: len(rows[key]) for key in
                                ("customConflicts", "mixedSilence", "differentEmbeddedMedia")}
                             for k, rows in clashes.items()})
    return dict(summary=report, banks=banks, levels=levels, collisions=clashes, peerSync=peers)


def privacy_proof(src, overlay, current, levels: dict) -> dict:
    """Check every delta stream and DIDX row, resolving prefixes to complete decodes."""
    voice = v.load(src.checks / "voice-output.json")
    local = voice["local"]["local"]
    keys = ("sha256", "recording", "decoded")
    private = {k: {r[k] for r in local.values()} for k in keys}
    prints = {h: r["decoded"] for h, r in levels.items()}
    prints.update({r["sha256"]: r["decoded"] for bank in voice["empire"].values() for r in bank.values()})
    require(len(local) == 970 and src.local.rows.keys().isdisjoint(overlay.rows), "Local override collision")
    local_path, = {path for path, _ in src.local.rows.values()}
    require(local_path.name == stem(1999), "Unexpected local voice patch")
    fingerprints = {local_path.name+s: digest(Path(str(local_path)+s)) for s in port.SUFFIXES}
    counts = defaultdict(Counter)
    unique = set()
    pending = {}
    for (rid, kind), (path, _) in overlay.rows.items():
        raw = overlay.get(rid, kind)
        count = counts[path.name]
        if kind == STREAM:
            count["streams"] += 1
            media, prefixes = {rid: raw}, {}
        else:
            count["banks"] += 1
            bank = Bank(raw)
            media = bank.media
            prefixes = {bank.key(o): o for o, j in bank.sounds.items() if j["stype"] == 1}
        for mid, w in media.items():
            count["payloads"] += 1
            require(sha(w) not in private["sha256"], "Private payload in public DIDX")
            if w[:4] == b"PLUG":
                require(kind == BANK and Bank(src.emp.get(rid)).media[mid] == w,
                        "Changed non-WEM plug-in data")
                count["unchangedPlug"] += 1
                continue
            if mid in prefixes:
                oid = prefixes[mid]
                w = bank.wem(oid, current)
                check_link(bank, oid, w)
                count["resolvedPrefetch"] += 1
            h = sha(w)
            require(h not in private["sha256"] and v.normalized_recording(w) not in private["recording"],
                    "Private recording in public audio")
            unique.add(h)
            if h not in prints:
                pending[h] = w
    for h, _, x in v.decoded(pending.values(), src.checks, src.args.workers):
        prints[h] = v.decoded_sha(x)
    require(unique <= prints.keys() and private["decoded"].isdisjoint(prints[h] for h in unique),
            "Private decoded PCM in public audio")
    return dict(localPatch=fingerprints, localStreams=len(local), uniqueLocal=len(private["sha256"]),
                publicAudio=dict(counts), deltaPayloads=sum(n["payloads"] for n in counts.values()),
                uniqueComplete=len(unique), publicVoiceEntries=sum(map(len, voice["empire"].values())),
                publicOverlap=dict.fromkeys(keys, 0), overlayCollisions=0, passed=True)


def evidence(src, sfx: dict, voices: dict, privacy: dict, summary: dict) -> None:
    binding = dict(catalogSha256=summary["package"]["catalogSha256"], tier=summary["tier"],
                   weaponAuditSha256=summary["weaponAuditSha256"])
    banks, levels = sfx["banks"], sfx["levels"]
    peaks, transfers, walkers = {}, {}, {}
    counts = Counter()
    fields = ("truePeak4x", "truePeak16x", "truePeak32xFft", "truePeak", "rev1ShortPeak")
    for label, bank in banks.items():
        for oid, r in bank["sounds"].items():
            h = r["sha256"]
            row = levels[h]
            if h != r["empireR70"]:
                if r["plugin"] == rebase.PLUGIN_PCM:
                    peaks[h] = {k: row[k] for k in fields}
                    counts["sfx"] += 1
                else:
                    transfers[h] = {k: row[k] for k in fields}
                    counts["copiedVorbis"] += 1
            if int(label, 16) in v.WALKERS:
                prior = levels[r["empireR70"]]["lufs"]
                walkers[f"{label}/{oid}"] = dict(role=r["role"], previousOid=r["previousOid"],
                                                r70Lufs=prior, r71Lufs=row["lufs"], sha256=h,
                                                deltaLU=round(row["lufs"]-prior, 5), truePeak=row["truePeak"])
    for key, row in voices.items():
        peaks[row["sha256"]] = {k: row[k] for k in fields}
        counts["cutscenes" if key.startswith(f"{v.CINEMA:016x}/") else "voice"] += 1
    peak = max(p["truePeak"] for p in peaks.values())
    short = max(p["rev1ShortPeak"] for p in peaks.values())
    require(max(peak, short) <= PEAK and counts["sfx"] + counts["copiedVorbis"] == summary["total"]["changedSlots"]
            and counts["cutscenes"] == 73, "Incomplete peak coverage")
    summary["changedPeaks"] = dict(changed={k: counts[k] for k in ("sfx", "voice", "cutscenes")},
                                   unique=len(peaks), truePeak=peak,
                                   dBTP=round(20*math.log10(peak), 6), rev1ShortPeak=short, overLimit=0)
    summary["inheritedVorbis"] = dict(unique=len(transfers), slots=counts["copiedVorbis"],
        aboveMasteringThreshold=sum(max(p["truePeak"], p["rev1ShortPeak"]) > PEAK for p in transfers.values()),
        maxTruePeak=max(p["truePeak"] for p in transfers.values()))
    laser = banks[f"{v.LAS:016x}"]
    sentry = next(b for b in banks.values() if b["name"] == "stratagems_sentry_laser_cannon")
    layer = bytes.fromhex(laser["beamLayer"])
    require(layer == bytes.fromhex(sentry["beamLayer"]) and
            laser["laser"]["nodes"][342299124]["children"] == [160614721, 439907410, 1035135359],
            "Incompatible LAS-98 and sentry LayerCntr")
    beam = {}
    for old_oid in (439907410, 1035135359):
        pair = {}
        for bank in (laser, sentry):
            oid = old_oid
            r = bank["sounds"][oid]
            require(r["plugin"] == rebase.PLUGIN_PCM and r["source"] == r["cache"]
                    and r["fresh"] and r["parent"] == 342299124, "Invalid beam source")
            pair[bank["name"]] = dict(oid=oid, parentOid=r["parent"], source=r["source"], sha256=r["sha256"],
                                      channels=levels[r["sha256"]]["channels"], loop=bank["sustainLoops"][oid])
        require(len({(r["oid"], r["source"], r["sha256"]) for r in pair.values()}) == 1
                and all(r["channels"] == 2 and r["loop"]["vgmstreamLoop"] for r in pair.values()),
                "Laser beam alias")
        beam[old_oid] = pair
    foley = {label: b["sounds"][477322825] for label, b in banks.items() if 477322825 in b["sounds"]}
    require(len(foley) == 49 and len({(r["source"], r["cache"], r["sha256"]) for r in foley.values()}) == 1
            and all(r["parent"] == 344474800 and r["plugin"] == rebase.PLUGIN_PCM for r in foley.values()),
            "Shared weapon foley mismatch")
    v.save(src.checks / "privacy.json", dict(**binding, **privacy))
    v.save(src.checks / "peaks-32x.json", dict(**binding, **summary["changedPeaks"], peaks=peaks,
           inheritedVorbis=summary["inheritedVorbis"], copiedVorbisPeaks=transfers,
           method="PCM16, 4x/16x 64-crossing Kaiser and 32x FFT (128-crossing Kaiser over 262144 frames)"))
    v.save(src.checks / "walker-calibration.json", dict(**binding, groups=summary["walker"]["roles"],
                                                       readings=walkers))
    v.save(src.checks / "container-load-order.json", dict(**binding,
           stacks=[{k: stack[k] for k in ("covenant", "r70", "r71", "winningBanks", "hirc", "streamCaches")}
                   for stack in summary["selectors"]["stacks"]]))
    v.save(src.checks / "laser-load-order.json", dict(**binding, bank=f"{v.LAS:016x}", beams=beam,
           oidMap=laser["oidMap"], sustainedLoops=laser["sustainLoops"], conflictingPeersR71=0,
           competingSounds229=summary["competingSounds229"], competingSounds437=summary["competingSounds437"],
           layerOid=342299124, layerPayloadSha256=sha(layer), identicalLayer=True,
           foley=dict(parent=344474800, oid=477322825, owners=sorted(foley),
                      sha256=laser["sounds"][477322825]["sha256"], source=laser["sounds"][477322825]["source"]),
           sharedParentResolution="byte-identical definitions", mixerOutput="unverified"))


def verify(args) -> dict:
    src = v.Inputs(args)
    overlay, package = verify_catalog(args)
    current = provider(src, overlay)
    package["streamCoverage"] = stream_owners(src, overlay, current)
    reg = v.namespace(src)
    voices, index, replacements = voice_proof(src, overlay, current, reg)
    sfx = sfx_proof(src, overlay, current, reg)
    require(len(reg.ids) == 294504 and reg.receipt() == v.load(src.checks / "media-ids.json"),
            "Media namespace proof drift")
    selectors, winners = selector_proof(src, overlay, reg, sfx["banks"])
    donor = selectors["donor"]
    sfx["summary"].update(missingAudibleClonesDonors=donor["missingAtEvent"],
                          missingClonesDonorsAtOriginalOid=donor["missingAtOriginalOid"])
    enemies = enemy_controls(src, current, winners, index)
    privacy = privacy_proof(src, overlay, current, sfx["levels"])
    for key in ("competingSounds229", "competingSounds437"):
        sfx["summary"][key] = max(s[key] for s in selectors["stacks"])
        require(sfx["summary"][key] == 0, f"Competing sound gate {key}")
    summary = dict(gameBuild=v.GAME, version=v.VERSION, tier="static checks only", wwise=154,
                   package=package, namespace=reg.receipt(), **sfx["summary"],
                   voice=voices, protectedEnemies=enemies, selectors=selectors, privacy=privacy, passed=True)
    # Keep literal zero tests visible alongside the no-regression checks. A
    # frozen r70 difference is still a raw difference in the global index.
    conflicts = [s["hirc"] for s in selectors["stacks"]]
    raw = {scope: max(sum(c[scope][k] for k in (2, 5, 6, 9)) for c in conflicts)
           for scope in ("rawSfxConflicts", "rawModifiedBankConflicts")}
    raw.update(quietPeerSlots=summary["peerSync"]["inheritedQuiet"],
               missingDonorsAtOriginalOid=donor["missingAtOriginalOid"])
    summary["absoluteZeroChecks"] = dict(counts=raw, passed=not any(raw.values()))
    summary["newOrChangedHircConflicts"] = max(c["newOrChanged"] for c in conflicts)
    v.save(args.audit, dict(**sfx, gameBuild=v.GAME, version=v.VERSION, wwise=154,
                            absoluteZeroChecks=summary["absoluteZeroChecks"],
                            newOrChangedHircConflicts=summary["newOrChangedHircConflicts"],
                            competingSounds229=summary["competingSounds229"],
                            competingSounds437=summary["competingSounds437"],
                            candidate=package["catalogSha256"], namespace=reg.receipt(),
                            selectors=selectors, protectedEnemies=enemies, passed=True), compact=True)
    summary["weaponAuditSha256"] = digest(args.audit)
    evidence(src, sfx, replacements, privacy, summary)
    v.save(src.checks / "verification.json", summary)
    print(f"r71 regression checks passed, {summary['total']['banks']} SFX banks, "
          f"{summary['total']['events']} events, {len(sfx['levels'])} decoded recordings, "
          f"{reg.receipt()['fresh']} new IDs, 360 Wwise selector combinations.", flush=True)
    if not summary["absoluteZeroChecks"]["passed"]:
        print(f"Absolute zero checks blocked by preserved sources: {raw}", flush=True)
    return summary


if __name__ == "__main__":
    verify(v.options())

"""Verified media edits and leaf-ID substitutions in effective v154 banks."""
from __future__ import annotations

from collections import defaultdict
from functools import lru_cache
from pathlib import Path
import hashlib
import importlib
import struct
import subprocess
import uuid
import wave

import numpy as np
from scipy import signal

import empire_audio_dsp as dsp

audit = importlib.import_module("verify-wwise-audibility")
rebase = importlib.import_module("hd2-bank-rebase")
port = importlib.import_module("empire-forge.empire_port")
audio = audit.A
BANK, STREAM = audit.BANK, audit.STREAM
sha = dsp.voices.sha
require = dsp.voices.require


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def vgmstream_cli():
    cli = rebase.find_vgmstream_cli()
    if cli is not None:
        return cli
    qa = Path.home() / "Clonedivers-QA/tools/vgmstream-r2117/unpacked/vgmstream-cli.exe"
    return qa if qa.is_file() else None


def stream_id(src, localized):
    return audit.murmur64(("content/audio/us/" if localized else "content/audio/") + str(src))


def stem(slot):
    return f"9ba626afa44a3aa3.patch_{slot}"


def native(data, index):
    baseline = audit.NativeAudioBaseline(data, index)
    baseline.native.chunk = lru_cache(128)(baseline.native.chunk)
    return baseline


class Sources:
    def __init__(self, paths, baseline=None):
        self.baseline = baseline
        self.rows = {}
        for path in paths:
            for r in audit.parse_directory(path):
                if r[1] in (BANK, STREAM):
                    self.rows[r[:2]] = path, r

    @classmethod
    def folder(cls, root, baseline=None):
        paths = sorted((p for p in root.iterdir() if port.MAIN.fullmatch(p.name)),
                       key=lambda p: int(p.name.rsplit("_", 1)[1]))
        require(paths, f"No MAIN archives in {root}")
        return cls(paths, baseline)

    def get(self, rid, kind=BANK):
        key = rid, kind
        part = int(kind == STREAM)
        if key not in self.rows:
            if self.baseline is None:
                raise KeyError(f"Missing {rid:016x}.{kind:016x}")
            return self.baseline.resource(*key, part)
        path, r = self.rows[key]
        with Path(str(path) + port.SUFFIXES[part]).open("rb") as f:
            f.seek(r[2 + part])
            data = f.read(r[7 + part])
        require(len(data) == r[7 + part] and data, f"Empty/truncated resource {key}")
        return data


def write_patch(path, banks, streams):
    items = {(bid, BANK): port.Generated((payload, b"", b""))
             for bid, payload in banks.items()}
    for sid, wem in streams.items():
        items[sid, STREAM] = port.Generated((struct.pack("<III", 0x78A3F4A5, 0, len(wem)), wem, b""))
    require(items, "No audio resources")
    path.parent.mkdir(parents=True, exist_ok=True)
    port.write_archive(path, struct.pack("<III60x", 0xF0000011, 0, 0), items, stream_alignment=256)
    reread = Sources([path])
    require(set(items) == reread.rows.keys(), "Unexpected patch directory")
    for key, item in items.items():
        require(reread.get(*key) == item.parts()[int(key[1] == STREAM)], f"Bad round trip {key}")


def _container_tail(data: bytearray, kind: int, at: int, oid_map: dict[int, int]) -> int:
    """Rewrite typed references after CAkChildren. Return the exact end offset."""
    def u32(pos: int) -> int:
        return struct.unpack_from("<I", data, pos)[0]

    def replace(pos: int) -> None:
        value = u32(pos)
        if value in oid_map:
            struct.pack_into("<I", data, pos, oid_map[value])

    def ordered(pos: int, count: int, width: int) -> int:
        end = pos + count * width
        require(end <= len(data), "Truncated switch records")
        rows = list(range(pos, end, width))
        require(rows == sorted(rows, key=u32), "Unsorted switch records")
        for row in rows:
            replace(row)
        data[pos:end] = b"".join(data[i:i+width] for i in sorted(rows, key=u32))
        return end

    if kind == 5:
        count = struct.unpack_from("<H", data, at)[0]
        at += 2
        require(at + 8*count == len(data), "Invalid playlist extent")
        for _ in range(count):
            replace(at)  # preserve the playlist order and the paired weight
            at += 8
    elif kind == 6:
        count = u32(at)
        at += 4
        for _ in range(count):
            at = ordered(at+8, u32(at+4), 4)
        at = ordered(at+4, u32(at), 13)  # SwitchNodeParams travel with their ID
    elif kind == 9:
        count = u32(at)
        at += 4
        for _ in range(count):
            rtpcs = struct.unpack_from("<H", data, at+4)[0]
            at += 6
            for _ in range(rtpcs):
                _, at = rebase.read_wwise_var_count(data, at+6)
                at += 7 + 12*struct.unpack_from("<H", data, at+5)[0]
            fades = u32(at+5)
            at += 9
            for _ in range(fades):
                replace(at)
                at += 8 + 12*u32(at+4)
        at += 1  # continuous validation flag
    return at


def mapped_payload(graph: dict, oid: int, oid_map: dict[int, int]) -> bytes:
    """Locate CAkChildren by declared membership and a fully consumed v154 tail.

    DirectParentID omits some motion/silence sources. Retain their declared
    slots. Switch and layer tables can also name children in a sibling bank.
    """
    kind, raw = graph["kinds"][oid], graph["payloads"][oid]
    if kind == 3 and len(raw) >= 6:
        target = struct.unpack_from("<I", raw, 2)[0]
        if target in oid_map:
            return raw[:2] + struct.pack("<I", oid_map[target]) + raw[6:]
    if kind not in (5, 6, 7, 9):
        return raw
    known = set(graph["children_of"].get(oid, ()))
    for pos in range(15, len(raw)-3):
        n = struct.unpack_from("<I", raw, pos)[0]
        end = pos + 4 + n*4
        if n < len(known) or end > len(raw) or not n:
            continue
        children = struct.unpack_from(f"<{n}I", raw, pos+4)
        if not known.issubset(children) or any(
            kid not in graph["sounds_by_oid"] or graph["sounds_by_oid"][kid]["plugin"] & 15 == 1
            for kid in set(children) - known
        ):
            continue
        data = bytearray(raw)
        try:
            if _container_tail(data, kind, end, oid_map) != len(data):
                continue
        except (IndexError, struct.error, ValueError):
            continue
        require(tuple(sorted(set(children))) == children, f"Unsorted CAkChildren on {oid}")
        new = sorted(oid_map.get(kid, kid) for kid in children)
        require(len(set(new)) == n, f"Duplicate CAkChildren on {oid}")
        struct.pack_into(f"<{n}I", data, pos+4, *new)
        # The last fade in a layer can itself look exactly like a child
        # array followed by zero layers. Only the outer table owns it.
        return bytes(data)
    if not known:
        # Empty random/sequence and layer nodes have no references at all.
        suffix = {5: 6, 6: 12, 7: 4, 9: 9}[kind]
        require(raw.endswith(bytes(suffix)), f"Unresolved empty container {oid}")
        return raw
    raise ValueError(f"Invalid CAkChildren or container tail on {oid}")


def mapped_routes(graph: dict, event: int, oid_map: dict[int, int]) -> tuple[dict, dict]:
    paths, opaque = audit.event_routes(graph, event)
    return {oid_map.get(oid, oid): {
        (action, tuple((oid_map.get(node, node), kind) for node, kind in chain))
        for action, chain in routes} for oid, routes in paths.items()}, opaque


class Bank:
    def __init__(self, raw):
        self.raw = raw
        self.chunks = audio.chunks(raw)
        self.media = audio.media(self.chunks)
        # Some native dependencies are media-only or BKHD-only.
        self.graph = rebase.parse_hirc_v154(self.chunks.get(b"HIRC", bytes(4)))
        self.sounds = {o: j for o, j in self.graph["sounds_by_oid"].items() if j["plugin"] & 15 == 1}
        self.events = defaultdict(set)
        for event in self.graph["events"]:
            for oid in audit.event_routes(self.graph, event)[0]:
                self.events[oid].add(event)

    def key(self, oid):
        sound = self.sounds[oid]
        cache = sound["cache_id"]
        return cache if cache and cache in self.media else sound["src_id"]

    def sid(self, oid):
        sound = self.sounds[oid]
        require(sound["stype"] in (1, 2), "Embedded sound has no stream")
        return stream_id(sound["src_id"], sound["bits"] & 1)

    def wem(self, oid, sources=None):
        if self.sounds[oid]["stype"] == 0:
            return self.media[self.key(oid)]
        return sources.get(self.sid(oid), STREAM)

    def bus(self, oid):
        return audit.R.bus_route(self.graph, oid).get("override")

    def properties(self, oid: int) -> dict[int, int]:
        """Read the v154 AkPropBundle before ranges, positioning, states and RTPCs.

        Values are raw 32-bit words. In particular property 0x4a is an integer
        loop count (zero means infinite), not a float dB value.
        """
        kind = self.graph["kinds"][oid]
        require(kind in (2, 5, 6, 7, 9) and (kind != 2 or oid in self.sounds),
                f"Unsupported NodeBaseParams object {oid}")
        data = self.graph["payloads"][oid]
        pos = 18 if kind == 2 else 0
        nfx = data[pos + 1]
        pos += 2 + (1 + 6 * nfx if nfx else 0)
        pos += 2 + 6 * data[pos + 1]
        # OverrideBusId, DirectParentID, priority flags.
        pos += 9
        count = data[pos]
        keys = data[pos + 1:pos + 1 + count]
        require(len(set(keys)) == count and pos + 1 + 5 * count <= len(data),
                f"Invalid property bundle {oid}")
        return dict(zip(keys, struct.unpack_from(f"<{count}I", data, pos + 1 + count), strict=True))

    def embedded_groups(self) -> dict[int, list[int]]:
        groups = defaultdict(list)
        for oid, sound in self.sounds.items():
            if sound["stype"] == 0:
                groups[self.key(oid)].append(oid)
        return dict(groups)

    def check_graph(self, other: Bank, oid_map: dict[int, int]) -> None:
        """Require an exact leaf bijection, including Play chains and bus owners."""
        a, b = self.graph, other.graph
        require(oid_map.keys() <= self.sounds.keys() and len(set(oid_map.values())) == len(oid_map)
                and not a["kinds"].keys() & set(oid_map.values())
                and all(0 < new < 2**32 for new in oid_map.values())
                and not any(a["children_of"].get(o) for o in oid_map), "Invalid CAkSound bijection")
        require([(k, oid_map.get(o, o)) for _, k, o, _ in a["objects_list"]] ==
                [(k, o) for _, k, o, _ in b["objects_list"]] and a["events"] == b["events"],
                "Changed hierarchy membership or events")
        require({p: [oid_map.get(o, o) for o in kids] for p, kids in a["children_of"].items() if kids} ==
                {p: kids for p, kids in b["children_of"].items() if kids}, "Changed hierarchy routing")
        for event in a["events"]:
            require(mapped_routes(a, event, oid_map) == audit.event_routes(b, event),
                    f"Changed Play routing on {event}")
        for oid, kind in a["kinds"].items():
            new = oid_map.get(oid, oid)
            original, actual = a["payloads"][oid], b["payloads"][new]
            if oid in self.sounds:
                require(new in other.sounds and original[4:5] + original[17:] == actual[4:5] + actual[17:],
                        f"Changed sound routing on {oid}")
            else:
                expected = mapped_payload(a, oid, oid_map) if oid_map else original
                require(expected == actual, f"Changed routing or container on {oid}")
            if oid in self.sounds or kind in (5, 6, 7, 9):
                route = audit.R.bus_route(a, oid)
                if route.get("owner") == oid:
                    route["owner"] = new
                require(route == audit.R.bus_route(b, new) and self.properties(oid) == other.properties(new),
                        f"Changed bus routing or properties on {oid}")

    def rebuild(self, edits, streams=None, resolve=None, *, orphan_media=None, relocate=None,
                drop_orphans=(), split=None, oid_map=None, retain=(), cache_ids=None):
        """Move embedded sources or stream caches without changing stream source IDs.

        Retain the original DIDX row when an untouched local or external alias
        still reads it. Otherwise every owner must participate in a relocation.
        """
        streams = streams or {}
        relocate = relocate or {}
        split = split or {}
        oid_map = oid_map or {}
        cache_ids = cache_ids or {}
        retain = set(retain)
        drop = set(drop_orphans)
        updates = dict(orphan_media or {})
        referenced = {j[k] for j in self.sounds.values() for k in ("src_id", "cache_id")}
        require((updates.keys() | drop) <= self.media.keys() and not drop & updates.keys()
                and not referenced & (updates.keys() | drop),
                "Orphan cleanup would affect a referenced media ID")
        moved = {self.key(o): mid for o, mid in relocate.items()}
        require(retain <= moved.keys(), "Retained row without a relocation")
        extras = dict(split.values())
        destinations = set(relocate.values()) | extras.keys()
        caches = set(cache_ids.values())
        require(len(caches) == len(cache_ids) and all(0 < k < 2**32 for k in caches)
                and caches.isdisjoint(destinations | referenced | self.media.keys())
                and all(self.sounds[o]["stype"] in (1, 2) and self.sounds[o]["cache_id"]
                        for o in cache_ids), "Invalid or occupied stream cache destination")
        require(split.keys() <= relocate.keys() and len(extras) == len(split)
                and {self.key(o) for o in split} <= {self.key(o) for o in relocate.keys() - split.keys()},
                "Split requires an independently relocated primary owner")
        require(relocate.keys() <= edits.keys() and len(destinations) == len(moved) + len(split)
                and all(0 < k < 2**32 for k in destinations)
                and destinations.isdisjoint(self.media) and destinations.isdisjoint(referenced),
                "Invalid or occupied relocation destination")
        for oid, wem in edits.items():
            key = self.key(oid)
            require(self.sounds[oid]["stype"] == 0 and key in self.media, f"Not embedded {oid}")
            require(updates.setdefault(key, wem) == wem, f"Conflicting media {key}")
        chunks = self.chunks.copy()
        hirc = bytearray(chunks[b"HIRC"])
        if oid_map:
            require(oid_map.keys() <= relocate.keys() and not destinations.intersection(oid_map.values()),
                    "Renamed CAkSound needs disjoint fresh media")
            for at, kind, oid, payload in self.graph["objects_list"]:
                if oid in oid_map:
                    require(kind == 2 and not self.graph["children_of"].get(oid), "Not a CAkSound leaf")
                    struct.pack_into("<I", hirc, at+5, oid_map[oid])
                elif kind in (3, 5, 6, 7, 9):
                    hirc[at+9:at+9+len(payload)] = mapped_payload(self.graph, oid, oid_map)
        for oid, sound in self.sounds.items():
            key = self.key(oid)
            if oid in cache_ids:
                # AkBankSourceData.uSourceID determines the archive hash, even
                # when the prefetch row was originally keyed by that source.
                struct.pack_into("<I", hirc, sound["offset"] + 18, cache_ids[oid])
                if sound["stype"] == 1:
                    extras[cache_ids[oid]] = self.media[key]
            if key in retain and oid not in relocate:
                require(oid not in edits and not sound["stype"], "Unexpected retained alias")
                continue
            if sound["src_id"] in moved or sound["cache_id"] in moved:
                require(key in moved and relocate.get(oid) == moved[key],
                        f"Unapproved shared media relocation {oid}")
                mid = split[oid][0] if oid in split else moved[key]
                struct.pack_into("<II", hirc, sound["offset"] + 14, mid, mid)
            if key in updates:
                require(oid in edits, f"Unapproved shared media edit {oid}")
                wem = split[oid][1] if oid in split else updates[key]
                struct.pack_into("<I", hirc, sound["offset"] + 9, rebase.wem_plugin_for_payload(wem))
                struct.pack_into("<I", hirc, sound["offset"] + 22, len(wem))
            if sound["stype"] in (1, 2) and self.sid(oid) in streams:
                wem = streams[self.sid(oid)]
                struct.pack_into("<I", hirc, sound["offset"] + 9, rebase.wem_plugin_for_payload(wem))
        chunks[b"HIRC"] = bytes(hirc)
        if cache_ids:
            unmoved = {j[k] for o, j in self.sounds.items() if o not in cache_ids
                       for k in ("src_id", "cache_id")}
            drop.update(self.key(o) for o in cache_ids if self.sounds[o]["stype"] == 1
                        and self.key(o) not in unmoved)
        if updates or drop or extras:
            table, data = bytearray(), bytearray()
            def add(key, wem):
                data.extend(bytes(-len(data) % 16))
                table.extend(struct.pack("<III", key, len(data), len(wem)))
                data.extend(wem)
            for key, wem in (self.media | updates | extras).items():
                if key not in drop:
                    if key in retain:
                        add(key, self.media[key])
                    add(moved.get(key, key), wem)
            chunks[b"DIDX"], chunks[b"DATA"] = bytes(table), bytes(data)
        body = b"".join(struct.pack("<4sI", tag, len(raw)) + raw for tag, raw in chunks.items())
        header = bytearray(self.raw[:16])
        struct.pack_into("<I", header, 4, len(body))
        raw = bytes(header) + body

        def prefix(src, localized, size):
            sid = stream_id(src, localized)
            return (streams[sid] if sid in streams else resolve.get(sid, STREAM))[:size]

        if streams:
            raw, changed = rebase.sync_stream_prefetches(audio, raw, prefix)
            allowed = {cache_ids.get(o, self.key(o)) for o, j in self.sounds.items()
                       if j["stype"] == 1 and self.sid(o) in streams}
            require(set(changed) <= allowed, "Unplanned inherited prefetch edit")
        self.check_graph(Bank(raw), oid_map)
        return raw


def pcm(wem):
    codec, fmt, raw = rebase.inspect_wem_riff(wem)
    require(len(wem) == struct.unpack_from("<I", wem, 4)[0] + 8, "Truncated PCM")
    require(rebase.is_valid_wwise_pcm_fmt(codec, fmt) and raw, "Invalid PCM format")
    channels, rate, byte_rate, align = struct.unpack_from("<HIIH", fmt, 2)
    require(rate > 0 and byte_rate == rate * align and not len(raw) % align, "PCM alignment")
    data = np.frombuffer(raw, "<i2").astype(float) / 32768.
    return rate, data if channels == 1 else data.reshape(-1, channels)


def decode_many(wems, work):
    """Decode a keyed batch without looping. Never trust cached WAVs from another run."""
    result = {}
    encoded = {}
    for key, wem in wems.items():
        plugin = rebase.wem_plugin_for_payload(wem)
        if plugin == rebase.PLUGIN_PCM:
            rate, samples = pcm(wem)
            result[key] = signal.resample_poly(samples, dsp.RATE, rate, axis=0) if rate != dsp.RATE else samples
        else:
            dsp.voices.wem(wem, plugin)  # includes packet extents
            encoded[key] = wem
    if not encoded:
        return result
    cli = vgmstream_cli()
    require(cli, "Set VGMSTREAM_CLI to a local vgmstream-cli binary")
    folder = work / f"decode-{uuid.uuid4().hex}"
    folder.mkdir(parents=True)
    try:
        items = list(encoded.items())
        for start in range(0, len(items), 48):
            batch = items[start:start+48]
            names = [f"{i}.wem" for i in range(len(batch))]
            for name, (_, wem) in zip(names, batch, strict=True):
                (folder / name).write_bytes(wem)
            subprocess.run([str(cli), "-i", *names], cwd=folder, check=True, capture_output=True)
            for name, (key, wem) in zip(names, batch, strict=True):
                path = folder / (name + ".wav")
                with wave.open(str(path), "rb") as reader:
                    ch, width, rate, count = reader.getparams()[:4]
                    data = reader.readframes(count)
                expected = struct.unpack_from("<I", rebase.inspect_wem_riff(wem)[1], 24)[0]
                require(count == expected and width == 2 and len(data) == count * width * ch,
                        f"Decode length {count} vs {expected} for {key}")
                samples = np.frombuffer(data, "<i2").astype(float) / 32768.
                if ch > 1:
                    samples = samples.reshape(-1, ch)
                if rate != dsp.RATE:
                    samples = signal.resample_poly(samples, dsp.RATE, rate, axis=0)
                result[key] = samples
                path.unlink()
                (folder / name).unlink()
    finally:
        for path in folder.iterdir():
            if path.name.endswith((".wem", ".wem.wav")):
                path.unlink()
        folder.rmdir()
    return result

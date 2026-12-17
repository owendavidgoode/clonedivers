#!/usr/bin/env python3
"""Graph-aware and sound_id-aware Wwise v154 bank rebaser for Helldivers 2.

Preserves:
1. Native Build 25480438 HIRC routing, containers, events, and non-media chunks.
2. Custom embedded WEM replacements by media_id AND custom CAkSound.uSourceID
   remaps by sound_id (oid) when old_stype == 0 and old_src_id in old_media
   (plus optional cross-bank / refactored-container donors).
3. Verified winning external PCM (.stream) codec overrides (0x10001) on stype=2
   and aligned PCM prefetches on stype=1.
4. Isolated custom appended event subgraphs (such as clonedivers_lego_yoda_death
   0xf1bc14ba in Helldiver_Standard_VO).
5. Zero-Dead-Event & Zero-Partial-Mute-Vanilla invariant (unmute_collateral_silence):
   keeps silent mute WEMs ONLY on dedicated parallel layers of active custom events,
   fills mixed custom+muted CAkRanSeqCntr siblings cleanly, restores stock 25480438
   media on any DEAD or PARTIAL_MUTED_VAN event/branch, and isolates shared mute
   media_ids via private mute_media_ids.
"""
from __future__ import annotations

from collections import defaultdict
from collections.abc import Callable, Iterable
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
from typing import Any
import wave

PLUGIN_VORBIS = 0x00040001
PLUGIN_PCM = 0x00010001
ALLOWED_MEDIA_PLUGINS = (PLUGIN_VORBIS, PLUGIN_PCM)
YODA_DEATH_EVENT_ID = 0xF1BC14BA  # fnv1("clonedivers_lego_yoda_death")
SILENT_PEAK_THRESHOLD = 2

_VGMSTREAM_PEAK_CACHE: dict[str, int] = {}


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def find_vgmstream_cli(explicit: Path | str | None = None) -> Path | None:
    if explicit is not None:
        p = Path(explicit)
        return p if p.is_file() else None
    env = os.environ.get("VGMSTREAM_CLI")
    if env:
        p = Path(env)
        if p.is_file():
            return p
    which = shutil.which("vgmstream-cli")
    return Path(which) if which else None


def inspect_wem_riff(wem: bytes) -> tuple[int, bytes, bytes | None]:
    """Return (fmt_tag, fmt_data, data_chunk_or_None) for a RIFF WAVE WEM."""
    if len(wem) < 12 or wem[:4] != b"RIFF" or wem[8:12] != b"WAVE":
        raise ValueError("Authored media is not RIFF WAVE")
    pos = 12
    fmt_tag: int | None = None
    fmt_data = b""
    data_payload: bytes | None = None
    while pos + 8 <= len(wem):
        tag, size = struct.unpack_from("<4sI", wem, pos)
        chunk_body = wem[pos + 8 : min(len(wem), pos + 8 + size)]
        if tag == b"fmt ":
            if len(chunk_body) < 2:
                raise ValueError("Truncated WEM fmt chunk")
            fmt_tag = struct.unpack_from("<H", chunk_body, 0)[0]
            fmt_data = chunk_body
        elif tag == b"data":
            data_payload = chunk_body
            if fmt_tag is not None:
                break
        pos += 8 + size + (size % 2)
    if fmt_tag is None:
        raise ValueError("Missing fmt chunk in RIFF WAVE media")
    return fmt_tag, fmt_data, data_payload


def is_valid_wwise_pcm_fmt(fmt_tag: int, fmt_data: bytes) -> bool:
    if fmt_tag == 0x0001 and len(fmt_data) >= 16:
        channels = struct.unpack_from("<H", fmt_data, 2)[0]
        block_align = struct.unpack_from("<H", fmt_data, 12)[0]
        bits = struct.unpack_from("<H", fmt_data, 14)[0]
        return bits == 16 and channels >= 1 and block_align == 2 * channels
    if fmt_tag == 0xFFFE and len(fmt_data) == 24:
        channels = struct.unpack_from("<H", fmt_data, 2)[0]
        block_align = struct.unpack_from("<H", fmt_data, 12)[0]
        bits = struct.unpack_from("<H", fmt_data, 14)[0]
        ext_size = struct.unpack_from("<H", fmt_data, 16)[0]
        return ext_size == 6 and bits == 16 and channels >= 1 and block_align == 2 * channels
    return False


def donor_identity(wem: bytes) -> tuple[bytes, str]:
    """Ignore RIFF padding and ancillary chunks when counting distinct donors."""
    _, fmt, samples = inspect_wem_riff(wem)
    if not samples:
        raise ValueError("Empty donor recording")
    return fmt, sha256_hex(samples)


def wem_plugin_for_payload(wem: bytes) -> int:
    """Determine Wwise PluginID (0x40001 Vorbis or 0x10001 PCM) from RIFF WAVE header."""
    fmt_tag, fmt_data, _ = inspect_wem_riff(wem)
    if fmt_tag == 0xFFFF:
        return PLUGIN_VORBIS
    if is_valid_wwise_pcm_fmt(fmt_tag, fmt_data):
        return PLUGIN_PCM
    raise ValueError(f"Unsupported WEM format tag 0x{fmt_tag:04x} (fmt_len={len(fmt_data)})")


def _pcm16_peak(data: bytes) -> int:
    if not data:
        return 0
    try:
        import numpy as np
    except ImportError:
        samples = memoryview(data).cast("h")
        return max(max(samples), -min(samples))
    samples = np.frombuffer(data, dtype="<i2")
    return max(int(samples.max()), -int(samples.min()))


def decode_wem_peak(wem: bytes, vgmstream_cli: Path | None = None) -> int | None:
    """Decode max absolute 16-bit PCM sample amplitude [0..32768] for a WEM.

    Uses zero-dependency pure-Python unpacking for PCM/Wwise-PCM and synthetic
    all-zero Vorbis test payloads, and caches vgmstream-cli results by SHA-256
    for real encoded Vorbis WEMs.
    """
    if len(wem) < 12 or wem[:4] != b"RIFF" or wem[8:12] != b"WAVE":
        return None
    try:
        fmt_tag, fmt_data, data_payload = inspect_wem_riff(wem)
    except ValueError:
        return None
    if is_valid_wwise_pcm_fmt(fmt_tag, fmt_data) and data_payload is not None:
        return _pcm16_peak(data_payload)
    if fmt_tag == 0xFFFF and data_payload is not None and len(data_payload) > 0 and not any(data_payload):
        return 0

    digest = sha256_hex(wem)
    if digest in _VGMSTREAM_PEAK_CACHE:
        return _VGMSTREAM_PEAK_CACHE[digest]

    cli = find_vgmstream_cli(vgmstream_cli)
    if cli is None:
        return None

    with tempfile.TemporaryDirectory() as td:
        td_path = Path(td)
        in_wem = td_path / "in.wem"
        out_wav = td_path / "out.wav"
        in_wem.write_bytes(wem)
        proc = subprocess.run([str(cli), "-i", "-o", str(out_wav), str(in_wem)], capture_output=True)
        if proc.returncode != 0 or not out_wav.is_file():
            return None
        with wave.open(str(out_wav), "rb") as wf:
            frames = wf.readframes(wf.getnframes())
            if wf.getsampwidth() != 2 or len(frames) < 2:
                return None
            else:
                peak = _pcm16_peak(frames)
        _VGMSTREAM_PEAK_CACHE[digest] = peak
        return peak


def precompute_wem_peaks(
    wems: Iterable[bytes],
    *,
    max_bytes: int | None = None,
    vgmstream_cli: Path | None = None,
    cache_path: Path | None = None,
    workers: int = 16,
) -> dict[str, int]:
    """Batch-decode peaks for unique WEMs <= max_bytes across multiple worker threads."""
    if cache_path is not None and cache_path.is_file():
        cached = json.loads(cache_path.read_text(encoding="utf-8"))
        for k, v in cached.items():
            if isinstance(v, int) and v >= 0:
                _VGMSTREAM_PEAK_CACHE[k] = v

    todo: dict[str, bytes] = {}
    results: dict[str, int] = {}
    for w in wems:
        if max_bytes is not None and len(w) > max_bytes:
            continue
        h = sha256_hex(w)
        if h in _VGMSTREAM_PEAK_CACHE:
            results[h] = _VGMSTREAM_PEAK_CACHE[h]
            continue
        # Fast pure-Python PCM / synthetic check first
        if len(w) >= 12 and w[:4] == b"RIFF" and w[8:12] == b"WAVE":
            try:
                fmt_tag, fmt_data, data_payload = inspect_wem_riff(w)
                if is_valid_wwise_pcm_fmt(fmt_tag, fmt_data) and data_payload is not None:
                    pk = _pcm16_peak(data_payload)
                    _VGMSTREAM_PEAK_CACHE[h] = pk
                    results[h] = pk
                    continue
                if fmt_tag == 0xFFFF and data_payload is not None and len(data_payload) > 0 and not any(data_payload):
                    _VGMSTREAM_PEAK_CACHE[h] = 0
                    results[h] = 0
                    continue
            except ValueError:
                pass
        todo[h] = w

    cli = find_vgmstream_cli(vgmstream_cli)
    if todo and cli is not None:
        with tempfile.TemporaryDirectory() as td:
            td_path = Path(td)

            def decode_batch(batch):
                # vgmstream writes <input>.wav for each input. Short relative
                # names keep Windows command lines bounded even under long TEMP paths.
                names = [f"{idx}.wem" for idx, _, _ in batch]
                for name, (_, _, raw) in zip(names, batch):
                    (td_path / name).write_bytes(raw)
                proc = subprocess.run([str(cli.resolve()), "-i", *names],
                                      cwd=td_path, capture_output=True)
                try:
                    if proc.returncode:
                        return []
                    decoded = []
                    for name, (_, digest, _) in zip(names, batch):
                        output = td_path / (name + ".wav")
                        if not output.is_file():
                            continue
                        with wave.open(str(output), "rb") as wf:
                            frames = wf.readframes(wf.getnframes())
                            if (wf.getsampwidth() != 2 or not frames or
                                    len(frames) != 2 * wf.getnchannels() * wf.getnframes()):
                                continue
                        decoded.append((digest, _pcm16_peak(frames)))
                    return decoded
                finally:
                    for name in names:
                        (td_path / name).unlink()
                        (td_path / (name + ".wav")).unlink(missing_ok=True)

            items = [(idx, h, raw) for idx, (h, raw) in enumerate(todo.items())]
            batches = (items[i:i+48] for i in range(0, len(items), 48))
            with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, workers)) as ex:
                for decoded in ex.map(decode_batch, batches):
                    _VGMSTREAM_PEAK_CACHE.update(decoded)
                    results.update(decoded)

    if cache_path is not None:
        cache_path.parent.mkdir(parents=True, exist_ok=True)
        cache_path.write_text(json.dumps(_VGMSTREAM_PEAK_CACHE, sort_keys=True) + "\n", encoding="utf-8")

    return results


def is_silent_wem(
    wem: bytes,
    detector: Callable[[bytes], bool] | set[str] | frozenset[str] | dict[str, int] | None = None,
) -> bool:
    """Use decoded peaks regardless of file size, including long muted loops."""
    if callable(detector):
        return bool(detector(wem))
    if isinstance(detector, dict):
        h = sha256_hex(wem)
        if h in detector:
            return 0 <= detector[h] <= SILENT_PEAK_THRESHOLD
    elif isinstance(detector, (set, frozenset)):
        h = sha256_hex(wem)
        if h in detector or wem in detector:  # type: ignore[operator]
            return True
    pk = decode_wem_peak(wem)
    return pk is not None and 0 <= pk <= SILENT_PEAK_THRESHOLD


def read_wwise_var_count(buf: bytes, pos: int) -> tuple[int, int]:
    acc = 0
    while True:
        b = buf[pos]
        pos += 1
        acc = (acc << 7) | (b & 0x7F)
        if not (b & 0x80):
            return acc, pos


def _node_route_v154(kind: int, payload: bytes, plugin: int = 0) -> tuple[int, int] | None:
    """Extract OverrideBusId and DirectParentID from Wwise v154 NodeBaseParams."""
    candidates: tuple[int, ...]
    if kind == 2:
        if (plugin & 0xF) == 2:
            # Source plugin (AkSilence / AkMotion): try standard 18, then 18+4+uSize and 5+4+uSize
            offs = [18]
            for base in (18, 5):
                if base + 4 <= len(payload):
                    usz = struct.unpack_from("<I", payload, base)[0]
                    if base + 4 + usz <= len(payload):
                        offs.append(base + 4 + usz)
            candidates = tuple(offs)
        else:
            candidates = (18,)
    elif kind in (5, 6, 7, 9, 10, 11, 12, 13):
        candidates = (0,)
    else:
        return None

    for nbp in candidates:
        if nbp + 12 > len(payload):
            continue
        nfx = payload[nbp + 1]
        off = nbp + 2 + (1 + 6 * nfx if nfx else 0)
        if off + 2 > len(payload):
            continue
        nmeta = payload[off + 1]
        off += 2 + 6 * nmeta
        if off + 8 > len(payload):
            continue
        return struct.unpack_from("<II", payload, off)
    return None


def _parse_direct_parent_v154(kind: int, payload: bytes, plugin: int = 0) -> int | None:
    route = _node_route_v154(kind, payload, plugin)
    return route[1] if route else None


def parse_hirc_v154(hirc: bytes) -> dict[str, Any]:
    """Parse Wwise v154 HIRC chunk into objects, sound table, and event->container->sound graph."""
    objects_list: list[tuple[int, int, int, bytes]] = []  # (offset, kind, oid, payload)
    kinds: dict[int, int] = {}
    payloads: dict[int, bytes] = {}
    offsets: dict[int, int] = {}
    sounds_by_oid: dict[int, dict[str, int]] = {}
    events: dict[int, list[int]] = {}
    play_actions: dict[int, int] = {}
    parent_of: dict[int, int] = {}
    buses: dict[int, int] = {}
    children_of: dict[int, list[int]] = defaultdict(list)

    if len(hirc) <= 4:
        if len(hirc) == 4 and struct.unpack_from("<I", hirc, 0)[0] != 0:
            raise ValueError("Hierarchy source metadata count mismatch")
        return {
            "objects_list": objects_list,
            "kinds": kinds,
            "payloads": payloads,
            "offsets": offsets,
            "sounds_by_oid": sounds_by_oid,
            "events": events,
            "play_actions": play_actions,
            "parent_of": parent_of,
            "buses": buses,
            "children_of": children_of,
        }

    count = struct.unpack_from("<I", hirc, 0)[0]
    at = 4
    for _ in range(count):
        if at + 9 > len(hirc):
            raise ValueError("Truncated hierarchy object")
        kind, size, oid = struct.unpack_from("<BII", hirc, at)
        end = at + 5 + size
        if size < 4 or end > len(hirc):
            raise ValueError("Truncated hierarchy object")
        payload = bytes(hirc[at + 9 : end])
        objects_list.append((at, kind, oid, payload))
        kinds[oid] = kind
        payloads[oid] = payload
        offsets[oid] = at
        if kind == 2:
            if size < 22:
                raise ValueError("Truncated Sound source metadata")
            plugin, stype, src_id, cache_id, mem_sz, bits = struct.unpack_from("<IBIIIB", payload, 0)
            sounds_by_oid[oid] = {
                "offset": at,
                "plugin": plugin,
                "stype": stype,
                "src_id": src_id,
                "cache_id": cache_id,
                "mem_size": mem_sz,
                "bits": bits,
            }
        elif kind == 3:
            if len(payload) < 2 or (payload[1] == 4 and len(payload) < 7):
                raise ValueError(f"Truncated action or Play target {oid}")
            if payload[1] == 4 and not payload[6] & 1:
                play_actions[oid] = struct.unpack_from("<I", payload, 2)[0]
        elif kind == 4:
            if not payload:
                raise ValueError(f"Truncated event action list {oid}")
            # Support synthetic 4-byte empty event payloads in legacy unit tests (`bytes(4)` -> n_act=0)
            n_act, pos = read_wwise_var_count(payload, 0)
            if pos + 4 * n_act <= len(payload):
                events[oid] = [struct.unpack_from("<I", payload, pos + 4 * i)[0] for i in range(n_act)]
            else:
                raise ValueError(f'Truncated event action list {oid}')
        at = end

    if at != len(hirc):
        raise ValueError("Hierarchy source metadata count mismatch")

    for event, actions in events.items():
        for action in actions:
            if action in kinds and kinds[action] != 3:
                raise ValueError(f"Event {event} references non-action {action}")

    for _, kind, oid, payload in objects_list:
        if kind not in (2, 5, 6, 7, 9, 10, 11, 12, 13):
            continue
        plg = sounds_by_oid[oid]["plugin"] if kind == 2 else 0
        route = _node_route_v154(kind, payload, plg)
        if route is None:
            continue
        buses[oid], pid = route
        if pid is not None and pid != 0:
            parent_of[oid] = pid
            children_of[pid].append(oid)

    return {
        "objects_list": objects_list,
        "kinds": kinds,
        "payloads": payloads,
        "offsets": offsets,
        "sounds_by_oid": sounds_by_oid,
        "events": events,
        "play_actions": play_actions,
        "parent_of": parent_of,
        "buses": buses,
        "children_of": children_of,
    }


def subtree_media_sounds(node_id: int, children_of: dict[int, list[int]], sounds_by_oid: dict[int, dict[str, int]]) -> list[int]:
    leaves: list[int] = []
    seen: set[int] = set()
    stack = [node_id]
    while stack:
        nid = stack.pop()
        if nid in seen:
            continue
        seen.add(nid)
        if nid in sounds_by_oid:
            if (sounds_by_oid[nid]["plugin"] & 0xF) == 1:
                leaves.append(nid)
        else:
            stack.extend(reversed(children_of.get(nid, ())))
    return leaves


def event_media_sounds(
    event_id: int,
    events: dict[int, list[int]],
    play_actions: dict[int, int],
    children_of: dict[int, list[int]],
    sounds_by_oid: dict[int, dict[str, int]],
) -> list[int]:
    leaves: list[int] = []
    seen: set[int] = set()
    for act_id in events.get(event_id, ()):
        if act_id not in play_actions:
            continue
        for sid in subtree_media_sounds(play_actions[act_id], children_of, sounds_by_oid):
            if sid not in seen:
                seen.add(sid)
                leaves.append(sid)
    return leaves


def sync_stream_prefetches(audio, bank: bytes, resolve_prefix: Callable[[int, bool, int], bytes]) -> tuple[bytes, list[int]]:
    """Refresh type-1 DATA prefixes after resolving pack precedence and language.

    Codec compatibility alone does not establish that a donor prefix belongs
    to the winning stream. Keep bank offsets, sizes and HIRC bytes unchanged.
    """
    chunks = audio.chunks(bank)
    media = audio.media(chunks)
    graph = parse_hirc_v154(chunks.get(b"HIRC", bytes(4)))
    prefixes: dict[int, bytes] = {}
    for sound in graph["sounds_by_oid"].values():
        if sound["stype"] != 1 or (sound["plugin"] & 15) != 1:
            continue
        src, cache = sound["src_id"], sound["cache_id"]
        key = cache if cache and cache in media else src
        size = sound["mem_size"]
        if not size or key not in media or len(media[key]) != size:
            raise ValueError(f"Invalid prefetch size for media {key}")
        prefix = resolve_prefix(src, bool(sound["bits"] & 1), size)
        if len(prefix) != size or wem_plugin_for_payload(prefix) != sound["plugin"]:
            raise ValueError(f"Stream prefix length or codec mismatch for media {src}")
        if prefixes.setdefault(key, prefix) != prefix:
            raise ValueError(f"Conflicting stream prefixes for shared cache {key}")

    changes = {k: v for k, v in prefixes.items() if v != media[k]}
    if not changes:
        return bank, []
    data = bytearray(chunks[b"DATA"])
    for key, offset, size in struct.iter_unpack("<III", chunks[b"DIDX"]):
        if key in changes:
            data[offset:offset + size] = changes[key]
    chunks[b"DATA"] = bytes(data)
    result = bank[:16] + b"".join(struct.pack("<4sI", tag, len(raw)) + raw for tag, raw in chunks.items())
    if len(result) != len(bank) or audio.media(audio.chunks(result)) != media | changes:
        raise ValueError("Prefetch repair changed unrelated media")
    return result, sorted(changes)


def rebase_bank(
    audio,
    old: bytes,
    current: bytes,
    stream_pcm_media: set[int] | None = None,
    *,
    silent_media_detector: Callable[[bytes], bool] | set[str] | frozenset[str] | dict[str, int] | None = None,
    extra_old_banks: list[bytes] | None = None,
    unmute_collateral: bool = True,
    preserve_yoda_death: bool = True,
) -> tuple[bytes, dict[int, bytes], dict[str, Any]]:
    """Keep native routing and authored media; preserve uSourceID remaps and heal collateral silence."""
    old_chunks, current_chunks = audio.chunks(old), audio.chunks(current)
    old_media, current_media = audio.media(old_chunks), audio.media(current_chunks)

    old_hirc_raw = old_chunks.get(b"HIRC", bytes(4))
    cur_hirc_raw = current_chunks.get(b"HIRC", bytes(4))
    old_graph = parse_hirc_v154(old_hirc_raw)
    cur_graph = parse_hirc_v154(cur_hirc_raw)

    # Combined donor lookup for cross-bank refactored containers (e.g. old weapons_superearth -> cur weapons_bots)
    donor_media = dict(old_media)
    donor_sounds_by_oid = dict(old_graph["sounds_by_oid"])
    donor_graphs = [old_graph]
    for extra_raw in extra_old_banks or ():
        ex_chunks = audio.chunks(extra_raw)
        for mid, wem in audio.media(ex_chunks).items():
            donor_media.setdefault(mid, wem)
        ex_graph = parse_hirc_v154(ex_chunks.get(b"HIRC", bytes(4)))
        for oid, sinfo in ex_graph["sounds_by_oid"].items():
            donor_sounds_by_oid.setdefault(oid, sinfo)
        donor_graphs.append(ex_graph)

    # Map current sounds by media_id as well (for legacy media_id-level checks & migrations)
    old_sounds_by_media: dict[int, dict[str, int]] = {}
    for sinfo in old_graph["sounds_by_oid"].values():
        old_sounds_by_media.setdefault(sinfo["src_id"], sinfo)

    cur_sounds_by_media: dict[int, dict[str, int]] = {}
    for sinfo in cur_graph["sounds_by_oid"].values():
        cur_sounds_by_media.setdefault(sinfo["src_id"], sinfo)

    migrations: dict[int, bytes] = {}
    absent: list[int] = []
    codec_changes: list[dict[str, Any]] = []
    plugin_overrides: dict[int, int] = {}

    # 1. Media-ID intersection codec & stream-type migration validation (preserves all existing contracts)
    for identity in old_sounds_by_media.keys() & cur_sounds_by_media.keys():
        old_s = old_sounds_by_media[identity]
        cur_s = cur_sounds_by_media[identity]
        old_codec, old_stream = old_s["plugin"], old_s["stype"]
        codec, stream = cur_s["plugin"], cur_s["stype"]
        if codec != old_codec:
            if identity in old_media:
                wem = old_media[identity]
                fmt_tag, fmt_data, _ = inspect_wem_riff(wem)
                expected_fmt = {PLUGIN_VORBIS: 0xFFFF, PLUGIN_PCM: 1}.get(codec)
                if fmt_tag != expected_fmt:
                    wwise_pcm = fmt_tag == 0xFFFE and is_valid_wwise_pcm_fmt(fmt_tag, fmt_data)
                    if codec == PLUGIN_VORBIS and old_codec == PLUGIN_PCM and wwise_pcm:
                        plugin_overrides[identity] = old_codec
                    else:
                        raise ValueError(
                            f"Embedded authored codec requires transcoding: {identity}/{old_codec:x}->{codec:x}/WEM={fmt_tag}"
                        )
            codec_changes.append(
                {
                    "media": identity,
                    "oldPlugin": old_codec,
                    "nativePlugin": codec,
                    "streamType": stream,
                    "needsEffectiveWemFormatCheck": identity not in old_media,
                    "authoredEmbeddedFormatVerified": identity in old_media,
                }
            )
        if old_stream != stream:
            if old_stream != 0 or stream not in (1, 2) or codec != PLUGIN_VORBIS:
                raise ValueError(
                    f"Unreviewed source migration {identity}: {old_stream}->{stream}, codec {codec:08x}, authored={identity in old_media}"
                )
            if identity in old_media:
                migrations[identity] = old_media[identity]
            else:
                absent.append(identity)

    # 2. Seed `merged` DIDX dictionary from current_media + matching old_media
    merged: dict[int, bytes] = {}
    for identity, payload in current_media.items():
        authored = old_media.get(identity)
        if authored is None:
            merged[identity] = payload
            continue
        source = cur_sounds_by_media.get(identity)
        if source and source["stype"] == 1:
            if identity in plugin_overrides:
                if stream_pcm_media is not None and identity not in stream_pcm_media:
                    del plugin_overrides[identity]
                    merged[identity] = payload
                else:
                    merged[identity] = authored
            else:
                prefetch = source["mem_size"]
                if prefetch != len(payload) or len(authored) < prefetch:
                    raise ValueError("Native prefetch/media length contract needs review")
                merged[identity] = authored[:prefetch]
        else:
            # Verify embedded codec if authored differs from stock
            if authored != payload and source and source["plugin"] in ALLOWED_MEDIA_PLUGINS:
                w_plg = wem_plugin_for_payload(authored)
                if w_plg != source["plugin"]:
                    plugin_overrides[identity] = w_plg
            merged[identity] = authored

    # Track desired per-CAkSound (by sound_id `oid`) fields in new_hirc
    desired_sounds: dict[int, dict[str, int]] = {
        oid: dict(sinfo) for oid, sinfo in cur_graph["sounds_by_oid"].items()
    }

    # Apply media_id-based plugin overrides, stream_pcm_media, and sizes to desired_sounds first
    for oid, sinfo in desired_sounds.items():
        cur_src = sinfo["src_id"]
        cur_cache = sinfo["cache_id"]
        stype = sinfo["stype"]
        plg_ov = plugin_overrides.get(cur_src)
        if stype == 2 and stream_pcm_media is not None and cur_src in stream_pcm_media and sinfo["plugin"] == PLUGIN_VORBIS:
            plg_ov = PLUGIN_PCM
        if plg_ov is not None:
            sinfo["plugin"] = plg_ov
        emb_key = cur_cache if (cur_cache != 0 and cur_cache in merged) else cur_src
        if (stype == 0 or (stype == 1 and cur_src in plugin_overrides)) and emb_key in merged:
            actual = len(merged[emb_key])
            if sinfo["mem_size"] != actual:
                if sinfo["plugin"] not in ALLOWED_MEDIA_PLUGINS:
                    raise ValueError("Unreviewed embedded source-size codec")
                sinfo["mem_size"] = actual

    # 3. Preserve custom CAkSound.uSourceID remaps by sound_id (`oid`) when old_stype == 0 and old_src_id in donor_media
    remapped_oids: set[int] = set()
    for oid, cur_s in cur_graph["sounds_by_oid"].items():
        if cur_s["stype"] != 0 or (cur_s["plugin"] & 0xF) != 1:
            continue
        old_s = donor_sounds_by_oid.get(oid)
        if old_s is None or old_s["stype"] != 0 or (old_s["plugin"] & 0xF) != 1:
            continue
        old_src = old_s["src_id"]
        old_cache = old_s["cache_id"]
        old_emb_key = old_cache if (old_cache != 0 and old_cache in donor_media) else old_src
        if old_src == cur_s["src_id"] and old_emb_key == (cur_s["cache_id"] if (cur_s["cache_id"] != 0 and cur_s["cache_id"] in current_media) else cur_s["src_id"]):
            # If oid came from extra_old_banks (same src_id or different), carry donor media if not already in old_media
            if oid not in old_graph["sounds_by_oid"] and old_emb_key in donor_media:
                wem = donor_media[old_emb_key]
                w_plg = wem_plugin_for_payload(wem)
                merged[old_emb_key] = wem
                desired_sounds[oid].update(plugin=w_plg, mem_size=len(wem))
            continue
        if old_emb_key not in donor_media:
            continue
        wem = donor_media[old_emb_key]
        cur_emb_key = cur_s["cache_id"] if (cur_s["cache_id"] != 0 and cur_s["cache_id"] in current_media) else cur_s["src_id"]
        if cur_emb_key in current_media and wem == current_media[cur_emb_key]:
            # Untouched vanilla audio whose uSourceID Arrowhead rotated in 25480438; keep native ID without duplicating DIDX.
            continue
        w_plg = wem_plugin_for_payload(wem)
        merged[old_emb_key] = wem
        target_cache = old_cache if (old_cache != 0 and old_cache == old_emb_key) else old_src
        if target_cache != old_emb_key:
            merged[old_src] = wem
            target_cache = old_src
        desired_sounds[oid].update(
            plugin=w_plg,
            stype=0,
            src_id=old_src,
            cache_id=target_cache,
            mem_size=len(wem),
        )
        remapped_oids.add(oid)

    # 3b. Surviving CAkRanSeqCntr container migration when Build 25480438 regenerated child CAkSound IDs
    # under an existing RanSeqCntr ID (e.g. refactored weapon containers).
    for rid, rkind in cur_graph["kinds"].items():
        if rkind != 5:
            continue
        cur_children = [
            c for c in cur_graph["children_of"].get(rid, ())
            if c in desired_sounds and desired_sounds[c]["stype"] == 0 and (desired_sounds[c]["plugin"] & 0xF) == 1
        ]
        if not cur_children or any(c in donor_sounds_by_oid for c in cur_children):
            continue
        # Check if any donor graph had this exact CAkRanSeqCntr with >= 1 custom audible stype=0 leaf!
        donor_custom_sources: list[tuple[int, int, bytes]] = []
        for dg in donor_graphs:
            if dg["kinds"].get(rid) != 5:
                continue
            for oc in dg["children_of"].get(rid, ()):
                os_info = dg["sounds_by_oid"].get(oc)
                if os_info is None or os_info["stype"] != 0 or (os_info["plugin"] & 0xF) != 1:
                    continue
                o_emb = os_info["cache_id"] if (os_info["cache_id"] != 0 and os_info["cache_id"] in donor_media) else os_info["src_id"]
                if o_emb not in donor_media:
                    continue
                w = donor_media[o_emb]
                if w != current_media.get(o_emb) and not is_silent_wem(w, silent_media_detector):
                    donor_custom_sources.append((o_emb, wem_plugin_for_payload(w), w))
            if donor_custom_sources:
                break
        if donor_custom_sources:
            distinct = {donor_identity(w) for _, _, w in donor_custom_sources}
            if len(distinct) != len(donor_custom_sources) or len(distinct) < len(cur_children):
                raise ValueError(f"Duplicate or insufficient audible donors for container {rid}")
            for cid, (mid, w_plg, w) in zip(cur_children, donor_custom_sources):
                merged[mid] = w
                desired_sounds[cid].update(plugin=w_plg, stype=0, src_id=mid, cache_id=mid, mem_size=len(w))
                remapped_oids.add(cid)

    # 4. Graph-aware Zero-Dead-Event & Zero-Partial-Mute-Vanilla Anti-Silence Pass (`unmute_collateral_silence`)
    unmuted_sound_count = 0
    ranseq_filled_sound_count = 0
    private_mute_allocations = 0
    if unmute_collateral and b"HIRC" in current_chunks and cur_graph["sounds_by_oid"]:
        def _emb_key_for(s: dict[str, int], media_dict: dict[int, bytes]) -> int:
            cid = s["cache_id"]
            return cid if (cid != 0 and cid in media_dict) else s["src_id"]

        def _classify_sound(oid: int) -> str:
            s = desired_sounds[oid]
            if (s["plugin"] & 0xF) != 1:
                return "NON_MEDIA"
            if s["stype"] in (1, 2):
                # External or prefetched stream: check stype=1 prefetch if custom
                if s["stype"] == 1:
                    ek = _emb_key_for(s, merged)
                    cur_ek = _emb_key_for(cur_graph["sounds_by_oid"][oid], current_media)
                    if ek in merged and merged[ek] != current_media.get(cur_ek):
                        return "CUST_AUD"
                return "STREAM_AUD"
            ek = _emb_key_for(s, merged)
            if ek not in merged:
                return "EXTERNAL_BANK"
            wem = merged[ek]
            cur_s = cur_graph["sounds_by_oid"][oid]
            cur_ek = _emb_key_for(cur_s, current_media)
            stock_wem = current_media.get(cur_ek)
            if stock_wem is not None and wem == stock_wem:
                return "VANILLA_AUD"
            if is_silent_wem(wem, silent_media_detector):
                if stock_wem is not None and is_silent_wem(stock_wem, silent_media_detector):
                    return "VANILLA_AUD"
                return "SILENT_MUTE"
            return "CUST_AUD"

        sound_class = {oid: _classify_sound(oid) for oid in desired_sounds}

        # 4a. Fill mixed (CUST_AUD + SILENT_MUTE) direct children inside the same CAkRanSeqCntr (kind 5)
        for rid, rkind in cur_graph["kinds"].items():
            if rkind != 5:
                continue
            direct_media_children = [
                c for c in cur_graph["children_of"].get(rid, ())
                if c in desired_sounds and (desired_sounds[c]["plugin"] & 0xF) == 1
            ]
            cust_children = [
                c for c in direct_media_children
                if sound_class[c] == "CUST_AUD" and desired_sounds[c]["stype"] == 0
            ]
            mute_children = [
                c for c in direct_media_children
                if sound_class[c] == "SILENT_MUTE" and desired_sounds[c]["stype"] == 0
            ]
            if cust_children and mute_children:
                donors = [desired_sounds[c] for c in cust_children]
                unique = {donor_identity(merged[_emb_key_for(s, merged)]): s for s in donors}
                if len(unique) < len(mute_children):
                    raise ValueError(f"Insufficient distinct sibling donors for container {rid}")
                for m_oid, donor_c in zip(mute_children, unique.values()):
                    desired_sounds[m_oid].update(
                        plugin=donor_c["plugin"],
                        stype=0,
                        src_id=donor_c["src_id"],
                        cache_id=donor_c["cache_id"],
                        mem_size=donor_c["mem_size"],
                        bits=donor_c["bits"],
                    )
                    sound_class[m_oid] = "CUST_AUD"
                    ranseq_filled_sound_count += 1

        # Build event reachability map: sound_oid -> list[event_id] and event_id -> list[sound_oid]
        events_reaching_sound: dict[int, list[int]] = defaultdict(list)
        event_leaves_map: dict[int, list[int]] = {}
        for ev_id in cur_graph["events"]:
            lvs = event_media_sounds(
                ev_id,
                cur_graph["events"],
                cur_graph["play_actions"],
                cur_graph["children_of"],
                desired_sounds,
            )
            event_leaves_map[ev_id] = lvs
            for s_oid in lvs:
                events_reaching_sound[s_oid].append(ev_id)

        event_has_custom_aud = {
            ev_id: any(sound_class[s] == "CUST_AUD" for s in lvs)
            for ev_id, lvs in event_leaves_map.items()
        }

        # Cache subtree leaf lists for containers (kinds 5, 6)
        container_leaves_cache: dict[int, list[int]] = {}

        def _container_leaves(nid: int) -> list[int]:
            if nid not in container_leaves_cache:
                container_leaves_cache[nid] = subtree_media_sounds(
                    nid, cur_graph["children_of"], desired_sounds
                )
            return container_leaves_cache[nid]

        def _is_audible_cls(cls_name: str) -> bool:
            return cls_name in ("CUST_AUD", "VANILLA_AUD", "STREAM_AUD", "EXTERNAL_BANK")

        # 4b. Classify every remaining SILENT_MUTE sound into `to_unmute` vs `to_keep_muted`
        to_unmute: list[int] = []
        to_keep_muted: list[tuple[int, bytes]] = []  # (oid, mute_wem_bytes)

        for oid, cls_name in list(sound_class.items()):
            if cls_name != "SILENT_MUTE":
                continue
            cur_s = cur_graph["sounds_by_oid"][oid]
            cur_ek = _emb_key_for(cur_s, current_media)
            can_restore_stock = cur_ek in current_media

            reaching_evs = events_reaching_sound.get(oid, [])
            keep_mute = True
            if not reaching_evs:
                # Orphan sound not under any Play event in this bank: restore stock if available
                keep_mute = False
            elif any(not event_has_custom_aud[ev_id] for ev_id in reaching_evs):
                # Rule A/B: sound belongs to >= 1 event that has ZERO custom audible leaves (DEAD or PARTIAL_MUTED_VAN)
                keep_mute = False
            else:
                # Rule B branch check: walk upward through enclosing CAkRanSeqCntr (5) and CAkSwitchCntr (6)
                child = oid
                anc = cur_graph["parent_of"].get(oid, 0)
                while anc != 0:
                    akind = cur_graph["kinds"].get(anc)
                    if akind in (5, 6):
                        anc_leaves = _container_leaves(anc)
                        anc_has_any_audible = any(_is_audible_cls(sound_class[x]) for x in anc_leaves)
                        if anc_has_any_audible:
                            branch_leaves = _container_leaves(child) if child != oid else [oid]
                            branch_has_custom = any(sound_class[x] == "CUST_AUD" for x in branch_leaves)
                            if not branch_has_custom:
                                # Active Random/Switch container with a dead/vanilla-partial branch!
                                keep_mute = False
                                break
                    child = anc
                    anc = cur_graph["parent_of"].get(anc, 0)

            if not keep_mute and can_restore_stock:
                to_unmute.append(oid)
            else:
                ek = _emb_key_for(desired_sounds[oid], merged)
                to_keep_muted.append((oid, merged[ek]))

        # Restore stock 25480438 media & CAkSound fields on all `to_unmute` leaves
        restored_stock_keys: set[int] = set()
        for oid in to_unmute:
            cur_s = cur_graph["sounds_by_oid"][oid]
            cur_ek = _emb_key_for(cur_s, current_media)
            stock_wem = current_media[cur_ek]
            merged[cur_ek] = stock_wem
            restored_stock_keys.add(cur_ek)
            desired_sounds[oid].update(
                plugin=cur_s["plugin"],
                stype=cur_s["stype"],
                src_id=cur_s["src_id"],
                cache_id=cur_s["cache_id"],
                mem_size=len(stock_wem),
                bits=cur_s["bits"],
            )
            sound_class[oid] = "VANILLA_AUD"
            unmuted_sound_count += 1

        # 4c. Isolate any `to_keep_muted` sound whose media_id collided with a restored stock media_id!
        used_ids: set[int] = (
            set(merged.keys())
            | set(current_media.keys())
            | set(old_media.keys())
            | set(cur_graph["kinds"].keys())
            | {s["src_id"] for s in desired_sounds.values()}
            | {s["cache_id"] for s in desired_sounds.values()}
        )
        next_private_id = 0x7F000001
        private_mute_by_sig: dict[tuple[str, int], int] = {}

        for oid, mute_wem in to_keep_muted:
            s = desired_sounds[oid]
            ek = _emb_key_for(s, merged)
            if ek in restored_stock_keys or merged.get(ek) != mute_wem:
                sig = (sha256_hex(mute_wem), s["bits"])
                if sig not in private_mute_by_sig:
                    while next_private_id in used_ids:
                        next_private_id += 1
                    private_mute_by_sig[sig] = next_private_id
                    used_ids.add(next_private_id)
                    merged[next_private_id] = mute_wem
                    private_mute_allocations += 1
                    next_private_id += 1
                priv_id = private_mute_by_sig[sig]
                m_plg = wem_plugin_for_payload(mute_wem)
                s.update(
                    plugin=m_plg,
                    stype=0,
                    src_id=priv_id,
                    cache_id=priv_id,
                    mem_size=len(mute_wem),
                )

    # 4d. Ensure shared embedded uSourceIDs have consistent 18-byte AkBankSourceData headers
    # (required by rebase-player-audio.sounds() invariant). If two CAkSounds share src_id
    # with differing cache_id or bits, canonicalize cache_id (or allocate an alias if bits differ).
    canonical_header_by_src: dict[int, tuple[int, int, int, int, int]] = {}
    used_all_ids: set[int] = (
        set(merged.keys())
        | set(current_media.keys())
        | set(cur_graph["kinds"].keys())
        | {s["src_id"] for s in desired_sounds.values()}
        | {s["cache_id"] for s in desired_sounds.values()}
    )
    alias_cursor = 0x7F800001
    alias_by_hdr: dict[tuple[int, int, int], int] = {}

    for oid in sorted(desired_sounds):
        s = desired_sounds[oid]
        if s["stype"] != 0 or (s["plugin"] & 0xF) != 1:
            continue
        ek = s["cache_id"] if (s["cache_id"] != 0 and s["cache_id"] in merged) else s["src_id"]
        if ek not in merged:
            continue
        src = s["src_id"]
        # Normalize cache_id when src itself is in merged and cache_id was 0 or differed across remapped sounds
        cur_orig = cur_graph["sounds_by_oid"][oid]
        if src != cur_orig["src_id"] and src in merged and merged[src] == merged[ek]:
            s["cache_id"] = src
            ek = src
        s["mem_size"] = len(merged[ek])
        hdr = (s["plugin"], s["stype"], s["cache_id"], s["mem_size"], s["bits"])
        if src not in canonical_header_by_src:
            canonical_header_by_src[src] = hdr
        elif canonical_header_by_src[src] != hdr:
            # Canonicalize cache_id if bits/plugin/stype match and target media bytes are identical
            c_plg, c_st, c_cid, c_msz, c_bits = canonical_header_by_src[src]
            c_ek = c_cid if (c_cid != 0 and c_cid in merged) else src
            if (s["plugin"], s["stype"], s["bits"]) == (c_plg, c_st, c_bits) and merged.get(c_ek) == merged.get(ek):
                s["cache_id"] = c_cid
                s["mem_size"] = c_msz
            else:
                alias_key = (ek, s["plugin"], s["bits"])
                if alias_key not in alias_by_hdr:
                    while alias_cursor in used_all_ids:
                        alias_cursor += 1
                    alias_by_hdr[alias_key] = alias_cursor
                    used_all_ids.add(alias_cursor)
                    merged[alias_cursor] = merged[ek]
                    alias_cursor += 1
                aid = alias_by_hdr[alias_key]
                s["src_id"] = aid
                s["cache_id"] = aid
                s["mem_size"] = len(merged[aid])
                canonical_header_by_src[aid] = (s["plugin"], s["stype"], aid, s["mem_size"], s["bits"])

    # Prune any non-native DIDX entry that was added during Stage 3 and is no longer referenced by any CAkSound
    referenced_embedded_keys: set[int] = set(current_media.keys())
    for s in desired_sounds.values():
        if s["stype"] in (0, 1):
            referenced_embedded_keys.add(s["src_id"])
            if s["cache_id"] != 0:
                referenced_embedded_keys.add(s["cache_id"])
    for k in list(merged.keys()):
        if k not in referenced_embedded_keys:
            del merged[k]

    # 5. Patch HIRC in-place and record exact 4-byte source metadata edits
    updated = current_chunks.copy()
    plugin_edits: list[dict[str, Any]] = []
    remap_edits: list[dict[str, Any]] = []
    size_edits: list[dict[str, Any]] = []
    appended_custom_objects: list[int] = []

    if b"HIRC" in updated:
        hirc = bytearray(updated[b"HIRC"])
        for oid, cur_s in cur_graph["sounds_by_oid"].items():
            at = cur_s["offset"]
            fin = desired_sounds[oid]

            if fin["plugin"] != cur_s["plugin"]:
                before_hex = bytes(hirc[at + 9 : at + 13]).hex()
                struct.pack_into("<I", hirc, at + 9, fin["plugin"])
                plugin_edits.append(
                    {
                        "offset": at + 9,
                        "sound": oid,
                        "media": fin["src_id"],
                        "beforeHex": before_hex,
                        "afterHex": bytes(hirc[at + 9 : at + 13]).hex(),
                    }
                )

            if fin["src_id"] != cur_s["src_id"]:
                before_hex = bytes(hirc[at + 14 : at + 18]).hex()
                struct.pack_into("<I", hirc, at + 14, fin["src_id"])
                remap_edits.append(
                    {
                        "offset": at + 14,
                        "field": "uSourceID",
                        "sound": oid,
                        "beforeMedia": cur_s["src_id"],
                        "afterMedia": fin["src_id"],
                        "beforeHex": before_hex,
                        "afterHex": bytes(hirc[at + 14 : at + 18]).hex(),
                    }
                )

            if fin["cache_id"] != cur_s["cache_id"]:
                before_hex = bytes(hirc[at + 18 : at + 22]).hex()
                struct.pack_into("<I", hirc, at + 18, fin["cache_id"])
                remap_edits.append(
                    {
                        "offset": at + 18,
                        "field": "uCacheID",
                        "sound": oid,
                        "beforeCacheId": cur_s["cache_id"],
                        "afterCacheId": fin["cache_id"],
                        "beforeHex": before_hex,
                        "afterHex": bytes(hirc[at + 18 : at + 22]).hex(),
                    }
                )

            if fin["mem_size"] != cur_s["mem_size"]:
                if fin["plugin"] not in ALLOWED_MEDIA_PLUGINS:
                    raise ValueError("Unreviewed embedded source-size codec")
                before_hex = bytes(hirc[at + 22 : at + 26]).hex()
                struct.pack_into("<I", hirc, at + 22, fin["mem_size"])
                emb_key = fin["cache_id"] if (fin["cache_id"] != 0 and fin["cache_id"] in merged) else fin["src_id"]
                size_edits.append(
                    {
                        "offset": at + 22,
                        "sound": oid,
                        "media": fin["src_id"],
                        "cacheId": fin["cache_id"],
                        "embeddedKey": emb_key,
                        "beforeHex": before_hex,
                        "afterHex": bytes(hirc[at + 22 : at + 26]).hex(),
                    }
                )

        # Preserve isolated custom appended `clonedivers_lego_yoda_death` subgraph if present in `old`
        if (
            preserve_yoda_death
            and YODA_DEATH_EVENT_ID in old_graph["events"]
            and YODA_DEATH_EVENT_ID not in cur_graph["events"]
        ):
            yoda_acts = [a for a in old_graph["events"][YODA_DEATH_EVENT_ID] if a in old_graph["kinds"]]
            yoda_snds = [
                old_graph["play_actions"][a]
                for a in yoda_acts
                if a in old_graph["play_actions"] and old_graph["play_actions"][a] in old_graph["sounds_by_oid"]
            ]
            yoda_mixers = [
                old_graph["parent_of"][s]
                for s in yoda_snds
                if s in old_graph["parent_of"] and old_graph["parent_of"][s] in old_graph["kinds"]
            ]
            yoda_chain = [*yoda_mixers, *yoda_snds, *yoda_acts, YODA_DEATH_EVENT_ID]
            if (
                len(yoda_chain) == 4
                and len(set(yoda_chain)) == 4
                and not (set(yoda_chain) & set(cur_graph["kinds"]))
            ):
                y_snd = old_graph["sounds_by_oid"][yoda_snds[0]]
                y_mid = y_snd["src_id"]
                if y_mid in old_media:
                    y_wem = old_media[y_mid]
                    merged[y_mid] = y_wem
                    orig_count = struct.unpack_from("<I", hirc, 0)[0]
                    struct.pack_into("<I", hirc, 0, orig_count + len(yoda_chain))
                    # Preserve original relative order of those 4 appended objects in old HIRC
                    for _, okind, ooid, opayload in old_graph["objects_list"]:
                        if ooid in yoda_chain:
                            if okind == 2:
                                op_mut = bytearray(opayload)
                                struct.pack_into("<I", op_mut, 0, wem_plugin_for_payload(y_wem))
                                struct.pack_into("<I", op_mut, 13, len(y_wem))
                                opayload = bytes(op_mut)
                            hirc.extend(struct.pack("<BII", okind, len(opayload) + 4, ooid) + opayload)
                            appended_custom_objects.append(ooid)

        updated[b"HIRC"] = bytes(hirc)

    # 6. Serialize DIDX + DATA with 16-byte alignment
    if merged:
        table, data = bytearray(), bytearray()
        for identity, payload in merged.items():
            data.extend(bytes(-len(data) % 16))
            table.extend(struct.pack("<III", identity, len(data), len(payload)))
            data.extend(payload)
        updated[b"DIDX"], updated[b"DATA"] = bytes(table), bytes(data)

    body = b"".join(struct.pack("<4sI", tag, len(payload)) + payload for tag, payload in updated.items())
    wrapper = bytearray(current[:16])
    struct.pack_into("<I", wrapper, 4, len(body))
    result = bytes(wrapper) + body

    # 7. Exact round-trip structural & media verification
    check = audio.chunks(result)
    native_hirc = current_chunks.get(b"HIRC", b"")
    check_hirc = check.get(b"HIRC", b"")
    if appended_custom_objects and native_hirc:
        reversed_hirc = bytearray(check_hirc[: len(native_hirc)])
        orig_cnt = struct.unpack_from("<I", native_hirc, 0)[0]
        assert struct.unpack_from("<I", check_hirc, 0)[0] == orig_cnt + len(appended_custom_objects)
        struct.pack_into("<I", reversed_hirc, 0, orig_cnt)
    else:
        reversed_hirc = bytearray(check_hirc)

    for edit in reversed(plugin_edits + remap_edits + size_edits):
        reversed_hirc[edit["offset"] : edit["offset"] + 4] = bytes.fromhex(edit["beforeHex"])

    if (
        bytes(reversed_hirc) != native_hirc
        or audio.media(check) != merged
        or any(check[tag] != value for tag, value in current_chunks.items() if tag not in (b"DIDX", b"DATA", b"HIRC"))
    ):
        raise ValueError("Current routing/merged media invariant")

    # A structurally valid bank can still lose a replacement when a shared
    # cache key is restored to stock. Verify the emitted bytes by sound ID.
    audible_remaps_verified = 0
    emitted = parse_hirc_v154(check_hirc)["sounds_by_oid"]
    for oid, source in old_graph["sounds_by_oid"].items():
        native = cur_graph["sounds_by_oid"].get(oid)
        if not native or source["stype"] or native["stype"] or source["src_id"] == native["src_id"]:
            continue
        if source["plugin"] not in ALLOWED_MEDIA_PLUGINS or native["plugin"] not in ALLOWED_MEDIA_PLUGINS:
            continue
        donor_wem = old_media.get(source["cache_id"]) if source["cache_id"] else None
        if donor_wem is None:
            donor_wem = old_media.get(source["src_id"])
        native_wem = current_media.get(native["cache_id"]) if native["cache_id"] else None
        if native_wem is None:
            native_wem = current_media.get(native["src_id"])
        if donor_wem is None or donor_wem == native_wem or is_silent_wem(donor_wem, silent_media_detector):
            continue
        sound = emitted[oid]
        key = sound["cache_id"] if sound["cache_id"] and sound["cache_id"] in merged else sound["src_id"]
        if merged.get(key) != donor_wem:
            raise ValueError(f"Lost audible donor remap for sound {oid}")
        audible_remaps_verified += 1

    proof = {
        "currentNativeSha256": audio.V.sha(current),
        "currentHierarchyPreservedExceptDeclaredSourceMetadata": not appended_custom_objects,
        "currentHierarchyPreservedExceptDeclaredSourceCodec": not size_edits and not remap_edits and not appended_custom_objects,
        "sourceCodecEdits": plugin_edits,
        "sourceRemapEdits": remap_edits,
        "sourceSizeEdits": size_edits,
        "appendedCustomObjects": appended_custom_objects,
        "remappedSoundsRestored": len(remapped_oids),
        "audibleDonorRemapsVerified": audible_remaps_verified,
        "collateralMutedSoundsHealed": unmuted_sound_count,
        "mixedRanSeqSiblingsFilled": ranseq_filled_sound_count,
        "privateMuteMediaAllocated": private_mute_allocations,
        "authoredEmbeddedSamplesRetained": len(donor_media.keys() & merged.keys()),
        "newNativeEmbeddedSamplesPreserved": len(merged.keys() - donor_media.keys()),
        "migratedNativeOnlyAbsentFromOldMedia": absent,
        "codecChanges": codec_changes,
        "obsoleteOldMedia": sorted(old_media.keys() - merged.keys() - migrations.keys()),
    }
    return result, migrations, proof

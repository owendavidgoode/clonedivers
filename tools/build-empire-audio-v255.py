#!/usr/bin/env python3
"""Build EmpireDivers r71 Wwise v154 deltas from local 25480438 providers.

Use --out on D: for working data. The local voice overlay is never a render
source for a public patch. The sibling candidate catalog is for offline QA.
"""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass, field
from functools import lru_cache
import hashlib
import importlib
import io
import json
import math
from pathlib import Path
import re
import shutil
import struct
from typing import Iterable, Iterator
import wave

import numpy as np
from scipy import signal

import empire_audio_dsp as dsp
from empire_audio_bank import (
    BANK, STREAM, Bank, Sources, audio, audit, decode_many, digest, native, pcm, port,
    rebase, require, sha, stem, stream_id, write_patch,
)

OLD = importlib.import_module("build-empire-audio-v254")
ROOT = Path(__file__).resolve().parents[1]
QA = Path(r"C:\Users\goode\Clonedivers-QA")
HF = QA / "project/HellForge"
STAGING = Path(r"D:\v255-staging")
GAME = "25480438"
VERSION = "2026.12.20-r71"
CATALOG = ROOT / "Clonedivers/Resources/hellforge-empire-r70.json"
CLONES = ROOT / "Clonedivers/Resources/hellforge-clones-r52.json"
LAS = 0x2603D6A9CD4191C9
WALKERS = {OLD.WALKER, OLD.BREACHER, OLD.FLAK, OLD.LUMBERER, 0xA85CFB148F39E8BE}
ALARM_LINE = 0x42D3E1D32DF31F7B
VOICE_BANKS = {"Helldiver_Standard_VO", "Mission_SEAF_Exertions",
               "Mission_Civilian_Exertions", "vo_objects", "vo_radio", "vo_speakers", "rev_ship_hub"}
SIDEARMS = set("""broomhandle cricket_pistol energy_revolver flam_flamer_pistol gp_31_grenade_pistol
hornet_pistol k9_smart_pistol m6c_pistol ombudsman p113_hardtap p18_redeemer p2_peacemaker
p8_senator pistol_shark smart_pistol_missile stim_stim_pistol""".split())
EMPLACEMENTS = set("""obj_gen_seaf_gun obj_hellbomb obj_cy_orbital_cannon obj_cy_mortar_emplacement
obj_cy_aa_emplacement obj_gen_samsite obj_cy_samsite obj_colony_relay obj_gen_icbm
obj_il_destroy_lasertower obj_il_sam_site bots_interceptor_flamethrower""".split())


def is_weapon(name: str) -> bool:
    return name.startswith(("wep_", "wpn_", "las_", "plas_", "arc_", "weapons_", "seaf_weapons_",
                            "stratagem", "vehicle_", "passive_booster_")) or name in SIDEARMS | EMPLACEMENTS


def is_voice(name: str) -> bool:
    return name.startswith(("us/", "vo_ship_", "vo_mission_")) or name in VOICE_BANKS


def is_bot(name: str) -> bool:
    return name.startswith(("bots_", "cyborg_", "env_bots"))


def save(path: Path, value: object, *, compact: bool = False) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8", newline="\n") as f:
        json.dump(value, f, sort_keys=True, indent=None if compact else 2,
                  separators=(",", ":") if compact else None, allow_nan=False)
        f.write("\n")


def load(path: Path) -> dict:
    return json.loads(path.read_bytes())


def options(argv: list[str] | None = None) -> argparse.Namespace:
    p = argparse.ArgumentParser(description=__doc__)
    paths = {
        "out": STAGING / "empire-audio-r71",
        "native-data": HF / "game/data",
        "native-index": QA / "project/empire-forge/native-index-25480438.json",
        "empire": HF / "mods/empire-2f0469be18ac4acb8f0601fc33e4e061",
        "clones": HF / "mods/commandos-b42be6e37075472d936fb4f57cc5bc0a",
        "local": HF / "mods/imperial-command-voice-local",
        "corpus": dsp.voices.LIB,
        "audit": STAGING / "w5_weapon_sfx_audit.json",
        "sibling": STAGING / "w4_vanilla_vo_audit.json",
    }
    for label, default in paths.items():
        p.add_argument("--" + label, type=Path, default=default)
    p.add_argument("--blob-root", type=Path, action="append", default=[])
    p.add_argument("--empire-start", type=int, default=1076)
    p.add_argument("--workers", type=int, default=4)
    return p.parse_args(argv)


class Inputs:
    def __init__(self, args: argparse.Namespace):
        self.args = args
        self.checks = args.out / "checks"
        self.checks.mkdir(parents=True, exist_ok=True)
        self.baseline = native(args.native_data, args.native_index)
        self.stock = Sources([], self.baseline)
        self.emp = Sources.folder(args.empire, self.baseline)
        self.clo = Sources.folder(args.clones, self.baseline)
        self.local = Sources.folder(args.local)
        self.names = {int(k.split(".")[0], 16): "?" for k in self.baseline.index
                      if k.endswith(f".{BANK:016x}")}
        self.names.update({k: v.removeprefix("content/audio/") for k, v in self.baseline.bank_names.items()
                           if k in self.names})
        require(len(self.local.rows) == 970 and all(t == STREAM for _, t in self.local.rows),
                "Wrong local overlay")
        for folder, version in [(args.empire, OLD_VERSION), (args.clones, "2026.12.20-r52")]:
            meta = load(folder / "clonedivers-export.json")["Selection"]
            require(meta["GameBuild"] == GAME and meta["Version"] == version,
                    f"Incorrect input export {folder}")

    def ids(self, predicate) -> list[int]:
        return sorted(bid for bid, name in self.names.items() if predicate(name))


OLD_VERSION = "2026.12.20-r70"


def batches(items: Iterable[tuple], limit: int = 48) -> Iterator[list]:
    """Bound working memory for cinematic streams as well as short SFX."""
    batch, frames = [], 0
    for key, wem in items:
        length = audit.voice_seconds(wem)
        require(length is not None and length > 0, f"Unknown or empty WEM {key}")
        weight = length * struct.unpack_from("<H", wem, 22)[0]
        if batch and (frames + weight > 80 or len(batch) >= limit):
            yield batch
            batch, frames = [], 0
        batch.append((key, wem))
        frames += weight
    if batch:
        yield batch


def decoded(items: Iterable[tuple], work: Path, workers: int) -> Iterator[tuple]:
    """Decode unique hashes once per pass, streaming bounded batches in input order."""
    seen = set()

    def pending() -> Iterator[tuple]:
        for raw in items:
            key = sha(raw)
            if key not in seen:
                seen.add(key)
                yield key, raw

    def run(batch: list) -> dict:
        return decode_many(dict(batch), work)

    with ThreadPoolExecutor(max_workers=workers) as pool:
        queue = []
        for batch in batches(pending()):
            queue.append((batch, pool.submit(run, batch)))
            if len(queue) >= workers:
                group, future = queue.pop(0)
                result = future.result()
                for key, wem in group:
                    yield key, wem, result.pop(key)
        for group, future in queue:
            result = future.result()
            for key, wem in group:
                yield key, wem, result.pop(key)


def parallel(fn, items: Iterable, workers: int) -> Iterator:
    """Keep only one wave of large DSP buffers in flight, in reproducible order."""
    with ThreadPoolExecutor(max_workers=workers) as pool:
        queue = []
        for item in items:
            queue.append(pool.submit(fn, item))
            if len(queue) >= workers:
                yield queue.pop(0).result()
        for future in queue:
            yield future.result()


def voice_media(source: Sources, ids: Iterable[int]) -> Iterator[tuple[int, str, bytes]]:
    """Yield every complete WEM, including dormant DIDX rows, once per bank/key."""
    for bid in ids:
        bank = Bank(source.get(bid))
        done = set()
        for oid, j in bank.sounds.items():
            if j["stype"]:
                sid = bank.sid(oid)
                if sid not in done:
                    yield bid, f"s{sid:016x}", bank.wem(oid, source)
                    done.add(sid)
        prefetch = {bank.key(o) for o, s in bank.sounds.items() if s["stype"] == 1}
        for mid, wem in bank.media.items():
            if wem[:4] == b"PLUG":  # rev_ship_hub convolution plug-in data
                require(not bank.sounds, "Unexpected PLUG in a voice bank")
                continue
            if mid not in prefetch:
                yield bid, f"e{mid}", wem


@dataclass
class VoiceFeatures:
    frames: int
    normalized: str | None
    decoded: str
    envelope: np.ndarray
    spectrum: np.ndarray


def normalized_recording(wem: bytes) -> str | None:
    recording = audit.recording_sha256(wem)
    # Some complete Wwise Vorbis extents omit only the final odd alignment
    # byte. Never apply this to a short prefix or a mismatched RIFF extent.
    if recording is None and len(wem) & 1 and int.from_bytes(wem[4:8], "little") + 8 == len(wem):
        padded = wem[:4] + struct.pack("<I", len(wem) - 7) + wem[8:] + b"\0"
        recording = audit.recording_sha256(padded)
    return recording


def decoded_sha(x: np.ndarray) -> str:
    return sha(np.rint(x * 32768.).clip(-32768, 32767).astype("<i2").tobytes())


def voice_features(wem: bytes, x: np.ndarray) -> VoiceFeatures:
    env, spec = dsp.speech_print(x)
    return VoiceFeatures(len(x), normalized_recording(wem), decoded_sha(x), env, spec)


class VoiceIndex:
    """Compare every stream against all native routes, independent of the current media ID."""

    def __init__(self, features: dict[str, VoiceFeatures]):
        self.features = features
        self.keys = sorted(features, key=lambda key: (features[key].frames, key))
        self.exact = {k: k for k in self.keys}
        self.normalized = {f.normalized: k for k, f in features.items() if f.normalized}
        self.decoded = {f.decoded: k for k, f in features.items()}
        self.frames = np.array([features[k].frames for k in self.keys])
        self.env = np.stack([features[k].envelope for k in self.keys])
        self.spec = np.stack([features[k].spectrum for k in self.keys])

    def compare(self, key: str, f: VoiceFeatures) -> dict:
        for reason, ref in (("raw", self.exact.get(key)), ("recording", self.normalized.get(f.normalized)),
                            ("decoded", self.decoded.get(f.decoded))):
            if ref is not None:
                return dict(match=reason, native=ref, envelope=1., spectrum=1., frameDelta=0)
        tolerance = max(4800, round(.08 * f.frames))
        lo, hi = np.searchsorted(self.frames, [f.frames - tolerance, f.frames + tolerance + 1])
        if lo == hi:
            return dict(match=None, native=None, envelope=None, spectrum=None, frameDelta=None)
        # Avoid BLAS thread-count-dependent reductions for short fingerprints.
        env = np.einsum("ij,j->i", self.env[lo:hi], f.envelope)
        spec = np.einsum("ij,j->i", self.spec[lo:hi], f.spectrum)
        offsets = self.frames[lo:hi] - f.frames
        strong = ((env > .82) & (spec > .72)) | ((spec > .82) & (env > .62))
        filtered = (abs(offsets) <= 960) & (env > .76) & (spec > .60)
        hits = strong | filtered
        # A larger sum from a nonmatch must never hide a qualifying pair.
        i = int(np.argmax(.36 * env + .64 * spec + 3 * hits))
        e, s = float(env[i]), float(spec[i])
        delta = int(f.frames - self.frames[lo+i])
        return dict(match="radio" if hits[i] else None, native=self.keys[lo+i],
                    envelope=round(e, 6), spectrum=round(s, 6), frameDelta=delta)


def inspect_voices(src: Inputs, providers: dict[str, Sources]) -> tuple[VoiceIndex, dict]:
    ids = src.ids(is_voice)
    inventory = defaultdict(dict)
    features = {}
    reports = {}

    def collect(label: str, source: Sources) -> Iterator[bytes]:
        if label == "local":
            for sid, kind in sorted(source.rows):
                wem = source.get(sid, kind)
                require(rebase.wem_plugin_for_payload(wem) == rebase.PLUGIN_PCM,
                        "Do not write local compressed voice inputs into public decode scratch")
                inventory[label]["local", f"s{sid:016x}"] = sha(wem)
                yield wem
            return
        for bid, key, wem in voice_media(source, ids):
            inventory[label][f"{bid:016x}", key] = sha(wem)
            if sha(wem) not in features:
                yield wem

    for label, source in {"native": src.stock, **providers}.items():
        for h, w, x in decoded(collect(label, source), src.checks, src.args.workers):
            features[h] = voice_features(w, x)
        print(f"VO {label}: {len(inventory[label])} complete media, "
              f"{len(set(inventory[label].values()))} unique", flush=True)
        if label == "native":
            index = VoiceIndex(features.copy())
            index.by_route = {key: h for (_, key), h in inventory["native"].items()}
            continue
        matches = {h: index.compare(h, features[h]) for h in sorted(set(inventory[label].values()))}
        rows = {}
        for (bid, key), h in inventory[label].items():
            f = features[h]
            direct = index.by_route.get(key)
            result = matches[h].copy()
            if direct:
                ref = features[direct]
                delta = f.frames - ref.frames
                env, spec = float(f.envelope @ ref.envelope), float(f.spectrum @ ref.spectrum)
                result.update(routeNative=direct, routeFrameDelta=delta, routeEnvelope=round(env, 6),
                              routeSpectrum=round(spec, 6))
                if not result["match"] and abs(delta) < 960 and env > .61 and spec > .42:
                    result["match"] = "routeRadio"
                if (not result["match"] and bid == f"{OLD.STANDARD:016x}" and not delta):
                    # Be conservative about equal-length DSP effort fallbacks.
                    result["match"] = "sameDurationEffort"
            rows.setdefault(bid, {})[key] = dict(sha256=h, recording=f.normalized, decoded=f.decoded,
                                                frames=f.frames, **result)
        reports[label] = rows
    return index, reports


# Parent IDs from the native v154 bus and Play chains. Never infer "beam"
# solely from the 13 r70 PCM objects. None of those owns an infinite loop.
LAS_LOOPS = {290401210: "beam", 1016991629: "heat", 342299124: "drive",
             596641769: "charge", 271852456: "warning", 736494730: "beam"}
LAS_SHOTS = {160614721: "charge", 396031917: "release", 620649758: "impact",
             396013096: "ignite", 457249573: "ignite", 638061959: "ignite",
             674023130: "ignite", 765676627: "ignite", 24907349: "release",
             223401797: "vent", 866775527: "vent", 18249197: "vent"}

# Calibrated r70 tracks. The same keyed sound is reused across several banks.
CALIBRATED = {345304010: "near", 788343173: "near", 205190163: "far",
              587145691: "cycling", 977111876: "echo", 883401063: "burst",
              744338063: "burst", 857692956: "echo", 111028941: "echo",
              291966728: "stride", 210442576: "stride"}
WALKER_ROLES = {
    "missile": {289823011, 268902746, 641200248, 792311051, 848851973},
    "rocket-bed": {387881568},
    "barrel": {114144921, 412084128, 782737842, 59481059, 745296648},
    "flak": {454943755, 652843888, 839054392, 7059016, 918753131, 940605555},
    "tail": {226107118, 536776113, 963092310, 780233798, 589512723,
             1017304572, 439556506, 657594753, 477826749},
    "collapse": {405313590, 645973805, 769714426},
    "critical": {887763419, 255028912, 209256244, 559148858},
    "engine": {611133425}, "traverse": {920936471}, "drive": {165014271},
    "boot": {624945406}, "shutdown": {860265354},
    "servo": {298004093, 903910674, 922373785, 71217090},
    "hydraulics": {699031152, 838271660, 431022229, 579700040, 556380900, 1066087472,
                   823532034, 954977795, 1005842361, 808637780, 191416709},
    "hatch": {717319865, 801988429, 947774170, 810414272, 260660816, 187256886},
}
WALKER_PARENT = {p: r for r, parents in WALKER_ROLES.items() for p in parents} | CALIBRATED
WALKER_LEVELS = {"rocket-bed": -14., "barrel": -7.96, "flak": -9.4,
                 "tail": -9.25, "collapse": -9.1, "critical": -12.4, "engine": -16.4,
                 "traverse": -14.3, "drive": -15.5, "boot": -11.6, "shutdown": -12.1,
                 "servo": -8.32, "hydraulics": -8., "terrain": -14.3, "hatch": -13.5,
                 "incinerator": -11.8}


def walker_role(bid: int, bank: Bank, oid: int) -> str:
    parent = bank.graph["parent_of"][oid]
    if parent in WALKER_PARENT:
        return WALKER_PARENT[parent]
    if bid == 0xA85CFB148F39E8BE:
        return "incinerator"
    require(bank.bus(oid) in {2065009851, 3556009568}, f"Unknown walker route {parent}")
    return "terrain"


def walker_level(role: str, x: np.ndarray) -> float:
    if role == "missile":
        return max(-7.5, dsp.lufs(x) + .35)
    if role in CALIBRATED.values():
        gain = {"stride": 5.36, "near": 5.07}.get(role, 5.13)
        return dsp.lufs(x) + gain
    if role == "flak" and len(x) < 6000:
        # A 30 ms ratchet is measured with 370 ms of BS.1770 gate padding.
        # Don't master an incidental click as loudly as the entire gun.
        return -18.2 + 10. * math.log10(len(x) / 2600)
    return WALKER_LEVELS[role]


def loop_points(wem: bytes) -> tuple[int, int] | None:
    pos = 12
    while pos + 8 <= len(wem):
        tag, n = struct.unpack_from("<4sI", wem, pos)
        if tag == b"smpl":
            require(n >= 60 and struct.unpack_from("<I", wem, pos + 36)[0] == 1,
                    "Unsupported smpl structure")
            first, last = struct.unpack_from("<II", wem, pos + 52)
            return first, last + 1
        pos += 8 + n + (n & 1)
    return None


def keep_loop(wem: bytes, rendered: bytes) -> bytes:
    points = loop_points(wem)
    if points:
        rate = struct.unpack_from("<I", wem, 24)[0]
        return dsp.with_loop(rendered, *(round(p*dsp.RATE/rate) for p in points))
    return rendered


def signature_sounds(src: Inputs, bid: int, bank: Bank, anchors: dict[str, np.ndarray],
                     shared: dict[tuple, bytes]) -> tuple[dict[int, bytes], dict[int, str]]:
    """Render each distinct DIDX row, preserving every referencing sound."""
    roles, outputs, inputs = {}, {}, {}
    groups = bank.embedded_groups()
    for mid, ids in groups.items():
        parent = bank.graph["parent_of"][ids[0]]
        w = bank.media[mid]
        if bid == LAS:
            loop = bank.properties(ids[0]).get(74) == 0
            require(loop == (loop_points(w) is not None), f"Laser loop contract {mid}")
            if loop:
                roles[mid] = role = LAS_LOOPS[parent]
                outputs[mid] = dsp.beam_loop(role, struct.unpack_from("<H", w, 22)[0], mid)
                continue
            roles[mid] = LAS_SHOTS.get(parent, "mechanism")
        else:
            kinds = {walker_role(bid, bank, o) for o in ids}
            require(len(kinds) == 1, f"Ambiguous walker role {mid}")
            roles[mid] = kinds.pop()
            key = (roles[mid], min(ids), sha(w))
            if key in shared:
                outputs[mid] = shared[key]
                continue
        inputs[sha(w)] = w
    clones = defaultdict(list)
    for mid in roles.keys() - outputs.keys():
        clones[sha(bank.media[mid])].append(mid)
    def render(item: tuple) -> tuple:
        mid, h, w, x = item
        role, first = roles[mid], min(groups[mid])
        try:
            if bid == LAS:
                z = dsp.laser_one_shot(x, role, mid)
            else:
                z = dsp.walker(x, role, walker_level(role, x), first, anchors.get(role))
                z = keep_loop(w, z)
            return mid, (role, first, h), z
        except (ValueError, KeyError) as exc:
            raise ValueError(f"{src.names[bid]} {mid} {role}: {exc}") from exc

    jobs = ((mid, h, w, x) for h, w, x in decoded(inputs.values(), src.checks, src.args.workers)
            for mid in sorted(clones[h]))
    for mid, key, rendered in parallel(render, jobs, src.args.workers):
        outputs[mid] = rendered
        if bid != LAS:
            shared[key] = rendered
    require(outputs.keys() == roles.keys(), "Incomplete signature bank")
    return outputs, roles


def blob_roots(args: argparse.Namespace) -> list[Path]:
    return [args.out / "checks/base-blobs", *args.blob_root, Path(r"D:\Clonedivers-v252-blob-cache"),
            args.empire, args.clones, QA / "export-cache",
            Path(r"D:\Clonedivers-HellForge-cache\appearance-downloads"),
            Path(r"D:\Clonedivers-HellForge-cache\exports"), Path(r"D:\ClaudeWork\blob-cache"),
            Path(r"D:\ClaudeWork\swarm-packs\audio-final-03"), QA / "project/empire-forge"]


def catalog_mains(src: Inputs) -> dict[str, Path]:
    needed = {f["sha256"]: f["size"] for cat in (CATALOG, CLONES) for f in load(cat)["pack"]["files"]
              if f["name"].split("_")[-1].isdigit()}
    files = audit.resolve_blob_index(needed, blob_roots(src.args))
    require(files.keys() == needed.keys(), f"Unresolved base MAINs {sorted(needed.keys()-files.keys())}")
    return files


class Namespace:
    """Reserve IDs from every base provider, even earlier and option-only banks."""

    def __init__(self) -> None:
        self.ids: set[int] = set()
        self.created: set[int] = set()
        self.sources: Counter = Counter()
        self.inspected: set[str] = set()
        self.external: set[int] = set()
        self.conflicts: set[int] = set()
        self.digests: dict[int, str] = {}
        self.fixed: dict[int, str] = {}
        self.owners: dict[int, set[int]] = defaultdict(set)
        self.stream_caches: dict[int, dict[tuple[int, int], tuple]] = defaultdict(dict)
        self.cache_ids: set[int] = set()
        self.direct_actions: Counter = Counter()
        self.shared: dict[tuple[int, str], int] = {}

    def observe(self, raw: bytes, label: str, *, winning: bool = False, fixed: bool = False,
                bid: int | None = None) -> None:
        key = sha(raw)
        self.sources[label] += 1
        if key in self.inspected and not winning:
            return
        self.inspected.add(key)
        chunks = audio.chunks(raw)
        audit.R.check_media_ranges(chunks)
        media = audio.media(chunks)
        graph = rebase.parse_hirc_v154(chunks.get(b"HIRC", bytes(4)))
        self.ids.update(graph["kinds"])
        self.ids.update(media)
        for oid, s in graph["sounds_by_oid"].items():
            self.ids.update((s["src_id"], s["cache_id"]))
            if not winning or s["plugin"] & 15 != 1:
                continue
            if not s["stype"]:
                if s["src_id"] not in media and s["cache_id"] not in media:
                    self.external.add(s["src_id"])
                if bid is not None:
                    self.owners[oid].add(bid)
            elif bid is not None and s["cache_id"]:
                sid = stream_id(s["src_id"], s["bits"] & 1)
                self.stream_caches[s["cache_id"]][bid, oid] = (s["stype"], s["plugin"], sid)
        if winning:
            for _, kind, action, payload in graph["objects_list"]:
                if kind == 3 and len(payload) >= 6:
                    self.direct_actions[struct.unpack_from("<I", payload, 2)[0], action] += 1
            for mid, w in media.items():
                h = sha(w)
                if self.digests.setdefault(mid, h) != h:
                    self.conflicts.add(mid)
                if fixed and self.fixed.setdefault(mid, h) != h:
                    # Multiple immutable owners disagree. Every audited owner
                    # of this ID must move, regardless of its own encoding.
                    self.fixed[mid] = ""

    def allocate(self, bid: int, mid: int, split: int = 0) -> int:
        return self._fresh(f"{bid:016x}/{mid}/{split}")

    def allocate_shared(self, oid: int, wem_sha: str) -> int:
        key = oid, wem_sha
        if key not in self.shared:
            self.shared[key] = self._fresh(f"shared/{oid}/{wem_sha}")
        return self.shared[key]

    def allocate_cache(self, bid: int, oid: int) -> int:
        new = self._fresh(f"cache/{bid:016x}/{oid}")
        self.cache_ids.add(new)
        return new

    def _fresh(self, identity: str) -> int:
        # Fixed positive 30-bit range used by the original authoring tool.
        seed = ("empire-r71/" + identity).encode()
        key = int.from_bytes(hashlib.sha256(seed).digest()[:4], "little") & 0x3fffffff
        while not key or key in self.ids or key in self.created:
            key = (key + 1) & 0x3fffffff
        self.created.add(key)
        return key

    def receipt(self) -> dict:
        def signature(ids: set[int]) -> str:
            return sha(np.array(sorted(ids), dtype="<u4").tobytes())
        return dict(providers=dict(self.sources), bankPayloads=len(self.inspected),
                    occupied=len(self.ids), occupiedSha256=signature(self.ids),
                    fresh=len(self.created), freshSha256=signature(self.created),
                    freshSounds=0, freshSoundsSha256=signature(set()),
                    freshStreamCaches=len(self.cache_ids), freshStreamCachesSha256=signature(self.cache_ids),
                    freshMedia=len(self.created - self.cache_ids),
                    intersection=sorted(self.ids & self.created))


def namespace(src: Inputs) -> Namespace:
    reg = Namespace()
    base = src.baseline
    for bid in sorted(src.names):
        for i, prov in enumerate(base.index[f"{bid:016x}.{BANK:016x}"]):
            row = prov["row"]
            raw = (base.resource(bid, BANK) if i == 0
                   else base.native.read(prov["archive"], row[2], row[7]))
            reg.observe(raw, "native")
        name = src.names[bid]
        fixed = bid == FRV or not (is_weapon(name) or is_bot(name))
        reg.observe(src.emp.get(bid), "effectiveR70", winning=True, fixed=fixed, bid=bid)
    # Do not count texture-equivalent triplets as independent namespace proofs.
    # Hash the actual MAINs and parse every bank, including shadowed providers.
    mains = catalog_mains(src)
    for cat in (CATALOG, CLONES):
        entries = load(cat)["pack"]["files"]
        for h in sorted({e["sha256"] for e in entries if e["name"].split("_")[-1].isdigit()}):
            path = mains[h]
            require(digest(path) == h, f"MAIN hash differs from {cat.name}: {path}")
            with path.open("rb") as f:
                for r in audit.parse_directory(path):
                    if r[1] == BANK:
                        f.seek(r[2])
                        reg.observe(f.read(r[7]), cat.stem)
    print(f"Reserved {len(reg.ids)} media and hierarchy IDs from {len(reg.inspected)} banks", flush=True)
    return reg


def metrics(x: np.ndarray, *, peak: bool = False) -> dict:
    db = dsp.rms_db(x)
    p = float(np.max(abs(x)))
    row = dict(frames=len(x), channels=1 if x.ndim == 1 else x.shape[1],
               rmsDb=round(db, 5), peak=round(p, 8), silent=db < -55 or p*32768 <= 2)
    if peak:
        lu = dsp.lufs(x)
        row.update(lufs=round(lu, 5) if math.isfinite(lu) else -240.,
                   truePeak=round(dsp.true_peak(x), 8))
    return row


def complete(bank: Bank, provider: Sources) -> Iterator[bytes]:
    prefixes = set()
    for oid, j in bank.sounds.items():
        if j["stype"]:
            yield bank.wem(oid, provider)
            if j["stype"] == 1:
                prefixes.add(bank.key(oid))
    for mid, w in bank.media.items():
        if mid not in prefixes and w[:4] != b"PLUG":
            yield w


def sfx_inputs(src: Inputs, ids: list[int]) -> dict[str, dict]:
    def items() -> Iterator[bytes]:
        for bid in ids:
            for p in (src.stock, src.emp, src.clo):
                yield from complete(Bank(p.get(bid)), p)
    return {key: dict(**metrics(x), decoded=decoded_sha(x), recording=normalized_recording(w))
            for key, w, x in decoded(items(), src.checks, src.args.workers)}


# Suppress complete recordings rather than disguising the same words with EQ.
CYBORG = 0x92F1E21432E0F1B3
TAUNTS = {
    "5fcae32c0bafa3005839fc28db77178d1bf95d0ec3b8c094a03c1771b0baa45f",
    "81ff6a507333c7de22351d90fcdf2765e0d733c027aea2cf07255c056df65b38",
    "281a4d6848c383cb21d92bd7e56b5f67a6ae7ceaa6ef91adf249630b50b1500e",
    "67ab90ab06c603e19050fcfda7a9d66689034243a55e0740f369752acd04a12d",
}
FRV = 0x7EDDC17721735229
UNINDEXED = 0x73C70BADCB10EA0B
FIXED = {FRV: "shared-frv", UNINDEXED: "shared-native"}


def media_slots(bank: Bank, provider: Sources) -> dict[int, str]:
    return {o: sha(bank.wem(o, provider)) for o in bank.sounds}


def repeated(slots: dict[int, str], levels: dict) -> set[str]:
    result = set()
    for key in ("recording", "decoded", "sha256"):
        families = defaultdict(list)
        for h in slots.values():
            families[levels[h].get(key) or h].append(h)
        for members in families.values():
            if len(members) > 1 and 50 * len(members) > len(slots):
                result.update(members)
    return result


def bot_pools(bank: Bank) -> Iterator[tuple[int, int, list[int]]]:
    """Compare selectable one-take branches and all VO leaves of each event."""
    graph = bank.graph
    for parent, kind in graph["kinds"].items():
        if kind in (5, 6):
            children = []
            for child in graph["children_of"].get(parent, ()):
                leaves = rebase.subtree_media_sounds(child, graph["children_of"], bank.sounds)
                if len(leaves) == 1:
                    children.append(leaves[0])
            yield kind, parent, children
        elif kind == 4:
            yield kind, parent, [o for o in audit.event_routes(graph, parent)[0]
                                 if bank.bus(o) in OLD.VO_BUSES]


def bot_duplicates(pool: list[int], slots: dict[int, str], levels: dict) -> set[int]:
    repeated_ids = set()
    for field_name in ("sha256", "recording", "decoded"):
        first = {}
        for oid in pool:
            h = slots[oid]
            key = levels[h].get(field_name) or h
            previous = first.setdefault(key, oid)
            if previous != oid:
                repeated_ids.update((previous, oid))
    return repeated_ids


@dataclass
class SfxPlan:
    bank: Bank
    edits: dict[int, bytes] = field(default_factory=dict)
    roles: dict[int, str] = field(default_factory=dict)
    links: dict[int, bytes] = field(default_factory=dict)
    drop: set[int] = field(default_factory=set)
    sources: dict[int, int] = field(default_factory=dict)
    retain: set[int] = field(default_factory=set)
    winners: dict[int, int] = field(default_factory=dict)

    def wem(self, oid: int) -> bytes:
        return self.edits[oid] if oid in self.edits else self.bank.wem(oid)

    def render(self, src: Inputs, bid: int) -> tuple[bytes, dict]:
        edits, moved, split = {}, {}, {}
        for mid, group in self.bank.embedded_groups().items():
            owners = [o for o in group if o in self.sources]
            if not owners:
                # Fixed owners keep the original source and cache words.
                for oid in group:
                    if oid in self.edits:
                        require(self.roles[oid] in FIXED.values(), f"Unassigned edit {oid}")
                        edits[oid] = self.edits[oid]
                continue
            if len(owners) != len(group):
                self.retain.add(mid)
            # The unsplit local alias can occur after several shared leaves.
            counts = Counter(self.sources[o] for o in owners)
            primary = max(owners, key=lambda o: counts[self.sources[o]])
            for oid in owners:
                moved[oid] = self.sources[primary]
                edits[oid] = self.wem(primary)
                if self.sources[oid] != self.sources[primary]:
                    split[oid] = (self.sources[oid], self.wem(oid))
                else:
                    require(edits[oid] == self.wem(oid), f"Mixed local alias {mid}")
        require(self.edits.keys() <= edits.keys(), "Unassigned media edit")
        raw = self.bank.rebuild(edits, self.links, src.emp, relocate=moved, split=split,
                                drop_orphans=self.drop, retain=self.retain)
        return raw, dict(name=src.names[bid], roles=self.roles, dropped=sorted(self.drop),
                         split=sorted(split), retained=sorted(self.retain), oidMap={},
                         canonical={o: f"{b:016x}" for o, b in self.winners.items()},
                         input=sha(self.bank.raw), output=sha(raw),
                         streams=sorted(f"{sid:016x}" for sid in self.links))


def shared_action_targets(src: Inputs, reg: Namespace, plans: dict[int, SfxPlan]) -> None:
    # Equal global Actions cannot point at different objects. These three
    # native bot events already have a stereo upgrade in the siege bank.
    for oid in sorted({o for (o, _), n in reg.direct_actions.items() if n > 1}):
        owners = [(bid, plan) for bid, plan in plans.items()
                  if oid in plan.bank.sounds and not plan.bank.sounds[oid]["stype"]]
        if len({sha(plan.wem(oid)) for _, plan in owners}) < 2:
            continue
        require({src.names[bid] for bid, _ in owners} == {"env_bots", "cyborg_siegeengine"}
                and len({plan.bank.bus(oid) for _, plan in owners}) == 1
                and len({plan.bank.graph["payloads"][oid][17:] for _, plan in owners}) == 1,
                f"Unresolved shared Action {oid}")
        source, = (p.wem(oid) for bid, p in owners if src.names[bid] == "cyborg_siegeengine")
        x = decode_many({oid: source}, src.checks)[oid]
        require(x.ndim == 2, "Missing stereo Action upgrade")
        target = dsp.encode(dsp.limited(x, dsp.lufs(x)))
        for _, plan in owners:
            plan.edits[oid], plan.roles[oid] = target, "shared-action"


def winner_rank(src: Inputs, bid: int, plan: SfxPlan, oid: int) -> tuple[int, int]:
    """Prefer existing signature recordings, then repairs, then displaced stock."""
    role = plan.roles.get(oid, "inherited")
    if bid == LAS:
        rank = 0
    elif src.names[bid].startswith(("stratagems_eagle", "stratagems_orbital")) and role == "isolate":
        # repair_bank marks audible non-native r70 rows as isolate.
        rank = 1
    elif bid in WALKERS:
        rank = 2
    elif bid == CYBORG or role in ("comm", "machine", "shared-action") or (
            role == "restore" and is_bot(src.names[bid])):
        rank = 3
    elif (plan.bank.properties(oid).get(0x4A) == 0
          and rebase.wem_plugin_for_payload(plan.wem(oid)) == rebase.PLUGIN_PCM
          and loop_points(plan.wem(oid))):
        rank = 4
    else:
        rank = {"port": 5, "restore": 6, "isolate": 7, "relink": 8, "separate": 9}.get(role, 10)
    return rank, bid


def assign_sound_ids(src: Inputs, reg: Namespace, plans: dict[int, SfxPlan]) -> list[int]:
    """Resolve only original SFX leaves, across all their winning owners.

    Never enumerate a peer's other leaves as new work. In particular, its
    foley-only aliases and external media are not part of the SFX closure.
    """
    editable = set(plans)
    owners = defaultdict(list)
    for bid, plan in plans.items():
        for oid, sound in plan.bank.sounds.items():
            if not sound["stype"]:
                owners[oid].append(bid)
    peers = {}
    local = {}
    for oid, candidates in sorted(owners.items()):
        bids = set(candidates) | reg.owners.get(oid, set())
        for bid in sorted(bids - editable):
            if bid not in peers:
                name = src.names[bid]
                require(bid in FIXED or not (is_voice(name) or name.startswith(("bugs_", "illuminates_"))
                        or name in ("?", "cutscenes_sfx")), f"Protected owner {name}/{oid}")
                peers[bid] = SfxPlan(Bank(src.emp.get(bid)))
        group = {b: plans[b] if b in editable else peers[b] for b in sorted(bids)}
        payloads = {b: p.bank.graph["payloads"][oid] for b, p in group.items()}
        require(len({raw[4:5] + raw[17:] for raw in payloads.values()}) == 1,
                f"Incompatible shared sound parameters {oid}")
        anchors = bids & FIXED.keys()
        if anchors:
            fixed, = anchors
            wem = group[fixed].bank.wem(oid)
            for bid, plan in group.items():
                require(payloads[bid][4:13] == payloads[fixed][4:13]
                        and plan.bank.key(oid) == group[fixed].bank.key(oid),
                        f"Fixed sound source differs {oid}")
                if bid in editable:
                    plan.roles[oid] = FIXED[fixed]
                    plan.winners[oid] = fixed
                    plan.edits.pop(oid, None)
                    if payloads[bid] != payloads[fixed] or plan.bank.wem(oid) != wem:
                        plan.edits[oid] = wem
            continue

        if (not any(oid in group[b].edits or group[b].bank.key(oid) in reg.conflicts for b in candidates)
                and len(set(payloads.values())) == 1
                and all(p.bank.wem(oid) == group[candidates[0]].bank.wem(oid) for p in group.values())):
            continue
        winner = min(candidates, key=lambda b: winner_rank(src, b, plans[b], oid))
        wem = plans[winner].wem(oid)
        role = plans[winner].roles.get(oid, "inherited")
        if len(bids) > 1:
            mid = reg.allocate_shared(oid, sha(wem))
        else:
            # Preserve a bank-local DIDX alias when the final bytes agree.
            key = winner, plans[winner].bank.key(oid), sha(wem)
            if key not in local:
                local[key] = reg.allocate(winner, key[1])
            mid = local[key]
        for bid, plan in group.items():
            original = plan.bank.key(oid)
            if original in reg.external:
                plan.retain.add(original)
            if len(bids) > 1:
                plan.winners[oid] = winner
            plan.edits[oid], plan.roles[oid], plan.sources[oid] = wem, role, mid
    synced = sorted(b for b, plan in peers.items() if plan.sources)
    plans.update({b: peers[b] for b in synced})
    return synced


def repair_bank(src: Inputs, reg: Namespace, bid: int, levels: dict, anchors: dict,
                shared: dict, streams: dict) -> SfxPlan:
    name = src.names[bid]
    base, stock, donor = (Bank(p.get(bid)) for p in (src.emp, src.stock, src.clo))
    groups = base.embedded_groups()
    roles, updates = {}, {}
    bot = is_bot(name)
    repeats = set()
    if bot:
        slots = media_slots(base, src.emp)
        repeats = repeated(slots, levels)
        for _, _, pool in bot_pools(base):
            repeats.update(slots[o] for o in bot_duplicates(pool, slots, levels))
    if bid == LAS or bid in WALKERS:
        updates, roles = signature_sounds(src, bid, base, anchors, shared)
    if bid == CYBORG:
        require(TAUNTS <= repeats, "Unexpected cyborg bark inventory")
    repairs, variants, slot_roles = {}, {}, {}
    links = {}
    for mid, ids in sorted(groups.items()):
        if mid in updates:
            continue
        w = base.media[mid]
        key = sha(w)
        oid = ids[0]
        native_wem = stock.wem(oid, src.stock)
        clone_wem = donor.wem(oid, src.clo)
        custom = not audit.same_embedded_recording(w, native_wem)
        if (not custom and not audit.same_embedded_recording(clone_wem, native_wem)
                and not levels[sha(clone_wem)]["silent"]):
            require(base.events[oid] == donor.events[oid] and base.bus(oid) == donor.bus(oid),
                    f"Incompatible Clones donor {name}/{oid}")
            roles[mid], updates[mid] = "port", clone_wem
        elif levels[key]["silent"]:
            if bot and levels[sha(native_wem)]["silent"] and levels[key]["peak"] <= 2/32768:
                roles[mid] = "comm"
            else:
                roles[mid] = "restore"
            repairs[mid] = native_wem
        elif bot and (key in TAUNTS or key in repeats):
            roles[mid] = "comm" if key in TAUNTS or base.bus(oid) in OLD.VO_BUSES else "machine"
            repairs[mid] = w
        # A stock weapon can lose its longer Vorbis payload to foley_player
        # too. The global pass propagates the winning source to its owners.
        elif bid != FRV and ((custom and mid not in reg.external) or reg.fixed.get(mid, key) != key
                             or (mid in reg.conflicts and (bid, BANK) in src.emp.rows)):
            roles[mid] = "isolate" if custom else "separate"
            updates[mid] = w
        elif any(base.sounds[o]["mem_size"] != len(w)
                 or base.sounds[o]["plugin"] != rebase.wem_plugin_for_payload(w) for o in ids):
            roles[mid], updates[mid] = "relink", w

    def repair_jobs() -> Iterator[tuple]:
        # A former mute takes its duration, channel layout and onset from stock.
        for batch in batches(repairs.items()):
            decoded_wems = decode_many(dict(batch), src.checks)
            for mid, w in batch:
                owners = sorted(groups[mid])
                if roles[mid] not in ("comm", "machine"):
                    owners = owners[:1]
                for i, oid in enumerate(owners):
                    yield mid, w, decoded_wems[mid], oid, i

    def render_repair(job: tuple) -> tuple:
        mid, w, x, oid, index = job
        role = roles[mid]
        if role in ("comm", "machine"):
            parent = base.graph["parent_of"].get(oid, 0)
            seed = int.from_bytes(hashlib.sha256(struct.pack("<QII", bid, parent, oid)).digest()[:8], "little")
            role = "comm" if base.bus(oid) in OLD.VO_BUSES else "machine"
            if role == "comm":
                z = dsp.droid_cue(seed, len(x)/dsp.RATE, x.ndim, seed % 6)
            else:
                z = dsp.droid_machine(x, seed, continuous=loop_points(w) is not None)
        else:
            energy = any(t in name for t in ("las", "plasma", "sickle", "arc", "scythe"))
            z = dsp.repair_layer(x, oid, energy=energy, mechanical=bot or len(x) < 9200)
        return mid, oid, index, role, keep_loop(w, z)

    for mid, oid, index, role, rendered in parallel(render_repair, repair_jobs(), src.args.workers):
        slot_roles[oid] = role
        if index:
            variants[oid] = rendered
        else:
            updates[mid] = rendered

    for oid, j in base.sounds.items():
        if not j["stype"]:
            continue
        sid = base.sid(oid)
        w = base.wem(oid, src.emp)
        if levels[sha(w)]["silent"]:
            if sid not in streams:
                x = decode_many({sid: w}, src.checks)[sid]
                streams[sid] = keep_loop(w, dsp.repair_layer(x, sid, energy=False, mechanical=True))
            links[sid] = streams[sid]
        elif (j["plugin"] != rebase.wem_plugin_for_payload(w) or
              j["stype"] == 1 and base.media[base.key(oid)] != w[:j["mem_size"]]):
            links[sid] = w

    # Keep externally referenced foley in cyborg_elite, even if not referenced
    # from this bank. Only retire stranded mutes and shadowed duplicate payloads.
    referenced = {j[k] for j in base.sounds.values() for k in ("src_id", "cache_id")}
    orphaned = base.media.keys() - referenced - reg.external
    drop = {m for m in orphaned if base.media[m][:4] == b"RIFF" and
            (levels[sha(base.media[m])]["silent"] or m in reg.conflicts or sha(base.media[m]) in TAUNTS)}
    plan = SfxPlan(base, links=links, drop=drop)
    for mid, owners in groups.items():
        for oid in owners:
            if mid in updates:
                plan.edits[oid] = variants.get(oid, updates[mid])
                plan.roles[oid] = slot_roles.get(oid, roles[mid])
            if bid == LAS or base.properties(oid).get(0x4A) != 0:
                continue
            w = plan.wem(oid)
            if rebase.wem_plugin_for_payload(w) != rebase.PLUGIN_PCM:
                continue
            rate, x = pcm(w)
            require(rate == dsp.RATE, f"Unexpected sustain sample rate {name}/{oid}")
            if name in ("las_7", "stratagems_sentry_laser_cannon"):
                parent = base.graph["parent_of"][oid]
                role = {342299124: "drive", 594642553: "heat", 720512798: "drive",
                        1012497589: "heat"}.get(parent, "beam")
                plan.edits[oid] = dsp.beam_loop(role, x.ndim, oid)
                plan.roles[oid] = role
            else:
                plan.edits[oid] = dsp.sustain(x, max(-16.2, dsp.lufs(x)), loop_points(w))
                plan.roles.setdefault(oid, "sustain")
    return plan


class LockedRenders:
    """Replay only the reviewed r71 Rev 2 WEMs, never its edited HIRC or DIDX."""

    def __init__(self, root: Path):
        path = root / "checks/reproducibility.json"
        require(digest(path) == "10e99fc051caaedefc81809e612aeca230b6811d5a7af55de152c19814f092e7",
                "Unreviewed render cache")
        receipt = load(path)
        require(receipt["baseInputs"] == {load(p)["pack"]["version"]: digest(p) for p in (CATALOG, CLONES)}
                and receipt["sources"]["empire_audio_dsp.py"] == digest(Path(dsp.__file__)),
                "Render inputs changed")
        paths = []
        for name, info in receipt["artifacts"].items():
            if name.startswith("public-patches/"):
                require(digest(root / name) == info["sha256"], f"Render cache drift {name}")
                if port.MAIN.fullmatch(Path(name).name):
                    paths.append(root / name)
        self.media = Sources(sorted(paths))
        self.reports = receipt["buildReports"]
        for name in ("edits.json", "casting.json"):
            require(digest(root / "checks" / name) == self.reports[name]["sha256"], f"Invalid {name}")
        self.edits = load(root / "checks/edits.json")
        self.casting = load(root / "checks/casting.json")["changes"]

    def plan(self, src: Inputs, bid: int, streams: dict) -> SfxPlan:
        plan = SfxPlan(Bank(src.emp.get(bid)))
        row = self.edits.get(f"{bid:016x}")
        if not row:
            return plan
        rendered = Bank(self.media.get(bid))
        require(sha(plan.bank.raw) == row["input"] and sha(rendered.raw) == row["output"],
                f"Stale render plan {bid:016x}")
        plan.drop = set(row["dropped"])
        for key, role in row["roles"].items():
            oid = int(key)
            plan.edits[oid] = rendered.wem(row["oidMap"].get(key, oid))
            plan.roles[oid] = role
        for key in row["streams"]:
            sid = int(key, 16)
            plan.links[sid] = streams[sid] = self.media.get(sid, STREAM)
        return plan


def sound_effects(src: Inputs, reg: Namespace, levels: dict, emit, locked: LockedRenders | None) -> dict:
    base = Bank(src.emp.get(OLD.WALKER))
    anchors = {"barrel": pcm(base.wem(54378840))[1], "flak": pcm(base.wem(16742999))[1],
               "tail": pcm(base.wem(54378840))[1]}
    ledger, shared = {}, {}
    ids = src.ids(lambda n: is_weapon(n) or is_bot(n))
    groups = {"laser-walkers": [bid for bid in ids if bid in WALKERS | {LAS}],
              "weapons": [bid for bid in ids if is_weapon(src.names[bid]) and
                          not is_bot(src.names[bid]) and bid not in WALKERS | {LAS}],
              "automaton": [bid for bid in ids if is_bot(src.names[bid])]}
    require(sorted(sum(groups.values(), [])) == ids, "Bank partition")
    plans, streams = {}, defaultdict(dict)
    for role, bids in groups.items():
        for bid in bids:
            if bid != FRV:
                plans[bid] = (locked.plan(src, bid, streams[role]) if locked else
                              repair_bank(src, reg, bid, levels, anchors, shared, streams[role]))
        shared.clear()
        print(f"Prepared {role}", flush=True)
    shared_action_targets(src, reg, plans)
    peers = assign_sound_ids(src, reg, plans)
    groups["weapons"].extend(peers)
    print(f"Canonical SFX sync across {len(peers)} peer banks", flush=True)
    for role, bids in groups.items():
        banks = {}
        for bid in bids:
            if bid == FRV:
                continue
            plan = plans.pop(bid)
            if plan.sources or plan.links or plan.drop or plan.edits:
                banks[bid], ledger[f"{bid:016x}"] = plan.render(src, bid)
                if bid in peers:
                    ledger[f"{bid:016x}"]["peerSync"] = True
        emit(role, banks, streams[role])
    return ledger


VO_LIB_SHA = "01721f3a672a543d9709494730c62eae72e0039ab0ea42a6e6ef2784a5a8dbbe"
VO_LEGACY = importlib.import_module("build-empire-voices-v25")
SPEAKERS = 0x5B15A56781801EAF
CINEMA = 0xE8C7DA3561BEE799
CINEMA_SFX = 0x55C14C4B194BCE0F
CIVIL = 0xFAFB87A4C6FECEEF
CIVIL_FX = 0x8553EBA871E70417


def public_library(root: Path) -> dict:
    catalog = root / "library/catalog.json"
    require(digest(catalog) == VO_LIB_SHA, "Voice corpus attestation changed")
    records = {r["id"]: r for r in load(catalog)["records"]}
    require(len(records) == 6723, "Public voice inventory")
    for key, r in records.items():
        path = root / "library/audio" / (key + ".wav")
        require(path.stat().st_size == r["canonical"]["bytes"] and digest(path) == r["canonical"]["sha256"],
                f"Attested audio drift {key}")
    return records


def read_take(root: Path, record: dict) -> np.ndarray:
    data = (root / "library/audio" / (record["id"] + ".wav")).read_bytes()
    require(sha(data) == record["canonical"]["sha256"], "Unattested dialogue")
    with wave.open(io.BytesIO(data)) as f:
        channels, width, rate, n = f.getparams()[:4]
        raw = f.readframes(n)
    require(width == 2 and channels in (1, 2) and n == record["audio"]["frames"] and
            sha(raw) == record["audio"]["pcmBytesSha256"], "Invalid corpus PCM")
    x = np.frombuffer(raw, "<i2").reshape(-1, channels).mean(axis=1)/32768.
    return x if rate == dsp.RATE else signal.resample_poly(x, dsp.RATE, rate)


class Casting:
    """Use only source-subtitled Imperial troopers, their efforts and named fleet roles."""

    def __init__(self, root: Path, records: dict, index: VoiceIndex):
        self.root, self.records, self.index = root, records, index
        self.pools = defaultdict(list)
        self.uses = Counter()
        self.excluded = set()
        self.lines = {}
        self.mapping = {t["mediaId"]: t for t in load(root / "mapping/v2/current-native-targets.json")["targets"]
                        if t["bankFamily"] == "player_nonverbal_shared"}
        for h, record in sorted(records.items()):
            r = record["sources"][0]
            a = record["audio"]
            if a["digitalSilence"] or not .14 <= a["durationSeconds"] <= 9.:
                continue
            context, actor = r["contexts"][0], r["persona"].split(" ")[0]
            if r["family"] == "Empire at War":
                if actor in ("STD", "VSD", "INT", "TRC", "ACC", "PIT") and any(
                        tag in context for tag in ("Select", "Move", "Guard", "Attack", "Assist")):
                    self.pools["command"].append(h)
                if actor in ("TFP", "TBP") and "Death" not in context:
                    self.pools["pilot"].append(h)
                if actor == "EHD" and not any(s in context for s in
                        ("Seconds", "Canceled", "Pause", "Prison", "Tech_", "Research", "Mining")):
                    self.pools["officer"].append(h)
            if not r["family"].startswith("Fallen Order"):
                continue
            if context.startswith("vo_eff_"):
                kind = context.rsplit("_", 2)[0][7:]
                self.pools["effort"].append(h)
                self.pools[kind].append(h)
                continue
            text = (r["subtitle"] or "").lower()
            if not text or re.search(r"jedi|saber|clone|inquisit|padawan|force|kashyyyk|wookie|cal kestis", text):
                continue
            self.lines[h] = text
            self.pools["trooper"].append(h)
            if re.search(r"help|run|please|cover|move|go[! .]|back|hide|retreat|escape|careful|look out|"
                         r"watch|where|lost|near|see|here|there|safe|trouble|away|coming|hurry|wait|"
                         r"what|don't|out of|danger|hold on|find|right|okay|down|behind|ahead|can't", text
                         ) and not re.search(r"kill|destroy|murder|blast|shoot|finish|fire|attack", text):
                self.pools["evacuation"].append(h)
        require(all(self.pools[p] for p in ("trooper", "evacuation", "command", "officer", "pilot", "effort")),
                "Public role inventory incomplete")

    @lru_cache(maxsize=256)
    def render(self, key: str) -> np.ndarray:
        r = self.records[key]
        return dsp.comms(read_take(self.root, r), cockpit=r["sources"][0]["family"] == "Empire at War")

    def pick(self, role: str, frames: int, seed: int, route: str | None = None,
             effort: bool = False) -> tuple[str, np.ndarray]:
        desired = max(.18, frames / dsp.RATE)
        candidates = self.pools[role] or self.pools["effort"]
        # Balance repetition by the actual subtitle as well as source identity.
        ranked = []
        for k in candidates:
            if k in self.excluded:
                continue
            duration = self.records[k]["audio"]["durationSeconds"]
            cost = abs(math.log(duration / desired)) + .37 * self.uses[k]
            cost += .23*self.uses[self.lines.get(k, k)]
            cost += max(0., duration - desired - .22) * 1.2
            ranked.append((cost, int(k[:8], 16) ^ (seed & 0xffffffff), k))
        for _, _, k in sorted(ranked):
            y = self.render(k)
            w = dsp.encode(y)
            f = voice_features(w, pcm(w)[1])
            if self.index.compare(sha(w), f)["match"]:
                self.excluded.add(k)
                continue
            if route in self.index.by_route:
                ref = self.index.features[self.index.by_route[route]]
                if effort and f.frames == ref.frames:
                    continue
                if (abs(f.frames-ref.frames) < 960 and f.envelope @ ref.envelope > .61
                        and f.spectrum @ ref.spectrum > .42):
                    continue
            self.uses[k] += 1
            if k in self.lines:
                self.uses[self.lines[k]] += 1
            return k, y
        raise ValueError(f"No verified public take for {role}")

    def reel(self, frames: int, seed: int) -> tuple[bytes, list]:
        """Keep cinematic endpoints. Never mix the old dialogue or its side channel back in."""
        y = dsp.bridge_bed(frames, seed)
        rng = np.random.default_rng(seed)
        cast = []
        at = min(frames//12, int(.32*dsp.RATE))
        while frames-at > .52*dsp.RATE:
            role = ("officer", "command", "pilot", "command")[len(cast) % 4]
            key, x = self.pick(role, min(frames-at, int(rng.uniform(1.1, 2.6)*dsp.RATE)), seed+at)
            if at + len(x) > frames:
                break
            dsp.layer(y, x[:, None], at, .74)
            cast.append(dict(take=key, frame=at, role=role))
            at += len(x) + round(dsp.RATE*rng.uniform(.85, 2.8))
        require(cast, f"Empty cutscene {seed}")
        return dsp.encode(dsp.limited(y, -19.)), cast

    def replace(self, bid: int, name: str, oid: int, media: int, frames: int,
                route: str) -> tuple[bytes, list]:
        if bid == CINEMA:
            return self.reel(frames, media)
        if bid == SPEAKERS:
            # These are transmission noise / squelch, not spoken events.
            return dsp.encode(dsp.transceiver(frames, oid)), []
        if bid in (OLD.STANDARD, CIVIL_FX, VO_LEGACY.G.EFFORT):
            category = VO_LEGACY.PLAYER_EFFORT.get(self.mapping.get(media, {}).get("authorGroup"))
            role = VO_LEGACY.EFFORTS[category][0] if category else "effort"
        elif bid == CIVIL:
            role = "evacuation"
        elif "Pilot" in name:
            role = "pilot"
        elif "Radio_" in name or "Ship" in name:
            role = "command"
        else:
            role = "trooper"
        key, x = self.pick(role, frames, media, route, bid == OLD.STANDARD)
        return dsp.encode(x), [dict(take=key, frame=0, role=role)]


def check_local(src: Inputs, provider: Sources, reports: dict) -> dict:
    """The private overlay remains read-only if all its media and routes pass."""
    local = reports["local"]["local"]
    public = [row for bank in reports["empire"].values() for row in bank.values()]
    owners = Counter()
    for bid in src.ids(is_voice):
        bank = Bank(provider.get(bid))
        for oid, s in bank.sounds.items():
            if s["stype"] and (bank.sid(oid), STREAM) in src.local.rows:
                require(s["stype"] == 2 and s["plugin"] == rebase.PLUGIN_PCM,
                        f"Local voice no longer compatible at {bid:016x}/{oid}")
                owners[f"s{bank.sid(oid):016x}"] += 1
    require(owners.keys() == local.keys(), "Local overlay has orphaned streams")
    require(not any(r["match"] for r in local.values()), "Local streams need isolated repairs")
    shared = {}
    for key in ("sha256", "recording", "decoded"):
        shared[key] = len(({r[key] for r in public} & {r[key] for r in local.values()}) - {None})
    require(not any(shared.values()), "Local-only voice in public assets")
    result = dict(streams=len(local), routes=sum(owners.values()), stockMatches=0,
                  publicOverlap=shared, rebuilt=False)
    if src.args.sibling.is_file():
        sibling = load(src.args.sibling)
        flag = sibling["flaggedPlaytestLeak"]
        sid = int(flag["streamId"], 16)
        bid = int(flag["bankId"], 16)
        key = f"s{sid:016x}"
        require(sid == ALARM_LINE and sha(src.stock.get(sid, STREAM)) == flag["vanillaWemSha256"]
                and Bank(provider.get(bid)).sid(flag["soundOid"]) == sid,
                "Cross-pack playtest route differs from native")
        result["playtest"] = dict(flag=flag, public=reports["empire"][f"{bid:016x}"][key],
                                  local=local[key])
    return result


def isolate_caches(src: Inputs, reg: Namespace, replacements: dict[int, bytes]) -> dict[int, dict]:
    """Compare complete streams after casting, including retained and non-VO owners."""
    moves = defaultdict(dict)
    for cache, group in sorted(reg.stream_caches.items()):
        if len(set(group.values())) == 1:
            continue
        versions = set()
        for stype, plugin, sid in group.values():
            if sid in replacements:
                wem = replacements[sid]
                plugin = rebase.wem_plugin_for_payload(wem)
            else:
                wem = src.emp.get(sid, STREAM)
            versions.add((stype, plugin, sha(wem)))
        if len(versions) > 1:
            for bid, oid in sorted(group):
                require(is_voice(src.names[bid]), f"Non-voice stream cache conflict {cache}/{bid:016x}")
                moves[bid][oid] = reg.allocate_cache(bid, oid)
    return moves


def voice_effects(src: Inputs, reg: Namespace, emit, locked: LockedRenders | None) -> None:
    index, reports = inspect_voices(src, {"empire": src.emp, "local": src.local})
    save(src.checks / "voice-input.json", reports, compact=True)
    save(src.checks / "local-input.json", check_local(src, src.emp, reports))
    if locked:
        require(digest(src.checks / "voice-input.json") == locked.reports["voice-input.json"]["sha256"],
                "Changed input to locked voice renders")
    else:
        casting = Casting(src.args.corpus, public_library(src.args.corpus), index)
    changes, pending, by_role = {}, {}, {}
    for role, cinema in [("voices", False), ("cutscenes", True)]:
        streams = by_role[role] = {}
        for bid in src.ids(is_voice):
            if (bid == CINEMA) != cinema:
                continue
            name = src.names[bid]
            label = f"{bid:016x}"
            base = Bank(src.emp.get(bid))
            if locked:
                rendered = Bank(locked.media.get(bid)) if (bid, BANK) in locked.media.rows else base
            refs = defaultdict(list)
            for o, s in base.sounds.items():
                key = f"s{base.sid(o):016x}" if s["stype"] else f"e{base.key(o)}"
                refs[key].append(o)
            links, edits, moves, drop, log = {}, {}, {}, set(), {}
            for key, row in sorted(reports["empire"].get(label, {}).items()):
                if not row["match"]:
                    continue
                if key not in refs:
                    require(bid == OLD.STANDARD and key.startswith("e") and
                            int(key[1:]) not in reg.external, "Unknown voice owner")
                    drop.add(int(key[1:]))
                    log[key] = dict(action="dropOrphan")
                    continue
                oid = min(refs[key])
                sound = base.sounds[oid]
                if locked:
                    record = locked.casting[label][key]
                    w, cast = rendered.wem(oid, locked.media), record["cast"]
                    require(sha(w) == record["sha256"], f"Stale voice take {label}/{key}")
                else:
                    w, cast = casting.replace(bid, name, oid, sound["src_id"], row["frames"], key)
                action = dict(action="replace", sha256=sha(w), cast=cast, sounds=sorted(refs[key]))
                if sound["stype"]:
                    sid = base.sid(oid)
                    require(streams.setdefault(sid, w) == w, "Two casts for one stream")
                    if any(base.sounds[o]["stype"] == 1 or base.sounds[o]["plugin"] != rebase.PLUGIN_PCM
                           for o in refs[key]):
                        links[sid] = w
                else:
                    mid = base.key(oid)
                    require(mid not in reg.external, "Cross-bank voice media")
                    action["media"] = reg.allocate(bid, mid)
                    for o in refs[key]:
                        moves[o], edits[o] = action["media"], w
                log[key] = action
            if log:
                changes[label] = log
                print(f"{name}: {len(log)-len(drop)} replacements, {len(drop)} retired", flush=True)
            pending[bid] = role, edits, links, moves, drop
    caches = isolate_caches(src, reg, by_role["voices"] | by_role["cutscenes"])
    for role, streams in by_role.items():
        banks = {}
        for bid, (owner, edits, links, moves, drop) in pending.items():
            if role == owner and (edits or links or drop or bid in caches):
                base = Bank(src.emp.get(bid))
                banks[bid] = base.rebuild(edits, links, src.emp, relocate=moves, drop_orphans=drop,
                                          cache_ids=caches.get(bid))
        if role == "cutscenes":
            # This unlocalized reel is also played by cutscenes_sfx. Preserve
            # every other SFX byte and reuse the single external replacement.
            sfx = Bank(src.emp.get(CINEMA_SFX))
            shared = {sfx.sid(o) for o, j in sfx.sounds.items()
                      if j["stype"] and sfx.sid(o) in streams}
            require(shared == {stream_id(200776853, False)}, "Cinematic alias drift")
            banks[CINEMA_SFX] = sfx.rebuild({}, {k: streams[k] for k in shared}, src.emp)
        emit(role, banks, streams)
    save(src.checks / "casting.json", dict(catalogSha256=VO_LIB_SHA, changes=changes,
         streamCaches={f"{b:016x}": rows for b, rows in caches.items()}), compact=True)


def planned_url(h: str, size: int) -> str:
    return ("https://github.com/owendavidgoode/clonedivers/releases/download/"
            f"pack-{VERSION}-files/{h}") if size else ""


MAX_PATCH_BYTES = 700_000_000
WEAPONS_OVERFLOW = (("weapons-2", 8), ("weapons-3", 9), ("weapons-4", 10))


def partition_weapons(banks: dict, shard_count: int = 4) -> list[dict]:
    """Balance oversized weapon bank bundles across deterministic <700 MB Stingray shards."""
    shards: list[dict] = [{} for _ in range(shard_count)]
    totals = [0] * shard_count
    for bid, raw in sorted(banks.items()):
        target = min(range(shard_count), key=totals.__getitem__)
        shards[target][bid] = raw
        totals[target] += len(raw)
    return shards


class Publisher:
    """Local patch writer. Every role is present on all r70 Empire selector stacks."""

    def __init__(self, args: argparse.Namespace, max_patch_bytes: int = MAX_PATCH_BYTES):
        self.args = args
        self.out = args.out
        self.max_patch_bytes = max_patch_bytes
        self.entries = []
        self.roles = []
        self.written = set()
        self.overflow: list[tuple[str, int, dict]] = []

    def _write_slot(self, slot: int, role: str, banks: dict, streams: dict) -> None:
        main = self.out / "public-patches/empire" / stem(slot)
        # Detach any previous hard links before opening this triplet for writing.
        paths = [Path(str(main) + suffix) for suffix in port.SUFFIXES]
        for path in paths:
            path.unlink(missing_ok=True)
        write_patch(main, banks, streams)
        require(main.stat().st_size <= MAX_PATCH_BYTES,
                f"Serialized slot {slot} ({role}) MAIN {main.stat().st_size} exceeds {MAX_PATCH_BYTES}")
        self.roles.append(role)
        blobs = self.out / "blobs"
        blobs.mkdir(exist_ok=True)
        for path in paths:
            h, length = digest(path), path.stat().st_size
            if length:
                blob = blobs / h
                if not blob.exists():
                    try:
                        blob.hardlink_to(path)
                    except OSError:
                        shutil.copyfile(path, blob)
                require(digest(blob) == h, f"Invalid staged blob {h}")
            self.entries.append(dict(name=path.name, sha256=h, size=length,
                                     url=planned_url(h, length), modes=["empire"]))
        print(f"{slot} {role}: {len(banks)} banks, {len(streams)} streams, "
              f"{sum(f.stat().st_size for f in paths)} bytes", flush=True)

    def emit(self, role: str, banks: dict, streams: dict) -> None:
        keys = {(bid, BANK) for bid in banks} | {(sid, STREAM) for sid in streams}
        require(self.written.isdisjoint(keys) and role not in self.roles, "Duplicate delta provider")
        self.written.update(keys)
        slot = self.args.empire_start + len(self.roles)
        if role == "weapons" and sum(map(len, banks.values())) > self.max_patch_bytes:
            require(not streams and not self.overflow, "Unexpected streams or duplicate weapons shard")
            shards = partition_weapons(banks, 1 + len(WEAPONS_OVERFLOW))
            self._write_slot(slot, role, shards[0], {})
            for (extra_role, offset), extra_banks in zip(WEAPONS_OVERFLOW, shards[1:], strict=True):
                self.overflow.append((extra_role, self.args.empire_start + offset, extra_banks))
            return
        self._write_slot(slot, role, banks, streams)

    def finish(self) -> None:
        while self.overflow:
            extra_role, extra_slot, extra_banks = self.overflow.pop(0)
            self._write_slot(extra_slot, extra_role, extra_banks, {})
        fragment = dict(gameBuild=GAME, textureProfiles=list(audit.PROFILES), root="public-patches",
                        versions={"empire": VERSION}, bases={"empire": OLD_VERSION},
                        roles=self.roles, files={"empire": self.entries})
        catalog = load(CATALOG)
        pack = catalog["pack"]
        require(pack["version"] == OLD_VERSION and str(pack["gameBuild"]) == GAME,
                "Wrong candidate base catalog")
        require(not {f["name"] for f in pack["files"]} & {f["name"] for f in self.entries},
                "Would shadow a base patch")
        pack["version"] = VERSION
        pack["files"].extend(self.entries)
        pack["totalSize"] = sum(f["size"] for f in pack["files"])
        save(self.out / "audio-manifest.json", fragment)
        save(self.out / "checks/hellforge-empire-r71-audio-candidate.json", catalog)


def build(args: argparse.Namespace) -> None:
    require(args.empire_start >= 1076 and args.workers > 0, "Invalid first slot or worker count")
    src = Inputs(args)
    writer = Publisher(args)
    reg = namespace(src)
    ids = src.ids(lambda n: is_weapon(n) or is_bot(n))
    # A comparison build receives the original checks/base-blobs search root.
    roots = [src.checks / "rev2", *(p.parent / "rev2" for p in args.blob_root if p.name == "base-blobs")]
    locked = next((LockedRenders(p) for p in roots if p.is_dir()), None)
    levels = {} if locked else sfx_inputs(src, ids)
    print("Reusing attested Rev 2 renders" if locked else
          f"Decoded {len(levels)} distinct SFX inputs across {len(ids)} banks", flush=True)
    ledger = sound_effects(src, reg, levels, writer.emit, locked)
    save(src.checks / "edits.json", ledger, compact=True)
    voice_effects(src, reg, writer.emit, locked)
    save(src.checks / "media-ids.json", reg.receipt())
    writer.finish()
    print(f"Built {VERSION} at {args.out}", flush=True)


if __name__ == "__main__":
    build(options())

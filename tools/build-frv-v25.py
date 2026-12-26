"""Build and read back two FRV overlays, preserving each pack's non-engine audio."""

import argparse
import json
import runpy
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).parent
builder = runpy.run_path(str(HERE / "build-frv-hover-audio.py"))
audit = runpy.run_path(str(HERE / "audit-frv-hover-audio.py"))
shared = runpy.run_path(str(HERE / "build-lego-stud-blaster-v25.py"))
B = shared["B"]
BANK, DEP, ID = 0x535A7BD3E650D799, 0xAF32095C82F2B070, 0x7EDDC17721735229
RATE = 48000
# Direct play targets for the transition layers and the associated looping layer.
PAIRS = (
    (3179475626, 4146328928, 250605137, 172301557, 611997982),
    (2072127986, 1743262952, 965660970, 826496872, 72225728),
    (1718039478, 4067849340, 110042070, 724004589, 447668213),
)


def routing(bank: bytes) -> dict:
    parts = audit["chunks"](bank, 16)
    media = audit["media"](parts)
    h = parts[b"HIRC"]
    objects = {}
    at = 4
    for _ in range(B.u32(h, 0)):
        kind, size, key = struct.unpack_from("<BII", h, at)
        objects[key] = (kind, h[at + 9 : at + 5 + size])
        at += 5 + size
    if at != len(h) or len(objects) != B.u32(h, 0):
        raise ValueError("Unexpected hierarchy")
    seen, checks = {}, 0
    for key, (kind, v) in objects.items():
        if kind != 2 or B.u32(v, 0) not in (0x10001, 0x40001):
            continue
        source = B.u32(v, 5)
        wem = media[source]
        tag = struct.unpack_from("<H", wem, 20)[0]
        if (
            v[4]
            or B.u32(v, 13) != len(wem)
            or wem[:4] != b"RIFF"
            or (B.u32(v, 0), tag) not in ((0x10001, 0xFFFE), (0x40001, 0xFFFF))
        ):
            raise ValueError(f"Codec or size mismatch at {source}")
        if tag == 0xFFFE and (
            wem[8:16] != b"WAVEfmt "
            or B.u32(wem, 16) != 24
            or B.u32(wem, 4) != len(wem) - 8
            or wem[56:60] != b"data"
            or B.u32(wem, 60) != len(wem) - 64
            or B.u32(wem, 24) != RATE
        ):
            raise ValueError("Invalid replacement PCM WEM")
        checks += 1
        if source in builder["START"] + builder["STOP"]:
            container = objects[B.u32(v, 26)]
            layer = B.u32(container[1], 8)
            if container[0] != 5 or objects[layer][0] != 9:
                raise ValueError("Unexpected transition parent")
            seen.setdefault(layer, []).append(source)

    def actions(event: int) -> set[tuple[int, int]]:
        kind, v = objects[event]
        if kind != 4 or len(v) != 1 + 4 * v[0]:
            raise ValueError("Bad event")
        result = set()
        for j in range(1, len(v), 4):
            t, act = objects[B.u32(v, j)]
            if t != 3:
                raise ValueError("Bad action")
            result.add(struct.unpack_from("<HI", act))
        return result

    for start, stop, up, down, loop in PAIRS:
        if (
            not {(0x403, up), (0x403, loop)} <= actions(start)
            or not {(0x403, down), (0x103, loop)} <= actions(stop)
            or sorted(seen[up]) != sorted(builder["START"])
            or sorted(seen[down]) != sorted(builder["STOP"])
        ):
            raise ValueError("Transition routing mismatch")
    if len(seen) != 6 or checks != 1909:
        raise ValueError("Unexpected number of transitions or audio references")
    return {
        "codecReferences": checks,
        "codecMismatches": 0,
        "transitionLayers": seen,
        "eventPairs": PAIRS,
        "loopControls": ["vehicle_rpm", "vehicle_throttle", "vehicle_gear"],
    }


def restore_vorbis_propulsion_if_v25(empire_bank: bytes, native_bank: bytes) -> bytes:
    """If --empire points to an existing v2.5+ PCM overlay (patch_1053), restore its 16 Vorbis
    propulsion/start/stop items from native so validate(..., v25=True) checks the exact V25_BANKS base."""
    if audit["sha"](empire_bank) in builder["V25_BANKS"]:
        return empire_bank
    nat_media = audit["media"](audit["chunks"](native_bank, 16))
    parts = builder["chunks"](empire_bank)
    old = builder["embedded"](parts)
    expected = set(builder["PROPULSION"] + builder["START"] + builder["STOP"])
    if not expected <= old.keys():
        raise ValueError("Empire FRV bank missing propulsion media set")
    media = {k: (nat_media[k] if k in expected else v) for k, v in old.items()}
    index, data = bytearray(), bytearray()
    for identity, sample in media.items():
        data.extend(bytes(-len(data) % 16))
        index.extend(struct.pack("<III", identity, len(data), len(sample)))
        data.extend(sample)
    h = bytearray(parts[b"HIRC"])
    at = 4
    for _ in range(struct.unpack_from("<I", h)[0]):
        kind, size, _ = struct.unpack_from("<BII", h, at)
        if kind == 2:
            _, _, src = struct.unpack_from("<IBI", h, at + 9)
            if src in expected:
                struct.pack_into("<I", h, at + 9, 0x40001)
                struct.pack_into("<I", h, at + 22, len(nat_media[src]))
        at += size + 5
    new_parts = parts | {b"DIDX": bytes(index), b"DATA": bytes(data), b"HIRC": bytes(h)}
    body = b"".join(struct.pack("<4sI", tag, len(val)) + val for tag, val in new_parts.items())
    wrap = bytearray(empire_bank[:16])
    struct.pack_into("<I", wrap, 4, len(body))
    return bytes(wrap) + body


def synth(source: bytes, key: int, variant: int, meter: object, mode: str = "clones") -> tuple[bytes, dict]:
    channels, rate = struct.unpack_from("<HI", source, 22)
    if rate != RATE or channels not in (1, 2):
        raise ValueError("Unreviewed source layout")
    if mode not in ("clones", "empire"):
        raise ValueError(f"Unsupported FRV audio faction mode: {mode}")
    loop = key in builder["PROPULSION"]
    frames = RATE * 6 if loop else B.u32(source, 44)
    t = np.arange(frames) / RATE
    phase = variant * np.pi / 6
    is_empire = mode == "empire"
    waveforms = []

    if loop:
        # Every carrier and FM/AM modulator completes an integral number of cycles
        # across the 6.0s loop window (6 * f in Z) for zero-click Wwise loop seams.
        if is_empire:
            # Imperial 74-Z Aratech Speeder Bike: Endor high-tension repulsor-vane whine
            # with inharmonic half-integer turbine partials (2.5x, 4.5x, 1.5x vane whistle).
            f0 = 108.0 + variant * 9.0
            f_vane = 620.0 + variant * 64.0
            env = 0.93 + 0.05 * np.cos(2 * np.pi * 0.5 * t) + 0.02 * np.cos(2 * np.pi * 5.5 * t)
            for channel in range(channels):
                p = phase + channel * 0.48
                a0 = 2 * np.pi * f0 * t
                av = 2 * np.pi * f_vane * t
                sig = 0.72 * np.sin(a0 + 0.42 * np.sin(2 * np.pi * 5.5 * t + p))
                sig += 0.56 * np.sin(2.0 * a0 + 0.85 * np.sin(2 * np.pi * 11.0 * t + p) + 0.7)
                sig += 0.48 * np.sin(2.5 * a0 + 0.60 * np.sin(2 * np.pi * 7.5 * t + p) + 1.4)
                sig += 0.28 * np.sin(4.5 * a0 + 0.95 * np.sin(2 * np.pi * 14.0 * t + p) + 2.1)
                sig += 0.36 * np.sin(av + 0.70 * np.sin(2 * np.pi * 14.0 * t + p) + 0.4)
                sig += 0.21 * np.sin(1.5 * av + 0.55 * np.sin(2 * np.pi * 22.0 * t + p) + 1.9)
                waveforms.append(sig * env)
        else:
            # Republic BARC Speeder: muscular twin-coil magnetic hover thrum + counter-rotating stator turbine.
            f0 = 78.0 + variant * 6.0
            f_turb = 356.0 + variant * 36.0
            env = 0.94 + 0.04 * np.cos(2 * np.pi * 0.5 * t) + 0.02 * np.cos(2 * np.pi * 1.5 * t)
            for channel in range(channels):
                p = phase + channel * 0.40
                a0 = 2 * np.pi * f0 * t
                at_ = 2 * np.pi * f_turb * t
                sig = 1.00 * np.sin(a0 + 0.34 * np.sin(2 * np.pi * 1.5 * t + p))
                sig += 0.54 * np.sin(2.0 * a0 + 0.90 * np.sin(2 * np.pi * 3.0 * t + p) + 0.6)
                sig += 0.35 * np.sin(3.0 * a0 + 0.55 * np.sin(2 * np.pi * 4.5 * t + p) + 1.3)
                sig += 0.20 * np.sin(5.0 * a0 + 0.75 * np.sin(2 * np.pi * 9.0 * t + p) + 2.0)
                sig += 0.25 * np.sin(at_ + 0.45 * np.sin(2 * np.pi * 6.0 * t + p) + 0.9)
                sig += 0.13 * np.sin(2.0 * at_ + 0.40 * np.sin(2 * np.pi * 12.0 * t + p) + 1.7)
                waveforms.append(sig * env)
    else:
        dur = frames / RATE
        r = t / dur
        up = key in builder["START"]
        if is_empire:
            # Sharp Aratech 74-Z ignition whip / Endor vane spin-down
            c_low = 2 * np.pi * (68.0 * t + 92.0 * dur * (r ** 2) if up else 228.0 * t - 88.0 * dur * (r ** 2))
            c_vane = 2 * np.pi * (380.0 * t + 540.0 * dur * (r ** 1.8) if up else 1380.0 * t - 560.0 * dur * (r ** 1.6))
            env = (np.sin(np.pi * r) ** 1.15) * (1.0 - 0.18 * np.exp(-9.0 * r) if up else np.exp(-2.25 * r))
            for channel in range(channels):
                p = phase + channel * 0.46
                sig = 0.74 * np.sin(c_low + p) + 0.48 * np.sin(2.5 * c_low + 0.8 + p)
                sig += 0.42 * np.sin(c_vane + 0.65 * np.sin(28.0 * np.pi * t + p))
                sig += 0.22 * np.sin(1.5 * c_vane + 1.4 + p)
                waveforms.append(sig * env)
        else:
            # Republic BARC twin-capacitor spool-up / magnetic coil bleed-down
            c_low = 2 * np.pi * (42.0 * t + 64.0 * dur * (r ** 1.9) if up else 168.0 * t - 64.0 * dur * (r ** 1.8))
            c_turb = 2 * np.pi * (210.0 * t + 330.0 * dur * (r ** 1.7) if up else 820.0 * t - 320.0 * dur * (r ** 1.6))
            env = (np.sin(np.pi * r) ** 1.30) * (1.0 if up else np.exp(-1.95 * r))
            for channel in range(channels):
                p = phase + channel * 0.40
                sig = 0.95 * np.sin(c_low + p) + 0.50 * np.sin(2.0 * c_low + 0.6 + p) + 0.28 * np.sin(3.0 * c_low + 1.2 + p)
                sig += 0.30 * np.sin(c_turb + 0.50 * np.sin(18.0 * np.pi * t + p))
                waveforms.append(sig * env)
    x = np.stack(waveforms, axis=1)
    x *= 10 ** ((-17.6 - meter.integrated_loudness(x)) / 20)
    if np.abs(x).max() >= 0.98:
        raise ValueError("Insufficient headroom")
    pcm = np.rint(x * 32767).astype("<i2")
    # Match the supported PCM WEM layout (24-byte AkWaveFormatExtensible,
    # four-byte JUNK pad, 64-byte aligned data). Retain the Wwise channel mask.
    config = B.u32(source, 40)
    if config != {1: 0x4101, 2: 0x3102}[channels]:
        raise ValueError("Unexpected source channel mask")
    header = struct.pack(
        "<4sI8sIHHIIHHHHI4sII4sI",
        b"RIFF",
        56 + pcm.nbytes,
        b"WAVEfmt ",
        24,
        0xFFFE,
        channels,
        rate,
        rate * 2 * channels,
        2 * channels,
        16,
        6,
        0,
        config,
        b"JUNK",
        4,
        0,
        b"data",
        pcm.nbytes,
    )
    wem = header + pcm.tobytes()
    y = np.frombuffer(wem, "<i2", offset=64).reshape(frames, channels) / 32768.0
    level = float(meter.integrated_loudness(y))
    seam = float(np.max(np.abs(y[-1] - y[0])))
    if not -19 <= level <= -16 or seam > np.max(np.abs(np.diff(y, axis=0))) * 1.01:
        raise ValueError(f"Failed decoded loudness or boundary at {key}")
    return wem, {
        "id": key,
        "mode": mode,
        "profile": "aratech-74z-speeder-bike" if is_empire else "republic-barc-speeder",
        "channels": channels,
        "frames": frames,
        "lufs": level,
        "seamDelta": seam,
        "peak": float(np.abs(y).max()),
        "sha256": audit["sha"](wem),
        "role": "loop" if loop else "start" if key in builder["START"] else "stop",
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("native-data", "index", "out", "meter-wheel", "empire"):
        parser.add_argument("--" + arg, type=Path, required=True)
    args = parser.parse_args()
    sys.path.insert(0, str(args.meter_wheel))
    import pyloudnorm

    assets = shared["Assets"](args.native_data, args.index)
    native = assets.stock(ID, BANK)[0]
    dep = assets.stock(ID, DEP)
    if dep[0][8:] != b"content/audio/vehicle_frv\0":
        raise ValueError("Not the FRV bank")
    companions = tuple(args.empire.with_name(args.empire.name + x) for x in B.P.SUFFIXES)
    (row,) = [r for r in B.P.directory(args.empire) if r[:2] == (ID, BANK)]
    empire_raw = B.P.Resource(args.empire, row, companions).parts()[0]
    empire = restore_vorbis_propulsion_if_v25(empire_raw, native)
    if native == empire or {audit["sha"](x) for x in (native, empire)} != builder["V25_BANKS"]:
        raise ValueError("Unexpected supported bank pair")
    meter = pyloudnorm.Meter(RATE)
    before = audit["media"](audit["chunks"](native, 16))
    header = assets.native.read(assets.archive(ID, BANK), 0, 72)
    mode_shas: dict[str, set[str]] = {}
    for mode, source in (("clones", native), ("empire", empire)):
        samples, report = {}, []
        for i, key in enumerate(builder["PROPULSION"] + builder["START"] + builder["STOP"]):
            samples[key], info = synth(before[key], key, i, meter, mode=mode)
            report.append(info)
        mode_shas[mode] = {entry["sha256"] for entry in report}
        routing(source)
        output, edits = builder["replace"](source, samples, v25=True)
        checks = audit["validate"](source, output, v25=True)
        checks.update(routing(output))
        original = audit["media"](audit["chunks"](source, 16))
        preserved = {str(k): audit["sha"](v) for k, v in original.items() if k not in samples}
        if any(before[k] != original[k] for k in samples):
            raise ValueError("Existing overlay has a conflicting propulsion change")
        out = args.out / mode
        resources = {(ID, BANK): B.P.Generated((output, b"", b"")), (ID, DEP): B.P.Generated(dep)}
        files = shared["write_checked"](out, 1048, header, resources)
        checks.update(
            files=files,
            packSlot=49 if mode == "clones" else 1053,
            mode=mode,
            profile="aratech-74z-speeder-bike" if mode == "empire" else "republic-barc-speeder",
            media=report,
            preservedSha256=preserved,
            existingDifferences=[k for k, v in original.items() if before[k] != v],
            hierarchyEdits=len(edits),
            meterSha256=audit["sha"](args.meter_wheel.read_bytes()),
            measurement="Integrated LUFS per decoded replacement, before runtime layer mixing",
            liveChecks=[
                "start",
                "idle",
                "acceleration",
                "coast",
                "reverse",
                "stop",
                "turret",
                "horn",
                "impacts",
            ],
        )
        (out / "audit.json").write_text(json.dumps(checks, indent=2), encoding="utf-8")
        print(mode, files, checks["preservedMediaCount"], checks["codecMismatches"])
    if mode_shas["clones"] & mode_shas["empire"]:
        raise ValueError("Clones BARC and Empire 74-Z FRV WEMs must be 100% faction-distinct")


if __name__ == "__main__":
    main()

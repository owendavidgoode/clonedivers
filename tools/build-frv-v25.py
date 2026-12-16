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


def synth(source: bytes, key: int, variant: int, meter: object) -> tuple[bytes, dict]:
    channels, rate = struct.unpack_from("<HI", source, 22)
    if rate != RATE or channels not in (1, 2):
        raise ValueError("Unreviewed source layout")
    loop = key in builder["PROPULSION"]
    frames = RATE * 6 if loop else B.u32(source, 44)
    t = np.arange(frames) / RATE
    phase = variant * np.pi / 6
    if loop:
        # Integral numbers of cycles, including both modulation sidebands.
        carrier = (61 + variant * 4) * t
        env = 0.94 + 0.06 * np.cos(np.pi * t)
    else:
        r = t / (frames / RATE)
        up = key in builder["START"]
        carrier = t * (36 + 58 * r if up else 152 - 58 * r)
        env = np.sin(np.pi * r) ** 1.4 * (1 if up else np.exp(-2 * r))
    waveforms = []
    for channel in range(channels):
        p = phase + channel * 0.42
        angle = 2 * np.pi * carrier
        signal = np.sin(angle + 0.36 * np.sin(4 * np.pi * t + p))
        signal += 0.41 * np.sin(2 * angle + 1.2 * np.sin(6 * np.pi * t + p))
        signal += 0.23 * np.sin(4 * angle + 0.65 * np.sin(30 * np.pi * t + p))
        signal += 0.11 * np.sin(7 * angle + 2 * np.sin(11 * np.pi * t + p))
        waveforms.append(signal * env)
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
    empire = B.P.Resource(args.empire, row, companions).parts()[0]
    if native == empire or {audit["sha"](x) for x in (native, empire)} != builder["V25_BANKS"]:
        raise ValueError("Unexpected supported bank pair")
    meter = pyloudnorm.Meter(RATE)
    samples, report = {}, []
    before = audit["media"](audit["chunks"](native, 16))
    for i, key in enumerate(builder["PROPULSION"] + builder["START"] + builder["STOP"]):
        samples[key], info = synth(before[key], key, i, meter)
        report.append(info)
    header = assets.native.read(assets.archive(ID, BANK), 0, 72)
    for mode, source in (("clones", native), ("empire", empire)):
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
            mode=mode,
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


if __name__ == "__main__":
    main()

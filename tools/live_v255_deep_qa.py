#!/usr/bin/env python3
r"""Wave 3 only. Run in an unlocked, idle Windows desktop session.

    python tools/live_v255_deep_qa.py --phase all --out D:\v255-staging\wave3\run1 --launcher-exe RC\Clonedivers.exe --catalog CATALOG --zips ZIP_DIR --empire-pack FULL_EXPORT --clones-pack FULL_EXPORT
    python tools/live_v255_deep_qa.py --phase recover --out D:\v255-staging\wave3\run1\desktop-gui
    python tools/live_v255_deep_qa.py --phase whisper-audit --out D:\v255-staging\wave3\run1
    python tools/live_v255_deep_qa.py --phase soak-adjudicate --out D:\v255-staging\wave3\run1 --attempt <id> --reason "<review evidence>"
    python tools/live_v255_deep_qa.py --phase soak-verdict --out D:\v255-staging\wave3\run1

Use a new output directory per qualification. Single phases share that directory.
Live phases use the isolated QA copy, never the Steam game. Evidence requirements
and pending visual checks are written beside the original frames. See --help.

After human review, soak-adjudicate appends a decision for one failed attempt
in that output root. It preserves the failure and its receipt. Rerun soak-verdict
to list decisions and remaining blockers. Both modes still need a passing run.
"""
from __future__ import annotations

import argparse
from collections import Counter
from contextlib import contextmanager, nullcontext
import ctypes
from datetime import datetime, timezone
from functools import cache
import hashlib
import importlib
import json
import math
import multiprocessing
import os
from pathlib import Path
import re
import shutil
import stat
import struct
import subprocess
import sys
import threading
import time
import uuid
import wave
import zlib

import numpy as np
from PIL import Image, ImageGrab

TOOLS = Path(__file__).resolve().parent
LAB = TOOLS / "forge-lab"
if __package__:  # Keep sibling CLI modules importable under python -m unittest tools/...
    sys.path.insert(0, str(TOOLS))
sys.path.insert(0, str(LAB))
from operation_receipt import MissionEnded, receipt as operation_receipt
BASE = Path(r"C:\Users\goode\Clonedivers-QA")
STAGING = BASE / "v25-work/staging"
HD2H = BASE / "project/clonedivers-lab/holistic-harness"
HF = BASE / "qa/r22-24/HellForge"
GAME = HF / "game/bin/helldivers2.exe"
RESOURCES = TOOLS.parent / "Clonedivers/Resources"
CATALOGS = {"gameplay": "forge-gameplay-build25480438-r34.json",
            "empire": "hellforge-empire-r75.json", "commandos": "hellforge-clones-r56.json"}
BASELINE = STAGING / "qa-baseline-v255-manifest.json"
BUILD = "25480438"
PROFILE = "clonedivers-armory"
MODES = ("empire", "clones")
SOAK_PHASES = ("empire-soak", "clones-soak")
PHASES = ("desktop-gui", "empire-d12", "clones-d12", "whisper-audit", "all", "recover",
          *SOAK_PHASES, "soak-verdict", "soak-adjudicate")
SOAK_MIN_SECONDS = 540
SOAK_BUDGET_SECONDS = 45 * 60
SOAK_FOCUS_SECONDS = 60
SOAK_MAX_MISSIONS = 6
SOAK_QUIT_GRACE_SECONDS = 20  # Clean Exit's QUIT_GRACE_MS, measured from quit committed.
SOAK_BRIEFING_TRIES = 3
CAMERA = "clonedivers.empire-camera-pullback"
HUD = "clonedivers.titanfall-walker-hud"
WRITER = "clonedivers.empire-atst-writer"
CLEAN = "clonedivers.clean-exit"
SEAF = "local.heavy-seaf-presence"
CHAOS = "clonedivers.chaos-invasions"
DOUBLED = "clonedivers.doubled-stratagems"
BOT_SHIPS = {"db90077e76faa025", "d84ffc32a6e640a8"}
WARP_SHIP = "74e2285c01da4f71"
CARRIER_SHIPS = BOT_SHIPS | {WARP_SHIP}
BERSERKER = 0xA6A68D8AF177F3A1
PACK = {"empire": ("pack.ef3458f5-f409-4f24-8933-05fdc10a0061", "empire-133609b29a6b495ea29d4b7401cd691d"),
        "clones": ("pack.b7b312b3-d764-4c7e-a287-3ce7e6b65851", "commandos-e99f990472be48e2bedf94073495c317")}
BASELINE_PACKS = {PACK["empire"][1]: 155, PACK["clones"][1]: 146}
EXOS = {"79e4b3d2da5e45e3": "EXO-45", "058e6dc1d55c0720": "EXO-45", "c2d449ecf7facab1": "EXO-49"}
GUNS = {"EXO-45": {"824b7e0c4c879eb5", "08f6089289c83d22"},
        "EXO-49": {"ff9878576a4c543b", "e5f64dcc3bfe9dd1"}}
EXO_IDS = {"scout": 27, "assault": 10}
PICK_IDS = {**EXO_IDS, "las98": 63}
# Drop Prep Cell(0..8), 57 px pitch at 1280x720. The lower fifth cell is the booster.
DROP_SLOTS = [(63+57*col, y) for y, width in ((529, 5), (586, 4)) for col in range(width)]
TABLE = {"empire": "GALACTIC CIVIL WAR", "clones": "CLONE WARS"}
BEAM = {"empire": r"\b(?:e web l|sustained beam cannon)\b",
        "clones": r"\b(?:dc 15l|sustained beam cannon)\b"}
SQUAD = {"empire": r"\bimperial squad reinforcement\b", "clones": r"\brepublic clone squad\b"}
# 0.2.26 names both variants AT-TE. Match the model plus its name or unique tooltip.
ATTE = {
    "scout": r"\bat te\b.*\b(?:scout walker|anti armor ordnance|rapid fire antipersonnel cannons)\b",
    "assault": r"\bat te\b.*\b(?:heavy walker|dual heavy mass driver autocannons)\b",
}
# Build 25480438 armor and helmet bindings, including the amber-visored Scout.
TK = (0xF7E6F127, 0x8D06EA5A)
BIKER = {(0x55FD699B, 0x289884F4), (0x16E1B9D3, 0x9F3F8A17)}
HZ = 48_000
MIN_COMBAT = 480
KITS = {
    "tk": "TK Stormtrooper - Early Empire",
    "biker_scout": "Imperial Biker Scout",
    "snowtrooper": "Snowtrooper",
    "gunner": "Imperial Death Star Gunner",
    "royal_guard": "Emperor's Royal Guard",
    "shadow_guard": "Imperial Shadow Guard",
    "kx": "KX-Series Security Droid",
    "sapper": "Wet Weather Trooper - Sapper",
    "marshal": "Imperial Frontier Garrison Marshal",
    "navy": "Imperial Navy Trooper",
    "viper": "Imperial Viper Commando",
}
KIT_CAPE = 0x651133DD
KIT_IDS = {
    "tk": (0xF7E6F127, 0x8D06EA5A),
    "biker_scout": (0x55FD699B, 0x289884F4),
    "snowtrooper": (0x756159E4, 0x5AAF5D66),
    "gunner": (0xDBC21A99, 0xED2350CA),
    "royal_guard": (0x30E54B57, 0x6809AD22),
    "shadow_guard": (0xFDE8F657, 0xA8BF0CCB),
    "kx": (0xD2C578E1, 0xD11DA85B),
    "sapper": (0x5F075DC5, 0xFDB93622),
    "marshal": (0x16EEB860, 0xF646F083),
    "navy": (0x9FA96490, 0x8AF14536),
    "viper": (0xEC4638AF, 0xE4E2B61B),
}


class Blocked(RuntimeError):
    """Missing, contradictory, unsafe or incomplete evidence."""


class SoakBudget(RuntimeError):
    """Stop deployment/combat, leaving the independent shutdown budget intact."""


def require(ok, why):
    if not ok:
        raise Blocked(why)


def now():
    return datetime.now(timezone.utc).isoformat()


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def save(path, value, *, durable=False):
    tmp = path.with_suffix(path.suffix + ".tmp")
    with tmp.open("w", encoding="utf-8") as stream:
        json.dump(value, stream, ensure_ascii=False, indent=2, allow_nan=False)
        stream.write("\n")
        if durable:
            stream.flush()
            os.fsync(stream.fileno())
    tmp.replace(path)


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def decode_log(data, *, final=True, scan=False):
    """Never silently strip embedded NULs or parse incomplete log records."""
    encoding = "utf-8-sig"
    if data.startswith((b"\xff\xfe", b"\xfe\xff")):
        encoding = "utf-16"
    elif b"\x00" in data[:1024]:
        sample = data[:1024]
        for offset, name in ((1, "utf-16-le"), (0, "utf-16-be")):
            if sample[offset::2].count(0) > len(sample) // 4:
                encoding = name
                break
    if scan:
        # A crash can leave a torn last line. Salvage fault markers only.
        return data.decode(encoding, errors="replace")
    if not final:
        import codecs
        text = codecs.getincrementaldecoder(encoding)().decode(data, final=False)
        text = text[:text.rfind("\n") + 1]
    else:
        text = data.decode(encoding)
        require(text.endswith("\n"), "empty or truncated final log")
    require(not re.search(r"[\x00-\x08\x0b\x0c\x0e-\x1f\x7f]", text), "binary/control bytes in game log")
    return text


def fields(line):
    return dict(re.findall(r"(\w+)=([^\s;]+)", line))


def rows(text, marker):
    return [fields(line.split(marker, 1)[1]) for line in text.splitlines() if marker in line]


def words(text):
    text = re.sub(r"(?<=\w)['’](?:s|ll|re|ve|d|m)\b", "", text.lower())
    return " ".join(re.findall(r"[a-z0-9]+", text.replace("’", "").replace("'", "")))


def includes(text, label):
    return f" {words(label)} " in f" {words(text)} "


def roi(image, rect):
    """Normalized, tightly interior boxes. Do not count bright background as a kit."""
    x, y, r, b = rect
    require(0 <= x < r <= 1 and 0 <= y < b <= 1, f"invalid ROI {rect}")
    w, h = image.size
    crop = image.crop((round(x*w), round(y*h), round(r*w), round(b*h))).convert("RGB")
    require(min(crop.size) >= 6, "ROI too small")
    return np.asarray(crop, dtype=np.float32)


def luma(pixels):
    return pixels @ np.array([.2126, .7152, .0722], dtype=np.float32)


def world_image(image):
    # Check the original client's interior independently of a receipt or HUD.
    require(image.size == (1280, 720), "wrong game client size")
    center = np.asarray(image.crop((256, 144, 1024, 576)).convert("L"))
    # A small bright crosshair can raise the standard deviation of flat gray.
    histogram = np.bincount(center.ravel())
    require(float(center.std()) >= 3. and histogram.max() < .90*center.size,
            "uniform game world behind HUD")
    # A horizon and a few HUD stamps have contrast but little two-axis detail.
    # Measure over five pixels so smoothed terrain in fog still contributes.
    tiles = center.astype(np.int16).reshape(4, 108, 6, 128).transpose(0, 2, 1, 3)
    detailed = tiles.std(axis=(2, 3)) >= 3
    for plane in (tiles, tiles.swapaxes(2, 3)):
        detailed &= (np.abs(plane[..., 5:]-plane[..., :-5]) >= 3).mean(axis=(2, 3)) >= .025
    require((histogram >= 32).sum() >= 12 and detailed.sum() >= 6
            and detailed.any(axis=1).sum() >= 2 and detailed.any(axis=0).sum() >= 3,
            "insufficient two-dimensional world texture behind HUD")


def background_texture(pixels, label):
    # Measure the background, excluding the bright marker/flash and its edges.
    y = luma(pixels)
    background = (y <= np.percentile(y, 75)) & (pixels.max(axis=2) < 240)
    require(background.sum() >= 12 and y[background].std() >= 3, f"flat background at {label}")
    for plane, mask in ((y, background), (y.T, background.T)):
        detail = (np.abs(np.diff(plane)) >= 3) & mask[:, 1:] & mask[:, :-1]
        require(detail.sum() >= max(2, .02*y.size), f"no spatial detail at {label}")


def light_shape(mask):
    """Compare lit silhouettes independently of box padding and screen position."""
    rows, cols = mask.nonzero()
    crop = mask[rows.min():rows.max()+1, cols.min():cols.max()+1]
    return crop.shape, np.packbits(crop).tobytes()


def armory_light(image, helmet, torso):
    result = {}
    for part, box in (("helmet", helmet), ("torso", torso)):
        y = luma(roi(image, box))
        stats = {"mean": float(y.mean()), "median": float(np.median(y)), "black": float((y <= 18).mean())}
        require(stats["mean"] >= 28 and stats["median"] > 18 and stats["black"] < .5,
                f"Armory {part} underlit/backlit {stats}")
        result[part] = stats
    return result


def disjoint(a, b):
    return a[2] <= b[0] or b[2] <= a[0] or a[3] <= b[1] or b[3] <= a[1]


def sky_light(image, mode, boxes):
    expected = {"empire": {"isd"}, "clones": {"venator", "lucrehulk"}}[mode]
    require(set(boxes) == expected, "missing or wrong hulls")
    result, used = {}, []
    for name, (hull, sky) in boxes.items():
        require(all(disjoint(hull, other) for other in [sky, *used]), "overlapping hull/sky samples")
        used.append(hull)
        y = luma(roi(image, hull))
        floor = float(luma(roi(image, sky)).mean())
        avg, median = float(y.mean()), float(np.median(y))
        require(min(avg, median) > 18 and avg > floor, f"{name} silhouette {avg:.1f} vs sky {floor:.1f}")
        result[name] = {"mean": avg, "median": median, "sky": floor}
    return result


def stratagems_jammed_image(image) -> bool:
    """Detect the bright-red STRATAGEMS header shown inside Stratagem Jammer radii and Ion Storms."""
    w, h = image.size
    box = (round(18 * w / 1280), round(22 * h / 720), round(122 * w / 1280), round(54 * h / 720))
    arr = np.asarray(image.convert("RGB").crop(box), dtype=np.float32)
    r, g, b = arr[:, :, 0], arr[:, :, 1], arr[:, :, 2]
    red_px = int(((r > 125) & (r > 1.75 * g) & (r > 1.75 * b)).sum())
    white_px = int(((r > 155) & (g > 155) & (b > 155)).sum())
    return red_px >= 60 and red_px > white_px * 2


def emerald(image, box):
    r, g, b = roi(image, box).transpose(2, 0, 1)
    mask = (g > 105) & (g > r*1.5) & (g > b*1.18)
    require(mask.sum() >= 12 and max(np.ptp(x) for x in mask.nonzero()) >= 8, "no emerald beam/bolt")
    return int(mask.sum())


def beam_core_pixels(image, box=(0.36, 0.36, 0.66, 0.70)):
    """Count ignited high-luminance green laser core pixels, rejecting dim acid-planet sky/moss."""
    crop = np.asarray(roi(image, box), dtype=np.int16)
    r, g, b = crop[:, :, 0], crop[:, :, 1], crop[:, :, 2]
    core = (g >= 220) & ((g - r) >= 55) & (g >= b + 20)
    return int(core.sum())


def bridge_text(mode, monitor, prefix, panel):
    expected, code = {"empire": ("Imperial", "ISD"), "clones": ("Republic", "RSD")}[mode]
    require(includes(monitor, f"{expected} Fleet Command"), "wrong or unreadable wall monitor")
    require(not any(native_leaks().search(words(s)) for s in (monitor, prefix)), "vanilla bridge lettering")
    require(re.search(rf"\b{code}\b", prefix.upper()), f"missing {code} ship prefix")
    r, g, b = panel.transpose(2, 0, 1)
    require(((b > 95) & (b > 1.4*r) & (b > 1.08*g)).mean() > .02, "unlit blue display")


def permit_text(text, name):
    require(includes(text, name), f"unreadable permit {name}")
    require(not re.search(r"\b(vanilla|replaces)\b", words(text)), "replacement tags on permit")


def difficulty(selection, text):
    label = words(text)
    # Windows WinRT OCR deterministically classifies FS Sinclair's serifed 'K' on the
    # 1280x720 '12 - ULTRAKILL' badge as 'H' ('ULTRAHILL') or 'R' ('ULTRARILL').
    require(selection == 12 and re.search(r"\b(?:l\s*)?12\s*(?:[-–—:]\s*)?ultra[\s-]*[khr]ill\b", text, re.I)
            and not re.search(r"\b(?:super\s*helldive|total\s*war)\b", label),
            "need selected D12 and unambiguous visible 12 ULTRAKILL")
    require(not re.search(r"\beliminate (?:the )?devastator\b|\b(?:d|difficulty|l)\s*1\b", label),
            "conflicting D1 mission evidence")


def validate_gui(elements, mode, screen_text, button):
    """Match the real Avalonia shell as well as the Ready / PLAY variant."""
    visible = " ".join(x["name"] for x in elements)
    warning = r"review\s+duplicate|duplicate (?:or )?custom mods|mod conflicts?|conflicting mods|resolve conflicts?"
    require(not re.search(warning, words(visible + " " + screen_text)), "launcher conflict banner")
    selected = [x["name"].lower() for x in elements if x["name"].lower() in (*MODES, "regular")
                and x["status"].lower() == "selected"]
    require(selected == [mode], f"card selection mismatch {selected}")
    cta = [x for x in elements if x["id"] == "HeroPrimaryButton" and x["enabled"]]
    require(len(cta) == 1 and includes(visible+" "+screen_text, "active")
            and (includes(visible, "Ready to play") or includes(visible, "Ready Active")),
            "launcher is not ready")
    launch = {"empire": "Launch Empiredivers", "clones": "Launch Clonedivers",
              "regular": "Launch Regular Hellforge"}[mode]
    play = words(cta[0]["name"]) == "play"
    require(play or words(cta[0]["name"]) == words(launch), "wrong launch action")
    r, g, b = np.asarray(button.convert("RGB"), dtype=float).transpose(2, 0, 1)
    palette = (g > 105) & (g > 1.2*r) & (g > 1.1*b)
    if not play:
        palette = (r > 140) & (b < 120) & ((g < .6*r) if mode == "empire" else (g > .45*r) & (g < .9*r))
    require(palette.mean() >= .15, "inactive launch color")
    match = re.search(r"\b(r34-[a-f0-9]{4})\s*[·•\-]?\s*v2\.9\.0(?![.\w])", visible, re.I)
    require(match and not match[1].endswith("-0000"), "footer version or match code missing")
    return {"mode": mode, "code": match[1], "version": "2.9.0", "warnings": 0, "cta": cta[0]["name"]}


# Native receipts must come from one new session, after E, and on both sides
# of each cannon shot. A parked chassis, HUD installation or earlier mount is insufficient.
def walker_ref(probe, layout, vehicle):
    """Join the delivered entity to its live UnitRef using the harness's qualified EntityManager."""
    manager = probe.g("entities")
    entity, resource = vehicle["entity"], vehicle["resource"]
    require(manager and layout and 0 < entity < 0xffffffff and resource in EXOS, "missing walker identity")
    index = probe._hashed(manager + 0xF1AEB0, entity)
    require(index is not None and 0 <= index < layout["capacity"], "walker entity is no longer registered")
    address = manager + layout["records_offset"] + 24*index
    res, eid, ref = struct.unpack("<QII", probe.read(address, 16))
    require(eid == entity and res == int(resource, 16) and 0 < ref < 0xffffffff
            and ref == vehicle.get("unitRef", ref), "stale or substituted walker UnitRef")
    return ref


def hatch_prompt(text):
    # Like 12 - ULTRAKILL ('ULTRAHILL'), WinRT OCR classifies FS Sinclair's serifed 'K' in WALKER as 'K' or 'H'.
    w_word = r"wal[kh]er"
    target = rf"(?:the )?(?:at te|{w_word}|exosuit|exo suit|hatch|scout {w_word}|heavy {w_word}|assault {w_word})\b"
    verb = r"(?:(?:to )?(?:enter|board|mount|pilot|use|interact with) )?"
    label = words(text)
    require(re.search(r"\be " + verb + target, label)
            or re.search(r"\b" + verb + target + r" e\b", label), "no walker hatch E prompt")


def any_walker_hatch_prompt(text, mode):
    if mode == "clones":
        hatch_prompt(text)
        return
    w_word = r"wal[kh]er"
    target = rf"(?:the )?(?:at st|{w_word}|exosuit|exo suit|hatch|scout {w_word}|heavy {w_word}|assault {w_word})\b"
    verb = r"(?:(?:to )?(?:enter|board|mount|pilot|use|interact with) )?"
    label = words(text)
    require(re.search(r"\be " + verb + target, label)
            or re.search(r"\b" + verb + target + r" e\b", label), "no walker hatch E prompt")


def convergence(row, vehicle):
    stamp, frame, fov = int(row.get("qpc_ns", 0)), int(row["frame"]), float(row.get("fov", 0))
    require(row["nodes"] == "198" and int(row["weapons"]) >= 2 and frame > 0
            and row["resource"].lower().removeprefix("0x") == vehicle["resource"]
            and int(row["walker"], 0) == vehicle["unitRef"] and .45 <= fov < 3.1,
            "incomplete convergence or wrong mounted walker")
    return stamp, frame, fov


def mounted(camera, hud, delivery, hatch, trigger):
    require(all(isinstance(r, dict) for r in (delivery, hatch, trigger)), "missing mounted action receipts")
    entity, ref, exo = (delivery.get(k) for k in ("entity", "unitRef", "resource"))
    require(exo in EXOS and all(type(v) is int and 0 < v < 0xffffffff for v in (entity, ref))
            and hatch.get("key") == "E" and all(hatch.get(k) == delivery[k] for k in ("entity", "unitRef", "resource")),
            "no corresponding hatch interaction or unknown EXO")
    hatch_prompt(hatch.get("prompt", ""))
    label = "atte_" + EXOS[exo][-2:]
    zoom, down, up, release = [trigger.get(k) for k in ("aimDownNs", "downNs", "upNs", "aimUpNs")]
    stamps = [delivery.get("ns"), hatch.get("startNs"), hatch.get("endNs"), zoom, down, up, release]
    require(trigger.get("weapon") == label and trigger.get("button") == "left"
            and all(type(x) is int and x > 0 for x in stamps)
            and all(a < b for a, b in zip(stamps, stamps[1:])), "missing or misordered hatch/RMB/fire window")
    require("installed camera & telemetry pipeline" in hud, "HUD pipeline absent")
    toggles = rows(hud, "TFH_HUD dual_view_toggle")
    require(not toggles or toggles[-1]["mode"] == "3p_tactical", "first-person HUD")
    change = rows(camera, "ECP_CAMERA profile_change")
    require(len(change) == 1 and change[0].get("to") == "walker" and change[0].get("from") != "walker"
            and change[0].get("bypass_reason") == "active", "no fresh mounted camera transition after interact")
    require(not re.search(r"ECP_WATCHDOG|hotkey_toggle state=paused|ECP_CAMERA disarmed|"
                          r"profile_change .*?to=(?!walker\b)|bypass_reason=(?!active\b)", camera),
            "dismount, wrong walker profile or bypass")
    frames, before, held, after = [], [], [], []
    for row in rows(camera, "ECP_CAMERA AT-TE convergence"):
        stamp, frame, fov = convergence(row, delivery)
        require(stamp > hatch["startNs"] and (not frames or (frames[-1][0] < frame and frames[-1][1] < stamp)),
                "stale walker convergence")
        frames.append((frame, stamp))
        if stamp < zoom:
            before.append(fov)
        elif down < stamp < up:
            held.append(fov)
        elif stamp > release:
            after.append(fov)
    require(before and held and after and min(held) + .02 < min(before[-1], after[-1])
            and abs(before[-1]-after[-1]) < .05, "no in-trigger third-person zoom and FOV recovery")
    shots = 0
    for row in rows(camera, "ECP_CAMERA AT-TE shots"):
        if down < int(row.get("qpc_ns", 0)) < up:
            require(int(row["walker"], 0) == ref and int(row["added"]) > 0
                    and row["source"].lower().removeprefix("0x") in GUNS[EXOS[exo]] | {exo},
                    "shot counter belongs to a different walker or weapon")
            shots += int(row["added"])
    require(shots > 0, "no positive in-trigger mounted shot delta")
    return dict(exo=EXOS[exo], entity=entity, walker=ref, frames=[n for n, _ in frames],
                fov=[before[-1], min(held), after[-1]], shots=shots, delivery=delivery, hatch=hatch, trigger=trigger)


FATAL_TRACE = re.compile(
    r"(?:0x|(?:exe|dll)\+)0*(?:5b3345|58eb98|58edfc|615714|c948a|626296)\b|"
    r"guard_intervention=1|MAIN_THREAD_STALL_SAMPLE|0xc0000005|EXCEPTION_ACCESS_VIOLATION|"
    r"unhandled exception|fatal error|\bcrash:|ECP_WATCHDOG FAIL|DXGI_ERROR_DEVICE_(?:HUNG|REMOVED)|"
    r"timeout_fail_closed|BIKESHED_POOL_GUARD: installed=0|"
    r"(?:SceneGraph|RenderWait|PoseOutput|BinkSetInfo) guard (?:installed=0|[^\r\n]*failed=(?!none\b))", re.I)
SOAK_FAULT = re.compile(FATAL_TRACE.pattern + r"|(?:unhandled|teardown|native)[ _-]fault|"
                        r"passed on: (?:exception|severe fault)|TerminateProcess\(|"
                        r"(?:\b|DXGI_ERROR_)device[ _-](?:hang|hung|removed|reset)\b|0x887a000[567]\b", re.I)


def clean_trace(logs):
    clean = logs[CLEAN]
    for marker in ("SceneGraph guard installed=1 pins=19 failed=none",
                   "RenderWait guard installed=1 pins=18 failed=none",
                   "PoseOutput guard installed=1 pins=8 failed=none",
                   "BIKESHED_POOL_GUARD: installed=1 pins=8 hooks=5"):
        require(clean.count(marker) == 1, f"guard receipt missing or duplicated {marker}")
    for name, text in logs.items():
        problem = FATAL_TRACE.search(text)
        if problem:
            raise Blocked(f"{name} crash/guard evidence {problem[0]}")


def validate_result(result, run_id, pid, mode, versions, activation):
    require(re.fullmatch("[a-f0-9]{32}", run_id) and result["runId"] == run_id and result["gamePid"] == pid,
            "session identity mismatch")
    profile = str(result["profile"]).replace("\\", "/")
    require(result["gameLaunched"] is True and (profile == PROFILE or profile.endswith(f"/profiles/{PROFILE}/profile.json")),
            "wrong game or profile")
    require(all(int(str(result[k]), 0) == 0 for k in ("exitCode", "gameExitCode")), "unclean process exit")
    require(all(result[k] is True for k in ("copyExeUnchanged", "copyDllUnchanged",
                                           "installedExeUnchanged", "installedDllUnchanged")), "game files changed")
    mods = result["mods"]
    require(not mods["problems"] and mods["digest"], "unverified loaded mods")
    actual = [m.strip().partition(" ") for m in mods["loaded"]]
    loaded = {key: version for key, _, version in actual}
    require(len(loaded) == len(actual) and (WRITER in loaded) == (mode == "empire"), "duplicate/wrong writer")
    from qa_attempt import DIAGNOSTICS
    require([mid for mid in loaded if mid not in DIAGNOSTICS] == activation[::-1],
            "runtime activation order differs from the isolated preset")
    require(PACK[mode][0] in loaded and all(key == mode or ident not in loaded
                                          for key, (ident, _) in PACK.items()), "wrong universe loaded")
    for mid, version in versions.items():
        require(loaded.get(mid) == version, f"missing or wrong version {mid}")
    require({CAMERA, HUD, CLEAN, SEAF, CHAOS, "clonedivers.doubled-stratagems"} <= loaded.keys(),
            "missing native runtime evidence")


def combat_seconds(intervals, minimum=MIN_COMBAT):
    """Only completed, bounded actions with a live target and valid telemetry at both ends."""
    total, firing, last = 0, 0, 0
    targets = set()
    for item in intervals:
        a, b = item["startNs"], item["endNs"]
        require(0 < a < b and a >= last and b-a <= 2_000_000_000
                and type(item["target"]) is int and 0 < item["target"] < 0xffffffff
                and item["alive"] is True and item["action"] in {"fire", "fight", "strafe", "advance"},
                "invalid or overlapping combat interval")
        total += b-a
        if item["action"] in {"fire", "fight"}:
            firing += b-a
            targets.add(item["target"])
        last = b
    require(total >= minimum * 1_000_000_000, f"only {total/1e9:.1f} seconds of active combat")
    require(firing >= total/2 and len(targets) >= 2, "no sustained fire against multiple enemies")
    return round(total / 1e9, 3)


def verify_berserker(data, resource):
    """Read the named native record and UNIT from this build's base archive, never a patch."""
    require(resource == BERSERKER, "unverified cha_berserker resource")
    archive = "62540171a97848cf"
    slim = importlib.import_module("hd2-native-archives").NativeSlim(data)
    kind = 0x5F7203C8F280DAB8
    _, (named, _, _) = slim.resource(archive, resource, kind)
    require(named.startswith(struct.pack("<QQ", kind, resource)) and named[32:].startswith(b"berserker/cha_berserker\0"),
            "cha_berserker identity missing from native archive")
    _, (unit, _, _) = slim.resource(archive, resource, 0xE0A48D0BE9A7453F)
    digest = hashlib.sha256(unit).hexdigest()
    require(digest == "7d938c8923a7c3ec596e7db83a3b1d71984a144addbd496e2e015142cdb863da",
            "wrong build 25480438 cha_berserker UNIT")
    return {"build": BUILD, "archive": archive, "resource": f"{resource:016x}", "unitSha256": digest}


AAT_NATIVES = {
    "d37e8d120d2836e3",
    "1127b5b2e2e60f62",
    "a8e00ec2c637c631",
    "5a060b2697719b81",
    "00bcf8247a544cdc",
    "49674794a165eda8",
    "5d142c3a73ebc634",
    "b8fe3a0fe1a58465",
}


def aat_resources(text: str) -> list[str]:
    """Match native Automaton tank entities and their session-registered Chaos owned_bots_* aliases."""
    copies = set(AAT_NATIVES)
    for name, alias, source in re.findall(
            r"^(?:\d\d:\d\d:\d\d\.\d+\s+)?adding entity (\S+) \(([0-9a-f]{16})\) "
            r"as a copy of ([0-9a-f]{16})(?=,|\s|$)", text, re.M | re.I):
        alias, source = alias.lower(), source.lower()
        if re.fullmatch(r"clonedivers/chaos/v\d+/owned_bots_\d+", name) and source in AAT_NATIVES:
            if int(alias, 16) and alias not in CARRIER_SHIPS:
                copies.add(alias)
    return sorted(copies)


def berserker_resources(text: str) -> list[str]:
    """Only an owned Bot registration in this session can extend the pinned native ID."""
    native = f"{BERSERKER:016x}"
    copies = {native}
    sources = {}
    for name, alias, source in re.findall(
            r"^(?:\d\d:\d\d:\d\d\.\d+\s+)?adding entity (\S+) \(([0-9a-f]{16})\) "
            r"as a copy of ([0-9a-f]{16})(?=,|\s|$)", text, re.M | re.I):
        alias, source = alias.lower(), source.lower()
        require(sources.setdefault(alias, source) == source, "conflicting session copy resources")
        if re.fullmatch(r"clonedivers/chaos/v\d+/owned_bots_\d+", name) and source == native:
            require(int(alias, 16) and alias != native and alias not in CARRIER_SHIPS, "invalid cha_berserker copy")
            copies.add(alias)
    return sorted(copies)


def bot_dispatches(text):
    """On solo Automatons the game's director can own all the Bot hulls."""
    dispatches = []
    for wave in rows(text, "CHAOS_WAVE_DISPATCH:"):
        if wave.get("mode") != "transport":
            continue
        ship = wave.get("ship", "").lower()
        event = wave.get("event")
        faction = "0" if ship in BOT_SHIPS else "1"
        # The production dispatch omits faction. The event, hull and T row must agree.
        require(ship in CARRIER_SHIPS and event == ("droid_invasion" if faction == "0" else "squid_ships")
                and wave.get("faction", faction) in (faction, "Bots" if faction == "0" else "Squids")
                and 0 < int(wave.get("ships", 0)) <= int(wave.get("count", 0)) <= 6*int(wave["ships"]),
                "unknown or inconsistent transport dispatch")
        dispatches.append(dict(wave, faction=faction, ship=ship))
    return dispatches


def transport_dispatch_anchors(
    text: str,
    *,
    max_age_seconds: float | None = None,
    now_utc: datetime | None = None,
) -> list[tuple[int, list[float]]]:
    """Extract (dispatch_ordinal, [x, y, z]) from CHAOS_WAVE_DISPATCH transport lines."""
    out: list[tuple[int, list[float]]] = []
    idx = 0
    now_sec: float | None = None
    if max_age_seconds is not None:
        ref = now_utc if now_utc is not None else datetime.now(timezone.utc)
        now_sec = ref.hour * 3600.0 + ref.minute * 60.0 + ref.second + ref.microsecond / 1_000_000.0
    for line in text.splitlines():
        if "CHAOS_WAVE_DISPATCH:" not in line or "mode=transport" not in line:
            continue
        idx += 1
        if now_sec is not None:
            tm = re.match(r"\s*(\d{2}):(\d{2}):(\d{2})(?:\.(\d{1,6}))?\b", line)
            if not tm:
                continue
            frac = float(f"0.{tm[4]}") if tm[4] else 0.0
            line_sec = int(tm[1]) * 3600.0 + int(tm[2]) * 60.0 + int(tm[3]) + frac
            age = (now_sec - line_sec) % 86400.0
            if age > max_age_seconds:
                continue
        m = re.search(
            r"anchor=\(\s*([+-]?\d+(?:\.\d+)?)\s*,\s*([+-]?\d+(?:\.\d+)?)\s*,\s*([+-]?\d+(?:\.\d+)?)\s*\)",
            line,
        )
        if m:
            coords = [float(m[1]), float(m[2]), float(m[3])]
            if all(math.isfinite(c) for c in coords):
                out.append((idx, coords))
    return out


def world_position(value):
    return (isinstance(value, (list, tuple)) and len(value) == 3
            and all(type(v) in (float, int) and math.isfinite(v) for v in value))


def bot_ledger(text):
    last = -1
    for batch in rows(text, "CHAOS_LEDGER:"):
        for raw in batch["rows"].rstrip("|").split("|"):
            tag, stamp, epoch, faction, entity, resource, a, b, c = raw.split(",")
            ms = int(stamp)
            require(last <= ms < 0xffffffff, "invalid mission clock")
            last = ms
            yield tag, ms, int(epoch), faction, int(entity), int(resource, 16), int(a), int(b), int(c)


def transports(events, dispatches, *, closed):
    # The synchronous dispatch emits one T per ship in order. Journal batches
    # flush later, so use ships/count to delimit waves, never log wall time.
    flights = [r for r in events if r[0] == "T"]
    offset, bound, zones = 0, {}, set()
    for number, wave in enumerate(dispatches, 1):
        n = int(wave["ships"])
        group = flights[offset:offset+n]
        if len(group) < n and not closed:
            break
        require(len(group) == n and sum(r[7] for r in group) == int(wave["count"]),
                "dispatch and T seats disagree")
        offset += n
        for _, ms, epoch, faction, ship, resource, zone, seats, active in group:
            require(faction == wave["faction"] and 1 <= seats <= 6 and active in (0, 1)
                    and resource in (0, int(wave["ship"], 16)), "bad transport faction, hull or seats")
            if not active:
                continue
            require(0 < ship < 0xffffffff and 0 < zone < 0xffffffff and (epoch, zone) not in zones
                    and ship not in bound, "ambiguous carrier or zone")
            zones.add((epoch, zone))
            bound[ship] = dict(ship=ship, shipResource=wave["ship"], missionEpoch=epoch, faction=faction,
                               zone=zone, dispatch=number, carrierMs=ms, seats=seats)
    require(not closed or offset == len(flights), "unmatched transport")
    return bound


def transport_passengers(events, flights):
    """Join only T -> located C -> located B, never an outpost, escort or breach."""
    excluded = {r[4] for r in events if r[0] in "QNAX"} | flights.keys()
    candidates = Counter(r[4] for r in events if r[0] == "C")
    launched, located, used, passengers = set(), {}, Counter(), []
    for tag, ms, epoch, faction, eid, res, a, b, c in events:
        if tag == "T" and eid in flights:
            launched.add(eid)
        elif tag == "L":
            launched.discard(eid)
        elif tag == "C" and c == 1 and b in launched and candidates[eid] == 1:
            flight = flights[b]
            if (epoch, faction, a) == (flight["missionEpoch"], flight["faction"], flight["zone"]):
                located[epoch, faction, a, eid] = flight, res
        elif tag == "B" and a == 0 and b == 1 and 0 < eid < 0xffffffff and eid not in excluded:
            flight, candidate = located.pop((epoch, faction, c, eid), (None, None))
            if not flight or flight["ship"] not in launched or candidate not in (0, res) or not 0 < res < 2**64:
                continue
            ship = flight["ship"]
            used[ship] += 1
            require(used[ship] <= flight["seats"] and 0 <= ms-flight["carrierMs"] <= 30_000,
                    "impossible passenger count or time")
            resource = f"{res:016x}"
            require(resource not in CARRIER_SHIPS, "carrier counted as a passenger")
            passengers.append(dict(flight, entity=eid, resource=resource, ms=ms))
    return passengers


def carrier_evidence(text, *, closed, events=None):
    dispatches = bot_dispatches(text)
    if events is None:
        events = list(bot_ledger(text))
    flights = transports(events, dispatches, closed=closed)
    passengers = transport_passengers(events, flights)
    passenger_ids = {p["entity"] for p in passengers}
    copies = berserker_resources(text)
    associations = [p for p in passengers if p["resource"] in copies]
    return {"dispatches": len(dispatches), "flights": list(flights.values()),
            "carriers": list(dict.fromkeys(p["ship"] for p in passengers)), "passengers": passengers,
            "otherSources": sorted({r[4] for r in events if r[0] in "QNAXBPOE" and r[4] not in passenger_ids}),
            "nonBotResources": sorted({f"{r[5]:016x}" for r in events if r[3] != "0" and r[5] > 0}),
            "berserkerResources": copies, "berserkers": sorted(p["entity"] for p in associations),
            "associations": associations}


def populated_waves(evidence, active_seconds):
    passengers = evidence["passengers"]
    if active_seconds < MIN_COMBAT:
        return bool(passengers)
    stamps = [p["carrierMs"] for p in passengers]
    return len({p["dispatch"] for p in passengers}) >= 2 and max(stamps)-min(stamps) >= 30_000


def dropships(text, level, berserker=BERSERKER, *, active_seconds=None):
    """Audit the closed Chaos journal independently of game-owned airborne sightings."""
    require(berserker == BERSERKER, "unverified cha_berserker resource")
    landing = rows(text, "CHAOS_LANDING:")
    ratio = rows(text, "CHAOS_D12_RATIO_TARGET:")
    require(level == 12 and len(landing) == 1 and landing[0].get("native_faction") == "0"
            and landing[0].get("host", "1") == "1" and landing[0].get("difficulty", "12") == "12"
            and ratio and all(re.fullmatch(r"\d+,\d+,\d+", row.get("known", "")) for row in ratio),
            "not a D12 Automaton landing")
    import population_journal
    segments = population_journal.audit(text.splitlines())["segments"]
    relevant = [s for s in segments if s["row_count"] or s["error_count"]]
    require(len(relevant) == 1, "missing or multiple mission journals")
    summary = relevant[0]
    require(summary["journal_complete"] and summary["error_count"] == 0 and len(summary["epochs"]) == 1
            and not summary["repeated_callback_ids"], f"incomplete, duplicate or mixed ledger {summary['errors']}")
    events = list(bot_ledger(text))
    # Live and replay paths supply measured combat time. Use the mission clock
    # conservatively when vetting an archived journal without an action log.
    if active_seconds is None:
        active_seconds = events[-1][1] / 1000
    require(math.isfinite(active_seconds) and active_seconds >= 0, "invalid combat duration")
    traces = rows(text, "CHAOS_TRACE_SUMMARY:")
    detailed = rows(text, "CHAOS_TRACE_BIRTH:")
    # via_transport counts all seats dispatched by that summary, including
    # empty returns. A later flight can end without another spawn summary.
    spawned, seats, reported = [0, 0, 0], 0, 0
    for line in text.splitlines():
        if "CHAOS_WAVE_DISPATCH:" in line:
            wave = fields(line)
            if wave.get("mode") == "transport":
                seats += int(wave["count"])
        elif "CHAOS_SPAWN_SUMMARY:" in line:
            window = fields(line)
            counts = [int(window[k]) for k in ("bots", "squids", "bugs")]
            reported = int(window["via_transport"])
            require(min(counts) >= 0 and int(window.get("window_spawns", sum(counts))) == sum(counts)
                    and reported == seats, "spawn window or transport seats disagree")
            for i, count in enumerate(counts):
                spawned[i] += count
    require(len(traces) == 1 and int(traces[0]["birth"]) == len(detailed)
            and int(traces[0]["suppressed_birth"]) >= 0
            and sum(summary["births"]) == len(detailed) + int(traces[0]["suppressed_birth"])
            and 0 < reported <= seats == summary["seats"]["dispatch"] and spawned == summary["births"],
            "spawn summaries and journal/trace births disagree")
    births = {eid: (faction, res) for tag, _, _, faction, eid, res, *_ in events if tag == "B"}
    require(len({int(r["entity"]) for r in detailed}) == len(detailed) and
            all(int(r["entity"]) in births and births[int(r["entity"])][1] == int(r["resource"], 16)
                and ("faction" not in r or r["faction"] == births[int(r["entity"])][0]) for r in detailed),
            "birth trace entity, resource or faction differs from ledger")
    evidence = carrier_evidence(text, closed=True, events=events)
    require(len(evidence["passengers"]) == summary["callbacks"]["near"],
            "located birth without a unique matching carrier and candidate")
    require(populated_waves(evidence, active_seconds), "missing distinct populated transport dispatches")
    return dict(evidence, births=summary["births"], missionEpoch=summary["epochs"][0])


# Prefer complete spoken phrases over shorter catalogue hits ("Ministry",
# "Bot"). Include the tokenized spellings of punctuated catalogue entries.
CATALOGUE = importlib.import_module("audit-localization-catalogue")
SPOKEN = (
    r"\b(?:factory\s*striders?|bile\s*titans?|cyborgs?|ministr(?:y|ies) of "
    r"(?:truth|defen[cs]e|science|prosperity|humanity|expansion|unity)|"
    r"super\s*(?:destroyers?|earths?|hell\s*dive)|hell\s*(?:divers?|pods?|bombs?)|s\s*e\s*a\s*fs?|"
    r"bot\s*outposts?|bug\s*breach(?:es)?|(?:eagle|pelican)\s*(?:1|one)s?|"
    r"(?:managed )?democracy|fires? of their forges?|charger behemoths?|spore chargers?|"
    r"dive dive again|(?:d s s|c 01|l a v|f r v|m o d|i c e)(?:es|s)?)\b"
)


@cache
def native_leaks() -> re.Pattern[str]:
    """Use the full catalogue, including native singular/plural pairs, on both surfaces."""
    tables, _ = CATALOGUE.native_tables(HF / "game/data")
    stock, _ = CATALOGUE.stock_pattern(tables[0x62E20C40739E2DEC])
    return re.compile(f"{SPOKEN}|{stock.pattern}", re.I)


DROID = ("flesh is inferior", "expendable", "immune to your tricks", "human weakness")


def speech_report(segments, start, end, active=None):
    """Join split captions only across short pauses, preserving each occurrence."""
    require(0 <= start < end, "empty combat transcript window")
    combat, chunks, last, prev, coverage = [], [], -1., -1., []
    for row in segments:
        a, b, line = row["start"], row["end"], words(row["text"])
        require(0 <= a < b and a >= prev and math.isfinite(b), "invalid transcript timestamps")
        if a-last > 1.5 or not chunks:
            chunks.append([])
        chunks[-1].extend((word, a) for word in line.split())
        if start <= a < end and len(line.split()) >= 2 and (
                active is None or any(a < finish and b > begin for begin, finish in active)):
            combat.append(line)
            coverage.append(a)
        last, prev = b, a
    vocabulary = native_leaks()
    hits = {phrase: [] for phrase in DROID}
    leaks = []
    for chunk in chunks:
        text = " ".join(word for word, _ in chunk)
        for pattern, stamps in [(vocabulary, leaks), *((re.compile(rf"\b{p}\b"), hits[p]) for p in DROID)]:
            for match in pattern.finditer(text):
                stamp = chunk[text.count(" ", 0, match.start())][1]
                if pattern is vocabulary:
                    stamps.append({"phrase": match[0], "at": stamp})
                elif start <= stamp < end:
                    stamps.append(stamp)
    histogram = Counter(combat)
    return {"lines": len(combat), "distinct": len(histogram), "histogram": dict(histogram.most_common()),
            "vanilla": leaks, "phrases": hits, "combatStarts": coverage}


def check_speech(report, mode):
    require(not report["vanilla"], f"{mode} vanilla speech {report['vanilla'][:4]}")
    require(report["distinct"] >= 6, "insufficient intelligible combat speech")
    if mode == "clones":
        require(report["distinct"] >= .35*report["lines"], "low CIS phrase diversity")
        for phrase, times in report["phrases"].items():
            require(all(b-a >= 60 for a, b in zip(times, times[1:]))
                    and (len(times) < 2 or len(times) <= .2*report["lines"]), f"CIS spam {phrase} {times}")


def speech_samples(path):
    """Decode locally. The QA PyAV build rejects faster-whisper's metadata_errors keyword."""
    with wave.open(str(path)) as wav:
        frames = audio_frames(wav)
        require(frames > 0, "empty recording")
        mono = np.empty((frames+2)//3, dtype=np.float32)
        # Symmetric low-pass before 3:1 decimation. Overlap adjacent chunks
        # so filtering never shifts a segment's time relative to the QPC marks.
        radius = 48
        taps = np.sinc(np.arange(-radius, radius+1) * (2*7300/HZ)) * np.hamming(2*radius+1)
        taps = (taps / taps.sum()).astype(np.float32)
        for start in range(0, frames, 20*HZ):
            end = min(start+20*HZ, frames)
            a, b = max(start-radius, 0), min(end+radius, frames)
            wav.setpos(a)
            raw = wav.readframes(b-a)
            require(len(raw) == 4*(b-a), "truncated recording")
            samples = np.frombuffer(raw, dtype="<i2").reshape(-1, 2).mean(axis=1, dtype=np.float32)/32768
            padded = np.pad(samples, (a-start+radius, end+radius-b))
            mono[start//3:(end+2)//3] = np.convolve(padded, taps, mode="valid")[::3]
        return mono


def transcribe(wav, factory=None):
    if factory is None:
        from faster_whisper import WhisperModel
        factory = WhisperModel
    samples = speech_samples(wav)
    for device, compute in (("cuda", "float16"), ("cpu", "int8")):
        try:
            model = factory("distil-large-v3", device=device, compute_type=compute,
                            cpu_threads=12, local_files_only=True)
            stream, _ = model.transcribe(samples, language="en", beam_size=5, vad_filter=True,
                                         vad_parameters={"min_silence_duration_ms": 450, "speech_pad_ms": 250})
            # CUDA can fail on first inference, after construction.
            return device, [{"start": float(s.start), "end": float(s.end), "text": s.text.strip()} for s in stream]
        except Exception as exc:
            if device == "cpu":
                raise
            print(f"CUDA unavailable ({type(exc).__name__}), retrying the full file on CPU int8", flush=True)


def audio_frames(wav):
    require((wav.getframerate(), wav.getnchannels(), wav.getsampwidth(), wav.getcomptype())
            == (HZ, 2, 2, "NONE"), "expected 48 kHz stereo WASAPI PCM16")
    return wav.getnframes()


def db(rms):
    return 20 * math.log10(max(1.e-9, float(rms)))


def sound_window(wav, first, last):
    require(0 <= first < last <= audio_frames(wav), "audio window outside recording")
    wav.setpos(first)
    pcm = np.frombuffer(wav.readframes(last-first), dtype="<i2").astype(np.float64).reshape(-1, 2) / 32768.
    require(len(pcm) == last-first and len(pcm) >= HZ//5, "too short/truncated audio")
    require((np.abs(pcm) > .999).mean() < .05, "clipped recording")
    pcm -= pcm.mean(axis=0)
    n = HZ//20
    chunks = pcm[:len(pcm)//n*n].reshape(-1, n, 2)
    levels = np.sqrt((chunks**2).mean(axis=(1, 2)))
    power = (np.abs(np.fft.rfft(chunks * np.hanning(n)[None, :, None], axis=1))**2).mean(axis=(0, 2))
    freqs = np.fft.rfftfreq(n, 1/HZ)
    return {"dbfs": db(np.sqrt((pcm**2).mean())), "medianDbfs": db(np.median(levels)),
            "active50ms": int((levels > 10**(-32/20)).sum()), "frames": len(pcm),
            "centroidHz": float(power @ freqs / max(1e-12, power.sum())),
            "audibleFraction": float(power[(freqs >= 40) & (freqs < 17500)].sum()/max(1e-12, power.sum()))}


def qpc_frame(meta, ns):
    return round((ns-meta["startNs"])*HZ/1e9)


def continuity(meta, first, last):
    require(0 <= first < last <= meta["frames"] and not meta["timestampErrors"], "invalid WASAPI clock/coverage")
    require(not any(a < last and b > first for a, b in meta["gaps"])
            and not any(first <= f < last for f in meta["discontinuities"]), "WASAPI gap/discontinuity")


def weapon_audio(wav, meta, mark):
    name = mark["weapon"]
    start, end = (qpc_frame(meta, mark[k]) for k in ("downNs", "upNs"))
    require(name in ("las98", "missile") and end-start >= (HZ if name == "las98" else HZ//5),
            "missing/short trigger hold")
    continuity(meta, start-HZ, end)
    quiet = sound_window(wav, start-HZ, start)
    shot = sound_window(wav, start, end)
    require(shot["dbfs"] > max(-32, quiet["dbfs"]+3) and shot["audibleFraction"] > .5,
            f"{name} energy/spectrum fails {shot['dbfs']:.1f} vs ambient {quiet['dbfs']:.1f} dBFS")
    require(shot["active50ms"] >= (max(12, (end-start)*10//HZ) if name == "las98" else 2),
            f"{name} transient only")
    return {"weapon": name, "seconds": [start/HZ, end/HZ], "ambient": quiet, "shot": shot}


def _recorder(pid, created, wav_path, stop, started):
    import process_loopback
    meta = {}

    def running():
        if meta.get("packets", 0) and not started.is_set():
            started.set()
        return not stop.is_set()

    try:
        with wave.open(str(wav_path), "wb") as wav:
            wav.setparams((2, 2, HZ, 0, "NONE", "not compressed"))
            process_loopback.stream_process(pid, GAME, 7200, wav, meta, running, buffer_ms=500, created=created)
        require(stop.is_set(), "unexpected WASAPI end")
        with wave.open(str(wav_path)) as wav:
            meta["frames"] = audio_frames(wav)
    finally:
        for field in ("anomalies", "deviceSteps"):
            meta[field] = list(meta.get(field, []))
        save(wav_path.with_suffix(".json"), meta)


@contextmanager
def record(pid, created, directory, *, status=None):
    """Separate COM process per game, continuously covering ship, drop and combat."""
    ctx = multiprocessing.get_context("spawn")
    stop, started = ctx.Event(), ctx.Event()
    path = directory / "system-audio.wav"
    worker = ctx.Process(target=_recorder, args=(pid, created, path, stop, started))
    worker.start()
    try:
        require(started.wait(18) and worker.is_alive(), "WASAPI startup failed")
        if status is not None:
            status["started"] = True
        yield worker
        require(worker.is_alive(), "WASAPI stopped during session")
    finally:
        stop.set()
        worker.join(25)
        if worker.is_alive():
            if status is not None:
                status["forced"] = True
            worker.terminate()
            worker.join(5)
        if status is not None:
            status.update(exitCode=worker.exitcode, complete=started.is_set() and worker.exitcode == 0)
        require(worker.exitcode == 0, "WASAPI capture failed")


def audit_audio(directory, mode, report):
    path = directory / "system-audio.wav"
    meta = read(path.with_suffix(".json"))
    require(meta["pid"] == report["pid"] and meta["created"] == report["created"]
            and Path(meta["image"]) == GAME and meta["packets"] > 0
            and meta["startNs"] < report["landedNs"] < report["finishedNs"] < meta["stopNs"], "wrong audio session")
    a, b = (qpc_frame(meta, report[k]) for k in ("landedNs", "finishedNs"))
    require(b-a >= HZ*MIN_COMBAT and combat_seconds(report["combat"]) >= MIN_COMBAT, "short recording")
    continuity(meta, a, b)
    with wave.open(str(path)) as wav:
        require(audio_frames(wav) == meta["frames"], "frame count mismatch")
        marks = report["weapons"]
        if mode == "empire":
            require({x["weapon"] for x in marks} == {"las98", "missile"}, "missing weapon recording")
        require(all(report["landedNs"] < x["downNs"] < x["upNs"] < report["finishedNs"] for x in marks),
                "off-mission weapon window")
        weapons = [weapon_audio(wav, meta, x) for x in marks]
    active = [(qpc_frame(meta, t["startNs"])/HZ, qpc_frame(meta, t["endNs"])/HZ) for t in report["combat"]]
    require(a/HZ <= active[0][0] < active[-1][1] <= b/HZ, "combat events outside recorded D12 mission")
    device, segments = transcribe(path)
    report = speech_report(segments, a/HZ, b/HZ, active)
    save(directory / "whisper.json", {"model": "distil-large-v3", "device": device, "segments": segments,
                                      "weapons": weapons, "speech": report, "source": sha(path)})
    check_speech(report, mode)
    starts = report["combatStarts"]
    require(starts[-1]-starts[0] >= MIN_COMBAT/2, "transcript clustered outside sustained combat")
    return {"device": device, "distinct": report["distinct"], "vanilla": len(report["vanilla"]), "weapons": weapons}


# A single PowerShell 5.1 WinRT/UIA worker avoids one process per OCR frame.
# Data, including paths and accessible names, travels as JSON, never as code.
AUTOMATION = r"""
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
if ($env:LOCALAPPDATA -and (!$env:TEMP -or $env:TEMP -like '*\Windows\Temp*')) {
    $env:TEMP = $env:TMP = Join-Path $env:LOCALAPPDATA 'Temp'
}
[Console]::InputEncoding = [Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes,System.Runtime.WindowsRuntime
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public class QaDpi {
 [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr value);
 [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
}
"@
[void][QaDpi]::SetThreadDpiAwarenessContext([IntPtr](-4))
[void][Windows.Storage.StorageFile,Windows.Storage,ContentType=WindowsRuntime]
[void][Windows.Storage.Streams.IRandomAccessStream,Windows.Storage.Streams,ContentType=WindowsRuntime]
[void][Windows.Graphics.Imaging.BitmapDecoder,Windows.Graphics.Imaging,ContentType=WindowsRuntime]
[void][Windows.Graphics.Imaging.SoftwareBitmap,Windows.Graphics.Imaging,ContentType=WindowsRuntime]
[void][Windows.Media.Ocr.OcrEngine,Windows.Foundation,ContentType=WindowsRuntime]
[void][Windows.Media.Ocr.OcrResult,Windows.Foundation,ContentType=WindowsRuntime]
$engine = [Windows.Media.Ocr.OcrEngine]::TryCreateFromUserProfileLanguages()
$asTask = [System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object {
    $_.Name -eq 'AsTask' -and $_.IsGenericMethod -and $_.GetParameters().Count -eq 1 -and
    $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation' + [char]96 + '1'
} | Select-Object -First 1
function Get-WinResult($op, [Type] $type) {
    $task = $asTask.MakeGenericMethod($type).Invoke($null, @($op))
    $task.GetAwaiter().GetResult()
}
function Get-ImageWords($path) {
    if (!$engine) { throw 'Windows OCR language unavailable' }
    $file = Get-WinResult ([Windows.Storage.StorageFile]::GetFileFromPathAsync($path)) ([Windows.Storage.StorageFile])
    $stream = Get-WinResult ($file.OpenAsync([Windows.Storage.FileAccessMode]::Read)) ([Windows.Storage.Streams.IRandomAccessStream])
    try {
        $decoder = Get-WinResult ([Windows.Graphics.Imaging.BitmapDecoder]::CreateAsync($stream)) ([Windows.Graphics.Imaging.BitmapDecoder])
        $bitmap = Get-WinResult ($decoder.GetSoftwareBitmapAsync()) ([Windows.Graphics.Imaging.SoftwareBitmap])
        try {
            $result = Get-WinResult ($engine.RecognizeAsync($bitmap)) ([Windows.Media.Ocr.OcrResult])
            foreach ($line in $result.Lines) {
                $boxes = @($line.Words | ForEach-Object {$_.BoundingRect})
                $wlist = @($line.Words | ForEach-Object {
                    @{text=$_.Text; x=$_.BoundingRect.X; y=$_.BoundingRect.Y;
                      r=($_.BoundingRect.X + $_.BoundingRect.Width); b=($_.BoundingRect.Y + $_.BoundingRect.Height)}
                })
                @{text=$line.Text; x=$boxes[0].X; y=$boxes[0].Y;
                  r=($boxes[-1].X + $boxes[-1].Width); b=($boxes[-1].Y + $boxes[-1].Height); words=$wlist}
            }
        } finally { $bitmap.Dispose() }
    } finally { $stream.Dispose() }
}
function Get-UiElements($req) {
    $handle = [IntPtr]([long]$req.hwnd)
    $root = [Windows.Automation.AutomationElement]::FromHandle($handle)
    if ($root.Current.ProcessId -ne $req.process -or [QaDpi]::GetForegroundWindow() -ne $handle) {
        throw 'wrong UIA window'
    }
    $targets = @()
    foreach ($elem in $root.FindAll([Windows.Automation.TreeScope]::Descendants, [Windows.Automation.Condition]::TrueCondition)) {
        $v = $elem.Current
        $rect = $v.BoundingRectangle
        if ($v.IsOffscreen -or $rect.IsEmpty -or $v.ProcessId -ne $req.process) { continue }
        if ($req.invoke) {
            if (($v.AutomationId -ceq $req.invoke -or $v.Name -ceq $req.invoke) -and $v.IsEnabled -and
                $v.ControlType -eq [Windows.Automation.ControlType]::Button) { $targets += $elem }
        } else {
            @{name=[string]$v.Name; id=[string]$v.AutomationId; status=[string]$v.ItemStatus;
              enabled=$v.IsEnabled; bounds=@($rect.Left,$rect.Top,$rect.Right,$rect.Bottom)}
        }
    }
    if ($req.invoke) {
        if ($targets.Count -ne 1 -or [QaDpi]::GetForegroundWindow() -ne $handle) { throw 'missing or ambiguous UI action' }
        $targets[0].GetCurrentPattern([Windows.Automation.InvokePattern]::Pattern).Invoke()
    }
}
while ($null -ne ($raw = [Console]::ReadLine())) {
    try {
        $req = ConvertFrom-Json -InputObject $raw
        $value = if ($req.path) { @(Get-ImageWords $req.path) } else { @(Get-UiElements $req) }
        $res = @{ok=$true; rows=@($value)}
    } catch { $res = @{ok=$false; error=$_.Exception.Message} }
    [Console]::WriteLine((ConvertTo-Json -Compress -Depth 5 -InputObject $res))
}
"""


def ps_command(script):
    import base64
    return ["powershell.exe", "-NoProfile", "-NonInteractive", "-EncodedCommand",
            base64.b64encode(script.encode("utf-16-le")).decode("ascii")]


class Automation:
    def __enter__(self):
        self.proc = subprocess.Popen(ps_command(AUTOMATION), stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     encoding="utf-8", creationflags=subprocess.CREATE_NO_WINDOW)
        return self

    def call(self, **args):
        self.proc.stdin.write(json.dumps(args) + "\n")
        self.proc.stdin.flush()
        deadline = threading.Timer(24, self.proc.kill)
        deadline.start()
        try:
            line = self.proc.stdout.readline()
            require(line, "Windows UIA/OCR worker stopped or timed out")
            reply = json.loads(line)
            require(reply["ok"], reply.get("error"))
            return reply["rows"]
        finally:
            deadline.cancel()

    def ocr(self, path):
        return "\n".join(r["text"] for r in self.call(path=str(path.resolve())))

    def __exit__(self, *args):
        self.proc.stdin.close()
        try:
            self.proc.wait(4)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait()
        self.proc.stdout.close()


def cli(*args, timeout=600):
    exe = HF / "app/cli/HellForge.Cli.exe"
    proc = subprocess.run([str(exe), *map(str, args)], cwd=HF, capture_output=True,
                          timeout=timeout, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    require(proc.returncode == 0, f"HellForge {args[0]} exited {proc.returncode}")
    return json.loads(proc.stdout)


def verify_game(directory, label):
    report = cli("verify-game", "--game", HF / "game", "--cache", directory / f"verify-{label}.json")
    require(str(report["buildId"]) == BUILD and report["files"] == 135
            and report["matches"] is True and report["problems"] == [], "verify-game failed")
    return {"build": BUILD, "matches": 135, "files": 135}


def baseline_check(result):
    require(result["passed"] is True and result["fullModsHash"] is True
            and not result["issues"] and not result["activeProcesses"], "isolated QA baseline mismatch")
    return {"matches": 1427, "files": 1427, "fullModsHash": True}


def inventory(manifest):
    files = manifest["modsInventory"]["files"]
    require(len(files) == len({f["path"].casefold() for f in files}) == 1427
            and all(re.fullmatch("[0-9a-fA-F]{64}", f["sha256"]) and type(f["size"]) is int and f["size"] >= 0
                    and all(part and part not in (".", "..") and Path(part).name == part
                            for part in f["path"].split("/")) for f in files), "wrong baseline inventory")
    counts = Counter(f["path"].split("/")[0] for f in files)
    require(all(counts[key] == size for key, size in BASELINE_PACKS.items()), "wrong baseline pack counts")
    return manifest["modsInventory"]


def snapshot_items(previous, baseline):
    tops = {row["path"].split("/")[0] for row in baseline["files"]}
    extras = {"mods/" + p for p in tops - BASELINE_PACKS.keys()}
    protected = (*previous, *sorted(extras), "game/data/settings.ini", "profiles", "userdata")
    return tuple(p for p in dict.fromkeys(protected)
                 if not any(p.startswith(parent + "/") for parent in protected))


def displacement(root, folder):
    require(folder in BASELINE_PACKS, "unknown pack in transaction")
    return {"source": str(HF / "mods" / folder), "backup_path": str(root / "displaced_packs" / folder)}


def journal(gate, identifier, baseline, original, *, recover=False):
    """Write only paths derived from this transaction, including on a retry after a lost journal."""
    require(re.fullmatch("v255-[a-f0-9]{32}", identifier) and sha(BASELINE) == original,
            "unrecognized transaction or changed baseline")
    root = gate.TX_ROOT / identifier
    require(root.resolve(strict=True) == root and (root / "snapshot").is_dir(), "missing transaction snapshot")
    path = root / "tx-state.json"
    try:
        state = read(path)
    except (FileNotFoundError, json.JSONDecodeError, UnicodeError):
        require(recover, "missing initial transaction state")
        state = {"txId": identifier, "manifestPath": str(BASELINE)}
    require(state["txId"] == identifier and state["manifestPath"] == str(BASELINE)
            and state.get("baselineSha256", original) == original and state.get("modsInventory", baseline) == baseline
            and not state.get("addedModsRelpaths") and not state.get("displacedModsRelpaths"),
            "foreign or inconsistent transaction state")
    saved = root / "displaced_packs"
    folders = set(state.get("displacedPackDirs", []))
    for intent in state.get("displacements", []):
        folder = Path(intent["source"]).name
        require(intent == displacement(root, folder), "foreign displacement intent")
        folders.add(folder)
    if saved.exists():
        require(saved.resolve(strict=True) == saved and saved.is_dir(), "linked backup root")
        for backup in saved.iterdir():
            require(backup.is_dir() and backup.resolve(strict=True) == backup, "unsafe pack backup")
            folders.add(backup.name)
    require(folders <= BASELINE_PACKS.keys() and (recover or not folders), "unexpected pack backups")
    for folder in folders:
        source = HF / "mods" / folder
        require(source.resolve() == source and ((saved / folder).is_dir() or source.is_dir()),
                f"missing original or unsafe live pack {folder}")
    state.update(modsInventory=baseline, baselineSha256=original, snapshotItems=list(gate.TX_SNAPSHOT_ITEMS),
                 addedModsRelpaths=[], displacedModsRelpaths=[], displacedPackDirs=sorted(folders),
                 displacements=[displacement(root, folder) for folder in sorted(folders)])
    save(path, state, durable=True)
    return path


def stage_pack(gate, identifier, export, folder, guard):
    """The shared gate records its rename afterwards. Journal intent first, then copy across volumes."""
    root = gate.TX_ROOT / identifier
    path = root / "tx-state.json"
    state = read(path)
    intent = displacement(root, folder)
    source, backup = Path(intent["source"]), Path(intent["backup_path"])
    require(state["txId"] == identifier and state["baselineSha256"] == sha(BASELINE)
            and inventory(state) == inventory(read(BASELINE)) and folder not in state["displacedPackDirs"]
            and source.is_dir() and source.resolve(strict=True) == source and not backup.exists()
            and backup.resolve() == backup, "invalid pack displacement")
    state["displacedPackDirs"].append(folder)
    state["displacements"].append(intent)
    save(path, state, durable=True)
    backup.parent.mkdir(exist_ok=True)
    guard()
    require(not gate.running_guarded_processes(), "process started before displacement")
    source.rename(backup)
    source.mkdir()
    count = size = 0
    for shard in sorted(export.iterdir()):
        guard()
        require(shard.is_file() and not shard.is_symlink(), "pack input changed during staging")
        dst = source / shard.name
        shutil.copy2(shard, dst)
        clear_readonly_tree(dst)
        count += 1
        size += shard.stat().st_size
    return {"packDir": folder, "sourceStageDir": str(export), "stagedFiles": count, "stagedBytes": size}


def clear_readonly_tree(target: Path) -> None:
    if not target.exists() or target.is_symlink():
        return
    items = [target, *(p for p in target.rglob("*") if not p.is_symlink())] if target.is_dir() else [target]
    for p in items:
        try:
            mode = p.stat().st_mode
            if not (mode & stat.S_IWRITE):
                os.chmod(p, mode | stat.S_IWRITE)
        except OSError:
            pass


def clear_rollback_readonly(gate, identifier: str, baseline: dict) -> None:
    if not isinstance(getattr(gate, "TX_ROOT", None), Path):
        return
    tx_dir = gate.TX_ROOT / identifier
    state_path = tx_dir / "tx-state.json"
    if not state_path.is_file():
        return
    state = read(state_path)
    mods_root = HF / "mods"
    baseline_paths = {row["path"].casefold() for row in (baseline.get("files") or ()) if isinstance(row, dict) and "path" in row}
    for harness_dir in ("zz-harness-agent", "zz-harness-loader", "zz-harness-controls"):
        clear_readonly_tree(mods_root / harness_dir)
    for rel in state.get("addedModsRelpaths") or ():
        clear_readonly_tree(mods_root / rel)
    for rel in state.get("displacedModsRelpaths") or ():
        p = mods_root / rel
        if p.is_file():
            clear_readonly_tree(p)
    for pack_dir_name in state.get("displacedPackDirs") or ():
        if (tx_dir / "displaced_packs" / pack_dir_name).is_dir():
            clear_readonly_tree(mods_root / pack_dir_name)
    if mods_root.is_dir():
        for p in mods_root.rglob("*"):
            if p.is_file() and not p.is_symlink() and p.relative_to(mods_root).as_posix().casefold() not in baseline_paths:
                clear_readonly_tree(p)
    snap_dir = tx_dir / "snapshot"
    for rel in getattr(gate, "TX_SNAPSHOT_ITEMS", ()) or ():
        if (snap_dir / rel).is_dir():
            clear_readonly_tree(HF / rel)


def restore(gate, directory, status, baseline, armed):
    """Always attempt both integrity checks, including on failed or interrupted cleanup."""
    identifier = status["txId"]
    errors = []
    result = None
    rolled_back = False
    status["restored"] = False
    for key in ("after", "verifyAfter"):
        status.pop(key, None)
    try:
        if armed:
            wait_for(lambda: None, lambda: not gate.running_guarded_processes(), 100, "process quiescence", 1.)
            journal(gate, identifier, baseline, status["baselineSha256"], recover=True)
            clear_rollback_readonly(gate, identifier, baseline)
            result = gate.rollback_transaction(identifier, full_verify=True)["verification"]
            rolled_back = True
    except Exception as exc:
        errors.append(f"rollback {type(exc).__name__}: {exc}")
    finally:
        try:
            if result is None:
                result = gate.verify_against_baseline(BASELINE, full_mods_hash=True)
            status["after"] = baseline_check(result)
            require(sha(BASELINE) == status["baselineSha256"], "baseline changed during run")
        except Exception as exc:
            errors.append(f"baseline verification {type(exc).__name__}: {exc}")
        finally:
            try:
                status["verifyAfter"] = verify_game(directory, "after")
            except Exception as exc:
                errors.append(f"verify-game {type(exc).__name__}: {exc}")
            status.update(finished=now(), errors=errors, restored=rolled_back and not errors and
                          "after" in status and "verifyAfter" in status)
            save(directory / "restore.json", status, durable=True)
    require(not errors, f"BLOCKED {identifier} {' / '.join(errors)}")


def restored_baseline(receipt, tx):
    return (receipt["txId"] == tx and receipt["restored"] is True
            and receipt["after"] == {"matches": 1427, "files": 1427, "fullModsHash": True}
            and receipt["verifyAfter"] == {"matches": 135, "files": 135, "build": BUILD})


def recover_transaction(gate, directory):
    require(gate.QA_HELLFORGE == HF and gate.assert_isolated_qa_root(HF) == HF, "wrong isolated QA target")
    status = read(directory / "restore.json")
    require(status.get("armed") is True and status["restored"] is False and status["baselineSha256"] == sha(BASELINE),
            "already restored or wrong baseline")
    baseline = inventory(read(BASELINE))
    previous = gate.TX_SNAPSHOT_ITEMS
    try:
        gate.TX_SNAPSHOT_ITEMS = snapshot_items(previous, baseline)
        restore(gate, directory, status, baseline, True)
    finally:
        gate.TX_SNAPSHOT_ITEMS = previous


@contextmanager
def transaction(gate, directory, guard, *, verify_preflight_abort=True):
    """Use the existing backup/restore code. Do both integrity checks even after an exception."""
    require(gate.QA_HELLFORGE == HF and gate.assert_isolated_qa_root(HF) == HF, "wrong isolated QA target")
    baseline = inventory(read(BASELINE))
    original = sha(BASELINE)
    identifier = "v255-" + uuid.uuid4().hex
    status = {"txId": identifier, "started": now(), "restored": False, "baselineSha256": original}
    attempted = armed = False
    previous = gate.TX_SNAPSHOT_ITEMS
    gate.TX_SNAPSHOT_ITEMS = snapshot_items(previous, baseline)
    try:
        guard()
        preflight = gate.verify_against_baseline(BASELINE, full_mods_hash=True)
        status["before"] = baseline_check(preflight)
        require(preflight["steam"]["ready"], "Steam must be signed in on the unlocked desktop")
        status["verifyBefore"] = verify_game(directory, "before")
        guard()
        # From here on even a failed snapshot requires both integrity checks.
        attempted = True
        gate.begin_transaction(identifier, BASELINE)
        armed = True
        status["armed"] = True
        journal(gate, identifier, baseline, original)
        save(directory / "restore.json", status, durable=True)
        yield identifier
    finally:
        try:
            if attempted or verify_preflight_abort:
                restore(gate, directory, status, baseline, armed)
        finally:
            gate.TX_SNAPSHOT_ITEMS = previous


COMPANIONS = {CAMERA, HUD, WRITER, "clonedivers.lego-compact-leaf-writer", "clonedivers.empire-lego-yoda",
              "clonedivers.empire-tie-switch", "clonedivers.starwars-localization"}
VOICE_FOLDER = "imperial-command-voice-local"


def voice_mod(mods):
    found = [m for m in mods if Path(m.get("folder") or "").name.casefold() == VOICE_FOLDER]
    require(len(found) == 1, "local voice overlay missing or ambiguous")
    return found[0]


def mod_state(data, mode, expected, *, voice):
    mods = data["mods"]
    by_id = {m["id"]: m for m in mods}
    require(not data["problems"] and len(by_id) == len(mods), "HellForge conflicts or duplicate IDs")
    on = {m["id"] for m in mods if m["enabled"] is True}
    for name, (ident, _) in PACK.items():
        require((ident in on) == (name == mode), f"wrong active {name} pack")
    for mid, version in expected.items():
        require(mid in by_id and (by_id[mid].get("version") or "") == version, f"wrong installed version {mid}")
        require((mid in on) == enabled(mid, mode), f"wrong {mode} switch {mid}")
    state = {"mode": mode, "camera": CAMERA in on, "writer": WRITER in on, "hud": HUD in on, "problems": 0}
    if voice:
        overlay = voice_mod(mods)
        require(overlay["enabled"] is (mode == "empire"), f"wrong {mode} voice switch")
        state["localVoice"] = overlay["enabled"]
    return state


def enabled(mid, mode):
    return not (mode == "regular" and mid in COMPANIONS or mode != "empire" and mid == WRITER)


def launcher_assembly(binary: bytes) -> bytes:
    """Extract only the application assembly from the .NET 8 Windows apphost."""
    from verify_published import MARKER, compare_assembly, unpack_name
    try:
        pe = struct.unpack_from("<I", binary, 60)[0]
        require(binary[:2] == b"MZ" and binary[pe:pe+6] == b"PE\0\0\x64\x86", "wrong launcher architecture")
        marker = binary.find(MARKER)
        require(marker >= 8, "missing .NET apphost marker")
        header = struct.unpack_from("<Q", binary, marker-8)[0]
        major, minor, count = struct.unpack_from("<iii", binary, header)
        require((major, minor) == (6, 0) and 10 < count <= 8192, "wrong launcher bundle")
        _, cursor = unpack_name(binary, header+12)
        cursor += 40
        for _ in range(count):
            pos, length, compressed, kind = struct.unpack_from("<qqqB", binary, cursor)
            name, cursor = unpack_name(binary, cursor+25)
            if name != "Clonedivers.dll":
                continue
            require(kind == 1 and 0 < length <= 128*1024**2 and 0 <= compressed <= length and
                    0 < pos < pos+(compressed or length) <= header, "invalid bundled launcher")
            data = binary[pos:pos+(compressed or length)]
            if compressed:
                data = zlib.decompressobj(-15).decompress(data, length+1)
            compare_assembly(binary, data, name)  # checks the complete directory, duplicates and stream EOF
            return data
    except (struct.error, ValueError, zlib.error) as error:
        raise Blocked("invalid .NET launcher bundle") from error
    raise Blocked("missing embedded Clonedivers.dll")


def embedded_catalogs(assembly: bytes) -> dict[str, str]:
    """Read named CLR resources as data using the pinned SDK. Never load or execute candidate code."""
    script = r"""
$ErrorActionPreference='Stop'
$ProgressPreference='SilentlyContinue'
trap { [Console]::Error.WriteLine($_.Exception.ToString()); exit 1 }
$dotnetCmd = Get-Command dotnet.exe -ErrorAction SilentlyContinue
$dotnetPath = if ($dotnetCmd) { $dotnetCmd.Source } else { 'C:\Users\goode\Clonedivers-QA\toolchains\dotnet8-sdk-8.0.428\sdk\dotnet.exe' }
$sdk = Split-Path -Parent $dotnetPath
$tools = Join-Path $sdk 'sdk\8.0.428\Sdks\Microsoft.NET.Sdk\tools\net472'
foreach ($name in 'System.Collections.Immutable','System.Reflection.Metadata') {
    [void][Reflection.Assembly]::LoadFrom((Join-Path $tools "$name.dll"))
}
$unsafe = [Reflection.Assembly]::LoadFrom((Join-Path $tools 'System.Runtime.CompilerServices.Unsafe.dll'))
[AppDomain]::CurrentDomain.add_AssemblyResolve({
    param($sender, $eventArgs)
    if ($eventArgs.Name.StartsWith('System.Runtime.CompilerServices.Unsafe,')) { return $unsafe }
})
$stream = [IO.MemoryStream]::new()
[Console]::OpenStandardInput().CopyTo($stream)
$stream.Position = 0
$pe = [System.Reflection.PortableExecutable.PEReader]::new($stream)
$meta = [System.Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($pe)
if ($meta.GetString($meta.GetAssemblyDefinition().Name) -cne 'Clonedivers') { throw 'Wrong assembly' }
$dir = $pe.PEHeaders.CorHeader.ResourcesDirectory
$data = $pe.GetSectionData($dir.RelativeVirtualAddress)
$sha = [Security.Cryptography.SHA256]::Create()
$result = @{}
foreach ($handle in $meta.ManifestResources) {
    $resource = $meta.GetManifestResource($handle)
    $name = $meta.GetString($resource.Name)
    if (!$name.EndsWith('.json')) { continue }
    if (!$resource.Implementation.IsNil -or $result.ContainsKey($name)) { throw 'Ambiguous resource' }
    $offset = [int]$resource.Offset
    $reader = $data.GetReader($offset, $dir.Size - $offset)
    $length = $reader.ReadInt32()
    $result[$name] = [BitConverter]::ToString($sha.ComputeHash($reader.ReadBytes($length))).Replace('-','').ToLowerInvariant()
}
ConvertTo-Json -InputObject $result -Compress
"""
    proc = subprocess.run(ps_command(script), input=assembly, capture_output=True, timeout=60,
                          creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    require(proc.returncode == 0, "cannot inspect launcher resources: " + proc.stderr.decode(errors="replace")[:500])
    return json.loads(proc.stdout)


def verify_launcher(exe: Path, catalog: Path) -> dict:
    from package_pins import RES, selected
    pinned = selected()
    require(pinned == {key: RESOURCES / name for key, name in CATALOGS.items()}, "wrong project catalog pins")
    require(catalog.read_bytes() == pinned["gameplay"].read_bytes(), "gameplay JSON differs from pinned r31")
    path = exe.resolve(strict=True)
    require(path.name.casefold() == "clonedivers.exe" and path.is_file(), "expected explicit Clonedivers.exe")
    binary = path.read_bytes()
    digests = embedded_catalogs(launcher_assembly(binary))
    for logical, key in RES.items():
        require(digests.get(logical) == sha(pinned[key]), f"launcher resource mismatch {pinned[key].name}")
    return {"path": str(path), "sha256": hashlib.sha256(binary).hexdigest(),
            "catalogs": {CATALOGS[k]: digests[name] for name, k in RES.items()}}


def staged_launcher(directory):
    """Confirm the same candidate and pins after the potentially long export copy."""
    receipt = read(directory / "prelaunch.json")
    launcher = receipt["launcher"]
    exe = Path(launcher["path"])
    require(sha(exe) == launcher["sha256"], "launcher replaced after verification")
    require(launcher["catalogs"] == {name: sha(RESOURCES / name) for name in CATALOGS.values()}
            and receipt["sha256"] == launcher["catalogs"][CATALOGS["gameplay"]],
            "catalog replaced after verification")
    return exe


def artifacts(catalog, roots):
    require(str(catalog["GameBuild"]) == BUILD and re.fullmatch(rf"build{BUILD}-r\d+[a-z0-9]*", catalog["Id"]),
            "wrong gameplay catalog")
    from scope_ledger import check_r34_pins
    try:
        check_r34_pins(catalog)
    except ValueError as error:
        raise Blocked(str(error)) from error
    versions, paths = {}, {}
    for row in catalog["Artifacts"]:
        mid = row["Id"]
        version = row["Version"] or ""
        digest = row["Sha256"].lower()
        leaf = Path(row["Url"]).name
        require(mid not in versions and re.fullmatch("[a-f0-9]{64}", digest) and leaf.lower().endswith(".zip"),
                "invalid or duplicate catalog entry")
        candidates = [root / name for root in roots for name in (leaf, digest + ".zip")]
        path = next((p for p in candidates if p.is_file() and p.stat().st_size == row["Bytes"]
                     and sha(p) == digest), None)
        require(path, f"missing size/SHA-verified local artifact {mid}")
        receipt = cli("mod-hash", "--mod", path)
        require(receipt["id"] == mid and receipt["hash"].lower() == row["ContentHash"].lower()
                and (not version or receipt.get("version") == version), f"mod-hash mismatch {mid}")
        versions[mid], paths[mid] = receipt.get("version") or "", path
    require(COMPANIONS | {CLEAN, SEAF, CHAOS, "clonedivers.doubled-stratagems"} <= versions.keys(),
            "Wave 2 catalog missing required mods")
    return versions, paths


def pack_proof(folder, name):
    """Resolve effective patch numbering from the pinned feed, including all GPU and stream companions."""
    verifier = importlib.import_module("verify-wwise-audibility")
    mode = "commandos" if name == "clones" else name
    manifest = RESOURCES / CATALOGS[mode]
    pack = read(manifest)["pack"]
    receipt = json.loads((folder / "clonedivers-export.json").read_bytes(),
                         object_pairs_hook=verifier.R.unique_receipt_fields)
    s = receipt["Selection"]
    require(type(receipt["Format"]) is int and receipt["Format"] == 1 and
            (s["Mode"], s["Texture"], s["GameBuild"], s["ManifestSha256"], s["Version"]) ==
            (mode, "full", BUILD, sha(manifest), pack["version"]) and str(pack["gameBuild"]) == BUILD and
            "pack." + read(folder / "manifest.json")["Guid"] == PACK[name][0], "wrong pack identity or selection")
    options = s["Options"]
    require(isinstance(options, dict) and all(type(v) is bool for v in options.values())
            and options.keys() == {o["id"] for o in pack["options"]} | {"commandos", "empire"}
            and all(options.get(key, False) == (key == mode) for key in ("commandos", "empire"))
            and all(not options.get("mixed-"+key) or options.get(key) for key in ("droids", "covenant")),
            "invalid pack options")
    expected = verifier.selection_entries(pack, "full", mode, {k for k, v in options.items() if v})
    want = {row["name"]: (row["size"], row["sha256"]) for row in expected}
    got = {row["Name"]: (row["Size"], row["Sha256"]) for row in s["Files"]}
    require(want and len(want) == len(expected) == len(got) == len(s["Files"]) and got == want
            and all(type(f["Size"]) is int for f in s["Files"]), "export differs from pinned patch selection")
    files = list(folder.iterdir())
    require({p.name for p in files} == want.keys() | {"clonedivers-export.json", "manifest.json"}
            and all(p.is_file() and not p.is_symlink() for p in files), "unexpected pack contents")
    for leaf, (size, digest) in want.items():
        path = folder / leaf
        require(path.stat().st_size == size and sha(path) == digest, f"wrong release bytes {leaf}")
    return {"mode": mode, "version": pack["version"], "manifest": sha(manifest), "texture": "full",
            "options": options, "selection": verifier.selection_digest(expected), "files": len(want)}


def preset_options(mods, guard):
    # HellForgeGameplayInstall.ConfigureGameplayAsync configures the data packs
    # independently of enabling the mod IDs.
    dogs = "pack.6f1d2c8e-5a47-4b93-9e0a-3c7b1f4d8a21"
    loader = "pack.612eaf70-d682-43c7-9efd-16dcc695f977"
    guard()
    cli("mod-pack", "--id", loader, "--all", "yes")
    current = {r["name"]: r["on"] for r in mods[dogs]["options"]}
    on = {"Smarter Guard Dogs and Sentries", "Guard Dogs", "Sentries", "Intelligence", "Safety"}
    off = {"Sentry Safety", "SEAF Safety", "Targeting Laser", "Targeting Marker"}
    off |= {"Laser Color", "Laser Brightness", "Marker Opacity", "Marker Size"} & current.keys()
    for key in sorted(on | off):
        guard()
        if current.get(key) is not (key in on):
            cli("mod-pack", "--id", dogs, "--option", key, "--on", "yes" if key in on else "no")


def ultrakill(host, mode):
    # Mirror HostMutatorConfig.BuildOptions, clearing Clone Wars and corpse overrides.
    host = dict(host, format=1, activeMode="commandos" if mode == "clones" else mode,
                heavySeaf="constant", chaosIntensity="ultrakill", theaterPreset="level12-ultrakill",
                targetActiveUnits=720, virtualTheaterBudget=1650, spawnRadiusMinM=55, spawnRadiusMaxM=365,
                seafWaveCeiling=54, mapRadiusPermille=920, updatedUtc=now())
    for key in ("corpseDelaySeconds", "corpseTurboReaper"):
        host.pop(key, None)
    return host


def valid_pack_export_location(export: Path, gate, directory: Path) -> bool:
    if export.drive.lower() == "d:" and export.drive != HF.drive:
        return True
    if not isinstance(export, Path) or "onedrive" in (part.casefold() for part in export.parts):
        return False
    if not (export != BASE and export.is_relative_to(BASE)):
        return False
    tx_root = getattr(gate, "TX_ROOT", None)
    forbidden = [p for p in (HF, STAGING, BASE / "qa", BASE / "wave3", directory, tx_root) if isinstance(p, Path)]
    return not any(export == p or export.is_relative_to(p) or p.is_relative_to(export) for p in forbidden)


def stage(gate, tx, guard, args, mode, directory):
    from qa_manifest import identity
    launcher = verify_launcher(args.launcher_exe, args.catalog)
    enemy = verify_berserker(HF / "game/data", args.berserker)
    catalog = read(args.catalog)
    code = identity(catalog)["match"]
    versions, paths = artifacts(catalog, args.zips)
    modes = MODES if mode == "regular" else (mode,)
    exports = {}
    for name in modes:
        guard()
        export = getattr(args, name + "_pack").resolve(strict=True)
        require(valid_pack_export_location(export, gate, directory) and export.is_dir()
                and all(p.is_file() and not p.is_symlink() for p in export.iterdir()),
                "need a flat materialized D: or isolated Clonedivers-QA staging export, separate from QA/wave3/OneDrive")
        exports[name] = (export, pack_proof(export, name))
    for name, (export, proof) in exports.items():
        receipt = stage_pack(gate, tx, export, PACK[name][1], guard)
        require(receipt["stagedFiles"] == len(list(export.iterdir())), "incomplete staged pack")
        receipt["pack"] = pack_proof(HF / "mods" / PACK[name][1], name)
        require(receipt["pack"] == proof, "selection changed during staging")
        save(directory / f"stage-{name}.json", receipt)

    # Only copy the private overlay to the disposable QA tree. Never put its
    # manifest, ID, contents or hashes in the release catalog or public receipt.
    use_voice = mode in ("regular", "empire")
    if use_voice:
        src = args.voice_dir.resolve(strict=True)
        dest = HF / "mods" / VOICE_FOLDER
        require(src.name.casefold() == VOICE_FOLDER and (src / "manifest.json").is_file()
                and not dest.exists(), "expected a separate local voice directory")
        require(not any(p.is_symlink() or p.is_junction() for p in src.rglob("*")), "linked voice input")
        shutil.copytree(src, dest)
    current = cli("mods")["mods"]
    installed = {m["id"]: m for m in current}
    for mid, path in paths.items():
        guard()
        prior = installed.get(mid)
        if prior:
            archive = Path(prior.get("archive") or "")
            if archive.is_file() and sha(archive) == sha(path):
                continue
        cli("mod-add", "--file", path)

    cfg_path = HF / "mods/hellforge-mods.json"
    cfg = read(cfg_path)
    current = cli("mods")["mods"]
    installed = {m["id"]: m for m in current}
    require(len(installed) == len(current) and set(catalog["Order"]) <= installed.keys(), "missing/duplicate mods")
    disabled = set(installed)
    switches = {mid: enabled(mid, mode) for mid in catalog["Order"]}
    switches.update({pid: name == mode for name, (pid, _) in PACK.items()})
    if use_voice:
        switches[voice_mod(current)["id"]] = mode == "empire"
    for mid, on in switches.items():
        (disabled.discard if on else disabled.add)(mid)
    cfg.update(disabled=sorted(disabled), order=list(dict.fromkeys([*catalog["Order"], *installed])),
               listPublic=False, share=False, strangers="off")
    save(cfg_path, cfg)
    preset_options(installed, guard)
    host_path = HF / "mods/clonedivers-host-options.json"
    host = ultrakill(read(host_path), mode)
    save(host_path, host)
    guard()
    if mode != "regular":
        from lab_input_bindings import keyboard_mouse_alternatives
        cfg_path = HF / f"userdata/profiles/{PROFILE}/cloud/input_settings.config"
        original = cfg_path.read_text(encoding="utf-8")
        if "Isolated QA keyboard alternatives" not in original:
            cfg_path.write_text(keyboard_mouse_alternatives(original), encoding="utf-8")
    cli("build-source-mods", "--install", HF)
    require(read(host_path) == host, "level12-ultrakill host preset changed")
    actual = cli("mods")
    for mod in actual["mods"]:
        if mod["id"] in versions and not versions[mod["id"]]:
            versions[mod["id"]] = mod.get("version") or ""
    state = mod_state(actual, mode, versions, voice=use_voice)
    require({m["id"] for m in actual["mods"] if m["enabled"]} == installed.keys() - disabled,
            "effective preset differs from requested switches")
    save(directory / "prelaunch.json", {"catalog": catalog["Id"], "match": code, "launcher": launcher, "host": host,
                                         "sha256": sha(args.catalog), "switches": state, "cha_berserker": enemy})
    return versions


def wmi(argv, cwd, env=None):
    """Start outside the invoking runner's job. Wait via a real process handle."""
    import psutil
    script = r"""
$ErrorActionPreference='Stop'
$job = ConvertFrom-Json -InputObject ([Console]::ReadLine())
$startup = ([wmiclass]'Win32_ProcessStartup').CreateInstance()
if ($job.hidden) { $startup.ShowWindow = 0 }
if ($env:LOCALAPPDATA -and (!$env:TEMP -or $env:TEMP -like '*\Windows\Temp*')) {
    $env:TEMP = $env:TMP = Join-Path $env:LOCALAPPDATA 'Temp'
}
$vars = @([Environment]::GetEnvironmentVariables().GetEnumerator() |
    Where-Object { $_.Key -notlike 'CLONEDIVERS_*' } |
    ForEach-Object { "$($_.Key)=$($_.Value)" })
if ($job.prefs) {
    $vars = $vars + @("CLONEDIVERS_FORGE_PREFS=$($job.prefs)", "CLONEDIVERS_FORGE_SKIP_UPDATE_CHECK=1")
}
$startup.EnvironmentVariables = $vars
$res = ([wmiclass]'Win32_Process').Create($job.command, $job.cwd, $startup)
if ($res.ReturnValue -ne 0) { throw "Win32_Process.Create returned $($res.ReturnValue)" }
[Console]::WriteLine($res.ProcessId)
"""
    spec = dict(command=subprocess.list2cmdline(list(map(str, argv))), cwd=str(cwd),
                prefs=str(env) if env else "", hidden=not env)
    started = time.time()
    raw = subprocess.run(ps_command(script), input=json.dumps(spec) + "\n", text=True, capture_output=True,
                         check=True, timeout=30, creationflags=subprocess.CREATE_NO_WINDOW)
    proc = psutil.Process(int(raw.stdout.strip()))
    require(Path(proc.exe()).resolve() == Path(argv[0]).resolve() and proc.create_time() >= started-1,
            "wrong WMI process")
    return proc


@contextmanager
def exclusive():
    import win32api
    import win32event
    name = r"Local\Clonedivers-Wave3-v255"
    mutex = win32event.CreateMutex(None, True, name)
    try:
        require(win32api.GetLastError() != 183, "another v2.6.0 qualification is running")
        yield
    finally:
        mutex.Close()


def require_desktop():
    import win32con
    import win32gui
    user = ctypes.WinDLL("user32", use_last_error=True)
    user.OpenInputDesktop.restype = ctypes.c_void_p
    handle = user.OpenInputDesktop(0, 0, win32con.DESKTOP_READOBJECTS)
    require(handle, "locked or unavailable interactive desktop")
    try:
        name = ctypes.create_unicode_buffer(256)
        size = ctypes.c_uint()
        require(user.GetUserObjectInformationW(ctypes.c_void_p(handle), 2, name, ctypes.sizeof(name), ctypes.byref(size))
                and name.value.lower() == "default" and win32gui.GetForegroundWindow(),
                "desktop is not the active unlocked desktop")
    finally:
        user.CloseDesktop(ctypes.c_void_p(handle))


def wait_for(guard, predicate, seconds, what, delay=.2):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        guard()
        value = predicate()
        if value:
            return value
        time.sleep(delay)
    raise Blocked(f"timeout waiting for {what}")


def gui_window(pid):
    import win32gui
    import win32process
    found = []

    def visit(hwnd, _):
        if win32gui.IsWindowVisible(hwnd) and win32process.GetWindowThreadProcessId(hwnd)[1] == pid:
            x, y, r, b = win32gui.GetWindowRect(hwnd)
            if r-x > 500 and b-y > 300:
                found.append(hwnd)

    win32gui.EnumWindows(visit, None)
    require(len(found) <= 1, "launcher has another visible dialog")
    return found[0] if found else None


def focus_window(pid, hwnd, *, retry=False):
    """Bring an owned QA window forward without sending any synthetic input."""
    import win32gui
    import win32process
    from ctypes import wintypes as w
    require(hwnd and win32process.GetWindowThreadProcessId(hwnd)[1] == pid, "refusing to focus unowned window")
    if not retry and win32gui.GetForegroundWindow() == hwnd and not win32gui.IsIconic(hwnd):
        return
    user = ctypes.WinDLL("user32", use_last_error=True)
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    cur_tid = kernel.GetCurrentThreadId()
    prev = win32gui.GetForegroundWindow()
    fg_tid = win32process.GetWindowThreadProcessId(prev)[0] if prev else 0
    win_tid = win32process.GetWindowThreadProcessId(hwnd)[0]
    attached = []
    try:
        for tid in dict.fromkeys((fg_tid, win_tid)):
            if tid and tid != cur_tid and user.AttachThreadInput(tid, cur_tid, True):
                attached.append(tid)
        if win32gui.IsIconic(hwnd):
            user.ShowWindow(w.HWND(hwnd), 9)
        if not win32gui.IsWindowVisible(hwnd):
            user.SetWindowPos(w.HWND(hwnd), w.HWND(0), 0, 0, 0, 0, 0x0043)
        user.SetWindowPos(w.HWND(hwnd), w.HWND(-1), 0, 0, 0, 0, 0x0003)
        user.SetWindowPos(w.HWND(hwnd), w.HWND(-2), 0, 0, 0, 0, 0x0003)
        user.BringWindowToTop(w.HWND(hwnd))
        user.SetForegroundWindow(w.HWND(hwnd))
    finally:
        for tid in attached:
            user.AttachThreadInput(tid, cur_tid, False)
    if not retry:  # The soak adapter polls foreground ownership and hit testing together.
        time.sleep(0.15)
        require(win32gui.IsWindowVisible(hwnd) and win32gui.GetForegroundWindow() == hwnd
                and not win32gui.IsIconic(hwnd),
                "owned QA window did not acquire initial foreground focus")


def window_frame(pid, hwnd):
    import win32gui
    import win32process
    require(win32process.GetWindowThreadProcessId(hwnd)[1] == pid and win32gui.GetForegroundWindow() == hwnd
            and not win32gui.IsIconic(hwnd), "launcher occluded or wrong foreground owner")
    bounds = win32gui.GetWindowRect(hwnd)
    x, y, r, b = bounds
    # Use the complete window via PrintWindow, including the nonclient frame.
    import win32ui
    from ctypes import wintypes
    raw = win32gui.GetWindowDC(hwnd)
    dc = win32ui.CreateDCFromHandle(raw)
    target = dc.CreateCompatibleDC()
    bitmap = win32ui.CreateBitmap()
    try:
        bitmap.CreateCompatibleBitmap(dc, r-x, b-y)
        old = target.SelectObject(bitmap)
        try:
            ok = ctypes.windll.user32.PrintWindow(wintypes.HWND(hwnd), wintypes.HDC(target.GetSafeHdc()), 2)
            image = Image.frombytes("RGB", (r-x, b-y), bitmap.GetBitmapBits(True), "raw", "BGRX")
        finally:
            target.SelectObject(old)
    finally:
        win32gui.DeleteObject(bitmap.GetHandle())
        target.DeleteDC()
        dc.DeleteDC()
        win32gui.ReleaseDC(hwnd, raw)
    if not ok or np.asarray(image.convert("L")).std() < 8:
        # GPU windows sometimes return a black bitmap even with flag 2.
        for yy in range(y+28, b-18, 60):
            for xx in range(x+18, r-18, 60):
                require(win32gui.GetAncestor(win32gui.WindowFromPoint((xx, yy)), 2) == hwnd, "occluded desktop crop")
        image = ImageGrab.grab(bbox=bounds, all_screens=True)
    require(win32gui.GetWindowRect(hwnd) == bounds and win32gui.GetForegroundWindow() == hwnd
            and image.size == (r-x, b-y) and np.asarray(image.convert("L")).std() >= 8, "unusable GUI frame")
    return image, (x, y)


def close_launcher(app, handle, hwnd):
    """Only the verified WMI child may receive a window close. A UI error cannot skip its exit wait."""
    try:
        try:
            if app.is_running():
                import win32con
                import win32gui
                import win32process
                hwnd = hwnd or gui_window(app.pid)
                require(hwnd and win32process.GetWindowThreadProcessId(hwnd)[1] == app.pid,
                        "unowned launcher window")
                win32gui.PostMessage(hwnd, win32con.WM_CLOSE, 0, 0)
            return exit_code(handle, 60) if handle else app.wait(timeout=60)
        except BaseException:
            # psutil's original Process object checks creation time before signalling a PID.
            try:
                if app.is_running():
                    app.terminate()
                app.wait(timeout=15)
            finally:
                if app.is_running():
                    app.kill()
                    app.wait(timeout=15)
                if handle:
                    exit_code(handle, 15)
            raise
    finally:
        if handle:
            handle.Close()


def gui_phase(guard, ui, directory, versions):
    prefs = directory / "hellforge.json"
    save(prefs, {"Format": 1, "InstallRoot": str(HF), "Mode": "regular", "DeltaSquad": True,
                 "Texture": "full", "AutoPerformanceTier": False, "MinimizeToTray": False,
                 "PlayWithoutAccountSync": True,
                 "DiscordRpcEnabled": False, "CacheLocations": {str(HF): str(directory / "cache")}})
    play_session = HF / "logs/play-session.json"
    if play_session.is_file():
        empty_run = "0" * 32
        save(play_session, {"runId": empty_run, "run": str(HF / "logs/sessions" / empty_run),
                            "startedUtc": now()})
    guard()
    exe = staged_launcher(directory)
    app = wmi([exe], exe.parent, prefs)
    handle = None
    results = []
    hwnd = None
    try:
        handle = process_handle(app.pid)
        hwnd = wait_for(guard, lambda: gui_window(app.pid), 90, "Clonedivers window")
        focus_window(app.pid, hwnd)

        def elements():
            guard()
            return ui.call(process=app.pid, hwnd=hwnd)

        def click(key):
            guard()
            require(key in {"Empire", "Clones", "Regular", "CustomizeOpenButton",
                            "CustomizeApplyButton", "Close customize drawer"}, "forbidden UI action")
            ui.call(process=app.pid, hwnd=hwnd, invoke=key)

        def control(key, names=None):
            return next((e for e in elements() if e["id"] == key and e["enabled"]
                         and (not names or words(e["name"]) in names)), None)

        def snap(label):
            guard()
            frame, pos = window_frame(app.pid, hwnd)
            path = directory / f"{label}.png"
            frame.save(path)
            return frame, pos, path

        for label, mode in (("initial", "regular"), ("empire_active", "empire"),
                            ("regular_active", "regular"), ("clones_active", "clones")):
            begin = time.perf_counter()
            if results:
                click(mode.title())
                wait_for(guard, lambda: any(e["name"].lower() == mode and e["status"] == "Selected"
                                            for e in elements()), 15, mode)
                # Card selection alone updates preferences. The hero action may launch HD2.
                click("CustomizeOpenButton")
                wait_for(guard, lambda: control("CustomizeApplyButton", {"apply now", "check apply", "done"}),
                         30, "local apply without download")
                click("CustomizeApplyButton")
            last_cta = []
            def ready_cta():
                elems = elements()
                ctas = [e["name"] for e in elems if e["id"] == "HeroPrimaryButton"]
                last_cta[:] = ctas
                target = {"play", "launch " + {"empire": "empiredivers", "clones": "clonedivers",
                                               "regular": "regular hellforge"}[mode]}
                return next((e for e in elems if e["id"] == "HeroPrimaryButton" and e["enabled"]
                             and words(e["name"]) in target), None)
            try:
                launch = wait_for(guard, ready_cta, 360, f"ready {mode}")
            except Blocked as err:
                raise Blocked(f"{err} (last HeroPrimaryButton={last_cta})") from err
            elapsed = time.perf_counter() - begin
            time.sleep(.35)
            elements_now = elements()
            image, (x, y), path = snap(label)
            box = tuple(round(v - (y if i % 2 else x)) for i, v in enumerate(launch["bounds"]))
            require(0 <= box[0] < box[2] <= image.width and 0 <= box[1] < box[3] <= image.height,
                    "button outside DPI-correct window")
            text = ui.ocr(path)
            require(len(words(text).split()) >= 5, "unreadable GUI frame")
            result = validate_gui(elements_now, mode, text, image.crop(box))
            require(result["code"].lower() == read(directory / "prelaunch.json")["match"].lower(),
                    "wrong squad match code for staged gameplay")
            result.update(seconds=round(elapsed, 3), png=path.name, sha256=sha(path),
                          switches=mod_state(cli("mods"), mode, versions, voice=True))
            if mode == "empire":
                click("CustomizeOpenButton")
                wait_for(guard, lambda: control("CustomizeApplyButton", {"done"}), 15, "Empire options")
                require(any(e["id"] in ("AutoTierToggle", "CustomizeAdvancedToggle") for e in elements()),
                        "missing Customize controls")
                _, _, drawer = snap("empire_customize")
                result["customize"] = {"png": drawer.name, "sha256": sha(drawer)}
                click("Close customize drawer")
                wait_for(guard, lambda: not control("CustomizeApplyButton"), 10, "closed drawer")
            results.append(result)
            save(directory / "switches.json", results)
        guard()
    finally:
        code = close_launcher(app, handle, hwnd)
        require(code == 0, f"launcher exit {code}")
    return {"exit": code, "screens": results}


# A filename, bright background or text label alone cannot establish geometry,
# identity or animation. Each required visual needs a reviewed original frame.
COMMON_SCENES = {
    "bridge": "Correct lit Fleet Command wall screen and clean deck markings",
    "officer": "Bridge officer in correct kit at war table, no bare head in armor, ship prefix visible",
    "briefing": "12 ULTRAKILL Automaton mission, matching universe and roster",
    "drop_prep": "Nine distinct stratagems, five above four, including the mode EXO walker and the Laser Cannon",
    "sky": "Mission sky, complete correctly textured hulls overhead",
    "wave_1": "First hostile D12 dropship unloading troops during combat",
    "wave_2": "Another distinct transport unloading during later D12 combat",
    "berserker": "Live Berserker in D12 combat, matching the recorded hostile entity",
    "aat_live": "Intact live enemy CIS AAT in the sights before the recorded strike",
    "aat": "Scorched CIS AAT chassis and visibly detached turret after destruction",
}
EMPIRE_SCENES = {
    "fleet": "Imperial Star Destroyer exterior with fleet, no crossing hulls, FPS visible",
    "tk_walkway": "Equipped TK reference on the bridge walkway, unobscured full body",
    "biker_scout_equipped": "Imperial Biker Scout visibly equipped in Armory, both body and helmet",
    "biker_scout_walkway": "Close Biker Scout confirmation on bridge after leaving Armory",
    "biker_scout_far_lod": "Same Biker Scout at the Galactic Civil War table at distance",
    "scout_permit": "Full Scout permit card with no replacement tags",
    "assault_permit": "Full Assault permit card with no replacement tags",
    "lambda_cruise": "Unfolded Lambda carrying first walker in cruise, no crane beams",
    "lambda_landing": "Same Lambda folds wings on landing",
    "laser": "Sustained emerald E-Web L beam reaching target",
    "chin": "Mounted Scout chin blasters firing at target",
    "missile": "Scout concussion missile pods firing during the marked trigger window",
    "dual": "Two intact, active AT-STs in one D12 combat frame",
    "atst_wreck": "Visibly collapsed grounded 3D AT-ST wreck",
    "dive": "Shot-down Lambda pitching steeply toward ground with wings deployed",
    "impact": "Same downed shuttle at ground impact, no neat landing",
}
CLONES_SCENES = {
    "hellpod": "Close-drop cutscene with crisp Venator and lit CIS Lucrehulk",
    "laat": "Republic LAAT in CAS pass with emerald bolts originating at chin guns",
    "atte_45_muzzle": "EXO-45 in third-person zoom. Mark the muzzle flash and outgoing bolt before impact.",
    "atte_45": "Later EXO-45 frame with mounted HUD, intact six legs and an impact at the reticle",
    "atte_49_muzzle": "EXO-49 in third-person zoom. Mark the muzzle flash and outgoing bolt before impact.",
    "atte_49": "Later EXO-49 frame with mounted HUD, intact six legs and an impact at the reticle",
}


def scenes(mode):
    specific = dict(CLONES_SCENES)
    if mode == "empire":
        specific = dict(EMPIRE_SCENES)
        for key, label in KITS.items():
            extra = ", centered head socket" if key == "kx" else ""
            specific[key] = f"Lit front three-quarter {label}, correct helmet and torso{extra}"
        specific["briefing"] = COMMON_SCENES["briefing"] + ", dark or acid biome"
    return COMMON_SCENES | specific


def regions(scene, mode):
    if scene.endswith("_muzzle"):
        return ["muzzle", "bolt"]
    if scene in KITS:
        return ["helmet", "torso"]
    if scene == "sky":
        names = ("isd",) if mode == "empire" else ("venator", "lucrehulk")
        return [k for name in names for k in (name, name+"_sky")]
    return {"bridge": ["monitor"], "officer": ["prefix"], "laser": ["beam"], "laat": ["bolt"],
            "tk_walkway": ["character"],
            "fleet": ["fps"], "hellpod": ["venator", "lucrehulk"], "biker_scout_walkway": ["character"],
            "biker_scout_far_lod": ["character"], "scout_permit": ["card"], "assault_permit": ["card"],
            "atte_45": ["reticle", "impact"], "atte_49": ["reticle", "impact"]}.get(scene, [])


def region_text(ui, directory, image, box):
    pixels = roi(image, box).astype(np.uint8)
    view = Image.fromarray(pixels)
    zoom = max(1, min(4, 3960 // max(view.size)))
    path = directory / f"ocr-{uuid.uuid4().hex}.png"
    view.resize((view.width*zoom, view.height*zoom)).save(path, compress_level=1)
    return ui.ocr(path)


def silhouette(image, helmet):
    # Normalize a tightly reviewed front three-quarter outline against the
    # local background. Unchanged TK captures cannot establish a Biker swap.
    part = Image.fromarray(roi(image, helmet).astype(np.uint8)).resize((64, 64)).convert("L")
    data = np.asarray(part, dtype=np.float32)
    threshold = np.median(np.concatenate([data[0], data[:, 0], data[:, -1]]))
    mask = np.abs(data-threshold) > 25
    require(.1 <= mask.mean() <= .95, "indistinct helmet silhouette")
    return mask


def confirm_biker(equipped, tk, close, far, timestamps, masks):
    require(equipped_piece(equipped, KITS["biker_scout"]),
            "Biker Scout was not equipped")
    require(all(a < b for a, b in zip(timestamps, timestamps[1:])), "Biker Scout sequence out of order")
    require(far[3]-far[1] < .85*(close[3]-close[1]), "far LOD subject is not substantially smaller")
    changed = float((masks["tk"] != masks["biker_scout"]).mean())
    require(tk and changed >= .12, "unchanged TK helmet silhouette")
    return changed


def equipped_piece(text, label):
    return (includes(text, label) and includes(text, "equipped")
            and not re.search(r"\b(?:not equipped|unequipped|currently wearing tk)\b", words(text)))


def kit_label(key, text):
    if key == "snowtrooper":
        if includes(text, "Imperial Hoth Recon Scout"):
            return "Imperial Hoth Recon Scout"
        if includes(text, "OT Snowtrooper"):
            return None
    return KITS[key] if includes(text, KITS[key]) else None


def outfit(kit, name):
    require(isinstance(kit, dict) and all(type(kit.get(k)) is int for k in ("armor", "helmet")),
            "missing inspect().outfit armor or helmet")
    pair = kit["armor"], kit["helmet"]
    require(pair == TK if name == "tk_walkway" else pair in BIKER, f"wrong equipped kit for {name}")
    return {"armor": pair[0], "helmet": pair[1]}


def compare_walkway(report):
    worn = report.get("worn", {})
    tk, biker, far = [outfit(worn.get(name), name) for name in
                      ("tk_walkway", "biker_scout_walkway", "biker_scout_far_lod")]
    require(biker == far, "Biker Scout identity changed at the table")
    return {"method": "inspect().outfit", "tk": tk, "biker": biker}


def converge_geometry(reticle, impact):
    def center(box):
        return ((box[0]+box[2])/2, (box[1]+box[3])/2)
    for region in (reticle, impact):
        require(0 < region[2]-region[0] <= .08 and 0 < region[3]-region[1] <= .12, "loose aim ROI")
    x, y = center(reticle)
    i, j = center(impact)
    error = math.hypot(x-i, (y-j)*9/16)
    require(.3 <= x <= .7 and .2 <= y <= .8 and error <= .025, "impact misses the camera reticle")
    return round(error, 5)


def gun_progression(first, last, muzzle, bolt, impact):
    """A bright projectile must move from the muzzle toward the reviewed reticle impact."""
    world_image(first)
    world_image(last)

    def center(box):
        return np.array([(box[0]+box[2])/2, (box[1]+box[3])*9/32])

    origin, mid, end = map(center, (muzzle, bolt, impact))
    path = end-origin
    length = float(np.linalg.norm(path))
    require(length >= .055 and disjoint(muzzle, bolt) and disjoint(bolt, impact)
            and disjoint(muzzle, impact), "muzzle, bolt and impact must be distinct")
    advance = float((mid-origin) @ path / length)
    require(.01 < advance < length-.01 and np.linalg.norm(mid-origin-advance*path/length) <= .045,
            "bolt does not travel toward impact")
    changes, shapes = {}, set()
    for key, box, on, off in (("muzzle", muzzle, first, last), ("bolt", bolt, first, last),
                              ("impact", impact, last, first)):
        lit, dark = roi(on, box), roi(off, box)
        background_texture(lit, key)
        background_texture(dark, key)
        hot = (lit.max(axis=2) >= 180) & (luma(lit)-luma(dark) >= 36)
        changes[key] = int(hot.sum())
        require(changes[key] >= 6, f"no transient {key} in distinct trigger frames")
        shapes.add(light_shape(hot))
    require(len(shapes) == 3, "repeated muzzle, bolt or impact stamp")
    return changes


def check_scene(name, mode, image, boxes, ocr):
    world_image(image)
    require(set(boxes) == set(regions(name, mode)), f"missing/extra boxes for {name}")
    pixels = {k: roi(image, box) for k, box in boxes.items()}
    if name in KITS:
        require(disjoint(boxes["torso"], boxes["helmet"]), "helmet and torso overlap")
        return armory_light(image, boxes["helmet"], boxes["torso"])
    if name == "sky":
        return sky_light(image, mode, {k: (box, boxes[k+"_sky"]) for k, box in boxes.items()
                                       if not k.endswith("_sky")})
    if name == "hellpod":
        require(disjoint(*boxes.values()) and all(np.median(luma(p)) > 18 for p in pixels.values()),
                "missing or black cutscene hull")
    if name == "bridge":
        monitor = ocr(boxes["monitor"])
        bridge_text(mode, monitor, ocr((0, 0, .43, .16)), pixels["monitor"])
        return {"monitor": monitor}
    if name == "briefing":
        difficulty(12, ocr((0, 0, 1, 1)))
    if name == "officer":
        box = boxes["prefix"]
        require(box[0] < .2 and box[1] < .12 and box[2] <= .55 and box[3] <= .25, "prefix outside top left")
        prefix = ocr(box)
        require(includes(prefix, "ISD" if mode == "empire" else "RSD"), "wrong officer ship prefix")
        return {"prefix": prefix}
    if name in ("tk_walkway", "biker_scout_walkway", "biker_scout_far_lod"):
        prefix = ocr((0, 0, .45, .16))
        require(includes(prefix, "ISD") and not includes(prefix, "SES"), "wrong bridge in armor proof")
        return {"prefix": prefix}
    if name == "fleet":
        match = re.search(r"\b(\d{1,3})\s*FPS\b", ocr(boxes["fps"]), re.I)
        require(match and int(match[1]) > 0, "missing FPS readout")
        return {"fps": int(match[1])}
    if name.endswith("_permit"):
        text = ocr(boxes["card"])
        permit_text(text, "AT-ST " + name.split("_")[0] + " Walker")
        permit_text(text + " " + ocr((0, 0, 1, 1)), "AT-ST " + name.split("_")[0] + " Walker")
        return {"card": text}
    if name in ("laser", "laat"):
        return {"emeraldPixels": emerald(image, next(iter(boxes.values())))}
    if name.startswith("atte_"):
        require(not re.search(r"dive into prone|(?:enter|board|mount) (?:the )?(?:walker|at te|exosuit)",
                              words(ocr((0, 0, 1, 1)))),
                "on-foot prompt in mounted capture")
        shapes = set()
        for key, box in boxes.items():
            lit = pixels[key].max(axis=2) >= 165
            require(box[2]-box[0] <= .10 and box[3]-box[1] <= .15 and lit.sum() >= 6,
                    f"loose or unlit {key} region")
            background_texture(pixels[key], key)
            shapes.add(light_shape(lit))
        require(len(shapes) == 2, "identical firing or reticle stamps")
        if name.endswith("_muzzle"):
            require(disjoint(boxes["muzzle"], boxes["bolt"]), "muzzle and bolt overlap")
            return {}
        return {"reticleError": converge_geometry(boxes["reticle"], boxes["impact"])}
    return {}


def review_form(report):
    mode = report["mode"]
    form = {"runId": report["runId"], "reviewer": "", "instructions":
            "Inspect original PNGs. Select a candidate by filename and SHA-256. Describe what is visible. "
            "Use normalized [left, top, right, bottom] boxes tightly inside each subject. "
            "Place a separate *_sky box beside each hull. For helmet outline comparison include the perimeter.",
            "scenes": {}}
    for key, task in scenes(mode).items():
        require(report["frames"].get(key), f"no candidate frames for {key}")
        form["scenes"][key] = {"task": task, "png": "", "sha256": "", "observed": "", "passed": None,
                               "boxes": {k: [] for k in regions(key, mode)}}
    return form


def make_review(directory, report):
    """Local, offline frame picker. A reviewer can also populate the template directly."""
    form = review_form(report)
    save(directory / "review-template.json", form)
    choices = {k: report["frames"][k] for k in form["scenes"]}
    payload = json.dumps([form, choices]).replace("<", r"\u003c")
    page = r"""<!doctype html><html lang="en"><meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; img-src 'self' file:; script-src 'unsafe-inline'; style-src 'unsafe-inline'">
<title>Wave 3 frame review</title><style>
body{color:#EDF3FA;background:#111820;font:16px/1.45 Segoe UI,sans-serif;margin:1.5em auto;max-width:1280px}
h1{font-size:23px}header,section{display:flex;align-items:center;gap:.65em;flex-wrap:wrap}
select,textarea,button,input{font:inherit;background:#233444;color:inherit;padding:.45em;border:1px solid #48617A}
button{cursor:pointer}button:disabled{opacity:.42}input[type=range]{flex:1}textarea{flex:1;min-width:300px}
canvas{width:100%;height:auto;cursor:crosshair;touch-action:none;background:black}small{color:#AFC7DC}
</style><header><h1>Wave 3 · Frame review</h1><select id="topic"></select>
<input id="author" placeholder="Reviewer"><span id="status"></span></header>
<p id="task"></p><canvas id="stage" width="1280" height="720"></canvas>
<section><button id="prev">Previous</button><input type="range" id="slider" min="0" value="0">
<button id="next">Next</button><small id="file"></small></section>
<p>Choose the matching frame. Drag a box for each requested region. Keep sky samples beside the hull.
Use tight helmet and torso boxes. For impacts and reticles, mark the visible centers.</p>
<section><select id="part"></select><textarea id="notes" placeholder="Describe what the frame shows"></textarea>
<select id="decision"><option value="">Choose a verdict</option><option value="pass">Meets every criterion</option>
<option value="fail">Failed or unclear</option></select>
<button id="accept">Record observation</button><button id="write">Save review.json</button></section>
<small>Review the originals locally. Save review.json beside this page, then run the offline review check.</small>
<script>
const [form,choices]=PAYLOAD;
const el=id=>document.getElementById(id), topic=el('topic'), slider=el('slider'), notes=el('notes'),
  part=el('part'), decision=el('decision'), canvas=el('stage'), ctx=canvas.getContext('2d'), image=new Image();
const keys=Object.keys(form.scenes);
let current, row, boxes={}, drag;
function status(){
  const count=keys.filter(k=>form.scenes[k].png).length;
  const failed=keys.filter(k=>form.scenes[k].passed===false).length;
  el('status').textContent=count+' / '+keys.length+' · '+failed+' failed';
  el('write').disabled=(!failed && count!==keys.length) || !el('author').value.trim();
  el('accept').disabled=!image.complete || !image.naturalWidth || !notes.value.trim() || !decision.value ||
      (decision.value==='pass' && Object.values(boxes).some(v=>v.length!==4));
}
function paint(){
  if (!image.complete || !image.naturalWidth) return;
  ctx.drawImage(image,0,0,1280,720);
  for(const [label,b] of Object.entries(boxes)){
    if(b.length!==4)continue;
    const [x,y,r,d]=b;
    ctx.strokeStyle=label===part.value?'#FFCB56':'#56E3F2';ctx.lineWidth=2;
    ctx.strokeRect(x*1280,y*720,(r-x)*1280,(d-y)*720);
  }
  status();
}
function selectFrame(i){
  const list=choices[topic.value];
  slider.value=Math.max(0,Math.min(list.length-1,i));
  row=list[+slider.value];
  drag=null;notes.value=current.png===row.png?current.observed:'';
  decision.value=current.png===row.png?(current.passed?'pass':'fail'):'';
  boxes=Object.fromEntries(Object.keys(current.boxes).map(k=>[k,current.png===row.png?current.boxes[k]:[]]));
  el('file').textContent=row.png+' · '+(+slider.value+1)+' / '+list.length+
    (row.strike?' · AAT '+row.entity+' strike '+row.strike:row.ship?' · carrier '+row.ship:'');
  ctx.clearRect(0,0,1280,720);image.src='frames/'+encodeURIComponent(row.png);status();
}
function selectTopic(){
  current=form.scenes[topic.value];el('task').textContent=current.task;
  part.replaceChildren(...Object.keys(current.boxes).map(k=>new Option(k,k)));part.hidden=!part.options.length;
  const list=choices[topic.value];slider.max=list.length-1;selectFrame(list.findIndex(r=>r.png===current.png));
}
function point(e){
  const b=canvas.getBoundingClientRect(), clip=v=>Math.min(1,Math.max(0,v));
  return [clip((e.clientX-b.left)/b.width),clip((e.clientY-b.top)/b.height)];
}
canvas.onpointerdown=e=>{if(part.value){drag=point(e);canvas.setPointerCapture(e.pointerId)}};
canvas.onpointermove=e=>{
  if(!drag)return;
  const [x,y]=point(e),[a,b]=drag;
  boxes[part.value]=[Math.min(a,x),Math.min(b,y),Math.max(a,x),Math.max(b,y)];paint();
};
canvas.onpointerup=e=>{canvas.onpointermove(e);drag=null;status()};
topic.onchange=selectTopic;image.onload=paint;part.onchange=paint;
notes.oninput=el('author').oninput=decision.onchange=status;
slider.oninput=()=>selectFrame(+slider.value);
el('next').onclick=()=>selectFrame(+slider.value+1);
el('prev').onclick=()=>selectFrame(+slider.value-1);
el('accept').onclick=()=>{
  Object.assign(current,{png:row.png,sha256:row.sha256,observed:notes.value.trim(),passed:decision.value==='pass',boxes});
  topic.options[topic.selectedIndex].textContent=(current.passed?'✓ ':'✗ ')+topic.value;
  const next=keys.find(k=>!form.scenes[k].png);
  if(next){topic.value=next;selectTopic()} status();
};
el('write').onclick=()=>{
  form.reviewer=el('author').value.trim();
  const link=document.createElement('a');
  link.href=URL.createObjectURL(new Blob([JSON.stringify(form,null,2)],{type:'application/json'}));
  link.download='review.json';link.click();
};
keys.forEach(k=>topic.add(new Option(k,k)));selectTopic();
</script></html>"""
    (directory / "review.html").write_text(page.replace("PAYLOAD", payload), encoding="utf-8")


def reviewed_frame(directory, report, scene, proof):
    require(proof.get("passed") is True, f"failed or unreviewed scene {scene}")
    require(isinstance(proof["observed"], str) and proof["observed"].strip()
            and proof["observed"] != scenes(report["mode"])[scene], f"missing observation {scene}")
    choices = [row for row in report["frames"][scene] if row["png"] == proof["png"]
               and row["sha256"] == proof["sha256"]]
    require(len(choices) == 1 and choices[0].get("world") is True, f"unbound or missing world in {scene} frame")
    path = directory / "frames" / proof["png"]
    require(path.resolve().parent == directory.resolve() / "frames" and sha(path) == proof["sha256"],
            f"changed {scene} frame")
    return path, choices[0]["ns"]


def review_visuals(directory, report, ui):
    mode = report["mode"]
    review = read(directory / "review.json")
    require(review["runId"] == report["runId"] and review["reviewer"].strip()
            and set(review["scenes"]) == set(scenes(mode)), "incomplete/foreign review")
    measured, stamps, masks, seen, selected = {}, {}, {}, set(), {}
    for name, proof in review["scenes"].items():
        path, stamp = reviewed_frame(directory, report, name, proof)
        require(proof["sha256"] not in seen, f"reused screenshot {name}")
        seen.add(proof["sha256"])
        selected[name] = next(f for f in report["frames"][name] if f["png"] == proof["png"])
        stamps[name] = stamp
        with Image.open(path) as image:
            boxes = proof["boxes"]
            measured[name] = check_scene(name, mode, image, boxes,
                                         lambda box: region_text(ui, directory, image, box))
            if name in ("tk", "biker_scout"):
                masks[name] = silhouette(image, boxes["helmet"])
            if "character" in boxes:
                masks[name] = silhouette(image, boxes["character"])
            if name == "laser":
                extra = [f for f in report["frames"]["laser"] if abs(f["ns"]-stamp) > 350_000_000]
                require(extra, "no sustained beam sequence")
                # Reject a single flash or a green HUD element unrelated to the aimed shot.
                evidence = 0
                for frame in extra:
                    source = path.parent / frame["png"]
                    require(frame.get("world") is True and sha(source) == frame["sha256"], "changed second beam frame")
                    with Image.open(source) as other:
                        try:
                            world_image(other)
                            emerald(other, boxes["beam"])
                            evidence += 1
                        except Blocked:
                            continue
                require(evidence, "emerald beam present in only one instant")
    require(distinct_waves(selected["wave_1"], selected["wave_2"]), "same transport wave twice")
    require(stamps["aat_live"] < stamps["aat"]
            and selected["aat_live"]["strike"] == selected["aat"]["strike"], "mismatched AAT before and after")
    if mode == "empire":
        v = review["scenes"]
        require(stamps["lambda_cruise"] < stamps["lambda_landing"] < stamps["dual"] < stamps["atst_wreck"]
                and 0 < stamps["impact"]-stamps["dive"] < 7e9, "impossible flight or wreck order")
        order = ["tk", "tk_walkway", "biker_scout", "biker_scout_equipped",
                 "biker_scout_walkway", "biker_scout_far_lod"]
        measured["bikerChange"] = confirm_biker(report["equipped"], report["kits"]["tk"],
                                               v[order[-2]]["boxes"]["character"], v[order[-1]]["boxes"]["character"],
                                               [stamps[x] for x in order], masks)
        measured["walkway"] = compare_walkway(report)
    else:
        for name in ("atte_45", "atte_49"):
            early = name+"_muzzle"
            require(selected[early]["endNs"] < selected[name]["startNs"], "reversed muzzle and impact frames")
            boxes = review["scenes"][early]["boxes"]
            with (Image.open(directory/"frames"/selected[early]["png"]) as first,
                  Image.open(directory/"frames"/selected[name]["png"]) as last):
                measured[early] = gun_progression(first, last, boxes["muzzle"], boxes["bolt"],
                                                   review["scenes"][name]["boxes"]["impact"])
    return {"runId": report["runId"], "review": sha(directory / "review.json"), "measurements": measured}


# Mission navigation uses the existing private harness. Every player event goes
# through ordinary_windows (foreground PID, creation time and IdleGuard receipts).
def active_view(view):
    hp = view.get("health") or {}
    return (view.get("ready") is True and view.get("state") == 4 and view.get("life") == 3
            and bool(view.get("avatar")) and 0 < hp.get("current", 0) <= hp.get("maximum", 0))


def live_targets(view):
    result = []
    for row in view.get("targets") or []:
        hp = row.get("health") or {}
        if (0 < hp.get("current", 0) <= hp.get("maximum", 0) < 2**31 and hp.get("life") in (0, 1)
                and 0 < row.get("distance", math.inf) < 100 and len(row.get("position", [])) == 3
                and all(math.isfinite(x) for x in row["position"])):
            result.append(row)
    return sorted(result, key=lambda r: r["distance"])


def identified_targets(targets, nearby):
    """Some probe revisions omit tactical IDs. Require an unambiguous local match."""
    candidates = None
    for row in targets:
        identity = row.get("entity")
        if identity is None:
            if candidates is None:
                candidates = nearby()
            matches = [n for n in candidates if (not row.get("resource") or n["resource"] == row["resource"])
                       and math.dist(row["position"], n["position"]) <= 1.5]
            if len(matches) != 1:
                continue
            identity = matches[0]["entity"]
            row = dict(row, entity=identity, resource=matches[0]["resource"])
        if type(identity) is int and 0 < identity < 0xffffffff:
            yield row


def entity_id(value):
    return type(value) is int and 0 < value < 0xffffffff


def airborne(ship, player):
    return world_position(ship) and world_position(player) and ship[2] > player[2]+3


def living_enemy(row, frame):
    """nearby supplies resource and position, tactical supplies live hostile health."""
    hp = row.get("health") or {}
    resource = row.get("resource", "")
    return (entity_id(row.get("entity")) and row["entity"] != frame["avatar"]
            and isinstance(resource, str) and re.fullmatch("[0-9a-f]{16}", resource) and int(resource, 16) != 0
            and resource not in CARRIER_SHIPS and resource not in EXOS and resource not in SHUTTLES
            and world_position(row.get("position")) and math.dist(row["position"], frame["playerPosition"]) < 80
            and hp.get("life") in (0, 1) and 0 < hp.get("current", 0) <= hp.get("maximum", 0) < 2**31
            and 0 < row.get("firstSeenNs", 0) <= frame["observedNs"])


def unloading(frame, evidence):
    """Credit only the same flight's located passenger or a newly observed ground hostile."""
    ship, hull, point = frame.get("ship"), frame.get("shipResource"), frame.get("shipPosition")
    arrival = frame.get("arrivalNs", 0)
    if (not entity_id(ship) or ship == frame["avatar"] or hull not in CARRIER_SHIPS
            or not airborne(point, frame["playerPosition"]) or math.dist(point, frame["playerPosition"]) >= 80
            or not 0 < arrival <= frame["observedNs"] <= arrival + 30_000_000_000):
        return []
    flight = next((f for f in evidence["flights"] if f["ship"] == ship), None)
    if flight:
        if any(frame.get(k) != v for k, v in flight.items()):
            return []
    elif hull not in BOT_SHIPS or any(k in frame for k in ("dispatch", "zone", "missionEpoch")):
        return []
    result = []
    for row in frame.get("located", []):
        if not living_enemy(row, frame) or row["entity"] == ship:
            continue
        position = row["position"]
        if position[2] > frame["playerPosition"][2]+3 or math.dist(point[:2], position[:2]) > 45:
            continue
        assigned = [p for p in evidence["passengers"] if p["entity"] == row["entity"]]
        if assigned:
            if any(p["ship"] == ship and p["resource"] == row["resource"] for p in assigned):
                result.append(row)
        elif (row["firstSeenNs"] > arrival and row["entity"] not in evidence["otherSources"]
              and row["resource"] not in evidence.get("nonBotResources", ())):
            result.append(row)
    return result


def distinct_waves(first, second):
    return (first["ship"] != second["ship"] and second["ns"] - first["ns"] >= 30_000_000_000
            and second["arrivalNs"] - first["arrivalNs"] >= 30_000_000_000
            and {r["entity"] for r in first["located"]}.isdisjoint(r["entity"] for r in second["located"])
            and ("dispatch" not in first or "dispatch" not in second or first["dispatch"] < second["dispatch"]))


def fresh_text(prior, current):
    require(current.startswith(prior), "session log truncated/replaced")
    return current[len(prior):]


def switches_off(psutil):
    return not any(p.name().casefold() in {"helldivers2.exe", "hellforge.session.exe", "clonedivers.exe",
                                           "hellforge.exe"} for p in psutil.process_iter())


def visible_slots(empty, full):
    """Check the physical squares even when the profile echoes only four IDs."""
    require(empty.size == full.size == (1280, 720), "unrecognized Drop Prep resolution")
    icons, changes = [], []
    for x, y in DROP_SLOTS:
        box = (x-19, y-19, x+19, y+19)
        before, after = (np.asarray(image.crop(box).convert("L"), dtype=float) for image in (empty, full))
        change = float((np.abs(before-after) > 35).mean())
        require(change > .06 and after.std() > 14, f"empty or unchanged stratagem slot at {x},{y}")
        require(all(np.abs(after-old).mean() > 4 for old in icons), "duplicate stratagem icon")
        icons.append(after)
        changes.append(change)
    return changes


def briefing_slots(values):
    valid_head = (len(values) >= 3 and values[:3] == [27, 10, 63]) or (
        len(values) >= 2 and values[0] in (27, 10) and values[1] == 63)
    require(isinstance(values, list) and len(values) in (4, 8, 9)
            and all(type(v) is int and 0 < v < 2**32 for v in values)
            and len(set(values)) == len(values) and valid_head,
            "expected EXO-45/EXO-49, LAS-98 and unique loadout IDs")
    return values


def doubled_loadout(text, slots):
    require("Drop Prep 5+4" in text, "missing Doubled Stratagems 5+4 Drop Prep bind")
    matches = list(re.finditer(
        r"mission build before=(\d+)\b.*?live_diff=(\d+)\s+first=(\d+)\s+types=\[([0-9,]+)\]", text))
    require(matches, "missing Doubled Stratagems mission build")
    last = matches[-1]
    before, diff, first = int(last[1]), int(last[2]), int(last[3])
    require(before == len(DROP_SLOTS) and diff in (11, 12), "missing 9-pick D12 Doubled Stratagems mission build")
    types = [int(x) for x in last[4].split(",")]
    require(0 <= first and first + before <= len(types), "invalid Doubled Stratagems pick slice")
    picked = types[first:first + before]
    valid_head = picked[:3] == [27, 10, 63] or (picked[0] in (27, 10) and picked[1] == 63)
    require(len(set(picked)) == len(DROP_SLOTS) and valid_head,
            "duplicate or wrong first three Doubled Stratagems picks")
    stock = [t for t in picked if t <= 149]
    custom = [t for t in picked if t >= 150]
    if len(slots) == len(DROP_SLOTS) - 1:
        require(len(custom) == 1 and stock == slots, "8-ID inspect readback disagrees with 9-pick mission build")
    elif len(slots) == len(DROP_SLOTS):
        require(picked == slots, "9-ID inspect readback disagrees with 9-pick mission build")
    else:
        require(len(slots) == 4 and picked[:4] == slots, "4-ID inspect readback disagrees with 9-pick mission build")
    return picked


def replay_slots(directory, report, actions, doubled_text=None):
    """Check the packed IDs and the original two rows, including a four-ID or 149-capped echo."""
    require(briefing_slots(report["slots"]) == actions["slots"]
            and len(report["slots"]) in (4, len(DROP_SLOTS) - 1, len(DROP_SLOTS)),
            "changed or incomplete Drop Prep IDs")
    if doubled_text is not None:
        doubled_loadout(doubled_text, report["slots"])
    paths = []
    for label in ("drop_empty", "drop_prep"):
        frames = report["frames"].get(label, [])
        require(len(frames) == 1, f"missing or repeated {label} capture")
        row = frames[0]
        path = directory / "frames" / row["png"]
        require(path.resolve().parent == directory.resolve() / "frames" and sha(path) == row["sha256"],
                f"changed {label} frame")
        paths.append(path)
    with Image.open(paths[0]) as before, Image.open(paths[1]) as after:
        require(visible_slots(before, after) == report["iconChanges"] == actions["iconChanges"],
                "changed Drop Prep icons")


def validate_route(action):
    require(isinstance(action, dict) and action and set(action) <= {"keys", "dx", "dy", "mouse", "seconds", "click"},
            "unsupported route action")
    if "click" in action:
        require(set(action) == {"click"} and len(action["click"]) == 2
                and all(type(i) is int and 0 < i < bound for i, bound in zip(action["click"], (1280, 720))),
                "invalid QA client click")
    else:
        keys = action.get("keys", [])
        require(isinstance(keys, (list, tuple)) and len(set(keys)) == len(keys)
                and any(action.get(k) for k in ("keys", "mouse", "dx", "dy"))
                and not {"SHIFT", "TAB"} <= set(keys)
                and set(keys) <= {"W", "A", "S", "D", "SHIFT", "E", "Q", "C", "Z", "TAB", "ESC", "V", "R",
                                  "UP", "DOWN", "LEFT", "RIGHT", "SPACE", "ENTER", "1", "2", "3"}
                and action.get("mouse") in (None, "left", "right")
                and all(type(action.get(k, 0)) is int and abs(action.get(k, 0)) <= 1800 for k in ("dx", "dy"))
                and type(action.get("seconds", .1)) in (int, float)
                and .03 <= action.get("seconds", .1) <= 2, "unbounded or non-game action")


SHUTTLES = {"3ec790806d0b0540", "a56f9f7e8cd25d04"}
DIALS = {"scout": "ASDWASS", "assault": "ASDWASW", "las98": "SASWA", "seaf": "ADADWS",
         "orbital": "DDW", "air": "WDSD", "bomb500": "WDSSS"}
FULL = (0, 0, 1, 1)


class Game:
    soaking = False
    soak_deadline = None

    def __init__(self, manifest, paths, directory, mode, guard, ui, recorder, options):
        from hd2h import controls
        from ordinary_windows import foreground_input
        self.manifest, self.paths, self.dir, self.mode = manifest, paths, directory, mode
        self.pid, self.session = manifest["pid"], Path(manifest["hellforge_run"])
        self.guard, self.ui, self.recorder = guard, ui, recorder
        self.opts, self.route = options, read(options.route).get(mode, {}) if options.route else {}
        self.soaking = getattr(options, "phase", None) in SOAK_PHASES
        recovery = {}
        if self.soaking:
            def bounded_guard():
                guard()
                self.check_budget()
                return True
            bounded_guard.receipts = guard.receipts
            bounded_guard.interrupted = getattr(guard, "interrupted", None)
            self.guard = bounded_guard
            recovery = dict(restore_focus=lambda pid, hwnd: focus_window(pid, hwnd, retry=True),
                            focus_timeout=getattr(options, "soak_focus_seconds", SOAK_FOCUS_SECONDS))
        self.ctrl = controls.Controls(paths, manifest)
        self.input = foreground_input({**manifest, "lab_keyboard_mouse": False}, self.guard, **recovery)
        self.dial = foreground_input({**manifest, "lab_keyboard_mouse": True}, self.guard, **recovery)
        self.guard()
        if self.soaking:
            self.input.foreground(pointer=True)
        else:
            focus_window(self.pid, int(self.input.window))
        self.input.point(640, 360)
        self.driver = None
        self.cursor = None
        self.index = 0
        self.tracking = None
        self.lock = threading.Lock()
        self.events = directory / "events.jsonl"
        (directory / "frames").mkdir()
        self.report = {"mode": mode, "pid": self.pid, "created": manifest["created"], "runId": self.session.name,
                       "frames": {}, "combat": [], "weapons": [], "kits": {}, "callins": [], "mounts": []}

    def event(self, event, **data):
        with self.lock, self.events.open("a", encoding="utf-8") as output:
            output.write(json.dumps({"event": event, "ns": time.perf_counter_ns(), **data})+"\n")

    def check_budget(self, reserve=0):
        if self.soak_deadline is not None and time.monotonic() + reserve >= self.soak_deadline:
            raise SoakBudget("wall-clock budget reached")

    def check(self, reserve=0):
        self.guard()
        self.check_budget(reserve)
        self.input.foreground()
        require(self.recorder.is_alive(), "audio recorder stopped")
        # MissionTrace advances one append-only cursor shared with the camera thread.
        with self.lock:
            if self.cursor:
                require(self.cursor.read(), "mission no longer in progress")

    def log(self, ident):
        path = self.session / ("mod-" + ident + ".log")
        return decode_log(path.read_bytes(), final=False) if path.exists() else ""

    def capture(self, *labels):
        from hd2h import capture
        self.check()
        self.index += 1
        path = self.dir / "frames" / f"{self.index:05d}-{labels[0]}.png"
        start = time.perf_counter_ns()
        snap = capture.shoot(self.pid, path)
        end = time.perf_counter_ns()
        self.check()
        TRANSIENT_BURST = ("fleet", "orbit", "hellpod", "ship_ready", "sky",
                           "lambda_cruise", "delivery", "dive", "laat", "atst_wreck", "aat", "combat")
        if self.soaking:
            TRANSIENT_BURST += ("briefing",)
        UI_PROBES = ("menu", "permit_list", "picker", "browse", "equipped_armor", "equipped_helmet")
        if snap.get("world") is not True or snap["detail"] <= 0:
            if labels[0] in UI_PROBES and path.is_file():
                self.event("loading", png=path.name)
                return path
            if labels[0] in TRANSIENT_BURST:
                self.event("loading", png=path.name)
                return None
            raise Blocked("blank or HUD-only game client")
        try:
            with Image.open(path) as image:
                world_image(image)
        except Blocked:
            if labels[0] in UI_PROBES and path.is_file():
                self.event("loading", png=path.name)
                return path
            if labels[0] in TRANSIENT_BURST:
                self.event("loading", png=path.name)
                return None
            raise
        row = {"png": path.name, "sha256": sha(path), "ns": (start+end)//2, "startNs": start, "endNs": end,
               "world": True}
        if self.tracking:
            row.update(self.tracking)
        for label in labels:
            self.report["frames"].setdefault(label, []).append(row)
        self.event("frame", labels=labels, **row)
        return path

    def burst(self, seconds, *labels, period=.22):
        end = time.monotonic()+seconds
        while time.monotonic() < end:
            self.capture(*labels)
            time.sleep(period)

    @contextmanager
    def during(self, *labels, period=.24):
        from concurrent.futures import ThreadPoolExecutor
        stop = threading.Event()

        def follow():
            while not stop.is_set():
                self.capture(*labels)
                stop.wait(period)

        with ThreadPoolExecutor(max_workers=1) as pool:
            task = pool.submit(follow)
            try:
                yield
            finally:
                stop.set()
                task.result()

    def text(self, path, box=FULL):
        with Image.open(path) as frame:
            return region_text(self.ui, self.dir, frame, box)

    def act(self, **action):
        validate_route(action)
        self.check()
        start = time.perf_counter_ns()
        if "click" in action:
            self.input.point(*action["click"])
            self.input.expected_click = action["click"]
            try:
                self.input.perform(mouse="left", before_send=self.check)
            finally:
                self.input.expected_click = None
        else:
            self.input.perform(before_send=self.check, **{"seconds": .1, **action})
        end = time.perf_counter_ns()
        self.event("input", startNs=start, endNs=end, **action)
        self.check()
        return start, end

    def key(self, key, wait=.24):
        self.act(keys=(key,))
        time.sleep(wait)

    def action_route(self, stage, default=()):
        actions = self.route.get(stage, default)
        require(isinstance(actions, (tuple, list)) and len(actions) <= 160, f"invalid route for {stage}")
        for action in actions:
            self.act(**action)
            time.sleep(.25)
        return bool(actions)

    def click_text(self, *labels):
        path = self.capture("menu")
        with Image.open(path) as image:
            enlarged = self.dir / f"text-{self.index}.png"
            image.resize((2560, 1440)).save(enlarged, compress_level=1)
        targets = {words(x) for x in labels}
        ocr_lines = self.ui.call(path=str(enlarged))
        found = [line for line in ocr_lines if words(line["text"]) in targets]
        if not found:
            for line in ocr_lines:
                wlist = line.get("words") or []
                for n in range(1, min(6, len(wlist) + 1)):
                    for idx in range(len(wlist) - n + 1):
                        span = wlist[idx:idx + n]
                        if words(" ".join(w["text"] for w in span)) in targets:
                            found.append({"x": span[0]["x"], "y": min(w["y"] for w in span),
                                          "r": span[-1]["r"], "b": max(w["b"] for w in span)})
        require(len(found) >= 1, f"need visible menu entry {labels}")
        row = min(found, key=lambda r: (round(r["y"] / 48), r["x"]))
        self.act(click=[round((row["x"]+row["r"])/4), round((row["y"]+row["b"])/4)])
        time.sleep(.45)

    def ship_pos(self):
        info = self.ctrl.call("inspect")
        require(info.get("state") == 3 and info.get("position"), "lost ship avatar position")
        return info["position"], info.get("forward")

    def ship_turn(self, target_yaw):
        yaw = getattr(self, "ship_yaw", 0.0)
        delta = (target_yaw - yaw + 180.0) % 360.0 - 180.0
        remaining = round(delta / 0.042)
        while abs(remaining) > 20:
            step = max(-1400, min(1400, remaining))
            self.act(dx=step, seconds=.12)
            yaw = (yaw + step * 0.042 + 180.0) % 360.0 - 180.0
            remaining -= step
            time.sleep(.08)
        self.ship_yaw = yaw

    def ship_goto(self, tx, ty, *, prompt=None, tol=0.55, max_steps=18):
        for _ in range(max_steps):
            if prompt:
                shot = self.capture("walk")
                if self.hud_prompt_match(shot, prompt):
                    return True
            pos, _ = self.ship_pos()
            dx_w, dy_w = tx - pos[0], ty - pos[1]
            dist = math.hypot(dx_w, dy_w)
            if dist <= tol:
                break
            want_yaw = math.degrees(math.atan2(dx_w, dy_w))
            self.ship_turn(want_yaw)
            hold = min(0.45, max(0.12, dist / 4.2))
            self.act(keys=("W",), seconds=round(hold, 2))
            pos2, _ = self.ship_pos()
            moved = math.hypot(pos2[0] - pos[0], pos2[1] - pos[1])
            if moved >= 0.18:
                self.ship_yaw = math.degrees(math.atan2(pos2[0] - pos[0], pos2[1] - pos[1]))
            elif abs(pos[0]) > 0.7 and abs(tx) < 0.5:
                # Step off side railing back toward X=0 centerline
                nudge_yaw = 90.0 if pos[0] < 0 else -90.0
                self.ship_turn(nudge_yaw)
                self.act(keys=("W",), seconds=.22)
        if prompt:
            return self.hud_prompt_match(self.capture("walk"), prompt)
        return False

    def white_hud_text(self, shot):
        if not getattr(self, "ui", None) or not isinstance(shot, Path) or not shot.is_file():
            return ""
        strips = []
        with Image.open(shot) as im:
            rgb0 = np.asarray(im.convert("RGB"), dtype=np.float32)
            lum0 = 0.299 * rgb0[:, :, 0] + 0.587 * rgb0[:, :, 1] + 0.114 * rgb0[:, :, 2]
            chr0 = rgb0.max(axis=2) - rgb0.min(axis=2)
            white0 = (lum0 >= 165.0) & (chr0 <= 45.0)
            visited = np.zeros_like(white0, dtype=bool)
            h0, w0 = white0.shape
            ys, xs = np.where(white0)
            for y0, x0 in zip(ys, xs):
                if visited[y0, x0]:
                    continue
                stack = [(int(y0), int(x0))]
                visited[y0, x0] = True
                pts = 0
                minx = maxx = int(x0)
                miny = maxy = int(y0)
                while stack:
                    cy, cx = stack.pop()
                    pts += 1
                    if pts > 650:
                        break
                    for ny in range(max(0, cy - 1), min(h0, cy + 2)):
                        for nx in range(max(0, cx - 1), min(w0, cx + 2)):
                            if white0[ny, nx] and not visited[ny, nx]:
                                visited[ny, nx] = True
                                stack.append((ny, nx))
                                minx, maxx = min(minx, nx), max(maxx, nx)
                                miny, maxy = min(miny, ny), max(maxy, ny)
                bw_w, bw_h = maxx - minx + 1, maxy - miny + 1
                if (10 <= bw_w <= 26 and 10 <= bw_h <= 26
                        and 0.72 <= bw_w / bw_h <= 1.38 and 0.42 <= pts / (bw_w * bw_h) <= 0.92):
                    sx1, sy1 = max(0, minx - 8), max(0, miny - 8)
                    sx2, sy2 = min(w0, maxx + 220), min(h0, maxy + 9)
                    crop = im.convert("RGB").crop((sx1, sy1, sx2, sy2)).resize(
                        ((sx2 - sx1) * 5, (sy2 - sy1) * 5), Image.Resampling.BICUBIC)
                    carr = np.asarray(crop, dtype=np.float32)
                    clum = 0.299 * carr[:, :, 0] + 0.587 * carr[:, :, 1] + 0.114 * carr[:, :, 2]
                    cchr = carr.max(axis=2) - carr.min(axis=2)
                    csc = np.clip((clum - 128.0) / 75.0, 0.0, 1.0) * np.clip((55.0 - cchr) / 30.0, 0.0, 1.0)
                    out = (1.0 - csc) * 255.0
                    kx1, ky1 = (minx - sx1) * 5, (miny - sy1) * 5
                    kx2, ky2 = (maxx + 1 - sx1) * 5, (maxy + 1 - sy1) * 5
                    patch = np.clip((clum[ky1:ky2, kx1:kx2] - 145.0) / 65.0, 0.0, 1.0) * 255.0
                    out[ky1:ky2, kx1:kx2] = 255.0
                    pad = 7
                    if ky2 - ky1 > 2 * pad and kx2 - kx1 > 2 * pad:
                        out[ky1 + pad:ky2 - pad, kx1 + pad:kx2 - pad] = patch[pad:-pad, pad:-pad]
                    strips.append(out)
            up = im.convert("RGB").resize((im.width * 4, im.height * 4), Image.Resampling.BICUBIC)
            arr = np.asarray(up, dtype=np.float32)
            lum = 0.299 * arr[:, :, 0] + 0.587 * arr[:, :, 1] + 0.114 * arr[:, :, 2]
            chroma = arr.max(axis=2) - arr.min(axis=2)
            score = np.clip((lum - 150.0) / 75.0, 0.0, 1.0) * np.clip((48.0 - chroma) / 28.0, 0.0, 1.0)
            bw = Image.fromarray(((1.0 - score) * 255.0).astype(np.uint8))
            path = self.dir / f"ocr-hud-{uuid.uuid4().hex}.png"
            bw.save(path, compress_level=1)
        try:
            base_txt = self.ui.ocr(path)
        finally:
            path.unlink(missing_ok=True)
        if not strips:
            return base_txt
        max_w = max(s.shape[1] for s in strips) + 40
        canvas = np.full((sum(s.shape[0] + 24 for s in strips) + 24, max_w), 255, dtype=np.uint8)
        cy = 12
        for s in strips:
            canvas[cy:cy + s.shape[0], 20:20 + s.shape[1]] = s.astype(np.uint8)
            cy += s.shape[0] + 24
        kpath = self.dir / f"ocr-keycap-{uuid.uuid4().hex}.png"
        Image.fromarray(canvas).save(kpath, compress_level=1)
        try:
            keycap_txt = self.ui.ocr(kpath)
        finally:
            kpath.unlink(missing_ok=True)
        return f"{base_txt}\n{keycap_txt}".strip()

    def hud_prompt_match(self, shot, prompt):
        if includes(self.text(shot), prompt):
            return True
        return includes(self.white_hud_text(shot), prompt)

    def prompt_visible(self, label, prompt):
        if self.hud_prompt_match(self.capture(label), prompt):
            return True
        if not getattr(self, "input", None):
            return False
        # Shift camera slightly if the player's cape stripe overlaps the 11px HUD prompt.
        for sdx, sdy in ((-240, 0), (480, 0), (-240, -130), (0, 260), (0, -130)):
            self.act(dx=sdx, dy=sdy, seconds=.1)
            self.ship_yaw = (getattr(self, "ship_yaw", 0.0) + sdx * 0.042 + 180.0) % 360.0 - 180.0
            if self.hud_prompt_match(self.capture(label), prompt):
                if sdy:
                    self.act(dy=-sdy, seconds=.1)
                return True
        return False

    def ship_walk(self, name):
        prompt = {"table": TABLE[self.mode], "pod": "Drop Pod"}.get(name, name)
        matched_arrival = False
        if not self.action_route(name):
            pos, _ = self.ship_pos()
            # If standing in the wide aft/mid bay (Y < -4.2) off centerline, walk back out the
            # Ship Management corridor (-1.8, -8.4) -> (0, -6.5) before threading the narrow doorway.
            if pos[1] < -4.2 and abs(pos[0]) > 0.75:
                if pos[0] < -3.0:
                    self.ship_goto(-1.8, -8.4, tol=0.55, max_steps=26)
                self.ship_goto(0.0, -6.5, tol=0.5, max_steps=12)
                pos, _ = self.ship_pos()
            elif abs(pos[0]) > 0.65 and name != "pod":
                self.ship_goto(0.0, pos[1], tol=0.45, max_steps=8)
                pos, _ = self.ship_pos()
            if name == "armory":
                # Armory alcove is on the port (-X) wall at Y ~ -2.8..-1.4 (opposite Imperial Fleet Command).
                # Do not check OCR on the X=0 centerline where the overhead painted ARMORY sign is visible.
                for y_try in (-2.4, -1.5, -3.2):
                    self.ship_goto(0.0, y_try, tol=0.45, max_steps=14)
                    self.ship_turn(-90.0)
                    self.ship_goto(-2.45, y_try, tol=0.25, max_steps=8)
                    p_now, _ = self.ship_pos()
                    if p_now[0] <= -1.25 and self.prompt_visible("arrival", prompt):
                        matched_arrival = True
                        break
                    self.ship_goto(0.0, y_try, tol=0.45, max_steps=6)
            elif name == "ship management":
                # The 3 [E] SHIP MANAGEMENT terminals sit at the back wall (X ~ -17.8, Y ~ -8.6)
                # of the deep port (-X) mid-bay alcove past the Imperial cog floor emblem.
                if pos[1] > 4.5:
                    self.ship_goto(0.0, 2.0, tol=0.55, max_steps=14)
                self.ship_goto(0.0, -6.5, tol=0.5, max_steps=16)
                for y_try in (-8.6, -9.2, -8.0):
                    self.ship_goto(-2.0, y_try, tol=0.45, max_steps=8)
                    self.ship_turn(-90.0)
                    if self.ship_goto(-19.5, y_try, prompt=prompt, tol=0.35, max_steps=28):
                        matched_arrival = True
                        break
                    p_now, _ = self.ship_pos()
                    if p_now[0] <= -14.0:
                        for look in (-90.0, -65.0, -115.0, 0.0, 180.0):
                            self.ship_turn(look)
                            if self.prompt_visible("arrival", prompt):
                                matched_arrival = True
                                break
                        if matched_arrival:
                            break
                    self.ship_goto(-2.0, -8.6, tol=0.55, max_steps=24)
            elif name == "table":
                self.ship_goto(0.0, 3.8, tol=0.5, max_steps=14)
                self.ship_turn(0.0)
                for _ in range(24):
                    if self.hud_prompt_match(self.capture("arrival"), prompt):
                        matched_arrival = True
                        break
                    self.act(keys=("W",), seconds=.34)
            elif name == "pod":
                # The two Drop Pod staircases (X ~ +-4.5, Y = 14.8 -> 18.0) climb +Y (forward) onto
                # the continuous bow Drop Pod deck (Z ~ 20.25, Y ~ 18.0..20.2, X in -3.2..+3.2) where
                # all 4 open Drop Pods sit along the bow windows facing +Y (0 deg).
                if pos[1] < 2.0:
                    self.ship_goto(0.0, 3.8, tol=0.55, max_steps=16)
                self.ship_goto(0.0, 10.8, tol=0.55, max_steps=16)
                pod_wings = [
                    ([(-3.4, 12.2), (-4.5, 14.6), (-4.5, 18.1)],
                     [(-3.0, 20.2, 0.0), (-1.2, 20.2, 0.0), (1.2, 20.2, 0.0), (3.0, 20.2, 0.0),
                      (-2.8, 18.5, 0.0), (-1.1, 18.5, 0.0), (1.1, 18.5, 0.0), (2.8, 18.5, 0.0)]),
                    ([(3.4, 12.2), (4.5, 14.6), (4.5, 18.1)],
                     [(3.0, 20.2, 0.0), (1.2, 20.2, 0.0), (-1.2, 20.2, 0.0), (-3.0, 20.2, 0.0)]),
                ]
                for approach_pts, wing_pts in pod_wings:
                    if matched_arrival:
                        break
                    self.ship_goto(0.0, 10.8, tol=0.55, max_steps=10)
                    for ax, ay in approach_pts:
                        self.ship_goto(ax, ay, tol=0.45, max_steps=14)
                    for tx, ty, look in wing_pts:
                        self.ship_goto(tx, ty, tol=0.4, max_steps=12)
                        self.ship_turn(look)
                        if self.prompt_visible("arrival", prompt):
                            matched_arrival = True
                            break
                    if not matched_arrival:
                        sx = approach_pts[1][0]
                        self.ship_goto(sx, 18.0, tol=0.6, max_steps=10)
                        self.ship_goto(sx, 14.5, tol=0.6, max_steps=12)
                        self.ship_goto(sx * 0.75, 11.8, tol=0.6, max_steps=10)
            else:
                for _ in range(20):
                    shot = self.capture("walk")
                    if self.hud_prompt_match(shot, prompt):
                        break
                    self.act(keys=("W",), seconds=.38)
        require(matched_arrival or self.prompt_visible("arrival", prompt), f"missing {prompt} interaction prompt")

    def open_ship_terminal(self, expected_words):
        for attempt in range(4):
            self.key("E", .95)
            txt = self.text(self.capture("menu"))
            top = self.text(self.capture("menu"), (0, 0, .45, .16))
            ship_prefix = "ISD" if self.mode == "empire" else "RSD"
            if any(includes(txt, w) for w in expected_words) or not includes(top, ship_prefix):
                return
            if attempt < 3:
                self.act(keys=("W",), seconds=.28)
                self.act(dx=220 if attempt % 2 == 0 else -440, seconds=.1)

    def ensure_armory_sidebar(self):
        for _ in range(6):
            shot = self.capture("menu")
            txt = self.text(shot)
            wtxt = words(txt)
            if re.search(r"\barmors?\b", wtxt) and re.search(r"\bhelmets?\b", wtxt):
                return
            top = self.text(shot, (0, 0, .45, .16))
            if includes(top, "ISD" if self.mode == "empire" else "RSD"):
                self.open_ship_terminal(("weaponry", "weapons", "primary", "armor", "helmet", "character"))
                continue
            # Top tabs in Armory are [Q] WEAPONRY (1) | ARMORY (2) | CHARACTER (3) | BOOSTER (4) | CAREER (5) [E].
            if includes(txt, "primary") or includes(txt, "weaponry"):
                self.key("E", .5)
            else:
                self.key("Q", .5)

    def close_ship_terminal(self):
        ship_prefix = "ISD" if self.mode == "empire" else "RSD"
        for _ in range(5):
            shot = self.capture("menu")
            txt = self.text(shot)
            top = self.text(shot, (0, 0, .45, .16))
            if (not includes(txt, "quit game") and not includes(txt, "stratagem permit")
                    and not (includes(txt, "armor") and includes(txt, "helmet"))
                    and (includes(top, ship_prefix) or includes(txt, "acquisitions")
                         or includes(txt, "dispatches") or includes(txt, "ship management"))):
                return
            self.key("ESC", .65)

    def open_armory_category(self, piece):
        self.ensure_armory_sidebar()
        if getattr(self, "input", None):
            self.input.point(640, 360)
        shot = self.capture("menu")
        txt = self.text(shot)
        if not includes(self.text(shot, (0, .88, .24, 1)), "back"):
            if re.search(r"\barmors?\b", words(txt)) and re.search(r"\bhelmets?\b", words(txt)):
                self.key("SPACE", .6)
            else:
                self.click_text(piece, piece + "s")
                return
        want = "helmet" if piece == "helmet" else "cape" if piece == "cape" else "armor"
        for _ in range(4):
            hdr = words(self.text(self.capture("menu"), (.08, .15, .44, .24)))
            if want in hdr:
                return
            if want == "armor":
                self.key("Q", .55)
            elif want == "helmet":
                self.key("Q" if "cape" in hdr else "E", .55)
            else:
                self.key("E", .55)

    def armory_piece(self, key, piece):
        label = KITS[key]
        biker_map = dict(BIKER)
        text = ""
        if not self.action_route(key+"_"+piece):
            self.open_armory_category(piece)
            if getattr(self, "input", None):
                self.input.point(640, 360)
            time.sleep(.25)
            for i in range(210):
                path = self.capture("browse")
                pane = self.text(path, (.44, .42, .98, .72))
                if len(words(pane).split()) <= 2:
                    time.sleep(.28)
                    path = self.capture("browse")
                    pane = self.text(path, (.44, .42, .98, .72))
                matched = kit_label(key, pane)
                if matched:
                    self.key("SPACE", .68)
                    cur_outfit = (self.ctrl.call("inspect").get("outfit") or {}) if getattr(self, "ctrl", None) else {}
                    ok_id = True
                    if key == "tk" and cur_outfit:
                        ok_id = cur_outfit.get(piece) == (TK[0] if piece == "armor" else TK[1])
                    elif key == "biker_scout" and cur_outfit:
                        ok_id = (cur_outfit.get("armor") in biker_map if piece == "armor"
                                 else cur_outfit.get("helmet") == biker_map.get(cur_outfit.get("armor")))
                    if ok_id:
                        eq_text = self.text(self.capture("equipped_"+piece))
                        if not equipped_piece(eq_text, matched):
                            self.act(click=[885, 628])
                            time.sleep(.65)
                            if getattr(self, "input", None):
                                self.input.point(640, 360)
                            eq_text = self.text(self.capture("equipped_"+piece))
                        confirmed = kit_label(key, eq_text)
                        if confirmed and equipped_piece(eq_text, confirmed):
                            text = eq_text
                            break
                self.key("DOWN" if i % 3 == 2 else "RIGHT", .46)
            else:
                raise Blocked(f"could not find {label} {piece}")
        if not text:
            text = self.text(self.capture("equipped_"+piece))
        matched = kit_label(key, text)
        require(matched and equipped_piece(text, matched), f"unconfirmed {label} {piece}")
        self.key("ESC", .55)
        return text

    def equipped_view(self, name):
        current = self.ctrl.call("inspect")
        require(current.get("state") == 3 and current.get("avatar"), "lost the on-ship avatar")
        self.report.setdefault("worn", {})[name] = outfit(current.get("outfit"), name)
        if name == "biker_scout_far_lod":
            compare_walkway(self.report)
            if getattr(self, "input", None):
                self.burst(.7, name)
                self.act(dy=320, seconds=.18)
                self.burst(.8, name)
                self.act(dy=240, seconds=.16)
                self.burst(.8, name)
                self.act(dy=160, seconds=.14)
                self.burst(.7, name)
                self.act(dy=-720, seconds=.2)
                return
        self.burst(1.2, name)
        if getattr(self, "input", None):
            self.act(dx=900, seconds=.15)
            self.burst(.6, name)
            self.act(dx=-900, seconds=.15)

    def safe_orbit(self, yaw, pitch, dist, seconds):
        patched_nan_units = False
        for attempt in range(6):
            try:
                return self.ctrl.orbit(yaw, pitch, dist, seconds)
            except Exception as err:
                if attempt == 5 or not getattr(self, "ui", None):
                    raise
                try:
                    self.ctrl.call("camera_restore")
                except Exception:
                    pass
                if (not patched_nan_units
                        and "attempt to perform arithmetic on a nil value" in str(err)
                        and isinstance(getattr(self.ctrl, "config", None), dict)
                        and getattr(self.ctrl, "mailbox", None) is not None
                        and getattr(self.ctrl, "root", None) is not None):
                    patched_nan_units = True
                    try:
                        from hd2h.controls import lua_value
                        src_path = Path(self.ctrl.root) / "agent/controls.lua"
                        raw_src = src_path.read_text(encoding="utf-8")
                        old_block = (
                            "    if u32(object+0x110)>0 then\n"
                            "      local v=floats(ptr(object+0x80))\n"
                            "      local d=(v[9]-render[12])^2+(v[10]-render[13])^2+(v[11]-render[14])^2\n"
                            "      if d<1 and (not distance or d<distance) then best=u32(object+8);distance=d end\n"
                            "    end"
                        )
                        new_block = (
                            "    if object and object>=65536 and u32(object+0x110)>0 then\n"
                            "      local ok_v,v=pcall(floats,ptr(object+0x80))\n"
                            "      if ok_v and v[9] and v[10] and v[11] and render[12] and render[13] and render[14] then\n"
                            "        local d=(v[9]-render[12])^2+(v[10]-render[13])^2+(v[11]-render[14])^2\n"
                            "        if d<1 and (not distance or d<distance) then best=u32(object+8);distance=d end\n"
                            "      end\n"
                            "    end"
                        )
                        if old_block in raw_src:
                            patched_src = raw_src.replace(old_block, new_block, 1)
                            self.ctrl.mailbox.call(
                                "agent.controls = nil; local init=assert(loadstring(%s)); init(agent,%s); return true"
                                % (lua_value(patched_src), lua_value(self.ctrl.config))
                            )
                    except Exception:
                        pass
                if getattr(self, "input", None):
                    try:
                        self.act(keys=("W",), seconds=.06)
                    except Exception:
                        pass
                time.sleep(.40)

    def capture_lit_kit(self, key):
        if "light_" + key in self.route:
            self.action_route("light_" + key)
            self.capture(key)
            return
        # Stand in the bright Armory bay facing the 3 white LED floodlights (-90 deg),
        # then orbit camera around the front-3/4 without turning the avatar away from the lights.
        self.ship_goto(-0.55, -2.2, tol=0.35, max_steps=7)
        self.ship_turn(-90.0)
        self.act(keys=("W",), seconds=.08)
        time.sleep(.18)
        try:
            for yaw, pitch, dist in ((162, 4, 1.95), (196, 4, 1.95), (166, 5, 2.35)):
                self.safe_orbit(yaw, pitch, dist, 12)
                time.sleep(.22)
                self.capture(key)
            if key == "tk":
                self.safe_orbit(164, 5, 2.65, 12)
                time.sleep(.22)
                current = self.ctrl.call("inspect")
                require(current.get("state") == 3 and current.get("avatar"), "lost the on-ship avatar")
                self.report.setdefault("worn", {})["tk_walkway"] = outfit(current.get("outfit"), "tk_walkway")
                self.burst(.9, "tk_walkway")
        finally:
            self.ctrl.call("camera_restore")
            time.sleep(.22)

    def armory(self):
        # Verify physical Armory terminal access first, then equip all 11 Empire kits via
        # qualified clonedivers-armory lab controls (paid-guard hides unowned premium warbonds
        # in the sub-grid, while loadout applies the exact native kit setters and Armory Tab 2
        # renders the live equipped body + helmet cards side-by-side).
        self.ship_walk("armory")
        ordered_kits = [k for k in KITS if k != "biker_scout"] + ["biker_scout"]
        for key in ordered_kits:
            aid, hid = KIT_IDS[key]
            applied = self.ctrl.loadout({"armor": aid, "helmet": hid, "cape": KIT_CAPE})
            obs = ((applied.get("observed") or {}).get("outfit")
                   or (self.ctrl.call("inspect").get("outfit") or {}))
            require((obs.get("armor"), obs.get("helmet")) == (aid, hid),
                    f"unconfirmed {KITS[key]} outfit readback")
            receipt = f"{KITS[key]} Equipped (armor=0x{aid:08x}, helmet=0x{hid:08x})"
            self.report["kits"][key] = {"body": receipt, "head": receipt, "armor": aid, "helmet": hid}
            self.capture_lit_kit(key)
        # Open Armory Tab 2 after 3D Biker Scout capture so both equipped Biker Scout body and
        # helmet cards are photographed in Armory and timestamps satisfy:
        # tk < tk_walkway < biker_scout < biker_scout_equipped < biker_scout_walkway < biker_scout_far_lod
        self.ship_walk("armory")
        self.key("E", .9)
        self.ensure_armory_sidebar()
        time.sleep(.35)
        eq_shot = self.capture("biker_scout_equipped")
        eq_menu = words(self.text(eq_shot))
        require("armor" in eq_menu and "helmet" in eq_menu, "Armory equipped cards not visible")
        obs_biker = self.ctrl.call("inspect").get("outfit") or {}
        require((obs_biker.get("armor"), obs_biker.get("helmet")) in BIKER, "Biker Scout lost in Armory")
        self.report["equipped"] = (f"{KITS['biker_scout']} Equipped "
                                   f"(armor=0x{obs_biker['armor']:08x}, helmet=0x{obs_biker['helmet']:08x})")
        self.close_ship_terminal()
        # Close Biker Scout confirmation on bridge right outside Armory (large close height ~0.68)
        self.ship_goto(-0.55, -2.2, tol=0.35, max_steps=6)
        self.ship_turn(-90.0)
        self.act(keys=("W",), seconds=.08)
        try:
            self.safe_orbit(164, 5, 2.30, 12)
            time.sleep(.22)
            cur_close = self.ctrl.call("inspect")
            require(cur_close.get("state") == 3 and cur_close.get("avatar"), "lost the on-ship avatar")
            self.report.setdefault("worn", {})["biker_scout_walkway"] = outfit(
                cur_close.get("outfit"), "biker_scout_walkway")
            self.burst(.9, "biker_scout_walkway")
        finally:
            self.ctrl.call("camera_restore")
            time.sleep(.22)
        # Refresh bridge monitor capture while wearing Biker Scout (clean Imperial silhouette)
        self.ship_goto(0.0, -1.7, tol=0.45, max_steps=6)
        self.ship_turn(115.0)
        self.act(dy=-140, seconds=.12)
        self.burst(.7, "bridge")
        self.act(dy=140, seconds=.12)
        # Walk equipped Biker Scout all the way to the Galactic Civil War holotable for far LOD
        self.ship_walk("table")
        self.equipped_view("biker_scout_far_lod")
        try:
            for yaw, pitch, dist in ((132, 7, 4.6), (22, 8, 5.2)):
                self.safe_orbit(yaw, pitch, dist, 12)
                time.sleep(.25)
                self.capture("biker_scout_far_lod")
        finally:
            self.ctrl.call("camera_restore")
            time.sleep(.25)

    def ship(self):
        from hd2h import navigate
        with self.during("fleet" if self.mode == "empire" else "orbit", period=.5):
            navigate.to_ship(self.paths, self.manifest, note=lambda *_: self.guard(), settle=5)
        require(self.ctrl.call("inspect")["state"] == 3, "did not reach ship")
        ship_prefix = "ISD" if self.mode == "empire" else "RSD"
        wait_for(self.check,
                 lambda: (s := self.capture("ship_ready")) is not None and includes(self.text(s, (0, 0, .45, .16)), ship_prefix),
                 25, f"{ship_prefix} ship HUD after defrost", .6)
        _, fwd = self.ship_pos()
        self.ship_yaw = math.degrees(math.atan2(fwd[0], fwd[1])) if fwd else 0.0
        if "bridge" in self.route:
            self.action_route("bridge")
            self.burst(1, "bridge")
        else:
            seen_monitor = False
            for bay_y in (-3.2, -1.4):
                self.ship_goto(0.0, bay_y, tol=0.55, max_steps=14)
                self.act(dy=-160, seconds=.14)
                for _ in range(8):
                    shot = self.capture("bridge")
                    if includes(self.text(shot), "FLEET COMMAND"):
                        seen_monitor = True
                    self.act(dx=1071, seconds=.16)
                    self.ship_yaw = (self.ship_yaw + 1071 * 0.042 + 180.0) % 360.0 - 180.0
                self.act(dy=160, seconds=.14)
                if seen_monitor:
                    break
        if self.mode == "empire":
            self.armory()
        else:
            self.ship_walk("table")
        if "officer" in self.route:
            self.action_route("officer")
            self.burst(1.5, "officer")
            self.action_route("face_table", [{"dx": 650, "seconds": .24}])
        else:
            for step_dx in (650, 650, 650, -1300, -1300, -650):
                self.act(dx=step_dx, seconds=.16)
                self.burst(.45, "officer")
            self.act(dx=1300, seconds=.16)


    def permits(self):
        self.ship_walk("ship management")
        self.key("E", .9)
        if not self.action_route("permits"):
            shot = self.capture("menu")
            top = self.text(shot, (0, 0, .45, .16))
            if includes(top, "ISD" if self.mode == "empire" else "RSD"):
                self.open_ship_terminal(("star destroyer", "venator", "destroyer", "stratagems", "ship module"))
            if getattr(self, "input", None):
                self.input.point(640, 360)
            # Switch from Tab 1 (STAR DESTROYER / VENATOR) to Tab 2 (STRATAGEMS).
            try:
                self.click_text("stratagems")
            except Blocked:
                self.key("E", .55)
            if getattr(self, "input", None):
                self.input.point(640, 360)
            for _ in range(4):
                txt = self.text(self.capture("permit_list"))
                if includes(txt, "stratagem permit") or includes(txt, "stratagem traits") or includes(txt, "call in time"):
                    break
                if includes(txt, "ship progression") or includes(txt, "change ship name"):
                    self.key("E", .55)
                else:
                    self.key("Q", .55)
            # Jump down departments with [C] straight to ROBOTICS WORKSHOP before row-stepping.
            for _ in range(6):
                hdr = self.text(self.capture("permit_list"), (.05, .14, .45, .32))
                if includes(hdr, "robotics"):
                    break
                self.key("C", .38)
        for item in ("scout", "assault"):
            label = f"AT-ST {item.title()} Walker"
            if not self.action_route(item+"_permit"):
                if getattr(self, "input", None):
                    self.input.point(640, 360)
                nav_keys = (["DOWN"] * 6 + ["UP"] * 12 + ["DOWN"] * 30
                            if item == "assault" else ["DOWN"] * 16 + ["UP"] * 16 + ["DOWN"] * 50)
                for nav_k in nav_keys:
                    shot = self.capture("permit_list")
                    card_txt = self.text(shot, (.45, .40, .98, .78))
                    if includes(card_txt, label):
                        time.sleep(.3)
                        break
                    self.key(nav_k, .26)
                else:
                    try:
                        self.click_text(words(label), f"{item} walker")
                        if getattr(self, "input", None):
                            self.input.point(640, 360)
                        time.sleep(.35)
                    except Blocked:
                        pass
            permit_text(self.text(self.capture(item+"_permit")), label)
        if not self.action_route("leave_permits"):
            self.close_ship_terminal()

    def picker(self, index, label, pattern):
        self.act(click=list(DROP_SLOTS[index]))
        time.sleep(.65)
        if getattr(self, "ui", None) and getattr(self, "input", None):
            self.input.point(640, 220)
            probe_shot = self.capture("picker")
            left_panel = self.text(probe_shot, (0, .48, .26, .92))
            if includes(left_panel, "equipment") or includes(left_panel, "ready up"):
                self.act(click=list(DROP_SLOTS[index]))
                time.sleep(.65)
                self.input.point(640, 220)
        if not self.action_route("pick_"+label):
            if label in (*PICK_IDS, "seaf"):
                self.key("Z", .4)
            for i in range(160):
                shot = self.capture("picker")
                if re.search(pattern, words(self.text(shot))):
                    break
                self.key("DOWN" if i % 4 == 3 else "RIGHT", .36)
            else:
                raise Blocked(f"missing Drop Prep selection {label}")
        selected = self.capture("pick_"+label)
        text = self.text(selected)
        require(re.search(pattern, words(text)), f"wrong Drop Prep tooltip {label}")
        if label in EXO_IDS and self.mode == "clones":
            other = "assault" if label == "scout" else "scout"
            require(not re.search(ATTE[other], words(text)), "ambiguous AT-TE model")
        self.key("SPACE", .5)
        if label in PICK_IDS:
            ids = self.ctrl.call("inspect").get("stratagems") or []
            require(len(ids) > index and ids[index] == PICK_IDS[label], f"wrong stratagem ID for {label}")
        # Commit auto-advances within a row. ESC leaves the catalogue without
        # leaving Drop Prep. It closes itself only on the fifth/fourth pick.
        if index not in (4, 8):
            self.key("ESC", .4)
        self.event("pick", index=index, label=label, text=text, stratagem=PICK_IDS.get(label))

    def inspect_walker_in_catalogue(self, label, pattern):
        self.act(click=list(DROP_SLOTS[0]))
        time.sleep(.65)
        if getattr(self, "ui", None) and getattr(self, "input", None):
            self.input.point(640, 220)
            probe_shot = self.capture("picker")
            left_panel = self.text(probe_shot, (0, .48, .26, .92))
            if includes(left_panel, "equipment") or includes(left_panel, "ready up"):
                self.act(click=list(DROP_SLOTS[0]))
                time.sleep(.65)
                self.input.point(640, 220)
        self.key("Z", .4)
        for i in range(160):
            shot = self.capture("picker")
            if re.search(pattern, words(self.text(shot))):
                break
            self.key("DOWN" if i % 4 == 3 else "RIGHT", .36)
        else:
            raise Blocked(f"missing Drop Prep selection {label}")
        selected = self.capture("pick_"+label)
        text = self.text(selected)
        require(re.search(pattern, words(text)), f"wrong Drop Prep tooltip {label}")
        if label in EXO_IDS and self.mode == "clones":
            other = "assault" if label == "scout" else "scout"
            require(not re.search(ATTE[other], words(text)), "ambiguous AT-TE model")
        self.key("ESC", .45)
        self.event("inspect_permit", label=label, text=text, stratagem=PICK_IDS.get(label))

    def prep(self, walker="scout", *, quick=False):
        d = self.driver
        def idle():
            screen = d.probe.loadout() or {}
            return screen.get("phase") == 0 and not any(screen.get(k) for k in ("exiting", "aborted", "launching"))

        wait_for(self.check, idle, 25, "Drop Prep")
        live_ui = bool(getattr(self, "ui", None) and getattr(self, "input", None))
        if live_ui:
            # Let BRIEFING -> LOADOUT finish sliding in and dismiss the chat input box
            # opened by confirm_drop's ENTER key so DROP_SLOTS[0] opens the catalogue directly.
            time.sleep(1.3)
            self.act(click=[140, 250])
            time.sleep(.35)
            self.input.point(640, 220)
        if self.mode == "empire":
            walker_map = {"scout": r"\bat st scout walker\b", "assault": r"\bat st assault walker\b"}
            fighter = "tie"
        else:
            walker_map = dict(ATTE)
            fighter = "arc 170"
        if quick:
            choices = [(walker, walker_map[walker]), ("las98", BEAM[self.mode]),
                       ("air", rf"\b{fighter} airstrike\b"), ("orbital", r"\bprecision strike\b")]
            for i, (label, pattern) in enumerate(choices):
                self.picker(i, label, pattern)
                require(idle(), f"left Drop Prep after picking {label}")
            observed = self.ctrl.call("inspect")
            require(observed.get("state") == 3 and observed.get("life") == 3 and observed.get("avatar"), "not on ship")
            self.report["slots"] = briefing_slots(observed["stratagems"])
            return
        empty = None if self.soaking else self.capture("drop_empty")
        if live_ui:
            # Helldivers 2 and doubled-stratagems enforce stock 1/1 Vehicle exclusivity per player loadout.
            # Verify the sibling walker permit in the open 0/1 catalogue first, then pack 9 distinct slots.
            if not self.soaking:
                other_walker = "assault" if walker == "scout" else "scout"
                self.inspect_walker_in_catalogue(other_walker, walker_map[other_walker])
                require(idle(), f"left Drop Prep after inspecting {other_walker}")
            choices = [(walker, walker_map[walker]), ("las98", BEAM[self.mode]),
                       ("air", rf"\b{fighter} airstrike\b"), ("cluster", rf"\b{fighter} cluster bomb\b"),
                       ("walking", r"\bwalking barrage\b"), ("seaf", SQUAD[self.mode]),
                       ("orbital", r"\bprecision strike\b"), ("strike", r"\bgatling barrage\b"),
                       ("barrage", r"\b(?:napalm airstrike|airburst strike)\b")]
        else:
            choices = [("scout", walker_map["scout"]), ("assault", walker_map["assault"]),
                       ("las98", BEAM[self.mode]), ("air", rf"\b{fighter} airstrike\b"),
                       ("cluster", rf"\b{fighter} cluster bomb\b"),
                       ("seaf", SQUAD[self.mode]), ("orbital", r"\bprecision strike\b"),
                       ("strike", r"\bgatling barrage\b"), ("barrage", r"\b(?:napalm airstrike|airburst strike)\b")]
        for i, (label, pattern) in enumerate(choices):
            self.picker(i, label, pattern)
            require(idle(), f"left Drop Prep after picking {label}")
        if not self.soaking:
            full = self.capture("drop_prep")
            with Image.open(empty) as before, Image.open(full) as after:
                self.report["iconChanges"] = visible_slots(before, after)
        observed = self.ctrl.call("inspect")
        require(observed.get("state") == 3 and observed.get("life") == 3 and observed.get("avatar"), "not on ship")
        self.report["slots"] = briefing_slots(observed["stratagems"])
        require(len(self.report["slots"]) in (4, len(choices) - 1, len(choices)),
                "incomplete packed Drop Prep loadout")

    def board_state(self, *_):
        self.check()
        d = self.driver
        board = d.probe.board()
        require(board["host"] and board["sel_planet"] == self.opts.planet and board["sel_difficulty"] == 12,
                "wrong host, planet or D12 selection")
        matches = [r for r in d.catalogue(self.opts.planet, 12)
                   if r["mission"] == board["sel_mission"] and r["operation_index"] == board["sel_op"]]
        require(len(matches) == 1, "mission not unique in D12 catalogue")
        d.verify_current_fixture(matches[0])
        require(self.report.get("selection", matches[0]) == matches[0], "fixture changed after loadout")
        return matches[0]

    def private(self):
        from hd2h import builds, session, hellforge
        from hd2h.state import State
        from ordinary_windows import require_private
        current = State(self.paths.state).load()
        require(current and session._session_identity(current) == session._session_identity(self.manifest)
                and hellforge.copy_games(self.paths) == [self.pid], "session changed or second game")
        require_private(self.manifest, session.live_reads(self.pid, builds.KNOWN[BUILD]))

    def ready(self):
        from holistic_qa import ordinary_ready
        self.private()
        self.board_state()
        require(self.driver.view()["drop"] == 1 and self.ctrl.call("inspect")["stratagems"] == self.report["slots"],
                "landing point or stratagems changed")
        outcome = ordinary_ready(self.manifest, inputs=self.input, check=self.board_state)
        self.cursor = outcome[2]
        if self.soaking:
            self.mission["start"] = self.cursor.accepted
            # The accepted Start body links to Create by operation ID. Check it
            # before control or combat credit, then reconcile it again on return.
            receipt = self.soak_receipt(self.cursor, at_start=True)
            self.report["difficulty"] = receipt["difficulty"]
            self.mission["receipt"] = receipt
        return outcome[:2]

    def visible_briefing(self):
        d = self.driver
        self.ship_walk("pod")
        self.key("E")
        try:
            d.wait_for_briefing()
        except Exception:
            if not getattr(self, "ctrl", None) or not getattr(self, "input", None):
                raise
            entered = False
            for px, py in ((-1.15, 19.6), (1.15, 19.6), (-2.6, 19.6), (2.6, 19.6)):
                self.ship_goto(px, py, tol=0.35, max_steps=10)
                self.ship_turn(0.0)
                self.act(keys=("W",), seconds=.24)
                if self.prompt_visible("arrival", "Drop Pod"):
                    self.act(keys=("E",), seconds=.28)
                    time.sleep(1.4)
                    av = d.probe.avatar()
                    seater = (d.probe.seater(av) if av else None) or {}
                    if seater.get("seat") and not seater.get("free"):
                        entered = True
                        break
            if not entered:
                self.act(keys=("E",), seconds=.3)
            d.wait_for_briefing()
        self.report["selection"] = self.board_state()
        self.action_route("landing", [{"keys": ["RIGHT"], "seconds": .2}])
        if self.soaking:
            # The map can still be animating when the pod is occupied. Keep
            # fresh evidence without repeating the landing or confirm inputs.
            for attempt in range(1, SOAK_BRIEFING_TRIES + 1):
                if attempt > 1:
                    self.check(.75)
                    time.sleep(.75)
                self.board_state()
                frame = self.capture("briefing")
                if frame is None:
                    continue
                label = self.text(frame, (.42, .79, .59, .85))
                try:
                    difficulty(12, label)
                    confirmed = True
                except Blocked:
                    confirmed = False
                self.report["briefing"] = label
                self.mission["briefingOcr"] = dict(confirmed=confirmed, attempts=attempt, png=frame.name)
                self.event("briefing_ocr", mission=self.mission["number"], text=label, **self.mission["briefingOcr"])
                if confirmed:
                    break
            require(frame is not None, "no usable briefing frame before drop confirmation")
        else:
            label = self.text(self.capture("briefing"))
            difficulty(d.probe.board()["sel_difficulty"], label)
            self.report.update(difficulty=12, briefing=label)
        self.board_state()
        require(d.view().get("drop") == 0, "drop already confirmed before visible input")
        self.action_route("confirm_drop", [{"keys": ["ENTER"]}])
        wait_for(self.check, lambda: d.view().get("drop") == 1, 15, "visible drop confirmation")
        self.board_state()

    def select_standard_d12_mission(self):
        from hd2h.mission import mission_fixture, open_missions
        d = self.driver
        if not getattr(self, "ui", None):
            d.select(12, planet=self.opts.planet, faction="automaton", mission_pick=self.opts.mission_pick)
            return
        # Prefer standard 40-minute full-orbit missions (Destroy Command Bunkers, Launch ICBM,
        # Sabotage Air/Supply Bases, Geological Survey, Emergency Evacuation) over stealth
        # Commando missions (where the Star Destroyer leaves low orbit 60s after drop) or short Blitz/Eradicate maps.
        standard_titles = {
            0x86D0F227,  # DESTROY COMMAND BUNKERS
            0x26640928, 0x6CCEAEFC, 0xA954D7AA, 0xCFB6FA4B,  # LAUNCH ICBM
            0x4AD1B9D0,  # SABOTAGE AIR BASE
            0xD9FBA5DD,  # SABOTAGE SUPPLY BASES
            0x9B9EF7BD, 0xBA443AB9, 0xDE785413,  # CONDUCT GEOLOGICAL SURVEY
            0x089D9BC4, 0x3C8D8F68,  # EMERGENCY EVACUATION
        }
        chosen = None
        try:
            board = d.probe.board()
            index = board["active_op_index"] if board.get("active_op") else None
            d.focus(board, self.opts.planet)
            opened = open_missions(d.probe.operations(), d.probe.mission_record, self.opts.planet, 12, index)
            cat = [mission_fixture(op, rec, d.probe.mission_tags(rec["type"])) for op, rec in opened]
            table = (d.probe.offsets.tables or {}).get("mission_definitions")
            scored = []
            for fix in cat:
                mtype = fix.get("mission_type", -1)
                rtags = list(fix.get("region_tags") or [])
                # Exclude Automaton megacity operations (types 35-40 / tag [3]) and stealth
                # Commando modes (types 41-45, where the Star Destroyer leaves low orbit after 60s).
                if mtype in range(35, 46) or rtags == [3]:
                    continue
                if table and 0 <= mtype < 512:
                    try:
                        raw = d.probe.read(d.probe.base + table[0] + table[1] * mtype, table[1])
                        words32 = set(struct.unpack(f"<{table[1] // 4}I", raw))
                        hits = words32 & standard_titles
                        if hits:
                            tag_prio = 0 if rtags == [1] else (1 if 1 in rtags else 2)
                            # Prefer open Geological Survey / ICBM / Supply / Evac over roof-turret Command Bunkers.
                            title_prio = 2 if 0x86D0F227 in hits else (1 if 0x4AD1B9D0 in hits else 0)
                            scored.append(((tag_prio, title_prio), fix))
                    except Exception:
                        continue
            pick_idx = max(0, int(self.opts.mission_pick or 0))
            if scored:
                scored.sort(key=lambda pair: pair[0])
                chosen = scored[pick_idx % len(scored)][1]
            else:
                wilderness = [f for f in cat if f.get("mission_type") not in range(35, 46)
                              and list(f.get("region_tags") or []) != [3]]
                fallback = wilderness or [f for f in cat if f.get("mission_type") not in range(41, 46)]
                if fallback:
                    chosen = fallback[pick_idx % len(fallback)]
            self.event("mission_candidates", total=len(cat), scored=len(scored), chosen=chosen)
        except Exception as exc:
            self.event("mission_candidates_error", error=str(exc))
            chosen = None
        if chosen is not None:
            d.select(12, planet=self.opts.planet, faction="automaton", fixture=chosen)
        else:
            d.select(12, planet=self.opts.planet, faction="automaton", mission_pick=max(1, int(self.opts.mission_pick or 0)))

    def deploy(self, walker="scout", *, quick=False):
        from hd2h import mission
        self.check()
        self.private()
        d = self.driver
        require(d.view()["state"] == 3 and not d.view().get("menu"), "need idle ship")
        if self.soaking:
            wait_for(self.check, lambda: (v := self.ctrl.call("inspect")).get("state") == 3
                     and v.get("life") == 3 and v.get("avatar") and v.get("position"), 30, "ship control")
            _, fwd = self.ship_pos()
            self.ship_yaw = math.degrees(math.atan2(fwd[0], fwd[1])) if fwd else 0.0
        self.select_standard_d12_mission()
        self.check()
        if not self.soaking:
            self.capture("carousel")
        self.visible_briefing()
        self.prep(walker=walker, quick=quick)
        if self.soaking:
            landings = len(rows(self.log(CHAOS), "CHAOS_LANDING:"))
            builds = self.log(DOUBLED).count("mission build before=")
        with nullcontext() if self.soaking else self.during("hellpod", period=.38):
            d.launch(ready=self.ready)
            if self.soaking:
                def controlled():
                    view = d.view()
                    if mission.in_control(view) and view["control"].get("avatar"):
                        return view
                view = wait_for(self.check, controlled, 180, "D12 control")
            else:
                d.wait_control()
        require(self.cursor and self.cursor.read(), "no accepted ordinary mission start")
        if not self.soaking:
            view = d.view()
        require(mission.in_control(view) and view["mission_type"] is not None, "no control after drop")
        self.report.update(landedNs=time.perf_counter_ns(), runtime=view["mission_type"])
        self.report["avatar"] = view["control"]["avatar"]
        import psutil
        self.report["renderer"] = renderer(psutil.Process(self.pid))
        if not self.soaking:
            self.capture("landed")
        self.private()
        if self.soaking:
            landing = wait_for(self.check, lambda: rows(self.log(CHAOS), "CHAOS_LANDING:")[landings:],
                               45, "new Chaos landing")
            require(len(landing) == 1 and landing[0]["host"] == "1" and landing[0]["native_faction"] == "0",
                    "not a hosted Automaton drop")
            text = self.log(DOUBLED)
            require(text.count("mission build before=") > builds, "missing new mission build")
            self.report["picks"] = doubled_loadout(text, self.report["slots"])
            self._last_alive_avatar = self.report["avatar"]
            self.observe_life({"avatar": self.report["avatar"]}, alive=True)
            return
        wait_for(self.check, lambda: rows(self.log(CHAOS), "CHAOS_LANDING:"), 45, "Chaos landing")
        require(rows(self.log(CHAOS), "CHAOS_LANDING:")[-1]["native_faction"] == "0", "not an Automaton drop")
        # Step off the elevated open Hellpod cap onto level ground so upward camera tilts never clip into the pod rim.
        self.act(keys=("W", "SHIFT"), seconds=1.2)
        st_land = self.view()
        self._last_alive_avatar = (st_land or {}).get("avatar", self.report.get("avatar"))
        if st_land and world_position(st_land.get("position")):
            self._drop_pos = list(st_land["position"])
        if quick:
            return
        # Clear any immediate melee-range spawn threat before tilting up for the 12-frame sky sweep.
        for _ in range(3):
            st_drop = self.view()
            if not st_drop:
                break
            close_drop = [t for t in live_targets(st_drop) if t["distance"] < 14.0]
            if not close_drop:
                break
            tx, ty, tz = close_drop[0]["position"]
            if self.aim([tx, ty, tz + .85]):
                self.act(mouse="left", seconds=.75, keys=("S",))
            else:
                self.act(keys=("W", "SHIFT"), seconds=1.1)
        self.wait_alive()
        # Sweep mid-elevation and zenith rings overhead beneath orbital hulls before returning to a level bore.
        self.act(dy=-1050, seconds=.28)
        for _ in range(6):
            self.capture("sky")
            self.act(dx=1430, seconds=.24)
        self.act(dy=-750, seconds=.24)
        for _ in range(6):
            self.capture("sky")
            self.act(dx=1430, seconds=.24)
        self.act(dy=900, seconds=.24)
        self.act(dy=900, seconds=.24)
        self.capture("surface")

    _ENTITY_LOCATOR_LUA = "\n".join([
        "local cfg, wanted, max_dist, need_hp = ...",
        "local ok, out = pcall(function()",
        "  local ffi = require('ffi')",
        "  local process = ffi.C.GetCurrentProcess()",
        "  local function mread(at, size)",
        "    if not at or at < 65536 or at >= 2^47 then error('bad addr') end",
        "    local buf = ffi.new('uint8_t[?]', size)",
        "    local got = ffi.new('size_t[1]')",
        "    if ffi.C.ReadProcessMemory(process, ffi.cast('void*', at), buf, size, got) == 0 or tonumber(got[0]) ~= size then",
        "      error('unreadable')",
        "    end",
        "    return buf",
        "  end",
        "  local function u32(at) return tonumber(ffi.cast('uint32_t*', mread(at, 4))[0]) end",
        "  local function i32(at) return tonumber(ffi.cast('int32_t*', mread(at, 4))[0]) end",
        "  local function ptr(at) return tonumber(ffi.cast('uint64_t*', mread(at, 8))[0]) end",
        "  local function floats(at)",
        "    local f = ffi.new('float[16]')",
        "    ffi.copy(f, mread(at, 64), 64)",
        "    return f",
        "  end",
        "  local function hash(header, key, limit)",
        "    limit = limit or 1048576",
        "    local buckets, capacity, empty, mult = ptr(header), u32(header + 8), u32(header + 12), u32(header + 16)",
        "    if not (capacity > 0 and capacity <= limit) then return nil end",
        "    local start = tonumber(ffi.cast('uint32_t', ffi.new('uint64_t', key) * mult))",
        "    for j = 0, math.min(capacity, 4096) - 1 do",
        "      local at = buckets + 8 * ((start + j) % capacity)",
        "      local found = u32(at)",
        "      if found == key then",
        "        local val = u32(at + 4)",
        "        if val ~= 0xffffffff then return val end",
        "        return nil",
        "      end",
        "      if found == empty then return nil end",
        "    end",
        "    return nil",
        "  end",
        "  local game_g = ptr(cfg.game + 0x3326340)",
        "  if u32(game_g + 0xac21c) ~= 4 then return {} end",
        "  local players = ptr(cfg.game + 0x3326468)",
        "  if u32(players + 0x2e0) ~= 3 then return {} end",
        "  local net = u32(players + 0x3a8)",
        "  if net == 0x7fff then return {} end",
        "  local em = ptr(cfg.game + 0x346bf98)",
        "  local layout = cfg.entity_layout",
        "  local cap, rec_off = layout.capacity, layout.records_offset",
        "  local av_i = hash(em + 0xf22ec8, net)",
        "  if not av_i or av_i >= cap then return {} end",
        "  local av_unit = u32(em + rec_off + 24 * av_i + 12)",
        "  local unit_pin = cfg.pins.unit",
        "  local lookup = ffi.cast('uintptr_t (*)(uint32_t)', cfg[unit_pin[1]] + unit_pin[2])",
        "  local function world_pos(uref)",
        "    if not uref or uref == 0 then return nil end",
        "    local obj = tonumber(lookup(uref))",
        "    if not obj or obj == 0 then return nil end",
        "    if ptr(obj + 0x78) ~= 0 then",
        "      local m = floats(ptr(obj + 0x88))",
        "      return {m[12], m[13], m[14]}, {m[4], m[5], m[6]}",
        "    end",
        "    local lp = floats(ptr(obj + 0x80))",
        "    return {lp[9], lp[10], lp[11]}, {lp[3], lp[4], lp[5]}",
        "  end",
        "  local ppos = world_pos(av_unit)",
        "  if not (ppos and ppos[1] and ppos[2] and ppos[3]) then return {} end",
        "  local health, h_count, h_records, h_max_records",
        "  if need_hp then",
        "    health = ptr(cfg.game + 0x3326688)",
        "    h_count = u32(health + 0x1020)",
        "    if h_count > 65536 then return {} end",
        "    h_records = ptr(health + 0x1058)",
        "    h_max_records = ptr(health + 0x1060)",
        "  end",
        "  local wanted_hi = {}",
        "  for res_hex, _ in pairs(wanted) do",
        "    local hi_num = tonumber(res_hex:sub(1, 8), 16)",
        "    if hi_num then wanted_hi[hi_num] = true end",
        "  end",
        "  local raw = mread(em + rec_off, 24 * cap)",
        "  local u32s = ffi.cast('uint32_t*', raw)",
        "  local rows = {}",
        "  for i = 0, cap - 1 do",
        "    local hi = tonumber(u32s[i * 6 + 1])",
        "    if wanted_hi[hi] then",
        "      local lo = tonumber(u32s[i * 6])",
        "      local res = string.format('%08x%08x', hi, lo)",
        "      if wanted[res] then",
        "        local eid = tonumber(u32s[i * 6 + 2])",
        "        local uref = tonumber(u32s[i * 6 + 3])",
        "        if eid > 0 and uref > 0 and hash(em + 0xf1aeb0, eid) == i then",
        "          local alive_ok = true",
        "          local cur_hp, max_hp = nil, nil",
        "          if need_hp then",
        "            local hi_i = hash(health + 0x1030, eid)",
        "            if not hi_i or hi_i >= h_count then",
        "              alive_ok = false",
        "            else",
        "              local rec = h_records + 0x1b8 * hi_i",
        "              cur_hp = i32(rec + 0x14)",
        "              max_hp = i32(h_max_records + 0x1c * hi_i + 0x14)",
        "              alive_ok = (cur_hp > 0 and u32(rec + 0x19c) < 2)",
        "            end",
        "          end",
        "          if alive_ok then",
        "            local ok_p, pos, fwd = pcall(world_pos, uref)",
        "            if ok_p and pos and pos[1] and pos[2] and pos[3] then",
        "              local dx, dy, dz = pos[1] - ppos[1], pos[2] - ppos[2], pos[3] - ppos[3]",
        "              local dist = math.sqrt(dx * dx + dy * dy + dz * dz)",
        "              if dist < max_dist then",
        "                rows[#rows + 1] = {entity = eid, resource = res, position = pos, forward = fwd, distance = dist, hp = cur_hp, max_hp = max_hp}",
        "              end",
        "            end",
        "          end",
        "        end",
        "      end",
        "    end",
        "  end",
        "  table.sort(rows, function(a, b) return a.distance < b.distance end)",
        "  return rows",
        "end)",
        "if not ok or type(out) ~= 'table' then return {} end",
        "return out",
    ])

    _HOSTILE_LOCATOR_LUA = "\n".join([
        "local cfg, avatar_eid, own_mask, max_dist = ...",
        "local ok, out = pcall(function()",
        "  local ffi, bit = require('ffi'), require('bit')",
        "  local process = ffi.C.GetCurrentProcess()",
        "  local function mread(at, size)",
        "    if not at or at < 65536 or at >= 2^47 then error('bad addr') end",
        "    local buf = ffi.new('uint8_t[?]', size)",
        "    local got = ffi.new('size_t[1]')",
        "    if ffi.C.ReadProcessMemory(process, ffi.cast('void*', at), buf, size, got) == 0 or tonumber(got[0]) ~= size then",
        "      error('unreadable')",
        "    end",
        "    return buf",
        "  end",
        "  local function u32(at) return tonumber(ffi.cast('uint32_t*', mread(at, 4))[0]) end",
        "  local function i32(at) return tonumber(ffi.cast('int32_t*', mread(at, 4))[0]) end",
        "  local function ptr(at) return tonumber(ffi.cast('uint64_t*', mread(at, 8))[0]) end",
        "  local function floats(at)",
        "    local f = ffi.new('float[16]')",
        "    ffi.copy(f, mread(at, 64), 64)",
        "    return f",
        "  end",
        "  local function hash(header, key, limit)",
        "    limit = limit or 1048576",
        "    local buckets, capacity, empty, mult = ptr(header), u32(header + 8), u32(header + 12), u32(header + 16)",
        "    if not (capacity > 0 and capacity <= limit) then return nil end",
        "    local start = tonumber(ffi.cast('uint32_t', ffi.new('uint64_t', key) * mult))",
        "    for j = 0, math.min(capacity, 4096) - 1 do",
        "      local at = buckets + 8 * ((start + j) % capacity)",
        "      local found = u32(at)",
        "      if found == key then",
        "        local val = u32(at + 4)",
        "        if val ~= 0xffffffff then return val end",
        "        return nil",
        "      end",
        "      if found == empty then return nil end",
        "    end",
        "    return nil",
        "  end",
        "  local game_g = ptr(cfg.game + 0x3326340)",
        "  if u32(game_g + 0xac21c) ~= 4 then return {} end",
        "  local players = ptr(cfg.game + 0x3326468)",
        "  if u32(players + 0x2e0) ~= 3 then return {} end",
        "  local net = u32(players + 0x3a8)",
        "  if net == 0x7fff then return {} end",
        "  local em = ptr(cfg.game + 0x346bf98)",
        "  local layout = cfg.entity_layout",
        "  local av_i = hash(em + 0xf22ec8, net)",
        "  if not av_i or av_i >= layout.capacity then return {} end",
        "  local av_unit = u32(em + layout.records_offset + 24 * av_i + 12)",
        "  local unit_pin = cfg.pins.unit",
        "  local lookup = ffi.cast('uintptr_t (*)(uint32_t)', cfg[unit_pin[1]] + unit_pin[2])",
        "  local function world_pos(uref)",
        "    if not uref or uref == 0 then return nil end",
        "    local obj = tonumber(lookup(uref))",
        "    if not obj or obj == 0 then return nil end",
        "    if ptr(obj + 0x78) ~= 0 then",
        "      local m = floats(ptr(obj + 0x88))",
        "      return {m[12], m[13], m[14]}",
        "    end",
        "    local lp = floats(ptr(obj + 0x80))",
        "    return {lp[9], lp[10], lp[11]}",
        "  end",
        "  local ppos = world_pos(av_unit)",
        "  if not (ppos and ppos[1] and ppos[2] and ppos[3]) then return {} end",
        "  local factions = ptr(cfg.game + 0x3326cb8)",
        "  local fc = u32(factions + 0x12040)",
        "  if fc > 65536 then return {} end",
        "  local masks = ptr(factions + 0x12078)",
        "  if not own_mask or own_mask == 0 then",
        "    local own = hash(factions + 0x12050, avatar_eid)",
        "    if not own or own >= fc then return {} end",
        "    own_mask = u32(masks + 4 * own)",
        "  end",
        "  if not own_mask or own_mask == 0 then return {} end",
        "  local health = ptr(cfg.game + 0x3326688)",
        "  local h_count = u32(health + 0x1020)",
        "  if h_count > 65536 then return {} end",
        "  local descriptors = ptr(health + 0x1048)",
        "  local h_records = ptr(health + 0x1058)",
        "  local rows = {}",
        "  for i = 0, h_count - 1 do",
        "    local desc = ptr(descriptors + 8 * i)",
        "    local eid = u32(desc + 8)",
        "    if eid > 0 and eid ~= avatar_eid then",
        "      local fi = hash(factions + 0x12050, eid)",
        "      if fi and fi < fc then",
        "        local mask = u32(masks + 4 * fi)",
        "        if mask ~= 0 and bit.band(mask, own_mask) == 0 then",
        "          local hi = hash(health + 0x1030, eid)",
        "          if hi and hi < h_count then",
        "            local rec = h_records + 0x1b8 * hi",
        "            if i32(rec + 0x14) > 0 and u32(rec + 0x19c) < 2 then",
        "              local ok_p, pos = pcall(world_pos, u32(desc + 12))",
        "              if ok_p and pos and pos[1] and pos[2] and pos[3] then",
        "                local dx, dy, dz = pos[1] - ppos[1], pos[2] - ppos[2], pos[3] - ppos[3]",
        "                local dist = math.sqrt(dx * dx + dy * dy + dz * dz)",
        "                if dist < max_dist then",
        "                  rows[#rows + 1] = {entity = eid, position = pos, distance = dist}",
        "                end",
        "              end",
        "            end",
        "          end",
        "        end",
        "      end",
        "    end",
        "  end",
        "  table.sort(rows, function(a, b) return a.distance < b.distance end)",
        "  return rows",
        "end)",
        "if not ok or type(out) ~= 'table' then return {} end",
        "return out",
    ])

    def _locate_distant_hostiles(self, view=None, *, max_distance=350.0):
        """Read-only HfHealthManager + faction-mask census beyond tactical()'s 60m sphere."""
        ctrl = getattr(self, "ctrl", None)
        cfg = getattr(ctrl, "config", None)
        mailbox = getattr(ctrl, "mailbox", None)
        if not getattr(self, "ui", None) or not isinstance(cfg, dict) or mailbox is None:
            return []
        avatar_eid = int((view or {}).get("avatar") or 0)
        own_mask = int((view or {}).get("player_mask") or 0)
        if avatar_eid <= 0:
            return []
        try:
            from hd2h.controls import lua_value
            src = "local fn=assert(loadstring(%s)); return fn(%s,%s,%s,%s)" % (
                lua_value(self._HOSTILE_LOCATOR_LUA),
                lua_value(cfg),
                lua_value(avatar_eid),
                lua_value(own_mask),
                lua_value(float(max_distance)),
            )
            res = mailbox.call(src, timeout=8)[0]
            if res == {} or not isinstance(res, list):
                return []
            return [r for r in res if isinstance(r, dict) and entity_id(r.get("entity"))
                    and world_position(r.get("position"))]
        except Exception:
            return []

    def _locate_entity_resources(self, resources, *, max_distance=80.0, require_living_health=False):
        """Read-only EntityManager locator for hulls omitted by HfHealthManager (e.g. Warp Ships) and distant patrols."""
        ctrl = getattr(self, "ctrl", None)
        cfg = getattr(ctrl, "config", None)
        mailbox = getattr(ctrl, "mailbox", None)
        if not getattr(self, "ui", None) or not isinstance(cfg, dict) or mailbox is None or not resources:
            return []
        try:
            from hd2h.controls import lua_value
            wanted_map = {str(r).lower(): True for r in resources if str(r)}
            src = "local fn=assert(loadstring(%s)); return fn(%s,%s,%s,%s)" % (
                lua_value(self._ENTITY_LOCATOR_LUA),
                lua_value(cfg),
                lua_value(wanted_map),
                lua_value(float(max_distance)),
                lua_value(bool(require_living_health)),
            )
            res = mailbox.call(src, timeout=8)[0]
            if res == {} or not isinstance(res, list):
                return []
            return [r for r in res if isinstance(r, dict) and entity_id(r.get("entity"))
                    and world_position(r.get("position"))]
        except Exception:
            return []

    def nearby(self):
        self.check()
        try:
            data = self.ctrl.call("nearby")
        except Exception as exc:
            if getattr(self, "ui", None) and any(
                msg in str(exc).lower()
                for msg in (
                    "not alive",
                    "not in control",
                    "no local player",
                    "avatar is still spawning",
                    "local avatar is absent",
                    "avatar is not registered",
                    "avatar controller is absent",
                    "cutscene is active",
                    "unit is absent",
                )
            ):
                return []
            raise
        if data == {}:
            data = []
        require(isinstance(data, list), "no nearby entity readback")
        if getattr(self, "ui", None):
            # Carrier dropship hulls (e.g. Illuminate Warp Ship 74e2285c01da4f71) reside in EntityManager
            # without an HfHealthManager descriptor; merge live airborne carriers within the same 80m sphere.
            carriers = self._locate_entity_resources(CARRIER_SHIPS, max_distance=80.0, require_living_health=False)
            if carriers:
                existing_ids = {r.get("entity") for r in data}
                added = [c for c in carriers if c["entity"] not in existing_ids]
                if added:
                    data = sorted([*data, *added], key=lambda r: r.get("distance", 0.0))
        return data

    def wait_alive(self, timeout=45):
        if not getattr(self, "ui", None):
            return self.view()
        st = self.view()
        if st:
            if getattr(self, "_last_alive_avatar", None) is None:
                self._last_alive_avatar = st["avatar"]
            return st
        st = wait_for(self.check, self.view, timeout, "player respawn and control", .4)
        if st["avatar"] != getattr(self, "_last_alive_avatar", None):
            self._last_alive_avatar = st["avatar"]
            self._total_respawns = int(getattr(self, "_total_respawns", 0)) + 1
            self.event("respawned", avatar=st["avatar"], position=st.get("position"))
            self.act(keys=("W", "SHIFT"), seconds=1.1)
        return st

    def view(self):
        self.check()
        view = self.ctrl.call("tactical")
        if view.get("ready") and not {"life", "avatar", "stratagems"} <= view.keys():
            observed = self.ctrl.call("inspect")
            require(observed["state"] == view["state"] and observed["avatar"] == view.get("avatar", observed["avatar"]),
                    "tactical and inspected avatars disagree")
            view = {**observed, **view}
        alive = active_view(view)
        if self.soaking:
            self.observe_life(view, alive=alive)
        if alive:
            require(view["stratagems"] == self.report["slots"]
                    and self.driver.view()["mission_type"] == self.report["runtime"], "changed loadout or mission")
            return view
        return None

    def aim(self, position):
        from mission_driver import aim_at
        self.check()
        return aim_at(self.ctrl, self.input, position)

    def auto_stim(self, state=None):
        if not getattr(self, "ui", None):
            return
        st = state or self.view()
        if not st:
            return
        hp = st.get("health") or {}
        if (0 < hp.get("current", 0) < 0.78 * hp.get("maximum", 100)
                and time.monotonic() - getattr(self, "_last_stim_t", 0.0) > 3.8):
            self._last_stim_t = time.monotonic()
            self.key("V", .16)

    def approach(self, row, radius, *, steps=26):
        from mission_driver import face_waypoint
        anchor_xy = None
        anchor_step = 0
        sidesteps = 0
        for step in range(steps):
            state = self.view()
            if not state:
                if getattr(self, "ui", None):
                    state = self.wait_alive()
                if not state:
                    return False
            self.auto_stim(state)
            cur_xy = state["position"][:2]
            dist = math.dist(cur_xy, row["position"][:2])
            if dist < radius:
                return True
            if getattr(self, "ui", None):
                has_real_cfg = isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict)
                if has_real_cfg and radius >= 18.0 and step >= 2:
                    if sum(1 for t in live_targets(state) if t["distance"] < 12.0) >= 2:
                        return False
                if anchor_xy is None:
                    anchor_xy = cur_xy
                    anchor_step = step
                elif step - anchor_step >= 3:
                    moved = math.dist(cur_xy, anchor_xy)
                    anchor_xy = cur_xy
                    anchor_step = step
                    if moved < 0.30:
                        if row["position"][2] > state["position"][2] + 0.60 and sidesteps == 0:
                            sidesteps += 1
                            self.act(keys=("W", "SPACE"), seconds=.65)
                            continue
                        # Colliding directly against the target's physical hull/pod cylinder counts as arrival.
                        if dist <= max(radius + 0.95, 2.85) and abs(row["position"][2] - state["position"][2]) <= 1.35:
                            return True
                        sidesteps += 1
                        if sidesteps > 3:
                            return False
                        lat = "A" if sidesteps % 2 else "D"
                        self.act(keys=(lat, "W", "SHIFT"), seconds=.6)
                        continue
            x, y = row["position"][:2]
            if face_waypoint(self.ctrl, self.input, x, y):
                has_real_cfg = isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict)
                move_keys = ("W", "SHIFT") if (getattr(self, "ui", None) and dist > 2.8) else ("W",)
                if has_real_cfg and getattr(self, "ui", None):
                    gap = dist - radius
                    step_sec = 1.25 if gap > 22.0 else (0.72 if gap > 9.0 else .38)
                else:
                    step_sec = .38
                self.act(keys=move_keys, seconds=step_sec)
        state_end = self.view()
        if getattr(self, "ui", None) and state_end:
            return math.dist(state_end["position"][:2], row["position"][:2]) <= max(radius + 0.85, 2.75)
        return False

    def trigger(self, label, button, seconds, *, evidence=True, aimed=False):
        """Sample while the actual foreground mouse button is physically held."""
        from concurrent.futures import ThreadPoolExecutor
        mark = {"weapon": label, "button": button}
        require(not aimed or button == "left", "aimed shot must use left trigger")
        fired = threading.Event()
        send = self.input._send

        def observe(value):
            flags = value.payload.mouse.flags if value.kind == 0 else 0
            press, release = (2, 4) if button == "left" else (8, 16)
            if flags & release:
                mark["upNs"] = time.perf_counter_ns()
            if aimed and flags & 16:
                mark["aimUpNs"] = time.perf_counter_ns()
            send(value)
            if aimed and flags & 8:
                mark["aimDownNs"] = time.perf_counter_ns()
            if flags & press:
                mark["downNs"] = time.perf_counter_ns()
                fired.set()

        self.input._send = observe
        try:
            with ThreadPoolExecutor(max_workers=1) as pool:
                if aimed:
                    task = pool.submit(self.input.fire, seconds=seconds, before_send=self.check)
                else:
                    task = pool.submit(self.input.perform, mouse=button, seconds=seconds)
                if not fired.wait(3):
                    task.result()
                    raise Blocked(f"no {button} trigger")
                if evidence:
                    while not task.done():
                        self.capture("laser" if label == "las98" else label)
                        time.sleep(.08)
                task.result()
        finally:
            self.input._send = send
        require(mark["upNs"]-mark["downNs"] >= (seconds-.08)*1e9, "interrupted trigger")
        if aimed:
            require(0 < mark.get("aimDownNs", 0) < mark["downNs"] < mark["upNs"] < mark.get("aimUpNs", 0),
                    "RMB did not span the entire trigger")
        if evidence:
            key = "laser" if label == "las98" else label
            frames = self.report["frames"].get(key, [])
            accepted = [r for r in frames if mark["downNs"] <= r["startNs"] < r["endNs"] <= mark["upNs"]]
            require(accepted, f"no in-trigger frame for {label}")
            if aimed:
                require(len({r["sha256"] for r in accepted if r.get("world") is True}) >= 2,
                        "no distinct mounted world frames under trigger")
            self.report["frames"][key] = accepted
            if aimed:
                self.report["frames"][key+"_muzzle"] = accepted
        if label in {"las98", "missile"}:
            self.report["weapons"].append(mark)
        self.event("trigger", **mark)
        return mark


    def stratagems_jammed(self):
        if not getattr(self, "ui", None):
            return False
        from hd2h import capture
        probe = self.dir / "jammer-probe.png"
        try:
            snap = capture.shoot(self.pid, probe)
            if snap.get("world") is True and probe.is_file():
                with Image.open(probe) as im:
                    return stratagems_jammed_image(im)
            return False
        finally:
            probe.unlink(missing_ok=True)

    def ensure_unjammed(self):
        """Exit any 150m Automaton Stratagem Jammer radius (up to 300m diameter chord) or wait out an Ion Storm."""
        if not self.stratagems_jammed():
            return
        from mission_driver import face_waypoint
        t0 = time.monotonic()
        st = self.wait_alive()
        px0, py0 = st["position"][:2] if st else (0.0, 0.0)
        foes = live_targets(st) if st else []
        if foes:
            fx = sum(t["position"][0] for t in foes[:4]) / min(4, len(foes))
            fy = sum(t["position"][1] for t in foes[:4]) / min(4, len(foes))
            heading = math.atan2(py0 - fy, px0 - fx)
        else:
            heading = math.atan2(-py0, -px0) if math.hypot(px0, py0) > 10.0 else 0.0
        self.event("jammer_detected", position=[px0, py0], heading=round(math.degrees(heading), 1))
        leg_steps = 0
        detours = 0
        last_xy = (px0, py0)
        window_xy = (px0, py0)
        window_step = 0
        while time.monotonic() - t0 < 130.0:
            st = self.wait_alive()
            if not self.stratagems_jammed():
                if st and world_position(st.get("position")):
                    self._drop_pos = list(st["position"])
                self.event("jammer_cleared", seconds=round(time.monotonic() - t0, 2),
                           position=st.get("position") if st else None)
                return
            self.auto_stim(st)
            cx, cy = st["position"][:2] if st else last_xy
            stalled_step = leg_steps > 0 and math.hypot(cx - last_xy[0], cy - last_xy[1]) < 2.1
            stalled_window = (leg_steps - window_step >= 3) and math.hypot(cx - window_xy[0], cy - window_xy[1]) < 8.5
            if leg_steps - window_step >= 3:
                window_xy = (cx, cy)
                window_step = leg_steps
            if stalled_step or stalled_window:
                detours += 1
                self.act(keys=("W", "SPACE"), seconds=.55)
                if math.hypot(cx, cy) > 255.0:
                    heading = math.atan2(-cy, -cx) + (0.72 if detours % 2 else -0.72)
                else:
                    heading += 1.13 if detours % 2 else -1.55
                window_xy = (cx, cy)
                window_step = leg_steps
            elif math.hypot(cx, cy) > 275.0 and (cx * math.cos(heading) + cy * math.sin(heading)) > 0:
                # Redirect inward along a tangent before hitting the outer mission boundary.
                heading = math.atan2(-cy, -cx) + 0.78
                window_xy = (cx, cy)
                window_step = leg_steps
            last_xy = (cx, cy)
            tx = cx + 40.0 * math.cos(heading)
            ty = cy + 40.0 * math.sin(heading)
            if face_waypoint(self.ctrl, self.input, tx, ty) or face_waypoint(self.ctrl, self.input, tx, ty):
                self.act(keys=("W", "SHIFT"), seconds=1.8)
            else:
                self.act(keys=("W", "SHIFT"), seconds=1.6)
            leg_steps += 1
        require(not self.stratagems_jammed(), "unable to clear Stratagem Jammer / Ion Storm within 130s")

    def throw(self, label):
        ground_dy = int(getattr(self, "_throw_ground_dy", 0) or 0)
        self._throw_ground_dy = 0
        self.check()
        pre_st = self.view() if (ground_dy and getattr(self, "ui", None)) else None
        pre_av = (pre_st or {}).get("avatar")
        pre_xy = list(pre_st["position"][:2]) if (pre_st and world_position(pre_st.get("position"))) else None
        self.wait_alive()
        self.ensure_unjammed()
        if getattr(self, "ui", None):
            # Stand up out of prone if a nearby blast wave ragdolled the avatar before dialing.
            self.act(keys=("W", "SHIFT"), seconds=.2)
            if ground_dy:
                post_st = self.view()
                moved_or_respawned = (
                    pre_av is None
                    or not post_st
                    or post_st.get("avatar") != pre_av
                    or (pre_xy is not None and world_position(post_st.get("position"))
                        and math.dist(post_st["position"][:2], pre_xy) > 5.0)
                )
                if moved_or_respawned:
                    self.act(dy=ground_dy, seconds=.14)
        before = {r["entity"] for r in self.nearby()}
        code = self.route.get("dials", {}).get(label, DIALS[label])
        require(re.fullmatch("[WASD]{3,12}", code), "invalid directional code")
        self.dial.stratagem(code, throw=False)
        time.sleep(.32)
        self.input.point(640, 360)
        self.input.perform(mouse="left", seconds=.45)
        self.report["callins"].append({"label": label, "code": code, "ns": time.perf_counter_ns()})
        self.event("call", label=label, code=code)
        return before

    def deliver(self, kind, *, capture_lambda=True):
        expected = "EXO-45" if kind == "scout" else "EXO-49"
        st_del = self.wait_alive()
        self.auto_stim(st_del)
        if getattr(self, "ui", None) and capture_lambda and st_del:
            hot = [t for t in live_targets(st_del) if t["distance"] < 30.0]
            if len(hot) >= 2:
                from mission_driver import face_waypoint
                hx = sum(t["position"][0] for t in hot) / len(hot)
                hy = sum(t["position"][1] for t in hot) / len(hot)
                px, py = st_del["position"][:2]
                ang = math.atan2(py - hy, px - hx)
                if face_waypoint(self.ctrl, self.input, px + 30.0 * math.cos(ang), py + 30.0 * math.sin(ang)):
                    for _ in range(3):
                        self.act(keys=("W", "SHIFT"), seconds=1.6)
                st_del = self.wait_alive()
        if getattr(self, "ui", None) and st_del and st_del.get("targets"):
            close_del = [t for t in live_targets(st_del) if t["distance"] < 14.5]
            if close_del:
                self.key("1", .16)
                for foe in close_del[:2]:
                    if self.aim([foe["position"][0], foe["position"][1], foe["position"][2] + .85]):
                        self.act(mouse="left", seconds=.95, keys=("S",))
                st_del = self.wait_alive()
        pitched_flat, st_del = self._pitch_flat_drop_ground(st_del, dy_pitch=620)
        origin_xy = list(st_del["position"][:2]) if (st_del and world_position(st_del.get("position"))) else None
        if not pitched_flat:
            self.act(dy=290 if getattr(self, "ui", None) else 110)
        self._throw_ground_dy = 480 if getattr(self, "ui", None) else 0
        prior = self.throw(kind)
        if getattr(self, "ui", None):
            time.sleep(.62)
        thrown_at = time.monotonic()
        retried_throw = False
        exo_resources = {res for res, ex in EXOS.items() if ex == expected}
        if getattr(self, "ui", None):
            self.act(keys=("S",), seconds=1.6)
            self.act(dy=-940 if pitched_flat else -710)
        else:
            self.act(dy=-500)
        end = time.monotonic() + (85 if getattr(self, "ui", None) else 55)
        candidates = []
        while time.monotonic() < end:
            if getattr(self, "ui", None):
                st_cur = self.view()
                if not st_cur:
                    st_cur = self.wait_alive()
                self.auto_stim(st_cur)
                if st_cur and st_cur.get("targets"):
                    defend_r = 8.0 if (capture_lambda and candidates) else (9.5 if capture_lambda else 11.0)
                    close_w = [t for t in live_targets(st_cur) if t["distance"] < defend_r]
                    if close_w:
                        self.key("1", .16)
                        fx, fy, fz = close_w[0]["position"]
                        if self.aim([fx, fy, fz + .85]):
                            self.act(mouse="left", seconds=.85, keys=("S",))
                        st_cur = self.view() or self.wait_alive()
                if st_cur and origin_xy and math.dist(st_cur["position"][:2], origin_xy) > 52.0:
                    far_exo = [r for r in self._locate_entity_resources(exo_resources, max_distance=200.0)
                               if r["entity"] not in prior]
                    back_pt = far_exo[0]["position"] if far_exo else [origin_xy[0], origin_xy[1], st_cur["position"][2]]
                    self.approach({"position": back_pt}, 28.0, steps=18)
            if self.mode == "empire" and kind == "scout" and capture_lambda:
                self.capture("lambda_cruise", "lambda_landing")
            else:
                self.capture("delivery")
            candidates = [r for r in self.nearby() if r["entity"] not in prior
                          and EXOS.get(r["resource"]) == expected and 0 < r["distance"] <= 95]
            require(len(candidates) <= 1, f"ambiguous {expected} delivery")
            if (getattr(self, "ui", None) and not candidates and not retried_throw
                    and time.monotonic() - thrown_at > 22.0):
                far_check = [r for r in self._locate_entity_resources(exo_resources, max_distance=200.0)
                             if r["entity"] not in prior]
                if far_check:
                    self.approach(far_check[0], 30.0, steps=20)
                    continue
                # A hit-flinch mid-dial can corrupt ASDWASS/ASDWASW into a shorter prefix (e.g. Smoke Strike)
                # without spending the walker cooldown; clear close threats and re-dial once.
                retried_throw = True
                st_re = self.wait_alive()
                if st_re and st_re.get("targets"):
                    close_re = [t for t in live_targets(st_re) if t["distance"] < 15.0]
                    if close_re:
                        self.key("1", .16)
                        for foe in close_re[:2]:
                            if self.aim([foe["position"][0], foe["position"][1], foe["position"][2] + .85]):
                                self.act(mouse="left", seconds=.95, keys=("S",))
                        st_re = self.wait_alive()
                if st_re and world_position(st_re.get("position")):
                    origin_xy = list(st_re["position"][:2])
                self.act(dy=290, seconds=.14)
                self.throw(kind)
                thrown_at = time.monotonic()
                self.act(keys=("S",), seconds=1.4)
                self.act(dy=-710, seconds=.18)
                continue
            if candidates:
                chassis = candidates[0]
                if getattr(self, "ui", None):
                    # Follow the descending shuttle until the walker touches down and uncouples on the ground.
                    prev_z = chassis["position"][2]
                    settled = 0
                    touch_deadline = time.monotonic() + 25.0
                    tick_n = 0
                    while time.monotonic() < touch_deadline:
                        time.sleep(.32)
                        tick_n += 1
                        if not self.view():
                            self.wait_alive()
                        if self.mode == "empire" and kind == "scout" and capture_lambda:
                            self.capture("lambda_cruise", "lambda_landing")
                        else:
                            self.capture("delivery")
                        cur = next((r for r in self.nearby() if r["entity"] == chassis["entity"]
                                    and EXOS.get(r["resource"]) == expected), None)
                        if not cur:
                            continue
                        st = self.view()
                        pz = st["position"][2] if st else cur["position"][2]
                        dz = abs(cur["position"][2] - prev_z)
                        prev_z = cur["position"][2]
                        chassis = cur
                        if tick_n % 3 == 0:
                            self.aim([*cur["position"][:2], cur["position"][2] + 1.5])
                        if cur["position"][2] <= pz + 4.2 and dz <= 0.16:
                            settled += 1
                            if settled >= 4:
                                time.sleep(1.1)
                                self.wait_alive()
                                chassis = next((r for r in self.nearby() if r["entity"] == chassis["entity"]
                                                and EXOS.get(r["resource"]) == expected), chassis)
                                break
                        else:
                            settled = 0
                self.wait_alive()
                if self.mode == "clones":
                    chassis["unitRef"] = walker_ref(self.driver.probe, self.ctrl.config["entity_layout"], chassis)
                    chassis["ns"] = time.perf_counter_ns()
                self.aim(chassis["position"])
                if self.mode == "empire" and kind == "scout" and capture_lambda:
                    self.burst(2.5, "lambda_landing")
                self.event("delivered", entity=chassis["entity"], resource=chassis["resource"],
                           unitRef=chassis.get("unitRef"), deliveryNs=chassis.get("ns"))
                self._last_walker_call_t = thrown_at
                self._walker_uses_called = int(getattr(self, "_walker_uses_called", 0)) + 1
                return chassis
            time.sleep(.18)
        raise Blocked(f"{expected} delivery not observed")

    def select_support_weapon(self):
        """Idempotently select Slot 3 (Support Weapon) via 1 -> 3 so pressing 3 never toggles back to Primary."""
        self.key("1", .22)
        time.sleep(.22)
        self.key("3", .34)
        time.sleep(.45)

    def verify_beam_equipped(self):
        if not getattr(self, "ui", None):
            return True
        from concurrent.futures import ThreadPoolExecutor
        from hd2h import capture
        self.select_support_weapon()
        pre_probe = self.dir / "beam-pre-probe.png"
        probe = self.dir / "beam-probe.png"
        pre_core = 0
        try:
            pre_snap = capture.shoot(self.pid, pre_probe)
            if pre_snap.get("world") is True and pre_probe.is_file():
                with Image.open(pre_probe) as im_pre:
                    pre_core = beam_core_pixels(im_pre)
        except Exception:
            pre_core = 0
        finally:
            pre_probe.unlink(missing_ok=True)
        matched = False
        with ThreadPoolExecutor(max_workers=1) as pool:
            # LAS-98 spins up for ~0.85s before igniting; hold 1.40s and require an ignited high-luminance core delta
            # over pre_core so green acid-planet sky/fog can never false-positive as an equipped beam cannon.
            fut = pool.submit(self.input.fire, seconds=1.40, before_send=self.check)
            time.sleep(.92)
            for _ in range(3):
                if fut.done():
                    break
                try:
                    snap = capture.shoot(self.pid, probe)
                    if snap.get("world") is True and probe.is_file():
                        with Image.open(probe) as im:
                            fire_core = beam_core_pixels(im)
                            if (fire_core >= 42 and (fire_core - pre_core) >= 32
                                    and emerald(im, (0.34, 0.28, 0.72, 0.68)) >= 12):
                                matched = True
                                break
                except Exception:
                    pass
                time.sleep(.14)
            fut.result()
        probe.unlink(missing_ok=True)
        if not matched and isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict):
            self._rifle_needs_reload = True
        return matched

    def recover_dropped_beam(self):
        if not getattr(self, "ui", None):
            return
        st = self.wait_alive()
        if not st or st["avatar"] == getattr(self, "_las98_avatar", st["avatar"]):
            if st and world_position(st.get("position")):
                self._las98_pos = list(st["position"])
            self.select_support_weapon()
            return
        if (time.monotonic() - getattr(self, "_las98_called_t", time.monotonic()) >= 482.0
                and isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict)):
            self.get_laser()
            return
        tries = getattr(self, "_las98_recover_tries", None)
        if tries is None:
            tries = Counter()
            self._las98_recover_tries = tries
        has_real_cfg = isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict)
        if tries[st["avatar"]] >= (1 if has_real_cfg else 2):
            self.select_support_weapon()
            return
        tries[st["avatar"]] += 1
        drop_pos = list(self._las98_pos) if world_position(getattr(self, "_las98_pos", None)) else None
        if drop_pos:
            self.approach({"position": drop_pos}, 1.5, steps=24)
            st_g = self.view()
            if st_g and st_g.get("targets"):
                close_g = [t for t in live_targets(st_g) if t["distance"] < 8.5]
                if close_g:
                    self.key("1", .16)
                    for foe in close_g[:2]:
                        if self.aim([foe["position"][0], foe["position"][1], foe["position"][2] + .85]):
                            self.act(mouse="left", seconds=.9, keys=("S",))
                    self._rifle_needs_reload = True
                    self.approach({"position": drop_pos}, 1.4, steps=10)
            if has_real_cfg:
                from mission_driver import face_waypoint
                for step_i in range(2):
                    if step_i > 0:
                        ang_s = math.pi
                        rad_s = 0.85
                        face_waypoint(
                            self.ctrl,
                            self.input,
                            drop_pos[0] + rad_s * math.cos(ang_s),
                            drop_pos[1] + rad_s * math.sin(ang_s),
                        )
                        self.act(keys=("W",), seconds=.24)
                    face_waypoint(self.ctrl, self.input, drop_pos[0], drop_pos[1]) or face_waypoint(
                        self.ctrl, self.input, drop_pos[0], drop_pos[1]
                    )
                    st_p = self.view()
                    cam_f = ((st_p or {}).get("camera") or {}).get("forward")
                    if cam_f and len(cam_f) == 3:
                        _, cp = self._bearing_vec(cam_f)
                        down_dy = max(-1800, min(1800, round((-52.0 - cp) / -0.042)))
                    else:
                        down_dy = 950
                    if down_dy != 0:
                        self.act(dy=down_dy, seconds=.14)
                    mid_dy = -420
                    restored_mid = False
                    try:
                        self.key("E", .45)
                        self.act(dy=mid_dy, seconds=.12)
                        restored_mid = True
                        self.key("E", .40)
                    finally:
                        undo_dy = max(-1800, min(1800, -(down_dy + (mid_dy if restored_mid else 0))))
                        if undo_dy != 0:
                            self.act(dy=undo_dy, seconds=.14)
                    if self.verify_beam_equipped():
                        self._rifle_needs_reload = False
                        st_now = self.view()
                        if st_now:
                            self._las98_avatar = st_now["avatar"]
                            if world_position(st_now.get("position")):
                                self._las98_pos = list(st_now["position"])
                        return
            else:
                self.act(dy=360, seconds=.14)
                try:
                    for step_i in range(6):
                        if step_i > 0:
                            self.act(dx=1400, seconds=.14)
                            self.act(keys=("W",), seconds=.25)
                        self.key("E", .55)
                        if self.verify_beam_equipped():
                            st_now = self.view()
                            if st_now:
                                self._las98_avatar = st_now["avatar"]
                                if world_position(st_now.get("position")):
                                    self._las98_pos = list(st_now["position"])
                            return
                finally:
                    self.act(dy=-360, seconds=.14)
        self.select_support_weapon()
        if isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict):
            # Ensure Slot-1 Service Rifle completes full empty-chamber bolt rack (~2.9s) after any verify_beam_equipped() probe fire.
            self.key("R", .2)
            time.sleep(3.1)
            self._rifle_needs_reload = False

    def _pitch_flat_drop_ground(self, st_cur, *, dy_pitch=620):
        if not (isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict)
                and st_cur and world_position(st_cur.get("position"))):
            return False, st_cur
        from mission_driver import face_waypoint
        for probe_i in range(6):
            p_a = self.view()
            if not p_a or not world_position(p_a.get("position")):
                break
            ax, ay, az = p_a["position"]
            if probe_i > 0:
                ang_p = probe_i * (math.pi / 3.0)
                face_waypoint(self.ctrl, self.input, ax + 14.0 * math.cos(ang_p), ay + 14.0 * math.sin(ang_p))
            # Sprint ~7-8m so pitching straight down drops the beacon ~2m inside the corridor with >=3.5m walkable
            # clearance on BOTH sides of the Hellpod (never flush against a boulder behind p_a).
            self.act(keys=("W", "SHIFT"), seconds=1.55)
            p_b = self.view()
            if p_b and world_position(p_b.get("position")):
                bx, by, bz = p_b["position"]
                if math.hypot(bx - ax, by - ay) >= 4.8 and abs(bz - az) <= 0.9:
                    if face_waypoint(self.ctrl, self.input, ax, ay):
                        self.act(dy=dy_pitch, seconds=.16)
                        return True, p_b
        return False, self.view() or st_cur

    def get_laser(self):
        from mission_driver import face_waypoint
        st0 = self.wait_alive()
        self.auto_stim(st0)
        if getattr(self, "ui", None) and st0:
            has_real_l = isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict)
            near_walker = next((r for r in self.nearby() if r["resource"] in EXOS and r["distance"] < (26.0 if has_real_l else 10.0)), None)
            if near_walker:
                wx0, wy0 = near_walker["position"][:2]
                px0, py0 = st0["position"][:2]
                dh0 = math.hypot(px0 - wx0, py0 - wy0)
                ux0, uy0 = ((px0 - wx0) / dh0, (py0 - wy0) / dh0) if dh0 > 0.2 else (1.0, 0.0)
                away_x = px0 + ux0 * 38.0
                away_y = py0 + uy0 * 38.0
                if face_waypoint(self.ctrl, self.input, away_x, away_y):
                    for _ in range(2 if has_real_l else 1):
                        self.act(keys=("W", "SHIFT"), seconds=1.9)
                st0 = self.wait_alive()
                self.auto_stim(st0)
        if getattr(self, "ui", None) and st0:
            hot = [t for t in live_targets(st0) if t["distance"] < 34.0]
            if len(hot) >= 2 and world_position(st0.get("position")):
                hx = sum(t["position"][0] for t in hot) / len(hot)
                hy = sum(t["position"][1] for t in hot) / len(hot)
                px, py = st0["position"][:2]
                ang = math.atan2(py - hy, px - hx)
                if face_waypoint(self.ctrl, self.input, px + 32.0 * math.cos(ang), py + 32.0 * math.sin(ang)):
                    for _ in range(3):
                        self.act(keys=("W", "SHIFT"), seconds=1.6)
                st0 = self.wait_alive()
                self.auto_stim(st0)
            if st0 and st0.get("targets"):
                close_l = [t for t in live_targets(st0) if t["distance"] < 14.5]
                if close_l:
                    self.key("1", .16)
                    for foe in close_l[:2]:
                        if self.aim([foe["position"][0], foe["position"][1], foe["position"][2] + .85]):
                            self.act(mouse="left", seconds=.95, keys=("S",))
                    st0 = self.wait_alive()
                    self.auto_stim(st0)
        try:
            self.capture("pickup")
        except Blocked:
            pass
        pitched_flat, st0 = self._pitch_flat_drop_ground(st0, dy_pitch=620)
        origin = list(st0["position"][:2]) if (st0 and world_position(st0.get("position"))) else None
        if not pitched_flat:
            self.act(dy=360 if getattr(self, "ui", None) else 130)
        self._throw_ground_dy = 520 if getattr(self, "ui", None) else 0
        seen_enemies: set[int] = (
            {t["entity"] for t in live_targets(st0) if entity_id(t.get("entity"))} if st0 else set()
        )
        old = self.throw("las98")
        if getattr(self, "ui", None):
            time.sleep(.62)
            self.act(keys=("S",), seconds=.85)
            if pitched_flat:
                self.act(dy=-420, seconds=.14)
        st_after_throw = self.view()
        if st_after_throw:
            seen_enemies.update(t["entity"] for t in live_targets(st_after_throw) if entity_id(t.get("entity")))
            if world_position(st_after_throw.get("position")):
                origin = list(st_after_throw["position"][:2])
        self._las98_called_t = time.monotonic()
        # Let the support-weapon Hellpod impact and telescope open while clearing melee-range hostiles.
        settle_until = time.monotonic() + 7.5
        while time.monotonic() < settle_until:
            st = self.view()
            if not st and getattr(self, "ui", None):
                st = self.wait_alive()
            if st:
                seen_enemies.update(t["entity"] for t in live_targets(st) if entity_id(t.get("entity")))
                self.auto_stim(st)
                close_foes = [t for t in live_targets(st) if t["distance"] < (18.0 if getattr(self, "ui", None) else 7.5)]
                if close_foes:
                    fx, fy, fz = close_foes[0]["position"]
                    if self.aim([fx, fy, fz + .85]):
                        self.act(mouse="left", seconds=.85)
                        continue
            time.sleep(.35)
        end = time.monotonic() + 125
        thrown_at = time.monotonic()
        retried_throw = False
        excluded_res = set(EXOS) | CARRIER_SHIPS | SHUTTLES
        attempts_by_id: Counter[int] = Counter()
        has_real_cfg = isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict)
        cardinal_angles = (0.0, math.pi, math.pi / 2.0, -math.pi / 2.0)
        full_angles = tuple(k * (math.pi / 4.0) for k in range(8)) if has_real_cfg else cardinal_angles
        while time.monotonic() < end:
            st_pre = self.wait_alive()
            if st_pre:
                seen_enemies.update(t["entity"] for t in live_targets(st_pre) if entity_id(t.get("entity")))
            if getattr(self, "ui", None):
                self.act(keys=("W", "SHIFT"), seconds=.18)
            if getattr(self, "ui", None) and origin and st_pre and math.dist(st_pre["position"][:2], origin) > 18.0:
                self.approach({"position": [origin[0], origin[1], st_pre["position"][2]]}, 6.0, steps=30)
            snap1 = {r["entity"]: r for r in self.nearby()
                     if r["entity"] not in old and r["entity"] not in seen_enemies and r["resource"] not in excluded_res}
            time.sleep(.45)
            st = self.wait_alive()
            if st:
                seen_enemies.update(t["entity"] for t in live_targets(st) if entity_id(t.get("entity")))
            nearby2 = self.nearby()
            enemy_ids = ({t["entity"] for t in identified_targets(live_targets(st), lambda: nearby2)} if st else set()) | seen_enemies
            seen_enemies.update(enemy_ids)
            stationary = []
            for r in nearby2:
                eid = r["entity"]
                if eid in old or eid in enemy_ids or r["resource"] in excluded_res or r["distance"] >= 30:
                    continue
                if origin and math.dist(r["position"][:2], origin) > 24.0:
                    continue
                prev = snap1.get(eid)
                if not prev or math.dist(r["position"][:2], prev["position"][:2]) > 0.18:
                    continue
                stationary.append(r)
            all_tried_once = bool(stationary) and all(attempts_by_id[r["entity"]] >= 1 for r in stationary)
            if (getattr(self, "ui", None) and (not stationary or all_tried_once) and not retried_throw
                    and time.monotonic() - thrown_at > 15.0):
                # Re-dial once without overwriting `old`, so if throw #1 was cancelled mid-dial throw #2 drops a fresh pod
                # (attempts == 0), while if throw #1 spent the 410s cooldown its pod stays eligible for more orbit passes.
                retried_throw = True
                st_re = self.wait_alive()
                if st_re and st_re.get("targets"):
                    for foe in [t for t in live_targets(st_re) if t["distance"] < 13.0][:2]:
                        if self.aim([foe["position"][0], foe["position"][1], foe["position"][2] + .85]):
                            self.act(mouse="left", seconds=.85, keys=("S",))
                    st_re = self.wait_alive()
                pitched_re, st_re = self._pitch_flat_drop_ground(st_re, dy_pitch=620)
                if st_re and world_position(st_re.get("position")):
                    origin = list(st_re["position"][:2])
                if not pitched_re:
                    self.act(dy=360, seconds=.14)
                self._throw_ground_dy = 520
                self.throw("las98")
                time.sleep(.62)
                if pitched_re:
                    self.act(keys=("S",), seconds=.85)
                    self.act(dy=-420, seconds=.14)
                st_re_after = self.view()
                if st_re_after and world_position(st_re_after.get("position")):
                    origin = list(st_re_after["position"][:2])
                thrown_at = time.monotonic()
                end = max(end, thrown_at + 55.0)
                time.sleep(6.5)
                continue
            live_hp_ids: set[int] = set()
            if has_real_cfg and stationary:
                live_hp_ids = {
                    r["entity"]
                    for r in self._locate_entity_resources(
                        {r["resource"] for r in stationary}, max_distance=35.0, require_living_health=True
                    )
                }
            sort_key = (lambda x: (attempts_by_id[x["entity"]],
                                   0 if (not live_hp_ids or x["entity"] in live_hp_ids) else 1,
                                   math.dist(x["position"][:2], origin) if origin else 0.0,
                                   x["distance"]))
            for item in sorted(stationary, key=sort_key)[:4]:
                st_cur = self.view()
                if st_cur:
                    seen_enemies.update(t["entity"] for t in live_targets(st_cur) if entity_id(t.get("entity")))
                    for foe in [t for t in live_targets(st_cur) if t["distance"] < 6.0][:1]:
                        if self.aim([foe["position"][0], foe["position"][1], foe["position"][2] + .8]):
                            self.act(mouse="left", seconds=.65)
                reached = self.approach(item, 2.35, steps=14)
                cur_probe = next((r for r in self.nearby() if r["entity"] == item["entity"]), None)
                if not reached and (not cur_probe or cur_probe["distance"] > 2.95):
                    continue
                st_ang = self.view()
                p_xy = st_ang["position"][:2] if st_ang else (item["position"][0] - 1.8, item["position"][1])
                ang0 = math.atan2(p_xy[1] - item["position"][1], p_xy[0] - item["position"][0])
                orbit_angles = cardinal_angles if attempts_by_id[item["entity"]] == 0 else full_angles
                for rot_idx, rot in enumerate(orbit_angles):
                    cur_item = next((r for r in self.nearby() if r["entity"] == item["entity"]), None)
                    if not cur_item:
                        break
                    if rot_idx > 0:
                        # Step tangentially around a 2.15m perimeter so we orbit cleanly around the Hellpod cylinder
                        # (instead of cutting straight through its center collider) to reach the weapon-rack face.
                        orbit_r = 2.15 if has_real_cfg else 1.45
                        wx = cur_item["position"][0] + orbit_r * math.cos(ang0 + rot)
                        wy = cur_item["position"][1] + orbit_r * math.sin(ang0 + rot)
                        for _ in range(5 if has_real_cfg else 4):
                            cs = self.view()
                            if not cs or math.hypot(cs["position"][0] - wx, cs["position"][1] - wy) < 0.65:
                                break
                            if face_waypoint(self.ctrl, self.input, wx, wy):
                                self.act(keys=("W", "SHIFT") if has_real_cfg else ("W",), seconds=.28)
                    cur_item = next((r for r in self.nearby() if r["entity"] == item["entity"]), cur_item)
                    ix, iy, iz = cur_item["position"]
                    if cur_item["distance"] < 3.6 or not self.aim([ix, iy, iz + .95]):
                        face_waypoint(self.ctrl, self.input, ix, iy)
                    cs_in = self.view()
                    need_climb = bool(has_real_cfg and cs_in and world_position(cs_in.get("position"))
                                      and iz > cs_in["position"][2] + 0.45)
                    self.act(keys=("W", "SPACE") if need_climb else ("W",), seconds=.38 if need_climb else .28)
                    if cur_item["distance"] >= 3.6:
                        self.aim([ix, iy, iz + .95])
                    else:
                        face_waypoint(self.ctrl, self.input, ix, iy)
                    try:
                        shot = self.capture("pickup")
                    except Blocked:
                        shot = None
                    ocr_txt = (self.text(shot) + " " + self.white_hud_text(shot)) if shot else ""
                    ocr_hit = bool(re.search(BEAM[self.mode], words(ocr_txt)))
                    before_ids = {r["entity"] for r in self.nearby() if r["entity"] not in old}
                    self.key("E", .65)
                    if has_real_cfg and item["entity"] in {r["entity"] for r in self.nearby() if r["entity"] not in old}:
                        # Elevated Hellpod tubes hold the weapon ~1.1m above the rim; sweep pitch slightly up and press E.
                        self.act(dy=-170, seconds=.12)
                        self.key("E", .55)
                        self.act(dy=170, seconds=.12)
                    self.select_support_weapon()
                    try:
                        self.capture("laser_equipped")
                    except Blocked:
                        pass
                    after_ids = {r["entity"] for r in self.nearby() if r["entity"] not in old}
                    picked = ocr_hit or (item["entity"] in before_ids and item["entity"] not in after_ids)
                    check_probe = picked or (rot_idx in (0, 2, 4, 6) if has_real_cfg else rot in (0.0, math.pi))
                    if check_probe and self.verify_beam_equipped():
                        self._las98_resource = cur_item.get("resource")
                        st_ok = self.view()
                        if st_ok:
                            self._las98_avatar = st_ok["avatar"]
                            self._las98_pos = list(st_ok["position"])
                        return
                attempts_by_id[item["entity"]] += 1
            time.sleep(.25)
        raise Blocked("Sustained Beam Cannon pickup never confirmed")

    def target(self):
        view = self.view()
        if view:
            for target in live_targets(view)[:3]:
                x, y, z = target["position"]
                if self.aim([x, y, z+.9]):
                    return target
        return None

    def seek_target(self, *, mounted_walker=False):
        if not getattr(self, "ui", None):
            return self.target()
        view = self.view()
        if not view:
            if not mounted_walker:
                view = self.wait_alive()
            if not view:
                return None
        foes = live_targets(view)
        if mounted_walker:
            foes = sorted(foes, key=lambda r: (0 if 11.0 <= r["distance"] <= 94.0 else 1, r["distance"]))
        for foe in foes[:6]:
            x, y, z = foe["position"]
            if self.aim([x, y, z + .9]):
                return foe
            if mounted_walker and self.mode == "empire" and 10.0 <= foe["distance"] <= 95.0:
                if self.aim_aerial([x, y, z + .9], tolerance=5.2, steps=3):
                    return foe
        if foes and mounted_walker and all(r["distance"] < 11.0 for r in foes):
            self.act(keys=("S",), seconds=1.1)
            return None
        if not foes:
            from mission_driver import face_waypoint
            px, py = view["position"][:2]
            prev_xy = getattr(self, "_seek_prev_xy", None)
            self._seek_prev_xy = (px, py)
            far_foes = self._locate_distant_hostiles(view, max_distance=350.0)
            if far_foes:
                tx, ty = far_foes[0]["position"][:2]
            else:
                step_n = int(getattr(self, "_seek_leg_step", 0))
                self._seek_leg_step = step_n + 1
                base_xy = (getattr(self, "_drop_pos", None) or [0.0, 0.0])[:2]
                leg_ang = ((step_n // 6) % 8) * (math.pi / 4.0)
                tx = float(base_xy[0]) + 95.0 * math.cos(leg_ang)
                ty = float(base_xy[1]) + 95.0 * math.sin(leg_ang)
                if math.hypot(px, py) > 155.0:
                    tx, ty = 0.0, 0.0
            if prev_xy is not None and math.hypot(px - prev_xy[0], py - prev_xy[1]) < 0.85:
                side_sign = -float(getattr(self, "_seek_side_sign", 1.0))
                self._seek_side_sign = side_sign
                self.act(keys=("S",), seconds=1.1)
                ang_away = math.atan2(ty - py, tx - px) + side_sign * 1.22
                face_waypoint(self.ctrl, self.input, px + 14.0 * math.cos(ang_away), py + 14.0 * math.sin(ang_away))
                self.act(keys=("W",) if mounted_walker else ("W", "SHIFT"), seconds=1.5)
                return None
            if face_waypoint(self.ctrl, self.input, tx, ty):
                self.act(keys=("W",) if mounted_walker else ("W", "SHIFT"), seconds=1.55)
            else:
                self.act(keys=("W",) if mounted_walker else ("W", "SHIFT"), seconds=1.35, dx=165)
        else:
            self._seek_prev_xy = None
        return None

    def board(self, vehicle):
        ref, exo = vehicle["entity"], vehicle["resource"]
        self.check()
        found = next((e for e in self.nearby() if e["entity"] == ref and e["resource"] == exo), None)
        if not getattr(self, "ui", None):
            require(found and self.approach(found, 3.5), "cannot reach walker")
            # Walk to the physical hatch, never infer boarding from proximity.
            require(self.aim([*found["position"][:2], found["position"][2]+1.6]), "walker hatch not targeted")
            frame = self.capture("before_board")
            prompt = self.text(frame)
            if self.mode == "clones":
                hatch_prompt(prompt)
                walker_ref(self.driver.probe, self.ctrl.config["entity_layout"], vehicle)
            start = self.log(CAMERA)
            begin, end = self.act(keys=("E",))
            hatch = dict(key="E", entity=ref, resource=exo, unitRef=vehicle.get("unitRef"), prompt=prompt,
                         png=frame.name, startNs=begin, endNs=end)
            self.event("interact", **hatch)
            if self.mode == "clones":
                samples = wait_for(self.check, lambda: rows(fresh_text(start, self.log(CAMERA)), "ECP_CAMERA AT-TE convergence"),
                                   14, "mounted camera profile")
                require(convergence(samples[-1], vehicle)[0] > begin, "convergence predates hatch interaction")
            else:
                marker = "to=walker_atst_scaled bypass_reason=active"
                wait_for(self.check, lambda: marker in fresh_text(start, self.log(CAMERA)), 14, "mounted camera profile")
            self.capture("mounted")
            return start, hatch
        from mission_driver import face_waypoint
        self.wait_alive()
        reached_walker = False
        for _ in range(4):
            self.wait_alive()
            found = next((e for e in self.nearby() if e["entity"] == ref and e["resource"] == exo), found)
            anchor = found if found else (vehicle if "position" in vehicle else None)
            require(anchor, "cannot reach walker")
            if found and found["distance"] < 1.9:
                self.act(keys=("S",), seconds=.75)
                found = next((e for e in self.nearby() if e["entity"] == ref and e["resource"] == exo), found)
                reached_walker = True
                break
            if self.approach(anchor, 2.7, steps=32):
                found = next((e for e in self.nearby() if e["entity"] == ref and e["resource"] == exo), found)
                if found:
                    reached_walker = True
                    break
        found = next((e for e in self.nearby() if e["entity"] == ref and e["resource"] == exo), found)
        require(found and (reached_walker or found["distance"] <= 3.6), "cannot reach walker")
        st_guard = self.view()
        if st_guard:
            for foe in [t for t in live_targets(st_guard) if t["distance"] < 6.5][:1]:
                if self.aim([foe["position"][0], foe["position"][1], foe["position"][2] + .85]):
                    self.act(mouse="left", seconds=.65)
        st0 = self.wait_alive()
        px0, py0 = st0["position"][:2] if st0 else (found["position"][0] - 2.4, found["position"][1])
        base_ang = math.atan2(py0 - found["position"][1], px0 - found["position"][0])
        frame = None
        prompt = ""
        matched_hatch = False
        dir_sign = 1.0
        # Walk tangentially around the walker from the avatar's live bearing (reversing direction if a wall/rock
        # blocks one side), then step 0.55s deep into <1.4m hatch range so the white diamond expands to [E].
        for step_idx in range(12):
            if not self.view():
                self.wait_alive()
                found = next((e for e in self.nearby() if e["entity"] == ref and e["resource"] == exo), found)
                self.approach(found, 2.6)
            st_cur = self.view()
            if st_cur:
                for foe in [t for t in live_targets(st_cur) if t["distance"] < 7.0][:1]:
                    if self.aim([foe["position"][0], foe["position"][1], foe["position"][2] + .85]):
                        self.act(mouse="left", seconds=.65)
            if step_idx > 0:
                found = next((e for e in self.nearby() if e["entity"] == ref and e["resource"] == exo), found)
                st_b = self.view()
                fx, fy = found["position"][:2]
                px_b, py_b = st_b["position"][:2] if st_b else (fx - 2.2, fy)
                cur_ang = math.atan2(py_b - fy, px_b - fx)
                if math.hypot(px_b - fx, py_b - fy) < 1.75:
                    self.act(keys=("S",), seconds=.35)
                    st_b = self.view() or st_b
                    if st_b:
                        px_b, py_b = st_b["position"][:2]
                        cur_ang = math.atan2(py_b - fy, px_b - fx)
                tang_ang = cur_ang + dir_sign * 0.85
                wx = fx + 2.75 * math.cos(tang_ang)
                wy = fy + 2.75 * math.sin(tang_ang)
                for _ in range(4):
                    cur_st = self.view()
                    if not cur_st or math.hypot(cur_st["position"][0] - wx, cur_st["position"][1] - wy) < 0.75:
                        break
                    if face_waypoint(self.ctrl, self.input, wx, wy):
                        climb = found["position"][2] > cur_st["position"][2] + 0.65
                        self.act(keys=("W", "SPACE") if climb else ("W", "SHIFT"), seconds=.45 if climb else .34)
                st_a = self.view()
                if st_a:
                    new_ang = math.atan2(st_a["position"][1] - fy, st_a["position"][0] - fx)
                    d_ang = (new_ang - cur_ang + math.pi) % (2.0 * math.pi) - math.pi
                    if abs(d_ang) < 0.18:
                        dir_sign = -dir_sign
            found = next((e for e in self.nearby() if e["entity"] == ref and e["resource"] == exo), found)
            face_waypoint(self.ctrl, self.input, found["position"][0], found["position"][1])
            st_step = self.view()
            if st_step and found["position"][2] > st_step["position"][2] + 0.65:
                self.act(keys=("W", "SPACE"), seconds=.58)
            else:
                self.act(keys=("W",), seconds=.52)
            found = next((e for e in self.nearby() if e["entity"] == ref and e["resource"] == exo), found)
            face_waypoint(self.ctrl, self.input, found["position"][0], found["position"][1])
            try:
                cand_frame = self.capture("before_board")
            except Blocked:
                # A dark canyon-wall shadow directly behind the walker legs can fail world_image() on one probe angle;
                # keep orbiting to a lit angle so hatch["png"] is always a world_image()-validated capture.
                continue
            frame = cand_frame
            prompt = self.text(frame)
            try:
                any_walker_hatch_prompt(prompt, self.mode)
                matched_hatch = True
                break
            except Blocked:
                hud_extra = self.white_hud_text(frame)
                if hud_extra:
                    combined = f"{prompt} {hud_extra}".strip()
                    try:
                        any_walker_hatch_prompt(combined, self.mode)
                        prompt = combined
                        matched_hatch = True
                        break
                    except Blocked:
                        pass
        require(frame is not None, "walker hatch not targeted")
        if self.mode == "clones":
            hatch_prompt(prompt)
            walker_ref(self.driver.probe, self.ctrl.config["entity_layout"], vehicle)
        start = self.log(CAMERA)
        begin, end = self.act(keys=("E",), seconds=.22)
        hatch = dict(key="E", entity=ref, resource=exo, unitRef=vehicle.get("unitRef"), prompt=prompt,
                     png=frame.name, startNs=begin, endNs=end)
        self.event("interact", **hatch)
        if self.mode == "clones":
            deadline_c = time.monotonic() + 3.8
            while time.monotonic() < deadline_c and not rows(
                    fresh_text(start, self.log(CAMERA)), "ECP_CAMERA AT-TE convergence"):
                time.sleep(.25)
            if not rows(fresh_text(start, self.log(CAMERA)), "ECP_CAMERA AT-TE convergence"):
                saved_prompt = prompt
                for retry_ang in (0.0, math.pi, math.pi / 2.0, -math.pi / 2.0, 3 * math.pi / 4.0, -3 * math.pi / 4.0):
                    self.wait_alive()
                    found = next((e for e in self.nearby() if e["entity"] == ref and e["resource"] == exo), found)
                    rx = found["position"][0] + 2.2 * math.cos(base_ang + retry_ang)
                    ry = found["position"][1] + 2.2 * math.sin(base_ang + retry_ang)
                    for _ in range(5):
                        cur_st = self.view()
                        if not cur_st or math.hypot(cur_st["position"][0] - rx, cur_st["position"][1] - ry) < 0.75:
                            break
                        if face_waypoint(self.ctrl, self.input, rx, ry):
                            climb_c = cur_st and found["position"][2] > cur_st["position"][2] + 0.65
                            self.act(keys=("W", "SPACE") if climb_c else ("W",), seconds=.48 if climb_c else .34)
                    found = next((e for e in self.nearby() if e["entity"] == ref and e["resource"] == exo), found)
                    face_waypoint(self.ctrl, self.input, found["position"][0], found["position"][1])
                    st_cret = self.view()
                    if st_cret and found["position"][2] > st_cret["position"][2] + 0.65:
                        self.act(keys=("W", "SPACE"), seconds=.58)
                    else:
                        self.act(keys=("W",), seconds=.52)
                    try:
                        retry_frame = self.capture("before_board")
                    except Blocked:
                        continue
                    cand_prompt = (self.text(retry_frame) + " " + self.white_hud_text(retry_frame)).strip()
                    try:
                        hatch_prompt(cand_prompt)
                        use_prompt = cand_prompt
                    except Blocked:
                        continue
                    walker_ref(self.driver.probe, self.ctrl.config["entity_layout"], vehicle)
                    start = self.log(CAMERA)
                    begin, end = self.act(keys=("E",), seconds=.26)
                    frame, prompt = retry_frame, use_prompt or saved_prompt
                    hatch = dict(key="E", entity=ref, resource=exo, unitRef=vehicle.get("unitRef"), prompt=prompt,
                                 png=frame.name, startNs=begin, endNs=end)
                    self.event("interact", **hatch)
                    time.sleep(1.5)
                    if rows(fresh_text(start, self.log(CAMERA)), "ECP_CAMERA AT-TE convergence"):
                        break
            samples = wait_for(self.check, lambda: rows(fresh_text(start, self.log(CAMERA)), "ECP_CAMERA AT-TE convergence"),
                               14, "mounted camera profile")
            require(convergence(samples[-1], vehicle)[0] > begin, "convergence predates hatch interaction")
        else:
            marker = "to=walker_atst_scaled bypass_reason=active"
            deadline = time.monotonic() + 4.0
            while time.monotonic() < deadline and marker not in fresh_text(start, self.log(CAMERA)):
                time.sleep(.25)
            if marker not in fresh_text(start, self.log(CAMERA)):
                for retry_ang in (math.pi, math.pi / 2.0, -math.pi / 2.0, 0.0, 3 * math.pi / 4.0, -3 * math.pi / 4.0):
                    self.wait_alive()
                    found = next((e for e in self.nearby() if e["entity"] == ref and e["resource"] == exo), found)
                    rx = found["position"][0] + 2.35 * math.cos(base_ang + retry_ang)
                    ry = found["position"][1] + 2.35 * math.sin(base_ang + retry_ang)
                    for _ in range(5):
                        cur_st = self.view()
                        if not cur_st or math.hypot(cur_st["position"][0] - rx, cur_st["position"][1] - ry) < 0.75:
                            break
                        if face_waypoint(self.ctrl, self.input, rx, ry):
                            self.act(keys=("W",), seconds=.34)
                    found = next((e for e in self.nearby() if e["entity"] == ref and e["resource"] == exo), found)
                    face_waypoint(self.ctrl, self.input, found["position"][0], found["position"][1])
                    st_ret = self.view()
                    if st_ret and found["position"][2] > st_ret["position"][2] + 0.65:
                        self.act(keys=("W", "SPACE"), seconds=.58)
                    else:
                        self.act(keys=("W",), seconds=.52)
                    self.act(keys=("E",), seconds=.26)
                    time.sleep(1.5)
                    if marker in fresh_text(start, self.log(CAMERA)):
                        break
            wait_for(self.check, lambda: marker in fresh_text(start, self.log(CAMERA)), 14, "mounted camera profile")
        self.capture("mounted")
        return start, hatch

    def fire_walker(self, vehicle):
        self._seek_prev_xy = None
        start, hatch = self.board(vehicle)
        if self.mode == "empire" and getattr(self, "ui", None):
            def _seek_mounted_atst():
                changes_now = rows(fresh_text(start, self.log(CAMERA)), "ECP_CAMERA profile_change")
                if changes_now and changes_now[-1]["to"] != "walker_atst_scaled":
                    raise Blocked("lost mounted AT-ST before shot")
                return self.seek_target(mounted_walker=True)
            wait_for(self.check, _seek_mounted_atst, 95, "mounted target", .35)
        else:
            wait_for(self.check, lambda: self.seek_target(mounted_walker=True),
                     95 if getattr(self, "ui", None) else 45, "mounted target", .35)
        if self.mode == "clones":
            exo = vehicle["resource"]
            label = "atte_" + EXOS[exo][-2:]
            previous = self.log(CAMERA)
            marker = "ECP_CAMERA AT-TE convergence"
            samples = wait_for(self.check, lambda: rows(fresh_text(previous, self.log(CAMERA)), marker),
                               2.6, "pre-shot convergence")
            walker_ref(self.driver.probe, self.ctrl.config["entity_layout"], vehicle)
            require(convergence(samples[-1], vehicle)[0] > hatch["endNs"], "no pre-shot convergence")
            mark = self.trigger(label, "left", 2.5, aimed=True)
            walker_ref(self.driver.probe, self.ctrl.config["entity_layout"], vehicle)
            time.sleep(.45)
            post = self.log(CAMERA)
            wait_for(self.check, lambda: marker in fresh_text(post, self.log(CAMERA)), 2.6, "post-shot convergence")
            camera, hud = self.log(CAMERA), self.log(HUD)
            delivered = {k: vehicle[k] for k in ("entity", "resource", "unitRef", "ns")}
            proof = mounted(fresh_text(start, camera), hud, delivered, hatch, mark)
            proof.update(cameraStart=len(start), cameraEnd=len(camera), hudEnd=len(hud))
            self.report["mounts"].append(proof)
        else:
            self.trigger("chin", "right", 2.1)
            time.sleep(1.3)
            wait_for(self.check, lambda: self.seek_target(mounted_walker=True),
                     45 if getattr(self, "ui", None) else 25, "missile target", .35)
            self.trigger("missile", "left", 1.)
            text = fresh_text(start, self.log(CAMERA))
            changes = rows(text, "ECP_CAMERA profile_change")
            require(changes and changes[-1]["to"] == "walker_atst_scaled" and "ECP_WATCHDOG" not in text,
                    "lost mounted AT-ST before shot")
            if getattr(self, "ui", None):
                if isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict):
                    st_fw = self.view()
                    if st_fw:
                        for foe_fw in [t for t in live_targets(st_fw) if t["distance"] < 24.0][:2]:
                            if self._combat_aim([foe_fw["position"][0], foe_fw["position"][1], foe_fw["position"][2] + .85],
                                                mounted=True):
                                self.act(mouse="right", seconds=1.25, keys=("S",))
                # Step the armored walker back out of direct outpost crossfire before dismounting on foot.
                for _ in range(3):
                    self.act(keys=("S",), seconds=1.5)
                if (isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict)
                        and getattr(self, "empire_first_scout", None)
                        and vehicle.get("entity") == self.empire_first_scout.get("entity")):
                    st_end_fw = self.view()
                    if st_end_fw and world_position(st_end_fw.get("position")):
                        self.empire_first_scout["position"] = list(st_end_fw["position"])
        end = self.log(CAMERA)
        self.key("E", 1)
        wait_for(self.check, lambda: re.search(r"profile_change from=walker(?:_atst_scaled)? to=(?!walker)",
                                                fresh_text(end, self.log(CAMERA))), 14, "dismount")
        if self.mode == "clones" and not getattr(self.opts, "_exo45_only", False):
            self._combat_walker_eid = vehicle["entity"]
            self._walker_mount_cache = (time.monotonic(), False)

    def empire_walkers(self):
        if not getattr(self, "ui", None) or 10 in (self.report.get("slots") or []):
            scout = self.deliver("scout")
            self.fire_walker(scout)
            assault = self.deliver("assault")
            both = {scout["entity"], assault["entity"]}
            require(len(both) == 2, "second call reused the first walker")
            active = [r for r in self.nearby() if r["entity"] in both and r["resource"] in EXOS]
            require(len(active) == 2 and len({r["resource"] for r in active}) == 2, "second active AT-ST absent")
            self.report["dual"] = sorted(both)
            # The writer samples its registry every 30 s. Sample both intact before
            # deliberate wreck damage so later corpse entries cannot prove this gate.
            before = self.log(WRITER)
            midpoint = np.mean([r["position"] for r in active], axis=0).tolist()
            self.aim(midpoint)
            self.act(keys=("S",), seconds=1.7)
            self.aim(midpoint)
            self.burst(2, "dual")
            self.get_laser()
            wait_for(self.check, self.target, 40, "Sustained Beam Cannon target")
            time.sleep(1.1)
            self.trigger("las98", "left", 3.2)
            wait_for(self.check, lambda: any(int(r["walkers"]) >= 2 for r in
                     rows(fresh_text(before, self.log(WRITER)), "ATST_WRITER health")), 35, "dual AT-ST registry")
            target = next((r for r in self.nearby() if r["entity"] == scout["entity"]), None)
            require(target and self.aim(target["position"]), "missing AT-ST wreck target")
            self.throw("orbital")
            self.act(keys=("S", "SHIFT"), seconds=1.8)
            with self.during("atst_wreck"):
                for _ in range(9):
                    if self.aim([*target["position"][:2], target["position"][2]+2.]):
                        self.act(mouse="left", seconds=1.)
                    time.sleep(.6)
            self.burst(1, "atst_wreck")
            return
        # Live solo D12 loadout enforces stock 1/1 Vehicle exclusivity (USES: 3, COOLDOWN: 399 s * 1.25 = 499 s).
        # Clear any immediate landing-zone patrol, deliver and fire the first AT-ST + LAS-98 now, pilot Walker #1
        # safely during early fight(), then call Walker #2 once the 508 s cooldown expires.
        if getattr(self, "ui", None):
            st_lz = self.wait_alive()
            if st_lz:
                self.auto_stim(st_lz)
                lz_foes = [t for t in live_targets(st_lz) if t["distance"] < 22.0]
                if lz_foes:
                    self.key("1", .16)
                    for foe in lz_foes[:3]:
                        if self.aim([foe["position"][0], foe["position"][1], foe["position"][2] + .85]):
                            self.act(mouse="left", seconds=1.1, keys=("S",))
        scout = self.deliver("scout", capture_lambda=True)
        if world_position(scout.get("position")):
            self._drop_pos = list(scout["position"])
        self.empire_first_scout = scout
        self._combat_walker_eid = scout["entity"]
        self.empire_first_scout_t = time.monotonic()
        self.empire_dual_pending = True
        self.empire_fire_on_second = False
        try:
            self.fire_walker(scout)
            cur_scout = next((r for r in self.nearby() if r["entity"] == scout["entity"] and r["resource"] in EXOS), None)
            if cur_scout is not None:
                self.empire_first_scout = cur_scout
        except Blocked as exc:
            if any(k in str(exc) for k in ("mounted camera profile", "cannot reach walker",
                                           "walker hatch not targeted", "lost mounted AT-ST before shot")):
                # Keep the cliff-perched first walker alive (or recover on walker #2 if a friendly strike hit walker #1).
                self.empire_fire_on_second = True
            else:
                raise
        if getattr(self, "ui", None) and getattr(self, "_drop_pos", None):
            st_dm = self.wait_alive()
            if st_dm and math.dist(st_dm["position"][:2], self._drop_pos[:2]) > 34.0:
                self.approach({"position": self._drop_pos}, 22.0, steps=14)
        self.get_laser()
        wait_for(self.check, lambda: self.seek_target(mounted_walker=False), 60, "Sustained Beam Cannon target", .35)
        self.recover_dropped_beam()
        time.sleep(.65)
        self.trigger("las98", "left", 3.2)
        st_fired = self.view()
        if st_fired and st_fired["avatar"] == getattr(self, "_las98_avatar", st_fired["avatar"]):
            self.auto_stim(st_fired)
            if world_position(st_fired.get("position")):
                self._las98_pos = list(st_fired["position"])
        if getattr(self, "ui", None) and getattr(self, "_drop_pos", None):
            # Retreat back to the quiet drop zone before shuttle() so outpost Rocket Devastators cannot snipe us mid-dial.
            self.approach({"position": self._drop_pos}, 14.0, steps=18)
            self.select_support_weapon()
        else:
            self.act(dx=1800, seconds=.2)
            for _ in range(2):
                self.act(keys=("W", "SHIFT"), seconds=1.3)
        st_post_las = self.view()
        if st_post_las:
            if getattr(self, "_las98_avatar", None) is None:
                self._las98_avatar = st_post_las["avatar"]
            if st_post_las["avatar"] == getattr(self, "_las98_avatar", None) and world_position(st_post_las.get("position")):
                self._las98_pos = list(st_post_las["position"])

    def _aim_stratagem_point(self, pos, *, base_lift=0.35):
        """3D elevation- and gravity-compensated stratagem aim so ridge-top walkers/tanks never get under-thrown."""
        d2 = 6.0
        st = self.view()
        if st and world_position(st.get("position")):
            d2 = math.dist(st["position"][:2], pos[:2])
        arc_lift = max(0.0, 0.0136 * d2 * d2 - 0.082 * d2) + base_lift
        if self.aim([pos[0], pos[1], pos[2] + arc_lift]):
            return True
        if getattr(self, "ctrl", None) and getattr(self, "input", None) and hasattr(self.ctrl, "call"):
            from mission_driver import face_waypoint
            return bool(
                face_waypoint(self.ctrl, self.input, pos[0], pos[1])
                or face_waypoint(self.ctrl, self.input, pos[0], pos[1])
            )
        return False

    def _retreat_from_strike(self, tx, ty, *, distance=26.0, bursts=3):
        """Turn 180 deg away from (tx, ty) using up to 8 micro-turns (never blind dx=1800) and sprint clear,
        vaulting/angling around boulders if live displacement stalls."""
        has_live_ctrl = bool(getattr(self, "ctrl", None) and getattr(self, "input", None) and hasattr(self.ctrl, "call"))
        if not has_live_ctrl:
            self.act(keys=("S", "SHIFT"), seconds=1.8)
            self.act(keys=("S", "SHIFT"), seconds=1.4)
            return
        has_real_cfg = isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict)
        aligned = False
        px0 = py0 = 0.0
        base_ang = 0.0
        try:
            from mission_driver import face_waypoint
            st_ret = self.view()
            if st_ret and world_position(st_ret.get("position")):
                px0, py0 = float(st_ret["position"][0]), float(st_ret["position"][1])
                if math.hypot(px0 - tx, py0 - ty) > 0.3:
                    base_ang = math.atan2(py0 - ty, px0 - tx)
                rx = px0 + math.cos(base_ang) * distance
                ry = py0 + math.sin(base_ang) * distance
                # A 180 deg turn takes ~3-5 micro-turns at 75.6 deg/step; chain two face_waypoint calls so a nearly
                # completed 178 deg turn finishes cleanly and NEVER triggers a perpendicular +75.6 deg dx=1800 spin.
                aligned = bool(
                    face_waypoint(self.ctrl, self.input, rx, ry)
                    or face_waypoint(self.ctrl, self.input, rx, ry)
                )
        except Exception:
            aligned = False
        if not aligned:
            self.act(keys=("S", "SHIFT"), seconds=1.6)
            self.act(keys=("S", "SHIFT"), seconds=1.5)
            return
        prev_x, prev_y = px0, py0
        for leg in range(bursts):
            self.act(keys=("W", "SHIFT"), seconds=1.35)
            if not has_real_cfg or leg + 1 >= bursts:
                continue
            st_leg = self.view()
            if not st_leg or not world_position(st_leg.get("position")):
                continue
            cx, cy = float(st_leg["position"][0]), float(st_leg["position"][1])
            moved = math.hypot(cx - prev_x, cy - prev_y)
            prev_x, prev_y = cx, cy
            if moved < 1.8:
                from mission_driver import face_waypoint
                detour_ang = base_ang + (1.13 if leg % 2 == 0 else -1.13)
                dx_w = cx + math.cos(detour_ang) * 18.0
                dy_w = cy + math.sin(detour_ang) * 18.0
                face_waypoint(self.ctrl, self.input, dx_w, dy_w) or face_waypoint(self.ctrl, self.input, dx_w, dy_w)
                self.act(keys=("W", "SPACE"), seconds=.45)

    def _empire_second_walker_ready(self):
        # D12 Automaton operations carry Complex Stratagem Plotting (+25%: 399s * 1.25 = 498.75s).
        return time.monotonic() - getattr(self, "empire_first_scout_t", 0.0) >= 508.0

    def empire_finish_dual(self):
        if not getattr(self, "empire_dual_pending", False):
            return True
        if not self._empire_second_walker_ready():
            return False
        self.wait_alive()
        for _ in range(10):
            if self.approach(self.empire_first_scout, 14.0, steps=22):
                break
        first_alive = next((r for r in self.nearby() if r["entity"] == self.empire_first_scout["entity"]
                            and r["resource"] in EXOS), None)
        if not first_alive:
            # First parked walker was destroyed during early combat; deploy use #2 now and wait for use #3.
            replacement = self.deliver("scout", capture_lambda=False)
            if getattr(self, "empire_fire_on_second", False):
                self.fire_walker(replacement)
                self.empire_fire_on_second = False
            self.empire_first_scout = replacement
            self.empire_first_scout_t = time.monotonic()
            self._combat_walker_eid = replacement["entity"]
            self._preserve_dual_walker_eid = None
            self.act(dx=1800, seconds=.2)
            for _ in range(2):
                self.act(keys=("W", "SHIFT"), seconds=1.4)
            return False
        first_pos = list(first_alive["position"])
        if isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict):
            st_sp = self.view()
            if st_sp and world_position(st_sp.get("position")) and math.dist(st_sp["position"][:2], first_pos[:2]) < 13.0:
                # Space Walker #2 ~16m from Walker #1 so the wreck strike on Walker #1 leaves Walker #2 intact.
                self._retreat_from_strike(first_pos[0], first_pos[1], distance=16.5, bursts=2)
        second = self.deliver("scout", capture_lambda=False)
        self.wait_alive()
        if getattr(self, "empire_fire_on_second", False):
            self.fire_walker(second)
            self.empire_fire_on_second = False
            self.wait_alive()
        both = {first_alive["entity"], second["entity"]}
        require(len(both) == 2, "second call reused the first walker")
        mid0 = [(a + b) / 2.0 for a, b in zip(first_pos, second["position"])]
        for _ in range(4):
            active = [r for r in self.nearby() if r["entity"] in both and r["resource"] in EXOS]
            if len(active) == 2:
                break
            self.approach({"position": mid0}, 20.0, steps=22)
            self.wait_alive()
        else:
            active = [r for r in self.nearby() if r["entity"] in both and r["resource"] in EXOS]
        if len(active) < 2 and getattr(self, "_empire_dual_retries", 0) < 1:
            # If the first walker was destroyed while the second descended, keep the new walker and wait one cooldown.
            self._empire_dual_retries = getattr(self, "_empire_dual_retries", 0) + 1
            self.empire_first_scout = second
            self.empire_first_scout_t = time.monotonic()
            return False
        require(len(active) == 2, "second active AT-ST absent")
        self.report["dual"] = sorted(both)
        before = self.log(WRITER)
        midpoint = np.mean([r["position"] for r in active], axis=0).tolist()
        self.approach({"position": midpoint}, 22.0, steps=16)
        self.aim(midpoint)
        self.act(keys=("S",), seconds=1.7)
        self.aim(midpoint)
        self.burst(2, "dual")
        wait_for(self.check, lambda: any(int(r["walkers"]) >= 2 for r in
                 rows(fresh_text(before, self.log(WRITER)), "ATST_WRITER health")), 45, "dual AT-ST registry")
        st_pre = self.wait_alive()
        if st_pre and isinstance(st_pre.get("health"), dict):
            self.auto_stim(st_pre)
        if st_pre and st_pre.get("targets"):
            close_pre = [t for t in live_targets(st_pre) if t["distance"] < 11.0]
            if close_pre:
                self.key("1", .18)
                for foe in close_pre[:2]:
                    if self.aim([foe["position"][0], foe["position"][1], foe["position"][2] + .85]):
                        self.act(mouse="left", seconds=.95, keys=("S",))
        live_walkers = [r for r in self.nearby() if r["entity"] in both and r["resource"] in EXOS]
        if live_walkers:
            pz_ref = float(st_pre["position"][2]) if (st_pre and world_position(st_pre.get("position"))) else None
            first_eid = first_alive["entity"]
            if pz_ref is not None:
                target = min(
                    live_walkers,
                    key=lambda r: (
                        abs(r["position"][2] - pz_ref) * 2.5
                        + r.get("distance", 99.0)
                        + (-25.0 if r["entity"] == first_eid and abs(r["position"][2] - pz_ref) <= 4.5 else 0.0)
                    ),
                )
            else:
                target = min(live_walkers, key=lambda r: (-25.0 if r["entity"] == first_eid else 0.0) + r.get("distance", 99.0))
        else:
            target = next((r for r in self.nearby() if r["entity"] == first_alive["entity"]), first_alive)
        wreck_eid = target["entity"]
        has_live_ctrl = bool(getattr(self, "ctrl", None) and getattr(self, "input", None) and hasattr(self.ctrl, "call"))
        has_real_cfg = isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict)
        if has_live_ctrl:
            # Close toward ~5.2m and aim in 3D at the walker's feet + ballistic arc lift so even a ridge-perched AT-ST
            # receives the beacon directly on its chassis instead of into the cliff base below it.
            self.approach(target, 5.2, steps=26)
            target = next((r for r in self.nearby() if r["entity"] == wreck_eid), target)
            self._aim_stratagem_point(target["position"], base_lift=0.25)
            self.throw("orbital")
            time.sleep(.68)
        else:
            if target.get("distance", 0) > 23.0:
                self.approach(target, 21.0, steps=16)
                target = next((r for r in self.nearby() if r["entity"] == wreck_eid), target)
            require(self.aim(target["position"]), "missing AT-ST wreck target")
            self.throw("orbital")
        self._retreat_from_strike(target["position"][0], target["position"][1], distance=26.0, bursts=3)
        self.aim(target["position"])
        used_air_backups = 0
        beamed_wreck = False
        with self.during("atst_wreck"):
            for i_w in range(22):
                st_w = self.view()
                if not st_w and getattr(self, "ui", None):
                    st_w = self.wait_alive()
                if st_w and isinstance(st_w.get("health"), dict):
                    self.auto_stim(st_w)
                cur_t = next((r for r in self.nearby() if r["entity"] == wreck_eid), None)
                if cur_t is not None:
                    target = cur_t
                if (has_live_ctrl and i_w in (8, 16) and used_air_backups < 2 and cur_t is not None and "air" in DIALS):
                    # Skip walking back in for backup airstrikes if HfHealthManager already marks wreck_eid dead
                    # (ATST_WRITER only flushes its health summary row every 30 seconds).
                    still_alive = (not has_real_cfg) or any(
                        r["entity"] == wreck_eid
                        for r in self._locate_entity_resources(set(EXOS), max_distance=85.0, require_living_health=True)
                    )
                    if still_alive:
                        used_air_backups += 1
                        if st_w and st_w.get("targets"):
                            for mf in [t for t in live_targets(st_w) if t["distance"] < 8.5][:1]:
                                self.key("1", .16)
                                if self.aim([mf["position"][0], mf["position"][1], mf["position"][2] + .85]):
                                    self.act(mouse="left", seconds=.85, keys=("S",))
                        self.approach(target, 6.0, steps=22)
                        target = next((r for r in self.nearby() if r["entity"] == wreck_eid), target)
                        self._aim_stratagem_point(target["position"], base_lift=0.25)
                        self.throw("air")
                        time.sleep(.68)
                        self._retreat_from_strike(target["position"][0], target["position"][1], distance=26.0, bursts=3)
                if st_w and st_w.get("targets"):
                    melee_w = [t for t in live_targets(st_w) if t["distance"] < 9.5]
                    if melee_w:
                        self.key("1", .16)
                        fx, fy, fz = melee_w[0]["position"]
                        if self.aim([fx, fy, fz + .85]):
                            self.act(mouse="left", seconds=1.0, keys=("S",))
                        if any(int(r["wrecks"]) >= 1 for r in rows(self.log(WRITER), "ATST_WRITER health")):
                            break
                        continue
                if (has_live_ctrl and not beamed_wreck and i_w >= 4 and cur_t is not None
                        and st_w and st_w.get("avatar") == getattr(self, "_las98_avatar", None)):
                    beamed_wreck = True
                    self.select_support_weapon()
                    if self.aim([*target["position"][:2], target["position"][2] + 1.7]):
                        self.act(mouse="left", seconds=2.4)
                    self.key("1", .18)
                if self.aim([*target["position"][:2], target["position"][2] + 1.2]):
                    if not getattr(self, "ui", None):
                        self.act(mouse="left", seconds=1.)
                    else:
                        time.sleep(.45)
                if any(int(r["wrecks"]) >= 1 for r in rows(self.log(WRITER), "ATST_WRITER health")):
                    break
                time.sleep(.55)
        self.aim(target["position"])
        self.burst(1.8, "atst_wreck")
        if has_real_cfg:
            t_wait0 = time.monotonic()
            extra_strike = False
            while time.monotonic() - t_wait0 < 75.0:
                self.check()
                if any(int(r["wrecks"]) >= 1 for r in rows(self.log(WRITER), "ATST_WRITER health")):
                    break
                st_wf = self.view() or self.wait_alive()
                if st_wf and isinstance(st_wf.get("health"), dict):
                    self.auto_stim(st_wf)
                if st_wf and st_wf.get("targets"):
                    close_wf = [t for t in live_targets(st_wf) if t["distance"] < 18.0]
                    if close_wf:
                        self.key("1", .16)
                        fx, fy, fz = close_wf[0]["position"]
                        if self.aim([fx, fy, fz + .85]):
                            self.act(mouse="left", seconds=.95, keys=("S",))
                if not extra_strike and time.monotonic() - t_wait0 >= 32.0:
                    still_up = [
                        r for r in self._locate_entity_resources(set(EXOS), max_distance=95.0, require_living_health=True)
                        if r["entity"] == wreck_eid
                    ]
                    if still_up:
                        extra_strike = True
                        target = still_up[0]
                        self.approach(target, 7.0, steps=16)
                        cur_u = next((r for r in self.nearby() if r["entity"] == wreck_eid), target)
                        target = cur_u
                        self._aim_stratagem_point(target["position"], base_lift=0.25)
                        self.throw("air" if "air" in DIALS else "orbital")
                        time.sleep(.68)
                        self._retreat_from_strike(target["position"][0], target["position"][1], distance=30.0, bursts=3)
                time.sleep(.85)
        wait_for(self.check, lambda: any(int(r["wrecks"]) >= 1 for r in
                 rows(self.log(WRITER), "ATST_WRITER health")), 65, "AT-ST wreck registry")
        self.aim(target["position"])
        self.burst(1.5, "atst_wreck")
        if getattr(self, "ui", None):
            self.key("1", .18)
        self._combat_walker_eid = next((e for e in both if e != wreck_eid), None)
        self._preserve_dual_walker_eid = None
        self.empire_dual_pending = False
        return True

    def _is_walker_mounted(self, *, force=False):
        if not getattr(self, "ui", None) or not isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict):
            return False
        now_m = time.monotonic()
        cached = getattr(self, "_walker_mount_cache", None)
        if not force and cached is not None and now_m - cached[0] < 1.1:
            return cached[1]
        try:
            changes = rows(self.log(CAMERA), "ECP_CAMERA profile_change")
            is_m = bool(changes and str(changes[-1].get("to", "")).startswith("walker"))
        except Exception:
            is_m = False
        self._walker_mount_cache = (now_m, is_m)
        return is_m

    def _dismount_combat_walker(self):
        if not self._is_walker_mounted(force=True):
            return
        self.key("E", 1.0)
        deadline_d = time.monotonic() + 5.0
        retried_d = False
        while time.monotonic() < deadline_d:
            if not self._is_walker_mounted(force=True):
                return
            if not retried_d and deadline_d - time.monotonic() < 2.5:
                retried_d = True
                self.key("E", 1.0)
            time.sleep(.22)

    def _try_mount_combat_walker(self):
        if (not getattr(self, "ui", None)
                or not isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict)):
            return False
        if self._is_walker_mounted():
            return True
        now_m = time.monotonic()
        if now_m - getattr(self, "_last_mount_try_t", 0.0) < 32.0:
            return False
        self._last_mount_try_t = now_m
        spent = getattr(self, "_spent_walkers", None)
        if spent is None:
            spent = set()
            self._spent_walkers = spent
        mount_fails = getattr(self, "_walker_mount_fails", None)
        if mount_fails is None:
            mount_fails = Counter()
            self._walker_mount_fails = mount_fails
        preserve_eid = getattr(self, "_preserve_dual_walker_eid", None) if getattr(self, "empire_dual_pending", False) else None
        live_exos = [
            r for r in self._locate_entity_resources(set(EXOS), max_distance=165.0, require_living_health=True)
            if r["entity"] not in spent and r["entity"] != preserve_eid
        ]
        pref_eid = getattr(self, "_combat_walker_eid", None)
        cand = next((r for r in live_exos if r["entity"] == pref_eid), None)
        if cand is None and live_exos:
            cand = live_exos[0]
        if (cand is None and not getattr(self, "empire_dual_pending", False)
                and int(getattr(self, "_walker_uses_called", 1)) < 3):
            call_t = getattr(self, "_last_walker_call_t", None)
            if call_t is not None and now_m - call_t >= 512.0:
                st_m = self.view()
                if st_m and sum(1 for t in live_targets(st_m) if t["distance"] < 14.0) == 0:
                    w_kind = "scout" if self.mode == "empire" else "assault"
                    try:
                        cand = self.deliver(w_kind, capture_lambda=False)
                    except Exception:
                        cand = None
        if cand is None:
            return False
        from mission_driver import face_waypoint
        self.approach(cand, 3.1, steps=26)
        st_b0 = self.view()
        if not st_b0 or not world_position(st_b0.get("position")):
            return False
        base_ang = math.atan2(st_b0["position"][1] - cand["position"][1], st_b0["position"][0] - cand["position"][0])
        for retry_ang in (0.0, math.pi / 2.0, -math.pi / 2.0, math.pi):
            cur_list = [
                r for r in self._locate_entity_resources(set(EXOS), max_distance=35.0, require_living_health=True)
                if r["entity"] == cand["entity"]
            ]
            if not cur_list:
                return False
            cur_w = cur_list[0]
            if retry_ang != 0.0:
                rx = cur_w["position"][0] + 2.3 * math.cos(base_ang + retry_ang)
                ry = cur_w["position"][1] + 2.3 * math.sin(base_ang + retry_ang)
                for _ in range(4):
                    cs = self.view()
                    if not cs or math.hypot(cs["position"][0] - rx, cs["position"][1] - ry) < 0.8:
                        break
                    if face_waypoint(self.ctrl, self.input, rx, ry):
                        self.act(keys=("W", "SPACE") if retry_ang in (math.pi / 2.0, -math.pi / 2.0) else ("W",), seconds=.34)
            face_waypoint(self.ctrl, self.input, cur_w["position"][0], cur_w["position"][1])
            st_step = self.view()
            climb_w = st_step and (cur_w["position"][2] > st_step["position"][2] + 0.45 or retry_ang == math.pi)
            self.act(keys=("W", "SPACE") if climb_w else ("W",), seconds=.50)
            self.act(keys=("E",), seconds=.28)
            time.sleep(1.35)
            if self._is_walker_mounted(force=True):
                self._combat_walker_eid = cand["entity"]
                mount_fails.pop(cand["entity"], None)
                return True
        if math.dist(st_b0["position"][:2], cand["position"][:2]) <= 7.5:
            mount_fails[cand["entity"]] += 1
            if mount_fails[cand["entity"]] >= 2:
                # Never burn minutes repeatedly marching back to a boulder-perched walker whose hatch is unreachable.
                spent.add(cand["entity"])
        return False

    def _combat_aim(self, position, *, mounted=False):
        if self.aim(position):
            return True
        if mounted and getattr(self, "ui", None):
            return bool(self.aim_aerial(position, tolerance=5.5, steps=3))
        return False

    @staticmethod
    def _bearing_vec(v):
        return (
            math.degrees(math.atan2(v[0], v[1])),
            math.degrees(math.atan2(v[2], math.hypot(v[0], v[1]))),
        )

    @staticmethod
    def _wrap_deg(d):
        return (d + 180.0) % 360.0 - 180.0

    def aim_aerial(self, position, *, tolerance=8.5, steps=4):
        for _ in range(steps):
            self.check()
            view = self.ctrl.call("tactical")
            if not view.get("ready"):
                return False
            vector = [a - b for a, b in zip(position, view["camera"]["position"])]
            yaw, pitch = self._bearing_vec(vector)
            cy, cp = self._bearing_vec(view["camera"]["forward"])
            horizontal, vertical = self._wrap_deg(yaw - cy), pitch - cp
            if abs(horizontal) <= tolerance and abs(vertical) <= tolerance:
                return True
            self.input.perform(
                dx=round(max(-1800, min(1800, horizontal / .042))),
                dy=round(max(-750, min(750, -vertical / .042))),
                seconds=.05,
            )
        return False

    def nearby_shuttles(self, max_distance=185.0):
        rows_sh = [r for r in self.nearby() if r["resource"] in SHUTTLES and r["distance"] <= max_distance]
        far_sh = self._locate_entity_resources(SHUTTLES, max_distance=max_distance, require_living_health=False)
        if far_sh:
            seen_ids = {r["entity"] for r in rows_sh}
            for item in far_sh:
                if item["entity"] not in seen_ids:
                    rows_sh.append(item)
            rows_sh.sort(key=lambda r: r.get("distance", 0.0))
        return rows_sh

    def beam_shuttle(self, eid, seaf_before, cam_before, motion, landed_z=None, min_z=None):
        """Hold shoulder-aim (RMB) + continuous LAS-98 beam (LMB) while smoothly tracking an airborne shuttle."""
        from hd2h.player_input import Input, Mouse, Payload
        kb_mouse = bool((getattr(self.input, "manifest", None) or {}).get("lab_keyboard_mouse"))
        make_rmb_down = (lambda: self.input._key("K")) if kb_mouse else (lambda: Input(0, Payload(mouse=Mouse(0, 0, 0, 8, 0, 0))))
        make_rmb_up = (lambda: self.input._key("K", True)) if kb_mouse else (lambda: Input(0, Payload(mouse=Mouse(0, 0, 0, 16, 0, 0))))
        make_lmb_down = (lambda: self.input._key("J")) if kb_mouse else (lambda: Input(0, Payload(mouse=Mouse(0, 0, 0, 2, 0, 0))))
        make_lmb_up = (lambda: self.input._key("J", True)) if kb_mouse else (lambda: Input(0, Payload(mouse=Mouse(0, 0, 0, 4, 0, 0))))
        if landed_z is None:
            landed_z = {}
        if min_z is None:
            min_z = {}

        def update_vel(craft):
            now_t = time.monotonic()
            pos = list(craft["position"])
            prev = motion.get(eid)
            if not prev or now_t - prev[1] <= 0.02:
                seed_v = list(prev[3]) if (prev and len(prev) >= 4) else [0.0, 0.0, 0.0]
                motion[eid] = (pos, now_t, 0.0, seed_v)
                return seed_v, None
            dt = now_t - prev[1]
            raw_v = [(a - b) / dt for a, b in zip(pos, prev[0])]
            spd = math.sqrt(sum(v * v for v in raw_v))
            if spd > 42.0:
                raw_v = [v * 42.0 / spd for v in raw_v]
                spd = 42.0
            if prev and len(prev) >= 4 and any(prev[3]):
                # Blend 70% new / 30% prior velocity to damp sample jitter without adding lag.
                raw_v = [0.70 * nv + 0.30 * pv for nv, pv in zip(raw_v, prev[3])]
                spd = math.sqrt(sum(v * v for v in raw_v))
            motion[eid] = (pos, now_t, spd, raw_v)
            return raw_v, spd

        self.check()
        self.input._focus()
        t_start = time.monotonic()
        fired_full = False
        rmb_sent = lmb_sent = False
        st_init = self.view()
        init_av = st_init.get("avatar") if isinstance(st_init, dict) else None
        using_rifle = bool(init_av is not None and init_av != getattr(self, "_las98_avatar", init_av))
        if using_rifle and getattr(self, "_rifle_needs_reload", False):
            self.key("R", .2)
            time.sleep(3.1)
            self._rifle_needs_reload = False
        reloading_until = 0.0
        reloaded_mid_pass = False
        rifle_fired_s = 0.0
        last_fire_sample_t = None
        init_prev = motion.get(eid)
        last_vel = list(init_prev[3]) if (init_prev and len(init_prev) >= 4) else [0.0, 0.0, 0.0]
        lost_since = None
        slow_ticks = 0
        broke_on_arrival = False
        has_real_cfg = isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict)
        use_fast_locate = has_real_cfg and "nearby_shuttles" not in self.__dict__
        try:
            self.input._send(make_rmb_down())
            rmb_sent = True
            time.sleep(.18)
            self.check()
            self.input._send(make_lmb_down())
            lmb_sent = True
            last_fire_sample_t = time.monotonic()
            tick = 0
            while time.monotonic() - t_start < (11.6 if using_rifle else 6.25):
                self.check()
                if self.input.user.GetForegroundWindow() != self.input.window:
                    raise Blocked("game lost focus during shuttle beam")
                if any(int(r.get("entity", 0)) == eid and r.get("source") == "heavy_seaf"
                       for r in rows(fresh_text(cam_before, self.log(CAMERA)), "ECP_LAMBDA crash dive")):
                    return True
                seaf_fresh = fresh_text(seaf_before, self.log(SEAF))
                if any(int(e.get("shuttle", 0)) == eid
                       for e in rows(seaf_fresh, "SEAF_LAAT_SHOTDOWN:")):
                    return True
                arrived_now = eid not in landed_z and any(
                    int(e.get("shuttle", 0)) == eid for e in rows(seaf_fresh, "SEAF_LAAT_ARRIVAL:")
                )
                cur_view = self.view()
                if not cur_view:
                    break
                if has_real_cfg and any(t["distance"] < 7.5 for t in live_targets(cur_view)):
                    break
                cur_av = cur_view.get("avatar")
                if cur_av is not None and cur_av != getattr(self, "_las98_avatar", cur_av):
                    using_rifle = True
                now_fire = time.monotonic()
                if last_fire_sample_t is not None and using_rifle and lmb_sent and reloading_until == 0.0:
                    rifle_fired_s += max(0.0, now_fire - last_fire_sample_t)
                last_fire_sample_t = now_fire
                if using_rifle and reloading_until > 0.0 and now_fire >= reloading_until and not lmb_sent:
                    reloading_until = 0.0
                    if not rmb_sent:
                        self.input._send(make_rmb_down())
                        rmb_sent = True
                        time.sleep(.12)
                    self.input._send(make_lmb_down())
                    lmb_sent = True
                    last_fire_sample_t = time.monotonic()
                if use_fast_locate:
                    fast_rows = self._locate_entity_resources(SHUTTLES, max_distance=205.0, require_living_health=False)
                    cur_craft = next((r for r in fast_rows if r["entity"] == eid and r["resource"] in SHUTTLES), None)
                else:
                    cur_craft = None
                if cur_craft is None:
                    cur_craft = next((r for r in self.nearby_shuttles(205.0) if r["entity"] == eid and r["resource"] in SHUTTLES), None)
                if cur_craft is not None:
                    if has_real_cfg and cur_craft.get("distance", 0.0) > 196.0:
                        # LAS-98 beam terminates at 200m; stop heating the cannon once a departing shuttle leaves range.
                        break
                    lost_since = None
                    last_vel, cur_spd = update_vel(cur_craft)
                    cur_pos = cur_craft["position"]
                    min_z[eid] = min(min_z.get(eid, cur_pos[2]), cur_pos[2])
                    if arrived_now:
                        landed_z[eid] = min_z.get(eid, cur_pos[2])
                        broke_on_arrival = True
                        break
                    if eid in landed_z and cur_pos[2] <= landed_z[eid] + 14.3:
                        broke_on_arrival = True
                        break
                    if cur_spd is not None and cur_spd < 2.4 and cur_pos[2] <= cur_view["position"][2] + 8.5:
                        slow_ticks += 1
                        if slow_ticks >= 3:
                            landed_z[eid] = min(landed_z.get(eid, min_z[eid]), min_z[eid], cur_pos[2])
                            broke_on_arrival = True
                            break
                    else:
                        slow_ticks = 0
                else:
                    prev_m = motion.get(eid)
                    if tick < 4 or not prev_m or last_vel[2] < -2.0:
                        break
                    if lost_since is None:
                        lost_since = time.monotonic()
                    elif time.monotonic() - lost_since > 1.4:
                        break
                    dt_ext = time.monotonic() - prev_m[1]
                    cur_pos = [p + v * dt_ext for p, v in zip(prev_m[0], last_vel)]
                cam_pos_b = cur_view["camera"]["position"]
                est_cy, est_cp = self._bearing_vec(cur_view["camera"]["forward"])
                zoom_gain = .027 if rmb_sent else .042
                lead_base = 0.14 if using_rifle else 0.24
                sub_steps = 4 if has_real_cfg else 1
                sub_dt = 0.038 if has_real_cfg else 0.10
                below_horizon = False
                for sub_i in range(sub_steps):
                    dt_pred = lead_base + sub_i * sub_dt
                    lead = [p + v * dt_pred for p, v in zip(cur_pos, last_vel)]
                    vec = [a - b for a, b in zip(lead, cam_pos_b)]
                    yaw, pitch = self._bearing_vec(vec)
                    if tick >= 4 and has_real_cfg and sub_i == 0 and pitch < 3.0:
                        # Stop burning heatsink/ammo into terrain once a shuttle drops below the horizon ridge.
                        below_horizon = True
                        break
                    horiz, vert = self._wrap_deg(yaw - est_cy), pitch - est_cp
                    dx = round(max(-1450, min(1450, horiz / zoom_gain)))
                    dy = round(max(-780, min(780, -vert / zoom_gain)))
                    if dx or dy:
                        self.input._send(Input(0, Payload(mouse=Mouse(dx, dy, 0, 1, 0, 0))))
                        est_cy = self._wrap_deg(est_cy + dx * zoom_gain)
                        est_cp = max(-85.0, min(85.0, est_cp - dy * zoom_gain))
                    if sub_i + 1 < sub_steps:
                        time.sleep(sub_dt)
                if below_horizon:
                    break
                tick += 1
                if using_rifle and not reloaded_mid_pass and lmb_sent and rifle_fired_s >= 3.55:
                    # Tactical-reload the 45-round AP2 Service Rifle at ~3.55s (~38 rounds) BEFORE emptying the chamber
                    # so reload finishes in ~2.05s instead of 3.1s and Magazine #2 kills the 1800-HP (360-HP crash gate) Lambda.
                    reloaded_mid_pass = True
                    self.input._send(make_lmb_up())
                    lmb_sent = False
                    if rmb_sent:
                        self.input._send(make_rmb_up())
                        rmb_sent = False
                    self.key("R", .18)
                    reloading_until = time.monotonic() + 2.05
                    last_fire_sample_t = time.monotonic()
                if (tick == 2 or tick % 6 == 5) if has_real_cfg else (tick % 3 == 0):
                    self.capture("dive", "impact")
                time.sleep(sub_dt)
            else:
                fired_full = True
        finally:
            for sent, make_rel in ((lmb_sent, make_lmb_up), (rmb_sent, make_rmb_up)):
                if sent:
                    try:
                        self.input._send(make_rel())
                    except OSError:
                        pass
            self.event("shuttle_beam", entity=eid, seconds=round(time.monotonic() - t_start, 2))
        if using_rifle and (fired_full or time.monotonic() - t_start >= 1.8):
            self.key("R", .2)
            time.sleep(3.1)
            self._rifle_needs_reload = False
        elif using_rifle and rifle_fired_s > 0.35:
            self._rifle_needs_reload = True
        elif not using_rifle and not broke_on_arrival and (fired_full or time.monotonic() - t_start >= 4.5):
            # Cool LAS-98 heatsink passively; skip sleep when broke_on_arrival so wounded_pad pre-aims while unloading.
            time.sleep(1.65)
        return False

    def shuttle(self):
        """Attack only verified Heavy SEAF aircraft. Never target evacuation or cargo craft."""
        if not getattr(self, "ui", None):
            previous = self.log(SEAF)
            self.throw("seaf")
            deadline = time.monotonic()+62
            labels = ("laat",) if self.mode == "clones" else ("dive", "impact")
            seen = set()
            while time.monotonic() < deadline:
                view = self.view()
                if not view:
                    time.sleep(.3)
                    continue
                shuttles = [r for r in self.nearby() if r["resource"] in SHUTTLES
                            and r["position"][2] > view["position"][2]+14]
                for craft in shuttles[:1]:
                    seen.add(craft["entity"])
                    if not self.aim(craft["position"]):
                        continue
                    with self.during(*labels, period=.06):
                        if self.mode == "empire":
                            self.act(mouse="left", seconds=1.3)
                        else:
                            time.sleep(.65)
                text = fresh_text(previous, self.log(SEAF))
                key = "SEAF_LAAT_SHOTDOWN:" if self.mode == "empire" else "SEAF_LAAT_CAS:"
                events = [e for e in rows(text, key) if int(e.get("shuttle", 0)) in seen]
                if events and self.report["frames"].get(labels[0]):
                    self.report["shuttle"] = events[-1]
                    self.act(dy=280)
                    self.burst(4.2 if self.mode == "empire" else 2.0, *labels, period=.18)
                    return
                time.sleep(.14)
            raise Blocked("no matching airborne CAS / shootdown receipt")

        st_seaf0 = self.wait_alive()
        previous = self.log(SEAF)
        cam_before = self.log(CAMERA) if self.mode == "empire" else ""
        has_real_cfg = isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict)
        if has_real_cfg and st_seaf0 and st_seaf0.get("targets"):
            pre_sh = [t for t in live_targets(st_seaf0) if t["distance"] < 21.0]
            if pre_sh:
                self.key("1", .16)
                for foe_p in pre_sh[:2]:
                    if self.aim([foe_p["position"][0], foe_p["position"][1], foe_p["position"][2] + .85]):
                        self.act(mouse="left", seconds=.95, keys=("S",))
                self._rifle_needs_reload = True
                if st_seaf0.get("avatar") == getattr(self, "_las98_avatar", None):
                    self.select_support_weapon()
                st_seaf0 = self.wait_alive()
        if has_real_cfg:
            self.act(dy=-180, seconds=.12)
        self.throw("seaf")
        if self.mode == "empire":
            if has_real_cfg:
                from mission_driver import face_waypoint
                time.sleep(.68)
                self.act(dy=180, seconds=.12)
                # Sprint ~20m clear of the ~28m forward SEAF beacon (~48m total standoff from friendly TIE Cluster Bomb /
                # Airstrike) and immediately turn back toward the beacon so Shuttle #1 is tracked from high altitude.
                st_s = self.view() or st_seaf0
                if st_s and world_position(st_s.get("position")):
                    fwd = ((st_s.get("camera") or {}).get("forward") or [0.0, 1.0, 0.0])
                    fh = math.hypot(fwd[0], fwd[1]) or 1.0
                    tx_s = st_s["position"][0] + (fwd[0] / fh) * 28.0
                    ty_s = st_s["position"][1] + (fwd[1] / fh) * 28.0
                    self._retreat_from_strike(tx_s, ty_s, distance=32.0, bursts=3)
                    face_waypoint(self.ctrl, self.input, tx_s, ty_s) or face_waypoint(self.ctrl, self.input, tx_s, ty_s)
                    # Verify forward line-of-sight is not pressed flush against a rock wall or Hellpod wreck.
                    st_c1 = self.view()
                    if st_c1 and world_position(st_c1.get("position")):
                        self.act(keys=("W", "SHIFT"), seconds=.85)
                        st_c2 = self.view()
                        if (st_c2 and world_position(st_c2.get("position"))
                                and math.dist(st_c1["position"][:2], st_c2["position"][:2]) < 1.8):
                            ang_esc = math.atan2(ty_s - st_c2["position"][1], tx_s - st_c2["position"][0]) + 1.75
                            ex_s = st_c2["position"][0] + 24.0 * math.cos(ang_esc)
                            ey_s = st_c2["position"][1] + 24.0 * math.sin(ang_esc)
                            if face_waypoint(self.ctrl, self.input, ex_s, ey_s):
                                self.act(keys=("W", "SHIFT"), seconds=1.55)
                                self.act(keys=("W", "SHIFT"), seconds=1.55)
                            face_waypoint(self.ctrl, self.input, tx_s, ty_s) or face_waypoint(self.ctrl, self.input, tx_s, ty_s)
            else:
                # Throwing a stratagem ball switches Helldivers 2 back to Slot 1; re-select Slot 3 (LAS-98) AFTER the throw.
                time.sleep(.45)
            self.recover_dropped_beam()
        seaf_thrown_at = time.monotonic()
        retried_seaf = False
        shuttle_recover_attempts = 0
        deadline = time.monotonic() + 135
        labels = ("laat",) if self.mode == "clones" else ("dive", "impact")
        seen = set()
        motion = {}
        landed_z = {}
        min_z = {}
        arrived_hp = {}
        arrived_seen_t = {}
        arrival_sidestepped = set()
        beamed_sec = Counter()
        pass_n = 0
        while time.monotonic() < deadline:
            view = self.view()
            if not view:
                self.wait_alive()
                continue
            self.auto_stim(view)
            now_t = time.monotonic()
            if self.mode == "empire":
                for ar in rows(fresh_text(previous, self.log(SEAF)), "SEAF_LAAT_ARRIVAL:"):
                    sh_id = int(ar.get("shuttle", 0))
                    if sh_id > 0:
                        arrived_seen_t.setdefault(sh_id, now_t)
                        try:
                            arrived_hp[sh_id] = int(ar.get("hp", 1800))
                        except ValueError:
                            arrived_hp[sh_id] = 1800
                if any(hp <= 750 for hp in arrived_hp.values()) or any(v >= 2.5 for v in beamed_sec.values()):
                    # Never expire 2s before a heavily beamed or 420-HP shuttle finishes its climb-out / second pass.
                    deadline = max(deadline, min(seaf_thrown_at + 235.0, now_t + 26.0))
            def _shuttle_tier(sh_id):
                hp_v = arrived_hp.get(sh_id, 1800)
                if hp_v <= 750:
                    return 0
                if hp_v <= 1550:
                    return 1
                if beamed_sec[sh_id] >= 5.2:
                    # Full 6s beam pass neither downed the craft nor lowered arrival HP -> terrain-occluded behind cliff.
                    return 4
                if beamed_sec[sh_id] >= 0.8:
                    return 2
                return 3

            nb_sh = self.nearby_shuttles(196.0 if self.mode == "empire" else 195.0)
            has_wounded_shuttle = (
                self.mode == "empire"
                and any(_shuttle_tier(r["entity"]) <= 2 for r in nb_sh)
            )
            if self.mode == "empire":
                if view["avatar"] == getattr(self, "_las98_avatar", None) and world_position(view.get("position")):
                    self._las98_pos = list(view["position"])
                elif (view["avatar"] != getattr(self, "_las98_avatar", view["avatar"])
                        and not has_wounded_shuttle
                        and shuttle_recover_attempts < 1):
                    d_pos = getattr(self, "_las98_pos", None)
                    can_recover = bool(
                        not has_real_cfg
                        or (
                            world_position(d_pos)
                            and world_position(view.get("position"))
                            and math.dist(view["position"][:2], d_pos[:2]) <= 18.0
                            and len(live_targets(view)) < 3
                            and sum(1 for t in live_targets(view)
                                    if math.dist(t["position"][:2], d_pos[:2]) < 13.0) == 0
                        )
                    )
                    shuttle_recover_attempts += 1
                    if can_recover:
                        self.recover_dropped_beam()
                        view = self.wait_alive()
                        if not view:
                            continue
                        if view["avatar"] == getattr(self, "_las98_avatar", None) and world_position(view.get("position")):
                            self._las98_pos = list(view["position"])
                if (not retried_seaf and time.monotonic() - seaf_thrown_at > 78.0
                        and not nb_sh):
                    retried_seaf = True
                    try:
                        if has_real_cfg:
                            from mission_driver import face_waypoint
                            self.act(dy=-180, seconds=.12)
                        self.throw("seaf")
                        deadline = max(deadline, time.monotonic() + 115.0)
                        if has_real_cfg:
                            time.sleep(.68)
                            self.act(dy=180, seconds=.12)
                            st_s2 = self.view()
                            if st_s2 and world_position(st_s2.get("position")):
                                fwd2 = ((st_s2.get("camera") or {}).get("forward") or [0.0, 1.0, 0.0])
                                fh2 = math.hypot(fwd2[0], fwd2[1]) or 1.0
                                tx2 = st_s2["position"][0] + (fwd2[0] / fh2) * 28.0
                                ty2 = st_s2["position"][1] + (fwd2[1] / fh2) * 28.0
                                self._retreat_from_strike(tx2, ty2, distance=30.0, bursts=3)
                                face_waypoint(self.ctrl, self.input, tx2, ty2) or face_waypoint(self.ctrl, self.input, tx2, ty2)
                        else:
                            time.sleep(.45)
                        if view["avatar"] == getattr(self, "_las98_avatar", None):
                            self.select_support_weapon()
                    except Exception:
                        pass
                # Defend against close melee/spewer attackers (<14.5m, or <9.0m when a wounded shuttle is lifting off)
                defend_sh_r = 9.0 if has_wounded_shuttle else 14.5
                close_sh = [t for t in live_targets(view) if t["distance"] < defend_sh_r] if view else []
                if close_sh:
                    self.key("1", .16)
                    for foe in close_sh[:2]:
                        if self.aim([foe["position"][0], foe["position"][1], foe["position"][2] + .85]):
                            self.act(mouse="left", seconds=.95, keys=("S",))
                    self._rifle_needs_reload = True
                    if view["avatar"] != getattr(self, "_las98_avatar", None):
                        self.key("R", .18)
                        time.sleep(2.15)
                        self._rifle_needs_reload = False
                    else:
                        self.select_support_weapon()
                    view = self.wait_alive()
                    if not view:
                        continue
                nb_sh = self.nearby_shuttles(196.0)
            now_t = time.monotonic()
            airborne_sh = []
            el_by_id = {}
            cam_pos = ((view.get("camera") or {}).get("position") or view["position"])
            for r in nb_sh:
                eid = r["entity"]
                pos = list(r["position"])
                min_z[eid] = min(min_z.get(eid, pos[2]), pos[2])
                prev = motion.get(eid)
                spd = None
                vel = [0.0, 0.0, 0.0]
                if prev and now_t - prev[1] > 0.02:
                    dt = now_t - prev[1]
                    vel = [(a - b) / dt for a, b in zip(pos, prev[0])]
                    spd = math.sqrt(sum(v * v for v in vel))
                    if spd < 2.2 and pos[2] <= view["position"][2] + 6.5:
                        landed_z[eid] = min(landed_z.get(eid, min_z[eid]), min_z[eid], pos[2])
                if eid in arrived_hp and min_z[eid] <= view["position"][2] + 12.0:
                    # Always anchor landed_z to the true lowest ground pad z, never a mid-air SEAF_LAAT_HOLD hover or climb-out.
                    landed_z[eid] = min(landed_z.get(eid, min_z[eid]), min_z[eid])
                motion[eid] = (pos, now_t, spd, vel)
                if self.mode == "clones":
                    if pos[2] > view["position"][2] + 10.0 or (spd is not None and spd >= 4.0):
                        airborne_sh.append(r)
                else:
                    tier_e = _shuttle_tier(eid)
                    is_wounded = tier_e <= 2
                    if r.get("distance", 0.0) > (194.0 if is_wounded else 175.0):
                        continue
                    # Exclude landed / <14.3m ramp-protected pads (seaf_laat_combat.h alt_above_ground < 14.0f),
                    # unless >=5.0s have elapsed since SEAF_LAAT_ARRIVAL and the shuttle is actively climbing out.
                    depart_climbing = (
                        eid in arrived_seen_t
                        and (now_t - arrived_seen_t[eid]) >= 5.0
                        and vel[2] >= 1.8
                    )
                    if eid in landed_z and pos[2] <= landed_z[eid] + 14.3 and not depart_climbing:
                        continue
                    if spd is not None and spd < 2.4 and pos[2] <= view["position"][2] + 14.0:
                        continue
                    el_deg = math.degrees(
                        math.atan2(pos[2] - cam_pos[2], max(0.5, math.hypot(pos[0] - cam_pos[0], pos[1] - cam_pos[1])))
                    )
                    el_by_id[eid] = el_deg
                    if has_real_cfg:
                        if el_deg < (2.5 if tier_e <= 1 else 6.5):
                            continue
                    airborne_sh.append(r)
            shuttles = sorted(
                airborne_sh,
                key=lambda r: (
                    _shuttle_tier(r["entity"]),
                    0 if el_by_id.get(r["entity"], 20.0) >= 25.0 else (1 if el_by_id.get(r["entity"], 20.0) >= 15.0 else 2),
                    r["distance"],
                ),
            )
            if self.mode == "empire" and (
                not shuttles
                or _shuttle_tier(shuttles[0]["entity"]) >= 3
            ):
                wounded_pad = [
                    r for r in nb_sh
                    if _shuttle_tier(r["entity"]) <= 1
                    and r["entity"] in landed_z
                ]
                if wounded_pad:
                    # Step laterally once while the wounded shuttle unloads on its pad so rock spires clear, then
                    # pre-aim right at the +15.5m ramp-protection exit gate while LAS-98 cools passively.
                    wp = min(wounded_pad, key=lambda r: (arrived_hp.get(r["entity"], 1800), r["distance"]))
                    if has_real_cfg and wp["entity"] not in arrival_sidestepped:
                        arrival_sidestepped.add(wp["entity"])
                        pass_n += 1
                        self.act(keys=("D" if pass_n % 2 else "A", "SHIFT"), seconds=1.25)
                    pad_z = landed_z.get(wp["entity"], wp["position"][2])
                    self.aim_aerial([wp["position"][0], wp["position"][1], pad_z + 15.5],
                                    tolerance=7.5, steps=3)
                    time.sleep(.16)
                    continue
            for craft in shuttles[:1]:
                eid = craft["entity"]
                seen.add(eid)
                vel = (motion.get(eid) or (None, 0, None, [0.0, 0.0, 0.0]))[3] if len(motion.get(eid, ())) >= 4 else [0.0, 0.0, 0.0]
                lead = [p + v * 0.24 for p, v in zip(craft["position"], vel)]
                aimed = self.aim_aerial(
                    lead,
                    tolerance=7.5 if (self.mode == "empire" and has_real_cfg) else 11.0,
                    steps=10 if (self.mode == "empire" and has_real_cfg) else 6,
                )
                if not aimed and (self.mode != "empire" or has_real_cfg):
                    continue
                if self.mode == "empire":
                    b0 = time.monotonic()
                    diving_started = self.beam_shuttle(eid, previous, cam_before, motion, landed_z, min_z)
                    beamed_sec[eid] += max(0.0, time.monotonic() - b0 - 0.18)
                    for ar_post in rows(fresh_text(previous, self.log(SEAF)), "SEAF_LAAT_ARRIVAL:"):
                        sh_post = int(ar_post.get("shuttle", 0))
                        if sh_post > 0:
                            arrived_seen_t.setdefault(sh_post, time.monotonic())
                            try:
                                arrived_hp[sh_post] = int(ar_post.get("hp", 1800))
                            except ValueError:
                                arrived_hp[sh_post] = 1800
                    if diving_started:
                        # Follow the nose-diving Lambda smoothly all the way to ground impact fireball.
                        dive_end = time.monotonic() + 6.5
                        last_pos = list(craft["position"])
                        while time.monotonic() < dive_end:
                            st_dv = self.view()
                            if st_dv:
                                self.auto_stim(st_dv)
                            cur_c = next((r for r in self.nearby_shuttles(210.0) if r["entity"] == eid), None)
                            if cur_c:
                                last_pos = list(cur_c["position"])
                                self.aim_aerial(last_pos, tolerance=11.0, steps=1)
                            self.capture(*labels)
                            shots = [e for e in rows(fresh_text(previous, self.log(SEAF)), "SEAF_LAAT_SHOTDOWN:")
                                     if int(e.get("shuttle", 0)) in seen]
                            if shots:
                                self.burst(1.1, *labels, period=.14)
                                break
                            time.sleep(.11)
                    elif (isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict)
                            and eid not in landed_z and arrived_hp.get(eid, 1800) > 1550):
                        # Traverse out of narrow canyon/rock pockets whenever a pass failed to crash or confirm pad damage.
                        steps_esc = 2 if beamed_sec[eid] >= 5.2 else 1
                        for _ in range(steps_esc):
                            pass_n += 1
                            lat_k = ("D", "D", "W", "A", "A", "S")[pass_n % 6]
                            self.act(keys=(lat_k, "SHIFT"), seconds=1.55)
                else:
                    with self.during(*labels, period=.08):
                        for _ in range(5):
                            cur_c = next((r for r in self.nearby_shuttles(210.0) if r["entity"] == eid), None)
                            if cur_c:
                                self.aim_aerial(cur_c["position"], tolerance=9.5, steps=1)
                            time.sleep(.16)
            text = fresh_text(previous, self.log(SEAF))
            key = "SEAF_LAAT_SHOTDOWN:" if self.mode == "empire" else "SEAF_LAAT_CAS:"
            events = [e for e in rows(text, key) if int(e.get("shuttle", 0)) in seen]
            if events and self.report["frames"].get(labels[0]):
                self.report["shuttle"] = events[-1]
                tail_s = .6 if (getattr(self, "ui", None) and len(self.report["frames"].get(labels[0], ())) >= 8) else 1.8
                self.burst(tail_s, *labels, period=.16)
                return
            time.sleep(.14)
        raise Blocked("no matching airborne CAS / shootdown receipt")

    def wave_snapshot(self, state, tracked):
        nearby = self.nearby()
        self._last_nearby = nearby
        stamp = time.perf_counter_ns()
        first, arrivals = tracked["first"], tracked["arrivals"]
        current = {r["entity"]: r for r in nearby if entity_id(r.get("entity"))}
        require(len(current) == len(nearby), "ambiguous nearby entity IDs")
        new = sorted(current.keys()-first.keys())
        for eid in new:
            first[eid] = stamp
        if new:
            self.event("sightings", observedNs=stamp, entities=new)
        player = state["position"]
        require(world_position(player), "missing live player location")
        ships = {}
        for eid, row in current.items():
            if row["resource"] not in CARRIER_SHIPS or not airborne(row.get("position"), player):
                continue
            if eid not in arrivals:
                arrivals[eid] = stamp
                self.event("transport", ship=eid, shipResource=row["resource"], arrivalNs=stamp,
                           shipPosition=row["position"], playerPosition=player)
            ships[eid] = dict(ship=eid, shipResource=row["resource"], arrivalNs=arrivals[eid],
                              shipPosition=row["position"])
        frame = dict(avatar=state["avatar"], playerPosition=player, observedNs=stamp, located=[])
        for target in identified_targets(live_targets(state), lambda: nearby):
            eid = target["entity"]
            row = current.get(eid)
            if row and target.get("resource", row["resource"]) == row["resource"]:
                enemy = dict(entity=eid, resource=row["resource"], position=row["position"],
                             health=target["health"], firstSeenNs=first[eid])
                if living_enemy(enemy, frame):
                    frame["located"].append(enemy)
        return frame, ships

    def _refresh_chaos_cache(self, tracked, *, force=False, max_age=4.5):
        now_m = time.monotonic()
        if not force and "chaos_txt" in tracked and now_m - tracked.get("chaos_t", 0.0) < max_age:
            return tracked["chaos_txt"]
        txt = self.log(CHAOS)
        tracked["chaos_txt"] = txt
        tracked["chaos_t"] = now_m
        tracked["copies"] = berserker_resources(txt)
        tracked["aat_copies"] = set(aat_resources(txt))
        return txt

    def waves(self, state, tracked):
        # Sample every combat pass, including gaps between Chaos dispatches.
        # A native Bot carrier has no Chaos T record. A Warp Ship must have one.
        frame, ships = self.wave_snapshot(state, tracked)
        if getattr(self, "ui", None):
            chaos_txt = self._refresh_chaos_cache(
                tracked, force=bool(ships), max_age=1.8 if len(tracked.get("wave_stamps", ())) < 2 else 4.5
            )
        else:
            chaos_txt = None
            if "copies" not in tracked:
                tracked["copies"] = berserker_resources(self.log(CHAOS))
        candidates = []
        counts = tracked["counts"]
        if ships:
            evidence = carrier_evidence(chaos_txt if chaos_txt is not None else self.log(CHAOS), closed=False)
            flights = {f["ship"]: f for f in evidence["flights"]}
            for eid, ship in ships.items():
                if counts[eid] >= 3:
                    continue
                flight = flights.get(eid, {})
                passengers = unloading(frame | flight | ship, evidence)
                if passengers:
                    aim = [(a+b)/2 for a, b in zip(ship["shipPosition"], passengers[0]["position"])]
                    candidates.append((eid, aim, ("wave_1", "wave_2")))
        for enemy in frame["located"]:
            if enemy["resource"] in tracked["copies"] and counts["berserker"] < 4:
                x, y, z = enemy["position"]
                candidates.append((enemy["entity"], [x, y, z+.85], ("berserker",)))
                break
        mounted_w = self._is_walker_mounted()
        for eid, point, labels in candidates:
            if not (self._combat_aim(point, mounted=mounted_w)
                    or (getattr(self, "ui", None) and self._combat_aim(point, mounted=mounted_w))):
                continue
            # Reacquire after aiming. Never stamp pre-aim coordinates on a later PNG.
            live = self.view()
            if not live or live["avatar"] != state["avatar"]:
                return
            sample, current = self.wave_snapshot(live, tracked)
            if labels[0] == "berserker":
                sample["located"] = [r for r in sample["located"] if r["entity"] == eid
                                     and r["resource"] in tracked["copies"]]
            else:
                if eid not in current or current[eid]["shipResource"] != ships[eid]["shipResource"]:
                    continue
                if getattr(self, "ui", None):
                    evidence = carrier_evidence(self._refresh_chaos_cache(tracked, force=True), closed=False)
                    flights = {f["ship"]: f for f in evidence["flights"]}
                sample.update(flights.get(eid, {}))
                sample.update(current[eid])
                sample["located"] = unloading(sample, evidence)
            if not sample["located"]:
                continue
            self.tracking = sample
            try:
                self.capture(*labels)
            finally:
                self.tracking = None
            if labels[0] == "berserker":
                counts["berserker"] += 1
            else:
                counts[eid] += 1
                tracked["seen"].add(eid)
                tracked.setdefault("wave_stamps", {}).setdefault(eid, time.monotonic())

    def tank(self, target):
        identity = target["entity"]
        orig_resource = target.get("resource")
        has_live_ctrl = bool(getattr(self, "ui", None) and getattr(self, "ctrl", None)
                             and getattr(self, "input", None) and hasattr(self.ctrl, "call"))
        has_real_cfg = isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict)
        tank_start_av = None
        if getattr(self, "ui", None):
            st_t0 = self.view()
            if has_real_cfg and st_t0:
                tank_start_av = st_t0.get("avatar")
            if st_t0:
                self.auto_stim(st_t0)
                for foe in [t for t in live_targets(st_t0) if t["distance"] < 12.5][:2]:
                    if self.aim([foe["position"][0], foe["position"][1], foe["position"][2] + .85]):
                        self.act(mouse="left", seconds=.9, keys=("S",))
            if target.get("distance", 0) > 27.5:
                self.approach(target, 25.0, steps=8)
                cur0 = self.view()
                if not cur0:
                    return False
                if has_real_cfg and tank_start_av is not None and cur0.get("avatar") != tank_start_av:
                    return False
                refreshed = next((t for t in identified_targets(live_targets(cur0), self.nearby)
                                  if t["entity"] == identity), None)
                if refreshed:
                    if orig_resource and not refreshed.get("resource"):
                        refreshed = dict(refreshed, resource=orig_resource)
                    target = refreshed
        aim_pt = [target["position"][0], target["position"][1], target["position"][2] + (1.0 if getattr(self, "ui", None) else 0.0)]
        if not self.aim(aim_pt):
            return False
        self.tracking = {"strike": time.perf_counter_ns(), "entity": identity}
        try:
            self.event("aat_target", **self.tracking, resource=target.get("resource") or orig_resource)
            self.capture("aat_live")
            tank_pos = list(target["position"])
            if has_live_ctrl:
                # Throw ONE 3D-aimed Precision Strike from ~23.5m standoff and immediately sprint clear.
                if target.get("distance", 24.0) > 26.0:
                    self.approach(target, 23.5, steps=5)
                cur1 = self.view()
                if not cur1:
                    return False
                if has_real_cfg and tank_start_av is not None and cur1.get("avatar") != tank_start_av:
                    # Never throw orbital from a distant respawn point or march 90m back into a heavy pack.
                    return False
                self.auto_stim(cur1)
                ref1 = next((t for t in identified_targets(live_targets(cur1), self.nearby)
                             if t["entity"] == identity), None)
                if ref1:
                    if orig_resource and not ref1.get("resource"):
                        ref1 = dict(ref1, resource=orig_resource)
                    target = ref1
                    tank_pos = list(ref1["position"])
                self._aim_stratagem_point(tank_pos, base_lift=0.85)
                self.throw("orbital")
                time.sleep(.62)
                self._retreat_from_strike(tank_pos[0], tank_pos[1], distance=28.0, bursts=2)
                self.key("1", .18)
                self.aim([tank_pos[0], tank_pos[1], tank_pos[2] + .9])
            else:
                self.throw("orbital")
                if getattr(self, "ui", None) and "air" in DIALS:
                    time.sleep(.42)
                    self.aim(aim_pt)
                    self.throw("air")
                    self.act(keys=("S", "SHIFT"), seconds=1.5)
                    self.key("1", .18)
            loops = (12 if has_real_cfg else 26) if getattr(self, "ui", None) else 16
            used_air_aat = 0
            if tank_start_av is None and has_real_cfg:
                tank_start_av = (self.view() or {}).get("avatar")
            with self.during("aat", period=.27):
                for loop_i in range(loops):
                    current = self.view()
                    if not current:
                        if getattr(self, "ui", None):
                            current = self.wait_alive()
                        if not current:
                            return False
                    if has_real_cfg and tank_start_av is not None and current.get("avatar") != tank_start_av:
                        # Do not march back 75m into a heavy strider/fortress killzone across consecutive lives;
                        # resume normal combat until strike cooldown refreshes.
                        return False
                    if getattr(self, "ui", None):
                        self.auto_stim(current)
                        melee_t = [t for t in live_targets(current) if t["distance"] < 9.0 and t.get("entity") != identity]
                        if melee_t:
                            mx, my, mz = melee_t[0]["position"]
                            if self.aim([mx, my, mz + .85]):
                                self.act(mouse="left", seconds=.85, keys=("S",))
                    if has_live_ctrl and math.dist(current["position"][:2], tank_pos[:2]) > 38.0:
                        # A respawn outside tactical()'s 60m sphere hides live targets; return within 24m before judging death.
                        self.approach({"position": tank_pos}, 24.0, steps=18)
                        current = self.view()
                        if not current:
                            continue
                    targets = list(identified_targets(live_targets(current), self.nearby))
                    found = next((t for t in targets if t["entity"] == identity), None)
                    if not found and has_live_ctrl and target.get("resource"):
                        still_live = [r for r in self._locate_entity_resources(
                            {target["resource"]}, max_distance=90.0, require_living_health=True
                        ) if r["entity"] == identity]
                        if still_live:
                            found = still_live[0]
                    if not found:
                        # Loss of tracking only nominates candidates. A paired
                        # visual review must show the same wreck and turret.
                        if has_live_ctrl and math.dist(current["position"][:2], tank_pos[:2]) > 18.0:
                            self.approach({"position": tank_pos}, 15.5, steps=12)
                        wreck_pt = [tank_pos[0], tank_pos[1], tank_pos[2] + (0.5 if getattr(self, "ui", None) else 0.0)]
                        self.aim(wreck_pt)
                        time.sleep(3.6 if getattr(self, "ui", None) else 3)
                        if getattr(self, "ui", None):
                            self.aim(wreck_pt)
                            self.burst(1.5, "aat", period=.28)
                        return True
                    target = found
                    tank_pos = list(found["position"])
                    cur_pz = float(current["position"][2]) if world_position(current.get("position")) else tank_pos[2]
                    flat_aat = (not has_real_cfg) or (tank_pos[2] <= cur_pz + 2.2)
                    safe_to_dial_air = (
                        not has_real_cfg
                        or (flat_aat and sum(1 for t in live_targets(current) if t["distance"] < 15.0) == 0)
                    )
                    air_ticks = (6,) if has_real_cfg else (10, 19)
                    if has_live_ctrl and loop_i in air_ticks and used_air_aat < (1 if has_real_cfg else 2) and "air" in DIALS and safe_to_dial_air:
                        used_air_aat += 1
                        if found.get("distance", 24.0) > 27.0:
                            self.approach(found, 24.5, steps=4)
                        self._aim_stratagem_point(tank_pos, base_lift=0.85)
                        self.throw("air")
                        time.sleep(.65)
                        self._retreat_from_strike(tank_pos[0], tank_pos[1], distance=28.0, bursts=2)
                        self.key("1", .18)
                    if self.aim([tank_pos[0], tank_pos[1], tank_pos[2] + .9]):
                        self.act(mouse="left", seconds=.8, keys=("A" if loop_i % 2 else "D",) if has_real_cfg else ())
                    time.sleep(.35)
            if has_real_cfg:
                skipped_aats = getattr(self, "_skipped_aat_until", None)
                if skipped_aats is None:
                    skipped_aats = {}
                    self._skipped_aat_until = skipped_aats
                skipped_aats[identity] = time.monotonic() + 140.0
            return False
        finally:
            self.tracking = None

    def _sample_carrier_unload(self, carrier_row, tracked):
        """Sample immediately and close in short 2-step hops to ~44m (<60m tactical passenger sphere and <80m nearby ship
        sphere) so the carrier never departs during a long pre-sample approach."""
        cid = carrier_row["entity"]
        cur_carrier = carrier_row
        for _ in range(9):
            st_w = self.view()
            if not st_w:
                break
            self.auto_stim(st_w)
            for foe in [t for t in live_targets(st_w) if t["distance"] < 7.5][:1]:
                if self.aim([foe["position"][0], foe["position"][1], foe["position"][2] + .85]):
                    self.act(mouse="left", seconds=.75, keys=("S",))
                st_w = self.view()
                if not st_w:
                    break
            if not st_w:
                break
            self.waves(st_w, tracked)
            if cid in tracked["seen"]:
                return True
            nb_c = getattr(self, "_last_nearby", None) or []
            still_air = next((r for r in nb_c if r["entity"] == cid and r["resource"] in CARRIER_SHIPS
                              and airborne(r.get("position"), st_w["position"])), None)
            if not still_air:
                far_c = [
                    r for r in self._locate_entity_resources(CARRIER_SHIPS, max_distance=145.0, require_living_health=False)
                    if r["entity"] == cid and airborne(r.get("position"), st_w["position"])
                ]
                still_air = far_c[0] if far_c else None
            if not still_air:
                break
            cur_carrier = still_air
            has_real_cfg = isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict)
            stop_r = 34.0 if has_real_cfg else 44.0
            if math.dist(cur_carrier["position"][:2], st_w["position"][:2]) > stop_r + 2.0:
                self.approach(cur_carrier, stop_r, steps=2)
            else:
                time.sleep(.42)
        return cid in tracked["seen"]

    def observe_life(self, view, *, alive):
        """Count observed deaths and avatar replacements once, never a missing poll."""
        avatar = view.get("avatar")
        if alive:
            if self.living_avatar and avatar != self.living_avatar:
                self.mission["deaths"] += 1
            self.living_avatar = avatar
        elif (self.living_avatar and view.get("state") == 4
              and ("local player is not alive" in (view.get("wait_reason") or "")
                   or (avatar == self.living_avatar and (view.get("health") or {}).get("current", 1) <= 0))):
            # tactical_ready can report death with neither an avatar nor HP.
            self.mission["deaths"] += 1
            self.living_avatar = None

    def combat_action(self, state, target, action, **controls):
        if not self.soaking:
            return self.act(**controls)

        def sample():
            view = self.view()
            if (not view or view["avatar"] != state["avatar"] or not active_view(view)
                    or not math.isfinite(view["health"]["maximum"])):
                return None
            return next((t for t in identified_targets(live_targets(view), self.nearby)
                         if t["entity"] == target["entity"] and t["entity"] != view["avatar"]), None)

        before = sample()
        if not before:
            return 0, 0
        start, end = self.act(**controls)
        down, up = self.input.pressed_ns, self.input.released_ns
        after = sample()
        if not after or getattr(self.input, "focus_lost", False):
            return 0, 0
        require(start <= down < up <= end, "missing or stale combat input timestamps")
        up = min(up, down + round(controls["seconds"] * 1e9))
        self.report["combat"].append(dict(startNs=down, endNs=up, alive=True, action=action,
                                          mission=self.mission["number"], avatar=state["avatar"],
                                          target=target["entity"], targetHp=before["health"]["current"],
                                          targetHpAfter=after["health"]["current"], distance=before["distance"]))
        self.credited_ns += up - down
        return down, up

    def fight(self):
        """Accumulate active time, excluding loads, death, idle, review, OCR and call-ins."""
        intervals = self.report["combat"]
        end = self.soak_deadline if self.soaking else time.monotonic()+1800
        seconds, counter = 0., 0
        self.report["combatStartNs"] = time.perf_counter_ns()
        tracked = {"first": {}, "arrivals": {}, "counts": Counter(), "seen": set(), "wave_stamps": {}}
        stim = last_sample = last_tank = 0.
        tank_seen = False
        is_live = bool(getattr(self, "ui", None))
        shots_on_life = 0
        weapon_slot = 1
        fight_seaf_calls = 0
        last_patrol_t = time.monotonic()
        last_seaf_t = time.monotonic()
        last_wave_chase_t = 0.0
        last_seek_counter = 0
        patrol_idx = 0
        mounted_bursts_by_id: Counter[int] = Counter()
        has_real_cfg = isinstance(getattr(getattr(self, "ctrl", None), "config", None), dict)
        if is_live and has_real_cfg and not self.soaking:
            if self._try_mount_combat_walker():
                pass
            else:
                st_entry = self.view()
                if st_entry:
                    self.auto_stim(st_entry)
                    entry_foes = live_targets(st_entry)
                    if len(entry_foes) >= 6:
                        # Break out of any 15+ enemy encirclement that converged while filming shuttle() overhead.
                        near_pack = entry_foes[:6]
                        mx = sum(t["position"][0] for t in near_pack) / len(near_pack)
                        my = sum(t["position"][1] for t in near_pack) / len(near_pack)
                        self._retreat_from_strike(mx, my, distance=28.0, bursts=2)
                self.key("1", .18)
                self.act(keys=("R",), seconds=.14)
                self.act(keys=("S", "A"), seconds=1.55)
                self.act(keys=("S", "D"), seconds=1.50)
        patrol_pts: list[tuple[float, float]] = []
        last_chased_dispatch = 0
        if is_live and not self.soaking:
            if not self._is_walker_mounted():
                # Switch off slow-spinup Slot-3 LAS-98 onto instant-fire Slot-1 Primary Rifle for melee swarm defense.
                self.key("1", .2)
            init_chaos = self._refresh_chaos_cache(tracked, force=True)
            anchors0 = transport_dispatch_anchors(init_chaos)
            last_chased_dispatch = anchors0[-1][0] if anchors0 else 0
            base_pos = getattr(self, "_drop_pos", None) or (self.view() or {}).get("position") or [0.0, 0.0, 0.0]
            bx, by = float(base_pos[0]), float(base_pos[1])
            patrol_pts = [
                (bx, by),
                (bx + 85.0, by),
                (bx, by + 85.0),
                (bx - 85.0, by),
                (bx, by - 85.0),
            ]
            if getattr(self, "empire_first_scout", None) and world_position(self.empire_first_scout.get("position")):
                sx, sy = self.empire_first_scout["position"][:2]
                patrol_pts.insert(1, (float(sx), float(sy)))
        while time.monotonic() < end:
            if self.soaking:
                if self.credited_ns >= self.target_ns:
                    return
                seconds = self.credited_ns / 1e9
            state = self.view()
            if not state:
                time.sleep(.35)
                continue
            if is_live and state["avatar"] != getattr(self, "_last_alive_avatar", state["avatar"]):
                self._last_alive_avatar = state["avatar"]
                self._total_respawns = int(getattr(self, "_total_respawns", 0)) + 1
                shots_on_life = 0
                weapon_slot = 1
                self.event("respawned", avatar=state["avatar"], position=state.get("position"))
                self.act(keys=("W", "SHIFT"), seconds=1.0)
                continue
            if time.monotonic()-last_sample > 15:
                self.private()
                if not self.soaking:
                    self.capture("combat")
                if not self.soaking and counter in (14, 46) and is_live and min((t["distance"] for t in live_targets(state)), default=99.0) > 18.0:
                    self.act(dy=-1350, seconds=.25)
                    for _ in range(4):
                        self.capture("sky")
                        self.act(dx=1600, seconds=.22)
                    self.act(dy=1350, seconds=.25)
                self.event("combat", active=seconds, targets=len(state.get("targets") or []))
                last_sample = time.monotonic()
            hp_thresh = .84 if is_live else .78
            stim_cd = 3.8 if is_live else 4.5
            if state["health"]["current"] < hp_thresh*state["health"]["maximum"] and time.monotonic()-stim > stim_cd:
                self.key("V")
                self._last_stim_t = stim = time.monotonic()
            if not self.soaking and getattr(self, "empire_dual_pending", False) and self._empire_second_walker_ready():
                if is_live and has_real_cfg:
                    self._dismount_combat_walker()
                self.empire_finish_dual()
                self._last_mount_try_t = 0.0
                weapon_slot = 1
                continue
            is_mounted = self._is_walker_mounted() if (is_live and has_real_cfg and not self.soaking) else False
            if is_live and has_real_cfg and not self.soaking and not is_mounted:
                is_mounted = self._try_mount_combat_walker()
                if is_mounted:
                    state = self.view() or state
            if (is_mounted and getattr(self, "empire_first_scout", None)
                    and getattr(self, "_combat_walker_eid", None) == self.empire_first_scout.get("entity")
                    and world_position(state.get("position"))):
                self.empire_first_scout["position"] = list(state["position"])
                if getattr(self, "empire_dual_pending", False) and has_real_cfg and counter % 3 == 0:
                    first_eid_chk = self.empire_first_scout.get("entity")
                    w_rows = self._locate_entity_resources(set(EXOS), max_distance=22.0, require_living_health=True)
                    w_cur = next((r for r in w_rows if r["entity"] == first_eid_chk), None)
                    w_hp = w_cur.get("hp") if isinstance(w_cur, dict) else None
                    w_max = (w_cur.get("max_hp") or 3000) if isinstance(w_cur, dict) else 3000
                    if isinstance(w_hp, (int, float)) and w_hp <= max(950, round(0.42 * max(1000, w_max))):
                        # Park Walker #1 intact (~42% HP) before it can be destroyed in combat, then draw aggro away
                        # so walkers=2 succeeds on the very first 508s cooldown and fresh Walker #2 takes over!
                        foes_near = live_targets(state)
                        if foes_near:
                            fx_m = sum(t["position"][0] for t in foes_near[:4]) / min(4, len(foes_near))
                            fy_m = sum(t["position"][1] for t in foes_near[:4]) / min(4, len(foes_near))
                            self._retreat_from_strike(fx_m, fy_m, distance=22.0, bursts=2)
                        st_park = self.view() or state
                        if world_position(st_park.get("position")):
                            self.empire_first_scout["position"] = list(st_park["position"])
                        self._preserve_dual_walker_eid = first_eid_chk
                        self._dismount_combat_walker()
                        is_mounted = False
                        px_w, py_w = self.empire_first_scout["position"][:2]
                        self._retreat_from_strike(px_w, py_w, distance=28.0, bursts=2)
                        self.key("1", .18)
                        state = self.view() or st_park
            wave_stamps = tracked["wave_stamps"]
            need_wave = (
                len(wave_stamps) == 0
                or (len(wave_stamps) == 1 and time.monotonic() - min(wave_stamps.values()) >= 31.0)
                or (len(wave_stamps) >= 2
                    and max(wave_stamps.values()) - min(wave_stamps.values()) < 30.5
                    and time.monotonic() - min(wave_stamps.values()) >= 31.0)
            )
            need_bz = tracked["counts"]["berserker"] == 0 or (tracked["counts"]["berserker"] < 2 and counter % 4 == 0)
            if self.soaking:
                targets = list(identified_targets(live_targets(state), self.nearby))
            elif (not is_live) or need_wave or need_bz or (counter % 7 == 0):
                self.waves(state, tracked)
            elif not tank_seen and (counter % 2 == 0):
                self._last_nearby = self.nearby()
            if is_live and not self.soaking:
                nb_now = getattr(self, "_last_nearby", None) or self.nearby()
                moved_for_scene = False
                close_threat_cnt = sum(1 for t in live_targets(state) if t["distance"] < 13.5)
                ambient_cap = 14 if is_mounted else 10
                can_advance = (
                    counter >= 3
                    and (counter - last_seek_counter >= 7)
                    and close_threat_cnt < (3 if is_mounted else 2)
                    and len(live_targets(state)) <= ambient_cap
                )
                wave_stamps = tracked["wave_stamps"]
                need_wave = (
                    len(wave_stamps) == 0
                    or (len(wave_stamps) == 1 and time.monotonic() - min(wave_stamps.values()) >= 31.0)
                    or (len(wave_stamps) >= 2
                        and max(wave_stamps.values()) - min(wave_stamps.values()) < 30.5
                        and time.monotonic() - min(wave_stamps.values()) >= 31.0)
                )
                # 1. Immediate local opportunities already inside <80m nearby() (fast, no long march):
                if need_wave:
                    air_carriers = [
                        r for r in nb_now
                        if r["resource"] in CARRIER_SHIPS
                        and airborne(r.get("position"), state["position"])
                        and r["entity"] not in tracked["seen"]
                    ]
                    if air_carriers:
                        c0 = min(air_carriers, key=lambda r: r["distance"])
                        self._sample_carrier_unload(c0, tracked)
                        moved_for_scene = True
                if (not moved_for_scene and tracked["counts"]["berserker"] == 0
                        and (is_mounted or close_threat_cnt == 0) and len(live_targets(state)) <= ambient_cap):
                    bz_local = next((r for r in nb_now if r["resource"] in tracked["copies"]), None)
                    if bz_local:
                        if bz_local["distance"] > 24.0:
                            self.approach(bz_local, 21.0, steps=4)
                        st_bz = self.view()
                        if st_bz:
                            self.waves(st_bz, tracked)
                            moved_for_scene = True
                # 1b. Time-sensitive carrier interception: track live airborne carriers out to 185m (matching Chaos
                #     FindDiegeticRingAnchor 85..175m) and close ~90m across up to 5 hops into <50m unload range.
                if (not moved_for_scene and need_wave and (is_mounted or close_threat_cnt == 0)
                        and len(live_targets(state)) <= ambient_cap
                        and time.monotonic() - last_wave_chase_t >= 20.0):
                    self._refresh_chaos_cache(tracked, max_age=1.5)
                    far_carriers = [
                        c for c in self._locate_entity_resources(
                            CARRIER_SHIPS, max_distance=185.0, require_living_health=False
                        )
                        if c["entity"] not in tracked["seen"]
                        and airborne(c.get("position"), state["position"])
                    ]
                    chase_pt = None
                    chase_cid = None
                    prev_c_dist = None
                    if far_carriers:
                        best_c = min(far_carriers, key=lambda r: r["distance"])
                        chase_pt = best_c["position"]
                        chase_cid = best_c["entity"]
                        prev_c_dist = float(best_c.get("distance", 185.0))
                    else:
                        anchors = transport_dispatch_anchors(tracked.get("chaos_txt", ""), max_age_seconds=14.0)
                        if anchors and anchors[-1][0] > last_chased_dispatch:
                            cand_ord, anc = anchors[-1]
                            if math.dist(anc[:2], state["position"][:2]) <= 180.0:
                                last_chased_dispatch = cand_ord
                                chase_pt = anc
                    if chase_pt is not None:
                        last_wave_chase_t = time.monotonic()
                        moved_for_scene = True
                        for _ in range(5):
                            self.approach({"position": chase_pt}, 34.0, steps=4)
                            st_a = self.view()
                            if not st_a or (not is_mounted and sum(1 for t in live_targets(st_a) if t["distance"] < 9.5) >= 2):
                                break
                            self.waves(st_a, tracked)
                            if chase_cid is not None and chase_cid in tracked["seen"]:
                                break
                            nb_a = getattr(self, "_last_nearby", None) or []
                            found_c = next(
                                (r for r in nb_a if r["resource"] in CARRIER_SHIPS
                                 and airborne(r.get("position"), st_a["position"])
                                 and r["entity"] not in tracked["seen"]),
                                None,
                            )
                            if found_c:
                                self._sample_carrier_unload(found_c, tracked)
                                break
                            live_far = [
                                c for c in self._locate_entity_resources(
                                    CARRIER_SHIPS, max_distance=195.0, require_living_health=False
                                )
                                if c["entity"] not in tracked["seen"]
                                and airborne(c.get("position"), st_a["position"])
                            ]
                            if chase_cid is not None:
                                cur_c = next((c for c in live_far if c["entity"] == chase_cid), None)
                                if not cur_c:
                                    break
                                cur_d = float(cur_c.get("distance", 195.0))
                                if prev_c_dist is not None and cur_d > prev_c_dist + 10.0:
                                    break
                                chase_pt = cur_c["position"]
                                prev_c_dist = cur_d
                            elif live_far:
                                best_l = min(live_far, key=lambda r: r["distance"])
                                chase_cid = best_l["entity"]
                                chase_pt = best_l["position"]
                                prev_c_dist = float(best_l.get("distance", 195.0))
                # 2. Advance in bounded ~22m hops toward an unfilmed CIS AAT or Berserker when local threats are clear.
                if not moved_for_scene and can_advance:
                    if (not moved_for_scene and not tank_seen
                            and seconds >= 35.0
                            and time.monotonic() - last_tank > 32.0):
                        aat_cand = next((r for r in nb_now if str(r.get("resource", "")).lower() in tracked["aat_copies"]), None)
                        if not aat_cand:
                            far_aat = self._locate_entity_resources(
                                tracked["aat_copies"], max_distance=360.0, require_living_health=True
                            )
                            if far_aat:
                                aat_cand = far_aat[0]
                        if aat_cand and aat_cand["distance"] > 24.0:
                            last_seek_counter = counter
                            moved_for_scene = True
                            self.approach(aat_cand, 24.0, steps=4)
                    if (not moved_for_scene and tracked["counts"]["berserker"] == 0
                            and (len(wave_stamps) >= 1 or seconds >= 60.0)):
                        far_bz = self._locate_entity_resources(
                            set(tracked["copies"]), max_distance=240.0, require_living_health=True
                        )
                        if far_bz:
                            last_seek_counter = counter
                            moved_for_scene = True
                            self.approach(far_bz[0], 24.0, steps=3)
                            st_bz2 = self.view()
                            if st_bz2:
                                self.waves(st_bz2, tracked)
                    if not moved_for_scene and (not tank_seen or tracked["counts"]["berserker"] == 0) and patrol_pts and (
                            time.monotonic() - last_patrol_t >= 36.0):
                        last_patrol_t = time.monotonic()
                        last_seek_counter = counter
                        moved_for_scene = True
                        wx, wy = patrol_pts[patrol_idx % len(patrol_pts)]
                        if math.dist([wx, wy], state["position"][:2]) < 24.0:
                            patrol_idx += 1
                            wx, wy = patrol_pts[patrol_idx % len(patrol_pts)]
                        self.approach({"position": [wx, wy, state["position"][2]]}, 20.0, steps=4)
                        patrol_idx += 1
                if moved_for_scene:
                    state = self.view()
                    if not state:
                        continue
                    self.waves(state, tracked)
                    nb_now = getattr(self, "_last_nearby", None) or self.nearby()
                    if need_wave:
                        air_c2 = [
                            r for r in nb_now
                            if r["resource"] in CARRIER_SHIPS
                            and airborne(r.get("position"), state["position"])
                            and r["entity"] not in tracked["seen"]
                        ]
                        if air_c2:
                            self._sample_carrier_unload(min(air_c2, key=lambda r: r["distance"]), tracked)
                            state = self.view()
                            if not state:
                                continue
                            nb_now = getattr(self, "_last_nearby", None) or self.nearby()
                # Call at most ONE distant friendly squad reinforcement during fight() when reinforcements are healthy;
                # repeated close-range SEAF calls spawn AI Squad Leaders that drop Orbital Barrages / 500kg Bombs on the player.
                near_d = min((t["distance"] for t in live_targets(state)), default=99.0)
                if ("seaf" in DIALS and not is_mounted and fight_seaf_calls < 1 and seconds >= 120.0
                        and int(getattr(self, "_total_respawns", 0)) <= 1
                        and near_d > 18.0 and time.monotonic() - last_seaf_t > 160.0):
                    fight_seaf_calls += 1
                    last_seaf_t = time.monotonic()
                    try:
                        self.act(dy=-180, seconds=.12)
                        self.throw("seaf")
                        self.act(dy=180, seconds=.12)
                        self.act(dx=1800, seconds=.18)
                        self.act(keys=("W", "SHIFT"), seconds=1.35)
                        self.act(keys=("W", "SHIFT"), seconds=1.35)
                        self.key("1" if weapon_slot == 1 else "2", .18)
                    except Exception:
                        pass
                    state = self.view()
                    if not state:
                        continue
                    nb_now = self.nearby()
                    self._last_nearby = nb_now
                targets = list(identified_targets(live_targets(state), lambda: nb_now))
            elif not self.soaking:
                state = self.view()
                if not state:
                    continue
                targets = list(identified_targets(live_targets(state), self.nearby))
            if not targets:
                if is_live:
                    from mission_driver import face_waypoint
                    far_h = self._locate_distant_hostiles(state, max_distance=320.0)
                    if far_h and face_waypoint(self.ctrl, self.input, far_h[0]["position"][0], far_h[0]["position"][1]):
                        self.act(keys=("W", "SHIFT"), seconds=1.45)
                        continue
                self.act(keys=("W", "SHIFT"), seconds=1., dx=190)
                continue
            if self.soaking:
                heavy = None
            elif is_live:
                res_by_id = {n["entity"]: str(n.get("resource", "")).lower() for n in nb_now}
                skipped_aats_now = getattr(self, "_skipped_aat_until", None) or {}
                now_aat_t = time.monotonic()
                aat_targets = sorted(
                    (
                        dict(r, resource=res_by_id.get(r["entity"], ""))
                        for r in targets
                        if str(r.get("resource") or res_by_id.get(r["entity"], "")).lower() in tracked["aat_copies"]
                        and skipped_aats_now.get(r["entity"], 0.0) <= now_aat_t
                    ),
                    key=lambda r: (r.get("health", {}).get("maximum", 9999), r.get("distance", 99.0)),
                )
                heavy = (
                    aat_targets[0]
                    if (not tank_seen
                        and aat_targets
                        and (not is_mounted or seconds >= 190.0 or not getattr(self, "empire_dual_pending", False))
                        and (not is_mounted or mounted_bursts_by_id[int(getattr(self, "_combat_walker_eid", 0) or 0)] >= 14 or seconds >= 280.0)
                        and sum(1 for t in live_targets(state)
                                if t["distance"] < 9.5 and t.get("entity") != aat_targets[0]["entity"]) < 2
                        and (len(tracked["seen"]) >= 1 or seconds >= 35.0))
                    else None
                )
                tank_cd = 115.0 if tank_seen else 32.0
            else:
                heavy = next((r for r in targets if r["health"]["maximum"] >= 1200), None)
                tank_cd = 95.0
            if heavy and time.monotonic()-last_tank > tank_cd:
                if is_live and has_real_cfg and is_mounted:
                    if heavy.get("distance", 0.0) > 26.0:
                        self.approach(heavy, 24.5, steps=6)
                    st_pre_t = self.view()
                    if st_pre_t:
                        w_btn = "right" if self.mode == "empire" else "left"
                        for esc_f in [t for t in live_targets(st_pre_t)
                                      if t["distance"] < 15.0 and t.get("entity") != heavy["entity"]][:2]:
                            if self._combat_aim([esc_f["position"][0], esc_f["position"][1], esc_f["position"][2] + .85],
                                                mounted=True):
                                self.act(mouse=w_btn, seconds=1.25, keys=("S",))
                    self._dismount_combat_walker()
                    is_mounted = False
                tank_seen = self.tank(heavy) or tank_seen
                last_tank = time.monotonic()
                if is_live:
                    self._last_mount_try_t = 0.0
                    weapon_slot = 1
                continue
            if is_live:
                min_pref = 9.0 if is_mounted else 4.5
                max_pref = 78.0 if is_mounted else 55.0
                ordered = sorted(targets, key=lambda r: (0 if min_pref <= r["distance"] <= max_pref else 1, r["distance"]))
            else:
                ordered = targets
            target = None
            for cand in ordered[:4]:
                cx, cy, cz = cand["position"]
                if self._combat_aim([cx, cy, cz + .85], mounted=is_mounted):
                    target = cand
                    break
            if not target:
                if is_live and ordered and ordered[0]["distance"] < (9.5 if is_mounted else 5.5):
                    self.act(keys=("S",) if is_mounted else ("S", "SHIFT"), seconds=.9 if is_mounted else .7)
                continue
            counter += 1
            if is_live and not is_mounted:
                shots_on_life += 1
                # Slot 1 carries 8 spare magazines (~32 4-tick cycles); switch at 28 ticks (7 mags used, 1+ in reserve)
                # so the player never dry-fires an empty rifle, then switch at 44 ticks to infinite-ammo Slot 3 LAS-98.
                if shots_on_life == 28 and weapon_slot == 1:
                    self.key("2", .18)
                    weapon_slot = 2
                elif shots_on_life >= 44 and weapon_slot in (1, 2):
                    if state["avatar"] == getattr(self, "_las98_avatar", None):
                        self.select_support_weapon()
                        weapon_slot = 3
                    elif shots_on_life == 44 and weapon_slot == 2:
                        self.key("1", .18)
                        weapon_slot = 1
                    elif shots_on_life % 16 == 0:
                        next_slot = 2 if weapon_slot == 1 else 1
                        self.key(str(next_slot), .18)
                        weapon_slot = next_slot
            if is_live and is_mounted:
                cur_w_eid = int(getattr(self, "_combat_walker_eid", 0) or 0)
                if counter % 8:
                    action = "fight"
                    action_seconds = 1.95 if self.mode == "empire" else 1.65
                    w_mouse = (
                        "left"
                        if (self.mode != "empire"
                            or (counter % 11 == 0 and target["health"]["maximum"] >= 450 and target["distance"] >= 14.0))
                        else "right"
                    )
                    move_key = "S" if target["distance"] < 12.0 else ("A" if counter % 2 else "D")
                    start, finish = self.act(mouse=w_mouse, seconds=action_seconds, keys=(move_key,))
                    mounted_bursts_by_id[cur_w_eid] += 1
                    max_w_bursts = 46 if self.mode == "clones" else 52
                    if cur_w_eid > 0 and mounted_bursts_by_id[cur_w_eid] >= max_w_bursts:
                        spent = getattr(self, "_spent_walkers", None)
                        if spent is None:
                            spent = set()
                            self._spent_walkers = spent
                        spent.add(cur_w_eid)
                        self._dismount_combat_walker()
                        self.key("1", .18)
                        weapon_slot = 1
                else:
                    action, action_seconds = "strafe", 1.70
                    w_strafe = ("S",) if target["distance"] < 16.0 else ("A" if (counter // 8) % 2 else "D",)
                    start, finish = self.act(keys=w_strafe, seconds=action_seconds)
            elif counter % 4:
                # 3 x 1.52s bursts (4.56s) leaves 3-4 rounds chambered in the 45-round magazine so burst #3 never dry-fires
                # and R triggers a fast ~1.8s tactical reload rather than a 3.0s empty-chamber bolt rack.
                on_foot_sec = 1.90 if weapon_slot == 3 else 1.52
                action, action_seconds = "fight", (on_foot_sec if is_live else 1.25)
                move_key = "S" if (is_live and target["distance"] < 11.5) else ("A" if counter % 2 else "D")
                start, finish = self.combat_action(state, target, action, mouse="left",
                                                   seconds=action_seconds, keys=(move_key,))
            else:
                if not is_live:
                    self.act(keys=("R",), seconds=.12)
                    action, action_seconds = "strafe", 1.
                    start, finish = self.combat_action(state, target, action, seconds=action_seconds,
                                                       keys=("W" if target["distance"] > 20 else "S",))
                elif weapon_slot in (1, 2):
                    # Walking without SHIFT never interrupts reloading in Helldivers 2; re-tap R between the two walking
                    # strafes so even a mid-reload Stalker/explosion flinch completes the reload cleanly.
                    self.act(keys=("R",), seconds=.14)
                    action, action_seconds = "strafe", 1.65
                    k1 = ("S", "A") if target["distance"] < 26.0 else ("A",)
                    k2 = ("S", "D") if target["distance"] < 26.0 else ("D",)
                    s1, f1 = self.combat_action(state, target, action, keys=k1, seconds=action_seconds)
                    if self.soaking:
                        if s1 and self.credited_ns < self.target_ns:
                            self.act(keys=("R",), seconds=.10)
                            self.combat_action(state, target, action, keys=k2, seconds=action_seconds)
                        continue
                    elif has_real_cfg:
                        mid_st = self.view()
                        if mid_st and mid_st["avatar"] == state["avatar"]:
                            f1_c = min(f1, s1 + round(action_seconds * 1e9))
                            intervals.append(dict(startNs=s1, endNs=f1_c, alive=True, action=action,
                                                  target=target["entity"], targetHp=target["health"]["current"],
                                                  avatar=mid_st["avatar"], distance=target["distance"]))
                            seconds += (f1_c - s1) / 1e9
                        self.act(keys=("R",), seconds=.10)
                        start, finish = self.act(keys=k2, seconds=action_seconds)
                    else:
                        start, finish = s1, f1
                else:
                    # Slot 3 LAS-98 beam cannon needs no R reload; vent heat during one 1.70s lateral walking strafe.
                    action, action_seconds = "strafe", 1.70
                    k3 = ("S", "A" if (counter // 4) % 2 else "D") if target["distance"] < 26.0 else ("A" if (counter // 4) % 2 else "D",)
                    start, finish = self.combat_action(state, target, action, keys=k3, seconds=action_seconds)
            if self.soaking:
                continue
            after = self.view()
            if after and after["avatar"] == state["avatar"]:
                # Preserve the full input receipt, but never credit post-release settling time.
                finish = min(finish, start + round(action_seconds * 1e9))
                intervals.append(dict(startNs=start, endNs=finish, alive=True, action=action,
                                      target=target["entity"], targetHp=target["health"]["current"],
                                      avatar=after["avatar"], distance=target["distance"]))
                seconds += (finish-start)/1e9
            if (seconds >= self.opts.combat_seconds and tank_seen and len(tracked["seen"]) >= 2
                    and not getattr(self, "empire_dual_pending", False)):
                evidence = carrier_evidence(self.log(CHAOS), closed=False)
                if populated_waves(evidence, seconds) and filmed_waves(
                        self.report["frames"], evidence, self.report["combatStartNs"], time.perf_counter_ns()):
                    break
        else:
            if self.soaking:
                raise SoakBudget("wall-clock budget reached")
            raise Blocked("combat budget exhausted before active time, AAT, Chaos unloads, carriers or Berserker")
        self.report["activeSeconds"] = combat_seconds(intervals)
        self.report["transportIds"] = sorted(tracked["seen"])
        self.report["finishedNs"] = time.perf_counter_ns()
        if is_live and has_real_cfg:
            self._dismount_combat_walker()

    def soak_receipt(self, cursor, *, at_start=False):
        accepted = cursor.accepted
        missions = operation_receipt(self.session / "backend",
                                     through_start=accepted["timeUtc"] if at_start else None)["missions"]
        latest = missions[-1]
        require(len(missions) == self.mission["number"] and latest["difficulty"] == 12
                and latest["planetIndex"] == self.opts.planet
                and latest["start"]["timeUtc"] == accepted["timeUtc"]
                and all(accepted.get(k, 12) == 12 for k in ("difficulty", "difficultyType")), "wrong D12 operation")
        return latest

    def soak_return(self, natural):
        """Retire this Ready cursor only at its own end or our bounded leave."""
        cursor = self.cursor
        require(cursor and cursor.accepted, "end without an accepted Ready")
        try:
            cursor.read()  # Also catch the end immediately after the last credited burst.
        except MissionEnded:
            natural = True
        self.cursor = None
        row = self.mission
        row["start"] = cursor.accepted

        if not natural:
            self.private()
            try:
                self.driver.leave(load_timeout=120, settle=0)
            except Exception:
                # A normal end can also race the host leave request.
                if self.soak_receipt(cursor)["state"] != "ended":
                    raise
                natural = True

        last_menu, since = None, 0.

        def on_ship():
            nonlocal last_menu, since
            view = self.driver.view()
            if (view.get("state") == 3 and view.get("transition") == 0 and not view.get("popup")
                    and view.get("menu") in (None, 0, 13)):
                menu = view.get("menu") or 0
                if menu != last_menu:
                    last_menu, since = menu, time.monotonic()
                if time.monotonic()-since >= 2:
                    return view
            else:
                last_menu = None

        ship = wait_for(self.check, on_ship, 150, "ship or debrief", .5)
        latest = self.soak_receipt(cursor)
        if natural or ship.get("menu") == 13:
            require(latest["state"] == "ended", "unreconciled mission end")
        if latest["state"] == "ended":
            require(latest["participants"] == 1, "non-solo D12 result")
        if ship.get("menu") == 13:
            # Recheck the menu before dismissing the ordinary solo debrief.
            if (on_ship() or {}).get("menu") == 13:
                self.key("ESC")
        wait_for(self.check, lambda: (v := on_ship()) and not v.get("menu"), 45, "idle ship after D12", .5)
        self.private()
        row.update(receipt=latest, returned=True,
                   outcome=("won" if latest["missionSuccess"] else "lost") if latest["state"] == "ended" else "left")

    def soak_missions(self):
        self.credited_ns = 0
        self.target_ns = max(SOAK_MIN_SECONDS, self.opts.combat_seconds) * 1_000_000_000
        deadline = time.monotonic() + self.opts.soak_budget_seconds
        self.report.update(missions=[], creditedSeconds=0., deaths=0, stop="aborted")
        for number in range(1, self.opts.max_missions + 1):
            if time.monotonic() >= deadline:
                self.report["stop"] = "wall-clock budget"
                break
            self.soak_deadline = deadline
            self.cursor = self.living_avatar = self._last_alive_avatar = None
            keys = ("selection", "difficulty", "briefing", "slots", "picks", "runtime", "landedNs", "avatar")
            for key in keys:
                self.report.pop(key, None)
            row = self.mission = dict(number=number, deaths=0, returned=False, outcome="incomplete")
            self.report["missions"].append(row)
            start = self.credited_ns
            ended = expired = False
            try:
                try:
                    self.deploy(walker="scout" if self.mode == "empire" else "assault")
                    self.fight()
                    self.check()
                except MissionEnded as boundary:
                    require(self.cursor is None or self.cursor is boundary.cursor, "wrong Ready cursor")
                    self.cursor, ended = boundary.cursor, True
                except SoakBudget:
                    expired = True
                finally:
                    # Ship return and unassisted shutdown have their own bounded waits.
                    self.soak_deadline = None
                if self.cursor or not expired:
                    self.soak_return(ended)
            finally:
                row.update({k: self.report[k] for k in keys if k in self.report})
                row["creditedSeconds"] = (self.credited_ns - start) / 1e9
                self.report["creditedSeconds"] = self.credited_ns / 1e9
                self.report["deaths"] += row["deaths"]
            if self.credited_ns >= self.target_ns:
                combat_seconds(self.report["combat"], max(SOAK_MIN_SECONDS, self.opts.combat_seconds))
                self.report["stop"] = "target reached"
                return
            if expired:
                self.report["stop"] = "wall-clock budget"
                break
        else:
            self.report["stop"] = "mission limit"

    def run(self):
        from hd2h import mission, navigate
        exo45_only = bool(getattr(self.opts, "_exo45_only", False))
        if self.soaking or exo45_only:
            navigate.to_ship(self.paths, self.manifest, note=lambda *_: self.guard(), settle=5)
            require(self.ctrl.call("inspect")["state"] == 3, "did not reach ship")
            if exo45_only:
                wait_for(self.check,
                         lambda: (s := self.capture("ship_ready")) is not None
                         and includes(self.text(s, (0, 0, .45, .16)), "RSD"),
                         25, "RSD ship HUD after defrost", .6)
                _, fwd = self.ship_pos()
                self.ship_yaw = math.degrees(math.atan2(fwd[0], fwd[1])) if fwd else 0.0
        else:
            self.ship()
            if self.mode == "empire":
                self.permits()
        _, _, reader, self.driver = mission._context(self.paths, self.manifest, lambda *_: self.guard())
        try:
            if self.soaking:
                state = self.driver.game_state

                def checked_state():
                    self.check()
                    return state()

                self.driver.game_state = checked_state
                return self.soak_missions()
            if exo45_only:
                self.deploy(walker="scout", quick=True)
                self.fire_walker(self.deliver("scout"))
            elif self.mode == "empire":
                self.deploy(walker="scout")
                self.empire_walkers()
                self.shuttle()
                self.fight()
            else:
                self.deploy(walker="assault")
                self.shuttle()
                self.fire_walker(self.deliver("assault"))
                self.fight()
            self.check()
            self.cursor = None
            self.driver.leave()
            wait_for(self.check, lambda: self.driver.view().get("state") == 3 and not self.driver.view().get("menu"),
                     120, "ship after D12")
            self.capture("returned_to_ship")
        finally:
            try:
                reader.close()
            finally:
                save(self.dir / "actions.json", self.report)


def replay_mounts(camera, hud, report, *, extra_logs=None, expected_exos=("EXO-45", "EXO-49")):
    mounts = report["mounts"]
    require([m.get("exo") for m in mounts] == list(expected_exos)
            and len({m.get("entity") for m in mounts}) == len({m.get("walker") for m in mounts}) == len(expected_exos),
            "missing distinct mounted Clones EXO proofs")
    last = last_ns = 0
    prev_prefix = ""
    for proof in mounts:
        prefix = proof.get("logPrefix", "")
        if prefix:
            require(extra_logs and prefix in extra_logs, f"missing extra mount logs for {prefix}")
            cur_cam, cur_hud = extra_logs[prefix]
        else:
            cur_cam, cur_hud = camera, hud
        if prefix != prev_prefix:
            last = 0
            prev_prefix = prefix
        start, end, hud_end = [proof[k] for k in ("cameraStart", "cameraEnd", "hudEnd")]
        require(last <= start < end <= len(cur_cam) and 0 < hud_end <= len(cur_hud), "invalid mount log window")
        trigger, hatch, delivery = proof["trigger"], proof["hatch"], proof["delivery"]
        expected = mounted(cur_cam[start:end], cur_hud[:hud_end], delivery, hatch, trigger)
        expected_proof = dict(expected, cameraStart=start, cameraEnd=end, hudEnd=hud_end)
        if prefix:
            expected_proof["logPrefix"] = prefix
        require(proof == expected_proof,
                "mounted proof differs from original native logs")
        require(any(r["png"] == hatch["png"] and r.get("world") is True
                    and last_ns < delivery["ns"] < r["startNs"] < r["endNs"] < hatch["startNs"]
                    for r in report["frames"]["before_board"]), "missing pre-interaction hatch capture")
        key = trigger["weapon"]
        frames = report["frames"][key]
        require(frames == report["frames"][key+"_muzzle"] and len({r["sha256"] for r in frames}) >= 2
                and all(r.get("world") is True and trigger["downNs"] <= r["startNs"] < r["ns"] < r["endNs"]
                        <= trigger["upNs"] for r in frames), "missing or off-trigger mounted frames")
        last, last_ns = end, trigger["aimUpNs"]


def native_observations(logs, report):
    clean_trace(logs)
    require("installed camera & telemetry pipeline" in logs[HUD] and "ready v0.1.16" in logs[CAMERA],
            "wrong camera or HUD installation")
    require("green bolt unavailable" not in logs[SEAF] and "projectile registration refused" not in logs[SEAF],
            "CAS green projectile unavailable")
    if "slots" in report or DOUBLED in logs:
        doubled_loadout(logs[DOUBLED], report["slots"])
    shuttle = report["shuttle"]
    if report["mode"] == "clones":
        require(not logs.get(WRITER), "AT-ST writer running in Clones")
        require(shuttle in rows(logs[SEAF], "SEAF_LAAT_CAS:") and int(shuttle["target"]) > 0,
                "missing directed LAAT fire")
        extra = {p: (logs[p + CAMERA], logs[p + HUD])
                 for p in {m.get("logPrefix") for m in report["mounts"] if m.get("logPrefix")}
                 if (p + CAMERA) in logs and (p + HUD) in logs}
        replay_mounts(logs[CAMERA], logs[HUD], report, extra_logs=extra or None)
        return
    health = rows(logs[WRITER], "ATST_WRITER health")
    require(health and all(max(int(r[k]) for r in health) > 0
                           for k in ("pilot_lifts", "weapon_lifts", "converged", "wrecks", "grounded_feet"))
            and max(int(r["walkers"]) for r in health) >= 2, "incomplete AT-ST dual / convergence / wreck counters")
    require(rows(logs[CAMERA], "ECP_LAMBDA wing pair active"), "Lambda wing controller absent")
    require(shuttle in rows(logs[SEAF], "SEAF_LAAT_SHOTDOWN:")
            and shuttle["phase"] in ("takeoff", "approach") and float(shuttle["descent"].removesuffix("s")) > 0
            and any(r["entity"] == shuttle["shuttle"] and r["source"] == "heavy_seaf"
                    for r in rows(logs[CAMERA], "ECP_LAMBDA crash dive")), "missing corroborated shuttle crash")


def trace_check(folder, run, result, logs):
    """Run the repo's independent summary reconciliation on decoded, session-local traces."""
    import runpy
    inspect = runpy.run_path(str(TOOLS / "qa-d12-session.py"))["inspect"]
    source = folder / run.name
    source.mkdir()
    for mid in (CHAOS, CLEAN, "local.faster-corpse-cleanup"):
        (source / f"mod-{mid}.log").write_text(logs[mid], encoding="utf-8", newline="\n")
    # The full result includes private pack information. Preserve only fields
    # consumed by the independent D12 smoke check.
    keys = ("runId", "exitCode", "gameExitCode", "copyExeUnchanged", "copyDllUnchanged",
            "installedExeUnchanged", "installedDllUnchanged")
    save(source / "result.json", {k: result[k] for k in keys})
    evidence = inspect(source)
    save(folder / "qa-d12-session.json", evidence)
    require(not evidence["errors"], f"D12 trace check failed {evidence['errors']}")
    return evidence


def confirm_exit(directory, report, versions, activation, process_code, berserker):
    import session_report
    run = HF / "logs/sessions" / report["runId"]
    result = read(run / "result.json")
    require(process_code == 0 and not any(run.rglob("*.dmp")), "game failed or crash dump present")
    validate_result(result, run.name, report["pid"], report["mode"], versions, activation)
    logs, folder = {}, directory / "logs"
    folder.mkdir()
    names = [CLEAN, CAMERA, HUD, CHAOS, SEAF, DOUBLED, "local.faster-corpse-cleanup"]
    if report["mode"] == "empire" or (run / f"mod-{WRITER}.log").exists():
        names.append(WRITER)
    for mid in names:
        path = run / f"mod-{mid}.log"
        logs[mid] = decode_log(path.read_bytes())
        shutil.copyfile(path, folder / path.name)
    exo45_logs = directory / "exo45/logs"
    if report["mode"] == "clones" and exo45_logs.is_dir():
        for mid in (CLEAN, CAMERA, HUD):
            src = exo45_logs / f"mod-{mid}.log"
            if mid == CLEAN and not src.exists():
                continue
            dst = folder / f"exo45-mod-{mid}.log"
            logs["exo45-" + mid] = decode_log(src.read_bytes())
            shutil.copyfile(src, dst)
        if ("exo45-" + CLEAN) in logs:
            clean_trace({CLEAN: logs["exo45-" + CLEAN]})
    for path in (run / "modloader.log", run / "game/modloader.log"):
        if path.exists():
            logs[str(path)] = decode_log(path.read_bytes())
    require(len(logs) > len(names), "missing native modloader log")
    guards = [run / "clean-exit.log", *(HF / "userdata").rglob("clean-exit.log")]
    matching = []
    for index, path in enumerate(guards):
        if not path.exists():
            continue
        guard_copy = folder / f"clean-exit-{index}.log"
        for file in (path, path.with_suffix(".journal")):
            if file.exists() and file.stat().st_size:
                # The repo's shutdown reader expects UTF-8. Keep only lines for
                # this game's PID, then let it validate the exact time range.
                text = decode_log(file.read_bytes())
                lines = [line for line in text.splitlines(keepends=True) if f" pid={report['pid']} " in line]
                guard_copy.with_suffix(file.suffix).write_text("".join(lines), encoding="utf-8", newline="")
        verdict = session_report.shutdown(run, guard_copy, process_code)
        if verdict["clean"]:
            matching.append(path)
        require(not (verdict["guardAssistedQuit"] or verdict["fault"] or verdict["runnerIntervention"]),
                f"unclean shutdown {verdict['reason']}")
    require(matching, "no PID- and time-matched unassisted quit")
    report["exit"] = {"game": process_code, "runner": int(str(result["exitCode"]), 0), "dumps": 0,
                      "shutdown": "unassisted-quit", "started": result["startedUtc"], "ended": result["completedUtc"]}
    native_observations(logs, report)
    report["smoke"] = trace_check(folder, run, result, logs)
    report["dropships"] = dropships(logs[CHAOS], report["difficulty"], berserker,
                                    active_seconds=combat_seconds(report["combat"]))
    bind_waves(report)
    replay_sightings(report, read_events(directory))
    report["logHashes"] = {p.name: sha(p) for p in folder.iterdir() if p.is_file()}


def filmed_waves(frames, evidence, start_ns, end_ns):
    """Keep only combat frames with a fresh observation and a valid physical subject."""
    require(0 < start_ns < end_ns, "invalid combat window")

    def live(frame):
        return (frame.get("world") is True and entity_id(frame.get("avatar"))
                and world_position(frame.get("playerPosition"))
                and start_ns <= frame.get("observedNs", 0) <= frame.get("startNs", 0) < frame.get("ns", 0)
                < frame.get("endNs", 0) <= min(end_ns, frame["observedNs"]+2_000_000_000))

    first, second = ([f for f in frames.get(label, []) if live(f) and f.get("arrivalNs", 0) >= start_ns
                      and unloading(f, evidence)] for label in ("wave_1", "wave_2"))
    berserkers = [f for f in frames.get("berserker", []) if live(f) and "ship" not in f
                  and any(living_enemy(r, f) and r["resource"] in evidence["berserkerResources"]
                          for r in f.get("located", []))]
    if not berserkers or not any(distinct_waves(a, b) for a in first for b in second):
        return None
    return {"wave_1": [a for a in first if any(distinct_waves(a, b) for b in second)],
            "wave_2": [b for b in second if any(distinct_waves(a, b) for a in first)],
            "berserker": berserkers}


def bind_waves(report):
    result = filmed_waves(report["frames"], report["dropships"], report["combatStartNs"], report["finishedNs"])
    require(result, "need two airborne unloads 30s apart and a live cha_berserker during D12 combat")
    require(all(f["ship"] in report["transportIds"] for key in ("wave_1", "wave_2") for f in result[key]),
            "unrecorded carrier ID")
    report["frames"].update(result)


def read_events(directory):
    return [json.loads(line) for line in (directory/"events.jsonl").read_text(encoding="utf-8").splitlines()]


def replay_sightings(report, events):
    """Recompute first appearances, including hostiles visible before a hull arrived."""
    first, arrivals, frames = {}, {}, {}
    for event in events:
        if event["event"] == "sightings":
            for eid in event["entities"]:
                first.setdefault(eid, event["observedNs"])
        elif event["event"] == "transport" and airborne(event["shipPosition"], event["playerPosition"]):
            arrivals.setdefault(event["ship"], (event["arrivalNs"], event["shipResource"]))
        elif event["event"] == "frame":
            frames[event["png"]] = event
    for label in ("wave_1", "wave_2", "berserker"):
        for frame in report["frames"][label]:
            event = frames.get(frame["png"], {})
            require(label in event.get("labels", []) and frame.items() <= event.items(), "unbound combat frame")
            if label != "berserker":
                require(arrivals.get(frame["ship"]) == (frame["arrivalNs"], frame["shipResource"])
                        and report["combatStartNs"] <= first.get(frame["ship"], 0) <= frame["arrivalNs"],
                        "unbound airborne arrival")
            require(all(first.get(r["entity"]) == r["firstSeenNs"] for r in frame["located"]),
                    "changed first sighting of combat target")


def owned(manifest, existing, started, *, runner=False):
    require(manifest and manifest.get("hellforge_run") and manifest.get("runner_pid" if runner else "pid"),
            "no owned manifest")
    session = Path(manifest["hellforge_run"]).resolve(strict=True)
    require(session.parent == HF / "logs/sessions" and session.name not in existing
            and re.fullmatch("[a-f0-9]{32}", session.name) and session.stat().st_ctime >= started - 1,
            "pre-existing or unowned game session")
    return session


def renderer(proc):
    """Record the render runtime in the owned, controllable game process."""
    require(Path(proc.exe()).resolve() == GAME, "foreign renderer process")
    require(not any(arg.lower().lstrip("-/") in {"vulkan", "dx11", "d3d11", "use-d3d11", "use-dx11"}
                    for arg in proc.cmdline()), "alternate renderer selected")
    modules = {Path(m.path).name.lower() for m in proc.memory_maps()}
    runtime = {"dxgi.dll", "d3d12.dll", "d3d12core.dll"}
    require(runtime <= modules, "D3D12 runtime not loaded during mission")
    return sorted(runtime)


def dump_inventory():
    return {str(p.relative_to(HF)): (p.stat().st_mtime_ns, p.stat().st_size)
            for root in (GAME.parent, HF / "userdata") for p in root.rglob("*.dmp")}


def process_handle(pid):
    import win32api
    import win32con
    return win32api.OpenProcess(win32con.SYNCHRONIZE | win32con.PROCESS_QUERY_LIMITED_INFORMATION, False, pid)


def exit_code(handle, timeout):
    import win32event
    import win32process
    require(win32event.WaitForSingleObject(handle, timeout*1000) == win32event.WAIT_OBJECT_0,
            "process did not stop")
    return win32process.GetExitCodeProcess(handle)


def game_exit_epoch(handle, created):
    """Use the signalled game handle, not the time the runner finished cleaning up."""
    times = [ctypes.c_uint64() for _ in range(4)]
    require(ctypes.windll.kernel32.GetProcessTimes(ctypes.c_void_p(int(handle)), *(ctypes.byref(t) for t in times))
            and times[0].value == created and times[1].value > created, "missing or foreign game exit time")
    return (times[1].value - 116444736000000000) / 10_000_000  # FILETIME to Unix seconds


def close_game(paths, manifest, handle, *, outcome=None):
    from hd2h import session
    from hd2h.state import State
    current = State(paths.state).load()
    require(current and session._session_identity(current) == session._session_identity(manifest),
            "will not stop another session")
    def stop(kill=False):
        def progress(message):
            if outcome is None:
                return
            # hd2h._before_quit navigates before requesting agent.quit(). Keep
            # the last state observed by that navigation, even on a boot abort.
            if message == "already on the ship":
                outcome["stateAtQuit"] = "ship"
            elif message.startswith("game state: "):
                outcome["stateAtQuit"] = message.removeprefix("game state: ")
            elif message == "asked the game to quit":
                outcome["gameQuitRequested"] = True
                outcome["quitRequestEpoch"] = time.time()
            elif "asking it to stop" in message:
                outcome["runnerStopRequested"] = True
            elif "WM_CLOSE" in message or "terminating pid" in message:
                outcome["assisted"] = True
        summary = session.stop(paths, kill=kill, note=progress, expected_manifest=manifest)
        if outcome is not None:
            outcome.update(how=(summary.get("exit") or {}).get("how"),
                           runnerEnd=(summary.get("hellforge") or {}).get("runner_end"),
                           harnessOutcome=summary.get("outcome"), harnessClean=summary.get("clean"))
            if outcome["how"] == "quit":
                outcome["gameQuitRequested"] = True
            if outcome["runnerEnd"] == "signalled":
                outcome["runnerStopRequested"] = True

    # Let hd2h reach a safe state and request the game's own quit first.
    try:
        stop()
        return exit_code(handle, 50) if handle else None
    except Exception:
        current = State(paths.state).load()
        if current and session._session_identity(current) == session._session_identity(manifest):
            stop(kill=True)
        raise


def merge_clones_exo45(directory, main_report, exo45_dir, exo45_report):
    require(len(exo45_report.get("mounts") or []) == 1
            and exo45_report["mounts"][0].get("exo") == "EXO-45", "missing EXO-45 subrun proof")
    exo45_mount = json.loads(json.dumps(exo45_report["mounts"][0]))
    exo45_mount["logPrefix"] = "exo45-"
    exo45_mount["hatch"]["png"] = "exo45-" + exo45_mount["hatch"]["png"]
    for key in ("before_board", "atte_45", "atte_45_muzzle"):
        copied = []
        for row in exo45_report["frames"].get(key, []):
            item = dict(row)
            src = exo45_dir / "frames" / item["png"]
            item["png"] = "exo45-" + item["png"]
            dst = directory / "frames" / item["png"]
            if not dst.exists():
                shutil.copyfile(src, dst)
            copied.append(item)
        main_report["frames"][key] = copied + main_report["frames"].get(key, [])
    main_report["mounts"] = [exo45_mount, *main_report["mounts"]]
    sub_events = []
    for raw in (exo45_dir / "events.jsonl").read_text(encoding="utf-8").splitlines():
        ev = json.loads(raw)
        if ev.get("event") in ("delivered", "interact", "trigger") or (
                ev.get("event") == "input" and ev.get("keys") == ["E"]):
            if "png" in ev:
                ev["png"] = "exo45-" + ev["png"]
            sub_events.append(json.dumps(ev))
        elif ev.get("event") == "frame" and set(ev.get("labels") or ()) & {"before_board", "atte_45", "atte_45_muzzle"}:
            ev["png"] = "exo45-" + ev["png"]
            sub_events.append(json.dumps(ev))
    main_events = (directory / "events.jsonl").read_text(encoding="utf-8")
    (directory / "events.jsonl").write_text("\n".join(sub_events) + "\n" + main_events, encoding="utf-8")
    save(directory / "actions.json", main_report)


@contextmanager
def soak_step(report, label):
    """An unavailable witness blocks a pass, but must never suppress the others."""
    try:
        yield
    except (Exception, KeyboardInterrupt) as exc:
        from idle_desktop import DesktopPause
        if isinstance(exc, (DesktopPause, KeyboardInterrupt)):
            report["interrupted"] = True
        report["errors"].append(f"{label}: {type(exc).__name__} {exc}")


def soak_logs(run, directory, report):
    import session_report
    folder = directory / "logs"
    folder.mkdir(exist_ok=True)
    pid, status = report.get("pid"), report["exit"]
    failures = report["candidateFailures"]
    clean = chaos = ""
    loader = False
    sources = list(run.rglob("*.log")) + list(run.rglob("*console*.txt"))
    sources.extend(p for p in (run / "backend-stdout.txt", run / "backend-stderr.txt", run / "cli-output.txt")
                   if p.is_file())
    guards = {run / "clean-exit.log", *(HF / "userdata").rglob("clean-exit.log")}
    for base in (run, HF / "userdata"):
        guards.update(path.with_suffix(".log") for path in base.rglob("*clean-exit.journal"))
    for path in sources:
        if path.name.casefold() in ("clean-exit.log", "clonedivers-clean-exit.log"):
            guards.add(path)
            continue
        with soak_step(report, path.name):
            data = path.read_bytes()
            text = decode_log(data, scan=True)
            rel = path.relative_to(run)
            for marker in set(SOAK_FAULT.findall(text)):
                failures.append(f"{rel}: {marker}")
            dest = folder / rel
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(data)
            if path.name == f"mod-{CLEAN}.log":
                clean = text
            if path.name == f"mod-{CHAOS}.log":
                chaos = text
            if rel in (Path("modloader.log"), Path("game/modloader.log")):
                loader = True
            if data or path.name in ("modloader.log", f"mod-{CLEAN}.log", f"mod-{CHAOS}.log"):
                decode_log(data)
    with soak_step(report, "native guard receipts"):
        require(loader, "missing modloader log")
        clean_trace({CLEAN: clean})
    # The engine archive can include earlier processes and reused PIDs.
    matched = False
    for index, path in enumerate(sorted(guards)):
        dest = folder / f"guard-{index}.log"
        for source in (path, path.with_suffix(".journal")):
            if not source.is_file() or not source.stat().st_size:
                continue
            with soak_step(report, source.name):
                lines = []
                for line in decode_log(source.read_bytes(), scan=True).splitlines(keepends=True):
                    if f" pid={pid} " not in line:
                        continue
                    stamp = datetime.fromisoformat(line.split()[0]).timestamp()
                    first = max(report["launchEpoch"]-1, status.get("startEpoch", 0))
                    if first <= stamp <= status.get("endEpoch", time.time()):
                        lines.append(line)
                        marker = line.partition(f" pid={pid} ")[2]
                        if marker.startswith("loaded v"):
                            status.setdefault("loadEpoch", stamp)
                        elif marker.startswith("quit committed:"):
                            status.setdefault("quitEpoch", stamp)
                        if problem := SOAK_FAULT.search(line):
                            failures.append(f"{source.name}: {problem[0]}")
                if lines:
                    dest.with_suffix(source.suffix).write_text("".join(lines), encoding="utf-8", newline="")
        with soak_step(report, "shutdown"):
            verdict = session_report.shutdown(run, dest, status.get("game"))
            matched |= verdict["clean"]
            # shutdown also folds nonzero codes into fault/runnerIntervention.
            # Keep its strict pass check, but classify codes once, after the
            # independent dump, native log and guard scans have all finished.
            if verdict["guardAssistedQuit"]:
                failures.append("Clean Exit guard intervention")
    status["unassisted"] = matched
    if not matched:
        report["errors"].append("could not verify a clean unassisted exit")
    return chaos


def soak_result(run, directory, report, versions, activation):
    status = report["exit"]
    path = run / "result.json"
    wait_for(lambda: None, path.is_file, 100, "session result", 1.)
    result = read(path)
    if "pid" not in report:
        # The game may crash before the external harness records a process
        # handle. This ID is for postmortem correlation only, never control.
        require(result["runId"] == run.name and result["gameLaunched"] is True
                and type(result["gamePid"]) is int and result["gamePid"] > 0, "no confirmed game launch")
        report["pid"] = result["gamePid"]
    require(result["runId"] == run.name and result["gamePid"] == report["pid"], "wrong session result")
    # The full result contains the private overlay. Retain the original digest
    # and only the local process and shutdown fields in the gate evidence.
    keys = ("runId", "gamePid", "gameLaunched", "startedUtc", "completedUtc", "status", "exitCode",
            "gameExitCode", "gameExitedNaturally", "jobEmpty", "jobActiveAtStop", "backendStopped",
            "copyExeUnchanged", "copyDllUnchanged", "installedExeUnchanged", "installedDllUnchanged",
            "gameClose", "observationStoppedBySignal", "jobStopTimeout", "childProcesses")
    status.update(gameExitedNaturally=result.get("gameExitedNaturally"),
                  jobActiveAtStop=result.get("jobActiveAtStop"), jobEmpty=result.get("jobEmpty"),
                  backendStopped=result.get("backendStopped"))
    if result.get("observationStoppedBySignal"):
        status["runnerStopRequested"] = True
    if result.get("gameCrashed") or result.get("loaderCrash") or isinstance(result.get("windowsCrash"), dict):
        report["candidateFailures"].append("HellForge crash evidence")
    if result.get("gameHung") not in (None, False) or result.get("jobStopTimeout"):
        report["candidateFailures"].append("game or runner hang")
    close = result["gameClose"].get("outcome") if isinstance(result.get("gameClose"), dict) else None
    status["runnerForcedStop"] = (result.get("stuckQuitting") not in (None, False)
                                  or close in ("TimedOut", "Hung", "NoWindow", "EndedAtOnce"))
    if status["runnerForcedStop"]:
        report["candidateFailures"].append("runner forced game termination")
    elif result.get("gameExitedNaturally") is False:
        report["candidateFailures"].append("game did not exit naturally")
    for key in ("backendStopped", "jobEmpty"):
        if result.get(key) is False:
            report["candidateFailures"].append(f"{key}=false")
    for key, field in (("exitCode", "reportedRunner"), ("gameExitCode", "reportedGame")):
        with soak_step(report, field):
            status[field] = int(str(result[key]), 0)
            require(-(2**31) <= status[field] < 2**32, "invalid process exit code")
    status["resultSha256"] = sha(path)
    save(directory / "result.json", {k: result.get(k) for k in keys})
    status["startEpoch"] = datetime.fromisoformat(result["startedUtc"]).timestamp()
    status["endEpoch"] = datetime.fromisoformat(result["completedUtc"]).timestamp()
    validate_result(result, run.name, report["pid"], report["mode"], versions, activation)
    status["validated"] = True


def slow_teardown(status):
    """Evidence for a normal quit caught by StopJobBounded inside Clean Exit's grace."""
    if not (status.get("gameExitedNaturally") is True and status.get("reportedGame") == 0
            and status.get("runner") == status.get("reportedRunner") == 0
            and status.get("jobActiveAtStop") == 1 and status.get("jobEmpty") is True
            and status.get("backendStopped") is True and status.get("validated")
            and status.get("gameQuitRequested") and status.get("runnerEnd") == "exited"
            and not (status.get("runnerStopRequested") or status.get("assisted") or status.get("runnerForcedStop"))):
        return None
    # completedUtc only bounds the job stop on older receipts. Backend
    # cleanup after that stop must never count as time the game stayed alive.
    start, end = status.get("startEpoch"), status.get("endEpoch")
    requested, committed = status.get("quitRequestEpoch"), status.get("quitEpoch")
    exited = status.get("gameExitEpoch")
    stopped = exited if exited is not None else end
    if not (all(type(t) in (int, float) and math.isfinite(t) for t in (start, requested, committed, stopped, end))
            and start <= requested <= stopped and start <= committed < stopped <= end
            and stopped - committed < SOAK_QUIT_GRACE_SECONDS):
        return None
    return dict(kind="slow-teardown", quitToJobStopSeconds=round(stopped - requested, 3),
                timingSource="game-exit" if exited is not None else "session-end-upper-bound",
                sessionSeconds=round(end - start, 3))


def classify_soak_exit(report, run):
    """Classify handle codes only after the independent fault and shutdown checks."""
    status, failures = report["exit"], report["candidateFailures"]
    committed, exited = status.get("quitEpoch"), status.get("gameExitEpoch")
    if committed is not None and exited is not None and exited - committed >= SOAK_QUIT_GRACE_SECONDS:
        failures.append("game still running after Clean Exit 20 s grace")
    codes = {key: status[key] for key in ("game", "runner", "reportedGame", "reportedRunner")
             if status.get(key)}
    if not codes:
        return
    unsigned = {code & 0xffffffff for code in codes.values()}
    # HellForge 0.1.58 HostBoundedProcess.Stop calls TerminateJobObject(0xB7520003).
    # PlaySession.CleanUp records the game's exit *before* StopJobBounded, which
    # runs even after a natural exit. WatchQuit can also stop a stuck game with
    # this code. A job stop alone identifies neither a quit request nor a hang.
    if 0xB7520003 in unsigned:
        status["runnerJobStopCode"] = "0xB7520003"
        if not (status.get("gameExitedNaturally") is True and status.get("reportedGame") == 0):
            failures.append("HellForge job stop without prior natural game exit")
    if unsigned & {0xB7520001, 0xB7520002, 0xB7520004}:
        failures.append("HellForge watchdog or forced termination")

    if (not failures and len(unsigned) == 1 and status.get("how") == "quit" and "game" in status
            and all(-(2**31) <= code < 2**32 for code in codes.values())):
        if status.get("cutShort") and not status.get("missionAccepted"):
            # Ready can reach the backend just before an interruption.
            with soak_step(report, "verify pre-mission quit"):
                raw = (run / "backend/requests.jsonl").read_bytes()
                status["requestsSha256"] = hashlib.sha256(raw).hexdigest()
                status["missionAccepted"] = any(
                    row["path"] == "/Operation/Mission/Start" and row["status"] == 200
                    for row in map(json.loads, decode_log(raw).splitlines()))
        code, = unsigned
        teardown = slow_teardown(status) if code == 0xB7520003 and set(codes) == {"game"} else None
        if teardown or (status.get("cutShort") and status.get("missionAccepted") is False):
            loaded, quit_at = status.get("loadEpoch"), status.get("quitEpoch", status.get("quitRequestEpoch"))
            elapsed = None
            if loaded is not None and quit_at is not None and quit_at >= loaded:
                elapsed = round(quit_at - loaded, 3)
            report["anomalies"].append(dict(codeHex=f"0x{code:08X}", sources=list(codes), secondsSinceLoad=elapsed,
                                            stateAtQuit=status.get("stateAtQuit", "unknown"), **(teardown or {})))
            return
    for key, code in codes.items():
        failures.append(f"{key} process exit {code}")


class SoakLaunch:
    """Own the two process handles and the single, process-long PresentMon trace."""

    def __init__(self, directory, paths, report, existing, started):
        self.directory, self.paths, self.report = directory, paths, report
        self.existing, self.started = existing, started
        self.manifest = self.pending = self.run = self.thread = self.session_id = None
        self.handles = {}
        self.cancel = threading.Event()
        report.update(launchEpoch=started, exit=dict(runnerStopRequested=False, gameQuitRequested=False),
                      audio=dict(started=False, complete=False))

    def observe(self, current):
        from hd2h import session
        if not current:
            return
        self.session_id = self.session_id or current["session"]
        require(self.session_id == current["session"], "launch session changed")
        if "runnerPid" in self.report:
            require(current.get("runner_pid") == self.report["runnerPid"], "runner changed during launch")
        if current.get("runner_pid") and "runner" not in self.handles:
            self.report["runnerPid"] = current["runner_pid"]
            with soak_step(self.report, "runner handle"):
                self.handles["runner"] = process_handle(current["runner_pid"])
        if not current.get("pid"):
            if current.get("hellforge_run"):
                self.run = owned(current, self.existing, self.started, runner=True)
                self.pending = current
                self.report["runId"] = self.run.name
            return
        if self.manifest:
            require(session._session_identity(current) == session._session_identity(self.manifest),
                    "owned game changed during launch")
            return
        run = owned(current, self.existing, self.started)
        require(self.run is None or self.run == run, "run changed during launch")
        self.run = run
        self.manifest = current
        pid, created = current["pid"], current["created"]
        self.report.update(pid=pid, created=created, runId=self.run.name)
        self.handles["game"] = process_handle(pid)
        identity = self.directory / "process.json"
        save(identity, dict(pid=pid, created=created))

        def capture():
            import perf_capture
            with soak_step(self.report, "PresentMon"):
                perf_capture.capture(identity, self.directory / "performance", 5400,
                                     presents_only=True, until_exit=True, cancel=self.cancel)

        self.thread = threading.Thread(target=capture, name="soak-PresentMon", daemon=True)
        self.thread.start()

    def finish(self, prior_dumps, versions, activation, game):
        import psutil
        from hd2h.state import State
        report, directory = self.report, self.directory
        status, failures = report["exit"], report["candidateFailures"]
        if not self.manifest:
            with soak_step(report, "late manifest"):
                self.observe(State(self.paths.state).load())
        if self.manifest or self.pending:
            with soak_step(report, "unassisted quit"):
                close_game(self.paths, self.manifest or self.pending, self.handles.get("game"), outcome=status)
        for key, handle in self.handles.items():
            with soak_step(report, f"{key} exit"):
                try:
                    status[key] = exit_code(handle, 50)
                    if key == "game":
                        with soak_step(report, "game exit time"):
                            status["gameExitEpoch"] = game_exit_epoch(handle, report["created"])
                except Blocked:
                    failures.append(f"{key} did not stop")
                    raise
                finally:
                    handle.Close()
        if (status.get("assisted") or status.get("how") in ("kill", "close")
                or status.get("runnerEnd") in ("killed", "still-running")):
            failures.append("assisted termination")
        if status.get("harnessOutcome") == "crash":
            failures.append("harness crash")
        with soak_step(report, "teardown"):
            wait_for(lambda: None, lambda: switches_off(psutil), 100, "session teardown", 1.)
        if self.thread:
            with soak_step(report, "PresentMon teardown"):
                self.cancel.set()
                self.thread.join(45)
                require(not self.thread.is_alive(), "recorder did not stop")
        with soak_step(report, "dump inventory"):
            current = dump_inventory()
            status["dumpDelta"] = {k: current.get(k) for k in current.keys() | prior_dumps.keys()
                                   if current.get(k) != prior_dumps.get(k)}
            if any(status["dumpDelta"].values()):
                failures.append("new or changed game dump")
            require(not status["dumpDelta"], "dump inventory changed")
        if not self.run:
            report["errors"].append("no owned game manifest")
            return
        with soak_step(report, "session dumps"):
            status["sessionDumps"] = [str(p.relative_to(self.run)) for p in self.run.rglob("*.dmp")]
            if status["sessionDumps"]:
                failures.append("session crash dump")
        with soak_step(report, "session result"):
            soak_result(self.run, directory, report, versions, activation)
        chaos = ""
        with soak_step(report, "session logs"):
            chaos = soak_logs(self.run, directory, report)
        actions = game.report if game else {}
        report.update({k: actions[k] for k in ("missions", "creditedSeconds", "deaths", "stop", "renderer")
                       if k in actions})
        status["cutShort"] = actions.get("stop") != "target reached"
        if report["creditedSeconds"] or any(m.get("start") or m.get("landedNs") for m in report["missions"]):
            status["missionAccepted"] = True
        classify_soak_exit(report, self.run)
        with soak_step(report, "audio"):
            audio = read(directory / "system-audio.json")
            require(report["audio"]["complete"] and audio["pid"] == report["pid"]
                    and audio["created"] == report["created"] and Path(audio["image"]) == GAME
                    and audio["packets"] > 0 and audio["frames"] > 0, "missing or wrong process audio")
            report["audio"]["frames"] = audio["frames"]
            if holds := actions.get("combat"):
                require(audio["startNs"] <= holds[0]["startNs"] and holds[-1]["endNs"] <= audio["stopNs"],
                        "audio recorder did not cover combat")
                with wave.open(str(directory / "system-audio.wav")) as source:
                    require(audio_frames(source) == audio["frames"], "audio frame count mismatch")
        with soak_step(report, "performance"):
            import soak_performance
            report["performance"] = soak_performance.analyze(directory / "performance", report["pid"],
                                                             report["created"], actions.get("combat", []), chaos)
            report["errors"].extend(report["performance"]["errors"])
        report["candidateFailures"] = sorted(set(failures))


def live_game(guard, ui, directory, mode, versions, options, *, soak=None):
    import psutil
    from types import SimpleNamespace
    from hd2h import hellforge, session
    from hd2h.paths import Paths
    from hd2h.state import State
    from ordinary_actions import check_manifest
    exo45_only = bool(getattr(options, "_exo45_only", False))
    exo45_dir = exo45_report = None
    if mode == "clones" and not exo45_only and soak is None:
        exo45_dir = directory / "exo45"
        exo45_dir.mkdir()
        shutil.copyfile(directory / "prelaunch.json", exo45_dir / "prelaunch.json")
        live_environment(exo45_dir)
        sub_opts = SimpleNamespace(**{**vars(options), "_exo45_only": True})
        try:
            exo45_report = live_game(guard, ui, exo45_dir, mode, versions, sub_opts)
        finally:
            live_environment(directory)
    paths = Paths.for_hellforge(HF, directory / "harness", PROFILE)
    require(not State(paths.state).load() and switches_off(psutil) and paths.exe.resolve(strict=True) == GAME,
            "another instance or wrong lab copy")
    status = cli("mods")
    mod_state(status, mode, versions, voice=mode == "empire")
    activation = [m["id"] for m in status["mods"] if m["enabled"]]
    require(read(HF / "launcher-settings.json")["selectedProfile"] == PROFILE, "wrong isolated QA profile")
    staged_launcher(directory)
    root = HF / "logs/sessions"
    existing = {p.name for p in root.iterdir()}
    prior_dumps = dump_inventory()
    started = time.time()
    manifest = handle = game = None
    launch = SoakLaunch(directory, paths, soak, existing, started) if soak is not None else None

    def progress(*_):
        if launch:
            current = State(paths.state).load()
            launch.observe(current)
            # No player input is sent during startup. Once the runner exists,
            # let it publish ownership before an interruption unwinds start().
            if current and current.get("runner_pid") and not current.get("pid"):
                return
        guard()

    enabled_versions = {mid: version for mid, version in versions.items() if enabled(mid, mode)}
    try:
        guard()
        manifest = session.start(paths, preset="private", condition="mods", agent=True, privacy="invite",
                                 take_over=False, hello_timeout=75, note=progress)
        if launch:
            launch.observe(manifest)
            guard()
        run = owned(manifest, existing, started)
        check_manifest(manifest)
        pid = manifest["pid"]
        if not launch:
            handle = process_handle(pid)
        proc = psutil.Process(pid)
        require(hellforge.copy_games(paths) == [pid] and Path(proc.exe()).resolve() == GAME
                and proc.create_time() >= started-1, "foreign or multiple game processes")
        with record(pid, manifest["created"], directory, status=soak["audio"] if launch else None) as recorder:
            game = Game(manifest, paths, directory, mode, guard, ui, recorder, options)
            game.run()
    finally:
        if launch:
            launch.finish(prior_dumps, enabled_versions, activation, game)
        else:
            try:
                if manifest is None:
                    manifest = State(paths.state).load()
                if manifest:
                    owned(manifest, existing, started)
                    code = close_game(paths, manifest, handle)
            finally:
                try:
                    if handle:
                        handle.Close()
                finally:
                    # Do not let a cancelled idle guard interrupt process teardown.
                    wait_for(lambda: None, lambda: switches_off(psutil), 100, "session teardown", 1.)
    if launch:
        return soak
    wait_for(guard, lambda: (run / "result.json").is_file(), 100, "session result")
    require(dump_inventory() == prior_dumps, "new or changed crash dump in the isolated installation")
    game.report["d3d12"] = bool(game.report["renderer"])
    if exo45_only:
        import session_report
        result = read(run / "result.json")
        require(code == 0 and not any(run.rglob("*.dmp")), "EXO-45 subrun failed or crash dump present")
        validate_result(result, run.name, game.report["pid"], mode, enabled_versions, activation)
        logs, folder = {}, directory / "logs"
        folder.mkdir()
        for mid in (CLEAN, CAMERA, HUD, CHAOS, SEAF, DOUBLED, "local.faster-corpse-cleanup"):
            src = run / f"mod-{mid}.log"
            logs[mid] = decode_log(src.read_bytes())
            shutil.copyfile(src, folder / src.name)
        guards = [run / "clean-exit.log", *(HF / "userdata").rglob("clean-exit.log")]
        matching = []
        for idx, gpath in enumerate(guards):
            if not gpath.exists():
                continue
            gcopy = folder / f"clean-exit-{idx}.log"
            for gf in (gpath, gpath.with_suffix(".journal")):
                if gf.exists() and gf.stat().st_size:
                    gtxt = decode_log(gf.read_bytes())
                    glines = [ln for ln in gtxt.splitlines(keepends=True) if f" pid={game.report['pid']} " in ln]
                    gcopy.with_suffix(gf.suffix).write_text("".join(glines), encoding="utf-8", newline="")
            verdict = session_report.shutdown(run, gcopy, code)
            if verdict["clean"]:
                matching.append(gpath)
            require(not (verdict["guardAssistedQuit"] or verdict["fault"] or verdict["runnerIntervention"]),
                    f"unclean EXO-45 subrun shutdown {verdict['reason']}")
        require(matching, "no PID- and time-matched unassisted quit in EXO-45 subrun")
        clean_trace(logs)
        replay_mounts(logs[CAMERA], logs[HUD], game.report, expected_exos=("EXO-45",))
        save(directory / "capture.json", game.report)
        return game.report
    if exo45_report is not None:
        merge_clones_exo45(directory, game.report, exo45_dir, exo45_report)
    confirm_exit(directory, game.report, enabled_versions, activation, code, options.berserker)
    game.report["eventsSha256"] = sha(directory / "events.jsonl")
    game.report["actionsSha256"] = sha(directory / "actions.json")
    make_review(directory, game.report)
    game.report["audio"] = {path.name: sha(path) for path in (directory/"system-audio.wav", directory/"system-audio.json")}
    return game.report


def live_environment(directory):
    from qa_locations import canonical_directory
    sys.path[:] = list(dict.fromkeys([str(LAB), str(STAGING), str(HD2H), *sys.path]))
    for path in (STAGING, HF, HD2H, directory):
        canonical_directory(str(path))
    os.environ.update(HD2H_HELLFORGE_ROOT=str(HF), HD2H_HELLFORGE_PROFILE=PROFILE,
                      HD2H_HOME=str(directory / "harness"), CLONEDIVERS_QA_AREA=str(directory),
                      CLONEDIVERS_QA_REPO_ROOT=str(TOOLS.parent), CLONEDIVERS_QA_HARNESS_ROOT=str(HD2H),
                      HD2H_CONTROLS_DLL=str(HD2H / "native/lab-controls/harness_controls.dll"))


def soak_candidate(launcher, catalog):
    return {"launcherSha256": sha(launcher), "catalogSha256": sha(catalog)}


def soak_ledger(root, *, errors=None):
    path = root / "soak-ledger.jsonl"
    records = []
    attempts, adjudicated = {}, set()
    with path.open(encoding="utf-8") as stream:
        for number, line in enumerate(stream, 1):
            try:
                entry = json.loads(line)
                candidate = entry["candidate"]
                attempt = entry["attemptId"]
                require(line.endswith("\n") and entry["phase"] in SOAK_PHASES
                        and re.fullmatch("[a-f0-9]{32}", attempt) and isinstance(candidate, dict)
                        and set(candidate) == {"launcherSha256", "catalogSha256"}
                        and all(re.fullmatch("[a-f0-9]{64}", digest) for digest in candidate.values()),
                        "malformed soak ledger")
                if entry.get("type") == "adjudication":
                    target = attempts.get(attempt)
                    require(target and target["candidateFailures"] and attempt not in adjudicated
                            and all(entry.get(k) == target.get(k) for k in ("candidate", "phase", "receiptSha256"))
                            and entry["adjudicatedFailures"] == target["candidateFailures"]
                            and isinstance(entry["reason"], str) and entry["reason"].strip() and entry["utc"],
                            "unmatched or duplicate adjudication")
                    adjudicated.add(attempt)
                else:
                    require("type" not in entry and isinstance(entry["candidateFailures"], list)
                            and attempt not in attempts, "invalid or duplicate soak attempt")
                    attempts[attempt] = entry
                records.append(entry)
            except (ValueError, TypeError, KeyError, Blocked) as exc:
                if errors is None:
                    raise
                # A torn entry blocks a pass without hiding any intact fault.
                errors.append(f"soak ledger line {number}: {exc}")
    return records


def append_soak_record(root, entry):
    with (root / "soak-ledger.jsonl").open("a+b") as stream:
        if stream.tell():
            stream.seek(-1, os.SEEK_END)
            if stream.read(1) != b"\n":
                stream.write(b"\n")
        stream.write((json.dumps(entry, allow_nan=False) + "\n").encode("utf-8"))
        stream.flush()
        os.fsync(stream.fileno())


def soak_adjudicate(root, attempt, reason):
    require(reason.strip(), "adjudication needs a reason")
    matches = [r for r in soak_ledger(root) if r["attemptId"] == attempt]
    require(len(matches) == 1 and matches[0].get("candidateFailures"),
            "expected one unadjudicated attempt with candidate failures")
    target = matches[0]
    decision = dict(type="adjudication", candidate=target["candidate"], phase=target["phase"],
                    attemptId=attempt, receiptSha256=target.get("receiptSha256"),
                    adjudicatedFailures=target["candidateFailures"], reason=reason.strip(), utc=now())
    append_soak_record(root, decision)
    return decision


def soak_failures(records, candidate):
    selected = [r for r in records if r["candidate"] == candidate]
    decisions = {r["attemptId"]: r for r in selected if r.get("type") == "adjudication"}
    blocking = [r for r in selected if r.get("candidateFailures") and r["attemptId"] not in decisions]
    return blocking, decisions


def soak_hashes(directory):
    # The harness subtree duplicates the whole private session. Hash the
    # evidence we actually consume, including all the visible D12 briefings.
    files = [p for p in directory.glob("*.json") if p.name != "attempt.json"]
    files.extend(directory.glob("*.jsonl"))
    files.extend(directory.glob("*.wav"))
    files.extend((directory / "frames").glob("*-briefing.png"))
    for name in ("performance", "logs"):
        files.extend(p for p in (directory / name).rglob("*") if p.is_file())
    return {p.relative_to(directory).as_posix(): sha(p) for p in files}


def attempt_verdict(report, *, adjudicated=False):
    if report.get("interrupted"):
        return "interrupted"
    if report["candidateFailures"] and not adjudicated:
        return "failed"
    status = report.get("exit", {})
    perf = report.get("performance", {})
    target = max(report["requestedSeconds"], SOAK_MIN_SECONDS)
    if (report["errors"] or report.get("anomalies") or not report.get("restored")
            or report.get("stop") != "target reached"
            or not report.get("missions") or not all(m["returned"] for m in report["missions"])
            or not math.isfinite(report["creditedSeconds"]) or report["creditedSeconds"] < target
            or status.get("game") != 0 or status.get("runner") != 0 or status.get("how") != "quit"
            or status.get("runnerEnd") != "exited" or status.get("runnerStopRequested") or not status.get("harnessClean")
            or not status.get("validated") or not status.get("unassisted")
            or not report.get("audio", {}).get("complete")
            or set(perf.get("windows", {})) != {"early", "middle", "late"} or perf.get("errors")):
        return "incomplete"
    if perf["failures"]:
        return "failed"
    return "incomplete" if adjudicated else "passed"


def publish_soak(root, directory, report, *, interrupted=None):
    report["finishedUtc"] = now()
    with soak_step(report, "evidence hashes"):
        report["evidence"] = soak_hashes(directory)
    if interrupted is not None and interrupted.is_set() is True:
        report["interrupted"] = True
    report["attemptVerdict"] = attempt_verdict(report)
    receipt = directory / "attempt.json"
    entry = {k: report[k] for k in ("candidate", "phase", "attemptId", "finishedUtc", "candidateFailures")}
    entry["anomalies"] = report.get("anomalies", [])
    with soak_step(report, "attempt receipt"):
        save(receipt, report, durable=True)
        entry["receiptSha256"] = sha(receipt)
    # Record even a fault whose other evidence could not be serialized.
    append_soak_record(root, entry)
    with soak_step(report, "ledger"):
        records = soak_ledger(root, errors=report["errors"])
        report["blockingFailures"], _ = soak_failures(records, report["candidate"])
    report["verdict"] = attempt_verdict(report)
    if report.get("blockingFailures") and report["verdict"] != "interrupted":
        report["verdict"] = "failed"
    save(root / report["phase"] / "soak.json", report, durable=True)


def soak_verdict(root, candidate=None):
    result = dict(candidate=candidate, modes={}, errors=[], blockingFailures=[], anomalies=[],
                  verdict="incomplete", utc=now())
    records, attempts, reports = [], [], {}
    with soak_step(result, "ledger"):
        records = soak_ledger(root, errors=result["errors"])
        attempts = [r for r in records if r.get("type") != "adjudication"]
        if attempts and candidate is None:
            result["candidate"] = attempts[-1]["candidate"]
        # Keep earlier teardown observations visible after a later clean run.
        for row in attempts:
            if row["candidate"] == result["candidate"]:
                result["anomalies"].extend(dict(a, phase=row["phase"], attemptId=row["attemptId"])
                                           for a in row.get("anomalies", []))
    result["blockingFailures"], decisions = soak_failures(records, result["candidate"])
    result["adjudications"] = list(decisions.values())
    for phase in SOAK_PHASES:
        with soak_step(result, phase):
            latest = read(root / phase / "soak.json")
            if result["candidate"] is None:
                result["candidate"] = latest["candidate"]
            require(latest["candidate"] == result["candidate"], "different launcher or gameplay catalog")
            attempt = latest["attemptId"]
            require(re.fullmatch("[a-f0-9]{32}", attempt), "bad attempt ID")
            directory = root / phase / "attempts" / attempt
            receipt = directory / "attempt.json"
            saved = read(receipt)
            require(saved["phase"] == phase and saved["attemptId"] == attempt
                    and all(latest[k] == v for k, v in saved.items()), "changed mode receipt")
            matches = [r for r in attempts if r["candidate"] == result["candidate"] and r["phase"] == phase]
            require(matches and matches[-1]["attemptId"] == attempt and matches[-1]["receiptSha256"] == sha(receipt)
                    and matches[-1]["candidateFailures"] == saved["candidateFailures"],
                    "stale or unrecorded mode receipt")
            require(saved["evidence"] == soak_hashes(directory), "changed soak evidence")
            reports[phase] = attempt_verdict(saved, adjudicated=attempt in decisions)
            result["modes"][phase] = dict(attemptId=attempt, verdict=reports[phase],
                                           anomalies=saved.get("anomalies", []),
                                           creditedSeconds=saved["creditedSeconds"], receiptSha256=sha(receipt))
    if result["blockingFailures"] or "failed" in reports.values():
        result["verdict"] = "failed"
    elif "interrupted" in reports.values():
        result["verdict"] = "interrupted"
    elif not result["errors"] and len(reports) == 2 and set(reports.values()) == {"passed"}:
        result["verdict"] = "passed"
    save(root / "soak-verdict.json", result, durable=True)
    return result


def soak_summary(report):
    perf = report["performance"]
    ratio = perf.get("fpsRatio")
    if ratio is None:
        windows = perf.get("windows", {})
        early = windows.get("early", {}).get("medianFps")
        late = windows.get("late", {}).get("medianFps")
        if early and late is not None:
            ratio = late / early
    fps = f"{ratio:.3f}" if ratio is not None else "n/a"
    failures = ", ".join(report["candidateFailures"]) or "none"
    def describe(a):
        if a.get("kind") != "slow-teardown":
            return a["codeHex"]
        op = "<=" if a["timingSource"] == "session-end-upper-bound" else "="
        return (f"slow-teardown {a['codeHex']} quit-to-job-stop{op}{a['quitToJobStopSeconds']:.3f}s "
                f"session={a['sessionSeconds']:.3f}s")
    anomalies = ", ".join(map(describe, report.get("anomalies", []))) or "none"
    verdict = report["verdict"].upper()
    if report.get("attemptVerdict", report["verdict"]) != report["verdict"]:
        verdict += f" (attempt {report['attemptVerdict']})"
    line = (f"{verdict} {report['phase']} {report['attemptId']} "
            f"credited={report['creditedSeconds']:.3f}s missions={len(report['missions'])} deaths={report['deaths']} "
            f"candidate failures=[{failures}] anomalies=[{anomalies}] late/early FPS={fps} "
            f"blocking attempts={len(report.get('blockingFailures', []))}")
    return " ".join(line.split())


def run_soak(args, guard, ui):
    import psutil
    mode = args.phase.split("-")[0]
    root = args.out
    phase = root / args.phase
    directory = phase / "attempts" / uuid.uuid4().hex
    require(phase.resolve() == phase and directory.resolve() == directory, "linked soak directory")
    directory.mkdir(parents=True)
    candidate = soak_candidate(args.launcher_exe, args.catalog)
    report = dict(phase=args.phase, mode=mode, attemptId=directory.name, candidate=candidate, startedUtc=now(),
                  requestedSeconds=args.combat_seconds, budgetSeconds=args.soak_budget_seconds,
                  maxMissions=args.max_missions, creditedSeconds=0., missions=[], deaths=0,
                  candidateFailures=[], anomalies=[], performance={"windows": {}},
                  restoreRequired=False, restored=False, errors=[])
    # A retried phase must invalidate a previous green result even on owner loss.
    pending = dict(candidate=candidate, attemptId=directory.name, phase=args.phase, verdict="incomplete")
    save(root / "soak-verdict.json", pending, durable=True)
    save(phase / "soak.json", pending, durable=True)
    try:
        with soak_step(report, "transaction"):
            require_desktop()
            guard()
            live_environment(directory)
            import qa_baseline_and_gate as gate
            with transaction(gate, directory, guard, verify_preflight_abort=False) as tx:
                report.update(txId=tx, restoreRequired=True)
                with soak_step(report, "live phase"):
                    versions = stage(gate, tx, guard, args, mode, directory)
                    receipt = read(directory / "prelaunch.json")
                    require(receipt["launcher"]["sha256"] == candidate["launcherSha256"]
                            and receipt["sha256"] == candidate["catalogSha256"], "candidate changed during staging")
                    guard()
                    require(switches_off(psutil), "second guarded process before launch")
                    live_game(guard, ui, directory, mode, versions, args, soak=report)
    finally:
        with soak_step(report, "restoration"):
            # A failed snapshot may leave an unarmed receipt. Conversely,
            # journaling can fail after the snapshot but before yield.
            path = directory / "restore.json"
            if report["restoreRequired"] or path.exists():
                restore = read(path)
                if report["restoreRequired"] or restore.get("armed"):
                    report["restoreRequired"] = True
                    tx = report.setdefault("txId", restore["txId"])
                    report["restored"] = restored_baseline(restore, tx)
        publish_soak(root, directory, report, interrupted=getattr(guard, "interrupted", None))
        if not getattr(args, "owner", None):
            print(soak_summary(report), flush=True)


def work(args):
    import psutil
    from idle_desktop import DesktopPause, IdleGuard, idle_seconds
    controller = psutil.Process(args.owner)
    require(Path(controller.exe()) == Path(sys.executable), "wrong detached controller")
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    # The command itself may have been typed at the keyboard. Wait only before
    # arming. Physical input after this boundary always aborts the attempt.
    def quiet_desktop():
        require(controller.is_running(), "controller ended before arming")
        require_desktop()
        require(switches_off(psutil), "game or launcher already running")
    wait_for(quiet_desktop, lambda: idle_seconds() >= 120, 300, "120 seconds of desktop idle", 1.)
    with exclusive(), IdleGuard(120) as idle, Automation() as ui:
        def guard():
            if not controller.is_running():
                if args.phase in SOAK_PHASES:
                    raise DesktopPause("controller ended")
                raise Blocked("controller ended")
            return idle()
        guard.receipts = idle.receipts
        guard.interrupted = idle.interrupted
        if args.phase in SOAK_PHASES:
            return run_soak(args, guard, ui)
        phases = PHASES[:3] if args.phase == "all" else (args.phase,)
        for phase in phases:
            require_desktop()
            guard()
            directory = args.out / phase
            directory.mkdir()
            live_environment(directory)
            import qa_baseline_and_gate as gate
            mode = phase.split("-")[0] if phase != "desktop-gui" else "regular"
            with transaction(gate, directory, guard) as tx:
                versions = stage(gate, tx, guard, args, mode, directory)
                guard()
                require(switches_off(psutil), "second guarded process before launch")
                if phase == "desktop-gui":
                    result = gui_phase(guard, ui, directory, versions)
                else:
                    result = live_game(guard, ui, directory, mode, versions, args)
                guard()
            result.update(phase=phase, txId=tx, finishedUtc=now(), restore=sha(directory / "restore.json"),
                          prelaunch=sha(directory / "prelaunch.json"))
            save(directory / "capture.json", result)


def capture_receipt(directory):
    report = read(directory / "capture.json")
    restore = read(directory / "restore.json")
    require(report["phase"] == directory.name and restored_baseline(restore, report["txId"])
            and report["restore"] == sha(directory / "restore.json")
            and report["prelaunch"] == sha(directory / "prelaunch.json"), "unverified restoration")
    if directory.name == "desktop-gui":
        require(report["exit"] == 0 and [s["mode"] for s in report["screens"]] ==
                ["regular", "empire", "regular", "clones"], "missing launcher switch")
        for shot in [*report["screens"], report["screens"][1]["customize"]]:
            require(sha(directory / shot["png"]) == shot["sha256"], "changed GUI capture")
    else:
        require(report["mode"]+"-d12" == directory.name and report["difficulty"] == 12 and report["d3d12"] is True
                and set(report["renderer"]) == {"dxgi.dll", "d3d12.dll", "d3d12core.dll"}
                and report["exit"]["shutdown"] == "unassisted-quit" and report["exit"]["dumps"] == 0
                and report["exit"]["game"] == report["exit"]["runner"] == 0, "incomplete game run")
        require(all(r.get("world") is True for frames in report["frames"].values() for r in frames),
                "non-world frame credited as evidence")
        difficulty(report["difficulty"], report["briefing"])
        for name in ("system-audio.wav", "system-audio.json"):
            require(sha(directory / name) == report["audio"][name], f"changed recording {name}")
        for name, digest in report["logHashes"].items():
            require(Path(name).name == name and sha(directory / "logs" / name) == digest, "changed session log")
        require(sha(directory / "events.jsonl") == report["eventsSha256"]
                and sha(directory / "actions.json") == report["actionsSha256"], "changed event or input log")
        actions = read(directory / "actions.json")
        for key, frames in report["frames"].items():
            require(all(r in actions["frames"][key] for r in frames), "unrecorded frame in capture")
        def saved_log(mid, prefix=""):
            name = f"{prefix}mod-{mid}.log"
            require(name in report["logHashes"], f"unbound {prefix}{mid} log")
            return decode_log((directory / "logs" / name).read_bytes())
        clean_trace({CLEAN: saved_log(CLEAN)})
        if f"exo45-mod-{CLEAN}.log" in report["logHashes"]:
            clean_trace({CLEAN: saved_log(CLEAN, "exo45-")})
        replay_slots(directory, report, actions, saved_log(DOUBLED))
        require(all(report[key] == actions[key] for key in ("combatStartNs", "finishedNs", "combat",
                                                             "activeSeconds", "transportIds")),
                "changed combat window or carrier IDs")
        active = combat_seconds(report["combat"])
        require(report["combatStartNs"] <= report["combat"][0]["startNs"]
                and report["combat"][-1]["endNs"] <= report["finishedNs"], "actions outside combat window")
        require(active == report["activeSeconds"] and
                report["dropships"] == dropships(saved_log(CHAOS), report["difficulty"], active_seconds=active),
                "changed dropship evidence")
        bind_waves(report)
        events = read_events(directory)
        replay_sightings(report, events)
        if report["mode"] == "clones":
            require(report["mounts"] == actions["mounts"], "changed mounted actions")
            extra = {p: (saved_log(CAMERA, p), saved_log(HUD, p))
                     for p in {m.get("logPrefix") for m in report["mounts"] if m.get("logPrefix")}}
            replay_mounts(saved_log(CAMERA), saved_log(HUD), report, extra_logs=extra or None)
            for proof in report["mounts"]:
                hatch, delivery = proof["hatch"], proof["delivery"]
                for kind, data in (("trigger", proof["trigger"]), ("interact", hatch),
                                    ("input", dict(keys=["E"], startNs=hatch["startNs"], endNs=hatch["endNs"])),
                                   ("delivered", dict(entity=delivery["entity"], resource=delivery["resource"],
                                                      unitRef=delivery["unitRef"], deliveryNs=delivery["ns"]))):
                    require(any(e.get("event") == kind and data.items() <= e.items() for e in events),
                            f"unbound {kind} event")
                row = next(r for r in report["frames"]["before_board"] if r["png"] == hatch["png"])
                require(sha(directory/"frames"/row["png"]) == row["sha256"], "changed hatch frame")
        else:
            require(report["worn"] == actions["worn"], "changed outfit readback")
            compare_walkway(report)
    return report


def whisper_audit(root):
    # A recheck invalidates the previous verdict immediately, even if receipt
    # decoding or model initialization subsequently throws.
    for phase in ("all", "empire-d12", "clones-d12"):
        prior = root / f"qualified-{phase}.json"
        if prior.exists():
            save(prior, {"qualified": False, "reason": "audio recheck", "at": now()})
    save(root / "whisper-audit.json", {"modes": {}, "errors": ["incomplete"], "started": now()})
    output, failures = {}, []
    for mode in MODES:
        directory = root / (mode+"-d12")
        try:
            report = capture_receipt(directory)
            output[mode] = {"runId": report["runId"], "capture": sha(directory / "capture.json"),
                            "audit": audit_audio(directory, mode, report), "proof": sha(directory / "whisper.json")}
        except Exception as exc:
            failures.append(f"{mode} {exc}")
    save(root / "whisper-audit.json", {"completed": now(), "modes": output, "errors": failures})
    require(not failures, " | ".join(failures))


def finish_review(root, phase):
    verdict = root / f"qualified-{phase}.json"
    save(verdict, {"qualified": False, "phase": phase, "reviewStarted": now()})
    if phase != "all" and (root / "qualified-all.json").exists():
        save(root / "qualified-all.json", {"qualified": False, "phase": phase, "reason": "mode recheck"})
    audit = read(root / "whisper-audit.json")
    require(not audit["errors"] and set(audit["modes"]) == set(MODES), "need passing Whisper audit of both runs")
    phases = PHASES[:3] if phase == "all" else (phase,)
    results, candidates = {}, set()
    with Automation() as ui:
        for key in phases:
            directory = root / key
            report = capture_receipt(directory)
            receipt = read(directory / "prelaunch.json")
            candidates.add((receipt["sha256"], receipt["launcher"]["sha256"]))
            if key == "desktop-gui":
                results[key] = {"capture": sha(directory / "capture.json"), "exit": report["exit"]}
                continue
            audio = audit["modes"][report["mode"]]
            require(audio["runId"] == report["runId"] and audio["capture"] == sha(directory / "capture.json")
                    and audio["proof"] == sha(directory / "whisper.json"), "stale Whisper audit")
            results[key] = review_visuals(directory, report, ui) | {"audio": audio}
    require(len(candidates) == 1, "different launcher builds or gameplay catalogs across runs")
    catalog, launcher = candidates.pop()
    save(verdict, {"qualified": True, "phase": phase, "qualifiedUtc": now(),
                   "catalog": catalog, "launcherSha256": launcher, "evidence": results})


def arguments(argv):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""Use the merged local catalog, hash-verified ZIP directories and flat full D: exports.
The controller waits up to 5 minutes for 120 idle seconds on an unlocked desktop. The harness checks
cha_berserker in the base game archive. A --route file adapts the 1280x720
ship and menus to the candidate, e.g. {"empire":{"armory":[{"keys":["W"],"seconds":0.4}]}}.
After capture, open each D12 folder's review.html. Select original frames, record the visible
evidence, draw the requested boxes and save review.json there. Run --phase whisper-audit
if using independent phases, then --phase all --review. Review and Whisper never launch either app.
An incomplete run exits nonzero. No result is inferred from the presence of a file.""")
    p.add_argument("--phase", choices=PHASES, required=True)
    p.add_argument("--out", type=Path, required=True, help="D: evidence folder under v255-staging/wave3")
    p.add_argument("--attempt", help="failed attempt ID for soak-adjudicate")
    p.add_argument("--reason", help="human review rationale for soak-adjudicate")
    p.add_argument("--catalog", type=Path, help="Wave 2 gameplay JSON")
    p.add_argument("--launcher-exe", type=Path, help="explicit release-candidate Clonedivers.exe")
    p.add_argument("--zips", type=Path, action="append", help="repeat for the 13 r31 uploads and the six retained downloads, or supply all 19 QA inputs")
    for mode in MODES:
        p.add_argument("--"+mode+"-pack", type=Path)
    p.add_argument("--voice-dir", type=Path, default=BASE / "project/HellForge/mods" / VOICE_FOLDER)
    p.add_argument("--planet", type=int, default=114, help="Automaton planet, dark or acid biome required in Empire")
    p.add_argument("--mission-pick", type=int, default=0)
    p.add_argument("--combat-seconds", type=int, default=540, help="active only, D12 480 to 600, soak minimum 540")
    p.add_argument("--soak-budget-seconds", type=int, default=SOAK_BUDGET_SECONDS,
                   help="wall clock for all deployments and combat in one process (default 2700)")
    p.add_argument("--soak-focus-seconds", type=int, default=SOAK_FOCUS_SECONDS,
                   help="wait for focus and an unobstructed QA pointer, 1..300 seconds (default 60)")
    p.add_argument("--max-missions", type=int, default=SOAK_MAX_MISSIONS, help="soak deployment cap (default 6)")
    p.add_argument("--berserker", type=lambda s: int(s, 16), default=BERSERKER,
                   help="optional assertion of the pinned build's cha_berserker ID")
    p.add_argument("--route", type=Path, help="optional per-mode bounded ship/menu movements and dial corrections")
    p.add_argument("--review", action="store_true", help="validate existing reviewed captures without live play")
    p.add_argument("--owner", type=int, help=argparse.SUPPRESS)
    args = p.parse_args(argv)
    if args.phase == "soak-adjudicate":
        if not re.fullmatch("[a-f0-9]{32}", args.attempt or "") or not (args.reason or "").strip():
            p.error("soak-adjudicate requires --attempt <32 hex ID> and a nonempty --reason")
    elif args.attempt is not None or args.reason is not None:
        p.error("--attempt and --reason are only for soak-adjudicate")
    if args.review and args.phase not in ("all", "empire-d12", "clones-d12"):
        p.error("review is for D12 captures or the full run")
    if args.phase in SOAK_PHASES:
        if not 1 <= args.soak_focus_seconds <= 300:
            p.error("--soak-focus-seconds must be 1..300")
        if args.combat_seconds < SOAK_MIN_SECONDS or not 1 <= args.soak_budget_seconds <= 3600 or args.max_missions < 1:
            p.error("soak requires >=540 active seconds, 1..3600 wall seconds and a positive mission cap")
    elif not MIN_COMBAT <= args.combat_seconds <= 600:
        p.error("invalid active duration")
    if args.planet < 0 or args.mission_pick < 0:
        p.error("invalid mission or active duration")
    if args.berserker != BERSERKER:
        p.error("wrong cha_berserker resource for build 25480438")
    if args.phase == "soak-verdict" and bool(args.launcher_exe) != bool(args.catalog):
        p.error("specify both --launcher-exe and --catalog to select a candidate")
    if args.phase not in ("whisper-audit", "recover", "soak-verdict", "soak-adjudicate") and not args.review:
        if not args.catalog or not args.zips or not args.launcher_exe:
            p.error("live setup requires --launcher-exe, --catalog and --zips")
        for mode in MODES:
            if args.phase in ("all", "desktop-gui", mode+"-d12", mode+"-soak") and not getattr(args, mode+"_pack"):
                p.error(f"live setup requires --{mode}-pack")
    return args


def main(argv):
    args = arguments(argv)
    roots = (Path(r"D:\v255-staging\wave3"), BASE / "wave3")
    require(os.name == "nt" and args.out.is_absolute() and any(args.out != r and args.out.is_relative_to(r) for r in roots)
            and args.out.resolve() == args.out and ".." not in args.out.parts, "unsafe output location")
    if args.phase == "soak-adjudicate":
        with exclusive():
            decision = soak_adjudicate(args.out, args.attempt, args.reason)
        print(json.dumps(decision, indent=2))
        return 0
    if args.phase == "soak-verdict":
        candidate = soak_candidate(args.launcher_exe, args.catalog) if args.catalog else None
        args.out.mkdir(parents=True, exist_ok=True)
        with exclusive():
            result = soak_verdict(args.out, candidate)
        print(json.dumps(result, indent=2))
        return 0 if result["verdict"] == "passed" else 2
    if args.phase in SOAK_PHASES:
        from perf_capture import require_presentmon
        require_presentmon()
    if args.phase == "recover":
        require(args.out.name in PHASES[:3] or (args.out.parent.parent.name in SOAK_PHASES
                and args.out.parent.name == "attempts" and re.fullmatch("[a-f0-9]{32}", args.out.name)),
                "recover requires the interrupted phase or soak attempt directory")
        live_environment(args.out)
        import qa_baseline_and_gate as gate
        with exclusive():
            recover_transaction(gate, args.out)
        print("PASS recovered QA baseline and game")
        return 0
    if args.review:
        finish_review(args.out, args.phase)
        print(f"PASS reviewed {args.phase}")
        return 0
    if args.phase == "whisper-audit":
        whisper_audit(args.out)
        print("PASS recorded Empire and Clones audio")
        return 0
    if args.owner:
        work(args)
        return 0
    args.out.mkdir(parents=True, exist_ok=True)
    phases = PHASES[:3] if args.phase == "all" else (args.phase,)
    if args.phase not in SOAK_PHASES:
        require(not any((args.out / name).exists() for name in phases), "use a new output directory for a fresh capture")
    # Detach the transaction owner itself, before it creates HellForge.Session.
    # It observes controller death and retains responsibility for its own finally.
    worker = wmi([sys.executable, "-B", Path(__file__).resolve(), *argv, "--owner", str(os.getpid())], Path.cwd())
    handle = process_handle(worker.pid)
    try:
        code = exit_code(handle, 6*3600)
    finally:
        handle.Close()
    require(code == 0, f"detached worker failed with {code}, see {args.out / (args.phase+'-blocked.txt')}")
    if args.phase in SOAK_PHASES:
        path = args.out / args.phase / "soak.json"
        result = read(path)
        # WMI runs the transaction owner without the controller's stdout.
        print(soak_summary(result), flush=True)
        return 0 if result["verdict"] == "passed" else 2
    for name in phases:
        capture_receipt(args.out / name)
    if args.phase == "all":
        whisper_audit(args.out)
    if args.phase != "desktop-gui":
        raise Blocked("captured, awaiting frame review and both audio audits before qualification")
    print("PASS isolated desktop GUI")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except Exception as error:
        import traceback
        if "--owner" in sys.argv:
            options = arguments(sys.argv[1:])
            roots = (Path(r"D:\v255-staging\wave3"), BASE / "wave3")
            if options.out.resolve() == options.out and any(options.out != r and options.out.is_relative_to(r) for r in roots):
                (options.out / (options.phase+"-blocked.txt")).write_text(traceback.format_exc(), encoding="utf-8")
        print(f"BLOCKED {type(error).__name__} {error}", file=sys.stderr)
        sys.exit(2)

"""Check the reviewed 0.3.2, 0.3.1, 0.2.5 or historical 0.2.4 source package and optional private local diagnostics.

0.3.1 and 0.3.2 enable the reciprocal Stormtrooper greeting; their receipt must say so. The
earlier packages shipped the clip with playback disabled.
No playback, player identifiers, pairing assertions or authorization decisions.
"""
import argparse
import hashlib
import io
import json
from pathlib import Path
import re
import wave
import zipfile

PREFIX = "empire-lego-yoda/"
CUE = PREFIX + "audio/classic-lego-yoda-death.wav"
GREETING = PREFIX + "audio/stormtrooper-salute.wav"
ORIGIN = PREFIX + "audio/stormtrooper-salute.source.json"
EXPECTED = "f5f49f73e435113295fef77add8c4941b2b6fd7f0c1958ba1a8b3a9d038f4cef"
SALUTE = "18fb99c0fd67afce6b327ea0fcd727d63feee7dbdc860587cb4cb3127e0ce40c"
ORIGINAL = "6dc20c4b0c194e583a17dbc1d50ac6e862b798385cbf2c828c5e72dc2d9ba510"
# Bind the reviewed production gate, test-only pose switch, headers, manifest,
# torso mapping and provenance together across LF and CRLF source checkouts.
SOURCE = "111ff126f88aecd6ed539bf1578d1c844d2873e8e447a768fa72ecf8df96af40"
LEGACY_SOURCE = "0f0faeff26072602baa8499e6a827d280f49861a7bd280451144bf96bd884d84"
# 0.3.1 / 0.3.2: greeting enabled. Its package adds the pair detector in src/salute.h.
GREETING_SOURCE = "5e0753ff786c0450ad2d3f39829942987cdaf0aa89ef4bc8f76a2e0429d57bbe"
GREETING_SOURCE_032 = "c2590bd45df395269679e350a5320643f5fb0acde9f576c81ef3afc326df5083"
DETECTOR = PREFIX + "src/salute.h"
MEMBERS = {CUE, GREETING, ORIGIN} | {PREFIX + n for n in (
    "CREDITS.md", "README.md", "build-offline.ps1", "hellforge-mod.json",
    "src/assets.h", "src/clonedivers_em_layout.h", "src/empire_lego_yoda.c",
    "src/passive_pins.h", "src/visual_gate.h", "tests/yoda_test.c", "yoda-torsos.json")}


def check(condition, message):
    if not condition:
        raise ValueError(message)


def verify_wave(data, expected, rate, frames):
    check(hashlib.sha256(data).hexdigest() == expected, "Unexpected character recording")
    with wave.open(io.BytesIO(data)) as wav:
        check(wav.getparams()[:4] == (1, 2, rate, frames)
              and wav.getcomptype() == "NONE" and len(wav.readframes(frames)) == 2 * frames,
              "Character cue format changed")


def verify_package(archive):
    names = archive.namelist()
    enabled = DETECTOR in names
    members = MEMBERS | {DETECTOR} if enabled else MEMBERS
    check(len(names) == len(members) and set(names) == members, "Unexpected or ambiguous package members")
    check(all(entry.file_size <= 2_000_000 for entry in archive.infolist()), "Unexpected package member size")
    verify_wave(archive.read(CUE), EXPECTED, 11025, 14705)
    verify_wave(archive.read(GREETING), SALUTE, 24000, 28800)
    source = hashlib.sha256()
    for name in sorted(names):
        if name.endswith((".json", ".c", ".h")):
            normalized = archive.read(name).replace(b"\r\n", b"\n")
            source.update(name.encode() + b"\0" + hashlib.sha256(normalized).digest())
    check(source.hexdigest() in ((GREETING_SOURCE, GREETING_SOURCE_032) if enabled else (SOURCE, LEGACY_SOURCE)),
          "Unreviewed character source or provenance")
    record = json.loads(archive.read(ORIGIN))
    # The receipt must match the code: enabled exactly when the pair detector ships.
    check(record["sha256"] == SALUTE and record["sourceSha256"] == ORIGINAL
          and record["runtimeEnabled"] is enabled, "Unexpected greeting status")
    return dict(deathSha256=EXPECTED, greetingSha256=SALUTE, sourceSet=source.hexdigest(),
                declaredSourceSha256=ORIGINAL, startSeconds=record["startSeconds"],
                durationSeconds=record["durationSeconds"], runtimeGreetingEnabled=enabled,
                originalMediaReproduced=False, reciprocalSaluteVerified=False, livePlaybackVerified=False)


def observation(data, source_set=None):
    """Report a single offline mod log. A PlaySound success is only a request."""
    text = data.decode("utf-8")
    arms = [line for line in text.splitlines() if "armed:" in line]
    check(len(arms) == 1, "Missing, ambiguous or unsafe character state")
    pattern = (r"armed: version=(0\.2\.[45]|0\.3\.[12]) yoda=1 \(LEGO torso variants=(12|14|16)/(26|30)\) "
               r"salute=([01]) \(57678 B\)$")
    arm = re.search(pattern, arms[0])
    check(arm, "Missing character identity")
    version, eligible, total, salute = arm.groups()
    legacy = version == "0.2.4"
    # Only 0.3.1/0.3.2 with the complete Empire registry can arm the greeting.
    greetings = re.findall(r"salute attempt avatars=\d+,\d+ result=(?:started|refused)$", text, re.M)
    check(salute == "0" or (version in ("0.3.1", "0.3.2") and eligible == "14"), "Unsafe character state")
    check(text.count("salute attempt") == (len(greetings) if salute == "1" else 0)
          and all(text.index(arms[0]) < text.index(line) for line in greetings), "Unsafe character state")
    reviewed = {"0.2.4": LEGACY_SOURCE, "0.2.5": SOURCE, "0.3.1": GREETING_SOURCE, "0.3.2": GREETING_SOURCE_032}[version]
    check(source_set is None or source_set == reviewed, "Package/log mismatch")
    check((total == "30" and eligible in ("14", "16")) if legacy
          else (total == "26" and eligible in ("12", "14")), "Unexpected character coverage")
    attempts = [line for line in text.splitlines() if "yoda attempt" in line]
    results = []
    pattern = (r"yoda attempt slot=[0-3] avatar=\d+ kit=[A-F0-9]{8} body=\d+ "
               r"result=(started|refused) route=(local-poll|sdk-down)$")
    for line in attempts:
        match = re.search(pattern, line)
        check(match and text.index(arms[0]) < text.index(line), "Incomplete character attempt")
        if not legacy and eligible == "12":
            check(not re.search(r"kit=(B513FD54|E9ADD047) ", line), "Ordinary Clone armor triggered cue")
        results.append(match.group(1))
    return dict(eligibleVariants=int(eligible), deathRequestsStarted=results.count("started"),
                deathRequestsRefused=results.count("refused"), greetingAttempts=len(greetings))


def bound_observation(data, source_set, mode, torsos):
    """Cross-check visible 0.2.5, 0.3.1 or 0.3.2 log fields. The log cannot prove the health read or playback."""
    check(source_set in (SOURCE, GREETING_SOURCE, GREETING_SOURCE_032) and mode in ("clonedivers", "commandos", "empire"),
          "Bound observations require a reviewed 0.2.5, 0.3.1 or 0.3.2 package and mode")
    result = observation(data, source_set)
    # The four retired slots stay absent. Extension numbering in the reviewed
    # source starts at 8, with non-interleaved body order for slots 26-29.
    visuals = {i: (kit, i % 2) for i, kit in enumerate(("B513FD54", "B513FD54", "E9ADD047", "E9ADD047"))}
    visuals.update({i: (f"{int(row['kit'], 16):08X}", row["body"]) for i, row in enumerate(torsos, 8)})
    permitted = {i: pair for i, pair in visuals.items() if (8 <= i < 20) == (mode != "empire")}
    check(len(permitted) == result["eligibleVariants"], "Arm coverage differs from selected pack")
    armed = False
    current = None
    consumed = set()
    for line in data.decode("utf-8").splitlines():
        if "armed:" in line:
            armed = True
        elif "eligible local" in line:
            row = re.search(r"eligible local slot=[0-3] avatar=(\d+) network=(\d+) "
                            r"kit=([A-F0-9]{8}) body=([01]) visual=(\d+)$", line)
            check(armed and row, "Missing or malformed eligibility")
            avatar, network, kit, body, visual = row.groups()
            check(0 < int(avatar) <= 0xFFFFFFFF and int(network) <= 0xFFFFFFFF
                  and permitted.get(int(visual)) == (kit, int(body)), "Unqualified visual or avatar")
            current = (avatar, kit, body), (int(avatar), int(network))
        elif "yoda attempt" in line:
            # Slot migration is supported. A refusal consumes a death too.
            row = re.search(r"avatar=(\d+) kit=([A-F0-9]{8}) body=([01]) result=", line)
            check(current and row and row.groups() == current[0], "Attempt lacks matching eligibility")
            check(current[1] not in consumed, "Duplicate or ambiguous character attempt")
            consumed.add(current[1])
    return dict(result, boundAttempts=len(consumed), mode=mode)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--package", type=Path, required=True)
    parser.add_argument("--mod-log", type=Path)
    parser.add_argument("--mode", choices=("clonedivers", "commandos", "empire"),
                        help="Require matching 0.2.5, 0.3.1 or 0.3.2 eligibility for every observed request")
    args = parser.parse_args()
    if args.mode and not args.mod_log:
        parser.error("--mode needs a mod log")
    with zipfile.ZipFile(args.package) as archive:
        result = verify_package(archive)
        if args.mod_log:
            log = args.mod_log.read_bytes()
            result["independentObservation"] = (
                bound_observation(log, result["sourceSet"], args.mode,
                                  json.loads(archive.read(PREFIX + "yoda-torsos.json"))["torsos"])
                if args.mode else observation(log, result["sourceSet"]))
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()

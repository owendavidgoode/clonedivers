"""Check the reviewed 0.2.5 or historical 0.2.4 source package and optional private local diagnostics.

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
    check(len(names) == len(MEMBERS) and set(names) == MEMBERS, "Unexpected or ambiguous package members")
    check(all(entry.file_size <= 2_000_000 for entry in archive.infolist()), "Unexpected package member size")
    verify_wave(archive.read(CUE), EXPECTED, 11025, 14705)
    verify_wave(archive.read(GREETING), SALUTE, 24000, 28800)
    source = hashlib.sha256()
    for name in sorted(names):
        if name.endswith((".json", ".c", ".h")):
            normalized = archive.read(name).replace(b"\r\n", b"\n")
            source.update(name.encode() + b"\0" + hashlib.sha256(normalized).digest())
    check(source.hexdigest() in (SOURCE, LEGACY_SOURCE), "Unreviewed character source or provenance")
    record = json.loads(archive.read(ORIGIN))
    check(record["sha256"] == SALUTE and record["sourceSha256"] == ORIGINAL
          and record["runtimeEnabled"] is False, "Unexpected greeting status")
    return dict(deathSha256=EXPECTED, greetingSha256=SALUTE, sourceSet=source.hexdigest(),
                declaredSourceSha256=ORIGINAL, startSeconds=record["startSeconds"],
                durationSeconds=record["durationSeconds"], runtimeGreetingEnabled=False,
                originalMediaReproduced=False, reciprocalSaluteVerified=False, livePlaybackVerified=False)


def observation(data, source_set=None):
    """Report a single offline mod log. A PlaySound success is only a request."""
    text = data.decode("utf-8")
    arms = [line for line in text.splitlines() if "armed:" in line]
    check(len(arms) == 1 and "salute attempt" not in text, "Missing, ambiguous or unsafe character state")
    pattern = (r"armed: version=(0\.2\.[45]) yoda=1 \(LEGO torso variants=(12|14|16)/(26|30)\) "
               r"salute=0 \(57678 B\)$")
    arm = re.search(pattern, arms[0])
    check(arm, "Missing character identity")
    version, eligible, total = arm.groups()
    legacy = version == "0.2.4"
    check(source_set is None or source_set == (LEGACY_SOURCE if legacy else SOURCE), "Package/log mismatch")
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
                deathRequestsRefused=results.count("refused"), greetingAttempts=0)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--package", type=Path, required=True)
    parser.add_argument("--mod-log", type=Path)
    args = parser.parse_args()
    with zipfile.ZipFile(args.package) as archive:
        result = verify_package(archive)
    if args.mod_log:
        result["independentObservation"] = observation(args.mod_log.read_bytes(), result["sourceSet"])
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()

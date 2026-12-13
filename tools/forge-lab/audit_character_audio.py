"""Audit the private character package against 360 official game-pack selections without playback.

Use two immutable SHA-named local caches and fresh private output on the same volume.
The test host is compiled from the reviewed mod sources by build-offline.ps1.
"""
import argparse
from collections import defaultdict
import hashlib
import importlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import zipfile

from character_evidence import CUE, EXPECTED, GREETING, LEGACY_SOURCE, PREFIX, verify_package

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
V = importlib.import_module("verify-wwise-audibility")
ROOT = Path(__file__).resolve().parents[2]


def require(ok, message):
    if not ok:
        raise ValueError(message)


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def verified_witness(rows):
    expected = {f"{tier}/{mode}/{','.join(sorted(options))}": (tier, mode)
                for empire in (False, True)
                for tier, mode, options in V.enumerate_180_selectors(empire)}
    witness = {r["selector"]: r for r in rows}
    require(len(rows) == len(witness) == 360 and witness.keys() == expected.keys(),
            "Missing, extra or duplicate launcher selector")
    for key, row in witness.items():
        require((row["Texture"], row["Mode"]) == expected[key], "Launcher mode or tier mismatch")
    return witness


def fixture_assets(package, folder):
    """Read only the reviewed ZIP. The test host looks in its working directory first."""
    (folder/"audio").mkdir()
    (folder/"audio/stormtrooper-salute.wav").write_bytes(package.read(GREETING))
    (folder/"yoda-torsos.json").write_bytes(package.read(PREFIX + "yoda-torsos.json"))
    units = {int(s, 16) for s in re.findall(rb"0x([0-9a-fA-F]{16})ull", package.read(PREFIX + "src/assets.h"))}
    units.update(int(t["unit"], 16) for t in json.loads((folder/"yoda-torsos.json").read_bytes())["torsos"])
    return units


def offline_host(command, folder):
    # The standalone host can optionally inspect an installation. Never inherit
    # that developer opt-in during isolated archive verification.
    env = {k: v for k, v in os.environ.items() if k.upper() != "YODA_TEST_LIVE_MOD_DIR"}
    return subprocess.run(command, cwd=folder, env=env, capture_output=True, text=True, check=True, timeout=120)


def verify_pack(args, units, witness, label, cue, fixture):
    folder = getattr(args, label)
    file = getattr(args, label + "_catalog")
    catalog = sha(file)
    pack = json.loads(file.read_bytes())["pack"]
    require(pack["gameBuild"] == "25480438" and
            all(("empire" in f["modes"]) == (label == "empire") for f in pack["files"]),
            "Unexpected pack build or mode")
    owners, checked = set(), set()

    def verify(digest):
        require(re.fullmatch("[0-9a-f]{64}", digest), "Bad SHA key")
        if digest not in checked:
            require(sha(folder/digest) == digest, "Cache changed")
            checked.add(digest)

    for f in pack["files"]:
        digest = f["sha256"]
        if not f["name"].split("_")[-1].isdigit() or digest in checked:
            continue
        verify(digest)
        if any(r[1] == 0xE0A48D0BE9A7453F and r[0] in units for r in V.parse_directory(folder/digest)):
            owners.add(digest)

    groups = defaultdict(list)
    for tier, mode, options in V.enumerate_180_selectors(label == "empire"):
        key = f"{tier}/{mode}/{','.join(sorted(options))}"
        files = V.selection_entries(pack, tier, mode, options)
        require(V.selection_digest(files) == witness[key]["sha256"]
                and catalog == witness[key]["ManifestSha256"], "Selection changed")
        names = {f["name"] for f in files if f["sha256"] in owners}
        require(names, "No staged torso owners")
        group = tuple(sorted((f["name"], f["sha256"]) for f in files
                             if f["name"].removesuffix(".gpu_resources") in names))
        groups[group].append(key)
    for i, (files, keys) in enumerate(groups.items()):
        view = args.out / f"{label}-{i}"
        view.mkdir()
        for name, digest in files:
            require(re.fullmatch(r"[0-9a-f]{16}\.patch_\d+(?:\.gpu_resources)?", name), "Invalid patch path")
            verify(digest)
            os.link(folder/digest, view/name)
        trial = offline_host([args.host, view, args.out/f"{label}-fixture-{i}", cue], fixture)
        expected = 14 if label == "empire" else (16 if args.legacy else 12)
        require(f"Verified {expected} staged" in trial.stdout and "PASS:" in trial.stdout,
                "Unexpected character coverage")
        yield dict(label=label, selectors=keys, files=dict(files), result=trial.stdout)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("host", "package", "witness", "out", "clones", "empire"):
        parser.add_argument("--"+flag, type=lambda value: Path(value).resolve(), required=True)
    for label, release in (("clones", "r46"), ("empire", "r65")):
        parser.add_argument(f"--{label}-catalog", type=Path,
                            default=ROOT / f"Clonedivers/Resources/hellforge-{label}-{release}.json")
    args = parser.parse_args()
    witness = verified_witness(json.loads(args.witness.read_bytes()))
    args.out.mkdir(parents=True, exist_ok=False)
    cue = args.out/"cue.wav"
    with tempfile.TemporaryDirectory(dir=args.out) as work:
        fixture = Path(work)
        with zipfile.ZipFile(args.package) as z:
            provenance = verify_package(z)
            args.legacy = provenance["sourceSet"] == LEGACY_SOURCE
            cue.write_bytes(z.read(CUE))
            units = fixture_assets(z, fixture)
        require(sha(cue) == EXPECTED, "Private WAV differs")
        records = [row for name in ("clones", "empire")
                   for row in verify_pack(args, units, witness, name, cue, fixture)]
    require(sum(len(row["selectors"]) for row in records) == 360, "Missing selection evidence")
    report = dict(records=records, package=sha(args.package), host=sha(args.host), witness=sha(args.witness),
                  cue=EXPECTED, provenance=provenance, livePlaybackVerified=False)
    (args.out/"report.json").write_text(json.dumps(report, indent=2))
    print("360 selectors verified across", len(records), "distinct character archive sets")


if __name__ == "__main__":
    main()

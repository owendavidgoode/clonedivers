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
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
V = importlib.import_module("verify-wwise-audibility")
ROOT = Path(__file__).resolve().parents[2]
MOD = ROOT / "forge-mods/empire-lego-yoda"
CUE = "empire-lego-yoda/audio/classic-lego-yoda-death.wav"
EXPECTED = "f5f49f73e435113295fef77add8c4941b2b6fd7f0c1958ba1a8b3a9d038f4cef"


def require(ok, message):
    if not ok:
        raise ValueError(message)


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def verify_pack(args, units, witness, label, release, cue):
    folder = getattr(args, label)
    file = ROOT / f"Clonedivers/Resources/hellforge-{label}-{release}.json"
    catalog = sha(file)
    pack = json.loads(file.read_bytes())["pack"]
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
        trial = subprocess.run([args.host, view, args.out/f"{label}-fixture-{i}", cue],
                               cwd=MOD, capture_output=True, text=True, check=True, timeout=120)
        expected = 14 if label == "empire" else 16
        require(f"Verified {expected} staged" in trial.stdout and "PASS:" in trial.stdout,
                "Unexpected character coverage")
        yield dict(label=label, selectors=keys, files=dict(files), result=trial.stdout)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("host", "package", "witness", "out", "clones", "empire"):
        parser.add_argument("--"+flag, type=lambda value: Path(value).resolve(), required=True)
    args = parser.parse_args()
    units = {int(s, 16) for s in re.findall(r"0x([0-9a-fA-F]{16})ull", (MOD/"src/assets.h").read_text())}
    units.update(int(t["unit"], 16) for t in json.loads((MOD/"yoda-torsos.json").read_bytes())["torsos"])
    witness = {r["selector"]: r for r in json.loads(args.witness.read_bytes())}
    args.out.mkdir(parents=True, exist_ok=False)
    cue = args.out/"cue.wav"
    with zipfile.ZipFile(args.package) as z:
        require(z.namelist().count(CUE) == 1 and z.getinfo(CUE).file_size == 29454, "Missing or wrong cue")
        cue.write_bytes(z.read(CUE))
    require(sha(cue) == EXPECTED, "Private WAV differs")
    records = [row for name, rev in [("clones", "r31"), ("empire", "r60")]
               for row in verify_pack(args, units, witness, name, rev, cue)]
    require(sum(len(row["selectors"]) for row in records) == 360, "Missing selection evidence")
    report = dict(records=records, package=sha(args.package), host=sha(args.host), witness=sha(args.witness),
                  cue=EXPECTED, livePlaybackVerified=False)
    (args.out/"report.json").write_text(json.dumps(report, indent=2))
    print("360 selectors verified across", len(records), "distinct character archive sets")


if __name__ == "__main__":
    main()

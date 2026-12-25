#!/usr/bin/env python3
"""Read a completed Linux Forge run. Never starts a game, requests a sync or copies raw logs."""
from __future__ import annotations

import argparse
from contextlib import contextmanager
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import stat
import sys

BRIDGE = "forge/HellForge.Launcher.ClonediversBridge"
HELPERS = ("app/cli-linux/HellForge.Cli", "app/backend-linux/HellForge.LocalBackend",
           "app/launcher-linux/HellForge.Launcher", "app/linux/hellforge-linux.sh", "app/linux/hf-sandbox")
PROFILE = "profiles/default/"
MAX_JSON = 1024 * 1024
MODES = ("regular", "clonedivers", "commandos", "empire")
TIERS = ("full", "lighter", "reduced1024", "reduced512", "potato256")
OBSERVATIONS = ("skip", "yes", "no")
CHECKS = ("ship", "mission", "returned", "locked", "persisted", "relaunch")
SESSION = ("sandboxed", "gameLaunched", "ownershipConfirmed", "gameExitedNaturally", "jobEmpty",
           "backendStopped", "copyExeUnchanged", "copyDllUnchanged", "installedExeUnchanged", "installedDllUnchanged")


class SafeParser(argparse.ArgumentParser):
    def error(self, message):
        self.exit(2, "Invalid arguments. See --help. Never enter a sign-in code or a password.\n")


def require(ok):
    if not ok:
        raise ValueError("Evidence unavailable")


def root_path(path):
    p = Path(path).expanduser()
    require(p.is_absolute() and ".." not in p.parts and p.is_dir() and p.resolve(strict=True) == p)
    return p


@contextmanager
def read_file(root, relative):
    """Walk pinned components without symlinks. PC fallback is for offline unit tests only."""
    parts = Path(relative).parts
    require(parts and not Path(relative).is_absolute() and ".." not in parts)
    if os.name != "posix":
        path = root / relative
        require(path.resolve(strict=True) == path)
        with path.open("rb") as stream:
            yield stream
        return
    dir_flags = os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW
    current = os.open(root.anchor, dir_flags)
    try:
        for part in (*root.parts[1:], *parts[:-1]):
            child = os.open(part, dir_flags, dir_fd=current)
            os.close(current)
            current = child
        fd = os.open(parts[-1], os.O_RDONLY | os.O_NONBLOCK | os.O_NOFOLLOW, dir_fd=current)
        with os.fdopen(fd, "rb") as stream:
            info = os.fstat(stream.fileno())
            require(stat.S_ISREG(info.st_mode) and info.st_uid in (0, os.getuid()))
            yield stream
    finally:
        os.close(current)


def unique(pairs):
    result = {}
    for key, val in pairs:
        require(key not in result)
        result[key] = val
    return result


def document(root, relative):
    with read_file(root, relative) as f:
        data = f.read(MAX_JSON + 1)
    require(len(data) <= MAX_JSON)
    record = json.loads(data, object_pairs_hook=unique)
    require(type(record) is dict)
    return record


def present(root, relative, *, executable=False, empty_ok=False):
    try:
        with read_file(root, relative) as f:
            info = os.fstat(f.fileno())
            return (empty_ok or info.st_size > 0) and (not executable or os.name == "nt" or bool(info.st_mode & 0o111))
    except FileNotFoundError:
        return False


def file_hash(root, relative):
    with read_file(root, relative) as f:
        info = os.fstat(f.fileno())
        require(0 < info.st_size < 2**31 and f.read(6) == b"\x7fELF\x02\x01")
        require(f.seek(18) == 18 and f.read(2) == b">\x00")
        f.seek(0)
        sha = hashlib.sha256()
        for buf in iter(lambda: f.read(1024 * 1024), b""):
            sha.update(buf)
        require(os.fstat(f.fileno()).st_mtime_ns == info.st_mtime_ns)
        return sha.hexdigest()


def installation(app, forge, expected, bridge):
    companion = document(app, "forge/companion.json")
    install = document(forge, "hellforge-install.json")
    build = document(forge, "app/app-build.json")
    checks = {
        "candidatePair": present(app, "clonedivers", executable=True) and present(app, BRIDGE, executable=True)
                         and file_hash(app, "clonedivers") == expected
                         and file_hash(app, BRIDGE) == bridge == companion.get("bridgeSha256"),
        "companion": all(companion.get(k) == v for k, v in {
            "format": 1, "gameBuild": "25480438", "control": "native-linux", "engine": "0.1.58",
            "bridgeVersion": "2.7.0", "modSdk": 20, "hellforge": "0.5.0-beta"}.items()),
        "build": install.get("schemaVersion") == 1 and install.get("buildId") == "25480438",
        "engine": build.get("engine") == "0.1.58" and
                  bool(re.fullmatch(r"0\.5\.0-beta(?: \([0-9a-f]{7,40}\))?", str(build.get("version")))),
        "prefix": any(p.name == "drive_c" and p.parent.name == "pfx" for p in forge.parents)
                  and all(part.lower() != "steamapps" for part in forge.parts),
        "helpers": all(present(forge, name, executable=True) for name in HELPERS),
        "game": present(forge, "game/bin/helldivers2.exe"),
        "catalog": present(forge, "app/catalogue-default/progression-data.json") or
                   present(forge, "app/catalogue-pinned.json"),
    }
    return checks


def instant(text):
    require(type(text) is str)
    date = datetime.fromisoformat(text.replace("Z", "+00:00"))
    require(date.tzinfo is not None)
    return date


def session(forge, run, start):
    require(re.fullmatch(r"[a-f0-9]{32}", run))
    record = document(forge, f"logs/sessions/{run}/result.json")
    require(record.get("runId") == run)
    began = instant(record["startedUtc"])
    ended = instant(record["completedUtc"])
    require(start <= began <= ended <= datetime.now(timezone.utc))
    flags = {k: record[k] if type(record.get(k)) is bool else None for k in SESSION}
    flags.update(observed=record.get("status") == "observed",
                 cleanGameExit=record.get("gameExitCode") == "0x00000000",
                 elapsedMinutes=int((ended - began).total_seconds() // 60))
    return flags


def collect(args):
    app, forge = root_path(args.app), root_path(args.forge)
    results = Path.cwd().resolve(strict=True)
    require(not results.is_relative_to(app) and not results.is_relative_to(forge))
    if os.name == "posix":
        info = results.stat()
        require(info.st_uid == os.getuid() and info.st_mode & 0o077 == 0)
    require(all(re.fullmatch(r"[0-9a-f]{64}", h) for h in (args.launcher_sha256, args.bridge_sha256)))
    if os.name == "posix":
        require(forge.stat().st_uid == os.getuid())
    checks = installation(app, forge, args.launcher_sha256, args.bridge_sha256)
    state = {"profilePresent": present(forge, PROFILE+"profile.json"),
             "importReceiptPresent": present(forge, PROFILE+"clonedivers-account-import.json"),
             "pendingImportPresent": present(forge, PROFILE+"clonedivers-account-import.pending.json", empty_ok=True)}
    report = {"format": 2, "phase": "installation", "installation": checks,
              "profileMetadata": state, "recordedUtc": datetime.now(timezone.utc).isoformat(),
              "launcherSha256": args.launcher_sha256 if checks["candidatePair"] else None,
              "bridgeSha256": args.bridge_sha256 if checks["candidatePair"] else None}
    ok = all(checks.values()) and not state["pendingImportPresent"]
    if args.session:
        require(args.baseline and args.mode and args.tier)
        baseline = document(root_path(args.baseline.parent.absolute()), args.baseline.name)
        require(baseline.get("phase") == "installation" and baseline.get("format") == 2 and
                baseline.get("bridgeSha256") == args.bridge_sha256 and
                baseline.get("launcherSha256") == args.launcher_sha256 and baseline.get("checksPassed") is True)
        flags = session(forge, args.session, instant(baseline["recordedUtc"]))
        report.update(phase="session", session=flags)
        observations = {k: getattr(args, k) for k in CHECKS}
        require(all(v in OBSERVATIONS for v in observations.values()))
        require(args.mode in MODES and args.tier in TIERS and args.progression in ("skip", "sync", "existing"))
        require(args.owned is None or type(args.owned) is int and 0 <= args.owned <= 256)
        report["operatorObservations"] = dict(observations, mode=args.mode, tier=args.tier,
                                               progression=args.progression, ownedPages=args.owned)
        ok &= all(flags[k] is True for k in (*SESSION, "observed", "cleanGameExit"))
        ok &= all(observations[k] == "yes" for k in ("ship", "mission", "returned"))
        ok &= "no" not in observations.values()
        if args.progression != "skip":
            ok &= state["profilePresent"] and state["importReceiptPresent"] and args.owned is not None
            ok &= observations["locked"] == observations["persisted"] == "yes"
    else:
        require(not any((args.baseline, args.mode, args.tier)) and args.owned is None and
                args.progression == "skip" and all(getattr(args, k) == "skip" for k in CHECKS))
    report.update(checksPassed=ok, releaseAccepted=False, audioMeasured=False, performanceMeasured=False)
    return report


def save(report, path):
    # Emit only under the current private results folder, never replace anything.
    require(path.parent == Path(".") and re.fullmatch(r"[a-z0-9_-]{1,60}\.json", path.name))
    data = (json.dumps(report, indent=2) + "\n").encode("ascii")
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, "wb") as f:
        f.write(data)


def parser():
    ap = SafeParser(description=__doc__)
    ap.add_argument("--app", required=True, type=Path, help="absolute extracted Forge launcher directory")
    ap.add_argument("--forge", required=True, type=Path, help="absolute private pfx/drive_c/HellForge directory")
    ap.add_argument("--launcher-sha256", required=True, help="trusted candidate launcher checksum, lowercase")
    ap.add_argument("--bridge-sha256", required=True, help="trusted companion bridge checksum, lowercase")
    ap.add_argument("--out", required=True, type=Path, help="new simple lowercase .json filename in current folder")
    ap.add_argument("--session", help="local completed run directory name, never included in output")
    ap.add_argument("--baseline", type=Path)
    ap.add_argument("--mode", choices=MODES)
    ap.add_argument("--tier", choices=TIERS)
    ap.add_argument("--progression", choices=("skip", "sync", "existing"), default="skip")
    ap.add_argument("--owned", type=int)
    for name in CHECKS:
        ap.add_argument("--"+name, choices=OBSERVATIONS, default="skip")
    return ap


def main():
    args = parser().parse_args()
    try:
        require(sys.platform == "linux" and platform.machine() == "x86_64" and os.getuid() != 0)
        report = collect(args)
        save(report, args.out)
    except (OSError, ValueError, TypeError, KeyError, OverflowError, RecursionError):
        print("No valid evidence. Check paths, user, baseline, completed session and fresh output name locally.")
        return 2
    print("Local checks complete." if report["checksPassed"] else "Incomplete checks. Review the local JSON.")
    return 0 if report["checksPassed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""Bind a private Forge QA run to its staged content, machine, profile and frozen criteria."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import subprocess
import sys
import tempfile
from typing import Any
import zipfile

HERE = Path(__file__).resolve().parent
RESOURCES = HERE.parents[1] / "Clonedivers/Resources"
POLICY_HASH = "60eed319bd1bae9808b70f718bd6926f001aee76d1431f0766df19b5e8b3ddea"
PROFILE = "clonedivers-armory"
BUNDLED = {"skyeshade.vanilla-plus": "bundled", "hellforge.editor": "0.4.2", "skyeshade.hell-forge": "0.16.1"}
PACKS = {"commandos": "pack.b7b312b3-d764-4c7e-a287-3ce7e6b65851",
         "empire": "pack.ef3458f5-f409-4f24-8933-05fdc10a0061"}
Doc = dict[str, Any]


def require(valid: bool, reason: str) -> None:
    if not valid:
        raise ValueError(reason)


def read(path: Path) -> Doc:
    doc = json.loads(path.read_bytes())
    require(isinstance(doc, dict), f"expected object in {path.name}")
    return doc


def save_once(path: Path, doc: Doc) -> None:
    content = json.dumps(doc, allow_nan=False, sort_keys=True, indent=2) + "\n"
    path.parent.mkdir(exist_ok=True, parents=True)
    with path.open("x", encoding="utf-8", newline="\n") as stream:
        stream.write(content)


def digest(value: Any) -> str:
    raw = json.dumps(value, allow_nan=False, sort_keys=True, separators=(",", ":"))
    return hashlib.sha256(raw.encode()).hexdigest()


def sha(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as stream:
        while chunk := stream.read(1 << 20):
            h.update(chunk)
    return h.hexdigest()


def checked(root: Path, name: str) -> Path:
    path = root / name
    require(not Path(name).is_absolute() and "\\" not in name and ":" not in name and
            all(part not in {"", ".", ".."} for part in name.split("/")) and
            path.resolve(strict=True) == root.resolve() / name, f"unsafe path: {name}")
    return path


def file_set(root: Path) -> dict[str, str]:
    require(root.is_dir(), f"missing directory: {root.name}")
    return {path.relative_to(root).as_posix(): sha(checked(root, path.relative_to(root).as_posix()))
            for path in sorted(root.rglob("*")) if path.is_file()}


def policy(path: Path = HERE / "criteria-v1.json") -> Doc:
    value = read(path)
    require(digest(value) == POLICY_HASH, "criteria changed, start a new comparison with matched controls")
    return value


def inspect_runtime(root: Path, pins: Doc) -> Doc:
    app = root / "app"
    files = {k: sha(checked(root, k)) for k in pins["sha256"]}
    require(files == pins["sha256"], "quarantine game, SDK or loader drift")
    loader, engine = read(app / "app-build.json"), read(app / "engine.json")
    require(loader["version"] == pins["launcher"] and loader["engine"] == engine["version"] == pins["engine"]
            and engine["build"] == pins["gameBuild"], "runtime identity changed")
    for name, expected in engine["files"].items():
        observed = sha(checked(app, name))
        require(observed == expected.lower(), f"engine file drift: {name}")
        files["app/" + name] = observed
    return {"engine": engine["version"], "build": engine["build"], "cli": loader["version"],
            "sdk": pins["sdk"], "loaderCommit": loader["commit"], "files": files}


def identity(catalog: Doc) -> Doc:
    """Compare the public short match code and a second, content-sensitive ordered identity."""
    artifacts = {a["Id"]: a for a in catalog["Artifacts"]}
    order = catalog["Order"]
    require(len(artifacts) == len(catalog["Artifacts"]) and set(order) == set(artifacts) | set(BUNDLED)
            and len(order) == len(set(order)), "catalog ownership/order mismatch")
    entries, content = [], []
    for mid in order:
        if mid in BUNDLED:
            token, fingerprint = BUNDLED[mid], BUNDLED[mid]
        else:
            item = artifacts[mid]
            if "gameplay false" in item["Source"].lower():
                continue
            token, fingerprint = item["Version"] or item["Name"], item["ContentHash"]
            require(bool(re.fullmatch("[0-9a-f]{64}", fingerprint)), f"missing content identity for {mid}")
        entries.append((mid, token))
        content.append((mid, token, fingerprint))
    revision = catalog["Id"].split("-")[-1]
    require(bool(re.fullmatch("r[0-9]+[a-z0-9]*", revision)), "invalid catalog revision")
    generation = int(re.match(r"r([0-9]+)", revision)[1])
    if generation >= 23:
        canonical = "clonedivers-squad-v2\n" + "\n".join(
            f"{mid}@{version}#{fingerprint}" for mid, version, fingerprint in sorted(content))
    else:
        canonical = "clonedivers-squad-v1\n" + "\n".join(f"{mid}@{version}" for mid, version in sorted(entries))
    short = hashlib.sha256(canonical.encode()).hexdigest()[:4]
    return {"match": f"{revision}-{short}", "gameplay": digest([catalog["GameBuild"], content])}


def check_identity(current: Doc, previous: list[Doc]) -> None:
    for old in previous:
        require(current["match"] != old["match"] or current["gameplay"] == old["gameplay"],
                "gameplay changed under a previously assigned match code")


def active_order(status: Doc, settings: Doc, catalog: Doc, mode: str) -> tuple[list[str], Doc]:
    require(not status.get("problems"), "Forge reports mod problems")
    enabled = [mod for mod in status["mods"] if mod["enabled"]]
    active = {mod["id"]: mod for mod in enabled}
    require(len(enabled) == len(active), "duplicate active mod ID")
    expected = catalog["Order"] + [PACKS[mode]]
    order = [mid for mid in settings["order"] if mid in active]
    require(set(active) == set(expected) and not set(settings["disabled"]).intersection(active)
            and order == expected, "wrong mod, activation or effective order")
    require(settings["share"] is False and settings["listPublic"] is False and
            settings["strangers"] == "off", "QA activation is not private")
    return order, active


def pack_files(folder: Path, reference: Path, manifest: Path, mode: str, tier: str, build: str) -> Doc:
    """Use an independent launcher export, never the staged selection alone."""
    require(reference.resolve() != folder.resolve(), "same pack used for reference and test")
    want = read(reference / "clonedivers-export.json")["Selection"]
    got = read(folder / "clonedivers-export.json")["Selection"]
    pack = read(manifest)["pack"]
    require((got["Mode"], got["Texture"], got["GameBuild"], got["ManifestSha256"].lower(), got["Version"])
            == (mode, tier, build, sha(manifest), pack["version"]), "stale pack, mode, tier or manifest")
    require(got["Options"] == want["Options"] and
            all(got[k] == want[k] for k in ("Mode", "Texture", "Version", "GameBuild", "ManifestSha256")),
            "selector mismatch")
    require("pack." + read(folder / "manifest.json")["Guid"] == PACKS[mode], "pack GUID mismatch")

    def names(selection: Doc) -> list[tuple[str, int, str]]:
        return [(x["Name"], x["Size"], x["Sha256"].lower()) for x in selection["Files"]]

    files = names(want)
    require(bool(files) and names(got) == files and len(set(x[0].lower() for x in files)) == len(files),
            "inactive, missing or duplicated pack file")
    require({x.name for x in folder.iterdir()} == {"clonedivers-export.json", "manifest.json"} |
            {x[0] for x in files}, "unexpected pack overlay")
    for name, size, expected in files:
        path = checked(folder, name)
        require(path.stat().st_size == size and sha(path) == expected, f"damaged pack file: {name}")
    return {"mode": mode, "texture": tier, "version": got["Version"], "manifest": sha(manifest),
            "options": got["Options"], "files": files}


def inspect_mod(root: Path, mod: Doc, entry: Doc | None, cli: Path) -> Doc:
    mid = mod["id"]
    folder = Path(mod["folder"]).resolve(strict=True)
    require(folder.is_relative_to(root / "mods") and not mod.get("unsupported"), f"invalid mod folder: {mid}")
    files = file_set(folder)
    require(bool(files), f"empty mod: {mid}")
    info = {"version": mod["version"], "files": files}
    if entry:
        require(not entry["Version"] or entry["Version"] == mod["version"], f"wrong version: {mid}")
        with tempfile.TemporaryDirectory(prefix="forge-verify-") as temp:
            if mod.get("archive"):
                archive = Path(mod["archive"]).resolve(strict=True)
                require(archive.is_relative_to(root / "mods") and archive.stat().st_size == entry["Bytes"] and
                        sha(archive) == entry["Sha256"].lower(), f"archive mismatch: {mid}")
                info["archive"] = entry["Sha256"]
            else:
                archive = Path(temp) / "pack.zip"
                with zipfile.ZipFile(archive, "w") as output:
                    for name in files:
                        output.write(folder / name, name)
            result = subprocess.check_output([cli, "mod-hash", "--mod", archive], cwd=root, timeout=120)
            info["contentHash"] = json.loads(result)["hash"]
            require(info["contentHash"] == entry["ContentHash"], f"content mismatch: {mid}")
    state = mod.get("build")
    if state:
        require(state["state"] == "built" and not state["error"], f"uncompiled mod: {mid}")
        build_root = checked(root, f"temp/mod-builds/{mid}")
        record = read(build_root / "record.json")
        dll = checked(build_root, record["Key"][:16] + "/" + record["Dll"])
        require(not record["Error"] and record["DllSha256"].lower() == sha(dll), f"binary drift: {mid}")
        info["build"] = {k: record[k] for k in ("Key", "SourceHash", "Dll", "DllSha256")}
    return info


def machine() -> Doc:
    data: Doc = {"os": platform.platform(), "arch": platform.machine()}
    if os.name == "nt":
        script = ("Get-CimInstance Win32_VideoController | Select-Object Name, DriverVersion, "
                  "CurrentHorizontalResolution, CurrentVerticalResolution | ConvertTo-Json -Compress")
        data["gpu"] = json.loads(subprocess.check_output(["powershell", "-NoProfile", "-NonInteractive",
                                                          "-Command", script], timeout=30))
    return data


def freeze(root: Path, catalog_path: Path, reference: Path, manifest: Path, mode: str,
           tier: str, region: str, source: str, previous: list[Doc]) -> Doc:
    root = root.resolve(strict=True)
    pins = policy()["runtime"]
    require(bool(re.fullmatch("[0-9a-f]{40}", source)), "expected full source revision")
    require(read(root / "launcher-settings.json")["selectedProfile"] == PROFILE, "require private QA profile")
    runtime = inspect_runtime(root, pins)
    profile = root / "profiles" / PROFILE / "profile.json"
    user = root / "userdata/profiles" / PROFILE
    catalog = read(catalog_path)
    require(catalog["GameBuild"] == pins["gameBuild"], "catalog targets different game build")
    ids = identity(catalog)
    check_identity(ids, previous)
    cli = root / "app/cli/HellForge.Cli.exe"
    status = json.loads(subprocess.check_output([cli, "mods"], cwd=root, timeout=120))
    options = read(root / "mods/clonedivers-host-options.json")
    options.pop("updatedUtc", None)
    require(options["activeMode"] == mode, "host mode differs from active selection")
    settings = read(root / "mods/hellforge-mods.json")
    order, active = active_order(status, settings, catalog, mode)
    entries = {a["Id"]: a for a in catalog["Artifacts"]}
    mods = {mid: inspect_mod(root, active[mid], entries.get(mid), cli) for mid in catalog["Order"]}
    pack_folder = Path(active[PACKS[mode]]["folder"]).resolve(strict=True)
    require(pack_folder.is_relative_to(root / "mods"), "pack outside QA root")
    pack = pack_files(pack_folder, reference, manifest, mode, tier, pins["gameBuild"])
    # Forge groups gameplay, client and pack mods for activation, preserving
    # the configured relative order within each group. Its result is reversed.
    activation = [m["id"] for m in status["mods"] if m["enabled"]]
    payload = {"runtime": runtime, "catalog": sha(catalog_path), "order": order, "mods": mods,
               "activationOrder": activation,
               "pack": pack, **ids}
    return {"format": 1, "criteria": POLICY_HASH, "source": source, "artifact": digest(payload),
            **payload, "roleSettings": options, "region": region, "machine": machine(),
            "profileSchema": read(profile)["schemaVersion"], "profileSha": sha(profile),
            "bindings": sha(user / "cloud/input_settings.config"),
            "settings": sha(user / "user_settings.config"), "profileTree": digest(file_set(user))}


def compare(before: Doc, after: Doc, restored: bool = False) -> None:
    require(before["format"] == after["format"] == 1 and
            before["criteria"] == after["criteria"] == POLICY_HASH, "invalid policy")
    check_identity(after, [before])
    for key in ("runtime", "artifact", "catalog", "mods", "pack", "order", "activationOrder", "roleSettings", "source",
                "gameplay", "match", "machine", "region", "bindings", "profileSchema"):
        require(digest(before[key]) == digest(after[key]), f"quarantine {key} drift")
    if restored:
        for key in ("profileSha", "profileTree", "settings"):
            require(before[key] == after[key], f"failed restoration of {key}")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--install", required=True, type=Path)
    parser.add_argument("--catalog", required=True, type=Path)
    parser.add_argument("--manifest", required=True, type=Path)
    parser.add_argument("--reference", required=True, type=Path)
    parser.add_argument("--mode", choices=PACKS, required=True)
    parser.add_argument("--tier", required=True)
    parser.add_argument("--source", required=True)
    parser.add_argument("--region", required=True)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--previous", action="append", default=[], type=Path, help="immutable prior run manifest")
    parser.add_argument("--check", type=Path)
    parser.add_argument("--restored", action="store_true")
    args = parser.parse_args(argv)
    try:
        controls = [identity(read(RESOURCES / f"forge-gameplay-build25480438-r{rev}.json"))
                    for rev in (21, 22)]
        for entry, code in zip(controls, ("r21-baf2", "r22-269a"), strict=True):
            require(entry["match"] == code, "control code does not match the original launcher")
        snapshot = freeze(args.install, args.catalog, args.reference, args.manifest, args.mode, args.tier,
                          args.region, args.source, controls + [read(x) for x in args.previous])
        if args.check:
            compare(read(args.check), snapshot, args.restored)
        save_once(args.output, snapshot)
        print(snapshot["artifact"], snapshot["match"], len(snapshot["mods"]), "mods",
              len(snapshot["pack"]["files"]), "pack files")
    except (OSError, KeyError, ValueError, TypeError, subprocess.SubprocessError) as exc:
        print(f"Invalid QA environment: {exc}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)

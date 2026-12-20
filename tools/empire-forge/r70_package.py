"""Package only the five verified r70 deltas. No launcher, release catalog or live install writes."""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import zipfile

import r70_assets as A
from r70_assets import P, V, info, require
import r70_build as build
import r70_finish as finish
import r70_preserve as pins
import r70_verify as verify
import candidate_catalog

DIST = A.STAGE / "dist"
CLI_REL = "app/cli/HellForge.Cli.exe"
CLI = A.PROJECT.parent / "qa/r22-24/HellForge" / CLI_REL
TITLE, MAIN = "title", "visuals"


def raw_files(profile: str, optional: bool):
    folder = build.folder(profile, optional)
    files = sorted(folder.glob("*.patch_*"))
    require(len(files) == (3 if optional else 9) and set(folder.iterdir()) == set(files),
            f"Unexpected staging inputs {folder}")
    return files


def manifest(profile: str, optional: bool):
    label = "optional title" if optional else "Armory and fleet"
    return {"format": 1, "id": "clonedivers.empire-r70-" + (TITLE if optional else MAIN),
            "name": f"EmpireDivers r70 {label} ({profile})", "version": "2.5.4", "game": "25480438",
            "description": f"Offline {profile} visual delta for EmpireDivers 2026.12.20-r69. "
                           "For integration into the matching Empire pack only.",
            "gameplay": False, "coop": "per-player"}


def make_zip(out: Path, package: dict, files: list[Path]):
    """Use fixed names, archive order, UTC-independent DOS timestamps and permissions."""
    metadata = (json.dumps(package, indent=2) + "\n").encode("utf-8")
    payload = {"data/" + p.name: p for p in files}
    require(len(payload) == len(files), "Duplicate filenames")
    with zipfile.ZipFile(out, "w") as z:
        for name in ["hellforge-mod.json", *sorted(payload)]:
            zi = zipfile.ZipInfo(name, date_time=(2026, 12, 20, 0, 0, 0))
            zi.create_system = 0
            zi.external_attr = 0x20
            zi.compress_type = zipfile.ZIP_DEFLATED
            zi.compress_level = 6
            with z.open(zi, "w") as dest:
                if name in payload:
                    with payload[name].open("rb") as source:
                        shutil.copyfileobj(source, dest, 1 << 20)
                else:
                    dest.write(metadata)


def validate_zip(path: Path, package: dict, files: list[Path]):
    with zipfile.ZipFile(path) as z:
        names = {"data/" + p.name: p for p in files}
        require(z.namelist() == ["hellforge-mod.json", *sorted(names)] and
                json.loads(z.read("hellforge-mod.json")) == package, "Invalid package list or metadata")
        for name, source in names.items():
            require(z.getinfo(name).file_size == source.stat().st_size, "Archive entry size")
            with z.open(name) as f:
                require(hashlib.file_digest(f, "sha256").hexdigest() == V.digest(source),
                        f"Archive payload mismatch {source}")


def pack(profile: str, optional: bool):
    name = f"EmpireDivers-2026.12.20-r70-{TITLE if optional else MAIN}-{profile}.zip"
    data = raw_files(profile, optional)
    target, test = DIST / name, DIST / (name + ".repeat")
    require(not test.exists(), f"Unexpected repeat output {test}")
    package = manifest(profile, optional)
    make_zip(target, package, data)
    validate_zip(target, package, data)
    try:
        make_zip(test, package, data)
        require(V.digest(test) == V.digest(target), "Nondeterministic zip")
    finally:
        test.unlink(missing_ok=True)
    task = subprocess.run([CLI, "mod-hash", "--mod", target], cwd=A.STAGE, capture_output=True, check=True)
    result = json.loads(task.stdout)
    require(result["class"] == "raw" and result["files"] == len(data) + 1
            and all(result[k] == package[k] for k in ("name", "id", "version"))
            and re.fullmatch("[0-9a-f]{64}", result["hash"]), "Unexpected HellForge mod-hash receipt")
    print(name, result["hash"], flush=True)
    return dict(**info(target), profile=profile, optionalTitle=optional, raw=[info(p) for p in data],
                repeatZipIdentical=True, exitCode=task.returncode, modHash=result)


def index(profile):
    delta = verify.read(profile)
    raw = {}
    for key, ref in sorted(delta.items()):
        raw.setdefault(ref.path.name, []).append(pins.label(key))
    unit_report = P.read(verify.PROOF / (profile + ".json"))
    require(unit_report["summary"]["passed"] and len(delta) == unit_report["summary"]["resources"],
            f"Stale profile check {profile}")
    require(unit_report["delta"] == [info(p) for flag in (False, True) for p in raw_files(profile, flag)],
            f"Changed patch after verification {profile}")
    return raw


def coverage(census: dict) -> dict:
    """Join spoken references to the effective kit IDs, not simply the last highlighted cell."""
    edits = P.read(A.STAGE / "armory-edits.json")
    labels = P.read(A.STAGE / "localization-updates.json")
    delta = verify.read("full")
    readback = P.read(verify.PROOF / "full.json")
    seen, revised = {}, {}
    for key, kit in census["kits"].items():
        keys = [entry for entry, row in labels["updates"].items() if key in row["kitIds"]]
        changes = []
        for n in sorted(A.units(kit)):
            h = f"{n:016x}"
            if (n, A.UNIT) not in delta:
                continue
            change = edits["units"][h]
            source = census["units"][h]
            require(key in change["kitIds"] and change["sourcePatch"] == source["patch"] and
                    change["oldMain"] == source["mainSha256"], "Census source mismatch")
            revised[h] = dict(r69=source["patch"], r70=delta[n, A.UNIT].path.name,
                              action=change["action"], r70Materials=readback["units"][h]["materials"])
            changes.append(h)
        status = "revised" if changes else "localization only" if keys else "unchanged"
        if key in edits["protected"]:
            require(not changes and not keys, "Protected change")
            status = "protected"
        seen[key] = dict(base=kit["name"], title=kit["title"], seen=kit["seen"], state=status,
                         kind="helmet" if kit["kind"] else "armor", editedUnits=changes, textKeys=keys)
    segments = {}
    for row in census["segments"]:
        ids = row["kitIds"]
        require(all(k in seen for k in ids) and bool(ids) == (row["index"] < 210), "Missing spoken referent")
        segments[str(row["index"])] = dict(text=row["text"], micFrames=[row["micStartFrame"], row["micEndFrame"]],
                                         cue=row["basis"], kits={k: seen[k]["state"] for k in ids})
    require(list(map(int, segments)) == list(range(18, 215)), "Missing comment")
    return dict(census="armory-playtest-census.json", notes=[
        "Join kit IDs to kits and units in the census for r69 material and texture hashes.",
        "Read each profile's verification JSON for active r70 materials, texture slots and mip proofs.",
        "210 through 214 discuss voices. No armor or helmet was selected.",
        "The Tactical and Parade selectors reuse the same 22 non-cape units. Both use the same repaired suit.",
        "The DP-53 body keeps the original fitted clone geometry. Its helmet and shared labels changed."],
        segments=segments, kits=seen, units=revised)


def catalog(records, cli_sha):
    summary = P.read(verify.PROOF / "validators.json")
    require([r["profile"] for r in summary["profiles"]] == list(finish.PROFILES)
            and all(r == P.read(verify.PROOF / (r["profile"] + ".json"))["summary"] and r["passed"]
                    for r in summary["profiles"]), "Unverified tier")
    repeat = P.read(verify.PROOF / "repeat.json")
    tests = P.read(verify.PROOF / "tests.json")
    require(repeat["independentRebuild"] and repeat["archiveFiles"] == build.shards(), "Rebuild receipt mismatch")
    require(tests["passed"] and tests["codecSha256"] == repeat["codecSha256"], "Regression tests or codec mismatch")
    render_dir = A.STAGE / "renders"
    required = {"profiles/" + k + ".png" for k in finish.PROFILES}
    required.update({"title-viewport.png", "icon-framing.png", "before-after.png", "fleet-lods.png",
                     "idle-motion.png", "fleet-surfaces.png", "beacon-crops.png", "r69-bridge-motion.png",
                     "flight-gear.png", "helmets-3.png", "roster-7.png"})
    images = sorted(render_dir.rglob("*.png"))
    require(required <= {p.relative_to(render_dir).as_posix() for p in images}, "Missing proof sheet")
    artifacts = [A.STAGE / (name + ".json") for name in (
        "armory-playtest-census", "armory-edits", "localization-updates", "beacon-audit", "bink-audit",
        "ship-geometry-audit", "ship-motion-audit", "thumbnail-audit", "title-audit")]
    evidence = artifacts + sorted(verify.PROOF.glob("*.json")) + images
    evidence += sorted(DIST.glob("*.bundle")) + sorted(DIST.glob("*.patch"))
    chaos = A.STAGE / "chaos-marker"
    evidence += sorted(p for p in chaos.rglob("*") if p.is_file())
    census = P.read(artifacts[0])
    crops = sorted((A.STAGE / "crops").rglob("*.png"))
    require(len(crops) == len(census["frames"]), "Missing Armory crop")
    entries = {r["path"]: r for r in records}
    require(len(entries) == 2 * len(finish.PROFILES), "Missing or duplicate zip")
    included = [*evidence, DIST / "mod-hashes.json", DIST / "SHA256SUMS"]
    source = verify.PROOF / "source-commit.json"
    commit = None
    if source.is_file():
        receipt = P.read(source)
        require(receipt["base"] == build.BASE, "Wrong parent for the staged source")
        for filename, digest in receipt["sourceLF"].items():
            data = (A.TOOLS.parent / filename).read_bytes().replace(b"\r\n", b"\n")
            require(P.sha(data) == digest, f"Changed source after commit {filename}")
        for field in ("bundle", "mailPatch"):
            require(info(A.STAGE / receipt[field]["path"]) == receipt[field], f"Changed {field}")
        commit = receipt["portableCommit"]
    report = dict(game="25480438", release="2.5.4", target="2026.12.20-r70",
                  source="2026.12.20-r69", revision=build.BASE, toolCommit=commit, catalogSHA256=V.digest(A.CATALOG),
                  engine="0.1.58", hellforge="0.5.0-beta", sdk=20, checkTier="static checks only",
                  cliSha256=cli_sha, packages=records, receipts=[info(p) for p in included],
                  crops=[info(p) for p in crops], validation=summary,
                  integration=[
                      "Apply 1074, 1075 and 1076 together to the matching Empire profile. Reserve these numbers.",
                      "1075 contains Empire-only IDs also used by unrelated Clones rigs. Never merge it into Clones.",
                      "1077 is optional. It pairs an RGBA8 wordmark with the BC7 title backdrop.",
                      "Merge localization-updates.json into US TEXT 7c7587b563f10985. No stats or unlock flags changed.",
                      "The Chaos diff must be integrated by that mod owner. Never layer the patch_910 test fixture.",
                      "The fitted LEGO PNGs are a UI handoff. The runtime grid remains unchanged."],
                  limitations=[
                      "Clip 55a8d3252bb34dde holds additive local Y. Test the bridge and scripted motion live.",
                      "Transition 201155f77ac54eba retains its 0.67 s rise and absolute endpoint.",
                      "Header and frame index checks do not attribute the Bink crash or prove frame decoding.",
                      "See missingBase per tier for absent r69 Droid payloads. All r70 bytes and protected assets were read.",
                      "The CLI reports raw, unsigned test packages. No game, online or release verification was run."])
    A.save(A.STAGE / "visual-manifest.json", report)


def main():
    DIST.mkdir(exist_ok=True)
    cli_sha = V.digest(CLI)
    require(cli_sha == candidate_catalog.policy()["runtime"]["sha256"][CLI_REL], "Unexpected HellForge CLI")
    listing = index("full")
    for profile in finish.PROFILES:
        require(index(profile) == listing, "Profile key or routing mismatch")
    A.save(verify.PROOF / "delta-keys.json", listing)
    A.save(verify.PROOF / "playtest-coverage.json", coverage(P.read(A.STAGE / "armory-playtest-census.json")))
    records = [pack(p, optional) for p in finish.PROFILES for optional in (False, True)]
    A.save(DIST / "mod-hashes.json", dict(command="HellForge.Cli.exe mod-hash --mod <zip>",
           cliSHA256=cli_sha, results=[{k: v for k, v in row.items() if k != "raw"} for row in records]))
    lines = [f"{r['sha256']}  {Path(r['path']).name}\n" for r in sorted(records, key=lambda r: r["path"])]
    (DIST / "SHA256SUMS").write_text("".join(lines), encoding="ascii", newline="\n")
    catalog(records, cli_sha)


if __name__ == "__main__":
    main()
